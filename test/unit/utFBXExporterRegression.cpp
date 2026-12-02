/*
---------------------------------------------------------------------------
Open Asset Import Library (assimp)
---------------------------------------------------------------------------

Copyright (c) 2006-2026, assimp team

All rights reserved.

Redistribution and use of this software in source and binary forms,
with or without modification, are permitted provided that the following
conditions are met:

* Redistributions of source code must retain the above
copyright notice, this list of conditions and the
following disclaimer.

* Redistributions in binary form must reproduce the above
copyright notice, this list of conditions and the
following disclaimer in the documentation and/or other
materials provided with the distribution.

* Neither the name of the assimp team, nor the names of its
contributors may be used to endorse or promote products
derived from this software without specific prior
written permission of the assimp team.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
---------------------------------------------------------------------------
*/
#include <assimp/config.h>
#include <assimp/material.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <gtest/gtest.h>
#include <assimp/Exporter.hpp>
#include <assimp/Importer.hpp>
#include <memory>

#if !defined(ASSIMP_BUILD_NO_EXPORT) && !defined(ASSIMP_BUILD_NO_FBX_EXPORTER) && !defined(ASSIMP_BUILD_NO_FBX_IMPORTER)
namespace {

std::unique_ptr<aiScene> triangleScene() {
    auto scene = std::make_unique<aiScene>();
    scene->mRootNode = new aiNode("Root");
    auto *node = new aiNode("Triangle");
    node->mParent = scene->mRootNode;
    scene->mRootNode->mNumChildren = 1;
    scene->mRootNode->mChildren = new aiNode *[1]{ node };
    node->mNumMeshes = 1;
    node->mMeshes = new unsigned[1]{ 0 };
    scene->mNumMeshes = 1;
    scene->mMeshes = new aiMesh *[1]{ new aiMesh() };
    auto *mesh = scene->mMeshes[0];
    mesh->mPrimitiveTypes = aiPrimitiveType_TRIANGLE;
    mesh->mNumVertices = 3;
    mesh->mVertices = new aiVector3D[3]{ { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 } };
    mesh->mNormals = new aiVector3D[3]{ { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 } };
    mesh->mNumFaces = 1;
    mesh->mFaces = new aiFace[1];
    mesh->mFaces[0].mNumIndices = 3;
    mesh->mFaces[0].mIndices = new unsigned[3]{ 0, 1, 2 };
    scene->mNumMaterials = 1;
    scene->mMaterials = new aiMaterial *[1]{ new aiMaterial() };
    aiString name("Material");
    scene->mMaterials[0]->AddProperty(&name, AI_MATKEY_NAME);
    return scene;
}

const aiScene *roundTrip(const aiScene *scene, const char *format, Assimp::Importer &importer) {
    Assimp::Exporter exporter;
    const aiExportDataBlob *blob = exporter.ExportToBlob(scene, format);
    if (!blob) {
        ADD_FAILURE() << exporter.GetErrorString();
        return nullptr;
    }
    importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);
    return importer.ReadFileFromMemory(blob->data, blob->size, aiProcess_ValidateDataStructure, "fbx");
}

class FBXExporterRegression : public testing::TestWithParam<const char *> {};

TEST_P(FBXExporterRegression, WritesModernEmissiveProperties) {
    auto scene = triangleScene();
    const aiColor3D emission(0.3f, 0.2f, 0.1f);
    const float intensity = 2.5f;
    scene->mMaterials[0]->AddProperty(&emission, 1, AI_MATKEY_COLOR_EMISSIVE);
    scene->mMaterials[0]->AddProperty(&intensity, 1, AI_MATKEY_EMISSIVE_INTENSITY);
    Assimp::Importer importer;
    const aiScene *loaded = roundTrip(scene.get(), GetParam(), importer);
    ASSERT_NE(nullptr, loaded) << importer.GetErrorString();
    ASSERT_EQ(1u, loaded->mNumMaterials);
    // A consumer of the modern colour/factor pair must recover the supplied
    // emission intensity, rather than the legacy field or template defaults.
    aiColor3D actual;
    ASSERT_EQ(aiReturn_SUCCESS, loaded->mMaterials[0]->Get(AI_MATKEY_COLOR_EMISSIVE, actual));
    EXPECT_NEAR(emission.r * intensity, actual.r, 1e-6f);
    EXPECT_NEAR(emission.g * intensity, actual.g, 1e-6f);
    EXPECT_NEAR(emission.b * intensity, actual.b, 1e-6f);
}

