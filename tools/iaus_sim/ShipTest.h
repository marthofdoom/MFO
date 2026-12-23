#pragma once
// iaus_sim/ShipTest.h -- THE SWITCHES THAT MAKE THE LAB THE GAME AS IT SHIPS (slice SG-4, sim-matches-game-plan.md 3.3 to 3.5, iaus-sim-v4.md 35), their rows: `--ship-test`
// prints one line per row and "SHIP-TEST <n> rows, failed <k>" (exit 1 on a failed row). HOST-ONLY. Not part of --util-test: proof.sh compares that text byte for byte.
//   stealth   sneak OFF with the hide road ON: who runs, who stands in the stance, when the blow from stealth lets it go
//   fills     each fill hides its own facts and no other's; casting is told on its own switch
//   leash     the radius from his confidence against numbers worked out by hand from Confidence.h; every number of the game reaches its reader
// The switches are set and put back here, so the answer does not depend on --ship. TO ADD A SWITCH OR A NUMBER: a row that turns it and sees its reader move.
#include "iaus_sim/ModeAccept.h"

namespace Sim {

    inline int RunShipTest(const Data& D, const std::vector<SimClass>& classes) {
        int n = 0, bad = 0; const auto row = [&](const char* what, bool ok) { ++n; if (!ok) ++bad; std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what); };
        const auto near = [](double a, double b, double e) { return std::fabs(a - b) <= e; };
        const auto keep = std::make_tuple(g_sneakInCombat, g_hideRoad, g_stealthG1, g_fillArmor, g_fillHit, g_fillLoss, g_fillSpells, g_fillCasting, g_leashModel, g_chaseMin, g_chaseMax, g_leashMin, g_leashMax, g_classLeash);
        const auto keep2 = std::make_tuple(g_aversionConjurer, g_aversionHealer, g_aimArcher, g_aimScout, g_aimWitchhunter, g_aimRanger, g_aimJaqspur, g_blockHold, g_tauntDuration, g_suppressWindow, g_v3, g_t2);
        g_fillArmor = g_fillHit = g_fillLoss = g_fillSpells = g_fillCasting = true; g_chaseMin = 600; g_chaseMax = 3000; g_leashMin = 512; g_leashMax = 4000; g_classLeash = 0.5f; g_leashModel = 1; g_v3.chase = true; g_t2.c8 = g_t2.range = g_t2.block = true; g_suppressWindow = 1.5f; SetStealthLevel(3);
        const std::vector<SimClass> t1(classes.begin(), classes.begin() + 3);
        const auto cls = [&](const char* name) -> const SimClass& { for (const SimClass& c : classes) if (c.name == name) return c; std::printf("FAIL  no class %s in the table\n", name); std::exit(1); };
        const auto fight = [&](const SimClass& c, std::uint64_t seed, int br = 0) { Rng R; R.g.seed(seed); return RandomFight(D, c, 3, kBrackets[br], R, t1); };
        const auto me = [](Fight& F) -> Body& { return F.b[static_cast<std::size_t>(F.ctl[0].body)]; };
        const auto foeOf = [](Fight& F) -> Body& { for (Body& o : F.b) if (o.role == Role::Foe) return o; return F.b.back(); };

