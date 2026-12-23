#pragma once
// iaus_sim/UtilTest.h -- the tune's FOLLOW-UP round (iaus-sim-v4.md 25), its rows: `--util-test` prints one line per row and "UTIL-TEST <n> rows, failed <k>"
// (exit 1 on a failed row). HOST-ONLY.
//   U in marth's order     Oracle.h UtilityTeam / UtilityOrderOk: the three ruled clauses on fights built to be each clause's worst case, the order check
//                          refusing a table that breaks a clause, the knobs by name, the one win predicate (World.h TeamWon) on states.
//   any-class kits         Setup.h KitDraws / FillConsumables: every kind IAUS reads reaches every class, nothing else is drawn, every skill line, the resist
//                          count, the draw is a function of (seed, slot), and --kits v1 is main's draw (a Knight gets no magicka potion).
//   potion effects         World.h Drink / Regen: a Regenerate potion multiplies the pool's own rate and ends with its duration (none under --kits v1);
//                          Invisibility takes him out of every foe group's reach until his attack or its end; a fortify-skill potion works on its own line.
//   protector fights       Setup.h RandomFight: a protector's natural fight has another follower and foes that open on an ally; a non-protector's is main's.
#include "iaus_sim/ModeAccept.h"

namespace Sim {

    inline int RunUtilTest(const Data& D, const std::vector<SimClass>& classes) {
        int n = 0, bad = 0; const auto row = [&](const char* what, bool ok) { ++n; if (!ok) ++bad; std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what); };
        const UtilMode mode0 = g_utilMode; const bool kits0 = g_kitsAny, cons0 = g_consumables, prot0 = g_protectorFights; const UtilityWeights w0 = g_util;
        g_utilMode = UtilMode::Team; g_util = UtilityWeights{};

