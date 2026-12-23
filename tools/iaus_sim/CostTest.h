#pragma once
// iaus_sim/CostTest.h -- WHAT A SPELL COSTS (slice SG-3, sim-matches-game-plan.md 3.2, iaus-sim-v4.md 34), its rows: `--cost-test` prints one line per row and
// "COST-TEST <n> rows, failed <k>" (exit 1 on a failed row). HOST-ONLY. Not part of --util-test: that text is compared byte for byte by proof.sh.
//   the curve      cast/CostParity.h Factor (the DLL's own text) against numbers worked out by hand, and Data.h EngineCost / SpellPrices against it on a grid
//   who pays what  World.h PickCost / ChargeOf / EngineGate / CostOf, then real casts: a follower, a foe, a summon's kind of body, the player model
//   the books      every class builds the same spells under `lab` and `engine` (trap T4)
// The switches are set and put back here, so the answer does not depend on --ship.
#include "iaus_sim/ModeAccept.h"

namespace Sim {

    inline int RunCostTest(const Data& D, const std::vector<SimClass>& classes) {
        int n = 0, bad = 0; const auto row = [&](const char* what, bool ok) { ++n; if (!ok) ++bad; std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what); };
        const int curve0 = g_costCurve; const float res0 = g_reserve; const bool par0 = g_costParity, cons0 = g_consumables, nov0 = g_novicePerk; const V3 v30 = g_v3; g_novicePerk = false;
        const auto play = [](int curve, bool parity, float reserve = 0.0f) { g_costCurve = curve; g_costParity = parity; g_reserve = reserve; };
        using MFO::CostParity::Curve; using MFO::CostParity::Factor; using MFO::CostParity::CapToPool;
        const auto near = [](double a, double b, double e) { return std::fabs(a - b) <= e; };

        // ── the curve ──
        const Rules van; const Curve npc = NpcCurve(van), pc = PlayerCurve(van), made{ 0.02f, 1.0f, 2.0f };   // Skyrim.esm's two and a made-up one that goes under 0
        const int sk[5] = { 0, 25, 50, 75, 100 };
        const double want[3][5] = { { 0.5, 0.3232233, 0.25, 0.1938138, 0.1464466 }, { 1.0, 0.8350615, 0.7411838, 0.6631389, 0.5938738 }, { 2.0, 1.0, 0.0, -1.0, -2.0 } };
        bool hand = true, table = true; const Curve* cs[3] = { &npc, &pc, &made };
        for (int c = 0; c < 3; ++c) for (int i = 0; i < 5; ++i) hand = hand && near(Factor(*cs[c], sk[i]), want[c][i], 2e-5);
        row("Factor at skill 0, 25, 50, 75, 100 is the hand-worked number on three curves (NPC, player, a made-up one)", hand);
        row("the worked value of the plan: an NPC at skill 50 pays 0.250 of the record cost (the lab's shape said 0.750)", near(Factor(npc, 50), 0.25, 1e-6) && near(SkillCostMult(van, 50.0f), 0.75, 1e-6));
        SimSpell s; s.school = kAvDestruction; play(1, true);
        bool larger = true, noPar = true; double lo = 9, hi = 0;
        for (const Curve& np : { npc, made, Curve{ 0.005f, 0.5f, 1.0f } }) for (const Curve& p2 : { pc, Curve{ 0.0f, 1.0f, 1.0f }, Curve{ 0.01f, 0.5f, 0.9f } }) {
            Rules r; r.costBase = np.base; r.costScale = np.scale; r.costMult = np.mult; r.pcCostBase = p2.base; r.pcCostScale = p2.scale; r.pcCostMult = p2.mult;
            for (int k = 0; k <= 130; ++k) for (const float c0 : { 0.0f, 7.0f, 41.0f, 133.0f, 900.0f }) for (const float perk : { 1.0f, 0.5f }) for (const float frac : { 0.0f, 0.7f }) {
                s.cost0 = c0; const float skill = static_cast<float>(k) + frac, nf = Factor(np, k), pf = Factor(p2, k), E = std::max(0.0f, c0 * nf * perk), P = c0 * pf * perk;
                table = table && EngineCost(r, s, skill, perk) == E;
                g_costParity = true; const Prices a = SpellPrices(r, s, skill, perk, -1.0f);
                larger = larger && a.engine == E && (nf > 1e-4f ? near(a.charge, std::max(E, P), 2e-3 + 1e-5 * std::fabs(P)) : a.charge == E) && a.charge >= E;
                g_costParity = false; const Prices b = SpellPrices(r, s, skill, perk, -1.0f); noPar = noPar && b.engine == E && b.charge == E; } }
        row("EngineCost is max(0, cost x Factor(NPC, the skill as an int) x perk), exactly, on 3 x 3 curves x 131 skills x 5 costs x 2 perks", table);
        row("the charge is the larger of the NPC's and the player's price, never under the engine's", larger); row("parity off: the charge is the engine's price", noPar);
        g_costParity = true; s.cost0 = 100; for (int k = 15; k <= 100; ++k) { const double q = 100.0 * SkillCostMult(van, static_cast<float>(k)) / SpellPrices(van, s, static_cast<float>(k), 1.0f, 0.0f).charge; lo = std::min(lo, q); hi = std::max(hi, q); }
        row("a follower's price before the fix over the price now, Skyrim.esm's curves, skill 15 to 100: 0.98 to 1.09 (the plan's table)", near(lo, 0.98, 0.005) && near(hi, 1.09, 0.005));
        { SimSpell p = s; p.school = -1; const Prices q = SpellPrices(van, p, 60.0f, 1.0f, 0.0f); row("a spell of no magic school has no curve and no player price (CostParity.cpp Compute)", q.engine == 100.0f && q.charge == 100.0f); }

