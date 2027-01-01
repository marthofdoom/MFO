#pragma once
// iaus_sim/RunTest.h -- THE ROWS OF THE RUNS AS ORDERS (RunOrders.h). Part of `--ship-test` (ShipTest.h calls it). HOST-ONLY. The runs begin, are served and end through Policy.h's own functions and
// everything moves through Fight::StepWorld. The scene: a follower with a blade at 0, 0, one foe 120 units before him who stands still, the player far off; no mesh, except where a place is asked for.
#include "iaus_sim/HitTest.h"

namespace Sim {

    struct RunLook { double first = -1, over = -1, top = 0; int blows = 0; float left = 0, facing = 0; MV::MoveMode mode = MV::MoveMode::Free; };   // when he first moved, when it ended, his fastest step, blows begun, how far the point still was, his facing on the way

    template <class Row> void RunRows(const Data& D, const SimClass& cell, const std::vector<SimClass>& t1, const Row& row) {
        const auto keep = std::make_tuple(g_hitRule, g_ownGuard, g_road, g_foeTarget, g_runOrders, g_moveCaps, g_residue, g_v3); const bool env0 = g_v4.env, path0 = g_v4.path;
        g_hitRule = 0; g_ownGuard = 0; g_road = Road::Off; g_foeTarget = 0; g_v3.stance = false; g_moveCaps = StrictCaps{};
        const auto near = [](double a, double b, double e) { return std::fabs(a - b) <= e; };
        const auto held = [](Body& x) { x.ctrlUntil = 1e9; x.act = Act::None; x.hitAt = -1; };
        const auto dress = [&](Fight& F, Body*& me, Body*& foe) {
            me = &F.b[static_cast<std::size_t>(F.ctl[0].body)]; foe = nullptr; for (Body& x : F.b) if (x.role == Role::Foe && !foe) foe = &x;
            for (Body& x : F.b) { if (&x != me && &x != foe && x.role != Role::Player) x.alive = false; x.c.hp = x.c.hpMax = 1e7f; x.c.sp = x.c.spMax = 1e4f; if (&x != me) held(x); }
            auto s = std::make_shared<ActorSpec>(*me->spec); s->ranged = Weapon{}; s->spells.clear(); me->spec = s; me->rangedMode = me->casterMode = me->stealthy = false; me->think = 0; me->c.targetId = foe->c.id; me->retargetAt = 1e9; F.ctl[0].drawn = PostureKind::Melee; F.ctl[0].leash = 0; };
        const auto scene = [&](Body*& me, Body*& foe) { Rng R; R.g.seed(7); auto F = std::make_unique<Fight>(RandomFight(D, cell, 3, kBrackets[0], R, t1)); F->env = nullptr; F->occ.clear(); F->arenaR = 0; F->late.clear(); dress(*F, me, foe);
            for (Body& x : F->b) x.c.z = 0; me->c.x = me->c.y = 0; foe->c.x = 120; foe->c.y = 0; F->b[0].c.x = -9000; F->b[0].c.y = 0; return F; };
        const auto begin = [](Fight& F, RunKind k, float px, float py) { Ctl::Pick& p = F.ctl[0].pick; p.valid = true; p.x = px; p.y = py; p.kind = k == RunKind::Hide ? 0 : k == RunKind::Flee ? 1 : k == RunKind::BackOff ? 2 : 3; if (k == RunKind::Flee) { Body& x = F.b[static_cast<std::size_t>(F.ctl[0].body)]; x.c.hp = 0.1f * x.c.hpMax; }
            return k == RunKind::BackOff ? BeginShortRun(F, 0, 2) : k == RunKind::Step ? BeginShortRun(F, 0, 3) : BeginRun(F, 0, k == RunKind::Flee); };
        const auto over = [](Fight& F) { if (F.ctl[0].runPhase >= 4) EndShortRun(F, 0, false, "the row ends it"); else if (F.ctl[0].runPhase) EndRun(F, 0, false, 1); };
        // Steps until the run is over (serve: Policy.h's own ends; else at 60 units) or `sec` are gone.
        const auto look = [&](Fight& F, Body& me, float px, float py, double sec, bool serve) { RunLook o; const double t0 = F.now; bool swung = me.hitAt >= 0; const auto on = [&] { return F.ctl[0].runPhase != 0 || F.ctl[0].run.kind != RunKind::None; }; o.mode = F.ctl[0].run.kind != RunKind::None ? F.ctl[0].run.hand.order.mode : MV::MoveMode::Free;
            for (int i = static_cast<int>(sec / static_cast<double>(TM::dt)); i > 0 && on(); --i) { const float x = me.c.x, y = me.c.y; me.sneaking = false; F.StepWorld(); const double v = std::hypot(me.c.x - x, me.c.y - y) / static_cast<double>(TM::dt);
                if (v > 1.0) { if (o.first < 0) o.first = F.now - t0; o.facing = me.hx; } o.top = std::max(o.top, v); const bool now = me.hitAt >= 0; o.blows += now && !swung; swung = now; o.left = std::hypot(px - me.c.x, py - me.c.y);
                if (serve) (void)ServiceRun(F, 0); else if (o.left <= 60.0f) over(F); }
            o.over = on() ? -1.0 : F.now - t0; return o; };
        const auto run = [&](RunKind k, bool orders, float px = -600, bool serve = false) { g_runOrders = orders; Body *me, *foe; auto F = scene(me, foe); if (!begin(*F, k, px, 0)) return RunLook{}; return look(*F, *me, px, 0, 12, serve); };

        // ── each run keeps the executor's speed, with --position-road off ──
        float full = 0; { Body *me, *foe; auto F = scene(me, foe); full = me->spec->run; }
        for (const RunKind k : { RunKind::Hide, RunKind::Flee, RunKind::BackOff, RunKind::Step }) {
            const RunLook lab = run(k, false), ord = run(k, true); const RunRow r = RowOf(k); const bool quiet = k != RunKind::BackOff;   // said here again on purpose: the row under test must not be its own judge
            std::printf("      (%s: %.0f units a second as it was, %.0f as an order, first step after %.2f s, there after %.1f s, %d blows on the way)\n", r.name, lab.top, ord.top, ord.first, ord.over, ord.blows);
            row((std::string("runs as orders: ") + r.name + ": he backs away from the foe he faces at the executor's speed, with the position road off; it was his full run").c_str(), near(lab.top, full, 2) && near(ord.top, g_residue.kiteSpeed, 2) && ord.over > 0 && (!quiet || ord.first <= static_cast<double>(g_residue.selectorLag) + 0.1) && ord.mode == (quiet ? MV::MoveMode::GoTo : MV::MoveMode::Kite));
            row((std::string("... ") + r.name + (quiet ? ": he begins no blow at the foe beside him, and still faces him" : ": he goes on striking at the foe beside him")).c_str(), (quiet ? ord.blows == 0 : ord.blows > 0) && ord.facing > 0.5f); }
        row("... toward the foe and past him he goes at his full run", near(run(RunKind::Flee, true, 700).top, full, 2));
        {   g_moveCaps.disengage = true; const RunLook f = run(RunKind::Flee, true), b = run(RunKind::BackOff, true); g_moveCaps = StrictCaps{};
            row("... once Harbinger lets him turn away (--move-caps disengage) a flee is a full run with his back to the foe; a back-off still faces him", near(f.top, full, 2) && f.facing < -0.5f && near(b.top, g_residue.kiteSpeed, 2) && b.facing > 0.5f); }
        {   const RunLook b = run(RunKind::BackOff, true, -600, true), f = run(RunKind::Flee, true, -600, true); row("... a back-off that is not there after 5 s is over, as before, and a flee ends 90 units from its point", near(b.over, 3.4, 1.7) && b.over > 0 && f.over > 0 && f.left <= 90 && f.left > 60); }

        // ── a second order waits, and his hands wait with it ──
        {   g_runOrders = true; Body *me, *foe; auto F = scene(me, foe); (void)begin(*F, RunKind::BackOff, -200, 0); (void)look(*F, *me, -200, 0, 12, false); foe->c.x = me->c.x + 100; for (int i = 0; i < 200 && me->hitAt >= 0; ++i) F->StepWorld();
            me->actEnd = me->think = F->now; (void)begin(*F, RunKind::Flee, me->c.x - 600, 0); const RunLook s = look(*F, *me, me->c.x - 600, 0, 12, false);
            row("... a second run is carried only after the refile lag, and a quiet one holds his hands meanwhile", s.first >= static_cast<double>(g_residue.refileStall) - 0.02 && s.first <= static_cast<double>(g_residue.refileStall + g_residue.selectorLag) + 0.1 && s.blows == 0); }
        {   g_runOrders = true; Body *me, *foe; auto F = scene(me, foe); (void)begin(*F, RunKind::Flee, -600, 0); MFO::Iaus::Candidate k; k.family = Family::PowerAttack; k.target = foe->c.id; const Fired a = FireRaw(*F, 0, k); over(*F); const Fired b = FireRaw(*F, 0, k);
            row("... his own power attack is refused on a flee, and lands when it is over", a == Fired::Declined && b == Fired::Yes); }
        {   g_runOrders = true; Body *me, *foe; auto F = scene(me, foe); (void)begin(*F, RunKind::Flee, -600, 0); F->StepWorld(); const RunRow r = RowOf(RunKind::Flee); int n = 0; for (; n < 5 && !RunFailed(F->ctl[0]); ++n) (void)StrictBlock(*F, *me, F->ctl[0].run.hand); (void)ServiceRun(*F, 0);
            row("... as many blocks as the game's own row allows end it", n == static_cast<int>(r.maxBlocks) && F->ctl[0].runPhase == 0 && F->ctl[0].run.kind == RunKind::None); }

        // ── regroup ──
        {   Body *me, *foe; g_runOrders = true; auto F = scene(me, foe); F->b[0].c.x = -690; F->b[0].c.y = 100; MFO::Iaus::Candidate k; k.family = Family::Regroup; k.target = F->b[0].c.id; const bool fired = FireRaw(*F, 0, k) == Fired::Yes; const Ctl::Run& r = F->ctl[0].run; const float gx = r.hand.order.p.x, gy = r.hand.order.p.y;
            int way = 0, there = 0; double top = 0, end = -1, loose = -1; float far = 0; bool back = false; bool swung = false, out = false; const double t0 = F->now;
            for (int i = 0; i < static_cast<int>(20 / TM::dt); ++i) { const float x = me->c.x, y = me->c.y; F->StepWorld(); const bool now = me->hitAt >= 0; if (now && !swung) (loose < 0 ? way : there)++; swung = now;
                if (r.hand.phase == StrictPhase::Travelling) top = std::max(top, std::hypot(me->c.x - x, me->c.y - y) / static_cast<double>(TM::dt));
                if (loose < 0 && r.hand.phase == StrictPhase::Loose) { loose = F->now; foe->c.x = gx + 200; foe->c.y = gy; }
                if (loose > 0 && !out && F->now > loose + 2.0) { out = true; foe->c.x = gx + 900; }   // the foe is out of the radius: he does not follow
                if (loose > 0 && r.kind != RunKind::None) far = std::max(far, std::hypot(me->c.x - gx, me->c.y - gy)); if (loose > 0 && r.kind == RunKind::None) { end = F->now; break; } }
            for (int i = 0; i < static_cast<int>(3 / TM::dt); ++i) { F->StepWorld(); back |= std::hypot(me->c.x - gx, me->c.y - gy) > g_residue.regroupFreeU + 50; }
            std::printf("      (regroup: %d blows on the way at %.0f units a second, there after %.1f s, %d blows inside the radius, %.0f units from the point at most, free again %.1f s later)\n", way, top, loose - t0, there, far, end - loose);
            row("regroup: an order to the point beside the player; no blow on the way, though a foe is in reach", fired && way == 0 && near(top, g_residue.kiteSpeed, 2) && loose > 0);
            row("... there he fights as he likes inside the radius and does not follow a foe out of it", there > 0 && far > 60 && far <= g_residue.regroupFreeU + 10);
            row("... for as long as its row says, then he is free", near(end - loose, g_residue.regroupFreeSec, 0.1) && back); }
        {   Body *me, *foe; g_runOrders = true; auto F = scene(me, foe); RunRegroup(*F, 0, -100, 0); for (int i = 0; i < 80 && F->ctl[0].run.hand.phase != StrictPhase::Loose; ++i) F->StepWorld(); foe->c.x = 9000; me->c.x = 400; double t = 0; for (int i = 0; i < 100 && std::hypot(me->c.x + 100, me->c.y) > 91; ++i) { F->StepWorld(); t += TM::dt; }
            row("... thrown out of the radius he is walked back to the point", F->ctl[0].run.kind == RunKind::Regroup && std::hypot(me->c.x + 100, me->c.y) <= 91 && t >= (500 - 91) / static_cast<double>(g_residue.walkBackSpeed)); }
        {   Body *me, *foe; g_runOrders = true; auto F = scene(me, foe); RunRegroup(*F, 0, -600, 0); F->StepWorld(); F->ctl[0].moveUntil = F->now + 2; F->ctl[0].goalX = 0; F->ctl[0].goalY = 800; F->StepWorld(); row("... another move given after it ends it", F->ctl[0].run.kind == RunKind::None); }

        // ── the place he had (the strict road, on open ground) ──
        if (!g_envPool.ByName("mode-open")) (void)LoadFixtures(g_envPool);
        if (const SimEnv* place = g_envPool.ByName("mode-open")) {
            g_v4.env = g_v4.path = true; g_road = Road::Strict; g_runOrders = true;
            static MV::MoveOrder given; static std::uint32_t whom; given = MV::MoveOrder{}; const Tuning& T = *ActiveTuning();
            const auto on = [](Fight& F, Body& x, float px, float py) { EQ::Vec3 at; x.nav = Nav{}; x.nav.tri = EQ::NearestTri(EnvViewOf(F), { px, py, x.c.z }, 200.0f, at); x.c.x = at.x; x.c.y = at.y; x.c.z = at.z; };
            // the pass's stand-in: the order of the row, and none for whom another mover has, as the pass gives none
            const auto put = [&](Body*& me, Body*& foe, float goX, bool leashFree) { FightSpec fs; fs.cls = &cell; fs.seed = 3; fs.foes = { { 0, { 0, 0 } } }; fs.env = place; fs.foeDist = 900; auto F = std::make_unique<Fight>(BuildFight(D, fs, t1)); dress(*F, me, foe);
                on(*F, *me, 1300, 1100); on(*F, *foe, me->c.x + 110, me->c.y); on(*F, F->b[0], me->c.x, me->c.y + 700); whom = me->c.id;
                given.mode = leashFree ? MV::MoveMode::GoTo : MV::MoveMode::Stand; EQ::Vec3 at; given.tri = EQ::NearestTri(EnvViewOf(*F), { me->c.x + goX, me->c.y, me->c.z }, 200.0f, at); given.p = at; given.leashR = T.orderLeash; given.arriveR = T.orderArrive; given.flags = leashFree ? MV::kOrderLeashFree : 0u;
                F->move.s = std::make_unique<MoveState>(); F->move->claim.resize(F->ctl.size()); F->move->force = Force::Stand;
                F->move->forceRule = [](Fight& G, MV::MoveOrder& o) { const std::uint32_t gen = o.gen; const Body* x = G.Find(whom); o = x && MoveBodyTaken(G, *x) ? MV::MoveOrder{} : given; o.gen = gen; }; return F; };
            {   Body *me, *foe; auto F = put(me, foe, 0, false); const MoveClaim& q = F->move->claim[0]; for (int i = 0; i < 100 && q.phase != StrictPhase::Standing; ++i) F->StepWorld(); const bool stood = q.phase == StrictPhase::Standing;
                const float px = me->c.x - 500, py = me->c.y; (void)begin(*F, RunKind::Flee, px, py); bool kept = true; int blows = 0; double t = 0; for (; t < 10 && std::hypot(px - me->c.x, py - me->c.y) > 60; t += TM::dt) { F->StepWorld(); kept &= q.order.mode == MV::MoveMode::Stand; blows += me->hitAt >= 0 && me->actEnd > F->now + 5; }
                const double t0 = F->now; over(*F); on(*F, *foe, me->c.x - 110, me->c.y); const float ax = me->c.x; double off = -1; for (int i = 0; i < 300 && StrictDist(*me, q) > T.orderLeash; ++i) { if (StrictLive(*F, *me) && foe->c.x > px - 300) on(*F, *foe, px - 400, py); F->StepWorld(); if (off < 0 && std::fabs(me->c.x - ax) > 5 && StrictLive(*F, *me)) off = F->now - t0; }
                std::printf("      (the run took %.1f s; his place was carried again %.2f s after it, and he was back on it %.1f s after it)\n", t, off, F->now - t0);
                row("runs as orders: the place he had is kept while the run has him, filed again when it is over (after the refile lag), and he goes back to it", stood && t > 3 && kept && off >= static_cast<double>(g_residue.refileStall) - 0.02 && StrictDist(*me, q) <= T.orderLeash); }
            {   Body *me, *foe; auto F = put(me, foe, 0, false); const MoveClaim& q = F->move->claim[0]; for (int i = 0; i < 100 && q.phase != StrictPhase::Standing; ++i) F->StepWorld(); for (int i = 0; i < 100 && me->hitAt >= 0; ++i) F->StepWorld(); me->actEnd = F->now; me->think = F->now + 1.4;
                (void)begin(*F, RunKind::BackOff, me->c.x - 500, me->c.y); int blows = 0; bool swung = false; for (int i = 0; i < 60; ++i) { F->StepWorld(); if (StrictLive(*F, *me)) foe->c.x = me->c.x + 100; const bool now = me->hitAt >= 0; blows += now && !swung && StrictLive(*F, *me) && F->ctl[0].run.hand.phase == StrictPhase::Travelling; swung = now; }
                row("... a back-off from a place he holds is an order like it: his swings are refused on the way (the game's RunAsOrder)", F->ctl[0].run.ordered && blows == 0 && StrictLive(*F, *me)); }
            {   Body *me, *foe; auto F = put(me, foe, -400, true); const MoveClaim& q = F->move->claim[0]; int way = 0, there = 0; bool swung = false; float far = 0; for (double t = 0; t < 9; t += TM::dt) { const bool loose = q.phase == StrictPhase::Loose; if (loose && foe->c.x != given.p.x + 200) on(*F, *foe, given.p.x + 200, given.p.y); F->StepWorld();
                    const bool now = me->hitAt >= 0; if (now && !swung) { if (loose) ++there; else if (q.phase == StrictPhase::Travelling && StrictLive(*F, *me)) ++way; } swung = now; if (loose) far = std::max(far, StrictDist(*me, q)); }
                std::printf("      (the pass's regroup: %d blows on the way, %d after it, %.0f units from its point at most)\n", way, there, far);
                row("... a regroup order of the movement pass itself is read the same way: there, then free inside the radius", way == 0 && there > 0 && far > 60 && far <= g_residue.regroupFreeU + 10); } }
        else row("the open ground of the place rows is there", false);

        std::tie(g_hitRule, g_ownGuard, g_road, g_foeTarget, g_runOrders, g_moveCaps, g_residue, g_v3) = keep; g_v4.env = env0; g_v4.path = path0;
    }
}
