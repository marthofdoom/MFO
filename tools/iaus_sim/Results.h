#pragma once
// iaus_sim/Results.h -- one JSON results file per run, for the dashboard (tools/iaus_dash). HOST-ONLY.
//
// SCHEMA 2 (stable: fields are added, never renamed; 2 = schema 1 + "rating", "class_gaps" and gaps[].classes). Default path ~/.cache/mfo-iaus-sim/runs/<run_id>.json (cache
// only, never committed). The schema is written out in Docs/research/2026-11/iaus-sim-v2.md "Results file".
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "iaus_sim/FoeMix.h"   // WayResult
#include "iaus_sim/Playstyles.h"

namespace Sim {

    struct JsonOut {
        std::string s;
        static std::string Esc(const std::string& v) { std::string r; for (char ch : v) { if (ch == '"' || ch == '\\') r += '\\'; if (static_cast<unsigned char>(ch) < 0x20) { r += ' '; continue; } r += ch; } return r; }
        static std::string Num(double v) { if (!(v == v) || v > 1e300 || v < -1e300) return "null"; char b[40]; std::snprintf(b, sizeof b, "%.6g", v); return b; }
        static std::string Str(const std::string& v) { return "\"" + Esc(v) + "\""; }
        static std::string Map(const std::map<std::string, double>& m) { std::string r = "{"; bool first = true; for (const auto& kv : m) { if (!first) r += ","; first = false; r += Str(kv.first) + ":" + Num(kv.second); } return r + "}"; }
    };

    // A measurable ruling: a class pattern ("*", a slug, "line:Mage", "line:Mage:tier>=2"), a metric of the results file and a bound.
    // informational (sim batch T2, marth 2026-12-15): the row is written with its pass, but it is the CARD's description, not a gate. Only the correctness
    // rulings stay hard (no party splash, bad facts, invalid picks, the decide budget); every class band and the two mage-melee numbers are informational.
    // warn (fix round of sim batch T2, marth 2026-12-15 on ctrlFail.repeat%: "soft, it shouldnt happen. But its not a problem if its rare"): a SOFT ruling. It is
    // informational (never fails a round, the CHECKS line or the exit code); outside its bound the sim prints a WARN line and the dashboard flags it WARN.
    struct Ruling { const char* id; const char* text; const char* cls; const char* metric; const char* op; double target; bool informational = false; bool warn = false; };

    // marth's rulings that a number can check. Sources: Docs/research/2026-11/class-walkthrough-decisions.md and the IAUS rulings in
    // Docs/research/2026-11 (the mage melee ruling: bf36aec). More are added as the class playstyles are written.
    inline const std::vector<Ruling>& Rulings() {
        static const std::vector<Ruling> r = {
            { "R-MAGE-MELEE-T1", "a T1 mage almost never melees (low single digits)", "mage", "melee_share_pct", "<=", 5.0, true },          // informational (marth 2026-12-15): the oracle is forbidden melee (kPsNoMelee)
            { "R-MAGE-MELEE-T2+", "pure mages up the tree melee even less", "line:Mage:tier>=2", "melee_share_pct", "<=", 3.0, true },
            { "R-NO-SPLASH", "never splash the party", "*", "splash_ally_hits_per_fight", "<=", 0.0 },
            { "R-BAD-FACTS", "no candidate ever carries a NaN / inf fact", "*", "bad_facts", "<=", 0.0 },
            { "R-INVALID", "IAUS never offers what the world cannot do", "*", "invalid", "<=", 0.0 },
            { "R-BUDGET", "Decide stays inside fIausBudgetMs (0.5 ms)", "*", "decide_us_max", "<=", 500.0 },
            // SOFT (warn): ctrlFail.repeat% = a failed control retry the will-work mirror answered No for (World.h, the control-fail split). marth 2026-12-15: "soft,
            // it shouldnt happen. But its not a problem if its rare". 2 % of his control casts is a LABELLED PLACEHOLDER: derive it as the highest per-cell
            // ctrlFail.repeat% over the class report's natural cells at 48 fights on a known-good table, plus 2 se, rounded up (every baseline reads 0 today,
            // iaus-sim-v4.md 29.3; 2 % = one repeat in 50 control casts, the "rare" a person would shrug at). TO CHANGE IT: edit this row.
            { "W-CTRL-REPEAT", "a control retry the will-work mirror answers No for should not happen; rare is fine (soft)", "*", "ctrlFail.repeat%", "<=", 2.0, true, true },
        };
        return r;
    }
    // THE CLASS RULINGS: every band of every class playstyle (Playstyles.h) is one measurable ruling, id P-<class>-<n>. INFORMATIONAL since sim batch T2:
    // `pass` now means "inside the card"; the gate is the shape (Playstyles.h kShapeGate).
    inline const std::vector<Ruling>& ClassRulings() {
        static std::vector<std::string> keep; static std::vector<Ruling> r;
        if (r.empty()) { std::size_t n = 0; for (const Playstyle& p : Playstyles()) n += 2 * p.bands.size(); keep.reserve(n);
            for (const Playstyle& p : Playstyles()) { if (!PlaystyleInForce(p.cls)) continue; int i = 0; for (const Band& b : p.bands) { ++i;
                if (b.lo > -kOpen) { keep.push_back(std::string("P-") + p.cls + "-" + std::to_string(i)); r.push_back({ keep.back().c_str(), b.why, p.cls, b.metric, ">=", b.lo, true }); }
                if (b.hi < kOpen) { keep.push_back(std::string("P-") + p.cls + "-" + std::to_string(i) + (b.lo > -kOpen ? "b" : "")); r.push_back({ keep.back().c_str(), b.why, p.cls, b.metric, "<=", b.hi, true }); } } } }
        return r;
    }
    // A metric of a cell for a ruling: an action share (a.<family>) that never fired is 0; anything else missing or negative = no sample.
    inline bool RulingValue(const std::map<std::string, double>& sm, const char* metric, double& v) {
        if (!BandMeasured(metric)) return false;   // taunt off: his taunt's bands are not judged
        auto it = sm.find(metric); if (it != sm.end()) { v = it->second; return v >= 0; }
        if (!std::strncmp(metric, "a.", 2)) { v = 0; return true; } return false;
    }
    inline bool RulingApplies(const Ruling& r, const std::string& cls, const std::string& line, int tier) {
        const std::string p = r.cls;
        if (p == "*") return true;
        if (p.rfind("line:", 0) == 0) { const auto rest = p.substr(5); const auto c = rest.find(':'); const std::string ln = rest.substr(0, c);
            if (ln != line) return false; if (c == std::string::npos) return true; const auto t = rest.find("tier>="); return t == std::string::npos || tier >= std::atoi(rest.c_str() + t + 6); }
        return p == cls;
    }
    inline bool RulingPass(const Ruling& r, double v) { const std::string o = r.op; return o == "<=" ? v <= r.target : o == ">=" ? v >= r.target : o == "<" ? v < r.target : v > r.target; }

