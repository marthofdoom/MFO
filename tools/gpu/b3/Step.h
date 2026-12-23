#pragma once
// tools/gpu/b3/Step.h -- the parts of StepWorld that slice W0 left out, as batch stages: the records the sim's recorder writes (StepRec.h) and the dense text the
// card and the host run (step_dev.hip, step.cpp). One item = one call of the sim's own function: what it read, what it answered.
//   BODY    the body loop's upkeep: pools and lasting effects, the timers, the claim releases, flags, a drop landing (World.h StepWorld's body loop, Regen, WantsDarkNow, Busy, EnvStep)
//   CHOOSE  what a free body does: Brain, and Feet for a busy follower, with PickTarget, SightWalk, BackOff, LeashTurn, SlotPoint, HandRange, LofBlocker, BrainCast
//   TALLY   the tallies that integrate over time, whole (StepWorld's tail, PlaystyleTally, ContactOpener, PushPositions, EnvStep's hold-unreachable)
//   BURST   SampleBursts' read of one body, on the sim's own rings
// Times are seconds from now (<= 0 = past). A draw is a hash of (item, count) crossed with what the sim drew there, so its cost is paid and its value is the sim's.
// Left out of the text and flagged `other`: a dragon taking off or landing, a drawn staff's shot, a walk under a strict order (the movement part).
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KEstimate.h"
#include <cstdint>
#include <algorithm>

namespace B3S {
    namespace K = ::K; using u8 = std::uint8_t; using u16 = std::uint16_t; using u32 = std::uint32_t; using u64 = std::uint64_t; using i32 = std::int32_t; using i64 = std::int64_t; using i8 = std::int8_t;
    inline constexpr int kRows = 24, kFx = 12, kU = 24; inline constexpr float kDt = 1.0f / 30.0f;
    enum ActK : u8 { aNone, aSwing, aPower, aBash, aShoot, aCast, aDrink, aSwap, aTaunt, aBlock, aOther = 99 };   // the sim's Act, same order
    enum Drawn : u8 { dNone, dMelee, dBow, dStaff, dSilver };
    // a body as the others see it. avert: his weight in a foe's selection; guard: the chance he raises a guard at a swing (0 = he cannot now)
    enum RowBit : u32 { rUp = 1, rParty = 2, rFoe = 4, rPlayer = 8, rSummon = 16, rRanged = 32, rCaster = 64, rAir = 128, rOut = 256, rGroup = 512, rFlee = 1024, rDnd = 2048, rBlk = 4096, rStag = 8192, rWind = 16384, rPerch = 32768, rAlive = 65536, rCtl = 131072, rCtrl = 262144 };
    struct Row { float x = 0, y = 0, z = 0, hp = 0, hpMax = 1, avert = 0, guard = 0; u32 id = 0, tgt = 0, bits = 0; };
    MFO_HD inline float DistR(const Row& a, const Row& b) { const float dx = a.x - b.x, dy = a.y - b.y; if (a.z == 0.0f && b.z == 0.0f) return K::Hypot(dx, dy); const float dz = a.z - b.z; return K::Sqrt(dx * dx + dy * dy + dz * dz); }
    MFO_HD inline float H2(float a, float b) { return K::Hypot(a, b); } MFO_HD inline float H3(float a, float b, float c) { return K::Sqrt(a * a + b * b + c * c); }
    MFO_HD inline float Mn(float a, float b) { return b < a ? b : a; } MFO_HD inline float Mx(float a, float b) { return a < b ? b : a; } MFO_HD inline float Cl(float v, float lo, float hi) { return v < lo ? lo : hi < v ? hi : v; }
    MFO_HD inline u32 Hash32(u32 a, u32 b) { u32 h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u; h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; return h ^ h >> 15; }

    // ── BODY ──
    struct FxR { float v = 0, until = 0; i8 kind = 0, av = -1, buff = -1, pad = 0; u32 src = 0; };
    enum BodyBit : u32 { bDowned = 1, bSummonB = 2, bAir = 4, bCtl = 8, bCtrlLive = 16, bAttacked = 32, bFoeB = 64, bParal = 128, bFleeing = 256, bBlocking = 512, bTaunted = 1024, bCast = 2048, bIaus = 4096, bStarted = 8192, bHealAct = 16384, bOffAct = 32768, bOcc = 65536, bSelfTgt = 1 << 17,
        bCalmed = 1 << 18, bSneaky = 1 << 19, bStream = 1 << 20, bStreamHolds = 1 << 21, bRun15 = 1 << 22, bDeliv = 1 << 23, bBlockAct = 1 << 24, bFeetAct = 1 << 25, bSneaking = 1 << 26, bCloak = 1 << 27, bUpB = 1 << 28, bDark = 1 << 29, bPlayerB = 1 << 30 };
    struct BodyIn { float hp, hpMax, mp, mpMax, sp, spMax, poise, poiseMax, recent, hpR, mpR, spR;     // *R: what the pool gains a tick, unboosted
        float down, air, ctrl, flee, retreat, block, taunt, regen[3], stag, hit, end, claim, occ, recipHp, recipMax; i32 row0, n, me; u32 bits, sees, buffs, target;
        i32 nFx; FxR fx[kFx];
        // his state later in the tick, at the brain loop and at the mesh step
        float lEnd, lStag, lCtrl, lDown, lReDraw, lStand, lCloak, lStream; u32 late; float drop, dropX, dropY, dropZ, px, py, pz; i32 dropTri, tri; };
    enum BodyEv : u32 { eDown = 1, eExpired = 2, eEscaped = 4, eHealFree = 8, eOccFree = 16, eStart = 32, eResolve = 64, eGone = 128, eDark = 256, eSneak = 512, eBusy = 1024, eFace = 2048, eFeet = 4096, eGot = 8192 };
    struct BodyOut { float hp, hpMax, mp, mpMax, sp, spMax, poise, recent, armor, regen0; u32 bits, ev, buffs, attacker; i32 nFx; FxR fx[kFx]; float x, y, z; i32 tri; };
    struct Par { float delayHp, delaySp, bleedout, poiseTick, rangedMin, rangedDist, holdMinDist, holdAbsMin, occLim, sightDwell, backOut, blockLapse; i32 calmBreaks, pointBlank, foeStyles, stance, sidestep, sideStep, c8, dnd, mixPartial, lof, chase; float gw, mw, bw; };

