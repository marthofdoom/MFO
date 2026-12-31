#pragma once
// tools/gpu/b3/StepGeo.h -- the two mesh searches of StepWorld as batch items (Step.h AwayIn, HideIn): where a body backs off to (EnvWorld.h EnvAwayPick) and where a
// follower hides or steps unseen (World.h ConcealPick, StepPick). Walks and points are the kernel's own text on the recorded view, rays are Place.h's flat ones.
#include "gpu/b3/Place.h"
#include "gpu/b3/Step.h"

namespace B3S {
    using B3::PlaceD; using B3::V3; namespace EQ = MFO::Iaus::Env;
    MFO_HD inline bool SeesPoint(const PlaceD& pl, const V3& eye, const Row& o, float* ct) {   // EnvSeesPoint: his feet, his middle, his head
        bool whole = true; for (int h = 0; h < 3; ++h) { const V3 to{ o.x, o.y, o.z + (h == 0 ? 16.0f : h == 1 ? 66.0f : 108.0f) }; if ((!pl.solid && B3::D3(eye, to) <= 48.0f) || B3::RayFlat(pl, eye, to, ct, whole)) return true; } return false; }
    MFO_HD inline void Away(const AwayIn& q, const PlaceD& pl, float* ct, AwayOut& o, bool plant) {
        EQ::Walker who; who.radius = 30.0f; if (q.bits & 1u) { who.large = true; who.radius = 60.0f; } const V3 pos{ q.x, q.y, q.z }; const float base = K::Atan2(q.y - q.fromY, q.x - q.fromX), now0 = K::Hypot(q.x - q.fromX, q.y - q.fromY); float best = now0 + 40.0f; bool have = false, haveSeen = false; Row k; k.x = q.kx; k.y = q.ky; k.z = q.kz; o.have = 0;
        for (int i = plant ? 1 : 0; i < 9; ++i) { const float a = base + static_cast<float>(((i + 1) / 2) * ((i & 1) ? 1 : -1)) * 0.3927f; const EQ::Walk w = EQ::q::WalkLine(pl.v, q.tri, pos, V3{ pos.x + K::Cos(a) * 320.0f, pos.y + K::Sin(a) * 320.0f, pos.z }, who);
            const float d = K::Hypot(w.end.x - q.fromX, w.end.y - q.fromY); if (d <= now0 + 40.0f) continue; const bool seen = (q.bits & 2u) && SeesPoint(pl, { w.end.x, w.end.y, w.end.z + 108.0f }, k, ct);
            if ((seen && !haveSeen) || (seen == haveSeen && d > best + 1.0f)) { best = d; o.x = w.end.x; o.y = w.end.y; o.z = w.end.z; o.tri = w.tri; o.have = 1; have = true; haveSeen = seen; } }
        (void)have; }
    MFO_HD inline bool Standable(const PlaceD& pl, float px, float py, float z) {
        const i32 t = EQ::q::TriAt(pl.v, V3{ px, py, z }); if (t < 0 || K::Abs(EQ::q::HeightAt(pl.v, t, px, py) - z) > 64.0f) return false; const i32 d = pl.v.tris[static_cast<std::size_t>(t)].door; return d < 0 || pl.v.doors[static_cast<std::size_t>(d)].leaf || pl.v.doors[static_cast<std::size_t>(d)].state == EQ::DoorState::Open; }
    // One candidate a lane: the sim takes the first best of 24 (10 for a step), so each is judged by itself and the best, then the first, is taken after.
    struct HideCtx { Row x; float near0 = 1e9f, base = 0, tgNow = 0; u32 foes = 0; bool off = false; };
    MFO_HD inline int HideN(const HideIn& q) { return q.bits & 2u ? 10 : 24; }
    MFO_HD inline void HideBegin(const HideIn& q, const Row* W0, HideCtx& c) {
        const Row* W = W0 + q.row0; c.x = W[q.me]; const bool step = q.bits & 2u; int nf = 0; c.foes = 0; c.near0 = 1e9f; c.off = false;
        if (step) { if (q.tg < 0 || !(W[q.tg].bits & rUp)) { c.off = true; return; } c.base = K::Atan2(W[q.tg].y - c.x.y, W[q.tg].x - c.x.x); c.tgNow = DistR(c.x, W[q.tg]); }
        for (int k = 0; k < q.n; ++k) if ((W[k].bits & (rFoe | rUp)) == (rFoe | rUp) && (step || nf < 6)) { c.foes |= 1u << k; ++nf; c.near0 = Mn(c.near0, DistR(W[k], c.x)); } c.off = !step && !nf; }
    MFO_HD inline float HideCand(const HideIn& q, const Row* W0, const PlaceD& pl, const HideCtx& c, int i, float* ct, float& px, float& py) {   // what he wants least of (a flight: the negative of its distance), 1e30 = refused
        const Row* W = W0 + q.row0; const Row& x = c.x; const bool flee = q.bits & 1u, step = q.bits & 2u, bow = q.bits & 4u; const int h = i % 5;
        const auto hidden = [&](const Row& f) { const i32 t = EQ::q::TriAt(pl.v, V3{ px, py, x.z }); const float z = t >= 0 ? EQ::q::HeightAt(pl.v, t, px, py) : x.z; return !SeesPoint(pl, { px, py, z + 108.0f }, f, ct); };
        const float ang = step ? c.base + (h == 0 ? 0.0f : (h & 1 ? 1.0f : -1.0f) * (h < 3 ? 0.4363f : 0.8727f)) : static_cast<float>(i % 12) * (6.2831853f / 12.0f), want = step ? (i < 5 ? 200.0f : 420.0f) : i < 12 ? 320.0f : 600.0f, ux = K::Cos(ang), uy = K::Sin(ang);
        float cost = 0; while (cost + 20.0f <= want && Standable(pl, x.x + ux * (cost + 20.0f), x.y + uy * (cost + 20.0f), x.z)) cost += 20.0f; if (cost < 160.0f) return 1e30f;
        px = x.x + ux * cost; py = x.y + uy * cost; if (q.leash > 0.0f && H2(px - W[0].x, py - W[0].y) > q.leash - 200.0f) return 1e30f;
        if (step) { const float to = H2(W[q.tg].x - px, W[q.tg].y - py); if (to > c.tgNow - 100.0f) return 1e30f; for (int k = 0; k < q.n; ++k) if (k != q.tg && (c.foes >> k & 1u) && H2(W[k].x - px, W[k].y - py) < 250.0f) return 1e30f; return !bow ? to : hidden(W[q.tg]) ? 1e30f : cost; }
        float nearest = 1e9f; for (int k = 0; k < q.n; ++k) if (c.foes >> k & 1u) nearest = Mn(nearest, H2(W[k].x - px, W[k].y - py)); if (nearest < 250.0f) return 1e30f;
        if (flee) return nearest < c.near0 + 150.0f ? 1e30f : -nearest; for (int k = 0; k < q.n; ++k) if ((c.foes >> k & 1u) && !hidden(W[k])) return 1e30f; return cost; }
    struct HideS { HideCtx c; float v[24], x[24], y[24]; };
    MFO_HD inline void HideEnd(int n, const HideS& s, HideOut& o) { int b = -1; for (int i = 0; i < n; ++i) if (s.v[i] < 1e29f && (b < 0 || s.v[i] < s.v[b])) b = i; o.have = b >= 0; if (b >= 0) { o.x = s.x[b]; o.y = s.y[b]; } }
    MFO_HD inline void Hide(const HideIn& q, const Row* W0, const PlaceD& pl, float* ct, HideS& s, HideOut& o, bool plant) {   // one lane does all
        HideBegin(q, W0, s.c); if (s.c.off) { o.have = 0; return; } const int n = HideN(q); for (int i = 0; i < n; ++i) s.v[i] = plant && i < 6 ? 1e30f : HideCand(q, W0, pl, s.c, i, ct, s.x[i], s.y[i]); HideEnd(n, s, o); }
}