TEST_P(FBXExporterRegression, PreservesTangentBasis) {
    auto scene = triangleScene();
    scene->mMeshes[0]->mTangents = new aiVector3D[3]{ { 1, 0, 0 }, { 0, 1, 0 }, { 1, 0, 0 } };
    scene->mMeshes[0]->mBitangents = new aiVector3D[3]{ { 0, 1, 0 }, { -1, 0, 0 }, { 0, -1, 0 } };
    Assimp::Importer importer;
    const aiScene *loaded = roundTrip(scene.get(), GetParam(), importer);
    ASSERT_NE(nullptr, loaded) << importer.GetErrorString();
    ASSERT_EQ(1u, loaded->mNumMeshes);
    const aiMesh *mesh = loaded->mMeshes[0];
    ASSERT_TRUE(mesh->HasTangentsAndBitangents());
    ASSERT_EQ(3u, mesh->mNumVertices);
    for (unsigned i = 0; i < 3; ++i) {
        EXPECT_EQ(scene->mMeshes[0]->mTangents[i], mesh->mTangents[i]);
        EXPECT_EQ(scene->mMeshes[0]->mBitangents[i], mesh->mBitangents[i]);
    }
}

TEST_P(FBXExporterRegression, PreservesRawMaterialStrings) {
    auto scene = triangleScene();
    aiString value("AdditiveBlend");
    scene->mMaterials[0]->AddProperty(&value, "$raw.BlendMode", 0, 0);
    Assimp::Importer importer;
    const aiScene *loaded = roundTrip(scene.get(), GetParam(), importer);
    ASSERT_NE(nullptr, loaded) << importer.GetErrorString();
    ASSERT_EQ(1u, loaded->mNumMaterials);
    aiString actual;
    ASSERT_EQ(aiReturn_SUCCESS, loaded->mMaterials[0]->Get("$raw.BlendMode", 0, 0, actual));
    EXPECT_STREQ(value.C_Str(), actual.C_Str());
}

TEST_P(FBXExporterRegression, PreservesSharedStaticGeometry) {
    auto scene = triangleScene();
    auto *first = scene->mRootNode->mChildren[0];
    auto *second = new aiNode("MirroredInstance");
    second->mParent = scene->mRootNode;
    second->mNumMeshes = 1;
    second->mMeshes = new unsigned[1]{ 0 };
    second->mTransformation.a1 = -1;
    second->mTransformation.a4 = 5;
    delete[] scene->mRootNode->mChildren;
    scene->mRootNode->mNumChildren = 2;
    scene->mRootNode->mChildren = new aiNode *[2]{ first, second };
    Assimp::Importer importer;
    const aiScene *loaded = roundTrip(scene.get(), GetParam(), importer);
    ASSERT_NE(nullptr, loaded) << importer.GetErrorString();
    ASSERT_EQ(1u, loaded->mNumMeshes);
    const aiNode *a = loaded->mRootNode->FindNode("Triangle");
    const aiNode *b = loaded->mRootNode->FindNode("MirroredInstance");
    ASSERT_NE(nullptr, a);
    ASSERT_NE(nullptr, b);
    ASSERT_EQ(1u, a->mNumMeshes);
    ASSERT_EQ(1u, b->mNumMeshes);
    EXPECT_EQ(a->mMeshes[0], b->mMeshes[0]);
    EXPECT_FLOAT_EQ(-1, b->mTransformation.a1);
    EXPECT_FLOAT_EQ(5, b->mTransformation.a4);
}