        // ── the leash (Confidence.h Of and LeashRadius, worked out by hand) ──
        // No foe up = one even foe (Of: `load > 0 ? load : 1`): the multiplier is 0.90 / 1.25 = 0.72. Vitality = 0.75 health + 0.25 stamina.
        const auto alone = [&](const char* name, float hp, float sp) { Fight F = fight(cls(name), 7); for (Body& o : F.b) if (o.role == Role::Foe) o.alive = false; Body& x = me(F); x.c.hp = hp * x.c.hpMax; x.c.sp = sp * x.c.spMax; F.ctl[0].trendCount = 0; return F; };
        const auto leash = [&](const char* name, float hp, float sp) { Fight F = alone(name, hp, sp); return F.LeashOf(me(F), F.ctl[0]); };
        const auto pickLeash = [&](const char* name, float hp, float sp) { Fight F = alone(name, hp, sp); return F.LeashOf(me(F), F.ctl[0], false); };
        row("at full health, one even foe: 512 + 0.72 x 3488 = 3023 of 4000 (the most a fight allows him)", near(leash("warrior", 1, 1), 3023.4, 0.5));
        row("at 20% health and no stamina: 512 + 0.108 x 3488 = 889", near(leash("warrior", 0.2f, 0), 888.7, 0.5));
        { Fight F = alone("warrior", 0.45f, 0); Body& x = me(F); const Ctl& c = F.ctl[0]; F.NoteTrend(x, c); F.now += 1.0; x.c.hp = 0.2f * x.c.hpMax; F.NoteTrend(x, c);   // lost a quarter in a second: rate 0.25 / 5, 4 s to live, the trend's floor 0.30
          row("... and bleeding fast: x 0.30 = 625, near the floor of 512", near(F.LeashOf(x, c), 625.0, 0.5)); }
        { Fight F = alone("warrior", 1, 1); int k = 0; for (Body& o : F.b) if (o.role == Role::Foe) { o.alive = true; o.c.level = me(F).c.level; o.c.hp = me(F).c.hpMax; ++k; } const float of = std::clamp(0.90f / (1.0f + 0.25f * static_cast<float>(k)), 0.15f, 0.90f);
          row("each even foe in the fight draws it in (0.90 over 1 + a quarter per foe)", near(F.LeashOf(me(F), F.ctl[0]), 512.0 + of * 3488.0, 0.5)); }
        row("a short-leash class has half of it", near(leash("knight", 1, 1), 0.5 * 3023.4, 0.5)); row("... never under fLeashMin", leash("knight", 0.2f, 0) == 512.0f);
        row("the runs' own picks read it without the class factor (Concealment.cpp:525)", near(pickLeash("knight", 1, 1), 3023.4, 0.5));
        g_classLeash = 0.8f; row("fClassLeashMult reaches it", near(leash("knight", 1, 1), 0.8 * 3023.4, 0.5)); g_classLeash = 0.5f;
        g_leashMin = 700; g_leashMax = 1700; row("fLeashMin and fLeashMax reach it", near(leash("warrior", 1, 1), 1420.0, 0.5) && leash("knight", 1, 1) == 710.0f && leash("knight", 0.2f, 0) == 700.0f); g_leashMin = 512; g_leashMax = 4000;
        { Fight F = alone("warrior", 1, 1); F.ctl[0].leash = 0; const bool none = F.LeashOf(me(F), F.ctl[0]) == 0.0f; F.ctl[0].leash = 300; F.ctl[0].leashScale = 0; row("no leash stays none, and a radius set by hand (a searched pk.leash, a test's) is that radius", none && F.LeashOf(me(F), F.ctl[0]) == 300.0f); }
        { Fight F = alone("warrior", 1, 1); Body& x = me(F); Body& p = F.b[0]; Body& o = foeOf(F); p.c.x = p.c.y = 0; x.c.x = 2600; x.c.y = 0; o.c.x = 3400; o.c.y = 0; x.c.z = p.c.z = o.c.z = 0; F.env = nullptr; const bool full = F.LeashTurn(x, &F.ctl[0], o); x.c.hp = 0.2f * x.c.hpMax; const bool hurt = F.LeashTurn(x, &F.ctl[0], o);
          row("he follows a foe 2600 units from the player at full health and turns back when he is hurt", !full && hurt); }
        g_leashModel = 0; row("the lab's leash is one number whatever his health", leash("warrior", 1, 1) == 2256.0f && leash("warrior", 0.2f, 0) == 2256.0f && leash("knight", 0.2f, 0) == 1128.0f); g_leashModel = 1;

