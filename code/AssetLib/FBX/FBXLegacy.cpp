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

#include "FBXLegacy.h"
#include "FBXImportSettings.h"
#include "FBXParser.h"
#include <assimp/Exceptional.h>
#include <assimp/Logger.hpp>
#include <map>
#include <set>

namespace Assimp {
namespace FBX {
namespace {
bool geometryField(const std::string &key) {
    return key == "Vertices" || key == "PolygonVertexIndex" || key == "Edges" ||
           key == "GeometryVersion" || key == "Layer" || key.compare(0, 12, "LayerElement") == 0;
}

const std::set<std::string> arrayFields{
    "Vertices", "PolygonVertexIndex", "Edges", "Normals", "NormalsW", "NormalsIndex",
    "Tangents", "TangentsW", "TangentsIndex", "Binormals", "BinormalsW", "BinormalsIndex",
    "UV", "UVIndex", "Colors", "ColorIndex", "ColorsIndex", "Materials", "Smoothing"
};

// Blender 6.1 exports can contain a default take even for static geometry.
// Only discard unchanging default-pose metadata, never a named or moving clip.
bool staticDefaultChannels(const Scope &scope, size_t depth = 0) {
    if (depth > 128) return false;
    const Element *count = scope["KeyCount"];
    const Element *keys = scope["Key"];
    if (count || keys) {
        if (!count) return false;
        const int keyCount = ParseTokenAsInt(GetRequiredToken(*count, 0));
        if (keyCount == 0) {
            if (keys && !keys->Tokens().empty()) return false;
        } else if (keyCount == 1) {
            const Element *defaults = scope["Default"];
            if (!keys || keys->Tokens().size() != 3 || !defaults) return false;
            if (ParseTokenAsFloat(GetRequiredToken(*keys, 1)) !=
                    ParseTokenAsFloat(GetRequiredToken(*defaults, 0))) return false;
        } else {
            return false;
        }
    }
    for (const auto &entry : scope.Elements()) {
        if (const Scope *child = entry.second->Compound()) {
            if (!staticDefaultChannels(*child, depth + 1)) return false;
        }
    }
    return true;
}

bool staticDefaultTake(const Scope &takes) {
    size_t count = 0;
    for (const auto &entry : takes.Elements()) {
        if (entry.first != "Take") continue;
        if (++count > 1) return false;
        const std::string name = ParseTokenAsString(GetRequiredToken(*entry.second, 0));
        if (name != "Default Take" && name != "DefaultTake") return false;
        if (!staticDefaultChannels(GetRequiredScope(*entry.second))) return false;
    }
    return count == 1;
}

class Normalizer {
    const Scope &root;
    std::map<std::string, uint64_t> ids{ { "Model::Scene", 0 } };
    uint64_t nextId = 1000;
    std::string output;

    void value(const std::string &text, bool &first) {
        if (!first) output += ',';
        first = false;
        output += text;
    }

    // Filter 1 excludes embedded geometry, 2 includes only that geometry.
    void scope(const Scope &input, unsigned depth, int filter = 0) {
        if (depth > 128) throw DeadlyImportError("FBX 6.1: nesting limit exceeded");
        for (const auto &item : input.Elements()) {
            if ((filter == 1 && geometryField(item.first)) ||
                    (filter == 2 && !geometryField(item.first))) continue;
            element(*item.second, depth);
        }
    }

    void element(const Element &input, unsigned depth, uint64_t id = 0, int filter = 0) {
        std::string key = input.KeyToken().StringContents();
        const bool property = key == "Property";
        if (key == "Properties60") key = "Properties70";
        if (property) {
            if (input.Tokens().size() < 3) throw DeadlyImportError("FBX 6.1: malformed property");
            key = "P";
        }
        output += key;
        output += ':';
        bool first = true;
        if (id) value(std::to_string(id), first);
        if (key == "FBXVersion") {
            value("7400", first);
        } else if (!input.Compound() && !input.Tokens().empty() && arrayFields.count(key)) {
            output += '*';
            output += std::to_string(input.Tokens().size());
            output += "{a:";
            for (auto token : input.Tokens())
                value(token->StringContents(), first);
            output += "}\n";
            return;
        } else {
            for (size_t i = 0; i < input.Tokens().size(); ++i) {
                if (property && i == 2) value("\"\"", first);
                value(input.Tokens()[i]->StringContents(), first);
            }
        }
        if (input.Compound()) {
            output += "{\n";
            scope(*input.Compound(), depth + 1, filter);
            output += '}';
        }
        output += '\n';
    }

