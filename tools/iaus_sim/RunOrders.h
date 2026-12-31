#pragma once
// iaus_sim/RunOrders.h -- A RUN IS AN ORDER (switch runOrders, default off; movement-plan.md 2026-12, 4.1 A2 and its table 3). HOST-ONLY. Included by StrictWorld.h.
// off: the four runs (Ctl::runPhase) and the regroup are carried by Fight::RunMove and Brain's own walk, at his full run whichever way he looks, free of every lag.
// on: each is an order the strict executor carries (StrictWorld.h), on EVERY --position-road, off included, with its picks, its lags and its speeds: turned away from the foe he faces he backs off at
// Residue::kiteSpeed until Harbinger can release the aim (H-M3, --move-caps strict,disengage). Nothing here decides: the picks and the ends stay Policy.h's (arrival at 90 units, the caps of 5 to 12 s).
//
//   run          order    his hands
//   hide, step   GoTo     quiet from the first moment (the ch.7 deny), carried or not
//   flee         GoTo     no attack, no hostile spell; his heals and his draughts land
//   back-off     Kite     his own. A blade's: MFO files the plain claim then and he swings on the way, unless an order stands, whose claim refuses his swings while he walks
//   regroup      GoTo     no attack while it carries him; then the LEASHED FREE: he fights as he likes inside Residue::regroupFreeU of the point, past it the next pick walks him back. The pass's
//                         own regroup orders carry the same mark (kOrderLeashFree) and are read by the same lines
// The first four are the game's own rows (native apmf/MoveOrderRules.h kRunRows: mode, arrival radius, how many blocks end the run), read here and not copied. The regroup has no road in MFO yet (M4).
//
// THE PLACE HE HAD (a claim of the movement pass) is kept while a run has him and filed again when it is over (RunOver): on the strict road that costs what every new point costs. The run's pick has
// judged the pursuit leash already, so the leash does not take a run away from him.
// Until an order is carried (Residue::refileStall after a first one) the ENGINE moves him: that is Brain's own combat, with his hands held where the run is a quiet one.
// TO ADD A RUN: its value of RunKind, its row in RowOf, its RunFile where it begins, a row in RunTest.h.
#include "iaus_sim/World.h"
#include "apmf/MoveOrderRules.h"

namespace Sim {

    inline constexpr double kRegroupCapSec = 10.0;   // not there by then: it is given up, as a flee is (Policy.h ServiceRunOnce)
    namespace MOR = MFO::APMFBridge::MoveOrderRules;
    inline constexpr float kRunR = 90.0f;   // Concealment.cpp kRadius: inside it he has arrived (Policy.h ServiceRunOnce asks the same)
    struct RunRow { const char* name; MV::MoveMode mode; float arriveR; std::uint32_t maxBlocks; bool quiet; };
    [[nodiscard]] inline RunRow RowOf(RunKind k) {
        const auto game = [](const char* name, MOR::RunKind g) { const MOR::RunRow& r = MOR::RunRowOf(g); return RunRow{ name, r.mode == MOR::kModeKite ? MV::MoveMode::Kite : MV::MoveMode::GoTo, MOR::RunArriveR(g, kRunR), r.maxBlocks, !r.fights }; };
        switch (k) {
        case RunKind::Hide:    return game("hide", MOR::RunKind::Hide);
        case RunKind::Flee:    return game("flee", MOR::RunKind::Flee);
        case RunKind::BackOff: return game("back-off", MOR::RunKind::BackOff);
        case RunKind::Step:    return game("step", MOR::RunKind::Step);
        default:               return { "regroup", MV::MoveMode::GoTo, kRunR, 2, false }; } }   // MODEL: no road in the game yet
    static_assert(MOR::kModeGoTo == static_cast<std::uint32_t>(MV::MoveMode::GoTo) && MOR::kModeKite == static_cast<std::uint32_t>(MV::MoveMode::Kite));

    [[nodiscard]] inline MoveClaim* PlaceClaim(Fight& F, int ci) { return F.move && static_cast<std::size_t>(ci) < F.move->claim.size() ? &F.move->claim[static_cast<std::size_t>(ci)] : nullptr; }
    [[nodiscard]] inline bool LeashFree(const MV::MoveOrder& o) { return g_runOrders && (o.flags & MV::kOrderLeashFree); }
    // His hands are held by a run (the ch.7 deny), or by a regroup that carries him.
    inline bool RunQuiet(const Fight& F, const Body& x) {
        if (!Fight::RunOn(F, x)) return false; const Ctl::Run& r = F.ctl[static_cast<std::size_t>(x.ctl)].run;
        return RowOf(r.kind).quiet || (r.kind == RunKind::Regroup && r.hand.phase == StrictPhase::Travelling && StrictLive(F, x)); }

    // A back-off that is an order (one stood when it began): his swings are refused while it walks him, his shots and casts pass (MOR::RefusesAttacks).
    inline bool RunNoSwing(const Fight& F, const Body& x) {
        if (!Fight::RunOn(F, x)) return false; const Ctl::Run& r = F.ctl[static_cast<std::size_t>(x.ctl)].run;
        return r.kind == RunKind::BackOff && r.ordered && (r.hand.phase == StrictPhase::Travelling || r.hand.phase == StrictPhase::Returning) && StrictLive(F, x); }
    // Its row's count of blocks is reached: the run has failed.
    [[nodiscard]] inline bool RunFailed(const Ctl& c) { return c.run.kind != RunKind::None && c.run.hand.phase == StrictPhase::Ended; }