        // ── the other numbers, each at its reader ──
        { const auto cap = [&](float hp) { Fight F = alone("warrior", hp, hp > 0.5f ? 1.0f : 0.0f); return F.ChaseCap(me(F), F.ctl[0]); }; const bool a = near(cap(1), 2328.0, 0.5) && near(cap(0.2f), 859.2, 0.5); g_chaseMin = 100; g_chaseMax = 1100; const bool b = near(cap(1), 820.0, 0.5); g_chaseMin = 600; g_chaseMax = 3000;
          row("the chase cap: 600 + 0.72 x 2400 = 2328 at full health, 859 at 20%, and it follows fChaseMin and fChaseMax", a && b); }
        { g_aversionConjurer = 0.11f; g_aversionHealer = 0.12f; g_aimArcher = 9; g_aimScout = 8; g_aimWitchhunter = 7; g_aimRanger = 6; g_aimJaqspur = 2; const std::vector<SimClass> r = RealClasses(false); const auto of = [&](const char* name) -> const SimClass& { for (const SimClass& c : r) if (c.name == name) return c; return r.front(); };
          row("the aim budgets are the five classes' own keys, nobody else has one", of("archer").aimBudget == 9 && of("scout").aimBudget == 8 && of("witchhunter").aimBudget == 7 && of("ranger").aimBudget == 6 && of("jaqspur").aimBudget == 2 && of("warrior").aimBudget == -1);
          row("the aversion is the Conjurer's and the Healer's own key", of("conjurer").aversion == 0.11f && of("healer").aversion == 0.12f && of("warrior").aversion == 0.0f); }
        { const auto hold = [&](float s) { g_blockHold = s; Fight F = fight(cls("knight"), 7); Body& x = me(F); auto sp = std::make_shared<ActorSpec>(*x.spec); sp->melee.dmg = std::max(sp->melee.dmg, 5.0f); x.spec = sp; F.ctl[0].drawn = PostureKind::Melee; F.ctl[0].blockRestUntil = -1; x.act = Act::None; x.hitAt = -1; x.actIaus = false; MFO::Iaus::Candidate k; k.family = Family::Block;
              if (FireRaw(F, 0, k) != Fired::Yes) return -1.0; const double one = x.blockUntil - F.now; F.now = x.blockUntil - 0.4 * one - 0.01; const bool early = FireRaw(F, 0, k) == Fired::Yes; F.now += 0.02; const double at = F.now; return !early && FireRaw(F, 0, k) == Fired::Yes && near(x.blockUntil - at, one, 1e-9) ? one : -2.0; };
          row("a guard stands fBlockHoldSeconds and is renewed past 60% of it", hold(2.5f) == 2.5 && hold(4.0f) == 4.0); g_blockHold = 2.5f; }
        { const auto pin = [&](float s) { g_tauntDuration = s; for (std::uint64_t sd = 1; sd < 40; ++sd) { Fight F = fight(cls("knight"), sd); Body& x = me(F); Body& o = foeOf(F); o.c.x = x.c.x + 200; o.c.y = x.c.y; o.c.z = x.c.z; o.c.targetId = F.b[0].c.id; x.act = Act::Taunt; x.actTarget = o.c.id; x.hitAt = F.now; F.Resolve(x); if (o.tauntBy == x.c.id && o.tauntUntil > F.now) return o.tauntUntil - F.now; } return -1.0; };
          row("a taunt holds its foe for fTauntDuration", pin(15) == 15.0 && pin(6) == 6.0); g_tauntDuration = 15; }
        { const double a = fight(cls("warrior"), 7).ctl[0].window; g_suppressWindow = 3.0f; row("the commitment window is fSuppressWindow x his temperament (0.88 to 1.12)", a >= 1.5 * 0.88 && a <= 1.5 * 1.12 && near(fight(cls("warrior"), 7).ctl[0].window, 2 * a, 1e-9)); g_suppressWindow = 1.5f; }

