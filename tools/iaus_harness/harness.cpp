// tools/iaus_harness -- off-line driver for the IAUS pure core (native/iaus/, card I2).
// RUN: tools/iaus_harness/run.sh   (host g++ or CXX=clang++; builds only the pure core + this file, exit code =
// number of failed checks). Not part of the CMake/CI build: the DLL never links it.
//
// Builds ONLY the pure files (Curves, Catalogue, Score, Decide, Explain, Generate) with a host compiler: no CommonLib,
// no engine, no PCH. Each scenario hand-builds the facts I4 will read in game, runs Decide, and prints the ranked
// list with every consideration ([iaus-why] format), so a curve change can be judged before a field cycle. The
// CHECKs at the end assert the properties the design promises; the exit code is the number that failed.
#include "iaus/Core.h"
#define MFO_COSTPARITY_PURE_ONLY
#include "cast/CostParity.h"   // the charged-cost cap (no engine part)
#include "iaus/Estimate.h"
#include "iaus/Reach.h"      // ruling Q68: the learned swing reach
#include "iaus/ReachBook.h"  // marth 2026-11-17: the per-weapon / per-sequence reach book and its one reader
#include "iaus/SpellWorth.h"  // S11b: the spell-worth reader
#include "iaus/AreaCensus.h"
#include "iaus/Generate.h"   // card I4: the pure candidate generator + the Snapshot it reads
#include "iaus/ExploitPick.h" // act.exploit: the chooser a gambit row uses
#include "iaus/Disengage.h"  // card G3: the pure questions the disengage gate asks
#include "iaus/Reposition.h" // batch I: spell range, back-off, hidden step
#include "iaus/ClassCurves.h" // per-class curve rows (ruling Q-class-curves)
#include "cast/BoundKeep.h"    // the conjured weapon in his hand: kept or let go
#include "cast/PartyGap.h"   // anim-residue A1: the party-fight hold rule
#include "apmf/CastGuardBits.h"   // MFO-B872 11: the ch.25 guard bits
#include "apmf/MoveOrderRules.h"
#include "apmf/MoveClaim.h"        // M1 (S5a): the ch.24 precedence table
#include "cast/SeatRows.h"   // ABI v46 adoption: the seated-row rule, the need of a target, the zero-effect reading rules
#include "cast/SummonRule.h" // 86e3e89w7 S1: the per-gambit summon count judge
#include "iaus/LootNeed.h"    // IAUS looting: category + consumable scores (ClickUp 1dfcuabd18f)
#include "iaus/TownNeed.h"    // town redo T1: TownTuning + TownWants
#include "iaus/GemWorth.h"    // IAUS gem choice (fix/gem-picker)
#include "iaus/SkillGrant.h"  // progression auto skill points + auto perk order (fix/progression-auto-skill, marth 11-30)
#include "selftest/StrictJudge.h" // the movement self-tests' pure judging rules (strict.* melee legs, run.*)
#include "selftest/EquipJudge.h"
#include "selftest/FoeWatchCalc.h"  // foe.watch's pure parts
#include "selftest/FoeProbeCalc.h"  // foe.probe's pure parts
#include "selftest/RunnerCalc.h"    // Waits: foe.probe's own wait reasons
#include "selftest/MeasureStats.h" // the Deck measuring build's pure parts (spread, line budget, pass rule, repeat plan)
#include "../gpu/dllequiv/ViewOf.h"  // MFO-B1002: the kernel views' defaults against the host structs' (the one comparison, shared with the dllequiv fuzz)

#include <limits>
#include <optional>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

int MoveRows(const char* a_golden, bool a_write);   // move_rows.cpp: the movement pass (S1)
int GearRows();                                     // gear_rows.cpp: the gear judge (EQ-2)
int SolidRows();                                    // solid_rows.cpp: the ray against a place's real shapes (RC-S3)
int SidestepRows();                                 // sidestep_rows.cpp: the sidestep's rule text (K1)

using namespace MFO::Iaus;

namespace {

    int g_failed = 0;
    void Check(bool ok, const char* what) {
        std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
        if (!ok) ++g_failed;
    }

    const char* Verdicts[] = { "Act", "Hold", "Idle" };

    // The first try of a decision, or a sentinel that matches no candidate (so a Check fails, never crashes).
    const Step& S0(const Decision& d) {
        static const Step kNone{ 0xFFFF, 0, 0, false };
        return d.order.empty() ? kNone : d.order[0];
    }

    Decision Show(const char* title, const std::vector<Candidate>& c, const Mind& m, const Profile& p, TickIn in,
                  bool why = true) {
        const Tuning& t = DefaultTuning();
        const Decision d = Decide(m, c, p, t, in);
        std::printf("\n=== %s ===\n", title);
        std::printf("[iaus] %s\n", FormatDecision(d, c, t, d.order.empty() ? -1 : 0, {}, 0.0).c_str());
        std::printf("  verdict=%s new=%d order:", Verdicts[static_cast<int>(d.verdict)], d.newDecision ? 1 : 0);
        for (const auto& s : d.order) std::printf(" #%u", static_cast<unsigned>(s.idx));
        std::printf("\n  ranked:\n");
        int i = 0;
        for (const auto& r : d.ranked)
            std::printf("   %2d. %.3f%s  %s\n", ++i, r.score, r.running ? " (running)" : "",
                        Label(c[r.idx]).c_str());
        if (why) {
            std::printf("  [iaus-why] every candidate:\n");
            for (const auto& cand : c)
                std::printf("   %s\n", FormatWhy(cand, m, p, t, in.rapportRank, d.bestHeal).c_str());
        }
        return d;
    }

    // ── fact builders ────────────────────────────────────────────────────────────────────────────────────
    struct Foe {
        const char* name; std::uint32_t id; float dist; float levelRatio; float hp;
        bool onMe, onCompanion, companionTarget, current, caster, unholy;
        float resistFire, resistFrost, resistShock;
    };

    Candidate Offense(const char* spell, std::uint32_t form, RoleTag role, float cost, float reach, const Foe& foe,
                      float resist, float mp, float mpMax) {
        Candidate c;
        c.family = Family::CastOffense; c.role = role; c.form = form; c.target = foe.id;
        c.formName = spell; c.targetName = foe.name;
        auto& f = c.f;
        f.dist = foe.dist; f.reach = reach; f.sight = Sight::Visible;
        f.foeLevelRatio = foe.levelRatio; f.foeHpPct = foe.hp; f.foeCaster = foe.caster;
        f.foeOnMe = foe.onMe; f.foeOnCompanion = foe.onCompanion;
        f.companionTarget = foe.companionTarget; f.currentTarget = foe.current;
        f.cost = cost; f.magicka = mp; f.magickaMax = mpMax; f.selfMagicka = mp / mpMax;
        f.resist = resist;
        return c;
    }

    Candidate Attack(Family fam, const Foe& foe, float reach, bool melee) {
        Candidate c;
        c.family = fam; c.target = foe.id; c.targetName = foe.name;
        auto& f = c.f;
        f.dist = foe.dist; f.reach = reach; f.meleeRange = melee; f.sight = Sight::Visible;
        f.foeLevelRatio = foe.levelRatio; f.foeHpPct = foe.hp; f.foeCaster = foe.caster;
        f.foeOnMe = foe.onMe; f.foeOnCompanion = foe.onCompanion;
        f.companionTarget = foe.companionTarget; f.currentTarget = foe.current;
        f.foeStronger = foe.levelRatio > 1.0f;
        return c;
    }

    Candidate Drink(Family fam, const char* name, std::uint32_t form, int stock, float hp, float st, float mp) {
        Candidate c;
        c.family = fam; c.form = form; c.formName = name;
        c.f.stock = stock; c.f.selfHp = hp; c.f.selfStamina = st; c.f.selfMagicka = mp;
        return c;
    }

    Candidate Heal(const char* spell, std::uint32_t form, float cost, float mp, float mpMax, std::uint32_t who,
                   const char* whoName, float hp, bool isPlayer) {
        Candidate c;
        c.family = Family::CastHeal; c.role = RoleTag::Heal; c.form = form; c.formName = spell;
        c.target = who; c.targetName = whoName;
        auto& f = c.f;
        f.cost = cost; f.magicka = mp; f.magickaMax = mpMax; f.selfMagicka = mp / mpMax;
        f.recipientHp = hp; f.recipientIsPlayer = isPlayer; f.inHealReach = Tri::Yes;
        f.sight = who ? Sight::Visible : Sight::None;
        return c;
    }

    TickIn Tick(std::uint8_t rank, double now = 100.0) {
        TickIn in;
        in.now = now; in.rapportRank = rank; in.commitWindowSec = 1.5; in.seed = 0x5EED0000A2C94ull;
        return in;
    }

    // ── scenarios ────────────────────────────────────────────────────────────────────────────────────────
    void MageLowMagickaFireWeak() {
        // A T1 Mage (tree OFF), rank III, 35/200 magicka, two foes: an Ice Wraith (fire -50, frost immune) on
        // her, and a Bandit on the player. Firebolt costs 30, Ice Spike 48 (cannot afford), Flames/Frostbite 14
        // (650 reach), a Fireball scroll, two magicka potions.
        const float mp = 35.0f, mpMax = 200.0f;
        const Foe wraith{ "Ice Wraith", 0x00023ABE, 900.0f, 1.0f, 0.9f, true, false, false, true, false, false,
                          -50.0f, 100.0f, 0.0f };
        const Foe bandit{ "Bandit", 0x0003DF21, 600.0f, 0.8f, 0.6f, false, true, true, false, false, false,
                          0.0f, 0.0f, 0.0f };
        std::vector<Candidate> c;
        c.push_back(Offense("Firebolt", 0x0012FCD0, RoleTag::Fire, 30, 3000, wraith, wraith.resistFire, mp, mpMax));
        c.push_back(Offense("Firebolt", 0x0012FCD0, RoleTag::Fire, 30, 3000, bandit, bandit.resistFire, mp, mpMax));
        c.push_back(Offense("Ice Spike", 0x0002B96C, RoleTag::Frost, 48, 3000, bandit, 0.0f, mp, mpMax));
        c.push_back(Offense("Frostbite", 0x0002B96B, RoleTag::Frost, 14, 650, wraith, wraith.resistFrost, mp, mpMax));
        c.push_back(Offense("Frostbite", 0x0002B96B, RoleTag::Frost, 14, 650, bandit, 0.0f, mp, mpMax));
        c.push_back(Offense("Flames", 0x00012FCD, RoleTag::Fire, 14, 650, wraith, wraith.resistFire, mp, mpMax));
        c.push_back(Offense("Flames", 0x00012FCD, RoleTag::Fire, 14, 650, bandit, 0.0f, mp, mpMax));
        {
            Candidate s = Offense("Scroll of Fireball", 0x000A44A3, RoleTag::Fire, 0, 3000, wraith, wraith.resistFire,
                                  mp, mpMax);
            s.family = Family::Scroll; s.scrollOf = Family::CastOffense;
            s.f.cost = 0; s.f.stock = 1; s.f.hasArea = true; s.f.foesInArea = 1; s.f.splashSafe = true;
            c.push_back(s);
        }
        c.push_back(Drink(Family::DrinkMagicka, "Potion of Magicka", 0x0003EADF, 2, 0.8f, 0.9f, mp / mpMax));
        c.push_back(Attack(Family::Attack, bandit, 150.0f, true));   // dagger: out of melee reach
        Show("1. Mage low on magicka (35/200) vs a fire-weak foe, rank III", c, Mind{}, Profile{}, Tick(3));

        // The same fight with full magicka: no potion, Ice Spike affordable.
        for (auto& x : c) { x.f.magicka = 200.0f; x.f.selfMagicka = 1.0f; }
        const Decision d1 = Show("1b. Same fight at full magicka (200/200), rank I (no player focus)", c, Mind{},
                                 Profile{}, Tick(1), false);
        Check(!d1.ranked.empty() && c[d1.ranked[0].idx].form == 0x0012FCD0 && c[d1.ranked[0].idx].target == wraith.id,
              "full magicka, rank I: Firebolt on the fire-weak Ice Wraith ranks first");
        const Decision d3 = Show("1c. Same at rank III: no focus on the Bandit a companion fights", c,
                                 Mind{}, Profile{}, Tick(3), false);
        const auto bestOn = [&](const Decision& d, std::uint32_t id) { for (const auto& r : d.ranked) if (c[r.idx].target == id) return r.score; return 0.0f; };
        Check(!d3.ranked.empty() && c[d3.ranked[0].idx].target == wraith.id && bestOn(d3, bandit.id) == bestOn(d1, bandit.id) && bestOn(d3, wraith.id) == bestOn(d1, wraith.id),
              "rank III: a companion's target gets no focus, the weak foe attacking him stays first");
    }

    void MeleeLowHpHeal() {
        // Lydia, T1 Warrior (tree OFF), rank IV, 22% HP, 50% stamina, 50/50 magicka; a Draugr on her.
        const Foe draugr{ "Draugr Wight", 0x0003B547, 120.0f, 1.2f, 0.7f, true, false, true, true, false, true,
                          0.0f, 0.0f, 0.0f };
        const float hp = 0.22f;
        const float emergency = EmergencyLevel(hp);
        auto build = [&](bool healOnClass, bool healMastered) {
            std::vector<Candidate> c;
            Candidate a = Attack(Family::Attack, draugr, 160.0f, true);
            a.f.selfHp = hp;
            c.push_back(a);
            Candidate pa = Attack(Family::PowerAttack, draugr, 160.0f, true);
            pa.f.selfHp = hp; pa.f.selfStamina = 0.5f; pa.f.hardCooldownSec = 10.0f;
            c.push_back(pa);
            c.push_back(Drink(Family::DrinkHealth, "Potion of Health", 0x0003EADE, 1, hp, 0.5f, 1.0f));
            Candidate h = Heal("Healing", 0x00012FCC, 35, 50, 50, 0, "", hp, false);
            h.f.onClass = healOnClass; h.f.fromMastered = healMastered; h.f.emergency = emergency;
            c.push_back(h);
            Candidate fl; fl.family = Family::Retreat; fl.f.selfHp = hp; fl.f.disengageClass = false;
            c.push_back(fl);
            return c;
        };
        std::printf("\n(emergency level at %.0f%% HP = %.2f)\n", hp * 100.0f, emergency);
        const auto cA = build(false, false);
        const Decision dA = Show("2a. Melee at 22% HP, Healing is OFF-class and no mage class mastered (Q34), rank IV",
                                 cA, Mind{}, Profile{}, Tick(4));
        Check(!dA.ranked.empty() && cA[dA.ranked[0].idx].family == Family::DrinkHealth,
              "unmastered off-class heal is invalid: the health potion ranks first");
        const auto cB = build(false, true);
        const Decision dB = Show("2b. Same, a mage class is MASTERED: the heal is valid, scores low, emergency lifts it",
                                 cB, Mind{}, Profile{}, Tick(4));
        Check(!dB.ranked.empty() && cB[dB.ranked[0].idx].family == Family::CastHeal,
              "mastered off-class heal in an emergency outranks the potion (and the potion is vetoed by it)");
        const auto cC = build(true, false);
        const Decision dC = Show("2c. Same, Healing ON-class (a Spellsword-like profile)", cC, Mind{}, Profile{},
                                 Tick(4), false);
        float sB = 0, sC = 0;
        for (const auto& r : dB.ranked) if (cB[r.idx].family == Family::CastHeal) sB = r.score;
        for (const auto& r : dC.ranked) if (cC[r.idx].family == Family::CastHeal) sC = r.score;
        Check(sC > sB, "on-class heal scores above the mastered off-class heal");
    }

    void NearEqualAtEachRank() {
        std::printf("\n=== 3. Near-equal candidates at each rapport rank ===\n");
        // (a) the design's own section 5.1 example, scores 0.80 / 0.72 / 0.65 / 0.55, through SharpPick over a
        // uniform grid of u.
        const float s[] = { 0.80f, 0.72f, 0.65f, 0.55f };
        const Tuning& t = DefaultTuning();
        std::printf("  5.1 table check (design: I 52/27/15/6, II 66/24/10/0, III 80/16/4, IV 98/2, V 100):\n");
        double pI0 = 0, pIV0 = 0;
        for (int r = 0; r < 5; ++r) {
            int hits[4] = {};
            const int N = 100000;
            for (int i = 0; i < N; ++i) ++hits[SharpPick(s, t.sharp[r], (static_cast<float>(i) + 0.5f) / N)];
            std::printf("   rank %-3s %5.1f%% %5.1f%% %5.1f%% %5.1f%%\n", r == 0 ? "I" : r == 1 ? "II" : r == 2 ? "III" : r == 3 ? "IV" : "V",
                        100.0 * hits[0] / N, 100.0 * hits[1] / N, 100.0 * hits[2] / N, 100.0 * hits[3] / N);
            if (r == 0) pI0 = 100.0 * hits[0] / N;
            if (r == 3) pIV0 = 100.0 * hits[0] / N;
        }
        Check(std::abs(pI0 - 52.0) < 1.0 && std::abs(pIV0 - 98.0) < 1.0, "SharpPick reproduces the design's table");

        // (b) a real near-equal fight: two Bandits a step apart, both on the player; Firebolt for either.
        const Foe b1{ "Bandit", 0x0003DF21, 700.0f, 1.0f, 0.8f, false, true, false, true, false, false, 0, 0, 0 };
        const Foe b2{ "Bandit Outlaw", 0x0003DF22, 760.0f, 1.0f, 0.75f, false, true, true, false, false, false, 0, 0, 0 };
        std::vector<Candidate> c;
        c.push_back(Offense("Firebolt", 0x0012FCD0, RoleTag::Fire, 30, 3000, b1, 0, 150, 200));
        c.push_back(Offense("Firebolt", 0x0012FCD0, RoleTag::Fire, 30, 3000, b2, 0, 150, 200));
        c.push_back(Offense("Sparks", 0x0002DD2A, RoleTag::Shock, 14, 650, b1, 0, 150, 200));
        c.push_back(Offense("Frostbite", 0x0002B96B, RoleTag::Frost, 14, 650, b2, 0, 150, 200));
        Show("3b. Near-equal fight, rank III (ranked list)", c, Mind{}, Profile{}, Tick(3), false);
        std::printf("  pick distribution over 2000 fresh decisions (epoch 1..2000):\n");
        for (std::uint8_t r = 1; r <= 5; ++r) {
            std::vector<int> hits(c.size(), 0);
            for (std::uint32_t e = 0; e < 2000; ++e) {
                Mind m; m.epoch = e;
                const Decision d = Decide(m, c, Profile{}, t, Tick(r));
                if (!d.order.empty()) ++hits[d.order[0].idx];
            }
            std::printf("   rank %u:", r);
            for (std::size_t i = 0; i < c.size(); ++i) std::printf("  %s %4.1f%%", Label(c[i]).c_str(), hits[i] / 20.0);
            std::printf("\n");
            if (r == 5) Check(*std::max_element(hits.begin(), hits.end()) == 2000, "rank V always picks the best");
        }
    }

    void PlayerFocus() {
        std::printf("\n=== 4. Player focus (Q35: 1.0/1.1/1.2/1.35/1.5, boost only) ===\n");
        std::vector<Candidate> c;
        c.push_back(Heal("Healing Hands", 0x0002F3B8, 30, 150, 200, 0x00000014, "Player", 0.5f, true));
        c.push_back(Heal("Healing Hands", 0x0002F3B8, 30, 150, 200, 0x000A2C94, "Lydia", 0.5f, false));
        const Tuning& t = DefaultTuning();
        for (std::uint8_t r = 1; r <= 5; ++r) {
            const float sp = ScoreOne(c[0], Mind{}, Profile{}, t, r, 0, nullptr);
            const float sa = ScoreOne(c[1], Mind{}, Profile{}, t, r, 0, nullptr);
            std::printf("   rank %u: heal player %.3f  heal Lydia %.3f  ratio %.2f\n", r, sp, sa, sp / sa);
            if (r == 1) Check(std::abs(sp - sa) < 1e-6f, "rank I: no player focus");
            if (r == 5) Check(std::abs(sp / sa - 1.5f) < 1e-3f, "rank V: x1.5 on the player, ally unchanged");
        }
    }

    void MomentumAndWindow() {
        std::printf("\n=== 5. Momentum and the commitment window (rank V, window 1.5 s) ===\n");
        const Tuning& t = DefaultTuning();
        Tuning noMom = t; noMom.momentum = 1.0f;
        const Foe fa{ "Bandit", 0x0003DF21, 120.0f, 1.0f, 0.8f, true, false, false, false, false, false, 0, 0, 0 };
        Foe fb = fa; fb.name = "Bandit Chief"; fb.id = 0x0003DF30;
        std::vector<Candidate> c{ Attack(Family::Attack, fa, 160, true), Attack(Family::Attack, fb, 160, true) };
        auto line = [&](const char* what, const Decision& d) {
            std::printf("   %-46s verdict=%s first=%-30s new=%d |", what, Verdicts[static_cast<int>(d.verdict)],
                        d.order.empty() ? "-" : Label(c[d.order[0].idx]).c_str(), d.newDecision ? 1 : 0);
            for (const auto& r : d.ranked) std::printf(" %s %.3f%s", c[r.idx].targetName.data(), r.score, r.running ? "(running)" : "");
            std::printf("\n");
        };
        Mind m;
        Decision d = Decide(m, c, Profile{}, t, Tick(5, 10.0));
        line("t=10.0 identical foes", d);
        if (d.order.empty()) { Check(false, "identical attacks clear the act floor"); return; }
        Check(S0(d).idx == 0, "an exact tie goes to the lower (family, form, target) key");
        OnFired(m, c[0], S0(d), 10.0);
        const int runRank = S0(d).rank;

        c[1].f.foeHpPct = 0.3f;   // the Chief is a little more worth finishing (~+5%)
        d = Decide(m, c, Profile{}, t, Tick(5, 10.5));
        line("t=10.5 Chief +5%, momentum x1.25", d);
        Check(d.verdict == Verdict::Act && !d.newDecision && S0(d).idx == 0, "momentum keeps the running attack");
        d = Decide(m, c, Profile{}, noMom, Tick(5, 10.5));
        line("t=10.5 Chief +5%, momentum OFF, in window", d);
        Check(d.verdict == Verdict::Hold && d.order.size() == 1 && S0(d).idx == 0,
              "in the window a gain under the +25% margin holds (suppressed)");
        d = Decide(m, c, Profile{}, noMom, Tick(5, 12.0));
        line("t=12.0 same, momentum OFF, window over", d);
        Check(d.verdict == Verdict::Act && d.newDecision && S0(d).idx == 1, "after the window the better one is picked");

        c[1].f.foeHpPct = 0.02f; c[1].f.foeOnCompanion = true; c[1].f.companionTarget = true; c[1].f.foeCaster = true;   // a big, urgent gain (without the caster it is under the margin: a companion's target gets no focus)
        d = Decide(m, c, Profile{}, t, Tick(5, 10.6));
        line("t=10.6 Chief nearly dead, a caster, a companion's", d);
        Check(d.newDecision && S0(d).idx == 1, "in the window a gain above momentum x margin preempts");
        Check(S0(d).rank < runRank, "the new decision outranks the running one (lower Choice.rank)");
        OnFired(m, c[1], S0(d), 10.6);
        Check(m.epoch == 2 && RankOf(m.epoch) == S0(d).rank, "OnFired adopts the new epoch");

        // Card I6, marth Q67 (closes MFO-B651): a repeat Fired of the SAME decision does not re-anchor the window.
        {
            Mind q;
            std::vector<Candidate> a{ Attack(Family::Attack, fa, 160, true), Attack(Family::Attack, fb, 160, true) };
            Decision d0 = Decide(q, a, Profile{}, noMom, Tick(5, 20.0));
            OnFired(q, a[S0(d0).idx], S0(d0), 20.0);
            const double anchor = q.firedAt;
            const std::uint32_t epoch = q.epoch;
            const std::size_t run = S0(d0).idx, other = 1 - run;
            for (double tt = 20.2; tt < 23.1; tt += 0.4) {   // the same attack keeps firing for 3 s
                const Decision dk = Decide(q, a, Profile{}, noMom, Tick(5, tt));
                if (!dk.order.empty() && dk.order[0].running) OnFired(q, a[dk.order[0].idx], dk.order[0], tt);
            }
            Check(q.firedAt == anchor && q.epoch == epoch, "Q67: repeat fires of the same decision leave the window anchor and the epoch alone");
            a[other].f.foeHpPct = 0.3f;   // a small gain (~+5%), under the preempt margin
            const Decision late = Decide(q, a, Profile{}, noMom, Tick(5, 23.2));
            Check(late.verdict == Verdict::Act && late.newDecision && S0(late).idx == other,
                  "Q67: 3 s into a repeating decision the window is over, so a small gain is picked (no Hold)");
            OnFired(q, a[S0(late).idx], S0(late), 23.2);
            Check(q.firedAt == 23.2 && q.epoch == epoch + 1, "Q67: a NEW decision firing re-anchors the window");
        }
    }

    void TiesAndPosture() {
        std::printf("\n=== 6. Ties and the posture layer ===\n");
        const Tuning& t = DefaultTuning();
        const Foe a{ "Skeever", 0x00023AB7, 300.0f, 0.5f, 1.0f, true, false, false, false, false, false, 0, 0, 0 };
        Foe b = a; b.name = "Skeever"; b.id = 0x00023AB8; b.current = true;   // otherwise identical
        std::vector<Candidate> c{ Attack(Family::Attack, a, 400, false), Attack(Family::Attack, b, 400, false) };
        const Decision d = Decide(Mind{}, c, Profile{}, t, Tick(5));
        std::printf("   tie: %s %.4f / %s %.4f -> first %08X\n", Label(c[0]).c_str(),
                    ScoreOne(c[0], Mind{}, Profile{}, t, 5, 0, nullptr), Label(c[1]).c_str(),
                    ScoreOne(c[1], Mind{}, Profile{}, t, 5, 0, nullptr), (S0(d).idx < c.size() ? c[S0(d).idx].target : 0u));
        Check(S0(d).idx < c.size() && c[S0(d).idx].target == b.id, "the current target outranks an otherwise identical foe");

        auto posture = [](PostureKind k, bool current, float dist, bool unholy) {
            Candidate p; p.family = Family::Posture; p.f.posture = k; p.f.postureCurrent = current;
            p.f.dist = dist; p.f.foeUnholy = unholy;
            p.role = k == PostureKind::Silver ? RoleTag::Silver : k == PostureKind::Bow ? RoleTag::Ranged : RoleTag::Melee;
            return p;
        };
        for (const bool unholy : { false, true }) {
            for (const float dist : { 150.0f, 1500.0f }) {
                std::vector<Candidate> pc{ posture(PostureKind::Melee, true, dist, unholy),
                                           posture(PostureKind::Silver, false, dist, unholy),
                                           posture(PostureKind::Bow, false, dist, unholy) };
                float sc = 0;
                const int w = DecidePosture(Mind{}, pc, Profile{}, t, 3, &sc);
                std::printf("   posture vs %s foe at %4.0f: %s (%.3f)\n", unholy ? "Unholy" : "plain ", dist,
                            w >= 0 ? Label(pc[static_cast<std::size_t>(w)]).c_str() : "none", sc);
                if (unholy && dist < 200) Check(w == 1, "close Unholy foe: silver beats the drawn mace");
                if (!unholy && dist < 200) Check(w == 0, "close plain foe: keep the drawn mace");
                if (dist > 1000) Check(w == 2, "far foe: the bow");
            }
        }
    }

    // ── Review round 1 (a0745ee6) findings, each reproduced as a check ─────────────────────────────────────
    Candidate PlainAttack(std::uint32_t id, float ratio, float distOverReach) {
        Candidate c; c.family = Family::Attack; c.target = id; c.f.reach = 150.0f; c.f.meleeRange = true;
        c.f.dist = distOverReach * 150.0f; c.f.sight = Sight::Visible; c.f.foeOnMe = true; c.f.foeLevelRatio = ratio;
        return c;
    }

    void ReviewRound1() {
        std::printf("\n=== 8. Review round 1 fixes ===\n");
        const Tuning& t = DefaultTuning();
        // F1 (SEV-2): the running candidate must never be pruned; the verdict must not depend on order.
        {
            std::vector<Candidate> v;
            for (int i = 0; i < 7; ++i)
                v.push_back(PlainAttack(100u + static_cast<std::uint32_t>(i), i == 6 ? 0.3f : 1.4f, 0.33f));
            Mind m; m.hasRunning = true; m.running = KeyOf(v[6]); m.epoch = 3; m.firedAt = 10.0;
            const TickIn in = Tick(5, 10.5);
            const Decision a = Decide(m, v, Profile{}, t, in);
            std::vector<Candidate> w(v.rbegin(), v.rend());
            const Decision b = Decide(m, w, Profile{}, t, in);
            const std::uint32_t fa = S0(a).idx < v.size() ? v[S0(a).idx].target : 0u;
            const std::uint32_t fb = S0(b).idx < w.size() ? w[S0(b).idx].target : 0u;
            std::printf("   F1 running-last: verdict=%s first=%u pruned=%zu | running-first: verdict=%s first=%u pruned=%zu\n",
                        Verdicts[static_cast<int>(a.verdict)], fa, a.pruned, Verdicts[static_cast<int>(b.verdict)], fb,
                        b.pruned);
            Check(a.verdict == b.verdict && a.verdict == Verdict::Hold && fa == 106u && fb == 106u,
                  "F1: running attack inside the window is never pruned; Hold in both candidate orders");
        }
        // MFO-B993: ranked rows, but an EMPTY pool (here a pool floor over 1) and nothing running. Decide held stepFor(-1), a read before
        // the first ranked row. Nothing to hold and nothing to act on is Idle, with no step. A running row still holds.
        {
            Tuning none = t;
            for (auto& sh : none.sharp) sh.floor = 1.5f;
            const std::vector<Candidate> v{ PlainAttack(400, 1.0f, 0.5f), PlainAttack(401, 1.0f, 0.5f) };
            const Decision d = Decide(Mind{}, v, Profile{}, none, Tick(5));
            std::printf("   B993 ranked %zu, empty pool, nothing running: verdict=%s steps=%zu\n", d.ranked.size(),
                        Verdicts[static_cast<int>(d.verdict)], d.order.size());
            Check(!d.ranked.empty() && d.verdict == Verdict::Idle && d.order.empty(),
                  "B993: an empty pool with nothing running is Idle, never a step before the first row");
        }
        // F1b (finding 9): a candidate under the k-th best by less than tieEps survives the prune and can win the
        // tie on current target.
        {
            const float A = ScoreOne(PlainAttack(200, 1.0f, 0.5f), Mind{}, Profile{}, t, 5, 0, nullptr);
            float lo = 0.0f, hi = 1.0f, found = -1.0f, ratioFound = 0.0f;
            for (int it = 0; it < 60; ++it) {   // bisect a current-target foe's level ratio into (A - eps/2, A)
                const float mid = 0.5f * (lo + hi);
                Candidate c = PlainAttack(299, mid, 0.5f); c.f.currentTarget = true;
                const float sc = ScoreOne(c, Mind{}, Profile{}, t, 5, 0, nullptr);
                if (sc < A && sc > A - t.tieEps * 0.5f) { found = sc; ratioFound = mid; break; }
                if (sc >= A) hi = mid; else lo = mid;
            }
            std::vector<Candidate> v;
            for (int i = 0; i < 6; ++i) v.push_back(PlainAttack(200u + static_cast<std::uint32_t>(i), 1.0f, 0.5f));
            Candidate last = PlainAttack(299, ratioFound, 0.5f); last.f.currentTarget = true;
            v.push_back(last);
            const Decision d = Decide(Mind{}, v, Profile{}, t, Tick(5));
            std::printf("   F1b k-th %.4f, current-target foe %.4f (ratio %.3f) scored last -> first %u, pruned %zu\n", A,
                        found, ratioFound, S0(d).idx < v.size() ? v[S0(d).idx].target : 0u, d.pruned);
            Check(found > 0.0f && S0(d).idx == 6, "F1b: the tieEps prune slack keeps a tie-cluster winner scored last");
        }
        // F2 (SEV-3): a NaN / inf fact VETOES (and is counted), never drops or passes a term.
        {
            Candidate h = Heal("Healing", 9, 10, 100, 100, 8, "Ally", 0.2f, false);
            h.f.recipientHp = NAN;
            Candidate dk = Drink(Family::DrinkHealth, "Potion", 5, 2, NAN, 1, 1);
            const Foe foe{ "Foe", 1, 500, 1, 1, true, false, false, true, false, false, 0, 0, 0 };
            Candidate mi = Offense("Firebolt", 7, RoleTag::Fire, 10, 3000, foe, 0, 100, 100);
            mi.f.magicka = INFINITY;
            Candidate dn = PlainAttack(3, 1.0f, 0.5f);
            dn.f.dist = NAN;
            Candidate mx = Heal("Healing", 9, 1, 100, 100, 8, "Ally", 0.2f, false);
            mx.f.magicka = INFINITY; mx.f.magickaMax = INFINITY;
            const float s1 = ScoreOne(h, Mind{}, Profile{}, t, 1, 0, nullptr);
            const float s2 = ScoreOne(dk, Mind{}, Profile{}, t, 1, 0, nullptr);
            const float s3 = ScoreOne(mi, Mind{}, Profile{}, t, 1, 0, nullptr);
            const float s4 = ScoreOne(dn, Mind{}, Profile{}, t, 1, 0, nullptr);
            const float s5 = ScoreOne(mx, Mind{}, Profile{}, t, 1, 0, nullptr);
            const std::vector<Candidate> all{ h, dk, mi, dn, mx };
            const Decision d = Decide(Mind{}, all, Profile{}, t, Tick(1));
            std::printf("   F2 heal hp=NaN %.3f | drink hp=NaN %.3f | magicka=inf %.3f | dist=NaN %.3f | mp,max=inf %.3f | badFacts=%zu\n",
                        s1, s2, s3, s4, s5, d.badFacts);
            std::printf("   %s\n", FormatWhy(h, Mind{}, Profile{}, t, 1, 0).c_str());
            std::printf("   [iaus] %s\n", FormatDecision(d, all, t, -1, {}, 0.0).c_str());
            Check(s1 == 0 && s2 == 0 && s3 == 0 && s4 == 0 && s5 == 0 && d.badFacts == 5 && d.verdict == Verdict::Idle,
                  "F2: every NaN/inf fact vetoes its candidate and is counted (BAD-FACTS)");
        }
        // F3 (SEV-3): outside the window, low rapport is NOT the most stubborn: a normal 5.1 roll over the pool.
        {
            const Foe weak{ "Ice Wraith", 0x23ABE, 900, 1.0f, 0.9f, true, false, false, true, false, false, -50, 0, 0 };
            const Foe plain{ "Bandit", 0x3DF21, 500, 0.6f, 1.0f, false, false, false, false, false, false, 0, 0, 0 };
            const std::vector<Candidate> c{ Offense("Flames", 0x12FCD, RoleTag::Fire, 14, 650, plain, 0, 150, 200),
                                            Offense("Firebolt", 0x12FCD0, RoleTag::Fire, 30, 3000, weak, -50, 150, 200) };
            const float sf = ScoreOne(c[0], Mind{}, Profile{}, t, 1, 0, nullptr);
            const float sb = ScoreOne(c[1], Mind{}, Profile{}, t, 1, 0, nullptr);
            for (const std::uint8_t rk : { std::uint8_t{ 1 }, std::uint8_t{ 3 }, std::uint8_t{ 5 } }) {
                const int n = 2000;
                int fbw = 0;
                for (int e = 0; e < n; ++e) {
                    Mind m; m.hasRunning = true; m.running = KeyOf(c[0]); m.epoch = static_cast<std::uint32_t>(e);
                    m.firedAt = 0.0;   // long ago: outside the window
                    const Decision d = Decide(m, c, Profile{}, t, Tick(rk, 100.0));
                    if (S0(d).idx == 1) ++fbw;
                }
                const Sharpness& sh = t.sharp[rk - 1];
                const float sfm = sf * t.momentum;
                const bool inPool = sh.k >= 2 && sfm >= sh.floor * sb - 1e-6f;
                const float expected = inPool ? 100.0f / (1.0f + std::exp((sfm - sb) / sh.tau)) : 100.0f;
                const float got = 100.0f * static_cast<float>(fbw) / static_cast<float>(n);
                std::printf("   F3 rank %u: running Flames %.3f (x1.25 = %.3f) vs Firebolt on fire-weak %.3f -> Firebolt %.1f%% (5.1 predicts %.1f%%)\n",
                            rk, sf, sfm, sb, got, expected);
                Check(std::abs(got - expected) < 3.0f && got > 50.0f,
                      "F3: outside the window the pick follows the 5.1 roll (momentum in S), not a pool hold");
            }
        }
        // F4 (SEV-3): a plain melee attack on the current target clears the act floor with margin, 0.3-1.15x
        // reach, level ratio 0.3-1.0.
        {
            const float reach[] = { 0.3f, 0.5f, 0.7f, 0.9f, 1.0f, 1.15f };
            std::printf("   F4 plain attack on me, current target [not current target], by reach x level ratio:\n      reach ");
            for (const float r : reach) std::printf("     %4.2f      ", r);
            std::printf("\n");
            float worst = 9.0f;
            for (const float ratio : { 0.3f, 0.5f, 0.7f, 1.0f }) {
                std::printf("   ratio %.1f ", ratio);
                for (const float r : reach) {
                    Candidate c = PlainAttack(1, ratio, r);
                    c.f.currentTarget = true;
                    const float sc = ScoreOne(c, Mind{}, Profile{}, t, 1, 0, nullptr);
                    c.f.currentTarget = false;
                    const float sn = ScoreOne(c, Mind{}, Profile{}, t, 1, 0, nullptr);
                    worst = (std::min)(worst, sc);
                    std::printf("  %.3f [%.3f]", sc, sn);
                }
                std::printf("\n");
            }
            Check(worst >= 1.2f * t.actFloor, "F4: worst plain current-target attack >= 1.2 x act floor across the grid");
            {   // RULING Q70 (marth 2026-11-11, clarifying Q64: "I meant when it should swing the weapon, not when it
                // should choose a target"). The 1.15x reach gate is the SWING gate: it vetoes a power attack. A melee
                // ATTACK only names the target, so it is shaded by distance and vetoed only past the chase cap.
                Candidate pw = PlainAttack(1, 1.0f, 1.16f); pw.family = Family::PowerAttack; Cons by = Cons::kCount;
                Check(ScoreOne(pw, Mind{}, Profile{}, t, 1, 0, nullptr, &by) == 0.0f && by == Cons::RangeMelee,
                      "F4 (Q70): the 1.15x reach gate still vetoes a swing (power attack)");
                Check(ScoreOne(PlainAttack(1, 1.0f, 1.16f), Mind{}, Profile{}, t, 1, 0, nullptr) > 0.0f,
                      "Q70: a melee attack names a foe just out of reach (target choice is not gated by reach)");
                Candidate nearC = PlainAttack(1, 1.0f, 0.9f), midC = PlainAttack(1, 1.0f, 4.0f), farC = PlainAttack(1, 1.0f, 0.9f);
                nearC.f.chase = 4096.0f; midC.f.chase = 4096.0f; farC.f.chase = 4096.0f; farC.f.dist = 4200.0f;
                const float sNear = ScoreOne(nearC, Mind{}, Profile{}, t, 1, 0, nullptr), sMid = ScoreOne(midC, Mind{}, Profile{}, t, 1, 0, nullptr);
                Cons byFar = Cons::kCount; const float sFar = ScoreOne(farC, Mind{}, Profile{}, t, 1, 0, nullptr, &byFar);
                Check(sNear > sMid && sMid > 0.0f, "Q70: a nearer foe is the better attack, a farther one still an attack");
                Check(sFar == 0.0f && byFar == Cons::RangeChase, "Q70: a foe beyond the chase cap is vetoed");
                {   // N6 (ClickUp 1dfcuabd8fw): a chase-waived (held) foe past the cap is named by act.attack, at the cap's edge; a non-held one stays vetoed.
                    Candidate held = farC; held.f.foeChaseWaived = true;
                    Candidate heldFar = farC; heldFar.f.foeChaseWaived = true; heldFar.f.dist = 13000.0f;
                    Candidate edge = farC; edge.f.dist = 4096.0f;
                    const float sHeld = ScoreOne(held, Mind{}, Profile{}, t, 1, 0, nullptr), sHeldFar = ScoreOne(heldFar, Mind{}, Profile{}, t, 1, 0, nullptr);
                    Check(sHeld > 0.0f && sHeldFar > 0.0f, "N6: a chase-waived foe past the cap gets an act.attack score (no cap veto)");
                    // A dragon-like foe (twice his level, on a companion, a companion's target) past the cap must clear the act floor on BOTH
                    // roads: melee (RangeChase) and a drawn bow / staff (RangeSpell, whose own curve is ~0.18 at the cap).
                    for (int rng = 0; rng < 2; ++rng) {
                        Candidate dr = PlainAttack(1, 2.0f, 0.9f);
                        dr.f.foeOnMe = false; dr.f.foeOnCompanion = true; dr.f.companionTarget = true; dr.f.foeChaseWaived = true; dr.f.dist = 6000.0f;
                        if (rng) { dr.f.meleeRange = false; dr.f.chase = 0.0f; dr.f.reach = 4096.0f; } else dr.f.chase = 4096.0f;
                        const float sd = ScoreOne(dr, Mind{}, Profile{}, t, 1, 0, nullptr);
                        std::printf("   N6 waived dragon %s = %.3f (floor %.2f)\n", rng ? "ranged" : "melee", sd, t.actFloor);
                        Check(sd >= t.actFloor, rng ? "N6: a waived dragon past the cap clears the act floor (ranged act.attack)" : "N6: a waived dragon past the cap clears the act floor (melee act.attack)");
                        dr.f.foeChaseWaived = false; Cons bd = Cons::kCount;
                        Check(ScoreOne(dr, Mind{}, Profile{}, t, 1, 0, nullptr, &bd) == 0.0f, "N6: the same dragon not waived is vetoed past the cap");
                    }
                    Check(sHeld == sHeldFar && sHeld == ScoreOne(edge, Mind{}, Profile{}, t, 1, 0, nullptr), "N6: a waived foe scores at the cap's edge, whatever its distance");
                    Check(sHeld < sMid, "N6: a nearer foe still outranks a waived one");
                    Cons by2 = Cons::kCount;
                    Check(ScoreOne(farC, Mind{}, Profile{}, t, 1, 0, nullptr, &by2) == 0.0f && by2 == Cons::RangeChase, "N6: a non-waived foe past the cap is still vetoed");
                    Check(ChaseWaived(7, 7, 0, true) && ChaseWaived(7, 0, 7, true) && !ChaseWaived(7, 7, 0, false) && !ChaseWaived(7, 8, 9, true) && !ChaseWaived(0, 0, 0, true),
                          "N6: the waiver rule (held or entry foe, fighting him or the player)");
                }
                {   // 11-17 A3 + field: the one weapon-range reader, and the reachable-foe reader (Reposition.h)
                    Snapshot bs; bs.drawn = PostureKind::Bow; bs.self.z = 0.0f; bs.meleeReach = 200.0f;
                    Check(Reposition::InWeaponRange(bs, 2500.0f, t.bowWeaponRange) && !Reposition::InWeaponRange(bs, t.bowWeaponRange + 1.0f, t.bowWeaponRange),
                          "A3: a foe inside the bow's range (past the chase cap) is in weapon range, one past it is not");
                    bs.drawn = PostureKind::Melee;
                    Check(!Reposition::InWeaponRange(bs, 500.0f, t.bowWeaponRange), "A3: a blade has no weapon range past the chase cap");
                    Combatant up; up.z = 900.0f; up.sight = Sight::Occluded;
                    Check(Reposition::MeleeUnreachableNow(bs, up), "field: a foe on another level behind a wall is unreachable for a blade");
                    up.z = 350.0f; Check(Reposition::MeleeUnreachableNow(bs, up), "field: one storey (350 u) behind a wall counts (the h + reach line, not StrikeDistance)");
                    up.z = 900.0f;
                    up.sight = Sight::Visible;
                    Check(Reposition::MeleeUnreachableNow(bs, up), "field: a VISIBLE foe above the vertical reach line (a tower top) is unreachable");
                    up.z = 100.0f;
                    Check(!Reposition::MeleeUnreachableNow(bs, up), "field: the same visible foe at reach height is reachable");
                    up.z = 900.0f;
                    bs.drawn = PostureKind::Bow; up.sight = Sight::Occluded;
                    Check(!Reposition::MeleeUnreachableNow(bs, up), "field: the reachability read is for a blade only");
                }
                Check(Estimate::TauntChance(20, 20) == 0.5f && Estimate::TauntChance(30, 20) == 0.9f && Estimate::TauntChance(10, 30) == 0.1f,
                      "Q69: the taunt chance is the executor's rule (0.5 + 0.05 per level, kept in 0.1 .. 0.9)");
            }
        }
        // F5 (SEV-4): the log dedupe includes the verdict and the fired flag.
        {
            Mind m;
            const Key k{ Family::Attack, PostureKind::None, 0, 0 };
            const bool l0 = ShouldLog(m, k, Verdict::Act, true, 1.0, t);
            const bool l1 = ShouldLog(m, k, Verdict::Act, true, 2.0, t);
            const bool l2 = ShouldLog(m, k, Verdict::Hold, true, 2.1, t);
            const bool l3 = ShouldLog(m, k, Verdict::Hold, false, 2.2, t);
            const bool l4 = ShouldLog(m, Key{}, Verdict::Idle, false, 2.3, t);
            std::printf("   F5 first %d, repeat %d, Act->Hold %d, fired->none %d, ->Idle(Key{}) %d\n", l0, l1, l2, l3, l4);
            Check(l0 && !l1 && l2 && l3 && l4, "F5: a verdict or fired change logs at once on the same key");
        }
        // F6 (SEV-4): a heal SCROLL counts as a heal for Retreat / the health drink.
        {
            Candidate sc = Heal("Scroll of Healing", 0xA44A0, 0, 0, 0, 0, "", 0.2f, false);
            sc.family = Family::Scroll; sc.scrollOf = Family::CastHeal; sc.f.cost = 0; sc.f.stock = 2;
            sc.f.magickaMax = 0; sc.f.selfMagicka = 0.5f; sc.f.sight = Sight::None;
            const Candidate dk = Drink(Family::DrinkHealth, "Potion of Health", 0x3EADE, 1, 0.2f, 1, 1);
            Candidate fl; fl.family = Family::Retreat; fl.f.selfHp = 0.2f; fl.f.disengageClass = true;
            const std::vector<Candidate> v{ sc, dk, fl };
            const Decision d = Decide(Mind{}, v, Profile{}, t, Tick(5));
            std::printf("   F6 bestHeal %.3f, ranked:", d.bestHeal);
            for (const auto& r : d.ranked) std::printf(" %s %.3f", Name(v[r.idx].family).data(), r.score);
            std::printf("\n");
            Check(d.bestHeal > t.noHealDrink && d.ranked.size() == 1 && v[d.ranked[0].idx].family == Family::Scroll,
                  "F6: a heal scroll above 0.5 vetoes the health drink and the retreat");
        }
    }

    void Budget() {
        // Design 1.6's realistic mage: ~90 candidates after pruning. Time Decide over them.
        std::vector<Candidate> c;
        for (int foe = 0; foe < 5; ++foe) {
            const float ff = static_cast<float>(foe);
            const Foe f{ "Foe", 0x00100000u + static_cast<std::uint32_t>(foe), 400.0f + 150.0f * ff, 1.0f, 0.9f,
                         foe == 0, foe == 1 || foe == 2, foe == 1, foe == 0, foe == 3, false,
                         -25.0f * ff, 10.0f * ff, 0.0f };
            for (int s = 0; s < 12; ++s)
                c.push_back(Offense("Spell", 0x00200000u + static_cast<std::uint32_t>(s), RoleTag::Fire,
                                    10.0f + 8.0f * static_cast<float>(s), 3000, f, f.resistFire, 150, 200));
            c.push_back(Attack(Family::Attack, f, 150, true));
            c.push_back(Attack(Family::PowerAttack, f, 150, true));
        }
        for (int h = 0; h < 10; ++h) c.push_back(Heal("Heal", 0x00300000u + h, 30, 150, 200, 0, "", 0.7f, false));
        c.push_back(Drink(Family::DrinkHealth, "Potion", 0x3EADE, 2, 0.7f, 1, 1));
        const auto t0 = std::chrono::steady_clock::now();
        const int N = 2000;
        std::size_t pr = 0, ev = 0;
        for (int i = 0; i < N; ++i) {
            const Decision d = Decide(Mind{}, c, Profile{}, DefaultTuning(), Tick(3));
            pr = d.pruned; ev = d.evaluated;
        }
        const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / N;
        std::printf("\n=== 7. Budget: %zu candidates, %zu evaluated, %zu pruned by P5: %.1f us per Decide (host, -O2) ===\n",
                    c.size(), ev, pr, us);
        Check(us < 500.0, "under fIausBudgetMs = 0.5 ms on the host");
    }

    // MFO-B1053: a big spell book on five foes offers more than 384 candidates, and the best one may be made last. The cut is by push order, so the cap must
    // be above such a board; where it does bite (a cap set low by hand) it says so.
    void BigBoard() {
        const Foe f{ "Foe", 0x00100000u, 400.0f, 1.0f, 0.9f, true, false, false, false, false, false, 0.0f, 0.0f, 0.0f };
        std::vector<Candidate> c;
        for (std::uint32_t s = 0; s < 480; ++s) c.push_back(Offense("Weak", 0x00200000u + s, RoleTag::Fire, 60, 3000, f, 25.0f, 150, 200));
        c.push_back(Offense("Strong", 0x00300000u, RoleTag::Fire, 10, 3000, f, 0.0f, 150, 200));
        const int last = static_cast<int>(c.size()) - 1;
        Tuning t = DefaultTuning();
        std::printf("\n=== 7b. A board of %zu candidates, the best made last (MFO-B1053) ===\n", c.size());
        const auto pick = [](const Decision& d) { return d.order.empty() ? -1 : static_cast<int>(d.order[0].idx); };
        const Decision d = Decide(Mind{}, c, Profile{}, t, Tick(5));
        Check(pick(d) == last && !d.overCap, "the best action is taken wherever it stands on the board");
        t.maxCandidates = 65535;
        const Decision all = Decide(Mind{}, c, Profile{}, t, Tick(5));
        Check(pick(all) == last && all.ranked.size() == d.ranked.size(), "the shipped cap answers as no cap does");
        t.maxCandidates = 384;
        const Decision cut = Decide(Mind{}, c, Profile{}, t, Tick(5));
        Check(cut.overCap && pick(cut) >= 0 && pick(cut) != last && cut.generated == c.size(), "a cap set to 384 by hand takes another one, and the decision says it was cut");
    }

    // ── 8. Candidate generation (card I4): the PURE layer, from a hand-built Snapshot ───────────────────────
    // iaus/Generate.cpp is the code the game runs; the engine side only fills the Snapshot. This is also the
    // proof that the pure layer links on the host (the combat simulator card builds on exactly this).
    SpellEntry Spell(const char* name, std::uint32_t id, Prune::Nature n, float cost, float reach = 2000.0f,
                     int resistAv = -1) {
        SpellEntry e;
        e.name = name; e.form = id; e.nature = n; e.cost = cost; e.reach = reach; e.resistAv = resistAv;
        e.role = Prune::RoleOf(n, resistAv);
        return e;
    }
    Combatant Actor(const char* name, std::uint32_t id, float hp, float hpMax, float x, float y, int level = 10) {
        Combatant u;
        u.name = name; u.id = id; u.hp = hp; u.hpMax = hpMax; u.mp = 50; u.mpMax = 50; u.sp = 80; u.spMax = 100;
        u.x = x; u.y = y; u.dist = std::sqrt(x * x + y * y); u.level = level; u.sight = Sight::Visible;
        u.sightEngine = Sight::Visible;
        return u;
    }
    Snapshot MageFight() {
        Snapshot s;
        s.self = Actor("Mage", 0x14F00, 180, 200, 0, 0);
        s.self.mp = 100; s.self.mpMax = 200;
        s.playerId = 0x14;
        Combatant pc = Actor("Player", 0x14, 50, 100, 300, 0); pc.isPlayer = true;
        Combatant lydia = Actor("Lydia", 0xA2C94, 100, 100, 250, 250);
        s.allies = { pc, lydia };
        for (int i = 0; i < 7; ++i) {
            Combatant f = Actor("Draugr", 0x3B500u + static_cast<std::uint32_t>(i), 80, 100, 600.0f + 150.0f * static_cast<float>(i), 0);
            f.undead = i < 2;
            f.resists = { { Prune::kAvResistFire, i == 0 ? -50.0f : 0.0f } };
            if (i == 3) { f.targetId = 0x14; f.targetIsCompanion = true; }
            s.foes.push_back(f);
        }
        s.foes.push_back(Actor("Unloaded", 0x3B5FF, 0, 0, 500, 0));   // maxima read 0: must be skipped
        s.currentTargetId = 0x3B500;
        s.hasBook = true;
        auto& b = s.book.entries;
        b.push_back(Spell("Firebolt", 0x12FCD, Prune::Nature::Offense, 40, 2000, Prune::kAvResistFire));
        SpellEntry ball = Spell("Fireball", 0x1C789, Prune::Nature::Offense, 150, 2000, Prune::kAvResistFire);
        ball.areaUnits = Prune::AreaUnits(15);
        b.push_back(ball);                                                         // 150 > 100 magicka: P2
        SpellEntry rune = Spell("Fire Rune", 0x5DB90, Prune::Nature::Offense, 30);
        rune.drop = Prune::Drop::Placement; b.push_back(rune);                     // never generated
        SpellEntry odd = Spell("Strange Script", 0xFE000801, Prune::Nature::Unknown, 10);
        odd.drop = Prune::Drop::UnknownNature; b.push_back(odd);                   // nature unknown
        SpellEntry turn = Spell("Turn Undead", 0x4DEE8, Prune::Nature::Control, 30);
        turn.undeadOnly = true; b.push_back(turn);
        SpellEntry heal = Spell("Healing", 0x12FCC, Prune::Nature::Heal, 20, 0);
        heal.selfDelivery = true; b.push_back(heal);
        b.push_back(Spell("Heal Other", 0x12FD2, Prune::Nature::Heal, 60, 1000));
        SpellEntry oak = Spell("Oakflesh", 0x5AD5C, Prune::Nature::Buff, 30, 0);
        oak.selfDelivery = true; oak.meleeBuff = true; oak.activeOn = { 0x14F00 }; b.push_back(oak);   // already on him
        b.push_back(Spell("Flame Atronach", 0x204C3, Prune::Nature::Summon, 80, 0));
        b.push_back(Spell("Lesser Ward", 0x13018, Prune::Nature::Ward, 10, 0));
        SpellEntry scroll = Spell("Scroll of Fireball", 0xA44C5, Prune::Nature::Offense, 0);
        scroll.source = SpellSource::Scroll; scroll.count = 2; b.push_back(scroll);   // S3: in the book, no candidate
        s.book.kit.potionsHealth = 2; s.book.kit.potionsMagicka = 1;
        s.book.kit.melee = true; s.book.kit.staff = true; s.book.kit.staffCharged = true;
        s.book.kit.bow = true;   // no arrows
        s.drawn = PostureKind::None;
        s.combatSec = 3.0f;
        return s;
    }
    std::size_t CountFam(const Generated& g, Family f) { return g.perFamily[static_cast<std::size_t>(f)]; }

    // ── marth 2026-12-23: the player is one more companion (kernel/KSnap.h FoeOnCompanion / IsCompanionTarget). Only his closeness to death,
    // regrouping on him and lighting his way still name him.
    void PartyRows() {
        std::printf("\n=== the player is one companion ===\n");
        const Tuning& t = DefaultTuning();
        ClassGate g; g.resolved = true; g.spellsOnClass = true; g.taunt = true; g.powerAttack = true;
        constexpr std::uint32_t kPc = 0x14, kLydia = 0xA2C94, kOn = 0x3B506, kFought = 0x3B505;   // the two farthest foes: only a relation keeps them in the top five
        const auto base = [] {
            Snapshot s = MageFight();
            for (auto& f : s.foes) { f.targetId = 0; f.targetIsCompanion = false; }
            s.drawn = PostureKind::Melee; s.meleeInRightHand = true; s.tauntEnabled = true; s.tauntReach = 4096.0f;
            return s;
        };
        const auto foeOf = [](Snapshot& s, std::uint32_t id) -> Combatant& { for (auto& f : s.foes) if (f.id == id) return f; return s.foes.back(); };
        const auto allyOf = [](Snapshot& s, std::uint32_t id) -> Combatant& { for (auto& a : s.allies) if (a.id == id) return a; return s.allies.back(); };
        // one foe attacks `who`, the same `who` fights another
        const auto party = [&](std::uint32_t who) {
            Snapshot s = base();
            foeOf(s, kOn).targetId = who; foeOf(s, kOn).targetIsCompanion = true;
            allyOf(s, who).targetId = kFought;
            return s;
        };
        struct Line { Family fam; std::uint32_t form, target; float score; bool on, fought; };
        const auto foeLines = [&](const Snapshot& s) {
            std::vector<Line> out;
            const Generated gen = Generate(s, g, t);
            for (const auto& c : gen.actions)
                if (c.target >= 0x3B500 && c.target <= 0x3B5FF)
                    out.push_back({ c.family, c.form, c.target, ScoreOne(c, Mind{}, Profile{}, t, 3, 0.0f, nullptr), c.f.foeOnCompanion, c.f.companionTarget });
            return out;
        };
        const auto pc = foeLines(party(kPc)), ly = foeLines(party(kLydia));
        bool same = pc.size() == ly.size() && !pc.empty(), seen = false, taunt = false, marks = true;
        for (std::size_t i = 0; same && i < pc.size(); ++i) {
            same = pc[i].fam == ly[i].fam && pc[i].form == ly[i].form && pc[i].target == ly[i].target && pc[i].score == ly[i].score &&
                   pc[i].on == ly[i].on && pc[i].fought == ly[i].fought;
            marks = marks && pc[i].on == (pc[i].target == kOn) && pc[i].fought == (pc[i].target == kFought);
            seen = seen || (pc[i].target == kFought && pc[i].score > 0.0f);
            taunt = taunt || (pc[i].fam == Family::Taunt && pc[i].target == kOn);
        }
        Check(same && seen && taunt, "a foe on the player and the foe he fights score exactly as another companion's do (same candidates, same order, same scores)");
        Check(marks, "foe_on_companion and companion_target mark exactly those two foes");
        {
            Snapshot s = base();
            s.self.targetId = kFought; s.currentTargetId = kFought;
            Combatant me = s.self; s.allies.push_back(me);   // even listed among the allies he is not his own companion
            foeOf(s, kOn).targetId = s.self.id;              // the builder leaves targetIsCompanion false for a foe on him
            bool none = true, any = false;
            for (const auto& l : foeLines(s)) { none = none && !l.on && !l.fought; any = any || l.target == kOn; }
            Check(none && any, "the follower himself is no companion: a foe on him and his own target mark nothing");
            Snapshot down = party(kLydia); allyOf(down, kLydia).downed = true;
            bool fought = false;
            for (const auto& l : foeLines(down)) fought = fought || l.fought;
            Check(!fought, "a companion in bleedout fights nobody");
        }
        {   // what stays the player's alone: his closeness to death, the regroup on him, a heal's focus
            const auto with = [&](std::uint32_t who, float hp, float loss) {
                Snapshot s = party(who); s.regroupRoad = true;
                auto& a = allyOf(s, who); a.hp = hp; a.lossPerSec = loss;
                return Generate(s, g, t);
            };
            const auto ttlOf = [](const Generated& gen) { for (const auto& c : gen.actions) if (c.family == Family::Taunt) return c.f.playerTtl; return -1.0f; };
            const float dying = ttlOf(with(kPc, 20.0f, 10.0f)), mate = ttlOf(with(kLydia, 20.0f, 10.0f));
            Check(dying > 0.0f && dying < 5.0f && !std::isfinite(mate), "the player's seconds to live are still watched (a companion's are not the player's)");
            const auto regroupOf = [](const Generated& gen) { for (const auto& c : gen.actions) if (c.family == Family::Regroup && c.target == 0x14) return c; return Candidate{}; };
            const Candidate r = regroupOf(with(kPc, 20.0f, 10.0f)), rOk = regroupOf(with(kPc, 100.0f, 0.0f));
            Check(r.f.recipientIsPlayer && ScoreOne(r, Mind{}, Profile{}, t, 3, 0.0f, nullptr) > ScoreOne(rOk, Mind{}, Profile{}, t, 3, 0.0f, nullptr),
                  "regrouping on a dying player still beats regrouping on a healthy one");
            const auto healAt = [](const Generated& gen, std::uint32_t at) { for (const auto& c : gen.actions) if (c.family == Family::CastHeal && c.target == at) return c; return Candidate{}; };
            const auto focused = [&](const Candidate& c) { return ScoreOne(c, Mind{}, Profile{}, t, 3, 0.0f, nullptr) > ScoreOne(c, Mind{}, Profile{}, t, 1, 0.0f, nullptr); };
            const Candidate hp = healAt(with(kPc, 40.0f, 0.0f), kPc), hl = healAt(with(kLydia, 40.0f, 0.0f), kLydia);
            Check(hp.target == kPc && hl.target == kLydia && focused(hp) && !focused(hl), "a heal for the player keeps the focus multiplier");
        }
        {   // a companion's target gets no focus: at every rank his own attacker and the companion's foe score what they score at rank I
            Snapshot s = base();
            s.self.targetId = kOn; s.currentTargetId = kOn;
            foeOf(s, kOn).targetId = s.self.id;
            foeOf(s, kFought).targetId = kLydia; foeOf(s, kFought).targetIsCompanion = true;
            allyOf(s, kLydia).targetId = kFought;
            bool flat = true, onMine = false, onTheirs = false;
            for (const auto& c : Generate(s, g, t).actions) {
                if (c.target != kOn && c.target != kFought) continue;
                const float one = ScoreOne(c, Mind{}, Profile{}, t, 1, 0.0f, nullptr);
                flat = flat && ScoreOne(c, Mind{}, Profile{}, t, 3, 0.0f, nullptr) == one && ScoreOne(c, Mind{}, Profile{}, t, 5, 0.0f, nullptr) == one;
                onMine = onMine || (c.target == kOn && one > 0.0f);
                onTheirs = onTheirs || (c.target == kFought && one > 0.0f);
            }
            Check(flat && onMine && onTheirs, "no focus on a companion's target: no rank lifts it over his own attacker");
        }
        {   // a companion's duel counts once, and his own attacker keeps a place with five duels around him
            const auto rel = [](std::uint32_t id, float dist) { Prune::FoeIn f; f.id = id; f.dist = dist; return f; };
            Prune::FoeIn once = rel(1, 100.0f); once.companionTarget = true;
            Prune::FoeIn both = once; both.onCompanion = true;
            Check(Prune::FoeRelevance(both) == Prune::FoeRelevance(once), "relevance: a foe on a companion that the companion fights counts once");
            std::vector<Prune::FoeIn> fs;
            for (std::uint32_t i = 0; i < 5; ++i) { Prune::FoeIn f = rel(10 + i, 100.0f * static_cast<float>(i + 1)); f.onCompanion = true; f.companionTarget = true; fs.push_back(f); }
            Prune::FoeIn me = rel(20, 900.0f); me.onMe = true; fs.push_back(me);   // farther than every duel
            const auto top = Prune::TopFoes(fs);
            Check(top == std::vector<std::size_t>{ 0, 1, 2, 3, 5 }, "relevance: the foe on the follower keeps a place with five companions' duels around him, the farthest duel gives it up");
        }
        {   // the player dying: the taunt goes to the foe that is on HIM. Two foes alike in all but whom they attack
            const auto tauntOn = [&](float hpFrac, float loss, std::uint32_t at) {
                Snapshot s = party(kPc);
                Combatant twin = foeOf(s, kOn); twin.id = kFought; twin.targetId = kLydia;
                foeOf(s, kFought) = twin;
                allyOf(s, kPc).targetId = 0; allyOf(s, kLydia).targetId = 0;
                auto& pl = allyOf(s, kPc); pl.hp = pl.hpMax * hpFrac; pl.lossPerSec = loss;
                for (const auto& c : Generate(s, g, t).actions)
                    if (c.family == Family::Taunt && c.target == at) return ScoreOne(c, Mind{}, Profile{}, t, 3, 0.0f, nullptr);
                return 0.0f;
            };
            const float onPc = tauntOn(0.2f, 10.0f, kOn), onMate = tauntOn(0.2f, 10.0f, kFought), well = tauntOn(1.0f, 0.0f, kFought);
            Check(onMate > 0.0f && onPc > onMate && onMate == well,
                  "with the player dying, taunting his attacker beats taunting a companion's, which his death does not lift");
        }
        {   // the player's death ends the game: while he is dying the foe on him never drops out of the top five
            // the foes a board offers, in the order first offered (most relevant first). `dist` / `who`: one entry per foe, 0 = it attacks nobody
            struct At { float dist; std::uint32_t who; };
            const auto world = [&](std::vector<At> at, int companions, float hp, float loss) {
                Snapshot s = base();
                const Combatant foe = s.foes[0], mate = allyOf(s, kLydia);
                Combatant pl = allyOf(s, kPc); pl.hp = pl.hpMax * hp; pl.lossPerSec = loss;
                s.allies = { pl };
                for (int i = 0; i < companions; ++i) { Combatant a = mate; a.id = 0xB000u + static_cast<std::uint32_t>(i); s.allies.push_back(a); }
                s.foes.clear(); s.currentTargetId = 0;
                for (std::size_t i = 0; i < at.size(); ++i) {
                    Combatant f = foe; f.id = 0x3B500u + static_cast<std::uint32_t>(i); f.dist = at[i].dist; f.x = at[i].dist; f.targetId = at[i].who;
                    if (at[i].who >= 0xB000u && at[i].who < 0xB100u) { f.targetIsCompanion = true; s.allies[1 + at[i].who - 0xB000u].targetId = f.id; }
                    if (at[i].who == kPc) f.targetIsCompanion = true;
                    s.foes.push_back(f);
                }
                return s;
            };
            const auto listed = [&](const Snapshot& s) {
                std::vector<std::uint32_t> ids;
                for (const auto& c : Generate(s, g, t).actions)
                    if (c.family == Family::CastOffense && std::find(ids.begin(), ids.end(), c.target) == ids.end()) ids.push_back(c.target);
                return ids;
            };
            const auto has = [](const std::vector<std::uint32_t>& v, std::uint32_t id) { return std::find(v.begin(), v.end(), id) != v.end(); };
            const std::uint32_t me = base().self.id;
            // 1. he does not fight back: one foe on him, three on the follower, two companions' duels, all at one distance
            const std::vector<At> one = { { 500, me }, { 500, me }, { 500, me }, { 500, 0xB000 }, { 500, 0xB001 }, { 500, kPc } };
            const auto unfought = listed(world(one, 2, 0.2f, 10.0f));
            Check(unfought.size() == 5 && unfought.front() == 0x3B505, "a dying player who does not fight back: the foe on him leads the list");
            // 2. he fights it, five duels closer by, one foe on the follower (farthest), the follower's current target the farthest duel
            const std::vector<At> two = { { 200, 0xB000 }, { 250, 0xB001 }, { 300, 0xB002 }, { 350, 0xB003 }, { 400, 0xB004 }, { 450, kPc }, { 900, me } };
            const auto crowd = [&](float hp, float loss) {
                Snapshot s = world(two, 5, hp, loss);
                allyOf(s, kPc).targetId = 0x3B505; s.currentTargetId = 0x3B504;
                return listed(s);
            };
            const auto dying = crowd(0.2f, 10.0f);
            Check(dying.size() == 5 && has(dying, 0x3B505) && has(dying, 0x3B506) && has(dying, 0x3B504),
                  "a dying player with five duels closer by: his attacker, the follower's own attacker and his current target are all listed");
            // more foes on the dying player than places: the follower's current target and his own attacker keep theirs
            Snapshot swarm = world({ { 200, kPc }, { 250, kPc }, { 300, kPc }, { 350, kPc }, { 400, kPc }, { 900, 0 }, { 1000, me } }, 0, 0.2f, 10.0f);
            swarm.currentTargetId = 0x3B505;
            Check(listed(swarm) == std::vector<std::uint32_t>{ 0x3B500, 0x3B501, 0x3B502, 0x3B505, 0x3B506 },
                  "more foes on the dying player than places: the current target and the follower's own attacker keep theirs");
            {   // one place: it is the foe on the dying player's, even against a current target that ranks above it
                Prune::FoeIn cur; cur.id = 1; cur.dist = 100.0f; cur.current = true; cur.companionTarget = true; cur.onMe = true;
                Prune::FoeIn pcs; pcs.id = 2; pcs.dist = 100.0f; pcs.onCompanion = true; pcs.onDyingPlayer = true;
                Check(Prune::TopFoes({ cur, pcs }, 1) == std::vector<std::size_t>{ 1 }, "one place left: it goes to the foe on the dying player");
            }
            // past the chase cap (noApproach): the archer on a dying player ranks with the near foes, so a drawn bow can shoot him (MFO-B1170)
            const auto archer = [&](float hp, float loss) {
                Snapshot s = world({ { 100, me }, { 200, me }, { 300, me }, { 400, me }, { 500, me }, { 2000, kPc } }, 0, hp, loss);
                s.drawn = PostureKind::Bow; s.meleeInRightHand = false; s.foes[5].noApproach = true;
                std::pair<bool, bool> named{ false, false };   // shot at, cast at
                for (const auto& c : Generate(s, g, t).actions) {
                    if (c.target != 0x3B505) continue;
                    named.first = named.first || c.family == Family::Attack;
                    named.second = named.second || c.family == Family::CastOffense;
                }
                return named;
            };
            Check(archer(0.2f, 10.0f) == std::pair{ true, false } && !archer(1.0f, 0.0f).first,
                  "past the chase cap on a dying player: five near foes do not cut him, the bow can shoot him, no spell goes there; player well, he is cut");
            // 3. the same two worlds with the player well: the lists of 576e9e70, the same foes in the same order
            const auto wellOne = listed(world(one, 2, 1.0f, 0.0f)), wellTwo = crowd(1.0f, 0.0f);
            Check(wellOne == std::vector<std::uint32_t>{ 0x3B500, 0x3B501, 0x3B502, 0x3B503, 0x3B504 },
                  "the player well: the foe on him gets nothing extra (the list as before)");
            Check(wellTwo == std::vector<std::uint32_t>{ 0x3B504, 0x3B500, 0x3B501, 0x3B502, 0x3B506 },
                  "the player well, five duels closer by: the list as before");
        }
        Check(ConsToken("on_ally") == "on_companion" && ConsToken("Player_Target") == "companion_target" && ConsToken("on_player") == "on_player_retired" &&
              ConsToken("threat") == "threat", "a tuning file's old consideration tokens still name their slots");
    }

    void Generation() {
        std::printf("\n=== 8. Candidate generation from a hand-built snapshot (card I4, pure layer) ===\n");
        const Tuning& t = DefaultTuning();
        ClassGate mage; mage.resolved = true; mage.spellsOnClass = true;

        const Snapshot s = MageFight();
        const Generated g = Generate(s, mage, t);
        std::printf("   foes %zu/%zu, actions %zu, postures %zu, emergency %.2f (worst party HP %.0f%%)\n", g.foesKept,
                    g.foesSeen, g.actions.size(), g.postures.size(), g.emergency, g.worstPartyHp * 100.0f);
        for (std::size_t f = 0; f < kFamilies; ++f)
            if (g.perFamily[f]) std::printf("   %-14s %u\n", std::string(Name(static_cast<Family>(f))).c_str(), g.perFamily[f]);

        Check(g.foesSeen == 7 && g.foesKept == 5, "P3: the unreadable foe is skipped and 7 foes are cut to the top 5");
        Check(CountFam(g, Family::CastOffense) == 5, "Firebolt x 5 foes; Fireball (cost 150 > 100 magicka) dropped by P2");
        Check(g.droppedCost == 1, "exactly one spell dropped as unaffordable");
        bool finite = true, hostileOnParty = false, dropped = false, healOnFoe = false, turnOk = true, scrollUsed = false;
        for (const auto& c : g.actions) {
            if (!FactsFinite(c.f)) finite = false;
            const bool isFoe = c.target >= 0x3B500 && c.target <= 0x3B5FF;
            if ((c.family == Family::CastOffense || c.family == Family::CastControl || c.family == Family::Attack) && !isFoe)
                hostileOnParty = true;
            if ((c.family == Family::CastHeal || c.family == Family::CastBuff) && isFoe) healOnFoe = true;
            if (c.form == 0x5DB90 || c.form == 0xFE000801 || c.target == 0x3B5FF) dropped = true;
            if (c.form == 0xA44C5 || c.family == Family::Scroll) scrollUsed = true;
            if (c.form == 0x4DEE8 && !(c.target == 0x3B500 || c.target == 0x3B501)) turnOk = false;
            if (c.form == 0x4DEE8 && c.f.targetCond != Tri::Yes) turnOk = false;
        }
        for (const auto& c : g.postures) if (!FactsFinite(c.f)) finite = false;
        Check(finite, "every generated candidate passes FactsFinite");
        Check(!hostileOnParty && !healOnFoe, "hostile actions only name foes; heals and buffs never name a foe");
        Check(!dropped, "never generated: the rune, the unknown-nature spell, the unreadable foe");
        Check(!scrollUsed, "a carried scroll is in the book but is no candidate (card S3)");
        Check(CountFam(g, Family::CastControl) == 2 && turnOk, "Turn Undead only on the two undead foes, target_cond = Yes");
        // Healing (self only): he is at 90%. Heal Other: himself and the player (50%); Lydia is full.
        Check(CountFam(g, Family::CastHeal) == 3, "heals: hurt recipients only, a self-delivery heal on himself only");
        {   // 1dfcuabd309: the PROXIED version of a Self heal (a proxy road serves it at an ally: allyRoad) is a candidate at
            // the hurt player, keyed to the SOURCE form; Lydia is full, so still no candidate on her.
            Snapshot sp = s;
            for (auto& e : sp.book.entries) if (e.form == 0x12FCC) e.allyRoad = true;
            const Generated gp = Generate(sp, mage, t);
            bool atPlayer = false, atLydia = false, dyn = false;
            for (const auto& c : gp.actions) {
                if (c.family != Family::CastHeal) continue;
                if (c.form == 0x12FCC && c.target == 0x14) atPlayer = true;
                if (c.form == 0x12FCC && c.target == 0xA2C94) atLydia = true;
                if ((c.form >> 24) == 0xFFu) dyn = true;
            }
            Check(CountFam(gp, Family::CastHeal) == 4 && atPlayer && !atLydia && !dyn,
                  "a Self heal a proxy road serves (allyRoad) is offered at the hurt player, keyed to the source spell");
        }
        Check(CountFam(g, Family::CastBuff) == 0, "Oakflesh already active on him: no buff candidate");
        {   // 1dfcuabd309 review F2: a Self buff a proxy road serves (allyRoad) is offered at the player and Lydia until the
            // gather marks a live stream there (Candidates.cpp pushes the ally into activeOn): then it is "up" and not offered.
            // (The stream read itself is engine state the harness cannot express; this pins Generate's consumption of it.)
            Snapshot sb = s;
            for (auto& e : sb.book.entries) if (e.form == 0x5AD5C) { e.allyRoad = true; e.activeOn = { 0x14F00 }; }
            const Generated gb = Generate(sb, mage, t);
            for (auto& e : sb.book.entries) if (e.form == 0x5AD5C) e.activeOn.push_back(0x14);
            const Generated gu = Generate(sb, mage, t);
            auto buffAt = [](const Generated& gg, std::uint32_t tgt) {
                for (const auto& c : gg.actions) if (c.family == Family::CastBuff && c.form == 0x5AD5C && c.target == tgt) return true;
                return false;
            };
            Check(buffAt(gb, 0x14) && !buffAt(gu, 0x14) && buffAt(gu, 0xA2C94),
                  "an ally buff with a live proxy stream (activeOn at the player) is not re-offered there; others still are");
        }
        Check(CountFam(g, Family::CastSummon) == 1 && CountFam(g, Family::CastWard) == 1, "one summon, one ward");
        Check(CountFam(g, Family::DrinkHealth) == 1 && CountFam(g, Family::DrinkMagicka) == 1 &&
              CountFam(g, Family::DrinkStamina) == 0, "drinks: only the stocked ones (P2)");
        Check(CountFam(g, Family::PowerAttack) == 0 && CountFam(g, Family::Taunt) == 0 &&
              CountFam(g, Family::Retreat) == 0, "no power attack / taunt / retreat without the class row");
        Check(CountFam(g, Family::Sneak) == 0 && CountFam(g, Family::Exploit) == 0, "sneak and exploit are never generated");
        bool bowNoAmmo = false, staffSeen = false, keyZero = true;
        for (const auto& c : g.postures) {
            if (c.f.posture == PostureKind::Bow && c.f.outOfAmmo) bowNoAmmo = true;
            if (c.f.posture == PostureKind::Staff && c.f.staffCharged) staffSeen = true;
            if (c.target != 0 || c.form != 0) keyZero = false;
        }
        Check(g.postures.size() == 3 && bowNoAmmo && staffSeen && keyZero,
              "postures: melee, bow (out of ammo), staff (charged); the posture key's target stays 0");

        // The scorer takes them as they are.
        TickIn in; in.now = 100.0; in.rapportRank = 5;
        const Decision d = Decide(Mind{}, g.actions, Profile{}, t, in);
        const int post = DecidePosture(Mind{}, g.postures, Profile{}, t, 5);
        std::printf("   Decide: %s, %zu ranked, bad facts %zu, first = %s | posture pick = %s\n",
                    Verdicts[static_cast<int>(d.verdict)], d.ranked.size(), d.badFacts,
                    d.order.empty() ? "-" : Label(g.actions[d.order[0].idx]).c_str(),
                    post >= 0 ? std::string(Name(g.postures[static_cast<std::size_t>(post)].f.posture)).c_str() : "-");
        Check(d.badFacts == 0 && !d.ranked.empty(), "Decide scores the generated set with no bad facts");
        Check(post < 0 || g.postures[static_cast<std::size_t>(post)].f.posture != PostureKind::Bow,
              "the posture layer never picks the bow with no ammunition");
        const auto pairs = TopSpellPairs(d, g.actions);
        bool pairsOk = pairs.size() <= 6;
        for (const auto& p : pairs) if (p.spell != 0x12FCD && p.spell != 0x4DEE8) pairsOk = false;
        Check(pairsOk && !pairs.empty(), "G10: at most 6 (spell, target) pairs, offense / control only");
        {   // D1: a refused pair stays on the ask list although the next decision does not rank it
            const SpellTarget A{ 0x100, 0x200 }, B{ 0x101, 0x200 }, C{ 0x102, 0x201 };
            std::vector<AskedPair> asked = NextAskList({}, std::vector<SpellTarget>{ A, B }, 10.0, 6.0);
            Check(asked.size() == 2 && !asked[0].refused && !asked[1].refused, "G10 ask list: a new pair starts unanswered");
            asked[0].refused = true; asked[0].lastNo = 10.5;   // Gather: A answered No, B answered Yes
            asked = NextAskList(asked, std::vector<SpellTarget>{ B }, 10.6, 6.0);   // the decision ranks only B (A is vetoed)
            Check(asked.size() == 2 && asked[0].pair == B && asked[1].pair == A && asked[1].refused,
                  "G10 ask list: a pair answered No stays on the list when the decision stops ranking it (D1)");
            asked[1].lastNo = 12.0;   // still No on the next lap: re-stamped
            asked = NextAskList(asked, std::vector<SpellTarget>{ B, C }, 12.1, 6.0);
            Check(asked.size() == 3 && asked[2].pair == A && asked[2].lastNo == 12.0, "G10 ask list: a standing refusal is carried with its stamp");
            asked = NextAskList(asked, std::vector<SpellTarget>{ A, B }, 13.0, 6.0);   // ranked again (an Unknown lap): the stamp survives
            Check(asked.size() == 2 && asked[0].pair == A && asked[0].refused && asked[0].lastNo == 12.0, "G10 ask list: a refused pair that is ranked again keeps its refusal");
            asked[0].refused = false;   // Gather: A now answers Yes
            asked = NextAskList(asked, std::vector<SpellTarget>{ B }, 13.1, 6.0);
            Check(asked.size() == 1 && asked[0].pair == B, "G10 ask list: a Yes clears the refusal");
            std::vector<AskedPair> old{ { A, true, 1.0 } };
            Check(NextAskList(old, std::vector<SpellTarget>{}, 7.5, 6.0).empty() && NextAskList(old, std::vector<SpellTarget>{}, 6.9, 6.0).size() == 1,
                  "G10 ask list: a refusal lapses once its last No is older than the keep time, not before");
            std::vector<AskedPair> many; for (std::uint32_t i = 0; i < 40; ++i) many.push_back({ { 0x300 + i, 0x200 }, true, 20.0 + 0.01 * i });
            const auto capped = NextAskList(many, std::vector<SpellTarget>{ A, B }, 21.0, 6.0, 8);
            Check(capped.size() == 8 && capped[0].pair == A && capped[1].pair == B && capped[2].pair.spell == 0x300 + 39,
                  "G10 ask list: capped, the top pairs first, then the newest refusals");
            const AskedPair nan{ A, true, NAN };
            Check(NextAskList(std::vector<AskedPair>{ nan }, std::vector<SpellTarget>{}, 5.0, 6.0).empty(), "G10 ask list: a NaN stamp is not a live refusal");
        }

        // A broken read must not become a broken fact, and an unreadable follower generates nothing.
        Snapshot bad = MageFight();
        bad.self.mp = NAN; bad.foes[0].dist = NAN; bad.foes[1].level = 0; bad.self.level = 0; bad.combatSec = NAN;
        bad.foes[2].resists = { { Prune::kAvResistFire, NAN } }; bad.allies[0].x = NAN;
        const Generated gb = Generate(bad, mage, t);
        bool finiteB = true;
        for (const auto& c : gb.actions) if (!FactsFinite(c.f)) finiteB = false;
        for (const auto& c : gb.postures) if (!FactsFinite(c.f)) finiteB = false;
        Check(finiteB && !gb.actions.empty(), "NaN pools, distances, resists and a 0 level still give finite facts");
        Check(CountFam(gb, Family::CastOffense) == 0 && CountFam(gb, Family::CastSummon) == 0,
              "an unreadable magicka pool drops every priced spell (never a guess)");
        Snapshot gone = MageFight(); gone.self.hpMax = 0;
        const Generated gg = Generate(gone, mage, t);
        Check(gg.selfUnreadable && gg.actions.empty() && gg.postures.empty(), "follower maxima of 0 (unloaded): nothing generated");
        Snapshot noBook = MageFight(); noBook.hasBook = false;
        const Generated gn = Generate(noBook, mage, t);
        Check(gn.actions.size() == 5 && gn.postures.empty(), "no fresh SpellBook: attacks only (no cast, drink or posture)");

        // Class gates (rulings Q34, G16).
        ClassGate warrior; warrior.resolved = true; warrior.spellsOnClass = false; warrior.powerAttack = true;
        warrior.powerCooldownSec = 10.0f; warrior.taunt = true; warrior.disengage = true;
        Snapshot ws = MageFight(); ws.drawn = PostureKind::Melee; ws.meleeInRightHand = true; ws.tauntEnabled = true;
        ws.tauntReach = 1024.0f;
        const Generated gw = Generate(ws, warrior, t);
        Check(CountFam(gw, Family::CastOffense) + CountFam(gw, Family::CastHeal) + CountFam(gw, Family::CastSummon) == 0 &&
              gw.droppedClass > 0, "Q34: an off-class spell with no mastered casting class is no candidate");
        Check(CountFam(gw, Family::PowerAttack) == 5 && CountFam(gw, Family::Taunt) == 1 && CountFam(gw, Family::Retreat) == 1,
              "class rows open power attack (melee drawn), taunt (the foe on the player) and retreat");
        bool cd = true;
        for (const auto& c : gw.actions) if (c.family == Family::PowerAttack && c.f.hardCooldownSec != 10.0f) cd = false;
        Check(cd, "the power attack carries the class row's 10 s hard cooldown");
        // Card I6 (sim R1): the taunt's hard cooldown, the taunted gate's input and the busy rule.
        {
            float tauntCd = -1.0f;
            for (const auto& c : gw.actions) if (c.family == Family::Taunt) tauntCd = c.f.hardCooldownSec;
            Check(tauntCd == t.rowlessTauntCooldownSec && tauntCd > 0.0f, "I6: a taunt row with no cooldown gets the tuning floor as its hard cooldown");
            ClassGate rowCd = warrior; rowCd.tauntCooldownSec = 25.0f;
            for (const auto& c : Generate(ws, rowCd, t).actions) if (c.family == Family::Taunt) tauntCd = c.f.hardCooldownSec;
            Check(tauntCd == 25.0f, "I6: a taunt row's own cooldown wins over the floor");
            ClassGate open = warrior; open.powerCooldownSec = 0.0f;   // the tree OFF (Q63): open, no row
            bool floorCd = true; int n = 0;
            for (const auto& c : Generate(ws, open, t).actions)
                if (c.family == Family::PowerAttack) { ++n; if (c.f.hardCooldownSec != t.rowlessPowerCooldownSec) floorCd = false; }
            Check(n > 0 && floorCd, "I6 / Q63: a power attack with no class row gets the tuning floor as its hard cooldown");
            Snapshot busy = ws; busy.tauntBusy = true;
            Check(CountFam(Generate(busy, warrior, t), Family::Taunt) == 0, "I6: no taunt candidate while his taunt is in flight or still holds a foe");
            Snapshot tk = ws;
            for (auto& f : tk.foes) f.taunted = true;
            const Generated gt = Generate(tk, warrior, t);
            bool vetoed = CountFam(gt, Family::Taunt) > 0;
            Mind tm;
            for (const auto& c : gt.actions)
                if (c.family == Family::Taunt) {
                    Cons by = Cons::kCount;
                    const float sc = ScoreOne(c, tm, Profile{}, t, 5, 0.0f, nullptr, &by);
                    if (!(sc == 0.0f && by == Cons::FoeTaunted)) vetoed = false;
                }
            Check(vetoed, "I6: a foe already under his taunt vetoes the taunt candidate (FoeTaunted has its input now)");
            // The hard cooldown gate: inside it the taunt is vetoed, after it it scores.
            for (auto c : gw.actions)
                if (c.family == Family::Taunt) {
                    Cons by = Cons::kCount;
                    c.f.hardCooldownLeft = 4.0f;
                    const float in = ScoreOne(c, tm, Profile{}, t, 5, 0.0f, nullptr, &by);
                    c.f.hardCooldownLeft = 0.0f;
                    const float out = ScoreOne(c, tm, Profile{}, t, 5, 0.0f, nullptr);
                    Check(in == 0.0f && by == Cons::CooldownHard && out > 0.0f, "I6: the taunt is vetoed inside its hard cooldown and scores after it");
                }
        }
        warrior.spellsFromMastered = true;
        const Generated gm = Generate(ws, warrior, t);
        bool flagged = CountFam(gm, Family::CastHeal) > 0;
        for (const auto& c : gm.actions)
            if (c.form != 0 && (c.f.onClass || !c.f.fromMastered)) flagged = false;
        Check(flagged, "Q34: with a mastered casting class the spells are candidates, marked off-class / from-mastered");
        ClassGate strict = mage; strict.strict = true; strict.weaponBow = false; strict.weaponCrossbow = false;
        bool bowBarred = false, meleeOk = false;
        for (const auto& c : Generate(s, strict, t).postures) {
            if (c.f.posture == PostureKind::Bow && !c.f.classAllowsWeapon) bowBarred = true;
            if (c.f.posture == PostureKind::Melee && c.f.classAllowsWeapon) meleeOk = true;
        }
        Check(bowBarred && meleeOk, "strict adherence: a category outside the class weapon set is marked not allowed");
        Snapshot held = MageFight(); held.handBusyLeft = true; held.book.entries[0].twoHanded = true;
        const Generated gh = Generate(held, mage, t);
        Check(CountFam(gh, Family::CastOffense) == 0 && gh.droppedHand == 1 && CountFam(gh, Family::CastHeal) == 3,
              "a heal standing on one hand drops a two-hander (P1); one-handed spells keep the other hand");
        Snapshot splash = MageFight(); splash.self.mp = 200; splash.allies[0].x = 650; splash.allies[0].y = 0;
        bool sawUnsafe = false, sawArea = false;
        for (const auto& c : Generate(splash, mage, t).actions)
            if (c.form == 0x1C789) { sawArea = c.f.hasArea && c.f.foesInArea >= 1.0f; if (!c.f.splashSafe) sawUnsafe = true; }
        Check(sawArea && sawUnsafe, "an area spell counts the foes in its area and is splash-unsafe near the player");

        // I4 review F2: the blast radius is the larger of the EFIT area and the explosion radius, and it is what
        // splash_safe and foes-in-area measure with.
        Check(Prune::BlastUnits(15.0f, 600.0f, false) == 600.0f && Prune::BlastUnits(15.0f, 0.0f, false) == Prune::AreaUnits(15.0f) &&
              Prune::BlastUnits(15.0f, NAN, false) == Prune::AreaUnits(15.0f) && Prune::BlastUnits(0.0f, 0.0f, false) == 0.0f,
              "F2: blast = max(EFIT area in units, explosion radius); a broken explosion read falls back to the area");
        // MFO-B661 (card I6): a cosmetic impact explosion gives a bolt NO area; a payload explosion does.
        Check(Prune::BlastUnits(0.0f, 300.0f, false) == 0.0f && Prune::BlastUnits(0.0f, 300.0f, true) == 300.0f &&
              Prune::BlastUnits(0.0f, NAN, true) == 0.0f && Prune::BlastUnits(15.0f, 600.0f, true) == 600.0f,
              "B661: EFIT area 0 + a cosmetic explosion = no area; a payload explosion (damage or enchantment) counts");
        {
            Snapshot b = MageFight(); b.self.mp = 200;
            b.allies[0].x = 600.0f + 100.0f; b.allies[0].y = 0;   // the player stands 100 units from the nearest foe (a tank at his target)
            for (auto& e : b.book.entries) if (e.form == 0x1C789) e.areaUnits = Prune::BlastUnits(0.0f, 300.0f, false);
            bool any = false, vetoShape = false;
            for (const auto& c : Generate(b, mage, t).actions)
                if (c.form == 0x1C789 && c.target == 0x3B500) { any = true; vetoShape = c.f.hasArea || !c.f.splashSafe; }
            Check(any && !vetoShape, "B661: a bolt with a cosmetic explosion stays castable at a foe a party member stands beside");
        }
        auto blast = [&](float units, bool* unsafe, float* inArea) {
            Snapshot b = MageFight(); b.self.mp = 200;
            b.allies[0].x = 600.0f + 400.0f; b.allies[0].y = 0;      // the player, 400 units behind the nearest foe
            for (auto& e : b.book.entries) if (e.form == 0x1C789) e.areaUnits = units;
            *unsafe = false; *inArea = 0.0f;
            for (const auto& c : Generate(b, mage, t).actions)
                if (c.form == 0x1C789 && c.target == 0x3B500) { *unsafe = !c.f.splashSafe; *inArea = c.f.foesInArea; }
        };
        bool unsafeSmall = true, unsafeBig = false; float inSmall = 0, inBig = 0;
        blast(Prune::BlastUnits(5.0f, 0.0f, false), &unsafeSmall, &inSmall);      // EFIT 5 ft alone: about 107 units
        blast(Prune::BlastUnits(5.0f, 500.0f, false), &unsafeBig, &inBig);       // with a 500-unit explosion (it may enlarge a stated area)
        std::printf("   F2 5 ft EFIT alone: splash-unsafe %d, foes in area %.0f | with a 500-unit explosion: %d, %.0f\n",
                    unsafeSmall ? 1 : 0, inSmall, unsafeBig ? 1 : 0, inBig);
        Check(!unsafeSmall && unsafeBig, "F2: an ally 400 units from the target is safe from 107 units, NOT from a 500-unit explosion");
        Check(inSmall == 1.0f && inBig == 4.0f, "F2: foes in area follows the blast radius (1 foe at 107 units, 4 at 500)");

        // I4 review F1: a heal already running on ANY road (self stream, target stream, a Harbinger claim) arrives
        // as a liveStreams note; target 0 = himself.
        Snapshot run = MageFight();
        run.liveStreams = { { 0x12FCC, 0u, Tri::Yes }, { 0x12FD2, 0x14u, Tri::Yes } };
        bool selfActive = false, playerActive = false, otherIdle = true;
        for (const auto& c : Generate(run, mage, t).actions) {
            if (c.family != Family::CastHeal) continue;
            if (c.form == 0x12FCC && c.target == 0) selfActive = c.f.alreadyActive;
            else if (c.form == 0x12FD2 && c.target == 0x14) playerActive = c.f.alreadyActive;
            else if (c.f.alreadyActive) otherIdle = false;
        }
        Check(selfActive && playerActive && otherIdle,
              "F1: a running self heal (target 0) and a running ally heal read already-active; other pairs do not");

        // The pure rules on their own.
        Prune::NatureIn n;
        n.kind = Prune::Kind::Buff; n.scriptCostliest = true;
        Check(Prune::ClassifyNature(n) == Prune::Nature::Unknown, "a Buff-kind spell whose costliest effect is Script: nature unknown");
        n.kind = Prune::Kind::Offense;
        Check(Prune::ClassifyNature(n) == Prune::Nature::Offense, "a record-hostile spell stays offense beside a Script effect");
        n = {}; n.kind = Prune::Kind::Offense; n.control = true;
        Check(Prune::ClassifyNature(n) == Prune::Nature::Control, "a control archetype is control even when flagged hostile");
        n = {}; n.kind = Prune::Kind::Offense; n.selfCloak = true;
        Check(Prune::ClassifyNature(n) == Prune::Nature::Buff, "a self cloak is a buff on himself");
        Check(Prune::RoleOf(Prune::Nature::Offense, Prune::kAvResistFrost) == RoleTag::Frost &&
              Prune::RoleOf(Prune::Nature::Offense, -1) == RoleTag::OtherDamage, "element -> role tag");
        Check(Prune::SafeRatio(1.0f, 0.0f, 0.5f) == 0.5f && Prune::SafeRatio(NAN, 2.0f, 0.5f) == 0.5f, "SafeRatio guards 0 and NaN");
        std::vector<Prune::FoeIn> fs(3);
        fs[0].id = 3; fs[0].dist = 100; fs[1].id = 2; fs[1].dist = 3000; fs[1].onCompanion = true; fs[2].id = 1; fs[2].dist = 100;
        const auto top = Prune::TopFoes(fs, 2);
        Check(top.size() == 2 && top[0] == 1 && top[1] == 2, "relevance: a foe on a companion outranks a near one; ties go to the lower id");
    }

    // ── Ruling Q68: the swing reach is LEARNED per weapon from hits and misses (iaus/Reach.h) ───────────────────────
    // A toy world with a TRUE reach R the learner never sees: a swing from distance d hits when d + noise <= R, and a
    // share of swings miss for reasons that are not distance (the target stepped aside). Seven in ten swings are the
    // engine's own (anywhere from 0.5 R to 1.1 R), three in ten are gated by the learned value (up to 1.15 x Gate(), which is 1.05 x it).
    struct ReachRun { float endErr = 0, spread = 0, whiff = 0, cover = 0, minR = 0; };
    ReachRun RunReach(float R, float prior, float sigma, float stray, std::uint32_t seed, int warm, int steady) {
        Reach::Learner L; L.Reset(prior);
        std::uint32_t st = seed * 2654435761u + 12345u;
        auto u = [&]() { st = st * 1664525u + 1013904223u; return static_cast<float>(st >> 8) / 16777216.0f; };
        auto gauss = [&]() { float a = 0; for (int i = 0; i < 6; ++i) a += u(); return (a - 3.0f) * 1.41421f; };   // ~N(0,1)
        ReachRun o; o.minR = L.Value(); float lo = 1e9f, hi = 0; int own = 0, ownMiss = 0, could = 0, allowed = 0;
        for (int i = 0; i < warm + steady; ++i) {
            const bool mine = u() < 0.3f;
            const float d = mine ? (0.6f + 0.55f * u()) * L.Gate() : (0.5f + 0.6f * u()) * R;
            const bool byDist = d + sigma * R * gauss() <= R;
            const bool hit = byDist && !(u() < stray);
            if (i >= warm) {
                lo = (std::min)(lo, L.Value()); hi = (std::max)(hi, L.Value());
                if (mine) { ++own; if (!byDist) ++ownMiss; }
                const float probe = (0.5f + 0.6f * u()) * R;          // a swing chance at a random distance: would the gate let it?
                if (probe <= R * (1.0f - sigma)) { ++could; if (probe <= 1.15f * L.Gate()) ++allowed; }
            }
            L.Observe(d, hit);
            o.minR = (std::min)(o.minR, L.Value());
        }
        o.endErr = std::fabs(L.Value() - R) / R; o.spread = (hi - lo) / R;
        o.whiff = own ? static_cast<float>(ownMiss) / static_cast<float>(own) : 0.0f;
        o.cover = could ? static_cast<float>(allowed) / static_cast<float>(could) : 1.0f;
        return o;
    }
    // ── marth 2026-11-17: the reach is keyed per (follower, weapon, attack SEQUENCE), learned to the foe's EDGE, and read by ONE reader
    // with two uses (Use::Blow: one blow, no lunge, the height line; Use::Combo: the sequence he would start, the approach) ──
    void ReachSequences() {
        std::printf("\n== 11-17: per-sequence edge reach (iaus/ReachBook.h) ==\n");
        using ReachBook::Use;
        constexpr std::uint32_t F = 0x14, W = 0x1000, W2 = 0x2000;
        constexpr float kSeed = 200.0f - ReachBook::kRefRadius;   // the weapon learner's start: fMeleeReach 200 less a humanoid radius
        {   // fallback chain: nothing learned -> 0 (the readers answer fMeleeReach); weapon only -> the weapon's value
            ReachBook::Book b;
            Check(b.BlowEdge(F, W) == 0.0f && b.ComboEdge(F, W) == 0.0f, "reach book: nothing learned answers 0 (the readers fall back to fMeleeReach)");
            b.Ensure(F, W, kSeed);
            Check(b.BlowEdge(F, W) == kSeed && b.ComboEdge(F, W) == kSeed, "reach book: a weapon with no outcome reads its seed (fMeleeReach less a radius) for both uses");
            Check(ReachBook::CentreReach(kSeed, kSeed, Use::Blow, ReachBook::kRefRadius, 200.0f) == 200.0f &&
                  ReachBook::CentreReach(0.0f, 0.0f, Use::Blow, 80.0f, 200.0f) == 200.0f,
                  "reach book: the seed on a humanoid is exactly the flat fMeleeReach, and nothing learned answers it for any foe");
        }
        {   // a 3-swing combo that carries him forward learns a longer reach than a single swing; Blow stays the single-swing value
            ReachBook::Book b;
            b.Ensure(F, W, kSeed);
            for (int i = 0; i < 40; ++i) {
                b.Observe(F, W, kSeed, 3, 208.0f, true);    // the combo carries him: hits from 208 to the edge
                b.Observe(F, W, kSeed, 1, 150.0f, true);    // the single swing hits from 150 ...
                b.Observe(F, W, kSeed, 1, 190.0f, false);   // ... and whiffs from 190
            }
            const auto* w = b.Find(F, W);
            const float s3 = w->seq.at(ReachBook::SeqKey(3)).Value(), s1 = w->seq.at(ReachBook::SeqKey(1)).Value();
            std::printf("  3-swing combo %.0f, 1-swing %.0f, weapon %.0f, blow %.0f combo %.0f\n", s3, s1, w->weapon.Value(), b.BlowEdge(F, W), b.ComboEdge(F, W));
            Check(w->seq.size() == 2, "reach book: one learner per swing count (no light / power key)");
            Check(s3 > s1, "reach book: a combo that carries him forward learns a longer reach than a single swing");
            Check(b.ComboEdge(F, W) >= s3 && b.BlowEdge(F, W) == w->weapon.Value(), "reach book: Combo is the MAX over the sequences, Blow is the weapon's own value");
            Check(b.BlowEdge(F, W) < s3, "reach book: the plain per-weapon value is not raised by the lunge of a combo");
            Check(b.BlowEdge(F, W2) == 0.0f && b.BlowEdge(0x15, W) == 0.0f, "reach book: another weapon / another follower is a separate entry");
        }
        {   // a sequence is SEEDED from the weapon's value at its first outcome
            ReachBook::Book b;
            for (int i = 0; i < 20; ++i) b.Observe(F, W, kSeed, 1, 235.0f, true);   // the weapon learner climbs
            const float wv = b.Find(F, W)->weapon.Value();
            b.Observe(F, W, kSeed, 2, 150.0f, true);                                // a NEW sequence
            const float sv = b.Find(F, W)->seq.at(ReachBook::SeqKey(2)).start;
            Check(wv > kSeed && std::fabs(sv - wv) < 0.01f * wv + 1.0f, "reach book: a new sequence starts from the weapon's learned value, not from the flat seed");
        }
        {   // an uncountable chain (steps 0) feeds the weapon only; a long chain feeds its sequence only
            ReachBook::Book b;
            b.Observe(F, W, kSeed, 0, 150.0f, true);
            Check(b.Find(F, W)->seq.empty() && b.Find(F, W)->weapon.hits == 1, "reach book: an uncountable chain is the weapon's outcome only");
            b.Observe(F, W, kSeed, 4, 150.0f, true);
            Check(b.Find(F, W)->seq.size() == 1 && b.Find(F, W)->weapon.hits == 1, "reach book: a 4-swing chain feeds its own sequence, not the plain weapon value");
        }
        {   // EDGE REACH: a giant series does not inflate the reach against a human (the reviewer's sim S2, fixed)
            ReachBook::Book b; b.Ensure(F, W, kSeed);
            const float giantR = 150.0f;
            for (int i = 0; i < 40; ++i) {   // a giant whose centre is 300 - 420 away: its EDGE is 150 - 270 away; the blow lands to 200 of edge
                const float centre = 300.0f + 3.0f * static_cast<float>(i), edge = centre - giantR;
                b.Observe(F, W, kSeed, 1 + static_cast<unsigned>(i % 3), edge, edge <= 178.0f);
            }
            const float afterGiants = b.ComboEdge(F, W);
            const float vsHuman = ReachBook::CentreReach(b.BlowEdge(F, W), b.ComboEdge(F, W), Use::Blow, ReachBook::kRefRadius, 200.0f);
            std::printf("  after 40 giant chains: blow edge %.0f combo edge %.0f -> reach vs a human %.0f (flat 200)\n", b.BlowEdge(F, W), afterGiants, vsHuman);
            Check(vsHuman <= 215.0f, "edge reach: a long series of giants (centre 300+ away) does not inflate the reach against a human (<= 215)");
            Check(ReachBook::CentreReach(b.BlowEdge(F, W), b.ComboEdge(F, W), Use::Combo, giantR, 200.0f) > 300.0f,
                  "edge reach: against the giant itself the reach is long (the radius is added back)");
        }
        {   // review N1: a chain split at an instant (the grace ran out unseen, he is already in the next attack)
            // swings 1-3 were the old chain's (t = 100, 400, 700 ms), swing 4 the new attack's (t = 1300 ms); the split is at 1000 ms
            std::int64_t ts[8]{ 100, 400, 700, 1300, 0, 0, 0, 0 };
            const unsigned after = ReachBook::SwingsAfter(ts, 4, 1000);
            Check(after == 1 && 4u - after == 3u, "split: the new attack's swing after the split is counted to the NEW chain, the old chain keeps its 3");
            Check(ReachBook::SwingsAfter(ts, 3, 1000) == 0, "split: no swing after the split -> the old chain keeps all of them");
            std::int64_t ring[8]{ 9000, 9100, 9200, 9300, 9400, 9500, 9600, 9700 };   // 10 swings counted; the ring holds swings 3..10
            Check(ReachBook::SwingsAfter(ring, 10, 9350) == 4, "split: a ring that wrapped still answers from the last 8 swings");
            // hits: the old chain's window ends at the split, the new one's starts there (a hit exactly at noneAt is the old chain's)
            Check(ReachBook::InChainWindow(5.0, 4.0, 6.0) && !ReachBook::InChainWindow(6.5, 4.0, 6.0), "split: a hit after the split is not the old chain's");
            Check(ReachBook::InChainWindow(6.5, 6.0, 0.0) && !ReachBook::InChainWindow(5.5, 6.0, 0.0), "split: the reopened chain's window starts at the split, with no end");
            Check(!ReachBook::InChainWindow(0.0, 0.0, 0.0), "split: an empty latch row (t = 0) is never a hit");
        }
        {   // the published pair: any thread, both 0 erases, CentreReach / SwingLimit are the one fallback
            ReachBook::ClearPublished();
            Check(ReachBook::CentreReach(F, Use::Blow, 22.0f, 200.0f) == 200.0f && ReachBook::SwingLimit(F, 22.0f, 200.0f) == 200.0f, "reach book: nothing published reads fMeleeReach (the executors too)");
            ReachBook::Publish(F, 120.0f, 160.0f);
            Check(ReachBook::CentreReach(F, Use::Blow, 22.0f, 200.0f) == 142.0f && ReachBook::CentreReach(F, Use::Combo, 22.0f, 200.0f) == 182.0f &&
                  ReachBook::CentreReach(0x15, Use::Blow, 22.0f, 200.0f) == 200.0f, "reach book: published edge + the foe's radius; another follower is unaffected");
            const float lim = ReachBook::SwingLimit(F, 22.0f, 200.0f);
            Check(std::fabs(lim - 182.0f * Reach::kGate * 1.15f) < 0.01f, "reach book: the executors' limit is the swing gate's own veto line (review F4)");
            ReachBook::Publish(F, 0.0f, 0.0f);
            Check(ReachBook::CentreReach(F, Use::Combo, 22.0f, 200.0f) == 200.0f, "reach book: a published 0 erases (a bow in hand, the fight ended)");
        }
        {   // every reachability read uses the ONE reader (Reposition::BladeReach / ComboReach)
            Snapshot s; s.drawn = PostureKind::Melee; s.self.z = 0.0f; s.meleeReach = 200.0f;
            Combatant human; human.bodyRadius = 22.0f; human.z = 295.0f; human.sight = Sight::Visible;
            Check(Reposition::BladeReach(s, human) == 200.0f && Reposition::ComboReach(s, human) == 200.0f, "reader: nothing learned -> fMeleeReach for both uses");
            s.weaponEdge = 128.0f; s.comboEdge = 178.0f;
            Check(Reposition::BladeReach(s, human) == 150.0f && Reposition::ComboReach(s, human) == 200.0f, "reader: Blow reads the weapon edge + radius, Combo the sequence edge + radius");
            Check(Reposition::MeleeUnreachableNow(s, human), "reader: the height line uses the one-blow reach (a human 295 up is out of 120 + 150) though the combo would reach 320");
            Combatant dragon; dragon.bodyRadius = 150.0f; dragon.z = 450.0f; dragon.sight = Sight::Visible;
            s.weaponEdge = 178.0f; s.comboEdge = 400.0f;   // a long combo series learned against big foes
            Check(Reposition::MeleeUnreachableNow(s, dragon), "edge reach: a dragon 450 up stays unreachable (the height line is the one-blow value, never the combo max)");
            s.weaponEdge = 0.0f; s.comboEdge = 0.0f;
            Check(!Reposition::MeleeUnreachableNow(s, human), "reader: the same human is reachable under the flat 200 (nothing learned)");
            Combatant nearFoe; nearFoe.dist = 180.0f; nearFoe.detectsMe = Tri::No; nearFoe.bodyRadius = 22.0f;
            s.weaponEdge = 128.0f;
            Check(!Reposition::StrikeReady(s, nearFoe), "reader: StrikeReady uses the one-blow reach (180 away, reach 150)");
            s.weaponEdge = 0.0f;
            Check(Reposition::StrikeReady(s, nearFoe), "reader: StrikeReady falls back to the flat reach (180 away, 200)");
        }
    }

    void ReachLearning() {
        std::printf("\n== Q68: the learned swing reach ==\n");
        float worstErr = 0, worstSpread = 0, worstWhiff = 0, worstCover = 1, worstFloor = 1e9f, meanErr = 0, meanWhiff = 0; int runs = 0;
        for (const float R : { 150.0f, 240.0f, 330.0f })
            for (const float pf : { 0.6f, 1.0f, 1.6f })
                for (std::uint32_t seed = 1; seed <= 8; ++seed) {
                    const ReachRun o = RunReach(R, R * pf, 0.05f, 0.05f, seed, 80, 400);
                    worstErr = (std::max)(worstErr, o.endErr); worstSpread = (std::max)(worstSpread, o.spread);
                    worstWhiff = (std::max)(worstWhiff, o.whiff); worstCover = (std::min)(worstCover, o.cover);
                    worstFloor = (std::min)(worstFloor, o.minR / (R * pf)); meanErr += o.endErr; meanWhiff += o.whiff; ++runs;
                }
        std::printf("  %d runs (3 true reaches x start 0.6 / 1.0 / 1.6 x 8 seeds, noise 5%%, stray misses 5%%): end error mean %.1f%% worst %.1f%%, worst spread %.1f%%, whiff share mean %.1f%% worst %.1f%%, worst coverage %.1f%%, lowest value %.2f x start\n",
                    runs, meanErr / runs * 100, worstErr * 100, worstSpread * 100, meanWhiff / runs * 100, worstWhiff * 100, worstCover * 100, worstFloor);
        const ReachRun clean = RunReach(240.0f, 240.0f * 1.5f, 0.0f, 0.0f, 3, 80, 400);
        std::printf("  no noise, start 1.5 x: end error %.1f%%, spread %.1f%%, whiff %.1f%%, coverage %.1f%%\n", clean.endErr * 100, clean.spread * 100, clean.whiff * 100, clean.cover * 100);
        const ReachRun noisy = RunReach(240.0f, 240.0f, 0.10f, 0.15f, 5, 80, 400);
        std::printf("  heavy noise (10%%, stray 15%%): end error %.1f%%, spread %.1f%%, whiff %.1f%%, coverage %.1f%% (reported, not a check)\n", noisy.endErr * 100, noisy.spread * 100, noisy.whiff * 100, noisy.cover * 100);
        Check(meanErr / runs <= 0.08f && worstErr <= 0.15f, "Q68 reach: from a start 0.6x to 1.6x off it ends within 15% of the true reach in every run (mean within 8%)");
        Check(meanWhiff / runs <= 0.10f && worstWhiff <= 0.15f, "Q68 reach: gated swings that miss by distance stay under 15% in every run (mean under 10%)");
        Check(worstCover >= 0.95f, "Q68 reach: the gate still lets through at least 95% of the swings that would have hit");
        Check(worstFloor >= Reach::kFloor - 1e-4f, "Q68 reach: the value never goes under its floor");
        Check(clean.endErr <= 0.02f && clean.spread <= 0.05f, "Q68 reach: without noise it settles on the true reach and stays (no oscillation)");
        {
            Reach::Learner L;
            L.Observe(100.0f, true);
            Check(!L.Known() && L.Value() == 0.0f, "Q68 reach: a learner that was never given a start value answers unknown and ignores outcomes");
            L.Reset(200.0f);
            L.Observe(NAN, false); L.Observe(-5.0f, false);
            Check(L.Value() == 200.0f && L.misses == 0, "Q68 reach: a non-finite or negative distance moves nothing");
            for (const float d : { 150.0f, 170.0f, 160.0f, 180.0f }) L.Observe(d, true);
            Check(L.Value() == 200.0f, "Q68 reach: hits inside the reach leave it where it is");
            L.Observe(60.0f, false);
            Check(L.Value() == 200.0f, "Q68 reach: one miss far inside (the target stepped aside) is outvoted by the hits beyond it");
            L.Observe(190.0f, false);
            Check(L.Value() < 200.0f && L.Value() >= 180.0f, "Q68 reach: a miss just inside the reach lowers it toward that distance, by one step at most");
            const float low = L.Value();
            L.Observe(260.0f, false);
            Check(L.Value() == low, "Q68 reach: a miss beyond the reach changes nothing (it was not expected to hit)");
            L.Observe(low * 1.04f, true);
            Check(L.Value() > low, "Q68 reach: a hit beyond the reach raises it");
            Check(std::fabs(L.Gate() - L.Value() * Reach::kGate) < 1e-4f && L.Gate() * 1.15f <= L.Value() * 1.05f + 1e-3f, "Q68 reach: the gate's reach lets him try 5% past the learned value, not 15%");
        }
    }
}

// marth Q69 / Q72 / Q73: the one taunt formula, the 30 s taunt floor, and the follower-wide cooldown identity of
// power attack and taunt (the Cooldowns store itself is engine-side; the host sees the identity the Engine maps).
void SharedTauntPowerRules() {
    Check(Estimate::TauntChance(10, 10) == 0.5f, "Q72: equal levels taunt at 0.50");
    Check(std::fabs(Estimate::TauntChance(20, 10) - 0.9f) < 1e-6f && Estimate::TauntChance(50, 1) == 0.9f, "Q72: a higher taunter is capped at 0.90");
    Check(std::fabs(Estimate::TauntChance(10, 14) - 0.3f) < 1e-6f && Estimate::TauntChance(1, 60) == 0.1f, "Q72: a stronger foe lowers it, floored at 0.10");
    Check(DefaultTuning().rowlessTauntCooldownSec == 30.0f, "Q69: the rowless taunt floor is 30 s");
    Check(DefaultTuning().rowlessPowerCooldownSec == 10.0f, "Q73: the power attack floor keeps its 10 s");
    // Shared identity: every power-attack candidate (any posture, any foe) and every taunt candidate map to ONE slot each,
    // distinct from each other; no other family is remapped (a cooldown per row stacks power attacks, this blocks it).
    Check(SharedCooldownId(Family::PowerAttack) != 0 && SharedCooldownId(Family::Taunt) != 0 &&
              SharedCooldownId(Family::PowerAttack) != SharedCooldownId(Family::Taunt),
          "Q69/Q73: power attack and taunt each own one follower-wide cooldown slot");
    Check(SharedCooldownId(Family::Attack) == 0 && SharedCooldownId(Family::Retreat) == 0, "Q73: other families keep their own cooldown id");
    Candidate a, b; a.family = b.family = Family::PowerAttack; a.f.posture = PostureKind::Melee; b.f.posture = PostureKind::Silver; b.form = 7;
    Check(CooldownId(KeyOf(a)) != CooldownId(KeyOf(b)) && SharedCooldownId(a.family) == SharedCooldownId(b.family),
          "Q73: two power-attack candidates that differ per (posture, form) share the one follower slot");
}

namespace {
    // card G2 Layer 1: the hold row and the blow from stealth (iaus/Generate.cpp Holds, Cons::HoldStill / BoostStrike).
    void HideHold() {
        std::printf("\n== G2 Layer 1: hold while hidden, strike the unaware foe in reach ==\n");
        const Tuning& t = DefaultTuning();
        ClassGate warrior; warrior.resolved = true; warrior.powerAttack = true;
        const auto make = [&](float dist, Tri detects, bool sneaking) {
            Snapshot s;
            s.self = Actor("Thief", 0x14F01, 180, 200, 0, 0);
            s.playerId = 0x14;
            s.foes = { Actor("Bandit", 0x3B610, 100, 100, dist, 0) };
            s.foes[0].detectsMe = detects;
            s.currentTargetId = 0x3B610; s.hasBook = true; s.combatSec = 3.0f;
            s.drawn = PostureKind::Melee; s.meleeReach = 200.0f;
            s.selfSneaking = sneaking;
            s.hideRoad = true;
            return s;
        };
        const auto count = [](const Generated& g, Family f) {
            int n = 0;
            for (const Candidate& c : g.actions) if (c.family == f) ++n;
            return n;
        };
        const auto score = [&](const Generated& g, Family f) {
            for (const Candidate& c : g.actions)
                if (c.family == f) return ScoreOne(c, Mind{}, Profile{}, t, 1, 0, nullptr);
            return -1.0f;
        };
        {   // default Snapshot (not sneaking, detection unknown): nothing changes, no hold candidate
            const Generated g = Generate(make(150, Tri::Unknown, false), warrior, t);
            Check(count(g, Family::Sneak) == 0 && count(g, Family::Attack) == 1, "G2: not sneaking / detection unknown -> no hold row, the attack stays");
        }
        {   // hidden, foe far: hold stands, the attack on the unaware foe out of reach is not named
            const Generated g = Generate(make(900, Tri::No, true), warrior, t);
            Check(count(g, Family::Sneak) == 1 && count(g, Family::Attack) == 0, "G2: hidden and the foe out of reach -> the hold row, no chase");
            Check(score(g, Family::Sneak) > 0.0f, "G2: the hold row scores above 0 while no blow is ready");
        }
        {   // hidden, foe in reach: the hold row is gated to 0 and the attack carries the strike boost
            const Generated g = Generate(make(150, Tri::No, true), warrior, t);
            const float hold = score(g, Family::Sneak), atk = score(g, Family::Attack);
            const Generated plain = Generate(make(150, Tri::Yes, true), warrior, t);
            Check(hold == 0.0f && atk > 0.0f, "G2: a blow from stealth is ready -> the hold row yields (score 0), the attack stands");
            Check(count(plain, Family::Sneak) == 0 && atk > score(plain, Family::Attack), "G2: the attack on an unaware foe outscores the same attack on a foe that sees him");
        }
        {   // one foe sees him: seen, no hold
            Snapshot s = make(900, Tri::No, true);
            s.foes.push_back(Actor("Archer", 0x3B611, 100, 100, 700, 0));
            s.foes[1].detectsMe = Tri::Yes;
            const Generated g = Generate(s, warrior, t);
            Check(count(g, Family::Sneak) == 0, "G2: one foe detects him -> no hold row");
        }
        {   // Harbinger absent (hideRoad false): no hold row, nothing is held back (legacy = absent only, never a stand-in)
            Snapshot s = make(900, Tri::No, true);
            s.hideRoad = false;
            const Generated g = Generate(s, warrior, t);
            Check(count(g, Family::Sneak) == 0, "G2: no Harbinger hold road -> no hold row");
        }
        {   // hidden, no blow ready: a loud cast and the taunt are not made, a soundless cast is (marth 2026-11-11, hidden casting)
            Snapshot s = make(900, Tri::No, true);
            s.self.mp = 100; s.self.mpMax = 100;
            s.foes[0].targetId = 0x14;
            SpellEntry loud = Spell("Firebolt", 0x12FCD, Prune::Nature::Offense, 40, 2000, Prune::kAvResistFire);
            SpellEntry quiet = Spell("Quiet Bolt", 0x12FCE, Prune::Nature::Offense, 40, 2000, Prune::kAvResistFire);
            quiet.silent = true;
            s.book.entries = { loud, quiet };
            const Generated hid = Generate(s, warrior, t);
            int loudN = 0, quietN = 0;
            for (const Candidate& c : hid.actions) {
                if (c.family != Family::CastOffense) continue;
                if (c.form == 0x12FCD) ++loudN;
                if (c.form == 0x12FCE) ++quietN;
            }
            Check(count(hid, Family::Sneak) == 1 && loudN == 0 && quietN > 0, "G2: hold row up -> the loud cast is dropped, the soundless one stays");
            Snapshot seen = s;
            seen.foes[0].detectsMe = Tri::Yes;
            const Generated open = Generate(seen, warrior, t);
            int loudOpen = 0;
            for (const Candidate& c : open.actions) if (c.family == Family::CastOffense && c.form == 0x12FCD) ++loudOpen;
            Check(loudOpen > 0, "G2: seen (no hold row) -> the loud cast is generated as before");
        }
        {   // a caster posture never holds
            Snapshot s = make(900, Tri::No, true);
            s.drawn = PostureKind::None;
            const Generated g = Generate(s, warrior, t);
            Check(count(g, Family::Sneak) == 0, "G2: no weapon drawn -> no hold row");
        }
    }

    // marth Q93 keep-current-attack hold, review round 2: a melee swing reads the ENGINE ray, so its hold is bounded by the
    // engine ray's occlusion age, never by the own ray's. Diverges the two rays (own Visible, engine Occluded).
    void OcclusionHoldBound() {
        std::printf("\n== Q93: the keep-current-attack hold is bounded on the ray the swing reads ==\n");
        const Tuning& t = DefaultTuning();
        ClassGate warrior; warrior.resolved = true; warrior.powerAttack = true;
        Snapshot s;
        s.self = Actor("Warrior", 0x14F01, 180, 200, 0, 0);
        s.playerId = 0x14;
        s.foes = { Actor("Bandit", 0x3B610, 100, 100, 150, 0) };
        s.currentTargetId = 0x3B610; s.hasBook = true; s.combatSec = 3.0f;
        s.drawn = PostureKind::Melee; s.meleeReach = 200.0f;
        s.foes[0].sight = Sight::Visible; s.foes[0].occludedSec = 0.0f;   // the own ray is clear: its age is 0
        s.foes[0].sightEngine = Sight::Occluded;
        const auto scoreOf = [&](Family fam, float engineAge, float* age = nullptr) {
            s.foes[0].occludedSecEngine = engineAge;
            const Generated g = Generate(s, warrior, t);
            for (const Candidate& c : g.actions)
                if (c.family == fam && c.target == 0x3B610) {
                    if (age) *age = c.f.occludedSec;
                    return ScoreOne(c, Mind{}, Profile{}, t, 1, 0, nullptr);
                }
            return -1.0f;
        };
        for (const Family fam : { Family::Attack, Family::PowerAttack }) {
            float ageRead = -1.0f;
            const float held    = scoreOf(fam, 1.0f, &ageRead);
            const float expired = scoreOf(fam, t.occlusionHoldSec + 1.0f);
            const float untrack = scoreOf(fam, 0.0f);
            std::printf("  %s: held %.4f expired %.4f untracked %.4f (age read %.2f)\n", std::string(Name(fam)).c_str(),
                        held, expired, untrack, ageRead);
            Check(ageRead == 1.0f, fam == Family::Attack ? "Q93: the melee attack reads the engine ray's occlusion age"
                                                         : "Q93: the power attack reads the engine ray's occlusion age");
            Check(held > expired && expired >= 0.0f, fam == Family::Attack ? "Q93: the attack's hold ends once the engine ray is occluded past the hold"
                                                                           : "Q93: the power attack's hold ends once the engine ray is occluded past the hold");
            Check(untrack == expired, fam == Family::Attack ? "Q93: an untracked age (0) takes no hold for the attack"
                                                            : "Q93: an untracked age (0) takes no hold for the power attack");
        }
        // MFO-B1200: past the hold, with a companion on the only foe there is, the shot stays on the list at its own low score; a foe in sight outranks it
        Snapshot b = s; b.drawn = PostureKind::Bow; b.meleeInRightHand = false; b.foes[0].dist = 1200.0f; b.foes[0].x = 1200.0f; b.foes[0].level = 8; b.self.level = 10;
        b.foes[0].sight = b.foes[0].sightEngine = Sight::Occluded; b.foes[0].occludedSec = b.foes[0].occludedSecEngine = t.occlusionHoldSec + 1.0f;
        b.foes[0].targetIsCompanion = true; b.foes[0].targetId = 0x14;
        const auto first = [&](const Snapshot& q) {
            const Generated g = Generate(q, warrior, t); TickIn in; in.now = 10.0; in.rapportRank = 2; const Decision d = Decide(Mind{}, g.actions, Profile{}, t, in);
            return d.ranked.empty() ? std::pair{ 0u, -1.0f } : std::pair{ g.actions[d.ranked[0].idx].family == Family::Attack ? g.actions[d.ranked[0].idx].target : 1u, d.ranked[0].score }; };
        const auto only = first(b); Snapshot two = b; two.foes.push_back(b.foes[0]); two.foes[1].id = 0x3B611; two.foes[1].sight = two.foes[1].sightEngine = Sight::Visible; two.foes[1].occludedSec = two.foes[1].occludedSecEngine = 0.0f;
        std::printf("  blind shot: target %X score %.3f (floor %.2f)\n", only.first, only.second, t.actFloor);
        Check(only.first == 0x3B610 && only.second < t.actFloor && first(two).first == 0x3B611, "B1200: the only foe out of sight stays his attack under the floor; a foe in sight comes first");
    }

    // MFO-B684 (the engine-fill card): the best-damage denominator applies the candidate's own filters, and an
    // UNMEASURED spell is "not known", never "does nothing".
    void EngineFillRules() {
        std::printf("\n== B684: measured flags and the best-damage denominator ==\n");
        const Tuning& t = DefaultTuning();
        ClassGate mage; mage.resolved = true; mage.spellsOnClass = true;
        const auto measured = [](SpellEntry e, float dmg) { e.damage = dmg; e.measured = true; return e; };
        const auto build = [&](bool a_handBusy) {
            Snapshot s;
            s.self = Actor("Mage", 0x14F00, 180, 200, 0, 0); s.self.mp = 400; s.self.mpMax = 400;
            s.playerId = 0x14;
            Combatant bandit = Actor("Bandit", 0x3B600, 100, 100, 600, 0);
            Combatant draugr = Actor("Draugr", 0x3B601, 100, 100, 0, 600); draugr.undead = true;
            s.foes = { bandit, draugr };
            s.currentTargetId = bandit.id; s.hasBook = true; s.combatSec = 3.0f; s.handBusyLeft = a_handBusy;
            auto& b = s.book.entries;
            b.push_back(measured(Spell("Firebolt", 0x12FCD, Prune::Nature::Offense, 40), 25.0f));
            SpellEntry sun = measured(Spell("Sun Fire", 0x2003B, Prune::Nature::Offense, 40), 80.0f); sun.undeadOnly = true; b.push_back(sun);
            b.push_back(measured(Spell("Noise", 0x2003C, Prune::Nature::Offense, 10), 0.0f));
            SpellEntry mystery = Spell("Mystery", 0x2003D, Prune::Nature::Offense, 10); mystery.damage = 500.0f; b.push_back(mystery);   // NOT measured
            b.push_back(measured(Spell("Short Bolt", 0x2003E, Prune::Nature::Offense, 40, 300.0f), 60.0f));   // foes at 600 > 1.15 x 300
            SpellEntry big = measured(Spell("Two-Hand Blast", 0x2003F, Prune::Nature::Offense, 40), 100.0f); big.twoHanded = true; b.push_back(big);
            return s;
        };
        const auto find = [](const Generated& g, std::uint32_t form, std::uint32_t target) -> const Candidate* {
            for (const Candidate& c : g.actions)
                if (c.form == form && c.target == target) return &c;
            return nullptr;
        };
        {
            const Snapshot s = build(true);   // a heal stands on one hand: the two-hander is no candidate
            const Generated g = Generate(s, mage, t);
            const Candidate* boltLiving = find(g, 0x12FCD, 0x3B600);
            const Candidate* boltUndead = find(g, 0x12FCD, 0x3B601);
            const Candidate* noise = find(g, 0x2003C, 0x3B600);
            const Candidate* mystery = find(g, 0x2003D, 0x3B600);
            Check(boltLiving && std::fabs(boltLiving->f.bestDamage - 25.0f / t.spellCastSec) < 1e-3f,
                  "B684: on a living foe the best is Firebolt (undead-only, out-of-reach, held-hand and unmeasured spells do not count)");
            Check(boltUndead && std::fabs(boltUndead->f.bestDamage - 80.0f / t.spellCastSec) < 1e-3f, "B684: on the undead foe the undead-only spell is the best");
            // fix/spell-worth C2 (supersedes "unmeasured = < 0": that was a free pass): an unmeasured spell is a placeholder share of his best measured option
            // (Tuning::unmeasuredDamage 0.5 x Firebolt's 25), strictly below it; < 0 stays only where NOTHING is measured on the foe (the all-unmeasured block below)
            Check(noise && noise->f.expDamage == 0.0f && mystery && std::fabs(mystery->f.expDamage - 12.5f) < 1e-4f,
                  "B684 / spell-worth C2: a measured 0 is 0, an unmeasured spell is the placeholder share of his best measured option (12.5 of 25)");
            if (noise && mystery && boltLiving) {
                const float sNoise = ScoreOne(*noise, Mind{}, Profile{}, t, 1, 0, nullptr);
                const float sMystery = ScoreOne(*mystery, Mind{}, Profile{}, t, 1, 0, nullptr);
                Check(sMystery > sNoise && sNoise > 0.0f, "B684: the unmeasured spell scores above the no-damage spell (and the no-damage one is not vetoed)");
            }
        }
        {
            const Snapshot s = build(false);   // both hands free: the two-hander counts
            const Generated g = Generate(s, mage, t);
            const Candidate* bolt = find(g, 0x12FCD, 0x3B600);
            Check(bolt && std::fabs(bolt->f.bestDamage - 100.0f / t.spellCastSec) < 1e-3f, "B684: with both hands free the two-handed spell is his best");
        }
        {
            Snapshot s = build(false);
            for (auto& e : s.book.entries) e.measured = false;   // the fill has not run (today's game)
            const Generated g = Generate(s, mage, t);
            bool allOff = true;
            for (const Candidate& c : g.actions)
                if (c.family == Family::CastOffense && (c.f.bestDamage != 0.0f || c.f.expDamage >= 0.0f)) allOff = false;
            Check(allOff, "B684: with nothing measured no damage fact is set (the considerations read 'off')");
        }
        {
            // Review F5 (rulings Q68 / Q70): the learned swing reach gates the swings he times, nothing else.
            ClassGate warrior; warrior.resolved = true; warrior.powerAttack = true;
            Snapshot s;
            s.self = Actor("Warrior", 0x14F01, 180, 200, 0, 0);
            s.playerId = 0x14;
            s.foes = { Actor("Bandit", 0x3B610, 100, 100, 190, 0) };
            s.currentTargetId = 0x3B610; s.hasBook = true; s.combatSec = 3.0f;
            s.drawn = PostureKind::Melee; s.meleeReach = 200.0f;
            const auto reachOf = [&](Family f) {
                const Generated g = Generate(s, warrior, t);
                for (const Candidate& c : g.actions)
                    if (c.family == f) return c.f.reach;
                return -1.0f;
            };
            const bool unknownOk = reachOf(Family::PowerAttack) == 200.0f;
            s.comboEdge = 150.0f / Reach::kGate - ReachBook::kRefRadius;   // learned: a sequence reaching 150 / kGate centre to centre on a humanoid
            Check(unknownOk && std::fabs(reachOf(Family::PowerAttack) - 150.0f) < 0.01f,
                  "F5 / B687: the power attack reads the learned combo reach x the gate, and fMeleeReach while nothing is learned");
            Check(std::fabs(reachOf(Family::Attack) - 150.0f / Reach::kGate) < 0.01f && Estimate::StrikeDistance(s) == 400.0f,
                  "11-17: the attack's range test reads the learned combo reach (approach), the strike distance keeps fMeleeReach");
        }
    }
}


namespace {
    // S11b: the spell-worth READER (iaus/SpellWorth.h), one pin per term, and the SHIPPED-INERT proof (sw.live = 0 changes no Facts field).
    void SpellWorthReader() {
        std::printf("\n== spell-worth reader (S11b): one pin per term, shipped inert ==\n");
        const SpellWorth d{};   // the shipped table
        const auto near = [](float a, float b) { return std::fabs(a - b) < 1e-3f; };
        Check(d.live == 0.0f, "shipped: sw.live is 0");
        // the names: Set / Get over one table, an unknown name or a non-finite value refused, SetTuningScalar routes sw.*
        { SpellWorth t; float v = -1.0f;
          Check(SetSpellWorthKnob(t, "sw.recoverSec", 0.25f) && GetSpellWorthKnob(t, "sw.recoverSec", v) && near(v, 0.25f) && near(t.recoverSec, 0.25f), "names: sw.recoverSec set and read back");
          Check(!SetSpellWorthKnob(t, "sw.nope", 1.0f) && !GetSpellWorthKnob(t, "sw.nope", v), "names: an unknown knob is refused");
          Check(!SetSpellWorthKnob(t, "sw.recoverSec", std::nanf("")), "names: a non-finite value is refused");
          Tuning tt; std::string why;
          Check(SetTuningScalar(tt, "sw.live", 0.5f, &why) && near(tt.spellWorth.live, 0.5f), "names: SetTuningScalar routes sw.live into Tuning::spellWorth");
          Check(!SetTuningScalar(tt, "sw.live", -1.0f, &why) && !SetTuningScalar(tt, "sw.bogus", 1.0f, &why), "names: SetTuningScalar refuses a negative or unknown sw.*"); }
        // cast seconds: fire-and-forget = land + charge + recover (+ failShare x failedStartSec); a stream = land + channel + recover; no charge read = not known
        { SpellEntry e = Spell("Bolt", 1, Prune::Nature::Offense, 30);
          Estimate::SpellIn in; in.chargeSec = 0.5f;
          Check(near(Estimate::CastSeconds(e, d, in, 11.5f), 0.9f + 0.5f + 0.5f), "cast seconds: land 0.9 + charge 0.5 + recover 0.5");
          in.failShare = 0.25f;
          Check(near(Estimate::CastSeconds(e, d, in, 11.5f), 1.9f + 0.25f * 4.0f), "cast seconds: + failShare x failedStartSec");
          Estimate::SpellIn none;
          Check(Estimate::CastSeconds(e, d, none, 11.5f) < 0.0f, "cast seconds: charge time not read = NOT KNOWN");
          e.concentration = true;
          Check(near(Estimate::ChannelSeconds(d, 11.5f), 11.5f * 0.7f), "channel: concChannelSec x channelUptime");
          Check(near(Estimate::CastSeconds(e, d, none, Estimate::ChannelSeconds(d, 11.5f)), 0.9f + 8.05f + 0.5f), "cast seconds: a stream = land + channel + recover, no charge needed");
          Check(near(Estimate::ChannelSeconds(d, 0.1f), 0.5f), "channel: never shorter than channelMinSec"); }
        // area: one foe = 1; each extra foe x areaFoesIntoDamage; each party member in it takes areaFriendPenalty off
        Check(near(Estimate::AreaFactor(d, -1.0f, -1.0f), 1.0f) && near(Estimate::AreaFactor(d, 1.0f, 0.0f), 1.0f), "area: no area / one foe = 1");
        Check(near(Estimate::AreaFactor(d, 3.0f, 0.0f), 3.0f), "area: three foes = 3 at areaFoesIntoDamage 1");
        Check(near(Estimate::AreaFactor(d, 3.0f, 1.0f), 2.0f) && near(Estimate::AreaFactor(d, 1.0f, 5.0f), 0.0f), "area: a party member takes his share off, never below 0");
        { SpellWorth t; t.areaFoesIntoDamage = 0.0f; Check(near(Estimate::AreaFactor(t, 4.0f, 0.0f), 1.0f), "area: areaFoesIntoDamage 0 = today (one foe's worth)"); }
        // a DoT over the foe's expected life
        Check(near(Estimate::DotOverLife(d, 10.0f, 8.0f, 3.0f), 30.0f), "dot: 10/s over 8 s against a foe that lives 3 s = 30");
        Check(near(Estimate::DotOverLife(d, 10.0f, 8.0f, 30.0f), 80.0f) && near(Estimate::DotOverLife(d, 10.0f, 8.0f, -1.0f), 80.0f), "dot: a long-lived or unknown-life foe = the whole duration");
        Check(near(Estimate::DotOverLife(d, 10.0f, 8.0f, 0.5f), 20.0f), "dot: the foe's life is floored at foeLifeFloorSec (2 s)");
        Check(Estimate::DotOverLife(d, -1.0f, 8.0f, 3.0f) < 0.0f, "dot: no DoT read = NOT KNOWN");
        // control: held seconds x the foe's damage rate, never past his life
        { Combatant foe = Actor("Foe", 0x3B, 100, 100, 300, 0); foe.hit = 20.0f; foe.hitsPerSec = 1.0f;
          Check(near(Estimate::ControlEffect(d, 5.0f, foe), 100.0f), "control: 5 s x 20 x 1/s = 100");
          Check(near(Estimate::ControlHeldSec(d, 5.0f, 3.0f), 3.0f) && near(Estimate::ControlHeldSec(d, 5.0f, 60.0f), 5.0f) && near(Estimate::ControlHeldSec(d, 5.0f, -1.0f), 5.0f), "control: held seconds stop at the foe's expected life");
          Combatant blind = Actor("Blind", 0x3C, 100, 100, 300, 0);
          Check(Estimate::ControlEffect(d, 5.0f, blind) < 0.0f, "control: a foe whose damage was not measured = NOT KNOWN"); }
        // buff / ward / summon in the same unit
        { Estimate::SpellIn in; in.buffPerSec = 4.0f; in.buffSec = 60.0f; in.fightSec = 10.0f;
          Check(near(Estimate::BuffEffect(d, in), 40.0f), "buff: damage prevented per second x the seconds it is up in THIS fight (capped by the fight)");
          in.fightSec = -1.0f; Check(near(Estimate::BuffEffect(d, in), 240.0f), "buff: fight length unknown = its whole duration");
          Estimate::SpellIn no; Check(Estimate::BuffEffect(d, no) < 0.0f, "buff: nothing read = NOT KNOWN");
          Estimate::SpellIn w; w.wardPerSec = 5.0f; Check(near(Estimate::WardEffect(d, w, 6.0f), 30.0f) && Estimate::WardEffect(d, no, 6.0f) < 0.0f, "ward: absorbed per second x seconds up; nothing read = NOT KNOWN");
          Estimate::SpellIn sm; sm.summonDps = 7.0f;
          Check(near(Estimate::SummonEffect(d, sm, 60.0f), 7.0f * 20.0f) && near(Estimate::SummonEffect(d, sm, 8.0f), 56.0f), "summon: its damage rate x min(its duration, summonLifeSec)");
          Check(Estimate::SummonEffect(d, no, 60.0f) < 0.0f, "summon: rate not read (the game leaves it so) = NOT KNOWN"); }
        // magicka against the fight
        Check(near(Estimate::MagickaShare(d, 0.0f, 2.0f, 0.0f, 0.0f, 30.0f), 1.0f), "magicka: a free spell = whole");
        Check(near(Estimate::MagickaShare(d, 30.0f, 2.0f, 500.0f, 0.0f, 30.0f), 1.0f), "magicka: a pool that lasts the fight = whole");
        Check(near(Estimate::MagickaShare(d, 30.0f, 2.0f, 100.0f, 0.0f, 30.0f), 0.5f), "magicka: a pool that runs dry = 1 - magickaDryPenalty");
        Check(near(Estimate::MagickaShare(d, 30.0f, 2.0f, 100.0f, 20.0f, 30.0f), 1.0f), "magicka: regen counts against the horizon");
        // the derived inputs: foe life and fight length from the party's weapon damage
        { Snapshot s; s.self = Actor("Me", 0x14F00, 100, 100, 0, 0); s.self.hit = 10.0f; s.self.hitsPerSec = 1.0f;
          Combatant ally = Actor("Ally", 0x14F01, 100, 100, 0, 0); ally.hit = 10.0f; ally.hitsPerSec = 1.0f; s.allies = { ally };
          Combatant f1 = Actor("F1", 0x3B1, 100, 100, 300, 0), f2 = Actor("F2", 0x3B2, 40, 40, 300, 0); s.foes = { f1, f2 };
          Check(near(Estimate::FoeLifeSec(s, s.foes[0]), 5.0f) && near(Estimate::FightSec(s), 7.0f), "foe life = hp / the party's damage on it (100 / 20 = 5 s); the fight = the lives added (5 + 2 = 7 s)");
          Combatant blind = Actor("Blind", 0x3B3, 50, 50, 300, 0); blind.armor = 0.0f; s.foes.push_back(blind);
          Check(near(Estimate::FoeLifeSec(s, s.foes[2]), 2.5f), "foe life: the party's damage on a third foe");
          Snapshot none; none.self = Actor("Me", 1, 100, 100, 0, 0); none.foes = { f1 };
          Check(Estimate::FoeLifeSec(none, none.foes[0]) < 0.0f && Estimate::FightSec(none) < 0.0f, "foe life / fight length: no damage measured = NOT KNOWN"); }
        // THE READER, offense: a DoT over a short-lived foe is worth less than today's whole-duration estimate; a stream is its second x the channel; a measured 0 stays unknown
        { Snapshot s; s.self = Actor("Me", 0x14F00, 100, 100, 0, 0); s.self.mp = 500; s.self.mpMax = 500; s.self.hit = 10.0f; s.self.hitsPerSec = 1.0f;
          Combatant foe = Actor("Foe", 0x3B1, 20, 20, 300, 0); s.foes = { foe };   // lives 2 s
          SpellEntry dot = Spell("Burn", 2, Prune::Nature::Offense, 40); dot.measured = true; dot.damage = 90.0f; dot.chargeSec = 0.5f;
          dot.dotPerSec = 10.0f; dot.dotSec = 8.0f; dot.directDamage = 10.0f;
          const Estimate::SpellIn in = Estimate::MakeSpellIn(dot, foe, s, d, -1.0f, -1.0f);
          const Estimate::Worth w = Estimate::SpellWorthOn(dot, foe, s, d, in, 11.5f);
          Check(w.known && near(w.effect, 10.0f + 10.0f * 2.0f) && near(w.seconds, 1.9f) && near(w.magicka, 40.0f), "offense: direct 10 + a DoT counted over the foe's 2 s life = 30 (today 90), 1.9 s, 40 magicka");
          Check(near(w.onTarget, 30.0f), "offense: onTarget = one foe, the DoT over his life (what Overkill reads)");
          Check(near(w.PerSecond(), 30.0f / 1.9f) && near(w.PerMagicka(), 0.75f), "offense: per second and per magicka");
          SpellEntry st = Spell("Stream", 3, Prune::Nature::Offense, 10); st.measured = true; st.damage = 20.0f; st.concentration = true;
          const Estimate::Worth ws = Estimate::SpellWorthOn(st, foe, s, d, Estimate::MakeSpellIn(st, foe, s, d, -1.0f, -1.0f), 11.5f);
          Check(ws.known && near(ws.effect, 20.0f * 2.0f) && near(ws.magicka, 10.0f * 2.0f) && near(ws.seconds, 0.9f + 2.0f + 0.5f), "offense: a stream CUT SHORT: the foe lives 2 s, so 2 s of effect, magicka and cast time (not the whole 8.05)");
          Check(near(ws.onTarget, 20.0f), "offense: a stream stops when the foe drops: onTarget 20 on a 20 hp foe, no overkill");
          Combatant big = foe; big.hp = big.hpMax = 1000.0f;   // lives 100 s
          const Estimate::Worth wb = Estimate::SpellWorthOn(st, big, s, d, Estimate::MakeSpellIn(st, big, s, d, -1.0f, -1.0f), 11.5f);
          Check(near(wb.effect, 20.0f * 8.05f) && near(wb.magicka, 10.0f * 8.05f) && near(wb.onTarget, 161.0f), "offense: a stream on a foe that outlives it = its per-second effect x the whole channel");
          SpellEntry nuke = Spell("Nuke", 9, Prune::Nature::Offense, 40); nuke.measured = true; nuke.damage = 50.0f; nuke.chargeSec = 0.5f; nuke.areaUnits = 300.0f;
          Combatant hundred = foe; hundred.hp = hundred.hpMax = 100.0f;
          SpellWorth kc = d; kc.killConfirmBonus = 1.0f;
          const Estimate::Worth w3 = Estimate::SpellWorthOn(nuke, hundred, s, kc, Estimate::MakeSpellIn(nuke, hundred, s, kc, 3.0f, 0.0f), 11.5f);
          Check(near(w3.effect, 150.0f) && near(w3.onTarget, 50.0f), "offense: a 50 blast on 3 foes = 150 effect, 50 on the target, and no kill bonus on a 100 hp foe");
          hundred.hp = 50.0f;
          Check(near(Estimate::SpellWorthOn(nuke, hundred, s, kc, Estimate::MakeSpellIn(nuke, hundred, s, kc, 1.0f, 0.0f), 11.5f).effect, 100.0f), "offense: the kill bonus on a foe this ONE cast finishes");
          SpellEntry cheap = nuke; cheap.form = 10; cheap.cost = 10.0f; cheap.damage = 90.0f; cheap.dotPerSec = 10.0f; cheap.dotSec = 8.0f; cheap.directDamage = 10.0f;
          s.book.entries = { cheap };   // 90 on paper, 10 + 10 x 5 s of the foe's life = 60
          hundred.hp = 50.0f; Check(near(Estimate::SpellWorthOn(nuke, hundred, s, kc, Estimate::MakeSpellIn(nuke, hundred, s, kc, 1.0f, 0.0f), 11.5f).effect, 50.0f), "offense: a cheaper spell that finishes him takes the bonus");
          s.book.entries[0].dotPerSec = 80.0f / 60.0f; s.book.entries[0].dotSec = 60.0f;   // the same 90 on paper, 10 + 1.33 x 5 = 16.7 in his life
          Check(near(Estimate::SpellWorthOn(nuke, hundred, s, kc, Estimate::MakeSpellIn(nuke, hundred, s, kc, 1.0f, 0.0f), 11.5f).effect, 100.0f), "offense: a cheaper DoT that outlasts the foe does not finish him");
          SpellEntry un = Spell("Unmeasured", 4, Prune::Nature::Offense, 10); un.chargeSec = 0.5f;
          Check(!Estimate::SpellWorthOn(un, foe, s, d, Estimate::MakeSpellIn(un, foe, s, d, -1.0f, -1.0f), 11.5f).known, "offense: an unmeasured spell is NOT KNOWN (the caller keeps today's, never a 0)");
          SpellEntry nocharge = Spell("NoCharge", 5, Prune::Nature::Offense, 10); nocharge.measured = true; nocharge.damage = 20.0f;
          Check(!Estimate::SpellWorthOn(nocharge, foe, s, d, Estimate::MakeSpellIn(nocharge, foe, s, d, -1.0f, -1.0f), 11.5f).known, "offense: a spell whose charge time was not read is NOT KNOWN");
          SpellEntry area = dot; area.areaUnits = 300.0f; area.dotPerSec = -1.0f; area.dotSec = -1.0f; area.directDamage = -1.0f;
          Check(near(Estimate::SpellWorthOn(area, foe, s, d, Estimate::MakeSpellIn(area, foe, s, d, 3.0f, 1.0f), 11.5f).effect / Estimate::SpellWorthOn(area, foe, s, d, Estimate::MakeSpellIn(area, foe, s, d, 1.0f, 0.0f), 11.5f).effect, 2.0f), "offense: an area spell on 3 foes with 1 friend in it = 2 x the one-foe effect");
          SpellEntry red = dot; Estimate::SpellIn rin = in; rin.redundant = true;
          Check(near(Estimate::SpellWorthOn(red, foe, s, d, rin, 11.5f).effect, 0.0f), "offense: redundantEffectScale 0 zeroes an effect already live on the target (a table row, not a veto)"); }
        // heal: never more than is missing
        { Snapshot s; s.self = Actor("Me", 0x14F00, 100, 100, 0, 0); s.self.mp = 500; s.self.mpMax = 500;
          Combatant hurt = Actor("Hurt", 0x14F01, 70, 100, 0, 0);
          SpellEntry h = Spell("Heal", 6, Prune::Nature::Heal, 20); h.measured = true; h.heal = 100.0f; h.chargeSec = 0.4f;
          const Estimate::Worth w = Estimate::SpellWorthOn(h, hurt, s, d, Estimate::MakeSpellIn(h, hurt, s, d, -1.0f, -1.0f), 11.5f);
          Check(w.known && near(w.effect, 30.0f), "heal: a 100 heal on a recipient missing 30 is worth 30");
          Check(near(w.onTarget, 100.0f) && near(w.PerSecond(), 30.0f / 1.8f), "heal: onTarget keeps the UNCAPPED 100 (HealFit 0.3 = overheal), the rate reads the 30");
          SpellEntry hs = Spell("HealStream", 11, Prune::Nature::Heal, 10); hs.measured = true; hs.heal = 15.0f; hs.concentration = true;
          const Estimate::Worth wh = Estimate::SpellWorthOn(hs, hurt, s, d, Estimate::MakeSpellIn(hs, hurt, s, d, -1.0f, -1.0f), 11.5f);
          Check(near(wh.effect, 30.0f) && near(wh.seconds, 0.9f + 2.0f + 0.5f) && near(wh.magicka, 20.0f) && near(wh.onTarget, 30.0f), "heal: a stream stops when he is full: 2 s for 30 missing at 15/s, in effect, seconds and magicka"); }
        // control and buff through the one reader
        { Snapshot s; s.self = Actor("Me", 0x14F00, 100, 100, 0, 0); s.self.mp = 500; s.self.mpMax = 500; s.self.hit = 10.0f; s.self.hitsPerSec = 1.0f;
          Combatant foe = Actor("Foe", 0x3B1, 100, 100, 300, 0); foe.hit = 20.0f; foe.hitsPerSec = 1.0f; s.foes = { foe };   // lives 10 s
          SpellEntry c = Spell("Calm", 7, Prune::Nature::Control, 20); c.measured = true; c.controlSec = 30.0f; c.chargeSec = 0.5f;
          const Estimate::Worth w = Estimate::SpellWorthOn(c, foe, s, d, Estimate::MakeSpellIn(c, foe, s, d, -1.0f, -1.0f), 11.5f);
          Check(w.known && near(w.effect, 10.0f * 20.0f), "control: 30 s of hold counts the foe's 10 s life x 20 damage/s = 200");
          Combatant me = s.self; Combatant hitter = foe; hitter.targetId = me.id; hitter.hit = 30.0f; hitter.hitsPerSec = 1.0f; hitter.x = 50.0f; hitter.dist = 50.0f; s.foes = { hitter };
          SpellEntry b = Spell("Armor", 8, Prune::Nature::Buff, 20); b.measured = true; b.chargeSec = 0.5f; b.buffArmor = 100.0f; b.buffSec = 60.0f;
          const Estimate::SpellIn bin = Estimate::MakeSpellIn(b, me, s, d, -1.0f, -1.0f);
          Check(bin.buffPerSec >= 0.0f && near(bin.buffPerSec, 30.0f * 0.12f), "buff: 100 armor points x 0.12 percent = 12 percent of the 30/s coming in");
          Check(Estimate::SpellWorthOn(b, me, s, d, bin, 11.5f).known, "buff: known once armor and duration were read");
          // resist: Dps carries no resist for a magic hit, so each foe goes through the two resist terms before and after the buff
          Combatant fire = hitter; fire.hitIsMagic = true; fire.incomingAv = 41; fire.hit = 20.0f; Combatant plain = fire; plain.incomingAv = -1; plain.hit = 10.0f;
          s.foes = { fire, plain };
          const auto perSec = [&](std::vector<std::pair<int, float>> res, const Combatant& who) { SpellEntry rb = Spell("Resist", 12, Prune::Nature::Buff, 20); rb.chargeSec = 0.5f; rb.buffSec = 60.0f; rb.buffResists = std::move(res);
              return Estimate::MakeSpellIn(rb, who, s, d, -1.0f, -1.0f).buffPerSec; };
          Check(near(perSec({ { 41, 50.0f } }, me), 10.0f), "buff: 50 fire resist stops half of the 20/s of fire and none of the other foe's 10/s");
          Check(near(perSec({ { 44, 50.0f } }, me), 15.0f), "buff: 50 magic resist stops half of ALL the magic (30/s)");
          Check(near(perSec({ { 41, 50.0f }, { 44, 50.0f } }, me), 20.0f), "buff: both elements of one spell count: 20 x 0.75 + 10 x 0.5");
          Combatant warm = me; warm.resists = { { 41, 75.0f } };
          Check(near(perSec({ { 41, 50.0f } }, warm), 2.0f), "buff: 75 fire resist already: only the 10 points below the cap count, of the raw 20/s");
          Combatant proof = me; proof.magicResist = 50.0f;
          Check(near(perSec({ { 44, 20.0f } }, proof), 6.0f), "buff: the magic resist he has is Combatant::magicResist: 20 points of the raw 30/s = 6, not divided by what he resists already");
          SpellEntry wd = Spell("Ward", 13, Prune::Nature::Ward, 10); wd.concentration = true; wd.wardPower = 100.0f; wd.buffSec = 1.0f;
          const Estimate::Worth ww = Estimate::SpellWorthOn(wd, me, s, d, Estimate::MakeSpellIn(wd, me, s, d, -1.0f, -1.0f), 11.5f);
          Check(ww.known && near(ww.effect, 100.0f), "ward: a stream is up for its channel (8.05 s x 30/s), and breaks at its power (100)");
          SpellEntry sm = Spell("Atronach", 14, Prune::Nature::Summon, 10); sm.chargeSec = 0.5f; sm.buffSec = 60.0f; sm.summonHit = 10.0f;
          Check(!Estimate::SpellWorthOn(sm, me, s, d, Estimate::MakeSpellIn(sm, me, s, d, -1.0f, -1.0f), 11.5f).known, "summon: the body's rate not read (the game) = NOT KNOWN");
          sm.summonHitsPerSec = 1.0f; sm.summonHp = 200.0f;
          Check(near(Estimate::MakeSpellIn(sm, me, s, d, -1.0f, -1.0f).summonDps, 10.0f + 10.0f), "summon: its 10/s + the damage it draws (200 hp over 20 s = 10/s of the 30/s coming in)"); }
        // INERT: at sw.live = 0 no other row of the table moves a Facts field, and the numbers are the plain estimates. LIVE: the call sites blend linearly.
        { const Tuning off = DefaultTuning(); Tuning on = DefaultTuning(); on.spellWorth.live = 1.0f; Tuning half = on; half.spellWorth.live = 0.5f;
          Tuning odd = DefaultTuning(); std::size_t knobs = 0;
          for (std::size_t i = 0; !SpellWorthKnobName(i).empty(); ++i) { ++knobs; if (SpellWorthKnobName(i) != "sw.live") { float v = 0.0f; if (!GetSpellWorthKnob(odd.spellWorth, SpellWorthKnobName(i), v) || !SetSpellWorthKnob(odd.spellWorth, SpellWorthKnobName(i), v * 3.0f + 7.0f)) Check(false, "names: a listed knob sets and reads"); } }
          Check(knobs == 27, "names: 27 knobs, listed one by one");
          Snapshot s; s.self = Actor("Jesper", 0x14F00, 180, 200, 0, 0); s.self.mp = 400; s.self.mpMax = 400; s.self.hit = 10.0f; s.self.hitsPerSec = 1.0f;
          s.playerId = 0x14; s.currentTargetId = 0x3B600; s.hasBook = true; s.combatSec = 3.0f;
          s.foes = { Actor("Bandit", 0x3B600, 100, 100, 600, 0) };
          s.allies = { Actor("Ally", 0x14F01, 40, 100, 100, 0) };
          const auto add = [&](const char* n, std::uint32_t id, Prune::Nature nat, float cost, float dmg, float heal, float ctl) {
              SpellEntry e = Spell(n, id, nat, cost); e.measured = true; e.damage = dmg; e.heal = heal; e.controlSec = ctl; e.school = kDestruction; e.chargeSec = 0.5f; s.book.entries.push_back(e); };
          add("Firebolt", 0x12FCD, Prune::Nature::Offense, 40, 25.0f, 0.0f, 0.0f); add("Flare", 0x2FF01, Prune::Nature::Offense, 60, 69.0f, 0.0f, 0.0f);
          add("Heal", 0x12FCC, Prune::Nature::Heal, 30, 0.0f, 80.0f, 0.0f); add("Calm", 0x12FC0, Prune::Nature::Control, 30, 0.0f, 0.0f, 30.0f);
          ClassGate mage; mage.resolved = true; mage.spellsOnClass = true;
          const Generated g0 = Generate(s, mage, off), g1 = Generate(s, mage, odd), gl = Generate(s, mage, on);
          bool same = g0.actions.size() == g1.actions.size();
          for (std::size_t i = 0; same && i < g0.actions.size(); ++i) {
              const Facts& a = g0.actions[i].f; const Facts& b = g1.actions[i].f;
              same = a.expDamage == b.expDamage && a.expRate == b.expRate && a.bestDamage == b.bestDamage && a.effectRate == b.effectRate && a.healRate == b.healRate && a.controlSec == b.controlSec && a.expHeal == b.expHeal && a.bestHealRate == b.bestHealRate;
          }
          Check(same && !g0.actions.empty(), "INERT: at sw.live = 0 every other sw.* changed leaves every Facts field the reader touches bit for bit");
          const Generated gh = Generate(s, mage, half);
          const auto find = [](const Generated& g, std::uint32_t form) -> const Facts* { for (const auto& a : g.actions) if (a.form == form) return &a.f; return nullptr; };
          const auto mid = [&](float lo, float v, float hi) { return std::fabs(v - (lo + hi) * 0.5f) < 1e-3f; };
          const Facts *b0 = find(g0, 0x2FF01), *bh = find(gh, 0x2FF01), *b1 = find(gl, 0x2FF01), *h0 = find(g0, 0x12FCC), *hh = find(gh, 0x12FCC), *h1 = find(gl, 0x12FCC), *c0 = find(g0, 0x12FC0), *ch = find(gh, 0x12FC0), *c1 = find(gl, 0x12FC0);
          const bool all = b0 && bh && b1 && h0 && hh && h1 && c0 && ch && c1;
          Check(all, "LIVE: the bolt, the heal and the control spell are candidates at 0, 0.5 and 1");
          if (all) {
              const float sec = off.spellCastSec;
              Check(near(b0->expDamage, 69.0f) && near(b0->expRate, 69.0f / sec) && near(b0->bestDamage, 69.0f / sec) && near(b0->effectRate, 69.0f / sec) && near(h0->expHeal, 80.0f) && near(h0->healRate, 80.0f / sec) && near(c0->controlSec, 30.0f), "INERT: the plain numbers at 0 (69 damage, 80 heal, over spellCastSec, 30 s)");
              Check(near(b1->expDamage, 69.0f) && near(b1->expRate, 69.0f / 1.9f) && near(b1->effectRate, 69.0f / 1.9f) && near(b1->bestDamage, 69.0f / 1.9f), "LIVE 1: the bolt = its damage over its own 1.9 s, one foe's damage for Overkill, the yardstick in the same unit");
              Check(near(h1->expHeal, 80.0f) && near(h1->recipientMissing, 20.0f) && near(h1->healRate, 20.0f / 1.9f) && near(h1->bestHealRate, 20.0f / 1.9f), "LIVE 1: his own heal = the 20 missing over 1.9 s, and HealFit still sees the whole 80");
              Check(near(c1->controlSec, 10.0f), "LIVE 1: the 30 s hold counts the foe's 10 s");
              Check(mid(b0->expRate, bh->expRate, b1->expRate) && mid(b0->bestDamage, bh->bestDamage, b1->bestDamage) && mid(h0->healRate, hh->healRate, h1->healRate) && mid(h0->bestHealRate, hh->bestHealRate, h1->bestHealRate) && mid(c0->controlSec, ch->controlSec, c1->controlSec), "LIVE 0.5: every number stands halfway");
          } }
    }
}

namespace {
    // fix/spell-worth (field Jesper 11-23: IAUS had no damage number for ~62 of 74 offense spells, so they TIED and the cheapest won).
    void SpellWorthRules() {
        std::printf("\n== spell-worth: rider damage, resist once, unmeasured placeholder, level cap ==\n");
        const Tuning& t = DefaultTuning();
        ClassGate mage; mage.resolved = true; mage.spellsOnClass = true;
        const auto find = [](const Generated& g, std::uint32_t form, std::uint32_t target) -> const Candidate* {
            for (const Candidate& c : g.actions)
                if (c.form == form && c.target == target) return &c;
            return nullptr;
        };
        // C1: which spells are unmeasurable (the pure rule Fills.cpp MeasureSpell calls)
        Check(!Estimate::DamageUnmeasurable(true, true, 30.0f), "C1: a rider bolt (an indirect effect AND direct damage) is MEASURED (its direct damage, a lower bound)");
        Check(Estimate::DamageUnmeasurable(true, true, 0.0f), "C1: Wall of Flames (an indirect effect, no direct damage) stays UNMEASURED (MFO-B684)");
        Check(!Estimate::DamageUnmeasurable(true, false, 0.0f) && !Estimate::DamageUnmeasurable(false, true, 0.0f),
              "C1: a spell with no indirect effect, and a non-offense spell with one, are never marked unmeasurable");

        // The named tie cases: Jesper's Ice Spike (23), Elemental Flare (69), Firebolt (25), one foe. BEFORE = no damage number on any of them (every
        // rider discarded: nothing measured on the foe); AFTER = measured by their direct damage.
        const auto book = [&](bool a_measured) {
            Snapshot s;
            s.self = Actor("Jesper", 0x14F00, 180, 200, 0, 0); s.self.mp = 400; s.self.mpMax = 400;
            s.playerId = 0x14;
            s.foes = { Actor("Bandit", 0x3B600, 100, 100, 600, 0) };
            s.currentTargetId = 0x3B600; s.hasBook = true; s.combatSec = 3.0f;
            const auto add = [&](const char* n, std::uint32_t id, float cost, float dmg) {
                SpellEntry e = Spell(n, id, Prune::Nature::Offense, cost); e.damage = dmg; e.measured = a_measured; e.school = kDestruction; s.book.entries.push_back(e);
            };
            add("Ice Spike", 0x1CEAD, 30, 23.0f); add("Firebolt", 0x12FCD, 40, 25.0f); add("Elemental Flare", 0x2FF01, 60, 69.0f);
            return s;
        };
        std::string orders[2];
        for (int measured = 0; measured < 2; ++measured) {
            const Snapshot s = book(measured != 0);
            const Generated g = Generate(s, mage, t);
            const Decision d = Decide(Mind{}, g.actions, Profile{}, t, Tick(3));
            bool first = true;
            for (const Scored& sc : d.ranked) {
                const Candidate& c = g.actions[sc.idx];
                if (c.family != Family::CastOffense) continue;
                orders[measured] += std::format("{}{} {:.3f}", first ? "" : " > ", c.formName, sc.score);
                first = false;
            }
            std::printf("  %s: %s\n", measured ? "AFTER  (measured by direct damage)" : "BEFORE (no damage number)         ", orders[measured].c_str());
        }
        Check(orders[0].rfind("Ice Spike", 0) == 0, "spell-worth: BEFORE, the three tie and the cheapest (Ice Spike) wins (the field bug)");
        Check(orders[1].rfind("Elemental Flare", 0) == 0, "spell-worth: AFTER, the strongest measured spell (Elemental Flare 69) ranks first");

        // C3: resist counted once. A foe with 50 magic resist, and 50 poison resist, and 50 fire resist.
        {
            Combatant foe = Actor("Mage", 0x3B700, 100, 100, 600, 0);
            foe.magicResist = 50.0f;
            foe.resists = { { Estimate::kAvResistMagic, 50.0f }, { Estimate::kAvPoisonResist, 50.0f }, { Prune::kAvResistFire, 50.0f } };
            SpellEntry sp = Spell("Bolt", 0x1, Prune::Nature::Offense, 10, 2000.0f, Estimate::kAvResistMagic);
            sp.damage = 100.0f; sp.measured = true;
            Check(std::fabs(Estimate::SpellOn(sp, foe) - 50.0f) < 1e-3f, "C3: a spell keyed on ResistMagic is cut by it ONCE (100 x (1 - 50%) = 50, not 25)");
            sp.resistAv = Prune::kAvResistFire;
            Check(std::fabs(Estimate::SpellOn(sp, foe) - 25.0f) < 1e-3f, "C3: an element spell is cut by magic resist AND its element (50% x 50% = 25)");
            sp.resistAv = Estimate::kAvPoisonResist; sp.poisonType = true; foe.magicResist = 80.0f;
            Check(std::fabs(Estimate::SpellOn(sp, foe) - 50.0f) < 1e-3f, "C3: a poison-type spell reads the poison resist once (50 -> 50) and never the magic resist (80)");
            sp.resistAv = Prune::kAvResistFire;
            Check(std::fabs(Estimate::SpellOn(sp, foe) - 25.0f) < 1e-3f, "C3: a poison-type spell with an element: poison resist x element (50% x 50% = 25)");
        }
        // C3: exploit reads only the resist the damage does not carry
        {
            Snapshot s = book(true);
            s.foes[0].resists = { { Prune::kAvResistFire, -50.0f }, { Prune::kAvResistFrost, 50.0f } };
            s.book.entries[0].resistAv = Prune::kAvResistFrost;   // Ice Spike, measured
            SpellEntry unk = Spell("Unknown Fire", 0x3000, Prune::Nature::Offense, 20, 2000.0f, Prune::kAvResistFire);   // not measured
            SpellEntry ctl = Spell("Frost Calm", 0x3001, Prune::Nature::Control, 20, 2000.0f, Prune::kAvResistFrost); ctl.measured = true;
            s.book.entries.push_back(unk); s.book.entries.push_back(ctl);
            const Generated g = Generate(s, mage, t);
            const Candidate* a = find(g, 0x1CEAD, 0x3B600); const Candidate* b = find(g, 0x3000, 0x3B600); const Candidate* c = find(g, 0x3001, 0x3B600);
            Check(a && a->f.resist == 0.0f, "C3: a measured spell's damage carries the foe's frost resist, so exploit reads none for it");
            Check(b && b->f.resist == 0.0f && c && c->f.resist == 50.0f, "C3 / F4: a control spell keeps the exploit read; an unmeasured spell with a yardstick gets NO weakness bonus (-50 reads 0)");
            s.foes[0].resists = { { Prune::kAvResistFire, 60.0f } };
            const Generated g2 = Generate(s, mage, t);
            const Candidate* b2 = find(g2, 0x3000, 0x3B600);
            Check(b2 && b2->f.resist == 60.0f, "F4: ... and the resist side stays (an unmeasured fire spell on a fire-resistant foe reads 60)");
            Check(a && a->f.expDamage > 0.0f && std::fabs(a->f.expDamage - 23.0f * 0.5f) < 1e-3f, "C3: and the damage itself carries it (Ice Spike 23 x 50% = 11.5)");
        }

        // C2: unmeasured is below the best measured, named and settable; DamageValue / Overkill are not Off
        {
            Snapshot s = book(true);
            SpellEntry unk = Spell("Unknown", 0x3000, Prune::Nature::Offense, 20); unk.measured = false; unk.damage = 900.0f; s.book.entries.push_back(unk);
            Generated g = Generate(s, mage, t);
            const Candidate* u = find(g, 0x3000, 0x3B600);
            Check(u && std::fabs(u->f.bestDamage - 69.0f / t.spellCastSec) < 1e-3f && std::fabs(u->f.expDamage - 34.5f) < 1e-3f && std::fabs(u->f.expRate - 0.5f * u->f.bestDamage) < 1e-3f,
                  "C2: an unmeasured spell is worth t.unmeasuredDamage (0.5) of the best measured (69) = 34.5, below it, whatever its record damage says");
            bool dvOn = false, okOn = false;
            if (u) {
                std::vector<Term> terms;
                (void)ScoreOne(*u, Mind{}, Profile{}, t, 1, 0, &terms);
                for (const Term& tm : terms) {
                    if (tm.cons == Cons::DamageValue && std::fabs(tm.x - 0.5f) < 1e-3f) dvOn = true;
                    if (tm.cons == Cons::Overkill) okOn = true;
                }
            }
            Check(dvOn && okOn, "C2: DamageValue reads 0.5 and Overkill reads a number for it (neither is 'not applicable')");
            Tuning tt = t; std::string why;
            Check(SetTuningScalar(tt, "t.unmeasuredDamage", 0.2f, &why) && tt.unmeasuredDamage == 0.2f, "C2: t.unmeasuredDamage is settable through SetTuningScalar");
            const Candidate* u2 = find(Generate(s, mage, tt), 0x3000, 0x3B600);
            Check(u2 && std::fabs(u2->f.expDamage - 13.8f) < 1e-3f, "C2: and the scalar moves the placeholder (0.2 x 69 = 13.8)");
            SetTuningScalar(tt, "t.unmeasuredDamage", 5.0f, &why);
            const Candidate* u3 = find(Generate(s, mage, tt), 0x3000, 0x3B600);
            Check(u3 && u3->f.expDamage < 69.0f && u3->f.expRate < u3->f.bestDamage, "C2: a scalar of 5 still holds the placeholder strictly below the best measured");
        }

        // C5: a capped Turn on a foe above its cap is no candidate; Turn on a valid foe stays
        {
            Snapshot s;
            s.self = Actor("Jesper", 0x14F00, 180, 200, 0, 0); s.self.mp = 400; s.self.mpMax = 400;
            s.playerId = 0x14;
            Combatant weak = Actor("Skeleton", 0x3B600, 100, 100, 600, 0, 8); weak.undead = true;
            Combatant strong = Actor("Deathlord", 0x3B601, 100, 100, 650, 0, 30); strong.undead = true;
            s.foes = { weak, strong };
            s.currentTargetId = 0x3B600; s.hasBook = true; s.combatSec = 3.0f;
            const std::uint32_t turns[3] = { 0x4D3F9, 0x4D3FA, 0x4D3FB };
            const float caps[3] = { 12.0f, 20.0f, 28.0f };
            for (int i = 0; i < 3; ++i) {
                SpellEntry e = Spell("Turn", turns[i], Prune::Nature::Control, 30); e.undeadOnly = true; e.levelCap = caps[i]; e.measured = true;
                s.book.entries.push_back(e);
            }
            const Generated g = Generate(s, mage, t);
            Check(find(g, turns[0], 0x3B600) && find(g, turns[1], 0x3B600) && find(g, turns[2], 0x3B600), "C5: on a level-8 foe all three Turns are candidates (under every cap)");
            Check(find(g, turns[0], 0x3B601) && find(g, turns[2], 0x3B601) && g.capQueued.size() == 3,
                  "F2: with NO will-work answer yet the book's cap removes nothing (the three pairs on the level-30 foe stay one lap) and they are queued to be asked");
            {
                Snapshot s2 = s;
                s2.willWork = { { turns[0], 0x3B601, Tri::No }, { turns[1], 0x3B601, Tri::No }, { turns[2], 0x3B601, Tri::Yes } };
                const Generated g2 = Generate(s2, mage, t);
                Check(!find(g2, turns[0], 0x3B601) && !find(g2, turns[1], 0x3B601) && find(g2, turns[2], 0x3B601) && g2.capQueued.empty(),
                      "C5 / F2: a will-work No removes the pair on a foe above the cap, a Yes keeps it (the cap is a hint, WillWork decides), and nothing is queued");
                Check(find(g2, turns[0], 0x3B600), "C5: Turn on the valid foe stays");
            }
            Check(Estimate::LevelCapBars(12.0f, 13) && !Estimate::LevelCapBars(12.0f, 12) && !Estimate::LevelCapBars(0.0f, 99), "C5: the bar is WillWork's own (level > cap; cap 0 = none)");
            // and the capped spell does not count as the foe's best option
            SpellEntry big = Spell("Capped Blast", 0x4000, Prune::Nature::Offense, 30); big.damage = 200.0f; big.measured = true; big.levelCap = 20.0f;
            SpellEntry small = Spell("Plain Bolt", 0x4001, Prune::Nature::Offense, 30); small.damage = 20.0f; small.measured = true;
            s.book.entries.push_back(big); s.book.entries.push_back(small);
            s.willWork = { { 0x4000, 0x3B601, Tri::No } };
            const Candidate* pb = find(Generate(s, mage, t), 0x4001, 0x3B601);
            Check(pb && std::fabs(pb->f.bestDamage - 20.0f / t.spellCastSec) < 1e-3f, "F3: a spell WillWork refused on a foe is not that foe's best option (the denominator skips it)");
        }

        // F1: an immune foe loses the pair, it does not score at full
        {
            Snapshot s = book(true);
            s.foes[0].resists = { { Prune::kAvResistFire, 100.0f }, { Prune::kAvResistFrost, 0.0f } };
            s.book.entries[0].resistAv = Prune::kAvResistFrost;   // Ice Spike (frost)
            s.book.entries[1].resistAv = Prune::kAvResistFire;    // Firebolt
            s.book.entries[2].resistAv = Prune::kAvResistFire;    // Elemental Flare
            Generated g = Generate(s, mage, t);
            Check(!find(g, 0x12FCD, 0x3B600) && !find(g, 0x2FF01, 0x3B600) && find(g, 0x1CEAD, 0x3B600),
                  "F1: a flame atronach (100 fire resist) is no target of the fire spells, and the frost spell stays");
            s.book.entries.erase(s.book.entries.begin());   // no frost option left: nothing but fire
            g = Generate(s, mage, t);
            bool anyCast = false;
            for (const Candidate& c : g.actions) if (c.family == Family::CastOffense) anyCast = true;
            Check(!anyCast, "F1: with only fire in the book the immune foe gets no cast candidate (never scored at full)");
        }
        // F4: a score-level check, unmeasured never outranks the measured best (same cost and reach, a foe weak to the unmeasured spell's element)
        {
            Snapshot s = book(true);
            s.foes[0].resists = { { Prune::kAvResistFire, -50.0f } };
            for (auto& e : s.book.entries) e.cost = 40.0f;
            SpellEntry unk = Spell("Unknown Fire", 0x3000, Prune::Nature::Offense, 40, 2000.0f, Prune::kAvResistFire); unk.school = kDestruction;
            s.book.entries.push_back(unk);
            const Generated g = Generate(s, mage, t);
            const Candidate* u = find(g, 0x3000, 0x3B600); const Candidate* best = find(g, 0x2FF01, 0x3B600);
            Check(u && best && ScoreOne(*u, Mind{}, Profile{}, t, 1, 0, nullptr) < ScoreOne(*best, Mind{}, Profile{}, t, 1, 0, nullptr),
                  "F4: on a foe weak to its element an unmeasured spell still scores below the measured best (no weakness bonus)");
        }
        // F5: a stream, a bolt and a long DoT on one unit (effect per cast second)
        {
            Snapshot s;
            s.self = Actor("Jesper", 0x14F00, 180, 200, 0, 0); s.self.mp = 400; s.self.mpMax = 400;
            s.playerId = 0x14;
            s.foes = { Actor("Bandit", 0x3B600, 100, 100, 600, 0) };
            s.currentTargetId = 0x3B600; s.hasBook = true; s.combatSec = 3.0f;
            SpellEntry bolt = Spell("Bolt", 0x5001, Prune::Nature::Offense, 30); bolt.damage = 30.0f; bolt.measured = true;
            SpellEntry stream = Spell("Stream", 0x5002, Prune::Nature::Offense, 30); stream.damage = 25.0f; stream.measured = true; stream.concentration = true;   // per second
            SpellEntry dot = Spell("Dot", 0x5003, Prune::Nature::Offense, 30); dot.damage = 60.0f; dot.measured = true;
            s.book.entries = { bolt, stream, dot };
            const Generated g = Generate(s, mage, t);
            const Candidate* cb = find(g, 0x5001, 0x3B600); const Candidate* cs = find(g, 0x5002, 0x3B600); const Candidate* cd = find(g, 0x5003, 0x3B600);
            const float bolt1 = 30.0f / t.spellCastSec, dot1 = 60.0f / t.spellCastSec;   // 20 and 40 per cast second; the stream 25 per second
            Check(cb && cs && cd && std::fabs(cb->f.expRate - bolt1) < 1e-3f && std::fabs(cs->f.expRate - 25.0f) < 1e-3f && std::fabs(cd->f.expRate - dot1) < 1e-3f &&
                  std::fabs(cb->f.bestDamage - dot1) < 1e-3f, "F5: bolt, stream and DoT read one unit (effect per cast second); the best is the DoT's 40");
            Check(cb && cs && cd && cb->f.expDamage == 30.0f && cs->f.expDamage == 25.0f && cd->f.expDamage == 60.0f, "F5: the raw cast stays in expDamage (Overkill reads it)");
        }

        // logs: the per-decision veto counts by consideration name
        {
            Snapshot s = book(true);
            Generated g = Generate(s, mage, t);
            for (Candidate& c : g.actions) c.f.willWork = Tri::No;
            const Decision d = Decide(Mind{}, g.actions, Profile{}, t, Tick(3));
            Check(d.vetoByCons[static_cast<std::size_t>(Cons::WillWork)] == 3 && d.vetoed == 3,
                  "log: Decision::vetoByCons counts the vetoes by the consideration that made them (will_work for the 3 casts; the attack is not vetoed)");
            const std::string line = FormatDecision(d, g.actions, t, -1, {}, 0.0);
            Check(line.find("vetoBy[will_work=") != std::string::npos, "log: the [iaus] line names them (vetoBy[will_work=N])");
            const Generated g2 = Generate(s, mage, t);
            const Decision d2 = Decide(Mind{}, g2.actions, Profile{}, t, Tick(3));
            const std::string line2 = FormatDecision(d2, g2.actions, t, 0, {}, 0.0);
            Check(line2.find("bestDmg[cast_offense") != std::string::npos && line2.find("Elemental Flare") != std::string::npos, "log: the [iaus] line names the best offense spell by raw expected damage with its score and rank");
        }
    }
}

namespace {
    // card G3 (rulings 2026-11-11): the Disengage gate (concealRoad / concealPoint / sneakClass / Found), the sneak hide's need, the
    // non-sneak FLEE (tree ON, hurt, a foe on him) and its pacing (no offense generated, his own heals boosted).
    void DisengageRules() {
        std::printf("\n== G3: the disengage gate, the hide need, the non-sneak flee ==\n");
        const Tuning& t = DefaultTuning();
        ClassGate thief; thief.resolved = true; thief.treeOn = true; thief.disengage = true; thief.sneakClass = true;
        ClassGate fighter; fighter.resolved = true; fighter.treeOn = true; fighter.disengage = true;
        const auto make = [&](float hp, Tri detects, bool onMe) {
            Snapshot s;
            s.self = Actor("Follower", 0x14F01, hp, 200, 0, 0);
            s.playerId = 0x14;
            s.foes = { Actor("Bandit", 0x3B610, 100, 100, 400, 0) };
            s.foes[0].detectsMe = detects;
            if (onMe) s.foes[0].targetId = 0x14F01;
            s.currentTargetId = 0x3B610; s.hasBook = true; s.combatSec = 3.0f;
            s.drawn = PostureKind::Melee; s.meleeReach = 200.0f;
            s.concealRoad = true; s.concealPoint = true;
            return s;
        };
        const auto count = [](const Generated& g, Family f) {
            int n = 0;
            for (const Candidate& c : g.actions) if (c.family == f) ++n;
            return n;
        };
        const auto find = [](const Generated& g, Family f) -> const Candidate* {
            for (const Candidate& c : g.actions) if (c.family == f) return &c;
            return nullptr;
        };
        // ---- the seam: Found reads G2's verdict, nothing else ----
        {
            Snapshot s = make(180, Tri::Yes, false);
            Check(Disengage::Found(s), "G3: a foe whose group record has him (detectsMe Yes) -> Found, though it targets someone else");
            s.foes[0].detectsMe = Tri::No;
            Check(!Disengage::Found(s), "G3: detectsMe No -> not found");
            s.foes[0].detectsMe = Tri::Unknown; s.foes[0].targetId = 0x14F01;
            Check(!Disengage::Found(s), "G3: detectsMe Unknown is not found, even when the foe targets him (the old target reading is gone)");
            s.foes[0].detectsMe = Tri::Yes; s.foes[0].paralysed = true;
            Check(!Disengage::Found(s), "G3: a paralysed foe does not count");
        }
        // ---- the hide run (a sneak class) ----
        {
            const Generated g = Generate(make(180, Tri::Yes, false), thief, t);
            const Candidate* d = find(g, Family::Disengage);
            Check(d && !d->f.disengageFlee && ScoreOne(*d, Mind{}, Profile{}, t, 1, 0, nullptr) > 0.0f, "G3: sneak class + road + point + found -> a hide Disengage that scores above 0");
            Snapshot a = make(180, Tri::Yes, false); a.concealRoad = false;
            Check(count(Generate(a, thief, t), Family::Disengage) == 0, "G3: no road (switch off / Harbinger absent) -> no Disengage");
            Snapshot b = make(180, Tri::Yes, false); b.concealPoint = false;
            Check(count(Generate(b, thief, t), Family::Disengage) == 0, "G3: no fresh point -> no Disengage");
            Check(count(Generate(make(180, Tri::No, false), thief, t), Family::Disengage) == 0, "G3: no foe has found him -> no hide run");
            Check(count(Generate(make(180, Tri::Yes, false), fighter, t), Family::Disengage) == 0, "G3: a non-sneak class at full health is never sent to hide");
            Candidate cd = *d; cd.f.hardCooldownLeft = 10.0f;
            Check(ScoreOne(cd, Mind{}, Profile{}, t, 1, 0, nullptr) == 0.0f, "G3: the hard cooldown (counted from the run's END) vetoes it");
            // need = the share of the counted foes that have found him
            Snapshot two = make(180, Tri::Yes, false);
            two.foes.push_back(Actor("Archer", 0x3B611, 100, 100, 700, 0)); two.foes[1].detectsMe = Tri::No;
            const Candidate* d2 = find(Generate(two, thief, t), Family::Disengage);
            Check(d2 && d2->f.detectShare == 0.5f && ScoreOne(*d2, Mind{}, Profile{}, t, 1, 0, nullptr) < ScoreOne(*d, Mind{}, Profile{}, t, 1, 0, nullptr),
                  "G3: one of two foes has found him -> half the need, a lower score than all of them");
            ClassGate noDis = thief; noDis.disengage = false;
            Check(count(Generate(make(180, Tri::Yes, false), noDis, t), Family::Disengage) == 0, "G3: a sneak class without kDisengage never hides");
        }
        // ---- the flee (a non-sneak class): hurt AND a foe on him, any follower, class tree on or off ----
        {
            const Generated g = Generate(make(50, Tri::Unknown, true), fighter, t);   // 25% of 200
            const Candidate* d = find(g, Family::Disengage);
            Check(d && d->f.disengageFlee && ScoreOne(*d, Mind{}, Profile{}, t, 1, 0, nullptr) > 0.0f, "G3: non-sneak, hurt under the retreat line, a foe on him -> a flee Disengage that scores above 0");
            Check(count(Generate(make(120, Tri::Unknown, true), fighter, t), Family::Disengage) == 0, "G3: 60% health -> no flee (it matters only under the retreat's health line)");
            Check(count(Generate(make(50, Tri::Unknown, false), fighter, t), Family::Disengage) == 0, "G3: hurt but no foe on him -> no flee");
            ClassGate treeOff = fighter; treeOff.treeOn = false;
            {   // classless flee (marth 2026-12-15, Q63): tree OFF restricts nothing, GateFor opens disengage there -> the same flee
                treeOff.disengage = true;
                const Candidate* dOff = find(Generate(make(50, Tri::Unknown, true), treeOff, t), Family::Disengage);
                Check(dOff && dOff->f.disengageFlee, "G3 classless: class tree OFF (disengage open, no sneak class) -> the flee is generated, hurt with a foe on him");
                Check(count(Generate(make(120, Tri::Unknown, true), treeOff, t), Family::Disengage) == 0, "G3 classless: tree OFF at 60% health -> no flee");
                Check(count(Generate(make(50, Tri::Unknown, false), treeOff, t), Family::Disengage) == 0, "G3 classless: tree OFF, hurt but no foe on him -> no flee");
                Check(Disengage::FleeWanted(fighter, 0.25f, make(50, Tri::Unknown, true)) && Disengage::FleeWanted(treeOff, 0.25f, make(50, Tri::Unknown, true)) &&
                          !Disengage::FleeWanted(thief, 0.25f, make(50, Tri::Unknown, true)), "G3 classless: FleeWanted true for tree-ON and tree-OFF non-sneak, false for a sneak class");
            }
            Check(count(Generate(make(50, Tri::Unknown, true), thief, t), Family::Disengage) == 0, "G3: a sneak class that no foe has found does not flee, however hurt (it hides, or fights)");
            Candidate hiCd = *d; hiCd.f.selfHp = 0.9f;
            Check(ScoreOne(hiCd, Mind{}, Profile{}, t, 1, 0, nullptr) == 0.0f, "G3: the flee's need is RetreatDanger: nothing at 90% health");
        }
        // ---- pacing while the flee runs ----
        {
            Snapshot s = make(50, Tri::Unknown, true);
            s.book.kit.potionsHealth = 2;
            s.self.mp = 100; s.self.mpMax = 100;
            s.book.entries = { Spell("Firebolt", 0x12FCD, Prune::Nature::Offense, 40, 2000, Prune::kAvResistFire) };
            const Generated before = Generate(s, fighter, t);
            Check(count(before, Family::Attack) > 0 && count(before, Family::CastOffense) > 0, "G3: before the flee, offense is generated");
            const float drinkBefore = [&] { const Candidate* c = find(before, Family::DrinkHealth); return c ? ScoreOne(*c, Mind{}, Profile{}, t, 1, 0, nullptr) : -1.0f; }();
            s.fleeRun = true;
            const Generated during = Generate(s, fighter, t);
            Check(count(during, Family::Attack) == 0 && count(during, Family::PowerAttack) == 0 && count(during, Family::CastOffense) == 0 &&
                      count(during, Family::Taunt) == 0 && count(during, Family::Retreat) == 0 && count(during, Family::Disengage) == 0,
                  "G3: while the flee runs no attack, power attack, offense cast, taunt, retreat or second disengage is generated");
            const Candidate* dr = find(during, Family::DrinkHealth);
            const float drinkDuring = dr ? ScoreOne(*dr, Mind{}, Profile{}, t, 1, 0, nullptr) : -1.0f;
            Check(dr && dr->f.fleeHeal && drinkBefore > 0.0f && drinkDuring > drinkBefore, "G3: a health potion is boosted while he flees (heal as soon as possible)");
            Check(count(Generate(s, fighter, t), Family::Disengage) == 0, "G3: no second flee while one runs");
        }
        // ---- a heal cast for himself is boosted, a heal for another is not ----
        {
            Snapshot s = make(50, Tri::Unknown, true);
            s.self.mp = 100; s.self.mpMax = 100;
            s.book.entries = { Spell("Healing", 0x12FD0, Prune::Nature::Heal, 40, 0, -1) };
            s.fleeRun = true;
            const Generated g = Generate(s, fighter, t);
            const Candidate* h = find(g, Family::CastHeal);
            Check(h && h->f.fleeHeal, "G3: a heal cast on himself carries the flee boost");
        }
    }
}

namespace {
    // Batch I (T2): block as a candidate, unweighted spells, the spell range, the back-off, the hidden step, the free entry's read.
    void BatchI() {
        std::printf("\n== Batch I: block, unweighted spells, H4 range, back-off, hidden step ==\n");
        const Tuning& t = DefaultTuning();
        const auto count = [](const Generated& g, Family f) {
            int n = 0;
            for (const Candidate& c : g.actions) if (c.family == f) ++n;
            return n;
        };
        const auto find = [](const Generated& g, Family f) -> const Candidate* {
            for (const Candidate& c : g.actions) if (c.family == f) return &c;
            return nullptr;
        };
        const auto score = [&](const Generated& g, Family f) {
            for (const Candidate& c : g.actions)
                if (c.family == f) return ScoreOne(c, Mind{}, Profile{}, t, 1, 0, nullptr);
            return -1.0f;
        };
        // ---- item 6: effects IAUS cannot weight ----
        Check(Prune::EffectWeighable(0) && Prune::EffectWeighable(4) && Prune::EffectWeighable(21) && Prune::EffectWeighable(46),
              "item 6: value modifier, absorb, paralysis, the last known archetype are weighable");
        Check(!Prune::EffectWeighable(1) && !Prune::EffectWeighable(43) && !Prune::EffectWeighable(-1) && !Prune::EffectWeighable(47) && !Prune::EffectWeighable(500),
              "item 6: a Script effect, a scripted spawn, kNone and an archetype past the last known are not");
        Check(Prune::WeighableSpell({ 1, 0 }) && !Prune::WeighableSpell({ 1, 43 }) && !Prune::WeighableSpell({}),
              "item 6: one weighable effect makes the spell weighable; script-only and an empty list do not");
        {
            Prune::StaticIn in; in.nature = Prune::Nature::Offense; in.weighable = false;
            Check(Prune::StaticDrop(in) == Prune::Drop::Unweighted, "item 6: a stated nature with nothing to weigh is dropped as Unweighted");
            in.weighable = true;
            Check(Prune::StaticDrop(in) == Prune::Drop::Keep, "item 6: weighable -> kept");
            in.nature = Prune::Nature::Unknown; in.weighable = false;
            Check(Prune::StaticDrop(in) == Prune::Drop::UnknownNature, "item 6: an unknown nature keeps its own reason");
        }
        {   // MFO-B865: the Wall shape rule. Firebolt / Flames / Fireball carry an impact hazard that does NOT drop to the ground
            Check(!Prune::IsWallShape(false, false, false), "B865: a bolt whose impact hazard does not drop to the ground is not a wall (kept)");
            Check(!Prune::IsWallShape(false, true, false), "B865: a stream with no drop-to-ground hazard is not a wall");
            Check(!Prune::IsWallShape(true, false, false), "B865: a fire-and-forget spell with a drop hazard is not a wall");
            Check(Prune::IsWallShape(true, true, false), "B865: a concentration stream whose impact hazard drops to the ground stays a Wall");
            Check(!Prune::IsWallShape(true, true, true), "B865: a Self concentration spell is not a wall");
            Prune::StaticIn in; in.nature = Prune::Nature::Offense; in.weighable = true;
            in.targetLocation = Prune::IsWallShape(true, true, false);
            Check(Prune::StaticDrop(in) == Prune::Drop::Placement, "B865: a real wall is still dropped as Placement (unchanged)");
            in.targetLocation = Prune::IsWallShape(false, false, false);
            Check(Prune::StaticDrop(in) == Prune::Drop::Keep, "B865: a bolt with an impact hazard is kept");
            in.targetLocation = true;   // a rune: delivery TargetLocation, not read from the impact hazard
            Check(Prune::StaticDrop(in) == Prune::Drop::Placement, "B865: a rune is unchanged");
            // the interim self-blast block (marth 11-24, D2; review F4: hostile by the engine, per effect). One effect = { hostile flag, EFIT area, impact hazard, payload }.
            struct Fx { bool h, area, impact, payload; };
            const auto blast = [](bool self, bool conc, Prune::Nature n, std::initializer_list<Fx> fx, bool hostileHazard) {
                bool hot = false;
                for (const Fx& e : fx) hot |= Prune::HostileAreaEffect(e.h, e.area, e.impact, e.payload);
                return Prune::IsSelfBlastPlacement(self, conc, n == Prune::Nature::Offense || n == Prune::Nature::Control, hot, hostileHazard);
            };
            using N = Prune::Nature;
            const Fx hurtArea{ true, true, false, false }, plainArea{ false, true, false, false }, hurtNoArea{ true, false, false, false }, plain{ false, false, false, false };
            // blocked: the record says hostile
            Check(blast(true, false, N::Control, { { true, true, true, true }, hurtArea }, false), "D2: Fire Storm is blocked");
            Check(blast(true, false, N::Control, { hurtArea, hurtArea }, false), "D2: Frost Nova is blocked");
            Check(blast(true, false, N::Control, { plain, hurtArea }, true), "D2: Blizzard is blocked");
            Check(blast(true, false, N::Buff, { plain, plain, plain }, true), "D2: MAG_Blizzard (its own effects unflagged, the hazard's spell is hostile) is blocked");
            Check(blast(true, false, N::Control, { hurtArea, hurtArea, plainArea }, false), "D2: Mass Paralysis / Hysteria / Mayhem (hostile flagged) are blocked");
            Check(blast(true, false, N::Offense, { hurtArea, hurtArea, plain }, false), "D2: REQ_Illusion5_Calm (hostile flagged) is blocked");
            Check(blast(true, false, N::Control, { hurtArea, hurtArea, hurtArea }, false), "D2: Bane of the Undead / Turn ritual (hostile area, undead-only conditions are not read) is blocked");
            Check(blast(true, false, N::Offense, { plain, plain, hurtArea }, false), "D2: MAG_CircleofProtection (a hostile flagged area slow, conditions are not read) is blocked");
            Check(blast(true, false, N::Offense, { { true, false, true, false } }, false), "D2: a hostile effect with an impact hazard and no EFIT area is blocked (B865 F1)");
            Check(blast(true, false, N::Offense, { { true, false, false, true } }, false), "D2: a hostile effect with a payload explosion is blocked");
            // the circles (review F9): their own effect is a benign Spawn Hazard, the hazard's SPELL is hostile by record (absorb or damage), so the one rule blocks them
            Check(blast(true, false, N::Buff, { plain }, true), "D2: Circle of Strength / Glory / the Moons, Talons of Nirn, Sanctuary, Consecrated Ground: blocked by their hazard's hostile spell");
            Check(!blast(true, false, N::Buff, { plain }, false), "D2: a circle whose hazard's spell is not hostile is a candidate");
            // candidates: not hostile by the engine
            Check(!blast(true, false, N::Control, { plainArea, plainArea }, false), "D2: Harmony (unflagged mass calm) is a candidate");
            Check(!blast(true, false, N::Control, { plainArea, plainArea, { false, false, true, false } }, false), "D2: MAG_Harmony (an impact hazard on an unflagged effect) is a candidate");
            Check(!blast(true, false, N::Offense, { plainArea, plain }, false), "D2: Vanish / Hallowed Weapon / Dispel Magic (detrimental, not hostile, area) are candidates");
            Check(!blast(true, false, N::Offense, { plainArea, hurtNoArea }, false), "D2: LoreRim Dispel Magic (the hostile effect has no area) is a candidate");
            Check(!blast(true, false, N::Offense, { hurtNoArea }, false), "D2: a self hostile spell with no area at all is not covered");
            Check(!blast(true, true, N::Offense, { hurtArea }, true), "D2: a Self concentration spell is not covered");
            Check(!blast(true, false, N::Buff, { hurtArea }, false), "D2: a self cloak (nature Buff) is kept whatever its flags");
            Check(!blast(true, false, N::Ward, { hurtArea }, false) && !blast(true, false, N::Heal, { plainArea }, false), "D2: a ward and an area heal are kept");
            Check(!blast(false, false, N::Offense, { hurtArea }, true), "D2: an aimed blast (Fireball) is kept");
            // review F1: the road of a picked summon (IAUS pick, claim, degrade, bCastSelf)
            using G = Prune::SummonGo;
            Check(Prune::SummonRoadFor(true, true, false, true) == G::Claim && Prune::SummonRoadFor(false, true, false, true) == G::Claim, "summon road: a served claim is the claim for both");
            Check(Prune::SummonRoadFor(true, false, false, true) == G::Defer, "summon road: an IAUS summon with no combat controller is deferred, never the one-shot");
            Check(Prune::SummonRoadFor(true, true, false, false) == G::Defer, "summon road: an IAUS summon with self casts off is deferred");
            Check(Prune::SummonRoadFor(true, false, true, true) == G::OneShot, "summon road: Harbinger absent keeps the documented direct degrade");
            Check(Prune::SummonRoadFor(false, false, false, true) == G::OneShot && Prune::SummonRoadFor(false, true, false, false) == G::OneShot, "summon road: a gambit rule is unchanged (no claim = the one-shot)");
            Check(Prune::SummonHoldsCastChannel(true, true), "summon cast channel: the claim road holds a hand, a claim and a lock, so the scan counts it as a cast");
            Check(!Prune::SummonHoldsCastChannel(false, true) && !Prune::SummonHoldsCastChannel(true, false), "summon cast channel: the one-shot / deferred road holds none (not a cast, as before)");
            in.selfBlast = in.targetLocation = true;
            Check(Prune::StaticDrop(in) == Prune::Drop::SelfBlast, "D2: the block names its own reason");
            in.targetLocation = false;
            Check(Prune::StaticDrop(in) == Prune::Drop::Keep, "D2: the reason bit never decides alone (a summon wins in IsPlacement)");
            // natures: what must stay a candidate is never Offense / Control
            Prune::NatureIn nat; nat.kind = Prune::Kind::Offense; nat.selfCloak = true;
            Check(Prune::ClassifyNature(nat) == Prune::Nature::Buff, "D2: a hostile self cloak's nature is Buff (kept)");
            nat = {}; nat.kind = Prune::Kind::Offense; nat.ward = true;
            Check(Prune::ClassifyNature(nat) == Prune::Nature::Ward, "D2: a ward's nature is Ward (kept)");
            nat = {}; nat.kind = Prune::Kind::Offense; nat.control = true;
            Check(Prune::ClassifyNature(nat) == Prune::Nature::Control, "D2: a blast with a fear / paralysis rider (Fire Storm) is Control, which the block covers");
        }
        {   // placed-spells L1: the one placement rule, today's answers
            using P = Prune::PlacementIn;
            Check(!Prune::IsPlacement(P{}), "placed L1: nothing set = not a placement (an aimed bolt)");
            { P p; p.targetLocationDelivery = true; Check(Prune::IsPlacement(p), "placed L1: target location delivery is a placement"); }
            { P p; p.rune = p.targetLocationDelivery = true; Check(Prune::IsPlacement(p), "placed L1: a rune is a placement"); }
            { P p; p.wall = true; Check(!Prune::IsPlacement(p), "placed M3: a wall is kept (an aimed stream; the area guard closes it)"); }
            { P p; p.wall = p.targetLocationDelivery = true; Check(Prune::IsPlacement(p), "placed M3: a wall that is also a target-location spell still has no point to name"); }
            { P p; p.tlBurst = p.targetLocationDelivery = true; Check(Prune::IsPlacement(p), "placed L1: a location burst is a placement"); }
            { P p; p.selfBlast = true; Check(Prune::IsPlacement(p), "placed L1: PlacementIn::selfBlast still places (the game fills it with the hazard arm only since M4)"); }
            { P p; p.summon = true; Check(!Prune::IsPlacement(p), "placed L1: a Self summon is not a placement"); }
            { P p; p.summon = p.targetLocationDelivery = true; Check(!Prune::IsPlacement(p), "placed M1: Conjure Familiar (target location summon) is kept"); }
            { P p; p.summon = p.targetLocationDelivery = p.rune = p.wall = p.tlBurst = p.selfBlast = true; Check(!Prune::IsPlacement(p), "placed M1: summon wins over every placed kind"); }
            {
                Prune::StaticIn in; in.nature = Prune::Nature::Summon;
                P p; p.summon = p.targetLocationDelivery = true; in.targetLocation = Prune::IsPlacement(p);
                Check(Prune::StaticDrop(in) == Prune::Drop::Keep, "placed M1: a target location summon is an IAUS candidate");
                in.roadUnsupported = true;
                Check(Prune::StaticDrop(in) == Prune::Drop::Unanimated, "placed M1: the animation rule still goes first");
            }
        }
        // ---- item 4: the block family ----
        ClassGate knight; knight.resolved = true; knight.treeOn = true; knight.block = true;
        ClassGate warrior; warrior.resolved = true; warrior.treeOn = true;
        const auto melee = [&]() {
            Snapshot s;
            s.self = Actor("Knight", 0x14F01, 100, 200, 0, 0);
            s.playerId = 0x14;
            s.foes = { Actor("Bandit", 0x3B610, 100, 100, 150, 0) };
            s.foes[0].targetId = 0x14F01; s.foes[0].swinging = true;
            s.currentTargetId = 0x3B610; s.hasBook = true; s.combatSec = 3.0f;
            s.drawn = PostureKind::Melee; s.meleeReach = 200.0f;
            s.blockRoad = true;
            return s;
        };
        Check(count(Generate(melee(), knight, t), Family::Block) == 1, "item 4: a class with the Block row + the road + a swing in the air -> a Block candidate");
        Check(count(Generate(melee(), warrior, t), Family::Block) == 0, "item 4: a class with no Block row is never given one (Q-melee-2)");
        { Snapshot s = melee(); s.blockRoad = false; Check(count(Generate(s, knight, t), Family::Block) == 0, "item 4: no road -> no Block"); }
        { Snapshot s = melee(); s.foes[0].swinging = false; Check(count(Generate(s, knight, t), Family::Block) == 0, "item 4: no swing in the air -> no Block"); }
        {   // Q-S-5: the guard line
            Snapshot s = melee(); s.foes[0].swinging = false; s.foes[0].taunted = true;
            s.foes.push_back(Actor("Bandit2", 0x3B611, 100, 100, 160, 0)); s.foes[1].targetId = 0x14F01; s.foes[1].taunted = true; s.foes[0].tauntedByMe = s.foes[1].tauntedByMe = true;
            const Generated g = Generate(s, knight, t);
            const Candidate* b = find(g, Family::Block);
            Check(b && b->f.tauntedOnMe == 2 && !b->f.foeSwinging && score(g, Family::Block) > score(g, Family::Attack),
                  "Q-S-5: two taunted foes on him, one in striking distance, no swing seen -> a Block that outranks the attack");
            s.foes[0].tauntedByMe = s.foes[1].tauntedByMe = true;
            const Generated g2 = Generate(s, knight, t);
            Check(count(g2, Family::Block) == 1, "Q-S-5: counted by his OWN taunts (tauntedByMe)");
            { Snapshot o = s; o.foes[0].tauntedByMe = o.foes[1].tauntedByMe = false;
              Check(count(Generate(o, knight, t), Family::Block) == 0, "Q-S-5: foes pinned by another taunter do not make the guard line"); }
            { Snapshot h = s; h.self.hp = 30; h.self.hpMax = 200; h.book.kit.potionsHealth = 2;
              Check(count(Generate(h, knight, t), Family::Block) == 0, "Q-S-5: hurt (below the drink line) with a health potion -> no guard line, he drinks first");
              h.book.kit.potionsHealth = 0;
              Check(count(Generate(h, knight, t), Family::Block) == 1, "Q-S-5: hurt with NO potion -> the guard line stands"); }
            {   // per-class curves: the Knight's own drink line decides it (hp 0.5, a health potion, two foes taunted by him)
              Snapshot k = s; k.self.hp = 100; k.self.hpMax = 200; k.book.kit.potionsHealth = 1;
              ClassGate kd = knight, kh = knight; kh.drinkHealthLine = 0.80f;
              Check(count(Generate(k, kd, t), Family::Block) == 1, "per-class curves: hp 0.5 above the default 0.34 line -> the guard line stands");
              Check(count(Generate(k, kh, t), Family::Block) == 0, "per-class curves: the same Knight with his line at 0.80 -> the guard line is off, he drinks first"); }
            s.foes[1].taunted = false; s.foes[1].tauntedByMe = false;
            Check(count(Generate(s, knight, t), Family::Block) == 0, "Q-S-5: one taunted foe and no swing in the air -> no Block");
            s.foes[1].taunted = s.foes[1].tauntedByMe = true; s.guardHeld = true;
            const Candidate* r = find(Generate(s, knight, t), Family::Block);
            Check(r && r->f.hardCooldownSec == 0.0f, "Q-S-5: while the guard stands the renewal carries no row cooldown");
        }
        {   // the held-guard gate (marth Q-melee-3)
            Snapshot s = melee(); s.guardHeld = true;
            const Generated g = Generate(s, knight, t);
            Check(count(g, Family::Attack) == 0 && count(g, Family::PowerAttack) == 0 && count(g, Family::Taunt) == 0 && count(g, Family::Bash) == 0,
                  "item 4: while the guard stands no attack, power attack, taunt or bash is generated");
            Check(count(g, Family::Block) == 1, "item 4: the Block row stays generated while the guard stands (the renewal)");
        }
        {   // the row's own cooldown
            ClassGate k = knight; k.blockCooldownSec = 4.0f;
            const Candidate* b = find(Generate(melee(), k, t), Family::Block);
            Check(b && b->f.hardCooldownSec == 4.0f, "item 4: the class row's cooldown is the candidate's hard cooldown");
        }
        // ---- item 1: the spell range ----
        SpellEntry firebolt = Spell("Firebolt", 0x12FCD, Prune::Nature::Offense, 40, 2000, Prune::kAvResistFire);
        SpellEntry flames = Spell("Flames", 0x12FCE, Prune::Nature::Offense, 5, 300, Prune::kAvResistFire); flames.concentration = true;   // reach under StrikeDistance (400)
        SpellEntry frostbite = Spell("Frostbite", 0x12FCF + 0x20, Prune::Nature::Offense, 5, 600, Prune::kAvResistFrost); frostbite.concentration = true;   // reach past it (marth 11-13, aaacee6e)
        SpellEntry touch = Spell("Touch", 0x12FCF, Prune::Nature::Offense, 30, 0, Prune::kAvResistFire); touch.touch = true;
        SpellEntry blast = Spell("Blast", 0x12FD1, Prune::Nature::Offense, 30, 0, Prune::kAvResistFire); blast.selfDelivery = true; blast.areaUnits = 500;
        const Reposition::Range rf = Reposition::SpellRange(firebolt, 200.0f);
        Check(std::fabs(rf.desired - 1800.0f) < 0.01f && std::fabs(rf.minimum - 720.0f) < 0.01f, "H4: aimed = the furthest range x0.9, minimum 0.4 of that");
        const Reposition::Range rc = Reposition::SpellRange(flames, 200.0f);
        Check(std::fabs(rc.desired - 240.0f) < 0.01f && rc.minimum == 0.0f, "H4: a short concentration (cone) spell (reach under the strike distance) = its range x0.8, no minimum");
        const Reposition::Range rfb = Reposition::SpellRange(frostbite, 200.0f);
        Check(std::fabs(rfb.desired - 480.0f) < 0.01f && std::fabs(rfb.minimum - 192.0f) < 0.01f, "H4: a concentration spell that out-ranges melee (Frostbite) = its range x0.8 with the 0.4 minimum");
        const Reposition::Range rt = Reposition::SpellRange(touch, 200.0f);
        Check(std::fabs(rt.desired - 160.0f) < 0.01f && rt.minimum == 0.0f, "H4: touch = the melee reach x0.8, no minimum");
        Check(std::fabs(Reposition::SpellRange(blast, 200.0f).desired - 400.0f) < 0.01f, "H4: a Self-delivered blast = its area x0.8");
        SpellEntry none = Spell("None", 0x12FD2, Prune::Nature::Offense, 30, 0, Prune::kAvResistFire);
        Check(!Reposition::SpellRange(none, 200.0f).Known(), "H4: a spell whose record gives no range keeps none");
        ClassGate mage; mage.resolved = true; mage.treeOn = true; mage.spellsOnClass = true;
        const auto caster = [&](float dist, const SpellEntry& sp) {
            Snapshot s;
            s.self = Actor("Mage", 0x14F01, 150, 200, 0, 0);
            s.self.mp = 200; s.self.mpMax = 200;
            s.playerId = 0x14;
            s.foes = { Actor("Bandit", 0x3B610, 100, 100, dist, 0) };
            s.foes[0].targetId = 0x14F01;
            s.currentTargetId = 0x3B610; s.hasBook = true; s.combatSec = 3.0f;
            s.drawn = PostureKind::None; s.meleeReach = 200.0f;
            s.book.entries = { sp };
            s.equippedSpell = sp.form;
            return s;
        };
        {
            Reposition::Close c;
            Check(Reposition::RangeToHold(caster(3000, firebolt), mage, c) && c.far && c.foe == 0x3B610 && std::fabs(c.radius - 1800.0f) < 0.01f,
                  "H4: the foe beyond the range x1.15 -> close, R = the derived range");
            Check(Reposition::RangeToHold(caster(1500, firebolt), mage, c) && !c.far, "H4: inside the range the bound is refreshed but nothing new is filed");
            Snapshot s = caster(3000, firebolt); s.drawn = PostureKind::Melee;
            Check(!Reposition::RangeToHold(s, mage, c), "H4: with a weapon drawn it is not the spell phase");
            Snapshot s2 = caster(3000, firebolt); s2.equippedSpell = 0;
            Check(!Reposition::RangeToHold(s2, mage, c), "H4: no spell in his hand -> no range to keep");
            ClassGate noCast = mage; noCast.spellsOnClass = false;
            Check(!Reposition::RangeToHold(caster(3000, firebolt), noCast, c), "H4: a class that does not cast never closes on a spell range");
            // Q-I-2: the shortest range of one delivery type over BOTH hands; touch + distance = the distance range unless touch is the better cast
            Snapshot two = caster(3000, firebolt); two.book.entries = { firebolt, flames }; two.equippedSpellOther = flames.form;
            Check(Reposition::RangeToHold(two, mage, c) && std::fabs(c.radius - 240.0f) < 0.01f, "Q-I-2: two distance spells (aimed 1800, stream 240) -> the shortest range");
            Snapshot mix = caster(3000, firebolt); mix.book.entries = { firebolt, touch }; mix.equippedSpellOther = touch.form;
            Check(Reposition::RangeToHold(mix, mage, c) && std::fabs(c.radius - 1800.0f) < 0.01f, "Q-I-2: touch + distance, the touch spell not the chosen cast -> the distance spell's range");
            mix.chosenCast = touch.form;
            Check(Reposition::RangeToHold(mix, mage, c) && std::fabs(c.radius - 160.0f) < 0.01f && c.far, "Q-I-2: the touch spell is the cast IAUS chose -> he closes for the touch range");
            mix.touchSpent = true;
            Check(Reposition::RangeToHold(mix, mage, c) && std::fabs(c.radius - 1800.0f) < 0.01f, "Q-I-2: right after the touch cast the range is the distance spell's again");
            mix.foes[0].dist = 100.0f; mix.foes[0].targetId = 0;   // the foe he just touched does not even have him as its target
            Check(Reposition::BackOffNeed(mix, mage) > 0.5f, "Q-I-2: after the touch cast a foe inside the distance spell's minimum is a back-off reason, aimed at him or not");
            mix.touchSpent = false;
            Check(Reposition::BackOffNeed(mix, mage) == 0.0f, "Q-I-2: with the touch cast still wanted, and the foe not on him, there is no back-off");
        }
        // ---- items 1 and 3: the back-off ----
        {
            Snapshot s = caster(300, firebolt); s.backOffRoad = true; s.backOffPoint = true;
            const Generated g = Generate(s, mage, t);
            const Candidate* b = find(g, Family::BackOff);
            Check(b && b->form == Reposition::kBackOffForm && std::fabs(b->f.backOffNeed - (1.0f - 300.0f / 720.0f)) < 0.001f && score(g, Family::BackOff) > 0.0f,
                  "H4: a melee foe on a mage inside 0.4 of the spell's range -> a BackOff candidate whose need is how far inside");
            Snapshot far = caster(900, firebolt); far.backOffRoad = true; far.backOffPoint = true;
            Check(count(Generate(far, mage, t), Family::BackOff) == 0, "H4: outside the minimum -> no back-off");
            Snapshot noRoad = caster(300, firebolt); noRoad.backOffRoad = true; noRoad.backOffPoint = false;
            Check(count(Generate(noRoad, mage, t), Family::BackOff) == 0, "H4: no fresh point -> no back-off");
            Snapshot cone = caster(100, flames); cone.backOffRoad = true; cone.backOffPoint = true;
            Check(count(Generate(cone, mage, t), Family::BackOff) == 0, "H4: a cone / touch spell wants the foe near: no minimum, no back-off");
            Snapshot rangedFoe = caster(300, firebolt); rangedFoe.backOffRoad = true; rangedFoe.backOffPoint = true; rangedFoe.foes[0].rangedWeapon = true;
            Check(count(Generate(rangedFoe, mage, t), Family::BackOff) == 0, "H4: a foe that does not have to close does not push him back");
            Snapshot held = caster(300, firebolt); held.backOffRoad = true; held.backOffPoint = true; held.guardHeld = true;
            Check(count(Generate(held, mage, t), Family::BackOff) == 0, "item 4 x H4: not while a guard stands");
        }
        ClassGate merc; merc.resolved = true; merc.treeOn = true; merc.backOffPressed = true;
        const auto pressed = [&](int foes) {
            Snapshot s;
            s.self = Actor("Mercenary", 0x14F01, 150, 200, 0, 0);
            s.playerId = 0x14;
            for (int i = 0; i < foes; ++i) {
                s.foes.push_back(Actor("Bandit", 0x3B610u + static_cast<std::uint32_t>(i), 100, 100, 120.0f + 20.0f * static_cast<float>(i), 0));
                s.foes.back().targetId = 0x14F01;
            }
            s.currentTargetId = 0x3B610; s.hasBook = true; s.combatSec = 3.0f;
            s.drawn = PostureKind::Melee; s.meleeReach = 200.0f;
            s.backOffRoad = true; s.backOffPoint = true;
            return s;
        };
        {
            Check(count(Generate(pressed(1), merc, t), Family::BackOff) == 0, "Q-T2-3: one foe on the Mercenary is a duel: no back-off");
            const Candidate* two = find(Generate(pressed(2), merc, t), Family::BackOff);
            Check(two && std::fabs(two->f.backOffNeed - 0.6f) < 0.001f, "Q-T2-3: two foes press the Mercenary -> a BackOff candidate, need 0.6");
            const Candidate* four = find(Generate(pressed(4), merc, t), Family::BackOff);
            Check(four && std::fabs(four->f.backOffNeed - 1.0f) < 0.001f, "Q-T2-3: four or more -> need 1.0");
            ClassGate knightLike; knightLike.resolved = true; knightLike.treeOn = true;
            Check(count(Generate(pressed(3), knightLike, t), Family::BackOff) == 0, "Q-T2-3: Knight and Warrior keep no way out by design");
            Snapshot far = pressed(2); far.foes[0].dist = 900; far.foes[1].dist = 950;
            Check(count(Generate(far, merc, t), Family::BackOff) == 0, "Q-T2-3: foes that are not within striking distance do not press him");
        }
        // ---- item 5: the hidden step ----
        ClassGate thief; thief.resolved = true; thief.treeOn = true; thief.sneakClass = true; thief.disengage = true;
        const auto hidden = [&](float dist, PostureKind pk) {
            Snapshot s;
            s.self = Actor("Thief", 0x14F01, 180, 200, 0, 0);
            s.playerId = 0x14;
            s.foes = { Actor("Bandit", 0x3B610, 100, 100, dist, 0) };
            s.foes[0].detectsMe = Tri::No;
            s.currentTargetId = 0x3B610; s.hasBook = true; s.combatSec = 3.0f;
            s.drawn = pk; s.meleeReach = 200.0f;
            s.selfSneaking = true; s.hideRoad = true;
            s.stepRoad = true; s.stepPoint = true;
            return s;
        };
        {
            const Generated g = Generate(hidden(900, PostureKind::Melee), thief, t);
            Check(count(g, Family::Step) == 1 && count(g, Family::Sneak) == 1, "G18: hidden, the blade foe out of reach, a point known -> a Step beside the hold row");
            const Candidate* st = find(g, Family::Step);
            Check(st && st->form == Reposition::kStepForm && st->target == 0x3B610, "G18: the step is for that foe and carries its kind");
            Check(score(g, Family::Step) > score(g, Family::Sneak) && score(g, Family::Sneak) > 0.0f, "G18: the step outranks the hold row it replaces");
            Check(count(Generate(hidden(150, PostureKind::Melee), thief, t), Family::Step) == 0, "G18: a blow is ready (foe in reach) -> the blow, not a step");
            Snapshot noPt = hidden(900, PostureKind::Melee); noPt.stepPoint = false;
            Check(count(Generate(noPt, thief, t), Family::Step) == 0 && count(Generate(noPt, thief, t), Family::Sneak) == 1, "G18: no fresh point -> the hold row stands still, as before");
            Snapshot seen = hidden(900, PostureKind::Melee); seen.foes[0].detectsMe = Tri::Yes;
            Check(count(Generate(seen, thief, t), Family::Step) == 0, "G18: a foe has him -> no step (the hide run is for that)");
            Snapshot unk = hidden(900, PostureKind::Melee); unk.foes[0].detectsMe = Tri::Unknown;
            Check(count(Generate(unk, thief, t), Family::Step) == 0, "G18: no verdict from the engine -> no step (not read as hidden)");
            Check(count(Generate(hidden(900, PostureKind::None), thief, t), Family::Step) == 0, "G18: a caster's hands never step to strike");
            Snapshot bow = hidden(1500, PostureKind::Bow); bow.foes[0].sight = Sight::Occluded;
            Check(count(Generate(bow, thief, t), Family::Step) == 1, "G18: a bow with no line of fire on the unaware foe -> a Step");
            Snapshot bowLine = hidden(1500, PostureKind::Bow); bowLine.foes[0].sight = Sight::Visible;
            Check(count(Generate(bowLine, thief, t), Family::Step) == 0, "G18: a bow with a line of fire is a blow, not a step");
            Snapshot cd = hidden(900, PostureKind::Melee);
            const Generated gc = Generate(cd, thief, t);
            const Candidate* sc = find(gc, Family::Step);
            Check(sc && sc->f.hardCooldownSec == t.stepCooldownSec, "G18: the step carries its hard cooldown");
        }
    }

    // Per-class curves (ruling Q-class-curves): the shipped table overrides nothing (every class scores bit-identically to the
    // uncustomised catalogue), and an override changes ONLY the (family, consideration) it names, ONLY for the Profile that holds it.
    void ClassCurveRows() {
        namespace CC = MFO::Iaus::ClassCurves;
        std::printf("\n=== per-class curves ===\n");
        const Tuning& t = DefaultTuning();
        const Candidate drink = Drink(Family::DrinkHealth, "Health Potion", 0x0003EADD, 3, 0.45f, 1.0f, 1.0f);
        const Candidate atk = Drink(Family::DrinkStamina, "Stamina Potion", 0x0003EADF, 3, 1.0f, 0.45f, 1.0f);   // a second family that reads the SAME Cons (DrinkNeed)
        const Mind m{};
        const Profile none;
        const float d0 = ScoreOne(drink, m, none, t, 3, 0.0f, nullptr), a0 = ScoreOne(atk, m, none, t, 3, 0.0f, nullptr);
        Check(d0 > 0.0f && a0 > 0.0f, "class curves: the probe candidates score above 0");
        // The shipped table after the sim batch (2026-11-12): the edge-number search found no curve override that passed every gate, so
        // every row still has none (the school shape is a Scalars value, checked below) and scores these probes bit-identically.
        // Batch 3 (iaus-sim-v2.md 35) wrote POSTURE values into rows 1 (ranged), 6 (archer), 8 (evoker), 10 (healer): those rows carry only
        // Family::Posture overrides / weights (the drink and attack probes below are untouched by them); every other row still has none.
        bool same = true, empty = true, postureOnly = true;
        for (std::size_t i = 0; i < CC::kRows; ++i) {
            const Profile& p = CC::ProfileFor(static_cast<std::uint8_t>(i));
            if (i == 1 || i == 6 || i == 8 || i == 10) {
                postureOnly = postureOnly && !(p.curves.empty() && p.weights.empty());
                for (const auto& o : p.curves) postureOnly = postureOnly && o.family == Family::Posture;
                for (const auto& o : p.weights) postureOnly = postureOnly && o.family == Family::Posture;
            } else
            empty = empty && p.curves.empty() && p.weights.empty();
            for (const float fw : p.family) empty = empty && fw == 1.0f;
            same = same && ScoreOne(drink, m, p, t, 3, 0.0f, nullptr) == d0 && ScoreOne(atk, m, p, t, 3, 0.0f, nullptr) == a0;
        }
        Check(empty && same, "class curves: every shipped row but the batch 3 posture rows has no curve override, and every row scores the drink probes bit-identically to the default Profile");
        Check(postureOnly, "class curves: the batch 3 rows (ranged, archer, evoker, healer) carry posture overrides only");
        Check(&CC::ProfileFor(0xFF) != nullptr && CC::ProfileFor(0xFF).curves.empty(), "class curves: no resolved class = the empty default Profile");
        Check(&CC::ProfileFor(3) == &CC::ProfileFor(3), "class curves: a class's Profile is cached (the same object every call)");
        ClassGate g; CC::Apply(3, g);
        Check(g.curveClass == 3 && g.drinkHealthLine == kDrinkHealthLine && g.touchSpentSec == Reposition::kTouchSpentSec, "class curves: a shipped row's edge constants are the shared constants");
        // an override equal to the shared curve changes nothing
        CC::Row same1;
        Check(CC::SetCurveParam(same1, Family::DrinkHealth, Cons::DrinkNeed, t.curve[static_cast<std::size_t>(Cons::DrinkNeed)], "a", t.curve[static_cast<std::size_t>(Cons::DrinkNeed)].a), "class curves: SetCurveParam creates an override");
        Check(ScoreOne(drink, m, CC::Build(same1), t, 3, 0.0f, nullptr) == d0, "class curves: an override equal to the shared curve scores bit-identically");
        // a different shape changes that family's score only
        CC::Row knight;
        CC::SetCurveParam(knight, Family::DrinkHealth, Cons::DrinkNeed, t.curve[static_cast<std::size_t>(Cons::DrinkNeed)], "b", 0.60f);   // the midpoint moves up: he drinks sooner
        const Profile pk = CC::Build(knight);
        const float dk = ScoreOne(drink, m, pk, t, 3, 0.0f, nullptr);
        Check(dk > d0, "class curves: a DrinkNeed midpoint override changes the drink's score (up for a later midpoint)");
        Check(ScoreOne(atk, m, pk, t, 3, 0.0f, nullptr) == a0, "class curves: ...and no other family's score (a DrinkStamina candidate reads the same DrinkNeed Cons)");
        Check(ScoreOne(drink, m, none, t, 3, 0.0f, nullptr) == d0 && ScoreOne(drink, m, CC::ProfileFor(3), t, 3, 0.0f, nullptr) == d0, "class curves: ...and no other Profile's (the override lives in that Profile only)");
        Check(!CC::SetCurveParam(knight, Family::Attack, Cons::DrinkNeed, t.curve[0], "nope", 1.0f) && !CC::SetScalar(knight, "nope", 1.0f), "class curves: a bad param name is refused");
        // the edge constant reaches the generator: a Knight below the (raised) line with a potion drops the guard line
        CC::Row line; CC::SetScalar(line, "drinkHealthLine", 0.80f);
        ClassGate gl; CC::Apply(line, 5, gl);
        Check(gl.curveClass == 5 && gl.drinkHealthLine == 0.80f, "class curves: an edited row's edge constant lands on the gate");
        // the tree-OFF base classes have their own rows, seeded from the T1 rows
        Check(CC::kRows == CC::kClassRows + 3 && CC::Defaults()[CC::kBaseOffFirst].curves.empty() && &CC::ProfileFor(static_cast<std::uint8_t>(CC::kBaseOffFirst)) != &CC::ProfileFor(0),
              "class curves: the three tree-OFF base classes have their own rows (35..37), apart from the T1 rows");
        // the guard-line cut-off follows the row's own DrinkNeed midpoint unless a value is set
        CC::Row mid; CC::SetCurveParam(mid, Family::DrinkHealth, Cons::DrinkNeed, t.curve[static_cast<std::size_t>(Cons::DrinkNeed)], "b", 0.55f);
        ClassGate gm; CC::Apply(mid, 4, gm);
        Check(gm.drinkHealthLine == 0.55f, "class curves: with no explicit scalar the edge line follows the row's DrinkNeed midpoint");
        CC::SetScalar(mid, "drinkHealthLine", 0.20f); CC::Apply(mid, 4, gm);
        Check(gm.drinkHealthLine == 0.20f, "class curves: an explicit drinkHealthLine wins over the midpoint");
        // per-class weights (card I8's shape, filled by the tuning): a family multiplier and a consideration exponent, this class only
        CC::Row fam1; Check(CC::SetFamilyWeight(fam1, Family::DrinkHealth, 1.0f) && ScoreOne(drink, m, CC::Build(fam1), t, 3, 0.0f, nullptr) == d0, "class weights: a family weight of 1.0 scores bit-identically");
        CC::Row fam2; CC::SetFamilyWeight(fam2, Family::DrinkHealth, 1.25f);
        Check(ScoreOne(drink, m, CC::Build(fam2), t, 3, 0.0f, nullptr) > d0 && ScoreOne(atk, m, CC::Build(fam2), t, 3, 0.0f, nullptr) == a0, "class weights: a family weight moves that family's score and no other's");
        Check(!CC::SetFamilyWeight(fam2, Family::DrinkHealth, 0.0f) && !CC::SetFamilyWeight(fam2, Family::DrinkHealth, -1.0f) && !CC::SetFamilyWeight(fam2, Family::DrinkHealth, std::numeric_limits<float>::quiet_NaN()) && !CC::SetFamilyWeight(fam2, static_cast<Family>(200), 1.0f),
              "class weights: a family weight is > 0 and finite (a class weight never switches a family off), a bad family is refused");
        CC::Row cw; Check(CC::SetWeight(cw, Family::DrinkHealth, Cons::DrinkNeed, 2.0f), "class weights: SetWeight takes a consideration exponent");
        Check(ScoreOne(drink, m, CC::Build(cw), t, 3, 0.0f, nullptr) < d0 && ScoreOne(atk, m, CC::Build(cw), t, 3, 0.0f, nullptr) == a0, "class weights: a larger exponent lowers that family's term (the raw value is under 1) and no other family's");
        Check(!CC::SetWeight(cw, Family::DrinkHealth, Cons::DrinkNeed, 0.0f) && !CC::SetWeight(cw, Family::DrinkHealth, Cons::kCount, 1.0f), "class weights: a consideration exponent is > 0 and the pair must exist");
        // Piece points: one point's x or y; only on a Piece curve, only a point it has, the x order kept
        const std::array<std::array<float, 2>, 3> pts = { { { 0.0f, 0.2f }, { 0.5f, 0.9f }, { 1.0f, 1.0f } } };
        const Curve piece = Piece(pts);
        CC::Row pr; Check(CC::SetCurveParam(pr, Family::Attack, Cons::Los, piece, "py1", 0.6f) && pr.curves.size() == 1 && pr.curves[0].curve.py[1] == 0.6f && pr.curves[0].curve.py[0] == 0.2f && Eval(pr.curves[0].curve, 0.5f) == 0.6f,
              "class curves: a Piece point's y is a per-class knob (py<i>)");
        Check(CC::SetCurveParam(pr, Family::Attack, Cons::Los, piece, "px1", 0.25f) && pr.curves[0].curve.px[1] == 0.25f, "class curves: a Piece point's x moves between its neighbours (px<i>)");
        Check(!CC::SetCurveParam(pr, Family::Attack, Cons::Los, piece, "px1", 1.5f) && !CC::SetCurveParam(pr, Family::Attack, Cons::Los, piece, "px1", -0.1f) && !CC::SetCurveParam(pr, Family::Attack, Cons::Los, piece, "py3", 0.5f)
              && !CC::SetCurveParam(pr, Family::Attack, Cons::Los, piece, "px1", 0.0f) && !CC::SetCurveParam(pr, Family::Attack, Cons::Los, piece, "px1", 1.0f) && pr.curves[0].curve.px[1] == 0.25f   /* review F7: an x equal to a neighbour is refused */
              && !CC::SetCurveParam(pr, Family::Attack, Cons::Los, piece, "py0", std::numeric_limits<float>::infinity()), "class curves: a Piece x past or ON a neighbour, a point the curve does not have and a non-finite value are refused");
        CC::Row np; Check(!CC::SetCurveParam(np, Family::DrinkHealth, Cons::DrinkNeed, t.curve[static_cast<std::size_t>(Cons::DrinkNeed)], "py0", 0.5f) && np.curves.empty(), "class curves: a point edit on a curve that is not a Piece is refused and creates no override");
    }

    // School affinity (ruling Q-school-affinity): a smooth wave over the school circle, a multiplier only.
    // ── spell perks (ClickUp 1dfcuabd2pk): Snapshot::PerkRead's spell group -> Facts::spellPerkEdge -> Cons::BoostSpellPerks ──
    void SpellPerkRows() {
        std::printf("\n=== spell perks (perk-effect reader) ===\n");
        const Tuning& t = DefaultTuning();
        // The pure input rule.
        PerkRead p;
        Check(PerkSpellEdge(p, 0) < 0.0f, "spell perks: an unread group is not known (edge < 0)");
        p.spellsRead = true;
        Check(PerkSpellEdge(p, 0) < 0.0f, "spell perks: a school with no spell asked is not known");
        p.spellCount[0] = 2;
        Check(PerkSpellEdge(p, 0) == 0.0f, "spell perks: no perk in the school = edge 0");
        p.spellCost[0] = 0.5f;
        Check(std::fabs(PerkSpellEdge(p, 0) - 0.5f) < 1e-6f, "spell perks: half cost = edge 0.5");
        p.spellMagnitude[0] = 2.0f;
        Check(std::fabs(PerkSpellEdge(p, 0) - 0.75f) < 1e-6f, "spell perks: half cost and double magnitude = edge 0.75");
        p.spellCost[0] = 0.0f;
        Check(PerkSpellEdge(p, 0) < 1.0f && PerkSpellEdge(p, 0) > 0.9f, "spell perks: a free spell is floored, the edge never reaches 1");
        p.spellCost[0] = 2.0f; p.spellMagnitude[0] = 1.0f;
        Check(PerkSpellEdge(p, 0) == 0.0f, "spell perks: perks that make the school worse read 0, never negative");
        p.spellCost[0] = std::numeric_limits<float>::quiet_NaN();
        Check(PerkSpellEdge(p, 0) < 0.0f, "spell perks: a NaN multiplier is not known, never a score");
        Check(PerkSpellEdge(p, -1) < 0.0f && PerkSpellEdge(p, 5) < 0.0f, "spell perks: no school / out of range is not known");

        // The scorer: not applicable = bit-identical; the shipped PLACEHOLDER curve is x1.00 at 0, x1.15 at 0.5 and after.
        const Foe foe{ "Bandit", 0x0003DF30, 600.0f, 1.0f, 1.0f, false, false, false, true, false, false, 0.0f, 0.0f, 0.0f };
        Candidate c = Offense("Spell", 0x00012FCD, RoleTag::Fire, 30, 3000, foe, 0.0f, 100.0f, 100.0f);
        const Mind m{};
        const Profile none;
        const float base = ScoreOne(c, m, none, t, 3, 0.0f, nullptr);
        c.f.spellPerkEdge = 0.0f;
        Check(base > 0.0f && ScoreOne(c, m, none, t, 3, 0.0f, nullptr) == base, "spell perks: edge 0 scores exactly as a cast with no perk read");
        c.f.spellPerkEdge = 0.5f;
        const float half = ScoreOne(c, m, none, t, 3, 0.0f, nullptr);
        Check(std::fabs(half / base - 1.15f) < 1e-4f, "spell perks: the shipped placeholder gives x1.15 at edge 0.5");
        c.f.spellPerkEdge = 0.25f;
        const float quarter = ScoreOne(c, m, none, t, 3, 0.0f, nullptr);
        Check(quarter > base && quarter < half, "spell perks: the boost rises with the edge");
        c.f.spellPerkEdge = 1.0f;
        Check(ScoreOne(c, m, none, t, 3, 0.0f, nullptr) == half, "spell perks: flat after 0.5 (a boost, never more than x1.15)");
        Check(RoleOf(Cons::BoostSpellPerks) == Role::Boost && Name(Cons::BoostSpellPerks) == "spell_perks" &&
              static_cast<std::size_t>(Cons::BoostSpellPerks) == static_cast<std::size_t>(Cons::ConsumableWorth) + 1,
              "spell perks: the consideration is APPENDED after consumable_worth, a Boost, named spell_perks");

        // Generate: only a spell he casts himself carries the edge; an unread table leaves every candidate untouched.
        Snapshot s = MageFight();
        for (auto& e : s.book.entries) e.school = static_cast<std::int8_t>(kDestruction);
        const ClassGate g{};
        const auto edgeOf = [&](const Snapshot& a_s, std::uint32_t a_form, bool a_scroll) {
            const auto gen = Generate(a_s, g, t);
            for (const auto& cand : gen.actions)
                if (cand.form == a_form && (cand.family == Family::Scroll) == a_scroll) return cand.f.spellPerkEdge;
            return -2.0f;
        };
        Check(edgeOf(s, 0x12FCD, false) == -1.0f, "spell perks: an unread perk table leaves the cast's edge not known (the simulator today)");
        s.perks.read = true;   // the weapon group alone, as the simulator fills it
        Check(edgeOf(s, 0x12FCD, false) == -1.0f, "spell perks: the weapon group's read flag does not make the spell group known");
        s.perks.spellsRead = true; s.perks.spellCount[static_cast<std::size_t>(kDestruction)] = 3; s.perks.spellCost[static_cast<std::size_t>(kDestruction)] = 0.5f;
        Check(std::fabs(edgeOf(s, 0x12FCD, false) - 0.5f) < 1e-6f, "spell perks: Generate copies his school's edge onto the spell cast");
        s.scrollRoad = true;
        const float scrollEdge = edgeOf(s, 0xA44C5, true);
        Check(scrollEdge == -1.0f || scrollEdge == -2.0f, "spell perks: a scroll never carries the edge");
    }

    // ── hand lost (ClickUp 1dfcuabd22x, field 11-12 Auri): a concentration buff holds the left hand, a bow is put away for the channel ──
    // S4: THE UNCHANGED-CANDIDATES PIN. The candidates and the scores of these snapshots, as one number, with every light input at its default (what the DLL fills:
    // nothing). The constant was computed by MAIN at 3066af5f with this same function: Generate.cpp is shipped code, and a light change that moves a shipped decision fails here.
    // A deliberate change of a shipped rule or curve rewrites it (marth 2026-12-23, the player is one companion: with no foe on the player this
    // function gave 5a7914200807b545 before and after).
    std::uint64_t CandidateDigest() {
        const Tuning& t = DefaultTuning();
        std::uint64_t h = 1469598103934665603ull;
        const auto mix = [&](std::uint64_t v) { for (int i = 0; i < 8; ++i) { h ^= (v >> (8 * i)) & 0xFF; h *= 1099511628211ull; } };
        const auto num = [&](float v) { mix(std::isfinite(v) ? static_cast<std::uint64_t>(static_cast<std::int64_t>(std::floor(static_cast<double>(v) * 4096.0 + 0.5))) : 0xFFFFFFFFull); };
        std::vector<std::pair<Snapshot, ClassGate>> all;
        ClassGate mage; mage.resolved = true; mage.spellsOnClass = true;
        ClassGate dmg = mage; dmg.damage = true; dmg.disengage = true; dmg.casterLine = true;
        ClassGate thief; thief.resolved = true; thief.treeOn = true; thief.sneakClass = true; thief.disengage = true;
        const Snapshot m = MageFight();
        all.push_back({ m, mage }); all.push_back({ m, dmg }); all.push_back({ m, ClassGate{} });
        for (int k = 0; k < 2; ++k) {   // a proxy road, buffs at allies, a scroll road
            Snapshot s = m; for (auto& e : s.book.entries) if (e.selfDelivery) { e.allyRoad = true; e.activeOn.clear(); }
            SpellEntry candle = Spell("Candlelight", 0x43324, Prune::Nature::Buff, 20, 0); candle.selfDelivery = true; candle.allyRoad = k == 1; s.book.entries.push_back(candle);
            SpellEntry sc = Spell("Scroll of Light", 0x43325, Prune::Nature::Buff, 0, 0); sc.selfDelivery = true; sc.source = SpellSource::Scroll; sc.count = 1; s.book.entries.push_back(sc);
            s.scrollRoad = k == 1; all.push_back({ s, mage }); all.push_back({ s, dmg });
        }
        {
            Snapshot s; s.self = Actor("Thief", 0x14F01, 180, 200, 0, 0); s.playerId = 0x14; s.foes = { Actor("Bandit", 0x3B610, 100, 100, 900, 0) }; s.foes[0].detectsMe = Tri::No; s.currentTargetId = 0x3B610;
            s.hasBook = true; s.combatSec = 3.0f; s.drawn = PostureKind::Melee; s.selfSneaking = true; s.hideRoad = true; s.stepRoad = true; s.stepPoint = true; all.push_back({ s, thief });
            s.foes[0].dist = 150.0f; all.push_back({ s, thief }); s.foes[0].detectsMe = Tri::Yes; s.concealRoad = true; s.concealPoint = true; all.push_back({ s, thief });
        }
        for (const auto& [s, g] : all) {
            const Generated gen = Generate(s, g, t);
            mix(gen.actions.size()); mix(gen.postures.size());
            for (const Candidate& c : gen.actions) { mix(static_cast<std::uint64_t>(c.family)); mix(static_cast<std::uint64_t>(c.scrollOf)); mix(c.form); mix(c.target); num(ScoreOne(c, Mind{}, Profile{}, t, 1, 0.0f, nullptr)); }
            TickIn in; in.now = 10.0; in.rapportRank = 3;
            const Decision d = Decide(Mind{}, gen.actions, Profile{}, t, in);
            mix(static_cast<std::uint64_t>(d.verdict)); mix(d.ranked.size()); mix(d.buffCapped); for (const Scored& r : d.ranked) { mix(r.idx); num(r.score); }
        }
        return h;
    }
    void LightRows() {
        std::printf("\n=== light (S4): the veto, the need, whom, the cap, the decast ===\n");
        const std::uint64_t dig = CandidateDigest();
        std::printf("   candidate digest %016llx\n", static_cast<unsigned long long>(dig));
        Check(dig == 0xa23f5f52c03caf11ull, "the unchanged-candidates pin: every snapshot's candidates and decision are unchanged since the player became one companion");
        const Tuning& t = DefaultTuning();
        ClassGate mage; mage.resolved = true; mage.spellsOnClass = true;
        const auto room = [] {   // a mage with one light, the player and Lydia in reach, all in a dark place the player sees
            Snapshot s = MageFight(); s.book.entries.clear();
            SpellEntry e = Spell("Candlelight", 0x43324, Prune::Nature::Buff, 20, 0); e.selfDelivery = true; e.light = true; e.lightRadius = 600.0f; e.allyRoadOn = { 0x14, 0xA2C94 }; s.book.entries.push_back(e);
            s.self.light = 10.0f; s.self.inPlayerView = Tri::Yes; for (auto& a : s.allies) { a.light = 10.0f; a.inPlayerView = Tri::Yes; a.hp = a.hpMax; } return s; };
        struct Out { float score = -1.0f; bool made = false, need = false, rank = false; };
        const auto at = [&](const Snapshot& s, std::uint32_t who) { Out o; const Generated g = Generate(s, mage, t);
            for (const auto& c : g.actions) if (c.family == Family::CastBuff && c.form == 0x43324 && c.target == who) { std::vector<Term> why; o.made = true; o.score = ScoreOne(c, Mind{}, Profile{}, t, 1, 0.0f, &why); for (const Term& x : why) { o.need |= x.cons == Cons::LightNeed; o.rank |= x.cons == Cons::LightRank; } }
            return o; };
        constexpr std::uint32_t kPc = 0x14, kLydia = 0xA2C94, kSelf = 0;
        const Snapshot r = room();
        Check(at(r, kPc).score > at(r, kLydia).score && at(r, kLydia).score > 0.0f && at(r, kPc).score > at(r, kSelf).score && at(r, kSelf).score > 0.0f, "the player first, then members in his view");
        { Snapshot s = room(); s.allies[1].inPlayerView = Tri::No; Check(at(s, kLydia).made && at(s, kLydia).score == 0.0f, "a member out of the player's view is not lit"); }
        { Snapshot s = room(); s.allies[1].inPlayerView = Tri::Unknown; Check(at(s, kLydia).score > 0.0f && at(s, kLydia).score < at(room(), kLydia).score, "... one nobody has looked for yet comes after those in view"); }
        { Snapshot s = room(); s.allies[0].sneaking = true; Check(at(s, kPc).made && at(s, kPc).score == 0.0f && at(s, kLydia).score > 0.0f, "VETO: the player sneaks"); }
        { Snapshot s = room(); s.allies[0].sneaking = false; Check(at(s, kPc).score > 0.0f, "... and not when he does not"); }
        { Snapshot a = room(), b = room(), c = room(), d = room(); a.allies[1].sneaking = true; b.allies[1].hideRun = true; c.allies[1].invisible = true; d.allies[1].sneakClass = true;
          Check(at(a, kLydia).score == 0.0f && at(b, kLydia).score == 0.0f && at(c, kLydia).score == 0.0f && at(d, kLydia).score == 0.0f && at(a, kPc).score > 0.0f, "VETO: a member who sneaks, is on a hide run, is invisible, or is a stealth class"); }
        { Snapshot s = room(); s.self.sneaking = true; Check(at(s, kSelf).score == 0.0f, "VETO: himself"); }
        { Snapshot a = room(), b = room(); a.allies[0].darkAgoSec = t.lightDarkHoldSec - 0.5f; b.allies[0].darkAgoSec = t.lightDarkHoldSec + 0.5f; Check(at(a, kPc).score == 0.0f && at(b, kPc).score > 0.0f, "who stood up a moment ago is not lit yet (the hold), and then he is"); }
        { Snapshot s = room(); s.allies[0].light = -1.0f; const Out o = at(s, kPc); Check(o.score > 0.0f && !o.need && o.rank, "UNKNOWN light is not applicable, never dark: no term"); }
        { Snapshot s = room(); s.allies[0].light = 90.0f; Check(at(s, kPc).score == 0.0f, "a recipient who stands in the light needs none"); }
        { Snapshot s = room(); for (auto& e : s.book.entries) e.light = false; s.allies[0].sneaking = true; s.allies[1].sneakClass = true; const Out o = at(s, kPc); Check(o.score > 0.0f && !o.need && !o.rank && at(s, kLydia).score > 0.0f, "another buff reads none of it"); }
        { Snapshot s = room(); for (auto& e : s.book.entries) e.allyRoadOn = { 0x14 }; Check(at(s, kPc).made && !at(s, kLydia).made && at(s, kSelf).made, "a proxy road is per recipient"); s.book.entries[0].allyRoadOn.clear(); Check(!at(s, kPc).made, "... none served: nobody but himself"); s.book.entries[0].allyRoad = true; Check(at(s, kPc).made && at(s, kLydia).made, "... the old filler's one answer still serves all"); }
        {   // never above a heal or a ward
            Snapshot s = room(); s.allies[0].hp = 96.0f; s.allies[0].hpMax = 100.0f; s.book.entries.push_back(Spell("Heal Other", 0x12FD2, Prune::Nature::Heal, 10, 2000)); s.book.entries.push_back(Spell("Lesser Ward", 0x13018, Prune::Nature::Ward, 10, 0));
            s.foes.resize(1); s.foes[0].caster = true; s.foes[0].targetId = s.self.id;
            const Generated g = Generate(s, mage, t); Tuning low = t; low.actionWeight[static_cast<std::size_t>(Family::CastHeal)] = 0.2f; low.actionWeight[static_cast<std::size_t>(Family::CastWard)] = 0.3f; low.actionWeight[static_cast<std::size_t>(Family::CastBuff)] = 3.0f; low.actFloor = 0.0f;
            TickIn in; in.now = 10.0; in.rapportRank = 3; const Decision d = Decide(Mind{}, g.actions, Profile{}, low, in);
            float light = -1.0f, under = 1.0e9f; int heals = 0, wards = 0; for (const Scored& x : d.ranked) { const Candidate& c = g.actions[x.idx]; if (c.f.lightBuff) light = (std::max)(light, x.score); if (c.family == Family::CastHeal) { ++heals; under = (std::min)(under, x.score); } if (c.family == Family::CastWard) { ++wards; under = (std::min)(under, x.score); } }
            Check(heals > 0 && wards > 0 && light >= 0.0f && light < under, "a light ranks under every heal and every ward on the board, whatever the weights");
        }
        // S4 review F1, F2, F3: whom and under what is no score. Over every rapport rank, many seeds and the commitment window
        const auto sweep = [&](const Generated& g, const Mind& m, const Tuning& tu, const auto& bad) {   // the picks a_bad says must not happen
            int n = 0; for (int rank = 0; rank <= 5; ++rank) for (int seed = 0; seed < 2000; ++seed) { TickIn in; in.now = 10.0; in.rapportRank = static_cast<std::uint8_t>(rank); in.seed = static_cast<std::uint64_t>(seed) * 7919u + 3u; in.commitWindowSec = 2.0f;
                const Decision d = Decide(m, g.actions, Profile{}, tu, in); n += d.order.empty() || bad(g.actions[d.order[0].idx]); }
            return n; };
        const auto isLight = [](const Candidate& c) { return c.f.lightBuff; };
        const auto running = [](const Generated& g, std::uint32_t who) { Mind m; for (const auto& c : g.actions) if (c.f.lightBuff && c.target == who) { m.hasRunning = true; m.running = KeyOf(c); m.firedAt = 9.5; } return m; };
        Tuning allDark = t; allDark.actionWeight[static_cast<std::size_t>(Family::CastBuff)] = 3.0f;
        const auto healWard = [&](bool heal, bool ward, float hurt = 0.6f) { Snapshot s = room(); s.foes.resize(1); s.foes[0].caster = true; s.foes[0].targetId = s.self.id; s.allies[1].hp = hurt * s.allies[1].hpMax;
            if (heal) s.book.entries.push_back(Spell("Heal Other", 0x12FD2, Prune::Nature::Heal, 10, 2000));
            if (ward) s.book.entries.push_back(Spell("Lesser Ward", 0x13018, Prune::Nature::Ward, 10, 0));
            return s; };
        for (int k = 1; k < 4; ++k) for (const float hurt : { 0.6f, 1.0f }) {   // 1: only his own heal, a near tie of the light
            const Generated g = Generate(healWard(k & 1, k & 2, hurt), mage, t);
            const Mind run = running(g, kPc);
            Tuning a = t, b = allDark; if (k & 2) a.actFloor = b.actFloor = 0.0f;   // this room's ward is under the shipped floor
            TickIn in; in.now = 10.0; int have = 0; for (const Scored& x : Decide(Mind{}, g.actions, Profile{}, a, in).ranked) have |= g.actions[x.idx].family == Family::CastHeal ? 1 : g.actions[x.idx].family == Family::CastWard ? 2 : 0;
            Check(have == k && run.hasRunning && sweep(g, Mind{}, a, isLight) == 0 && sweep(g, Mind{}, b, isLight) == 0 && sweep(g, run, a, isLight) == 0 && sweep(g, run, b, isLight) == 0, "F1: no rank, seed or running light picks a light while a heal or a ward is ranked");
        }
        { Snapshot s = healWard(false, false); const Generated g = Generate(s, mage, t); Check(sweep(g, Mind{}, allDark, [](const Candidate& c) { return !c.f.lightBuff; }) == 0, "... and with neither the same light is picked"); }
        const auto firstLight = [&](const Snapshot& s, const Tuning& tu, const Mind& m, std::uint32_t who) { const Generated g = Generate(s, mage, tu); return sweep(g, m, tu, [&](const Candidate& c) { return !c.f.lightBuff || c.target != who; }); };
        {
            Tuning far = allDark; far.actFloor = 0.6f;   // the player alone would be under the floor
            for (const float lv : { 10.0f, 40.0f, 50.0f, 60.0f, 68.0f }) { Snapshot s = room(); s.allies[0].light = lv; const Generated g = Generate(s, mage, allDark);
                Check(firstLight(s, allDark, Mind{}, kPc) == 0 && firstLight(s, far, Mind{}, kPc) == 0 && firstLight(s, allDark, running(g, kLydia), kPc) == 0, "F2: a player who needs light comes before darker members, at any rank, seed, with one of theirs running"); }
            Snapshot s = room(); s.allies[0].light = 50.0f; s.allies[1].inPlayerView = Tri::No; Check(firstLight(s, allDark, Mind{}, kPc) == 0, "... before the mage himself");
            s = room(); s.allies[0].light = 90.0f; Check(sweep(Generate(s, mage, allDark), Mind{}, allDark, [](const Candidate& c) { return !c.f.lightBuff || c.target == kPc; }) == 0, "... one who stands in the light leaves it to the members");
            s = healWard(true, false); s.allies[0].light = 60.0f; TickIn in; in.now = 10.0; in.rapportRank = 5; const Generated g = Generate(s, mage, allDark); const Decision d = Decide(Mind{}, g.actions, Profile{}, allDark, in);
            std::vector<std::uint32_t> who; for (const Scored& x : d.ranked) if (g.actions[x.idx].f.lightBuff) who.push_back(g.actions[x.idx].target);
            Check(who.size() == 3 && who[0] == kPc, "... under the cap too, where every light has one score");
            s = room(); s.self.inPlayerView = Tri::Unknown; s.foes.clear(); const Generated h = Generate(s, mage, allDark); const Decision e = Decide(Mind{}, h.actions, Profile{}, allDark, in); who.clear(); for (const Scored& x : e.ranked) if (h.actions[x.idx].f.lightBuff) who.push_back(h.actions[x.idx].target);
            Check(who.size() == 3 && who[0] == kPc && who[1] == kLydia, "... then a member he sees, then one nobody has looked for");
        }
        {
            Snapshot s = room(); s.allies[0].light = 65.0f; s.self.light = 45.0f; s.allies[1].light = -1.0f;
            Check(firstLight(s, allDark, Mind{}, kPc) == 0 && firstLight(s, allDark, running(Generate(s, mage, allDark), kLydia), kPc) == 0, "F3: unknown light never comes before known light");
            const Generated g = Generate(s, mage, t); TickIn in; in.now = 10.0; float top = 0.0f; for (const Scored& x : Decide(Mind{}, g.actions, Profile{}, t, in).ranked) if (g.actions[x.idx].f.lightBuff) top = (std::max)(top, x.score);
            Check(top > 0.0f && top <= (std::max)(at(s, kPc).score, at(s, kSelf).score), "... and lends it no score");
            s.allies[0].light = -1.0f; Check(firstLight(s, allDark, Mind{}, kSelf) == 0, "... nor the player's before a member's");
            s = room(); s.self.light = s.allies[0].light = s.allies[1].light = -1.0f; Check(firstLight(s, allDark, Mind{}, kPc) == 0, "... where nobody's is known the player is first");
        }
        {   // round 2, R2-1: the cap of an unknown light is each KNOWN recipient's best, and only one that clears the floor
            Snapshot s = room(); s.self.light = s.allies[0].light = -1.0f; s.allies[1].light = 90.0f;
            const auto lights = [&](const Snapshot& q) { const Generated g = Generate(q, mage, allDark); TickIn in; in.now = 10.0; std::array<float, 3> v{}; for (const Scored& x : Decide(Mind{}, g.actions, Profile{}, allDark, in).ranked) { const Candidate& c = g.actions[x.idx]; if (c.f.lightBuff) { auto& o = v[c.target == kPc ? 0 : c.target == kLydia ? 1 : 2]; o = (std::max)(o, x.score); } } return v; };
            const auto alone = lights(s); bool same = alone[0] > 0.0f && alone[2] > 0.0f; int weak = 0;
            for (const float lv : { 68.0f, 68.5f, 68.9f, 69.5f }) { Snapshot q = s; q.allies[1].light = lv; const Generated g = Generate(q, mage, allDark); for (const auto& c : g.actions) if (c.f.lightBuff && c.target == kLydia) { const float v = ScoreOne(c, Mind{}, Profile{}, allDark, 1, 0.0f, nullptr); weak += v > 0.0f && v < allDark.actFloor; } if (lv > 68.4f) same = same && lights(q) == alone; }
            Check(same && weak > 0, "R2-1: a known recipient under the floor (nearly lit, then lit) changes nothing for the unknown ones");
            Snapshot d = s; d.allies[1].light = 45.0f; const auto known = lights(d); Check(known[1] > 0.0f && known[0] <= known[1] && known[2] <= known[1] && known[2] < alone[2], "R2-1: ... a known one over the floor still caps them");
            Snapshot two = d; SpellEntry dear = two.book.entries[0]; dear.form = 0x43399; dear.name = "Magelight"; dear.cost = 0.95f * two.self.mp; two.book.entries.push_back(dear); const Generated g = Generate(two, mage, allDark); float best = 0.0f, worst = 9.0f;
            for (const auto& c : g.actions) if (c.f.lightBuff && c.target == kLydia) { const float v = ScoreOne(c, Mind{}, Profile{}, allDark, 1, 0.0f, nullptr); best = (std::max)(best, v); worst = (std::min)(worst, v); }
            TickIn in; in.now = 10.0; int held = 0; for (const Scored& x : Decide(Mind{}, g.actions, Profile{}, allDark, in).ranked) held += g.actions[x.idx].f.lightBuff && x.score > known[1] - 1.0e-3f;   // the slots: hers, the player's and the mage's
            Check(worst < best - 0.1f && worst > 0.0f && held == 3, "R2-1: ... by her BEST light: a dear second one says nothing");
        }
        {   // round 2, R2-3: a scroll of ward is a ward, and a light that yields takes no place of the pool
            Generated g = Generate(healWard(false, true), mage, t); for (auto& c : g.actions) if (c.family == Family::CastWard) { c.family = Family::Scroll; c.scrollOf = Family::CastWard; }
            Tuning a = allDark; a.actFloor = 0.0f; TickIn in; in.now = 10.0; int wards = 0; for (const Scored& x : Decide(Mind{}, g.actions, Profile{}, a, in).ranked) wards += g.actions[x.idx].family == Family::Scroll && g.actions[x.idx].scrollOf == Family::CastWard;
            Check(wards > 0 && sweep(g, Mind{}, a, isLight) == 0 && sweep(g, running(g, kPc), a, isLight) == 0, "R2-3: no light is picked while a SCROLL of ward is ranked");
            Snapshot s = room(); s.self.light = s.allies[1].light = -1.0f; const Generated h = Generate(s, mage, allDark); Tuning k2 = allDark; for (auto& sh : k2.sharp) { sh.k = 2; sh.floor = 0.0f; sh.tau = 5.0f; } k2.lightDarkHoldSec = t.lightDarkHoldSec;
            std::vector<Candidate> b; for (const auto& c : h.actions) if (c.f.lightBuff || c.family == Family::Attack) b.push_back(c); int attacks = 0; std::vector<Candidate> one; for (auto& c : b) { if (c.family == Family::Attack && attacks++) continue; one.push_back(c); }
            k2.actionWeight[static_cast<std::size_t>(Family::CastBuff)] = 6.0f; const Decision d = Decide(Mind{}, one, Profile{}, k2, in); std::size_t lightsFirst = 0; while (lightsFirst < d.ranked.size() && one[d.ranked[lightsFirst].idx].f.lightBuff) ++lightsFirst;
            int swings = 0; for (int seed = 0; seed < 2000; ++seed) { TickIn q; q.now = 10.0; q.rapportRank = 3; q.seed = static_cast<std::uint64_t>(seed) * 7919u + 3u; const Decision e = Decide(Mind{}, one, Profile{}, k2, q); swings += !e.order.empty() && one[e.order[0].idx].family == Family::Attack; }
            Check(lightsFirst == 3 && d.ranked.size() == 4 && swings > 200, "R2-3: two yielding lights before the attack take no place of a pool of two");
        }
        {   // review F8: the two exact scores the cap stands on
            Generated g = Generate(healWard(false, true), mage, t); Tuning lo = t; lo.actFloor = 0.0f; lo.maxTries = 1; for (auto& sh : lo.sharp) sh.k = 1;
            const Candidate* atk = nullptr; for (const auto& c : g.actions) if (c.family == Family::Attack) { atk = &c; break; }
            std::vector<Candidate> b; if (atk) b.push_back(*atk); for (const auto& c : g.actions) if (c.family == Family::CastWard) b.push_back(c); for (const auto& c : g.actions) if (c.f.lightBuff) b.push_back(c);
            lo.actionWeight[static_cast<std::size_t>(Family::Attack)] = 8.0f; lo.actionWeight[static_cast<std::size_t>(Family::CastWard)] = 0.2f;
            TickIn in; in.now = 10.0; in.rapportRank = 5; Decision d = Decide(Mind{}, b, Profile{}, lo, in); int wards = 0; float w = 0.0f, l = 0.0f; for (const Scored& x : d.ranked) { const Candidate& c = b[x.idx]; if (c.family == Family::CastWard) { ++wards; w = x.score; } if (c.f.lightBuff) l = (std::max)(l, x.score); }
            Check(atk && wards == 1 && l > 0.0f && l < w, "F8: a ward far under the best is still scored while a light is on the board");
            std::stable_sort(b.begin(), b.end(), [](const Candidate& x, const Candidate& y) { return x.f.lightBuff > y.f.lightBuff; });
            lo.actionWeight[static_cast<std::size_t>(Family::Attack)] = 0.3f; lo.actionWeight[static_cast<std::size_t>(Family::CastBuff)] = 3.0f;
            std::erase_if(b, [](const Candidate& c) { return c.family == Family::CastWard; }); bool scored = false; for (const Scored& x : Decide(Mind{}, b, Profile{}, lo, in).ranked) scored |= b[x.idx].family == Family::Attack;
            Check(scored, "F8: a light prunes nobody: the attack behind three better lights is still scored");
        }
        {   // the decast
            const auto dec = [&](const Snapshot& s, std::uint32_t who) { int n = 0; for (const auto& c : Generate(s, mage, t).actions) n += c.family == Family::Decast && c.target == who && c.form == 0x43324; return n; };
            Snapshot s = room(); s.decastRoad = true; s.allies[1].sneaking = true; s.allies[1].lights = { { 0x43324, s.self.id, false } };
            Check(dec(s, kLydia) == 1, "a light of his own on a member who crouched: a Decast candidate");
            { Snapshot q = s; q.decastRoad = false; Check(dec(q, kLydia) == 0, "... none without the road"); }
            { Snapshot q = s; q.allies[1].sneaking = false; q.allies[1].sneakClass = true; q.allies[1].darkAgoSec = 0.1f; Check(dec(q, kLydia) == 1, "... a stealth class who stands: ended too"); q.allies[1].sneakClass = false; Check(dec(q, kLydia) == 0, "... anybody else who stands keeps it, whatever she did a moment ago"); q.allies[1].hideRun = true; Check(dec(q, kLydia) == 1, "... and loses it on a hidden run"); }
            { Snapshot q = s; q.allies[1].sneaking = false; q.allies[0].lights = { { 0x43324, s.self.id, false } }; Check(dec(q, kPc) == 0, "the player lit by us keeps it while he stands"); q.allies[0].sneaking = true; Check(dec(q, kPc) == 1 && at(q, kPc).score == 0.0f, "... sneaking he loses it and gets no other"); q.allies[0].lights[0].caster = kPc; Check(dec(q, kPc) == 0, "... his own stays"); }
            { Snapshot q = s; q.allies[1].lights[0].caster = kPc; Check(dec(q, kLydia) == 0, "... never the player's own light"); }
            { Snapshot q = s; q.allies[1].lights[0].fromItem = true; Check(dec(q, kLydia) == 0, "... never an item's"); }
            { Snapshot q = s; q.allies[1].sneaking = false; q.self.sneaking = true; q.self.lights = { { 0x43324, 0x999, false } }; Check(dec(q, q.self.id) == 0, "F5: ... never a stranger's, worn by himself or not"); }
            { Snapshot q = s; q.allies[1].lights[0].caster = 0x999; Check(dec(q, kLydia) == 0, "... another member's is that member's decision, or the wearer's"); }
            { Snapshot q = s; q.allies[1].lights.clear(); q.self.sneaking = true; q.self.lights = { { 0x43324, kLydia, false } }; Check(dec(q, q.self.id) == 1, "the wearer ends one on himself"); q.self.lights[0].caster = kPc; Check(dec(q, q.self.id) == 0, "... not the player's"); }
            for (const auto& c : Generate(s, mage, t).actions) if (c.family == Family::Decast) Check(ScoreOne(c, Mind{}, Profile{}, t, 1, 0.0f, nullptr) > 1.0f, "it outranks a blow");
        }
        {   // the hold row in the light
            ClassGate thief; thief.resolved = true; thief.treeOn = true; thief.sneakClass = true;
            const auto hold = [&](float level) { Snapshot s; s.self = Actor("Thief", 0x14F01, 180, 200, 0, 0); s.self.light = level; s.playerId = 0x14; s.foes = { Actor("Bandit", 0x3B610, 100, 100, 900, 0) }; s.foes[0].detectsMe = Tri::No; s.hasBook = true; s.drawn = PostureKind::Melee; s.selfSneaking = s.hideRoad = true;
                for (const auto& c : Generate(s, thief, t).actions) if (c.family == Family::Sneak) return ScoreOne(c, Mind{}, Profile{}, t, 1, 0.0f, nullptr); return -1.0f; };
            Check(hold(90.0f) > 0.0f && hold(90.0f) < hold(10.0f) && hold(10.0f) == hold(-1.0f), "a hidden hold in bright light scores lower, in the dark or unknown as today");
        }
        Check(Name(Family::Decast) == "decast" && static_cast<std::size_t>(Family::Decast) == static_cast<std::size_t>(Family::DrinkBuff) + 1 && static_cast<std::size_t>(Cons::LightVeto) == static_cast<std::size_t>(Cons::SpotPathTrust) + 1, "the new family and considerations are APPENDED");
    }
    // THE MOVE-ONLY HEAL: a heal past its reach or round a corner, for the movement pass alone.
    void MoveHealRows() {
        std::printf("\n=== move-only heals ===\n");
        const Tuning& t = DefaultTuning(); const Profile p; const Mind none; const ClassGate g = [] { ClassGate m; m.resolved = true; m.spellsOnClass = true; return m; }();
        constexpr std::uint32_t kPc = 0x14, kLydia = 0xA2C94, kHeal = 0x12FD2, kTouch = 0x66002001;
        const auto board = [](float reach) { Snapshot s = MageFight(); s.book.entries = { Spell("Heal Other", 0x12FD2, Prune::Nature::Heal, 10, reach), Spell("Firebolt", 0x12FCD, Prune::Nature::Offense, 10, 3000) }; s.book.entries[0].heal = 60.0f; s.book.entries[0].measured = true;
            for (auto& a : s.allies) { a.hp = a.hpMax; a.dist = 400.0f; a.sight = Sight::Visible; } s.moveAsk = true; return s; };
        const auto dec = [&](const Snapshot& s, const Generated& gen) { (void)s; TickIn in; in.now = 10.0; in.rapportRank = 3; return Decide(none, gen.actions, p, t, in); };
        struct Exp { std::array<RankedAction, 3> top{}; std::size_t n = 0; const RankedAction* Heal(std::uint32_t who) const { for (std::size_t i = 0; i < n; ++i) if (top[i].Kind() == Family::CastHeal && top[i].target == who) return &top[i]; return nullptr; } };
        const auto exp = [&](const Snapshot& s, const Tuning& tu) { Exp e; const Generated gen = Generate(s, g, tu); TickIn in; in.now = 10.0; in.rapportRank = 3; const Decision d = Decide(none, gen.actions, p, tu, in); e.n = TopRanked(d, gen.actions, e.top, MoveAsk{ gen.moveOnly, gen.moveOnlySight, none, p, tu }); return e; };
        const auto hurt = [&](Snapshot s, std::size_t who, float share, float dist, Sight sight) { s.allies[who].hp = share * s.allies[who].hpMax; s.allies[who].dist = dist; s.allies[who].sight = sight; return s; };
        const auto healOf = [&](const Generated& gen, std::uint32_t who) { for (const auto& c : gen.actions) if (c.family == Family::CastHeal && c.target == who) return true; return false; };
        const Snapshot corner = hurt(board(2000), 0, 0.4f, 900.0f, Sight::Occluded), far = hurt(board(2000), 0, 0.4f, 2600.0f, Sight::Visible), near = hurt(board(2000), 0, 0.4f, 900.0f, Sight::Visible);
        for (const Snapshot* s : { &corner, &far }) {
            const Generated gen = Generate(*s, g, t); const Exp e = exp(*s, t); const RankedAction* h = e.Heal(kPc);
            Check(!healOf(gen, kPc) && gen.moveOnly.size() == 1 && gen.moveOnly[0].target == kPc && h && h->moveOnly && h->reach == 2000.0f && h->sight == s->allies[0].sight && h->form == kHeal, "a heal past its reach / round a corner is exported to the pass, with its reach and what he sees");
            const Exp n = exp(near, t); Check(n.Heal(kPc) && !n.Heal(kPc)->moveOnly && h && std::fabs(n.Heal(kPc)->score - h->score) < 1.0e-5f, "... scored exactly as if in reach");
        }
        {   // gated, and never a decision
            bool off = true, same = true; int boards = 0;
            for (const Snapshot* s : { &corner, &far, &near }) for (int extra = 0; extra < 2; ++extra) {
                Snapshot on = *s; if (extra) { on = hurt(on, 1, 0.5f, 300.0f, Sight::Visible); } Snapshot no = on; no.moveAsk = false; const Generated a = Generate(on, g, t), b = Generate(no, g, t); const Decision da = dec(on, a), db = dec(no, b); ++boards;
                off = off && b.moveOnly.empty() && b.moveOnlySight.empty();
                same = same && a.actions.size() == b.actions.size() && a.droppedTarget == b.droppedTarget && a.healRefused == b.healRefused && a.perFamily == b.perFamily && da.verdict == db.verdict && da.bestHeal == db.bestHeal && da.ranked.size() == db.ranked.size() && da.order.size() == db.order.size();
                for (std::size_t i = 0; same && i < da.ranked.size(); ++i) same = da.ranked[i].idx == db.ranked[i].idx && da.ranked[i].score == db.ranked[i].score;
                for (std::size_t i = 0; same && i < da.order.size(); ++i) same = da.order[i].idx == db.order[i].idx;
                for (const auto& c : b.actions) off = off && !(c.family == Family::CastHeal && c.f.reach != 0.0f && c.target != 0); }
            Check(off && boards == 6, "nobody asks: none is made, and a heal says no reach (what main makes)");
            Check(same, "... and asking changes no candidate count, no score, no order, no best heal");
        }
        { Generated gen = Generate(corner, g, t); gen.actions.clear(); const Decision d = dec(corner, gen); Exp e; e.n = TopRanked(d, gen.actions, e.top, MoveAsk{ gen.moveOnly, gen.moveOnlySight, none, p, t }); Check(d.verdict == Verdict::Idle && e.n == 1 && e.Heal(kPc), "it is exported when he has nothing else to do at all"); }
        {   // nobody walks for a patient he reaches
            Snapshot s = near; s.book.entries.push_back(Spell("Touch Heal", kTouch, Prune::Nature::Heal, 10, 150)); s.book.entries.back().heal = 200.0f; s.book.entries.back().measured = true; s.book.entries.back().touch = true;
            const auto walks = [&](Generated gen) { const Decision d = dec(s, gen); Exp e; e.n = TopRanked(d, gen.actions, e.top, MoveAsk{ gen.moveOnly, gen.moveOnlySight, none, p, t }); bool any = false; for (std::size_t i = 0; i < e.n; ++i) any |= e.top[i].moveOnly; return any; };
            s.allies[0].sight = Sight::Visible; s.book.entries[0].reach = 600.0f;   // he stands at 900: the first heal is too short, the second (below) reaches
            s.book.entries[1].drop = Prune::Drop::Unanimated; s.book.entries.back().reach = 2000.0f; s.book.entries.back().touch = false; Generated gen = Generate(s, g, t);
            Check(healOf(gen, kPc) && gen.moveOnly.size() == 1 && !walks(gen), "a patient he reaches with one heal gets no walk for another");
            // review F5: that heal is on its hard cooldown, so from here it reaches nobody
            for (auto& c : gen.actions) if (c.family == Family::CastHeal && c.target == kPc) c.f.hardCooldownSec = c.f.hardCooldownLeft = 5.0f;
            Check(walks(gen), "... unless that one is on its cooldown");
            s.book.entries[0].reach = 2000.0f; s.book.entries.back().reach = 150.0f; s.book.entries.back().touch = true; s.book.entries[1].drop = Prune::Drop::Keep;
            s.allies[0].dist = 2600.0f; const Generated q = Generate(s, g, t); const Exp e = exp(s, t); int rows = 0; for (std::size_t i = 0; i < e.n; ++i) rows += e.top[i].target == kPc && e.top[i].Kind() == Family::CastHeal; Check(q.moveOnly.size() == 2 && rows == 1, "... two far heals for one patient: one row");
        }
        {   // ... nor leaves one
            for (const float share : { 0.9f, 0.7f, 0.3f }) { Snapshot s = hurt(far, 1, share, 300.0f, Sight::Visible); s.allies[0].hp = 0.1f * s.allies[0].hpMax; const Exp e = exp(s, t); const auto *mine = e.Heal(kLydia), *his = e.Heal(kPc); const Generated gen = Generate(s, g, t); const Decision d = dec(s, gen); bool ranked = false; for (const Scored& x : d.ranked) ranked |= gen.actions[x.idx].family == Family::CastHeal && gen.actions[x.idx].target == kLydia;
                Check(ranked ? !his || !mine || his->score < mine->score : his != nullptr, "the patient in reach comes first, however hurt the far one is"); }
            Snapshot s = hurt(far, 1, 0.6f, 300.0f, Sight::Visible); s.allies[0].hp = 0.1f * s.allies[0].hpMax; Tuning y = t; y.moveHealYield = 5.0f; const Exp a = exp(s, t), b = exp(s, y); Check(b.Heal(kPc) && b.Heal(kLydia) && b.Heal(kPc)->score > b.Heal(kLydia)->score && (!a.Heal(kPc) || a.Heal(kPc)->score < a.Heal(kLydia)->score), "... t.moveHealYield is what says how much of one holds him");
            s = far; s.self.hp = 0.5f * s.self.hpMax; s.book.entries.push_back(Spell("Healing", 0x12FCC, Prune::Nature::Heal, 5, 0)); s.book.entries.back().selfDelivery = true; s.book.entries.back().heal = 40.0f; s.book.entries.back().measured = true; const Exp e = exp(s, t), f = exp(far, t); Check(e.Heal(0) && e.Heal(kPc) && f.Heal(kPc) && e.Heal(kPc)->score == f.Heal(kPc)->score, "... his own heal goes with him and holds him nowhere");
        }
        {   // the heal safety rule, asked as if he stood there
            Snapshot s = corner; s.book.entries.push_back(Spell("Healing Hands", kTouch, Prune::Nature::Heal, 10, 2000)); s.book.entries.back().concentration = true; s.book.entries.back().heal = 30.0f; s.book.entries.back().measured = true;
            Snapshot safe = s; for (auto& f : safe.foes) f.targetId = 0, f.x = f.y = 9000.0f;
            auto& pc = s.allies[0]; pc.hp = 5.0f; auto& f = s.foes[0]; f.x = pc.x + 60.0f; f.y = pc.y; f.z = pc.z; f.targetId = kPc; f.hit = 80.0f; f.hitsPerSec = 2.0f; s.foes.resize(1);
            const auto has = [&](const Snapshot& q, std::uint32_t form) { for (const auto& c : Generate(q, g, t).moveOnly) if (c.form == form) return true; return false; };
            Snapshot in = s; in.allies[0].sight = Sight::Visible; const Generated gi = Generate(in, g, t);
            Check(gi.healRefused && !has(s, kTouch) && has(s, kHeal), "HealRefused still applies: no channel is walked to beside a foe he would not survive");
            Check(has(safe, kTouch), "... and is when nobody is there"); Check(!Generate(s, g, t).healRefused, "... the refusal is not told as a decision's");
            Snapshot only = s; only.book.entries.erase(only.book.entries.begin()); Check(has(only, kTouch), "... a book of channels alone keeps them, as for a patient in reach");
        }
        {   // what the scan drops is dropped here too
            Snapshot s = corner; s.self.mp = 5.0f; Check(Generate(s, g, t).moveOnly.empty(), "no magicka: none"); s = corner; s.handBusyLeft = s.handBusyRight = true; Check(Generate(s, g, t).moveOnly.empty(), "no hand: none"); s = corner; s.guardHeld = true; Check(Generate(s, g, t).moveOnly.empty(), "a held guard: none");
            s = corner; s.allies[0].hp = s.allies[0].hpMax; Check(Generate(s, g, t).moveOnly.empty(), "nobody hurt: none"); s = corner; s.book.entries[0].selfDelivery = true; Check(Generate(s, g, t).moveOnly.empty(), "a self heal no road carries: none");
            s = corner; s.book.entries[0].nature = Prune::Nature::Buff; Check(Generate(s, g, t).moveOnly.empty(), "a buff: none");
            s = corner; Generated gen = Generate(s, g, t); gen.moveOnly[0].f.hardCooldownSec = gen.moveOnly[0].f.hardCooldownLeft = 5.0f; std::array<RankedAction, 3> top; const Decision d = dec(s, gen); const auto n = TopRanked(d, gen.actions, top, MoveAsk{ gen.moveOnly, gen.moveOnlySight, none, p, t }); bool any = false; for (std::size_t i = 0; i < n; ++i) any |= top[i].moveOnly; Check(!any, "one on cooldown is not exported");
        }
        {   // review F1: an export keeps Decide's own order of the rest (nothing is sorted again), and what does not make the rows moves nothing
            Snapshot s = corner; s.allies[1].hp = 0.97f * s.allies[1].hpMax; Generated gen = Generate(s, g, t); const Decision d0 = dec(s, gen); Decision d = d0; bool inOrder = true, none3 = true, heldFirst = true; int boards = 0;
            if (d.ranked.size() >= 3) {
                // a tie Decide broke by its own rules: row 1 under row 2 by a hair
                d.ranked[0].score = 0.700f; d.ranked[1].score = 0.5000f; d.ranked[2].score = 0.5001f; for (auto& x : d.ranked) x.running = false;
                for (std::size_t i = 3; i < d.ranked.size(); ++i) d.ranked[i].score = 0.2f;
                std::array<RankedAction, 3> plain, with; const auto n0 = TopRanked(d, gen.actions, plain); const auto mov = [&](float far, const Decision& q) { Tuning u = t; u.actFloor = 0.0f; u.moveHealYield = 0.0f; Generated x = gen; (void)far; return TopRanked(q, x.actions, with, MoveAsk{ x.moveOnly, x.moveOnlySight, none, p, u }); };
                const auto n1 = mov(0.0f, d); std::vector<std::uint32_t> a, b; for (std::size_t i = 0; i < n0; ++i) a.push_back(plain[i].form ^ plain[i].target); for (std::size_t i = 0; i < n1; ++i) if (!with[i].moveOnly) b.push_back(with[i].form ^ with[i].target);
                inOrder = !b.empty() && b.size() <= a.size() && std::equal(b.begin(), b.end(), a.begin()); ++boards;
                // everything above the far heal: the three rows are exactly the plain ones
                Decision hi = d; for (std::size_t i = 0; i < 3; ++i) hi.ranked[i].score += 100.0f; const auto n2 = TopRanked(hi, gen.actions, plain); const auto n3 = mov(0.0f, hi); none3 = n2 == 3 && n3 == 3; for (std::size_t i = 0; none3 && i < 3; ++i) none3 = plain[i].form == with[i].form && plain[i].target == with[i].target && !with[i].moveOnly; ++boards;
                // review F2 (1): the held action is first although it scores least, the far heal behind it
                Decision hold = d; hold.ranked[2].running = true; hold.ranked[2].score = 0.001f; const auto n4 = mov(0.0f, hold); heldFirst = n4 >= 2 && !with[0].moveOnly && with[0].form == gen.actions[hold.ranked[2].idx].form && with[0].target == gen.actions[hold.ranked[2].idx].target; ++boards; }
            Check(boards == 3 && inOrder, "the export keeps Decide's order of the others, also inside a tie"); Check(none3, "... a far heal that does not make the rows moves none of them"); Check(heldFirst, "... the held action stays first, whatever it scores"); }
        {   // review F2 (2) (4) (5): the act floor, the BEST heal of a patient, and the ray that belongs to it
            Generated gen = Generate(corner, g, t); std::array<RankedAction, 3> top; const Decision d = dec(corner, gen); Tuning u = t; u.actFloor = 1.0e6f; auto n = TopRanked(d, gen.actions, top, MoveAsk{ gen.moveOnly, gen.moveOnlySight, none, p, u }); bool any = false; for (std::size_t i = 0; i < n; ++i) any |= top[i].moveOnly; Check(!any, "a far heal under the act floor is not exported");
            Snapshot s = hurt(corner, 1, 0.4f, 2600.0f, Sight::Visible); gen = Generate(s, g, t); const Decision d2 = dec(s, gen); n = TopRanked(d2, gen.actions, top, MoveAsk{ gen.moveOnly, gen.moveOnlySight, none, p, t }); int right = 0; for (std::size_t i = 0; i < n; ++i) if (top[i].moveOnly) right += top[i].sight == (top[i].target == kPc ? Sight::Occluded : Sight::Visible); Check(gen.moveOnly.size() == 2 && right == 2, "two far patients, each with his own ray");
            Snapshot w = corner; w.book.entries.push_back(Spell("Weak", kTouch, Prune::Nature::Heal, 10, 2000)); w.book.entries.back().heal = 1.0f; w.book.entries.back().measured = true; gen = Generate(w, g, t); const Decision d3 = dec(w, gen);
            for (int rev = 0; rev < 2; ++rev) { std::vector<Candidate> c = gen.moveOnly; std::vector<Sight> si = gen.moveOnlySight; if (rev) { std::reverse(c.begin(), c.end()); std::reverse(si.begin(), si.end()); }
                // each alone, then both: both gives the better of the two
                float best = 0.0f; std::uint32_t form = 0; for (std::size_t i = 0; i < c.size(); ++i) { std::array<RankedAction, 3> one; const auto k = TopRanked(d3, gen.actions, one, MoveAsk{ std::span<const Candidate>(c).subspan(i, 1), std::span<const Sight>(si).subspan(i, 1), none, p, t }); for (std::size_t q = 0; q < k; ++q) if (one[q].moveOnly && one[q].score > best) { best = one[q].score; form = one[q].form; } }
                n = TopRanked(d3, gen.actions, top, MoveAsk{ c, si, none, p, t }); std::uint32_t got = 0; for (std::size_t i = 0; i < n; ++i) if (top[i].moveOnly) got = top[i].form; Check(c.size() == 2 && form != 0 && got == form, "the best heal of a patient is the one exported"); } }
        {   // review F2 (3): a light he holds does not stay first over it
            Snapshot s = corner; s.self.light = 10.0f; for (auto& a : s.allies) { a.light = 10.0f; a.inPlayerView = Tri::Yes; } SpellEntry e = Spell("Candlelight", 0x43324, Prune::Nature::Buff, 20, 0); e.selfDelivery = true; e.light = true; s.book.entries.push_back(e);
            Tuning b = t; b.actionWeight[static_cast<std::size_t>(Family::CastBuff)] = 30.0f; const Generated gen = Generate(s, g, b); TickIn in; in.now = 10.0; in.rapportRank = 3; Decision d = Decide(none, gen.actions, p, b, in); bool light = false; for (auto& x : d.ranked) { x.running = false; if (gen.actions[x.idx].f.lightBuff && !light) x.running = light = true; }
            std::array<RankedAction, 3> top; const auto n = TopRanked(d, gen.actions, top, MoveAsk{ gen.moveOnly, gen.moveOnlySight, none, p, b }); Check(light && n > 0 && top[0].family != Family::CastBuff, "a held light does not stay first over a far heal"); }
        {   // a light is never above it
            Snapshot s = corner; s.self.hp = s.self.hpMax; s.self.light = 10.0f; for (auto& a : s.allies) { a.light = 10.0f; a.inPlayerView = Tri::Yes; } SpellEntry e = Spell("Candlelight", 0x43324, Prune::Nature::Buff, 20, 0); e.selfDelivery = true; e.light = true; s.book.entries.push_back(e); s.foes.resize(1);
            Tuning b = t; b.actionWeight[static_cast<std::size_t>(Family::CastBuff)] = 30.0f; for (auto& e2 : s.book.entries) if (e2.nature == Prune::Nature::Offense) e2.drop = Prune::Drop::Unanimated; const Exp x = exp(s, b); const RankedAction* l = nullptr; for (std::size_t i = 0; i < x.n; ++i) if (x.top[i].family == Family::CastBuff) l = &x.top[i]; Check(x.Heal(kPc) && l && l->score < x.Heal(kPc)->score && x.top[0].Kind() == Family::CastHeal, "a light ranks under a move-only heal in the export");
        }
        {   // 8.1: the action his place was chosen for
            const Generated gen = Generate(near, g, t); const Candidate* atk = nullptr; for (const Scored& x : dec(near, gen).ranked) if (!atk && gen.actions[x.idx].family != Family::CastHeal) atk = &gen.actions[x.idx];
            TickIn in; in.now = 10.0; in.rapportRank = 5; const auto score = [&](const Tuning& tu, bool has) { TickIn q = in; q.hasSpotAction = has; if (atk) q.spotAction = KeyOf(*atk); const Decision d = Decide(none, gen.actions, p, tu, q); for (const Scored& x : d.ranked) if (&gen.actions[x.idx] == atk) return x.score; return -1.0f; };
            Tuning up = t; up.spotActionMomentum = 1.25f; Tuning open = t; open.actFloor = 0.0f; open.maxTries = 16; Tuning down = open; down.spotActionMomentum = 0.0f; Tuning openUp = open; openUp.spotActionMomentum = 1.25f;
            Check(atk && score(t, true) == score(t, false), "spotAction: inert as shipped (1)"); Check(score(openUp, true) > 1.24f * score(open, false) && score(openUp, false) == score(open, false) && score(down, true) == score(open, false) && score(open, false) > 0.0f && score(open, true) == score(open, false), "... a bonus when the tuning gives one, never a malus");
        }
    }
    void HandLostRows() {
        std::printf("\n=== hand lost (concentration buff and the weapon hand) ===\n");
        const Tuning& t = DefaultTuning();
        const ClassGate g{};
        const auto build = [&](bool a_conc, float a_leftShare) {
            Snapshot s = MageFight();
            SpellEntry stride = Spell("Transmutate Stride", 0x6600541E, Prune::Nature::Buff, 20, 0);
            stride.selfDelivery = true; stride.concentration = a_conc; s.book.entries.push_back(stride);
            s.self.hit = 30.0f; s.self.hitsPerSec = 1.0f; s.self.weaponLeftShare = a_leftShare;
            return s;
        };
        const auto find = [&](const Snapshot& a_s) -> std::optional<Candidate> {
            const auto gen = Generate(a_s, g, t);
            for (const auto& cand : gen.actions)
                if (cand.form == 0x6600541E) return cand;
            return std::nullopt;
        };
        const auto score = [&](const Candidate& c) { return ScoreOne(c, Mind{}, Profile{}, t, 3, 0.0f, nullptr); };

        const auto bow = find(build(true, 1.0f)), none = find(build(true, 0.0f)), fire = find(build(false, 1.0f));
        Check(bow && none && fire, "hand lost: the concentration buff is a candidate in all three cases");
        if (!(bow && none && fire)) return;
        Check(bow->f.handLost > 0.0f && bow->f.handLost <= 1.0f, "hand lost: a bow follower's channelled buff carries the share of foe health the bow would deal");
        Check(none->f.handLost < 0.0f, "hand lost: a follower whose weapon needs no hand (a mage with no weapon) carries nothing (not applicable)");
        Check(fire->f.handLost < 0.0f, "hand lost: a fire-and-forget buff carries nothing (it releases on fire)");
        Check(score(*bow) < score(*none), "hand lost: Auri's channelled self buff scores LOWER with the bow than the same buff with no bow");
        Check(score(*fire) == score(*none), "hand lost: a fire-and-forget buff scores the same with or without a bow (bit-identical)");
        Check(score(*bow) > 0.0f, "hand lost: it is a cost, never a veto (marth: buff-then-bow stays possible)");
        // a quiet fight loses nothing: a trivial foe's health against a weak hit
        Snapshot weak = build(true, 1.0f);
        weak.self.hit = 0.5f;
        for (auto& f : weak.foes) f.hp = 100000.0f;
        const auto w = find(weak);
        Check(w && w->f.handLost >= 0.0f && w->f.handLost < 0.01f && score(*w) > score(*bow), "hand lost: against a foe the bow barely scratches the buff costs almost nothing");
        // unmeasured damage: not applicable
        Snapshot blind = build(true, 1.0f);
        blind.self.hit = 0.0f;
        const auto b = find(blind);
        Check(b && b->f.handLost < 0.0f && score(*b) == score(*none), "hand lost: damage unmeasured = not applicable, bit-identical");
        // ENGINE-REALISTIC (review SEV-3): a bow's AI rate is weaponData.speed x fCombatDPSBowSpeedMult = 0.2/s (iaus-i8-damage-research.md:106), hit ~20,
        // top foe ~450 hp. The cost is on the TOP foe only, so a crowd behind it does not dilute it.
        {
            const auto real = [&](float a_share) {
                Snapshot s = build(true, a_share);
                s.self.hit = 20.0f; s.self.hitsPerSec = 0.2f;
                for (auto& f : s.foes) f.hp = 450.0f;
                return find(s);
            };
            const auto rb = real(1.0f), rn = real(0.0f);
            Check(rb && rn && rb->f.handLost > 0.04f && rb->f.handLost < 0.15f, "hand lost (realistic): a 20 x 0.2/s bow on a 450 hp top foe costs a few percent of its time-to-kill");
            if (rb && rn) {
                const float sb = score(*rb), sn = score(*rn);
                std::printf("  realistic row: no bow %.4f, bow %.4f (ratio %.3f)\n", static_cast<double>(sn), static_cast<double>(sb), static_cast<double>(sb / sn));
                Check(sb > 0.0f && sb < 0.9f * sn, "hand lost (realistic): the channelled self buff scores at least 10% below the no-bow case and stays above 0");
            }
        }
        // a half share (a second weapon in the left hand) costs less than a bow
        const auto half = [&] { Snapshot hs = build(true, 0.5f); hs.self.hit = 20.0f; hs.self.hitsPerSec = 0.2f; for (auto& f : hs.foes) f.hp = 450.0f; return find(hs); }();
        const auto full = [&] { Snapshot fs = build(true, 1.0f); fs.self.hit = 20.0f; fs.self.hitsPerSec = 0.2f; for (auto& f : fs.foes) f.hp = 450.0f; return find(fs); }();
        Check(half && full && half->f.handLost < full->f.handLost && score(*half) > score(*full), "hand lost: a left-hand second weapon costs less than a bow");
        Check(static_cast<std::size_t>(Cons::HandLost) == static_cast<std::size_t>(Cons::BoostSpellPerks) + 1 && RoleOf(Cons::HandLost) == Role::Shape && Name(Cons::HandLost) == "hand_lost",
              "hand lost: the consideration is APPENDED after spell_perks, a Shape, named hand_lost");
        Tuning tt = t; std::string why;
        Check(SetTuningScalar(tt, "t.concChannelSec", 5.0f, &why) && tt.concChannelSec == 5.0f && SetTuningScalar(tt, "t.handRedrawSec", 1.0f, &why) && tt.handRedrawSec == 1.0f,
              "hand lost: the channel length and the redraw time are tunable by name (t.concChannelSec / t.handRedrawSec)");
    }


    // ── field 11-17b (Jesper's weak spells and death, Adelinda's approach) ──────────────────────────────────────────────────
    void Field1117bRows() {
        std::printf("\n=== field 11-17b: tie-break by effect, heal rate, self dying, line of fire, heal safety, approach keyed on the pinned foe ===\n");
        const Tuning& t = DefaultTuning();
        const ClassGate g{};
        const Foe foe{ "Draugr", 0x3B500, 100.0f, 1.0f, 1.0f, false, false, false, true, false, false, 0.0f, 0.0f, 0.0f };
        // 1. The tie-break: higher effect per second first; equal effect: the lower cost PER CAST (a concentration cost is per second, counted over its channel).
        {
            Candidate a = Offense("Frostbite", 0x2B96B, RoleTag::Frost, 20, 2000, foe, 0.0f, 100.0f, 200.0f);
            Candidate b = Offense("Ice Spike", 0x2B96C, RoleTag::Frost, 20, 2000, foe, 0.0f, 100.0f, 200.0f);
            a.f.effectRate = 5.0f;  b.f.effectRate = 20.0f;
            std::vector<Candidate> c{ a, b };
            Decision d = Decide(Mind{}, c, Profile{}, t, Tick(1, 10.0));
            Check(!d.order.empty() && S0(d).idx == 1, "tie-break: equal scores, the spell with the higher effect per second wins (the lower form id would have won before)");
            c[0].f.effectRate = c[1].f.effectRate = 0.0f;
            c[0].f.concentration = true;   // cost 20 PER SECOND over 11.5 s = 230 per cast against a fire-and-forget 20
            d = Decide(Mind{}, c, Profile{}, t, Tick(1, 10.0));
            Check(!d.order.empty() && S0(d).idx == 1, "tie-break: equal effect, a concentration cost is counted over its channel (the stream is no longer the cheapest)");
            c[0].f.concentration = false;
            d = Decide(Mind{}, c, Profile{}, t, Tick(1, 10.0));
            Check(!d.order.empty() && S0(d).idx == 0, "tie-break: nothing differs but the key = the lower key (unchanged)");
        }
        // 2. Heal rate: of two heals that both fit the missing health, the one that keeps up with the blows scores higher.
        {
            Snapshot s = MageFight();
            s.self.hp = 80.0f; s.self.hpMax = 200.0f;
            for (auto& f : s.foes) { f.hit = 20.0f; f.hitsPerSec = 1.0f; f.rangedWeapon = true; }
            s.foes[0].targetId = s.self.id;   // 20 health a second on him
            SpellEntry weak = Spell("Weak Heal", 0x66001001, Prune::Nature::Heal, 20, 0); weak.selfDelivery = true; weak.measured = true; weak.heal = 6.0f;
            SpellEntry strong = Spell("Strong Heal", 0x66001002, Prune::Nature::Heal, 20, 0); strong.selfDelivery = true; strong.measured = true; strong.heal = 30.0f;
            s.book.entries.push_back(weak); s.book.entries.push_back(strong);
            const auto gen = Generate(s, g, t);
            const Candidate *cw = nullptr, *cs = nullptr;
            for (const auto& c : gen.actions) { if (c.form == 0x66001001) cw = &c; if (c.form == 0x66001002) cs = &c; }
            Check(cw && cs, "heal rate: both measured heals are candidates for himself");
            if (cw && cs) {
                Check(cw->f.healRate > 0.0f && cs->f.healRate > cw->f.healRate && cs->f.bestHealRate == cs->f.healRate, "heal rate: Generate fills the heal's rate per cast second and his best castable heal's on this recipient");
                const auto sc = [&](const Candidate& c) { return ScoreOne(c, Mind{}, Profile{}, t, 3, 0.0f, nullptr); };
                Check(sc(*cs) > sc(*cw), "heal rate: the heal that mends more per second scores higher though both fit the missing health (they tied before)");
                Check(sc(*cw) > 0.0f, "heal rate: a weak heal is a shape, never a veto");
                // the tie-break reads the same rate
                Check(cs->f.effectRate > cw->f.effectRate, "heal rate: the heal's effect rate is what the tie-break compares");
                // not applicable while nothing hits him
                Candidate q = *cs; q.f.bestHealRate = 0.0f; Candidate q2 = *cw; q2.f.bestHealRate = 0.0f;
                q.f.expHeal = q2.f.expHeal = 1.0f;   // same HealSize
                Check(sc(q) == sc(q2), "heal rate: no measured best heal = not applicable, two heals that fit alike tie again (the tie-break then decides)");
            }
            Check(static_cast<std::size_t>(Cons::HealRate) == static_cast<std::size_t>(Cons::HandLost) + 1 && RoleOf(Cons::HealRate) == Role::Shape && Name(Cons::HealRate) == "heal_rate",
                  "heal rate: APPENDED after hand_lost, a Shape, named heal_rate");
        }
        // 3. His own dying boost below t.dyingSelfHp even with the time-to-live unknown.
        {
            Snapshot s = MageFight();
            s.self.hp = 30.0f; s.self.hpMax = 200.0f;   // 15%, nothing hits him
            const auto gen = Generate(s, g, t);
            const Candidate* heal = nullptr;
            for (const auto& c : gen.actions) if (c.form == 0x12FCC) heal = &c;
            Check(heal && heal->f.recipientSelf && !std::isfinite(heal->f.recipientTtl), "self dying: his own heal is flagged recipientSelf with the time-to-live unknown");
            if (heal) {
                Candidate other = *heal; other.f.recipientSelf = false;
                Tuning tSelfOnly = t; tSelfOnly.dyingAllyHp = 0.0f;   // 11-17g: the ally fallback would boost the copy too; this row is about the SELF read
                const float with = ScoreOne(*heal, Mind{}, Profile{}, tSelfOnly, 3, 0.0f, nullptr), without = ScoreOne(other, Mind{}, Profile{}, tSelfOnly, 3, 0.0f, nullptr);
                Check(with > without * 1.3f, "self dying: his own heal at 15% health scores x1.4 with the dying boost (ttl unknown)");
                Candidate hi = *heal; hi.f.recipientHp = 0.40f; Candidate hi2 = hi; hi2.f.recipientSelf = false;
                Check(ScoreOne(hi, Mind{}, Profile{}, tSelfOnly, 3, 0.0f, nullptr) == ScoreOne(hi2, Mind{}, Profile{}, tSelfOnly, 3, 0.0f, nullptr), "self dying: at 40% health there is no boost");
            }
        }
        // 3b. 11-17g (field heal-timing): bursts and the gross incoming rate. Heal Other on the player (50 of 100).
        {
            const auto healOnPlayer = [&](const Snapshot& s) -> Candidate {
                const auto gen = Generate(s, g, t);
                for (const auto& c : gen.actions) if (c.form == 0x12FD2 && c.target == 0x14) return c;
                return Candidate{};
            };
            const auto sc = [&](const Candidate& c) { return ScoreOne(c, Mind{}, Profile{}, t, 3, 0.0f, nullptr); };
            Snapshot base = MageFight();
            const Candidate c0 = healOnPlayer(base);
            Check(c0.form == 0x12FD2 && !std::isfinite(c0.f.recipientHitsToDown), "burst: no hit seen = hits-to-down unknown (the pre-11-17g read)");
            // the largest recent hit 60 of his 50 health: the next one downs him; 40: he has 1.25 left
            Snapshot b60 = MageFight(); for (auto& a : b60.allies) if (a.isPlayer) a.maxHit = 60.0f;
            Snapshot b40 = MageFight(); for (auto& a : b40.allies) if (a.isPlayer) a.maxHit = 40.0f;
            const Candidate c60 = healOnPlayer(b60), c40 = healOnPlayer(b40);
            Check(c60.form == 0x12FD2 && c60.f.recipientHitsToDown < 1.0f && c40.f.recipientHitsToDown > 1.0f, "burst: hits-to-down = health / the largest recent hit (50/60, 50/40)");
            Candidate noBoost = c60; noBoost.f.recipientHitsToDown = 1.25f;
            Check(sc(c60) > sc(noBoost) * 1.2f, "burst: an ally with one hit left to down him gets the dying boost with the time-to-live unknown");
            // urgency: x = min(ttl / 10, hitsToDown / 3). 50/60 over 3 = 0.28 is the lower read; infinite ttl alone would be Off
            Candidate lowH = c60; lowH.f.recipientHitsToDown = 1.5f; Candidate highH = c60; highH.f.recipientHitsToDown = 9.0f;
            lowH.f.recipientTtl = highH.f.recipientTtl = kInf;
            Check(sc(lowH) > sc(highH), "burst: the heal urgency is higher the fewer hits he has left (hits-to-down 1.5 vs 9, time-to-live unknown)");
            Candidate ttlOnly = c60; ttlOnly.f.recipientHitsToDown = kInf; ttlOnly.f.recipientTtl = 20.0f;
            Candidate both = ttlOnly; both.f.recipientHitsToDown = 1.5f;
            Check(sc(both) > sc(ttlOnly), "burst: a close hits-to-down raises the heal above the time-to-live read alone (min of the two)");
            // the ally fallback: under t.dyingAllyHp the boost fires with nothing known
            Snapshot low = MageFight(); for (auto& a : low.allies) if (a.isPlayer) a.hp = 20.0f;
            Snapshot mid = MageFight(); for (auto& a : mid.allies) if (a.isPlayer) a.hp = 40.0f;
            const Candidate cl = healOnPlayer(low), cm = healOnPlayer(mid);
            Tuning tNoAlly = t; tNoAlly.dyingAllyHp = 0.0f;
            Check(cl.form == 0x12FD2 && !cl.f.recipientSelf && cm.f.recipientHp > t.dyingAllyHp, "burst: the ally fallback reads recipientHp, not recipientSelf");
            Check(ScoreOne(cl, Mind{}, Profile{}, t, 3, 0.0f, nullptr) > ScoreOne(cl, Mind{}, Profile{}, tNoAlly, 3, 0.0f, nullptr) * 1.3f,
                  "burst: an ally at 20% (under t.dyingAllyHp) scores x1.4 with the dying boost, ttl unknown (off with t.dyingAllyHp = 0)");
            Check(ScoreOne(cm, Mind{}, Profile{}, t, 3, 0.0f, nullptr) == ScoreOne(cm, Mind{}, Profile{}, tNoAlly, 3, 0.0f, nullptr), "burst: an ally at 40% has no fallback boost");
            // gross vs net: a heal stream cancels the observed loss; the gross rate does not
            Snapshot gross = MageFight();
            for (auto& a : gross.allies) if (a.isPlayer) { a.lossPerSec = 0.0f; a.grossPerSec = 25.0f; }
            const Combatant* pcg = nullptr; for (const auto& a : gross.allies) if (a.isPlayer) pcg = &a;
            Check(pcg && Estimate::IncomingOn(gross, *pcg) == 25.0f && Estimate::Ttl(pcg->hp, Estimate::IncomingOn(gross, *pcg)) == 2.0f,
                  "gross rate: net loss 0 under a heal stream, gross 25 a second: the incoming rate is 25 and the time-to-live 2 s");
            Snapshot netOnly = MageFight();
            const Combatant* pcn = nullptr; for (const auto& a : netOnly.allies) if (a.isPlayer) pcn = &a;
            Check(pcn && !std::isfinite(Estimate::Ttl(pcn->hp, Estimate::IncomingOn(netOnly, *pcn))), "gross rate: nothing measured stays unknown");
            const Candidate cg = healOnPlayer(gross);
            Check(cg.form == 0x12FD2 && cg.f.recipientTtl < 5.0f, "gross rate: the recipient's time-to-live comes from the gross rate (dying under 5 s)");
        }
        // 3c. 11-17g review F2: the lap maths (Estimate::LapGross / BurstReads, the very code Fills.cpp runs).
        {
            // Jesper: 166 health in FIVE events from one archer in one lap = ONE burst of 166, not five of 33
            const float volley = Estimate::LapGross(166.0f, 5, 5 * 27.0f);
            Check(volley == 166.0f, "lap gross: a volley of 5 events that took 166 is a lap of 166 (the drop wins over the attackers' estimates 135)");
            Estimate::BurstSample a{ 10.0, volley };
            float gross = 0.0f, mx = 0.0f;
            Estimate::BurstReads({ a }, 10.5, 4.0, 8.0, 0.5, gross, mx);
            Check(mx == 166.0f && gross == 166.0f / 4.0f, "lap gross: the largest recent burst is the whole lap (166), not the per-event split; the rate is over the 4 s window");
            Combatant jes = Actor("Jesper", 5, 172, 172, 0, 0); jes.maxHit = mx;
            Check(Estimate::HitsToDown(172.0f, jes) > 1.0f && Estimate::HitsToDown(100.0f, jes) < 1.0f, "lap gross: 172 health is ~1.04 bursts of 166, 100 health is under one");
            // a heal lands in the same lap as a hit: net drop 0, one event of 27: the floor stands
            Check(Estimate::LapGross(0.0f, 1, 27.0f) == 27.0f, "lap gross: a heal that cancels the net drop cannot cancel a lap with a hit event below the attackers' estimate");
            // no event this lap (it landed in the neighbouring lap): the drop is still recorded as a burst
            Check(Estimate::LapGross(120.0f, 0, 0.0f) == 120.0f, "lap gross: a drop-only lap records the burst (no event count needed)");
            Estimate::BurstReads({ Estimate::BurstSample{ 10.0, Estimate::LapGross(120.0f, 0, 0.0f) } }, 10.2, 4.0, 8.0, 0.5, gross, mx);
            Check(mx == 120.0f, "lap gross: a drop-only lap reaches maxHit");
            // windows: a burst 6 s old is out of the rate (4 s) but in the maximum (8 s); 9 s old is out of both
            Estimate::BurstReads({ Estimate::BurstSample{ 4.0, 100.0f } }, 10.0, 4.0, 8.0, 0.5, gross, mx);
            Check(gross == 0.0f && mx == 100.0f, "lap gross: 6 s old = out of the 4 s rate, still the 8 s maximum");
            Estimate::BurstReads({ Estimate::BurstSample{ 1.0, 100.0f } }, 10.0, 4.0, 8.0, 0.5, gross, mx);
            Check(gross == 0.0f && mx == 0.0f, "lap gross: 9 s old = out of both");
            // 0.3 s volley split over 3 samples = ONE burst; two bursts 2 s apart read as the larger, not the sum
            Estimate::BurstReads({ Estimate::BurstSample{ 10.0, 60.0f }, Estimate::BurstSample{ 10.15, 60.0f }, Estimate::BurstSample{ 10.3, 46.0f } }, 10.4, 4.0, 8.0, 0.5, gross, mx);
            Check(mx == 166.0f, "lap gross: a 0.3 s volley split over 3 samples reads as ONE burst of 166");
            Estimate::BurstReads({ Estimate::BurstSample{ 8.0, 90.0f }, Estimate::BurstSample{ 10.0, 120.0f } }, 10.1, 4.0, 8.0, 0.5, gross, mx);
            Check(mx == 120.0f, "lap gross: two bursts 2 s apart read as the larger (120), not the sum (210)");
            // a friendly heal event adds nothing: the sink drops party-caused events (Fills.cpp), so no events and no floor: net drop only (0 here)
            Check(Estimate::LapGross(0.0f, 0, 0.0f) == 0.0f, "lap gross: a party heal event (dropped by the sink) adds nothing");
        }
        // M2. THE AREA CENSUS (iaus/AreaCensus.h): who an area hits, bystanders included, and the gate every area consumer reads.
        {
            const auto person = [](float x, float y) { AreaActor a; a.id = 0x77; a.x = x; a.y = y; return a; };
            Snapshot s = MageFight(); s.self.mp = 200;
            s.allies[0].x = -400.0f; s.allies[0].y = 400.0f; s.allies[1].x = -400.0f; s.allies[1].y = 300.0f;   // the party is nowhere near
            for (auto& e : s.book.entries) if (e.form == 0x1C789) e.areaUnits = 200.0f;
            const auto find = [&](const Snapshot& sn, std::uint32_t form) -> Candidate {
                for (const auto& c : Generate(sn, g, t).actions) if (c.form == form && c.target == 0x3B500) return c;
                Check(false, "M2: the area candidate exists"); return {}; };
            const auto score = [&](const Candidate& c) { return ScoreOne(c, Mind{}, Profile{}, t, 3, 0.0f, nullptr); };
            const Candidate open = find(s, 0x1C789);
            Check(s.areaPicture == AreaPicture::NotApplicable && open.f.areaGuardOk && open.f.splashSafe && score(open) > 0.0f, "M2: a host without bystanders (the lab) is not gated");
            Snapshot r = s; r.areaPicture = AreaPicture::Ready;
            Check(score(find(r, 0x1C789)) == score(open), "M2: a readable picture with nobody in it scores exactly what the lab scores");
            const float edge = 200.0f + Estimate::kFireBodyPad + kAreaGuard.safetyMargin;   // the target stands at (600, 0)
            r.areaActors = { person(600.0f, edge - 1.0f) };
            const Candidate hit = find(r, 0x1C789);
            const Generated gb = Generate(r, g, t);
            bool told = false; for (const auto& b : gb.areaBlocked) told |= b.spell == 0x1C789 && b.foe == 0x3B500 && b.bystander == 0x77;
            Check(!hit.f.areaGuardOk && score(hit) == 0.0f && hit.f.splashSafe && hit.f.foesInArea == open.f.foesInArea && told,
                  "M2: a bystander inside area + body + margin is a gate at 0, the spell stays a candidate, the [area-guard] line is fed");
            r.areaActors = { person(600.0f, edge + 1.0f) };
            Check(score(find(r, 0x1C789)) == score(open), "M2: one unit past the edge is clear");
            r.areaActors[0].radius = 150.0f;
            Check(score(find(r, 0x1C789)) == 0.0f, "M2: a big body (a horse, a mammoth) reaches further than the nominal pad");
            r.areaActors = { person(NAN, 0.0f) };
            Check(score(find(r, 0x1C789)) == 0.0f, "M2: an unreadable bystander position counts as a hit, never as clear");
            r.areaActors.clear(); r.areaPicture = AreaPicture::NotReady;
            Check(score(find(r, 0x1C789)) == 0.0f && score(find(r, 0x12FCD)) == score(find(s, 0x12FCD)) && score(find(s, 0x12FCD)) > 0.0f,
                  "M2: an unreadable picture closes the area spell and leaves the bolt without an area alone");
            // the self blast is centred on HIM: a bystander beside him, none beside the foe
            Snapshot b = s; b.areaPicture = AreaPicture::Ready; b.areaActors = { person(-600.0f, 0.0f) };   // 600 from him, 1200 from the foe
            for (auto& e : b.book.entries) if (e.form == 0x1C789) { e.selfDelivery = true; e.areaUnits = 700.0f; }
            Check(!find(b, 0x1C789).f.areaGuardOk, "M2: a self blast counts the bystander beside the caster");
            b.areaActors = { person(1400.0f, 0.0f) };   // 1400 from him, 800 from the foe
            Check(find(b, 0x1C789).f.areaGuardOk, "M2: a self blast does not count one outside its own area");
            // control: a hostile area is guarded (allies too), a harmless one (Harmony) is not, and the lab (hostileArea false) is unchanged
            Snapshot k = s; k.areaPicture = AreaPicture::Ready; k.areaActors = { person(600.0f, 50.0f) };
            for (auto& e : k.book.entries) if (e.form == 0x1C789) { e.nature = Prune::Nature::Control; e.resistAv = -1; }
            Check(score(find(k, 0x1C789)) > 0.0f, "M2: a control area with no hostile effect is not gated by a bystander");
            for (auto& e : k.book.entries) if (e.form == 0x1C789) e.hostileArea = true;
            Check(score(find(k, 0x1C789)) == 0.0f, "M2: a HOSTILE control area is");
            k.areaActors.clear();
            Check(score(find(k, 0x1C789)) > 0.0f, "M2: ... and opens when nobody is in it");
            k.allies[0].x = 600.0f; k.allies[0].y = 100.0f;
            Check(score(find(k, 0x1C789)) == 0.0f, "M2: a party member in a hostile control area closes it");
            for (auto& e : k.book.entries) if (e.form == 0x1C789) e.hostileArea = false;
            Check(!find(k, 0x1C789).f.splashSafe && score(find(k, 0x1C789)) > 0.0f, "M2: without the hostile area flag control is judged as before (splashSafe is not read)");
        }
        // M3. WALLS (a hazard footprint round the foe + the stream's line), the party-owned option, the scroll consumer and the census's reported bystander.
        {
            const auto person = [](float x, float y, std::uint32_t id = 0x77) { AreaActor a; a.id = id; a.x = x; a.y = y; return a; };
            Snapshot s = MageFight(); s.self.mp = 200;
            s.allies[0].x = -400.0f; s.allies[0].y = 400.0f; s.allies[1].x = -400.0f; s.allies[1].y = 300.0f;   // the party is nowhere near
            for (auto& e : s.book.entries) if (e.form == 0x1C789) { e.wall = true; e.concentration = true; e.areaUnits = Prune::HazardFootprintUnits(false, 0, 3.0f); }   // the Fireball slot stands in for a wall
            const auto find = [&](const Snapshot& sn, std::uint32_t form) -> Candidate {
                for (const auto& c : Generate(sn, g, t).actions) if (c.form == form && c.target == 0x3B500) return c;
                Check(false, "M3: the wall candidate exists"); return {}; };
            const auto score = [&](const Candidate& c) { return ScoreOne(c, Mind{}, Profile{}, t, 3, 0.0f, nullptr); };
            const Candidate open = find(s, 0x1C789);
            Check(open.f.areaGuardOk && open.f.hasArea && score(open) > 0.0f, "M3: a wall with nobody about is a candidate and scores (the lab is not gated)");
            Snapshot r = s; r.areaPicture = AreaPicture::Ready;
            Check(score(find(r, 0x1C789)) == score(open), "M3: a readable empty picture scores what the lab scores");
            // F1: a hazard's radius is FEET (engine 22 units per foot): the Fire Barrier's 3 ft is the sim's 64 units, never 3
            Check(std::fabs(Prune::HazardFootprintUnits(false, 0, 3.0f) - 64.0f) < 0.01f, "M3 F1: a 3 ft hazard radius is 64 units (about 64, not 3)");
            Check(std::fabs(Prune::HazardFootprintUnits(true, 6, 3.0f) - 128.0f) < 0.01f && std::fabs(Prune::HazardFootprintUnits(true, 0, 3.0f) - 64.0f) < 0.01f,
                  "M3 F1: a kInheritRadius hazard takes the effect's EFIT feet, and its own radius when the effect has none");
            Check(Prune::HazardFootprintUnits(false, 0, 0.0f) == 0.0f && Prune::HazardFootprintUnits(false, 0, NAN) == 0.0f, "M3 F1: an unreadable radius is 0 (SpellBook floors it, F6)");
            Check(kAreaGuard.wallFloorUnits > 0.0f && kAreaGuard.wallMargin > kAreaGuard.safetyMargin, "M3 F6/F2: the wall's floor and margin come from the one table (floor > 0, margin past the cast moment's)");
            // F2: the wall's bystander margin (a hazard lives 30 s): just inside / just outside footprint + body + wallMargin, off the line
            const float wallArea = Prune::HazardFootprintUnits(false, 0, 3.0f);
            const float fp = wallArea + Estimate::kFireBodyPad + kAreaGuard.wallMargin;
            r.areaActors = { person(600.0f, fp - 1.0f) };
            Check(score(find(r, 0x1C789)) == 0.0f, "M3 F2: a bystander just inside the wall's footprint + wallMargin closes the wall");
            r.areaActors = { person(600.0f, fp + 1.0f) };
            Check(score(find(r, 0x1C789)) == score(open), "M3 F2: one unit past it is clear");
            r.areaActors = { person(600.0f, 64.0f + Estimate::kFireBodyPad + kAreaGuard.safetyMargin + 10.0f) };   // past the cast moment's margin, inside the wall's
            Check(score(find(r, 0x1C789)) == 0.0f, "M3 F2: the wall uses wallMargin, not the cast moment's safetyMargin (footprint)");
            // THE LINE, on a foe far enough (3000) that the footprint (area + body + wallMargin, ~1128) cannot reach a bystander on the stream
            Snapshot fz = r; fz.foes[0].x = 3000.0f;
            const float reach = std::max(Estimate::kFireLinePad, wallArea) + kAreaGuard.wallMargin;
            const float openFar = [&] { Snapshot z = fz; z.areaActors.clear(); return score(find(z, 0x1C789)); }();
            fz.areaActors = { person(1000.0f, 100.0f) };
            Check(!Generate(fz, g, t).areaBlocked.empty() && score(find(fz, 0x1C789)) == 0.0f, "M3 F3: a bystander on the stream's line (outside the footprint) closes the wall, and the [area-guard] line is fed");
            fz.areaActors = { person(1000.0f, reach - 1.0f) };
            Check(score(find(fz, 0x1C789)) == 0.0f, "M3 F3: ... up to the corridor's edge (80 + wallMargin)");
            fz.areaActors = { person(1000.0f, reach + 1.0f) };
            Check(score(find(fz, 0x1C789)) == openFar, "M3 F3: one unit past the corridor is clear");
            fz.areaActors = { person(-1500.0f, 0.0f) };   // behind him: the stream does not run there (F8 mutation A: the line's t >= 0)
            Check(score(find(fz, 0x1C789)) == openFar, "M3 F8: a bystander behind the caster is not on the line");
            fz.areaActors = { person(3000.0f + wallArea + Estimate::kFireBodyPad + kAreaGuard.wallMargin + 300.0f, 0.0f) };   // past the foe, outside the footprint
            Check(score(find(fz, 0x1C789)) == openFar, "M3 F8: a bystander past the foe, outside the footprint, is not on the line (t <= 1)");
            { AreaActor big = person(1000.0f, 1380.0f); big.radius = 500.0f;   // F8 mutation B: his body widens the corridor (reach 1564, footprint 1564 from a foe 2000+ away)
              fz.areaActors = { big };
              Check(score(find(fz, 0x1C789)) == 0.0f, "M3 F8: a big bystander's radius widens the line's corridor"); }
            // F4: the corridor is the footprint along the line: a wide hazard (300) reaches max(80, 300) + wallMargin
            for (auto& e : fz.book.entries) if (e.form == 0x1C789) e.areaUnits = 300.0f;
            fz.areaActors = { person(1000.0f, 1200.0f) };
            Check(score(find(fz, 0x1C789)) == 0.0f, "M3 F4: a wide hazard widens the corridor past the flat 80 + margin");
            fz.areaActors = { person(1000.0f, 1300.0f + 1.0f) };
            Check(score(find(fz, 0x1C789)) > 0.0f, "M3 F4: ... and clear one unit past it");
            for (auto& e : fz.book.entries) if (e.form == 0x1C789) e.areaUnits = wallArea;
            fz.areaActors = { person(1000.0f, NAN) };
            Check(score(find(fz, 0x1C789)) == 0.0f, "M3: an unreadable bystander is a hit, never clear");
            r.areaActors.clear(); r.areaPicture = AreaPicture::NotReady;
            Check(score(find(r, 0x1C789)) == 0.0f, "M3: an unreadable picture closes the wall");
            // a party member in the footprint: splash_safe (an ally who fights that foe in melee stands in it)
            Snapshot w = s; w.allies[1].x = 620.0f; w.allies[1].y = 0.0f;
            Check(!find(w, 0x1C789).f.splashSafe && score(find(w, 0x1C789)) == 0.0f, "M3: a party member in the footprint scores the wall 0");
            // a bolt (no wall flag) is not line-guarded for bystanders: the aimed bolt's own corridor is Harbinger's / the line of fire's
            Snapshot b = s; b.areaPicture = AreaPicture::Ready; b.areaActors = { person(300.0f, 100.0f) };
            Check(score(find(b, 0x12FCD)) == score(find(s, 0x12FCD)) && score(find(s, 0x12FCD)) > 0.0f, "M3: the stream's line guard is the wall's alone (Firebolt unchanged)");
            // F2: the option. Party summons and the player's horse count only while it is ON; everyone else always
            Snapshot o = s; o.areaPicture = AreaPicture::Ready;
            AreaActor sm = person(600.0f, 60.0f); sm.kind = AreaKind::PartySummon;
            AreaActor hs = person(300.0f, 40.0f); hs.kind = AreaKind::PlayerHorse;
            for (const AreaActor* a : { &sm, &hs }) {
                o.areaActors = { *a };
                o.areaPartyOwnedBlock = true;
                Check(score(find(o, 0x1C789)) == 0.0f, "M3 F2: option ON: a party summon / the player's horse closes the area, as M2 had it");
                o.areaPartyOwnedBlock = false;
                Check(score(find(o, 0x1C789)) == score(open), "M3 F2: option OFF: a party summon / the player's horse is no bystander");
            }
            o.areaActors = { person(600.0f, 60.0f) };
            Check(score(find(o, 0x1C789)) == 0.0f, "M3 F2: option OFF: a townsperson still closes it");
            AreaActor ts = person(600.0f, 60.0f); ts.kind = AreaKind::Commanded;   // a summon of somebody outside the party
            o.areaActors = { ts };
            Check(score(find(o, 0x1C789)) == 0.0f, "M3 F2: option OFF: a stranger's summon still closes it");
            o.areaActors = { sm, person(600.0f, 80.0f) };
            Check(score(find(o, 0x1C789)) == 0.0f, "M3 F2: option OFF: a townsperson beside the party summon still closes it");
            // F1: a crime-faction actor who is not fighting the party is a plain bystander row; the census does not look at the flag, Gather keeps him
            AreaActor guard = person(600.0f, 60.0f); guard.kind = AreaKind::Guard; guard.crimeNotFighting = true;
            o.areaActors = { guard };
            Check(score(find(o, 0x1C789)) == 0.0f, "M3 F1: a guard with a crime faction in the area closes it");
            // F6 (b): the reported bystander is the NEAREST one
            {
                Snapshot n = s; n.areaPicture = AreaPicture::Ready;
                n.areaActors = { person(600.0f, 190.0f, 0x81), person(600.0f, 40.0f, 0x82), person(600.0f, 120.0f, 0x83) };
                const AreaHits h = Estimate::AreaCensus(n, std::vector<const Combatant*>{}, 600.0f, 0.0f, 0.0f, 150.0f, 0.0f);
                Check(h.bystanders == 3 && h.firstBystander == 0x82, "M3 F6: the census reports the NEAREST bystander (the log names him)");
                n.areaActors = { person(300.0f, 90.0f, 0x81), person(300.0f, 30.0f, 0x82) };
                const AreaHits l = Estimate::AreaCensusLine(n, n.self, n.foes[0], 64.0f, kAreaGuard.wallMargin);
                Check(l.bystanders == 2 && l.firstBystander == 0x82, "M3 F6: the line census reports the nearest one too");
                Generated gb = Generate(n, g, t);
                bool named = false; for (const auto& ab : gb.areaBlocked) named |= ab.spell == 0x1C789 && ab.bystander == 0x82;
                Check(named, "M3 F6: the [area-guard] entry carries the nearest bystander's id");
            }
            // F6 (a): the live spell-worth reader counts a bystander as a friend in the area, not only a party member
            {
                Tuning tl = t; tl.spellWorth.live = 1.0f;
                Snapshot clear = s; clear.areaPicture = AreaPicture::Ready;
                for (auto& e : clear.book.entries) if (e.form == 0x1C789) { e.measured = true; e.damage = 60.0f; e.directDamage = 60.0f; e.school = kDestruction; e.chargeSec = 0.5f; e.concentration = false; e.wall = false; }
                Snapshot by = clear; by.areaActors = { person(600.0f, 60.0f) };
                const auto worth = [&](const Snapshot& sn) { for (const auto& c : Generate(sn, g, tl).actions) if (c.form == 0x1C789 && c.target == 0x3B500) return c.f.effectRate; return -1.0f; };
                Check(worth(clear) > 0.0f && worth(by) < worth(clear), "M3 F6: with the worth reader live, a bystander in the area lowers the cast's worth like a friend does");
            }
            // F6 (c): the scroll consumer. A scroll of an area spell is gated by the same reader
            {
                Snapshot sc = s; sc.scrollRoad = true;
                SpellEntry sp = Spell("Scroll of Fireball", 0xA44C6, Prune::Nature::Offense, 0, 2000, Prune::kAvResistFire);
                sp.source = SpellSource::Scroll; sp.count = 2; sp.areaUnits = 200.0f; sc.book.entries.push_back(sp);
                ClassGate su = g; su.scrollUser = true;
                const auto sscore = [&](const Snapshot& sn) { for (const auto& c : Generate(sn, su, t).actions)
                    if (c.form == 0xA44C6 && c.family == Family::Scroll && c.target == 0x3B500) return ScoreOne(c, Mind{}, Profile{}, t, 3, 0.0f, nullptr);
                    return -1.0f; };
                Check(sscore(sc) > 0.0f, "M3 F6: a scroll of an area spell is a candidate that scores when nobody is in the area");
                sc.areaPicture = AreaPicture::Ready; sc.areaActors = { person(600.0f, 60.0f) };
                Check(sscore(sc) == 0.0f, "M3 F6: the scroll's area is guarded for bystanders (kScrollOffense carries splash_safe)");
                sc.areaActors.clear(); sc.areaPicture = AreaPicture::NotReady;
                Check(sscore(sc) == 0.0f, "M3 F6: ... and an unreadable picture closes the scroll too");
            }
        }
        // M4. SELF BLASTS (placed-spells-plan 3.3): the interim block is gone for the AREA arm; a blast is a candidate the ONE census guards, centred on HIM, and its foe must stand inside.
        {
            const auto person = [](float x, float y, std::uint32_t id = 0x77) { AreaActor a; a.id = id; a.x = x; a.y = y; return a; };
            Snapshot s = MageFight(); s.self.mp = 200;
            s.allies[0].x = -1500.0f; s.allies[0].y = 0.0f; s.allies[0].dist = 1500.0f;   // the party is far behind him
            s.allies[1].x = -1500.0f; s.allies[1].y = 100.0f; s.allies[1].dist = 1503.0f;
            for (auto& e : s.book.entries) if (e.form == 0x1C789) { e.selfDelivery = true; e.areaUnits = 700.0f; e.hostileArea = true; }   // the Fireball slot stands in for Frost Nova
            const auto has = [&](const Snapshot& sn, std::uint32_t tgt) { for (const auto& c : Generate(sn, g, t).actions) if (c.form == 0x1C789 && c.target == tgt) return true; return false; };
            const auto find = [&](const Snapshot& sn) -> Candidate {
                for (const auto& c : Generate(sn, g, t).actions) if (c.form == 0x1C789 && c.target == 0x3B500) return c;
                Check(false, "M4: the self blast candidate exists"); return {}; };
            const auto score = [&](const Candidate& c) { return ScoreOne(c, Mind{}, Profile{}, t, 3, 0.0f, nullptr); };
            // the block is gone: the book entry is Keep and the lab's Prune rules still exist
            const Candidate open = find(s);
            Check(open.f.hasArea && open.f.areaGuardOk && open.f.splashSafe && score(open) > 0.0f, "M4: a self blast with nobody in the way is a candidate and scores");
            // THE FOE MUST BE INSIDE (the foes stand at 600, 750, 900 ...; the range curve's 1.15 x slack is not enough for a spell centred on him)
            Check(has(s, 0x3B500) && !has(s, 0x3B501), "M4: the foe at 600 inside a 700 radius is a target, the one at 750 is not");
            for (auto& e : s.book.entries) if (e.form == 0x1C789) e.areaUnits = 600.0f;
            Check(has(s, 0x3B500), "M4: a foe exactly at the radius is inside (the census reads <=)");
            for (auto& e : s.book.entries) if (e.form == 0x1C789) e.areaUnits = 599.0f;
            Check(!has(s, 0x3B500), "M4: a foe one unit past the radius is not a target");
            for (auto& e : s.book.entries) if (e.form == 0x1C789) e.areaUnits = 700.0f;
            // THE ALLIES IN THE BLAST (a friendly-fire gate: his own blast reaches the party members and the player; review F1: radius + body + movement margin)
            Snapshot a = s; a.allies[1].x = -700.0f; a.allies[1].y = 0.0f;
            const float allyEdge = 700.0f + Estimate::kFireBodyPad + kAreaGuard.selfBlastAllyMargin;
            Check(kAreaGuard.selfBlastAllyMargin >= kAreaGuard.safetyMargin && kAreaGuard.safetyMargin > 0.0f, "M4 F1: the party's movement margin is at least the bystanders'");
            const Candidate friendHit = find(a);
            Check(!friendHit.f.splashSafe && score(friendHit) == 0.0f, "M4: a party member exactly at the radius is in the blast: the candidate stays, the situation scores 0");
            a.allies[1].x = -701.0f;
            Check(!find(a).f.splashSafe && score(find(a)) == 0.0f, "M4 F1: one unit past the radius is NOT clear: one step and he is in it");
            a.allies[1].x = -(allyEdge - 1.0f);
            Check(!find(a).f.splashSafe && score(find(a)) == 0.0f, "M4 F1: ... nor just inside radius + body + movement margin");
            a.allies[1].x = -(allyEdge + 1.0f);
            Check(find(a).f.splashSafe && score(find(a)) > 0.0f, "M4 F1: one unit past that is clear");
            {   // the player alone, the same line
                Snapshot p = s; p.allies[0].x = -(allyEdge - 1.0f); p.allies[0].y = 0.0f; p.allies[0].dist = allyEdge - 1.0f;
                Check(score(find(p)) == 0.0f, "M4 F1: the player just inside the margin closes it");
                p.allies[0].x = -(allyEdge + 1.0f);
                Check(score(find(p)) > 0.0f, "M4 F1: ... and just past it does not");
            }
            {   // F1, WorthOf: the same pads (the reader counts the friend the gate counts)
                Tuning tw = t; tw.spellWorth.live = 1.0f; tw.spellWorth.areaFoesIntoDamage = 1.0f; tw.spellWorth.areaFriendPenalty = 0.5f;
                Snapshot w = s; w.allies[1].x = -(allyEdge - 1.0f); w.allies[1].y = 0.0f;
                for (auto& e : w.book.entries) if (e.form == 0x1C789) { e.measured = true; e.damage = e.directDamage = 50.0f; e.chargeSec = 0.5f; e.undeadOnly = false; e.resistAv = -1; }
                const auto rate = [&](const Snapshot& sn) { for (const auto& c : Generate(sn, g, tw).actions) if (c.form == 0x1C789 && c.target == 0x3B500) return c.f.expRate; return -2.0f; };
                const float in = rate(w);
                w.allies[1].x = -(allyEdge + 1.0f);
                Check(in < rate(w), "M4 F1: the worth reader counts the same friend at the margin");
            }
            {   // F1: a standing claim is kept only while its candidate is open this lap
                Snapshot c = s;
                Check(AreaOpenFor(Generate(c, g, t).actions, 0x1C789), "M4 F1: an open census keeps the standing claim");
                c.allies[1].x = -700.0f; c.allies[1].y = 0.0f;
                Check(!AreaOpenFor(Generate(c, g, t).actions, 0x1C789), "M4 F1: a party member in it does not");
                c = s; c.areaPicture = AreaPicture::NotReady;
                Check(!AreaOpenFor(Generate(c, g, t).actions, 0x1C789), "M4 F1: nor an unreadable picture");
                c = s; for (auto& e : c.book.entries) if (e.form == 0x1C789) e.areaUnits = 500.0f;
                Check(!AreaOpenFor(Generate(c, g, t).actions, 0x1C789), "M4 F1: nor no candidate at all (no foe inside)");
                using SB = Prune::StandingBlast;
                Check(Prune::StandingBlastVerdict(true, false) == SB::Keep && Prune::StandingBlastVerdict(true, true) == SB::Keep, "M4 F1: open = keep");
                Check(Prune::StandingBlastVerdict(false, false) == SB::Release, "M4 F1: closed = released that lap");
                Check(Prune::StandingBlastVerdict(false, true) == SB::InFlight, "M4 F1: closed with a charge in flight: the charge is not cut");
            }
            {   // F2: the guard reads the wide radius, the foe gate the narrow one
                const auto r = Prune::SelfBlastRadii(900.0f, 500.0f, 0.0f);
                Check(r.guard == 900.0f && r.foe == 500.0f, "M4 F2: a detrimental or payload area wider than the hostile one widens the guard, never the pick");
                const auto h = Prune::SelfBlastRadii(300.0f, 300.0f, 450.0f);
                Check(h.guard == 450.0f && h.foe == 450.0f, "M4 F2: an impact hazard widens both");
                const auto n = Prune::SelfBlastRadii(0.0f, 300.0f, std::numeric_limits<float>::quiet_NaN());
                Check(n.guard == 300.0f && n.foe == 300.0f, "M4 F2: the guard is never under the hostile radius, an unreadable hazard changes nothing");
                Snapshot w = s;
                for (auto& e : w.book.entries) if (e.form == 0x1C789) { e.areaUnits = 900.0f; e.blastFoeUnits = 700.0f; }
                Check(has(w, 0x3B500) && !has(w, 0x3B501), "M4 F2: the foe at 750 is inside the guard, not inside the blast: no target");
                Check(find(w).f.foesInArea == 1.0f, "M4 F2: ... and not counted in it");
                w.allies[1].x = -(allyEdge + 100.0f); w.allies[1].y = 0.0f;
                Check(score(find(w)) == 0.0f, "M4 F2: an ally clear of the narrow radius but not of the wide one closes it");
                const SpellEntry* be = nullptr; for (const auto& e : w.book.entries) if (e.form == 0x1C789) be = &e;
                Check(be && Reposition::SpellRange(*be, 150.0f).desired == 0.8f * 700.0f, "M4 F2: he fights at the narrow radius");
            }
            {   // F6: a blast that is no candidate on a foe (or whose census is closed) is no yardstick of the other spells on it
                const auto best = [&](const Snapshot& sn) { float b = -1.0f; for (const auto& c : Generate(sn, g, t).actions) if (c.family == Family::CastOffense && c.form != 0x1C789 && c.target == 0x3B500) b = (std::max)(b, c.f.bestDamage); return b; };
                Snapshot y = s;
                for (auto& e : y.book.entries) if (e.form == 0x1C789) { e.measured = true; e.damage = 5000.0f; }
                const float with = best(y);
                for (auto& e : y.book.entries) if (e.form == 0x1C789) e.areaUnits = 590.0f;   // the foe at 600 is in the old 15 % ring
                const float ring = best(y);
                for (auto& e : y.book.entries) if (e.form == 0x1C789) e.areaUnits = 700.0f;
                y.allies[1].x = -300.0f; y.allies[1].y = 0.0f;
                const float closed = best(y);
                y = s; for (auto& e : y.book.entries) if (e.form == 0x1C789) e.drop = Prune::Drop::SelfBlast;
                const float without = best(y);
                Check(with > without && without >= 0.0f, "M4 F6: an open blast in reach is a yardstick (the rows below can fail)");
                Check(ring == without, "M4 F6: a foe in the 15 percent ring past the radius is not");
                Check(closed == without, "M4 F6: nor with its census closed");
            }
            {   // F7: a blast that leaves a hazard is guarded for bystanders with a walking distance
                Snapshot z = s; z.areaPicture = AreaPicture::Ready;
                z.areaActors = { person(-(700.0f + Estimate::kFireBodyPad + kAreaGuard.wallMargin - 1.0f), 0.0f) };
                Check(score(find(z)) > 0.0f, "M4 F7: that far off is clear of a blast that leaves nothing");
                for (auto& e : z.book.entries) if (e.form == 0x1C789) e.leavesHazard = true;
                Check(score(find(z)) == 0.0f, "M4 F7: ... and not of one that leaves a hazard");
            }
            // F3, F4, F5: the pure halves of the road
            Check(Prune::BlastGoes(true, true) && !Prune::BlastGoes(false, true), "M4 F5: a picked blast goes out on the claim road only");
            Check(!Prune::BlastGoes(true, false), "M4 F5: ... and only with bCastSelf on");
            Check(Prune::BlastHoldsCastChannel(true, true, false) && !Prune::BlastHoldsCastChannel(false, true, false) && !Prune::BlastHoldsCastChannel(true, false, false) &&
                      !Prune::BlastHoldsCastChannel(true, true, true), "M4 F3: a deferred, switched-off or never-fired blast holds no cast channel");
            Check(Prune::BlastServed(true, true) && !Prune::BlastServed(false, true) && !Prune::BlastServed(true, false), "M4 F4: a blast no Harbinger row can serve is not offered");
            {   // MFO-B872 11: the ch.25 guard claim's bits (apmf/CastGuardBits.h)
                namespace G = MFO::CastGuardBits;
                G::In in; in.abi = 48; in.lineOfFire = true; in.selfBlastServed = true;
                constexpr std::uint32_t kBase = G::kLineOfFire | G::kBystanders;
                Check(G::Want(in) == kBase, "B872 11: no blast claim stands: today's bits");
                in.selfBlast = true;
                Check(G::Want(in) == (kBase | G::kSelfBlastParty), "B872 11: a standing IAUS blast asks the party hold");
                in.summonsBlock = true;
                Check(G::Want(in) == (kBase | G::kSelfBlast), "B872 11: bAreaSummonsBlock adds the summons bit");
                in.channelBound = true;
                Check(G::Want(in) == (kBase | G::kSelfBlast | G::kChannel), "B872 11: one claim carries every bit");
                G::In off = in; off.lineOfFire = false;
                Check(G::Want(off) == G::kChannel && !G::AsksServe(off), "B872 11: bFriendlyFireHold off: no hold, no dry run");
                G::In uns = in; uns.selfBlastServed = false;
                Check(G::Want(uns) == (kBase | G::kChannel), "B872 11: not served (an older Harbinger at the same ABI): today's bits, nothing repointed with them");
                G::In old = in; old.abi = 34;
                Check(G::Want(old) == (kBase | G::kChannel) && !G::AsksServe(old), "B872 11: no CanServe (ABI < 35): today's bits");
                old.abi = 31;
                Check(G::Want(old) == (G::kLineOfFire | G::kChannel), "B872 11: ABI < 32: LineOfFire alone, as before");
                G::In ref = in; ref.refused = G::Strike(G::Want(in));
                Check(ref.refused == G::kSelfBlast && G::Want(ref) == (kBase | G::kChannel), "B872 11: a refusal strikes the self blast bits alone, never LineOfFire");
                Check(G::Strike(kBase | G::kChannel) == kBase && G::Strike(G::kChannel) == G::kChannel, "B872 11: the old strikes are unchanged");
                ref.refused = G::kSelfBlastParty;
                Check((G::Want(ref) & G::kSelfBlast) == 0, "B872 11: never the summons bit alone");
                Check(G::BlastStands(true, RankOf(1), true) && G::BlastStands(true, RankOf(4000000), true), "B872 11: an IAUS lock with a live claim stands");
                Check(!G::BlastStands(true, 0, true) && !G::BlastStands(true, 254, true), "B872 11: a gambit drives the hand: no hold");
                Check(!G::BlastStands(true, std::numeric_limits<int>::max(), true) && !G::BlastStands(true, -1, true), "B872 11: an unranked lock is no IAUS pick");
                Check(!G::BlastStands(true, RankOf(1), false) && !G::BlastStands(false, RankOf(1), true), "B872 11: the claim ended, or another spell: no hold");
            }
            // a self area that harms nobody (Harmony: control, no hostile effect) keeps no pad
            { SpellEntry h; h.selfDelivery = true; h.nature = Prune::Nature::Control; h.areaUnits = 700.0f; Check(AreaAllyPad(h) == 0.0f, "M4 F1: Harmony has no ally pad");
              h.hostileArea = true; Check(AreaAllyPad(h) > kAreaGuard.safetyMargin, "M4 F1: Mass Paralysis has");
              h.selfDelivery = false; Check(AreaAllyPad(h) == Estimate::kFireBodyPad, "M4 F1: an aimed area's pad is unchanged"); }
            Snapshot pl = s; pl.allies[0].x = -300.0f; pl.allies[0].y = 0.0f; pl.allies[0].dist = 300.0f;   // the player stands beside him
            Check(!find(pl).f.splashSafe && score(find(pl)) == 0.0f, "M4: the player in the blast closes it too");
            // THE BYSTANDERS (townsfolk, guards ...): radius + body + margin, centred on HIM, not on the foe
            Snapshot b = s; b.areaPicture = AreaPicture::Ready;
            const float edge = 700.0f + Estimate::kFireBodyPad + kAreaGuard.safetyMargin;
            Check(kAreaGuard.safetyMargin > 0.0f && Estimate::kFireBodyPad > 0.0f, "M4: the cast moment's margin and the body term are positive (a body past the nominal radius is hit; mutation: margin 0)");
            b.areaActors = { person(-(edge - 1.0f), 0.0f) };
            const Candidate by = find(b);
            Check(!by.f.areaGuardOk && score(by) == 0.0f && by.f.hasArea, "M4: a bystander just inside radius + body + margin of HIM closes the blast (the spell stays a candidate)");
            b.areaActors = { person(-(edge + 1.0f), 0.0f) };
            Check(find(b).f.areaGuardOk && score(find(b)) > 0.0f, "M4: one unit past it is clear");
            b.areaActors = { person(600.0f, edge + 600.0f) };   // right beside the FOE but far from him: the centre is HIM
            Check(find(b).f.areaGuardOk, "M4: a bystander beside the foe and far from him is not in a blast centred on him");
            b.areaActors.clear(); b.areaPicture = AreaPicture::NotReady;
            Check(score(find(b)) == 0.0f, "M4: an unreadable picture closes the blast");
            // WHAT THE GAME KEEPS OUT NOW: only the hazard arm (MFO-B872). The area arm is the lab's exclusion alone.
            Check(Prune::IsSelfHazardBlock(true, false, true), "M4: a self hazard whose spell is hostile (Blizzard, a circle) stays out of the game's book");
            Check(!Prune::IsSelfHazardBlock(true, false, false) && !Prune::IsSelfHazardBlock(true, true, true) && !Prune::IsSelfHazardBlock(false, false, true),
                  "M4: a plain hostile area (Frost Nova), a concentration self spell and an aimed spell are not it");
            Check(Prune::IsSelfBlastPlacement(true, false, true, true, false) && !Prune::IsSelfHazardBlock(true, false, false),
                  "M4: the LAB's rule (IsSelfBlastPlacement) still holds Frost Nova out while the game's does not (plan section 7)");
            { Prune::PlacementIn p; p.selfBlast = Prune::IsSelfHazardBlock(true, false, false); Check(!Prune::IsPlacement(p), "M4: the game's placement rule keeps Frost Nova (no Drop)"); }
            { Prune::PlacementIn p; p.selfBlast = Prune::IsSelfHazardBlock(true, false, true); Check(Prune::IsPlacement(p), "M4: ... and drops the hazard"); }
        }
        // 4. The line of fire.
        {
            Combatant caster = Actor("Mage", 1, 100, 100, 0, 0), target = Actor("Foe", 2, 100, 100, 600, 0);
            const auto at = [&](float x, float y) { return Actor("Ally", 3, 100, 100, x, y); };
            Check(Estimate::InLineOfFire(caster, target, at(300, 70), 0.0f), "line of fire: an ally 70 units off the middle of the line is in it");
            Check(!Estimate::InLineOfFire(caster, target, at(300, 90), 0.0f), "line of fire: 90 units off the line is clear (corridor 80)");
            Check(!Estimate::InLineOfFire(caster, target, at(-300, 0), 0.0f) && !Estimate::InLineOfFire(caster, target, at(900, 0), 0.0f), "line of fire: behind the caster or past the target is not in the line");
            Check(!Estimate::InLineOfFire(caster, target, at(600, 100), 0.0f) && Estimate::InLineOfFire(caster, target, at(600, 100), 50.0f) && !Estimate::InLineOfFire(caster, target, at(600, 120), 50.0f),
                  "line of fire: a blast reaches a body area + 64 from the target (50 -> 114)");
            Snapshot s = MageFight();   // the player stands at (300, 0): on the line to the foe at (600, 0)
            Generated gen = Generate(s, g, t);
            const Candidate* bolt = nullptr;
            for (const auto& c : gen.actions) if (c.form == 0x12FCD && c.target == 0x3B500) bolt = &c;
            Check(bolt && !bolt->f.splashSafe && ScoreOne(*bolt, Mind{}, Profile{}, t, 3, 0.0f, nullptr) == 0.0f,
                  "line of fire: Firebolt at the foe with the player in the line is vetoed (splash_safe gate, no area needed)");
            bool noted = false;
            for (const auto& pr : gen.fireBlocked) if (pr.first == 0x12FCD && pr.second == 0x3B500) noted = true;
            Check(noted, "line of fire: the refused (spell, foe) pair is reported for the refusal memory");
            s.allies[0].y = 300.0f; s.allies[0].dist = std::sqrt(300.0f * 300.0f + 300.0f * 300.0f);   // the player steps off the line
            s.allies[1].x = 0.0f; s.allies[1].y = 300.0f;
            gen = Generate(s, g, t);
            bolt = nullptr;
            for (const auto& c : gen.actions) if (c.form == 0x12FCD && c.target == 0x3B500) bolt = &c;
            Check(bolt && bolt->f.splashSafe && ScoreOne(*bolt, Mind{}, Profile{}, t, 3, 0.0f, nullptr) > 0.0f, "line of fire: with the party off the line the same cast is a candidate again");
        }
        // 5. Heal safety: no concentration / touch heal for a recipient a foe can hurt who would not survive, while an aimed heal is available.
        {
            Snapshot s = MageFight();
            s.allies[1].hp = 15.0f;   // Lydia (250, 250), 15%
            for (auto& f : s.foes) { f.hit = 50.0f; f.hitsPerSec = 1.0f; }
            s.foes[1].x = 330.0f; s.foes[1].y = 250.0f; s.foes[1].targetId = s.allies[1].id;   // a melee foe on her
            SpellEntry conc = Spell("Channel Heal", 0x66002001, Prune::Nature::Heal, 10, 1000); conc.concentration = true; conc.measured = true; conc.heal = 10.0f;
            s.book.entries.push_back(conc);
            const auto has = [&](const Generated& gn, std::uint32_t form, std::uint32_t tgt) {
                for (const auto& c : gn.actions) if (c.form == form && c.target == tgt) return true;
                return false;
            };
            Generated gn = Generate(s, g, t);
            Check(!has(gn, 0x66002001, s.allies[1].id) && has(gn, 0x12FD2, s.allies[1].id) && gn.healRefused,
                  "heal safety: the concentration heal on Lydia is refused (a foe on her, she would not survive) and the aimed Heal Other stays");
            // no aimed heal to fall back to: the channelled heal stays (the close-spell rule's shape)
            Snapshot only = s;
            for (auto& e : only.book.entries) if (e.form == 0x12FD2 || e.form == 0x12FCC) e.drop = Prune::Drop::Placement;
            Check(has(Generate(only, g, t), 0x66002001, s.allies[1].id), "heal safety: with no fire-and-forget heal in the book the concentration heal is kept");
            // the HEALER exposed (a melee foe on him, he would not survive): the channel on a calm Lydia is refused too; his own self-delivery Healing counts for HIM
            Snapshot hx = s;
            hx.foes[1].targetId = hx.allies[1].id; hx.foes[1].x = 1500.0f;   // off Lydia
            hx.foes[2].x = 60.0f; hx.foes[2].y = 0.0f; hx.foes[2].targetId = hx.self.id; hx.self.hp = 15.0f;
            for (auto& a : hx.allies) a.hp = a.hpMax;
            hx.allies[1].hp = 50.0f;   // hurt, not exposed
            Generated gx = Generate(hx, g, t);
            Check(!has(gx, 0x66002001, s.allies[1].id) && has(gx, 0x12FD2, s.allies[1].id), "heal safety: the healer is in a foe's reach and would not survive: the channel on a calm ally is refused, the aimed heal stays");
            Check(!has(gx, 0x66002001, 0) && has(gx, 0x12FCC, 0), "heal safety: for his own heal the self-delivery fire-and-forget Healing is the fallback (the channel is refused)");
            // she is not threatened: kept
            Snapshot calm = s; calm.foes[1].targetId = 0; calm.foes[1].x = 1500.0f;
            Check(has(Generate(calm, g, t), 0x66002001, s.allies[1].id), "heal safety: no foe can hurt her = the concentration heal is a candidate");
        }
        // 6. The occluded approach is keyed on the foe he is ON.
        {
            Snapshot s = MageFight();
            s.drawn = PostureKind::Bow;
            for (auto& f : s.foes) f.sight = Sight::Visible;
            s.currentTargetId = 0x3B500;
            const float bow = t.bowWeaponRange;
            Check(Reposition::SightHeld(s, bow), "approach: the pinned foe visible = sight held");
            s.foes[0].sight = Sight::Occluded;
            Check(!Reposition::SightHeld(s, bow) && Reposition::PinnedFoe(s, bow) && Reposition::PinnedFoe(s, bow)->id == 0x3B500,
                  "approach: the pinned foe occluded while another foe is visible = sight NOT held (the approach files for it)");
            s.currentTargetId = 0;
            Check(Reposition::SightHeld(s, bow), "approach: no pinned foe, a visible foe inside the bow's reach = sight held");
            for (auto& f : s.foes) f.dist = 5000.0f;
            Check(!Reposition::SightHeld(s, bow), "approach: no pinned foe, every visible foe past the bow's reach = sight NOT held");
            s.drawn = PostureKind::None;
            Check(Reposition::SightHeld(s, bow), "approach: a caster keeps the old reading (any visible foe holds sight)");
        }
    }

    void SchoolAffinityRows() {
        namespace CC = MFO::Iaus::ClassCurves;
        std::printf("\n=== school affinity ===\n");
        const Tuning& t = DefaultTuning();
        const Foe foe{ "Bandit", 0x0003DF30, 600.0f, 1.0f, 1.0f, false, false, false, true, false, false, 0.0f, 0.0f, 0.0f };
        auto spell = [&](int a_school) {
            Candidate c = Offense("Spell", 0x00012FCD0u + static_cast<std::uint32_t>(a_school), RoleTag::Fire, 30, 3000, foe, 0.0f, 100.0f, 100.0f);
            c.school = static_cast<std::int8_t>(a_school);
            return c;
        };
        const Mind m{};
        const Profile none;
        float base[5];
        bool flat = true;
        for (int s = 0; s < 5; ++s) base[s] = ScoreOne(spell(s), m, none, t, 3, 0.0f, nullptr);
        // SHIPPED (marth's School Circle save 2026-11-12, a fixed design input): a row with no home school and the Arch-Mage are flat;
        // a home-school row carries floor 0.35, sharpness 1.5, mastered bump 0.15, scores its own school unchanged and every other lower.
        bool shaped = true; int homes = 0;
        for (std::size_t i = 0; i < CC::kRows; ++i) {
            const CC::Scalars& sc = CC::Defaults()[i].scalars; const Profile& pi = CC::ProfileFor(static_cast<std::uint8_t>(i));
            if (sc.schoolPeak < 0 || sc.schoolAny) { for (int s = 0; s < 5; ++s) flat = flat && ScoreOne(spell(s), m, pi, t, 3, 0.0f, nullptr) == base[s]; continue; }
            ++homes; shaped = shaped && sc.schoolFloor == 0.35f && sc.schoolShape == 1.5f && sc.schoolMasteredBump == 0.15f;
            for (int s = 0; s < 5; ++s) { const float v = ScoreOne(spell(s), m, pi, t, 3, 0.0f, nullptr); shaped = shaped && (s == sc.schoolPeak ? v == base[s] : (v < base[s] && v > 0.0f)); }
        }
        Check(flat && base[0] > 0.0f, "school affinity: every shipped row with no home school (and the Arch-Mage) scores every school bit-identically to the default Profile");
        Check(shaped && homes == 14, "school affinity: the 14 home-school rows ship marth's fixed shape (floor 0.35, sharpness 1.5, bump 0.15): home school unchanged, every other school lower, none vetoed");
        Candidate noSchool = spell(0); noSchool.school = -1;
        Check(ScoreOne(noSchool, m, none, t, 3, 0.0f, nullptr) == base[0], "school affinity: no school scores as before");
        CC::Row r;   // a Destruction caster
        CC::SetScalar(r, "schoolPeak", 0.0f); CC::SetScalar(r, "schoolFloor", 0.4f);
        Check(!(CC::SetScalar(r, "schoolPeak", 9.0f) && r.scalars.schoolPeak >= 0), "school affinity: an out-of-range peak means none");
        CC::SetScalar(r, "schoolPeak", 0.0f);
        const Profile pr = CC::Build(r);
        float w[5];
        for (int s = 0; s < 5; ++s) w[s] = pr.school[static_cast<std::size_t>(s)];
        Check(w[0] == 1.0f && w[1] == w[4] && w[2] == w[3] && w[1] > w[2] && w[2] >= 0.4f && w[1] < 1.0f, "school affinity: wave peaks at his school, is symmetric around the circle, falls to the far side, never below the floor");
        Check(ScoreOne(spell(0), m, pr, t, 3, 0.0f, nullptr) == base[0], "school affinity: his own school scores unchanged");
        Check(ScoreOne(spell(2), m, pr, t, 3, 0.0f, nullptr) < base[2] && ScoreOne(spell(2), m, pr, t, 3, 0.0f, nullptr) > 0.0f, "school affinity: a far school is weighted down, never vetoed");
        Check(ScoreOne(spell(1), m, pr, t, 3, 0.0f, nullptr) > ScoreOne(spell(2), m, pr, t, 3, 0.0f, nullptr) * (base[1] / base[2]) , "school affinity: a near school keeps more than a far one");
        Check(ScoreOne(spell(2), m, none, t, 3, 0.0f, nullptr) == base[2] && ScoreOne(spell(2), m, CC::ProfileFor(0), t, 3, 0.0f, nullptr) == base[2], "school affinity: ...and only that class's Profile");
        CC::Row sharp = r; CC::SetScalar(sharp, "schoolShape", 3.0f);
        Check(CC::Build(sharp).school[1] < w[1] && CC::Build(sharp).school[1] >= 0.4f, "school affinity: a higher shape narrows the peak");
        CC::Row flatRow = r; CC::SetScalar(flatRow, "schoolFloor", 1.0f);
        bool allOne = true; for (float x : CC::Build(flatRow).school) allOne = allOne && x == 1.0f;
        Check(allOne, "school affinity: floor 1.0 is exactly flat whatever the peak");
        Check(!CC::SetScalar(r, "schoolNope", 1.0f), "school affinity: a bad scalar name is refused");
        CC::Row ext; CC::SetScalar(ext, "schoolPeak", 0.0f); CC::SetScalar(ext, "schoolFloor", 0.0f); CC::SetScalar(ext, "schoolShape", 500.0f);
        bool pos = true; for (float x : CC::Build(ext).school) pos = pos && x > 0.0f;
        Check(pos && ScoreOne(spell(2), m, CC::Build(ext), t, 3, 0.0f, nullptr) > 0.0f, "school affinity: floor 0 + a huge shape never reaches weight 0 (never a veto)");
        Candidate none1 = spell(0); none1.school = -1;
        Check(ScoreOne(none1, m, pr, t, 3, 0.0f, nullptr) == base[0], "school affinity: a no-school candidate is unaffected by a peaked Profile");
        CC::Row nf; CC::SetScalar(nf, "schoolPeak", std::numeric_limits<float>::quiet_NaN());
        Check(nf.scalars.schoolPeak == -1, "school affinity: a non-finite peak means none");
        // Arch-Mage: any school (a fixed rule), flat even with a floor set on a copy of its row
        CC::Row am = CC::Defaults()[CC::kArchMage];
        CC::SetScalar(am, "schoolFloor", 0.3f);
        bool amFlat = am.scalars.schoolAny; for (float x : CC::Build(am).school) amFlat = amFlat && x == 1.0f;
        Check(amFlat && CC::Defaults()[CC::kArchMage].scalars.schoolAny && !CC::Defaults()[8].scalars.schoolAny, "school affinity: Arch-Mage is flat 1.0 over every school (fixed rule), other rows are not");
        // mastered bump: shipped 0 = no bump; a set bump lands at the mastered class's peak, summed, and the score clamps at the peak weight
        ClassGate g0; CC::ApplyMastered((1ull << 8) | (1ull << 10), g0);
        bool ship = g0.schoolBump[kDestruction] == 0.15f && g0.schoolBump[kRestoration] == 0.15f && g0.schoolBump[kAlteration] == 0.0f && g0.schoolBump[kIllusion] == 0.0f && g0.schoolBump[kConjuration] == 0.0f;
        ClassGate gn; CC::ApplyMastered(1ull | (1ull << 2) | (1ull << CC::kArchMage), gn); for (float x : gn.schoolBump) ship = ship && x == 0.0f;
        Check(ship, "school affinity: a mastered home-school class ships a 0.15 bump at its own school only; a mastered class with no home school gives none");
        CC::Table tab = CC::Defaults();
        CC::SetScalar(tab[8], "schoolMasteredBump", 0.15f);    // Evoker: Destruction
        CC::SetScalar(tab[10], "schoolMasteredBump", 0.10f);   // Healer: Restoration
        CC::SetScalar(tab[0], "schoolMasteredBump", 0.50f);    // Melee: no peak -> nothing
        ClassGate gb; CC::ApplyMastered(tab, (1ull << 8) | (1ull << 10) | 1ull, gb);
        Check(gb.schoolBump[kDestruction] == 0.15f && gb.schoolBump[kRestoration] == 0.10f && gb.schoolBump[kAlteration] == 0.0f, "school affinity: each mastered casting class bumps its own peak school only");
        Candidate far = spell(kRestoration); far.schoolBump = gb.schoolBump[kRestoration];
        const float bumped = ScoreOne(far, m, pr, t, 3, 0.0f, nullptr), unb = ScoreOne(spell(kRestoration), m, pr, t, 3, 0.0f, nullptr);
        Check(bumped > unb && bumped <= base[2], "school affinity: a mastered bump raises the far school but never past the peak weight");
        Candidate huge = spell(kRestoration); huge.schoolBump = 5.0f;
        Check(ScoreOne(huge, m, pr, t, 3, 0.0f, nullptr) == base[2], "school affinity: the bump clamps at the peak weight 1.0");
    }

}

// ── feat/buff-potions (ClickUp 1dfcuabd18f): the DrinkBuff family on a hand-built kit. The VALUES scored are labelled placeholders (not searched); what is
// pinned is the SHAPE: which kind is offered when, and that a follower with no buff potion generates exactly what he did before. ──────────────────────────
namespace {
    Snapshot BuffFight(BuffKind a_kind, float a_mag = 50.0f, float a_dur = 60.0f, int a_av = -1) {
        Snapshot s;
        s.self = Actor("Knight", 0x14F00, 180, 200, 0, 0);
        s.self.sp = 100; s.self.spMax = 100; s.self.mp = 100; s.self.mpMax = 100;
        s.playerId = 0x14;
        Combatant foe = Actor("Mage", 0x3B600, 100, 100, 400, 0);
        foe.targetId = s.self.id; foe.caster = true; foe.incomingAv = Prune::kAvResistFire;
        s.foes.push_back(foe);
        s.drawn = PostureKind::Melee;
        s.hasBook = true;
        PotionBuff& b = s.book.kit.buff[static_cast<std::size_t>(a_kind)];
        b.form = 0x3EAE9; b.count = 1; b.magnitude = a_mag; b.duration = a_dur; b.av = a_av; b.name = "Potion";
        if (a_kind == BuffKind::FortifySkill && SkillLineOf(a_av) >= 0) s.book.kit.skillBuff[static_cast<std::size_t>(SkillLineOf(a_av))] = b;   // review N2: the per-line record the drink side reads
        return s;
    }
    // The score of the first DrinkBuff candidate of that kind, -1 when none is generated.
    float BuffScore(const Snapshot& a_s, BuffKind a_kind, ClassGate a_gate = ClassGate{}) {
        const Tuning& t = DefaultTuning();
        const Generated g = Generate(a_s, a_gate, t);
        for (const auto& c : g.actions)
            if (c.family == Family::DrinkBuff && c.f.buffKind == static_cast<std::uint8_t>(a_kind))
                return ScoreOne(c, Mind{}, Profile{}, t, 3, 0.0f, nullptr);
        return -1.0f;
    }
}

static void BuffPotions() {
    std::printf("\n=== 14. Buff potions (feat/buff-potions): the DrinkBuff family, placeholder values ===\n");
    const Tuning& t = DefaultTuning();
    {
        Snapshot s = BuffFight(BuffKind::ResistFire);
        const float on = BuffScore(s, BuffKind::ResistFire);
        std::printf("   resist fire vs a fire mage on him: %.3f (act floor %.2f)\n", on, t.actFloor);
        Check(on > t.actFloor, "a resist potion scores above the act floor against a foe whose spell is that element");
        s.foes[0].incomingAv = Prune::kAvResistFrost;
        Check(BuffScore(s, BuffKind::ResistFire) <= 0.0f, "...and not against a frost mage (buff_threat vetoes)");
        s.foes[0].incomingAv = -1; s.foes[0].caster = false;
        Check(BuffScore(s, BuffKind::ResistFire) <= 0.0f, "...and not against a plain brawler");
        s.foes[0].caster = true; s.foes[0].incomingAv = Prune::kAvResistFrost;
        s.book.kit.buff[static_cast<std::size_t>(BuffKind::ResistMagic)] = s.book.kit.buff[static_cast<std::size_t>(BuffKind::ResistFire)];
        Check(BuffScore(s, BuffKind::ResistMagic) > t.actFloor, "resist magic answers any caster, whatever its element");
        s = BuffFight(BuffKind::ResistFire);
        s.book.kit.buff[static_cast<std::size_t>(BuffKind::ResistFire)].active = true;
        Check(BuffScore(s, BuffKind::ResistFire) <= 0.0f, "a kind already live on him is not offered again (already_active)");
        s = BuffFight(BuffKind::ResistFire);
        s.book.kit.buff[static_cast<std::size_t>(BuffKind::ResistFire)].count = 0;
        Check(BuffScore(s, BuffKind::ResistFire) < 0.0f, "no stock, no candidate (P2)");
    }
    {
        Snapshot s = BuffFight(BuffKind::FortifyHealth);
        s.combatSec = 0.0f;
        const float open = BuffScore(s, BuffKind::FortifyHealth);
        s.combatSec = 12.0f;
        Check(open > t.actFloor, "a fortify is offered at the start of the fight");
        Check(BuffScore(s, BuffKind::FortifyHealth) <= 0.0f, "...and not twelve seconds in (fight_start is an opener only)");
        s = BuffFight(BuffKind::FortifyMagicka);
        Check(BuffScore(s, BuffKind::FortifyMagicka) < 0.0f, "fortify magicka is not offered to a follower who casts nothing");
        s = BuffFight(BuffKind::FortifySkill, 20.0f, 60.0f, 8);
        Check(BuffScore(s, BuffKind::FortifySkill) < 0.0f, "fortify archery is not offered with a melee weapon drawn");
        s.drawn = PostureKind::Bow;
        Check(BuffScore(s, BuffKind::FortifySkill) > t.actFloor, "...and is with a bow drawn");
        Check(BaseSkillAv(149) == 20 && BaseSkillAv(137) == 8 && BaseSkillAv(98) == 8 && BaseSkillAv(11) == 11 && BaseSkillAv(152) == 23 && BaseSkillAv(24) == -1 &&
              BaseSkillAv(153) == -1, "a PowerModifier / *Modifier skill actor value maps to its base skill (Destruction 149 -> 20, Marksman 137 -> 8, 98 -> 8)");
        s = BuffFight(BuffKind::FortifySkill, 20.0f, 60.0f, BaseSkillAv(149));
        s.book.entries.push_back(SpellEntry{});   // a Destruction spell he casts
        s.book.entries.back().drop = Prune::Drop::Keep; s.book.entries.back().school = kDestruction;
        s.drawn = PostureKind::None;
        Check(BuffScore(s, BuffKind::FortifySkill) > t.actFloor, "a fortify-Destruction potion (the PowerModifier value) is offered to a Destruction caster");
        s = BuffFight(BuffKind::FortifyHealth);
        s.foes[0].level = 3;
        Check(BuffScore(s, BuffKind::FortifyHealth) < 0.0f, "no fortify against a foe far below him (mudcrab)");
        s = BuffFight(BuffKind::FortifySkill, 20.0f, 60.0f, 10);
        Check(BuffScore(s, BuffKind::FortifySkill) < 0.0f, "fortify smithing is never a combat candidate");
    }
    {
        Snapshot s = BuffFight(BuffKind::RegenHealth);
        s.self.hp = s.self.hpMax;
        Check(BuffScore(s, BuffKind::RegenHealth) <= 0.0f, "regen health at full health scores nothing (need is vetoed at full)");
        s.self.hp = 30;
        Check(BuffScore(s, BuffKind::RegenHealth) > 0.0f, "...and scores when he is hurt");
        const float low = BuffScore(s, BuffKind::RegenHealth);
        s.self.hp = 80;
        Check(BuffScore(s, BuffKind::RegenHealth) < low, "...more the lower his health");
    }
    {
        Snapshot s = BuffFight(BuffKind::Invisibility);
        Check(BuffScore(s, BuffKind::Invisibility) < 0.0f, "invisibility is not offered without stealth intent");
        s.selfSneaking = true;
        Check(BuffScore(s, BuffKind::Invisibility) > t.actFloor, "...and is while he sneaks");
        s.selfSneaking = false;
        ClassGate g; g.sneakClass = true;
        Check(BuffScore(s, BuffKind::Invisibility, g) < 0.0f, "...but a sneak class alone, not sneaking, does not drink it (never in open melee)");
    }
    {
        Snapshot s = BuffFight(BuffKind::WaterBreathing);
        Check(BuffScore(s, BuffKind::WaterBreathing) < 0.0f, "water breathing is catalogued, never a candidate");
        s = BuffFight(BuffKind::CurePoison);
        Check(BuffScore(s, BuffKind::CurePoison) < 0.0f, "a cure is catalogued, never a candidate");
    }
    {
        // Bit-identical for a follower who carries no buff potion: the family adds no candidate and no term to anything else.
        Snapshot with = BuffFight(BuffKind::ResistFire);
        with.book.kit.buff[static_cast<std::size_t>(BuffKind::ResistFire)] = PotionBuff{};
        const Generated g = Generate(with, ClassGate{}, t);
        Check(CountFam(g, Family::DrinkBuff) == 0, "no buff potion carried: no DrinkBuff candidate at all");
        Check(Name(Family::DrinkBuff) == "drink_buff" && Name(Cons::BuffThreat) == "buff_threat" && Name(Cons::BuffStealth) == "buff_stealth", "the new names");
        Check(static_cast<std::size_t>(Family::DrinkBuff) == static_cast<std::size_t>(Family::Step) + 1 &&
              static_cast<std::size_t>(Cons::BuffThreat) == static_cast<std::size_t>(Cons::BoostGuardLine) + 1, "the new family and considerations are APPENDED");
    }
    {
        // The pure kind rules the catalog and the runtime fallback share.
        BuffKind k = BuffKind::kCount;
        Check(BuffFromName("resist_fire", k) && k == BuffKind::ResistFire && BuffName(BuffKind::FortifySkill) == "fortify_skill", "kind names round-trip");
        Check(!BuffFromName("nope", k), "an unknown kind is refused (a newer patcher)");
        Check(SkillGroupOf(8) == SkillGroup::Ranged && SkillGroupOf(6) == SkillGroup::Melee && SkillGroupOf(20) == SkillGroup::Magic &&
              SkillGroupOf(15) == SkillGroup::Stealth && SkillGroupOf(10) == SkillGroup::Other && SkillSchoolOf(20) == kDestruction &&
              SkillSchoolOf(19) == kConjuration && SkillSchoolOf(8) == -1, "skill groups and schools");
    }
    {
        // BUFF TYPES (feat/buff-stock fix round, marth 2026-11-30: "above 3 of one type unlocks that type, useful types are looted and bought"; "Aiming for
        // 10-20 loosely, they'll always loot them if available, only buy them if under 10"; his pick "Fight buffs useful to his class"). WorthTable
        // "BUFF TYPES" rows (rulings), ConsumableWorth.h BuffTypeUnlocked / BuffLootAim, PotionBuff.h BuffUseful / BuffTypeStock, Snapshot.h BuffTypeOpen.
        const WorthTable& w = t.worth;
        Check(w.buffTypeReserve == 3.0f && w.buffTypeBuyBelow == 10.0f && w.buffTypeAim == 20.0f && w.buffTypeRule == 1.0f, "buff types: marth's numbers ship (reserve 3, buy under 10, aim 20, rule on)");
        bool under = true, over = true;
        for (int n = 0; n <= 3; ++n) under = under && !BuffTypeUnlocked(n, w);
        for (int n = 4; n <= 60; ++n) over = over && BuffTypeUnlocked(n, w);
        Check(under && over, "buff types: 3 or fewer of a type = today's rule (the reserve), 4 or more unlocks it");
        WorthTable off = w; off.buffTypeRule = 0.0f;
        Check(!BuffTypeUnlocked(60, off) && BuffLootAim(off) == 0 && BuffLootAim(w) == 20, "buff types: the rule off unlocks nothing and keeps no loot aim; on, the loot aim is 20");
        WorthTable frac = w; frac.buffTypeReserve = 3.5f;
        Check(!BuffTypeUnlocked(3, frac) && BuffTypeUnlocked(4, frac), "buff types: a fractional reserve acts as the whole count above it");
        std::string why;
        Check(!SetWorthKnob(off, "buffTypeReserve", -1.0f, &why) && !SetWorthKnob(off, "buffTypeRule", 1.5f) && SetWorthKnob(off, "buffTypeAim", 30.0f) && off.buffTypeAim == 30.0f &&
              SetWorthKnob(off, "buffTypeBuyBelow", 12.0f) && off.buffTypeBuyBelow == 12.0f, "buff types: the rows are potions.txt knobs (worth.buffType*) with their ranges");

        // The per-type count: each potion once per type, FortifySkill per skill line (vanilla's PowerModifier av maps to the base line).
        BuffTypeStock st;
        st.Note(std::vector<PotionFx>{ { BuffKind::ResistFire, 50, 60, -1 }, { BuffKind::ResistFire, 20, 60, -1 }, { BuffKind::FortifyHealth, 20, 60, -1 } }, 2);
        st.Note(std::vector<PotionFx>{ { BuffKind::FortifySkill, 20, 60, 10 } }, 12);          // fortify smithing
        st.Note(std::vector<PotionFx>{ { BuffKind::FortifySkill, 20, 60, 6 + 129 } }, 2);      // fortify one-handed, as vanilla names it
        Check(st.Of(BuffKind::ResistFire, -1) == 2 && st.Of(BuffKind::FortifyHealth, -1) == 2, "buff types: a mixed potion counts once under each type it holds");
        Check(st.Of(BuffKind::FortifySkill, 10) == 12 && st.Of(BuffKind::FortifySkill, 6) == 2 && st.Of(BuffKind::FortifySkill, 135) == 2 && st.Of(BuffKind::FortifySkill, -1) == 0,
              "buff types: FortifySkill is a type per skill line (12 smithing do not make one-handed 12)");

        // REVIEW F1 pin: what counts is a type USEFUL TO HIS CLASS (PotionBuff.h BuffUseful, the ONE judgement both sides call).
        BuffRoles knight; knight.melee = true;
        BuffRoles thief = knight; thief.sneaks = true;
        BuffRoles mage; mage.caster = true;
        bool crafting = true;
        for (int av : { 10, 16, 17, 23 }) crafting = crafting && !BuffUseful(BuffKind::FortifySkill, av, thief) && !BuffUseful(BuffKind::FortifySkill, av, mage);
        Check(crafting, "buff types: fortify smithing / alchemy / speech / enchanting are useful to no class");
        Check(!BuffUseful(BuffKind::FortifySkill, 13, thief) && !BuffUseful(BuffKind::FortifySkill, 14, thief), "buff types: pickpocket and lockpicking are useful to no class, a sneak class included");
        Check(BuffUseful(BuffKind::FortifySkill, 15, thief) && !BuffUseful(BuffKind::FortifySkill, 15, knight), "buff types: fortify sneak counts only for a class that sneaks");
        Check(!BuffUseful(BuffKind::FortifyMagicka, -1, knight) && BuffUseful(BuffKind::FortifyMagicka, -1, mage) && !BuffUseful(BuffKind::FortifyStamina, -1, mage) &&
              BuffUseful(BuffKind::ResistFire, -1, mage) && !BuffUseful(BuffKind::WaterBreathing, -1, thief) && !BuffUseful(BuffKind::CurePoison, -1, thief) &&
              BuffUseful(BuffKind::Invisibility, -1, thief) && !BuffUseful(BuffKind::Invisibility, -1, knight), "buff types: a kind his class cannot use is skipped (fortify magicka on a non-caster ...)");
        Kit k; k.buffTypes.kind[static_cast<std::size_t>(BuffKind::FortifyMagicka)] = 10;
        ClassGate noCast; noCast.treeOn = true; noCast.resolved = true; noCast.spellsOnClass = false;
        BuffRoles anyLoadout; anyLoadout.melee = anyLoadout.ranged = anyLoadout.caster = true;
        Check(!BuffTypeOpen(k, BuffKind::FortifyMagicka, -1, BuffRolesFor(noCast, anyLoadout), w) && BuffTypeOpen(k, BuffKind::FortifyMagicka, -1, mage, w), "buff types: 10 fortify magicka unlock nothing for a non-casting class");
        ClassGate sneaky; sneaky.treeOn = true; sneaky.resolved = true; sneaky.sneakClass = true;
        k.buffTypes.skill[13 - 6] = 10;
        Check(!BuffTypeOpen(k, BuffKind::FortifySkill, 13, BuffRolesFor(sneaky, BuffRoles{}), w), "buff types: 10 fortify pickpocket unlock nothing, even for a sneak class");

        // REVIEW N1 pin: ONE roles reader (Snapshot.h BuffRolesFor) feeds the unlock (Snapshot::buffRoles) AND the loot aim (LootInv::buffRoles). The two OLD
        // reads differed for a non-casting class with a cast gambit (gate: no caster; loot: IsCasterFollower) and for an act.sneak row on a class that does
        // not sneak: 20 fortify magicka / fortify sneak were looted and never unlocked. Now both read the class when classes are on, the loadout when off.
        {
            ClassGate knightOn = noCast; knightOn.weaponMelee = true; knightOn.weaponBow = knightOn.weaponCrossbow = false;
            BuffRoles castGambitSneakRow; castGambitSneakRow.melee = true; castGambitSneakRow.caster = true; castGambitSneakRow.sneaks = true;   // his loadout (the old loot read)
            const BuffRoles on = BuffRolesFor(knightOn, castGambitSneakRow);
            Kit kk; kk.buffTypes.kind[static_cast<std::size_t>(BuffKind::FortifyMagicka)] = 10; kk.buffTypes.kind[static_cast<std::size_t>(BuffKind::FortifySkill)] = 10; kk.buffTypes.skill[15 - 6] = 10;
            LootInv lv; lv.melee = lv.caster = lv.sneaks = true; lv.buffAim = BuffLootAim(w); lv.buffRoles = on;
            const bool unlockMag = BuffTypeOpen(kk, BuffKind::FortifyMagicka, -1, on, w), unlockSneak = BuffTypeOpen(kk, BuffKind::FortifySkill, 15, on, w);
            const int aimMag = BuffAimTarget(BuffKind::FortifyMagicka, -1, lv), aimSneak = BuffAimTarget(BuffKind::FortifySkill, 15, lv);
            Check(!on.caster && !on.sneaks && !unlockMag && !unlockSneak && aimMag == 0 && aimSneak == 0,
                  "buff roles (N1): classes ON, a Knight with a cast gambit and an act.sneak row: fortify magicka / sneak neither unlock nor keep a loot aim");
            ClassGate off;   // classes OFF: the gate restricts nothing by contract, the loadout decides on both sides
            off.resolved = true;
            const BuffRoles offR = BuffRolesFor(off, castGambitSneakRow);
            lv.buffRoles = offR;
            Check(offR.caster && offR.sneaks && !offR.ranged && BuffTypeOpen(kk, BuffKind::FortifySkill, 15, offR, w) && BuffAimTarget(BuffKind::FortifySkill, 15, lv) == 20 &&
                  BuffTypeOpen(kk, BuffKind::FortifyMagicka, -1, offR, w) && BuffAimTarget(BuffKind::FortifyMagicka, -1, lv) == 20,
                  "buff roles (N1): classes OFF, the same loadout: fortify sneak / magicka unlock AND keep the aim (one answer both sides)");
            ClassGate unresolved; unresolved.treeOn = true;   // tree on, class not resolved yet: nothing class-gated, the loadout decides
            Check(BuffRolesFor(unresolved, castGambitSneakRow).caster, "buff roles (N1): an unresolved class reads the loadout");
        }

        // In the generator: a fortify against a mudcrab (pressure far too low today) is NOT offered at 3 of the type and IS at 4, at any price.
        Snapshot s = BuffFight(BuffKind::FortifyHealth);
        s.foes[0].level = 3;
        s.book.kit.buff[static_cast<std::size_t>(BuffKind::FortifyHealth)].value = 100000.0f;   // dearer than his whole purse
        const Generated g0 = Generate(s, ClassGate{}, t);
        const auto fh = static_cast<std::size_t>(BuffKind::FortifyHealth);
        s.book.kit.buffTypes.kind[fh] = 3;
        const Generated gRes = Generate(s, ClassGate{}, t);
        bool same = g0.actions.size() == gRes.actions.size();
        for (std::size_t i = 0; same && i < g0.actions.size(); ++i)
            same = g0.actions[i].family == gRes.actions[i].family && g0.actions[i].f.consumableWorth == gRes.actions[i].f.consumableWorth;
        Check(same && BuffScore(s, BuffKind::FortifyHealth) < 0.0f, "buff types: 3 of the type generates exactly what 0 does (no fortify against a mudcrab)");
        s.book.kit.buffTypes.kind[fh] = 4;
        float w4 = -9.0f;
        for (const auto& c : Generate(s, ClassGate{}, t).actions) if (c.family == Family::DrinkBuff && c.f.buffKind == static_cast<std::uint8_t>(BuffKind::FortifyHealth)) w4 = c.f.consumableWorth;
        const float hi = BuffScore(s, BuffKind::FortifyHealth);
        std::printf("   fortify health vs a mudcrab at 4 of the type, priced over his purse: worth %.3f, score %.3f (act floor %.2f)\n", w4, hi, t.actFloor);
        Check(w4 == 1.0f && hi > t.actFloor, "buff types: at 4 of the type the same fortify IS offered, its worth gate open at any price");
        Tuning tOff = t; tOff.worth.buffTypeRule = 0.0f;
        bool offNone = true;
        for (const auto& c : Generate(s, ClassGate{}, tOff).actions) offNone = offNone && !(c.family == Family::DrinkBuff && c.f.buffKind == static_cast<std::uint8_t>(BuffKind::FortifyHealth));
        Check(offNone, "buff types: ...and with the rule off (buffTypeRule 0) it is not, whatever the stock");
        // REVIEW F1: 12 fortify smithing and ONE resist fire do not loosen the resist (the stock is per type, a crafting type unlocks nothing).
        Snapshot r = BuffFight(BuffKind::ResistFire);
        r.foes[0].level = 3;
        const auto rf = static_cast<std::size_t>(BuffKind::ResistFire);
        r.book.kit.buffTypes.kind[rf] = 1;
        float wr0 = -9.0f, wr1 = -9.0f;
        for (const auto& c : Generate(r, ClassGate{}, t).actions) if (c.family == Family::DrinkBuff) wr0 = c.f.consumableWorth;
        r.book.kit.buffTypes.kind[static_cast<std::size_t>(BuffKind::FortifySkill)] = 12; r.book.kit.buffTypes.skill[10 - 6] = 12;
        PotionBuff& sm = r.book.kit.buff[static_cast<std::size_t>(BuffKind::FortifySkill)];
        sm.form = 0x3EB00; sm.count = 12; sm.magnitude = 20; sm.duration = 60; sm.av = 10; sm.name = "Fortify Smithing";
        r.book.kit.skillBuff[10 - 6] = sm;   // review N2: the per-line record the drink side reads
        bool smithOffered = false;
        for (const auto& c : Generate(r, ClassGate{}, t).actions) {
            if (c.family != Family::DrinkBuff) continue;
            if (c.f.buffKind == static_cast<std::uint8_t>(BuffKind::ResistFire)) wr1 = c.f.consumableWorth;
            if (c.f.buffKind == static_cast<std::uint8_t>(BuffKind::FortifySkill)) smithOffered = true;
        }
        Check(wr0 >= 0.0f && wr0 < 1.0f && wr1 == wr0 && !smithOffered, "buff types: 12 fortify smithing + 1 resist fire: the resist keeps today's worth, smithing is never offered (review F1)");
        // It only RAISES a need to 1: in a hard fight the unlocked type's worth is 1 too (never lower than the locked one).
        Snapshot h = BuffFight(BuffKind::ResistFire);
        h.foes[0].level = 30; h.foes.push_back(h.foes[0]); h.foes.back().id = 0x3B601;
        float wLow = -9.0f, wHigh = -9.0f;
        for (const auto& c : Generate(h, ClassGate{}, t).actions) if (c.family == Family::DrinkBuff) wLow = c.f.consumableWorth;
        h.book.kit.buffTypes.kind[rf] = 8;
        for (const auto& c : Generate(h, ClassGate{}, t).actions) if (c.family == Family::DrinkBuff) wHigh = c.f.consumableWorth;
        Check(wLow >= 0.0f && wHigh == 1.0f && wHigh >= wLow, "buff types: unlocked, a kind the fight already needs is worth 1 (never lower than locked)");

        // LOOT (marth 11-30: "they'll always loot them if available", aim 20): a useful POTION type is taken whenever it is there, up to the aim.
        LootInv li; li.melee = true; li.capacity = 300.0f; li.carried = 100.0f; li.buffAim = BuffLootAim(w);
        Consumable rp; rp.value = 30.0f; rp.weight = 0.5f; rp.fx = { { BuffKind::ResistFire, 50, 60, -1 } };
        li.buff[rf] = 12; li.types.kind[rf] = 12;
        const auto v12 = ScoreConsumable(rp, 3, li);
        li.buff[rf] = 20; li.types.kind[rf] = 20;
        const bool at20 = ScoreConsumable(rp, 3, li).take;
        std::printf("   loot: resist fire at 12 of the type: take %d (%s), at 20: take %d\n", v12.take ? 1 : 0, v12.why.c_str(), at20 ? 1 : 0);
        Check(v12.take && !at20, "loot: a useful buff potion is taken while he holds fewer than the aim (20), not past it");
        LootInv liOff = li; liOff.buffAim = 0; liOff.buff[rf] = 12; liOff.types.kind[rf] = 12;
        Check(!ScoreConsumable(rp, 3, liOff).take, "loot: with the rule off (aim 0) the table's own target (resistTarget) is the only one, as before");
        Consumable smith; smith.value = 30.0f; smith.weight = 0.5f; smith.fx = { { BuffKind::FortifySkill, 20, 60, 10 } };
        Consumable pick = smith; pick.fx = { { BuffKind::FortifySkill, 20, 60, 14 } };
        LootInv sneakInv = li; sneakInv.sneaks = true; sneakInv.buffRoles.sneaks = true;
        Check(!ScoreConsumable(smith, 3, sneakInv).take && !ScoreConsumable(pick, 3, sneakInv).take, "loot: fortify smithing / lockpicking are not taken for a need (sale only, no ALCH sell road)");
        Consumable fd = rp; fd.food = true;
        LootInv fedInv = li; fedInv.buff[rf] = 12; fedInv.types.kind[rf] = 12;
        Check(!ScoreConsumable(fd, 3, fedInv).take, "loot: a FOOD with the kind never counts for the type's aim (the per-type stock is potions)");

        // REVIEW N2 pin: FortifySkill is offered PER USEFUL LINE. 20 fortify one-handed + 1 STRONGER fortify smithing (the kind's single best potion was the
        // smithing one, so on bdad70d2 one-handed was never offered): one-handed is offered, unlocked (worth 1 against a mudcrab), smithing is not.
        {
            Snapshot n2 = BuffFight(BuffKind::ResistFire);
            n2.foes[0].level = 3;
            n2.buffRoles.melee = true;
            Kit& kk = n2.book.kit;
            const auto fs = static_cast<std::size_t>(BuffKind::FortifySkill);
            PotionBuff oneH; oneH.form = 0x3EB01; oneH.count = 20; oneH.magnitude = 20; oneH.duration = 60; oneH.av = 6 + 129; oneH.value = 60; oneH.name = "Fortify One-Handed";
            PotionBuff smithy; smithy.form = 0x3EB02; smithy.count = 1; smithy.magnitude = 40; smithy.duration = 60; smithy.av = 10; smithy.value = 80; smithy.name = "Fortify Smithing";
            kk.buff[fs] = smithy; kk.buff[fs].count = 21;   // the kind's record: the strongest potion of any line
            kk.skillBuff[0] = oneH; kk.skillBuff[10 - 6] = smithy;
            kk.buffTypes.kind[fs] = 21; kk.buffTypes.skill[0] = 20; kk.buffTypes.skill[10 - 6] = 1;
            float oneHWorth = -9.0f; bool smithOff = false;
            for (const auto& c : Generate(n2, ClassGate{}, t).actions) {
                if (c.family != Family::DrinkBuff || c.f.buffKind != static_cast<std::uint8_t>(BuffKind::FortifySkill)) continue;
                if (c.form == oneH.form) oneHWorth = c.f.consumableWorth;
                if (c.form == smithy.form) smithOff = true;
            }
            std::printf("   N2: 20 fortify one-handed + 1 stronger fortify smithing, melee drawn vs a mudcrab: one-handed worth %.3f, smithing offered %d\n", oneHWorth, smithOff ? 1 : 0);
            Check(oneHWorth == 1.0f && !smithOff, "buff types (N2): 20 fortify one-handed + 1 stronger fortify smithing: one-handed is offered and unlocked, smithing is not");
            Check(&KitBuffOf(kk, fs, oneH.form) == &kk.skillBuff[0] && &KitBuffOf(kk, fs, 0x999) == &kk.buff[fs], "buff types (N2): KitBuffOf finds a FortifySkill candidate's own line");
        }
        // REVIEW N6 pin: sneaking in a fight, a fortify pickpocket / lockpicking is never offered (no fight uses them); a fortify sneak is.
        {
            Snapshot pp = BuffFight(BuffKind::FortifySkill, 20.0f, 60.0f, 13);
            pp.selfSneaking = true;
            Snapshot lp = BuffFight(BuffKind::FortifySkill, 20.0f, 60.0f, 14);
            lp.selfSneaking = true;
            Snapshot sn = BuffFight(BuffKind::FortifySkill, 20.0f, 60.0f, 15);
            sn.selfSneaking = true; sn.foes[0].level = 30;
            Check(BuffScore(pp, BuffKind::FortifySkill) < 0.0f && BuffScore(lp, BuffKind::FortifySkill) < 0.0f, "buff (N6): sneaking in a fight, fortify pickpocket / lockpicking are not candidates");
            bool sneakCand = false;
            for (const auto& c : Generate(sn, ClassGate{}, t).actions) sneakCand = sneakCand || (c.family == Family::DrinkBuff && c.f.buffKind == static_cast<std::uint8_t>(BuffKind::FortifySkill));
            Check(sneakCand, "buff (N6): ...a fortify sneak is");
        }
        // REVIEW N3 pin (marth 11-30, verbatim: "With current rules (never steal if get caught, making getting caught impossible) stealing has the same rules
        // as looting"): a thief steals a useful buff type whenever looting would take it (the same need, aim 20); the witness / TheftGate pre-checks are the
        // engine side's and untouched. A non-aim need keeps the steal rule (need - risk >= stealNeedMin).
        {
            LootInv th; th.melee = true; th.capacity = 300.0f; th.carried = 100.0f; th.buffAim = BuffLootAim(w); th.buffRoles.melee = true;
            th.buff[rf] = 10; th.types.kind[rf] = 10;
            LootTuning st = DefaultLootTuning(); st.consumableSellRoad = false;   // logistics/LootNeed.cpp StealTuning
            const LootVerdict lootV = ScoreConsumable(rp, 3, th, st);
            const LootVerdict stealV = ScoreStealNeed(lootV, rp.value * 3.0f, st);
            LootVerdict oldShape = lootV; oldShape.buffAim = false;   // what bdad70d2 decided: need - risk vs stealNeedMin
            const bool oldSteal = ScoreStealNeed(oldShape, rp.value * 3.0f, st).take;
            std::printf("   N3: resist fire 10/20, loot take %d score %.3f -> steal take %d (bdad70d2: %d)\n", lootV.take ? 1 : 0, lootV.score, stealV.take ? 1 : 0, oldSteal ? 1 : 0);
            Check(lootV.take && lootV.buffAim && stealV.take && stealV.takeCount == lootV.takeCount && !oldSteal, "steal (N3): a useful buff type under its aim is stolen whenever looting would take it");
            th.buff[rf] = 20; th.types.kind[rf] = 20;
            const LootVerdict full = ScoreConsumable(rp, 3, th, st);
            Check(!full.take && !ScoreStealNeed(full, rp.value * 3.0f, st).take, "steal (N3): ...and not past the aim, exactly like looting");
            LootInv hp = th; hp.restore[kRestoreHealth] = 5;
            Consumable heal; heal.value = 30.0f; heal.weight = 0.5f; heal.restoreMag[kRestoreHealth] = 50.0f;
            const LootVerdict hv = ScoreConsumable(heal, 3, hp, st);
            Check(hv.take && !hv.buffAim && !ScoreStealNeed(hv, heal.value * 3.0f, st).take, "steal (N3): a restore need keeps the steal rule (need - risk under stealNeedMin: no theft)");
            LootInv pl = th; pl.restore = { 6, 4, 0 };   // restores and every table target stocked, 10 of every type: the buff aim is the category's best need
            for (std::size_t q = 0; q < kBuffKinds; ++q) { pl.buff[q] = 10; pl.types.kind[q] = 10; }
            const LootVerdict kindV = ScoreLootKind(LootKind::Potions, pl, st);
            Check(kindV.take && kindV.buffAim && kindV.score < st.stealNeedMin, "steal (N3): the category verdict carries the aim (IausLootPlan arms the steal road under stealNeedMin)");
        }
        // N7 pin (marth 11-30, verbatim: "Cap potion weight to a reasonable percentage of carry weight, and implement a similar system to arrows where the most
        // useful potions have priority"): the aim takes a buff potion only under buffTypeWeightShare of his carry weight, only as many as fit, and one visit's
        // items rank by the same loot score (the type he is shortest of first); the table's own small targets are not the aim and stay.
        {
            Check(w.buffTypeWeightShare == 0.15f && BuffWeightCap(300.0f, w) == 45.0f && BuffWeightCap(300.0f, off) < 0.0f && BuffWeightCap(0.0f, w) < 0.0f,
                  "weight cap (N7): 15% of his carry weight (placeholder), none with the rule off or an unknown carry weight");
            LootInv cp; cp.melee = true; cp.capacity = 300.0f; cp.carried = 100.0f; cp.buffAim = BuffLootAim(w); cp.buffRoles.melee = true;
            cp.buffWeightCap = BuffWeightCap(cp.capacity, w); FillBuffRanks(cp, w);
            cp.buff[rf] = 12; cp.types.kind[rf] = 12;
            // the load: resist FROST potions of the same rank and strength as the offered resist fire (ranked level with it, so all of it counts above)
            Consumable frostLoad = rp; frostLoad.fx = { { BuffKind::ResistFrost, 50, 60, -1 } };
            const auto load = [&](float a_w) { LootInv v = cp; v.buffHeld.clear(); Consumable c = frostLoad; c.weight = 0.4f;
                BuffHeldAdd(v, c, static_cast<int>(std::lround(a_w / 0.4f)), 1); BuffHeldFinish(v, DefaultLootTuning()); return v; };
            const LootVerdict roomy = ScoreConsumable(rp, 8, load(30.0f));
            const LootVerdict two = ScoreConsumable(rp, 8, load(44.0f));
            const LootVerdict none = ScoreConsumable(rp, 8, load(44.8f));
            std::printf("   N7: resist fire 12/20 (0.5 each), cap 45, a level-ranked load: at 30 takes %d, at 44 takes %d, at 44.8 take %d\n", roomy.takeCount, two.takeCount, none.take ? 1 : 0);
            Check(load(44.0f).buffWeight > 43.9f && load(44.0f).buffWeight < 44.1f, "weight cap (N7): buffWeight is the held pool's weight (BuffHeldFinish)");
            Check(roomy.take && roomy.takeCount == 8 && two.take && two.takeCount == 2 && !none.take, "weight cap (N7): the aim takes only what fits under the cap above a level-ranked load, nothing over it");
            cp.buff[rf] = 1; cp.types.kind[rf] = 1;
            const LootVerdict tbl = ScoreConsumable(rp, 8, load(44.8f));
            Check(tbl.take && !tbl.buffAim && tbl.takeCount == 1, "weight cap (N7): over the cap the table's own target (resistTarget 2) still takes 1, as before the rule");
            Check(BuffAimRoomRanked(true, 0.0f, BuffRankKey{ BuffRankRow(BuffKind::ResistFire, w), 3.0e38f }, load(44.8f)) > 0,
                  "ranked keep: over the cap the category keeps room for a stronger or better-ranked potion (the item judge decides)");
            {   // a cap filled by PINNED potions (each useful type's table target) leaves no room for any kind: the category is not armed by the aim
                LootInv pin = cp; pin.buffHeld.clear(); pin.buff[rf] = 2; pin.types.kind[rf] = 2; pin.buffWeightCap = 1.0f;
                Consumable heavy = rp; heavy.weight = 0.5f; BuffHeldAdd(pin, heavy, 2, 2); BuffHeldFinish(pin, DefaultLootTuning());
                Check(!ScoreLootKind(LootKind::Potions, pin, DefaultLootTuning()).buffAim, "ranked keep: a cap already filled by pinned potions arms no aim");
            }
            LootInv pr; pr.melee = true; pr.capacity = 300.0f; pr.buffAim = BuffLootAim(w); pr.buffRoles.melee = true; pr.buffWeightCap = BuffWeightCap(pr.capacity, w);
            const auto ff = static_cast<std::size_t>(BuffKind::ResistFrost);
            pr.buff[rf] = 2; pr.types.kind[rf] = 2; pr.buff[ff] = 15; pr.types.kind[ff] = 15;
            Consumable frost = rp; frost.fx = { { BuffKind::ResistFrost, 50, 60, -1 } };
            const float sFire = ScoreConsumable(rp, 3, pr).score, sFrost = ScoreConsumable(frost, 3, pr).score;
            Check(sFire > sFrost && sFrost >= DefaultLootTuning().takeThreshold, "weight cap (N7): one visit takes the type he is shortest of first (resist fire 2/20 before resist frost 15/20)");
            LootInv offInv = cp; offInv.buffAim = 0; offInv.buffWeightCap = BuffWeightCap(300.0f, off); offInv.buff[rf] = 12; offInv.types.kind[rf] = 12;
            Check(!ScoreConsumable(rp, 8, offInv).take, "weight cap (N7): the rule off: no aim, no cap");
        }
    }
}

// ── feat/consumables (ClickUp 1dfcuabd2t0 / 1dfcuabd334): food and drink as candidates, and the worth-the-gold gate. The values are labelled placeholders
// (WorthTable); what is pinned is the SHAPE: food is a candidate of the matching family, a dear item needs a bigger reason, and a dying follower drinks. ───
namespace {
    // One Knight (hp a_hp / 200, level 10) against one foe of level a_foeLevel, with a_gold on him.
    Snapshot WorthFight(float a_hp, int a_foeLevel, float a_gold) {
        Snapshot s;
        s.self = Actor("Knight", 0x14F00, a_hp, 200, 0, 0);
        s.self.sp = 100; s.self.spMax = 100; s.self.mp = 100; s.self.mpMax = 100;
        s.playerId = 0x14;
        Combatant foe = Actor("Draugr", 0x3B600, 100, 100, 100, 0, a_foeLevel);
        foe.targetId = s.self.id;
        s.foes.push_back(foe);
        s.drawn = PostureKind::Melee;
        s.hasBook = true;
        s.book.kit.gold = a_gold;
        return s;
    }
    const Candidate* FindCand(const Generated& g, Family a_f, std::uint32_t a_form) {
        for (const auto& c : g.actions) if (c.family == a_f && c.form == a_form) return &c;
        return nullptr;
    }
}

static void ConsumablesWorth() {
    std::printf("\n=== 15. Consumables (feat/consumables): food candidates and the worth-the-gold gate ===\n");
    const Tuning& t = DefaultTuning();
    {   // the pure rule
        const WorthTable& w = t.worth;
        Check(Worth(1.0f, 1.0f) == 1.0f && Worth(0.0f, 0.0f) == 0.0f && Worth(0.0f, 1.0f) == 0.0f, "worth: need 1 is worth 1 whatever it costs; need 0 is worth 0");
        Check(Worth(0.5f, 1.0f) < Worth(0.5f, 0.0f), "worth: a dear item needs a bigger reason than a cheap one");
        Check(CostShare(500.0f, -1.0f, w) == 0.0f && CostShare(0.0f, 100.0f, w) == 0.0f, "cost share: unknown wealth or a free item holds nothing against the item");
        Check(CostShare(500.0f, 0.0f, w) == 1.0f && CostShare(10.0f, 100000.0f, w) < 0.01f, "cost share: dear to a broke follower, nothing to a rich one");
        Check(ResourceNeed(0.2f, 0.0f, 0.34f, true, w) == 1.0f && ResourceNeed(0.9f, 0.0f, 0.34f, true, w) == 0.0f, "resource need: a vital resource in real danger is 1 with no fight; healthy and no fight is 0");
        Check(ResourceNeed(0.2f, 0.0f, 0.34f, false, w) == 0.0f, "resource need: a non-vital resource follows the fight's pressure");
        Check(Name(Cons::ConsumableWorth) == "consumable_worth" && static_cast<std::size_t>(Cons::ConsumableWorth) == static_cast<std::size_t>(Cons::BoostPosturePerks) + 1,
              "the new consideration is APPENDED and named");
    }
    {   // FOOD is a candidate of the matching family (marth: potions, food and drink, every effect)
        Snapshot s = WorthFight(40.0f, 10, 1000.0f);
        PotionBuff& f = s.book.kit.restoreFood[0];
        f.form = 0xF00D; f.count = 2; f.magnitude = 40.0f; f.value = 5.0f; f.restoreMask = 1; f.name = "Venison Stew";
        Generated g = Generate(s, ClassGate{}, t);
        const Candidate* c = FindCand(g, Family::DrinkHealth, 0xF00D);
        Check(c && c->f.stock == 2 && c->f.consumableWorth > 0.9f, "food: a restore food is a DrinkHealth candidate (its form set) with its worth, no potion carried");
        Check(c && ScoreOne(*c, Mind{}, Profile{}, t, 3, 0.0f, nullptr) > t.actFloor, "food: and it scores when he is nearly dead");
        s.book.kit.potionsHealth = 1;
        g = Generate(s, ClassGate{}, t);
        Check(FindCand(g, Family::DrinkHealth, 0xF00D) == nullptr && FindCand(g, Family::DrinkHealth, 0) != nullptr, "food: not offered while he carries a restore potion of that resource");
        s.book.kit.potionsHealth = 0;
        f.magnitude = 2.0f;   // an apple against 200 health
        g = Generate(s, ClassGate{}, t);
        Check(FindCand(g, Family::DrinkHealth, 0xF00D) == nullptr, "food: a restore below WorthTable::foodMinGain of the resource's maximum is not a heal");
    }
    {   // a MIXED item counts each effect: a fortify food that also restores health is wanted by a dying follower against a weak foe
        Snapshot s = WorthFight(30.0f, 3, 1000.0f);   // a mudcrab: pressure far below the floor
        PotionBuff& b = s.book.kit.buff[static_cast<std::size_t>(BuffKind::FortifyStamina)];
        b.form = 0xF00E; b.count = 1; b.magnitude = 30.0f; b.duration = 60.0f; b.value = 20.0f; b.name = "Mixed";
        b.kindMask = 1u << static_cast<unsigned>(BuffKind::FortifyStamina);
        Check(BuffScore(s, BuffKind::FortifyStamina) < 0.0f, "worth: a fortify is not offered against a weak foe (the level rule's replacement)");
        b.restoreMask = 1;   // it also restores health
        Check(BuffScore(s, BuffKind::FortifyStamina) > 0.0f, "mixed item: the health restore it carries counts, and the dying follower takes it");
    }
    {   // the gate: a dear item needs a bigger reason, a rich follower pays more readily (marth: "worth the gold cost of the potion")
        Snapshot poor = WorthFight(180.0f, 7, 0.0f);    // pressure 0.35
        PotionBuff& b = poor.book.kit.buff[static_cast<std::size_t>(BuffKind::FortifyHealth)];
        b.form = 0xF00F; b.count = 1; b.magnitude = 50.0f; b.duration = 60.0f; b.value = 1000.0f; b.name = "Elixir";
        b.kindMask = 1u << static_cast<unsigned>(BuffKind::FortifyHealth);
        Snapshot rich = poor; rich.book.kit.gold = 100000.0f;
        Check(BuffScore(poor, BuffKind::FortifyHealth) < 0.0f, "worth gate: a dear fortify is not worth it to a broke follower in a middling fight");
        Check(BuffScore(rich, BuffKind::FortifyHealth) > t.actFloor, "worth gate: the same fortify is worth it to a rich one");
        Snapshot hard = poor; hard.foes[0].level = 20;   // pressure 1: the fight asks for everything
        Check(BuffScore(hard, BuffKind::FortifyHealth) > t.actFloor, "worth gate: and a hard fight justifies it even to the broke one (need dominates cost)");
    }
    {   // LOW HP OVERRIDE: a dying follower drinks the dearest potion whatever his purse
        Snapshot s = WorthFight(30.0f, 10, 0.0f);
        s.book.kit.potionsHealth = 1; s.book.kit.restoreValue[0] = 5000.0f;
        const Generated g = Generate(s, ClassGate{}, t);
        const Candidate* c = FindCand(g, Family::DrinkHealth, 0);
        Check(c && c->f.consumableWorth == 1.0f, "low hp: the need is 1, so the dearest potion's worth is 1 for a follower with no gold");
        Check(c && ScoreOne(*c, Mind{}, Profile{}, t, 3, 0.0f, nullptr) > t.actFloor, "low hp: and he still drinks it (score above the floor)");
        Snapshot ok = WorthFight(190.0f, 10, 0.0f);
        ok.book.kit.potionsHealth = 1; ok.book.kit.restoreValue[0] = 5000.0f;
        const Generated g2 = Generate(ok, ClassGate{}, t);
        const Candidate* c2 = FindCand(g2, Family::DrinkHealth, 0);
        Check(c2 && ScoreOne(*c2, Mind{}, Profile{}, t, 3, 0.0f, nullptr) <= 0.0f, "healthy: the same dear potion is not worth drinking (vetoed by worth)");
    }
    {   // SCARCITY + the BUFF-potion target (marth 11-13: "scarcity should also factor in ... prevent invis and fortify potions from being spammed when they would
        // help, and not when they are needed")
        const WorthTable& w = t.worth;
        Check(CostShare(200.0f, 0.0f, w, 6) < CostShare(200.0f, 0.0f, w, 1) && CostShare(200.0f, 0.0f, w, 1) == CostShare(200.0f, 0.0f, w), "scarcity: a full stack is cheaper to use than the last one");
        Check(CostShare(200.0f, 0.0f, w, 1, true) < CostShare(200.0f, 0.0f, w, 1, false), "scarcity: a restore item's cost is held lightly");
        Snapshot easy = WorthFight(190.0f, 4, 100.0f);   // a foe far below him: comfortably won
        PotionBuff& b = easy.book.kit.buff[static_cast<std::size_t>(BuffKind::FortifyHealth)];
        b.form = 0xF010; b.count = 1; b.magnitude = 50.0f; b.duration = 60.0f; b.value = 100.0f; b.name = "Fortify";
        b.kindMask = 1u << static_cast<unsigned>(BuffKind::FortifyHealth);
        Snapshot hardFight = easy; hardFight.foes[0].level = 20;
        Check(BuffScore(easy, BuffKind::FortifyHealth) < 0.0f, "buff target: a fortify in a fight he wins comfortably is vetoed (would help, not needed)");
        Check(BuffScore(hardFight, BuffKind::FortifyHealth) > t.actFloor, "buff target: the same fortify in a hard fight is drunk");
        Snapshot hurt = WorthFight(100.0f, 4, 100.0f);   // half health, a weak foe: pressure low
        hurt.book.kit.potionsHealth = 6; hurt.book.kit.restoreValue[0] = 300.0f;
        const Generated gh = Generate(hurt, ClassGate{}, t);
        const Candidate* ch = FindCand(gh, Family::DrinkHealth, 0);
        Check(ch && ch->f.consumableWorth >= w.floor, "restore: a hurt follower with a stack of potions is not held back by the gate in a weak fight");
    }
    {   // CANNOT-WIN FLOOR (review F1): a mage with an empty pool and a fight that still needs casts drinks, whatever the pressure or his purse
        Snapshot s = WorthFight(190.0f, 6, 0.0f);   // one 0.6x foe: pressure 0.3
        s.self.mp = 0; s.self.mpMax = 100;
        s.drawn = PostureKind::None;
        SpellEntry sp = Spell("Firebolt", 0x100, Prune::Nature::Offense, 20.0f);
        sp.damage = 40.0f; sp.measured = true;
        s.book.entries.push_back(sp);
        s.book.kit.potionsMagicka = 1; s.book.kit.restoreValue[2] = 300.0f;
        const Generated g = Generate(s, ClassGate{}, t);
        const Candidate* c = FindCand(g, Family::DrinkMagicka, 0);
        Check(c && c->f.consumableWorth == 1.0f, "cannot win: a mage at 0 magicka with casts wanted needs the potion at 1 (0 gold, a 0.6x foe)");
        Check(c && ScoreOne(*c, Mind{}, Profile{}, t, 3, 0.0f, nullptr) > t.actFloor, "cannot win: and he drinks it");
        Snapshot armed = s; armed.book.kit.melee = true;
        const Generated ga = Generate(armed, ClassGate{}, t);
        const Candidate* ca = FindCand(ga, Family::DrinkMagicka, 0);
        Check(ca && ca->f.consumableWorth < 1.0f, "cannot win: a mage who carries a weapon has another offense (the floor is off: worth below 1, the restore use weight alone)");
        Snapshot full = s; full.self.mp = 100;
        const Generated gf = Generate(full, ClassGate{}, t);
        const Candidate* cf = FindCand(gf, Family::DrinkMagicka, 0);
        Check(cf && cf->f.consumableWorth < t.worth.floor, "cannot win: a full pool in a weak fight is still vetoed for a dear potion");
        // stamina: a power-attack class with a melee weapon at ~0 stamina
        Snapshot k = WorthFight(190.0f, 6, 0.0f);
        k.self.sp = 0; k.book.kit.melee = true; k.book.kit.potionsStamina = 1; k.book.kit.restoreValue[1] = 300.0f;
        ClassGate pg; pg.powerAttack = true;
        const Candidate* cs = nullptr;
        const Generated gs = Generate(k, pg, t);
        cs = FindCand(gs, Family::DrinkStamina, 0);
        Check(cs && cs->f.consumableWorth == 1.0f, "cannot win: a power-attack melee class at 0 stamina needs the potion at 1");
        const Generated gs2 = Generate(k, ClassGate{}, t);
        const Candidate* cs2 = FindCand(gs2, Family::DrinkStamina, 0);
        Check(cs2 && cs2->f.consumableWorth < 1.0f, "cannot win: a class whose offense does not need stamina keeps the pressure rule");
        // health: a fast-dying follower above the band
        const WorthTable& w = t.worth;
        Check(DeathWinFloor(2.0f, w) == 1.0f && DeathWinFloor(w.ttlFloorSec + w.ttlSpanSec, w) == 0.0f && DeathWinFloor(1.0e30f, w) == 0.0f &&
              ResourceNeed(0.8f, 0.1f, 0.34f, true, w, DeathWinFloor(2.0f, w)) == 1.0f, "cannot win: a follower who dies in 2 s at 80% health needs a heal at 1; nothing hitting = no floor");
    }
}

namespace {
    // IAUS LOOTING (ClickUp 1dfcuabd18f): the pure scores LootNeed.cpp feeds. Placeholder weights; these check the SHAPE of the rulings.
    // THE RANKED KEEP (marth 11-30, "Rank + sell displaced": "Rank types by usefulness like arrows, take a better type at the cap, and sell the displaced
    // potions at a vendor") and STEAL FOLLOWS LOOT (marth 11-30: "stealing has the same rules as looting"; "stealing will acquire any items set as
    // looting targets"). Placeholder rank rows; these pin the SHAPE.
    void RankedKeepAndStealRows() {
        std::printf("\n=== the ranked buff-potion keep + steal follows loot (marth 11-30) ===\n");
        const WorthTable& w = DefaultTuning().worth;
        WorthTable off = w; off.buffTypeRule = 0.0f;
        // the rank rows: fortify health > resists > attack > a fight skill > stamina / magicka > regen > invisibility; no fight use = 0
        Check(BuffRankRow(BuffKind::FortifyHealth, w) > BuffRankRow(BuffKind::ResistFire, w) && BuffRankRow(BuffKind::ResistFire, w) == BuffRankRow(BuffKind::ResistMagic, w) &&
              BuffRankRow(BuffKind::ResistFire, w) > BuffRankRow(BuffKind::FortifyAttack, w) && BuffRankRow(BuffKind::FortifyAttack, w) > BuffRankRow(BuffKind::FortifySkill, w) &&
              BuffRankRow(BuffKind::FortifySkill, w) > BuffRankRow(BuffKind::FortifyStamina, w) && BuffRankRow(BuffKind::FortifyStamina, w) > BuffRankRow(BuffKind::RegenHealth, w) &&
              BuffRankRow(BuffKind::RegenHealth, w) > BuffRankRow(BuffKind::Invisibility, w) && BuffRankRow(BuffKind::WaterBreathing, w) == 0.0f && BuffRankRow(BuffKind::CurePoison, w) == 0.0f,
              "ranked keep: the rank rows order the useful types (placeholders); water breathing and the cures rank 0");
        WorthTable knob = w; std::string why;
        Check(SetWorthKnob(knob, "buffRankRegen", 2.0f, &why) && knob.buffRankRegen == 2.0f && !SetWorthKnob(knob, "buffRankRegen", -1.0f, &why),
              "ranked keep: every rank row is a potions.txt worth knob (>= 0)");
        const auto mk = [](BuffKind k, float mag, float wt, int av = -1) { Consumable c; c.value = 40.0f; c.weight = wt; c.fx = { { k, mag, 60.0f, av } }; return c; };
        const Consumable frost = mk(BuffKind::ResistFrost, 50.0f, 0.5f), fh = mk(BuffKind::FortifyHealth, 50.0f, 0.5f), weakFire = mk(BuffKind::ResistFire, 25.0f, 0.5f);
        const Consumable regen = mk(BuffKind::RegenHealth, 50.0f, 0.5f), smith = mk(BuffKind::FortifySkill, 50.0f, 0.5f, 10);
        LootInv k; k.melee = true; k.buffRoles.melee = true; k.capacity = 300.0f; k.carried = 120.0f; k.buffAim = BuffLootAim(w);
        k.buffWeightCap = BuffWeightCap(k.capacity, w); FillBuffRanks(k, w);
        const auto rf = static_cast<std::size_t>(BuffKind::ResistFire), ff = static_cast<std::size_t>(BuffKind::ResistFrost), fhk = static_cast<std::size_t>(BuffKind::FortifyHealth);
        Check(BuffPotionRank(smith.fx, k).worth == 0.0f && BuffPotionRank(fh.fx, k).worth > BuffPotionRank(frost.fx, k).worth &&
              BuffPotionRank(frost.fx, k).strength > BuffPotionRank(weakFire.fx, k).strength, "ranked keep: a potion ranks by its best USEFUL type, then strength (fortify smithing: 0)");
        // AT THE CAP (45 = 15% of 300): 90 resist frost held. A better type (fortify health) is taken; a lower one (a weaker resist, its table target met) is not.
        LootInv full = k; full.buff[ff] = 90; full.types.kind[ff] = 90; full.buff[rf] = 5; full.types.kind[rf] = 5; full.buff[fhk] = 1; full.types.kind[fhk] = 1;
        BuffHeldAdd(full, frost, 90, 0xF0); BuffHeldFinish(full, DefaultLootTuning());
        const LootVerdict better = ScoreConsumable(fh, 5, full), lower = ScoreConsumable(weakFire, 5, full);
        std::printf("   rank: 90 resist frost fill the cap 45; fortify health x5 take %d n=%d (%s); weaker resist fire x5 take %d\n", better.take ? 1 : 0, better.takeCount,
                    better.why.c_str(), lower.take ? 1 : 0);
        Check(better.take && better.buffAim && better.takeCount == 5, "ranked keep: at the weight cap a BETTER type is still taken (it lands inside the kept set)");
        Check(!lower.take, "ranked keep: at the cap a lower-ranked potion is not taken (it would be obsolete the moment it landed)");
        Check(BuffObsolete(full) == std::vector<int>{ 0 }, "ranked keep: exactly at the cap nothing is obsolete");
        // ...after the 5 fortify health land: the 5 lowest-ranked potions (resist frost) are OBSOLETE, the fortify health and frost's table target are kept
        LootInv after = full; after.buffHeld.clear(); after.buff[fhk] = 5; after.types.kind[fhk] = 5;
        BuffHeldAdd(after, frost, 90, 0xF0); BuffHeldAdd(after, fh, 5, 0xF1); BuffHeldFinish(after, DefaultLootTuning());
        const std::vector<int> obs = BuffObsolete(after);
        std::printf("   rank: after the take, obsolete frost %d, fortify health %d\n", obs[0], obs[1]);
        Check(obs.size() == 2 && obs[0] == 5 && obs[1] == 0, "ranked keep: the better take displaces exactly the 5 lowest-ranked potions (OBSOLETE: sold at the next vendor)");
        Check(!ScoreConsumable(frost, 3, after).take, "ranked keep: an obsolete-ranked potion is never taken back while the better ones stand (no churn)");
        // a strict cut: everything ranked below the first potion that does not fit is obsolete, even if a lighter one would fit
        LootInv cut = k; cut.buffWeightCap = 4.0f;
        Consumable heavyRegen = regen; heavyRegen.weight = 0.1f;
        BuffHeldAdd(cut, fh, 6, 1); BuffHeldAdd(cut, mk(BuffKind::ResistShock, 50.0f, 1.0f), 3, 2); BuffHeldAdd(cut, heavyRegen, 4, 3); BuffHeldFinish(cut, DefaultLootTuning());
        const std::vector<int> oc = BuffObsolete(cut);
        std::printf("   rank: strict cut, cap 4: fortify health %d / resist shock %d / regen %d obsolete\n", oc[0], oc[1], oc[2]);
        Check(oc[0] == 3 && oc[1] == 1 && oc[2] == 3, "ranked keep: a strict cut (table targets pinned: 1 fortify health, 2 resist shock, 1 regen; the rest below the first misfit goes)");
        // pins: a potion that also restores, an engine-side pin; and no cap = nothing obsolete
        LootInv pins = k; pins.buffWeightCap = 0.0f;
        Consumable mixed = frost; mixed.restoreMag[kRestoreHealth] = 40.0f;
        BuffHeldAdd(pins, mixed, 7, 1); BuffHeldAdd(pins, smith, 4, 2, /*a_pin*/ true); BuffHeldAdd(pins, smith, 3, 3); BuffHeldFinish(pins, DefaultLootTuning());
        const std::vector<int> op = BuffObsolete(pins);
        Check(op[0] == 0 && op[1] == 0 && op[2] == 3, "ranked keep: a restore potion and an engine pin are never obsolete; a useless type over the cap is");
        // review F2: a museum relic he covers / a player-given relic (LootNeed.cpp ReadLootInv pins them: Lotd::HoldFromSale, PlayerGiven::IsPlayerGiven)
        // is never on the obsolete sell list, even as the lowest-ranked, useless potion far over the cap
        LootInv relic = k; relic.buffWeightCap = 0.0f;
        BuffHeldAdd(relic, smith, 9, 1, /*a_pin: a relic*/ true); BuffHeldAdd(relic, fh, 2, 2); BuffHeldFinish(relic, DefaultLootTuning());
        Check(BuffObsolete(relic)[0] == 0, "ranked keep: a relic potion (museum / player-given pin) is never on the sell list");
        LootInv noCap = pins; noCap.buffWeightCap = BuffWeightCap(300.0f, off);
        Check(BuffObsolete(noCap) == std::vector<int>(3, 0) && BuffAimRoomRanked(true, 0.5f, BuffRankKey{}, noCap) == kBuffAimRoomMax, "ranked keep: the rule off = no cap: nothing obsolete, unbounded room");
        Check(BuffAimRoomRanked(false, 0.5f, BuffRankKey{ 9.0f, 9.0f }, full) == 0, "ranked keep: only a buff POTION is ever taken for the aim");

        // STEAL FOLLOWS LOOT: the steal road follows every kind looting takes, for each need kind, and none looting leaves.
        // WHO MAY STEAL WHICH KIND (marth 11-30: "Only t3 and up thieving classes will steal valuables and coin"; jewellery "Yes, T3+ only"; classes OFF:
        // "Whatever the gambit says to steal, the follower will try"). Tiers: 2 = Thief, 3 = Master Thief, 4 = Nightingale / Listener (ClassTable.cpp).
        for (const LootKind kk : { LootKind::Gold, LootKind::Valuables, LootKind::Jewelry }) {
            const std::string n = LootKindName(kk);
            Check(!MayStealKind(kk, 2) && !MayStealKind(kk, 1) && !MayStealKind(kk, 0), ("steal tier: a T2 thief (and a non-thieving class) never steals " + n).c_str());
            Check(MayStealKind(kk, 3) && MayStealKind(kk, 4), ("steal tier: a T3 / T4 thieving class steals " + n).c_str());
            Check(MayStealKind(kk, kStealNoClassGate), ("steal tier: classes OFF, the steal row steals " + n + " as it targets").c_str());
        }
        for (const LootKind kk : { LootKind::Arrows, LootKind::Bolts, LootKind::Potions, LootKind::Equipment, LootKind::SoulGems, LootKind::Lockpicks, LootKind::Ingredients })
            Check(MayStealKind(kk, 2) && MayStealKind(kk, kStealNoClassGate), (std::string("steal tier: any thief steals ") + LootKindName(kk)).c_str());
        const auto stealsAt = [](const LootInv& v, LootKind kk, int tier) { for (const auto& [sc, x] : StealLootKinds(v, tier)) if (x == kk) return true; return false; };
        const auto steals = [&](const LootInv& v, LootKind kk) { return stealsAt(v, kk, 4); };
        LootInv th; th.melee = true; th.ranged = true; th.buffRoles.melee = true; th.buffRoles.ranged = true; th.capacity = 300.0f; th.carried = 100.0f;
        th.usesArrows = true; th.arrowTarget = 20; th.arrows = 5; th.lockpicks = 2; th.weaponChargeFrac = 0.2f; th.soulGems = 0; th.restore = { 1, 4, 0 };
        th.buffAim = BuffLootAim(w); th.buffWeightCap = BuffWeightCap(th.capacity, w); FillBuffRanks(th, w);
        for (const LootKind kk : { LootKind::Arrows, LootKind::Potions, LootKind::Lockpicks, LootKind::SoulGems, LootKind::Equipment, LootKind::Valuables, LootKind::Gold })
            Check(ScoreLootKind(kk, th).take && steals(th, kk), (std::string("steal follows loot: looting takes ") + LootKindName(kk) + " -> the steal road follows it").c_str());
        LootInv rn = th; rn.restore = { 5, 4, 0 }; rn.buffAim = 0; for (std::size_t q = 0; q < kBuffKinds; ++q) rn.buff[q] = 20;
        const LootVerdict restoreNeed = ScoreLootKind(LootKind::Potions, rn);
        Check(restoreNeed.take && restoreNeed.score < DefaultLootTuning().stealNeedMin && steals(rn, LootKind::Potions),
              "steal follows loot: a restore need under the old stealNeedMin is stolen now (no need-minus-risk)");
        LootInv stocked = th; stocked.arrows = 20; stocked.lockpicks = 10; stocked.weaponChargeFrac = 1.0f; stocked.restore = { 6, 4, 0 }; stocked.usesBolts = false;
        for (std::size_t q = 0; q < kBuffKinds; ++q) { stocked.buff[q] = 20; stocked.types.kind[q] = 20; }
        for (const LootKind kk : { LootKind::Arrows, LootKind::Bolts, LootKind::Potions, LootKind::Lockpicks, LootKind::SoulGems, LootKind::Ingredients })
            Check(!ScoreLootKind(kk, stocked).take && !steals(stocked, kk), (std::string("steal follows loot: looting leaves ") + LootKindName(kk) + " -> so does the steal road").c_str());
        LootInv buffOnly = stocked; buffOnly.buff[rf] = 3; buffOnly.types.kind[rf] = 3;
        Check(ScoreConsumable(mk(BuffKind::ResistFire, 50.0f, 0.5f), 4, buffOnly).take && steals(buffOnly, LootKind::Potions),
              "steal follows loot: a useful buff type under its aim arms the steal road as it arms looting");
        const auto order = StealLootKinds(th, 4);
        Check(!order.empty() && std::is_sorted(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; }), "steal follows loot: kinds best score first (the loot plan's order)");
        // the tier gate on the IAUS steal road: looting takes coin and valuables, a T2 Thief's steal road leaves them, a T3 Master Thief's takes them
        Check(!stealsAt(th, LootKind::Jewelry, 2) && stealsAt(th, LootKind::Jewelry, 3) == ScoreLootKind(LootKind::Jewelry, th).take,
              "steal tier: jewellery, never a T2 Thief's, a T3's exactly when looting takes it");
        for (const LootKind kk : { LootKind::Gold, LootKind::Valuables }) {
            const std::string n = LootKindName(kk);
            Check(ScoreLootKind(kk, th).take && !stealsAt(th, kk, 2), ("steal tier: looting takes " + n + ", a T2 Thief's steal road does not").c_str());
            Check(stealsAt(th, kk, 3), ("steal tier: a T3 Master Thief's steal road takes " + n).c_str());
            Check(stealsAt(th, kk, kStealNoClassGate), ("steal tier: classes OFF, the steal road follows looting's " + n).c_str());
        }
        Check(stealsAt(th, LootKind::Potions, 2) && stealsAt(th, LootKind::Arrows, 2), "steal tier: a T2 Thief still steals the kinds any thief may (potions, arrows)");
    }

    // TOWN REDO T1 (iaus/TownNeed.h): the town table's knobs and the restock wants (marth 12-15: "IAUS targets based on usage/accrual since last restock").
    void TownNeedRows() {
        std::printf("\n=== IAUS town: TownTuning + TownWants ===\n");
        const LootTuning& lt = DefaultLootTuning();
        const TownTuning  tt{};
        auto find = [](const std::vector<TownWant>& a_w, TownKind a_k) -> const TownWant* {
            for (const auto& w : a_w) if (w.kind == a_k) return &w;
            return nullptr;
        };
        LootInv melee; melee.melee = true; melee.restore[kRestoreHealth] = 2;
        const TownUsage cold{};
        const auto w1 = TownWants(melee, lt, cold, tt);
        const TownWant* h1 = find(w1, TownKind::Health);
        Check(h1 && h1->target == lt.healthTarget && h1->have == 2 && h1->need > 0.0f, "short of health, no history: wants health to the loot side's healthTarget (the floor)");
        Check(find(w1, TownKind::Stamina) && find(w1, TownKind::Stamina)->target == lt.staminaTarget, "a weapon user: stamina to staminaTarget");
        LootInv full = melee; full.restore[kRestoreHealth] = lt.healthTarget;
        Check(!find(TownWants(full, lt, cold, tt), TownKind::Health), "at target: no health want");
        LootInv over = melee; over.restore[kRestoreHealth] = lt.healthTarget + 4;
        Check(!find(TownWants(over, lt, cold, tt), TownKind::Health), "over target: no health want");
        Check(!find(w1, TownKind::Magicka), "a non-caster wants no magicka");
        LootInv mage = melee; mage.caster = true;
        Check(find(TownWants(mage, lt, cold, tt), TownKind::Magicka) && find(TownWants(mage, lt, cold, tt), TownKind::Magicka)->target == lt.magickaTarget,
              "a caster wants magicka to magickaTarget");
        Check(!find(w1, TownKind::Arrows) && !find(w1, TownKind::Bolts), "a follower with no bow (usesArrows false) wants no arrows, none bolts");
        LootInv archer = melee; archer.ranged = true; archer.usesArrows = true; archer.arrowTarget = 20; archer.arrows = 5;
        const auto wa = TownWants(archer, lt, cold, tt);
        const TownWant* a1 = find(wa, TownKind::Arrows);
        Check(a1 && a1->target == 20 && a1->have == 5, "an archer wants arrows to SwapUp's arrowTarget");

        TownUsage heavy{}; heavy.history = true; heavy.used[0] = 10; heavy.accrued[0] = 2;
        const auto wh = TownWants(melee, lt, heavy, tt);
        const TownWant* h2 = find(wh, TownKind::Health);
        Check(h2 && h2->target == 9, "usage: used 10, looted 2 -> target ceil(10 - 0.5 x 2) = 9 (above the floor 6)");
        TownUsage huge = heavy; huge.used[0] = 100;
        Check(TownWants(melee, lt, huge, tt)[0].target == static_cast<int>(std::ceil(tt.usageCapMult * static_cast<float>(lt.healthTarget))), "usage: capped at usageCapMult x the floor");
        TownUsage looted = heavy; looted.used[0] = 4; looted.accrued[0] = 20;
        Check(find(TownWants(melee, lt, looted, tt), TownKind::Health)->target == lt.healthTarget, "usage: looting more than he used never drops the target under the floor");
        TownUsage mana = heavy; mana.used[2] = 30;
        Check(!find(TownWants(melee, lt, mana, tt), TownKind::Magicka), "usage never makes a floor-0 kind (magicka for a non-caster) wanted");
        // review F7: extreme knobs stay inside [floor, cap] (no float -> int overflow)
        {
            const int fl = lt.healthTarget, capX = static_cast<int>(std::ceil(tt.usageCapMult * static_cast<float>(fl)));
            TownTuning big = tt; big.usageGain = 3.0e38f;
            TownTuning credit = tt; credit.accrualCredit = 3.0e38f;
            TownTuning both = big; both.accrualCredit = 3.0e38f;
            TownTuning capBig = big; capBig.usageCapMult = 3.0e38f;
            Check(TownTarget(fl, 1000, 0, big) == capX, "usageGain 3e38: the target is the cap, not INT_MIN (F7)");
            Check(TownTarget(fl, 0, 1000, credit) == fl, "accrualCredit 3e38: the floor (F7)");
            Check(TownTarget(fl, 1000, 1000, both) == fl, "both 3e38 (inf - inf): the floor (F7)");
            Check(TownTarget(fl, 1000, 0, capBig) == 2147483520, "usageCapMult 3e38: the cap saturates at the largest float below 2^31 (F7)");
        }

        // every knob name round-trips; out of range refused
        int rows = 0, roundTrips = 0;
        for (const auto& r : TownKnobRows()) {
            ++rows;
            TownTuning t{};
            const float v = r.i ? r.hi : (r.hi < 1.0e6f ? r.hi : r.lo + 7.0f);
            float got = -1.0f;
            if (SetTownKnob(t, r.name, v) && GetTownKnob(t, r.name, got) && got == v) ++roundTrips;
        }
        Check(rows == 26 && roundTrips == rows, "every TownTuning row round-trips through SetTownKnob / GetTownKnob (26 rows)");
        TownTuning bad{};
        std::string why;
        Check(!SetTownKnob(bad, "carryKnee", 1.5f, &why) && !why.empty(), "carryKnee > 1 refused");
        Check(!SetTownKnob(bad, "maxStops", 6.0f) && !SetTownKnob(bad, "maxStops", 0.0f) && !SetTownKnob(bad, "maxStops", 2.5f) && bad.maxStops == 5,
              "maxStops: whole number 1..5 only (the trip is sized for kMaxShopStops)");
        Check(!SetTownKnob(bad, "usageSampleSec", 0.0f) && !SetTownKnob(bad, "crowdPenalty", -1.0f) && !SetTownKnob(bad, "noSuchKnob", 1.0f, &why) &&
              why == "unknown town knob", "out of range / unknown names refused");
        Check(SetTownKnob(bad, "maxStops", 3.0f) && bad.maxStops == 3, "maxStops 3 accepted");

        // the shipped table reproduces today's trip constants on the gold scale
        Check(tt.crowdPenalty * kTownGoldPerUnit == 150.0f && tt.carryKnee == 0.8f && tt.maxStops == 5 &&
              tt.walkPer1000 * kTownGoldPerUnit / 1000.0f == 0.1f && tt.sellGoldRef == 100.0f && tt.wishPurseRef == 200.0f,
              "shipped TownTuning = today's kCrowdPenalty 150, carry 0.8, dist / 10, 5 stops, 100 g / 200 g");
        // INI seeding: an INI changed from its default seeds the row unless town.txt moved it
        Check(TownSeeded(100.0f, 100.0f, 250, 100) == 250.0f && TownSeeded(100.0f, 100.0f, 100, 100) == 100.0f && TownSeeded(80.0f, 100.0f, 250, 100) == 80.0f,
              "TownSeeded: INI changed -> INI; INI default -> table; town.txt edit wins");
    }

    void LootNeedScores() {
        std::printf("\n=== IAUS looting scores ===\n");
        LootInv archer;
        archer.ranged = true; archer.usesArrows = true; archer.arrows = 0; archer.arrowTarget = 20; archer.capacity = 300.0f; archer.carried = 50.0f;
        const auto a1 = ScoreLootKind(LootKind::Arrows, archer);
        std::printf("  archer arrows: %.2f %s\n", static_cast<double>(a1.score), a1.why.c_str());
        Check(a1.take && a1.score > 0.9f, "ammo need: uses the kind + carries a launcher, 0/20 -> take near 1");
        LootInv noBow = archer; noBow.usesArrows = false; noBow.arrowTarget = 0; noBow.carried = 290.0f;
        const auto a2 = ScoreLootKind(LootKind::Arrows, noBow);
        Check(!a2.take && a2.why.find("unused") != std::string::npos, "ammo without the launcher: unused, left");
        archer.arrows = 20;
        Check(ScoreLootKind(LootKind::Bolts, archer).why.find("unused") != std::string::npos, "bolts read the bolt fields (no crossbow: unused)");
        Check(ScoreLootKind(LootKind::Arrows, noBow).score == 0.0f && !ScoreLootKind(LootKind::Arrows, noBow).take, "unused ammo: no sell road -> leave (F2)");
        Check(ScoreLootKind(LootKind::Arrows, archer).why.find("need 20/20") != std::string::npos &&
              !ScoreLootKind(LootKind::Arrows, archer).take, "ammo stocked to target: no need");

        LootInv melee; melee.melee = true; melee.capacity = 300.0f; melee.carried = 100.0f;
        Consumable heal; heal.restoreMag[kRestoreHealth] = 50.0f; heal.value = 10.0f; heal.weight = 0.5f;
        const auto h1 = ScoreConsumable(heal, 10, melee);
        std::printf("  heal x10, 0 carried: %.2f n=%d %s\n", static_cast<double>(h1.score), h1.takeCount, h1.why.c_str());
        Check(h1.take && h1.takeCount == DefaultLootTuning().healthTarget, "health potion need: takes only the shortfall");
        LootInv stocked = melee; stocked.restore[kRestoreHealth] = 6;
        Check(!ScoreConsumable(heal, 10, stocked).take, "health stocked + low gold per weight: left");
        Consumable magicka; magicka.restoreMag[kRestoreMagicka] = 50.0f; magicka.value = 10.0f; magicka.weight = 0.5f;
        Check(!ScoreConsumable(magicka, 3, melee).take, "magicka potion for a non-caster: sale only (left at 20 g/w)");

        Consumable bread; bread.food = true; bread.restoreMag[kRestoreStamina] = 10.0f; bread.value = 2.0f; bread.weight = 0.2f;
        const auto f1 = ScoreConsumable(bread, 3, melee);
        Check(!f1.take, "food never creates a restore need (the stock count cannot see it): left (F1)");
        Consumable stamPot; stamPot.restoreMag[kRestoreStamina] = 40.0f; stamPot.value = 20.0f; stamPot.weight = 0.5f;
        LootInv none = melee;
        const auto s1 = ScoreConsumable(stamPot, 10, none);
        Check(s1.take && s1.takeCount == DefaultLootTuning().staminaTarget, "stamina potion need: takes the shortfall");
        LootInv after = none; after.restore[kRestoreStamina] += s1.takeCount;   // what the take does to the stock read
        Check(!ScoreConsumable(stamPot, 10, after).take && ScoreConsumable(stamPot, 10, after).score < s1.score, "a take lowers the need (stock = item read)");
        Consumable foodBuff; foodBuff.food = true; foodBuff.fx.push_back(PotionFx{ BuffKind::ResistFire, 30.0f, 60.0f, -1 }); foodBuff.value = 5.0f; foodBuff.weight = 0.3f;
        Check(ScoreConsumable(foodBuff, 1, melee).take, "a food's buff kinds still count (both sides read them)");

        Consumable resist; resist.fx.push_back(PotionFx{ BuffKind::ResistFrost, 50.0f, 60.0f, -1 }); resist.value = 30.0f; resist.weight = 0.5f;
        Check(ScoreConsumable(resist, 1, melee).take, "a buff kind IAUS drinks (resist): carried");
        Consumable breath; breath.fx.push_back(PotionFx{ BuffKind::WaterBreathing, 1.0f, 60.0f, -1 }); breath.value = 10.0f; breath.weight = 0.5f;
        Check(!ScoreConsumable(breath, 1, melee).take, "water breathing (not drunk): sale only");

        Consumable poison; poison.poison = true; poison.hostile = true; poison.poisonPower = 150.0f; poison.value = 10.0f; poison.weight = 0.5f;
        const auto p1 = ScoreConsumable(poison, 5, melee);
        Check(p1.take && p1.takeCount == DefaultLootTuning().poisonTarget, "poison: weapon user carries up to the target");
        LootInv caster; caster.caster = true; caster.capacity = 300.0f; caster.carried = 100.0f;
        Check(!ScoreConsumable(poison, 5, caster).take, "poison for a pure caster: sale only");
        Consumable drug = heal; drug.hostile = true;
        Check(!ScoreConsumable(drug, 5, melee).take, "a drug (hostile effects, no poison flag): no drink need");

        LootInv full = melee; full.carried = 300.0f;
        Check(!ScoreLootKind(LootKind::Equipment, full).take && ScoreLootKind(LootKind::Gold, full).take,
              "full pack: equipment left, weightless gold still taken");
        Check(ScoreLootKind(LootKind::Lockpicks, melee).take, "lockpicks below target: take");

        // F3: a default follower (everything stocked, no launcher, no weapon to charge) must not take all the categories.
        LootInv stockedAll = melee; stockedAll.restore = { 6, 4, 0 }; stockedAll.lockpicks = 10;
        int taken = 0; for (std::size_t i = 0; i < kLootKinds; ++i) if (ScoreLootKind(static_cast<LootKind>(i), stockedAll).take) ++taken;
        std::printf("  stocked default follower takes %d of %zu categories\n", taken, kLootKinds);
        Check(!ScoreLootKind(LootKind::Arrows, stockedAll).take &&
              !ScoreLootKind(LootKind::Bolts, stockedAll).take && !ScoreLootKind(LootKind::Ingredients, stockedAll).take &&
              !ScoreLootKind(LootKind::SoulGems, stockedAll).take && !ScoreLootKind(LootKind::Lockpicks, stockedAll).take,
              "stocked default follower leaves ammo, ingredients, gems, lockpicks (F2/F3)");
        // Soul gems: a USE value only while an enchanted weapon is below max charge (marth 2026-11-13).
        LootInv charger = stockedAll; charger.weaponChargeFrac = 0.4f;
        Check(ScoreLootKind(LootKind::SoulGems, charger).take && !ScoreLootKind(LootKind::SoulGems, stockedAll).take, "soul gems: taken for a weapon below 50% charge, else left");
        // marth 2026-11-13: cap em, and a weapon at or above 50% charge triggers no looting of gems.
        LootInv half = charger; half.weaponChargeFrac = 0.5f;
        Check(!ScoreLootKind(LootKind::SoulGems, half).take, "soul gems: a weapon at 50% charge does not trigger gem looting");
        LootInv capped = charger; capped.soulGems = LootTuning{}.soulGemTarget - 1;
        Check(ScoreLootKind(LootKind::SoulGems, capped).take, "soul gems: one short of the cap still taken");
        capped.soulGems = LootTuning{}.soulGemTarget;
        Check(!ScoreLootKind(LootKind::SoulGems, capped).take && ScoreLootKind(LootKind::SoulGems, capped).score == 0.0f, "soul gems: need drops to 0 at the cap");
    }

    // IAUS gem choice (iaus/GemWorth.h, fix/gem-picker): the armor-skill fix, row-gap invariant, elemental over drain, the favorite element tally,
    // the undead-context holy lean, swap margin (small wobbles only).
    void GemWorthRows() {
        std::printf("\n=== IAUS gem choice (GemWorth) ===\n");
        const GemTuning& t = DefaultGemTuning();
        auto gem = [](const char* gid, const char* name, std::uint8_t theme, std::uint8_t cls, std::uint8_t elements, bool armor, std::uint8_t level = 3) {
            return MakeGemFacts(gid, name, level, armor, false, true, theme, cls, elements, true);
        };
        // Sven: heavy armor + 2H, warrior. Auri: light armor + archery.
        GemOwner sven; sven.skills = GemSkillBit(1) | GemSkillBit(kGemSkillHeavyArmor); sven.skillRanks[1] = 3; sven.skillRanks[5] = 2;
        GemOwner auri; auri.skills = GemSkillBit(2) | GemSkillBit(kGemSkillLightArmor); auri.skillRanks[2] = 3;

        // B: Requiem / LoreRim reuse the vanilla Fortify Heavy / Light Armor records (MEO relabels the gem from the live record).
        const auto reusedHeavy = gem("fortifyheavyarmor", "Fortify Armor Rating", GemTheme::Martial, GemClass::Skill, 0, true);
        const auto reusedLight = gem("fortifylightarmor", "Fortify Armor Penetration", GemTheme::Roguish, GemClass::Skill, 0, true);
        const auto vanillaHeavy = gem("fortifyheavyarmor", "Fortify Heavy Armor", GemTheme::Martial, GemClass::Skill, 0, true);
        const auto twoHanded = gem("fortifytwohanded", "Fortify Two Handed", GemTheme::Martial, GemClass::Skill, 0, true);
        const auto archery = gem("fortifyarchery", "Fortify Archery", GemTheme::Martial, GemClass::Skill, 0, true);
        const auto stamina = gem("fortifystamina", "Fortify Stamina", GemTheme::Martial, GemClass::Linear, 0, true);
        Check(reusedHeavy.reusedSkill && reusedLight.reusedSkill && !vanillaHeavy.reusedSkill && vanillaHeavy.skill == kGemSkillHeavyArmor,
              "reused armor-skill record detected from gid vs live name (no list table); the vanilla name still reads as the skill");
        const float rh = ScoreGem(reusedHeavy, sven, false).score, r2h = ScoreGem(twoHanded, sven, false).score;
        const float rl = ScoreGem(reusedLight, auri, false).score, rArch = ScoreGem(archery, auri, false).score;
        std::printf("  sven: reused 'Armor Rating' %.2f, Two Handed %.2f, Stamina %.2f; auri: reused 'Armor Penetration' %.2f, Archery %.2f\n",
                    static_cast<double>(rh), static_cast<double>(r2h), static_cast<double>(ScoreGem(stamina, sven, false).score),
                    static_cast<double>(rl), static_cast<double>(rArch));
        Check(rh < r2h && rl < rArch, "armor-gem no longer dominant: a reused armor-skill gem ranks below his used combat skill");
        Check(rh < ScoreGem(stamina, sven, false).score, "a reused record ranks below an own-theme attribute gem by default");
        Check(ScoreGem(vanillaHeavy, sven, false).score < r2h, "a genuine armor-skill gem sits below a used combat skill (armorSkill row)");
        // F1 (review on 121edc4c): lopsided perk ranks never lift a row. Heavy Armor 9 ranks vs his used Two-Handed 0 ranks: the combat skill
        // still wins (the in-row spread 9 x subStep + 4 x levelStep stays below the smallest row gap).
        GemOwner lopsided = sven; lopsided.skillRanks[1] = 0; lopsided.skillRanks[5] = 9;
        const auto vanillaHeavy5 = gem("fortifyheavyarmor", "Fortify Heavy Armor", GemTheme::Martial, GemClass::Skill, 0, true, 5);
        const auto twoHanded1    = gem("fortifytwohanded", "Fortify Two Handed", GemTheme::Martial, GemClass::Skill, 0, true, 1);
        std::printf("  lopsided ranks (HA 9 / 2H 0): Heavy Armor L5 %.3f, Two Handed L1 %.3f\n",
                    static_cast<double>(ScoreGem(vanillaHeavy5, lopsided, false).score), static_cast<double>(ScoreGem(twoHanded1, lopsided, false).score));
        Check(ScoreGem(twoHanded1, lopsided, false).score > ScoreGem(vanillaHeavy5, lopsided, false).score,
              "lopsided ranks: Heavy Armor 9 ranks L5 stays below his used Two-Handed 0 ranks L1 (combat skill wins)");
        {
            const float rows[] = { t.firstHealth, t.combatSkill, t.armorSkill, t.lowTierSkill, t.offDirection, t.reusedSkill, t.weaponElemental,
                                   t.weaponLinear, t.absorb, t.armorOwnTheme, t.casterMartial, t.armorOther, t.nonCasterArcane, t.resist,
                                   t.stagger, t.control, t.otherClass, t.unknownFamily };
            float minGap = 1.0e9f;
            for (float a : rows) for (float b : rows) if (a > b && a - b < minGap) minGap = a - b;
            const float spread = 9.0f * t.subStep + 4.0f * t.levelStep;
            std::printf("  in-row spread %.3f vs smallest row gap %.3f\n", static_cast<double>(spread), static_cast<double>(minGap));
            Check(spread < minGap, "tuning invariant: 9 x subStep + 4 x levelStep < the smallest gap between two class rows");
            Check(t.subStep > 4.0f * t.levelStep, "tuning invariant: one sub-order step outranks the whole level span inside a row");
        }
        GemOwner svenLight = sven; svenLight.skills = GemSkillBit(1) | GemSkillBit(kGemSkillLightArmor);
        Check(ScoreGem(reusedHeavy, sven, false).score == ScoreGem(reusedHeavy, svenLight, false).score,
              "a reused record is direction-free: an armor-class flip does not move it (the 10-17 ping-pong input)");
        GemOwner mage; mage.caster = true; mage.skills = GemSkillBit(14);
        const auto magicka = gem("fortifymagicka", "Fortify Magicka", GemTheme::Arcane, GemClass::Linear, 0, true);
        Check(ScoreGem(reusedHeavy, mage, false).score < ScoreGem(magicka, mage, false).score, "a caster's Magicka beats a reused armor record");
        const auto health = gem("fortifyhealth", "Fortify Health", GemTheme::Martial, GemClass::Linear, 0, true);
        Check(ScoreGem(health, sven, true).score > r2h && ScoreGem(health, sven, false).score < r2h, "first Health above a used skill; a second one is not (ruling 3 kept)");

        // B: elemental damage above drain / absorb / plain on weapons.
        const auto fire  = gem("firedamage", "Fire", GemTheme::Fire, GemClass::Linear, 1, false);
        const auto frost = gem("frost", "Frost", GemTheme::Frost, GemClass::Linear, 2, false);
        const auto shock = gem("shockdamage", "Shock", GemTheme::Shock, GemClass::Linear, 4, false);
        const auto drain = gem("magickadamage", "Magicka", GemTheme::Drain, GemClass::Linear, 0, false);
        const auto absorb = gem("absorbhealth", "Absorb Health", GemTheme::Drain, GemClass::Absorb, 0, false);
        const auto sun   = gem("sundamage", "Sun", GemTheme::Holy, GemClass::Linear, 0, false);
        const float fF = ScoreGem(fire, sven, false).score;
        std::printf("  weapon: fire %.2f drain %.2f absorb %.2f sun %.2f\n", static_cast<double>(fF), static_cast<double>(ScoreGem(drain, sven, false).score),
                    static_cast<double>(ScoreGem(absorb, sven, false).score), static_cast<double>(ScoreGem(sun, sven, false).score));
        Check(fF > ScoreGem(drain, sven, false).score && fF > ScoreGem(absorb, sven, false).score && fF > ScoreGem(sun, sven, false).score,
              "elemental beats drain / absorb / plain on weapons");
        const auto drain5 = gem("magickadamage", "Magicka", GemTheme::Drain, GemClass::Linear, 0, false, 5);
        const auto fire1  = gem("firedamage", "Fire", GemTheme::Fire, GemClass::Linear, 1, false, 1);
        Check(ScoreGem(fire1, sven, false).score > ScoreGem(drain5, sven, false).score, "a level-1 elemental still beats a level-5 drain (row, not level)");

        // C: the favorite element (marth 11-30): a fire mage keeps fire on his knife; no favorite -> the elements tie on level.
        GemOwner fireMage = mage; fireMage.favoriteElement = kGemElementFire;
        const float mf = ScoreGem(fire, fireMage, false).score, mfr = ScoreGem(frost, fireMage, false).score;
        std::printf("  fire mage: fire %.2f frost %.2f shock %.2f\n", static_cast<double>(mf), static_cast<double>(mfr), static_cast<double>(ScoreGem(shock, fireMage, false).score));
        Check(mf > mfr && mf > ScoreGem(shock, fireMage, false).score, "gambit element lean: his favorite element wins the empty-socket pick");
        Check(GemSwapWins(mf, 10.0f, mfr, 10.0f, false, t), "the favorite clears the swap margin: frost on his knife is swapped for fire");
        const auto frost5 = gem("frost", "Frost", GemTheme::Frost, GemClass::Linear, 2, false, 5);
        Check(ScoreGem(fire1, fireMage, false).score > ScoreGem(frost5, fireMage, false).score, "the favorite is not 'highest damage wins': fire L1 > frost L5");
        Check(ScoreGem(fire, sven, false).score == ScoreGem(frost, sven, false).score, "no favorite: the elements tie (level / magnitude decide)");
        const auto chaos = gem("chaos", "Chaos", GemTheme::Arcane, GemClass::Linear, 7, false);
        Check(ScoreGem(chaos, fireMage, false).lean > 0.0f, "Chaos carries his element too");
        const auto resistFire = gem("resistfire", "Resist Fire", GemTheme::Fire, GemClass::Resist, 1, true);
        Check(ScoreGem(resistFire, fireMage, false).lean == 0.0f, "the favorite never leans an ARMOR resist gem");

        // F2 (review on 121edc4c): the favorite comes from his MAIN cast line; a cond.foe_weak_<element> row counts its condition's element
        // only, at a lower weight (no double count with its spell).
        {
            const GemElementRow battlemage[] = { { kGemElementFrost, kGemElementNone },   // Grand Battlemage: foe beyond 400 -> Destruction (frost)
                                                 { kGemElementFire, kGemElementFire } };   // foe weak to fire -> Fire
            Check(FavoriteElementOf(battlemage, std::size(battlemage), t) == kGemElementFrost,
                  "favorite element: Grand Battlemage frost main line + a foe_weak_fire row -> frost");
            const GemElementRow wizard[] = { { kGemElementFire, kGemElementFire },          // Wizard / Destruction line: foe weak to fire -> Fire
                                             { kGemElementShock, kGemElementNone } };       // foe any -> Destruction (shock)
            Check(FavoriteElementOf(wizard, std::size(wizard), t) == kGemElementShock, "favorite element: Destruction shock main line + a foe_weak_fire row -> shock");
            const GemElementRow twoWeak[] = { { kGemElementFire, kGemElementFire }, { kGemElementNone, kGemElementFire },
                                              { kGemElementFrost, kGemElementNone } };
            Check(FavoriteElementOf(twoWeak, std::size(twoWeak), t) == kGemElementFrost, "favorite element: two weakness rows still lose to one main row");
            const GemElementRow fireLine[] = { { kGemElementFire, kGemElementNone }, { kGemElementFire, kGemElementFire } };
            Check(FavoriteElementOf(fireLine, std::size(fireLine), t) == kGemElementFire, "favorite element: a fire main line stays fire");
            const GemElementRow tie[] = { { kGemElementShock, kGemElementNone }, { kGemElementFrost, kGemElementNone } };
            Check(FavoriteElementOf(tie, std::size(tie), t) == kGemElementFrost, "favorite element: a tie keeps the fire / frost / shock order");
            Check(FavoriteElementOf(nullptr, 0, t) == kGemElementNone, "favorite element: no rows -> no favorite");
            Check(t.favMainRowW > t.favWeakRowW, "tuning invariant: a main cast row weighs more than a weakness-exploit row");
        }

        // F4 (marth 11-30 "Undead location or recent fight"): the holy lean holds only in the undead context.
        Check(UndeadContext(true, 1.0e9f, t), "undead context: in an undead lair");
        Check(UndeadContext(false, 10.0f, t) && UndeadContext(false, t.holyAfterUndeadS, t), "undead context: inside the window after an undead fight");
        Check(!UndeadContext(false, t.holyAfterUndeadS + 1.0f, t) && !UndeadContext(false, 1.0e9f, t),
              "undead context ends: out of the lair and past the window (never fought undead = no lean)");
        GemOwner hunter = fireMage; hunter.holyLean = UndeadContext(true, 1.0e9f, t) ? 1.0f : 0.0f;
        const float hs = ScoreGem(sun, hunter, false).score, hf = ScoreGem(fire, hunter, false).score;
        std::printf("  undead context (fire favorite): sun %.3f fire %.3f\n", static_cast<double>(hs), static_cast<double>(hf));
        Check(hs > hf && GemSwapWins(hs, 10.0f, hf, 10.0f, false, t), "undead context: Sun beats (and swaps out) his favorite fire");
        GemOwner leftCrypt = fireMage; leftCrypt.holyLean = UndeadContext(false, t.holyAfterUndeadS + 1.0f, t) ? 1.0f : 0.0f;
        Check(ScoreGem(sun, leftCrypt, false).score < mf && GemSwapWins(mf, 10.0f, ScoreGem(sun, leftCrypt, false).score, 10.0f, false, t),
              "after the undead context ends his favorite fire wins back (and swaps the Sun out)");
        // F8: the holy lean clears the favorite at the level extremes (Sun L1 vs favorite fire L5).
        const auto sun1 = gem("sundamage", "Sun", GemTheme::Holy, GemClass::Linear, 0, false, 1);
        const auto fire5 = gem("firedamage", "Fire", GemTheme::Fire, GemClass::Linear, 1, false, 5);
        Check(GemSwapWins(ScoreGem(sun1, hunter, false).score, 10.0f, ScoreGem(fire5, hunter, false).score, 10.0f, false, t),
              "undead context: Sun L1 still swaps out a favorite fire L5");

        // Swap margin: a SMALL input wobble (one sub-order step, one perk rank) does not swap a gem out and back. It does not cover a change
        // of ROW (review F7, backlog): a genuine armor-skill gem whose armor direction flips is swapped out (checked below as the known gap).
        const auto stamRate = gem("fortifystaminarate", "Fortify Stamina Rate", GemTheme::Martial, GemClass::Linear, 0, true);
        const float inc = ScoreGem(stamRate, sven, false).score, cand = ScoreGem(stamina, sven, false).score;   // one sub-order step apart
        Check(cand > inc && !GemSwapWins(cand, 30.0f, inc, 20.0f, false, t), "swap margin holds: one sub-order step does not evict a socketed gem");
        GemOwner rankDrop = sven; rankDrop.skillRanks[1] = 2;   // a one-tick perk-rank wobble on his used skill
        // The socketed Two Handed drops one rank for a tick; a loose gem of another family that scored level with it before must not evict it.
        Check(!GemSwapWins(ScoreGem(twoHanded, sven, false).score, 10.0f, ScoreGem(twoHanded, rankDrop, false).score, 10.0f, false, t),
              "swap margin holds against a one-perk-rank wobble");
        Check(ScoreGem(vanillaHeavy, sven, false).score - ScoreGem(vanillaHeavy, svenLight, false).score > t.swapMargin,
              "KNOWN GAP (backlog F7): a genuine armor-skill gem's direction flip is a row change the margin does not cover");
        const auto two4 = gem("fortifytwohanded", "Fortify Two Handed", GemTheme::Martial, GemClass::Skill, 0, true, 4);
        Check(GemSwapWins(ScoreGem(two4, sven, false).score, 20.0f, r2h, 15.0f, true, t), "the same family still upgrades on level with no margin");
        Check(!GemSwapWins(r2h, 15.0f, r2h, 15.0f, true, t), "an identical gem never swaps");
        Check(t.favoriteW > t.swapMargin &&
              t.weaponLinear + t.holyLeanW + 1.0f * t.levelStep > t.weaponElemental + t.favoriteW + 5.0f * t.levelStep + t.swapMargin,
              "tuning invariants: the favorite clears the margin; the holy lean clears the favorite across the level span (L1 vs L5)");
    }
}

// field 11-17f (Jesper, "spell stuttering"): the cast-delivery bounds are rows of the one tuning table. The bounds themselves live in the cast layer
// (CastOn / HealRoad / Hands / OffenseApproach, engine-bound), so what this checks is the table: shipped values, `t.<name>` setters, and the range guard.
void CastStutterRows() {
    std::printf("\n=== field 11-17f: cast-delivery bound rows ===\n");
    Tuning t = ShippedTuning();
    Check(t.occludedClaimReleaseSec == t.occlusionHoldSec, "occluded-claim release: ships at the pick's own occlusion hold, so claim and pick give up together");
    Check(t.offenseApproachBackoffSec > 3.0f && t.sharedRadiusMarginUnits > 0.0f && t.preemptFireSettleSec > 0.0f, "shipped rows are on (placeholders)");
    std::string why;
    Check(SetTuningScalar(t, "t.occClaimRelease", 7.0f, &why) && t.occludedClaimReleaseSec == 7.0f, "t.occClaimRelease sets occludedClaimReleaseSec");
    Check(SetTuningScalar(t, "t.offApproachBackoff", 9.0f, &why) && t.offenseApproachBackoffSec == 9.0f, "t.offApproachBackoff sets offenseApproachBackoffSec");
    Check(SetTuningScalar(t, "t.sharedRadiusMargin", 150.0f, &why) && t.sharedRadiusMarginUnits == 150.0f, "t.sharedRadiusMargin sets sharedRadiusMarginUnits");
    Check(SetTuningScalar(t, "t.preemptSettle", 0.0f, &why) && t.preemptFireSettleSec == 0.0f, "t.preemptSettle 0 = off");
    Check(SetTuningScalar(t, "t.offApproachDropCap", 2.0f, &why) && t.offenseApproachDropCap == 2.0f, "t.offApproachDropCap sets offenseApproachDropCap");
    Check(!SetTuningScalar(t, "t.occClaimRelease", -1.0f, &why), "a negative bound is refused");
}


// ABI v46 adoption (cast/SeatRows.h): the pure parts. A row is seated on its own bit AND TypeEquip, only from ABI 46; the need of a
// target; the zero-effect reading rules.
static void SeatRowRules() {
    using namespace MFO::SeatRows;
    const std::uint32_t all = (1u << 10) | (1u << 11) | (1u << 12) | (1u << 13) | kTypeEquipBit;
    Check(RowSeated(46, all, Row::Stagger) && RowSeated(46, all, Row::Disarm) && RowSeated(46, all, Row::TargetEffect) && RowSeated(46, all, Row::Paralyze),
          "v46: every hostile row is seated on its bit and TypeEquip");
    Check(!RowSeated(45, all, Row::Disarm), "v46: below ABI 46 no row is seated, whatever the mask says (an older Harbinger)");
    Check(!RowSeated(46, 0, Row::Stagger), "v46: an empty coverage seats nothing");
    Check(!RowSeated(46, all & ~kTypeEquipBit, Row::Paralyze), "v46: the row bit without TypeEquip is not served");
    Check(!RowSeated(46, (1u << 11) | kTypeEquipBit, Row::Stagger) && RowSeated(46, (1u << 11) | kTypeEquipBit, Row::Disarm),
          "v46: a row is seated by its OWN bit only");
    Check(NeedMet(Need::Weapon, true, false) && !NeedMet(Need::Weapon, false, true), "v46: Disarm needs a droppable right-hand weapon");
    Check(NeedMet(Need::Summoned, false, true) && !NeedMet(Need::Summoned, true, false), "v46: Command needs a summoned target");
    Check(NeedMet(Need::None, false, false), "v46: a row with no need always passes");
    {   // the zero-effect reading (review F2 / F3)
        ReadInput w; w.keyedDurationSec = 20.0f; w.ageSec = 3.0f;
        Check(Judge(w) == Reading::Zero, "zero-effect: a lasting keyed effect absent after the settle time reads Zero");
        w.landed = true;
        Check(Judge(w) == Reading::Landed, "zero-effect: the effect on the target reads Landed");
        w.landed = false; w.ageSec = 1.0f;
        Check(Judge(w) == Reading::Inconclusive, "zero-effect: read before the settle time is inconclusive");
        w.ageSec = 7.0f;
        Check(Judge(w) == Reading::Inconclusive, "zero-effect: read after the upper age is inconclusive");
        w.ageSec = 3.0f; w.keyedDurationSec = 3.5f;
        Check(Judge(w) == Reading::Inconclusive, "zero-effect: a duration that may already have ended (age + margin) is inconclusive");
        w.keyedDurationSec = 0.0f;
        Check(Judge(w) == Reading::Inconclusive, "zero-effect: an instant keyed effect is never judged");
        w.keyedDurationSec = 20.0f; w.concentration = true;
        Check(Judge(w) == Reading::Inconclusive, "zero-effect: a concentration spell is never judged");
        w.concentration = false; w.otherHostileInstant = true;
        Check(Judge(w) == Reading::Inconclusive, "zero-effect: a spell with another hostile instant effect is never judged");
        ReadInput d; d.disarm = true; d.ageSec = 3.0f; d.landed = false;
        Check(Judge(d) == Reading::Zero, "zero-effect: Disarm with the weapon still in the right hand reads Zero (instant is fine for Disarm)");
        d.hadSubject = false;
        Check(Judge(d) == Reading::Inconclusive, "zero-effect: Disarm with no weapon seen at the fire reads nothing");
        int z = 0;
        z = Tally(z, Reading::Zero);
        Check(z < kZerosToHold, "zero-effect: one zero reading holds nothing (a miss or one resist)");
        z = Tally(z, Reading::Inconclusive);
        Check(z == 1, "zero-effect: an inconclusive reading leaves the count");
        z = Tally(z, Reading::Landed);
        Check(z == 0, "zero-effect: a landed reading resets the count");
        z = Tally(Tally(z, Reading::Zero), Reading::Zero);
        Check(z >= kZerosToHold, "zero-effect: two consecutive zero readings hold the pair");
    }
    HoldLedger h;
    Check(!h.Held(1, 2, 3), "zero-effect: nothing held at the start");
    Check(h.Hold(1, 2, 3) && !h.Hold(1, 2, 3), "zero-effect: the first hold is new (logged once), the repeat is not");
    Check(h.Held(1, 2, 3) && !h.Held(1, 2, 4) && !h.Held(1, 9, 3) && !h.Held(7, 2, 3), "zero-effect: the hold is per follower, spell AND target");
    h.Hold(1, 2, 4);
    h.ClearFollower(1);
    Check(!h.Held(1, 2, 3) && h.Size(1) == 0, "zero-effect: the hold ends with the fight (the follower's pairs)");
}

// 86e3e89w7 S1 (cast/SummonRule.h): THE WANT-1 EQUIVALENCE PROOF. OldGate is a literal transcription of cast/Summon.cpp
// SummonGate at origin/main 108b8068 (:202-275), with its engine reads as inputs: (1) CasterHasLiveSummon (unread mirror = true,
// else "any own summon/reanimate effect whose commanded actor is live"), (2) Landing = an own SummonCreatureEffect appearing, or
// no own SummonCreatureEffect at all while our own cast is inside appear + 1 s, (3) Limit = !noCap && listed + pending >= limit.
// Judge(facts, 1) must give the same verdict for EVERY combination below (counts 0..3, the cast-time count 0..3, both bools).
namespace {
    using SRVerdict = MFO::SummonRule::Verdict;
    SRVerdict OldGate(bool a_read, bool a_anyOwnLive, bool a_ownAppearing, bool a_ownEffect, bool a_castYoung, int a_listed,
                    int a_pending, int a_limit, bool a_noCap) {
        if (!a_read || a_anyOwnLive) return SRVerdict::Live;                    // 1. CasterHasLiveSummon
        if (a_ownAppearing || (!a_ownEffect && a_castYoung)) return SRVerdict::Landing;   // 2.
        if (!a_noCap && a_listed + a_pending >= a_limit) return SRVerdict::Limit;          // 3.
        return SRVerdict::Clear;
    }
}
static void SummonRuleRows() {
    using MFO::SummonRule::SummonFacts; using MFO::SummonRule::Judge; using MFO::SummonRule::VerdictName;
    using MFO::SummonRule::EffectiveWant; using MFO::SummonRule::kSummonCountMax;
    using Verdict = MFO::SummonRule::Verdict;
    int cases = 0, diffs = 0;
    for (int ownLive = -1; ownLive <= 3; ++ownLive)
    for (int ownApp = 0; ownApp <= 2; ++ownApp)
    for (int ownEff = 0; ownEff <= 3; ++ownEff)
    for (int atCast = 0; atCast <= 3; ++atCast)
    for (int young = 0; young <= 1; ++young)
    for (int listed = 0; listed <= 3; ++listed)
    for (int pending = 0; pending <= 2; ++pending)
    for (int limit = 0; limit <= 3; ++limit)
    for (int noCap = 0; noCap <= 1; ++noCap) {
        SummonFacts f;
        f.ownLive = ownLive; f.ownAppearing = ownApp; f.ownEffects = ownEff; f.ownEffectsAtCast = atCast; f.castYoung = young != 0;
        f.listed = listed; f.otherPending = pending; f.limit = limit; f.noCap = noCap != 0;
        const Verdict now = Judge(f, 1);
        const Verdict old = OldGate(ownLive >= 0, ownLive > 0, ownApp > 0, ownEff > 0, young != 0, listed, pending, limit, noCap != 0);
        ++cases;
        if (now != old) {
            if (++diffs <= 5)
                std::printf("  WANT-1 DIFF: live %d app %d eff %d atCast %d young %d listed %d pending %d limit %d noCap %d: judge %s, old %s\n",
                            ownLive, ownApp, ownEff, atCast, young, listed, pending, limit, noCap, VerdictName(now), VerdictName(old));
        }
        // A want of 0 or below is read as 1 (a corrupt count is never "zero creatures").
        if (Judge(f, 0) != now || Judge(f, -3) != now) ++diffs;
    }
    std::printf("summon rule: want 1 vs the old gate over %d input combinations: %d difference(s)\n", cases, diffs);
    Check(diffs == 0, "summon rule: Judge(facts, 1) == the old SummonGate in EVERY case (want 1 is today's behaviour)");

    // The count itself.
    SummonFacts f;
    f.ownLive = 1; f.ownEffects = 1; f.ownEffectsAtCast = 0; f.listed = 1; f.limit = 2;
    Check(Judge(f, 1) == Verdict::Live,  "summon rule: one live, count 1 -> Live (no second)");
    Check(Judge(f, 2) == Verdict::Clear, "summon rule: one live, count 2, limit 2 -> Clear (cast the second)");
    f.limit = 1;
    Check(Judge(f, 2) == Verdict::Limit, "summon rule: one live, count 2, limit 1 -> Limit (effective cap = min(count, limit))");
    f.limit = 2; f.ownLive = 2; f.ownEffects = 2; f.listed = 2;
    Check(Judge(f, 2) == Verdict::Live,  "summon rule: two live, count 2 -> Live");
    Check(Judge(f, kSummonCountMax) == Verdict::Live, "summon rule: two live, count max, limit 2 -> Live (max = the limit)");
    f.limit = 3;
    Check(Judge(f, kSummonCountMax) == Verdict::Clear, "summon rule: two live, count max, limit 3 -> Clear (max follows the limit)");
    f.noCap = true; f.limit = 2;
    Check(Judge(f, kSummonCountMax) == Verdict::Live, "summon rule: max under the engine's skip-cap flag stays the computed limit, never unbounded");
    f.limit = 0; f.ownLive = 0; f.ownEffects = 0; f.listed = 0;
    Check(Judge(f, kSummonCountMax) == Verdict::Clear, "summon rule: max with a limit of 0 and the cap skipped still wants one (never 'zero creatures')");
    Check(EffectiveWant(9, 2) == 7 && EffectiveWant(7, 2) == 7 && EffectiveWant(kSummonCountMax, 5) == 5, "summon rule: explicit counts clamp to 1..7; max = the limit");

    // THE CAST FLOOR (plan 3.1 / trap 4): at count 2 the first creature is up when the second is cast, so "no own effect" does not
    // cover the gap; the own-effect count must have risen above the count at the cast.
    SummonFacts g;
    g.ownLive = 1; g.ownEffects = 1; g.ownEffectsAtCast = 1; g.castYoung = true; g.listed = 1; g.limit = 3;
    Check(Judge(g, 3) == Verdict::Landing, "summon rule: count 3, cast two young and its effect not shown yet -> Landing (no third cast)");
    g.ownEffects = 2;
    Check(Judge(g, 3) == Verdict::Clear,   "summon rule: count 3, cast two's effect shown (and resolved) -> Clear for the third");
    g.ownEffects = 1; g.castYoung = false;
    Check(Judge(g, 3) == Verdict::Clear,   "summon rule: the floor ends with the appear window");
    g.castYoung = true;
    Check(Judge(g, 1) == Verdict::Live,    "summon rule: the count-2+ floor never changes a count-1 answer (Live first)");
    SummonFacts h;   // count 1, a dead own effect lingering at the cast, the new one not shown: the OLD answer (no floor), kept
    h.ownLive = 0; h.ownEffects = 1; h.ownEffectsAtCast = 1; h.castYoung = true; h.listed = 1; h.limit = 2;
    Check(Judge(h, 1) == Verdict::Clear && Judge(h, 2) == Verdict::Landing,
          "summon rule: the count floor applies from count 2; count 1 keeps the old 'no own effect' floor exactly");
}

// ABI v47 FIRE ONCE (cast/SeatRows.h FireOnceServed) and the A1 party-fight hold (cast/PartyGap.h Holds): the pure rules.
static void FireOnceAndPartyGapRules() {
    using namespace MFO::SeatRows;
    // EngineRow ordinals: NoRow0 Unknown1 Offensive2 Restore3 Stagger4 Disarm5 TargetEffect6 Paralyze7 Script8 Ward9 Summon10 Cloak11
    // Light12 Invisibility13 BoundItem14 Armor15 Reanimate16 (static_assert-ed against the enum in cast/BuffRoad.cpp).
    const std::uint32_t kScript = 1u << 8, kRestore = 1u << 3, kOffensive = 1u << 2, kUnknown = 1u << 1, kNoRow = 1u << 0;
    const std::uint32_t kReanimate = 1u << 16, kDisarm = 1u << 5;
    const std::uint32_t covScriptRestore = (1u << 9) | (1u << 0) | kFireOnceBit;   // Script + Restore seats, FireOnce
    Check(FireOnceServed(47, covScriptRestore, kScript | kRestore), "fire-once: Mystic Wind (Script + Restore) is served with both seat bits and the flag bit");
    Check(!FireOnceServed(46, covScriptRestore, kScript | kRestore), "fire-once: below ABI 47 nothing is served, whatever the coverage says (an older Harbinger ignores the bit)");
    Check(!FireOnceServed(47, covScriptRestore & ~kFireOnceBit, kScript | kRestore), "fire-once: without kCastSeat_FireOnce nothing is served");
    Check(!FireOnceServed(47, (1u << 9) | kFireOnceBit, kScript | kRestore), "fire-once: a candidate row WITHOUT its own seat bit (Restore) is not served");
    Check(!FireOnceServed(47, (1u << 0) | kFireOnceBit, kScript | kRestore), "fire-once: the other candidate (Script) missing is not served either");
    Check(FireOnceServed(47, (1u << 1) | (1u << 0) | kFireOnceBit, kRestore | kOffensive), "fire-once: Restore + Offensive each on their own bit");
    Check(!FireOnceServed(47, covScriptRestore, kUnknown | kScript), "fire-once: an Unknown row has no seat and is never served");
    Check(FireOnceServed(47, covScriptRestore, kNoRow | kScript), "fire-once: a rowless effect is served as Script");
    Check(!FireOnceServed(47, (1u << 11) | kFireOnceBit, kDisarm), "fire-once: a v46 hostile row needs TypeEquip too");
    Check(FireOnceServed(47, (1u << 11) | kTypeEquipBit | kFireOnceBit, kDisarm), "fire-once: a v46 hostile row with its bit and TypeEquip is served");
    Check(!FireOnceServed(47, (1u << 14) | (1u << 9) | kFireOnceBit, kReanimate | kScript), "fire-once: a Reanimate candidate needs a corpse claim (not promised by the chooser)");
    Check(FireOnceServed(47, (1u << 14) | (1u << 9) | kFireOnceBit, kReanimate | kScript, /*a_corpseClaim=*/true), "fire-once: a Reanimate candidate with a corpse claim is served");
    Check(!FireOnceServed(47, ~0u, 1u << 17), "fire-once: a row bit past the table is not served");
    Check(FireOnceServed(47, kFireOnceBit, 0), "fire-once: no row to ask about = the support gate alone (the bridge's FireOnceSupported)");

    using MFO::PartyGap::Holds;
    Check(Holds(true, false, true, true),   "party gap: a buff on the combat table, no own controller, controller the only missing gate: HELD");
    Check(!Holds(true, false, false, true), "party gap: a heal (not Buff-kind) is never held, it keeps the instant road (D1)");
    Check(!Holds(true, true, true, true),   "party gap: with his own controller the claim road serves it, nothing is held");
    Check(!Holds(false, false, true, true), "party gap: off the combat table (out of combat) nothing is held, the substrate road owns it");
    Check(!Holds(true, false, true, false), "party gap: a shape no claim road serves (another gate missing) keeps the road it declares");
    using MFO::PartyGap::OnlyGate;
    // F1: concentration shapes ChooseBuffRoad answers DirectNoSeat (buff concentration at an ally; non-Self concentration at self;
    // ambiguous-row concentration at self) are held in the gap when the concentration claim's gates are open
    Check(Holds(true, false, true, OnlyGate(false, true, true)),  "party gap: a concentration buff at an ally, claim gates open, no controller: HELD");
    Check(Holds(true, false, true, OnlyGate(false, true, true)),  "party gap: non-Self concentration at self, claim gates open, no controller: HELD");
    Check(Holds(true, false, true, OnlyGate(false, true, true)),  "party gap: ambiguous-row concentration at self, claim gates open, no controller: HELD");
    Check(!Holds(true, false, true, OnlyGate(false, true, false)), "party gap: a concentration cast with a claim gate closed (Harbinger absent) keeps its road");
    Check(!Holds(true, false, true, OnlyGate(false, false, true)), "party gap: a non-concentration cast is not helped by the concentration gates");
    Check(!Holds(true, true, true, OnlyGate(false, true, true)),   "party gap: concentration with his own controller: unchanged, not held");
}

    // ── SKILL GRANT (iaus/SkillGrant.h, fix/progression-auto-skill, marth 2026-11-30) ──────────────────────────────────────────────
    // Class rows hand-built from classes/ClassTable.cpp (weapon sets, flags, declared cast-row roles -> school), the simulator's way.
    namespace SG = MFO::Iaus::SkillGrant;
    SG::ClassRow SgRow(SG::Line a_line, SG::Root a_root, std::uint16_t a_w, std::array<std::uint8_t, 5> a_own = {}, std::array<std::uint8_t, 5> a_parent = {}) {
        SG::ClassRow r; r.valid = true; r.line = a_line; r.root = a_root; r.weapons = a_w; r.ownSchoolRows = a_own; r.parentSchoolRows = a_parent; return r;
    }
    // schools: Alteration, Conjuration, Destruction, Illusion, Restoration
    constexpr std::uint16_t kSgArcherSet = SG::Wpn::kOneHand | SG::Wpn::kBow | SG::Wpn::kCrossbow;
    constexpr std::uint16_t kSgThiefSet = SG::Wpn::kDagger | SG::Wpn::kBow;
    constexpr std::uint16_t kSgMelee1H2H = SG::Wpn::kOneHand | SG::Wpn::kTwoHand;
    SG::ClassRow SgWitchhunter() { return SgRow(SG::Line::Hybrid, SG::Root::Ranged, kSgArcherSet, { 1, 0, 0, 0, 0 }, { 2, 0, 1, 1, 0 }); }   // own Paralyze; parent Warlock
    SG::ClassRow SgScout()       { return SgRow(SG::Line::Hybrid, SG::Root::Ranged, kSgArcherSet, { 0, 0, 0, 0, 2 }, { 0, 0, 0, 0, 3 }); }   // own Heal x2; parent Healer
    // review F2: Ranged T4s built from hybrids (ClassTable.cpp: Jaqspur 2 of Ranger / Scout / Witchhunter, Nightingale Master Thief + Witchhunter;
    // no own cast rows). parentSchoolRows = what GrantClassRow's CollectCastingParents sums: Scout own Heal x2 + its Healer parent (Resto x3),
    // Witchhunter own Paralyze + its Warlock parent {2,0,1,1,0}.
    SG::ClassRow SgJaqspur() { auto r = SgRow(SG::Line::Ranged, SG::Root::Ranged, kSgArcherSet, {}, { 3, 0, 1, 1, 5 }); r.hybridParent = true; return r; }
    SG::ClassRow SgNightingale() {
        auto r = SgRow(SG::Line::Ranged, SG::Root::Ranged, kSgThiefSet, {}, { 3, 0, 1, 1, 0 });
        r.hybridParent = true; r.sneaks = true; return r;
    }
    SG::ClassRow SgThief() { auto r = SgRow(SG::Line::Ranged, SG::Root::Ranged, kSgThiefSet); r.sneaks = true; r.dark = true; r.steals = true; r.picksLocks = true; return r; }
    SG::ClassRow SgWarrior()     { return SgRow(SG::Line::Melee, SG::Root::Melee, kSgMelee1H2H); }
    SG::ClassRow SgEvoker()      { return SgRow(SG::Line::Mage, SG::Root::Mage, SG::Wpn::kDagger | SG::Wpn::kStaff, { 0, 0, 2, 0, 0 }); }
    SG::GrantIn SgOn(const SG::ClassRow& a_c) { SG::GrantIn in; in.classesOn = true; in.equipped = a_c; in.skill.fill(20.0f); return in; }
    float SgMagic(const SG::Vec& a_w) { float t = 0.0f; for (std::size_t s = 0; s < SG::kGrantSchools; ++s) t += a_w[SG::SchoolSkill(s)]; return t; }
    void SgShow(const char* a_title, const SG::GrantOut& a_o) { std::printf("  [grant] %s: %s\n", a_title, SG::Explain(a_o, 10).c_str()); }

    void SkillGrantRows() {
        std::printf("\n=== SKILL GRANT (iaus/SkillGrant.h: class base, mastered pull + true path, usage, crafting, perk order) ===\n");
        using S = SG::Skill;
        auto W = [](const SG::GrantOut& o, S s) { return o.w[SG::I(s)]; };
        {   // hybrids: magic + archery, never heavy armor
            const auto wh = SG::Grant(SgOn(SgWitchhunter())); SgShow("Witchhunter", wh);
            const auto sc = SG::Grant(SgOn(SgScout()));       SgShow("Scout", sc);
            Check(wh.any && W(wh, S::Archery) > 0.15f && SgMagic(wh.w) >= 0.25f && W(wh, S::Alteration) > 0.0f,
                  "SkillGrant: a Witchhunter gets Archery and its magic schools (Alteration from its rows + the Warlock parent)");
            Check(W(wh, S::HeavyArmor) == 0.0f && W(sc, S::HeavyArmor) == 0.0f && W(wh, S::LightArmor) > 0.0f,
                  "SkillGrant: the archer-set hybrids (Ranged root, backup 1H) get Light armor, never Heavy");
            Check(W(wh, S::OneHanded) < W(wh, S::Archery) * 0.5f, "SkillGrant: the archer set's 1H is a backup weight, well under Archery");
            Check(sc.any && W(sc, S::Restoration) > 0.15f && W(sc, S::Archery) > 0.15f, "SkillGrant: a Scout gets Restoration and Archery");
            const float wt = SG::FitOf(SgWitchhunter())[SG::I(S::Archery)];
            SG::ClassRow few = SgRow(SG::Line::Hybrid, SG::Root::Melee, kSgMelee1H2H, { 0, 0, 1, 0, 0 });
            const auto fit = SG::FitOf(few); float tot = 0.0f; for (float x : fit) tot += x;
            Check(wt > 0.0f && fit[SG::I(S::Destruction)] / tot >= SG::kGrantTuning.hybridMagicFloor - 1e-4f,
                  "SkillGrant: a hybrid with one declared cast row still holds the hybrid magic floor");
        }
        {   // thief skills
            const auto th = SG::Grant(SgOn(SgThief())); SgShow("Thief", th);
            Check(W(th, S::Sneak) > 0.05f && W(th, S::Pickpocket) > 0.04f && W(th, S::Lockpicking) > 0.04f,
                  "SkillGrant: a sneak class gets Sneak, Pickpocket and Lockpicking");
            const auto wa = SG::Grant(SgOn(SgWarrior()));
            Check(W(wa, S::Sneak) == 0.0f && W(wa, S::Pickpocket) == 0.0f, "SkillGrant: a Warrior gets no thief skills");
            SG::ClassRow nb = SgRow(SG::Line::Hybrid, SG::Root::Melee, kSgMelee1H2H, { 2, 0, 1, 1, 0 }); nb.dark = true;
            const auto n = SG::Grant(SgOn(nb));
            Check(W(n, S::Sneak) > 0.0f && W(n, S::Pickpocket) == 0.0f, "SkillGrant: a dark (light-only) class sneaks, no pickpocket");
        }
        {   // crafting for everyone, minor, under the ceiling
            bool all = true;
            for (const auto& c : { SgWitchhunter(), SgThief(), SgWarrior(), SgEvoker() }) {
                const auto o = SG::Grant(SgOn(c));
                const float craft = W(o, S::Smithing) + W(o, S::Enchanting) + W(o, S::Alchemy);
                all = all && craft > 0.0f && craft <= SG::kGrantTuning.craftShare + 1e-4f && W(o, S::Smithing) > 0.0f && W(o, S::Alchemy) > 0.0f;
            }
            Check(all, "SkillGrant: every class gets a minor crafting share (Smithing, Enchanting, Alchemy), at most craftShare");
            auto in = SgOn(SgWarrior()); in.skill[SG::I(S::Smithing)] = 60.0f;
            const auto o = SG::Grant(in);
            Check(W(o, S::Smithing) == 0.0f && W(o, S::Alchemy) > 0.0f, "SkillGrant: a crafting skill at the ceiling takes no crafting share");
            auto offIn = SG::GrantIn{}; offIn.skill.fill(20.0f); offIn.list[SG::I(S::OneHanded)] = 0.5f; offIn.list[SG::I(S::HeavyArmor)] = 0.5f;
            const auto off = SG::Grant(offIn);
            Check(W(off, S::Alchemy) > 0.0f, "SkillGrant: crafting rides the classes-off path too");
        }
        {   // mastered: a minor pull + the true path
            auto in = SgOn(SgWarrior());
            const auto plain = SG::Grant(in);
            in.mastered = { SgEvoker() };
            const auto m = SG::Grant(in); SgShow("Warrior, mastered Evoker", m);
            Check(W(plain, S::Destruction) == 0.0f && W(m, S::Destruction) > 0.0f && W(m, S::Destruction) <= SG::kGrantTuning.masteredShare + 1e-4f,
                  "SkillGrant: a mastered class pulls a minor share (no more than masteredShare)");
            Check(m.baseShare > 0.5f && W(m, S::OneHanded) + W(m, S::TwoHanded) > W(m, S::Destruction),
                  "SkillGrant: the equipped class keeps the majority");
            Check(m.path[SG::I(S::Destruction)] >= 1.0f, "SkillGrant: the true path reads his mastered direction (Destruction)");
            // the lean: a Spellsword-like hybrid with Destruction AND Illusion rows, mastered Evoker -> Destruction leans above Illusion
            SG::ClassRow h = SgRow(SG::Line::Hybrid, SG::Root::Melee, kSgMelee1H2H, { 0, 0, 1, 1, 0 });
            auto hi = SgOn(h); const auto h0 = SG::Grant(hi);
            hi.mastered = { SgEvoker() }; const auto h1 = SG::Grant(hi);
            Check(std::abs(W(h0, S::Destruction) - W(h0, S::Illusion)) < 1e-5f && W(h1, S::Destruction) > W(h1, S::Illusion) * 1.2f,
                  "SkillGrant: the true path leans the equipped class's own schools toward his mastered direction");
            // sibling near-tie broken by the true path: a Warrior (1H / 2H) with mastered Knight-like 1H class
            auto wi = SgOn(SgWarrior()); wi.skill[SG::I(S::TwoHanded)] = 22.0f;   // 2H 2 points ahead
            const auto w0 = SG::Grant(wi);
            wi.mastered = { SgRow(SG::Line::Melee, SG::Root::Melee, SG::Wpn::kOneHand | SG::Wpn::kShield) };
            const auto w1 = SG::Grant(wi);
            Check(W(w0, S::TwoHanded) > 0.0f && W(w0, S::OneHanded) == 0.0f && W(w1, S::OneHanded) > 0.0f && W(w1, S::TwoHanded) == 0.0f,
                  "SkillGrant: his true path breaks a near-tie between sibling weapons");
        }
        {   // usage pushes a used school, never adds an unfitted one
            auto in = SgOn(SgWitchhunter());
            const auto a = SG::Grant(in);
            in.use.spellsKnown[2] = 4;   // Destruction x4
            const auto b = SG::Grant(in);
            Check(W(b, S::Destruction) > W(a, S::Destruction) * 1.5f, "SkillGrant: usage pushes a school he uses (Destruction known)");
            auto wi = SgOn(SgWarrior()); wi.use.spellsKnown[4] = 6;   // a Warrior who knows Restoration
            Check(W(SG::Grant(wi), S::Restoration) == 0.0f, "SkillGrant: usage never adds a skill his class does not fit");
            auto ar = SgOn(SgWarrior()); ar.skill[SG::I(S::HeavyArmor)] = 25.0f; ar.use.lightWorn = 4;   // heavy 5 ahead, wears light
            const auto o = SG::Grant(ar);
            Check(W(o, S::LightArmor) > 0.0f && W(o, S::HeavyArmor) == 0.0f, "SkillGrant: the armor he wears wins the sibling pick within siblingUseBonus");
            auto ev = SgOn(SgRow(SG::Line::Mage, SG::Root::Mage, SG::Wpn::kUnrestricted)); ev.use.spellsKnown[1] = 4;   // T1 Mage, conjurer by use
            const auto t1 = SG::Grant(ev);
            Check(W(t1, S::Conjuration) > W(t1, S::Alteration) * 1.5f, "SkillGrant: a T1 Mage (no declared school) grows the school he uses");
        }
        {   // the base: a class with no Progression list still gets points; classes off uses the list
            const auto c = SG::Grant(SgOn(SgThief()));
            Check(c.any && c.fromClass, "SkillGrant: an equipped class with NO Progression-tab list still grants");
            SG::GrantIn off; off.skill.fill(20.0f);
            off.list[SG::I(S::OneHanded)] = 0.5f; off.list[SG::I(S::Block)] = 0.3f; off.list[SG::I(S::HeavyArmor)] = 0.2f;
            const auto o = SG::Grant(off); SgShow("classes off, list 1H/Block/Heavy", o);
            float other = 0.0f;
            for (std::size_t s = 0; s < SG::kSkills; ++s)
                if (s != SG::I(S::OneHanded) && s != SG::I(S::Block) && s != SG::I(S::HeavyArmor) && s != SG::I(S::Smithing) && s != SG::I(S::Enchanting) && s != SG::I(S::Alchemy)) other += o.w[s];
            Check(o.any && !o.fromClass && other == 0.0f && W(o, S::OneHanded) > W(o, S::Block) && W(o, S::Block) > W(o, S::HeavyArmor),
                  "SkillGrant: classes off, the Progression list is the base (its order kept) plus crafting");
            off.mastered = { SgEvoker() };   // ignored with classes off
            Check(W(SG::Grant(off), S::Destruction) == 0.0f, "SkillGrant: classes off, mastered classes are not read");
            SG::GrantIn none; none.skill.fill(20.0f);
            Check(!SG::Grant(none).any, "SkillGrant: no class and no list = no grant");
        }
        {   // perks: the same weights rank the trees
            const auto wh = SG::Grant(SgOn(SgWitchhunter()));
            const auto order = SG::PerkTreeOrder(wh.w);
            const bool heavy = std::find(order.begin(), order.end(), SG::I(S::HeavyArmor)) != order.end();
            Check(!order.empty() && (order[0] == SG::I(S::Archery) || order[0] == SG::I(S::Alteration)) && !heavy,
                  "SkillGrant perks: a Witchhunter's first perk tree is Archery or Alteration, never Heavy Armor");
            const auto th = SG::PerkTreeOrder(SG::Grant(SgOn(SgThief())).w);
            auto has = [&](S s) { return std::find(th.begin(), th.end(), SG::I(s)) != th.end(); };
            Check(has(S::Sneak) && has(S::Pickpocket) && has(S::Lockpicking) && has(S::Smithing), "SkillGrant perks: a Thief's trees include Sneak, Pickpocket, Lockpicking and crafting");
            auto pos = [&](S s) { return static_cast<std::size_t>(std::find(th.begin(), th.end(), SG::I(s)) - th.begin()); };
            Check(pos(S::Archery) < pos(S::Smithing), "SkillGrant perks: crafting trees rank below the class trees");
            SG::Vec tie{}; tie[3] = 0.5f; tie[1] = 0.5f;
            const auto t = SG::PerkTreeOrder(tie);
            Check(t.size() == 2 && t[0] == 1 && t[1] == 3, "SkillGrant perks: a tie goes to the lower skill index (deterministic)");
        }
        {   // review F1 (marth 11-30 "auto-enroll on class pick"): a class-only follower (an add-on class, NO Progression tab class / list) gets
            // weights from every kind of class row. The enroll itself is engine-side (Verbs.cpp EnrollOnClassPick, posted by the board's
            // class equip); this proves the grant it opens is never empty for a picked class.
            bool all = true;
            for (const auto& c : { SgWitchhunter(), SgScout(), SgThief(), SgWarrior(), SgEvoker(), SgJaqspur(), SgNightingale(),
                                   SgRow(SG::Line::Mage, SG::Root::Mage, SG::Wpn::kUnrestricted) }) {
                const auto o = SG::Grant(SgOn(c));
                float sum = 0.0f; for (float x : o.w) sum += x;
                all = all && o.any && o.fromClass && std::abs(sum - 1.0f) < 1e-4f;
            }
            Check(all, "SkillGrant F1: a class-only follower (no Progression tab list) gets a full grant from his picked class");
        }
        {   // review F2 (marth 11-30 "Yes, hybrids"): a class BUILT FROM hybrids inherits their casting, held at inheritedMagicShare
            const auto jq = SG::Grant(SgOn(SgJaqspur())); SgShow("Jaqspur", jq);
            const auto ng = SG::Grant(SgOn(SgNightingale())); SgShow("Nightingale", ng);
            const auto jf = SG::FitOf(SgJaqspur()); float jt = 0.0f; for (float x : jf) jt += x;
            float jm = 0.0f; for (std::size_t s = 0; s < SG::kGrantSchools; ++s) jm += jf[SG::SchoolSkill(s)];
            Check(std::abs(jm / jt - SG::kGrantTuning.inheritedMagicShare) < 1e-4f && W(jq, S::Restoration) > 0.0f && W(jq, S::Alteration) > 0.0f,
                  "SkillGrant F2: Jaqspur (Ranged T4 from Scout / Witchhunter) takes their schools at exactly inheritedMagicShare of its fit");
            Check(W(jq, S::Archery) > W(jq, S::Restoration) && W(jq, S::HeavyArmor) == 0.0f,
                  "SkillGrant F2: Jaqspur's weapon side stays its line (Archery above any school, no Heavy armor)");
            Check(SgMagic(ng.w) > 0.0f && W(ng, S::Alteration) > 0.0f && W(ng, S::Restoration) == 0.0f && W(ng, S::Sneak) > 0.0f,
                  "SkillGrant F2: Nightingale (from Master Thief / Witchhunter) takes the Witchhunter side's schools and keeps Sneak");
            auto noFlag = SgJaqspur(); noFlag.hybridParent = false;
            Check(SgMagic(SG::Grant(SgOn(noFlag)).w) == 0.0f,
                  "SkillGrant F2: the inherited casting comes from the hybrid-parent fact, not a class name (no flag = no schools)");
            const auto ranger = SG::Grant(SgOn(SgRow(SG::Line::Ranged, SG::Root::Ranged, kSgArcherSet)));
            Check(SgMagic(ranger.w) == 0.0f, "SkillGrant F2: a Ranged class with no hybrid parent (Ranger) still gets no schools");
        }
        {   // review F3: bAutoPerks never strands craft points at the crafting ceiling
            auto in = SgOn(SgWarrior());
            const auto low = SG::Grant(in);
            Check(SG::CraftPerkTail(low.w).empty(), "SkillGrant F3: crafting under the ceiling = the crafting trees are in the weights, no tail");
            in.skill[SG::I(S::Smithing)] = 60.0f; in.skill[SG::I(S::Enchanting)] = 50.0f; in.skill[SG::I(S::Alchemy)] = 75.0f;
            const auto hi = SG::Grant(in);
            const auto tail = SG::CraftPerkTail(hi.w);
            const auto order = SG::PerkTreeOrder(hi.w);
            bool none = true; for (const auto s : SG::kCraftSkills) none = none && std::find(order.begin(), order.end(), s) == order.end();
            Check(none && tail.size() == 3 && tail[0] == SG::I(S::Smithing) && tail[1] == SG::I(S::Enchanting) && tail[2] == SG::I(S::Alchemy),
                  "SkillGrant F3: every crafting skill at the ceiling = all three crafting trees in the craft-point tail, in the scorer's crafting order");
            in.skill[SG::I(S::Enchanting)] = 20.0f; in.skill[SG::I(S::Alchemy)] = 20.0f;
            const auto one = SG::CraftPerkTail(SG::Grant(in).w);
            Check(one.size() == 1 && one[0] == SG::I(S::Smithing), "SkillGrant F3: only the crafting trees the weights leave out join the tail");
        }
    }


// MFO-B1002: the kernel subset's X-lists (kernel/KSnap.h, KTuning.h) state every default a second time. A host default changed alone fails here.
static void ViewDefaults() {
    std::string off; const int bad = DllEquiv::DefaultMismatches(&off);
    if (bad) std::printf("  the kernel view's default is not the host struct's:%s\n", off.c_str());
    Check(bad == 0, "every X-list default of the kernel views (snapshot, kit, perks, tuning) is the host struct's");
}

// The movement self-tests' judging rules (native/selftest/StrictJudge.h; diag-strict-1221 F1).
static void SelfTestJudgeRows() {
    namespace J = MFO::SelfTest::Judge;
    std::printf("\nSelf-test judging rules (selftest/StrictJudge.h)\n");
    const auto row = [](bool a_ok, const char* a_what) {
        std::printf("  %s %s\n", a_ok ? "ok  " : "FAIL", a_what);
        if (!a_ok) ++g_failed;
    };
    row(J::MeleeRate(0.0f, 8.0f, 0, 10.0f) == J::Rate::Invalid, "foe never in reach: INVALID");
    row(J::MeleeRate(7.9f, 8.0f, 9, 10.0f) == J::Rate::Invalid, "too little time in reach: INVALID, whatever he swung");
    row(J::MeleeRate(15.0f, 8.0f, 0, 10.0f) == J::Rate::Fail, "in reach and no attacks: FAIL");
    row(J::MeleeRate(15.0f, 8.0f, 5, 16.0f) == J::Rate::Pass, "good leg (20/min against 16): PASS");
    row(J::MeleeRate(15.0f, 8.0f, 0, 0.0f) == J::Rate::Unjudged, "no rate asked of the leg: Unjudged");

    // strict.reorder (review F1): PASS only for an open walk that was replaced, the next order carried in time.
    row(J::ReorderRound(true, 0.4f, 1.0f, true) == J::Reorder::Pass, "reorder: open walk, carried in 0.4 s: PASS");
    row(J::ReorderRound(true, 0.4f, 1.0f, false) == J::Reorder::NotCounted, "reorder: no open walk hit: never a PASS, done again");
    row(J::ReorderRound(false, 1.1f, 1.0f, true) == J::Reorder::Fail && J::ReorderRound(true, 1.1f, 1.0f, true) == J::Reorder::Fail &&
            J::ReorderRound(false, 1.1f, 1.0f, false) == J::Reorder::Fail,
        "reorder: not carried inside 1 s: FAIL, open walk or not");
    {
        const char* tail = "[info] [ch.24] 0x0009BCB0 LEAF TAIL: his walk to the point of a claim that is over FAILED (path status 5)\n";
        const char* off  = "[info] [ch.24] 0x0009BCB0 AREA FOUND OFF at the start of claim h=71: his standard combat area was switched off\n";
        const char* seen = "[ch.24] seat OBSERVED: a return leaf outlived the bound it set out for, on 0x0009BCB0 (first of the session)\n";
        row(J::OldWalkFailed(tail, "0009BCB0") && J::OldWalkFailed(off, "0009BCB0"), "reorder: a tail line or an area found off proves the open walk");
        row(!J::OldWalkFailed(tail, "00015D09") && !J::OldWalkFailed(seen, "0009BCB0") && !J::OldWalkFailed("", "0009BCB0"),
            "reorder: another follower's line, the once-per-session line or nothing does not");
    }

    J::RunFacts good;
    good.picked = good.started = good.ended = good.arrived = true;
    good.denyExpected = good.denyFiled = good.denyLive = good.denyReleased = true;
    row(J::JudgeRun(good).v == J::Run::Pass, "a run started, arrived, deny seen and released: PASS");
    row(J::JudgeRun(J::RunFacts{}).v == J::Run::Retry, "never picked: RETRY");
    J::RunFacts f{};
    f.picked = true;
    row(J::JudgeRun(f).v == J::Run::Fail, "picked and never started: FAIL");
    f = good; f.ended = false;        row(J::JudgeRun(f).v == J::Run::Fail, "never ended: FAIL");
    f = good; f.failure = true;       row(J::JudgeRun(f).v == J::Run::Fail, "the run failed: FAIL");
    f = good; f.denyFiled = false;    row(J::JudgeRun(f).v == J::Run::Fail, "no deny filed: FAIL");
    f = good; f.denyLive = false;     row(J::JudgeRun(f).v == J::Run::Fail, "deny never seen live: FAIL");
    f = good; f.denyReleased = false; row(J::JudgeRun(f).v == J::Run::Fail, "deny not released: FAIL");
    f = good; f.attacksUnderDeny = 1; row(J::JudgeRun(f).v == J::Run::Pass, "one swing begun before the claim landed: PASS");
    f = good; f.attacksUnderDeny = 2; row(J::JudgeRun(f).v == J::Run::Fail, "attacks under the deny: FAIL");
    f = good; f.arrived = false;      row(J::JudgeRun(f).v == J::Run::Retry, "ended for another reason before arriving: RETRY");
    f = good; f.ended = false; f.onlyPassingRefusals = true;
    row(J::JudgeRun(f).v == J::Run::Retry, "bash: only busy / not attack-ready refusals: RETRY, not \"never ended\"");
    f = good; f.onlyPassingRefusals = true;
    row(J::JudgeRun(f).v == J::Run::Pass, "bash: a passing refusal, then a bash that started: PASS");

    // A run's arrival (review F6): distance alone is not one.
    row(!J::RunArrived(false, "the engine reports him out of combat on the way", false, false, 400.0f, 150.0f), "400u run, ended out of combat: not arrived");
    row(!J::RunArrived(false, "a foe detects him: the step stops (revealed; the engine's verdict)", false, false, 400.0f, 150.0f), "revealed step: not arrived");
    row(!J::RunArrived(false, "combat ended", false, true, 400.0f, 150.0f), "flee released by combat end: not arrived");
    row(J::RunArrived(false, "hidden on the way: no foe detects him (G2's verdict)", true, false, 80.0f, 150.0f), "hidden on the way under 150u is hide's success");
    row(J::RunArrived(false, "healed past the retreat's health line", false, true, 200.0f, 150.0f), "flee healed past after 200u: arrived");
    row(!J::RunArrived(false, "healed past the retreat's health line", false, true, 40.0f, 150.0f), "flee healed past after 40u: not arrived");
    row(J::RunArrived(true, "", false, false, 0.0f, 150.0f), "the Arrived event: arrived");

    // The give-ground step (review F2).
    row(!J::GroundStepFailed(3u, "arrived") && !J::GroundStepFailed(3u, "the step's time is up"), "bound carried, arrival or own time: not a failure");
    row(J::GroundStepFailed(0u, "the step's time is up and the engine never carried the bound"), "never carried: failure");
    row(J::GroundStepFailed(0u, "another ch.24 claim owns him (ours never applied)"), "another claim: failure");
    row(J::GroundStepFailed(3u, "the engine dropped the bound (no path to the point)"), "engine dropped: failure");
    row(J::GroundStepFailed(0u, "Harbinger is gone"), "Harbinger gone: failure");

    row(J::EndSaysNothing("combat ended") && J::EndSaysNothing("he left the point's cell space") && J::EndSaysNothing("actor gone"),
        "fight or place over (combat ended / cell space left / actor gone): says nothing about the drive");
    row(!J::EndSaysNothing("the engine dropped the bound (no path to the point)") && !J::EndSaysNothing("Harbinger is gone") &&
        !J::EndSaysNothing("he did not reach the point in 5 s"), "any other end still says something");

    row(J::BashUnjudged(0, 0, 1, 3), "bash: one ask, outcome not in yet: unjudged");
    row(J::BashUnjudged(0, 1, 1, 3) && J::BashUnjudged(0, 2, 2, 3), "bash: 1 or 2 real refusals: unjudged");
    row(J::BashUnjudged(3, 0, 3, 3) && J::BashUnjudged(1, 2, 5, 3), "bash: passing refusals with under 3 real ones: unjudged");
    row(!J::BashUnjudged(0, 3, 3, 3), "bash: 3 real refusals: judged");
    row(J::BashAskPasses("bash: an attack is in progress") && J::BashAskPasses("bash: waiting after a refusal") &&
            !J::BashAskPasses("bash refused by Harbinger at the call"), "bash: mid swing and the wait after a refusal pass by themselves");
    row(!J::BashUnjudged(0, 0, 3, 3), "bash: 3 asks with no answer at all: judged");

    row(J::ArrivedLoosely(true, "he did not reach the point in 5 s", 150.0f, 150.0f) && J::ArrivedLoosely(true, "he did not reach the point in 10 s", 300.0f, 150.0f),
        "back-off / flee out of time but 150u farther from the foe: arrived");
    row(!J::ArrivedLoosely(true, "he did not reach the point in 5 s", 149.0f, 150.0f), "short of 150u gained: not arrived");
    row(!J::ArrivedLoosely(false, "he did not reach the point in 10 s", 300.0f, 150.0f), "hide keeps its point");
    row(!J::ArrivedLoosely(true, "he did not reach the step's point in 8 s", 300.0f, 150.0f), "step keeps its point");
    row(!J::ArrivedLoosely(true, "the engine dropped the bound (no path to the point)", 300.0f, 150.0f), "another end is not excused by ground gained");
    row(J::GroundGave("the step's time is up", 120.0f, 100.0f), "gained 120u from the foe's spot: gave ground");
    row(!J::GroundGave("the step's time is up", -100.0f, 100.0f), "moved toward the foe: not ground given");
    row(!J::GroundGave("dismissed", 300.0f, 100.0f), "released from outside: proves nothing");

    // Too little time in reach: a free leg is void, a stand leg is judged (the rate only is left out).
    row(J::VoidsForReach(true, false, 4.0f, 8.0f), "reach: a free leg with 4 s of 8 in reach is void");
    row(!J::VoidsForReach(true, true, 0.0f, 8.0f), "reach: a stand leg with no foe in reach at all is judged");
    row(!J::VoidsForReach(true, false, 9.0f, 8.0f) && !J::VoidsForReach(false, false, 0.0f, 8.0f), "reach: enough time, or a leg without contact, is not voided");

    // the order rows (strict.goto / kite / blocked)
    using L = J::Leg;
    const float lim = J::ArrivalLimit(600.0f, 120.0f, 1.3f, 1.15f, 0.75f);
    row(std::fabs(lim - 8.225f) < 0.001f, "goto: 600u at 120 u/s is 1.3 x (600 x 1.15) / 120 + 0.75 s");
    row(J::GoToArrived(8.0f, lim, 24.0f, 34.0f, 590.0f, 600.0f) == L::Pass, "goto: inside limit and stop error: PASS");
    row(J::GoToArrived(8.4f, lim, 24.0f, 34.0f, 590.0f, 600.0f) == L::Fail, "goto: late: FAIL");
    row(J::GoToArrived(8.0f, lim, 40.0f, 34.0f, 590.0f, 600.0f) == L::Fail, "goto: stopped 40u short: FAIL");
    row(J::GoToArrived(1.0f, lim, 10.0f, 34.0f, 20.0f, 600.0f) == L::Invalid, "goto: \"arrived\" without the travel: never PASS");
    row(J::KiteArrived(6.0f, 20.0f, 5.0f, 1.0f, 36, 38, 0.9f, 2, 4.0f) == L::Pass, "kite: facing 95%, 2 shots in 5 s: PASS");
    row(J::KiteArrived(6.0f, 20.0f, 5.0f, 1.0f, 30, 38, 0.9f, 2, 4.0f) == L::Fail, "kite: facing 79%: FAIL");
    row(J::KiteArrived(9.0f, 20.0f, 8.5f, 1.0f, 60, 60, 0.9f, 1, 4.0f) == L::Fail, "kite: 1 shot in two whole 4 s windows: FAIL");
    row(J::KiteArrived(6.0f, 20.0f, 5.0f, 1.0f, 38, 38, 0.9f, 1, 4.0f) == L::Pass, "kite: 1 shot in 5 s, one whole window: PASS");
    row(J::KiteArrived(3.0f, 20.0f, 3.0f, 1.0f, 22, 22, 0.9f, 0, 4.0f) == L::Pass, "kite: a 3 s leg owes no shot: PASS, not INVALID");
    row(J::KiteArrived(1.0f, 20.0f, 0.5f, 1.0f, 4, 4, 0.9f, 0, 4.0f) == L::Invalid, "kite: 0.5 s of travel says nothing: INVALID");
    row(J::KiteRowShort(1, 9.0f, 4.0f) && !J::KiteRowShort(2, 9.0f, 4.0f) && !J::KiteRowShort(0, 3.9f, 4.0f), "kite: the row owes the rate over its summed travel");
    row(J::KiteRowUntested(0, 3.9f, 4.0f) && !J::KiteRowUntested(1, 3.9f, 4.0f) && !J::KiteRowUntested(0, 4.0f, 4.0f), "kite: no shot in less than one window of travel is untested, not a PASS");
    row(J::KiteArrived(21.0f, 20.0f, 0.0f, 1.0f, 0, 0, 0.9f, 0, 4.0f) == L::Fail, "kite: not arrived in 20 s: FAIL (a mark)");
    // The owner's near rule over a leg's marks (Judge::Ruled): kite, goto and run_under_order are ruled by it.
    row(J::Ruled(L::Fail, true, 900.0f, 420.0f) == L::Pass, "near rule: marks missed (not arrived in time), set off and came within 500: PASS");
    // field 2026-12-23: run_under_order given back (start 382, nearest 293), free leg 2 (250, 193), stand_bow leg 2 (192, 175): all FAILed then
    row(J::Ruled(L::Fail, true, 382.0f, 293.0f) == L::Pass && J::Ruled(L::Fail, true, 250.0f, 193.0f) == L::Pass && J::Ruled(L::Fail, true, 192.0f, 175.0f) == L::Pass,
        "near rule: started inside 500 and came closer: PASS, no halving asked");
    row(J::Ruled(L::Pass, true, 250.0f, 250.0f) == L::Fail && J::Ruled(L::Pass, true, 250.0f, 245.0f) == L::Fail, "near rule: moved but never toward the point: FAIL");
    row(J::Ruled(L::Pass, false, 400.0f, 400.0f) == L::Fail, "near rule: no attempt: FAIL whatever the marks say");
    row(J::Ruled(L::Pass, true, 900.0f, 700.0f) == L::Fail, "near rule: ended nowhere near: FAIL");
    row(J::Ruled(L::Invalid, true, 900.0f, 0.0f) == L::Invalid, "near rule: a leg that measured nothing stays INVALID");
    // strict.release (field 2026-12-23: one release of 20 at 1.60 s)
    row(J::ReleasedInTime(1.60f, J::kReleaseInSec) && J::ReleasedInTime(1.08f, J::kReleaseInSec), "release: 1.60 s with the foe far off is in time");
    row(!J::ReleasedInTime(2.6f, J::kReleaseInSec) && !J::ReleasedInTime(-1.0f, J::kReleaseInSec), "release: after 2.5 s, or never: FAIL");
    // strict.goto (field: all four legs passed, then the radii check met an ordinary fight)
    row(J::LegsStandAlone(4, 0, 4) && !J::PartsShort(4, 3, 7), "goto: four legs passed, radii not judged: the run closes on them");
    row(!J::LegsStandAlone(3, 1, 4) && !J::LegsStandAlone(3, 0, 4) && J::PartsShort(4, 0, 7), "goto: a failed or missing leg is not saved by it; no waiver, parts missing");
    // strict.free (field 2026-12-23, landed hits in 15 s legs: 16 then 13, 13 then 19, 5 then 2; 216 before and 220 after over the session)
    {
        J::FreePool one;
        J::AddFreeRun(one, 5, 15.0f, 2, 15.0f);
        row(J::FreeFight(one, 3.0f, 0.5f) == J::Rate::Unjudged, "free: one run alone (5 hits, then 2) never fails");
        J::FreePool good;
        J::AddFreeRun(good, 13, 15.0f, 19, 15.0f);
        row(J::FreeFight(good, 3.0f, 0.5f) == J::Rate::Unjudged, "free: one run alone never passes either");
        // review F3: two followers, one lands nothing after every order; his pool is his own
        J::FreePools pools;
        for (int i = 0; i < 3; ++i) {
            J::AddFreeRun(J::PoolOf(pools, 1, false), 11, 15.0f, 11, 15.0f);
            J::AddFreeRun(J::PoolOf(pools, 2, false), 11, 15.0f, 0, 15.0f);
        }
        row(J::FreeFight(J::PoolOf(pools, 1, false), 3.0f, 0.5f) == J::Rate::Pass && J::FreeFight(J::PoolOf(pools, 2, false), 3.0f, 0.5f) == J::Rate::Fail,
            "free: one follower's hits do not hide another who stopped hitting");
        row(J::PoolOf(pools, 1, true).runs == 0, "free: a bow has its own pool");
        // review F5: a dead hit counter is never a pass
        J::FreePool dead;
        J::AddFreeRun(dead, 0, 15.0f, 0, 15.0f);
        row(J::NoHits(dead) && !J::NoHits(good) && !J::FirstOfPool(dead) && J::FirstOfPool(good) && !J::FirstOfPool(pools[{ 1, false }]),
            "free: no hit at all is the loud not-judged; only a first run with a baseline primes");
        row(!J::CountsLeg(false, false, true, false, false) && J::CountsLeg(false, false, true, true, false) && J::CountsLeg(false, false, true, false, true) &&
                !J::CountsLeg(true, false, true, true, false) && !J::CountsLeg(false, true, true, true, false) && !J::CountsLeg(false, false, false, true, false),
            "tally: judged or failed legs only, never an unjudged one");
        row(J::EndOfRow(0, 1, 0, 0, true) == J::RowEnd::Info && J::EndOfRow(0, 1, 0, 0, false) == J::RowEnd::Pass &&
                J::EndOfRow(1, 1, 0, 0, true) == J::RowEnd::Fail && J::EndOfRow(0, 0, 0, 0, true) == J::RowEnd::Retry,
            "free: a run whose fight after the order was not judged is never a PASS");
        {
            namespace C = MFO::SelfTest::Calc;
            const auto& fr = *C::RepeatOf("strict.free");
            C::Tally dry, primed;
            for (int i = 0; i < C::kRepeatTuning.emptyRow; ++i) {
                C::RunStarted(dry); C::RunEnded(dry, 1.0f);
                C::RunStarted(primed); C::Priming(primed); C::RunEnded(primed, 1.0f);
            }
            row(C::Over(dry, fr) && !C::Over(primed, fr), "tally: unjudged runs close after emptyRow; a priming run does not count toward it");
            for (int i = 0; i < 100; ++i) { C::RunStarted(primed); C::Priming(primed); C::RunEnded(primed, 1.0f); }
            row(C::Over(primed, fr) != nullptr, "tally: priming is still bounded by the run limit");
        }
        // review F2: drift is not an attempt, and an order that never answered is the order's fault
        row(!J::Attempted(true, false, false) && J::Attempted(true, true, false) && J::Attempted(true, false, true) && !J::Attempted(false, true, false),
            "attempt: moved AND (a Travelling tick or an arrival)");
        row(J::OrderFault(false, "the order never answered (ch.24 Held, phase Pending)", false) && J::OrderFault(true, "", false) &&
                J::OrderFault(false, "Harbinger ended it", false) && J::OrderFault(false, "", true) && !J::OrderFault(false, "leg time up", false) &&
                !J::OrderFault(false, "never arrived in time", false),
            "order faults: never answered, dropped, ended, replaced; not a late arrival");
        J::FreePool all;
        J::AddFreeRun(all, 16, 15.0f, 13, 15.0f);
        J::AddFreeRun(all, 13, 15.0f, 19, 15.0f);
        J::AddFreeRun(all, 5, 15.0f, 2, 15.0f);
        row(all.runs == 3 && J::FreeFight(all, 3.0f, 0.5f) == J::Rate::Pass, "free: the three field fails pooled pass");
        J::FreePool stopped;
        J::AddFreeRun(stopped, 13, 15.0f, 0, 15.0f);
        J::AddFreeRun(stopped, 16, 15.0f, 2, 15.0f);
        row(J::FreeFight(stopped, 3.0f, 0.5f) == J::Rate::Fail, "free: two runs where he no longer fights after the order: FAIL");
        J::FreePool none;
        J::AddFreeRun(none, 0, 15.0f, 0, 15.0f);
        J::AddFreeRun(none, 0, 15.0f, 0, 15.0f);
        row(J::FreeFight(none, 3.0f, 0.5f) == J::Rate::Unjudged, "free: no baseline is never judged");
    }
    row(!J::LeftForGood(-1.0f) && !J::LeftForGood(500.0f) && J::LeftForGood(501.0f), "stand: the last held sample over 500u = he left for good");
    row(!J::LeftForGood(518.0f, true, 1.5f, 0.0f) && J::LeftForGood(900.0f, true, 9.0f, 0.0f),
        "stand: a leg ending mid own lunge is no failure; attacking far off for long still is one");
    row(!J::LeftForGood(800.0f, false, 9.0f, 120.0f) && J::LeftForGood(800.0f, false, 9.0f, 10.0f) && J::LeftForGood(800.0f, false, 9.0f, -200.0f),
        "stand: on his way back is no failure; standing or going away is");
    row(!J::LeftForGood(800.0f, false, 10.0f, 120.0f) && J::LeftForGood(800.0f, false, 10.1f, 120.0f) && J::LeftForGood(3000.0f, false, 60.0f, 200.0f),
        "stand: far off for long, one inward step excuses nothing");
    row(J::EnginePays(30.0f, 0.0f, 30.0f) && !J::EnginePays(0.0f, 0.0f, 30.0f) && !J::EnginePays(7.0f, 0.0f, 30.0f) &&
            J::EnginePays(60.0f, 30.0f, 30.0f) && !J::EnginePays(31.0f, 30.0f, 30.0f),
        "magicka: the engine pays when the drop is well beyond MFO's own charge");
    {   // MFO-B1192: the total is the price. Each drop is what the named road would really take (P 13.69/s, E 5.81/s, 6.54 s billed).
        using MFO::CostParity::OwedRate;
        constexpr float P = 13.69f, E = 5.81f, T = 6.54f;
        const auto conc = [&](float a_mfoRate) { return J::JudgePaid(true, true, (a_mfoRate + E) * T, T, P, E, 100.0f); };
        row(conc(OwedRate(P, E, true)) == J::Paid::Pass, "magicka: concentration, MFO takes the difference: PASS");
        row(conc(P) == J::Paid::Fail, "magicka PLANTED owed = P on a live channel (142%): FAIL");
        row(conc(0.0f) == J::Paid::Fail, "magicka PLANTED MFO charges nothing, the engine alone (under the price): FAIL");
        const auto ff = [&](float a_charge) { return J::JudgePaid(false, true, a_charge, 1.0f, 30.0f, 12.0f, 100.0f); };
        row(ff(OwedRate(30.0f, 12.0f, false)) == J::Paid::Pass, "magicka: fire and forget takes the full price: PASS");
        row(ff(30.0f - 12.0f) == J::Paid::Fail, "magicka PLANTED fire and forget owed = P - E: FAIL");
        row(J::JudgePaid(false, false, 0.0f, 1.0f, 30.0f, 12.0f, 100.0f) == J::Paid::Pass &&
                J::JudgePaid(false, false, 12.0f, 1.0f, 30.0f, 12.0f, 100.0f) == J::Paid::Fail,
            "magicka: fire and forget with no hand deduction takes nothing");
        row(J::JudgePaid(true, false, 0.97f * E * T, T, P, E, 100.0f) == J::Paid::Pass &&
                J::JudgePaid(true, false, 0.0f, T, P, E, 100.0f) == J::Paid::Fail,
            "magicka: concentration with no hand deduction drains E a second");
        const auto cut = [&](float a_unused) {   // e-cut: released at 0.5 s with him full
            return J::JudgePaid(true, true, OwedRate(P, E, true) + E * 0.5f + MFO::CostParity::SettleTake(0.0f, 0.0f, E, a_unused),
                                1.0f, P, E, 100.0f);
        };
        row(cut(0.5f) == J::Paid::Pass, "magicka: a stream cut inside its first second, with the unused rest: PASS");
        row(cut(0.0f) == J::Paid::Fail, "magicka PLANTED no unused rest on a cut stream: FAIL");
        row(J::JudgeNoCast(true, 0.0f) == J::Paid::Pass, "magicka: a full recipient, no cast and nothing taken: PASS");
        row(J::JudgeNoCast(false, OwedRate(P, E, true)) == J::Paid::Fail && J::JudgeNoCast(true, OwedRate(P, E, true)) == J::Paid::Fail,
            "magicka PLANTED a stream started on a full recipient takes P - E: FAIL");
        row(J::JudgePaid(true, true, P * T, 0.0f, P, E, 100.0f) == J::Paid::Retry &&
                J::JudgePaid(true, true, P * T, T, P, E, 0.0f) == J::Paid::Retry,
            "magicka: nothing cast, or the pool ran out: RETRY");
    }
    // run.* (field 2026-12-23 run.step: point 421u off, ran 179u, stopped because a foe detected him)
    {
        J::RunFacts f;
        f.picked = f.started = f.ended = true;
        f.near = MFO::SelfTest::Calc::RoughlyThere(true, 421.0f, 242.0f);
        row(J::JudgeRun(f).v == J::Run::Pass, "run: stopped for another reason within 500 of its point: PASS");
        f.failure = f.outOfTime = true;
        row(J::JudgeRun(f).v == J::Run::Pass && J::OutOfTime("he did not reach the step's point in 8 s") && J::OutOfTime("he did not reach the point in 10 s") &&
                !J::OutOfTime("another ch.24 claim owns him (ours never applied)"),
            "run: out of time but near: PASS");
        f.outOfTime = false;
        row(J::JudgeRun(f).v == J::Run::Fail, "run: any other drive failure stays a FAIL, near or not");
        f.outOfTime = true;
        f.near = MFO::SelfTest::Calc::RoughlyThere(true, 900.0f, 700.0f);
        row(J::JudgeRun(f).v == J::Run::Fail, "run: out of time and nowhere near: FAIL");
        f.near = MFO::SelfTest::Calc::RoughlyThere(false, 421.0f, 421.0f);
        row(J::JudgeRun(f).v == J::Run::Fail, "run: out of time with no attempt: FAIL");
        f.failure = f.outOfTime = false;
        row(J::JudgeRun(f).v == J::Run::Retry, "run: another reason and no attempt: not a PASS");
        // MFO-B1159: a filed back-off that never carried him (300 -> 288 u) is near by RoughlyThere and still a FAIL
        f.near = MFO::SelfTest::Calc::RoughlyThere(true, 300.0f, 288.0f);
        f.failure = true;
        f.outOfTime = J::OutOfTime("he did not reach the point in 5 s") && J::Carried(300.0f, 288.0f);
        row(f.near && J::JudgeRun(f).v == J::Run::Fail, "run: out of time and only drifted 12u: FAIL");
        row(J::Carried(421.0f, 242.0f) && J::Carried(300.0f, 225.0f) && !J::Carried(300.0f, 226.0f) && J::Carried(900.0f, 800.0f) && !J::Carried(900.0f, 801.0f),
            "run: carried = a quarter of the way or 100u");
    }
    row(J::PendingWaits(1, 0.25f, 2.0f) && !J::PendingWaits(1, 2.5f, 2.0f) && !J::PendingWaits(3, 0.25f, 2.0f), "order: Pending is waited out for 2 s only");
    row(J::LogWhole(5000, 1000, 4000) && !J::LogWhole(5001, 1000, 4000) && !J::LogWhole(900, 1000, 4000), "log: past the cap or shorter than the mark: not judged");
    row(J::LiveTimeout(true, 0) == J::Unanswered::Waiting && J::LiveTimeout(false, 1) == J::Unanswered::NoAnswer &&
            J::LiveTimeout(false, 2) == J::Unanswered::NeverStood,
        "order: Waiting at the time limit is not \"never answered\"");
    row(J::OrderGate(true, true, false) == J::Gate::Dropped && J::OrderGate(true, false, true) == J::Gate::Dropped &&
            J::OrderGate(false, true, true) == J::Gate::Intruder && J::OrderGate(false, false, true) == J::Gate::Gone &&
            J::OrderGate(false, false, false) == J::Gate::Tick,
        "order: EngineDropped is FAIL before an intruder or an unload");
    row(J::BlockedWatch(false, 14.0f, 15.0f, 21.0f, J::kBlockedWatchSec) == J::Watch::On &&
            J::BlockedWatch(false, 15.5f, 15.0f, 25.0f, J::kBlockedWatchSec) == J::Watch::Over &&
            J::BlockedWatch(false, 9.0f, 15.0f, 46.0f, J::kBlockedWatchSec) == J::Watch::TooBusy,
        "blocked: 6 s of attacks do not turn a never-Unreachable into RETRY");
    row(J::Blocked(false, 1.0f, 3.0f, 4.0f, 15.0f, 2, 2) == L::Pass, "blocked: Blocked then Unreachable: PASS");
    row(J::Blocked(false, -1.0f, 3.0f, 4.0f, 15.0f, 2, 2) == L::Fail, "blocked: never Blocked: FAIL");
    row(J::Blocked(false, 3.5f, 3.0f, 9.0f, 15.0f, 3, 2) == L::Fail, "blocked: first Blocked late: FAIL");
    row(J::Blocked(false, 1.0f, 3.0f, -1.0f, 15.0f, 2, 2) == L::Fail, "blocked: never Unreachable: FAIL");
    row(J::Blocked(false, 1.0f, 3.0f, 4.0f, 15.0f, 1, 2) == L::Fail, "blocked: one block seen: FAIL");
    row(J::Blocked(true, 1.0f, 3.0f, 4.0f, 15.0f, 3, 2) == L::Fail, "blocked: EngineDropped is always FAIL");
    row(J::FreePhaseOk(3) && J::FreePhaseOk(4) && J::FreePhaseOk(6) && J::FreePhaseOk(7) && !J::FreePhaseOk(2) && !J::FreePhaseOk(5) && !J::FreePhaseOk(1),
        "free: standing / returning / yielded / uncarried only");
    row(J::AngleOff(0.0f, 0.0f, 100.0f) < 0.1f && std::fabs(J::AngleOff(0.0f, 100.0f, 0.0f) - 90.0f) < 0.1f &&
            std::fabs(J::AngleOff(3.14159265f, 0.0f, 100.0f) - 180.0f) < 0.1f && std::fabs(J::AngleOff(6.2f, 0.0f, 100.0f) - 4.77f) < 0.1f,
        "facing: heading 0 is +y, clockwise, wrapped to 0..180");
    {
        std::vector<J::Travel> s;
        for (int i = 1; i <= 30; ++i) s.push_back({ 0.1f * i, 0.1f, i >= 11 && i <= 20 ? 6.0f : 12.0f });   // half speed for 1 s around the shot
        const float lost = J::ShotStop(s, { 1.55f }, 0.5f);
        row(lost > 0.45f && lost < 0.55f, "shotStop: a shot at half speed for 1 s costs about 0.5 s of travel");
        row(J::ShotStop(s, {}, 0.5f) < 0.0f, "shotStop: no shot, nothing said");
    }
    row(J::LogLines("a [move] 0x0001 order #7 took over the point MOVED\n[move] 0x0001 order #8 took over FREE\n", { "order #7 took over", "the point MOVED" }) == 1 &&
            J::LogLines("order #7 took over\nthe point MOVED\n", { "order #7 took over", "the point MOVED" }) == 0,
        "log clause: every part on ONE line");
    // The general-use holding marks (marth 2026-12-22), on the 12-22 Deck figures.
    row(J::HeldLoosely(364.0f, 500.0f) && J::HeldLoosely(500.0f, 500.0f) && !J::HeldLoosely(501.0f, 500.0f),
        "general holding: up to 500 units of drift is close enough");
    // The hide searches behind a run that never started (review F5 of 14b638f4).
    row(J::JudgeSearches(5, 5, 0, 5) == J::Search::NoCover && J::JudgeSearches(7, 5, 2, 5) == J::Search::NoCover, "searches: five that looked and found none = no hiding place here");
    row(J::JudgeSearches(5, 0, 5, 5) == J::Search::Broken, "searches: five with nothing to test = a broken search, never a missing hiding place");
    row(J::JudgeSearches(1, 1, 0, 5) == J::Search::On && J::JudgeSearches(6, 5, 0, 5) == J::Search::On, "searches: one empty search, or one that found a point, says nothing yet");
    // The conjured weapon (cast/BoundKeep.h, review F1 of 14b638f4). The rule index is "standing" throughout, as for IAUS postures (one rank).
    {
        namespace B = MFO::BoundKeep;
        constexpr int R = 3;
        constexpr B::Ask melee{ R, false }, ranged{ R, true }, none{};
        const auto held = [&](B::Served& a_s, std::uint32_t a_form, bool a_own, bool a_standing) {   // a force-hold, or none and a new rule
            return B::Keeps(a_s, a_form, a_own, melee, a_standing ? melee : none, none);
        };
        B::Served s;
        row(held(s, 1, false, true) && held(s, 1, false, true), "bound: the melee rule that already stood when he conjured the bow does not take it");
        row(held(s, 1, true, true) && held(s, 1, true, false), "bound: a ranged rule is served by the bow");
        row(!held(s, 1, false, true), "bound: the posture flips to melee after the bow has served = he lets it go, standing hold or not");
        row(held(s, 2, false, true), "bound: a newly conjured weapon starts unserved");
        B::Served n;
        row(!held(n, 1, false, false), "bound: a melee rule that has newly come true takes it at once");
        // Run A of 2026-12-23: sword in hand, the melee rule satisfied (no hold filed), the bow conjured, the same rule asks again.
        B::Served a;
        row(B::Keeps(a, 1, false, melee, none, melee) && B::Keeps(a, 1, false, melee, none, melee) && a.prior == melee,
            "bound: a melee rule the sword already satisfied keeps the conjured bow (no hold)");
        row(B::Keeps(a, 1, true, ranged, none, melee) && !B::Keeps(a, 1, false, melee, none, ranged), "bound: ... until the bow has served its own kind");
        B::Served o;   // its opposite: nothing asked before, or another rule did: the rule is new after the conjure
        row(!B::Keeps(o, 1, false, melee, none, none), "bound: no asking before the conjure = a new rule takes the bow");
        o = {};
        row(!B::Keeps(o, 1, false, melee, none, { R + 1, false }) && !B::Keeps(o, 1, false, melee, none, melee),
            "bound: another rule asked before the conjure = this one is new, on its later askings too");
        // review F4: the IAUS postures share one rank, so ranged then melee is a NEW want, by the last asking and by the hold alike
        o = {};
        row(!B::Keeps(o, 1, false, melee, none, ranged), "bound: the ranged posture asked before the conjure, melee asks after it = new");
        o = {};
        row(!B::Keeps(o, 1, false, melee, ranged, none), "bound: a ranged weapon's hold does not make the melee posture standing");
        row(!B::Stood(B::Served{}, none, none), "bound: no rule never counts as standing");
        // review F1: the reset takes the bound weapon's memory with it, so false-then-true is a new want
        std::unordered_map<std::uint32_t, B::Ask> last{ { 7u, melee } };
        std::unordered_map<std::uint32_t, B::Served> served;
        row(B::Keeps(served[7u], 1, false, melee, none, melee), "bound: sword in hand, the rule stands: the bow is kept");
        B::Forget(last, served, 7u);
        row(!last.contains(7u) && !B::Keeps(served[7u], 1, false, melee, none, none), "bound: the rule turned false and true again = he lets the bow go");
        B::Forget(last, served, 8u);
        row(!served.contains(8u), "bound: forgetting a follower with no bound weapon makes no entry");
    }
    // strict.deny_staff / strict.bow_quiver (selftest/EquipJudge.h) on lines of the 12-22 Deck APMF.log (the Harbinger without S1 / S2).
    namespace E = MFO::SelfTest::EquipJudge;
    const std::string deny = "[10:59:09.103] [info] [apmf][equip-obs] actor=00015D09 item=8007A79B op=equip path=CombatNode site=38894+0x170 ret=877F1B q=1 f=0 s=1 a=0 tls=0 cat=Left owned=0 black=1 eslot=L verdict=deny name='Staff of Hailstones'\n";
    const std::string arrows = "[10:59:09.606] [info] [apmf][equip-auth] actor=0x00015D09 set=8 items -> equip 0x0001397D 'Iron Arrow' hand=default\n";
    E::StaffFacts sf;
    sf.logRead = true; sf.log = E::ReadStaffLog(deny + deny, "00015D09", "8007A79B"); sf.combatSec = 30.0f; sf.reachSec = 30.0f; sf.attacks = 8;
    row(sf.log.denies == 2 && sf.log.asked == 0 && E::StaffLegA(sf).v == E::V::Fail, "deny_staff: the 12-22 sink refusals FAIL, no seat line needed");
    sf.log = {}; sf.log.asked = 1;
    row(E::StaffLegA(sf).v == E::V::Pass, "deny_staff: asked at the seat, no refusal, 8 attacks: PASS");
    sf.log.asked = 0;
    row(E::StaffLegA(sf).v == E::V::Retry, "deny_staff: the AI never offered the staff: RETRY");
    sf.staffSec = 1.0f; sf.heldBefore = true;
    row(E::StaffLegA(sf).v == E::V::Fail && E::StaffLegB(sf).v == E::V::Pass, "deny_staff: staff in hand FAILs leg A; leg B allows it before the flip");
    sf.heldBefore = false;
    row(E::StaffLegB(sf).v == E::V::Retry, "deny_staff: leg B without the staff ever held: RETRY");
    sf.heldBefore = true; sf.combatSec = 5.0f;
    row(E::StaffLegB(sf).v == E::V::Retry, "deny_staff: leg B with the fight over: RETRY");
    E::BowFacts bf;
    bf.logRead = true; bf.count = E::ReadArrowCount(arrows, "00015D09", "0001397D"); bf.carried = 40; bf.releases = 9; bf.longestGap = 4.0f; bf.laneSec = 40.0f; bf.legSec = 40.0f;
    row(bf.count == E::kNoCountField && E::BowLeg(bf).v == E::V::Fail, "bow_quiver: the 12-22 equip line has no count: FAIL");
    bf.count = E::ReadArrowCount(arrows.substr(0, arrows.size() - 1) + " count=40\n", "00015D09", "0001397D");
    row(bf.count == 40 && E::BowLeg(bf).v == E::V::Pass, "bow_quiver: count=40 and 9 releases: PASS");
    bf.releases = 1;
    row(E::BowLeg(bf).v == E::V::Fail, "bow_quiver: one release in 40 s of clear lane: FAIL");
    bf.laneSec = 10.0f;
    row(E::BowLeg(bf).v == E::V::Retry, "bow_quiver: lane mostly blocked: RETRY");
    bf.laneSec = 40.0f; bf.releases = 9; bf.count = E::kNoEquipLine;
    row(E::BowLeg(bf).v == E::V::Pass, "bow_quiver: no equip line, 9 shots from 40 arrows: the count clause is skipped");
    bf.releases = 1; bf.laneSec = 5.0f; bf.legSec = 5.0f;
    row(E::BowLeg(bf).v == E::V::Retry, "bow_quiver: no equip line and one shot: RETRY");
    bf.count = 2; bf.carried = 2; bf.releases = 2; bf.laneSec = 6.0f; bf.legSec = 6.0f;
    row(E::BowLeg(bf).v == E::V::Pass, "bow_quiver: two arrows there, both shot: PASS");
}

// M1 (S5a): the ch.24 precedence table (native/apmf/MoveClaim.h) against the pairwise code it replaced. The expected values are read from
// that OLD code (main bf9399a8, file:line in each row), never from the table: a row that fails means the table changed a behaviour.
static void MoveClaimRows() {
    namespace M = MFO::APMFBridge::MoveClaim;
    using C = M::Client;
    using W = M::When;
    using E = M::Effect;
    std::printf("\nch.24 precedence table (apmf/MoveClaim.h), one row per ordered pair\n");
    const auto row = [](bool a_ok, const std::string& a_what) {
        std::printf("  %s %s\n", a_ok ? "ok  " : "FAIL", a_what.c_str());
        if (!a_ok) ++g_failed;
    };
    constexpr W kWhens[] = { W::Lap, W::Entry, W::File, W::Accepted };
    constexpr C kAll[] = { C::Heal, C::Disengage, C::Offense, C::Ground, C::Range, C::Order };
    static_assert(std::size(kAll) == M::kClientCount);
    const auto name = [](C a_c) {
        switch (a_c) {
        case C::Heal:      return "heal";
        case C::Disengage: return "disengage";
        case C::Offense:   return "offense";
        case C::Ground:    return "ground";
        case C::Range:     return "range";
        case C::Order:     return "order";
        default:           return "nobody";
        }
    };
    struct Pair { C asker, holder; E effect; W when; const char* old; };
    const Pair kOld[] = {
        { C::Heal,      C::Heal,      E::None,          W::Entry,    "refreshes / repoints its own; CombatApproach.cpp:193-233" },
        { C::Heal,      C::Disengage, E::None,          W::Entry,    "never looked at; CombatApproach.cpp:161-206" },
        { C::Heal,      C::Offense,   E::Take,          W::Entry,    "released on every call; CombatApproach.cpp:168" },
        { C::Heal,      C::Ground,    E::None,          W::Entry,    "never looked at; CombatApproach.cpp:161-206" },
        { C::Heal,      C::Range,     E::Take,          W::File,     "released on the filing branch; CombatApproach.cpp:198" },
        { C::Disengage, C::Heal,      E::Refuse,        W::Entry,    "Disengage.cpp:100" },
        { C::Disengage, C::Disengage, E::Refuse,        W::Entry,    "Disengage.cpp:103" },
        { C::Disengage, C::Offense,   E::Take,          W::Accepted, "Disengage.cpp:117" },
        { C::Disengage, C::Ground,    E::Take,          W::Accepted, "Disengage.cpp:118" },
        { C::Disengage, C::Range,     E::Take,          W::Accepted, "Disengage.cpp:119" },
        { C::Offense,   C::Heal,      E::Refuse,        W::Entry,    "OffenseApproach.cpp:235" },
        { C::Offense,   C::Disengage, E::RefuseAndDrop, W::Lap,      "IausSource.cpp:239-242 and :342; the service itself never looks" },
        { C::Offense,   C::Offense,   E::None,          W::Entry,    "refreshes / repoints its own; OffenseApproach.cpp:285-328" },
        { C::Offense,   C::Ground,    E::None,          W::Entry,    "never looked at; OffenseApproach.cpp:225-266" },
        { C::Offense,   C::Range,     E::Take,          W::Lap,      "sight wins; IausSource.cpp:343; the service itself never looks" },
        { C::Ground,    C::Heal,      E::Refuse,        W::Entry,    "GroundApproach.cpp:71" },
        { C::Ground,    C::Disengage, E::None,          W::Entry,    "never looked at; GroundApproach.cpp:67-89" },
        { C::Ground,    C::Offense,   E::None,          W::Entry,    "never looked at; GroundApproach.cpp:67-89" },
        { C::Ground,    C::Ground,    E::Refuse,        W::Entry,    "GroundApproach.cpp:72-76" },
        { C::Ground,    C::Range,     E::Take,          W::Entry,    "released before the point is known to be valid; GroundApproach.cpp:77" },
        { C::Range,     C::Heal,      E::RefuseAndDrop, W::Entry,    "RangeApproach.cpp:77" },
        { C::Range,     C::Disengage, E::Refuse,        W::File,     "a NEW close only; RangeApproach.cpp:94" },
        { C::Range,     C::Offense,   E::Refuse,        W::Lap,      "IausSource.cpp:344; the service itself never looks" },
        { C::Range,     C::Ground,    E::None,          W::Entry,    "never looked at; RangeApproach.cpp:69-99" },
        { C::Range,     C::Range,     E::None,          W::Entry,    "refreshes / repoints its own; RangeApproach.cpp:78-92" },
        // M2 (S5b): the strict move order. Its rows are the plan's (m1-move-order-adoption-plan.md section 3, movement-plan decision 4), except
        // the heal's, which is CombatApproach.cpp:202's explicit clear on the filing branch before M2.
        { C::Heal,      C::Order,     E::Take,          W::File,     "the held heal wins, on the filing branch; CombatApproach.cpp:202" },
        { C::Disengage, C::Order,     E::None,          W::Entry,    "a run rides the order (OrderClient::Run); the plain road never looked at one" },
        { C::Offense,   C::Order,     E::Refuse,        W::Entry,    "plan 3: not filed while an order stands" },
        { C::Ground,    C::Order,     E::Refuse,        W::Entry,    "plan 3: refused, a strict order stands" },
        { C::Range,     C::Order,     E::Refuse,        W::Entry,    "plan 3: not filed while an order stands" },
        { C::Order,     C::Heal,      E::Refuse,        W::File,     "the held heal outranks every order client" },
        { C::Order,     C::Disengage, E::Refuse,        W::File,     "a run on the plain claim is the earlier claim" },
        { C::Order,     C::Offense,   E::Take,          W::Accepted, "plan 3.2: above the offense approach" },
        { C::Order,     C::Ground,    E::Take,          W::Accepted, "plan 3.2: above give ground" },
        { C::Order,     C::Range,     E::Take,          W::Accepted, "plan 3.2: above the range close" },
        { C::Order,     C::Order,     E::None,          W::Entry,    "re-points its own; who may is MoveOrderRules.h" },
    };
    static_assert(std::size(kOld) == M::kClientCount * M::kClientCount);

    // One pair at a time, at EVERY moment: who is refused, who is released.
    for (const Pair& p : kOld) {
        bool ok = true;
        for (const W w : kWhens) {
            const bool here = w == p.when;
            const M::Verdict v = M::AskWith(p.asker, w, [&](C a_c) { return a_c == p.holder; });
            const bool refuse = here && (p.effect == E::Refuse || p.effect == E::RefuseAndDrop);
            ok = ok && v.refused == refuse && v.drop == (here && p.effect == E::RefuseAndDrop) && v.by == (refuse ? p.holder : C::kCount);
            int hits = 0;
            M::TakeWith(p.asker, w, [&](C a_c) { hits += a_c == p.holder; });
            ok = ok && hits == (here && p.effect == E::Take ? 1 : 0);
        }
        row(ok, std::string(name(p.asker)) + " asks, " + name(p.holder) + " holds: " + p.old);
    }

    // No holder: nobody is refused. And the calls themselves: which clients' `stands` (= their lock) a moment asks, in order, and whom it
    // releases, in order, standing or not. Old code's calls, so no lock is taken that was not taken before.
    struct Calls { C asker; W when; std::vector<C> asked, released; const char* old; };
    const std::vector<Calls> kCalls = {
        { C::Heal,      W::Entry,    {},                             { C::Offense },                       "CombatApproach.cpp:168" },
        { C::Heal,      W::File,     {},                             { C::Range, C::Order },               "CombatApproach.cpp:198, :202" },
        { C::Disengage, W::Entry,    { C::Heal, C::Disengage },      {},                                   "Disengage.cpp:100-104" },
        { C::Disengage, W::Accepted, {},                             { C::Offense, C::Ground, C::Range },  "Disengage.cpp:117-119" },
        { C::Offense,   W::Lap,      { C::Disengage },               { C::Range },                         "IausSource.cpp:239, :342-343" },
        { C::Offense,   W::Entry,    { C::Heal, C::Order },          {},                                   "OffenseApproach.cpp:235; M2" },
        { C::Ground,    W::Entry,    { C::Heal, C::Order, C::Ground }, { C::Range },                       "GroundApproach.cpp:71-77; M2" },
        { C::Range,     W::Lap,      { C::Offense },                 {},                                   "IausSource.cpp:344" },
        { C::Range,     W::Entry,    { C::Heal, C::Order },          {},                                   "RangeApproach.cpp:77; M2" },
        { C::Range,     W::File,     { C::Disengage },               {},                                   "RangeApproach.cpp:94" },
        { C::Order,     W::File,     { C::Heal, C::Disengage },      {},                                   "M2, MoveOrderSend" },
        { C::Order,     W::Accepted, {},                             { C::Offense, C::Ground, C::Range },  "M2, MoveOrderSend" },
    };
    for (const C c : kAll) {
        bool free = true, calls = true;
        std::string old;
        for (const W w : kWhens) {
            std::vector<C> asked, released, wantAsked, wantReleased;
            for (const Calls& k : kCalls)
                if (k.asker == c && k.when == w) { wantAsked = k.asked; wantReleased = k.released; old += std::string(" ") + k.old; }
            free = free && !M::AskWith(c, w, [&](C a_c) { asked.push_back(a_c); return false; });
            M::TakeWith(c, w, [&](C a_c) { released.push_back(a_c); });
            calls = calls && asked == wantAsked && released == wantReleased;
        }
        row(free, std::string(name(c)) + " asks, nobody holds: never refused");
        row(calls, std::string(name(c)) + ": the stands / release calls of each moment and their order:" + old);
    }
    // Two hold: the heal answers before the asker's own claim (the disengage's two texts, Disengage.cpp:100 before :103).
    row(M::AskWith(C::Disengage, W::Entry, [](C) { return true; }).by == C::Heal, "disengage asks, heal and a drive stand: the heal's text");
}

// M2 (S5b): who may send over whom, what a run gives back, how a run is carried and what its order says (native/apmf/MoveOrderRules.h).
static void MoveOrderRuleRows() {
    namespace R = MFO::APMFBridge::MoveOrderRules;
    using O = R::OrderClient;
    using D = R::RunReads;
    std::printf("\nmove orders: the rank rule, the restore, the run's reading (apmf/MoveOrderRules.h)\n");
    const auto row = [](bool a_ok, const std::string& a_what) {
        std::printf("  %s %s\n", a_ok ? "ok  " : "FAIL", a_what.c_str());
        if (!a_ok) ++g_failed;
    };
    constexpr O kAll[] = { O::Dev, O::Run, O::Pass, O::Gambit };
    // decision 4, written out: Dev above Run above Gambit above Pass; only between DIFFERENT clients; a run's Send takes over from any.
    //                              standing:   Dev    Run    Pass   Gambit
    constexpr bool kSendRefused[4][4] = {  { false, false, false, false },     // Dev asks
                                           { false, false, false, false },     // Run asks
                                           { true,  true,  false, true  },     // Pass asks
                                           { true,  true,  false, false } };   // Gambit asks
    constexpr bool kClearRefused[4][4] = { { false, false, false, false },
                                           { true,  false, false, false },
                                           { true,  true,  false, true  },
                                           { true,  true,  false, false } };
    for (const O a : kAll)
        for (const O s : kAll) {
            const auto i = static_cast<std::size_t>(a), j = static_cast<std::size_t>(s);
            const std::string who = std::string(R::RowOf(a).name) + " asks, " + R::RowOf(s).name + " stands: ";
            row(R::SendRefused(a, s) == kSendRefused[i][j], who + "send " + (kSendRefused[i][j] ? "refused" : "taken"));
            row(R::ClearRefused(a, s) == kClearRefused[i][j], who + "clear " + (kClearRefused[i][j] ? "refused" : "done"));
        }
    // The restore: whose order comes back after a run, and never a leashed Free (its centre is the LAST order's point, the run's by then).
    for (const std::uint32_t m : { R::kModeStand, R::kModeGoTo, R::kModeKite })
        row(R::GivesBack(O::Dev, m) && R::GivesBack(O::Gambit, m) && !R::GivesBack(O::Pass, m) && !R::GivesBack(O::Run, m),
            "after a run, mode " + std::to_string(m) + ": dev and gambit come back, the pass decides again, a run never");
    row(!R::GivesBack(O::Dev, R::kModeFree) && !R::GivesBack(O::Gambit, R::kModeFree), "after a run, a Free is not given back: the claim is released");
    // The slot while a run has it: the shipped TakeSlot / GiveBack on a stand-in spec.
    struct Spec { O client; std::uint32_t mode; float x, claimR; };
    const auto runOver = [](const Spec& a_stood, bool a_refused, Spec& a_after) {   // a run takes over, is re-pointed once, and ends
        Spec want = a_stood, resume{ O::Run, R::kModeFree, 0.0f, 0.0f };
        bool has = false;
        R::TakeSlot(want, resume, has, Spec{ O::Run, R::kModeKite, 500.0f, 90.0f });
        const bool ran = want.client == O::Run && want.x == 500.0f && want.claimR == a_stood.claimR;
        R::TakeSlot(want, resume, has, Spec{ O::Run, R::kModeGoTo, 600.0f, 90.0f });
        const bool back = R::GiveBack(want, resume, has, a_refused);
        a_after = want;
        return std::pair{ ran && !(back && has), back };
    };
    for (const O c : { O::Dev, O::Gambit }) {
        Spec after{};
        const auto [ran, back] = runOver(Spec{ c, R::kModeStand, 7.0f, 64.0f }, false, after);
        row(ran && back && after.client == c, std::string("after a run, the ") + R::RowOf(c).name + " order comes back with ITS client, not the run's");
        row(after.mode == R::kModeStand && after.x == 7.0f && after.claimR == 64.0f, "  ... and its own mode, point and claim R");
    }
    {
        Spec after{};
        row(!runOver(Spec{ O::Pass, R::kModeStand, 7.0f, 64.0f }, false, after).second, "after a run, a pass order: nothing comes back, the claim is released");
        row(!runOver(Spec{ O::Dev, R::kModeStand, 7.0f, 64.0f }, true, after).second, "after a run, an order Harbinger had refused: nothing comes back");
        Spec want{ O::Gambit, R::kModeStand, 7.0f, 64.0f }, resume = want;
        bool has = false;
        R::TakeSlot(want, resume, has, Spec{ O::Run, R::kModeGoTo, 500.0f, 64.0f });
        R::TakeSlot(want, resume, has, Spec{ O::Dev, R::kModeStand, 9.0f, 64.0f });
        row(want.client == O::Dev && !has, "a higher client takes the slot from a run: what the run had kept is void");
    }
    row(R::HoldsBody(R::kModeStand, R::kModeStand) && R::HoldsBody(R::kModeGoTo, R::kModeFree) && R::HoldsBody(R::kModeFree, R::kModeGoTo) &&
            !R::HoldsBody(R::kModeFree, R::kModeFree),
        "an order holds his body (no ch.1 over it) unless a Free is wanted AND in force");
    // How a run is carried: valid specs, onto the point for hiding and cover, inside R otherwise.
    using K = R::RunKind;
    struct Carried { K kind; const char* name; std::uint32_t mode; float arriveAt90; std::uint32_t blocks; };
    constexpr Carried kCarried[] = {
        { K::Hide,    "hide",     R::kModeGoTo, 24.0f, 2 },
        { K::Step,    "step",     R::kModeGoTo, 24.0f, 1 },
        { K::Flee,    "flee",     R::kModeGoTo, 90.0f, 2 },
        { K::BackOff, "back-off", R::kModeKite, 90.0f, 1 },
    };
    for (const auto& c : kCarried) {
        const auto& rr = R::RunRowOf(c.kind);
        row(rr.mode == c.mode && R::RunArriveR(c.kind, 90.0f) == c.arriveAt90 && R::RunArriveR(c.kind, 16.0f) == 16.0f && rr.maxBlocks == c.blocks,
            std::string(c.name) + " run: its mode, how near is there (never over the leash), ends at block " + std::to_string(c.blocks));
        for (const float r : { 90.0f, 96.0f })
            row(R::SpecInvalid(rr.mode, 1.0f, 2.0f, 3.0f, r, R::RunArriveR(c.kind, r), r) == nullptr,
                std::string(c.name) + " run, R " + std::to_string(static_cast<int>(r)) + ": a valid order");
        // Which road (the switch on): only a melee back-off with no order standing stays on the plain claim.
        for (const bool melee : { false, true })
            for (const bool stands : { false, true })
                row(R::RunAsOrder(c.kind, melee, stands) == !(c.kind == K::BackOff && melee && !stands),
                    std::string(c.name) + (melee ? ", melee weapon in hand" : ", bow or spell") + (stands ? ", an order stands" : ", no order") + ": " +
                        (c.kind == K::BackOff && melee && !stands ? "plain road, he keeps swinging" : "an order"));
    }
    row(R::SwingsOnTheWay(true, false, false) && R::SwingsOnTheWay(false, true, false) && !R::SwingsOnTheWay(false, true, true) && !R::SwingsOnTheWay(false, false, false),
        "a melee weapon or bare fists swing on the way; a bare right hand beside a left spell, a bow or a right spell do not");
    // What the run's order says this lap.
    R::RunFacts on;
    on.live = on.isRun = on.inForce = true;
    on.phase = R::kPhaseTravelling;
    on.dist = 300.0f;
    on.radius = 90.0f;
    const auto with = [&](auto&& a_change) { R::RunFacts f = on; a_change(f); return R::ReadRun(f); };
    row(R::ReadRun(on) == D::Running, "run: travelling: running");
    row(with([](auto& f) { f.arrivedCount = 1; }) == D::Arrived, "run: arrivedCount on its own gen: arrived");
    row(with([](auto& f) { f.phase = R::kPhaseStanding; f.dist = 80.0f; }) == D::Arrived, "run: standing inside R: arrived");
    row(with([](auto& f) { f.phase = R::kPhaseStanding; f.dist = 200.0f; }) == D::Running, "run: standing outside R: not arrived");
    row(with([](auto& f) { f.phase = R::kPhaseStanding; f.dist = -1.0f; }) == D::Running, "run: standing, distance unknown: not arrived");
    row(with([](auto& f) { f.inForce = false; f.arrivedCount = 1; f.blockedCount = 1; f.phase = R::kPhaseStanding; f.dist = 0.0f; }) == D::Running,
        "run: the counters of the order BEFORE it say nothing (trap T5)");
    row(with([](auto& f) { f.blockedCount = 1; f.maxBlocks = 1; }) == D::Blocked, "run of 1 block: the first ends it, never left standing");
    row(with([](auto& f) { f.blockedCount = 1; f.maxBlocks = 2; }) == D::Running && with([](auto& f) { f.blockedCount = 2; f.maxBlocks = 2; }) == D::Blocked,
        "run of 2 blocks: the first is one hiccup, the second ends it");
    row(with([](auto& f) { f.blockedCount = 1; f.arrivedCount = 1; }) == D::Arrived, "run: a block after the arrival does not undo it");
    row(with([](auto& f) { f.uncarried = true; }) == D::Stalled && with([](auto& f) { f.phase = R::kPhaseYielded; }) == D::Stalled &&
            with([](auto& f) { f.phase = R::kPhaseNotCarried; }) == D::Stalled,
        "run: leashed, yielded or not carried: stalled (the drive fails after its wait)");
    row(with([](auto& f) { f.refused = true; f.inForce = false; }) == D::Refused, "run: SetMoveOrder refused: said, not waited out");
    row(with([](auto& f) { f.isRun = false; }) == D::Replaced && with([](auto& f) { f.live = false; }) == D::Ended, "run: another client's order / no claim: over");
    // M1: the reason. Only "no standard area" and "area off" are never cured by waiting; 0 is an older Harbinger, as before.
    for (std::uint32_t why = 0; why <= 7; ++why)
        row(R::CannotStartWhy(why) == (why == R::kWhyNoArea || why == R::kWhyAreaOff),
            "not-carried reason " + std::to_string(why) + (R::CannotStartWhy(why) ? ": cannot start, at once" : ": the usual timing"));
    row(!R::WhyName(0) && R::WhyName(R::kWhyOtherArea) && R::WhyName(R::kWhyStoodDown) && R::WhyName(R::kWhyAreaDisabled) && !R::WhyName(5) && !R::WhyName(7),
        "a reason is named for 1 2 3 4 6; none, waiting and not asked are not");
    // F2: the reason was missed. Harbinger's stall floor (3 s) cannot end a claim this young, so only "cannot start" did; an older end,
    // another end state or an older Harbinger bars nothing.
    row(R::CannotStartMissed(true, 51, 1.1f) && R::CannotStartMissed(true, 52, 2.7f), "dropped 1.1 / 2.7 s after filing: cannot start, barred");
    row(!R::CannotStartMissed(true, 51, 3.0f) && !R::CannotStartMissed(true, 51, 3.1f) && !R::CannotStartMissed(true, 51, 12.0f),
        "dropped after 3 s or more: may be the stall floor (a paused combat update), never barred");
    row(!R::CannotStartMissed(false, 51, 1.1f) && !R::CannotStartMissed(true, 50, 1.1f), "another end, or a Harbinger under v51: not barred");
    row(with([](auto& f) { f.cannotStart = true; f.phase = R::kPhaseNotCarried; f.inForce = false; }) == D::CannotStart, "run: cannot start: fails on the first read, order not yet in force");
}
namespace {

    // ── follower spell cost: the gates judge the charged cost, capped at the full pool (cast/CostParity.h) ──
    void CostCapRows() {
        using namespace MFO::CostParity;
        std::printf("\n== cost cap ==\n");
        // The gates refuse on cost > pool.
        const auto casts = [](float a_engine, float a_real, float a_full, float a_pool) {
            return !(CapToPool(a_engine, a_real, a_full) > a_pool);
        };
        Check(casts(40.0f, 70.0f, 60.0f, 60.0f) && !casts(40.0f, 70.0f, 60.0f, 59.0f), "engine under the pool, real over it: castable only at full");
        Check(casts(40.0f, 70.0f, 60.0f, 59.9999f), "a full pool is not missed by a fraction of a point");
        Check(CapToPool(20.0f, 30.0f, 60.0f) == 30.0f && casts(20.0f, 30.0f, 60.0f, 30.0f) && !casts(20.0f, 30.0f, 60.0f, 29.0f),
              "both under the pool: judged by the real cost");
        Check(!casts(70.0f, 150.0f, 60.0f, 60.0f) && CapToPool(70.0f, 150.0f, 60.0f) == 70.0f, "engine cost over the full pool: refused");
        Check(CapToPool(40.0f, 40.0f, 30.0f) == 40.0f && CapToPool(40.0f, 40.0f, 200.0f) == 40.0f, "parity off (price = engine): the engine cost");
        Check(CapToPool(59.8f, 90.0f, 60.0f) == 59.8f, "engine cost within the slack of the pool: the engine cost");
        const auto reserved = [](float a_engine, float a_real, float a_full, float a_r) {   // at full magicka, with a reserve floor a_r
            return !(a_full - CapToPool(a_engine, a_real, a_full * (1.0f - a_r)) < a_r * a_full);
        };
        Check(reserved(40.0f, 70.0f, 60.0f, 0.25f) && reserved(40.0f, 50.0f, 60.0f, 0.25f) && !reserved(46.0f, 70.0f, 60.0f, 0.25f),
              "a reserve of 25%: castable at full exactly where the engine cost leaves the reserve");
        Check(RatioPrice(40.0f, 1.0f) == 40.0f && RatioPrice(40.0f, 0.5f) == 40.0f && RatioPrice(40.0f, 2.5f) == 100.0f,
              "the ratio is never applied below 1");
        Check(OwedRate(13.0f, 5.0f, true) == 8.0f && OwedRate(13.0f, 5.0f, false) == 13.0f,
              "owed: the difference on a live channel, the full price without one");
        {   // a stream that ends inside its prepaid first second still costs P for it; after that P x the seconds
            constexpr float P = 13.69f, E = 5.81f;
            const auto near = [](float a_a, float a_b) { return std::fabs(a_a - a_b) < 1e-3f; };
            const float first = OwedRate(P, E, true);
            for (const float T : { 0.0f, 0.25f, 1.0f })   // MFO's beat + the engine's E x T + the settle
                Check(near(first + E * T + SettleTake(first, 0.0f, E, 1.0f - T), P), "settle: released inside the first second, the total is P");
            Check(near(first + E * 3.0f + SettleTake(first, 2.0f, E, 0.0f), 3.0f * P), "settle: at 3 s the total is P x 3");
            Check(SettleTake(P, 0.0f, 0.0f, 0.75f) == 0.0f, "settle: no channel (the beat took P) adds nothing");
        }
        Check(OwedRate(5.0f, 5.0f, true) == 0.0f && OwedRate(4.0f, 5.0f, true) == 0.0f && OwedRate(5.0f, 5.0f, false) == 5.0f,
              "owed: nothing on a live channel when the engine takes the price or more");
        // one channel, one stream (review F3): spell 1, its delivery proxy 2
        Check(ChannelIs(1, 1, 0) && ChannelIs(2, 1, 2) && !ChannelIs(3, 1, 0), "channel: the form the stream casts is its own");
        Check(!ChannelIs(1, 1, 2) && !ChannelIs(2, 1, 0), "channel: a proxy stream and a self stream of one spell do not share it");
        // the AUTO fan's one share (review F4)
        {
            FanShare s;   // the first target posted is refused on main: it never offers
            const bool second = s.Offer();
            s.Charged(5.0f);
            Check(second && !s.Offer(), "fan: the first target that reaches its deduct takes the share, once");
            FanShare none;
            (void)none.Offer();
            none.Charged(0.0f);
            Check(none.Offer(), "fan: a charge that found no channel leaves the share for the next");
        }
    }
}   // namespace

// foe.probe (native/selftest/FoeProbeCalc.h): the plan and its ten minutes, the claims on every way out, the cue clock, the reaction reader.
static void FoeProbeRows() {
    const auto row = [](bool a_ok, const char* a_what) {
        std::printf("  %s %s\n", a_ok ? "ok  " : "FAIL", a_what);
        if (!a_ok) ++g_failed;
    };
    namespace P = MFO::SelfTest::Steer;
    namespace F = MFO::SelfTest::Foe;
    namespace C = MFO::SelfTest::Calc;
    {
        bool  same = true;
        int   last = -1, rows = 0;
        float spent = 0.0f;
        bool  all   = true;
        for (const auto& r : P::kProbes) {
            const auto* rep = C::RepeatOf(r.id);
            same = same && rep && rep->target == 1 && rep->legs == 1 && P::IsProbe(r.id) && F::GroupOf(r.group) && static_cast<int>(rep - C::kRepeat) > last;
            if (rep) last = static_cast<int>(rep - C::kRepeat);
            all = all && P::MayStart(spent, r.timeoutSec);
            spent += r.timeoutSec + P::kTune.gapSec;
        }
        for (const auto& r : C::kRepeat) rows += P::IsProbe(r.id) ? 1 : 0;
        row(same && rows == static_cast<int>(std::size(P::kProbes)), "probe plan: each probe has its repeat row and its foe.watch group, in order");
        row(all && spent < 600.0f, "probe plan: all six at their full timeout, pauses included, fit under ten minutes");
        row(!P::MayStart(spent, 70.0f) && !P::MayStart(600.0f - 70.0f - P::kTune.gapSec + 1.0f, 70.0f) && P::MayStart(600.0f - 70.0f - P::kTune.gapSec, 70.0f),
            "probe plan: no run starts that could end after ten minutes");
        const auto& t = P::kTune;
        const float a = t.contactSec + static_cast<float>(t.guards) * t.guardSec + static_cast<float>(t.guards - 1) * t.restSec,
                    b = t.contactSec + static_cast<float>(t.powers - 1) * t.powerEverySec + 4.0f,
                    c = t.contactSec + t.pinnedSec,
                    d = t.standWaitSec + static_cast<float>(std::size(P::kRanges)) * t.rangeSec;
        row(a < P::kProbes[0].timeoutSec - 4.0f && b <= P::kProbes[2].timeoutSec - 0.5f && c < P::kProbes[3].timeoutSec - 4.0f && d <= P::kProbes[4].timeoutSec - 4.0f,
            "probe plan: each script fits its run's timeout");
        const int probe = C::PickRank("foe.probe_power", 0);
        row(C::PickRank("foe.watch_draugr", C::kRepeatTuning.rounds - 1) < probe && probe < C::PickRank("run.hide", 0), "pick order: foe.probe after foe.watch, before the hiding tests");
        row(MFO::SelfTest::Waits(P::kWaitMelee) && !MFO::SelfTest::Waits(P::kSpentAll), "probe plan: waiting for a melee follower is a wait, the used-up ten minutes are not");
    }
    {
        struct Api {   // Harbinger's side: what stands
            std::vector<std::uint32_t> claims, guards;
            void Release(std::uint32_t h) { std::erase(claims, h); }
            void Lower(std::uint32_t a) { std::erase(guards, a); }
        };
        constexpr std::uint32_t kFoe = 0xFF000D12u, kFol = 0xA2C94u;
        bool every = true, late = true;
        for (int e = 1; e < static_cast<int>(P::Exit::kCount); ++e) {   // every way out, by the fact that raises it
            P::Now n;
            n.timeout = 70.0f;
            n.t       = 30.0f;
            const auto x = static_cast<P::Exit>(e);
            n.scriptDone = x == P::Exit::End;           n.foeDead      = x == P::Exit::FoeDead;      n.foeGone      = x == P::Exit::FoeGone;
            n.followerDead = x == P::Exit::FollowerDead; n.followerGone = x == P::Exit::FollowerGone; n.spaceChanged = x == P::Exit::CellChange;
            n.saved = x == P::Exit::Saved;              n.loaded       = x == P::Exit::Loaded;       n.stopped      = x == P::Exit::Stopped;
            n.combatOver = x == P::Exit::CombatOver;
            if (x == P::Exit::Timeout) n.t = 70.0f;
            Api       api{ { 11, 12 }, { kFoe } };
            P::Claims c;
            c.Open();
            (void)c.Add({ P::Verb::Pin, kFoe, 11 });
            (void)c.Add({ P::Verb::Stand, kFoe, 12 });
            (void)c.Add({ P::Verb::Guard, kFoe, 21 });
            const auto got = P::ExitOf(n);
            if (got != P::Exit::None) (void)P::ReleaseAll(c, api);
            const bool ok = got == x && api.claims.empty() && api.guards.empty() && c.Size() == 0;
            if (!ok) std::printf("       way out '%s' left %zu claim(s), %zu guard(s)\n", P::kExitName[e], api.claims.size(), api.guards.size());
            every = every && ok;
            late  = late && !c.Add({ P::Verb::Pin, kFoe, 14 });
        }
        row(every, "probe claims: every way out ends the run and leaves no claim and no guard");
        row(late, "probe claims: nothing is filed behind a way out");
        P::Now run;
        run.t = 69.9f;
        run.timeout = 70.0f;
        row(P::ExitOf(run) == P::Exit::None, "probe claims: a running probe goes on");
        row(!P::FightOver(14.9f, -1.0f) && P::FightOver(15.0f, -1.0f) && !P::FightOver(40.0f, 34.1f) && P::FightOver(40.0f, 34.0f),
            "probe claims: a fight that never begins ends the run after 15 s, one that is lost after 6 s");
        row(P::Whole(P::Exit::End) && P::Whole(P::Exit::Timeout) && P::Whole(P::Exit::CombatOver) && !P::Whole(P::Exit::Saved) && !P::Whole(P::Exit::Stopped) &&
                !P::Whole(P::Exit::FoeDead) && !P::Whole(P::Exit::CellChange) && !P::Whole(P::Exit::Loaded),
            "probe count: a run cut by a save, a load, the runner, a death or a cell change never counts");
        P::Claims c;
        c.Open();
        row(c.Add({ P::Verb::Guard, kFoe, 21 }) && c.Add({ P::Verb::Guard, kFoe, 22 }) && c.Size() == 1 && c.Find(P::Verb::Guard, kFoe) == 22 &&
                c.Find(P::Verb::Guard, kFol) == 0 && !c.Add({ P::Verb::Pin, kFoe, 0 }),
            "probe claims: a newer guard takes the older one's slot, a refused ask takes none");
    }
    {
        const P::CueTiming t{ .restMs = 3500.0, .longestMs = 12000.0 };
        P::Cues c(3, t);
        int     asks = 0, began = 0, ended = 0;
        double  liveTill = -1.0, now = 0.0, last = 0.0;
        for (; now < 200000.0 && !c.Done(); now += 16.0) {
            const auto act = c.Feed(now, now < liveTill ? P::Seen::Live : liveTill > 0.0 ? P::Seen::Over : P::Seen::Nothing, true);
            if (act == P::Act::Ask) { ++asks; liveTill = now + 10000.0; }
            began += act == P::Act::Began;
            if (act == P::Act::Ended) { ++ended; liveTill = -1.0; last = now; }
        }
        row(asks == 3 && began == 3 && ended == 3 && last > 36900.0 && last < 37300.0, "probe cues: three guards of 10 s with 3.5 s between them");
        P::Cues dead(3, t);
        asks = 0;
        int gave = 0;
        for (now = 0.0; now < 200000.0 && !dead.Done(); now += 16.0) {
            const auto act = dead.Feed(now, asks > 0 ? P::Seen::Refused : P::Seen::Nothing, true);
            asks += act == P::Act::Ask;
            gave += act == P::Act::GiveUp;
        }
        row(dead.Done() && gave == 3 && dead.Began() == 0 && dead.Lost() == 3 && asks > 20 && asks < 60 && now < 20000.0, "probe cues: a refused move is tried again for 4 s, then given up");
        P::Cues mute(2, t);
        for (now = 0.0; now < 200000.0 && !mute.Done(); now += 16.0) (void)mute.Feed(now, P::Seen::Nothing, true);
        row(mute.Done() && now < 20000.0, "probe cues: no answer at all does not hang the run");
        P::Cues stuck(1, t);
        for (now = 0.0; now < 200000.0 && !stuck.Done(); now += 16.0) (void)stuck.Feed(now, P::Seen::Live, true);
        row(stuck.Done() && now < 13000.0, "probe cues: a move that never ends is cut at its longest");
        P::Cues beat(3, { .everyMs = 6000.0, .restMs = 500.0, .longestMs = 4000.0 });
        std::vector<double> at;
        double till = -1.0;
        for (now = 0.0; now < 60000.0 && !beat.Done(); now += 10.0) {
            const auto act = beat.Feed(now, now < till ? P::Seen::Live : till > 0.0 ? P::Seen::Over : P::Seen::Nothing, true);
            if (act == P::Act::Ask) { at.push_back(now); till = now + 1500.0; }
            if (act == P::Act::Ended) till = -1.0;
        }
        row(at.size() == 3 && at[1] - at[0] == 6000.0 && at[2] - at[1] == 6000.0, "probe cues: power attacks every 6 s from ask to ask");
    }
    {
        const auto body = [](double t, int attack, bool guard, float dist) { P::Body b; b.t = t; b.attack = attack; b.guard = guard; b.dist = dist; return b; };
        P::Reaction r;
        r.Open(body(0.0, 0, false, 150.0f));
        r.Feed(body(100.0, 0, false, 140.0f));
        auto first = body(300.0, 1, false, 140.0f);   // the attack data still says nothing on the first frame
        r.Feed(first);
        auto next = body(316.0, 2, false, 140.0f);
        next.power = true;
        r.Feed(next);
        next.t = 500.0;
        r.Feed(next);
        r.Feed(body(900.0, 0, true, 140.0f));
        r.Feed(body(1000.0, 0, true, 201.0f));
        r.Close();
        row(r.first == P::kPower && r.delay == 300.0 && r.n[P::kPower] == 1 && r.n[P::kSwing] == 0 && r.n[P::kRaise] == 1 && r.n[P::kAway] == 1,
            "probe reaction: the kind is read after the first frame, the delay from it; the guard and the step away are counted");
        P::Reaction was;
        was.Open(body(0.0, 0, true, 150.0f));
        was.Feed(body(400.0, 0, true, 209.0f));
        was.Close();
        row(was.began == P::kRaise && was.first == P::kNothing && was.delay < 0.0 && was.n[P::kAway] == 0, "probe reaction: a guard that was up already is no reaction");
        P::Reaction cut;
        cut.Open(body(0.0, 0, false, 150.0f));
        cut.Feed(body(50.0, 6, false, 150.0f));
        cut.Close();
        row(cut.first == P::kBash && cut.delay == 50.0, "probe reaction: an attack running at the end still counts");
    }
    row(P::HeldOf(true, 0) == P::kGuarding && P::HeldOf(true, 2) == P::kSwinging && P::HeldOf(false, 4) == P::kNeither, "probe pin: guarding, swinging, neither");
    {
        const auto s = P::SpotsFor({ 500.0f, 560.0f, 610.0f, 700.0f }, 600.0f);
        row(s.size() == 2 && s[0] == 2 && s[1] == 1 && P::SpotsFor({ 500.0f }, 150.0f).empty(), "probe range: the spot nearest to the asked distance, none outside 15%");
    }
    row(P::Counts(P::What::Guard, 2, 0.0f, 0) && !P::Counts(P::What::Guard, 1, 99.0f, 9) && !P::Counts(P::What::Power, 2, 0.0f, 0) && P::Counts(P::What::Pinned, 0, 10.0f, 0) &&
            !P::Counts(P::What::Range, 9, 9.0f, 1),
        "probe count: what makes each run count");
}

// The Deck measuring build's pure parts (native/selftest/MeasureStats.h).
// foe.watch (native/selftest/FoeWatchCalc.h): the plan, the gear rule, the blow cycle, the movement episodes, the kept-target rule.
static void FoeWatchRows() {
    const auto row = [](bool a_ok, const char* a_what) {
        std::printf("  %s %s\n", a_ok ? "ok  " : "FAIL", a_what);
        if (!a_ok) ++g_failed;
    };
    namespace F = MFO::SelfTest::Foe;
    namespace C = MFO::SelfTest::Calc;
    {
        bool same = true, order = true;
        int  legs = 0, last = -1;
        for (const auto& g : F::kGroups) {
            const auto* r = C::RepeatOf(g.id);
            same  = same && r && C::IsFoeWatch(g.id) && r->legs == 1;
            if (!r) continue;
            const int at = static_cast<int>(r - C::kRepeat);
            order = order && at > last;
            last  = at;
            legs += r->target;
        }
        int rows = 0;
        for (const auto& r : C::kRepeat) rows += C::IsFoeWatch(r.id) ? 1 : 0;
        row(same && order && rows == static_cast<int>(std::size(F::kGroups)), "foe plan: each group has its repeat row, in the same order");
        const float busy = static_cast<float>(legs) * (F::kPlan.fightSec + 5.0f);
        row(legs == 43 && busy < C::kRepeatTuning.foeSec && C::kRepeatTuning.foeSec + static_cast<float>(legs) * 13.0f < 2400.0f,
            "foe plan: 43 fights fit their run-time limit, and that limit with 13 s between fights is under 40 min");
        C::Tally t;
        for (int i = 0; i < 5; ++i) C::Leg(t, true);
        row(C::Over(t, *C::RepeatOf("foe.watch_shield")) && !C::Over(t, *C::RepeatOf("strict.goto")), "foe plan: a row's own target closes it, the strict rows keep 20");
        row(C::Round(t, 5) == C::kRepeatTuning.rounds && C::Round(t) == 2, "foe plan: rounds go by the row's target");
    }
    row(!F::RunOver(35.0f, 6.0f, 3) && F::RunOver(36.0f, 6.0f, 3) && F::RunOver(1.0f, -1.0f, 0) && !F::RunOver(39.0f, -1.0f, 2) && F::RunOver(40.0f, 25.0f, 2),
        "foe run: 30 s from the first blow (counted from 10 s at the latest), or no foe left");
    row(!F::Counts(F::Kind::Flee, 0, 4, -1.0f) && F::Counts(F::Kind::Flee, 0, 4, 3.0f) && !F::Counts(F::Kind::Flee, 0, 2, 3.0f) &&
            F::Counts(F::Kind::Melee, 3, 0, -1.0f) && !F::Counts(F::Kind::Melee, 2, 9, 3.0f),
        "foe count: a flight run needs contact beside its readings");
    {
        const auto* flee = F::GroupOf("foe.watch_flee");
        const auto* axe  = F::GroupOf("foe.watch_twohand");
        row(flee && axe && F::LendOf(*flee, 0) == 1000.0f && F::LendOf(*flee, 1) == 4000.0f && F::LendOf(*axe, 1) == 12000.0f,
            "foe lend: flight 1,000 in the first cycle and 4,000 after it, the others unchanged");
    }
    row(F::Stillborn(200.0, false) && !F::Stillborn(200.0, true) && !F::Stillborn(3500.0, false), "foe corpse: dead at once and never hit");
    {
        std::set<std::size_t> seen;
        for (int i = 0; i < 5; ++i) seen.insert(F::PickIndex(i, 5, 31));
        row(seen.size() == 5 && *seen.rbegin() < 31 && F::PickIndex(3, 5, 1) == 0 && F::PickIndex(9, 5, 0) == 0, "foe pick: another base form each run, inside the list");
    }
    {
        const F::GearSet sword{ F::kOneHand, F::kOneHand }, shield{ F::kShield, F::kShield }, axe{ F::kTwoHand, F::kTwoHand }, none{};
        const auto one = F::ListGear({ sword, axe }, false, false), all = F::ListGear({ sword, shield }, true, false), maybe = F::ListGear({ sword, sword }, false, true);
        row(one.always == 0 && one.ever == (F::kOneHand | F::kTwoHand), "gear: one of several = no sure thing, both possible");
        row(all.always == (F::kOneHand | F::kShield) && maybe.always == 0 && maybe.ever == F::kOneHand && F::ListGear({}, false, false).always == 0,
            "gear: use-all gives both, a chance of none gives nothing for sure, an empty list nothing");
        (void)none;
        F::Facts f;
        f.humanoid = true;
        F::Add(f.gear, sword);
        row(!F::Fits(F::Kind::Shield, f) && F::Fits(F::Kind::Melee, f), "fits: a sword alone is no shield foe");
        F::Add(f.gear, shield);
        row(F::Fits(F::Kind::Shield, f) && F::Fits(F::Kind::Melee, f) && !F::Fits(F::Kind::TwoHand, f) && !F::Fits(F::Kind::Draugr, f), "fits: sword and shield");
        F::Add(f.gear, F::GearSet{ 0, F::kTwoHand });
        row(!F::Fits(F::Kind::Shield, f) && F::Fits(F::Kind::Melee, f), "fits: a two-hander on some rolls is no sure shield foe");
        F::Add(f.gear, F::GearSet{ F::kBow, F::kBow });
        row(F::Fits(F::Kind::Archer, f) && !F::Fits(F::Kind::Melee, f), "fits: a sure bow is an archer and no melee foe");
        F::Facts m;
        m.humanoid = m.anySpell = m.bolt = true;
        m.gear = sword;
        row(F::Fits(F::Kind::Bolt, m) && !F::Fits(F::Kind::Stream, m) && !F::Fits(F::Kind::Melee, m), "fits: a bolt mage");
        m.stream = true;
        row(!F::Fits(F::Kind::Bolt, m) && !F::Fits(F::Kind::Stream, m), "fits: a mage with both kinds is neither group");
        F::Facts c;
        c.humanoid = true;
        c.gear = sword;
        bool ok = true;
        const int level[5] = { -1, 2, 2, 0, 1 };   // by confidence 0..4
        for (c.confidence = 0; c.confidence < 5; ++c.confidence)
            for (int lv = 0; lv < 3; ++lv) ok = ok && F::Fits(F::Kind::Flee, c, lv) == (level[c.confidence] == lv);
        row(ok, "fits: the three confidence levels of the flee group");
    }
    {   // a sword cycle at 50 fps: 300 ms draw and swing, a hit frame, follow-through to 900, 100 ms thrown, 200 walking, 300 waiting, the next blow
        F::Cycle c;
        std::vector<F::Blow> got;
        const auto feed = [&](double from, double to, int state, float dist, bool thrown = false, bool guard = false) {
            for (double t = from; t < to; t += 20.0)
                if (const auto b = c.Feed({ t, state, thrown, guard, true, dist, 150.0f })) got.push_back(*b);
        };
        feed(0, 100, 0, 400);
        feed(100, 200, 1, 140);
        feed(200, 400, 2, 140);
        feed(400, 420, 3, 130);
        feed(420, 1000, 5, 130);
        feed(1000, 1100, 0, 130, true);
        feed(1100, 1300, 0, 200);
        feed(1300, 1400, 0, 130, false, true);
        feed(1400, 1700, 0, 130);
        feed(1700, 1800, 2, 130);
        row(got.size() == 1, "blow: one cycle out when the next blow starts");
        if (!got.empty()) {
            const auto& b = got[0];
            row(b.t0 == 100 && b.hit == 400 && b.end == 1000 && b.next == 1700 && !b.late && !b.cut && b.in0 && b.inHit, "blow: start, hit frame, end and next start");
            const double sum = b.why[F::kWaiting] + b.why[F::kWalking] + b.why[F::kGuarding] + b.why[F::kStaggered] + b.why[F::kNobody];
            row(sum == b.next - b.end, "blow: the gap's parts add up to the gap");
            row(b.why[F::kStaggered] == 100 && b.why[F::kWalking] == 200 && b.why[F::kGuarding] == 100 && b.why[F::kWaiting] == 300,
                "blow: thrown, walking, guarding and waiting are told apart");
            row(b.gapMin == 130.0f && b.gapMax == 200.0f, "blow: the gap's smallest and largest distance");
        }
        got.clear();
        feed(1800, 1820, 3, 130);
        feed(1820, 1840, 2, 130);   // a combo step straight from the hit frame
        row(got.size() == 1 && got[0].end == 1820 && got[0].next == 1820, "blow: a combo step is a blow of its own with no gap");
        got.clear();
        feed(1840, 1900, 5, 130);   // the hit frame fell between two samples
        feed(1900, 1960, 4, 130);
        feed(1960, 2000, 1, 130);
        row(got.size() == 1 && got[0].late && got[0].hit == 1840 && got[0].end == 1900 && got[0].combo == 60, "blow: a missed hit frame is marked late, NextAttack is counted");
        got.clear();
        feed(2000, 2040, 0, 130, true);
        feed(2040, 8200, 0, 130);
        row(got.size() == 1 && got[0].cut && got[0].hit < 0 && got[0].next < 0, "blow: thrown out before the hit = cut; none in 6 s = no next");
        row(!c.Flush(), "blow: nothing left open");
        feed(8200, 8300, 8, 900);
        feed(8300, 8320, 11, 900);
        const auto b = c.Flush();
        row(b && b->bow && b->hit == 8300 && b->end < 0 && !b->in0, "blow: a bow shot is hit at the release, an open one comes out on Flush");
    }
    {
        F::Mover m;
        std::vector<F::Episode> got;
        const auto feed = [&](double from, double to, F::Way w) {
            for (double t = from; t < to; t += 100.0)
                if (const auto e = m.Feed(t, w)) got.push_back(*e);
        };
        feed(0, 1000, F::WayOf(300.0f, 10.0f));
        feed(1000, 1800, F::WayOf(150.0f, 170.0f));
        feed(1800, 1900, F::WayOf(150.0f, 90.0f));   // one flicker
        feed(1900, 2500, F::WayOf(150.0f, 170.0f));
        feed(2500, 3000, F::WayOf(0.0f, 0.0f));
        row(got.size() == 2 && got[1].way == F::Way::Away && got[1].t0 == 1000 && got[1].ms == 1500, "move: one back episode, a flicker does not split it");
    }
    {
        F::Kept k;
        row(!k.Hit(7, 7, 0.0) && !k.Hit(7, 0, 0.0) && k.Hit(7, 5, 0.0) && !k.Hit(8, 5, 100.0), "kept: only a hit by somebody else than the target, one at a time");
        row(!k.Due(5, 4400.0) && k.Due(5, 4500.0), "kept: the same target 4.5 s later");
        k.Close();
        (void)k.Hit(7, 5, 5000.0);
        row(!k.Due(7, 6000.0) && !k.Due(5, 9900.0), "kept: a change of target drops it");
        F::Gate g;
        row(g.Take(0.0, 1000.0) && !g.Take(900.0, 1000.0) && g.Take(1000.0, 1000.0) && g.held == 1, "gate: one line a second");
    }
}

static void MeasureStatsRows() {
    namespace C = MFO::SelfTest::Calc;
    std::printf("\nDeck measuring (selftest/MeasureStats.h)\n");
    const auto row = [](bool a_ok, const char* a_what) {
        std::printf("  %s %s\n", a_ok ? "ok  " : "FAIL", a_what);
        if (!a_ok) ++g_failed;
    };
    {
        const auto s = C::SpreadOf({ 5, 1, 3, 2, 4, 6, 7, 8, 9, 10, 11 });
        row(s.n == 11 && s.mean == 6.0f && s.min == 1.0f && s.med == 6.0f && s.p90 == 10.0f && s.max == 11.0f, "spread of 1..11: mean 6, median 6, p90 10");
        const auto one = C::SpreadOf({ 4.5f });
        row(one.n == 1 && one.min == 4.5f && one.med == 4.5f && one.p90 == 4.5f && one.max == 4.5f, "spread of one value: all of them it");
        row(C::SpreadOf({}).n == 0, "spread of nothing: n 0");
    }
    {
        C::LineBudget b{ 10.0f, 20.0f, 20.0f };
        int took = 0;
        for (int i = 0; i < 100; ++i) took += b.Take(0.0) ? 1 : 0;
        row(took == 20 && b.dropped == 80, "line budget: the burst, then dropped and counted");
        for (int i = 0; i < 100; ++i) took += b.Take(1.0) ? 1 : 0;
        row(took == 30, "line budget: one second refills the rate");
    }
    row(C::RoughlyThere(true, 900.0f, 420.0f), "pass rule: set off, came within 500 of a far point");
    row(!C::RoughlyThere(true, 900.0f, 501.0f), "pass rule: never within 500: FAIL");
    row(!C::RoughlyThere(false, 400.0f, 400.0f), "pass rule: no attempt: FAIL");
    row(C::RoughlyThere(false, 20.0f, 20.0f), "pass rule: he stood there already");
    row(C::RoughlyThere(true, 250.0f, 193.0f) && C::RoughlyThere(true, 192.0f, 175.0f), "pass rule: a short order only has to come closer (field 2026-12-23)");
    row(!C::RoughlyThere(true, 250.0f, 250.0f) && !C::RoughlyThere(true, 250.0f, 241.0f) && C::RoughlyThere(true, 250.0f, 240.0f),
        "pass rule: under 10u closer is no attempt");
    row(!C::NoStartWorth(253.0) && !C::NoStartWorth(533.0) && C::NoStartWorth(1000.0) && C::NoStartWorth(3000.0),
        "no-start: the field's 253 to 533 ms replacements are not logged, from 1 s on they are");
    {
        bool ok = true;
        for (const auto& r : C::kRepeat) {
            const bool strict = r.id.starts_with("strict."), closed = C::Unscheduled(r) != nullptr;
            ok = ok && closed == strict && (!r.id.starts_with("foe.") || (!closed && !C::Over(C::Tally{}, r)));
        }
        row(ok, "repeat plan: strict.* are closed from the start, foe.* are open");
    }
    {
        const auto* g = C::RepeatOf("strict.goto");
        row(g && g->legs == 4 && C::RepeatOf("dev.ray_census") == nullptr, "repeat plan: goto gives 4 legs a run, the census is not repeated");
        C::Tally t;
        int runs = 0;
        while (!C::Over(t, *g) && runs < 100) {
            C::RunStarted(t);
            for (int i = 0; i < g->legs; ++i) C::Leg(t, i % 2 == 0);
            C::RunEnded(t, 60.0f);
            ++runs;
        }
        row(runs == 5 && t.counted == 20 && t.passed == 10 && t.failed == 10, "repeat plan: 5 goto runs give 20 counted legs");
        C::Tally dead;
        runs = 0;
        while (!C::Over(dead, *g) && runs < 100) { C::RunStarted(dead); C::RunEnded(dead, 1.0f); ++runs; }
        row(runs == C::kRepeatTuning.emptyRow, "repeat plan: runs with no leg close the test");
        C::Tally slow;
        C::RunStarted(slow);
        C::Leg(slow, true);
        C::RunEnded(slow, C::kRepeatTuning.testSec);
        row(C::Over(slow, *g) != nullptr, "repeat plan: the time limit closes the test");
        C::Tally trickle;
        runs = 0;
        while (!C::Over(trickle, *g) && runs < 100) { C::RunStarted(trickle); if (runs % 2 == 0) C::Leg(trickle, true); C::RunEnded(trickle, 1.0f); ++runs; }
        row(runs == C::MaxRuns(*g), "repeat plan: the run limit closes a test that trickles");
        C::Tally a, b;
        a.counted = 4;
        b.counted = 1;
        row(C::Round(b) < C::Round(a), "repeat plan: the test furthest behind goes first");
    }
    {
        const int foe0 = C::PickRank("foe.watch_shield", 0), foe9 = C::PickRank("foe.watch_draugr", C::kRepeatTuning.rounds);
        const int census = C::PickRank("dev.ray_census", 0), hide = C::PickRank("run.hide", 0), goto0 = C::PickRank("strict.goto", 0),
                  goto9 = C::PickRank("strict.goto", C::kRepeatTuning.rounds), rest = C::PickRank("run.bash", 0);
        row(census < C::PickRank("magicka.direct", 0) && C::PickRank("magicka.direct", 0) < foe0, "pick order: magicka.direct right before foe.watch");
        row(census < foe0 && foe0 < foe9 && foe9 < hide && hide < goto0, "pick order: census, foe.watch, the hiding tests, then the repeats");
        row(C::PickRank("run.hide_order", 0) == hide && C::PickRank("run.step", 0) == hide, "pick order: all three hiding tests are early");
        row(goto0 < goto9 && goto9 < rest, "pick order: the rest of the registry after the last round of repeats");
    }
    {
        C::Refusals r;
        bool closed = false;
        for (int run = 0; run < 6; ++run) {   // 4 passers-by, then the run starts
            for (int i = 0; i < 4; ++i) closed = C::Refused(r) || closed;
            C::RunBegan(r);
        }
        row(!closed && r.total == 24 && r.row == 0, "refusals: a run that starts clears the count, 24 in all close nothing");
        for (int i = 0; i < C::kRefusalRow - 1; ++i) closed = C::Refused(r) || closed;
        row(!closed && C::Refused(r), "refusals: kRefusalRow in a row close the test");
        C::Refusals all;
        int n = 1;
        for (; !C::Refused(all) && n < 1000; ++n)
            if (n % 2 == 0) C::RunBegan(all);
        row(n == C::kRefusalAll, "refusals: bounded over the load however many runs start between them");
        C::Tally t;
        C::RunStarted(t);
        C::RunRefused(t);
        row(t.runs == 0 && t.empty == 0, "refusals: a refused start uses no run of a repeat");
    }
    FoeWatchRows();
    FoeProbeRows();
    row(C::BehindCover(C::kHidTorso) && C::BehindCover(7u), "cover: torso hidden counts as behind cover");
    row(!C::BehindCover(C::kHidFeet) && !C::BehindCover(C::kHidFeet | C::kHidHead) && !C::BehindCover(0u), "cover: feet or head without the torso do not");
    row(std::string_view(C::HeightNames(C::kHidFeet | C::kHidTorso)) == "feet+torso" && std::string_view(C::HeightNames(0u)) == "none", "cover: heights named");
    {
        int said = 0, n = 0;
        for (const int pct : { 0, 5, 9, 10, 14, 27, 27, 100 }) n += C::NewStep(said, pct) ? 1 : 0;
        row(n == 3, "screen: one message a tenth passed, none twice");
        row(C::EndOf(true, 179.0f) == C::End::None && C::EndOf(true, 180.0f) == C::End::Complete, "screen: complete after 3 quiet minutes with the repeats through");
        row(C::EndOf(false, 599.0f) == C::End::None && C::EndOf(false, 600.0f) == C::End::Stuck, "screen: 10 quiet minutes with repeats open says nothing more runs");
    }
    row(C::NeedsTopUp(39.0f, 100.0f) && !C::NeedsTopUp(40.0f, 100.0f) && !C::NeedsTopUp(0.0f, 0.0f), "idle player: topped up under 40% only");
    {
        C::Faults f;
        bool stop = false;
        for (int i = 0; i < 100; ++i) { stop = C::Faulted(f) || stop; C::Sampled(f); }
        row(!stop && !C::Stopped(f) && f.total == 100, "sampler faults: single throws never stop it");
        for (int i = 0; i < C::kFaultRow - 1; ++i) stop = C::Faulted(f) || stop;
        row(!stop && C::Faulted(f) && C::Stopped(f), "sampler faults: 10 in a row stop it");
    }
}

    // ── act.exploit, "use what this enemy is weak to" (iaus/ExploitPick.h) ──────────────────────────────────
    Snapshot ExploitFight(float a_fireResist, float a_frostResist, bool a_measured) {
        Snapshot s;
        s.self = Actor("Mage", 0x14F00, 200, 200, 0, 0);
        s.self.mp = 200; s.self.mpMax = 200;
        s.playerId = 0x14;
        Combatant f = Actor("Foe", 0x3B500u, 80, 100, 600.0f, 0);
        f.resists = { { Prune::kAvResistFire, a_fireResist }, { Prune::kAvResistFrost, a_frostResist } };
        s.foes = { f };
        s.currentTargetId = f.id;
        s.hasBook = true;
        // Equal cost, damage and reach: only the element differs. The frost spell has the LOWER id, so a tie would take frost.
        for (const auto& [name, id, av] : { std::tuple{ "Firebolt", 0x900u, Prune::kAvResistFire }, std::tuple{ "Ice Spike", 0x800u, Prune::kAvResistFrost } }) {
            SpellEntry e = Spell(name, id, Prune::Nature::Offense, 40, 2000, av);
            e.measured = a_measured;
            if (a_measured) e.damage = 25.0f;
            s.book.entries.push_back(e);
        }
        return s;
    }

    void ExploitRows() {
        std::printf("\n=== act.exploit: the chosen foe's weakness (iaus/ExploitPick.h) ===\n");
        const Tuning& t = DefaultTuning();
        ClassGate mage; mage.resolved = true; mage.spellsOnClass = true;
        const auto rank = [&](const Snapshot& s, const ClassGate& g, std::uint32_t a_present = 0) { return Exploit::Rank(s, g, 0x3B500u, Profile{}, t, 3, a_present); };
        const auto show = [](const char* what, const Exploit::Result& r) {
            std::printf("   %s: scored %d, best %.3f%s%s\n", what, r.scored, r.best, r.why ? ", " : "", r.why ? r.why : "");
            for (const auto& p : r.picks) std::printf("      %-10s %.3f resist %.0f\n", p.name.c_str(), p.score, p.resist);
        };
        for (const bool measured : { true, false }) {
            const auto fireWeak = rank(ExploitFight(-50.0f, 0.0f, measured), mage);
            show(measured ? "fire-weak (measured)" : "fire-weak (unmeasured)", fireWeak);
            Check(!fireWeak.picks.empty() && fireWeak.picks[0].form == 0x900u, "exploit: a fire-weak foe gets the fire spell");
            const auto frostWeak = rank(ExploitFight(0.0f, -50.0f, measured), mage);
            Check(!frostWeak.picks.empty() && frostWeak.picks[0].form == 0x800u, "exploit: a frost-weak foe gets the frost spell");
            const auto neutral = rank(ExploitFight(0.0f, 0.0f, measured), mage);
            Check(!neutral.picks.empty() && neutral.why == nullptr, "exploit: a foe with no weakness still gets a spell");
            const auto immune = rank(ExploitFight(100.0f, 100.0f, measured), mage);
            show("immune to everything", immune);
            Check(immune.picks.empty() && immune.why != nullptr, "exploit: a foe immune to everything leaves the row empty, with a reason");
        }
        // The weakness must outscore a stronger spell of the other element, not merely win a tie on damage.
        Snapshot strongFrost = ExploitFight(-50.0f, 0.0f, true); strongFrost.book.entries[1].damage = 60.0f;
        const auto outscored = rank(strongFrost, mage);
        show("fire-weak, the frost spell hits harder", outscored);
        Check(outscored.picks.size() == 2 && outscored.picks[0].form == 0x900u && outscored.picks[0].score > outscored.picks[1].score + t.tieEps,
              "exploit: the weakness outscores a stronger spell the foe is only neutral to");
        Snapshot poor = ExploitFight(-50.0f, 0.0f, true); poor.self.mp = 10;
        const auto broke = rank(poor, mage);
        Check(broke.picks.empty() && broke.why != nullptr, "exploit: no magicka for any spell leaves the row empty");
        Snapshot blast = ExploitFight(-50.0f, 0.0f, true); blast.book.entries[0].selfDelivery = true;
        const auto noBlast = rank(blast, mage);
        Check(!noBlast.picks.empty() && noBlast.picks[0].form == 0x800u && noBlast.picks.size() == 1, "exploit: a self-centred blast is never picked");

        // A foe outside the generator's top-foes cut is still judged when the row names it.
        Snapshot crowd = ExploitFight(-50.0f, 0.0f, true);
        Combatant far = crowd.foes[0];
        crowd.foes.clear();
        for (std::uint32_t i = 0; i < 6; ++i) {
            Combatant n = Actor("Near", 0x3B600u + i, 80, 100, 200.0f + 10.0f * static_cast<float>(i), 0);
            crowd.foes.push_back(n);
        }
        far.x = 1900.0f; far.dist = 1900.0f;
        crowd.foes.push_back(far);
        crowd.currentTargetId = 0x3B600u;
        const auto cut = rank(crowd, mage);
        Check(!cut.picks.empty() && cut.picks[0].form == 0x900u, "exploit: the row's own foe is judged even when the top-foes cut drops it");

        // Silver competes on the Unholy, by score.
        ClassGate any;
        const auto silverFight = [](float a_fireResist, float a_frostResist, float a_dist) {
            Snapshot s = ExploitFight(a_fireResist, a_frostResist, true);
            s.foes[0].unholy = true; s.foes[0].x = a_dist; s.foes[0].dist = a_dist;
            s.book.kit.melee = true; s.book.kit.silver = true;
            s.drawn = PostureKind::None;
            return s;
        };
        const auto hasSilver = [](const Exploit::Result& r) {
            return std::any_of(r.picks.begin(), r.picks.end(), [](const Exploit::Pick& p) { return p.silver; });
        };
        // Both clear the floor in both rows below: the score alone decides.
        const auto wins = rank(silverFight(0.0f, 0.0f, 200.0f), any);
        show("Unholy in reach, no weakness", wins);
        Check(wins.picks.size() == 3 && wins.picks[0].silver, "exploit: silver wins by score against an Unholy foe in reach");
        const auto loses = rank(silverFight(-50.0f, 0.0f, 600.0f), any);
        show("Unholy at 600 u, fire-weak", loses);
        Check(hasSilver(loses) && loses.picks[0].form == 0x900u, "exploit: the weakness spell beats silver by score against an Unholy foe out of reach");
        Snapshot notUnholy = silverFight(75.0f, 75.0f, 100.0f); notUnholy.foes[0].unholy = false;
        const auto plain = rank(notUnholy, any);
        Check(std::none_of(plain.picks.begin(), plain.picks.end(), [](const Exploit::Pick& p) { return p.silver; }),
              "exploit: silver is not offered against a foe it does nothing extra to");

        // The allow-list: five spells clear the floor, three are offered.
        Snapshot book = ExploitFight(-50.0f, 0.0f, true);
        for (std::uint32_t i = 0; i < 3; ++i) {
            SpellEntry e = book.book.entries[0];
            e.form = 0xA00u + i;
            book.book.entries.push_back(e);
        }
        const auto many = rank(book, mage);
        show("five fitting spells", many);
        Check(many.scored == 5 && many.picks.size() == 3 && many.cut.size() == 2, "exploit: only three spells are offered, so no fourth reaches the allow-list");

        // One row, one spell: Firebolt and Ice Spike were offered; while one is out the row answers with it alone.
        const std::vector<std::uint32_t> offered = { 0x900u, 0x800u };
        using Exploit::Out;
        // One of the row's spells is doing a_out, the others nothing.
        const auto only = [](std::uint32_t a_form, Out a_out, bool a_here = true) {
            return [=](std::uint32_t f) { return f == a_form ? Exploit::Standing{ a_out, a_here } : Exploit::Standing{}; };
        };
        const auto none = only(0, Out::No);
        const auto fresh = [&]() { return rank(ExploitFight(-50.0f, 0.0f, true), mage); };
        const auto ranked = [&](std::uint32_t a_present) { return rank(ExploitFight(-50.0f, 0.0f, true), mage, a_present); };
        constexpr float kSlightWeakness = -3.0f;
        const auto here = Exploit::Answer(offered, only(0x800u, Out::Going), ranked);
        Check(here.held && here.picks.size() == 1 && here.picks[0].form == 0x800u, "exploit: a spell out at this foe is the row's only answer");
        const auto moved = Exploit::Answer(offered, only(0x800u, Out::Going, false), ranked);
        Check(!moved.held && moved.picks.size() == 1 && moved.picks[0].form == 0x800u, "exploit: a spell out at another foe is the only one offered");
        const auto wait = Exploit::Answer(offered, only(0x800u, Out::Going, false), [&](std::uint32_t) {
            Exploit::Result r = fresh();
            std::erase_if(r.picks, [](const Exploit::Pick& p) { return p.form == 0x800u; });
            return r;
        });
        Check(wait.picks.empty() && wait.why != nullptr, "exploit: and none at all if it no longer fits");
        Check(!moved.judged && !wait.judged, "exploit: a spell going elsewhere keeps its next fire unspent");
        Check(Exploit::Answer(offered, none, ranked).picks.size() == 2, "exploit: nothing out, the fresh ranking stands");

        // JUDGED PER FIRE. Ice Spike is claimed on rank 2's hand; the foe is fire-weak. Times in ms: how long ago the claim fired and the row last ranked.
        constexpr std::int64_t kSettle = 250;
        const auto spikeIn = [&](Out a_out) { return Exploit::Answer(offered, only(0x800u, a_out), ranked); };
        const auto idle = Exploit::HandState({ 2, true, false, false, 300 }, 2, 2000, kSettle);
        const auto done = spikeIn(idle);
        Check(!done.held && done.judged && done.picks.size() == 2 && done.picks[0].form == 0x900u && done.displaces == 0x800u,
              "exploit: fired and idle, the row ranks again and the better pick takes the present one's place");
        const auto recharging = Exploit::HandState({ 2, true, /*casting*/ true, false, 300 }, 2, 2000, kSettle);
        Check(recharging == Out::Fired && spikeIn(recharging).picks[0].form == 0x900u, "exploit: fired and already charging again, the row still ranks again");
        Check(Exploit::HandState({ 2, true, true, false, 433 }, 2, /*ranked at that fire*/ 133, kSettle) == Out::Going, "exploit: one fire is ranked once");
        Check(Exploit::HandState({ 2, true, true, false, 300 }, 2, 1500, kSettle) == Out::Fired, "exploit: the next fire is ranked again");
        const auto fresh100 = Exploit::HandState({ 2, true, true, false, 100 }, 2, 2000, kSettle);
        Check(fresh100 == Out::Going && spikeIn(fresh100).held, "exploit: nothing changes hands in the first moment after a fire");
        Check(spikeIn(Exploit::HandState({ 2, true, false, false, -1 }, 2, Exploit::kNeverRankedMs, kSettle)).held, "exploit: claimed and not yet fired is held");
        Check(Exploit::HandState({ 2, true, true, true, 900 }, 2, 2000, kSettle) == Out::Going && Exploit::HandState({ 2, true, false, true, 900 }, 2, 133, kSettle) == Out::Fired,
              "exploit: a running stream is not cut, an ended one is ranked again");
        const auto others = spikeIn(Exploit::HandState({ 3, true, true, false, -1 }, 2, 2000, kSettle));
        Check(!others.held && others.displaces == 0 && others.picks.size() == 2 && others.picks[0].form == 0x900u,
              "exploit: another row's claim holds nothing and is not displaced");
        const auto same = Exploit::Answer(offered, only(0x900u, Out::Fired), ranked);
        Check(!same.picks.empty() && same.picks[0].form == 0x900u && same.judged, "exploit: the same spell wins again and its fire is spent");
        const auto unread = Exploit::Answer(offered, only(0x800u, Out::Fired), [](std::uint32_t) { return Exploit::Result{}; });
        Check(unread.held && !unread.judged && unread.picks[0].form == 0x800u, "exploit: a lap that cannot score the foe keeps the present spell and its fire");
        const auto gone = Exploit::Answer(offered, only(0x800u, Out::Fired), [&](std::uint32_t p) { return rank(ExploitFight(0.0f, 100.0f, true), mage, p); });
        Check(!gone.judged && gone.displaces == 0x800u && gone.picks.size() == 1 && gone.picks[0].form == 0x900u,
              "exploit: a present spell the foe is now immune to is replaced, never held again");

        // A BETTER PICK THAT WAS REFUSED leaves the present claim standing, whether it fired and idles or charges again.
        const auto behind = [&](std::uint32_t a_refused) {
            return Exploit::Answer(offered, only(0x800u, Out::Fired), [&](std::uint32_t p) {
                return Exploit::Rank(ExploitFight(-50.0f, 0.0f, true), mage, 0x3B500u, Profile{}, t, 3, p, [&](const Exploit::Pick& c) { return c.form != a_refused; });
            });
        };
        const auto refused = behind(0x900u);
        Check(refused.picks.size() == 2 && refused.picks[0].form == 0x800u && refused.judged, "exploit: a refused better pick does not displace the present spell");
        Check(behind(0u).picks[0].form == 0x900u, "exploit: and does again once it is not refused any more");
        // Five spells clear the floor, the present one ranks last: it is still offered, behind two better ones (never cut).
        const auto last = Exploit::Answer({ 0x800u }, only(0x800u, Out::Fired), [&](std::uint32_t p) { return rank(book, mage, p); });
        show("five fitting spells, the worst one is present", last);
        Check(last.picks.size() == 3 && last.picks[2].form == 0x800u && last.judged, "exploit: the present spell is never cut, he can always go back to it");

        // NEVER TWO SPELLS OF ONE ROW: the row's own laps, a claim that recharges in the lap it fires. The foe turns fire-weak after the second cast.
        // A pick acts as Fire does it: refused before anything is given up, or the displaced claim goes first.
        struct Sim { std::vector<std::uint32_t> claims; std::int64_t fired = -1, rankedAt = -1000000; int rankings = 0, casts = 0, two = 0; };
        const auto run = [&](std::uint32_t a_gateRefuses, bool a_silverRefused) {
            Sim m;
            std::vector<std::uint32_t> known;
            std::int64_t claimedAt = 0;
            for (std::int64_t now = 0; now < 12000; now += 133) {
                if (!m.claims.empty() && now - claimedAt >= 900) { m.fired = now; claimedAt = now; ++m.casts; }   // fires, and charges again at once
                const float fire = m.casts >= 2 ? -50.0f : 90.0f;
                const auto ans = Exploit::Answer(known, [&](std::uint32_t f) {
                    const bool mine = std::find(m.claims.begin(), m.claims.end(), f) != m.claims.end();
                    return Exploit::Standing{ mine ? Exploit::HandState({ 2, true, true, false, m.fired < 0 ? -1 : now - m.fired }, 2, now - m.rankedAt, kSettle) : Out::No, true };
                }, [&](std::uint32_t p) {
                    ++m.rankings;
                    Snapshot s = silverFight(fire, 0.0f, 200.0f);
                    if (!a_silverRefused) s.foes[0].unholy = false;
                    return rank(s, any, p);
                });
                if (ans.judged && !ans.held) m.rankedAt = now;
                if (!ans.held) { known.clear(); for (const auto& p : ans.picks) if (!p.silver) known.push_back(p.form); }
                for (const auto& p : ans.picks) {
                    if (p.silver || p.form == a_gateRefuses) continue;   // refused while the present spell still stands
                    if (std::find(m.claims.begin(), m.claims.end(), p.form) != m.claims.end()) break;
                    if (ans.displaces != 0) std::erase(m.claims, ans.displaces);
                    m.claims.push_back(p.form); m.fired = -1; claimedAt = now;
                    break;
                }
                if (m.claims.size() > 1) ++m.two;
            }
            return m;
        };
        const auto swaps = run(0u, false);
        std::printf("   laps, back-to-back recharge: %d casts, %d rankings, two at once %d, ends with %08X\n", swaps.casts, swaps.rankings, swaps.two, swaps.claims[0]);
        Check(swaps.two == 0 && swaps.claims == std::vector<std::uint32_t>{ 0x900u } && swaps.rankings >= swaps.casts && swaps.rankings <= swaps.casts + 1,
              "exploit: recharging back to back he changes to the better spell, ranks once per cast and never has two out");
        const auto kept = run(0x900u, true);
        std::printf("   laps, fire and silver refused: %d casts, %d rankings, two at once %d, ends with %08X\n", kept.casts, kept.rankings, kept.two, kept.claims[0]);
        Check(kept.two == 0 && kept.claims == std::vector<std::uint32_t>{ 0x800u } && kept.casts >= 12 && kept.rankings <= kept.casts + 1,
              "exploit: with every better pick refused all fight, the present spell never misses a cast");

        // The margin: Firebolt is a little better, inside kSwitchMargin, so the fired Ice Spike stays.
        const auto slight = [&](std::uint32_t a_present) { return rank(ExploitFight(kSlightWeakness, 0.0f, true), mage, a_present); };
        const auto plainSlight = slight(0);
        show("barely fire-weak", plainSlight);
        const float gap = plainSlight.picks.size() == 2 ? plainSlight.picks[0].score - plainSlight.picks[1].score : 0.0f;
        std::printf("  barely fire-weak: score gap %.4f\n", gap);
        Check(plainSlight.picks.size() == 2 && plainSlight.picks[0].form == 0x900u && gap >= t.tieEps && gap < Exploit::kSwitchMargin,
              "exploit: the margin case is a real gap inside the margin");
        const auto stays = Exploit::Answer(offered, only(0x800u, Out::Fired), slight);
        Check(!stays.picks.empty() && stays.picks[0].form == 0x800u, "exploit: no switch inside the margin");
    }

int main() {
    std::printf("IAUS core harness (card I2). Curves and weights = DefaultTuning() (native/iaus/Catalogue.cpp).\n");
    MageLowMagickaFireWeak();
    MeleeLowHpHeal();
    NearEqualAtEachRank();
    PlayerFocus();
    MomentumAndWindow();
    TiesAndPosture();
    ReviewRound1();
    Budget();
    BigBoard();
    Generation();
    PartyRows();
    SharedTauntPowerRules();
    ReachLearning();
    ReachSequences();
    EngineFillRules();
    SpellWorthRules();
    SpellWorthReader();
    OcclusionHoldBound();
    HideHold();
    ExploitRows();
    DisengageRules();
    BatchI();
    ClassCurveRows();
    SchoolAffinityRows();
    SpellPerkRows();
    MoveHealRows();
    HandLostRows();
    LightRows();
    Field1117bRows();
    CastStutterRows();
    BuffPotions();
    ConsumablesWorth();
    LootNeedScores();
    TownNeedRows();
    RankedKeepAndStealRows();
    GemWorthRows();
    SeatRowRules();
    FireOnceAndPartyGapRules();
    SummonRuleRows();
    SkillGrantRows();
    ViewDefaults();
    SelfTestJudgeRows();
    MeasureStatsRows();
    MoveClaimRows();
    MoveOrderRuleRows();
    CostCapRows();
    g_failed += MoveRows(MOVE_GOLDEN, false);
    g_failed += GearRows();
    g_failed += SolidRows();
    g_failed += SidestepRows();
    std::printf("\n%d check(s) failed\n", g_failed);
    return g_failed;
}