    // The run begins at (px, py). What he had filed before counts: a second order pays Residue::refileStall.
    inline void RunFile(Fight& F, int ci, RunKind kind, float px, float py) {
        if (!g_runOrders) return;
        Ctl& c = F.ctl[static_cast<std::size_t>(ci)]; Body& x = F.b[static_cast<std::size_t>(c.body)]; const MoveClaim* place = g_road == Road::Strict ? PlaceClaim(F, ci) : nullptr;
        const bool filed = c.run.hand.filed || (place && place->filed); const double pick = std::max(c.run.hand.nextPick, place ? place->nextPick : 0.0); const std::uint32_t gen = c.run.hand.orderGen;
        c.run.hand = MoveClaim{}; c.run.hand.filed = filed; c.run.hand.nextPick = pick; c.run.kind = kind; c.run.since = F.now; c.run.freeAt = -1.0;
        c.run.ordered = kind != RunKind::BackOff || MOR::RunAsOrder(MOR::RunKind::BackOff, MOR::SwingsOnTheWay(c.drawn == PostureKind::Melee || c.drawn == PostureKind::Silver, false, false), place && place->order.mode != MV::MoveMode::Free && place->phase != StrictPhase::Ended);
        const RunRow row = RowOf(kind); MV::MoveOrder o; o.mode = row.mode; o.p = { px, py, x.c.z }; o.leashR = kRunR; o.arriveR = row.arriveR; o.gen = gen + 1; if (kind == RunKind::Regroup) o.flags = MV::kOrderLeashFree;
        StrictPublish(F, x, c.run.hand, o); }
    // It is over, however it ended: the place he had is filed again.
    inline void RunOver(Fight& F, int ci) {
        Ctl& c = F.ctl[static_cast<std::size_t>(ci)]; if (!g_runOrders || c.run.kind == RunKind::None) return;
        c.run.kind = RunKind::None; Body& x = F.b[static_cast<std::size_t>(c.body)]; x.nav.n = x.nav.i = 0;
        MoveClaim* q = g_road == Road::Strict ? PlaceClaim(F, ci) : nullptr; if (!q) return;
        q->nextPick = std::max(q->nextPick, c.run.hand.nextPick); q->filed = true;
        if (q->order.mode != MV::MoveMode::Free && q->phase != StrictPhase::Ended) { const MV::MoveOrder o = q->order; q->order.mode = MV::MoveMode::Free; StrictPublish(F, x, *q, o); } }
    // Regroup beside this body. Asked again while the same one stands: it goes on.
    inline void RunRegroup(Fight& F, int ci, float px, float py) {
        Ctl::Run& r = F.ctl[static_cast<std::size_t>(ci)].run;
        if (r.kind == RunKind::Regroup && r.hand.phase != StrictPhase::Ended && std::hypot(r.hand.order.p.x - px, r.hand.order.p.y - py) <= g_residue.regroupFreeU) { if (r.freeAt >= 0.0) r.freeAt = F.now; return; }
        F.ctl[static_cast<std::size_t>(ci)].moveUntil = 0; RunFile(F, ci, RunKind::Regroup, px, py); }

    // Once a step, before the feet: the picks of whoever is on a run (the strict road's own step has them already), and the end of a regroup, which no scan serves.
    inline void RunStep(Fight& F) {
        for (std::size_t i = 0; i < F.ctl.size(); ++i) { Ctl& c = F.ctl[i]; Ctl::Run& r = c.run; if (r.kind == RunKind::None) continue; const Body& x = F.b[static_cast<std::size_t>(c.body)];
            r.hand.order.p.z = x.c.z;   // a run's point is a place on the map: the pickers give no height
            if (r.kind != RunKind::Regroup) continue;
            if (F.now < c.moveUntil) { RunOver(F, static_cast<int>(i)); continue; }   // another move was given since (a give ground, the oracle's)
            if (r.hand.phase == StrictPhase::Loose) { if (r.freeAt < 0.0) r.freeAt = F.now; }
            if (!Fight::Up(x) || r.hand.phase == StrictPhase::Ended || (r.freeAt >= 0.0 ? F.now - r.freeAt > static_cast<double>(g_residue.regroupFreeSec) : F.now - r.since > kRegroupCapSec)) RunOver(F, static_cast<int>(i)); }
        if (!(F.env && F.move && g_road == Road::Strict)) StrictStep(F); }

    // Loose inside a radius: does this movement of his own take him out of it?
    [[nodiscard]] inline bool LooseBounds(const Body& x, const MoveClaim& q, float tx, float ty, bool away) {
        const float ox = x.c.x - q.order.p.x, oy = x.c.y - q.order.p.y, dx = tx - x.c.x, dy = ty - x.c.y, l = std::hypot(dx, dy), u = away ? x.spec->run * TM::dt : std::min(l, x.spec->run * TM::dt); if (l < 1e-3f) return false;
        const float now = std::hypot(ox, oy), then = std::hypot(ox + dx / l * u, oy + dy / l * u); return then > g_residue.regroupFreeU && then > now; }
}
