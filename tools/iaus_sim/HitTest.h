#pragma once
// iaus_sim/HitTest.h -- THE HIT RULE'S ROWS (HitRule.h). Part of `--ship-test` (ShipTest.h calls it). HOST-ONLY. Everything goes through Fight::StepWorld, so a rule nobody calls is red here too.
// The scene: a foe at 0, 0 who looks along x, a follower before him, the player far off. Whoever is not asked stands still (held), so only the script and the rule under test move anybody.
// TO ADD A ROW: a block here, and its planted fault in the backlog's list.
#include "iaus_sim/Load.h"
#include "iaus_sim/Oracle.h"

#include <functional>

namespace Sim {

    struct HitScene {
        Fight F; std::size_t foe = 0, man = 0; std::vector<AttackRow> rows;
        Body& f() { return F.b[foe]; }
        Body& m() { return F.b[man]; }
        Body& p() { return F.b[0]; }
        long Ends(bool party) const { long n = 0; for (const long v : F.t.blowEnd[party ? 1 : 0]) n += v; return n; }
        long End(BlowEnd e, bool party = false) const { return F.t.blowEnd[party ? 1 : 0][static_cast<std::size_t>(e)]; }
        // Steps until the first melee blow of that side is judged (at most `sec`), the script before every step. The judgement, N = none came.
        BlowEnd Play(double sec, const std::function<void(HitScene&)>& script = {}, bool party = false) {
            long at[6]; for (std::size_t k = 0; k < 6; ++k) at[k] = F.t.blowEnd[party ? 1 : 0][k];
            for (int i = static_cast<int>(sec / static_cast<double>(TM::dt)); i > 0; --i) { if (script) script(*this); F.StepWorld(); for (std::size_t k = 0; k < 6; ++k) if (F.t.blowEnd[party ? 1 : 0][k] != at[k]) return static_cast<BlowEnd>(k); }
            return BlowEnd::N; }
    };