    MFO_HD inline void Body(const BodyIn& q, const Row* W, const Par& P, BodyOut& o, bool plant) {
        float hp = q.hp, hpMax = q.hpMax, mp = q.mp, mpMax = q.mpMax, sp = q.sp, spMax = q.spMax, poise = q.poise, recent = q.recent, armor = 0, regen0 = q.regen[0], ctrl = q.ctrl; u32 b = q.bits, ev = 0, buffs = q.buffs, att = 0; int n = q.nFx;
        const auto fin = [&] { o.hp = hp; o.hpMax = hpMax; o.mp = mp; o.mpMax = mpMax; o.sp = sp; o.spMax = spMax; o.poise = poise; o.recent = recent; o.armor = armor; o.regen0 = regen0; o.bits = b; o.buffs = buffs; o.attacker = att; o.nFx = n;
            // later in the tick
            const u32 l = q.late; const bool up = l & bUpB, sneak = (l & bSneaky) && (l & bCtl) ? up && q.lStand <= 0.0f : static_cast<bool>(l & bSneaking);
            if (sneak || q.lCloak > 0.0f || ((l & bCtl) && (l & bRun15))) ev |= eDark; if (sneak) ev |= eSneak;
            if (up) { if (q.lEnd > 0.0f || q.lStag > 0.0f || q.lCtrl > 0.0f || q.lDown > 0.0f || (l & bStreamHolds) || q.lReDraw > 0.0f) { ev |= eBusy; if ((l & bBlockAct) && q.lStream > 0.0f) ev |= eFace; if ((l & bCtl) && ((q.lEnd > 0.0f && (l & bFeetAct)) || (l & bStream) || q.lReDraw > 0.0f) && !(q.lStag > 0.0f) && !(q.lCtrl > 0.0f)) ev |= eFeet; } }
            o.x = q.px; o.y = q.py; o.z = q.pz; o.tri = q.tri; if (q.dropTri >= 0 && q.drop <= 0.0f) { o.x = q.dropX; o.y = q.dropY; o.z = q.dropZ; o.tri = q.dropTri; } o.ev = ev; };
        for (int i = 0; i < n; ++i) o.fx[i] = q.fx[i];
        if (b & bDowned) { if (q.down <= 0.0f) { b &= ~bDowned; hp = Mx(hp, P.bleedout * hpMax); ev |= eGot; } fin(); return; }
        if ((b & bSummonB) && q.air < 0.0f) { ev |= eExpired; fin(); return; }   // air: his bound, already as a wait (0 = none)
        // Regen: the rates first, then every effect once
        float rm0 = 1.0f, rm1 = 1.0f, rm2 = 1.0f; for (int i = 0; i < n; ++i) { const FxR& e = o.fx[i]; if (e.kind == 8 && e.until > 0.0f) { const float a = e.v / 100.0f; if (e.av == 0) rm0 += a; else if (e.av == 1) rm1 += a; else if (e.av == 2) rm2 += a; } }
        if (q.regen[0] <= 0.0f) hp = Mn(hpMax, hp + q.hpR * rm0); if (q.regen[1] <= 0.0f) mp = Mn(mpMax, mp + q.mpR * rm1); if (q.regen[2] <= 0.0f) sp = Mn(spMax, sp + q.spR * rm2);
        if (q.poiseMax > 0.0f && q.stag <= 0.0f) poise = Mn(q.poiseMax, poise + q.poiseMax * P.poiseTick); recent *= 1.0f - kDt / 2.0f;
        for (int i = 0; i < n;) { const FxR e = o.fx[i];
            if (e.until <= 0.0f) { if (e.kind == 6) { if (e.av == 0) { hpMax -= e.v; hp = Mn(hp, hpMax); } else if (e.av == 1) { mpMax -= e.v; mp = Mn(mp, mpMax); } else { spMax -= e.v; sp = Mn(sp, spMax); } }
                if (e.buff >= 0 && (b & bCtl)) { bool still = false; for (int j = 0; j < n; ++j) still = still || (j != i && o.fx[j].buff == e.buff && o.fx[j].until > 0.0f); buffs = still ? buffs | 1u << e.buff : buffs & ~(1u << e.buff); }
                --n; o.fx[i] = o.fx[n]; continue; }
            if (e.kind == 0) { const float dmg = e.v * kDt; if (dmg > 0.0f && !(ev & eDown)) { if (e.src) { att = e.src; bool pty = false; if (P.calmBreaks && (b & bCalmed)) for (int k = 0; k < q.n; ++k) pty = pty || (W[q.row0 + k].id == e.src && (W[q.row0 + k].bits & rParty)); if (pty && ctrl > 0.0f) { ctrl = 0.0f; b &= ~bCalmed; } } hp -= dmg; recent += dmg; regen0 = P.delayHp; if (hp <= 0.0f) { ev |= eDown; hp = 0.0f; } } }
            else if (e.kind == 1) { if (!(ev & eDown) && e.v > 0.0f) hp += Mn(hpMax - hp, e.v * kDt); } else if (e.kind == 4) mp = Mn(mpMax, mp + e.v * kDt); else if (e.kind == 5) sp = Mn(spMax, sp + e.v * kDt); else if (e.kind == 2) armor = Mx(armor, e.v); ++i; }
        if (ev & eDown) { fin(); return; }
        if ((b & bDeliv) && (b & bCtl) && !(b & bCtrlLive)) { if ((b & bAttacked) || att) b |= bCtrlLive; else { const Row me = W[q.row0 + q.me]; for (int k = 0; k < q.n; ++k) { const Row& r = W[q.row0 + k]; if ((q.sees >> k & 1u) && (r.bits & rFoe) && (r.bits & rUp) && DistR(me, r) < 2000.0f) { b |= bCtrlLive; break; } } } }
        if ((b & bFoeB) && q.flee > 0.0f && DistR(W[q.row0 + q.me], W[q.row0]) > 4096.0f) { ev |= eEscaped; fin(); return; }
        if (ctrl <= 0.0f) b &= ~bParal; if (q.flee <= 0.0f) b = q.retreat > 0.0f ? b | bFleeing : b & ~bFleeing; if (q.block <= 0.0f) b &= ~bBlocking; if (q.taunt <= 0.0f) b &= ~bTaunted;
        bool pending = q.hit > -1e8f; const u32 claim = bCtl | bCast | bIaus;
        if (pending && (b & claim) == claim && (b & bHealAct) && (b & bDeliv) && q.claim > 0.0f && (b & bSelfTgt ? hp >= 0.9995f * hpMax : q.recipMax > 0.0f && q.recipHp >= 0.9995f * q.recipMax)) { pending = false; ev |= eHealFree; }
        if (pending && (b & claim) == claim && !(b & bStarted) && (b & bOffAct) && !(b & bSelfTgt) && P.occLim > 0.0f && (b & bOcc) && -q.occ >= P.occLim) { pending = false; ev |= eOccFree; }
        if (plant) pending = !pending;
        if (pending && P.lof && (b & claim) == claim && !(b & bStarted) && q.claim <= 0.0f && q.stag <= 0.0f && ctrl <= 0.0f) ev |= eStart; if (pending && q.hit <= 0.0f && q.stag <= 0.0f && ctrl <= 0.0f) ev |= eResolve; fin(); }

