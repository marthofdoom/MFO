#pragma once
// tools/gpu/w0/World.h -- W0: a slice of the sim's tick (tools/iaus_sim World.h StepWorld + EnvWorld.h) as batch stages over many worlds. One text for the card
// and the host. What is in and what is left out: README.md "What W0 covers".
//
// SHAPE. State = columns; a row is one (world, body slot). Id() lays the rows out (world fastest on the card, body fastest on the host). Every stage is one function of
// one row that READS the tick's state and WRITES its own row only (a hit is an event in the ATTACKER's row; the victim gathers events in slot order), so no
// answer depends on the order lanes run in and the host and the card agree. Time is an integer tick (30 a second). Luck is a hash of (fight seed, tick, body, purpose).
// THE SLOW SPOTS have two forms, picked by Opt bits, so each can be timed as the CPU does it and as a card wants it.
#include "gpu/w0/WorldFile.h"
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KEnv.h"
#include "iaus/kernel/KEnvQuery.h"

namespace W0 {
    namespace EQ = MFO::Iaus::Env;
    using u8 = std::uint8_t; using i8 = std::int8_t; using u16 = std::uint16_t; using u32 = std::uint32_t; using u64 = std::uint64_t; using i32 = std::int32_t;
    inline constexpr int kB = 12, kFx = 4, kShots = 2, kEv = 1 + kShots, kSpells = 6, kHz = 30, kNever = 0x3fffffff;
    inline constexpr float kDt = 1.0f / 30.0f, kEye = 108.0f, kMargin = 48.0f;
    MFO_HD constexpr int Tk(float sec) { const float t = sec * 30.0f; const int n = static_cast<int>(t); return static_cast<float>(n) < t ? n + 1 : n; }   // ceil: `now >= until` first holds there
    enum Act : u8 { aNone, aSwing, aPower, aBash, aShoot, aCast, aBlock, aDrink };
    enum BFlag : u8 { bAlive = 1, bDowned = 2, bFlee = 4, bCaster = 8, bRanged = 16, bWalkIn = 32, bBacking = 64, bSees = 128 };
    enum Opt : u32 { oEvMask = 1, oSightTable = 2, oSightKeep = 4, oFreeList = 8, oStep = 16, oFlatRay = 32, oFlatWalk = 64, oExit = 128, oHop = 256, oAll = 511 };
    enum Why : u32 { uFieldHit = 1, uBlock, uAim, uPick, uThink, uFleeFor, uSpell, uHold, uBash, uPower, uFall, uFallFor, uGuard, uRetarget };

    // The place's rows laid out for a reader that pays for every dependent load: a cell's walls and triangles side by side, a triangle's corners and neighbours in one row.
    struct WallF { float ax, ay, az, ex, ey, dz, lo, hi; u32 face, pad; };
    struct TriF { float zlo, zhi, ax, ay, az, e1x, e1y, e1z, e2x, e2y, e2z, up; };                              // up = the sign of its normal's z
    struct MeshF { EQ::Vec3 p[3]; i32 nb[3]; };                                                                // nb: -1 no way, bit 30 = no large creature beyond
    struct ExitF { u16 dist, tri; };                                                                           // from a triangle's middle in one of 16 directions: how far (0.01 u .. 320 u), where it ends
    struct PlaceK { const WallF* wf = nullptr; const TriF* tf = nullptr; const MeshF* mf = nullptr; const u32* hop = nullptr; const ExitF* exit = nullptr; i32 shut = 0, solid = 0; /* solid: the place came with its real shapes, and a look asks them */ EQ::ViewK v; const u16* dist = nullptr; const u32* sight = nullptr; const float* cen = nullptr; const i32* nb = nullptr; const float* step = nullptr; float unit = 1; i32 n = 0; };
    struct Event { u8 type = 0; i8 to = -1; i8 spell = -1; u8 flags = 0; float mag = 0; };                    // type: 1 swing 2 power 3 bash 4 arrow 5 spell 6 heal; flags 1 = recoiled off a guard (the victim's answer)
    struct Fx { i32 until = 0; float v = 0; };                                                                 // the kind is the slot: 0, 1 harm over time, 2, 3 heal over time
    struct ShotS { i32 at = 0; i8 to = -1, spell = -1; u16 pad = 0; float x = 0, y = 0; };

    struct Stat { u32 fights = 0, won = 0, lost = 0, timeout = 0, foesDown = 0, partyDowns = 0; float dmgToFoes = 0, dmgToParty = 0; u64 ticks = 0; };
    struct State {
        int worlds = 0, sa = 1, sb = 1;                                                                        // row = world * sa + slot * sb
        MFO_HD int Id(int w, int k) const { return w * sa + k * sb; }
        float *x, *y, *z, *nx, *ny, *nz, *hp, *mp, *sp, *poise, *wx, *wy, *gx, *gy, *seeX, *seeY; i32 *tri, *ntri, *spec, *hitAt, *actEnd, *think, *stagUntil, *blockUntil, *fleeUntil, *backUntil, *retargetAt, *downUntil, *hpAt, *mpAt, *spAt, *planAt, *sightSince, *movedAt, *blockSince, *passUntil, *swungAt;
        i32* ready; Fx* fx; ShotS* shots; Event* ev;                                                            // [slot of the list * rows + row]
        u8 *flags, *act, *planFor, *potions, *want, *casting; i8 *target, *actTo, *actSpell, *lastAtk, *fxSrc;
        // per world
        i32 *fight, *nb, *t0; u32 *evMask, *seed; Stat* stat;
    };
    struct Tables {
        const SpecR* specs; const SpellR* spells; const BodyR* bodies; const FightR* fights; const PlaceK* places; RulesR r; i32 nFights = 0; u32 opt = oAll; i32 maxTicks = 0; u32 salt = 0;
    };
    // W0_FIX = the options fixed at build time: a kernel then carries one form, not both
#ifdef W0_FIX
    MFO_HD constexpr u32 OptOf(const Tables&) { return W0_FIX; }
#else
    MFO_HD inline u32 OptOf(const Tables& T) { return T.opt; }
#endif
#ifdef __HIP_DEVICE_COMPILE__
#define W0_OR(p, v) atomicOr(p, v)
#else
#define W0_OR(p, v) (*(p) |= (v))
#endif

    // ── luck ──
    MFO_HD inline u32 Mix(u32 a) { a ^= a >> 16; a *= 0x7feb352du; a ^= a >> 15; a *= 0x846ca68bu; return a ^ (a >> 16); }
    MFO_HD inline float Luck(u32 seed, int t, int body, u32 why) { return static_cast<float>(Mix(Mix(seed + static_cast<u32>(t) * 0x9E3779B9u) ^ (static_cast<u32>(body) * 0x85EBCA6Bu + why * 0xC2B2AE35u)) >> 8) * 0x1.0p-24f; }
    MFO_HD inline float Between(float u, float lo, float hi) { return lo + (hi - lo) * u; }

    struct Ctx { const State& s; const Tables& T; int w, k, i, t; u32 seed; const SpecR& p; };                   // one row at tick t
    MFO_HD inline Ctx At(const State& s, const Tables& T, int w, int k, int t) { const int i = s.Id(w, k); return { s, T, w, k, i, t, s.seed[w], T.specs[s.spec[i]] }; }
    MFO_HD inline bool Up(const State& s, int i) { return (s.flags[i] & (bAlive | bDowned)) == bAlive; }
    MFO_HD inline float Dist(const State& s, int a, int b) { const float dx = s.x[a] - s.x[b], dy = s.y[a] - s.y[b], dz = s.z[a] - s.z[b]; return K::Sqrt(dx * dx + dy * dy + dz * dz); }
    MFO_HD inline float RU(const Ctx& c, u32 why, float lo, float hi) { return Between(Luck(c.seed, c.t, c.k, why), lo, hi); }
    MFO_HD inline bool Busy(const Ctx& c) { return c.t < c.s.actEnd[c.i] || c.t < c.s.stagUntil[c.i]; }
    MFO_HD inline const PlaceK& PlaceOf(const Ctx& c) { return c.T.places[c.T.fights[c.s.fight[c.w]].place]; }