        // ── the fills ──
        {   Fight F = fight(cls("mage"), 7); Body& o = foeOf(F); o.c.x = me(F).c.x + 300; o.c.y = me(F).c.y; o.c.z = me(F).c.z; o.act = Act::Cast; o.hitAt = F.now + 1.0; o.rangedMode = true; o.recentDmg = 40; o.burstGross = 11; o.burstMax = 12; o.armorBuff = 200; g_v3.burst = true;
            const auto told = [&]() { Snapshot sn; MakeSnapshot(F, 0, sn); for (const auto& k : sn.foes) if (k.id == o.c.id) { bool sp = false; for (const auto& e : sn.book.entries) sp |= e.measured; return std::array<bool, 6>{ k.armor > 0, k.hit > 0 && k.hitsPerSec > 0 && k.rangedWeapon, k.lossPerSec > 0 && k.grossPerSec > 0 && k.maxHit > 0, sp, k.casting, k.hit > 0 || k.rangedWeapon }; } return std::array<bool, 6>{}; };
            const auto all = told(); if (std::getenv("SHIP_TEST_WHY")) { for (bool q : all) std::printf(" %d", int(q)); std::printf("\n"); } row("with every fill on IAUS is told armor, hit, loss, spells and the cast", all == std::array<bool, 6>{ true, true, true, true, true, true });
            bool own = true; bool* const sw[4] = { &g_fillArmor, &g_fillHit, &g_fillLoss, &g_fillSpells }; for (std::size_t i = 0; i < 4; ++i) { *sw[i] = false; auto want = all; want[i] = false; if (i == 1) want[5] = false; own = own && told() == want; *sw[i] = true; } row("each fill turned off takes its own facts and nothing else", own);
            F.estimates = false; const bool cast = told()[4]; g_fillCasting = false; const bool off = told()[4]; F.estimates = true; const bool off2 = told()[4], hit = told()[1]; g_fillCasting = true; row("casting is told on its own switch, whatever the estimates are", cast && !off && !off2 && hit); }