    struct GapRow { const char* id; const char* family; const char* cls; const char* desc; const char* scenario; const char* status; };
    inline const std::vector<GapRow>& GapRows() {   // the doc's GAP LEDGER; delta_u is filled from the scenario of the same run when it ran
        static const std::vector<GapRow> g = {
            { "G1", "taunt", "knight line", "no survivability or sacrifice term in the taunt", "hurt-knight", "open" },
            { "G1b", "taunt", "knight line", "taunt against a far stronger foe (no healer / with a healer)", "knight-boss", "open" },
            { "G2", "retreat / movement", "*", "does not back off when outmatched", "kite", "open" },
            { "G3", "heal", "healers", "reactive, oversized heals", "predictive-heal", "open" },
            { "G4", "heal", "healers", "two followers heal the same target", "double-heal", "open" },
            { "G5", "cast offense", "casters", "no overkill term", "overkill", "open" },
            { "G6", "casts", "casters", "no magicka budget across the fight", "mp-budget", "open" },
            { "G7", "attack target", "*", "no value for killing the healer or archer first", "focus-healer", "open" },
            { "G8", "attack", "mage lines", "mage lines melee more than the ruling allows", "", "open" },
            { "G9", "attack target", "*", "target switches far above the field rate", "", "open" },
            { "G10", "cast control", "casters", "a refused (spell, target) pair came back every second lap", "", "closing" },
            { "G11", "cast offense", "casters", "area casts that reach an ally", "splash", "open" },
            { "G12", "power attack / bash", "melee lines", "a stagger is not used to interrupt a caster", "interrupt", "open" },
            { "G13", "control + attack", "*", "attacks do not follow an ally's control", "control-setup", "open" },
            { "G14", "attack target", "*", "the foe on the player is not handled first", "peel", "open" },
            // The stealth / disengage lab (iaus-sim-v2.md section 30): what the decision code cannot express, measured against the engine's own detection formula
            { "G18", "sneak (hold row)", "sneak classes", "the hold row has no exit of its own: hidden with no foe in reach (blade) or in sight (bow) he stays still for as long as nobody finds him. No step for a line of fire, no worth of the party's need", "thief-cover", "open" },
            { "G19", "disengage (hide run)", "sneak classes", "the hide run's need is one bit of group knowledge (every foe of one group carries the same record, so detectShare is 0 or 1): his own blow reveals him and sends him running although the engine's next pass would lose him where he stands. Evidence is the Thief's J with and without the run (doc section 30), not one scenario", "", "open" },
            { "G20", "disengage (flee)", "disengage classes", "the flee starts only at 30% health with a foe on him, runs once per 25 s and ends on arrival: no earlier leave, no keeping of the distance after it, and the heal is not ordered before the run", "caster-flee", "open" },
            { "G21", "retreat / disengage", "classes without kDisengage", "a class without the disengage flag has no way out at all: neither Retreat nor the flee is generated, he drinks and trades until he drops", "melee-flee", "open" },
            { "G22", "attack (blow from stealth)", "sneak classes", "Facts::foeUnaware reads the foe GROUP's record while the engine's sneak attack reads the PAIR's own level: a blow the boost named can land without the multiplier (metric stealthMiss%: under 2% of such blows in the lab, so small)", "", "open" },
        };
        return g;
    }
    // THE CLASS GAP LEDGER: what a class's card needs that today's actions cannot express, with the missing road. One results row
    // per (gap, class) from Playstyle::gaps; delta_u comes from the gap's scenario when it ran with the oracle.
    struct ClassGap { const char* id; const char* family; const char* desc; const char* scenario; const char* status; };
    inline const std::vector<ClassGap>& ClassGaps() {
        static const std::vector<ClassGap> g = {
            { "C-G1", "sneak", "the sneak stance in a fight (card G1): built, [Debug] bSneakInCombat is 0 by default and the stance in combat is unobserved (probe P1). Modelled as held under --stealth g1 and above. Status closing = built, not yet proven in the field", "ambush", "closing" },
            { "C-G2", "sneak", "hide-when-unseen (card G2 Layer 1): the engine's own loss read through the foe group's record, the hold row and the blow from stealth are built and modelled (--stealth hide). The forced non-detection seat (Layer 2) is not built: the lab keeps the engine's 10 s unwatched loss", "thief-cover", "closing" },
            { "C-G3", "sneak", "the break-off to a point no foe sees (card G3): built behind [Debug] bIausHideRoad (default off) and modelled (--stealth g3). What the decision code still cannot express is in the gap ledger: G18 (the hold has no exit), G19 (the run's need is one bit)", "thief-cover", "closing" },
            { "C-G4", "sneak", "no flanking half bonus. Road: card G4 (marker effect + class perk), tier B", "flank", "open" },
            { "C-H10", "sneak", "no Shadowcloak. Road: card H10 (a 3 s invisibility every 30 s), falls back to H-DETECT if invisibility does not drop detection", "shadowcloak", "open" },
            { "C-G13", "logistics", "steal and pick locks (cards G13 / G14) are logistics actions, outside the combat lab", "", "limit" },
            { "C-BLOCK", "block", "no held guard: a wall class cannot block near-constantly. Road: the Harbinger block state (question Q83), then Family::Block as a held action", "knight-boss", "open" },
            { "C-C8", "package", "power share, circling, flanking and leash are the class combat package (card C8: CSTY + ch.18 + ch.23), not an IAUS decision", "", "open" },
            { "C-POWER", "power attack", "MFO's own power attack may land as an ordinary hit (question Q82, unproven): the lab may over-value it", "", "open" },
            { "C-H3", "movement", "cannot leave melee by choice: no mid-fight disengage / keep-away drive. Road: card H3 (Harbinger, tier A)", "kite", "open" },
            { "C-H4", "movement", "range does not follow the equipped spell. Road: card H4 (ch.24 close-in + H3 back-off)", "", "open" },
            { "C-H5", "ranged", "miss budgets cannot be played: the lab's miss rate is one fixed model number. Road: card H5 (ch.29 projectile aim, built) + a lab model of it", "", "open" },
            { "C-MARK", "mark", "no Mark: party pin for 10 s + 10% damage taken. Road: card H-MARK (ch.20 fan-out + class perks), then a Mark candidate", "", "open" },
            { "C-G5", "summon", "table mode cannot summon on need (no cond.self_has_summon, no foe-attacking-my-summon selector: cards G5 / G6); IAUS has CastSummon", "", "open" },
            { "C-G7", "summon", "no corpse target: reanimate spells are dropped by the lab and by IAUS. Road: card G7", "", "open" },
            { "C-G11", "ward", "no 'a hostile spell is being charged at me' input, so a ward cannot be timed. Road: card G11 (a read-only foe-caster mirror)", "", "open" },
            { "C-G17", "posture", "a bound weapon does not count as his melee weapon (card G17, field bug)", "", "open" },
            { "C-H2", "targeting", "'less likely to be targeted' is a foe-side weight (card H2), not modelled in the lab", "", "open" },
            { "C-H6", "cast control", "Illusion immunity lift for undead / Daedra (card H6), not modelled", "", "open" },
            { "C-H7", "casts", "two simultaneous casts of different spells (card H7, deep RE): one cast at a time in the lab and in the game", "", "open" },
            { "C-H8", "defence", "40% auto-block while attacking (card H8), not modelled", "", "open" },
            { "C-H9", "defence", "Guardian damage share (card H9), not modelled", "", "open" },
            { "C-H11", "power attack", "a power attack that releases the off-hand spell (card H11): IAUS has no input for that spell's worth on the struck foe", "", "open" },
            { "C-C9", "movement", "the go-in rule is a movement decision IAUS does not own: goInBad% is his time in melee against the rule. Road: card C9 over H3 / H4", "", "open" },
            { "C-FLEE", "retreat", "Retreat (act.flee) is gated by the same kDisengage flag as the H3 reposition, so a line-holding hybrid runs from his line", "", "open" },
            { "C-FLEE2", "disengage", "card G3's flee for the disengage classes: built and modelled (--stealth g3). Fixed 30% line, one run per 25 s, ends on arrival (gap G20)", "caster-flee", "closing" },
            { "C-NOFLEE", "retreat", "no kDisengage flag: no Retreat and no flee is ever generated for him (gap G21)", "melee-flee", "open" },
            { "C-UNDEAD", "attack target", "anti-undead aggression: no class term that values an undead foe. Road: a class profile weight on FoeUnholy + the C8 package", "", "open" },
            { "C-AURA", "passive", "the Saint's aura (card C11) is not modelled", "", "open" },
            { "C-ROOT", "class table", "the Listener's table root is Ranged (a bow kit) while his card and default rows are a blade executioner: a question for the C12 card", "assassinate", "open" },
            { "C-MODE", "package", "champion mode against one big foe, flurry mode against many: a per-fight ch.18 switch (cards C8 / C9)", "", "open" },
            { "C-G8", "shout", "no act.shout and no Harbinger shout drive (card G8, tier A)", "", "open" },
            { "C-DB", "class table", "the Dragonborn's player-picked T4 behaviour needs MCLS v2; the lab plays him as an unrestricted hybrid", "", "open" },
        };
        return g;
    }