    // ── geometry ──
    inline constexpr int kCross = 24;
    MFO_HD inline bool RayClear(const EQ::ViewK& v, const EQ::Vec3& a, const EQ::Vec3& b, bool& bad, bool solid = false) {
        EQ::WallCross cross[kCross]; EQ::ScratchK sc; sc.cross = MFO::Kern::SpanVec<EQ::WallCross>(cross, kCross); EQ::Sight out; EQ::SightTuning t = EQ::kSightTuning; t.solids = solid; if (!EQ::q::TryCastRay(v, a, b, sc, out, t, kMargin)) bad = true; return out.clear;
    }
    MFO_HD inline bool SeesPoint(const EQ::ViewK& v, const EQ::Vec3& eye, float x, float y, float z, bool solid = false) {   // EnvSeesPoint: feet, torso, head
        bool bad = false; for (int h = 0; h < 3; ++h) { const EQ::Vec3 to{ x, y, z + (h == 0 ? 16.0f : h == 1 ? 66.0f : 108.0f) }; const float dx = to.x - eye.x, dy = to.y - eye.y, dz = to.z - eye.z; if ((!solid && K::Sqrt(dx * dx + dy * dy + dz * dz) <= kMargin) || RayClear(v, eye, to, bad, solid)) return true; } return false; }   // the real shapes know no margin (KSolids.h): a short look asks them too
    // The same against the real shapes alone (no shut door in the place): is ANYTHING in the way, not what comes first
    MFO_HD inline bool SeesSolid(const EQ::ViewK& v, const EQ::Vec3& eye, float x, float y, float z) {
        EQ::SolidStack k; for (int h = 0; h < 3; ++h) { const EQ::Vec3 to{ x, y, z + (h == 0 ? 16.0f : h == 1 ? 66.0f : 108.0f) }; if (!EQ::AnySolid(v.solids, eye, to, k)) return true; } return false; }   // k.full cannot be: world_host refuses a file whose tree is deeper than the stack
    // The same three rays as ONE walk over the cells: they share their x, y line, so a wall's t and u are worked out once and only the heights differ. A bit a ray. Same answer.
    MFO_HD inline bool SeesFlat(const PlaceK& p, const EQ::Vec3& eye, float x, float y, float z) {
        if (p.shut) return SeesPoint(p.v, eye, x, y, z, p.solid != 0); if (p.solid) return SeesSolid(p.v, eye, x, y, z); const auto& g = p.v.grid; const float dx = x - eye.x, dy = y - eye.y, len2d = K::Hypot(dx, dy); float dz[3], tEnd[3], zlo[3], zhi[3], tMax = -1e30f, lo = 1e30f, hi = -1e30f; u32 open = 7;
        for (int h = 0; h < 3; ++h) { const float tz = z + (h == 0 ? 16.0f : h == 1 ? 66.0f : 108.0f); dz[h] = tz - eye.z; const float l = K::Sqrt(dx * dx + dy * dy + dz[h] * dz[h]); if (l <= kMargin) return true; tEnd[h] = l > 1e-3f ? 1.0f - kMargin / l : 1.0f; tMax = (std::max)(tMax, tEnd[h]); zlo[h] = K::Min(eye.z, tz) - 1.0f; zhi[h] = (std::max)(eye.z, tz) + 1.0f; lo = K::Min(lo, zlo[h]); hi = (std::max)(hi, zhi[h]); }
        if (g.nx <= 0) return true; using EQ::q::Cross2;
        if (len2d > 1e-3f && !p.v.walls.empty()) {
            float ct[kCross]; u8 cm[kCross]; int n = 0; bool full = false;
            EQ::q::WalkCells(g, eye.x, eye.y, x, y, [&](int c) { const u32 e = g.wallStart[static_cast<std::size_t>(c) + 1]; for (u32 i = g.wallStart[static_cast<std::size_t>(c)]; i < e; ++i) { const WallF& w = p.wf[i]; const float den = Cross2(dx, dy, w.ex, w.ey); if (K::Abs(den) < 1e-9f) continue; const float t = Cross2(w.ax - eye.x, w.ay - eye.y, w.ex, w.ey) / den; if (t <= 0.0f || t >= tMax) continue; const float u = Cross2(w.ax - eye.x, w.ay - eye.y, dx, dy) / den; if (u < 0.0f || u > 1.0f) continue;
                    const float ez = w.az + u * w.dz; u32 m = 0; for (int h = 0; h < 3; ++h) { const float rz = eye.z + t * dz[h]; if (t < tEnd[h] && !(rz < ez + w.lo || rz > ez + w.hi)) m |= 1u << h; } m &= open; if (!m) continue; if (w.face) { open &= ~m; if (!open) return true; continue; } if (n < kCross) { ct[n] = t; cm[n++] = static_cast<u8>(m | (Cross2(w.ex, w.ey, dx, dy) < 0.0f ? 8u : 0u)); } else full = true; } return false; });
            if (!open) return false; if (full) return SeesPoint(p.v, eye, x, y, z);
            const float gap = (p.v.interior ? EQ::kSightTuning.gapU : EQ::kSightTuning.gapExteriorU) / len2d;
            for (int i = 0; i < n && open; ++i) { if (!(cm[i] & 8u) || !(cm[i] & open)) continue; u32 back = 0; for (int j = 0; j < n; ++j) if (!(cm[j] & 8u) && ct[j] >= ct[i] && ct[j] - ct[i] < gap) back |= cm[j]; open &= ~(static_cast<u32>(cm[i]) & 7u & ~back); }
            if (!open) return false; }
        EQ::q::WalkCells(g, eye.x, eye.y, x, y, [&](int c) { const u32 e = g.triStart[static_cast<std::size_t>(c) + 1]; for (u32 i = g.triStart[static_cast<std::size_t>(c)]; i < e; ++i) { const TriF& T = p.tf[i]; if (T.zhi < lo || T.zlo > hi) continue;
                const float tx = eye.x - T.ax, ty = eye.y - T.ay, tz = eye.z - T.az, qx = ty * T.e1z - tz * T.e1y, qy = tz * T.e1x - tx * T.e1z, qz = tx * T.e1y - ty * T.e1x, tn = T.e2x * qx + T.e2y * qy + T.e2z * qz;
                for (int h = 0; h < 3; ++h) { if (!(open >> h & 1u) || T.zhi < zlo[h] || T.zlo > zhi[h]) continue; const float px = dy * T.e2z - dz[h] * T.e2y, py = dz[h] * T.e2x - dx * T.e2z, pz = dx * T.e2y - dy * T.e2x, det = T.e1x * px + T.e1y * py + T.e1z * pz; if (K::Abs(det) < 1e-7f) continue; const float inv = 1.0f / det, u = (tx * px + ty * py + tz * pz) * inv; if (u < 0.0f || u > 1.0f) continue; const float v = (dx * qx + dy * qy + dz[h] * qz) * inv; if (v < 0.0f || u + v > 1.0f) continue; const float t = tn * inv; if (t <= 1e-4f || t >= 1.0f - 1e-4f) continue;
                    if (t >= tEnd[h]) { const float nx = T.up * (T.e1y * T.e2z - T.e1z * T.e2y), ny = T.up * (T.e1z * T.e2x - T.e1x * T.e2z), nz = T.up * (T.e1x * T.e2y - T.e1y * T.e2x); if (dx * nx + dy * ny + dz[h] * nz <= 0.0f) continue; }
                    open &= ~(1u << h); if (!open) return true; } }
            return false; });
        return open != 0; }
    // WalkLine over the flat rows (no shut door in the place). Same answer; the kind of the edge that stopped him is not told.
    MFO_HD inline EQ::Walk WalkFlat(const PlaceK& p, int tri, const EQ::Vec3& a, const EQ::Vec3& b, const EQ::Walker& who) {
        if (p.shut || tri < 0) return EQ::q::WalkLine(p.v, tri, a, b, who); EQ::Walk w; w.tri = tri; w.end = a; const float dx = b.x - a.x, dy = b.y - a.y, len = K::Hypot(dx, dy); if (len < 1e-4f) { w.reached = true; return w; }
        int cur = tri; float tc = 0.0f, te = 0.0f; const float back = K::Min(0.5f / len, 0.5f); bool seam = false, got = false;
        for (int it = 0; it < 512; ++it) { const MeshF& M = p.mf[cur]; const EQ::Vec3 A = M.p[0], B = M.p[1], C = M.p[2]; const float s = EQ::q::Area2(A, B, C) >= 0.0f ? 1.0f : -1.0f; float bt = 1e30f; int bk = -1;   // no array, no pointer: on the card those are private MEMORY
            const auto edge = [&](int k, float px, float py, float qx, float qy) { const float nx = s * (qy - py), ny = -s * (qx - px), den = dx * nx + dy * ny; if (den <= 1e-9f) return; const float t = ((px - a.x) * nx + (py - a.y) * ny) / den; if (t < bt) { bt = t; bk = k; } }; edge(0, A.x, A.y, B.x, B.y); edge(1, B.x, B.y, C.x, C.y); edge(2, C.x, C.y, A.x, A.y);
            if (bk < 0 && EQ::q::OutsideBy(p.v, cur, b.x, b.y) > 1.0f) { te = tc; seam = false; break; } if (bk < 0 || bt >= 1.0f) { got = true; break; } bt = (std::max)(bt, tc); const int n = bk == 0 ? M.nb[0] : bk == 1 ? M.nb[1] : M.nb[2];
            if (n < 0 || (who.large && (n >> 30 & 1))) { te = (std::max)(tc, bt - back); w.hitTri = cur; w.hitEdge = static_cast<std::int8_t>(bk); break; } cur = n & 0x3fffffff; tc = te = bt; seam = true; }
        w.tri = cur; w.reached = got; if (got) { w.end.x = b.x; w.end.y = b.y; } else { w.end.x = a.x + dx * te; w.end.y = a.y + dy * te; } w.end.z = EQ::q::PlaneZ(p.mf[cur].p[0], p.mf[cur].p[1], p.mf[cur].p[2], w.end.x, w.end.y); if (seam) EQ::q::OntoTri(p.v, w); return w; }
    MFO_HD inline int SightOf(const PlaceK& p, int a, int b) { const u64 at = static_cast<u64>(a) * static_cast<u64>(p.n) + static_cast<u64>(b); return static_cast<int>((p.sight[at >> 4] >> ((at & 15u) * 2u)) & 3u); }   // 0 never 1 always 2 ask
    MFO_HD inline bool SeesFrom(const Ctx& c, const EQ::Vec3& eye, float x, float y, float z) { const PlaceK& p = PlaceOf(c); return (OptOf(c.T) & oFlatRay) ? SeesFlat(p, eye, x, y, z) : SeesPoint(p.v, eye, x, y, z, p.solid != 0); }
    MFO_HD inline EQ::Walk WalkOf(const Ctx& c, int tri, const EQ::Vec3& a, const EQ::Vec3& b, const EQ::Walker& who) { const PlaceK& p = PlaceOf(c); return (OptOf(c.T) & oFlatWalk) ? WalkFlat(p, tri, a, b, who) : EQ::q::WalkLine(p.v, tri, a, b, who); }
    MFO_HD inline bool SeesNow(const Ctx& c, int o) {   // the ray itself
        return SeesFrom(c, { c.s.x[c.i], c.s.y[c.i], c.s.z[c.i] + kEye }, c.s.x[o], c.s.y[o], c.s.z[o]); }
    MFO_HD inline bool Sees(const Ctx& c, int o) { if (OptOf(c.T) & oSightTable) { const int a = SightOf(PlaceOf(c), c.s.tri[c.i], c.s.tri[o]); if (a < 2) return a == 1; } return SeesNow(c, o); }
    MFO_HD inline bool MeleeClear(const Ctx& c, int o) {   // EnvMeleeClear
        const State& s = c.s; if (K::Abs(s.z[c.i] - s.z[o]) > 110.0f) return false; if (s.tri[c.i] == s.tri[o]) return true;
        const EQ::Walk w = WalkOf(c, s.tri[c.i], { s.x[c.i], s.y[c.i], s.z[c.i] }, { s.x[o], s.y[o], s.z[o] }, EQ::Walker{});
        return (w.reached || K::Hypot(w.end.x - s.x[o], w.end.y - s.y[o]) < 24.0f) && K::Abs(w.end.z - s.z[o]) < 110.0f; }