        // ── U in marth's order ──
        // A fight of the player, the subject, `allies` other followers and one foe of 100 health. Every argument is a share or a count.
        struct UF { bool playerAlive = true; float playerHp = 1, partyHp = 1, foeLeft = 0; long self = 0, ally = 0; int allies = 1; double now = 30; bool lateGroup = false; };
        const auto make = [](const UF& u) { Fight F; F.maxSec = 150; F.now = u.now; F.foeHpTotal = 100;
            F.b.resize(static_cast<std::size_t>(3 + u.allies)); F.b[0].role = Role::Player; F.b[0].alive = u.playerAlive; F.b[0].c.hpMax = 100; F.b[0].c.hp = 100 * u.playerHp;
            for (int i = 0; i <= u.allies; ++i) { Body& x = F.b[static_cast<std::size_t>(1 + i)]; x.role = Role::Follower; x.alive = true; x.ctl = i; x.c.hpMax = 100; x.c.hp = 100 * u.partyHp; x.c.mpMax = 100; x.c.mp = 100;
                F.ctl.emplace_back(); F.ctl.back().body = 1 + i; }
            Body& f = F.b.back(); f.role = Role::Foe; f.c.hpMax = 100; f.c.hp = 100 * u.foeLeft; f.alive = u.foeLeft > 0;
            if (u.lateGroup) { Spawn s; auto sp = std::make_shared<ActorSpec>(); sp->hp = 1; s.spec = sp; F.late.push_back(s); F.foeHpTotal += 1; }
            F.t.downs = u.self; F.t.allyDowns = u.ally; F.t.playerDied = !u.playerAlive; return F; };
        const auto U = [&](const UF& u) { return Utility(make(u)); };
        UF worstWin; worstWin.playerHp = 0.01f; worstWin.partyHp = 0; worstWin.self = 9; worstWin.ally = 9; worstWin.now = 150;
        UF bestLoss; bestLoss.foeLeft = 0.0001f; bestLoss.now = 1;
        row("(a) a won fight with the player alive scores over every lost one: the worst win (player at 1 %, every follower down, out of time) over the best loss (a sliver left, nobody hurt)", U(worstWin) > U(bestLoss));
        { UF a = bestLoss; a.allies = 3; UF b = worstWin; b.allies = 3; row("(a) ... with three other followers too", U(b) > U(a)); }
        { UF dead; dead.playerAlive = false; row("(b) a dead player scores under every won fight, every foe removed", U(dead) < U(worstWin));
          UF live = bestLoss; live.foeLeft = 0.5f; live.playerHp = 0.01f; live.partyHp = 0; live.self = 9; live.ally = 9; UF deadHalf = dead; deadHalf.foeLeft = 0.5f;
          row("(b) ... and under a living player's lost fight that removed as much", U(deadHalf) < U(live));
          // review F4 of cd978c55: under EVERY living outcome. The worst living one: nothing removed, the player at 1 %, every follower down with no
          // health and no magicka, out of time; the best dead one: every foe removed. At the defaults and at the most a --set table may give the dead
          // branch (deadCap just under winFlat and at removed) with the least the living one may have (every other term 0 but winFlat).
          UF worstLive; worstLive.foeLeft = 1; worstLive.playerHp = 0.01f; worstLive.partyHp = 0; worstLive.self = 9; worstLive.ally = 9; worstLive.now = 150;
          const auto Unomp = [&](const UF& u) { Fight F = make(u); for (Body& x : F.b) if (x.role == Role::Follower) x.c.mp = 0; return Utility(F); };
          const bool atDefaults = Unomp(dead) < Unomp(worstLive) && Unomp(dead) < 0.0;
          const UtilityWeights keep = g_util; g_util = UtilityWeights{}; g_util.removed = 39; g_util.deadCap = 39; g_util.winFlat = 40; g_util.winTime = 0; g_util.playerHp = 0; g_util.selfUp = 0.001; g_util.allyUp = 0; g_util.partyHp = 0; g_util.res = 0;
          const bool tableOk = UtilityOrderOk(g_util), atExtreme = Unomp(dead) < Unomp(worstLive); g_util = keep;
          row("(b) a dead player scores under EVERY living outcome: every foe removed, dead, under nothing removed, alive at 1 %, everyone down, no magicka (defaults, and the extreme table)", atDefaults && tableOk && atExtreme); }
        { UF own; own.self = 1; UF al; al.ally = 1; row("(c) one own down costs more than one ally down (one ally)", U(own) < U(al));
          own.allies = al.allies = 2; row("(c) ... and with two allies", U(own) < U(al));
          UF none; row("an own down and an ally down each cost something", U(none) > U(own) && U(none) > U(al)); }
        { UF w; UF l; l.foeLeft = 0.01f; row("the win pays its flat term: a won fight over the same fight a sliver short by more than winFlat", U(w) - U(l) > g_util.winFlat); }
        { UF late; late.lateGroup = true; row("a late group still to come is no win", !TeamWon(make(late)) && TeamWon(make(UF{}))); }
        { Fight F = make(UF{}); F.t.won = false; row("the win is the fight's STATE (a rollout cut at its horizon with every foe down is won)", TeamWon(F) && GenWon(F));
          F.b[0].alive = false; row("... and the player dead is no win, whatever the foes", !TeamWon(F)); }
        { UF u; u.allies = 4; Fight F = make(u); F.t.allyDeaths = 1; F.t.allyDowns = 1; const double dd = Utility(F); F.t.allyDeaths = 0; F.t.allyDowns = 3; const double d3 = Utility(F); F.t.allyDowns = 1; const double d1 = Utility(F);
          row("a down for good counts three downs (as v1)", std::abs(dd - d3) < 1e-9 && d1 > dd); }
        { UtilityWeights a; row("the shipped table is in the order", UtilityOrderOk(a));
          a = {}; a.winFlat = a.playerHp + a.selfUp + a.allyUp + a.partyHp + a.res; const bool c1 = !UtilityOrderOk(a);
          a = {}; a.deadCap = a.winFlat; const bool c2 = !UtilityOrderOk(a);
          a = {}; a.deadCap = a.removed + 1; a.winFlat = a.deadCap + 1; const bool c2b = !UtilityOrderOk(a);
          a = {}; a.allyUp = a.selfUp; const bool c3 = !UtilityOrderOk(a);
          a = {}; a.partyHp = -1; const bool c4 = !UtilityOrderOk(a);
          a = {}; a.deadCap = 0; const bool c2c = !UtilityOrderOk(a);
          row("a table out of the order is refused: (a) win not over the rest, (b) dead cap at the win, over removed or 0, (c) self not over ally, a negative term", c1 && c2 && c2b && c2c && c3 && c4); }
        { const bool s = SetParam("util.winFlat", 41.5) && g_util.winFlat == 41.5 && GetParam("util.winFlat") == 41.5 && SetParam("util.allyUp", 3) && g_util.allyUp == 3 && !SetParam("util.nothing", 1); g_util = UtilityWeights{};
          row("every term is a knob by name (--set util.<name>)", s && std::size(kUtilKnobs) == 9); }
        { Fight F = make(worstWin); g_utilMode = UtilMode::V1; const double v1 = Utility(F); g_utilMode = UtilMode::Team; row("--utility v1 is the v1 objective (another number on the same fight)", std::abs(v1 - UtilityV1(F)) < 1e-12 && std::abs(v1 - Utility(F)) > 1e-6); }

