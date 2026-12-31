#pragma once
// iaus_sim/RayReplay.h -- THE GAME'S OWN RAYS AGAINST THE SIMULATOR'S (real-cover plan section 4, RC-P1). HOST-ONLY.
//   --env <place.mfoenv> --ray-replay <MFO.log>     exit 0 = the pass mark holds
//
// The dev self-test dev.ray_census (native/selftest/MeasureRays.cpp) casts 1000 pairs of points, three rays each, with the ray its cover search uses and writes one [census]
// line a pair. Here every ray is asked again through EnvLook (Env.h), the ONE call a fight's looks go through: its memo, its end margin, its switches as this command line set
// them, the place's doors as a fight finds them. Not a second road to the kernel: what this prints is what the fighters see. (The verdict is the fights' own; where the ray
// stopped is asked once more without SightTuning::anyHit, and the two must agree.)
//
// THE MARK (kMark): the same verdict on 97 % of all rays AND on 97 % of those the game says are blocked (64 % of the Greymoor rays are clear, so "nothing is ever in the way"
// scores 64 % and must not come near a pass), 95 % in every class (what stopped the game's ray) of 50 rays and more, and on 90 % of those both sides stop, the same spot
// (32 units, and what the log's two digits of the share leave open). Beside it, with no mark: "always clear", the mesh alone.
// NO RAY IS SET ASIDE. Each miss is listed with what the game hit, and asked again with its ends moved by the log's own rounding (whole units): one that then agrees somewhere is
// counted as `rounding`, one that never does as `stubborn`. Both stay misses.
//
// TO ADD A MARK: a row of kMark. The planted faults that must turn it red: ray_plant.py beside this file.
#include "iaus_sim/Env.h"

