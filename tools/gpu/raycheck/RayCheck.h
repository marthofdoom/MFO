// tools/gpu/raycheck/RayCheck.h -- GPU slice G5a: what the host program (raycheck_host.cpp, g++) and the device side (raycheck_dev.hip, hipcc
// gfx1101) share: the queries, one result row a query (words, so a comparison is bit for bit) and the one text that fills a row from
// kernel/KEnvQuery.h and KPath.h themselves (no copy of either: MFO-B979).
#pragma once
#include "iaus/kernel/KPath.h"

namespace RayCheck {
    namespace Env = MFO::Iaus::Env;
    using Env::Vec3;

    enum Kind : int { kRay = 0, kPoint, kSeg, kPath, kKinds };
    inline constexpr const char* kKindNames[kKinds] = { "CastRay", "TriAt_NearestTri", "WalkLine", "FindPath" };
    // One query, whatever its kind: ray (a -> b, value = the end margin), point (a, value = the search distance), segment and path (a in tri to b).
    struct Query { Vec3 a, b; float value = 0.0f; std::int32_t tri = -1, toTri = -1, avoid = -1; Env::Walker who; };
    inline constexpr int kAvoidLists = 4;   // FindPath's avoid lists of a place: rows of one value a triangle
    inline constexpr int kWords = 14;
    struct Row { std::uint32_t w[kWords] = {}; };

    // A NaN's sign and payload are the unit's own (x86's default NaN is negative, the GPU's positive): one NaN is any NaN.
    MFO_HD inline std::uint32_t Word(float a_v) { return a_v == a_v ? K::Bits(a_v) : 0x7fc00000u; }
    MFO_HD inline void PutSight(Row& r, const Env::Sight& s) { r.w[0] = s.clear; r.w[1] = static_cast<std::uint32_t>(s.by); r.w[2] = Word(s.t); }
    MFO_HD inline void PutPoint(Row& r, std::int32_t at, std::int32_t near, const Vec3& on) {
        r.w[0] = static_cast<std::uint32_t>(at); r.w[1] = static_cast<std::uint32_t>(near); r.w[2] = Word(on.x); r.w[3] = Word(on.y); r.w[4] = Word(on.z); }
    MFO_HD inline void PutWalk(Row& r, const Env::Walk& w) {
        r.w[0] = Word(w.end.x); r.w[1] = Word(w.end.y); r.w[2] = Word(w.end.z); r.w[3] = static_cast<std::uint32_t>(w.tri); r.w[4] = w.reached; r.w[5] = static_cast<std::uint32_t>(w.hit);
        r.w[6] = static_cast<std::uint32_t>(w.hitTri); r.w[7] = static_cast<std::uint32_t>(w.hitEdge); r.w[8] = static_cast<std::uint32_t>(w.door); r.w[9] = Word(w.zMiss); r.w[10] = w.At(); }
    MFO_HD inline std::uint64_t Mix(std::uint64_t h, std::uint32_t v) { h = (h ^ v) * 1099511628211ull; return h ^ (h >> 29); }
    // the points as their count and a 64-bit hash of every word, in order
    template <class P>
    MFO_HD inline void PutPath(Row& r, bool found, const P& p) {
        r.w[0] = found; r.w[1] = Word(p.length); r.w[2] = p.reachable; r.w[3] = static_cast<std::uint32_t>(p.blockDoor); r.w[4] = p.blocked; r.w[5] = p.drops; r.w[6] = Word(p.climb);
        r.w[7] = Word(p.fall); r.w[8] = p.expanded; r.w[9] = static_cast<std::uint32_t>(MFO::Kern::Count(p.pts));
        std::uint64_t h = 14695981039346656037ull;
        for (const Env::PathPoint& c : p.pts) { h = Mix(h, Word(c.p.x)); h = Mix(h, Word(c.p.y)); h = Mix(h, Word(c.p.z)); h = Mix(h, static_cast<std::uint32_t>(c.tri)); h = Mix(h, static_cast<std::uint32_t>(c.kind)); }
        r.w[10] = static_cast<std::uint32_t>(h); r.w[11] = static_cast<std::uint32_t>(h >> 32); }

    // Sides 2 and 3: the kernel view. w[13] = 1 when a list refused (never, at EnvCapsFor).
    MFO_HD inline Row Answer(const Env::ViewK& v, int kind, const Query& q, const float* avoid, Env::ScratchK& s, Env::PathK& path) {
        Row r;
        if (kind == kRay) { Env::Sight o; r.w[13] = !Env::q::TryCastRay(v, q.a, q.b, s, o, Env::kSightTuning, q.value); PutSight(r, o); }
        else if (kind == kPoint) { Vec3 on; const std::int32_t at = Env::q::TriAt(v, q.a), near = Env::q::NearestTri(v, q.a, q.value, on); PutPoint(r, at, near, on); }
        else if (kind == kSeg) PutWalk(r, Env::q::WalkLine(v, q.tri, q.a, q.b, q.who));
        else { Env::PathQueryK p; p.from = q.a; p.to = q.b; p.fromTri = q.tri; p.toTri = q.toTri; p.who = q.who; const int n = MFO::Kern::Len(v.tris);
            if (q.avoid >= 0) p.avoid = MFO::Kern::KSpan<const float>(avoid + static_cast<std::size_t>(q.avoid) * static_cast<std::size_t>(n), n);
            bool found = false; r.w[13] = !Env::path::TryFindPath(v, p, s, path, found, Env::kPathTuning); PutPath(r, found, path); }
        return r;
    }

    // ── the device side. 0 = success, else a HIP error (DevError() names it) ──
    const char* DevError();
    int DevInfo(char* name, int cap);
    int DevPlace(const Env::ViewK& v, const float* avoid);   // copies the place's arrays (they replace the last place's) and carves the lanes' scratch
    int DevLanes();                                          // how many path lanes the scratch memory gives
    int DevWarm();   // short launches until the clock is up, before the launches that are timed
    int DevRun(int kind, const Query* q, int n, Row* out, float* ms);   // one launch, n lanes (kPath: at most DevLanes())
}
