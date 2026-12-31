#pragma once
// THE SHIPPED SWITCHES (Docs/research/2026-12/sim-matches-game-plan.md section 2): the simulator plays the game as it ships. HOST-ONLY.
//   --ship legacy   every switch at this binary's own start value: the default until slice SG-5, so every baseline stays byte for byte
//   --ship game     every switch at the value the game ships (ShippedGame.h, generated from native/Config.cpp and out/**.ini)
//   --ship target   the same, then each row's own target (roads that wait for a field test)
//   --ship-set <switch>=<v>[,...]   one switch on top of the mode, in order; the older flags (--stealth, --roads, --no-fill-swing, ...) act as they always did
//   --print-shipped                 the mode, the hash and name=value for every switch, as this command line would play them
// TO ADD A SWITCH: its row in shipped/ship_rows.py, one line in kSwitches below, `ship_table.py --write`. The check refuses a switch that has only one of the two.
#include "iaus_sim/ShippedGame.h"
#include "iaus_sim/World.h"
#include "iaus_sim/Dress.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace Sim::Ship {

    enum class Mode { Legacy, Game, Target };
    inline constexpr const char* kModeName[] = { "legacy", "game", "target" };

    // One switch: its name in ship_rows.py, where it lives, the values it takes. onOff: printed as on / off.
    struct Switch { const char* name; bool onOff; double lo, hi; double (*get)(); void (*set)(double); const char* const* words = nullptr; bool fraction = false; };   // words: the values' names, lo to hi. fraction: takes 2.5, not whole numbers only
