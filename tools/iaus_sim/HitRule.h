#pragma once
// iaus_sim/HitRule.h -- WHEN A MELEE BLOW LANDS, by the engine's rule (switch hitRule=engine; lab = the simulator before it). HOST-ONLY.
// Source: Docs/research/2026-12/melee-hit-and-aim.md (1.6.1170; the note's "What K2 should model" is the list this file follows, and it wins over movement-plan.md 3.4 where they differ).
//
//   the test     once, at the hit moment, on where both stand then, against the blow's own target: inside reach (centre to centre less BOTH bodies' radii) and inside the blow's strike angle, a
//                HALF angle, round his heading turned by the blow's attack angle. The same for a foe, a follower, a summon and the player
//   the ray      what fails that gets a second chance: straight along his heading, the first body on it. A bystander there takes the chance away and is not hurt
//   the 1.2      IS GONE. The engine has no slack on the reach. The factor stood for two things: the attacker still following his target (he turns until he is committed, TurnStep) and the clip
//                carrying him forward (the lunge). The lunge is now what it is, a movement along his heading before the test, from the rows lungeOut / lungeOutPower / lungeShare that a strict
//                order already had (StrictLunge steps back for it). A blow at a man who backs away is so missed for the distance he made, not granted for a fifth of the reach
//   the heading  nobody snaps round any more (Fight::Look): he turns at the rate of his kind, in a blow by the copy of the target's place his aim took last (fCombatAimMeleeUpdateTime), and
//                from commitShare of the way to the hit frame on not at all. MODEL: he turns the MIDDLE of the blow onto the target, so a blow to the side or behind is not turned away from him
//
// MODEL, no engine value read: the bodies' radii (35, a large one 95: what the flat 70 and + 60 of Fight::Reach held), 120 for a body's height, the wall and the locked door that stop a blow (the
// engine's own pick asks for no line of sight), a lunge spread evenly over the time to the hit frame. Not modelled: the reference's scale (the extract has none), a rotating attack that ignores its
// attack angle (the row does not say which are), the 0.1 s aim copy at the player, the sweep perk, several hit frames in one clip.
// PLACEHOLDERS until F3 has measured them: Move.h kResidue turn* / swingTurn* / commit*, by kind of body, and the lunge* rows, which move the results most (MFO-B1329).
//
// WHAT READS IT OUTSIDE THE BLOW (the sidestep's facts, MFO-B1261): FrontOf, HandReach, BlowHitSec, FollowDeg. One reader each, nobody fills them into a Combatant yet.
// TO ADD A REASON TO MISS: a value of BlowEnd and its name, its line in HitTest, a planted fault for its row in HitTest.h.
#include "iaus_sim/FoeAi.h"
#include "iaus_sim/Move.h"

namespace Sim {

    inline constexpr float kBodyRadius = 35.0f, kBodyRadiusLarge = 95.0f, kLargeBodyMass = 2.0f, kBodyHeight = 120.0f;
    inline constexpr float kDegPerRad = 57.29578f;

    // Which row of the turn table he reads.
    enum class BodyKind { Man, Beast, Large };
    [[nodiscard]] inline BodyKind KindOf(const ActorSpec& a) { return a.mass > kLargeBodyMass ? BodyKind::Large : a.animal || a.creature ? BodyKind::Beast : BodyKind::Man; }
    [[nodiscard]] inline float TurnRate(const ActorSpec& a, bool inBlow) { const Residue& r = g_residue; switch (KindOf(a)) { case BodyKind::Large: return inBlow ? r.swingTurnLarge : r.turnLarge; case BodyKind::Beast: return inBlow ? r.swingTurnBeast : r.turnBeast; default: return inBlow ? r.swingTurnMan : r.turnMan; } }
    [[nodiscard]] inline float CommitShare(const ActorSpec& a) { const Residue& r = g_residue; switch (KindOf(a)) { case BodyKind::Large: return r.commitLarge; case BodyKind::Beast: return r.commitBeast; default: return r.commitMan; } }
    [[nodiscard]] inline float HitRadius(const ActorSpec& a) { return a.mass > kLargeBodyMass ? kBodyRadiusLarge : kBodyRadius; }
    // How far his hand (or a bash) reaches past both bodies. No floor for bare hands.
    [[nodiscard]] inline float ArmReach(const Rules& r, const ActorSpec& a, bool bash) { return bash ? r.bashReach : a.melee.Has() ? r.combatDistance * a.melee.reach : a.unarmedReach > 0.0f ? a.unarmedReach : 64.0f; }
    // Centre to centre, on this target.
    [[nodiscard]] inline float HandReach(const Rules& r, const ActorSpec& a, const ActorSpec& tg, bool bash = false) { return ArmReach(r, a, bash) + HitRadius(a) + HitRadius(tg); }