        // ── the hide road with sneak OFF ──
        g_sneakInCombat = false; g_hideRoad = true; g_stealthG1 = false;
        const SimClass* fleer = nullptr; for (const SimClass& c : classes) if (!fleer && c.gate.disengage && !c.gate.sneakClass && !c.planned) fleer = &c;
        struct Saw { long flees = 0, hides = 0, back = 0, wrong = 0, crouch = 0, open = 0; };
        const auto play = [&](const SimClass& c, int fights, int br) { Saw s; for (int i = 0; i < fights; ++i) { Fight F = fight(c, 100 + static_cast<std::uint64_t>(i), br); IausPolicy P; F.SetArena(); s.open += me(F).sneaking;
                while (!F.over && F.now < 60.0) { if (F.now >= F.nextPump) { F.nextPump += TM::pump; P.Serve(F, F.rr); F.rr = (F.rr + 1) % static_cast<int>(F.ctl.size()); } P.Window(F); F.StepWorld();
                    for (const Ctl& q : F.ctl) { const Body& x = F.b[static_cast<std::size_t>(q.body)]; if (!x.sneaking) continue; if (q.runPhase == 2 || q.runPhase == 5 || q.stanceHeld) ++s.crouch; else ++s.wrong; } }
                s.flees += F.t.flees; s.hides += F.t.hides; s.back += F.t.backOffs; } return s; };
        if (!fleer) row("a disengage class that is no sneak class is in the table", false);
        else { Saw s; for (int b : { 3, 4 }) { const Saw q = play(*fleer, 120, b); s.flees += q.flees; s.crouch += q.crouch; s.wrong += q.wrong; } std::printf("      (%s: %ld flees; %ld steps in the stance)\n", fleer->name.c_str(), s.flees, s.crouch + s.wrong); row("a class that does not sneak flees, and never crouches", s.flees > 0 && s.crouch + s.wrong == 0); }
        { const Saw s = play(cls("mage"), 40, 3); std::printf("      (mage: %ld back-offs)\n", s.back); row("a mage backs off, and never crouches", s.back > 0 && s.crouch + s.wrong == 0); }
        { const Saw s = play(cls("thief"), 40, 3); std::printf("      (thief: %ld hide runs, %ld steps in the stance)\n", s.hides, s.crouch); row("a Thief begins on his feet, runs to hide, and is in the stance only while a hide holds it", s.open == 0 && s.hides > 0 && s.crouch > 0 && s.wrong == 0); }
        { g_hideRoad = false; const Saw s = play(cls("thief"), 6, 3); row("with both off nobody runs and nobody crouches", s.hides + s.flees + s.back + s.crouch + s.wrong + s.open == 0); g_hideRoad = true; }
        {   // the blow from stealth: the stance stands from the pick until the blow resolves
            const auto hidden = [&]() { Fight F = fight(cls("thief"), 7); Body& x = me(F); Ctl& c = F.ctl[0]; x.rec.known = true; x.rec.lost = true; x.rec.level = -5; c.stanceHeld = true; c.runPhase = 0; x.act = Act::None; x.hitAt = -1; x.actIaus = false; x.actEnd = 0; MFO::Iaus::Candidate k; k.family = Family::Attack; k.target = foeOf(F).c.id; const bool ok = Fire(F, 0, k) == Fired::Yes; x.act = Act::None; x.hitAt = -1; return std::pair{ std::move(F), ok }; };
            const auto lap = [&](Fight& F, double dt) { F.now += dt; (void)ServiceRun(F, 0); return F.ctl[0].stanceHeld; };
            const auto swing = [&](Fight& F, Act a, double sec) { Body& x = me(F); x.act = a; x.hitAt = F.now + sec; x.actEnd = F.now + sec; };
            const auto done = [&](Fight& F) { Body& x = me(F); x.act = Act::None; x.hitAt = -1; };
            { auto [F, ok] = hidden(); const bool walk = lap(F, 3.0); swing(F, Act::Swing, 0.5); const bool mid = lap(F, 0.2); done(F); const bool after = lap(F, 0.4); row("a blow from stealth: he keeps the stance on the way to his foe and through the swing, and stands up when it is over", ok && walk && mid && !after); }
            { auto [F, ok] = hidden(); swing(F, Act::Shoot, 0.5); const bool mid = lap(F, 0.2); done(F); const bool fly = lap(F, 1.0), after = lap(F, 1.0); row("... a shot keeps it for 1.5 s more (the arrow is in the air)", ok && mid && fly && !after); }
            { auto [F, ok] = hidden(); swing(F, Act::Shoot, 0.5); (void)lap(F, 0.2); F.ForceDetect(me(F), foeOf(F)); const bool held = F.ctl[0].stanceHeld, after = lap(F, 0.1); row("... his hit ends it at his next lap, not before the hit is scored", ok && held && !after); }
            { auto [F, ok] = hidden(); me(F).rec.lost = false; me(F).rec.level = 50; row("... a foe who sees him before the swing ends it", ok && !lap(F, 0.2)); }
            { g_sneakInCombat = true; auto [F, ok] = hidden(); row("with sneak ON the claim ends at the pick, as before SG-4 (the fight-long stance is what stands)", ok && !F.ctl[0].stanceHeld && F.ctl[0].blow == 0 && F.InStance(me(F))); g_sneakInCombat = false; } }

        std::tie(g_sneakInCombat, g_hideRoad, g_stealthG1, g_fillArmor, g_fillHit, g_fillLoss, g_fillSpells, g_fillCasting, g_leashModel, g_chaseMin, g_chaseMax, g_leashMin, g_leashMax, g_classLeash) = keep;
        std::tie(g_aversionConjurer, g_aversionHealer, g_aimArcher, g_aimScout, g_aimWitchhunter, g_aimRanger, g_aimJaqspur, g_blockHold, g_tauntDuration, g_suppressWindow, g_v3, g_t2) = keep2;
        std::printf("SHIP-TEST %d rows, failed %d\n", n, bad); return bad != 0;
    }

}
