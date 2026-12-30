// tools/gpu/raycheck/SolidPlace.h -- a place file's solids and terrain as an Env::SolidScene (RC-S3). TEST ONLY, host only: the simulator's own loader is RC-S4's.
// Reads through tools/envextract/envfile.h, whose load() has checked every index. From META only cells[].{gridX, gridY, quadHide} and worlds[].useParentLand.
#pragma once
#include "envextract/envfile.h"
#include "iaus/EnvQuery.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

namespace RayCheck {
    struct SolidPlace {
        mfoenv::Env file; std::vector<std::vector<MFO::Iaus::Env::SolidTri>> tris; std::vector<MFO::Iaus::Env::SolidShape> shapes; std::vector<MFO::Iaus::Env::SolidPlaced> placed; std::vector<MFO::Iaus::Env::SolidLandCell> land;
        bool parentLand = false; int hiddenQuarters = 0;
        // The flat objects of META's array a_name: META has no blanks (envformat), and no object of these two arrays holds another one
        static std::vector<std::string> Objects(const std::string& j, const std::string& a_name) {
            std::vector<std::string> o; const std::size_t k = j.find("\"" + a_name + "\":["); if (k == std::string::npos) return o; int deep = 0; bool text = false; std::size_t from = 0;
            for (std::size_t i = j.find('[', k); i < j.size(); ++i) { const char c = j[i]; if (text) { if (c == '\\') ++i; else if (c == '"') text = false; continue; } if (c == '"') text = true; else if (c == '{' || c == '[') { if (++deep == 2) from = i; } else if (c == '}' || c == ']') { if (--deep == 1) o.push_back(j.substr(from, i - from + 1)); if (deep == 0) break; } }
            return o; }
        static std::string Value(const std::string& o, const char* key) { const std::string k = std::string("\"") + key + "\":"; const std::size_t at = o.find(k); return at == std::string::npos ? "" : o.substr(at + k.size(), o.find_first_of(",}", at) - at - k.size()); }
        bool Load(const std::string& path, std::string& err) {
            using namespace MFO::Iaus::Env; if (!file.load(path.c_str(), &err)) return false; if (!file.hasSolids()) { err = "no solid sections"; return false; }
            const auto cells = Objects(file.metaJson(), "cells"); for (const std::string& w : Objects(file.metaJson(), "worlds")) { const std::string v = Value(w, "useParentLand"); parentLand = parentLand || v == "true" || v == "1"; }
            tris.resize(file.solidModelCount()); static_assert(sizeof(mfoenv::Vert) == sizeof(Vec3));
            for (std::uint32_t m = 0; m < file.solidModelCount(); ++m) { const auto& M = file.solidModel(m); const auto* T = file.solidTris(M); auto& to = tris[m]; to.resize(M.triCount); for (std::uint32_t t = 0; t < M.triCount; ++t) { for (int k = 0; k < 3; ++k) to[t].v[k] = T[t].v[k]; to[t].layer = T[t].layer; }
                shapes.push_back({ { reinterpret_cast<const Vec3*>(file.solidVerts(M)), M.vertCount }, to }); }
            for (std::uint32_t i = 0; i < file.solidInstanceCount(); ++i) { const auto& I = file.solidInstance(i); placed.push_back({ I.model, { I.pos[0], I.pos[1], I.pos[2] }, { I.rot[0], I.rot[1], I.rot[2] }, I.scale }); }
            for (std::uint32_t i = 0; i < file.landCount(); ++i) { const auto& L = file.land(i); SolidLandCell c; c.gridX = L.gridX; c.gridY = L.gridY; c.h = { L.h, 33 * 33 }; c.parentLand = parentLand;
                for (const std::string& o : cells) if (Value(o, "gridX") == std::to_string(L.gridX) && Value(o, "gridY") == std::to_string(L.gridY)) c.quadHide = static_cast<std::uint8_t>(std::atoi(Value(o, "quadHide").c_str()));
                for (int q = 0; q < 4; ++q) hiddenQuarters += (c.quadHide >> q) & 1; land.push_back(c); }
            return true; }
        MFO::Iaus::Env::SolidScene Scene() const { return { shapes, placed, land }; }
    };
}