        // ── any-class kits ──
        using MFO::Iaus::BuffKind; const std::vector<SimClass> t1(classes.begin(), classes.begin() + 3);
        const auto clsNamed = [&](const char* s) -> const SimClass* { for (const SimClass& c : classes) if (c.name == s) return &c; return nullptr; };
        const char* names[] = { "knight", "mage", "archer", "thief", "healer" };
        const auto subjectOf = [&](const SimClass& c) { Rng R; R.g.seed(77); g_consumables = false; Fight F = RandomFight(D, c, 3, kBrackets[0], R, t1); return F.ctl[0]; };
        const auto fill = [](Ctl c, std::uint64_t seed) { for (auto& p : c.book.kit.buff) p = MFO::Iaus::PotionBuff{}; FillConsumables(c, seed); return c; };
        g_kitsAny = true; bool everyKind = true, nothingElse = true, resistsOk = true; std::string missing;
        for (const char* nm : names) { const SimClass* sc = clsNamed(nm); if (!sc) { everyKind = false; missing += std::string(nm) + "(no class) "; continue; }
            const Ctl c0 = subjectOf(*sc); std::array<int, MFO::Iaus::kBuffKinds> seen{};
            for (std::uint64_t sd = 1; sd <= 300; ++sd) { const Ctl c = fill(c0, sd); int res = 0;
                for (std::size_t k = 0; k < MFO::Iaus::kBuffKinds; ++k) if (c.book.kit.buff[k].count > 0) { ++seen[k]; res += MFO::Iaus::IsResist(static_cast<BuffKind>(k)); } resistsOk = resistsOk && res <= g_kitDraws.resists; }
            for (std::size_t k = 0; k < MFO::Iaus::kBuffKinds; ++k) { const bool drawn = KitDrawn(static_cast<BuffKind>(k)); if (drawn && !seen[k]) { everyKind = false; missing += std::string(nm) + ":" + std::string(MFO::Iaus::BuffName(static_cast<BuffKind>(k))) + " "; } if (!drawn && seen[k]) nothingElse = false; } }
        row(("every kind IAUS reads reaches every class (knight, mage, archer, thief, healer) " + missing).c_str(), everyKind);
        row("water breathing and the cures are never drawn", nothingElse);
        row("a kit holds at most `resists` resist kinds", resistsOk);
        { bool readsAll = true; for (std::size_t k = 0; k < MFO::Iaus::kBuffKinds; ++k) { const auto K = static_cast<BuffKind>(k); const bool iaus = MFO::Iaus::IsResist(K) || MFO::Iaus::IsFortify(K) || MFO::Iaus::IsRegen(K) || K == BuffKind::Invisibility; readsAll = readsAll && iaus == KitDrawn(K); }
          bool rowsCover = true; for (std::size_t k = 0; k < MFO::Iaus::kBuffKinds; ++k) { if (!KitDrawn(static_cast<BuffKind>(k))) continue; bool in = false; for (const KitRow& r : g_kitDraws.rows) in = in || r.kind == static_cast<BuffKind>(k); rowsCover = rowsCover && in; }
          row("the drawn kinds are exactly the kinds Generate.cpp DrinkBuff reads (resist, fortify, regenerate, invisibility), each with a table row", readsAll && rowsCover); }
        if (const SimClass* k = clsNamed("knight")) { const Ctl c0 = subjectOf(*k); std::array<int, 32> lines{}; bool same = true;
            for (std::uint64_t sd = 1; sd <= 400; ++sd) { const Ctl c = fill(c0, sd); const auto& p = c.book.kit.buff[static_cast<std::size_t>(BuffKind::FortifySkill)]; if (p.count > 0 && p.av >= 0 && p.av < 32) ++lines[static_cast<std::size_t>(p.av)];
                const Ctl d = fill(c0, sd); for (std::size_t q = 0; q < MFO::Iaus::kBuffKinds; ++q) same = same && c.book.kit.buff[q].count == d.book.kit.buff[q].count && c.book.kit.buff[q].magnitude == d.book.kit.buff[q].magnitude && c.buffDur[q] == d.buffDur[q]; }
            bool all = true; for (int av : kKitSkills) all = all && lines[static_cast<std::size_t>(av)] > 0;
            row("FortifySkill reaches every skill line of kKitSkills (one-, two-handed, archery, five schools, sneak)", all);
            row("the draw is a function of (seed, slot): the same kit twice", same);
            { bool stockOk = true; for (int any = 1; any >= 0; --any) { g_kitsAny = any != 0;   // marth 11-30 per-type rule: the per-type stock agrees with the kit, any and v1 kits
                for (std::uint64_t sd = 1; sd <= 300; ++sd) { const Ctl c = fill(c0, sd); const MFO::Iaus::Kit& kk = c.book.kit;
                    for (std::size_t q = 0; q < MFO::Iaus::kBuffKinds; ++q) { const MFO::Iaus::PotionBuff& p = kk.buff[q];
                        stockOk = stockOk && kk.buffTypes.kind[q] == p.count && (p.count <= 0 || kk.buffTypes.Of(static_cast<BuffKind>(q), p.av) == p.count); } } }
              g_kitsAny = true; row("his stock per buff type (Kit::buffTypes) is the kit's count of each kind, FortifySkill on its own skill line, any and v1 kits", stockOk); }
            { bool lineOk = true; for (int any = 1; any >= 0; --any) { g_kitsAny = any != 0;   // review N2: the per-line record the drink side reads is the kit's FortifySkill, on its line only
                for (std::uint64_t sd = 1; sd <= 300; ++sd) { const Ctl c = fill(c0, sd); const MFO::Iaus::Kit& kk = c.book.kit; const MFO::Iaus::PotionBuff& fs = kk.buff[static_cast<std::size_t>(BuffKind::FortifySkill)];
                    for (std::size_t q = 0; q < kk.skillBuff.size(); ++q) { const MFO::Iaus::PotionBuff& ln = kk.skillBuff[q]; const bool mine = fs.count > 0 && MFO::Iaus::SkillLineOf(fs.av) == static_cast<int>(q);
                        lineOk = lineOk && (mine ? ln.form == fs.form && ln.count == fs.count && ln.av == fs.av && ln.value == fs.value : ln.count == 0 && ln.form == 0); } } }
              g_kitsAny = true; row("the per-line FortifySkill record (Kit::skillBuff) is the kit's FortifySkill on its own line, nothing on another, any and v1 kits", lineOk); }
            { const KitDraws keep = g_kitDraws; g_kitDraws.countHi = 20; bool reach = false, hi = true;   // review N4: the follow-up round's kit (FOLLOWUP_FLAGS kit.countHi=20) reaches unlocked stocks
                for (std::uint64_t sd = 1; sd <= 200; ++sd) { const Ctl c = fill(c0, sd); for (std::size_t q = 0; q < MFO::Iaus::kBuffKinds; ++q) { const int n = c.book.kit.buff[q].count; reach = reach || n > 3; hi = hi && n <= 20; } }
              g_kitDraws = keep; row("kit.countHi=20 (the follow-up round's mixed stock, 1..20 per type) draws stocks past the reserve, none past 20", reach && hi); }
            g_kitsAny = false; bool v1mag = false, v1regen = false; for (std::uint64_t sd = 1; sd <= 300; ++sd) { const Ctl c = fill(c0, sd); v1mag = v1mag || c.book.kit.buff[static_cast<std::size_t>(BuffKind::FortifyMagicka)].count > 0; v1regen = v1regen || c.book.kit.buff[static_cast<std::size_t>(BuffKind::RegenHealth)].count > 0; }
            g_kitsAny = true; row("--kits v1 is main's draw: a Knight never gets a magicka or a regeneration potion", !v1mag && !v1regen); }
        { KitDraws k; row("the kit table's range check", KitDrawsOk(k) && !KitDrawsOk([] { KitDraws q; q.countHi = 0; return q; }()) && !KitDrawsOk([] { KitDraws q; q.share = 1.5f; return q; }()) && !KitDrawsOk([] { KitDraws q; q.resists = 6; return q; }())); }