    uint64_t resolve(const Token &token) const {
        const std::string name = ParseTokenAsString(token);
        const auto found = ids.find(name);
        if (found == ids.end()) throw DeadlyImportError("FBX 6.1: unresolved object connection: ", name);
        return found->second;
    }

public:
    explicit Normalizer(const Scope &input) :
            root(input) {}

    std::string run(const ImportSettings &settings) {
        const Scope &objects = GetRequiredScope(GetRequiredElement(root, "Objects"));
        const Scope &connections = GetRequiredScope(GetRequiredElement(root, "Connections"));
        if (settings.readAnimations) {
            const auto *takes = root["Takes"];
            if (takes && takes->Compound() && (*takes->Compound())["Take"] &&
                    !staticDefaultTake(*takes->Compound()))
                throw DeadlyImportError("FBX 6.1 animation is unsupported; disable FBX_READ_ANIMATIONS for a static import");
        }
        for (const auto &item : objects.Elements()) {
            if (item.first == "GlobalSettings") continue;
            if (item.first == "Deformer" || item.first == "AnimationCurve" || item.first == "AnimationStack")
                throw DeadlyImportError("FBX 6.1 deformers and animation objects are unsupported");
            const auto &tokens = item.second->Tokens();
            if (tokens.empty()) throw DeadlyImportError("FBX 6.1: object has no name");
            if (tokens.size() > 1 && ParseTokenAsString(*tokens[1]) == "Shape")
                throw DeadlyImportError("FBX 6.1 blend shapes are unsupported");
            const std::string name = ParseTokenAsString(*tokens[0]);
            if (!ids.emplace(name, nextId++).second) throw DeadlyImportError("FBX 6.1: duplicate object name: ", name);
        }
        for (const auto &item : root.Elements()) {
            if (item.first == "Objects" || item.first == "Connections" || item.first == "Relations" || item.first == "Takes") continue;
            element(*item.second, 0);
        }
        if (const auto *global = objects["GlobalSettings"]) {
            if (root["GlobalSettings"]) throw DeadlyImportError("FBX 6.1: duplicate GlobalSettings");
            element(*global, 0);
        }
        std::vector<std::pair<uint64_t, uint64_t>> geometryLinks;
        output += "Objects:{\n";
        for (const auto &item : objects.Elements()) {
            if (item.first == "GlobalSettings") continue;
            const Element &object = *item.second;
            const uint64_t id = resolve(*object.Tokens()[0]);
            const bool mesh = item.first == "Model" && object.Tokens().size() > 1 &&
                              ParseTokenAsString(*object.Tokens()[1]) == "Mesh" && object.Compound() && (*object.Compound())["Vertices"];
            element(object, 1, id, mesh ? 1 : 0);
            if (mesh) {
                const uint64_t geometryId = nextId++;
                output += "Geometry:" + std::to_string(geometryId) + ",\"Geometry::Legacy\",\"Mesh\"{\n";
                scope(*object.Compound(), 2, 2);
                output += "}\n";
                geometryLinks.emplace_back(geometryId, id);
            }
        }
        output += "}\nConnections:{\n";
        for (const auto &item : connections.Elements()) {
            if (item.first != "Connect") throw DeadlyImportError("FBX 6.1: unsupported connection record");
            const auto &tokens = item.second->Tokens();
            if (tokens.size() < 3 || item.second->Compound()) throw DeadlyImportError("FBX 6.1: malformed connection");
            output += "C:";
            bool first = true;
            value(tokens[0]->StringContents(), first);
            value(std::to_string(resolve(*tokens[1])), first);
            value(std::to_string(resolve(*tokens[2])), first);
            for (size_t i = 3; i < tokens.size(); ++i)
                value(tokens[i]->StringContents(), first);
            output += '\n';
        }
        for (const auto &link : geometryLinks)
            output += "C:\"OO\"," + std::to_string(link.first) + ',' + std::to_string(link.second) + '\n';
        output += "}\n";
        ASSIMP_LOG_WARN("FBX: normalized static ASCII 6.1 data; legacy animation is not imported");
        return std::move(output);
    }
};
} // namespace

std::string NormalizeLegacyAscii(const Parser &parser, const ImportSettings &settings) {
    if (parser.IsBinary()) return {};
    const Scope &root = parser.GetRootScope();
    const Element *header = root["FBXHeaderExtension"];
    if (!header || !header->Compound()) return {};
    const Element *version = (*header->Compound())["FBXVersion"];
    if (!version || version->Tokens().size() != 1 || ParseTokenAsInt(*version->Tokens()[0]) != 6100) return {};
    return Normalizer(root).run(settings);
}
} // namespace FBX
} // namespace Assimp
