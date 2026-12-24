#pragma once
// iaus_sim/FoeAi.h -- A FOE DECIDES BY THE GAME'S OWN RULES (iaus-sim-v4.md 40; the plan: foe-ai-from-game-plan.md). HOST-ONLY.
//
// One table (kFoeRules), one switch and one function per rule. Each function is the transcription of ONE engine function, whose 1.6.1170 address and Address Library id stand in its row.
// Marks:  READ = disassembled, a path that exists and not one that was seen running.  INFERRED = a reading of what a read part means.  MODEL = the simulator's own stand-in.
//
// TO ADD A RULE: a row in kFoeRules (and its terms in kFoeTerms), its function below, its switch in Data.h, its line in Ship.h kSwitches and in shipped/ship_rows.py MODEL, a block in FoeTest.h.
// The settings a rule reads are named in its row: Load.h refuses a list that lacks one while the rule plays, so a default is never played in silence.
//
// Who, foeTarget: everybody whose choice is his own AI's. Foes, summons, and a follower (the player among them) where no order names a foe: in the game that is one selector for all. Only the lab's scripted player keeps the lab's roll.
// Who, the attack rules (foeAttack, foeAttackPick, foeGroup, foeBash): those who fight by an actor's own style, Fight::OwnAi: foes and summons. A follower's own blows stay the lab's.
// No rule here reads who is the player but where the engine does: the group rule and the crowd it counts (foeGroup), nothing else.
// KNOWN GAPS of foeTarget: (1) his clocks stand still while he is busy: the selector is asked from Brain, which a body in the middle of a blow, a cast or a stagger does not run, so a
// due ask waits for its end (the game asks from the combat update, whatever the body does), and "in sight under 2 s ago" ages meanwhile. (2) A target his group has lost is dropped at once and
// the ask runs without him: the game keeps scoring his current target as long as the group knows him, and with no candidate at all goes for the one he knew of last.
// Draws: none from R or V and no draw site (World.h kDrawSites stays). A rule that rolls uses Fight::EventUnit with its own FoeDraw number.
//
// Read by Load.h before World.h knows a Fight, so what needs one is a template.
#include "iaus_sim/Data.h"

