#pragma once
// iaus_sim/FoeAi.h -- A FOE DECIDES BY THE GAME'S OWN RULES (iaus-sim-v4.md 40; the plan: foe-ai-from-game-plan.md). HOST-ONLY.
//
// One table (kFoeRules), one switch and one function per rule. Each function is the transcription of ONE engine function, whose 1.6.1170 address and Address Library id stand in its row.
// Marks:  READ = disassembled, a path that exists and not one that was seen running.  INFERRED = a reading of what a read part means.  MODEL = the simulator's own stand-in.
//
// TO ADD A RULE: a row in kFoeRules (and its terms in kFoeTerms), its function below, its switch in Data.h, its line in Ship.h kSwitches and in shipped/ship_rows.py MODEL, a block in FoeTest.h.
// The settings a rule reads are named in its row: Load.h refuses a list that lacks one while the rule plays, so a default is never played in silence.
//
// Who: everybody whose choice is his own AI's. Foes, summons, and a follower (the player among them) where no order names a foe: in the game that is one selector for all. Only the lab's scripted player keeps the lab's roll.
// No rule here reads who is the player but where the engine does. This one does not.
// KNOWN GAPS of foeTarget: (1) his clocks stand still while he is busy: the selector is asked from Brain, which a body in the middle of a blow, a cast or a stagger does not run, so a
// due ask waits for its end (the game asks from the combat update, whatever the body does), and "in sight under 2 s ago" ages meanwhile. (2) A target his group has lost is dropped at once and
// the ask runs without him: the game keeps scoring his current target as long as the group knows him, and with no candidate at all goes for the one he knew of last.
// Draws: none from R or V and no draw site (World.h kDrawSites stays). A rule that rolls uses Fight::EventUnit with its own FoeDraw number.
//
// Read by Load.h before World.h knows a Fight, so what needs one is a template.
#include "iaus_sim/Data.h"

#include <cfloat>
#include <cstdio>
#include <string>

namespace Sim {

    // The `quantity` of Fight::EventUnit, one per kind of roll, never used twice. The guard is the first (World.h OwnGuard).
    enum FoeDraw : std::uint64_t { kDrawOwnGuard = 1 };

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
    // What the report counts of the foes' choices, whichever rule makes them (Tally::foeSw, foeOn).
    template <class F> void FoeMeter(F& f, double dt) {
        for (auto& x : f.b) { if (x.Party() || !F::Up(x) || !x.c.targetId) continue; const auto* o = f.Find(x.c.targetId); if (!o || !o->Party()) continue;
            if (x.foeWas && x.foeWas != x.c.targetId) ++f.t.foeSw; x.foeWas = x.c.targetId;
            f.t.foeOn[o == &f.b[0] ? 0 : o->ctl == 0 ? 1 : o->ctl > 0 ? 2 : 3] += dt; } }
}