TEST_P(FBXExporterRegression, KeepsUvChannelIndicesIndependent) {
    auto scene = triangleScene();
    auto *mesh = scene->mMeshes[0];
    mesh->mTextureCoords[0] = new aiVector3D[3]{ { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 } };
    mesh->mTextureCoords[1] = new aiVector3D[3]{ { 0, 1, 0 }, { 1, 1, 0 }, { 0, 2, 0 } };
    mesh->mNumUVComponents[0] = mesh->mNumUVComponents[1] = 2;
    Assimp::Importer importer;
    const aiScene *loaded = roundTrip(scene.get(), GetParam(), importer);
    ASSERT_NE(nullptr, loaded) << importer.GetErrorString();
    ASSERT_EQ(1u, loaded->mNumMeshes);
    ASSERT_EQ(3u, loaded->mMeshes[0]->mNumVertices);
    for (unsigned channel = 0; channel < 2; ++channel) {
        ASSERT_TRUE(loaded->mMeshes[0]->HasTextureCoords(channel));
        for (unsigned vertex = 0; vertex < 3; ++vertex) {
            EXPECT_EQ(mesh->mTextureCoords[channel][vertex], loaded->mMeshes[0]->mTextureCoords[channel][vertex]);
        }
    }
}

TEST_P(FBXExporterRegression, PreservesAnimatedScale) {
    auto scene = triangleScene();
    scene->mNumAnimations = 1;
    scene->mAnimations = new aiAnimation *[1]{ new aiAnimation() };
    auto *animation = scene->mAnimations[0];
    animation->mName = aiString("Scale");
    animation->mTicksPerSecond = 24;
    animation->mDuration = 24;
    animation->mNumChannels = 1;
    animation->mChannels = new aiNodeAnim *[1]{ new aiNodeAnim() };
    auto *channel = animation->mChannels[0];
    channel->mNodeName = aiString("Triangle");
    channel->mNumPositionKeys = 1;
    channel->mPositionKeys = new aiVectorKey[1]{ { 0, aiVector3D() } };
    channel->mNumRotationKeys = 1;
    channel->mRotationKeys = new aiQuatKey[1]{ { 0, aiQuaternion() } };
    channel->mNumScalingKeys = 2;
    channel->mScalingKeys = new aiVectorKey[2]{ { 0, { 1, 1, 1 } }, { 24, { 2, 3, 1 } } };
    Assimp::Importer importer;
    const aiScene *loaded = roundTrip(scene.get(), GetParam(), importer);
    ASSERT_NE(nullptr, loaded) << importer.GetErrorString();
    ASSERT_EQ(1u, loaded->mNumAnimations);
    const auto *actual = loaded->mAnimations[0];
    ASSERT_EQ(1u, actual->mNumChannels);
    const auto *scaling = actual->mChannels[0];
    ASSERT_EQ(2u, scaling->mNumScalingKeys);
    EXPECT_EQ(aiVector3D(1, 1, 1), scaling->mScalingKeys[0].mValue);
    EXPECT_EQ(aiVector3D(2, 3, 1), scaling->mScalingKeys[1].mValue);
    EXPECT_NEAR(1, actual->mDuration / actual->mTicksPerSecond, 1e-6);
}

TEST_P(FBXExporterRegression, PreservesRotationsNearGimbalLock) {
    auto scene = triangleScene();
    scene->mNumAnimations = 1;
    scene->mAnimations = new aiAnimation *[1]{ new aiAnimation() };
    auto *animation = scene->mAnimations[0];
    animation->mName = aiString("NearGimbal");
    animation->mTicksPerSecond = 24;
    animation->mDuration = 24;
    animation->mNumChannels = 1;
    animation->mChannels = new aiNodeAnim *[1]{ new aiNodeAnim() };
    auto *channel = animation->mChannels[0];
    channel->mNodeName = aiString("Triangle");
    channel->mNumPositionKeys = 1;
    channel->mPositionKeys = new aiVectorKey[1]{ { 0, aiVector3D() } };
    channel->mNumScalingKeys = 1;
    channel->mScalingKeys = new aiVectorKey[1]{ { 0, { 1, 1, 1 } } };
    aiQuaternion expected(0.50133f, -0.50133f, -0.49867f, -0.49867f);
    expected.Normalize();
    channel->mNumRotationKeys = 2;
    channel->mRotationKeys = new aiQuatKey[2]{ { 0, expected }, { 24, aiQuaternion() } };
    Assimp::Importer importer;
    const aiScene *loaded = roundTrip(scene.get(), GetParam(), importer);
    ASSERT_NE(nullptr, loaded) << importer.GetErrorString();
    ASSERT_EQ(1u, loaded->mNumAnimations);
    ASSERT_EQ(1u, loaded->mAnimations[0]->mNumChannels);
    const auto *actual = loaded->mAnimations[0]->mChannels[0];
    ASSERT_GE(actual->mNumRotationKeys, 2u);
    const auto expectedMatrix = expected.GetMatrix();
    const auto actualMatrix = actual->mRotationKeys[0].mValue.GetMatrix();
    for (unsigned row = 0; row < 3; ++row) {
        for (unsigned column = 0; column < 3; ++column) {
            EXPECT_NEAR(expectedMatrix[row][column], actualMatrix[row][column], 1e-6);
        }
    }
}