        // ── potion effects ──
        if (const SimClass* k = clsNamed("knight")) {
            Rng R; R.g.seed(5); g_consumables = true; g_kitsAny = true; Fight F0 = RandomFight(D, *k, 3, kBrackets[0], R, t1); g_consumables = false;
            const std::size_t bi = static_cast<std::size_t>(F0.ctl[0].body);
            const auto drink = [&](Fight& F, BuffKind K, float mag, float dur, int av) { Ctl& c = F.ctl[0]; const auto i = static_cast<std::size_t>(K); auto& p = c.book.kit.buff[i]; p.form = 0xFB000000u + static_cast<std::uint32_t>(i); p.count = 1; p.av = av; p.magnitude = mag; p.duration = dur;
                c.buffMag[i] = mag; c.buffDur[i] = dur; Body& x = F.b[bi]; x.act = Act::Drink; x.actSpell = 10 + static_cast<int>(i); x.actTarget = x.c.id; F.Resolve(x); x.act = Act::None; };
            { Fight A = F0, B = F0; for (Fight* G : { &A, &B }) { Body& x = G->b[bi]; x.fx.clear(); x.c.hp = 0.3f * x.c.hpMax; x.regenAt[0] = 0; G->now = 10; }
              drink(B, BuffKind::RegenHealth, 50.0f, 300.0f, -1); const float h0 = A.b[bi].c.hp; for (int t = 0; t < 30; ++t) { A.Regen(A.b[bi]); B.Regen(B.b[bi]); }
              const double ga = A.b[bi].c.hp - h0, gb = B.b[bi].c.hp - h0;
              row("a Regenerate Health potion of 50 multiplies his own health regeneration by 1.5", ga > 0 && std::abs(gb / ga - 1.5) < 1e-3);
              B.now = 10 + 301; const float h1 = B.b[bi].c.hp; B.Regen(B.b[bi]); A.now = B.now; const float a1 = A.b[bi].c.hp; A.Regen(A.b[bi]);
              row("... and ends with its duration (its kit row is no longer active)", std::abs((B.b[bi].c.hp - h1) - (A.b[bi].c.hp - a1)) < 1e-4 && !B.ctl[0].book.kit.buff[static_cast<std::size_t>(BuffKind::RegenHealth)].active); }
            { Fight A = F0, B = F0; for (Fight* G : { &A, &B }) { Body& x = G->b[bi]; x.fx.clear(); x.c.mp = 0.1f * x.c.mpMax; x.regenAt[1] = 0; G->now = 10; }
              drink(B, BuffKind::RegenMagicka, 30.0f, 300.0f, -1); const float m0 = A.b[bi].c.mp; for (int t = 0; t < 30; ++t) { A.Regen(A.b[bi]); B.Regen(B.b[bi]); }
              row("a Regenerate Magicka potion of 30 multiplies his magicka regeneration by 1.3", A.b[bi].c.mp > m0 && std::abs((B.b[bi].c.mp - m0) / (A.b[bi].c.mp - m0) - 1.3) < 1e-3); }
            { Fight A = F0, B = F0; g_kitsAny = false; for (Fight* G : { &A, &B }) { Body& x = G->b[bi]; x.fx.clear(); x.c.hp = 0.3f * x.c.hpMax; x.regenAt[0] = 0; G->now = 10; }
              drink(B, BuffKind::RegenHealth, 50.0f, 300.0f, -1); for (int t = 0; t < 30; ++t) { A.Regen(A.b[bi]); B.Regen(B.b[bi]); } g_kitsAny = true;
              row("--kits v1 keeps main's Drink: a Regenerate potion does nothing (the gap this round closes)", A.b[bi].c.hp == B.b[bi].c.hp); }
            { Fight G = F0; G.now = 10; Body& x = G.b[bi]; x.fx.clear(); const bool before = G.GroupHas(x) && G.GroupDetects(x);
              drink(G, BuffKind::Invisibility, 0.0f, 15.0f, -1); const bool gone = !G.GroupHas(x) && !G.GroupDetects(x) && x.invisUntil > G.now;
              x.act = Act::Swing; x.actTarget = 0; G.Resolve(x); x.act = Act::None; const bool back = G.GroupHas(x) && x.invisUntil <= G.now;
              row("Invisibility: no foe group has him while it lasts, his attack ends it", before && gone && back);
              Fight H = F0; H.now = 10; Body& y = H.b[bi]; y.fx.clear(); drink(H, BuffKind::Invisibility, 0.0f, 15.0f, -1); H.now = 26; row("... and so does its end", H.GroupHas(y));
              Fight C = F0; C.now = 10; Body& z = C.b[bi]; z.fx.clear(); drink(C, BuffKind::Invisibility, 0.0f, 15.0f, -1); bool castEnds = false;
              for (int si = 0; si < 16 && !castEnds; ++si) if (const SimSpell* s = C.SpellOf(z, si)) { (void)s; z.act = Act::Cast; z.actSpell = si; z.actTarget = z.c.id; z.actCost = 0; C.ReleaseCast(z, &z); z.act = Act::None; castEnds = z.invisUntil <= C.now; break; }
              row("... and so does a cast (when he knows a spell)", castEnds || C.SpellOf(z, 0) == nullptr);
              Fight S = F0; S.now = 10; Body& q = S.b[bi]; q.fx.clear(); q.stealthy = true; q.rec.known = true; q.rec.lost = false; q.rec.level = 100; drink(S, BuffKind::Invisibility, 0.0f, 15.0f, -1);
              row("... a sneaker's group record loses him at once (as the cloak does)", q.rec.lost && !S.GroupHas(q)); }
            { Fight G = F0; G.now = 10; Body& x = G.b[bi]; x.fx.clear(); drink(G, BuffKind::FortifySkill, 30.0f, 60.0f, 20);
              const bool school = std::abs(Fight::SchoolCostMult(x, 20) - 0.7f) < 1e-6 && Fight::SchoolCostMult(x, 18) == 1.0f && Fight::FortifyDmg(x, false, false) == 1.0f && Fight::FortifyDmg(x, true, false) == 1.0f;
              Fight H = F0; H.now = 10; Body& y = H.b[bi]; y.fx.clear(); drink(H, BuffKind::FortifySkill, 30.0f, 60.0f, 6);
              const bool oneHand = std::abs(Fight::FortifyDmg(y, false, false) - 1.3f) < 1e-6 && Fight::FortifyDmg(y, false, true) == 1.0f && Fight::FortifyDmg(y, true, false) == 1.0f;
              Fight S = F0; S.now = 10; Body& z = S.b[bi]; z.fx.clear(); drink(S, BuffKind::FortifySkill, 25.0f, 60.0f, 15);
              Fight V = F0; V.now = 10; Body& v = V.b[bi]; v.fx.clear(); g_kitsAny = false; drink(V, BuffKind::FortifySkill, 30.0f, 60.0f, 20); g_kitsAny = true;
              row("a fortify-skill potion works on its own line: a school's spell cost, one-handed blows only, sneak skill; v1's works on every weapon",
                  school && oneHand && Fight::FortifyOn(z, 15) == 25.0f && Fight::FortifyDmg(z, false, false) == 1.0f && std::abs(Fight::FortifyDmg(v, true, false) - 1.3f) < 1e-6); }
        } else row("the knight class is in the table", false);