        // ── the cap (tools/iaus_harness CostCapRows' cases, through the lab's reader) ──
        play(1, true); const bool cap0 = CappedPrice(40, 70, 60) == 59.5f && CappedPrice(20, 30, 60) == 30.0f && CappedPrice(70, 150, 60) == 70.0f && CappedPrice(40, 40, 30) == 40.0f && CappedPrice(59.8f, 90, 60) == 59.8f;
        g_reserve = 0.25f; const bool cap1 = CappedPrice(40, 70, 60) == 44.5f && CappedPrice(46, 70, 60) == 46.0f; g_reserve = 0.0f;
        row("the pick is capped at his full pool less half a point; an engine price over the pool stays; a reserve of 25% lowers the cap by a quarter of the pool", cap0 && cap1);

        // ── who pays what, in a fight ──
        const std::vector<SimClass> t1(classes.begin(), classes.begin() + 3);
        const SimClass* mage = nullptr; for (const SimClass& c : classes) if (c.name == "mage") mage = &c;
        if (!mage) { row("the mage class is in the table", false); return 1; }
        g_consumables = false; const auto fight = [&](std::uint64_t seed) { Rng R; R.g.seed(seed); return RandomFight(D, *mage, 3, kBrackets[0], R, t1); };
        // The mage with ONE offense spell of these two prices, at `mp` of a pool of 60, a foe in front of him.
        const auto armed = [&](float E, float P, float mp) { Fight F = fight(11); Ctl& c = F.ctl[0]; auto bl = std::make_shared<FollowerBuild>(*c.build); std::size_t si = bl->spells.size();
            for (std::size_t i = 0; i < bl->spells.size(); ++i) if (bl->spells[i].e.source == SpellSource::Spell && bl->spells[i].e.nature == Prune::Nature::Offense) { si = i; break; }
            if (si == bl->spells.size()) { SimSpell x = D.spells.front(); x.e.form = 0x1F00u; bl->spells.push_back(x); c.book.entries.push_back(x.e); c.active.emplace_back(); c.summonUntil.push_back(0.0); }
            SimSpell& q = bl->spells[si]; q.costEngine = E; q.price = P; q.e.nature = Prune::Nature::Offense; q.e.concentration = false; q.e.drop = Prune::Drop::Keep; q.castSec = 0.5f; q.school = kAvDestruction; q.e.selfDelivery = false; q.summon = false; q.reanimate = false; c.book.entries[si] = q.e; c.build = bl;
            Body& x = F.b[static_cast<std::size_t>(c.body)]; x.fx.clear(); x.c.mpMax = 60; x.c.mp = mp; F.RepriceBook(c, x); return std::pair{ std::move(F), si }; };
        const auto foeOf = [](Fight& F) -> Body& { for (Body& o : F.b) if (o.role == Role::Foe) return o; return F.b.back(); };
        const auto cast = [&](Fight& F, std::size_t si) { MFO::Iaus::Candidate k; k.family = Family::CastOffense; k.form = F.ctl[0].book.entries[si].form; k.target = foeOf(F).c.id; return FireRaw(F, 0, k); };
        play(1, true);
        { auto [F, si] = armed(40, 70, 60); Body& x = F.b[static_cast<std::size_t>(F.ctl[0].body)]; const float pick = F.ctl[0].book.entries[si].cost; const Fired f = cast(F, si); const float taken = x.actCost;
          F.ReleaseCast(x, &foeOf(F)); row("a price over his whole pool: he casts when he is full, is asked the whole price and ends at 0", pick == 59.5f && f == Fired::Yes && taken == 70.0f && x.c.mp == 0.0f);
          auto [G, sj] = armed(40, 70, 59); row("... and not one point under full", cast(G, sj) == Fired::Invalid); }
        { auto [F, si] = armed(20, 30, 60); Body& x = F.b[static_cast<std::size_t>(F.ctl[0].body)]; const Fired f = cast(F, si); F.ReleaseCast(x, &foeOf(F)); auto [G, sj] = armed(20, 30, 29);
          row("a price under his pool: it is the pick's cost and the charge (30 of 60; refused at 29 although the engine would let him)", f == Fired::Yes && x.c.mp == 30.0f && cast(G, sj) == Fired::Invalid); }
        { auto [F, si] = armed(20, 30, 60); Snapshot sn; MakeSnapshot(F, 0, sn); const bool a = sn.book.entries[si].cost == 30.0f; F.b[static_cast<std::size_t>(F.ctl[0].body)].c.mpMax = 25; MakeSnapshot(F, 0, sn);
          row("what IAUS is told is the pick's cost, against his pool of THAT moment (trap T5)", a && sn.book.entries[si].cost == 24.5f); }
        { play(1, true, 0.25f); auto [F, si] = armed(40, 70, 60); const float pick = F.ctl[0].book.entries[si].cost; const Fired f = cast(F, si); auto [G, sj] = armed(20, 30, 40);
          const Fired g = cast(G, sj); row("a reserve of 25%: the pick is capped above it, and a cast that would end under it is declined", pick == 44.5f && f == Fired::Yes && g == Fired::Declined); play(1, true); }
        { auto [F, si] = armed(20, 30, 25); const Ctl& c = F.ctl[0]; row("his OWN AI compares the engine's price, the charge is still the player's (the game tops the cast up)", F.EngineGate(c, si) == 20.0f && F.ChargeOf(c, si) == 30.0f); }
        {   // a foe with one spell, by his own AI
            Data E = D; SimSpell z; z.e.name = "bolt"; z.e.nature = Prune::Nature::Offense; z.e.reach = 6000; z.school = kAvDestruction; z.cost0 = z.e.cost = 100; z.dmg = 10; z.castSec = 0.5f; const int id = static_cast<int>(E.foeSpells.size()); E.foeSpells.push_back(z);
            const auto foe = [&](int curve, bool parity, float mp) { play(curve, parity); Fight F = fight(11); F.D = &E; Body& o = foeOf(F); auto sp = std::make_shared<ActorSpec>(*o.spec); sp->spells = { id }; sp->skill[static_cast<std::size_t>(kAvDestruction - 6)] = 50.9f; o.spec = sp;
                o.spellReady.assign(1, 0.0); o.c.mpMax = 200; o.c.mp = mp; o.act = Act::None; Body& t = F.b[0]; t.c.x = o.c.x + 200; t.c.y = o.c.y; t.c.z = o.c.z; F.env = nullptr; F.occ.clear(); const bool did = F.BrainCast(o, &t); return std::pair{ did, did ? o.actCost : -1.0f }; };
            const float due = 100.0f * Factor(NpcCurve(D.rules), 50);   // 25 of 100 with Skyrim.esm's curve, another number on a list (review F7)
            const auto a = foe(1, true, 200), b = foe(1, false, 200), c = foe(0, false, 200), d = foe(1, true, due - 1.0f), e = foe(1, true, due + 1.0f);
            row("a foe at skill 50 pays the engine's price (25 of 100 on Skyrim.esm), never the player's", a.first && a.second == due);
            row("... parity on or off", a == b); row("... the lab took the record cost from him", c.first && c.second == 100.0f); row("... and he casts with a point more than that, not with a point less", e.first && !d.first);
            play(1, true); Fight F = fight(11); F.D = &E; Body& pl = F.b[0]; auto sp = std::make_shared<ActorSpec>(*pl.spec); sp->skill[static_cast<std::size_t>(kAvDestruction - 6)] = 50; pl.spec = sp;
            row("the player model pays the player's curve", F.CostOf(pl, z, 0) == 100.0f * Factor(PlayerCurve(D.rules), 50)); }