    template <class Row> void HitRows(const Data& D, const SimClass& cell, const std::vector<SimClass>& t1, const Row& row) {
        const auto keep = std::make_tuple(g_hitRule, g_ownGuard, g_road, g_foeTarget, g_foeAttack, g_foeAttackPick, g_foeBash, g_foeStyles); const Residue res = g_residue; const V3 v3 = g_v3;
        g_ownGuard = 0; g_road = Road::Off; g_foeTarget = g_foeAttack = g_foeAttackPick = g_foeBash = 0; g_foeStyles = false; g_v3.stance = false;
        const auto near = [](double a, double b, double e) { return std::fabs(a - b) <= e; };
        const auto still = [](Body& x) { x.ctrlUntil = 1e9; x.act = Act::None; x.hitAt = -1; };
        // rows: his attacks. A sword of reach 1 and speed 1 unless told otherwise.
        const auto scene = [&](float dist, std::vector<AttackRow> rows) {
            Rng R; R.g.seed(7); HitScene w{ RandomFight(D, cell, 3, kBrackets[0], R, t1), 0, 0, std::move(rows) }; Fight& F = w.F; F.env = nullptr; F.occ.clear(); F.arenaR = 0; F.late.clear(); w.man = static_cast<std::size_t>(F.ctl[0].body);
            for (std::size_t i = 0; i < F.b.size(); ++i) if (F.b[i].role == Role::Foe) { w.foe = i; break; }
            for (Body& x : F.b) { x.c.z = 0; if (&x != &w.f() && &x != &w.p() && &x != &w.m()) x.alive = false; }
            for (Body* x : { &w.f(), &w.p(), &w.m() }) { auto s = std::make_shared<ActorSpec>(*x->spec); s->ranged = Weapon{}; s->spells.clear(); s->dragon = s->animal = s->creature = false; s->mass = 1; s->shield = false; s->hasStyle = true; s->melee.name = "sword"; s->melee.dmg = 5; s->melee.speed = 1; s->melee.reach = 1; s->melee.anim = 1; s->attacks = nullptr; x->spec = s;
                x->c.hp = x->c.hpMax = 1e7f; x->c.sp = x->c.spMax = 1e4f; x->rangedMode = x->casterMode = x->stealthy = x->c.fleeing = x->c.outOfMeleeReach = false; x->c.y = 0; x->tauntUntil = 0; still(*x); }
            { auto s = std::make_shared<ActorSpec>(*w.f().spec); s->attacks = nullptr; s->st = Style{}; s->st.off = 1; s->st.bash = 0; w.f().spec = s; }
            for (Ctl& c : F.ctl) c.drawn = PostureKind::Melee;
            w.f().c.x = 0; w.m().c.x = dist; w.p().c.x = -6000; w.f().hx = 1; w.f().hy = 0; w.m().hx = -1; w.m().hy = 0; w.f().ctrlUntil = 0; w.f().think = 0; w.f().tauntBy = w.m().c.id; w.f().tauntUntil = 1e9; w.f().c.targetId = w.m().c.id; w.f().fleeUntil = 0; return w; };
        const auto arm = [](HitScene& w) { auto s = std::make_shared<ActorSpec>(*w.f().spec); s->attacks = &w.rows; w.f().spec = s; };   // the scene has found its place: its rows can be pointed at
        const auto at = [](Body& x, float dist, float leftDeg) { const float a = leftDeg / 57.29578f; x.c.x = dist * std::cos(a); x.c.y = dist * std::sin(a); };
        const auto blow = [](float hit, float end, float strike = 35, float angle = 0) { AttackRow a{ false, false, 1.0f }; a.hit = hit; a.end = end; a.strike = strike; a.angle = angle; return a; };
        const auto started = [](const HitScene& w) { return const_cast<HitScene&>(w).f().hitAt >= 0; };
        g_residue.lungeShare = 0;

        // ── the angle and the commitment: 1 s to the hit frame, committed at half of it, 150 degrees a second, his aim looks again every 0.25 s ──
        const auto moved = [&](float dist, float leftDeg, bool late, float strike, int rule) { g_hitRule = rule; HitScene w = scene(150, { blow(1, 2, strike) }); arm(w); double from = -1;
            const BlowEnd e = w.Play(8, [&](HitScene& s) { if (from < 0 && started(s)) from = s.F.now; if (from >= 0 && s.F.now >= from + (late ? 0.55 : 0.02)) at(s.m(), dist, leftDeg); }); return e; };
        row("hit rule: a man who stands before him is hit, under the engine's rule as under the lab's", moved(150, 0, false, 35, 0) == BlowEnd::Hit && moved(150, 0, false, 35, 1) == BlowEnd::Hit);
        row("... one who leaves the angle after the blow is committed is missed for the angle; the lab's rule hits him wherever he went", moved(150, 60, true, 35, 1) == BlowEnd::Angle && moved(150, -60, true, 35, 1) == BlowEnd::Angle && moved(150, 60, true, 35, 0) == BlowEnd::Hit);
        row("... one who left it before the commit is followed and hit, to either side", moved(150, 60, false, 35, 1) == BlowEnd::Hit && moved(150, -60, false, 35, 1) == BlowEnd::Hit);
        row("... but no farther than he can turn until then", moved(150, 120, false, 35, 1) == BlowEnd::Angle);
        row("... a giant's wide blow still hits a man 60 degrees round, and misses at 70", moved(150, 60, true, 65, 1) == BlowEnd::Hit && moved(150, 70, true, 65, 1) == BlowEnd::Angle);
        row("... who leaves the reach is missed for the reach", moved(260, 0, true, 35, 1) == BlowEnd::Reach);
        {   g_hitRule = 1; const auto seen = [&](float aim) { Data X = D; X.rules.aimMelee = aim; HitScene w = scene(150, { blow(1, 2) }); arm(w); w.F.D = &X; double from = -1; float off = 0; (void)w.Play(8, [&](HitScene& s) { if (from < 0 && started(s)) from = s.F.now; if (from >= 0) at(s.m(), 150, 100); off = BearingOff(s.f(), s.m()); }); return static_cast<double>(off); };
            const double slow = seen(0.25f), quick = seen(0.0f); std::printf("      (a man 100 degrees round at once: his aim is %.1f degrees behind at the end, with an aim that never looks away %.1f)\n", slow, quick);
            row("... his aim looks again every fCombatAimMeleeUpdateTime: a quarter second's turning is lost", near(slow - quick, 0.25 * 150, 8) && near(quick, 100 - 0.5 * 150, 8)); }

        // ── a man behind him ──
        {   const auto behind = [&](int rule, float rate, double& began) { g_hitRule = rule; g_residue.turnMan = rate; HitScene w = scene(150, { blow(0.5f, 1) }); arm(w); at(w.m(), 150, 180); const double t0 = w.F.now; began = -1; const BlowEnd e = w.Play(8, [&](HitScene& s) { if (began < 0 && started(s)) began = s.F.now - t0; }); g_residue.turnMan = res.turnMan;
                return e == BlowEnd::Hit && std::hypot(w.f().c.x, w.f().c.y) < 1.0f; };
            double lab = 0, slow = 0, fast = 0; const bool a = behind(0, 225, lab), b = behind(1, 225, slow), c = behind(1, 450, fast); const double want = (180 - 35 * D.rules.atkCone) / 225;
            std::printf("      (the man is behind him: the first blow begins after %.2f s, at twice the rate %.2f s, the lab's %.2f s)\n", slow, fast, lab);
            row("hit rule: a foe with his man behind him turns on the spot first and strikes when he is inside the start angle; the lab strikes at once", a && b && c && lab < 0.1 && near(slow, want, 0.1) && near(fast, want / 2, 0.1)); }
        {   g_hitRule = 1; HitScene w = scene(150, { blow(1, 2, 35, 180) }); arm(w); at(w.m(), 150, 180); const BlowEnd e = w.Play(2); row("... an attack that strikes behind him (a giant's, attack angle 180) needs no turn, and he does not turn it away", e == BlowEnd::Hit && w.f().hx > 0.99f); }
        {   g_hitRule = 1; HitScene w = scene(150, { blow(1, 2, 35, 45) }); arm(w); at(w.m(), 150, -45); const BlowEnd e = w.Play(2); HitScene q = scene(150, { blow(1, 2, 35, 45) }); arm(q); at(q.m(), 150, 45); q.Play(0.2); row("... the record's attack angle counts to his right", e == BlowEnd::Hit && !started(q)); }

        // ── the reach ──
        const auto reach = [&](float dist, const std::function<void(HitScene&)>& set, int rule = 1) { g_hitRule = rule; HitScene w = scene(100, { blow(0.5f, 1) }); arm(w); set(w); return w.Play(3, [&](HitScene& s) { if (started(s)) at(s.m(), dist, 0); }); };
        const auto spec = [](Body& x, const std::function<void(ActorSpec&)>& f) { auto s = std::make_shared<ActorSpec>(*x.spec); f(*s); x.spec = s; };
        const float arms = D.rules.combatDistance + 70.0f; const auto none = [](HitScene&) {};
        row("hit rule: a sword of reach 1 reaches fCombatDistance past both bodies and not a step more; the lab's reached 1.2 times that", reach(arms - 2, none) == BlowEnd::Hit && reach(arms + 2, none) == BlowEnd::Reach && reach(arms * 1.2f - 2, none, 0) == BlowEnd::Hit);
        row("... a large body is reached from 60 units farther, and reaches as much farther itself", reach(arms + 58, [&](HitScene& w) { spec(w.m(), [](ActorSpec& s) { s.mass = 4; }); }) == BlowEnd::Hit && reach(arms + 58, [&](HitScene& w) { spec(w.f(), [](ActorSpec& s) { s.mass = 4; }); }) == BlowEnd::Hit && reach(arms + 62, [&](HitScene& w) { spec(w.m(), [](ActorSpec& s) { s.mass = 4; }); }) == BlowEnd::Reach);
        const auto fists = [&](HitScene& w) { spec(w.f(), [](ActorSpec& s) { s.melee = Weapon{}; s.unarmedReach = 64; }); };
        row("... bare hands and claws have their race's reach, without the lab's floor of 96", reach(64 + 70 - 2, fists) == BlowEnd::Hit && reach(64 + 70 + 2, fists) == BlowEnd::Reach);
        row("... a body in the air out of hand's reach is missed for that", reach(100, [](HitScene& w) { w.m().c.outOfMeleeReach = false; }) == BlowEnd::Hit && [&] { g_hitRule = 1; HitScene w = scene(100, { blow(0.5f, 1) }); arm(w); return w.Play(3, [&](HitScene& s) { if (started(s)) s.m().c.outOfMeleeReach = true; }); }() == BlowEnd::Air);
        {   g_hitRule = 1; const auto turned = [&](bool stagger, bool ctrl) { HitScene w = scene(2000, { blow(1, 2) }); w.f().ctrlUntil = ctrl ? 1e9 : 0; if (stagger) w.f().staggerUntil = 1e9; w.f().act = Act::None; w.f().hx = 1; w.f().hy = 0; at(w.m(), 2000, 120); for (int i = 0; i < 20; ++i) { w.f().lookX = -1; w.f().lookY = 1; w.F.StepWorld(); } return w.f().hx < 0.9f; };
            row("... who is staggered or held does not turn", turned(false, false) && !turned(true, false) && !turned(false, true)); }
        {   Data X = D; X.rules.rayReach[0] = 150; const auto ray = [&](bool between, float side) { g_hitRule = 1; HitScene w = scene(90, { blow(0.5f, 1) }); arm(w); w.F.D = &X; spec(w.f(), [](ActorSpec& s) { s.melee.reach = 0.5f; }); const float far = 0.5f * X.rules.combatDistance + 70 + 20;
                return w.Play(3, [&](HitScene& s) { if (!started(s)) return; at(s.m(), far, side); if (between) { s.p().c.x = far - 60; s.p().c.y = 0; } }); };
            row("... out of a dagger's reach but straight ahead the second chance hits him, a man between takes it away and is not hurt, and past the ray it is a miss", ray(false, 0) == BlowEnd::Ray && ray(true, 0) == BlowEnd::Reach && ray(false, 30) == BlowEnd::Reach); }
        {   const auto level = [&](float dist, float dz) { g_hitRule = 1; HitScene w = scene(100, { blow(0.5f, 1) }); arm(w); return w.Play(3, [&](HitScene& s) { if (started(s)) { at(s.m(), dist, 0); s.m().c.z = dz; } }); };   // every step: without a place the fight brings him down
            const auto high = [&](float dz) { return level(arms - 6, dz); }; row("... the heights count in three dimensions up to fAICombatSlopeDifference, then not while the bodies overlap", high(46) == BlowEnd::Hit && high(100) == BlowEnd::Hit && high(130) == BlowEnd::Reach && level(arms - 2, 46) == BlowEnd::Reach); }

        // ── the lunge: a movement along his heading before the hit frame ──
        {   const auto lunge = [&](float share, float dist, float& went) { g_residue.lungeShare = share; g_hitRule = 1; HitScene w = scene(150, { blow(0.5f, 1) }); arm(w); const BlowEnd e = w.Play(3, [&](HitScene& s) { if (started(s)) at(s.m(), dist, 0); }); went = std::hypot(w.f().c.x, w.f().c.y); g_residue.lungeShare = 0; return e; };
            float a = 0, b = 0, c = 0; const BlowEnd still2 = lunge(0, arms + 40, a), carried = lunge(1, arms + 40, b); (void)lunge(1, 90, c); std::printf("      (carried %.0f of %.0f units; %.0f with the man at 90)\n", b, g_residue.lungeOut, c);
            row("hit rule: a man who backs 40 units out of the reach is missed by a blow that does not carry the striker and hit by one that does (lungeOut), which stops lungeStandoffU before him", still2 == BlowEnd::Reach && a < 0.1f && carried == BlowEnd::Hit && near(b, res.lungeOut, 5) && near(c, 90 - g_moveT.lungeStandoffU, 3)); }

        // ── how far his clip carries him, from the list's file (extract_attacks.py, attacksSchema 4) ──
        {   Data X = D; AttackBook k; k.d = &X; const std::string txt = R"({"races":{"R":{"sets":[{"left":[0,99],"right":[0,99],"at":[["a",0,1,1,0,35,0,1,0.5,1,0,1,1,-86.5,108],["b",4,1,1,0,35,0,1,0.5,1,0,1,1,null,null]]}]}}})"; JP jp{ txt }; k.root = jp.val(); ActorSpec a; a.race = "R"; const std::vector<AttackRow>* v = k.For(a);
            row("attack rows: the file's movement, forward and to his right, is the row's; a clip without one is read as standing", v && v->size() == 2 && near((*v)[0].forward, -86.5, 1e-3) && near((*v)[0].right, 108, 1e-3) && (*v)[1].forward == 0.0f && (*v)[1].right == 0.0f); }

        // ── who has no attack (MFO-B1336) ──
        {   Data X = D; AttackBook k; k.d = &X; const std::string txt = R"({"races":{"None":{"sets":[]},"Other":{"sets":[{"left":[0,0],"right":[2,2],"at":[["a",0,1,1,0,35,0,1,0.5,1,0,1,1,0,0]]}]}}})"; JP jp{ txt }; k.root = jp.val();
            const auto fight = [&](const char* race) { g_hitRule = 1; ActorSpec a; a.race = race; a.melee.name = "sword"; a.melee.dmg = 1; a.melee.anim = 1; const std::vector<AttackRow>* v = k.For(a); HitScene w = scene(150, {}); auto s = std::make_shared<ActorSpec>(*w.f().spec); s->attacks = v; w.f().spec = s; X.partyRows.clear(); if (v) X.partyRows[w.m().spec->race][2] = v; else X.partyRows[w.m().spec->race] = {}; w.F.D = &X;
                const bool his = MayStart(w.F, w.m(), w.f()); const BlowEnd e = w.Play(8); return std::make_pair(e, his); };
            const auto none = fight("None"), other = fight("Other"), unknown = fight("Nobody");
            row("hit rule: who has no attack for what he holds in his records strikes no blow, foe or follower", none == std::make_pair(BlowEnd::N, false) && other == std::make_pair(BlowEnd::N, false));
            row("... a race the list's file does not know at all strikes by the documented fallback", unknown == std::make_pair(BlowEnd::Hit, true)); }

        // ── who strikes does not matter: the follower's own blow, his rows, the hit time ──
        {   const auto his = [&](float hit, float strike, float foeAt, bool late, Act kind, double& hitSec, double& len) { g_hitRule = 1; Data X = D; std::vector<AttackRow> mine{ blow(hit, hit * 2, strike), blow(hit, hit * 2, strike) }; mine[1].power = true; HitScene w = scene(150, { blow(1, 2) }); still(w.f()); X.partyRows[w.m().spec->race][2] = &mine; w.F.D = &X; Body& m = w.m(); m.ctrlUntil = 0; const double t0 = w.F.now; w.F.StartSwing(m, w.f(), kind, true); hitSec = m.hitAt - t0; len = m.actEnd - t0;
                return w.Play(3, [&](HitScene& s) { if (!late || s.F.now > t0 + 0.6 * hit) { const float a = (180 + foeAt) / 57.29578f; s.f().c.x = 150 + 150 * std::cos(a); s.f().c.y = 150 * std::sin(a); } }, true); };
            double h = 0, l = 0, h2 = 0, l2 = 0; const bool ok = his(0.4f, 50, 45, true, Act::Swing, h, l) == BlowEnd::Hit && his(0.4f, 40, 45, true, Act::Swing, h, l) == BlowEnd::Angle && his(1.2f, 50, 45, true, Act::Swing, h2, l2) == BlowEnd::Hit && his(0.4f, 40, 45, true, Act::Power, h, l) == BlowEnd::Angle;
            (void)his(0.4f, 50, 0, false, Act::Swing, h, l); std::printf("      (his blows are judged at %.2f and %.2f s and last %.2f and %.2f s)\n", h, h2, l, l2);
            row("hit rule: a follower's own blow is judged by the same rule, on his own race's attacks and hit time; how often he strikes stays the lab's", ok && near(h, 0.4, 0.001) && near(h2, 1.2, 0.001) && near(l, TM::swing1H, 0.001) && l2 > h2); }
        {   g_hitRule = 1; HitScene w = scene(150, { blow(1, 2) }); still(w.f()); Body& p = w.p(); p.c.x = 150; p.c.y = 0; w.m().c.x = 4000; p.hx = -1; p.hy = 0; p.ctrlUntil = 0; w.F.StartSwing(p, w.f(), Act::Swing, false); const bool plain = near(p.blow.strike, 35, 0.01) && p.blow.angle == 0; const BlowEnd e = w.Play(2, [&](HitScene& s) { if (s.F.now >= p.blow.commitAt) { s.f().c.x = 150; s.f().c.y = 150; } }, true);
            row("... the player's too, and a race whose attacks nobody knows strikes straight ahead at 35 degrees", plain && e == BlowEnd::Angle); }
        {   g_hitRule = 1; Data X = D; X.rules.bashReach = 50; HitScene w = scene(150, {}); still(w.f()); w.F.D = &X; Body& m = w.m(); m.ctrlUntil = 0; const auto bash = [&](float d) { w.f().c.x = 150 - d; w.F.StartSwing(m, w.f(), Act::Bash, true); m.hitAt = w.F.now; const BlowEnd e = w.Play(0.2, {}, true); m.act = Act::None; m.actEnd = 0; m.hx = -1; m.hy = 0; return e; };
            X.rules.rayReach[0] = 10; const bool in = bash(50 + 70 - 3) == BlowEnd::Hit, out = bash(50 + 70 + 3) == BlowEnd::Reach; row("... a bash has fCombatBashReach, whatever the weapon", in && out && near(w.F.Reach(m, &w.f(), true), 120, 0.01) && near(w.F.Reach(m, &w.f()), arms, 0.01)); }

        // ── what he who would step aside asks ──
        {   g_hitRule = 1; HitScene w = scene(150, { blow(1, 2, 35, 0), blow(0.5f, 1, 65, 90) }); w.rows[1].chance = 0; arm(w); Body& f = w.f(); Body& m = w.m(); const float before = FollowDeg(w.F, f, m), none2 = BlowHitSec(w.F, f, m); at(m, 150, 120); const float out = FollowDeg(w.F, f, m); at(m, 150, 0);
            for (int i = 0; i < 60 && !started(w); ++i) w.F.StepWorld(); const double s0 = static_cast<double>(BlowHitSec(w.F, f, m)), left = f.blow.commitAt - w.F.now; const float mid = FollowDeg(w.F, f, m), other = BlowHitSec(w.F, f, w.p()); w.F.now = f.blow.commitAt; const float shut = FollowDeg(w.F, f, m);
            const bool ahead = near(before, 35 + 150 * 0.5 * 1.0, 0.1), air = near(s0, f.hitAt - (f.blow.commitAt - left), 1e-3); f.blow.angle = 90; const auto [fx, fy] = FrontOf(f); f.hitAt = -1; const auto [gx, gy] = FrontOf(f);
            row("hit rule, asked from outside: the time until a blow at him lands (at nobody else), what it still covers to a side, shrinking to the strike angle at the commit; none in the air: a whole one; none that fits: less than nothing", ahead && none2 < 0 && out < 0 && air && s0 > 0 && other < 0 && near(mid, 35 + 150 * left, 0.1) && near(shut, 35, 0.01));
            row("... his front is the middle of the blow while it is in the air", near(fx, 0, 1e-3) && near(fy, -1, 1e-3) && near(gx, 1, 1e-3) && near(gy, 0, 1e-3)); }
        g_residue = res; g_v3 = v3; std::tie(g_hitRule, g_ownGuard, g_road, g_foeTarget, g_foeAttack, g_foeAttackPick, g_foeBash, g_foeStyles) = keep;
    }
}