#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace Sim {

    namespace RayReplay {
        constexpr struct { double all = 0.97, blocked = 0.97, cls = 0.95, spot = 0.90; long clsMin = 50; float spotU = 32.0f, digits = 0.005f, round = 0.5f; double here = 0.95; } kMark{};
        constexpr float kEye = 108.0f, kUp[3] = { 16.0f, 120.0f * 0.35f, 120.0f * 0.65f };   // MeasureRays.cpp Step_: the eye, and feet, middle and chest of the target
        struct Ray { int pair = 0, up = 0; EQ::Vec3 eye, to; bool blocked = false; int layer = 0; float t = 1.0f; std::uint32_t ref = 0, base = 0; };

        inline bool Read(const std::string& path, std::vector<Ray>& out, std::string& err) {
            std::ifstream f(path); if (!f) { err = "cannot read it"; return false; } std::string l; int said = -1;
            while (std::getline(f, l)) {
                const std::size_t at = l.find("[census] "); if (at == std::string::npos) continue; const char* p = l.c_str() + at + 9;
                if (!std::strncmp(p, "START", 5)) { if (const char* n = std::strstr(p, "pairs=")) said = (said < 0 ? 0 : said) + std::atoi(n + 6); continue; }
                Ray r; EQ::Vec3 a, b; if (std::sscanf(p, "i=%d from=%f,%f,%f to=%f,%f,%f", &r.pair, &a.x, &a.y, &a.z, &b.x, &b.y, &b.z) != 7) continue;
                for (r.up = 0; r.up < 3; ++r.up) { char tag[8]; std::snprintf(tag, sizeof tag, " h%d[", r.up); const char* c = std::strstr(p, tag); if (!c) { err = "a [census] line without " + std::string(tag); return false; } c += 4;
                    r.eye = { a.x, a.y, a.z + kEye }; r.to = { b.x, b.y, b.z + kUp[r.up] }; r.blocked = *c == 'L'; r.layer = 0; r.t = 1.0f; r.ref = r.base = 0;
                    if (r.blocked && std::sscanf(c, "L%d@%f ref=%x base=%x", &r.layer, &r.t, &r.ref, &r.base) != 4) { err = "a hit this reader does not know: " + std::string(c, 40); return false; }
                    if (!r.blocked && std::strncmp(c, "clear", 5) != 0) { err = "a verdict this reader does not know: " + std::string(c, 40); return false; }
                    out.push_back(r); } }
            if (out.empty()) { err = "no [census] line in it (dev.ray_census writes them)"; return false; }
            if (said >= 0 && static_cast<std::size_t>(said) * 3 != out.size()) { err = "it says " + std::to_string(said) + " pairs and holds " + std::to_string(out.size() / 3); return false; }
            return true;
        }
        [[nodiscard]] inline float Len(const EQ::Vec3& a, const EQ::Vec3& b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }
        [[nodiscard]] inline double Share(long n, long of) { return of ? static_cast<double>(n) / static_cast<double>(of) : 1.0; }
        [[nodiscard]] inline const char* LayerName(int l) { return l == 1 ? "static" : l == 2 ? "animated" : l == 9 ? "tree" : l == 10 ? "prop" : l == 13 ? "terrain" : l == 17 ? "ground" : l == 0 ? "none" : "other"; }

        inline int Run(const std::string& log, const SimEnv& E) {
            std::vector<Ray> rays; std::string err; if (!Read(log, rays, err)) { std::fprintf(stderr, "--ray-replay %s: %s\n", log.c_str(), err.c_str()); return 2; }
            const EQ::View v = E.View(E.doors0, 0); static thread_local EQ::Scratch s; const std::uint32_t geom = E.memoId * 2u;   // MemoGeom of a fight in this place
            long here = 0; for (const Ray& r : rays) { EQ::Vec3 on; here += EQ::NearestTri(v, { r.eye.x, r.eye.y, r.eye.z - kEye }, 128.0f, on) >= 0; }
            if (Share(here, static_cast<long>(rays.size())) < kMark.here) { std::fprintf(stderr, "--ray-replay: %ld of %zu rays begin on the mesh of %s: the log was not recorded here\n", here, rays.size(), E.name.c_str()); return 2; }
            mfoenv::Env f; if (!f.load(E.file.c_str(), &err)) { std::fprintf(stderr, "--ray-replay: %s\n", err.c_str()); return 2; }
            const auto look = [&](const Ray& r, const EQ::SightTuning& t) { return EnvLook(geom, v, r.eye, r.to, Len(r.eye, r.to), s, t); };
            const bool solids = g_sightT.solids && EQ::SolidsOf(v); EQ::SightTuning mesh = g_sightT, near = g_sightT; mesh.solids = near.anyHit = false; std::printf("RAY-REPLAY %s against %s, looks by %s\n", log.c_str(), E.name.c_str(), solids ? "the real shapes" : "the NAVMESH'S BORDERS (the switch solids is off)");
            struct Sum { long all = 0, same = 0; }; Sum clear, blocked, meshClear, meshBlocked; std::map<int, Sum> cls; long both = 0, spot = 0, layer = 0, ref = 0, byDoor = 0, rounding = 0; struct Miss { Ray r; EQ::Sight o; bool stubborn = true; std::string ours; }; std::vector<Miss> miss;
            for (const Ray& r : rays) {
                const bool seen = look(r, g_sightT).clear; const EQ::Sight o = look(r, near), m = look(r, mesh); if (o.clear != seen) { std::fprintf(stderr, "--ray-replay: pair %d h%d: the fights' look (anyHit) and the nearest hit disagree\n", r.pair, r.up); return 1; } Sum& a = r.blocked ? blocked : clear; Sum& b = r.blocked ? meshBlocked : meshClear; ++a.all; ++b.all; a.same += o.clear != r.blocked; b.same += m.clear != r.blocked; Sum& c = cls[r.layer]; ++c.all; c.same += o.clear != r.blocked; byDoor += o.by == EQ::Blocker::Door;
                // what our look hit: the row behind the same answer
                std::string ours = o.clear ? "clear" : o.by == EQ::Blocker::Door ? "a closed door" : "the mesh"; int ol = 0; std::uint32_t oref = 0;
                if (!o.clear && (o.by == EQ::Blocker::Solid || (solids && o.by == EQ::Blocker::Terrain))) { EQ::SolidStack k; EQ::SolidHit h; const bool hit = EQ::NearestSolid(E.solids, r.eye, r.to, k, h); if (!hit || h.t != o.t) { std::fprintf(stderr, "--ray-replay: the row behind a hit is not the hit's (pair %d)\n", r.pair); return 1; }
                    const EQ::SolidRow& w = E.solids.rows[static_cast<std::size_t>(h.row)]; ol = static_cast<int>(EQ::SolidLayerOf(w)); const std::uint32_t in = EQ::SolidInstanceOf(w); if (in == EQ::kSolidLand) ours = "terrain"; else { const auto& I = f.solidInstance(in); oref = I.refId; char t[64]; std::snprintf(t, sizeof t, "ref %08X ", I.refId); ours = t + std::string(f.solidStr(f.solidModel(I.model).modelOff)); } }
                if (r.blocked && !o.clear) { const float len = Len(r.eye, r.to); ++both; spot += std::fabs(o.t - r.t) * len <= kMark.spotU + kMark.digits * len; layer += ol == r.layer; ref += oref != 0 && (oref & 0xFFFFFFu) == (r.ref & 0xFFFFFFu); }
                if (o.clear == r.blocked) { Miss x{ r, o, true, ours }; char t[24]; std::snprintf(t, sizeof t, " at %.3f", static_cast<double>(o.t)); if (!o.clear) x.ours += t;
                    for (int i = 0; i < 729 && x.stubborn; ++i) { Ray q = r; int c3 = i; for (float* p : { &q.eye.x, &q.eye.y, &q.eye.z, &q.to.x, &q.to.y, &q.to.z }) { *p += static_cast<float>(c3 % 3 - 1) * kMark.round; c3 /= 3; } x.stubborn = look(q, g_sightT).clear == r.blocked; }
                    rounding += !x.stubborn; miss.push_back(std::move(x)); }
            }
            const long n = static_cast<long>(rays.size()); int bad = 0; const auto pc = [](long a, long b) { return 100.0 * Share(a, b); };
            const auto gate = [&](bool ok) { bad += !ok; return ok ? "ok" : "BELOW THE MARK"; };
            std::printf("  all rays            %5ld of %5ld agree %6.2f %%  %s\n", clear.same + blocked.same, n, pc(clear.same + blocked.same, n), gate(Share(clear.same + blocked.same, n) >= kMark.all));
            std::printf("  blocked in the game %5ld of %5ld agree %6.2f %%  %s\n", blocked.same, blocked.all, pc(blocked.same, blocked.all), gate(Share(blocked.same, blocked.all) >= kMark.blocked));
            std::printf("  clear in the game   %5ld of %5ld agree %6.2f %%\n", clear.same, clear.all, pc(clear.same, clear.all));
            for (const auto& [l, c] : cls) std::printf("    %-9s         %5ld of %5ld agree %6.2f %%  %s\n", LayerName(l), c.same, c.all, pc(c.same, c.all), c.all >= kMark.clsMin ? gate(Share(c.same, c.all) >= kMark.cls) : "few");
            std::printf("  both blocked %ld: the same spot %ld (%.2f %%) %s, the same layer %ld (%.2f %%), the same object %ld (%.2f %%)\n", both, spot, pc(spot, both), gate(both > 0 && Share(spot, both) >= kMark.spot), layer, pc(layer, both), ref, pc(ref, both));
            std::printf("  stopped by a closed door of ours %ld\n", byDoor);
            std::printf("  beside it: always clear %.2f %% (blocked rays 0 %%) | the mesh alone %.2f %% (blocked rays %.2f %%, clear rays %.2f %%)\n", pc(clear.all, n), pc(meshClear.same + meshBlocked.same, n), pc(meshBlocked.same, meshBlocked.all), pc(meshClear.same, meshClear.all));
            std::printf("  misses %zu: %ld agree when an end moves by the log's rounding, %ld stubborn\n", miss.size(), rounding, static_cast<long>(miss.size()) - rounding);
            std::sort(miss.begin(), miss.end(), [](const Miss& a, const Miss& b) { return a.stubborn != b.stubborn ? a.stubborn : a.r.pair != b.r.pair ? a.r.pair < b.r.pair : a.r.up < b.r.up; });
            for (std::size_t i = 0; i < miss.size() && i < 20; ++i) { const Miss& x = miss[i]; char g[96]; if (x.r.blocked) std::snprintf(g, sizeof g, "%s ref %08X base %08X at %.2f", LayerName(x.r.layer), x.r.ref, x.r.base, static_cast<double>(x.r.t)); else std::snprintf(g, sizeof g, "clear");
                std::printf("    %s pair %d h%d: game %s, here %s\n", x.stubborn ? "STUBBORN" : "rounding", x.r.pair, x.r.up, g, x.ours.c_str()); }
            std::printf("RAY-REPLAY %s\n", bad ? "FAIL" : "PASS"); return bad ? 1 : 0;
        }
    }
}