    // ── hurts ── all on the row's own body
    MFO_HD inline void Down(const Ctx& c, Stat& st) {
        const State& s = c.s; const int i = c.i; s.hp[i] = 0; s.hitAt[i] = kNever; s.act[i] = aNone; s.actEnd[i] = c.t;
        if (c.p.flags & kFollower) { s.flags[i] |= bDowned; s.downUntil[i] = c.t + Tk(9.5f); ++st.partyDowns; } else { s.flags[i] &= static_cast<u8>(~bAlive); if (!(c.p.flags & kParty)) ++st.foesDown; } }
    MFO_HD inline void Hurt(const Ctx& c, float dmg, int by, Stat& st) {
        const State& s = c.s; const int i = c.i; if (!Up(s, i) || !(dmg > 0.0f)) return; const float before = s.hp[i]; s.hp[i] -= dmg; s.hpAt[i] = c.t + Tk(c.T.r.delayHp); if (by >= 0) s.lastAtk[i] = static_cast<i8>(by);
        ((c.p.flags & kParty) ? st.dmgToParty : st.dmgToFoes) += K::Min(before, dmg); if (s.hp[i] <= 0.0f) Down(c, st); }
    MFO_HD inline void Heal(const Ctx& c, float amt) { const State& s = c.s; const int i = c.i; if (!(s.flags[i] & bAlive) || !(amt > 0.0f)) return; s.hp[i] = K::Min(c.p.hpMax, s.hp[i] + amt); if ((s.flags[i] & bDowned) && s.hp[i] > 0.1f * c.p.hpMax) s.flags[i] &= static_cast<u8>(~bDowned); }
    MFO_HD inline void Stagger(const Ctx& c, float sec) { const State& s = c.s; const int i = c.i; if (!Up(s, i) || (!c.T.r.poise && (c.p.flags & kNoStagger))) return; s.act[i] = aNone; s.hitAt[i] = kNever; s.stagUntil[i] = s.actEnd[i] = c.t + Tk(sec); s.blockUntil[i] = 0; }
    MFO_HD inline float Mitigation(const RulesR& r, const SpecR& d) { return K::Min(r.armorMax, d.armor * r.armorScale + d.pieces * r.armorPiece * 100.0f) / 100.0f; }   // Data.h ArmorMitigation
    MFO_HD inline void PoiseHit(const Ctx& c, float amt, bool byParty) {
        const State& s = c.s; const RulesR& r = c.T.r; if (!(amt > 0.0f) || !Up(s, c.i) || !(c.p.poiseMax > 0.0f) || c.t < s.stagUntil[c.i]) return; if (byParty) amt *= r.byPC; amt *= (c.p.flags & kPlayer) ? r.poiseToPC : r.poiseToNPC;
        s.poise[c.i] -= amt; if (s.poise[c.i] <= 0.0f) { s.poise[c.i] = c.p.poiseMax; const float q = amt / c.p.poiseMax; Stagger(c, 0.5f + 1.0f * (q > 1.0f ? 1.0f : q)); } }

