#pragma once
// iaus_sim/ShipTest.h -- THE SWITCHES THAT MAKE THE LAB THE GAME AS IT SHIPS (slice SG-4, sim-matches-game-plan.md 3.3 to 3.5, iaus-sim-v4.md 35), their rows: `--ship-test`
// prints one line per row and "SHIP-TEST <n> rows, failed <k>" (exit 1 on a failed row). HOST-ONLY. Not part of --util-test: proof.sh compares that text byte for byte.
//   stealth   sneak OFF with the hide road ON: who runs, who stands in the stance, when the blow from stealth lets it go
//   fills     each fill hides its own facts and no other's; casting is told on its own switch
//   guard     what a hit behind the guard costs on the three rule sets and what costs nothing; the empty meter; whose posture meter a world plays
//   leash     the radius from his confidence against numbers worked out by hand from Confidence.h; every number of the game reaches its reader
// The switches are set and put back here, so the answer does not depend on --ship. TO ADD A SWITCH OR A NUMBER: a row that turns it and sees its reader move.
#include "iaus_sim/ModeAccept.h"

namespace Sim {

    inline int RunShipTest(const Data& D, const std::vector<SimClass>& classes) {
        int n = 0, bad = 0; const auto row = [&](const char* what, bool ok) { ++n; if (!ok) ++bad; std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what); };
        const auto near = [](double a, double b, double e) { return std::fabs(a - b) <= e; };
        const auto keep = std::make_tuple(g_sneakInCombat, g_hideRoad, g_stealthG1, g_fillArmor, g_fillHit, g_fillLoss, g_fillSpells, g_fillCasting, g_leashModel, g_chaseMin, g_chaseMax, g_leashMin, g_leashMax, g_classLeash);
        const auto keep2 = std::make_tuple(g_aversionConjurer, g_aversionHealer, g_aimArcher, g_aimScout, g_aimWitchhunter, g_aimRanger, g_aimJaqspur, g_blockHold, g_tauntDuration, g_suppressWindow, g_v3, g_t2);
        const auto keep3 = std::make_tuple(g_blockStamina, g_blockStaggerTerm, g_guardBreak, g_posture, g_ownGuard, g_ownGuardHold);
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
        row("at full health, one even foe: 512 + 0.72 x 3488 = 3023 of 4000", near(leash("warrior", 1, 1), 3023.4, 0.5));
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