    inline std::string RunId(const std::string& list) {
        std::time_t t = std::time(nullptr); std::tm tm{}; localtime_r(&t, &tm); char b[40]; std::strftime(b, sizeof b, "%Y%m%d-%H%M%S", &tm);
        char r[16]; std::snprintf(r, sizeof r, "-%04x", static_cast<unsigned>(std::clock() ^ static_cast<std::clock_t>(t * 2654435761u)) & 0xffffu); return std::string(b) + "-" + list + r;
    }
    inline std::string IsoNow() { std::time_t t = std::time(nullptr); std::tm tm{}; localtime_r(&t, &tm); char b[40]; std::strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%S%z", &tm); return b; }

    // My metric names -> the schema's fixed keys (the raw names are written too).
    inline std::map<std::string, double> SchemaMetrics(const std::map<std::string, double>& m) {
        std::map<std::string, double> o = m;
        auto put = [&](const char* key, const char* mine) { auto i = m.find(mine); if (i != m.end()) o[key] = i->second; };
        put("idle_pct", "idle%"); put("idle_cand_pct", "iC%"); put("hold_pct", "hold%"); put("hold_low_pct", "holdLow%"); put("switches_per_min", "sw/min"); put("target_switch_per_min", "tsw/min");
        put("heal_latency_s", "heal.s"); put("healed_pct", "healed%"); put("overheal_pct", "overheal%"); put("double_heal_pct", "dblheal%"); put("overkill_pct", "overkill%"); put("mp_at_boss_pct", "mpAtLate%");
        put("melee_share_pct", "b.melee"); put("taunt_per_min", "taunt/min"); put("power_per_min", "pow/min"); put("follower_death_pct", "down%"); put("player_death_pct", "pdead%"); put("ttk_s", "ttfk.s");
        put("damage_taken_per_foe", "takenPerFoe"); put("bad_facts", "bad"); put("invalid", "invalid"); put("decide_us_mean", "dec.us"); put("decide_us_max", "dec.max");
        put("splash_ally_hits_per_fight", "splashHits/f"); put("utility", "U"); put("win_pct", "win%"); put("fight_s", "dur.s");
        return o;
    }

    struct ResultRow { std::string mode = "iaus", package = "current", defaults = "current"; std::string cls, line, bracket, rank = "all"; int tier = 1; bool planned = false; long fights = 0; std::map<std::string, double> metrics; bool hasGap = false; double mainGap = 0; };

    // Which way is better, and the unit, for every metric the dashboard may colour.
    struct MetricInfo { const char* name; const char* better; const char* unit; };
    inline const std::vector<MetricInfo>& MetricInfos() {
        static const std::vector<MetricInfo> v = {
            { "idle_pct", "neutral", "%" }, { "idle_cand_pct", "lower", "%" }, { "hold_pct", "neutral", "%" }, { "hold_low_pct", "lower", "%" }, { "switches_per_min", "lower", "/min" },
            { "target_switch_per_min", "lower", "/min" }, { "heal_latency_s", "lower", "s" }, { "healed_pct", "higher", "%" }, { "overheal_pct", "lower", "%" }, { "double_heal_pct", "lower", "%" },
            { "overkill_pct", "lower", "%" }, { "mp_at_boss_pct", "higher", "%" }, { "melee_share_pct", "neutral", "%" }, { "taunt_per_min", "neutral", "/min" }, { "power_per_min", "neutral", "/min" },
            { "follower_death_pct", "lower", "%" }, { "player_death_pct", "lower", "%" }, { "ttk_s", "lower", "s" }, { "damage_taken_per_foe", "lower", "" }, { "bad_facts", "lower", "" }, { "invalid", "lower", "" },
            { "decide_us_mean", "lower", "us" }, { "decide_us_max", "lower", "us" }, { "utility", "higher", "" }, { "j", "higher", "" }, { "j_scenarios", "higher", "" }, { "j_natural", "higher", "" }, { "oracle_j", "higher", "" }, { "oracle_j_scenarios", "higher", "" }, { "oracle_j_natural", "higher", "" }, { "win_pct", "higher", "%" }, { "fight_s", "lower", "s" },
            { "splash_ally_hits_per_fight", "lower", "" }, { "main_gap", "lower", "" }, { "gap", "lower", "" }, { "iaus_u", "higher", "" }, { "oracle_u", "higher", "" },
            { "intr%", "higher", "%" }, { "resisted%", "lower", "%" }, { "immune%", "lower", "%" }, { "weak%", "higher", "%" }, { "splash%", "lower", "%" }, { "ctrlFail%", "lower", "%" },
            { "peel.s", "lower", "s" }, { "press%", "lower", "%" }, { "prio%", "higher", "%" }, { "waste%", "lower", "%" }, { "dwh/f", "lower", "" }, { "wwDecl/min", "lower", "/min" },
            { "dry%", "lower", "%" }, { "downs/f", "lower", "" }, { "pMinHp%", "higher", "%" }, { "ctlFocus%", "higher", "%" }, { "taken/s", "lower", "" }, { "pTaken/s", "lower", "" },
            { "persona", "higher", "" }, { "sneak%", "neutral", "%" }, { "hidden%", "neutral", "%" }, { "sneakAtk%", "higher", "%" }, { "sneakDmg%", "higher", "%" }, { "opener%", "higher", "%" }, { "flank%", "neutral", "%" }, { "hide/min", "neutral", "/min" },
            { "hideOk%", "higher", "%" }, { "hideFail%", "lower", "%" }, { "flee/f", "neutral", "" }, { "fleeHealed%", "higher", "%" }, { "fleeFail%", "lower", "%" }, { "fleeHpGain%", "higher", "%" }, { "stealthMiss%", "lower", "%" }, { "runDown%", "lower", "%" }, { "run%", "neutral", "%" }, { "still%", "neutral", "%" },
            { "tgtDist", "neutral", "" }, { "pDist", "neutral", "" }, { "contact%", "neutral", "%" }, { "goInBad%", "lower", "%" }, { "summonUp%", "higher", "%" }, { "healAt%", "neutral", "%" }, { "healLate%", "lower", "%" }, { "selfHealAt%", "neutral", "%" }, { "selfHealLow%", "lower", "%" }, { "miss%", "lower", "%" }, { "powShare%", "neutral", "%" }, { "undeadDmg%", "neutral", "%" },
            { "powTime%", "neutral", "%" }, { "powAll/min", "neutral", "/min" }, { "killOrd%", "higher", "%" }, { "contact.corner%", "neutral", "%" }, { "contact.rush%", "neutral", "%" }, { "contact.chosen%", "neutral", "%" }, { "contact.unknown%", "neutral", "%" },
            { "ctrlFail.first%", "neutral", "%" }, { "ctrlFail.repeat%", "lower", "%" }, { "ctrlFail.rider%", "neutral", "%" },   // sim batch T2 (iaus-sim-v4.md 29.2)
            { "dps", "higher", "" }, { "loss%", "lower", "%" }, { "timeout%", "lower", "%" }, { "tntDown%", "lower", "%" }, { "b.cast", "neutral", "%" }, { "b.shoot", "neutral", "%" }, { "b.free", "neutral", "%" },
        };
        return v;
    }
    // The rating battery's row of one class (Rating.h): its score on the shared battery and its place inside its tier.
    struct RatingRow {
        std::string cls; int tier = 1; long fights = 0; double score = 0, se = 0;   // mean Utility over the battery and its standard error
        std::map<std::string, double> byArch;                                       // foe archetype -> mean Utility
        int rank = 0, of = 0; double tierMean = 0, delta = 0; bool below = false;   // inside its tier, among the classes of this run
        std::string weakest; double weakestDelta = 0;                               // the archetype where it is furthest under its tier's mean there
    };
    // The per-class oracle gap of a class report run (sim.cpp, the gap pass): oracle U minus IAUS U over the class's natural fights and
    // its own named scenarios, the same fights played both ways.
    // Sim batch T2: + the shape read of the same gap fights (Playstyles.h ShapeMatch / ShapeVerdict): the oracle's persona, IAUS's shape match and the verdict.
    struct ClassGapRow { std::string cls; double gap = 0, se = 0, natGap = 0, scenGap = 0; long fights = 0, natFights = 0, scenFights = 0; double persO = -1, shapeI = -1; std::string shapeVerdict = "NO-SAMPLE"; };
    struct ScenarioRow { std::string name, cls; double iausU = 0, oracleU = 0, gap = 0; bool hasOracle = false; std::map<std::string, double> metrics, oracleMetrics; };

    struct Results {
        std::string runId, list, label, oracleKind = "none"; std::uint64_t seed = 1; int fights = 0, oracleK = 0; double oracleH = 0;
        std::vector<ResultRow> rows; std::vector<ScenarioRow> scen;
        std::string mode = "iaus"; bool hasJ = false; double jVal = 0, jScen = 0, jNat = 0; int jFights = 0; std::string jCovers;   // the headline's scope (B712): which classes the objective covered and the fights per scenario
        bool hasOracleJ = false; double oracleJ = 0, oracleJScen = 0, oracleJNat = 0; int oracleFights = 0; std::string oracleOver, oracleCovers;   // B756: the oracle headline's own scope
        std::vector<RatingRow> ratings; int ratingFights = 0, ratingCells = 0;      // schema 2: the rating battery (fights per cell)
        std::vector<WayResult> ways;                               // foeMix only (FoeMix.h): the headline's fights by the foes' behaviour, all fights first. A run without foeMix writes no "foe_ways"
        std::vector<ClassGapRow> classGaps;                        // schema 2: the gap pass
        std::map<std::string, std::vector<std::string>> groups;    // schema 2: a gap ledger group name ("knight line", "casters" ...) -> the slugs of this run it covers
        std::string stealth = "off", sneakProfile = "list";   // the stealth / disengage roads modelled (World.h StealthModel) and the sneak data profile (Detect.h)   // the headline: J = half scenario + half natural-bracket utility, in this run's mode
        void Write(std::string path) const {
            namespace fs = std::filesystem;
            const std::string id = !runId.empty() ? runId : RunId(list);
            if (path.empty()) { const char* h = std::getenv("HOME"); path = std::string(h ? h : ".") + "/.cache/mfo-iaus-sim/runs/" + id + ".json"; }
            std::error_code ec; fs::create_directories(fs::path(path).parent_path(), ec);
            const char* br = std::getenv("SIM_BRANCH"); const char* sha = std::getenv("SIM_SHA");
            std::string j = "{\"schema\":2,\"run_id\":" + JsonOut::Str(id) + ",\"time\":" + JsonOut::Str(IsoNow()) + ",\"branch\":" + JsonOut::Str(br ? br : "") + ",\"sha\":" + JsonOut::Str(sha ? sha : "")
                          + ",\"list\":" + JsonOut::Str(list) + ",\"seed\":" + std::to_string(seed) + ",\"fights_per_cell\":" + std::to_string(fights) + ",\"label\":" + JsonOut::Str(label) + ",\"mode\":" + JsonOut::Str(mode) + ",\"stealth\":" + JsonOut::Str(stealth) + ",\"sneak_profile\":" + JsonOut::Str(sneakProfile) + ",\"headline\":{\"covers\":" + (hasJ ? JsonOut::Str(jCovers) : std::string("null")) + ",\"fights\":" + (hasJ ? std::to_string(jFights) : std::string("null")) + ",\"j\":" + (hasJ ? JsonOut::Num(jVal) : "null") + ",\"j_scenarios\":" + (hasJ ? JsonOut::Num(jScen) : "null") + ",\"j_natural\":" + (hasJ ? JsonOut::Num(jNat) : "null") + ",\"oracle_j\":" + (hasOracleJ ? JsonOut::Num(oracleJ) : "null") + ",\"oracle_j_scenarios\":" + (hasOracleJ ? JsonOut::Num(oracleJScen) : "null") + ",\"oracle_j_natural\":" + (hasOracleJ ? JsonOut::Num(oracleJNat) : "null") + ",\"oracle_fights\":" + std::to_string(oracleFights) + ",\"oracle_over\":" + JsonOut::Str(oracleOver) + ",\"oracle_covers\":" + (hasOracleJ ? JsonOut::Str(oracleCovers) : std::string("null")) + "}"
                          + ",\"oracle\":{\"k\":" + std::to_string(oracleK) + ",\"horizon_s\":" + JsonOut::Num(oracleH) + ",\"kind\":" + JsonOut::Str(oracleKind) + "},\n\"classes\":[";
            for (std::size_t i = 0; i < rows.size(); ++i) { const ResultRow& r = rows[i]; std::map<std::string, double> mix, met;
                for (const auto& kv : SchemaMetrics(r.metrics)) { if (kv.first.rfind("a.", 0) == 0) mix[kv.first.substr(2)] = kv.second; else met[kv.first] = kv.second; }
                j += std::string(i ? ",\n" : "\n") + "{\"class\":" + JsonOut::Str(r.cls) + ",\"tier\":" + std::to_string(r.tier) + ",\"line\":" + JsonOut::Str(r.line) + ",\"planned\":" + (r.planned ? "true" : "false")
                   + ",\"mode\":" + JsonOut::Str(r.mode) + ",\"package\":" + JsonOut::Str(r.package) + ",\"defaults\":" + JsonOut::Str(r.defaults) + ",\"bracket\":" + JsonOut::Str(r.bracket) + ",\"rank\":" + JsonOut::Str(r.rank) + ",\"fights\":" + std::to_string(r.fights) + ",\"main_gap\":" + (r.hasGap ? JsonOut::Num(r.mainGap) : "null") + ",\"metrics\":" + JsonOut::Map(met) + ",\"action_mix\":" + JsonOut::Map(mix) + "}"; }
            j += "],\n\"scenarios\":[";
            for (std::size_t i = 0; i < scen.size(); ++i) { const ScenarioRow& s = scen[i];
                j += std::string(i ? ",\n" : "\n") + "{\"name\":" + JsonOut::Str(s.name) + ",\"class\":" + JsonOut::Str(s.cls) + ",\"iaus_u\":" + JsonOut::Num(s.iausU) + ",\"oracle_u\":" + (s.hasOracle ? JsonOut::Num(s.oracleU) : "null")
                   + ",\"gap\":" + (s.hasOracle ? JsonOut::Num(s.gap) : "null") + ",\"metrics\":" + JsonOut::Map(SchemaMetrics(s.metrics)) + ",\"oracle_metrics\":" + JsonOut::Map(SchemaMetrics(s.oracleMetrics)) + "}"; }
            j += "],\n\"rulings\":["; bool first = true;
            for (const std::vector<Ruling>* set : { &Rulings(), &ClassRulings() }) for (const Ruling& r : *set) for (const ResultRow& row : rows) {
                if (row.bracket != "natural" || !RulingApplies(r, row.cls, row.line, row.tier)) continue;
                const auto sm = SchemaMetrics(row.metrics); double val = 0; if (!RulingValue(sm, r.metric, val)) continue;
                j += std::string(first ? "\n" : ",\n") + "{\"id\":" + JsonOut::Str(r.id) + ",\"text\":" + JsonOut::Str(r.text) + ",\"class\":" + JsonOut::Str(row.cls) + ",\"metric\":" + JsonOut::Str(r.metric) + ",\"op\":" + JsonOut::Str(r.op)
                   + ",\"target\":" + JsonOut::Num(r.target) + ",\"value\":" + JsonOut::Num(val) + ",\"pass\":" + (RulingPass(r, val) ? "true" : "false") + ",\"informational\":" + (r.informational ? "true" : "false") + (r.warn ? ",\"warn\":true" : "") + "}"; first = false; }
            // schema 2: the slugs of THIS run a ledger row's class group covers (the dashboard matches a class by slug, never by the group's name)
            auto slugs = [&](const std::string& group) { std::string o = "["; auto it = groups.find(group); bool f1 = true;
                if (it != groups.end()) for (const std::string& sl : it->second) { o += std::string(f1 ? "" : ",") + JsonOut::Str(sl); f1 = false; }
                else for (const ResultRow& row : rows) if (row.cls == group && row.bracket == "natural") { o += JsonOut::Str(row.cls); }
                return o + "]"; };
            j += "],\n\"gaps\":[";
            for (std::size_t i = 0; i < GapRows().size(); ++i) { const GapRow& g = GapRows()[i]; double dU = 0; bool has = false;
                for (const ScenarioRow& s : scen) if (s.hasOracle && s.name == g.scenario) { dU = s.gap; has = true; }
                j += std::string(i ? ",\n" : "\n") + "{\"id\":" + JsonOut::Str(g.id) + ",\"family\":" + JsonOut::Str(g.family) + ",\"class\":" + JsonOut::Str(g.cls) + ",\"desc\":" + JsonOut::Str(g.desc) + ",\"scenario\":" + JsonOut::Str(g.scenario)
                   + ",\"delta_u\":" + (has ? JsonOut::Num(dU) : "null") + ",\"status\":" + JsonOut::Str(g.status) + ",\"classes\":" + slugs(g.cls) + "}"; }
            auto ran = [&](const char* cls) { for (const ResultRow& row : rows) if (row.cls == cls) return true; return false; };   // only the classes this run played
            for (const Playstyle& p : Playstyles()) { if (!ran(p.cls) || !PlaystyleInForce(p.cls)) continue; std::string ids = std::string(",") + p.gaps + ",";   // the class gap ledger: one row per (gap, class)
                for (const ClassGap& g : ClassGaps()) { if (ids.find(std::string(",") + g.id + ",") == std::string::npos) continue; double dU = 0; bool has = false;
                    for (const ScenarioRow& s : scen) if (s.hasOracle && s.name == g.scenario) { dU = s.gap; has = true; }
                    j += std::string(",\n") + "{\"id\":" + JsonOut::Str(g.id) + ",\"family\":" + JsonOut::Str(g.family) + ",\"class\":" + JsonOut::Str(p.cls) + ",\"desc\":" + JsonOut::Str(g.desc) + ",\"scenario\":" + JsonOut::Str(g.scenario)
                       + ",\"delta_u\":" + (has ? JsonOut::Num(dU) : "null") + ",\"status\":" + JsonOut::Str(g.status) + ",\"classes\":[" + JsonOut::Str(p.cls) + "]}"; } }
            j += "],\n\"playstyles\":["; bool firstPs = true;
            for (std::size_t i = 0; i < Playstyles().size(); ++i) { const Playstyle& p = Playstyles()[i]; if (!ran(p.cls) || !PlaystyleInForce(p.cls)) continue; const bool sep = !firstPs; firstPs = false;
                j += std::string(sep ? ",\n" : "\n") + "{\"class\":" + JsonOut::Str(p.cls) + ",\"does\":" + JsonOut::Str(p.does) + ",\"never\":" + JsonOut::Str(p.never) + ",\"forbid\":" + std::to_string(p.forbid) + ",\"gaps\":" + JsonOut::Str(p.gaps) + "}"; }
            j += "],\n\"rating\":{\"fights_per_cell\":" + std::to_string(ratingFights) + ",\"cells\":" + std::to_string(ratings.empty() ? 0 : ratingCells) + ",\"classes\":[";
            for (std::size_t i = 0; i < ratings.size(); ++i) { const RatingRow& r = ratings[i];
                j += std::string(i ? ",\n" : "\n") + "{\"class\":" + JsonOut::Str(r.cls) + ",\"tier\":" + std::to_string(r.tier) + ",\"fights\":" + std::to_string(r.fights) + ",\"score\":" + JsonOut::Num(r.score) + ",\"se\":" + JsonOut::Num(r.se)
                   + ",\"rank\":" + std::to_string(r.rank) + ",\"of\":" + std::to_string(r.of) + ",\"tier_mean\":" + JsonOut::Num(r.tierMean) + ",\"delta\":" + JsonOut::Num(r.delta) + ",\"below\":" + (r.below ? "true" : "false")
                   + ",\"weakest\":" + JsonOut::Str(r.weakest) + ",\"weakest_delta\":" + JsonOut::Num(r.weakestDelta) + ",\"by_archetype\":" + JsonOut::Map(r.byArch) + "}"; }
            j += "]},\n\"class_gaps\":[";
            for (std::size_t i = 0; i < classGaps.size(); ++i) { const ClassGapRow& g = classGaps[i];
                j += std::string(i ? ",\n" : "\n") + "{\"class\":" + JsonOut::Str(g.cls) + ",\"gap\":" + JsonOut::Num(g.gap) + ",\"se\":" + JsonOut::Num(g.se) + ",\"fights\":" + std::to_string(g.fights)
                   + ",\"natural_gap\":" + (g.natFights ? JsonOut::Num(g.natGap) : "null") + ",\"natural_fights\":" + std::to_string(g.natFights) + ",\"scenario_gap\":" + (g.scenFights ? JsonOut::Num(g.scenGap) : "null") + ",\"scenario_fights\":" + std::to_string(g.scenFights)
                   + ",\"pers_o\":" + JsonOut::Num(g.persO) + ",\"shape_i\":" + JsonOut::Num(g.shapeI) + ",\"shape_verdict\":" + JsonOut::Str(g.shapeVerdict) + "}"; }
            if (!ways.empty()) { j += "],\n\"foe_ways\":[";
                for (std::size_t i = 0; i < ways.size(); ++i) { const WayResult& w = ways[i];
                    j += std::string(i ? ",\n" : "\n") + "{\"axis\":" + JsonOut::Str(w.axis) + ",\"name\":" + JsonOut::Str(w.name) + ",\"share\":" + JsonOut::Num(w.share) + ",\"fights\":" + std::to_string(w.n) + ",\"scenarios\":" + std::to_string(w.scen.n) + ",\"naturals\":" + std::to_string(w.nat.n) + ",\"j\":" + JsonOut::Num(w.j) + ",\"j_se\":" + JsonOut::Num(w.jse)
                       + ",\"team_win\":" + JsonOut::Num(w.won.m) + ",\"team_win_se\":" + JsonOut::Num(w.won.se) + ",\"player_dead\":" + JsonOut::Num(w.dead.m) + ",\"player_dead_se\":" + JsonOut::Num(w.dead.se) + "}"; } }
            j += "],\n\"metric_info\":{";
            for (std::size_t i = 0; i < MetricInfos().size(); ++i) { const MetricInfo& mi = MetricInfos()[i]; j += std::string(i ? "," : "") + JsonOut::Str(mi.name) + ":{\"better\":" + JsonOut::Str(mi.better) + ",\"unit\":" + JsonOut::Str(mi.unit) + "}"; }
            j += "}}\n";
            const std::string tmp = path + ".tmp";   // atomic: the dashboard never reads a half-written file
            if (std::FILE* f = std::fopen(tmp.c_str(), "w")) { std::fwrite(j.data(), 1, j.size(), f); std::fclose(f); fs::rename(tmp, path, ec);
                if (ec) std::fprintf(stderr, "cannot rename %s: %s\n", tmp.c_str(), ec.message().c_str()); else std::printf("results: %s\n", path.c_str()); }
            else std::fprintf(stderr, "cannot write %s\n", tmp.c_str());
        }
    };

}
