/*
Open Asset Import Library (assimp)
----------------------------------------------------------------------

Copyright (c) 2006-2026, assimp team

All rights reserved.

Redistribution and use of this software in source and binary forms,
with or without modification, are permitted provided that the
following conditions are met:

* Redistributions of source code must retain the above
  copyright notice, this list of conditions and the
  following disclaimer.
r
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

----------------------------------------------------------------------
*/

#include <assimp/config.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <gtest/gtest.h>
#include <assimp/Importer.hpp>
#include <string>

#ifndef ASSIMP_BUILD_NO_FBX_IMPORTER
namespace {
std::string staticLegacy(const std::string &extraObjects = "", const std::string &extraRoot = "",
        const std::string &extraConnections = "") {
    return R"FBX(
FBXHeaderExtension: { FBXVersion: 6100 }
Objects: {
 GlobalSettings: {
  Properties60: {
   Property: "UnitScaleFactor", "double", "", 100
  }
 }
 Model: "Model::Triangle", "Mesh" {
  Properties60: {
   Property: "Lcl Translation", "Lcl Translation", "A", 1,2,3
  }
  Vertices: 0,0,0, 1,0,0, 0,1,0
  PolygonVertexIndex: 0,1,-3
  LayerElementUV: 0 {
   MappingInformationType: "ByPolygonVertex"
   ReferenceInformationType: "IndexToDirect"
   UV: 0,0, 1,0, 0,1
   UVIndex: 0,1,2
  }
  Layer: 0 {
   LayerElement: { Type: "LayerElementUV"
    TypedIndex: 0
   }
  }
 }
)FBX" + extraObjects +
           R"FBX(
}
Connections: {
 Connect: "OO", "Model::Triangle", "Model::Scene"
)FBX" + extraConnections +
           "\n}\n" + extraRoot;
}
const aiScene *load(Assimp::Importer &importer, const std::string &text) {
    return importer.ReadFileFromMemory(text.data(), text.size(), aiProcess_Triangulate, "fbx");
}
} // namespace

TEST(FBXLegacy, ImportsStaticNamedObjectsAndEmbeddedGeometry) {
    Assimp::Importer importer;
    const auto *scene = load(importer, staticLegacy());
    ASSERT_NE(nullptr, scene) << importer.GetErrorString();
    ASSERT_EQ(1u, scene->mNumMeshes);
    const auto *mesh = scene->mMeshes[0];
    EXPECT_EQ(3u, mesh->mNumVertices);
    EXPECT_EQ(1u, mesh->mNumFaces);
    ASSERT_TRUE(mesh->HasTextureCoords(0));
    EXPECT_FLOAT_EQ(1, mesh->mTextureCoords[0][1].x);
    ASSERT_EQ(1u, scene->mRootNode->mNumChildren);
    EXPECT_EQ(std::string("Triangle"), std::string(scene->mRootNode->mChildren[0]->mName.C_Str()));
    EXPECT_FLOAT_EQ(1, scene->mRootNode->mChildren[0]->mTransformation.a4);
    float units = 0;
    ASSERT_TRUE(scene->mMetaData->Get("UnitScaleFactor", units));
    EXPECT_FLOAT_EQ(100, units);
}

TEST(FBXLegacy, ImportsStaticDefaultTakeWithoutAnimationLoss) {
    const auto text = staticLegacy("", R"FBX(
Takes: {
 Take: "Default Take" {
  Model: "Model::Triangle" {
   Channel: "Transform" {
    Channel: "T" {
     Channel: "X" { Default: 1 KeyCount: 1 Key: 0,1,L }
    }
   }
  }
 }
}
)FBX");
    Assimp::Importer importer;
    const auto *scene = load(importer, text);
    ASSERT_NE(nullptr, scene) << importer.GetErrorString();
    EXPECT_EQ(0u, scene->mNumAnimations);
    ASSERT_EQ(1u, scene->mRootNode->mNumChildren);
    EXPECT_FLOAT_EQ(1, scene->mRootNode->mChildren[0]->mTransformation.a4);
}

TEST(FBXLegacy, RejectsMovingOrNonDefaultPoseInDefaultTake) {
    for (const std::string &channel : {
                 "Default: 1 KeyCount: 2 Key: 0,1,L,46186158000,2,L",
                 "Default: 1 KeyCount: 1 Key: 0,2,L" }) {
        const auto text = staticLegacy("", "Takes: { Take: \"Default Take\" { Channel: \"X\" { " + channel + " } } }\n");
        Assimp::Importer importer;
        EXPECT_EQ(nullptr, load(importer, text));
        EXPECT_NE(std::string::npos, std::string(importer.GetErrorString()).find("animation is unsupported"));
    }
}

TEST(FBXLegacy, RequiresExplicitStaticImportWhenTakesExist) {
    const auto text = staticLegacy("", "Takes: { Take: \"Animated\" {} }\n");
    Assimp::Importer importer;
    EXPECT_EQ(nullptr, load(importer, text));
    EXPECT_NE(std::string::npos, std::string(importer.GetErrorString()).find("animation is unsupported"));
    importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_READ_ANIMATIONS, false);
    ASSERT_NE(nullptr, load(importer, text)) << importer.GetErrorString();
}

TEST(FBXLegacy, RejectsDeformersEvenForStaticImport) {
    Assimp::Importer importer;
    importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_READ_ANIMATIONS, false);
    EXPECT_EQ(nullptr, load(importer, staticLegacy("Deformer: \"Deformer::Skin\", \"Skin\" {}\n")));
    EXPECT_NE(std::string::npos, std::string(importer.GetErrorString()).find("deformers"));
}

TEST(FBXLegacy, RejectsUnresolvedConnections) {
    Assimp::Importer importer;
    EXPECT_EQ(nullptr, load(importer, staticLegacy("", "", "Connect: \"OO\", \"Model::Missing\", \"Model::Scene\"\n")));
    EXPECT_NE(std::string::npos, std::string(importer.GetErrorString()).find("unresolved object connection"));
}

TEST(FBXLegacy, RejectsDuplicateObjectNames) {
    Assimp::Importer importer;
    EXPECT_EQ(nullptr, load(importer, staticLegacy("Model: \"Model::Triangle\", \"Null\" {}\n")));
    EXPECT_NE(std::string::npos, std::string(importer.GetErrorString()).find("duplicate object name"));
}
#endif