    // ── STAGE 1, upkeep: the downed, the regeneration, what lasts, the ends of the timers (StepWorld's first loop, Regen) ──
    MFO_HD inline void Upkeep(const Ctx& c) {
        const State& s = c.s; const int i = c.i, t = c.t; const SpecR& p = c.p; Stat& st = s.stat[i]; for (int e = 0; e < kEv; ++e) s.ev[e * s.worlds * kB + i].type = 0; s.want[i] = 0; s.casting[i] = s.act[i] == aCast && s.hitAt[i] != kNever;   // what others may read of him this tick: Brain writes act itself
        if (!(s.flags[i] & bAlive)) return;
        if (s.flags[i] & bDowned) { if (t >= s.downUntil[i]) { s.flags[i] &= static_cast<u8>(~bDowned); s.hp[i] = K::Min(p.hpMax, (std::max)(s.hp[i], c.T.r.bleedout * p.hpMax)); } return; }
        if (t >= s.hpAt[i]) s.hp[i] = K::Min(p.hpMax, s.hp[i] + p.hpTick); if (t >= s.mpAt[i]) s.mp[i] = K::Min(p.mpMax, s.mp[i] + p.mpTick); if (t >= s.spAt[i]) s.sp[i] = K::Min(p.spMax, s.sp[i] + p.spTick);
        if (p.poiseMax > 0.0f && t >= s.stagUntil[i]) s.poise[i] = K::Min(p.poiseMax, s.poise[i] + p.poiseMax * c.T.r.poiseRegen * kDt);
        for (int e = 0; e < kFx; ++e) { const int at = e * s.worlds * kB + i; const Fx f = s.fx[at]; if (f.until <= t) continue; if (e < 2) Hurt(c, f.v * kDt, s.fxSrc[at], st); else Heal(c, f.v * kDt); }
        if (t >= s.fleeUntil[i]) s.flags[i] &= static_cast<u8>(~bFlee);
    }
    // ── STAGE 2, resolve: the blow, the shot or the cast whose frame is now becomes an event (Resolve, ReleaseCast) ──
    MFO_HD inline void Say(const Ctx& c, int slot, int type, int to, int spell, float mag, int flags = 0) { const State& s = c.s; Event e; e.type = static_cast<u8>(type); e.to = static_cast<i8>(to); e.spell = static_cast<i8>(spell); e.flags = static_cast<u8>(flags); e.mag = mag; s.ev[slot * s.worlds * kB + c.i] = e; W0_OR(&s.evMask[c.w], 1u << c.k); }
    MFO_HD inline void Launch(const Ctx& c, int to, int spell, float speed) {
        const State& s = c.s; const int o = s.Id(c.w, to), n = s.worlds * kB; int q = 0; for (int e = 1; e < kShots; ++e) if (s.shots[e * n + c.i].at < s.shots[q * n + c.i].at) q = e;   // the oldest slot (a landed one is 0)
        ShotS h; h.at = c.t + (speed > 0.0f ? Tk(Dist(s, c.i, o) / speed) : 0); h.to = static_cast<i8>(to); h.spell = static_cast<i8>(spell); h.x = s.x[o]; h.y = s.y[o]; s.shots[q * n + c.i] = h; }
    MFO_HD inline bool ResolveDue(const Ctx& c) { const State& s = c.s; return Up(s, c.i) && c.t >= s.hitAt[c.i] && c.t >= s.stagUntil[c.i]; }
    MFO_HD inline void Resolve(const Ctx& c) {
        const State& s = c.s; const int i = c.i; if (!ResolveDue(c)) return; s.hitAt[i] = kNever; const int to = s.actTo[i]; if (to < 0) return; const int o = s.Id(c.w, to); const int act = s.act[i]; const SpecR& p = c.p;
        if (act == aSwing || act == aPower || act == aBash) { if (!Up(s, o) || Dist(s, i, o) > p.reach * 1.2f || !MeleeClear(c, o)) return; Say(c, 0, act == aSwing ? 1 : act == aPower ? 2 : 3, to, -1, act == aPower ? p.hitPower : act == aSwing ? p.hit : 3.0f); }
        else if (act == aShoot) Launch(c, to, -1, 3600.0f);
        else if (act == aCast) { const SpellR& q = c.T.spells[p.spell0 + s.actSpell[i]]; s.mp[i] = (std::max)(0.0f, s.mp[i] - q.charge); s.mpAt[i] = c.t + Tk(c.T.r.delayMp);
            if (q.nature == kHeal) Say(c, 0, 6, to, s.actSpell[i], q.heal); else Launch(c, to, s.actSpell[i], (q.flags & (kConc | kTouch)) ? 0.0f : 2400.0f); }
    }
    // ── STAGE 3, land: a projectile whose time has come: is the way clear, did he step out of it (Land) ──
    MFO_HD inline bool InFlight(const State& s, int i) { for (int e = 0; e < kShots; ++e) if (s.shots[e * s.worlds * kB + i].at > 0) return true; return false; }   // a dead man's arrow still lands: his row stays listed until it has
    MFO_HD inline bool LandDue(const Ctx& c) { const State& s = c.s; for (int e = 0; e < kShots; ++e) { const int a = s.shots[e * s.worlds * kB + c.i].at; if (a > 0 && a <= c.t) return true; } return false; }
    MFO_HD inline void Land(const Ctx& c) {
        const State& s = c.s; const int n = s.worlds * kB; for (int e = 0; e < kShots; ++e) { ShotS& h = s.shots[e * n + c.i]; if (h.at <= 0 || h.at > c.t) continue; h.at = 0; const int o = s.Id(c.w, h.to); if (!Up(s, o)) continue;
            const bool walk = K::Hypot(s.x[o] - h.x, s.y[o] - h.y) > 40.0f; const float u = Luck(c.seed, c.t, c.k, uAim + 100u * static_cast<u32>(e));
            if (h.spell < 0) { if ((walk && u < 0.12f) || !Sees(c, o)) continue; Say(c, 1 + e, 4, h.to, -1, c.p.hitBow); continue; }
            const SpellR& q = c.T.spells[c.p.spell0 + h.spell]; const bool aimed = !(q.flags & (kConc | kTouch)); if (aimed && !Sees(c, o)) continue; if (aimed && q.area <= 0.0f && walk && u < 0.12f) continue;
            Say(c, 1 + e, 5, h.to, h.spell, q.dmg, q.area > 0.0f ? 2 : 0); }
    }
    // ── STAGE 4, gather: what lands on him this tick, in the attackers' order (Physical, SpellHit, PoiseHit) ──
    inline constexpr float kFieldHit[27] = { 0.35f, 0.38f, 0.38f, 0.43f, 0.44f, 0.51f, 0.51f, 0.57f, 0.68f, 0.90f, 0.90f, 0.90f, 0.90f, 0.91f, 0.95f, 1.02f, 1.10f, 1.14f, 1.22f, 1.28f, 1.34f, 1.36f, 1.48f, 1.53f, 1.85f, 1.85f, 2.10f };   // World.h's row
    MFO_HD inline void GatherOne(const Ctx& c, int ak, int slot, Event& e, Stat& st) {
        const State& s = c.s; const RulesR& r = c.T.r; const int i = c.i, a = s.Id(c.w, ak); const SpecR& A = c.T.specs[s.spec[a]]; const SpecR& p = c.p; const float scale = c.T.bodies[c.T.fights[s.fight[c.w]].body0 + ak].dmgScale; const bool byParty = A.flags & kParty, mine = p.flags & kParty;
        if (e.type == 6) { if (e.to != c.k) return; const SpellR& q = c.T.spells[A.spell0 + e.spell]; Heal(c, e.mag); if (q.hot > 0.0f) { const int at = (s.fx[2 * s.worlds * kB + i].until <= c.t ? 2 : 3) * s.worlds * kB + i; s.fx[at] = { c.t + Tk(q.hotDur), q.hot }; } return; }
        if (e.type == 5) { const SpellR& q = c.T.spells[A.spell0 + e.spell]; float mag = 1.0f;
            if (e.flags & 2) { const int o = s.Id(c.w, e.to); if (a == i) return; const float dx = s.x[i] - s.x[o], dy = s.y[i] - s.y[o]; if (K::Hypot(dx, dy) > q.area || K::Abs(s.z[i] - s.z[o]) > q.area) return; if (byParty == mine) mag = 0.5f; } else if (e.to != c.k) return;
            if (!Up(s, i)) return; const auto cl = [](float v) { return v < -1.0f ? -1.0f : v > 1.0f ? 1.0f : v; }; const float cap = (p.flags & kPlayer) ? r.maxResistPC : 100.0f, el = q.resist >= 0 ? cl(K::Min(cap, p.resist[q.resist]) / 100.0f) : 0.0f; float kf = mag * scale * (1.0f - el) * (1.0f - cl(K::Min(cap, p.resist[4]) / 100.0f)); if (p.flags & kPlayer) kf *= r.toPC; if (A.flags & kPlayer) kf *= r.byPC;
            Hurt(c, q.dmg * kf, ak, st); if (q.dot > 0.0f && Up(s, i)) { const int at = (s.fx[i].until <= c.t ? 0 : 1) * s.worlds * kB + i; s.fx[at] = { c.t + Tk(q.dotDur), q.dot * kf }; s.fxSrc[at] = static_cast<i8>(ak); }
            if (q.flags & kSpellStagger) Stagger(c, 0.8f); return; }
        if (e.to != c.k || !Up(s, i)) return; float dmg = e.mag; const bool ranged = e.type == 4, power = e.type == 2;
        if (e.type == 3) { Hurt(c, 3.0f, ak, st); if (r.poise) PoiseHit(c, A.poiseBash * (1.0f - Mitigation(r, p)) * K::Min(1.0f - Mitigation(r, p), 0.8f), byParty); else Stagger(c, 0.8f); return; }
        if (!byParty && mine) dmg *= kFieldHit[static_cast<int>(Luck(c.seed, c.t, ak * 16 + slot, uFieldHit) * 26.999f)];
        const float mit = Mitigation(r, p); bool blocked = false; float bf = 0.0f; if (c.t < s.blockUntil[i] && !ranged) { bf = K::Min(0.85f, power ? p.blockFrac * r.blockPow : p.blockFrac); dmg *= 1.0f - bf; blocked = true; if (!power && (p.flags & kShield) && Luck(c.seed, c.t, c.k, uBlock + 7u * static_cast<u32>(ak)) < 0.25f) e.flags |= 1; }
        dmg *= scale * (1.0f - mit); if (p.flags & kPlayer) dmg *= r.toPC; if (A.flags & kPlayer) dmg *= r.byPC; Hurt(c, dmg, ak, st);
        if (r.poise) PoiseHit(c, (ranged ? A.poiseBow : power ? A.poisePower : A.poiseHit) * (1.0f - bf) * (1.0f - mit) * K::Min(1.0f - mit, 0.8f), byParty);
        else if (power && !blocked && Up(s, i)) { const float m = A.mass / p.mass; Stagger(c, 1.1f * (m < 0.6f ? 0.6f : m > 1.4f ? 1.4f : m)); }
    }
    MFO_HD inline void Gather(const Ctx& c) {
        const State& s = c.s; if (!(s.flags[c.i] & bAlive)) return; const int nb = s.nb[c.w], n = s.worlds * kB; u32 m = (1u << nb) - 1u; if (OptOf(c.T) & oEvMask) m &= s.evMask[c.w]; if (!m) return;   // nobody did anything in this world
        for (int a = 0; a < nb; ++a) { if (!(m >> a & 1u)) continue; for (int e = 0; e < kEv; ++e) { Event& v = s.ev[e * n + s.Id(c.w, a)]; if (v.type) GatherOne(c, a, e, v, s.stat[c.i]); } }
    }
    // ── STAGE 5, sense: is he free, does he flee, whom does he fight (Brain's head, PickTarget, FleeBelow). want: 0 nothing, 1 a line of sight is asked, 2 he runs ──
    MFO_HD inline float FleeBelow(const SpecR& p) { return (p.flags & kParty) ? 0.0f : p.conf == 0 ? 0.75f : p.conf == 1 ? 0.40f : p.conf == 2 ? 0.20f : p.conf == 3 ? 0.08f : 0.0f; }
    MFO_HD inline void Sense(const Ctx& c) {
        const State& s = c.s; const int i = c.i, t = c.t; const SpecR& p = c.p; if (!Up(s, i)) return; const Event& mine = s.ev[i]; if (mine.type && (mine.flags & 1)) Stagger(c, 0.6f);   // his blow bounced off a shield
        if (Busy(c)) return; s.act[i] = aNone; if ((p.flags & kPlayer) && s.potions[i] > 0 && s.hp[i] < 0.35f * p.hpMax) { --s.potions[i]; Heal(c, 0.4f * p.hpMax); s.act[i] = aDrink; s.actEnd[i] = t + kHz; s.hitAt[i] = kNever; return; }
        const bool party = p.flags & kParty; const int nb = s.nb[c.w]; int near = -1, best = -1; float nd = 1e9f, bs = -1.0f; const int cur = s.target[i];
        const bool pick = cur < 0 || !Up(s, s.Id(c.w, cur)) || t >= s.retargetAt[i];
        for (int k = 0; k < nb; ++k) { if (k == c.k) continue; const int o = s.Id(c.w, k); if (!Up(s, o)) continue; const SpecR& q = c.T.specs[s.spec[o]]; if (static_cast<bool>(q.flags & kParty) == party) continue; const float d = Dist(s, i, o); if (d < nd) { nd = d; near = k; }
            if (pick) { float v = 1000.0f / (d + 300.0f); if (k == s.lastAtk[i]) v *= 1.8f; if (!party && (q.flags & kPlayer)) v *= 1.25f; if (p.flags & kPlayer) v *= 1.0f + (1.0f - s.hp[o] / (std::max)(1.0f, q.hpMax)); v *= Between(Luck(c.seed, t, c.k, uPick + 32u * static_cast<u32>(k)), 0.85f, 1.15f); if (v > bs) { bs = v; best = k; } } }
        if (near < 0) return;
        if (t < s.fleeUntil[i] || (s.hp[i] < FleeBelow(p) * p.hpMax && t >= s.think[i])) { if (t >= s.fleeUntil[i]) { s.fleeUntil[i] = t + Tk(RU(c, uFleeFor, 4, 7)); s.flags[i] |= bFlee; } s.gx[i] = static_cast<float>(near); s.want[i] = 2; return; }
        if (pick) { s.target[i] = static_cast<i8>(best); s.retargetAt[i] = t + Tk(RU(c, uRetarget, 3, 7)); } s.want[i] = 1;
    }
    // ── STAGE 6, sight: does he see whom he fights. The table first; what it cannot say is a ray (the queue) ──
    MFO_HD inline void SetSees(const Ctx& c, bool v) { u8& f = c.s.flags[c.i]; f = static_cast<u8>(v ? f | bSees : f & ~bSees); }
    MFO_HD inline bool SightAsk(const Ctx& c) {   // true = only a ray can say
        const State& s = c.s; const int i = c.i; if (s.want[i] != 1) return false; const int o = s.Id(c.w, s.target[i]);
        if (OptOf(c.T) & oSightTable) { const int a = SightOf(PlaceOf(c), s.tri[i], s.tri[o]); if (a < 2) { SetSees(c, a == 1); s.seeX[i] = 1e30f; return false; } }
        if (OptOf(c.T) & oSightKeep) { const float a = s.x[i] + 3.0f * s.x[o], b = s.y[i] + 3.0f * s.y[o]; if (K::Abs(a - s.seeX[i]) < 8.0f && K::Abs(b - s.seeY[i]) < 8.0f) return false; s.seeX[i] = a; s.seeY[i] = b; }   // neither has moved: the last ray stands
        return true; }
    MFO_HD inline void SightRay(const Ctx& c) { SetSees(c, SeesNow(c, c.s.Id(c.w, c.s.target[c.i]))); }
    // ── STAGE 7, brain: strike, shoot, cast, or where to go (Brain, BrainCast, StartSwing). want: 0 stays, 3 walks to his target, 4 backs off, 2 runs ──
    MFO_HD inline bool CastSome(const Ctx& c, float d, bool los) {
        const State& s = c.s; const int i = c.i, nb = s.nb[c.w]; int best = -1, to = -1; float bw = 0.0f;
        for (int q = 0; q < c.p.spells; ++q) { const SpellR& e = c.T.spells[c.p.spell0 + q]; if (c.t < s.ready[q * s.worlds * kB + i] || e.cost > s.mp[i]) continue; float w = 0.0f; int tt = -1;
            if (e.nature == kHeal) { float worst = 0.5f; for (int k = 0; k < nb; ++k) { const int o = s.Id(c.w, k); if (!Up(s, o)) continue; const SpecR& P = c.T.specs[s.spec[o]]; if ((P.flags & kParty) != (c.p.flags & kParty) || (o != i && !(e.flags & kHealOther))) continue; const float hp = s.hp[o] / P.hpMax; if (hp < worst && Dist(s, i, o) < 2000.0f) { worst = hp; tt = k; } } if (tt >= 0) w = 240.0f * (1.0f - worst); }
            else { if (!los || ((e.flags & kTouch) ? d > c.p.reach : (e.reach > 0.0f && d > e.reach))) continue; w = e.dmg + e.dot * e.dotDur; tt = s.target[i]; }
            w *= Between(Luck(c.seed, c.t, c.k, uSpell + 32u * static_cast<u32>(q)), 0.6f, 1.4f); if (w > bw) { bw = w; best = q; to = tt; } }
        if (best < 0) return false; const SpellR& e = c.T.spells[c.p.spell0 + best]; s.act[i] = aCast; s.actSpell[i] = static_cast<i8>(best); s.actTo[i] = static_cast<i8>(to); s.hitAt[i] = c.t + Tk(e.castSec); s.actEnd[i] = s.hitAt[i] + Tk(0.45f); s.ready[best * s.worlds * kB + i] = s.actEnd[i] + Tk(e.recovery); return true; }
    MFO_HD inline bool WalkIn(const Ctx& c, bool los) {   // SightWalk: the verdict must hold 1.5 s
        const State& s = c.s; u8& f = s.flags[c.i]; if (!los == static_cast<bool>(f & bWalkIn)) s.sightSince[c.i] = -1; else { if (s.sightSince[c.i] < 0) s.sightSince[c.i] = c.t; if (c.t - s.sightSince[c.i] >= Tk(1.5f)) { f = static_cast<u8>(los ? f & ~bWalkIn : f | bWalkIn); s.sightSince[c.i] = -1; } } return f & bWalkIn; }
    MFO_HD inline bool BackOff(const Ctx& c, float d, float in, bool los) { u8& f = c.s.flags[c.i]; if (c.p.fallback <= 0.05f) { f &= static_cast<u8>(~bBacking); return false; } const bool b = (f & bBacking) ? d < in + 100.0f : (los && d < in); f = static_cast<u8>(b ? f | bBacking : f & ~bBacking); return b; }
    MFO_HD inline void Brain(const Ctx& c) {
        const State& s = c.s; const int i = c.i, t = c.t; if (s.want[i] != 1) return; s.want[i] = 0; const SpecR& p = c.p; const int o = s.Id(c.w, s.target[i]); const float d = Dist(s, i, o); const bool los = s.flags[i] & bSees; const auto rest = [&](float x) { s.think[i] = s.actEnd[i] + Tk(RU(c, uThink, 0.05f, 0.45f) * x / (std::max)(0.25f, p.off)); };
        const SpecR& q = c.T.specs[s.spec[o]]; bool caster = p.flags & kCaster;
        if (caster) { if (t >= s.think[i] && CastSome(c, d, los)) { rest(1.0f); return; } bool pay = (p.flags & kParty) && s.mp[i] > 0.15f * p.mpMax; for (int e = 0; e < p.spells && !pay; ++e) { const SpellR& z = c.T.spells[p.spell0 + e]; pay = z.nature == kOffense && z.cost <= s.mp[i]; }
            if (pay) { if (WalkIn(c, los) || d > 1050.0f) s.want[i] = 3; else if (BackOff(c, d, 320.0f, los)) s.want[i] = 4; return; } }
        const bool ranged = (p.flags & kHasBow) && ((p.flags & kFollower) || (p.flags & kBowFirst) || d > 700.0f || !(p.flags & kHasMelee));
        if (ranged) { if (WalkIn(c, los) || d > c.T.r.rangedDist * 1.6f) { s.want[i] = 3; return; } if (BackOff(c, d, c.T.r.rangedMin, los)) s.want[i] = 4;
            if (t >= s.think[i]) { s.act[i] = aShoot; s.actTo[i] = s.target[i]; s.hitAt[i] = t + Tk(p.drawSec + 0.5f * RU(c, uHold, 0.25f, 1.5f)); s.actEnd[i] = s.hitAt[i] + Tk(0.35f); rest(0.5f); } return; }
        if (t < s.backUntil[i]) { s.want[i] = 4; return; }
        if (d > p.reach * 0.9f || !MeleeClear(c, o)) { s.want[i] = 3; return; } if (t < s.think[i]) return;
        const bool tb = t < s.blockUntil[o], ts = t < s.stagUntil[o], tc = s.casting[o]; const auto cap = [](float v) { return v > 0.6f ? 0.6f : v; }; int act = aSwing;
        if ((p.flags & kShield) && (tc || tb) && s.sp[i] >= 20.0f && Luck(c.seed, t, c.k, uBash) < cap(0.18f * p.bash)) act = aBash;
        else if (s.sp[i] >= p.powCost && Luck(c.seed, t, c.k, uPower) < cap(0.12f * p.off * (tb ? 1.5f * p.powBlock : 1.0f) * (ts ? 1.3f * p.powStag : 1.0f))) act = aPower;
        const float dur = act == aBash ? 0.9f : act == aPower ? p.powerSec : p.swingSec, hf = act == aBash ? 0.35f : act == aPower ? 0.55f : 0.45f; if (act == aPower) { s.sp[i] = (std::max)(0.0f, s.sp[i] - p.powCost); s.spAt[i] = t + Tk(c.T.r.delaySp + dur); } if (act == aBash) s.sp[i] = (std::max)(0.0f, s.sp[i] - 20.0f);
        s.act[i] = static_cast<u8>(act); s.actTo[i] = s.target[i]; s.hitAt[i] = t + Tk(dur * hf); s.actEnd[i] = t + Tk(dur); s.swungAt[i] = t; rest(1.0f); (void)q;
        if (!(p.flags & kFollower) && !(p.flags & kPlayer) && Luck(c.seed, t, c.k, uFall) < (p.fallback > 0.9f ? 0.9f : p.fallback)) s.backUntil[i] = s.actEnd[i] + Tk(RU(c, uFallFor, 0.5f, 1.5f));
    }
    // ── STAGE 8, plan: the next corner of his way. The walk table is walked down triangle by triangle and the funnel is pulled through its edges ──
    // out: the corner and a triangle it stands on. false = no way.
    MFO_HD inline bool Corner(const PlaceK& p, int from, float px, float py, int to, float gx, float gy, float inset, float& ox, float& oy, int& ot, bool hop = false) {
        const EQ::ViewK& v = p.v; int cur = from, last = -1, lt = from, rt = from; float lx = 0, ly = 0, rx = 0, ry = 0; bool open = false; using EQ::q::Cross2;
        const auto take = [&](float x, float y, int t) { if ((x - px) * (x - px) + (y - py) * (y - py) < 36.0f) { open = false; return false; } ox = x; oy = y; ot = t; return true; };   // a corner he stands on is behind him
        for (int it = 0; it < 512; ++it) {
            if (cur == to) { if (open) { if (Cross2(lx - px, ly - py, gx - px, gy - py) > 0.0f) { if (take(lx, ly, lt)) return true; } else if (Cross2(rx - px, ry - py, gx - px, gy - py) < 0.0f && take(rx, ry, rt)) return true; } ox = gx; oy = gy; ot = to; return true; }
            int bk = -1; float bd = 1e30f; if (hop) { const u64 at = static_cast<u64>(to) * static_cast<u64>(p.n) + static_cast<u64>(cur); bk = static_cast<int>((p.hop[at >> 4] >> ((at & 15u) * 2u)) & 3u); if (bk == 3) return false; } else for (int k = 0; k < 3; ++k) { const int n = p.nb[3 * cur + k]; if (n < 0 || n == last) continue; const u16 D = p.dist[static_cast<u64>(n) * static_cast<u64>(p.n) + static_cast<u64>(to)]; if (D == 0xffff) continue; const float d = p.step[3 * cur + k] + static_cast<float>(D) * p.unit; if (d < bd) { bd = d; bk = k; } }
            if (bk < 0) return false; const EQ::Tri& T = v.tris[cur]; const EQ::Vec3& a = v.verts[T.v[bk]]; const EQ::Vec3& b = v.verts[T.v[(bk + 1) % 3]]; float ax = a.x, ay = a.y, cx = b.x, cy = b.y; const float ex = cx - ax, ey = cy - ay, el = (std::max)(1e-3f, K::Hypot(ex, ey)), in = K::Min(inset, 0.5f * el) / el; ax += ex * in; ay += ey * in; cx -= ex * in; cy -= ey * in;
            const float* m = p.cen + 3 * cur; if (Cross2(ax - m[0], ay - m[1], cx - m[0], cy - m[1]) < 0.0f) { const float tx = ax, ty = ay; ax = cx; ay = cy; cx = tx; cy = ty; }   // seen from inside: a = the right end, c = the left
            const int next = p.nb[3 * cur + bk];
            if (open) { if (Cross2(lx - px, ly - py, ax - px, ay - py) > 0.0f) { if (take(lx, ly, lt)) return true; } else if (Cross2(rx - px, ry - py, cx - px, cy - py) < 0.0f && take(rx, ry, rt)) return true; }
            if (!open) { rx = ax; ry = ay; lx = cx; ly = cy; lt = rt = next; open = true; }
            else { if (Cross2(rx - px, ry - py, ax - px, ay - py) >= 0.0f) { rx = ax; ry = ay; rt = next; } if (Cross2(lx - px, ly - py, cx - px, cy - py) <= 0.0f) { lx = cx; ly = cy; lt = next; } }
            last = cur; cur = next;
        }
        return false;
    }
    MFO_HD inline float RouteLen(const PlaceK& p, int a, float x, float y, int b, float X, float Y, float inset, bool hop = false) { float L = 0.0f; for (int q = 0; q < 64; ++q) { float ox, oy; int ot; if (!Corner(p, a, x, y, b, X, Y, inset, ox, oy, ot, hop)) return -1.0f; L += K::Hypot(ox - x, oy - y); if (ox == X && oy == Y) return L; x = ox; y = oy; a = ot; } return -1.0f; }
    inline constexpr float kDirX[16] = { 1.0f, 0.92388f, 0.707107f, 0.382683f, 0.0f, -0.382683f, -0.707107f, -0.92388f, -1.0f, -0.92388f, -0.707107f, -0.382683f, 0.0f, 0.382683f, 0.707107f, 0.92388f };   // cos of k * 22.5 degrees; sin = twelve further on
    MFO_HD inline ExitF ExitOf(const PlaceK& p, int t, int a) { const float* m = p.cen + 3 * t; const EQ::Walk w = WalkFlat(p, t, { m[0], m[1], m[2] }, { m[0] + kDirX[a] * 320.0f, m[1] + kDirX[(a + 12) & 15] * 320.0f, m[2] }, EQ::Walker{}); return { static_cast<u16>(K::Hypot(w.end.x - m[0], w.end.y - m[1]) * 100.0f), static_cast<u16>(w.tri) }; }
    MFO_HD inline bool AwayPick(const Ctx& c, float fx, float fy, int keep, float& ox, float& oy) {   // EnvAwayPick: nine walks fanned away from what he leaves
        const State& s = c.s; const int i = c.i; const PlaceK& pl = PlaceOf(c); const bool table = (OptOf(c.T) & oExit) && !(c.p.flags & kLargeBody); const float base0 = K::Atan2(s.y[i] - fy, s.x[i] - fx); const int dir = static_cast<int>(K::Floor(base0 / 0.392699f + 0.5f)); const float base = base0, now0 = K::Hypot(s.x[i] - fx, s.y[i] - fy); float best = now0 + 40.0f; bool have = false, seenOne = false;
        if (table) { const ExitF* E = pl.exit + 16 * s.tri[i]; const float* m = pl.cen + 3 * s.tri[i];   // the fan is read, not walked: from his triangle's middle, in sixteen fixed directions
            for (int q = 0; q < 9; ++q) { const int a = (dir + ((q + 1) / 2) * ((q & 1) ? 1 : -1)) & 15; const float r = static_cast<float>(E[a].dist) * 0.01f, ex = m[0] + kDirX[a] * r, ey = m[1] + kDirX[(a + 12) & 15] * r, d = K::Hypot(ex - fx, ey - fy); if (d <= now0 + 40.0f) continue; const bool seen = keep >= 0 && SightOf(pl, E[a].tri, s.tri[keep]) != 0; if ((seen && !seenOne) || (seen == seenOne && d > best + 1.0f)) { best = d; ox = ex; oy = ey; have = true; seenOne = seen; } }
            return have; }
        for (int q = 0; q < 9; ++q) { const float a = base + static_cast<float>(((q + 1) / 2) * ((q & 1) ? 1 : -1)) * 0.3927f; const EQ::Walk w = WalkOf(c, s.tri[i], { s.x[i], s.y[i], s.z[i] }, { s.x[i] + K::Cos(a) * 320.0f, s.y[i] + K::Sin(a) * 320.0f, s.z[i] }, EQ::Walker{}); const float d = K::Hypot(w.end.x - fx, w.end.y - fy); if (d <= now0 + 40.0f) continue;
            bool seen = false; if (keep >= 0) { int a2 = 2; if (OptOf(c.T) & oSightTable) a2 = SightOf(PlaceOf(c), w.tri, s.tri[keep]); seen = a2 == 2 ? SeesFrom(c, { w.end.x, w.end.y, w.end.z + kEye }, s.x[keep], s.y[keep], s.z[keep]) : a2 == 1; }
            if ((seen && !seenOne) || (seen == seenOne && d > best + 1.0f)) { best = d; ox = w.end.x; oy = w.end.y; have = true; seenOne = seen; } }
        return have; }
    MFO_HD inline int PlanDue(const Ctx& c) {   // 0 no, 1 a corner toward his target, 2 a place away
        const State& s = c.s; const int i = c.i, m = s.want[i]; if (m < 2) return 0; if (s.planFor[i] != m) return m == 3 ? 1 : 2; const float dx = s.wx[i] - s.x[i], dy = s.wy[i] - s.y[i]; const bool there = dx * dx + dy * dy < 36.0f;
        return !(there || c.t >= s.planAt[i]) ? 0 : m == 3 ? 1 : 2; }
    MFO_HD inline void PlanWalk(const Ctx& c) { const State& s = c.s; const int i = c.i, o = s.Id(c.w, s.target[i]); float x = s.x[i], y = s.y[i]; int t = 0; if (!Corner(PlaceOf(c), s.tri[i], s.x[i], s.y[i], s.tri[o], s.x[o], s.y[o], c.p.radius, x, y, t, OptOf(c.T) & oHop)) { x = s.x[i]; y = s.y[i]; } s.wx[i] = x; s.wy[i] = y; s.planAt[i] = c.t + 8; s.planFor[i] = s.want[i]; }   // repathSec 0.25
    MFO_HD inline void PlanAway(const Ctx& c) { const State& s = c.s; const int i = c.i, k = s.want[i] == 2 ? static_cast<int>(s.gx[i]) : s.target[i], o = s.Id(c.w, k); float x = s.x[i], y = s.y[i]; if (!AwayPick(c, s.x[o], s.y[o], s.want[i] == 4 ? o : -1, x, y)) { x = s.x[i]; y = s.y[i]; } s.wx[i] = x; s.wy[i] = y; s.planAt[i] = c.t + (s.want[i] == 4 ? Tk(2.0f) : Tk(0.5f)); s.planFor[i] = s.want[i]; }
    // ── STAGE 9, step: one step toward the corner, along the wall that stops him, round the body in his way (EnvTryStep) ──
    MFO_HD inline int HitsBody(const Ctx& c, float px, float py, float pz) {
        const State& s = c.s; const int i = c.i, nb = s.nb[c.w]; for (int k = 0; k < nb; ++k) { const int o = s.Id(c.w, k); if (o == i || !Up(s, o) || K::Abs(s.z[o] - pz) > 100.0f) continue; const SpecR& q = c.T.specs[s.spec[o]]; if ((q.flags & kParty) == (c.p.flags & kParty) && c.t < s.passUntil[i]) continue;
            const float rr = c.p.radius + q.radius, ax = px - s.x[o], ay = py - s.y[o], dn = ax * ax + ay * ay; if (dn >= rr * rr) continue; const float bx = s.x[i] - s.x[o], by = s.y[i] - s.y[o]; if (K::Sqrt(dn) < K::Sqrt(bx * bx + by * by) - 1e-3f) return o; } return -1; }
    // The straight walk of ONE step. On the card most steps end in the triangle they began in: the plane's height is all there is to read.
    MFO_HD inline EQ::Walk StepLine(const Ctx& c, const EQ::ViewK& v, int tri, const EQ::Vec3& a, const EQ::Vec3& b, const EQ::Walker& who) {
        if (OptOf(c.T) & oStep) { const EQ::Tri& T = v.tris[tri]; const EQ::Vec3 &p = v.verts[T.v[0]], &q = v.verts[T.v[1]], &r = v.verts[T.v[2]]; const float s0 = EQ::q::Cross2(q.x - p.x, q.y - p.y, b.x - p.x, b.y - p.y), s1 = EQ::q::Cross2(r.x - q.x, r.y - q.y, b.x - q.x, b.y - q.y), s2 = EQ::q::Cross2(p.x - r.x, p.y - r.y, b.x - r.x, b.y - r.y);
            if ((s0 >= 0.0f && s1 >= 0.0f && s2 >= 0.0f) || (s0 <= 0.0f && s1 <= 0.0f && s2 <= 0.0f)) { EQ::Walk w; w.reached = true; w.tri = tri; w.end = { b.x, b.y, EQ::q::PlaneZ(p, q, r, b.x, b.y) }; return w; } }
        return WalkOf(c, tri, a, b, who); }
    MFO_HD inline void Step(const Ctx& c) {
        const State& s = c.s; const int i = c.i; s.nx[i] = s.x[i]; s.ny[i] = s.y[i]; s.nz[i] = s.z[i]; s.ntri[i] = s.tri[i]; const int m = s.want[i]; if (m < 2) return;
        const float step = c.p.run * (m == 4 ? 0.55f : 1.0f) * kDt, dx = s.wx[i] - s.x[i], dy = s.wy[i] - s.y[i], d = K::Hypot(dx, dy); if (d < 1e-3f) return; const EQ::ViewK& v = PlaceOf(c).v; EQ::Walker who; who.radius = c.p.radius; who.large = c.p.flags & kLargeBody;
        const float kk = K::Min(step, d) / d; const EQ::Vec3 from{ s.x[i], s.y[i], s.z[i] }, to{ from.x + dx * kk, from.y + dy * kk, from.z }; EQ::Walk w = StepLine(c, v, s.tri[i], from, to, who);
        if (!w.reached && w.hitEdge >= 0) { const EQ::Tri& h = v.tris[w.hitTri]; const EQ::Vec3& a = v.verts[h.v[w.hitEdge]]; const EQ::Vec3& b = v.verts[h.v[(w.hitEdge + 1) % 3]]; const float ex = b.x - a.x, ey = b.y - a.y, el = K::Hypot(ex, ey); if (el > 1e-3f) { const float pr = ((to.x - w.end.x) * ex + (to.y - w.end.y) * ey) / el; if (K::Abs(pr) > 0.5f) { const EQ::Walk w2 = WalkOf(c, w.tri, w.end, { w.end.x + ex / el * pr, w.end.y + ey / el * pr, w.end.z }, who); w.end = w2.end; w.tri = w2.tri; } } }
        const int o = HitsBody(c, w.end.x, w.end.y, w.end.z);
        if (o >= 0) { float tx = -(s.y[o] - from.y), ty = s.x[o] - from.x; const float tl = (std::max)(1e-3f, K::Hypot(tx, ty)); tx /= tl; ty /= tl; if (tx * dx + ty * dy < 0.0f) { tx = -tx; ty = -ty; } const float sl = K::Min(step, d); const EQ::Walk w3 = StepLine(c, v, s.tri[i], from, { from.x + tx * sl, from.y + ty * sl, from.z }, who);
            if (K::Hypot(w3.end.x - from.x, w3.end.y - from.y) > 0.5f * sl && HitsBody(c, w3.end.x, w3.end.y, w3.end.z) < 0) w = w3;
            else { const bool friendly = (c.T.specs[s.spec[o]].flags & kParty) == (c.p.flags & kParty); if (friendly && c.t - s.movedAt[o] <= 9) { s.blockSince[i] = -1; return; } if (s.blockSince[i] < 0) s.blockSince[i] = c.t; if (friendly && c.t - s.blockSince[i] >= 18) { s.passUntil[i] = c.t + kHz; s.blockSince[i] = -1; } return; } }
        if (K::Hypot(w.end.x - from.x, w.end.y - from.y) < 1e-4f) return; s.blockSince[i] = -1; s.nx[i] = w.end.x; s.ny[i] = w.end.y; s.nz[i] = w.end.z; s.ntri[i] = w.tri;
    }
    // ── STAGE 10, commit: everyone moves at once; the guard a swing at him may raise (StartSwing's last lines) ──
    MFO_HD inline void Commit(const Ctx& c) {
        const State& s = c.s; const int i = c.i; if (!(s.flags[i] & bAlive)) return; if (s.nx[i] != s.x[i] || s.ny[i] != s.y[i]) { s.movedAt[i] = c.t; s.x[i] = s.nx[i]; s.y[i] = s.ny[i]; s.z[i] = s.nz[i]; s.tri[i] = s.ntri[i]; }
        if (!Up(s, i) || Busy(c) || !(c.p.flags & kHasStyle) || !(c.p.flags & (kShield | kHasMelee)) || (c.p.flags & (kCaster | kBowFirst)) || s.target[i] < 0) return;
        const int o = s.Id(c.w, s.target[i]); if (s.swungAt[o] != c.t || s.actTo[o] != c.k || s.act[o] == aBash || !Up(s, o)) return; float q = 0.20f * c.p.def + ((c.p.flags & kShield) ? 0.25f : 0.0f); if (Luck(c.seed, c.t, c.k, uGuard) < K::Min(q, 0.75f)) { s.act[i] = aBlock; s.blockUntil[i] = s.actEnd[i] = s.hitAt[o] + Tk(0.15f); s.hitAt[i] = kNever; } }
    // ── STAGE 11, the world's end and the next fight in its place ── looked at every eighth tick (the list of the living is made on the next one)
    MFO_HD inline void Begin(const State& s, const Tables& T, int w, int f, int t) {
        const FightR& F = T.fights[f % T.nFights]; s.fight[w] = f % T.nFights; s.nb[w] = F.bodies; s.t0[w] = t; s.seed[w] = Mix(static_cast<u32>(f) * 0x9E3779B9u + T.salt); s.evMask[w] = 0; const int n = s.worlds * kB;
        for (int k = 0; k < kB; ++k) { const int i = s.Id(w, k); s.flags[i] = 0; s.want[i] = 0; s.planFor[i] = 0; s.act[i] = aNone; for (int e = 0; e < kEv; ++e) s.ev[e * n + i].type = 0; for (int e = 0; e < kShots; ++e) s.shots[e * n + i].at = 0; for (int e = 0; e < kFx; ++e) s.fx[e * n + i].until = 0; for (int e = 0; e < kSpells; ++e) s.ready[e * n + i] = 0;
            if (k >= F.bodies) continue; const BodyR& b = T.bodies[F.body0 + k]; const SpecR& p = T.specs[b.spec]; s.flags[i] = bAlive; s.spec[i] = b.spec; s.x[i] = s.nx[i] = b.x; s.y[i] = s.ny[i] = b.y; s.z[i] = s.nz[i] = b.z; s.tri[i] = s.ntri[i] = b.tri; s.hp[i] = p.hpMax; s.mp[i] = p.mpMax; s.sp[i] = p.spMax; s.poise[i] = p.poiseMax; s.potions[i] = static_cast<u8>(b.potions);
            s.hitAt[i] = kNever; s.actEnd[i] = s.stagUntil[i] = s.blockUntil[i] = s.fleeUntil[i] = s.backUntil[i] = s.retargetAt[i] = s.downUntil[i] = s.hpAt[i] = s.mpAt[i] = s.spAt[i] = s.planAt[i] = s.passUntil[i] = 0; s.movedAt[i] = -100; s.swungAt[i] = -100; s.sightSince[i] = s.blockSince[i] = -1; s.think[i] = t + Tk(0.5f * Luck(s.seed[w], t, k, uThink)); s.target[i] = s.lastAtk[i] = s.actTo[i] = -1; s.actSpell[i] = -1; s.wx[i] = b.x; s.wy[i] = b.y; s.gx[i] = 0; s.seeX[i] = 1e30f; s.seeY[i] = 0; }
    }
    MFO_HD inline int Verdict(const State& s, const Tables& T, int w, int t) {   // 0 goes on, 1 won, 2 lost, 3 out of time
        bool foe = false, player = false, party = false; for (int k = 0; k < s.nb[w]; ++k) { const int i = s.Id(w, k); if (!(s.flags[i] & bAlive)) continue; const u32 f = T.specs[s.spec[i]].flags; if (!(f & kParty)) foe = true; else { if (f & kPlayer) player = true; if (!(s.flags[i] & bDowned)) party = true; } }
        return !foe ? 1 : (!player || !party) ? 2 : t - s.t0[w] >= T.maxTicks ? 3 : 0; }
    MFO_HD inline void End(const State& s, const Tables& T, int w, int t, Stat* sum, int* seq) {   // seq: per world, the number of its next fight
        s.evMask[w] = 0; if ((t & 7) != 7) return; const int v = Verdict(s, T, w, t); if (!v) return; Stat& o = sum[w]; ++o.fights; o.won += v == 1; o.lost += v == 2; o.timeout += v == 3; o.ticks += static_cast<u64>(t - s.t0[w]);
        for (int k = 0; k < s.nb[w]; ++k) { Stat& b = s.stat[s.Id(w, k)]; o.foesDown += b.foesDown; o.partyDowns += b.partyDowns; o.dmgToFoes += b.dmgToFoes; o.dmgToParty += b.dmgToParty; b = Stat{}; }
        const int f = seq[w]; seq[w] += s.worlds; Begin(s, T, w, f, t + 1); }