#include <array>
#include <cfloat>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace Sim {

    // The `quantity` of Fight::EventUnit, one per kind of roll, never used twice. The guard is the first (World.h OwnGuard).
    enum FoeDraw : std::uint64_t { kDrawOwnGuard = 1, kDrawAttack = 2, kDrawPickOne = 3, kDrawPickRoll = 4, kDrawBash = 5, kDrawOffBash = 6 };

    enum class FoeMark { Read, Inferred, Model };
    inline constexpr const char* kFoeMarkName[] = { "READ", "INFERRED", "MODEL" };

    struct FoeRule {
        const char* name;                      // = its switch in Ship.h
        bool (*on)();
        const char* engine;                    // 1.6.1170 rva (id); 1.5.97 rva (id)
        const char* settings;                  // the game settings it reads, space between
        FoeMark mark;
        bool fitted;                           // held against the Deck's own counts
    };
    inline constexpr FoeRule kFoeRules[] = {
        { "foeTarget", [] { return g_foeTarget != 0; }, "scorer 0x84D280 (47195), cache 0x84CFE0 (47191); 1.5.97 0x7B5FF0 (45922), 0x7B5E50 (45918)", "fCombatSelectTargetUpdateTime fCombatSelectTargetSwitchUpdateTime", FoeMark::Read, false },
        { "foeAttack", [] { return g_foeAttack != 0; }, "chance 0x8DCC20 (50674), tree 0x8A46D0 (49182), leaf 0x8A4080 / 0x8A5850 (49178 / 49213); 1.5.97 0x845A10 (49747), tree 0x80DF60 (48151), leaf 0x80D8C0 / 0x80DE30 (48147 / 48150)",
          "fCombatAttackChanceMin fCombatAttackChanceMax fCombatAttackChanceBlockingSwingMult fCombatAttackChanceBlockingMultMax fCombatAttackChanceBlockingMultMin fCombatAttackChanceLastAttackBonus fCombatAttackChanceLastAttackBonusTime", FoeMark::Read, false },
        { "foeAttackPick", [] { return g_foeAttackPick != 0; }, "loop 0x8A28B0 (49170), weight 0x8DCD30 (50675), list 0x8A3960 (49176), hit times 0x8A3D30 (49177); 1.5.97 0x80C020 (48139), 0x845B30 (49748), list not read, 0x80D560 (48146); cone 0x852C30 (47297)", "fCombatAttackStrikeAngleMult", FoeMark::Read, false },
        { "foeGroup", [] { return g_foeGroup != 0; }, "0x8DBFD0 (50637), the count 0x763C60 (41238); 1.5.97 0x844C70 (49710), 0x6CF960 (40235)", "fCombatGroupOffensiveMultMin fCombatActiveCombatantLastSeenTime fCombatActiveCombatantAttackRangeDistance", FoeMark::Read, false },
        { "foeBash", [] { return g_foeBash != 0; }, "0x8DD020 / 0x8DD080 (50682 / 50683), mult 0x8DD0E0 (50684), tree 0x86B780 (47843), leaf 0x86C3B0 (47860); 1.5.97 0x845E20 / 0x845E80 (49755 / 49756), 0x845EE0 (49757), tree 0x7D4620 (46640)",
          "fCombatBashChanceMin fCombatBashChanceMax fCombatOffensiveBashChanceMin fCombatOffensiveBashChanceMax fCombatBashTargetBlockingMult fCombatBashReach", FoeMark::Read, false },
    };
    struct FoeTerm { const char* rule; const char* what; FoeMark mark; const char* stand; };   // stand: what the simulator puts there
    inline constexpr FoeTerm kFoeTerms[] = {
        { "foeTarget", "+1000 he sees him: line of sight on the last detection pass, that pass under 2 s old", FoeMark::Read, "Fight::Level's line of sight at the ask (MODEL: the pass is always fresh)" },
        { "foeTarget", "+1000 instead, his current target only: in sight less than 2 s ago", FoeMark::Read, "the last step Fight::Sees held (MODEL: without the detection range)" },
        { "foeTarget", "+100 in his view cone on that pass", FoeMark::Read, "Fight::Level's view cone" },
        { "foeTarget", "+100 his current target", FoeMark::Read, "his combat target, a taunt's while it lasts" },
        { "foeTarget", "+100 both hold a melee weapon or nothing, or neither does", FoeMark::Read, "MeleeArmed (MODEL: the stance, not the item)" },
        { "foeTarget", "+1000 x (1 - min(distance, 2048) / 2048); another cell counts as 2048", FoeMark::Read, "Fight::Dist; one place is one cell, so the cell terms (-2500 without a path) cannot act" },
        { "foeTarget", "+ a float at 0x31AB8C8 when somebody else already attacks him", FoeMark::Inferred, "0: nothing in the image writes it by address" },
        { "foeTarget", "-2000 outside his combat area, unless his own reach is fCombatRangedDistance or more: the area is a sphere, 0x55B310 (33261) to 0x7F9B40; no area counts as inside; a path is asked only in another cell", FoeMark::Read, "NOT PLAYED: a fight here has no combat area, so nobody is outside it. That he cannot be reached is no part of the score" },
        { "foeTarget", "-500 fleeing", FoeMark::Read, "Combatant::fleeing" },
        { "foeTarget", "-500 dead", FoeMark::Read, "cannot act: a dead or downed body is no candidate (MODEL for the downed)" },
        { "foeTarget", "scored are only those his group detects and has not lost, or his current target while the group knows him", FoeMark::Read, "Fight::GroupHas for a foe; the party knows every foe (MODEL), as in the lab" },
        { "foeTarget", "no candidate at all: the one he knew of last", FoeMark::Read, "NOT PLAYED: he has no target, as in the lab (how a foe searches is unread)" },
        { "foeTarget", "asked again after 1 s, 3 s after a change; at once when the cached one is gone", FoeMark::Read, "the two settings; at once also when his group has lost him; not while he is busy (MODEL: the two known gaps above)" },
        { "foeTarget", "equal scores: the first in the group's list", FoeMark::Read, "the first in the fight's list (MODEL: the order)" },
        { "foeAttack", "chance = min + (max - min) x offensive mult, not clamped; x the style's larger stagger mult on a staggered target; while he guards x 0 against a swing, x (0.67 to 0.2 by his defense) else; up to x 1.5 over 5 s since his last hit frame", FoeMark::Read, "AttackChance, term by term; held against the engine's own numbers (--foe-golden)" },
        { "foeAttack", "asked 0.25 s after a miss, at once after a blow", FoeMark::Read, "Body::think: 0.25 s, a step of the simulator more on average. The lab's pause is not played beside it" },
        { "foeAttack", "a blow lasts until the next may start (attack state 4 or 0)", FoeMark::Read, "INFERRED: that the event AttackWinStart is what sets state 4. The animation's AttackWinStart, else its attackStop, else its whole length, mean over the clips of the attack (MODEL: the mean), over the weapon's speed" },
        { "foeAttack", "after the window (AttackWinEnd) the state is no longer 4: one who has not struck by then waits for attackStop", FoeMark::Inferred, "NOT PLAYED: he goes on asking every 0.25 s. A greatsword's window is 0.43 to 0.80 s of a clip that stops at 1.67" },
        { "foeAttack", "what ends a blow frees him: the tree asks again with his body", FoeMark::Inferred, "Fight::CutShort: a stagger, a paralysis, a calm, a side step. The Deck: 0.37 s median after a stagger" },
        { "foeAttack", "no blow against one swinging while he guards, a blow else ends the guard", FoeMark::Inferred, "FoeFromGuard: the cut is READ, that the blow takes the guard down is INFERRED" },
        { "foeAttack", "no cut while guarding against one who holds a hostile spell", FoeMark::Read, "HoldsMagic (MODEL: the stance, not the spell in hand)" },
        { "foeAttack", "out of reach is a miss like any other", FoeMark::Read, "the lab's own reach gate; no travel of the attack, no prediction of where the two will be (MODEL)" },
        { "foeAttack", "the target's recoil state 2 counts as staggered", FoeMark::Read, "NOT PLAYED: the simulator has one recoil, off a shield, and which state that is was not read. It counts for the bash only" },
        { "foeAttackPick", "draw by weight, then roll that weight again; on a failure that attack is out and the draw repeats", FoeMark::Read, "FoePick" },
        { "foeAttackPick", "his attacks: his own records or his template's, with an attack race that race's behind them, else his race's (0x1CC4D0 (14098), 0x442F20 (27405), 0x3BAD70 (24720)); those whose event the animation set of his weapon has, no bash; not in their own cooldown; without stamina only the free ones", FoeMark::Read, "<list>.attacks.json (extract_attacks.py). A leveled template: its first actor, and only for a placement of that race (MODEL). The cooldown runs from the start of the blow (MODEL). Free: all but the power attacks (MODEL, as the lab charges)" },
        { "foeAttackPick", "weight = the record's chance; on a staggered target x the style's mult for a plain or a power attack; else a power attack at one who guards and faces him x the style's", FoeMark::Read, "AttackWeight" },
        { "foeAttackPick", "strike cone: his heading + the record's attack angle within its strike angle x 0.67 of the target (0x852C30 (47297))", FoeMark::Read, "InStrikeCone: an attack to the side is out on a target in front" },
        { "foeAttackPick", "reach at the hit frame", FoeMark::Read, "NOT PLAYED: the lab's reach gate has let him through (MODEL)" },
        { "foeAttackPick", "the left hand's attacks and no others when the slot of what he strikes with is the left hand (context 0x8A25B0 (49167), list 0x8A3960 (49176)); bare hands have the slot of RACE UNES (0x812720 (44889))", FoeMark::Read, "AttackBook::For: the atronachs of flame and storm, the ash guardian. A second weapon in the left hand: NOT PLAYED, the world data does not say who holds one" },
        { "foeAttackPick", "nothing in the list: no blow", FoeMark::Read, "so: a dragon priest, a seeker, a ballista strikes no melee blow" },
        { "foeAttackPick", "the record's damage mult, an attack with several hits", FoeMark::Model, "NOT PLAYED: a power attack hits as in the lab, a blow hits once" },
        { "foeGroup", "offensive mult x max(group mult ^ (n - 1), 0.1) for one whose target is the PLAYER while n > 1 are on him", FoeMark::Read, "OffMult. On a follower never, as the engine has it" },
        { "foeGroup", "n: foes whose target is the player, who saw him under 5 s ago, within their weapon's range + 512", FoeMark::Read, "Crowd (MODEL: a bow's and a spell's range is fCombatRangedDistance; the group's own state is not asked)" },
        { "foeBash", "out of the open: chance by the offensive mult; from behind his guard: by his defense; asked every 0.25 s", FoeMark::Read, "FoeBash. Before the attack where both are due (MODEL: which slot goes first)" },
        { "foeBash", "x the style's bash, then the first that holds: target recoiling, in a power swing, in a swing, guarding and facing him (x 0). A casting target counts for nothing", FoeMark::Read, "BashMult" },
        { "foeBash", "then the pick loop over the race's bash attacks", FoeMark::Read, "FoePick; needs stamina and something to bash with; a power bash is a bash (MODEL)" },
        { "foeBash", "reach: fCombatBashReach + both radii", FoeMark::Read, "with the lab's radii and its 0.9" },
    };

    // The rules in force, for the line every run says ("" = none): foeTarget:engine(unfitted).
    [[nodiscard]] inline std::string FoeLine() { std::string o; for (const FoeRule& r : kFoeRules) if (r.on()) o += (o.empty() ? "" : ",") + std::string(r.name) + ":engine" + (r.fitted ? "" : "(unfitted)"); return o; }
    // The first setting a rule in force reads that `has` does not know ("" = none).
    template <class Has> [[nodiscard]] std::string FoeMissing(const Has& has) {
        for (const FoeRule& r : kFoeRules) if (r.on()) { const std::string s = r.settings; for (std::size_t p = 0; p < s.size();) { std::size_t q = s.find(' ', p); if (q == std::string::npos) q = s.size(); if (const std::string k = s.substr(p, q - p); !has(k)) return k; p = q + 1; } }
        return {}; }
    // --foe-rules
    inline void PrintFoeRules() {
        for (const FoeRule& r : kFoeRules) { std::printf("%s  %s%s  %s\n    settings: %s\n", r.name, kFoeMarkName[static_cast<int>(r.mark)], r.fitted ? "" : " (unfitted: no Deck count yet)", r.engine, r.settings);
            for (const FoeTerm& t : kFoeTerms) if (std::string(t.rule) == r.name) std::printf("    %-8s  %s  |  %s\n", kFoeMarkName[static_cast<int>(t.mark)], t.what, t.stand); } }

    // ── foeTarget ───────────────────────────────────────────────────────────────────────────────────────────────────────────────────
    // THE SCORE of one candidate, 0x84D280 (47195) line by line. What it does NOT hold: who hit him, how hard, how often. The record behind the first terms (0x68F7A0) is his DETECTION
    // state of the candidate: 0x7B1AF0 (42760) writes it from CalculateDetection's own outputs (+0x15 line of sight, +0x14 view cone, +0x18 last in sight, +0x38 last pass).
    struct TargetFacts { float dist = 0; bool sees = false, sawLately = false, inCone = false, current = false, sameArms = false, outside = false, fleeing = false; };
    inline constexpr float kCrowdScore = 0.0f;
    [[nodiscard]] inline float TargetScore(const TargetFacts& q) {
        float s = 0.0f;
        if (q.sees || (q.current && q.sawLately)) s = 1000.0f;
        if (q.inCone) s += 100.0f;
        if (q.current) s += 100.0f;
        if (q.sameArms) s += 100.0f;
        s += (1.0f - std::min(q.dist, 2048.0f) * (1.0f / 2048.0f)) * 1000.0f;
        s += kCrowdScore;
        if (q.outside) s -= 2000.0f;
        if (q.fleeing) s -= 500.0f;
        return s;
    }
    // Is his choice his own AI's under this switch?
    template <class F, class B> [[nodiscard]] bool FoeTargetOn(const F& f, const B& x) { return g_foeTarget != 0 && !(&x == &f.b[0] && x.ctl < 0); }
    // 0x853D80 (47303): the right hand's weapon is one of the six melee kinds, or both hands are empty. A spell, a staff, a bow: no.
    // A foe before his first choice stands in no stance yet (Brain sets it after the target): then what he carries and favours says it, by Brain's own test at no distance.
    template <class F, class B> [[nodiscard]] bool MeleeArmed(const F& f, const B& x) {
        if (x.ctl < 0) { if (x.stanceSet) return !x.rangedMode && !x.casterMode; const Style& st = f.StyleOf(x); const bool bow = x.spec->ranged.Has() && x.arrows > 0;
            return !(!x.spec->spells.empty() && st.wMagic >= 0.9f) && !(bow && (st.wRanged > st.wMelee || !x.spec->melee.Has())); }
        const auto& c = f.ctl[static_cast<std::size_t>(x.ctl)]; using P = decltype(c.drawn);
        return c.drawn == P::Melee || c.drawn == P::Silver || (c.drawn == P::None && c.build->spells.empty()); }
    template <class F, class B> [[nodiscard]] bool RangedArmed(const F& f, const B& x) {
        if (x.ctl < 0) return (x.spec->ranged.Has() && x.arrows > 0) || !x.spec->spells.empty();
        const auto& c = f.ctl[static_cast<std::size_t>(x.ctl)]; using P = decltype(c.drawn);
        return c.drawn == P::Bow || c.drawn == P::Staff || (c.drawn == P::None && !c.build->spells.empty()); }
    // Can he not get at the other? Off the ground, or the place's floors under the two are joined by no link of any kind. MODEL of the test Harbinger's aversion makes of the next best (no part of the score).
    template <class F, class B> [[nodiscard]] bool NoWay(const F& f, const B& x, const B& o) {
        if (RangedArmed(f, x)) return false;
        if (o.c.outOfMeleeReach) return true;
        if (!f.env || x.nav.tri < 0 || o.nav.tri < 0) return false;
        const auto& w = f.env->weak; const auto a = static_cast<std::size_t>(x.nav.tri), c = static_cast<std::size_t>(o.nav.tri);
        return a < w.size() && c < w.size() && w[a] != w[c]; }
    template <class F, class B> [[nodiscard]] TargetFacts FactsOf(const F& f, const B& x, const B& o) {
        TargetFacts q; const auto d = f.Level(x, o); q.dist = f.Dist(x, o); q.sees = d.los; q.inCone = d.inViewCone; q.current = o.c.id == x.c.targetId; q.sawLately = f.now - x.sawTargetAt < 2.0;
        q.sameArms = MeleeArmed(f, x) == MeleeArmed(f, o); q.fleeing = o.c.fleeing; return q; }
    // Who may be scored: the selector takes only a target his group knows and has not lost.
    template <class F, class B> [[nodiscard]] bool MayTarget(const F& f, const B& x, const B& o) {
        return &o != &x && F::Up(o) && (o.Party() != x.Party() || f.now < x.frenzyUntil) && (x.Party() || f.GroupHas(o)); }
    // The ask: the best, or, when it is averted from him (Harbinger ch.32: the scorer runs again without him, and that answer counts when it is one he may go for: not fleeing, not out of his reach), the next.
    template <class F, class B> [[nodiscard]] B* FoeAsk(F& f, B& x) {
        B* best = nullptr; B* next = nullptr; float bs = -FLT_MAX, ns = -FLT_MAX;
        for (B& o : f.b) { if (!MayTarget(f, x, o)) continue; const float s = TargetScore(FactsOf(f, x, o));
            if (s > bs) { next = best; ns = bs; best = &o; bs = s; } else if (s > ns) { next = &o; ns = s; } }
        if (!x.Party() && best && f.AvertedNow(x, *best)) { const bool ok = next && !next->c.fleeing && !NoWay(f, x, *next); if (best->ctl == 0) ++(ok ? f.t.averted : f.t.avertKept); if (ok) return next; }
        return best; }
    // 0x84CFE0 (47191): the cached pick, asked again on its timer. `pinned`: who a taunt or an order names (Harbinger ch.20 answers after the selector, which runs on underneath, so its pick is there when the pin ends).
    // --disengage-dnd: while somebody is no valid target, the pick on him is asked again at once.
    template <class F, class B> [[nodiscard]] B* FoeTarget(F& f, B& x, B* pinned) {
        B* p = f.Find(x.foePick); const bool gone = !p || !MayTarget(f, x, *p), barred = !gone && !x.Party() && g_t2.dnd && f.now < p->dndUntil;
        if (gone || barred || f.now > x.retargetAt) {
            p = FoeAsk(f, x); const std::uint32_t id = p ? p->c.id : 0; const auto& r = f.D->rules;
            x.retargetAt = f.now + static_cast<double>(id != x.foePick ? r.selSwitch : r.selSame); x.foePick = id; }
        B* tg = pinned ? pinned : p; if (tg && tg->c.id != x.c.targetId) x.sawTargetAt = -1e9;
        return tg; }
    // ── foeGroup ────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
    [[nodiscard]] inline float FoeLerp(float t, float a, float b) { return a + (b - a) * t; }   // the engine's (0x8DC050): not clamped, LoreRim's styles go past 1
    // 0x8DBFD0 (50637). n = player + 0xAC8.
    [[nodiscard]] inline float OffMult(const Rules& r, float off, float group, bool vsPlayer, int n) { return group >= 1.0f || !vsPlayer || n <= 1 ? off : off * std::max(std::pow(group, static_cast<float>(n - 1)), r.grpMin); }
    // 0x763C60 (41238): how many are on the player.
    template <class F> [[nodiscard]] int Crowd(const F& f) {
        const auto& p = f.b[0]; const Rules& r = f.D->rules; int n = 0;
        for (const auto& o : f.b) if (!o.Party() && F::Up(o) && o.c.targetId == p.c.id && f.now - o.sawTargetAt < static_cast<double>(r.crowdSeen) && F::Dist(o, p) <= std::max(f.Reach(o), RangedArmed(f, o) ? r.rangedDist : 0.0f) + r.crowdRange) ++n;
        return n; }
    template <class F, class B> [[nodiscard]] float FoeOff(const F& f, const B& x, const B& tg) {
        const Style& st = f.StyleOf(x); if (!g_foeGroup) return st.off;
        const bool pc = &tg == &f.b[0]; return OffMult(f.D->rules, st.off, st.groupOff, pc, pc && st.groupOff < 1.0f ? Crowd(f) : 0); }

    // ── foeAttack ───────────────────────────────────────────────────────────────────────────────────────────────────────────────────
    inline constexpr double kFoeAskSec = 0.25;   // the trees' idle leaf, 0x85BF80 (47442)
    struct AttackFacts { float off = 0, def = 0, atkStag = 1, powStag = 1; bool staggered = false, guards = false, tgSwings = false, tgMagic = false; double sinceHit = 0; };
    // 0x8DCC20 (50674) line by line. sinceHit: seconds since his own last hit frame.
    [[nodiscard]] inline float AttackChance(const Rules& r, const AttackFacts& q) {
        float p = FoeLerp(q.off, r.atkMin, r.atkMax);
        if (q.staggered) p *= std::max(q.powStag, q.atkStag);
        else if (q.guards) { if (q.tgSwings) p *= r.atkSwing; else if (!q.tgMagic) p *= FoeLerp(q.def, r.atkBlockMax, r.atkBlockMin); }
        return p * (1.0f + (r.atkBonus - 1.0f) * (std::clamp(static_cast<float>(q.sinceHit), 0.0f, r.atkBonusSec) / r.atkBonusSec)); }
    // 0x853E10 (47304): a hostile spell in a hand.
    template <class F, class B> [[nodiscard]] bool HoldsMagic(const F& f, const B& x) {
        if (x.ctl < 0) return x.casterMode; const auto& c = f.ctl[static_cast<std::size_t>(x.ctl)]; using P = decltype(c.drawn); return c.drawn == P::Staff || (c.drawn == P::None && !c.build->spells.empty()); }
    // A stagger, not the recoil off a shield (World.h Stagger: only the first moves staggerEnd).
    template <class F, class B> [[nodiscard]] bool FoeStaggered(const F& f, const B& o) { return f.now < o.staggerUntil && o.staggerEnd >= o.staggerUntil; }
    template <class F, class B> [[nodiscard]] bool FoeRecoils(const F& f, const B& o) { return f.now < o.staggerUntil && o.staggerEnd < o.staggerUntil; }
    template <class F, class B> [[nodiscard]] bool FoeGuards(const F& f, const B& o, const B& from) { return f.now < o.blockUntil && F::InArc(o, from); }
    template <class F, class B> [[nodiscard]] bool FoeAttackAsk(const F& f, B& x, const B& tg, bool guards) {
        const Style& st = f.StyleOf(x); AttackFacts q; q.off = FoeOff(f, x, tg); q.def = st.def; q.atkStag = st.atkStaggered; q.powStag = st.powStaggered; q.staggered = FoeStaggered(f, tg); q.guards = guards;
        using A = decltype(tg.act); q.tgSwings = (tg.act == A::Swing || tg.act == A::Power) && tg.hitAt >= 0; q.tgMagic = HoldsMagic(f, tg); q.sinceHit = f.now - x.hitFrameAt;
        return AttackChance(f.D->rules, q) >= f.EventUnit(x, kDrawAttack, x.foeAsks++); }

    // ── foeAttackPick ───────────────────────────────────────────────────────────────────────────────────────────────────────────────
    // 0x8DCD30 (50675).
    [[nodiscard]] inline float AttackWeight(float chance, bool power, bool staggered, bool tgGuards, const Style& st) { return staggered ? chance * (power ? st.powStaggered : st.atkStaggered) : power && tgGuards ? chance * st.powBlocking : chance; }
    [[nodiscard]] inline const std::vector<AttackRow>& AttacksOf(const ActorSpec& a) { return a.attacks ? *a.attacks : kAttackDefault; }
    // 0x852C30 (47297). dev: where the target stands, degrees off his front, to his left (the simulator's bearings turn left, the record's angle right).
    [[nodiscard]] inline bool InStrikeCone(const Rules& r, const AttackRow& a, float dev) { return std::fabs(std::remainder(a.angle + dev, 360.0f)) <= a.strike * r.atkCone + 0.01f; }
    template <class B> [[nodiscard]] float BearingOff(const B& x, const B& o) { const float dx = o.c.x - x.c.x, dy = o.c.y - x.c.y; return std::hypot(dx, dy) < 1.0f ? 0.0f : std::atan2(x.hx * dy - x.hy * dx, x.hx * dx + x.hy * dy) * 57.29578f; }
    // The blow has begun: an attack with a recovery of its own is out until that is over.
    template <class F, class B> void FoeBook(const F& f, B& x, const AttackRow& a) {
        if (!(a.cooldown > 0.0f)) return; const int k = static_cast<int>(&a - AttacksOf(*x.spec).data());
        std::erase_if(x.cool, [&](const auto& c) { return c.first == k || f.now >= c.second; }); x.cool.push_back({ k, f.now + static_cast<double>(a.cooldown) }); }
    enum class BlowKind { Plain, Power, Bash, Blow };   // Blow = plain or power
    [[nodiscard]] inline bool IsKind(const AttackRow& a, BlowKind k) { return k == BlowKind::Bash ? a.bash : !a.bash && (k == BlowKind::Blow || a.power == (k == BlowKind::Power)); }
    // 0x8A28B0 (49170): draw by weight, roll the weight, on a failure take it out and draw again (what fails the cone behind that roll is left out from the start: the same shares). nullptr: none, a miss. `sure`: without the second roll (the lab has already said what kind of blow it is, this only says how long it takes).
    template <class F, class B> [[nodiscard]] const AttackRow* FoePick(const F& f, B& x, const B& tg, BlowKind kind, bool sure = false) {
        const std::vector<AttackRow>& all = AttacksOf(*x.spec); const Style& st = f.StyleOf(x); const bool stag = FoeStaggered(f, tg), guard = FoeGuards(f, tg, x); const float dev = BearingOff(x, tg);
        std::array<std::pair<float, const AttackRow*>, 32> in; std::size_t n = 0; float sum = 0.0f;
        for (const AttackRow& a : all) { if (n == in.size() || !IsKind(a, kind) || !InStrikeCone(f.D->rules, a, dev) || ((a.power || a.bash) && a.stamina > 0.0f && !(x.c.sp > 0.0f))) continue;
            if (a.cooldown > 0.0f && !sure) { bool cool = false; for (const auto& c : x.cool) cool |= c.first == static_cast<int>(&a - all.data()) && f.now < c.second; if (cool) continue; }
            if (const float w = AttackWeight(a.chance, a.power, stag, guard, st); w > 0.0f) { in[n++] = { w, &a }; sum += w; } }
        while (n) { float u = f.EventUnit(x, kDrawPickOne, x.foeAsks) * sum; std::size_t i = 0; while (i + 1 < n && u >= in[i].first) u -= in[i++].first;
            const auto [w, a] = in[i]; if (sure || f.EventUnit(x, kDrawPickRoll, x.foeAsks++) <= w) { if (sure) ++x.foeAsks; return a; }
            sum -= w; in[i] = in[--n]; }
        return nullptr; }

    // ── foeBash ─────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
    // 0x8DD0E0 (50684): only the first that holds counts. swings = any part of a blow, attack state not 0 (0x6B8EA0).
    [[nodiscard]] inline float BashMult(const Rules& r, const Style& st, bool recoils, bool powerSwing, bool swings, bool guards) { return st.bash * (recoils ? st.bashRecoil : powerSwing ? st.bashPow : swings ? st.bashAtk : guards ? r.bashBlocking : 1.0f); }
    [[nodiscard]] inline float BashChance(const Rules& r, float def, float mult) { return FoeLerp(def, r.bashMin, r.bashMax) * mult; }                 // 0x8DD020 (50682)
    [[nodiscard]] inline float OffBashChance(const Rules& r, float off, float mult) { return FoeLerp(off, r.offBashMin, r.offBashMax) * mult; }         // 0x8DD080 (50683)
    template <class F, class B> [[nodiscard]] bool FoeBarred(const F& f, const B& x, const B& tg) { return tg.c.outOfMeleeReach || (f.env && !EnvMeleeClear(f, x, tg)); }   // as Brain asks before a blow
    // One ask of the block tree's bash leaves. true: he bashes now.
    template <class F, class B> bool FoeBash(F& f, B& x, B& tg, bool guards) {
        if (f.now < x.nextBash || !(x.spec->shield || x.spec->melee.Has()) || f.LeftHeld(x)) return false;
        x.nextBash = f.now + kFoeAskSec; const Rules& r = f.D->rules; const Style& st = f.StyleOf(x); using A = decltype(tg.act);
        const bool on = f.now < tg.actEnd, pow = on && tg.act == A::Power; const float m = BashMult(r, st, FoeRecoils(f, tg), pow, pow || (on && tg.act == A::Swing), FoeGuards(f, tg, x));
        const float p = guards ? BashChance(r, st.def, m) : OffBashChance(r, FoeOff(f, x, tg), m);
        if (!(p >= f.EventUnit(x, guards ? kDrawBash : kDrawOffBash, x.foeAsks++)) || !(p > 0.0f)) return false;
        const float own = f.Reach(x) - (x.spec->melee.Has() ? r.combatDistance * x.spec->melee.reach : std::max(96.0f, x.spec->unarmedReach));   // the two radii inside Reach
        if (F::Dist(x, tg) > (r.bashReach + own) * 0.9f || FoeBarred(f, x, tg)) return false;
        const AttackRow* a = FoePick(f, x, tg, BlowKind::Bash); if (!a) return false;
        x.act = A::None; x.c.blocking = false; x.blockUntil = f.now; f.StartSwing(x, tg, A::Bash, false, a); x.think = std::max(x.think, x.actEnd); return true; }
    // What his blow is, once he may strike (Brain, his guard): the engine's draw, or the lab's own (`lab`) with the engine's length. false = a miss, asked again in 0.25 s.
    template <class F, class B> [[nodiscard]] bool FoeBlow(F& f, B& x, const B& tg, decltype(x.act)& kind, const AttackRow*& row) {
        using A = decltype(x.act);
        if (g_foeAttackPick) { row = FoePick(f, x, tg, BlowKind::Blow); if (!row) { x.think = f.now + kFoeAskSec; return false; } kind = row->power ? A::Power : A::Swing; }
        else if (g_foeAttack) { row = FoePick(f, x, tg, kind == A::Power ? BlowKind::Power : BlowKind::Plain, true); if (!row) row = FoePick(f, x, tg, BlowKind::Blow, true); }   // a race without a blow of that kind: as long as the one it has
        return true; }
    // Behind his own guard the attack tree and the block tree go on: he may bash or strike out of it.
    template <class F, class B> void FoeFromGuard(F& f, B& x) {
        B* tg = f.Find(x.c.targetId); if (!tg || !F::Up(*tg) || f.now < x.staggerUntil || f.now < x.ctrlUntil) return;
        if (g_foeBash && FoeBash(f, x, *tg, true)) return;
        if (!g_foeAttack || f.now < x.think) return;
        x.think = f.now + kFoeAskSec; if (F::Dist(x, *tg) > f.Reach(x) * 0.9f || FoeBarred(f, x, *tg) || !FoeAttackAsk(f, x, *tg, true)) return;
        using A = decltype(x.act); A kind = A::Swing; const AttackRow* row = nullptr;   // foeAttackPick=lab: out of his guard a plain one (MODEL: the lab's guard never struck)
        if (!FoeBlow(f, x, *tg, kind, row)) return;
        x.act = A::None; x.c.blocking = false; x.blockUntil = f.now; f.StartSwing(x, *tg, kind, false, row); x.think = x.actEnd; }

    // What the report counts of the foes' choices, whichever rule makes them (Tally::foeSw, foeOn).
    template <class F> void FoeMeter(F& f, double dt) {
        for (auto& x : f.b) { if (x.Party() || !F::Up(x) || !x.c.targetId) continue; const auto* o = f.Find(x.c.targetId); if (!o || !o->Party()) continue;
            if (x.foeWas && x.foeWas != x.c.targetId) ++f.t.foeSw; x.foeWas = x.c.targetId;
            f.t.foeOn[o == &f.b[0] ? 0 : o->ctl == 0 ? 1 : o->ctl > 0 ? 2 : 3] += dt;
            if (!x.rangedMode && !x.casterMode && F::Dist(x, *o) <= f.Reach(x)) f.t.foeNear += dt; } }
}