        // ── a stream: the game's price is per SECOND (review F1, F2) ──
        // The same mage with a stream of E 20 / P 30 a second (Data.h holds 2 s of it: 40 / 60).
        const auto stream = [&](Prune::Nature na, float mp, float mpMax) { auto [F, si] = armed(40, 60, mp); Ctl& c = F.ctl[0]; auto bl = std::make_shared<FollowerBuild>(*c.build); SimSpell& q = bl->spells[si];
            q.e.concentration = true; q.e.nature = na; q.e.selfDelivery = na == Prune::Nature::Ward; q.castSec = 2.0f; q.e.reach = 6000; q.e.touch = false; q.e.areaUnits = 0; q.areaKind = 0; q.hazard.reset(); q.ctrl = false; q.stagger = false; if (na == Prune::Nature::Ward) q.armor = 40;
            c.book.entries[si] = q.e; c.build = bl; Body& x = F.b[static_cast<std::size_t>(c.body)]; x.c.mpMax = mpMax; x.ctrlLive = true; F.RepriceBook(c, x); F.env = nullptr; F.occ.clear(); Body& o = foeOf(F); o.c.x = x.c.x + 200; o.c.y = x.c.y; o.c.z = x.c.z; o.c.hp = o.c.hpMax = 1e6f; return std::pair{ std::move(F), si }; };
        // Cast it and let it run: what the release took, then what each of the first `n` seconds took (a second = StreamStep at its beat), and whether the stream still stands.
        struct Ran { bool began = false, up = false; float release = 0; std::vector<float> sec; };
        const auto run = [&](Fight& F, std::size_t si, Prune::Nature na, int n) { Ran o; Body& x = F.b[static_cast<std::size_t>(F.ctl[0].body)]; MFO::Iaus::Candidate k; k.family = na == Prune::Nature::Ward ? Family::CastWard : Family::CastOffense; k.form = F.ctl[0].book.entries[si].form; k.target = na == Prune::Nature::Ward ? x.c.id : foeOf(F).c.id;
            o.began = FireRaw(F, 0, k) == Fired::Yes; if (!o.began) return o; float m = x.c.mp; F.ReleaseCast(x, na == Prune::Nature::Ward ? &x : &foeOf(F)); o.release = m - x.c.mp; const double t0 = F.now; x.stream.end = t0 + 60.0;
            for (int i = 0; i < n; ++i) { m = x.c.mp; F.now = t0 + i; if (x.stream.live) F.StreamStep(x); o.sec.push_back(m - x.c.mp); } o.up = x.stream.live; return o; };
        play(1, true); g_v3.hands = true;
        { auto [F, si] = stream(Prune::Nature::Offense, 100, 100); Snapshot sn; MakeSnapshot(F, 0, sn); MFO::Iaus::Candidate k; k.family = Family::CastOffense; k.form = F.ctl[0].book.entries[si].form; k.target = foeOf(F).c.id;
          row("a stream of 30 a second: IAUS is told 30, beside an effect that is per second too", sn.book.entries[si].cost == 30.0f && F.ctl[0].book.entries[si].cost == 30.0f);
          row("... his own AI compares the engine's 20 a second; the 2 s the lab plays at once are charged 60", F.EngineGate(F.ctl[0], si) == 20.0f && F.ChargeOf(F.ctl[0], si) == 60.0f && TrueSpell(F, F.ctl[0], F.b[static_cast<std::size_t>(F.ctl[0].body)], k).mp == 60.0); }
        { auto [F, si] = stream(Prune::Nature::Offense, 30, 100); auto [G, sj] = stream(Prune::Nature::Offense, 29, 100); const Ran a = run(F, si, Prune::Nature::Offense, 2), b = run(G, sj, Prune::Nature::Offense, 1);
          row("... it starts at 30 magicka, not at 29, takes 30 for the first second and ends when he cannot pay the next", a.began && !b.began && a.release == 0.0f && a.sec[0] == 30.0f && a.sec[1] == 0.0f && !a.up); }
        { bool own[2]; float took[2]; for (const bool iaus : { false, true }) { auto [F, si] = stream(Prune::Nature::Offense, 100, 100); (void)run(F, si, Prune::Nature::Offense, 0); Body& x = F.b[static_cast<std::size_t>(F.ctl[0].body)];
              x.stream.iaus = iaus; x.c.mp = 25; F.StreamStep(x); own[iaus] = x.stream.live; took[iaus] = 25 - x.c.mp; }
          row("... at 25 magicka a stream his own AI began runs on (engine's price 20, topped up to what he has), one IAUS began ends", own[0] && took[0] == 25.0f && !own[1] && took[1] == 0.0f); }
        { auto [F, si] = stream(Prune::Nature::Offense, 25, 25); const Ran a = run(F, si, Prune::Nature::Offense, 1); row("... a second that costs more than his whole pool is judged by the cap, for the pick and for the beat alike", F.ctl[0].book.entries[si].cost == 24.5f && a.began && a.sec[0] == 25.0f); }
        { auto [F, si] = stream(Prune::Nature::Ward, 100, 100); const Ran a = run(F, si, Prune::Nature::Ward, 5);
          row("a concentration ward: nothing at the release, 30 for each second it stands, and it ends dry (3 seconds of 100)", a.began && a.release == 0.0f && a.sec == std::vector<float>({ 30, 30, 30, 0, 0 }) && !a.up); }
        { play(0, false); auto [F, si] = stream(Prune::Nature::Ward, 100, 100); F.ctl[0].book.entries[si].cost = 60; const Ran a = run(F, si, Prune::Nature::Ward, 5); row("... the lab took 2 s at the release and nothing after it", a.began && a.release == 60.0f && a.sec == std::vector<float>(5, 0.0f) && a.up); play(1, true); }
        g_v3 = v30;