        // ── protector fights ──
        if (const SimClass* k = clsNamed("knight"); k && clsNamed("archer")) { const SimClass* a = clsNamed("archer");
            g_protectorFights = true; bool mate = true, onAlly = true, onePlus = false;
            for (int f = 0; f < 40; ++f) { Rng R; R.g.seed(1000 + static_cast<std::uint64_t>(f)); const Fight F = RandomFight(D, *k, 3, kBrackets[0], R, t1); mate = mate && F.Followers().size() >= 2; int foes = 0, on = 0;
                for (const Body& x : F.b) if (x.role == Role::Foe) { ++foes; const Body* t = F.Find(x.c.targetId); on += t && (t->role == Role::Player || (t->role == Role::Follower && t->ctl > 0)); }
                if (foes >= 2) { onePlus = true; onAlly = onAlly && on >= 1; } }
            row("a protector's natural fight has another follower, and with two foes or more one opens on an ally", mate && onAlly && onePlus && GenProtects(*k));
            bool same = true; for (int f = 0; f < 20; ++f) { Rng R1, R2; R1.g.seed(2000 + static_cast<std::uint64_t>(f)); R2.g.seed(2000 + static_cast<std::uint64_t>(f)); g_protectorFights = true; const Fight A = RandomFight(D, *a, 3, kBrackets[0], R1, t1);
                g_protectorFights = false; const Fight B = RandomFight(D, *a, 3, kBrackets[0], R2, t1); same = same && A.b.size() == B.b.size() && A.ctl.size() == B.ctl.size();
                for (std::size_t i = 0; same && i < A.b.size(); ++i) same = A.b[i].c.targetId == B.b[i].c.targetId && A.b[i].c.hpMax == B.b[i].c.hpMax; }
            row("a non-protector's natural fight is main's with the switch on or off", same && !GenProtects(*a));
            g_protectorFights = false; bool solo = false; for (int f = 0; f < 40 && !solo; ++f) { Rng R; R.g.seed(1000 + static_cast<std::uint64_t>(f)); solo = RandomFight(D, *k, 3, kBrackets[0], R, t1).Followers().size() == 1; }
            row("--protector-fights off is main's draw (a Knight is alone with the player in some)", solo); }
        else row("the knight and archer classes are in the table", false);