    // ── CHOOSE ──
    struct St { float off, fallback, strafe, bash, powBlk, powStag, wMagic, wRanged, wMelee; };
    struct Sp { float cost, reach, w, ready, area; u32 bits; };   // bits: 1 heal, 2 offense, 4 touch, 8 heals others, 16 guarded by the line of fire, 32 no spell of his (skipped)
    enum ChBit : u32 { cFeet = 1, cCtl = 2, cDragon = 4, cInAir = 8, cBarred = 16, cOrdered = 32, cMoveFight = 64, cSprint = 128, cNoAppr = 256, cGatePow = 512, cShield = 1024, cMeleeHas = 2048, cRangedHas = 4096, cAnim9 = 8192, cSpells = 16384, cPlayer = 32768, cFoe = 65536, cOwnAi = 1 << 17, cParty = 1 << 18, cSwWalk = 1 << 19, cBacking = 1 << 20,
        cCasterM = 1 << 21, cRangedM = 1 << 22, cSpellsOn = 1 << 23, cStream = 1 << 24, cActCast = 1 << 25, cSneak = 1 << 26, cMeleeOnly = 1 << 27, cBound = 1 << 28, cStaffCh = 1 << 29, cHeld = 1 << 30 };
    struct ChooseIn { i32 row0, n, me, sp0, nSp; u32 bits; float think, flee, retreat, hold, move, strafe, taunt, retarget, air, ground, frenzy, back; float hx, hy, sgx, sgy, goalX, goalY, runX, runY, run, reach, fleeBelow, sp, mp, mpMax, leash, powerShare, shareMax, shareMin, hr, cheapOff, powCost, swing, power, draw, holdB; St st[3];
        i32 atkN, atkP, runPhase, potions; u32 tauntBy, steer, lastAtt, tgt, swFoe; float swSince; u32 sees, clear; u32 u[kU]; u32 key; u64 avKey; i64 avWin; u32 blkFoe[2]; float blkX[2], blkY[2]; u8 act, drawn, pad[2]; };
    enum ChOut : u32 { oMoved = 1, oAway = 2, oFeetHeld = 4, oCaster = 8, oRanged = 16, oSwWalk = 32, oBacking = 64, oFleeing = 128, oMoveDone = 256, oSteerOff = 512, oGuard = 1024, oOrder = 2048 };
    struct ChooseOut { u32 bits = 0, nU = 0, tgt = 0, actTgt = 0, swFoe = 0; float tx = 0, ty = 0, speed = 0, hx = 0, hy = 0, think = 0, flee = 0, retarget = 0, back = 0, strafe = 0, sgx = 0, sgy = 0, end = 0, sp = 0; i32 to = -1, spell = -1; u8 act = 0, pad[3] = {}; };

    MFO_HD inline u64 Mix64(u64 z) { z += 0x9E3779B97F4A7C15ull; z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull; z = (z ^ (z >> 27)) * 0x94D049BB133111EBull; return z ^ (z >> 31); }
    MFO_HD inline float DrawOf(const u32* u, u32 key, u32 i) { const u32 h = Hash32(key, i); return i < static_cast<u32>(kU) ? static_cast<float>((u[i] ^ h) & 0xFFFFFFu) * (1.0f / 16777216.0f) : 0.5f; }