std::unique_ptr<aiScene> morphAnimationScene(const char *binding) {
    auto scene = triangleScene();
    auto *mesh = scene->mMeshes[0];
    mesh->mName = aiString("TriangleGeometry");
    mesh->mNumAnimMeshes = 2;
    mesh->mAnimMeshes = new aiAnimMesh *[2]{ new aiAnimMesh(), new aiAnimMesh() };
    for (unsigned i = 0; i < 2; ++i) {
        auto *shape = mesh->mAnimMeshes[i];
        shape->mName = aiString(i == 0 ? "Lift" : "Side");
        shape->mNumVertices = 3;
        shape->mVertices = new aiVector3D[3];
        std::copy(mesh->mVertices, mesh->mVertices + 3, shape->mVertices);
        shape->mVertices[2] += i == 0 ? aiVector3D(0, 0, 1) : aiVector3D(0.25f, 0, 0);
    }
    scene->mNumAnimations = 2;
    scene->mAnimations = new aiAnimation *[2]{ new aiAnimation(), new aiAnimation() };
    for (unsigned i = 0; i < 2; ++i) {
        auto *clip = scene->mAnimations[i];
        clip->mName = aiString(i == 0 ? "LiftClip" : "SideClip");
        clip->mDuration = 24;
        clip->mTicksPerSecond = 24;
        clip->mNumMorphMeshChannels = 1;
        clip->mMorphMeshChannels = new aiMeshMorphAnim *[1]{ new aiMeshMorphAnim() };
        auto *channel = clip->mMorphMeshChannels[0];
        channel->mName = aiString(binding);
        channel->mNumKeys = i == 0 ? 3 : 2;
        channel->mKeys = new aiMeshMorphKey[channel->mNumKeys];
        for (unsigned k = 0; k < channel->mNumKeys; ++k) {
            auto &key = channel->mKeys[k];
            key.mTime = k * 24.0 / (channel->mNumKeys - 1);
            key.mNumValuesAndWeights = i == 0 && k > 0 ? 2 : 1;
            key.mValues = new unsigned[key.mNumValuesAndWeights]{};
            key.mWeights = new double[key.mNumValuesAndWeights]{};
        }
    }
    auto *keys = scene->mAnimations[0]->mMorphMeshChannels[0]->mKeys;
    keys[1].mValues[0] = 1;
    keys[1].mWeights[0] = 0.25;
    keys[1].mValues[1] = 0;
    keys[1].mWeights[1] = 0.5;
    keys[2].mValues[0] = 0;
    keys[2].mWeights[0] = 0.75;
    keys[2].mValues[1] = 1;
    keys[2].mWeights[1] = 0;
    keys = scene->mAnimations[1]->mMorphMeshChannels[0]->mKeys;
    keys[0].mValues[0] = 1;
    keys[0].mWeights[0] = 0.8;
    keys[1].mValues[0] = 1;
    keys[1].mWeights[0] = 0.2;
    return scene;
}