        // ── what the record costs (review F5): Classify on records of Skyrim.esm ──
        const auto record = [](const char* cast, int stored, bool autoCalc, const char* base, const char* mag, const char* dur) { const std::string t = std::string("{\"edid\":\"x\",\"cost\":") + std::to_string(stored) + ",\"castType\":\"" + cast + "\",\"delivery\":\"Aimed\",\"chargeTime\":0.5,\"range\":0,\"autoCalc\":" + (autoCalc ? "true" : "false")
              + ",\"effects\":[{\"mag\":" + mag + ",\"area\":0,\"dur\":" + dur + ",\"hostile\":true,\"detrimental\":true,\"skill\":\"Destruction\",\"resist\":41,\"minSkill\":25,\"archetype\":0,\"av\":24,\"baseCost\":" + base + "}]}"; JP p{ t }; const J j = p.val(); SimSpell x; Classify(j, x); return x; };
        const auto engineOf = [&](const SimSpell& x) { return x.EngBase() * (x.e.concentration ? 0.5f : 1.0f); };
        { const char* ff = "FireAndForget"; const SimSpell a = record(ff, 41, true, "1.2", "25", "0"), b = record(ff, 655, true, "1.5", "25", "0"), c = record(ff, 655, false, "1.5", "25", "0"), d = record(ff, 0, true, "0.25", "40", "60"), e = record("Concentration", 0, true, "1", "10", "1"), f = record("Concentration", 0, true, "25", "0", "10");
          row("an auto-calc spell costs base x magnitude^1.1: Firebolt 41.4 (stored 41); LightningBoltLeftHand 51.7, whatever the record says (655)", near(engineOf(a), 41.38, 0.05) && near(engineOf(b), 51.73, 0.05) && b.cost0 == 655.0f);
          row("... a spell with the manual cost flag keeps the stored cost", engineOf(c) == 655.0f);
          row("... a duration counts a tenth: Oakflesh is 103.79 (the lab's fallback made it 12.6 times that)", near(engineOf(d), 103.79, 0.02 * 103.79) && d.cost0 > 12.0f * engineOf(d));
          row("... a stream's duration is not read: Healing 12.6 a second (stored 12), Detect Life 25 x 1 whatever its duration", near(engineOf(e), 12.59, 0.02) && near(engineOf(f), 25.0, 1e-3));
          s = b; s.price = s.costEngine = -1; play(1, true); const Prices p = SpellPrices(D.rules, s, 50.0f, 1.0f, 1.0f); play(0, false); const Prices l = SpellPrices(D.rules, s, 50.0f, 1.0f, 77.0f); play(1, true);
          row("... it is the base of what a follower pays and of what a foe pays; the lab's own number is untouched", near(p.engine, 51.73 * Factor(NpcCurve(D.rules), 50), 0.05) && EngineCost(D.rules, s, 50.0f) == p.engine && l.engine == 77.0f && l.charge == 77.0f); }