    MFO_HD inline void Choose(const ChooseIn& q, const Row* W0, const Sp* SP, const Par& P, ChooseOut& o, bool plant) {
        const Row* W = W0 + q.row0; const Row x = W[q.me]; u32 nU = 0; const auto un = [&] { return DrawOf(q.u, q.key, nU++); }; const auto ru = [&](float lo, float hi) { return lo + (hi - lo) * un(); };
        const bool ctl = q.bits & cCtl, feet = q.bits & cFeet, party = q.bits & cParty; const u32 mine = party ? static_cast<u32>(rParty) : 0u;
        u32 ob = ((q.bits & cCasterM) ? oCaster : 0) | ((q.bits & cRangedM) ? oRanged : 0) | ((q.bits & cSwWalk) ? oSwWalk : 0) | ((q.bits & cBacking) ? oBacking : 0) | ((x.bits & rFlee) ? oFleeing : 0); u32 tgtId = q.tgt, steer = q.steer, swFoe = q.swFoe; float swSince = q.swSince, hx = q.hx, hy = q.hy, think = q.think, retarget = q.retarget, flee = q.flee, back = q.back, strafe = q.strafe, sgx = q.sgx, sgy = q.sgy, sp = q.sp, endAt = 0, tx = 0, ty = 0, speed = 0, moveU = q.move; int to = -1, spell = -1; u32 actTgt = 0; u8 act = aNone;
        const auto set = [&](u32 b, bool on) { ob = on ? ob | b : ob & ~b; };
        const auto fin = [&] { o.bits = ob; o.nU = nU; o.tgt = tgtId; o.actTgt = actTgt; o.swFoe = swFoe; o.tx = tx; o.ty = ty; o.speed = speed; o.hx = hx; o.hy = hy; o.think = think; o.flee = flee; o.retarget = retarget; o.back = back; o.strafe = strafe; o.sgx = sgx; o.sgy = sgy; o.end = endAt; o.sp = sp; o.to = to; o.spell = spell; o.act = act; };
        const auto find = [&](u32 id) { if (id) for (int k = 0; k < q.n; ++k) if (W[k].id == id) return k; return -1; }; const auto dist = [&](int k) { return DistR(x, W[k]); };
        const auto face = [&](float ax, float ay) { const float dx = ax - x.x, dy = ay - x.y, l = H2(dx, dy); if (l > 1.0f) { hx = dx / l; hy = dy / l; } };
        const auto go = [&](float ax, float ay, float v, bool away, int slot) { const float d = H2(ax - x.x, ay - x.y); if (d < 1e-3f && slot < 0) return; if (x.bits & (rAir | rPerch)) return; if (q.bits & cBound) return; if (q.bits & cSneak) v *= 0.55f; ob |= oMoved; ob &= ~(oAway | oFeetHeld); if (away) ob |= oAway; tx = ax; ty = ay; speed = v; to = slot;
            if (!away && slot >= 0 && ctl && ((ob & (oCaster | oRanged)) || q.drawn == dBow)) for (int i = 0; i < 2; ++i) if (q.blkFoe[i] && q.blkFoe[i] == W[slot].id && H2(x.x - (i ? q.blkX[1] : q.blkX[0]), x.y - (i ? q.blkY[1] : q.blkY[0])) <= P.blockLapse) ob |= oFeetHeld; };
        int si = 0; if (ctl) { si = q.drawn == dMelee || q.drawn == dSilver ? 0 : q.drawn == dBow ? 1 : (q.bits & cSpellsOn) || q.drawn == dStaff ? 2 : 0; if (P.stance && si == 2 && q.drawn == dNone && !(q.cheapOff <= q.mp) && !(q.bits & cStream) && !(q.bits & cActCast)) si = 0; }
        const St st = si == 0 ? q.st[0] : si == 1 ? q.st[1] : q.st[2];
        const auto sightWalk = [&](int k, bool los) { if (swFoe != W[k].id) { swFoe = W[k].id; swSince = 1.0f; ob &= ~(oSwWalk | oBacking); } const bool walk = ob & oSwWalk; if (!los == walk) swSince = 1.0f; else { if (swSince > 0.0f) swSince = 0.0f; if (-swSince >= P.sightDwell) { set(oSwWalk, !los); swSince = 1.0f; } } return static_cast<bool>(ob & oSwWalk); };   // swSince > 0: not set
        const auto backOff = [&](float d, float in, bool los) { if (st.fallback <= 0.05f) { ob &= ~oBacking; return false; } const bool r = (ob & oBacking) ? d < in + P.backOut : (los && d < in); set(oBacking, r); return r; };
        const auto leashTurn = [&](int k) { if (!ctl || !(q.leash > 0.0f) || DistR(x, W[0]) <= q.leash || DistR(W[k], W[0]) <= q.leash) return false; if (DistR(x, W[0]) <= q.leash + 150.0f) return true; go(W[0].x, W[0].y, q.run, false, 0); return true; };
        const auto runMove = [&] { if (H2(q.runX - x.x, q.runY - x.y) > 40.0f) { go(q.runX, q.runY, q.run, false, -1); face(q.runX, q.runY); } };
        const auto lofBlocker = [&](int tg, float area) { const float abx = W[tg].x - x.x, aby = W[tg].y - x.y, abz = W[tg].z - x.z, len2 = abx * abx + aby * aby + abz * abz;
            for (int k = 0; k < q.n; ++k) { const Row& r = W[k]; if (k == q.me || k == tg || (r.bits & rParty) != mine || !(r.bits & rUp)) continue; const float ax = r.x - x.x, ay = r.y - x.y, az = r.z - x.z; if (area > 0.0f && H3(r.x - W[tg].x, r.y - W[tg].y, r.z - W[tg].z) <= area + 64.0f) return k; if (len2 <= 1.0f) { if (H3(ax, ay, az) <= 80.0f) return k; continue; }
                const float t = (ax * abx + ay * aby + az * abz) / len2; if (t < 0.0f || t > 1.0f) continue; if (H3(ax - t * abx, ay - t * aby, az - t * abz) <= 80.0f) return k; } return -1; };
        const auto strafeFrom = [&](int tg, int bl) { if (!P.sidestep || strafe > 0.0f) return; if (!(un() < Cl(2.0f * st.strafe, 0.1f, 1.0f))) { strafe = 0.4f; sgx = x.x; sgy = x.y; return; } const float dx = W[tg].x - x.x, dy = W[tg].y - x.y, l = Mx(1.0f, H2(dx, dy)); float px = -dy / l, py = dx / l;
            if (P.sideStep == 2 ? (W[bl].x - x.x) * px + (W[bl].y - x.y) * py > 0.0f : un() < 0.5f) { px = -px; py = -py; } sgx = x.x + px * 160.0f; sgy = x.y + py * 160.0f; strafe = 0.8f; };
        // the two stand-off walks both Brain and Feet make
        const auto casterFeet = [&](int k, float d, bool los) { float far = 750.0f * 1.4f; if (q.hr > 0.0f) far = Mn(far, q.hr); if (sightWalk(k, los) || d > far) { if (P.c8 && leashTurn(k)) return; go(W[k].x, W[k].y, q.run, false, k); } else if (backOff(d, 320.0f, los)) go(x.x + (x.x - W[k].x), x.y + (x.y - W[k].y), q.run * 0.55f, true, k); };

        if (feet && q.runPhase) { runMove(); fin(); return; }
        if (feet && P.sidestep && strafe > 0.0f) { if (H2(sgx - x.x, sgy - x.y) > 20.0f) go(sgx, sgy, q.run, false, -1); fin(); return; }
        if (!feet) { if ((q.bits & cDragon) && ((q.bits & cInAir) ? q.air <= 0.0f : q.ground <= 0.0f)) { act = aOther; fin(); return; }   // takes off or lands: left out
            if ((q.bits & cPlayer) && q.potions > 0 && x.hp < 0.35f * x.hpMax) { act = aDrink; endAt = 1.0f; fin(); return; } }
        int threat = -1; { float bd = 1e9f; for (int k = 0; k < q.n; ++k) if ((W[k].bits & rUp) && (W[k].bits & rParty) != mine) { const float d = dist(k); if (d < bd) { bd = d; threat = k; } } }
        if (threat < 0) { fin(); return; } const float fx = x.x + (x.x - W[threat].x), fy = x.y + (x.y - W[threat].y);
        if ((!(q.bits & cBarred) && (flee > 0.0f || (!feet && x.hp < q.fleeBelow * x.hpMax && think <= 0.0f))) || q.retreat > 0.0f) { if (!feet && flee <= 0.0f && q.retreat <= 0.0f) { flee = ru(4.0f, 7.0f); ob |= oFleeing; } go(fx, fy, q.run, true, -1); face(fx, fy); fin(); return; }
        if (!feet) { ob &= ~oFleeing;
            if (ctl && q.runPhase == 4) { runMove(); const int k = find(steer ? steer : tgtId); if (!(k >= 0 && (W[k].bits & rUp) && !(W[k].bits & rParty) && think <= 0.0f && (q.drawn == dMelee || q.drawn == dSilver) && dist(k) <= q.reach * 0.9f)) { fin(); return; } }
            else if (ctl && q.runPhase) { runMove(); fin(); return; } }
        if (ctl && q.hold > 0.0f) { fin(); return; }
        if (ctl && moveU > 0.0f) { const float gd = H2(q.goalX - x.x, q.goalY - x.y); bool engaged = false;
            if (q.bits & cMoveFight) { if (gd <= 300.0f) moveU = 0.0f; else if (!feet && (q.drawn == dMelee || q.drawn == dSilver)) for (int k = 0; k < q.n; ++k) if ((W[k].bits & (rFoe | rUp)) == (rFoe | rUp) && dist(k) <= q.reach) { engaged = true; break; } }
            if (moveU > 0.0f && !engaged && gd > 40.0f) { const bool spr = !feet && (q.bits & cSprint) && sp > 5.0f; if (spr) sp -= 8.0f * kDt; go(q.goalX, q.goalY, q.run * (spr ? 1.5f : 1.0f), false, -1); face(q.goalX, q.goalY); if (!(moveU > 0.0f)) ob |= oMoveDone; fin(); return; }
            if (!feet && !engaged) moveU = 0.0f; if (!(moveU > 0.0f)) ob |= oMoveDone; }
        if (ctl && (q.bits & cOrdered)) { ob |= oOrder; fin(); return; }   // the order's own walk: the movement part
        if (!feet && ctl && P.sidestep && strafe > 0.0f && H2(sgx - x.x, sgy - x.y) > 20.0f) { go(sgx, sgy, q.run, false, -1); fin(); return; }
        int tg = find(tgtId); const bool taunted = !feet && q.taunt > 0.0f; bool tauntOn = taunted;
        if (feet) { tg = find(steer ? steer : tgtId); if (tg < 0 || !(W[tg].bits & rUp) || (W[tg].bits & rParty)) { fin(); return; } }
        else { if (taunted) { const int k = find(q.tauntBy); if (k >= 0 && (W[k].bits & rUp)) tg = k; else tauntOn = false; } else if (ctl && steer) { const int k = find(steer); if (k >= 0 && (W[k].bits & rUp) && !(W[k].bits & rParty)) tg = k; else { steer = 0; ob |= oSteerOff; } }
            (void)tauntOn; if (tg >= 0 && (q.bits & cFoe) && !taunted && !(W[tg].bits & rGroup)) tg = -1; if (tg >= 0 && (q.bits & cFoe) && !taunted && P.dnd && (W[tg].bits & rDnd)) retarget = 0.0f;
            if (tg < 0 || !(W[tg].bits & rUp) || ((W[tg].bits & rParty) == mine && q.frenzy <= 0.0f) || (!taunted && !(ctl && steer) && retarget <= 0.0f)) {   // PickTarget
                int best = -1, second = -1; float bs = -1.0f, bs2 = -1.0f; const bool frenzy = q.frenzy > 0.0f;
                for (int k = 0; k < q.n; ++k) { const Row& r = W[k]; if (k == q.me || !(r.bits & rUp) || (!frenzy && (r.bits & rParty) == mine) || ((q.bits & cFoe) && !(r.bits & rGroup))) continue;
                    float s = 1000.0f / (dist(k) + 300.0f); if (r.id == q.lastAtt) s *= 1.8f; if ((q.bits & cFoe) && (r.bits & rPlayer)) s *= 1.25f; if (q.bits & cPlayer) s *= 1.0f + (1.0f - r.hp / Mx(1.0f, r.hpMax)); if ((r.bits & rOut) && (q.bits & cMeleeOnly)) s *= 0.1f; s *= ru(0.85f, 1.15f);
                    if (s > bs) { second = best; bs2 = bs; bs = s; best = k; } else if (s > bs2) { bs2 = s; second = k; } }
                if ((q.bits & cFoe) && best >= 0 && W[best].avert > 0.0f) { bool av = W[best].avert >= 1.0f; if (!av) { const u64 h = Mix64(q.avKey ^ Mix64(static_cast<u64>(x.id) * 0x10001ull + W[best].id) ^ Mix64(static_cast<u64>(q.avWin) + 77u)); av = static_cast<double>(h >> 11) * (1.0 / 9007199254740992.0) < static_cast<double>(W[best].avert); }
                    if (av && second >= 0 && !(W[second].bits & rFlee) && !((W[second].bits & rOut) && (q.bits & cMeleeOnly))) best = second; }
                tg = best; retarget = ru(3.0f, 7.0f); }
            if (tg < 0) { fin(); return; } tgtId = W[tg].id; face(W[tg].x, W[tg].y); }
        const Row T = W[tg]; const float d = DistR(x, T); const bool los = (q.sees >> tg & 1u) != 0u;
        if (feet) {
            if (ob & oCaster) casterFeet(tg, d, los);
            else if (q.drawn == dBow) { if (sightWalk(tg, los) || d > P.rangedDist * 1.6f) { if (!(P.c8 && leashTurn(tg))) go(T.x, T.y, q.run, false, tg); } else if (backOff(d, P.rangedMin, los) && st.fallback > 0.05f) go(x.x + (x.x - T.x), x.y + (x.y - T.y), q.run * 0.55f, true, tg); }
            else if (q.drawn != dStaff) { if (q.leash > 0.0f && d > q.reach && DistR(x, W[0]) > q.leash && DistR(T, W[0]) > q.leash) { if (!(DistR(x, W[0]) <= q.leash + 150.0f)) go(W[0].x, W[0].y, q.run, false, 0); } else if (d > q.reach * 0.9f && !(T.bits & rOut)) go(T.x, T.y, q.run, false, tg); }
            fin(); return; }
        const bool canCast = (q.bits & cSpells) && (!ctl || (q.drawn != dMelee && q.drawn != dBow && q.drawn != dSilver)), hasRanged = (q.bits & cRangedHas) && (!ctl || q.drawn == dBow), hasMelee = !ctl || q.drawn == dMelee || q.drawn == dSilver || q.drawn == dNone;
        bool cm = canCast && st.wMagic >= 0.9f; const bool rm = !cm && hasRanged && (ctl || st.wRanged > st.wMelee || d > 700.0f || (T.bits & rOut) || !(q.bits & cMeleeHas)); set(oCaster, cm); set(oRanged, rm);
        if (ctl && q.drawn == dStaff && think <= 0.0f && (q.bits & cStaffCh)) { act = aOther; fin(); return; }
        const Sp* S = SP + q.sp0;
        if (cm) {
            if (think <= 0.0f) { int best = -1; float bw = 0.0f; u32 bt = 0;   // BrainCast
                for (int i = 0; i < q.nSp; ++i) { const Sp s = S[i]; if ((s.bits & 32u) || s.ready > 0.0f || s.cost > q.mp) continue; float w = 0.0f; u32 id = 0;
                    if ((s.bits & 1u) && (q.bits & cOwnAi)) { int r = -1; float worst = 0.5f; for (int k = 0; k < q.n; ++k) if ((W[k].bits & rUp) && (W[k].bits & rParty) == mine && (k == q.me || (s.bits & 8u)) && W[k].hp / W[k].hpMax < worst && dist(k) < 2000.0f) { worst = W[k].hp / W[k].hpMax; r = k; } if (r >= 0) { w = 60.0f * (1.0f - worst) * 4.0f; id = W[r].id; } }
                    else if ((s.bits & 2u) && s.w > 0.0f) { if (!(s.bits & 4u) && d > s.reach && s.reach > 0.0f) continue; if ((s.bits & 4u) && d > q.reach) continue; if (!los) continue; if (s.bits & 16u) if (const int bl = lofBlocker(tg, s.area); bl >= 0) { strafeFrom(tg, bl); continue; } if ((T.bits & rOut) && (s.bits & 4u)) continue; w = s.w; id = T.id; }
                    w *= ru(0.6f, 1.4f); if (w > bw) { bw = w; best = i; bt = id; } }
                if (best >= 0) { act = aCast; spell = best; actTgt = bt; fin(); return; } }   // how long it takes is StartCast's (slice W0): the pause after it is not compared
            bool afford = false; for (int i = 0; i < q.nSp && !afford; ++i) afford = !(S[i].bits & 64u) && (S[i].bits & 2u) && S[i].cost <= q.mp;
            if (afford || (party && q.mp > 0.15f * q.mpMax)) { casterFeet(tg, d, los); fin(); return; }
            ob &= ~oCaster; cm = false; }
        if (rm) { const bool far = P.chase && ctl && (q.bits & cNoAppr) && steer == T.id; if (far && !los) { fin(); return; } const bool held = ctl && los && (q.bits & cHeld);
            if (!far && !held && (sightWalk(tg, los) || d > P.rangedDist * 1.6f)) { if (!(P.c8 && leashTurn(tg))) go(T.x, T.y, q.run, false, tg); fin(); return; }
            if (backOff(d, P.rangedMin, los) && st.fallback > 0.05f) go(x.x + (x.x - T.x), x.y + (x.y - T.y), q.run * 0.55f, true, tg);
            if (think <= 0.0f) { float draw = q.draw; if (!(q.bits & cAnim9)) { const float h = ru(0.25f, 1.5f) * 0.5f; draw += P.pointBlank && d < P.holdMinDist ? P.holdAbsMin * 0.5f : h; } act = aShoot; actTgt = T.id; endAt = draw + 0.35f; think = endAt + ru(0.05f, 0.45f) * 0.5f / Mx(0.25f, st.off); }
            fin(); return; }
        if (!hasMelee) { fin(); return; }
        if ((P.foeStyles || P.stance) && (q.bits & cOwnAi) && back > 0.0f) { go(x.x + (x.x - T.x), x.y + (x.y - T.y), q.run * 0.55f, true, -1); fin(); return; }
        if (ctl && q.leash > 0.0f && d > q.reach && DistR(x, W[0]) > q.leash && DistR(T, W[0]) > q.leash) { if (!(DistR(x, W[0]) <= q.leash + 150.0f)) go(W[0].x, W[0].y, q.run, false, 0); fin(); return; }
        float sx = T.x, sy = T.y; if (P.stance) { int n = 0, less = 0; float mx = 0, my = 0;   // SlotPoint
            for (int k = 0; k < q.n; ++k) { const Row& r = W[k]; const u32 bits = k == q.me ? (r.bits & ~(rRanged | rCaster)) : r.bits, at = k == q.me ? tgtId : r.tgt; if (!(bits & rUp) || at != T.id || (bits & rParty) == (T.bits & rParty) || (bits & (rRanged | rCaster | rAir))) continue; const float dx = r.x - T.x, dy = r.y - T.y, l = H2(dx, dy); if (l > 900.0f) continue; less += r.id < x.id; ++n; if (l > 1.0f) { mx += dx / l; my += dy / l; } }
            if (n >= 2 && !(H2(mx, my) < 1e-3f)) { const float a = K::Atan2(my, mx) + (static_cast<float>(less) - 0.5f * static_cast<float>(n - 1)) * 0.8727f, ring = q.reach * 0.8f; sx = T.x + ring * K::Cos(a); sy = T.y + ring * K::Sin(a); } }
        const bool out = T.bits & rOut; if (d > q.reach * (plant ? 0.8f : 0.9f) || out || !(q.clear >> tg & 1u)) { if (!out) go(sx, sy, q.run, false, tg); else if (d > 400.0f) go(T.x, T.y, q.run * 0.5f, false, tg); fin(); return; }
        if (think > 0.0f) { if ((sx != T.x || sy != T.y) && H2(sx - x.x, sy - x.y) > 60.0f) go(sx, sy, q.run * 0.55f, false, tg); fin(); return; }
        const bool mix = ctl && P.c8, engPow = mix || !ctl || (q.bits & cGatePow); u8 kind = aSwing;
        if ((q.bits & cShield) && (T.bits & (rWind | rBlk)) && un() < Cl(0.18f * st.bash, 0.0f, 0.6f) && sp >= 20.0f) kind = aBash;
        else if (engPow && sp >= q.powCost && un() < Cl(0.12f * st.off * (ctl ? q.powerShare : 1.0f) * ((T.bits & rBlk) ? 1.5f * st.powBlk : 1.0f) * ((T.bits & rStag) ? 1.3f * st.powStag : 1.0f), 0.0f, 0.6f)) kind = aPower;
        if (mix && kind != aBash && !(q.shareMax < 0.0f && q.shareMin < 0.0f) && (q.atkN >= 8 || P.mixPartial)) { const float share = q.atkN ? static_cast<float>(q.atkP) / static_cast<float>(q.atkN) : 0.0f; if (q.shareMax >= 0.0f && kind == aPower && share > q.shareMax) kind = aSwing; else if (q.shareMin >= 0.0f && kind == aSwing && share < q.shareMin && sp >= q.powCost) kind = aPower; }
        act = kind; actTgt = T.id; endAt = kind == aPower ? q.power : kind == aBash ? 0.9f : q.swing; if (kind == aPower) sp = Mx(0.0f, sp - q.powCost); if (kind == aBash) sp = Mx(0.0f, sp - 20.0f);
        if (kind != aBash && T.guard > 0.0f && T.tgt == x.id && un() < T.guard) ob |= oGuard;
        think = endAt + ru(0.05f, 0.45f) / Mx(0.25f, st.off); if ((P.foeStyles || P.stance) && (q.bits & cOwnAi) && un() < Cl(st.fallback, 0.0f, 0.9f)) back = endAt + ru(0.5f, 1.5f);
        fin(); }