void checkMorphAnimation(const char *format, const char *binding) {
    auto scene = morphAnimationScene(binding);
    Assimp::Importer importer;
    const auto *loaded = roundTrip(scene.get(), format, importer);
    ASSERT_NE(nullptr, loaded) << importer.GetErrorString();
    ASSERT_EQ(2u, loaded->mNumAnimations);
    for (unsigned i = 0; i < 2; ++i) {
        auto *clip = loaded->mAnimations[i];
        EXPECT_STREQ(scene->mAnimations[i]->mName.C_Str(), clip->mName.C_Str());
        ASSERT_EQ(1u, clip->mNumMorphMeshChannels);
        auto *channel = clip->mMorphMeshChannels[0];
        ASSERT_EQ(i == 0 ? 3u : 2u, channel->mNumKeys);
        for (unsigned k = 0; k < channel->mNumKeys; ++k) {
            const auto &key = channel->mKeys[k];
            double actual[2]{};
            for (unsigned v = 0; v < key.mNumValuesAndWeights; ++v) {
                ASSERT_LT(key.mValues[v], 2u);
                actual[key.mValues[v]] = key.mWeights[v];
            }
            const double expected[3][2] = { { 0, 0 }, { 0.5, 0.25 }, { 0.75, 0 } };
            EXPECT_NEAR(i == 0 ? expected[k][0] : 0, actual[0], 1e-6);
            EXPECT_NEAR(i == 0 ? expected[k][1] : k == 0 ? 0.8 :
                                                           0.2,
                    actual[1], 1e-6);
            EXPECT_NEAR(k / double(channel->mNumKeys - 1), key.mTime / clip->mTicksPerSecond, 1e-6);
        }
    }
}

TEST_P(FBXExporterRegression, PreservesMorphAnimationByMeshName) {
    checkMorphAnimation(GetParam(), "TriangleGeometry");
}
TEST_P(FBXExporterRegression, PreservesImportedMorphAnimationBinding) {
    checkMorphAnimation(GetParam(), "Triangle*0");
}
TEST_P(FBXExporterRegression, RejectsUnresolvedMorphAnimation) {
    auto scene = morphAnimationScene("MissingMesh");
    Assimp::Exporter exporter;
    EXPECT_EQ(nullptr, exporter.ExportToBlob(scene.get(), GetParam()));
}
TEST_P(FBXExporterRegression, RejectsInvalidMorphTargetIndex) {
    auto scene = morphAnimationScene("TriangleGeometry");
    scene->mAnimations[0]->mMorphMeshChannels[0]->mKeys[0].mValues[0] = 2;
    Assimp::Exporter exporter;
    EXPECT_EQ(nullptr, exporter.ExportToBlob(scene.get(), GetParam()));
}

TEST_P(FBXExporterRegression, PreservesMorphTargetNames) {
    auto scene = morphAnimationScene("TriangleGeometry");
    scene->mMeshes[0]->mAnimMeshes[1]->mName = aiString("face.Frown");
    Assimp::Importer importer;
    const aiScene *loaded = roundTrip(scene.get(), GetParam(), importer);
    ASSERT_NE(nullptr, loaded) << importer.GetErrorString();
    ASSERT_EQ(2u, loaded->mMeshes[0]->mNumAnimMeshes);
    EXPECT_STREQ(scene->mMeshes[0]->mAnimMeshes[0]->mName.C_Str(), loaded->mMeshes[0]->mAnimMeshes[0]->mName.C_Str());
    EXPECT_STREQ(scene->mMeshes[0]->mAnimMeshes[1]->mName.C_Str(), loaded->mMeshes[0]->mAnimMeshes[1]->mName.C_Str());
}

TEST_P(FBXExporterRegression, PreservesDefaultMorphWeights) {
    auto scene = morphAnimationScene("TriangleGeometry");
    for (unsigned i = 0; i < scene->mNumAnimations; ++i)
        delete scene->mAnimations[i];
    delete[] scene->mAnimations;
    scene->mAnimations = nullptr;
    scene->mNumAnimations = 0;
    scene->mMeshes[0]->mAnimMeshes[0]->mWeight = 0.35f;
    scene->mMeshes[0]->mAnimMeshes[1]->mWeight = -0.4f;
    Assimp::Importer importer;
    const auto *loaded = roundTrip(scene.get(), GetParam(), importer);
    ASSERT_NE(nullptr, loaded) << importer.GetErrorString();
    ASSERT_EQ(1u, loaded->mNumMeshes);
    ASSERT_EQ(2u, loaded->mMeshes[0]->mNumAnimMeshes);
    EXPECT_NEAR(0.35f, loaded->mMeshes[0]->mAnimMeshes[0]->mWeight, 1e-6f);
    EXPECT_NEAR(-0.4f, loaded->mMeshes[0]->mAnimMeshes[1]->mWeight, 1e-6f);
}