    // A movement window's member as a pass over the place: every triangle he can walk to inside the leash, scored by his way there, his distance from the foe and whether the foe can see
    // it, the best eight kept. No flood, no point list, no sort: the walk table's row IS the flood. Returns a digest of the eight.
    MFO_HD inline float SpotScan(const PlaceK& p, int a, int b, float leash) {
        float bs[8]; int bt[8]; for (int k = 0; k < 8; ++k) { bs[k] = -1e30f; bt[k] = -1; } const u16* D = p.dist + static_cast<u64>(a) * static_cast<u64>(p.n); const u32 far = static_cast<u32>(leash / p.unit); const float fx = p.cen[3 * b], fy = p.cen[3 * b + 1]; float worst = -1e30f; int at = 0;
        for (int t = 0; t < p.n; ++t) { const u32 d = D[t]; if (d > far) continue; const float r = K::Hypot(p.cen[3 * t] - fx, p.cen[3 * t + 1] - fy), v = -0.5f * static_cast<float>(d) * p.unit - K::Abs(r - 600.0f) + (SightOf(p, t, b) == 0 ? 200.0f : 0.0f); if (v <= worst) continue;
            bs[at] = v; bt[at] = t; at = 0; worst = bs[0]; for (int k = 1; k < 8; ++k) if (bs[k] < worst) { worst = bs[k]; at = k; } }
        float o = 0.0f; for (int k = 0; k < 8; ++k) if (bt[k] >= 0) o += static_cast<float>(bt[k]); return o; }