    // ── TALLY: one item a world tick, one float a field: what the tick adds (min fields: the value) ──
    enum TF { tPressure, tMinHp, tUp, tBody, tBodyIaus = tBody + 10, tStrikes = tBodyIaus + 10, tStrikeGap, tRunsSafe, tRunSafeSec, tPosN, tPlayerDist, tContact, tGoInBad, tCorner, tRush, tUnknown, tChosen, tTgtDist, tTgtN, tMinTgt, tSummon, tSneak, tCloak, tHidden, tDrawn, tNear = tDrawn + 4, tHandSec = tNear + 3, tHandDmg, tDecSec, tDecLethal = tDecSec + 10, tMp = tDecLethal + 10, tHp, tSp, tResN, tMpDry, tHoldUnreach, tOver, tCount };
    enum TB : u32 { hSelf = 1, hLean = 2, hActIaus = 4, hRunMeas = 8, hRunSafe = 16, hTwoHand = 32, hBusyHand = 64, hBow = 128, hSneak = 256, hSummonLive = 512, hKnowsSummon = 1024, hSpellsOn = 2048, hRangedCls = 4096, hCornered = 8192, hContactOn = 16384, hHistOk = 32768, hUnseen = 65536, hCanShoot = 1 << 17, hCapped = 1 << 18, hNoReach = 1 << 19, hSees = 1 << 20, hLate = 1 << 21, hStrike = 1 << 22, hCtlOk = 1 << 23, hHistFull = 1 << 24, hOtherGoIn = 1 << 25, hPlayerUp = 1 << 26 };
    struct TallyIn { i32 row0, n, me; u32 bits; float mp, mpMax, sp, spMax, recent, dps, cheapSpell, cheapHeal, cloak, actEnd, runAt, strikeLast, gapWas, minHpWas, minTgtWas, nowRel; u32 steer; u8 act, drawn, goIn, partyPct, cause, pad[3]; i32 histBodies; float hist[2 * kRows]; };
    struct TallyOut { float f[tCount]; u32 on, cause; };
    MFO_HD inline void Tally(const TallyIn& q, const Row* W0, float* ring, TallyOut& o, bool plant) {
        const Row* W = W0 + q.row0; for (int i = 0; i < tCount; ++i) o.f[i] = 0.0f; const Row pl = W[0]; bool pressed = false, foe = false, party = false, contact = false, onHim = false, near400 = false, ctlAll = true, partyOk = true; float nd = 1e9f, cd = 1e9f; int cf = -1; const Row x = W[q.me]; const bool self = q.bits & hSelf;
        for (int k = 0; k < q.n; ++k) { const Row& r = W[k]; const u32 b = r.bits; if ((b & rParty) && !(b & rSummon) && (b & rAlive) && r.hp < 0.01f * static_cast<float>(q.partyPct ? q.partyPct : 70) * r.hpMax) partyOk = false; if (!(b & rUp)) continue;
            if (b & rFoe) { foe = true; if (r.tgt == pl.id && DistR(r, pl) < 1500.0f) pressed = true; const float d = DistR(x, r); if (d < 260.0f) { contact = true; if (d < cd) { cd = d; cf = k; } } if (d < 400.0f) near400 = true; if (r.tgt == x.id) { onHim = true; nd = Mn(nd, d); } if (!(b & rCtrl)) ctlAll = false; } else if (!(b & rSummon)) party = true; }
        const auto add = [&](int i, float v) { o.f[i] += v; }; constexpr float dt = kDt; o.on = (q.bits & hContactOn) != 0; o.cause = q.cause; const float hf = x.hp / Mx(1.0f, x.hpMax), mf = q.mpMax > 0 ? q.mp / q.mpMax : 1.0f;
        if (pressed) add(tPressure, dt); o.f[tMinHp] = (pl.bits & rAlive) ? Mn(q.minHpWas, pl.hp / Mx(1.0f, pl.hpMax)) : 0.0f; o.f[tMinTgt] = q.minTgtWas; o.f[tStrikeGap] = q.gapWas;
        if (self) { add(tUp, dt); const int ai = q.actEnd > 0.0f ? q.act : 0; add(tBody + ai, dt); if (ai && (q.bits & hActIaus)) add(tBodyIaus + ai, dt); float last = q.strikeLast; if (q.bits & hStrike) { add(tStrikes, 1); last = 0.0f; } o.f[tStrikeGap] = Mx(q.gapWas, -last); }
        if ((q.bits & hRunMeas) && !(q.bits & hRunSafe) && self && !(-q.runAt > 20.0f) && !near400) { add(tRunsSafe, 1); add(tRunSafeSec, -q.runAt); }
        if (self && !(q.bits & hLean)) { add(tPosN, 1); add(tPlayerDist, DistR(x, pl));
            if (contact) { add(tContact, dt); if (q.goIn || (q.partyPct && (q.bits & hRangedCls))) { const float mpq = q.mpMax > 0 ? q.mp / q.mpMax : 0.0f; bool ok = true; switch (q.goIn) { case 1: ok = ctlAll; break; case 2: ok = !(hf < 0.40f && mpq > 0.30f); break; case 3: ok = hf >= 0.70f && (!(q.bits & hKnowsSummon) || (q.bits & hSummonLive)); break; case 4: ok = partyOk || q.mp < q.cheapHeal; break; case 5: ok = q.bits & hOtherGoIn; break; default: ok = q.partyPct && (q.bits & hRangedCls) ? partyOk : true; } if (!ok) add(tGoInBad, dt); } }
            const bool full = (q.bits & hHistOk) && (q.bits & hHistFull);
            if (contact) { if (!(q.bits & hContactOn)) { o.on = 1; u32 c = 2; if (full && cf >= 0 && q.me < q.histBodies && cf < q.histBodies) { const float ox = q.hist[2 * q.me], oy = q.hist[2 * q.me + 1], gx = q.hist[2 * cf], gy = q.hist[2 * cf + 1], lx = gx - ox, ly = gy - oy, l = H2(lx, ly); if (!(l < 1.0f)) { const float ux = lx / l, uy = ly / l, him = (x.x - ox) * ux + (x.y - oy) * uy, f = -((W[cf].x - gx) * ux + (W[cf].y - gy) * uy); c = f > him ? 1u : 0u; } } o.cause = c; }
                add((q.bits & hCornered) ? tCorner : o.cause == 1u ? tRush : o.cause == 2u ? tUnknown : tChosen, dt); } else { o.on = 0; o.cause = 0; }
            for (int k = 0; k < q.n; ++k) { ring[2 * k] = W[k].x; ring[2 * k + 1] = W[k].y; }
            { const u32 id = q.steer ? q.steer : x.tgt; for (int k = 0; k < q.n; ++k) if (id && W[k].id == id) { if ((W[k].bits & rUp) && !(W[k].bits & rParty)) { const float td = DistR(x, W[k]); add(tTgtDist, td); add(tTgtN, 1); o.f[tMinTgt] = Mn(q.minTgtWas, td); } break; } }
            if (q.bits & hSummonLive) add(tSummon, dt); if (q.bits & hSneak) add(tSneak, dt); if (q.cloak > 0.0f) add(tCloak, dt); if (q.bits & hUnseen) add(tHidden, dt); add(tDrawn + (q.drawn == dBow ? 0 : q.drawn == dMelee || q.drawn == dSilver ? 1 : q.drawn == dNone ? 2 : 3), dt); add(tNear + (nd < (plant ? 300.0f : 256.0f) ? 0 : nd < 540.0f ? 1 : 2), dt); }
        if (self && (q.bits & hTwoHand) && (q.bits & hBusyHand)) { add(tHandSec, dt); add(tHandDmg, dt * q.dps); }
        if (self && onHim) { int k = static_cast<int>(hf * 10.0f); k = k < 0 ? 0 : k > 9 ? 9 : k; add(tDecSec + k, dt); if (q.recent >= x.hp) add(tDecLethal + k, dt); }
        if (q.bits & hCtlOk) { add(tMp, mf); add(tHp, hf); add(tSp, q.spMax > 0 ? q.sp / q.spMax : 1.0f); add(tResN, 1); if ((q.bits & hSpellsOn) && self && q.cheapSpell < 1e8f && q.mp < q.cheapSpell) add(tMpDry, dt); }
        if (self) { const u32 id = q.steer ? q.steer : x.tgt; int tg = -1; for (int k = 0; k < q.n; ++k) if (id && W[k].id == id) { tg = k; break; } if (tg >= 0 && (W[tg].bits & rUp) && !(W[tg].bits & rParty) && !(W[tg].bits & rAir) && (q.bits & (hCapped | hNoReach)) && (!(q.bits & hCanShoot) || !(q.bits & hSees))) add(tHoldUnreach, dt); }
        o.f[tOver] = !foe && !(q.bits & hLate) ? 1.0f : !(pl.bits & rAlive) || !party ? 2.0f : 0.0f; }