TEST(FBXMorphImport, InterpolatesTargetsWithDifferentKeyTimes) {
    const char *source = R"FBX(
FBXHeaderExtension: { FBXVersion: 7400 }
Objects: {
 Geometry: 1, "Geometry::TriangleGeometry", "Mesh" {
  Vertices: *9 { a: 0,0,0,1,0,0,0,1,0 }
  PolygonVertexIndex: *3 { a: 0,1,-3 }
 }
 Geometry: 2, "Geometry::Lift", "Shape" {
  Indexes: *1 { a: 2 }
  Vertices: *3 { a: 0,0,1 }
 }
 Geometry: 3, "Geometry::Side", "Shape" {
  Indexes: *1 { a: 2 }
  Vertices: *3 { a: 0.25,0,0 }
 }
 Model: 10, "Model::Triangle", "Mesh" {}
 Deformer: 20, "Deformer::Shapes", "BlendShape" {}
 Deformer: 21, "SubDeformer::Lift", "BlendShapeChannel" {
  FullWeights: *1 { a: 100 }
 }
 Deformer: 22, "SubDeformer::Side", "BlendShapeChannel" {
  FullWeights: *1 { a: 100 }
 }
 AnimationStack: 30, "AnimStack::Morph", "" {
  Properties70: {
   P: "LocalStart", "KTime", "Time", "", 0
   P: "LocalStop", "KTime", "Time", "", 92372316000
  }
 }
 AnimationLayer: 31, "AnimLayer::Base", "" {}
 AnimationCurveNode: 40, "AnimCurveNode::Lift", "" {}
 AnimationCurveNode: 41, "AnimCurveNode::Side", "" {}
 AnimationCurve: 50, "AnimCurve::Lift", "" {
  KeyTime: *2 { a: 0,92372316000 }
  KeyValueFloat: *2 { a: 0,100 }
 }
 AnimationCurve: 51, "AnimCurve::Side", "" {
  KeyTime: *3 { a: 0,46186158000,92372316000 }
  KeyValueFloat: *3 { a: 0,100,0 }
 }
}
Connections: {
 C: "OO",10,0
 C: "OO",1,10
 C: "OO",20,1
 C: "OO",21,20
 C: "OO",22,20
 C: "OO",2,21
 C: "OO",3,22
 C: "OO",31,30
 C: "OO",40,31
 C: "OO",41,31
 C: "OP",40,21,"DeformPercent"
 C: "OP",41,22,"DeformPercent"
 C: "OP",50,40,"d|DeformPercent"
 C: "OP",51,41,"d|DeformPercent"
}
)FBX";
    Assimp::Importer importer;
    const auto *scene = importer.ReadFileFromMemory(source, strlen(source), aiProcess_ValidateDataStructure, "fbx");
    ASSERT_NE(nullptr, scene) << importer.GetErrorString();
    ASSERT_EQ(1u, scene->mNumAnimations);
    const auto *clip = scene->mAnimations[0];
    ASSERT_EQ(1u, clip->mNumMorphMeshChannels);
    const auto *channel = clip->mMorphMeshChannels[0];
    ASSERT_EQ(3u, channel->mNumKeys);
    const auto &middle = channel->mKeys[1];
    ASSERT_EQ(2u, middle.mNumValuesAndWeights);
    double weights[2]{};
    for (unsigned i = 0; i < middle.mNumValuesAndWeights; ++i) {
        ASSERT_LT(middle.mValues[i], 2u);
        weights[middle.mValues[i]] = middle.mWeights[i];
    }
    EXPECT_NEAR(1, middle.mTime / clip->mTicksPerSecond, 1e-6);
    EXPECT_NEAR(0.5, weights[0], 1e-6);
    EXPECT_NEAR(1, weights[1], 1e-6);
}

INSTANTIATE_TEST_SUITE_P(FbxEncodings, FBXExporterRegression, testing::Values("fbx", "fbxa"));
} // namespace
#endif