        // ── cost perks (review F4, F3) ──
        {   Data E = D; SimSpell z; z.e.name = "bolt"; z.e.nature = Prune::Nature::Offense; z.e.reach = 6000; z.school = kAvDestruction; z.cost0 = z.e.cost = 100; z.dmg = 10; z.castSec = 0.5f; const int id = static_cast<int>(E.foeSpells.size()); E.foeSpells.push_back(z);
            const auto paid = [&](std::vector<float> perk, int curve) { play(curve, true); Fight F = fight(11); F.D = &E; Body& o = foeOf(F); auto sp = std::make_shared<ActorSpec>(*o.spec); sp->spells = { id }; sp->spellPerk = std::move(perk); sp->skill[static_cast<std::size_t>(kAvDestruction - 6)] = 50; o.spec = sp;
                o.spellReady.assign(1, 0.0); o.c.mpMax = o.c.mp = 200; o.act = Act::None; Body& t = F.b[0]; t.c.x = o.c.x + 200; t.c.y = o.c.y; t.c.z = o.c.z; F.env = nullptr; F.occ.clear(); return F.BrainCast(o, &t) ? o.actCost : -1.0f; };
            const float full = 100.0f * Factor(NpcCurve(D.rules), 50);
            row("a foe whose own perks halve the spell's cost pays half", paid({ 0.5f }, 1) == 0.5f * full && paid({}, 1) == full); row("... not under the lab's curve", paid({ 0.5f }, 0) == 100.0f); play(1, true); }
        {   Data E = D; const float v = 0.4f; E.pSpellCostNovice.clear(); for (const char* sc : { "Alteration", "Conjuration", "Destruction", "Illusion", "Restoration" }) E.pSpellCostNovice[sc] = v;
            for (SimSpell& x : E.spells) x.novicePerk = x.school >= 18 && x.school <= 22 && x.skillReq <= 0 ? x.school : -1;
            for (auto& kv : E.pSpellCost) std::erase_if(kv.second, [](const auto& t) { return t.first < 1.0f; });   // as compile_world.py writes it: no row for a perk without a skill requirement
            long nov = 0, right = 0, other = 0, moved = 0;
            for (int on = 0; on < 2; ++on) { g_novicePerk = on; play(1, true); for (std::uint64_t sd = 1; sd <= 12; ++sd) { Rng R; R.g.seed(sd); const FollowerBuild f = BuildFollower(E, mage->fam, mage->kit, mage->gate, 10, R, true, nullptr);
                for (const SimSpell& x : f.spells) if (x.e.source == SpellSource::Spell) { const bool n1 = x.novicePerk >= 18; if (on && n1) { ++nov; const float sk = f.spec.Skill(x.EngSchool()); right += x.perkCost == v && x.costEngine == EngineCost(E.rules, x, sk, v) && near(x.e.cost, x.cost0 * SkillCostMult(E.rules, sk) * v, 1e-3); }
                    else if (n1) { ++other; moved += x.perkCost != 1.0f; } } } }
            row("a novice spell pays with the novice perk of the school it names (its book cost too)", nov > 0 && right == nov); row("... and without it when the switch is off", other > 0 && moved == 0); g_novicePerk = false; }