#define SHIP_BOOL(NAME, VAR) Switch{ NAME, true, 0, 1, [] { return VAR ? 1.0 : 0.0; }, [](double v) { VAR = v != 0.0; } }
#define SHIP_INT(NAME, VAR, LO, HI) Switch{ NAME, false, LO, HI, [] { return static_cast<double>(VAR); }, [](double v) { VAR = static_cast<int>(v); } }
#define SHIP_NUM(NAME, VAR, LO, HI) Switch{ NAME, false, LO, HI, [] { return static_cast<double>(VAR); }, [](double v) { VAR = static_cast<float>(v); }, nullptr, true }
    inline constexpr const char* kLeashWords[] = { "lab", "confidence" };
    inline constexpr const char* kCurveWords[] = { "lab", "engine" };
    inline constexpr const char* kBlockWords[] = { "off", "engine" };
    inline constexpr const char* kPostureWords[] = { "off", "list", "all" };
    inline constexpr const char* kBreakWords[] = { "off", "model" };
    inline constexpr const char* kOwnWords[] = { "lab", "engine" };
    inline constexpr const char* kJudgeWords[] = { "shipped", "fitted" };
    inline const Switch kSwitches[] = {
        SHIP_BOOL("aimBudget", g_t2.aim),
        SHIP_BOOL("aversion", g_t2.aversion),
        SHIP_BOOL("bashRoad", g_bashRoad),
        SHIP_BOOL("classStyles", g_t2.c8),
        { "costCurve", false, 0, 1, [] { return static_cast<double>(g_costCurve); }, [](double v) { g_costCurve = static_cast<int>(v); }, kCurveWords },
        SHIP_BOOL("costParity", g_costParity),
        SHIP_BOOL("engageOnSight", g_engageOnSight),
        { "fillArmor", true, 0, 1, [] { return g_fillArmor && !g_noEstimates ? 1.0 : 0.0; }, [](double v) { g_fillArmor = v != 0.0; g_noEstimates = false; } },
        SHIP_BOOL("fillCasting", g_fillCasting),
        { "fillHit", true, 0, 1, [] { return g_fillHit && !g_noEstimates ? 1.0 : 0.0; }, [](double v) { g_fillHit = v != 0.0; g_noEstimates = false; } },
        { "fillLoss", true, 0, 1, [] { return g_fillLoss && !g_noEstimates ? 1.0 : 0.0; }, [](double v) { g_fillLoss = v != 0.0; g_noEstimates = false; } },
        SHIP_BOOL("fillMortal", g_mortalKnown),
        { "fillSpells", true, 0, 1, [] { return g_fillSpells && !g_noEstimates ? 1.0 : 0.0; }, [](double v) { g_fillSpells = v != 0.0; g_noEstimates = false; } },
        SHIP_BOOL("fillSwing", g_fillSwing),
        // what the fighters wear and where a follower's attribute points go (Dress.h)
        SHIP_BOOL("gear", g_gear),
        { "gearJudge", false, 0, 1, [] { return static_cast<double>(g_gearJudge); }, [](double v) { g_gearJudge = static_cast<int>(v); }, kJudgeWords },
        SHIP_BOOL("hmsSplit", g_hmsSplit),
        SHIP_BOOL("groundRoad", g_groundRoad),
        SHIP_BOOL("lineOfFire", g_v3.lof),
        SHIP_BOOL("hideRoad", g_hideRoad),
        SHIP_BOOL("sneakInCombat", g_sneakInCombat),
        { "reachLearn", false, 0, 2, [] { return static_cast<double>(g_learnReach); }, [](double v) { g_learnReach = static_cast<int>(v); } },
        { "reserve", false, 0, 0.9, [] { return static_cast<double>(g_reserve); }, [](double v) { g_reserve = static_cast<float>(v); } },
        SHIP_BOOL("novicePerk", g_novicePerk),
        { "leash", false, 0, 1, [] { return static_cast<double>(g_leashModel); }, [](double v) { g_leashModel = static_cast<int>(v); }, kLeashWords },
        // the game's own numbers (Data.h): lo and hi = the key chain's clamp in native/Config.cpp
        SHIP_NUM("chaseMin", g_chaseMin, 64, 8192),
        SHIP_NUM("chaseMax", g_chaseMax, 64, 8192),
        SHIP_NUM("leashMin", g_leashMin, 64, 8192),
        SHIP_NUM("leashMax", g_leashMax, 64, 8192),
        SHIP_NUM("classLeash", g_classLeash, 0.1, 1),
        SHIP_NUM("aversionConjurer", g_aversionConjurer, 0, 0.95),
        SHIP_NUM("aversionHealer", g_aversionHealer, 0, 0.95),
        SHIP_INT("aimArcher", g_aimArcher, 0, 10),
        SHIP_INT("aimScout", g_aimScout, 0, 10),
        SHIP_INT("aimWitchhunter", g_aimWitchhunter, 0, 10),
        SHIP_INT("aimRanger", g_aimRanger, 0, 10),
        SHIP_INT("aimJaqspur", g_aimJaqspur, 0, 10),
        SHIP_NUM("blockHold", g_blockHold, 0.25, 10),
        // what a hit behind the guard costs, and the posture meter (Data.h g_blockStamina)
        { "blockStamina", false, 0, 1, [] { return static_cast<double>(g_blockStamina); }, [](double v) { g_blockStamina = static_cast<int>(v); }, kBlockWords },
        SHIP_NUM("blockStaggerTerm", g_blockStaggerTerm, 0, 5),
        { "guardBreak", false, 0, 1, [] { return static_cast<double>(g_guardBreak); }, [](double v) { g_guardBreak = static_cast<int>(v); }, kBreakWords },
        { "ownGuard", false, 0, 1, [] { return static_cast<double>(g_ownGuard); }, [](double v) { g_ownGuard = static_cast<int>(v); }, kOwnWords },
        { "foeTarget", false, 0, 1, [] { return static_cast<double>(g_foeTarget); }, [](double v) { g_foeTarget = static_cast<int>(v); }, kOwnWords },   // FoeAi.h
        { "foeAttack", false, 0, 1, [] { return static_cast<double>(g_foeAttack); }, [](double v) { g_foeAttack = static_cast<int>(v); }, kOwnWords },
        { "foeAttackPick", false, 0, 1, [] { return static_cast<double>(g_foeAttackPick); }, [](double v) { g_foeAttackPick = static_cast<int>(v); }, kOwnWords },
        { "foeGroup", false, 0, 1, [] { return static_cast<double>(g_foeGroup); }, [](double v) { g_foeGroup = static_cast<int>(v); }, kBlockWords },
        { "foeBash", false, 0, 1, [] { return static_cast<double>(g_foeBash); }, [](double v) { g_foeBash = static_cast<int>(v); }, kOwnWords },
        { "foeRanged", false, 0, 1, [] { return static_cast<double>(g_foeRanged); }, [](double v) { g_foeRanged = static_cast<int>(v); }, kOwnWords },
        { "foeCast", false, 0, 1, [] { return static_cast<double>(g_foeCast); }, [](double v) { g_foeCast = static_cast<int>(v); }, kOwnWords },
        { "foeFlee", false, 0, 1, [] { return static_cast<double>(g_foeFlee); }, [](double v) { g_foeFlee = static_cast<int>(v); }, kOwnWords },
        { "hitRule", false, 0, 1, [] { return static_cast<double>(g_hitRule); }, [](double v) { g_hitRule = static_cast<int>(v); }, kOwnWords },   // HitRule.h: when a melee blow lands, for everybody
        SHIP_BOOL("runOrders", g_runOrders),             // RunOrders.h: a run is an order the strict executor carries
        SHIP_BOOL("foeMix", g_foeMix),                   // FoeMix.h: each fight draws how its foes behave
        SHIP_NUM("ownGuardHold", g_ownGuardHold, 0.25, 10),
        SHIP_NUM("ownGuardAsk", g_ownGuardAsk, 0.25, 10),
        SHIP_BOOL("playerFollower", g_playerFollower),   // the player is one more follower (Data.h)
        SHIP_BOOL("matesBase", g_matesBase),             // everybody but the subject plays the base arm's table (Data.h)
        { "posture", false, 0, 2, [] { return static_cast<double>(g_posture); }, [](double v) { g_posture = static_cast<int>(v); }, kPostureWords },
        SHIP_NUM("tauntDuration", g_tauntDuration, 5, 60),
        SHIP_NUM("suppressWindow", g_suppressWindow, 0, 60),
        SHIP_BOOL("solids", g_sightT.solids),            // the real shapes answer every look (Env.h). Read when a place is loaded: every argument stands before that
        SHIP_BOOL("spellRange", g_t2.range),
        SHIP_BOOL("taunt", g_taunt),
        { "tauntMaxFoes", false, 0, 6, [] { return static_cast<double>(g_tauntMaxFoes); }, [](double v) { g_tauntMaxFoes = static_cast<int>(v); } },   // 0 = no cap (the lab before)
        { "tauntReach", false, 0, 100000, [] { return static_cast<double>(g_tauntReach); }, [](double v) { g_tauntReach = static_cast<float>(v); } },
    };
