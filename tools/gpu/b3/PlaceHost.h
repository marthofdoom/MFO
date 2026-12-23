#pragma once
// tools/gpu/b3/PlaceHost.h -- builds Place.h's tables from the views of recorded windows (host only). The open octants and the doorways of the fixed points come from
// the sim's own text (spots::TryOpenOctants, spots::PortalsAt), the walk table from Flood's own edge lengths. Kept in <cache>/<hash>.place between runs.
#include "gpu/b3/Place.h"
#include <atomic>
#include <memory>
#include <queue>
#include <string>
#include <thread>
#include <unordered_map>

namespace B3 {
    inline u64 HashOf(const void* p, std::size_t n, u64 h = 1469598103934665603ull) { const auto* b = static_cast<const unsigned char*>(p); for (std::size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull; return h; }
    struct TableHost {
        std::vector<float> dist, rad; std::vector<u32> hop, nearAt, wayAt; std::vector<u16> near; std::vector<u8> oct, wayBits; std::vector<u64> port, door; std::vector<WayF> way; std::vector<WallF> wf; std::vector<TriF> tf; std::vector<MeshF> mf; int n = 0; double ms = 0;
        template <class F> void Each(F f) { f(dist); f(rad); f(hop); f(nearAt); f(near); f(oct); f(port); f(wayAt); f(way); f(wayBits); f(door); f(wf); f(tf); f(mf); }
        [[nodiscard]] Tables View() const { Tables t; t.dist = dist.data(); t.rad = rad.data(); t.hop = hop.data(); t.nearAt = nearAt.data(); t.near = near.data(); t.oct = oct.data(); t.port = port.data(); t.wayAt = wayAt.data(); t.way = way.data(); t.wayBits = wayBits.data(); t.door = door.data(); t.wf = wf.data(); t.tf = tf.data(); t.mf = mf.data(); t.n = n; return t; }
        [[nodiscard]] double Bytes() { double b = 0; Each([&](auto& v) { b += static_cast<double>(v.size()) * sizeof(v[0]); }); return b; }
        bool File(const std::string& path, bool save) {
            std::FILE* f = std::fopen(path.c_str(), save ? "wb" : "rb"); if (!f) return false; bool ok = save ? std::fwrite(&n, 4, 1, f) == 1 : std::fread(&n, 4, 1, f) == 1;
            Each([&](auto& v) { u64 c = v.size(); ok = ok && (save ? std::fwrite(&c, 8, 1, f) : std::fread(&c, 8, 1, f)) == 1; if (!ok) return; if (!save) v.resize(c); if (c) ok = (save ? std::fwrite(v.data(), sizeof(v[0]), c, f) : std::fread(v.data(), sizeof(v[0]), c, f)) == c; }); std::fclose(f); return ok; }
        void Flat(const EQ::ViewK& v) {   // the rows a ray and a walk read: triangles, walls. Nothing that grows with the square of the place
            n = v.tris.count; rad.resize(static_cast<std::size_t>(n)); const EQ::Walker who{};
            for (int q = 0; q < n; ++q) { const EQ::Tri& T = v.tris[q]; MeshF m; float r = 0; for (int k = 0; k < 3; ++k) { m.p[k] = v.verts[T.v[k]]; r = v.cen.empty() ? 0.0f : std::max(r, D3(m.p[k], v.cen[q])); const i32 b = T.nb[k]; m.nb[k] = b >= 0 && b < n && spots::Walks(v, T.kind[k]) && spots::OpenTo(v, v.tris[b], who) ? b : -1; } mf.push_back(m); rad[q] = r; }
            for (int i = 0; i < v.grid.wallItems.count; ++i) { const EQ::Wall& w = v.walls[v.grid.wallItems[i]]; wf.push_back({ w.ax, w.ay, w.az, w.bx - w.ax, w.by - w.ay, w.bz - w.az, w.lo, w.hi, w.kind == EQ::WallKind::Face, 0 }); }
            for (int i = 0; i < v.grid.triItems.count; ++i) { const EQ::Tri& T = v.tris[v.grid.triItems[i]]; const V3 &a = v.verts[T.v[0]], &b = v.verts[T.v[1]], &c = v.verts[T.v[2]]; tf.push_back({ std::min({ a.z, b.z, c.z }), std::max({ a.z, b.z, c.z }), a.x, a.y, a.z, b.x - a.x, b.y - a.y, b.z - a.z, c.x - a.x, c.y - a.y, c.z - a.z, EQ::q::Cross2(b.x - a.x, b.y - a.y, c.x - a.x, c.y - a.y) < 0.0f ? -1.0f : 1.0f }); } }
        template <class TU> void Build(const EQ::ViewK& v, const TU& t, int threads) {
            const double t0 = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); n = v.tris.count; const std::size_t N = static_cast<std::size_t>(n);
            const EQ::Walker who{}; dist.assign(N * N, 1e30f); hop.assign((N * N + 15) / 16, 0); Flat(v);
            const auto doorId = [&](i32 d) { return d >= 0 && d < v.doors.count ? MV::kStayBit | (v.doors[d].id ? v.doors[d].id : static_cast<u32>(d) + 1u) : u64{ 0 }; };
            wayAt.push_back(0); for (int q = 0; q < n; ++q) { const EQ::Tri& T = v.tris[q]; const std::size_t from = way.size(); u8 bits = 0; const auto edge = [&](i32 of, int k) { const u64 id = spots::DoorwayOf(v, v.wallVert, of, k, t); if (!id) return; if (of == q) bits |= static_cast<u8>(1u << k); for (std::size_t i = from; i < way.size(); ++i) if (way[i].id == id) return; const EQ::Tri& E = v.tris[of]; const V3 &a = v.verts[E.v[k]], &b = v.verts[E.v[(k + 1) % 3]]; way.push_back({ a.x, a.y, b.x, b.y, id }); };
                for (int k = 0; k < 3; ++k) edge(q, k); for (int k = 0; k < 3; ++k) if (const i32 b = T.nb[k]; b >= 0 && b < n && spots::Walks(v, T.kind[k])) for (int j = 0; j < 3; ++j) edge(b, j); wayAt.push_back(static_cast<u32>(way.size())); wayBits.push_back(bits); door.push_back(doorId(T.door)); }
            std::vector<std::vector<u16>> nl(N); oct.resize(4 * N); port.resize(8 * N); std::atomic<int> next{ 0 }; std::vector<std::thread> th;
            for (int q = 0; q < threads; ++q) th.emplace_back([&] {
                std::vector<unsigned char> mem(64ull * N * 8 + (1 << 20)); Kern::Carver c{ mem.data() + (16 - reinterpret_cast<std::uintptr_t>(mem.data()) % 16) % 16, mem.size() - 16 }; MV::MoveCaps caps; caps.tris = n; caps.heap = 3 * n + 1; caps.octRows = std::min(MV::kOctTris, n); caps.exitRows = std::min(MV::kExitTris, n); caps.foes = 16; caps.env = EQ::EnvCapsFor(1, 1); MV::SpotScrK s = MV::CarveSpotScr(c, caps);
                for (int a; (a = next++) < n;) { float* D = &dist[static_cast<std::size_t>(a) * N]; D[a] = 0; using R = std::pair<float, int>; std::priority_queue<R, std::vector<R>, std::greater<>> H; H.push({ 0.0f, a }); std::vector<std::pair<float, u16>> ring;
                    while (!H.empty()) { const auto [d, i] = H.top(); H.pop(); if (d > D[i]) continue; if (d <= t.spotRadius + rad[a] + 1.0f) ring.push_back({ d, static_cast<u16>(i) }); for (int k = 0; k < 3; ++k) { const i32 b = mf[i].nb[k]; if (b < 0) continue; const float nd = d + v.in[i][k] + v.out[i][k]; if (nd < D[b]) { D[b] = nd; H.push({ nd, b }); } } }
                    for (const auto& r : ring) nl[a].push_back(r.second);
                    PlaceD p; p.v = v; p.T.mf = mf.data(); p.T.n = n; for (int k = 0; k < 4; ++k) { const V3 at = PointP(p, 4ull * a + k); u8 open = 0; if (!spots::TryOpenOctants(v, a, at, who, t, &v, s, open)) std::abort(); oct[4 * a + k] = open; const auto w = spots::PortalsAt(v, v.wallVert, a, at, t); port[8 * a + 2 * k] = w[0]; port[8 * a + 2 * k + 1] = w[1]; } } });
            for (auto& x : th) x.join(); nearAt.push_back(0); for (auto& l : nl) { near.insert(near.end(), l.begin(), l.end()); nearAt.push_back(static_cast<u32>(near.size())); }
            // the next edge on the way to `to`. The table's lengths are from -> to: a one way edge would show here as a gap, never as a wrong way
            for (int to = 0; to < n; ++to) for (int a = 0; a < n; ++a) { u32 bk = 3; float bd = kFar; for (int k = 0; k < 3; ++k) { const i32 b = mf[a].nb[k]; if (b < 0) continue; const float d = v.in[a][k] + v.out[a][k] + dist[static_cast<std::size_t>(b) * N + to]; if (d < bd) { bd = d; bk = static_cast<u32>(k); } } const std::size_t at = static_cast<std::size_t>(to) * N + a; hop[at >> 4] |= bk << ((at & 15) * 2); }
            ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count() - t0; }
    };
}