        // ── the stance of a mage who cannot pay (review F6): CombatScan.cpp:1603 forces a class's stance with no look at his magicka, :1614 asks it of a follower without a class only ──
        {   g_v3.stance = true; const auto cast = [&](bool cls, float mp) { auto [F, si] = armed(20, 30, mp); Ctl& c = F.ctl[0]; c.gate.treeOn = cls; c.gate.spellsOnClass = true; c.drawn = PostureKind::None; for (std::size_t i = 0; i < c.book.entries.size(); ++i) if (i != si) c.book.entries[i].drop = Prune::Drop::Unweighted;
                c.book.entries[si].nature = Prune::Nature::Offense; Body& x = F.b[static_cast<std::size_t>(c.body)]; x.act = Act::None; x.stream.live = false; return &F.StyleOf(x) == &c.pkg[2]; };
            play(1, true); row("a mage by class keeps the caster's stance with 25 magicka of 30: his own AI casts on at the engine's 20, as the field log shows", cast(true, 25));
            row("... a follower without a class turns to his blade there, and not while he can pay", !cast(false, 25) && cast(false, 30)); play(0, false); row("... under the lab's costs both do", !cast(true, 19)); g_v3 = v30; play(1, true); }

        // ── the books (trap T4) ──
        bool same = true; long spells = 0; const std::vector<std::string> ensure = { "stream", "healStream" };
        for (const SimClass& c : classes) for (int lv = 5; lv <= 65; lv += 15) for (std::uint64_t sd = 1; sd <= 4; ++sd) { std::vector<std::string> got[3];
            for (int m = 0; m < 3; ++m) { play(m > 0, m == 2); Rng R; R.g.seed(sd * 1000 + static_cast<std::uint64_t>(lv)); const FollowerBuild f = BuildFollower(D, c.fam, c.kit, c.gate, lv, R, true, sd % 2 ? &ensure : nullptr); for (const SimSpell& x : f.spells) got[m].push_back(x.e.name + "/" + std::to_string(x.e.cost)); got[m].push_back(std::to_string(R.g())); }
            same = same && got[0] == got[1] && got[0] == got[2]; spells += static_cast<long>(got[0].size()) - 1; }
        std::printf("      (%ld spells in the books compared)\n", spells);
        row("every class knows the same spells, and draws the same numbers, under lab, engine, and engine with parity", same && spells > 0);
        g_novicePerk = nov0; play(curve0, par0, res0); g_consumables = cons0;
        std::printf("COST-TEST %d rows, failed %d\n", n, bad); return bad != 0;
    }

}
