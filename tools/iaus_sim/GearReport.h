#pragma once
// iaus_sim/GearReport.h -- WHAT THE FOLLOWERS WEAR, said (EQ-3; Dress.h does the dressing). HOST-ONLY.
//   GearHeader            the lines a run with gear=on prints under its rules: the file, the judge, what the lab cannot play, each class's averages and one outfit
//   --gear-report <class|all>   the same, then every offer and pick of one follower a class (EQ-4 reads the piece ids for --gear-swap from here)
// The followers shown are built like a fight's (same offers for the same seed), and nothing here is read by a fight.
#include "iaus_sim/Setup.h"

namespace Sim {

    [[nodiscard]] inline const char* RefusalName(GJ::Refusal r) {
        static constexpr const char* k[] = { "none", "too many effects", "bad slot", "unknown effect", "bad number", "too many shapes" };
        static_assert(std::size(k) == static_cast<std::size_t>(GJ::Refusal::TooManyShapes) + 1, "a new Refusal needs its word"); return k[static_cast<std::size_t>(r)];
    }
    [[nodiscard]] inline std::string ListOf(const std::map<std::string, int>& m) { std::string s; for (const auto& [k, n] : m) s += (s.empty() ? "" : ", ") + k + " x" + std::to_string(n); return s.empty() ? "nothing" : s; }
    // One follower of the class at a level, as a fight of this seed would build its subject. bare: before his split and clothes.
    struct Sample { FollowerBuild bare, worn; Dressed d; };
    [[nodiscard]] inline Sample SampleOf(const Data& D, const SimClass& c, int level, std::uint64_t seed) {
        Rng R; R.g.seed(seed); Sample s; s.bare = BuildFollower(D, c.fam, c.kit, c.gate, level, R); s.worn = s.bare; DressBuild(D, s.worn, c.fam, c.kit, c.gate.spellsOnClass, GearMix(seed), 1, false, &s.d); return s; }
    [[nodiscard]] inline std::string PieceText(const GearWorld& G, const std::string& id, int slot) {
        if (id.empty() || id == "kit") return id.empty() ? "nothing" : "his kit's"; const GearPiece* p = G.Find(id, slot); if (!p) return id;
        std::string s = id + " (level " + std::to_string(p->level); char b[96]; if (p->f.rating > 0.0f) { std::snprintf(b, sizeof b, ", rating %g", static_cast<double>(p->f.rating)); s += b; }
        for (const GearEffect& e : p->fx) { const Fate w = FateOf(G, e, G.followerReads); static constexpr const char* kSay[] = { "", " [no part in a fight]", " [no perk of his reads it]", " [unmodelled]" }; std::snprintf(b, sizeof b, ", %s %+g%s", EffectName(e).c_str(), static_cast<double>(e.mag), kSay[static_cast<int>(w)]); s += b; }
        return s + ")"; }
    [[nodiscard]] inline float MeanPrice(const FollowerBuild& fb) { float s = 0, n = 0; for (const SimSpell& x : fb.spells) if (x.e.source == SpellSource::Spell && x.e.nature == Prune::Nature::Offense) { s += LabCosts() || x.price < 0.0f ? x.e.cost : x.price; ++n; } return n > 0 ? s / n : 0.0f; }

    inline void GearHeader(const Data& D, const std::vector<SimClass>& classes, std::uint64_t seed, bool full = false) {
        if (g_hmsSplit) std::printf("attributes: from level %d on (MODEL) his points go where the game puts them (progression/HmsRows.h); the pull of a pool he uses and the cap at the player's total are not modelled\n", kDress.joinLevel);
        if (!g_gear) return;
        if (!D.gear) { std::printf("gear: this world has no gear data, nobody is dressed\n"); return; }
        const GearWorld& G = *D.gear; std::size_t np = 0; for (const auto& s : G.slot) np += s.size();
        std::printf("gear: %s  %zu pieces  judge=%s  offered a slot k=%d (MODEL) at or below his level, of his kit's armor type (MODEL)  perk readers held by followers %zu of %zu  foes with worn enchantments %d of %zu, summoned %d of %zu\n",
            G.file.c_str(), np, g_gearJudge == 1 ? "fitted" : "shipped", g_gearK, G.followerReads.size(), G.readers.size(), G.foes, D.specs.size(), G.summons, D.summonSpecs.size());
        std::printf("gear unmodelled (on pieces and foes, NOT played): %s; gem sockets; the engine's race flag for health recovery in a fight (not in the world's data: everybody keeps the share %.2f)\n", ListOf(G.unmodelled).c_str(), static_cast<double>(D.rules.combatHp));
        std::printf("gear dead (no perk of the wearer reads it): %s\n", ListOf(G.dead).c_str()); if (full) std::printf("gear without a part in a fight: %s\n", ListOf(G.noFight).c_str());
        if (g_gearSwap.slot >= 0) std::printf("gear swap: the subject's %s is %s\n", SlotName(g_gearSwap.slot), g_gearSwap.id.empty() ? "empty" : g_gearSwap.id.c_str());
        constexpr int kN = 200;
        for (const SimClass& c : classes) {
            double a[2][6] = {}, own[GJ::kSlots] = {}; int refused = 0, shapes = 0;
            for (int i = 0; i < kN; ++i) { const Sample s = SampleOf(D, c, 12 + i * 34 / kN, GearMix(seed + static_cast<std::uint64_t>(i))); refused += s.d.refused; shapes += s.d.why == GJ::Refusal::TooManyShapes;
                for (int k = 0; k < 2; ++k) { const FollowerBuild& f = k ? s.worn : s.bare; const ActorSpec& x = f.spec; const double v[6] = { x.hp, x.mp, x.sp, x.ar, x.mp * x.mpR / 100.0f * D.rules.combatMp * x.rateMult[1], MeanPrice(f) }; for (int j = 0; j < 6; ++j) a[k][j] += v[j] / kN; }
                for (int q = 0; q < GJ::kSlots; ++q) own[q] += !s.d.worn[q].empty() && s.d.worn[q] != "kit"; }
            std::printf("gear %-13s health %.0f>%.0f  magicka %.0f>%.0f  stamina %.0f>%.0f  armor %.0f>%.0f  magicka/s in a fight %.2f>%.2f  attack spell %.0f>%.0f  a piece of the list on", c.name.c_str(), a[0][0], a[1][0], a[0][1], a[1][1], a[0][2], a[1][2], a[0][3], a[1][3], a[0][4], a[1][4], a[0][5], a[1][5]);
            for (int q = 0; q < GJ::kSlots; ++q) std::printf(" %s %.0f%%", SlotName(q), 100.0 * own[q] / kN);
            std::printf("%s\n", refused || shapes ? ("  REFUSED pieces " + std::to_string(refused) + ", outfits " + std::to_string(shapes)).c_str() : "");
            const Sample s = SampleOf(D, c, 30, GearMix(seed + kN / 2)); std::printf("  at level 30:"); for (int q = 0; q < GJ::kSlots; ++q) std::printf(" %s=%s", SlotName(q), PieceText(G, s.d.worn[q], q).c_str());
            if (s.d.refused) std::printf("  refused %d (%s)", s.d.refused, RefusalName(s.d.why));
            std::printf("\n");
            if (full) for (int q = 0; q < GJ::kSlots; ++q) for (const std::string& id : s.d.offers[q]) std::printf("    offered %-6s %s%s\n", SlotName(q), PieceText(G, id, q).c_str(), id == s.d.worn[q] ? "  <- worn" : ""); }
    }

}
