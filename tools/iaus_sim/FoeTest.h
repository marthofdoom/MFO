#pragma once
// iaus_sim/FoeTest.h -- THE FOES' OWN RULES (FoeAi.h), their rows. Part of `--ship-test` (ShipTest.h calls it, sets the switches and puts them back). HOST-ONLY.
// The score's expected numbers are HAND CASES worked out from the disassembly of 0x84D280, not runs of the engine's own bytes: the golden file of slice F0 has no scorer.
// TO ADD A RULE: a block here.
#include "iaus_sim/Oracle.h"

namespace Sim {

    template <class Row> void FoeRows(const Data& D, const SimClass& cell, const std::vector<SimClass>& t1, const Row& row) {
        const auto near = [](double a, double b) { return std::fabs(a - b) <= 0.01; };
        const auto keep = std::make_tuple(g_foeTarget, g_t2.dnd, g_t2.aversion, g_playerFollower);
        g_foeTarget = 1; g_t2.dnd = g_t2.aversion = false; g_playerFollower = true;

        // ── the score ──
        {   using Q = TargetFacts; const auto s = [](const Q& q) { return static_cast<double>(TargetScore(q)); };
            row("foe target: out of sight at 2048 units and beyond he scores 0, at 1024 500, at his feet 1000", s({ .dist = 2048 }) == 0.0 && s({ .dist = 9000 }) == 0.0 && near(s({ .dist = 1024 }), 500) && near(s({ .dist = 0 }), 1000));
            row("... in sight 1000 more, in the view cone 100 more", near(s({ .dist = 1024, .sees = true }), 1500) && near(s({ .dist = 1024, .sees = true, .inCone = true }), 1600));
            row("... the current target 100, and 1000 when he was in sight under 2 s ago; nobody else has that", near(s({ .dist = 1024, .current = true }), 600) && near(s({ .dist = 1024, .sawLately = true, .current = true }), 1600) && near(s({ .dist = 1024, .sawLately = true }), 500) && near(s({ .dist = 1024, .sees = true, .sawLately = true, .current = true }), 1600));
            row("... the same kind of weapon 100, no way to him -2000, fleeing -500", near(s({ .dist = 1024, .sameArms = true }), 600) && near(s({ .dist = 1024, .noWay = true }), -1500) && near(s({ .dist = 1024, .fleeing = true }), 0));
            row("... everything at once: 1000 + 100 + 100 + 100 + 750 - 2000 - 500 = -450", near(s({ 512, true, true, true, true, true, true, true }), -450)); }

        // ── the choice: a foe at 0, 0 who looks along x, the player and the follower in front of him, both melee, nobody else ──
        struct Scene { Fight F; std::size_t foe = 0, man = 0; Body& f() { return F.b[foe]; } Body& p() { return F.b[0]; } Body& m() { return F.b[man]; } };
        const auto scene = [&](float px, float mx) { Rng R; R.g.seed(7); Scene w{ RandomFight(D, cell, 3, kBrackets[0], R, t1) }; Fight& F = w.F; F.env = nullptr; F.occ.clear(); F.arenaR = 0; F.late.clear(); w.man = static_cast<std::size_t>(F.ctl[0].body);
            for (std::size_t i = 0; i < F.b.size(); ++i) if (F.b[i].role == Role::Foe) { w.foe = i; break; }
            for (Body& x : F.b) { x.c.z = 0; if (&x != &w.f() && &x != &w.p() && &x != &w.m()) x.alive = false; }
            auto s = std::make_shared<ActorSpec>(*w.f().spec); s->ranged = Weapon{}; s->spells.clear(); s->dragon = false; w.f().spec = s;
            for (Body* x : { &w.f(), &w.p(), &w.m() }) { x->c.hp = x->c.hpMax = 1e7f; x->rangedMode = x->casterMode = x->stealthy = x->c.fleeing = x->c.outOfMeleeReach = false; x->invisUntil = 0; x->c.y = 0; x->c.targetId = 0; x->foePick = 0; x->lastAttacker = 0; x->tauntUntil = 0; }
            for (Ctl& c : F.ctl) c.drawn = PostureKind::Melee;
            w.f().c.x = 0; w.p().c.x = px; w.m().c.x = mx; w.p().c.y = 40; w.m().c.y = -40; w.f().hx = 1; w.f().hy = 0; return w; };
        const auto ask = [](Scene& w) { Body* t = FoeTarget(w.F, w.f(), static_cast<Body*>(nullptr)); if (t) { w.f().c.targetId = t->c.id; if (w.F.Sees(w.f(), *t)) w.f().sawTargetAt = w.F.now; } return t; };
        const auto on = [&](Scene& w, Body& who) { w.f().foePick = w.f().c.targetId = who.c.id; w.f().retargetAt = -1; w.f().sawTargetAt = w.F.now; };   // he has been on him, and it is time to ask
        const Occluder wall{ 250, -40, 40 };   // between him and a follower at 400, not between him and a player beyond

        { Scene a = scene(400, 700), b = scene(700, 400); row("of two he sees he goes for the nearer", ask(a) == &a.p() && ask(b) == &b.m()); }
        { Scene a = scene(700, 400); a.f().lastAttacker = a.p().c.id; a.f().recentDmg = 500; Scene b = scene(400, 700); b.f().lastAttacker = b.m().c.id; row("who hit him counts for nothing", ask(a) == &a.m() && ask(b) == &b.p()); }
        { Scene w = scene(900, 400); w.F.occ = { wall }; const bool blind = !w.F.Sees(w.f(), w.m()) && w.F.Sees(w.f(), w.p()); row("one in sight 900 units off is taken over one behind a wall at 400", blind && ask(w) == &w.p()); }
        { Scene a = scene(600, 410), b = scene(600, 380); on(a, a.p()); on(b, b.p()); row("he leaves the one he is on only for one more than 204.8 units nearer (100 of 1000 x 2048)", ask(a) == &a.p() && ask(b) == &b.m()); }
        { Scene a = scene(700, 400), b = scene(400, 700); on(a, a.m()); a.F.occ = b.F.occ = { wall }; a.f().sawTargetAt = a.F.now - 1.0; const bool kept = ask(a) == &a.m(); a.f().retargetAt = -1; a.f().sawTargetAt = a.F.now - 2.1; const bool left = ask(a) == &a.p(); row("one he lost from sight a second ago he keeps, two seconds later he turns to one he sees", kept && left && ask(b) == &b.p()); }
        // the clock: the whole selector, called every step as Brain does
        {   const auto turns = [&](Scene& w, Body& to, double upTo) { for (double t0 = w.F.now; w.F.now < t0 + upTo; w.F.now += TM::dt) if (ask(w) == &to) return w.F.now - t0; return -1.0; };
            Scene w = scene(400, 900); const bool first = ask(w) == &w.p(); w.p().c.x = 900; w.m().c.x = 200; const double three = turns(w, w.m(), 9); (void)turns(w, w.p(), 3.2);   // the change's 3 s are over: from here he asks each second
            (void)turns(w, w.p(), 1.0 - 2 * TM::dt); const double left = w.f().retargetAt - w.F.now; w.p().c.x = 200; w.m().c.x = 900; const double one = turns(w, w.p(), 9);
            std::printf("      (after a change he asks again in %.2f s, after none in at most %.2f s)\n", three, one);
            row("a change is not thought over for 3 s, a kept target for 1 s", first && three >= 3.0 && three < 3.1 && one >= 0.0 && one <= 1.05 && left <= 1.0); }
        {   Data W = D; W.gmst["fCombatSelectTargetUpdateTime"] = 0.5; W.gmst["fCombatSelectTargetSwitchUpdateTime"] = 7; ApplyRules(W); Scene w = scene(400, 900); w.F.D = &W; (void)ask(w); const double sw = w.f().retargetAt - w.F.now; w.F.now = w.f().retargetAt + 0.01; (void)ask(w); const double same = w.f().retargetAt - w.F.now;
            row("... both are the list's own settings", near(sw, 7) && near(same, 0.5)); }
        { Scene w = scene(400, 700); (void)ask(w); w.p().alive = false; const bool dead = ask(w) == &w.m(); w.p().alive = true; w.m().c.downed = true; row("his target dead or down: he asks at once", dead && ask(w) == &w.p()); }
        { Scene w = scene(1500, 200); w.m().c.outOfMeleeReach = true; const bool blade = ask(w) == &w.p(); auto s = std::make_shared<ActorSpec>(*w.f().spec); s->ranged.dmg = 10; s->ranged.anim = 7; w.f().spec = s; w.f().arrows = 20; w.f().foePick = 0; const bool has = s->ranged.Has(); row("with a blade he takes one he can reach at 1500 units over one in the air at 200, with a bow the nearer", blade && has && ask(w) == &w.m()); }
        {   if (!g_envPool.ByName("mode-open")) (void)LoadFixtures(g_envPool); const SimEnv* e = nullptr; std::int32_t a = 0, b = -1;
            for (const auto& q : g_envPool.all) { for (std::size_t i = 1; i < q->weak.size() && b < 0; ++i) if (q->weak[i] != q->weak[0]) b = static_cast<std::int32_t>(i); if (b >= 0) { e = q.get(); break; } }
            Scene w = scene(1900, 200); w.F.env = e; w.f().nav.tri = w.p().nav.tri = a; w.m().nav.tri = b; const bool cut = e && NoWay(w.F, w.f(), w.m()) && !NoWay(w.F, w.f(), w.p()); w.F.env = nullptr; row("a floor that no link joins to his is out of his reach", cut); }
        { Scene w = scene(400, 500); w.p().c.fleeing = true; row("one who flees is worth 500 less", ask(w) == &w.m()); }
        { Scene a = scene(500, 450); for (Ctl& c : a.F.ctl) c.drawn = c.body == 0 ? PostureKind::Melee : PostureKind::Bow; Scene b = scene(450, 500); b.f().rangedMode = true; for (Ctl& c : b.F.ctl) c.drawn = c.body == 0 ? PostureKind::Melee : PostureKind::Bow; row("a blade leans to a blade (100), a bow to one without", ask(a) == &a.p() && ask(b) == &b.m()); }
        {   const auto open = [&](float other) { Scene w = scene(other, 700); w.f().c.targetId = w.m().c.id; w.f().retargetAt = w.F.now + 8; return ask(w) == &w.m(); };   // Setup.h: a scenario that starts with him on the follower
            row("a scenario that opens with him on one man gives that man the current target's 100 and no hold", open(600) && !open(400)); }
        { Scene a = scene(400, 420), b = scene(420, 400); row("the player is one more man of the party", ask(a) == &a.p() && ask(b) == &b.m()); }

        // ── what stands in front of the selector ──
        {   Scene w = scene(300, 900); (void)ask(w); w.f().tauntBy = w.m().c.id; w.f().tauntUntil = w.F.now + 5; w.F.Brain(w.f()); const bool held = w.f().c.targetId == w.m().c.id; w.F.now += 4; w.m().c.x = 900; w.f().c.x = w.f().c.y = 0; w.F.Brain(w.f()); const bool under = w.f().c.targetId == w.m().c.id && w.f().foePick == w.p().c.id;
            w.F.now += 1.1; w.f().c.x = w.f().c.y = 0; w.f().act = Act::None; w.f().actEnd = 0; w.F.Brain(w.f()); row("a taunt holds him; his selector goes on underneath, and when it ends he is back on its pick at once", held && under && w.f().c.targetId == w.p().c.id); }
        {   Scene w = scene(300, 900); (void)ask(w); w.F.now += 4; w.p().c.x = 900; w.m().c.x = 300; Body* t = FoeTarget(w.F, w.f(), &w.p()); row("... under a taunt it is asked on its own clock: the other came nearer, the taunter holds, the pick is the other", t == &w.p() && w.f().foePick == w.m().c.id); }
        {   g_t2.aversion = true; Scene w = scene(900, 400); w.F.ctl[0].aversion = 1.0f; const bool next = ask(w) == &w.p(); w.p().alive = false; const bool alone = ask(w) == &w.m(); Scene q = scene(900, 400); q.F.ctl[0].aversion = 0.0f; row("aversion: the scorer's next best, and himself when there is nobody else", next && alone && w.F.t.averted == 1 && w.F.t.avertKept == 1 && ask(q) == &q.m()); g_t2.aversion = false; }
        {   g_t2.dnd = true; Scene w = scene(900, 400); const bool before = ask(w) == &w.m(); w.F.now += 0.2; w.m().dndUntil = w.F.now + 6; const bool now = ask(w) == &w.p(); w.p().alive = false; row("--disengage-dnd: he turns away at once, not at his next ask, and keeps him when he is the only one", before && now && ask(w) == &w.m()); g_t2.dnd = false; }
        // ── who has it, and what it draws ──
        {   Scene w = scene(400, 700); g_playerFollower = false; Rng R; R.g.seed(7); Fight S = RandomFight(D, cell, 3, kBrackets[0], R, t1); g_playerFollower = true; const bool script = !FoeTargetOn(S, S.b[0]), all = FoeTargetOn(w.F, w.f()) && FoeTargetOn(w.F, w.m()) && FoeTargetOn(w.F, w.p()); g_foeTarget = 0; const bool lab = !FoeTargetOn(w.F, w.f()); g_foeTarget = 1; row("foes and the party's own AI have it, the lab's scripted player and foeTarget=lab do not", script && all && lab); }
        {   Scene w = scene(400, 420); const auto r0 = w.F.R.g, v0 = w.F.V.g; for (int i = 0; i < 300; ++i) { w.F.now += TM::dt; std::swap(w.p().c.x, w.m().c.x); (void)ask(w); } row("choosing takes nothing from the fight's streams", r0 == w.F.R.g && v0 == w.F.V.g);
            const auto empty = [&](int v) { g_foeTarget = v; Scene q = scene(400, 700); q.f().alive = false; q.F.SetArena(); IausPolicy P; for (int i = 0; i < 60; ++i) { Pump(q.F, P); q.F.StepWorld(); } return std::make_pair(q.F.R.g, q.F.V.g); }; const auto a = empty(0), b = empty(1); row("... and with no foe standing the streams are where they are under the lab's", a == b); }
        {   bool names = true; for (const FoeRule& r : kFoeRules) { bool sw = false, terms = false; for (const Ship::Switch& s : Ship::kSwitches) sw |= !std::strcmp(s.name, r.name); for (const FoeTerm& t : kFoeTerms) terms |= !std::strcmp(t.rule, r.name); names = names && sw && terms && std::strstr(r.engine, "0x"); }
            const std::string gone = FoeMissing([](const std::string& k) { return k != "fCombatSelectTargetSwitchUpdateTime"; }); const bool said = FoeLine() == "foeTarget:engine(unfitted)"; g_foeTarget = 0; const bool quiet = FoeLine().empty() && FoeMissing([](const std::string&) { return false; }).empty();
            row("each rule has its switch, its terms and its address; one in force names a setting the list lacks and says itself in the mode line", names && gone == "fCombatSelectTargetSwitchUpdateTime" && said && quiet); }
        std::tie(g_foeTarget, g_t2.dnd, g_t2.aversion, g_playerFollower) = keep;
    }
}