#undef SHIP_NUM
#undef SHIP_INT
#undef SHIP_BOOL

    struct State { Mode mode = Mode::Legacy; std::vector<std::pair<const Switch*, double>> sets; std::string said, world; };   // world: what the world itself was given (Load.h PostureLabel), "" when it plays what it has
    inline State g_ship;

    [[nodiscard]] inline std::string Text(const Switch& s, double v) { if (s.onOff) return v != 0.0 ? "on" : "off"; if (s.words) return s.words[static_cast<int>(v - s.lo)]; char b[32]; std::snprintf(b, sizeof b, "%g", v); return b; }
    [[nodiscard]] inline const Shipped::Row* RowOf(const char* name) { for (const Shipped::Row& r : Shipped::kRows) if (!std::strcmp(r.sim, name)) return &r; return nullptr; }

    // The mode's values into the globals. Legacy touches nothing. False: a switch cannot be played as the mode asks (said on stderr): never a silent stand-in.
    inline bool Apply(Mode m, bool quiet = false) {
        if (m == Mode::Legacy) return true;
        bool ok = true;
        for (const Switch& s : kSwitches) {
            const Shipped::Row* r = RowOf(s.name);
            if (!r) { std::fprintf(stderr, "--ship %s: the switch %s has no row in ShippedGame.h (shipped/ship_rows.py)\n", kModeName[static_cast<int>(m)], s.name); ok = false; continue; }
            const double v = m == Mode::Game ? r->game : r->target;
            if (v == Shipped::kUnplayable) { if (!quiet) std::fprintf(stderr, "--ship %s: the simulator cannot play %s yet (switch %s)\n", kModeName[static_cast<int>(m)], m == Mode::Game ? r->gameKeys : r->targetKeys, s.name); ok = false; continue; }
            s.set(v);
        }
        for (const Shipped::Row& r : Shipped::kRows) { bool known = false; for (const Switch& s : kSwitches) known |= !std::strcmp(s.name, r.sim);
            if (!known) { std::fprintf(stderr, "--ship %s: ShippedGame.h has the switch %s, Ship.h kSwitches does not\n", kModeName[static_cast<int>(m)], r.sim); ok = false; } }
        return ok;
    }
    // Before the other arguments are read: the mode is the base, every later flag moves one thing on top of it.
    // quiet: --print-shipped answers for a mode that cannot be played (it prints `unplayable`).
    inline bool Begin(int argc, char** argv, bool quiet) {
        for (int i = 1; i < argc; ++i) if (!std::strcmp(argv[i], "--ship")) {
            bool ok = false; if (i + 1 < argc) for (int k = 0; k < 3; ++k) if (!std::strcmp(argv[i + 1], kModeName[k])) { g_ship.mode = static_cast<Mode>(k); ok = true; }
            if (!ok) { std::fprintf(stderr, "--ship game|target|legacy\n"); return false; } }
        return Apply(g_ship.mode, quiet) || quiet;
    }
    // --ship-set a=v,b=v
    inline bool Set(const std::string& text) {
        std::size_t p = 0;
        while (p <= text.size()) {
            const std::size_t q = text.find(',', p); const std::string tok = text.substr(p, q == std::string::npos ? q : q - p); const std::size_t eq = tok.find('=');
            const std::string name = tok.substr(0, eq), val = eq == std::string::npos ? "" : tok.substr(eq + 1); const Switch* s = nullptr;
            for (const Switch& x : kSwitches) if (name == x.name) s = &x;
            char* end = nullptr; double v = val == "on" ? 1.0 : val == "off" ? 0.0 : std::strtod(val.c_str(), &end);
            if (s && s->words) for (int k = 0; k <= static_cast<int>(s->hi - s->lo); ++k) if (val == s->words[k]) { v = s->lo + k; end = nullptr; }
            if (!s || val.empty() || (end && *end) || !(v >= s->lo && v <= s->hi) || (!s->fraction && s->hi >= 1.0 && v != static_cast<double>(static_cast<long>(v)))) {
                std::fprintf(stderr, "--ship-set %s: <switch>=<v>. Switches:", tok.c_str()); for (const Switch& x : kSwitches) std::fprintf(stderr, x.onOff ? " %s (on|off)" : " %s (%g to %g)", x.name, x.lo, x.hi); std::fprintf(stderr, "\n"); return false; }
            s->set(v); g_ship.sets.push_back({ s, v }); g_ship.said += (g_ship.said.empty() ? "" : ",") + name + "=" + Text(*s, v);
            if (q == std::string::npos) break; p = q + 1;
        }
        return true;
    }
    // A flag that rebuilds a whole switch struct (--world v3|v4, --t2 on, the mode runs' own world) would put this binary's values back: the mode and the
    // sets go on top again. Nothing under legacy without a set.
    inline void Again() { (void)Apply(g_ship.mode, true); for (const auto& [s, v] : g_ship.sets) s->set(v); }

    [[nodiscard]] inline std::string Line() { return std::string("SHIP mode=") + kModeName[static_cast<int>(g_ship.mode)] + " hash=" + Shipped::kShipHash + (g_ship.said.empty() ? "" : " set=" + g_ship.said) + (g_ship.world.empty() ? "" : " " + g_ship.world) + (FoeLine().empty() ? "" : " foes=" + FoeLine()); }
    // For a label or an identity: "" in legacy without a set (every text of today), else what makes this run another world.
    [[nodiscard]] inline std::string Tag() {
        if (g_ship.mode == Mode::Legacy && g_ship.said.empty()) return "";   // no posture default either: only posture=all gives one
        return std::string("+ship=") + kModeName[static_cast<int>(g_ship.mode)] + (g_ship.said.empty() ? "" : "[" + g_ship.said + "]") + (g_ship.world.empty() ? "" : "+" + g_ship.world) + (g_foeMix ? "+foe-ways=" + FoeWaysHex() : "") + (g_foeForce.on ? "+foe-way=" + g_foeForce.said : ""); }
    inline void Print() {
        std::printf("%s\n", Line().c_str());
        for (const Switch& s : kSwitches) {
            const Shipped::Row* r = RowOf(s.name); bool dead = r && ((g_ship.mode == Mode::Target && r->target == Shipped::kUnplayable) || (g_ship.mode == Mode::Game && r->game == Shipped::kUnplayable));
            for (const auto& x : g_ship.sets) if (x.first == &s) dead = false;
            std::printf("%s=%s\n", s.name, dead ? "unplayable" : Text(s, s.get()).c_str()); }
    }
}