    // The blows he has with what he holds. Read and none there (a seeker, a dragon priest, a lich; a skeleton with a dagger): an empty table, he strikes no blow, as in the game and as under the foe rules
    // (iaus-sim-v4.md 41.2). The documented fallback kAttackDefault (straight ahead, 35 degrees) is for a race the list's file does not know at all and for the built-in world, nobody else.
    template <class F, class B> [[nodiscard]] const std::vector<AttackRow>& RowsOf(const F& f, const B& x) { return x.spec->attacks || !g_hitRule ? AttacksOf(*x.spec) : f.D->PartyRows(*x.spec); }
    [[nodiscard]] inline float StrikeOf(const AttackRow& a) { return a.strike > 0.0f ? a.strike : 35.0f; }   // fCombatHitConeAngle
    // May he START one now: the narrower angle of 0x8A28B0.
    template <class F, class B> [[nodiscard]] bool MayStart(const F& f, const B& x, const B& tg) { const float dev = BearingOff(x, tg); for (const AttackRow& a : RowsOf(f, x)) if (!a.bash && a.chance > 0.0f && InStrikeCone(f.D->rules, a, dev)) return true; return false; }
    // Which of them this blow is, when nobody has said: the engine's draw among those that fit, else the one nearest to fitting, of its kind before any other. nullptr: he has none.
    template <class F, class B> [[nodiscard]] const AttackRow* BlowRow(const F& f, B& x, const B& tg, BlowKind kind) {
        if (const AttackRow* a = FoePick(f, x, tg, kind, true)) return a;
        const AttackRow* best = nullptr; float off = 0.0f; const float dev = BearingOff(x, tg);
        for (int any = 0; any < 2 && !best; ++any) for (const AttackRow& a : RowsOf(f, x)) { if (!(a.chance > 0.0f) || (any ? a.bash : !IsKind(a, kind))) continue; const float d = std::fabs(std::remainder(a.angle + dev, 360.0f)); if (!best || d < off) { best = &a; off = d; } }
        return best; }

    [[nodiscard]] inline std::pair<float, float> Turned(float hx, float hy, float leftDeg) { const float a = leftDeg / kDegPerRad, c = std::cos(a), s = std::sin(a); return { hx * c - hy * s, hx * s + hy * c }; }
    template <class B> [[nodiscard]] bool InBlow(const B& x) { using A = decltype(x.act); return x.act == A::Swing || x.act == A::Power || x.act == A::Bash; }
    // Where his front is; while a blow is in the air, where its MIDDLE is.
    template <class B> [[nodiscard]] std::pair<float, float> FrontOf(const B& x) { return g_hitRule && InBlow(x) && x.hitAt >= 0.0 ? Turned(x.hx, x.hy, -x.blow.angle) : std::pair<float, float>{ x.hx, x.hy }; }

    // A blow begins (Fight::StartSwing): its angles, when it is committed, how far it carries him. dur and hf are the length and the hit frame the caller has; the hit time becomes the row's own. HOW
    // OFTEN he strikes stays the caller's (foeAttack), unless the hit frame would lie past the end.
    template <class F, class B> void BeginBlow(const F& f, B& x, const B& tg, bool power, bool bash, const AttackRow* row, float& dur, float& hf) {
        const AttackRow* a = row ? row : BlowRow(f, x, tg, bash ? BlowKind::Bash : power ? BlowKind::Power : BlowKind::Plain);
        if (a && a->hit > 0.0f) { const float hit = a->hit / std::max(0.3f, x.spec->melee.Has() ? x.spec->melee.speed : 1.0f); dur = std::max(dur, hit + 1.0f / 30.0f); hf = hit / dur; }
        auto& q = x.blow; q = {}; q.angle = a ? a->angle : 0.0f; q.strike = a ? StrikeOf(*a) : 35.0f; const float hit = dur * hf;
        q.commitAt = f.now + static_cast<double>(hit * CommitShare(*x.spec)); q.aimX = tg.c.x; q.aimY = tg.c.y; q.aimAt = f.now + static_cast<double>(f.D->rules.aimMelee);
        if (!bash && hit > 0.0f && f.LungeFree(x) && f.EventUnit(x, kDrawLunge, x.foeAsks++) < g_residue.lungeShare) q.lunge = (power ? g_residue.lungeOutPower : g_residue.lungeOut) / hit; }

    // One step of his body: the lunge, then the turn. Called once a step for everybody who stands, after his head has said where he looks.
    template <class F, class B> void TurnStep(F& f, B& x, float dt) {
        if (x.airborne || f.now < x.staggerUntil || f.now < x.ctrlUntil) return;
        float wx = x.lookX, wy = x.lookY; const bool blow = InBlow(x) && f.now < x.actEnd;
        if (blow) { auto& q = x.blow; const B* tg = f.Find(x.actTarget);
            if (q.lunge > 0.0f && x.hitAt >= 0.0 && tg && !x.perch) { const float u = std::min(q.lunge * dt, std::hypot(tg->c.x - x.c.x, tg->c.y - x.c.y) - g_moveT.lungeStandoffU); if (u > 0.0f) f.Shove(x, x.hx * u, x.hy * u); }
            if (f.now >= q.commitAt || !tg) return;                                                  // committed: no more, until the blow is over
            if (f.now >= q.aimAt) { q.aimX = tg->c.x; q.aimY = tg->c.y; q.aimAt = f.now + static_cast<double>(f.D->rules.aimMelee); }
            const auto [mx, my] = Turned(q.aimX - x.c.x, q.aimY - x.c.y, q.angle); wx = mx; wy = my; }
        if (const float l = std::hypot(wx, wy); l > 1e-3f) { wx /= l; wy /= l; } else return;
        const float off = std::atan2(x.hx * wy - x.hy * wx, x.hx * wx + x.hy * wy) * kDegPerRad, most = TurnRate(*x.spec, blow) * dt;
        if (std::fabs(off) <= most) { x.hx = wx; x.hy = wy; return; }
        const auto [hx, hy] = Turned(x.hx, x.hy, off > 0.0f ? most : -most); const float n = std::hypot(hx, hy); x.hx = hx / n; x.hy = hy / n; }