    enum Stage { gUpkeep, gResolve, gLand, gGather, gSense, gAsk, gRay, gBrain, gPlan, gAway, gStep, gCommit, gEnd, gCount };
    inline constexpr const char* kStageName[gCount] = { "upkeep", "resolve", "land", "gather", "sense", "ask", "ray", "brain", "plan", "away", "step", "commit", "end" };

    // The columns, cut from one block: bytes of a state of `worlds` worlds, or its pointers.
    template <class F> void Columns(State& s, F&& take) {
        const std::size_t n = static_cast<std::size_t>(s.worlds) * kB, w = static_cast<std::size_t>(s.worlds);
        for (float** p : { &s.x, &s.y, &s.z, &s.nx, &s.ny, &s.nz, &s.hp, &s.mp, &s.sp, &s.poise, &s.wx, &s.wy, &s.gx, &s.gy, &s.seeX, &s.seeY }) take(*p, n);
        for (i32** p : { &s.tri, &s.ntri, &s.spec, &s.hitAt, &s.actEnd, &s.think, &s.stagUntil, &s.blockUntil, &s.fleeUntil, &s.backUntil, &s.retargetAt, &s.downUntil, &s.hpAt, &s.mpAt, &s.spAt, &s.planAt, &s.sightSince, &s.movedAt, &s.blockSince, &s.passUntil, &s.swungAt }) take(*p, n);
        take(s.ready, n * kSpells); take(s.fx, n * kFx); take(s.shots, n * kShots); take(s.ev, n * kEv); for (u8** p : { &s.flags, &s.act, &s.planFor, &s.potions, &s.want, &s.casting }) take(*p, n); for (i8** p : { &s.target, &s.actTo, &s.actSpell, &s.lastAtk }) take(*p, n); take(s.fxSrc, n * 2);
        take(s.fight, w); take(s.nb, w); take(s.t0, w); take(s.evMask, w); take(s.seed, w); take(s.stat, n);
    }
}