    // ── BURST: one item a living body a pump ──
    struct BurstIn { i32 at, n; float lapHp, hp, floor; u32 events; double now; };   // its samples: ring[at .. at + n)
    struct BurstOut { float gross, maxHit; i32 n; };
    MFO_HD inline void Burst(const BurstIn& q, const MFO::Iaus::Estimate::BurstSample* src, const Par& P, MFO::Iaus::Estimate::BurstSample* s, BurstOut& o, bool plant) {
        const double keep = P.gw > P.mw ? P.gw : P.mw; int m = 0; for (int i = plant ? 1 : 0; i < q.n; ++i) { const auto e = src[q.at + i]; if (!(q.now - e.t > keep)) s[m++] = e; }
        if (q.lapHp >= 0.0f) { const float g = MFO::Iaus::Estimate::LapGross(q.lapHp - q.hp, q.events, q.floor); if (K::IsFinite(g) && g > 0.0f) { s[m].t = q.now; s[m++].gross = g; } }
        o.n = m; o.gross = o.maxHit = 0.0f; if (m) MFO::Iaus::Estimate::BurstReadsSpan(MFO::Kern::KSpan<const MFO::Iaus::Estimate::BurstSample>(s, m), q.now, P.gw, P.mw, P.bw, o.gross, o.maxHit); }

    // ── the two mesh searches (text in StepGeo.h: it needs the place) ──
    struct AwayIn { i32 place, tri; float x, y, z, fromX, fromY, kx, ky, kz; u32 bits; };   // bits: 1 large, 2 keeps sight of (kx, ky, kz)
    struct AwayOut { float x = 0, y = 0, z = 0; i32 tri = -1, have = 0; };
    struct HideIn { i32 place, row0, n, me, tg; float leash; u32 bits; };                    // bits: 1 flee, 2 a hidden step toward tg, 4 a bow's step
    struct HideOut { float x = 0, y = 0; i32 have = 0; };
    struct StepHead { char magic[8] = { 'B', '3', 'S', 'T', 'E', 'P', '0', '1' }; i32 rows = 0, bodies = 0, chooses = 0, spells = 0, tallies = 0, bursts = 0, samples = 0, aways = 0, hides = 0, places = 0; i64 ticks = 0; Par par{}; };
}