    // ── the hit moment ──
    enum class BlowEnd { Hit, Ray, Reach, Angle, Air, Wall, N };   // Ray: a hit by the second chance. Too far AND beside him counts as too far
    inline constexpr const char* kBlowEndName[] = { "hit", "ray", "reach", "angle", "air", "wall" };
    [[nodiscard]] inline bool BlowLands(BlowEnd e) { return e == BlowEnd::Hit || e == BlowEnd::Ray; }
    // The engine measures in three dimensions, and in two once the heights differ by fAICombatSlopeDifference while the bodies still overlap.
    template <class F, class B> [[nodiscard]] float HitDist(const F& f, const B& x, const B& tg) { const float dz = std::fabs(x.c.z - tg.c.z), flat = std::hypot(x.c.x - tg.c.x, x.c.y - tg.c.y); return dz >= f.D->rules.slopeDiff && dz < kBodyHeight ? flat : std::hypot(flat, dz); }
    template <class F, class B> [[nodiscard]] bool OnRay(const F& f, const B& x, const B& tg) {
        const Weapon& w = x.spec->melee; const float len = !w.Has() ? f.D->rules.rayReach[2] : w.TwoH() ? f.D->rules.rayReach[1] : f.D->rules.rayReach[0]; const B* first = nullptr; float at = 0.0f;
        for (const B& o : f.b) { if (&o == &x || !F::Up(o) || std::fabs(o.c.z - x.c.z) >= kBodyHeight) continue;
            const float dx = o.c.x - x.c.x, dy = o.c.y - x.c.y, along = dx * x.hx + dy * x.hy, side = dx * x.hy - dy * x.hx, r = HitRadius(*o.spec); if (along <= 0.0f || std::fabs(side) > r) continue;
            const float in = std::max(0.0f, along - std::sqrt(r * r - side * side)); if (in <= len && (!first || in < at)) { first = &o; at = in; } }
        return first == &tg; }
    template <class F, class B> [[nodiscard]] BlowEnd HitTest(const F& f, const B& x, const B& tg) {
        if (tg.c.outOfMeleeReach) return BlowEnd::Air;
        const bool bash = x.act == decltype(x.act)::Bash, far = HitDist(f, x, tg) > HandReach(f.D->rules, *x.spec, *tg.spec, bash), wide = std::fabs(std::remainder(x.blow.angle + BearingOff(x, tg), 360.0f)) > x.blow.strike;
        const BlowEnd e = far ? BlowEnd::Reach : wide ? BlowEnd::Angle : BlowEnd::Hit;
        if (e != BlowEnd::Hit && !OnRay(f, x, tg)) return e;
        return f.env && !EnvMeleeClear(f, x, tg) ? BlowEnd::Wall : e == BlowEnd::Hit ? e : BlowEnd::Ray; }

    // ── what a man who would step aside asks (K2b) ──
    // Seconds until the blow of x that is in the air AT him lands, < 0: none is.
    template <class F, class B> [[nodiscard]] float BlowHitSec(const F& f, const B& x, const B& him) { using A = decltype(x.act); return (x.act == A::Swing || x.act == A::Power) && x.hitAt >= 0.0 && x.actTarget == him.c.id ? static_cast<float>(std::max(0.0, x.hitAt - f.now)) : -1.0f; }
    // Degrees to either side of FrontOf that x still covers when a blow lands: what he can turn until it is committed, and the half angle. None in the air: his blows that fit where him stands, weighed by
    // how often he strikes them, a whole one ahead. < 0: he has none that fits.
    template <class F, class B> [[nodiscard]] float FollowDeg(const F& f, const B& x, const B& him) {
        const float rate = TurnRate(*x.spec, true);
        if (BlowHitSec(f, x, him) >= 0.0f) return x.blow.strike + rate * static_cast<float>(std::max(0.0, x.blow.commitAt - f.now));
        const float dev = BearingOff(x, him), speed = std::max(0.3f, x.spec->melee.Has() ? x.spec->melee.speed : 1.0f); float sum = 0.0f, deg = 0.0f;
        for (const AttackRow& a : RowsOf(f, x)) if (!a.bash && a.chance > 0.0f && InStrikeCone(f.D->rules, a, dev)) { sum += a.chance; deg += a.chance * (StrikeOf(a) + rate * CommitShare(*x.spec) * a.hit / speed); }
        return sum > 0.0f ? deg / sum : -1.0f; }
}