        // ── the price of a blocked hit and the posture meter (posture-and-chaos-plan.md 1.6; World.h PayBlock, CanGuard; Load.h ApplyPosture) ──
        {   g_blockStamina = 1; g_blockStaggerTerm = 0; g_guardBreak = 0; g_posture = 2; g_ownGuard = 0; g_ownGuardHold = 2.5f; const bool tail = g_v3.hittail, arc = g_v3.blockdir; g_v3.hittail = false; g_v3.blockdir = true;
            Data W = D; W.poise = PoiseRules{}; W.dfs.on = false;
            const auto rules = [&](float base, float dmg, float stg, float bash) { W.gmst["fStaminaBlockBase"] = base; W.gmst["fStaminaBlockDmgMult"] = dmg; W.gmst["fStaminaBlockStaggerMult"] = stg; W.gmst["fStaminaBashBase"] = bash; ApplyRules(W); };
            // two men face to face, a shield and Block 50 each (blocked share 0.45 + 0.30 x 0.50 = 0.60), 100 stamina of 100, no recovery
            struct Two { Fight F; std::size_t man, foe; Body& m() { return F.b[man]; } Body& f() { return F.b[foe]; } };
            const auto two = [&](float sp, std::uint64_t seed = 7) { Rng R; R.g.seed(seed); Two w{ RandomFight(W, cls("knight"), 3, kBrackets[0], R, t1), 0, 0 }; Fight& F = w.F; F.env = nullptr; w.man = static_cast<std::size_t>(F.ctl[0].body);
                for (std::size_t i = 0; i < F.b.size(); ++i) if (F.b[i].role == Role::Foe) { w.foe = i; break; }
                for (Body* x : { &w.m(), &w.f() }) { auto s = std::make_shared<ActorSpec>(*x->spec); s->shield = true; s->mass = 1; s->hasStyle = true; s->skill[static_cast<std::size_t>(kAvBlock - 6)] = 50; s->melee.dmg = std::max(s->melee.dmg, 5.0f); if (s->melee.TwoH()) s->melee.anim = 1; x->spec = s;
                    x->c.hp = x->c.hpMax = 1e6f; x->c.spMax = 100; x->c.sp = sp; x->regenAt[2] = 1e9; x->act = Act::None; x->actEnd = 0; x->hitAt = -1; x->rangedMode = x->casterMode = false; x->c.z = 0; x->c.y = 0; }
                w.m().c.x = 0; w.f().c.x = 90; Fight::Face(w.m(), 90, 0); Fight::Face(w.f(), 0, 0); w.m().c.targetId = w.f().c.id; w.f().c.targetId = w.m().c.id; F.ctl[0].blockRestUntil = -1; F.ctl[0].drawn = PostureKind::Melee; return w; };
            const auto up = [](Fight& F, Body& x) { x.act = Act::Block; x.blockUntil = x.actEnd = F.now + 5; x.c.blocking = true; x.actIaus = x.ctl >= 0; };   // a follower's is MFO's own
            const auto paid = [&](bool foe) { Two w = two(100); Body& d = foe ? w.f() : w.m(); up(w.F, d); (void)w.F.Physical(foe ? w.m() : w.f(), d, 40, false, false, false); return static_cast<double>(100.0f - d.c.sp); };
            { bool c = true, f = true; g_blockStaggerTerm = 0.25f; const float sets[3][4] = { { 0, 0.10f, 5, 3.65f }, { 10, 0.25f, 5, 17.25f }, { 0, 0.25f, 5, 7.25f } };
              for (const auto& s : sets) { rules(s[0], s[1], s[2], 35); c = c && near(paid(false), static_cast<double>(s[3]), 0.01); f = f && near(paid(true), static_cast<double>(s[3]), 0.01); } g_blockStaggerTerm = 0;
              row("a blocked blow of 40 costs base + mult x 24 + 5 x 0.25: 3.65 with LoreRim's numbers, 17.25 with Tuxborn's, 7.25 with Skyrim.esm's", c); row("... and a foe pays what a follower pays", f); }
            rules(0, 0.25f, 5, 35); row("a plain swing has no stagger figure: 6.00", near(paid(false), 6.0, 0.01));
            { Two w = two(100); up(w.F, w.m()); (void)w.F.Physical(w.f(), w.m(), 40, true, false, false); row("a power attack is blocked less, so it costs less for the same damage", near(100.0 - static_cast<double>(w.m().c.sp), static_cast<double>(6.0f * W.rules.blockPowMult), 0.01)); }
            { const auto scaled = [&](bool foe, float k) { Two w = two(100); Body& d = foe ? w.f() : w.m(); (foe ? w.m() : w.f()).dmgScale = k; up(w.F, d); (void)w.F.Physical(foe ? w.m() : w.f(), d, 40, false, false, false); return static_cast<double>(100.0f - d.c.sp); };
              const float one = [&] { Two w = two(100); return w.F.BlockCost(WeaponDamage(W.rules, *w.f().spec, w.f().spec->melee, false) * Fight::FortifyDmg(w.f(), false, false), 0.6f); }();
              const auto can = [&](float sp, float k) { g_guardBreak = 1; Two w = two(sp); w.f().dmgScale = k; const bool ok = w.F.CanGuard(w.m(), &w.f()); g_guardBreak = 0; return ok; };
              row("a foe three times as strong costs three times as much to block, half as strong half, the same for both sides", near(scaled(false, 3), 18.0, 0.01) && near(scaled(true, 3), 18.0, 0.01) && near(scaled(false, 0.5f), 3.0, 0.01));
              row("... and the stamina for one plain blow of his is three times as much", one > 0.5f && one < 33.0f && can(one + 0.4f, 1) && !can(one + 0.4f, 3) && !can(3 * one - 0.4f, 3) && can(3 * one + 0.4f, 3)); }
            { g_blockStamina = 0; double off = paid(false) + paid(true); g_guardBreak = 1; off += paid(false) + paid(true); g_guardBreak = 0; g_blockStamina = 1; row("with the switch off it costs nothing, guardBreak on or off", off == 0.0); }
            { rules(10, 0.25f, 5, 35); bool kept = true, held = true; Two w = two(100); Fight& F = w.F; MFO::Iaus::Candidate k{}; k.family = MFO::Iaus::Family::Block; for (Body& o : F.b) if (&o != &w.m()) { o.staggerUntil = o.actEnd = 1e9; o.act = Act::None; }
              F.nextPump = 1e9; const double t0 = F.now; while (F.now < t0 + 10.0) { F.ctl[0].blockRestUntil = -1; w.m().think = 1e9; if (F.now >= w.m().blockUntil) { w.m().act = Act::None; w.m().actEnd = 0; held = held && FireRaw(F, 0, k) == Fired::Yes; } F.StepWorld(); w.m().regenAt[2] = 1e9; kept = kept && w.m().c.sp == 100.0f; }
              int raised = 0; for (int i = 0; i < 40; ++i) { Two v = two(100, 1 + static_cast<std::uint64_t>(i)); v.F.StartSwing(v.m(), v.f(), Act::Swing, false); if (v.f().act == Act::Block) { ++raised; kept = kept && v.f().c.sp == 100.0f; } }
              if (std::getenv("SHIP_TEST_WHY")) std::printf("      held %d kept %d raised %d sp %.2f\n", int(held), int(kept), raised, static_cast<double>(w.m().c.sp));
              row("a guard held for 10 s with no blow, and a foe's raise, cost nothing", held && kept && raised > 0); }
            { const auto free = [&](int how) { Two w = two(100); if (how) up(w.F, w.m()); if (how == 1) Fight::Face(w.m(), -90, 0); (void)w.F.Physical(w.f(), w.m(), 40, false, how == 2, false); return w.m().c.sp == 100.0f; };
              row("no guard, a blow from behind it and an arrow cost nothing", free(0) && free(1) && free(2)); }
            rules(0, 0.25f, 5, 35);
            { const auto empty = [&](float sp, int brk) { g_guardBreak = brk; Two w = two(sp); up(w.F, w.m()); (void)w.F.Physical(w.f(), w.m(), 40, false, false, false); const bool guard = w.m().act == Act::Block && w.F.now < w.m().blockUntil; return std::make_tuple(guard, w.m().c.sp, w.F.t.brk, w.m().staggerUntil > w.F.now, w.F.ctl[0].blockRestUntil > w.F.now); };
              row("guardBreak off: with no stamina the guard stands and nothing is charged", empty(0, 0) == std::make_tuple(true, 0.0f, 0L, false, false));
              row("guardBreak model: the blow that takes the last of it drops the guard, no stagger, then the rest", empty(4, 1) == std::make_tuple(false, 0.0f, 1L, false, true) && empty(0, 1) == std::make_tuple(false, 0.0f, 1L, false, true) && empty(50, 1) == std::make_tuple(true, 44.0f, 0L, false, false));
              const auto raise = [&](float sp, int brk) { g_guardBreak = brk; Two w = two(sp); MFO::Iaus::Candidate k{}; k.family = MFO::Iaus::Family::Block; return FireRaw(w.F, 0, k) == Fired::Yes; };
              const float one = [&] { Two w = two(100); return w.F.BlockCost(WeaponDamage(W.rules, *w.f().spec, w.f().spec->melee, false) * Fight::FortifyDmg(w.f(), false, false), 0.6f); }();
              row("MFO's held guard goes up without stamina, as in the game", one > 0.5f && raise(0, 1) && raise(one - 0.4f, 1) && raise(0, 0));
              { g_guardBreak = 1; Two w = two(100); up(w.F, w.m()); Fight& F = w.F; F.now = w.m().blockUntil + 5; w.m().act = Act::None; const double t0 = F.now; int raises = 0, met = 0, idle = 0;   // his stamina held at 0, IAUS asks every 0.1 s, a blow lands every second
                for (int i = 0; i < 600; ++i, F.now = t0 + i * 0.1) { Body& x = w.m(); x.c.sp = 0; if (x.act == Act::Block && F.now >= x.actEnd) { x.act = Act::None; ++idle; } if (F.now >= x.blockUntil) x.c.blocking = false; MFO::Iaus::Candidate k{}; k.family = MFO::Iaus::Family::Block; raises += FireRaw(F, 0, k) == Fired::Yes && x.actEnd == F.now + static_cast<double>(g_blockHold);
                  if (i % 10 == 9) { const long was = F.t.blk; (void)F.Physical(w.f(), x, 1, false, false, false); met += F.t.blk > was; } }
                g_guardBreak = 0; if (std::getenv("SHIP_TEST_WHY")) std::printf("      raises %d, blows met %d, ended without one %d\n", raises, met, idle); row("... and no dead loop: in a minute at no stamina every raise meets a blow, with the rest between", raises >= 15 && raises <= 41 && met >= raises - 1 && idle == 0); }
              g_guardBreak = 1; int up0 = 0, up1 = 0; for (int i = 0; i < 40; ++i) for (int s = 0; s < 2; ++s) { Two v = two(s ? 100.0f : 0.0f, 1 + static_cast<std::uint64_t>(i)); v.F.StartSwing(v.m(), v.f(), Act::Swing, false); (s ? up1 : up0) += v.f().act == Act::Block; }
              row("a man's own AI raises none without stamina for one plain blow", up0 == 0 && up1 > 0); g_guardBreak = 0; }
            { rules(0, 0.25f, 5, 35); Two w = two(100); const float on = w.F.BashCost(); g_blockStamina = 0; const float off = w.F.BashCost(); g_blockStamina = 1; rules(0, 0.10f, 5, 20); row("a bash costs fStaminaBashBase, 20 in the lab before", on == 35.0f && off == 20.0f && w.F.BashCost() == 20.0f); }
            // whose posture meter
            { Data V = W; V.poise = PoiseRules{}; const bool ok = ApplyPosture(V, ""); const std::string label = PostureLabel(V); Rng R; R.g.seed(7); Fight F = RandomFight(V, cls("knight"), 3, kBrackets[0], R, t1); bool all = true; for (const Body& x : F.b) all = all && x.poiseMax > 0.0f;
              row("posture all: a world without a meter gets LoreRim's figures and says so", ok && all && V.poise.toNPC == 1.2f && V.poise.immuneNpc == 2.0f && label == "posture=default(LoreRim, no race or weapon table)");
              Data L = W; L.poise = PoiseRules{}; L.poise.on = true; L.poise.baseMult = 11; L.poise.immuneNpc = 9; const bool own = ApplyPosture(L, "") && L.poise.baseMult == 11.0f && L.poise.immuneNpc == 9.0f && PostureLabel(L).empty(); row("... a list's own settings stand, with no label", own);
              g_posture = 1; Data P = W; P.poise = PoiseRules{}; const bool none = ApplyPosture(P, "") && !P.poise.on; const bool same = ApplyPosture(L, "") && L.poise.on && L.poise.baseMult == 11.0f && L.poise.immuneNpc == 0.0f; g_posture = 0; const bool off = ApplyPosture(L, "") && !L.poise.on; g_posture = 2;
              row("posture list: the lab before (no meter given, no bar on a new stagger); off: no meter at all", none && same && off);
              Data O = W; O.poise = PoiseRules{}; O.poise.stale = "(a planted old file)"; const bool refused = !ApplyPosture(O, ""); g_posture = 1; const bool plays = ApplyPosture(O, ""); g_posture = 2; row("... an old combatmods.json is refused under all and plays under list", refused && plays);
              W.poise = V.poise; Two w = two(100); Fight& G = w.F; Body& x = w.m(); const double t0 = G.now; G.Stagger(x, 1.0f, nullptr); const double end = x.staggerUntil; G.now = end + 1.9; G.Stagger(x, 1.0f, nullptr); const bool barred = x.staggerUntil == end; G.now = end + 2.1; G.Stagger(x, 1.0f, nullptr);
              row("a new stagger is refused for 2.0 s after the last one ended, then taken", end == t0 + 1.0 && barred && x.staggerUntil > end); }
            // a shield's recoil is no stagger: it neither obeys the bar nor starts it
            { Two w = two(100); Fight& G = w.F; Body& x = w.m(); G.Stagger(x, TM::recoil, nullptr, true); const double back = x.staggerUntil; G.now = back + 0.1; G.Stagger(x, 1.0f, nullptr); const bool real = x.staggerUntil == G.now + 1.0;
              G.now = x.staggerUntil + 0.5; const double end = x.staggerUntil; G.Stagger(x, TM::recoil, nullptr, true); const bool thrown = x.staggerUntil > end; G.now = end + 1.9; G.Stagger(x, 1.0f, nullptr); const bool barred = x.staggerUntil < G.now; G.now = end + 2.1; G.Stagger(x, 1.0f, nullptr);
              row("the recoil off a shield gives no immunity: a real stagger lands 0.1 s after it", back > 0 && real); row("... it is thrown back inside the bar too, and does not move the bar", thrown && barred && x.staggerUntil > G.now);
              int hits = 0; bool clean = true; for (int i = 0; i < 40; ++i) { Two v = two(100, 1 + static_cast<std::uint64_t>(i)); up(v.F, v.m()); (void)v.F.Physical(v.f(), v.m(), 40, false, false, false); if (v.f().staggerUntil > v.F.now) { ++hits; clean = clean && v.f().staggerEnd == 0; } } row("... and a blow on a shield throws him back that way", hits > 0 && hits < 40 && clean); }
            // his own AI's guard (Data.h g_ownGuard)
            {   g_ownGuard = 1; g_guardBreak = 1; const auto own = [&](float lo, float hi, float weap, float t0, float t1, float t2) { W.gmst["fCombatBlockChanceMin"] = lo; W.gmst["fCombatBlockChanceMax"] = hi; W.gmst["fCombatBlockChanceWeaponMult"] = weap; W.gmst["fCombatBlockTimeMin"] = t0; W.gmst["fCombatBlockTimeMid"] = t1; W.gmst["fCombatBlockTimeMax"] = t2; ApplyRules(W); };
                const auto arm = [&](Two& w, float def, bool shield) { for (Body* x : { &w.m(), &w.f() }) { auto s = std::make_shared<ActorSpec>(*x->spec); s->st.def = def; s->shield = shield; x->spec = s; } for (Style& y : w.F.ctl[0].pkg) y.def = def; };
                const auto share = [&](float def, bool shield, bool foe) { Two w = two(100); arm(w, def, shield); Body& x = foe ? w.f() : w.m(); Body& o = foe ? w.m() : w.f(); int up2 = 0; for (int i = 0; i < 20000; ++i) { x.ownGuarded = false; if (w.F.OwnGuard(x, o)) ++up2; x.act = Act::None; x.actEnd = x.blockUntil = 0; } return up2 / 20000.0; };
                own(0, 1, 0.25f, 4, 8, 10000); bool c = true; for (bool foe : { false, true }) c = c && near(share(0.5f, true, foe), 0.5, 0.015) && near(share(0.5f, false, foe), 0.125, 0.01) && near(share(0.24f, false, foe), 0.06, 0.008) && share(0, true, foe) == 0.0; row("his own AI guards at the engine's chance, Vanilla's numbers: 50% with a shield, 12.5% with a weapon at defence 0.5, follower and foe alike", c);
                { Two w = two(100); arm(w, 0.5f, false); Body& x = w.m(); const float cap = w.F.OwnHold(x); own(0.4f, 0.5f, 1, 1.25f, 2.5f, 5); const float mid = w.F.OwnHold(x); arm(w, 0, false); const float lo = w.F.OwnHold(x); g_ownGuardHold = 10; arm(w, 1, false); const float hi = w.F.OwnHold(x); g_ownGuardHold = 2.5f;
                  row("... LoreRim's: 45% either way, for 1.25 to 5 s by his defence under the cap of 2.5 s", near(share(0.5f, true, false), 0.45, 0.015) && near(share(0.5f, false, true), 0.45, 0.015) && cap == 2.5f && mid == 2.5f && lo == 1.25f && hi == 5.0f); }
                own(1, 1, 1, 4, 8, 10000);   // he always wants to: what keeps him from it
                const auto want = [&](auto&& f) { Two w = two(100); arm(w, 0.5f, true); f(w); const bool a = w.F.OwnGuard(w.m(), w.f()); return a; };
                row("no guard of his own with a cast or a stream on his left hand, a bow drawn or spells in his hands", want([](Two&) {}) && !want([](Two& w) { w.m().stream.live = true; }) && !want([](Two& w) { w.m().act = Act::Cast; w.m().actEnd = w.F.now + 1; }) && !want([](Two& w) { w.F.ctl[0].drawn = PostureKind::Bow; }) && !want([](Two& w) { w.F.ctl[0].drawn = PostureKind::None; }));
                row("... nor against an archer, a caster, a man who guards, flees or looks away, nor without stamina", !want([](Two& w) { w.f().rangedMode = true; }) && !want([](Two& w) { w.f().casterMode = true; }) && !want([](Two& w) { w.f().blockUntil = w.F.now + 1; }) && !want([](Two& w) { w.f().c.fleeing = true; }) && !want([](Two& w) { Fight::Face(w.f(), 180, 0); }) && !want([](Two& w) { w.m().c.sp = 0; }));
                { Two w = two(100); const std::uint32_t id = w.m().c.id; Fight& F = w.F; F.now += 3.7; Two v = two(100); bool same = true, moves = false; for (std::uint32_t k = 0; k < 50; ++k) { same = same && F.EventUnit(w.m(), 1, k) == v.F.EventUnit(v.m(), 1, k); moves = moves || F.EventUnit(w.m(), 1, k) != F.EventUnit(w.m(), 1, k + 1); }
                  F.avSeed ^= 1; row("the draw is of the event, not of the clock: two fights that parted in time draw alike, another fight does not", same && moves && w.m().c.id == id && F.EventUnit(w.m(), 1, 0) != v.F.EventUnit(v.m(), 1, 0));
                  auto r0 = v.F.R.g, v0 = v.F.V.g; for (int i = 0; i < 20; ++i) { v.m().ownGuarded = false; (void)v.F.OwnGuard(v.m(), v.f()); v.f().blockUntil = 0; } row("... and it takes nothing from the fight's own streams", r0 == v.F.R.g && v0 == v.F.V.g); }
                { Two w = two(100); arm(w, 0.5f, true); Fight& F = w.F; for (std::size_t i = 0; i < F.b.size(); ++i) if (i != w.man && i != w.foe) { F.b[i].alive = F.b[i].role == Role::Player; F.b[i].think = 1e9; F.b[i].c.x = 5000; } F.nextPump = 1e9; long g = 0, h = 0, sw = 0; bool u0 = false, u1 = false; const double t0 = F.now;
                  while (F.now < t0 + 40.0) { for (Body* x : { &w.m(), &w.f() }) { x->c.sp = 100; x->c.hp = 1e6f; } F.StepWorld(); const bool q0 = w.m().act == Act::Block, q1 = w.f().act == Act::Block; g += q0 && !u0; h += q1 && !u1; u0 = q0; u1 = q1; sw += w.m().act == Act::Swing || w.m().act == Act::Power || w.m().act == Act::Bash; }
                  if (std::getenv("SHIP_TEST_WHY")) std::printf("      his guards %ld, the foe's %ld, steps in a blow %ld\n", g, h, sw); row("a man who always wants to guard still strikes between two guards, and so does his foe", g >= 3 && h >= 3 && sw > 30); }
                { Two w = two(100); arm(w, 0.5f, true); (void)w.F.OwnGuard(w.m(), w.f()); MFO::Iaus::Candidate k{}; k.family = MFO::Iaus::Family::Block; const bool taken = FireRaw(w.F, 0, k) == Fired::Yes && w.m().actIaus; Two v = two(100); arm(v, 0.5f, true); (void)v.F.OwnGuard(v.m(), v.f()); const bool stood = v.F.now < v.m().blockUntil; v.m().act = Act::Swap; v.F.OwnGuardStep(v.m()); const bool swap = v.m().blockUntil <= v.F.now;
                  Two u = two(100); arm(u, 0.5f, true); (void)u.F.OwnGuard(u.m(), u.f()); u.F.OwnGuardStep(u.m()); const bool keeps = u.F.now < u.m().blockUntil; u.f().c.x = 2000; u.F.OwnGuardStep(u.m()); row("MFO's held guard takes over his own; a weapon swap ends it; so does a foe past the stop distance", taken && stood && swap && keeps && u.m().blockUntil <= u.F.now); }
                { int foe = 0, pc = 0; for (int i = 0; i < 40; ++i) { Two v = two(100, 1 + static_cast<std::uint64_t>(i)); v.F.StartSwing(v.m(), v.f(), Act::Swing, false); foe += v.f().act == Act::Block; Two w = two(100, 1 + static_cast<std::uint64_t>(i)); w.f().role = Role::Player; w.F.StartSwing(w.m(), w.f(), Act::Swing, false); pc += w.f().act == Act::Block; } row("the lab's roll at a foe's swing is off under it, the player model keeps his", foe == 0 && pc > 0); }
                { Two w = two(100); arm(w, 0.5f, true); g_ownGuard = 0; row("lab: nobody's own AI asks", !w.F.OwnGuard(w.m(), w.f())); }
                { Two w = two(0); up(w.F, w.m()); w.m().actIaus = false; (void)w.F.Physical(w.f(), w.m(), 40, false, false, false); row("his own guard broken: down, and MFO's rest after a hold is not started", w.F.t.brk == 1 && !(w.F.now < w.m().blockUntil) && !(w.F.now < w.F.ctl[0].blockRestUntil)); }
                g_ownGuard = 0; g_guardBreak = 0; }
            g_v3.hittail = tail; g_v3.blockdir = arc; }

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
        std::tie(g_blockStamina, g_blockStaggerTerm, g_guardBreak, g_posture, g_ownGuard, g_ownGuardHold) = keep3;
        std::tie(g_aversionConjurer, g_aversionHealer, g_aimArcher, g_aimScout, g_aimWitchhunter, g_aimRanger, g_aimJaqspur, g_blockHold, g_tauntDuration, g_suppressWindow, g_v3, g_t2) = keep2;
        std::printf("SHIP-TEST %d rows, failed %d\n", n, bad); return bad != 0;
    }

}