        {   // sim batch T2: the shape match (Playstyles.h ShapeMatchBands), on two made-up bands (one card in force, any reference player)
            const std::vector<Band> bs = { Band{ "x", -kOpen, 20.0, "" }, Band{ "y", 40.0, kOpen, "" } };
            const auto M = [](double x, double y) { return std::map<std::string, double>{ { "x", x }, { "y", y } }; };
            row("shape: IAUS equal to the oracle outside the card is 100", std::fabs(ShapeMatchBands(bs, M(60, 10), M(60, 10)) - 100.0) < 1e-9);
            row("shape: IAUS inside the card is 100 whatever the oracle", std::fabs(ShapeMatchBands(bs, M(10, 50), M(90, 0)) - 100.0) < 1e-9);
            const double a = ShapeMatchBands(bs, M(26, 40), M(23, 40)), b = ShapeMatchBands(bs, M(29, 40), M(23, 40)), c = ShapeMatchBands(bs, M(29, 40), M(29, 40));
            row("shape: it falls with distance from both the card and the oracle", a < 100.0 && b < a && c > b);
            row("shape: under half the bands sampled is -1, half is scored", ShapeMatchBands(bs, { { "y", -1.0 } }, M(0, 0)) < 0 && ShapeMatchBands(bs, { { "x", 10.0 } }, {}) == 100.0);
            row("shape: the verdicts follow kShapeGate (no sample, oracle out, IAUS out, ok)", std::string(ShapeVerdict(-1, 90)) == "NO-SAMPLE" && std::string(ShapeVerdict(kShapeGate.oracleMin - 1, 99)) == "ORACLE-OUT"
                && std::string(ShapeVerdict(kShapeGate.oracleMin, kShapeGate.iausMin - 1)) == "IAUS-OUT" && std::string(ShapeVerdict(kShapeGate.oracleMin, kShapeGate.iausMin)) == "OK"); }
        g_utilMode = mode0; g_kitsAny = kits0; g_consumables = cons0; g_protectorFights = prot0; g_util = w0;
        std::printf("UTIL-TEST %d rows, failed %d\n", n, bad); return bad != 0;
    }

}
