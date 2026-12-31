#pragma once
// iaus_sim/FoeMix.h -- FOES DO NOT ALL FIGHT ALIKE (iaus-sim-v4.md 43). HOST-ONLY.
//
// The engine's rules (FoeAi.h) are one enemy. A mod may change them, so a table tuned against them alone learns one enemy. Under the switch foeMix each fight draws once how its foes behave, on
// three axes that do not depend on each other. It is the FIGHT's (Fight::foeWay), never a global: many fights run at once. FOES ONLY: a follower and a summon of the party keep the engine's rules.
//
// TO ADD A BEHAVIOUR: a row in kFoeWays. A new KIND of behaviour also needs its reader below (FoeHold, FoeEager) or in FoeAi.h (FoePickScore). The static_assert checks the shares.
// Read by FoeAi.h before World.h knows a Fight, so what needs one is a template.
#include "iaus_sim/Data.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace Sim {

    enum class FoeAxis { Hold, Pick, Eager };
    inline constexpr int kFoeAxes = 3;
    inline constexpr const char* kFoeAxisName[kFoeAxes] = { "hold", "pick", "eager" };
    struct FoeWayRow { FoeAxis axis; const char* name; float share, v; const char* what; bool weakest = false, heldOut = false; };
    // THE TABLE. The first row of an axis is the engine's. EVERY share and every value but the engine's is a PLACEHOLDER chosen on 2026-12-30, not measured and not the owner's.
    // Held out: never drawn, only by name (--foe-way), for a last check against an enemy no tuning has met.
    inline constexpr FoeWayRow kFoeWays[] = {
        // hold: v = g_foeGroup's value. On whom several foes hold back
        { FoeAxis::Hold,  "hold-engine",  0.50f, 1.0f,  "several on the player hold back, on a follower nobody does: the engine's rule" },
        { FoeAxis::Hold,  "hold-none",    0.25f, 0.0f,  "nobody holds back" },
        { FoeAxis::Hold,  "hold-all",     0.25f, 2.0f,  "several on anybody of the party hold back" },
        // pick: v = how far a candidate's score is spread, each time he asks
        { FoeAxis::Pick,  "pick-engine",  0.50f, 0.0f,  "the engine's score as it is" },
        { FoeAxis::Pick,  "pick-spread",  0.50f, 0.15f, "each score times 0.85 to 1.15, a new roll per candidate and ask (the lab's spread)" },
        { FoeAxis::Pick,  "pick-weakest", 0.0f,  0.0f,  "the one he can reach within 2048 units with the least health behind his armor; nobody there: the engine's score", true, true },
        // eager: every wait of his between two attacks is the engine's divided by v (FoeAi.h FoePace), for blows, arrows and hostile spells. Not his chance: where a list puts that at 1 a factor on it changes nothing (MFO-B1242)
        { FoeAxis::Eager, "eager-engine", 0.50f, 1.0f,  "the engine's waits between two attacks" },
        { FoeAxis::Eager, "eager-low",    0.25f, 0.75f, "waits a third longer between two attacks" },
        { FoeAxis::Eager, "eager-high",   0.25f, 1.25f, "waits a fifth less between two attacks" },
    };
    inline constexpr int kFoeWayRows = static_cast<int>(std::size(kFoeWays));
    using FoeWay = std::array<std::uint8_t, kFoeAxes>;   // one row of the table per axis
    [[nodiscard]] constexpr int FoeWayOf(std::string_view name) { for (int i = 0; i < kFoeWayRows; ++i) if (name == kFoeWays[i].name) return i; return -1; }
    [[nodiscard]] constexpr FoeWay EngineWay() { FoeWay w{}; for (int i = kFoeWayRows - 1; i >= 0; --i) w[static_cast<std::size_t>(kFoeWays[i].axis)] = static_cast<std::uint8_t>(i); return w; }
    inline constexpr FoeWay kEngineWay = EngineWay();
    static_assert([] { float s[kFoeAxes] = {}; for (const FoeWayRow& r : kFoeWays) { if (r.share < 0.0f || (r.heldOut && r.share != 0.0f) || (r.weakest && r.axis != FoeAxis::Pick)) return false; s[static_cast<int>(r.axis)] += r.share; }
        for (const float x : s) if (x < 0.9999f || x > 1.0001f) return false; return true; }(), "the shares of an axis make 1, a held out row has none");

    // What the table is, in eight digits (FNV-1a of what is played: axis, name, share, value, the two marks). In the label under foeMix (Ship.h Tag) and in every result key of a round (tune_driver.py ident):
    // a number played under other shares is another number (MFO-B1243).
    [[nodiscard]] constexpr std::uint32_t FoeWaysHash() {
        std::uint32_t h = 2166136261u; const auto byte = [&](std::uint32_t c) { h = (h ^ (c & 255u)) * 16777619u; }; const auto word = [&](std::uint32_t w) { for (int i = 0; i < 4; ++i) byte(w >> (8 * i)); };
        for (const FoeWayRow& r : kFoeWays) { byte(static_cast<std::uint32_t>(r.axis)); for (const char* c = r.name; *c; ++c) byte(static_cast<unsigned char>(*c)); word(std::bit_cast<std::uint32_t>(r.share)); word(std::bit_cast<std::uint32_t>(r.v)); byte((r.weakest ? 1u : 0u) | (r.heldOut ? 2u : 0u)); }
        return h; }
    [[nodiscard]] inline std::string FoeWaysHex() { char b[12]; std::snprintf(b, sizeof b, "%08x", FoeWaysHash()); return b; }

    // --foe-way <name>[,<name>...]: every foe of the run behaves so, an axis nobody names as the engine does. "engine" = all three. The only road to a held out row.
    struct FoeForce { bool on = false; FoeWay way = kEngineWay; std::string said; };
    inline FoeForce g_foeForce;
    [[nodiscard]] inline bool SetFoeForce(const std::string& text) {
        FoeForce f; f.on = true; f.said = text; bool named[kFoeAxes] = {};
        for (std::size_t p = 0; p <= text.size();) { std::size_t q = text.find(',', p); if (q == std::string::npos) q = text.size(); const std::string n = text.substr(p, q - p); p = q + 1;
            if (n == "engine") continue; const int i = FoeWayOf(n); bool* had = i >= 0 ? &named[static_cast<int>(kFoeWays[i].axis)] : nullptr;
            if (!had || *had) { std::fprintf(stderr, "--foe-way %s: %s. Behaviours: engine", text.c_str(), had ? "two of one axis" : ("no " + n).c_str()); for (const FoeWayRow& r : kFoeWays) std::fprintf(stderr, " %s%s", r.name, r.heldOut ? " (held out)" : ""); std::fprintf(stderr, "\n"); return false; }
            *had = true; f.way[static_cast<std::size_t>(kFoeWays[i].axis)] = static_cast<std::uint8_t>(i); }
        g_foeForce = f; return true; }
    // Why this run cannot play a mix ("" = it can, or there is none). foeMix varies three of the engine's rules: without them it would vary nothing and say it did.
    [[nodiscard]] inline std::string FoeMixRefused() {
        if (g_foeForce.on && !g_foeMix) return "--foe-way needs --ship-set foeMix=on";
        if (g_foeMix && !(g_foeTarget && g_foeAttack && g_foeGroup == 1)) return "foeMix=on varies the engine's rules of the foes and needs foeTarget=engine, foeAttack=engine and foeGroup=engine";
        return {}; }
    // For the line every run says and for a label ("" = no mix).
    [[nodiscard]] inline std::string FoeMixWord() { return !g_foeMix ? std::string() : g_foeForce.on ? "foeMix:" + g_foeForce.said : std::string("foeMix:drawn"); }

    // THE ONE READER OF THE SHARES. Once a fight, when it is built (Setup.h BuildFight), and kept in it: an oracle's stream and the mode runs give a fight other luck later (avSeed), its foes stay who they are.
    // A hash of the fight's seed, no draw of R or V: two arms of a comparison meet the same foes, and with the switch off nothing has moved. `unit`: axis -> [0, 1).
    template <class U> [[nodiscard]] FoeWay DrawFoeWay(const U& unit) {
        if (!g_foeMix) return kEngineWay;
        if (g_foeForce.on) return g_foeForce.way;
        FoeWay w = kEngineWay;
        for (int a = 0; a < kFoeAxes; ++a) { float u = unit(a); for (int i = 0; i < kFoeWayRows; ++i) { const FoeWayRow& r = kFoeWays[i]; if (static_cast<int>(r.axis) != a || !(r.share > 0.0f)) continue; w[static_cast<std::size_t>(a)] = static_cast<std::uint8_t>(i); if (u < r.share) break; u -= r.share; } }
        return w; }
    template <class F> [[nodiscard]] const FoeWayRow& WayRow(const F& f, FoeAxis a) { return kFoeWays[f.foeWay[static_cast<std::size_t>(a)]]; }
    template <class F> [[nodiscard]] int FoeHold(const F& f) { return g_foeMix ? static_cast<int>(WayRow(f, FoeAxis::Hold).v) : g_foeGroup; }   // FoeAi.h FoeOff
    template <class F, class B> [[nodiscard]] float FoeEager(const F& f, const B& x) { return x.Party() ? 1.0f : WayRow(f, FoeAxis::Eager).v; }   // FoeAi.h FoePace

    // ── THE RESULTS BY BEHAVIOUR (sim.cpp Objective) ───────────────────────────────────────────────────────────────────────────────
    // One objective fight. scen: a scenario, else a natural one.
    struct WayFight { FoeWay way = kEngineWay; bool scen = false; double u = 0; bool won = false, dead = false; };
    struct WayMean { long n = 0; double m = 0, se = std::nan(""); };   // se: over the fights, none under two of them
    template <class Take, class Val> [[nodiscard]] WayMean MeanOf(const std::vector<WayFight>& v, const Take& take, const Val& val) {
        WayMean q; for (const WayFight& f : v) if (take(f)) { ++q.n; q.m += val(f); } if (!q.n) return q; q.m /= static_cast<double>(q.n);
        double s = 0; for (const WayFight& f : v) if (take(f)) s += (val(f) - q.m) * (val(f) - q.m); if (q.n > 1) q.se = std::sqrt(s / static_cast<double>(q.n - 1) / static_cast<double>(q.n)); return q; }
    // One row: row < 0 = all fights. J weighs its scenarios and its natural fights as the headline does (scenWeight); a part without a fight leaves the other alone.
    struct WayResult { std::string axis, name; float share = 1; WayMean scen, nat, won, dead; double j = 0, jse = 0; long n = 0; };
    [[nodiscard]] inline WayResult WayResultOf(const std::vector<WayFight>& v, int row, double scenWeight) {
        WayResult r; if (row >= 0) { const FoeWayRow& q = kFoeWays[row]; r.axis = kFoeAxisName[static_cast<int>(q.axis)]; r.name = q.name; r.share = g_foeForce.on ? 1.0f : q.share; } else r.axis = r.name = "all";
        const auto mine = [&](const WayFight& f) { return row < 0 || f.way[static_cast<std::size_t>(kFoeWays[row].axis)] == row; };
        const auto u = [](const WayFight& f) { return f.u; };
        r.scen = MeanOf(v, [&](const WayFight& f) { return mine(f) && f.scen; }, u); r.nat = MeanOf(v, [&](const WayFight& f) { return mine(f) && !f.scen; }, u);
        r.won = MeanOf(v, mine, [](const WayFight& f) { return f.won ? 1.0 : 0.0; }); r.dead = MeanOf(v, mine, [](const WayFight& f) { return f.dead ? 1.0 : 0.0; }); r.n = r.won.n;
        const double w = !r.scen.n ? 0.0 : !r.nat.n ? 1.0 : scenWeight; r.j = w * r.scen.m + (1.0 - w) * r.nat.m; r.jse = std::hypot(w > 0.0 ? w * r.scen.se : 0.0, w < 1.0 ? (1.0 - w) * r.nat.se : 0.0); return r; }
    // All fights first, then every behaviour that was met.
    [[nodiscard]] inline std::vector<WayResult> WayResults(const std::vector<WayFight>& v, double scenWeight) {
        std::vector<WayResult> o{ WayResultOf(v, -1, scenWeight) }; for (int i = 0; i < kFoeWayRows; ++i) if (WayResult r = WayResultOf(v, i, scenWeight); r.n) o.push_back(std::move(r)); return o; }
    // WAY <seed> <behaviour> <scenario fights> <their U> <natural fights> <their U> <party wins> <player dead>: one line a behaviour and seed, so two arms can be paired seed by seed. "-": no such fight.
    inline void PrintWaySeed(std::uint64_t seed, const std::vector<WayFight>& v, double scenWeight) {
        const auto u = [](const WayMean& q) { char b[32]; if (!q.n) return std::string("-"); std::snprintf(b, sizeof b, "%.4f", q.m); return std::string(b); };
        for (const WayResult& r : WayResults(v, scenWeight)) std::printf("WAY %llu %s %ld %s %ld %s %.4f %.4f\n", static_cast<unsigned long long>(seed), r.name.c_str(), r.scen.n, u(r.scen).c_str(), r.nat.n, u(r.nat).c_str(), r.won.m, r.dead.m); }
    inline void PrintWays(const std::vector<WayFight>& v, double scenWeight) {
        std::printf("HOW THE FOES FOUGHT (%s; standard errors over the fights; J = scenarios and natural fights, of one kind alone where the other has none)\n  %-6s %-13s %6s %11s %16s %18s %18s\n", FoeMixWord().c_str(), "axis", "behaviour", "share", "scen + nat", "J", "party wins %", "player dead %");
        const auto se = [](double x, const char* f) { char b[32]; if (std::isnan(x)) return std::string("    -"); std::snprintf(b, sizeof b, f, x); return std::string(b); };
        for (const WayResult& r : WayResults(v, scenWeight)) std::printf("  %-6s %-13s %5.0f%% %5ld %5ld %8.2f (%s) %10.1f (%s) %10.1f (%s)\n", r.axis.c_str(), r.name.c_str(), 100.0 * static_cast<double>(r.share), r.scen.n, r.nat.n, r.j, se(r.jse, "%5.2f").c_str(), 100 * r.won.m, se(100 * r.won.se, "%5.1f").c_str(), 100 * r.dead.m, se(100 * r.dead.se, "%5.1f").c_str()); }
    // --print-foe-ways: the table for a program (tune_driver.py foe_ways, its one reader). FOEWAYS <hash>, then FOEWAY <axis> <name> <share> <value> <engine|varied|heldout> a row.
    inline void PrintFoeWayTable() {
        std::printf("FOEWAYS %s\n", FoeWaysHex().c_str());
        for (int i = 0; i < kFoeWayRows; ++i) { const FoeWayRow& r = kFoeWays[i]; std::printf("FOEWAY %s %s %g %g %s\n", kFoeAxisName[static_cast<int>(r.axis)], r.name, static_cast<double>(r.share), static_cast<double>(r.v), r.heldOut ? "heldout" : kEngineWay[static_cast<std::size_t>(r.axis)] == i ? "engine" : "varied"); } }
    // --foe-rules prints it behind the engine's rules.
    inline void PrintFoeWays() {
        std::printf("foeMix  PLACEHOLDERS: how the foes of a fight behave, drawn once a fight (FoeMix.h kFoeWays)\n");
        for (const FoeWayRow& r : kFoeWays) std::printf("    %-6s %-13s %s  %s\n", kFoeAxisName[static_cast<int>(r.axis)], r.name, r.heldOut ? "held out" : (std::to_string(static_cast<int>(std::lround(100.0f * r.share))) + " %").c_str(), r.what); }
}
