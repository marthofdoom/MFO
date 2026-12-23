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
        if (g_hmsSplit) std::printf("attributes: from level %d on (MODEL) his points go where the game puts them (progression/HmsRows.h); the pull of a pool he uses and the cap at the player's total are not modelled\n", g_joinLevel);
        if (!g_gear) return;
        if (!D.gear) { std::printf("gear: this world has no gear data, nobody is dressed\n"); return; }
        const GearWorld& G = *D.gear; std::size_t np = 0; for (const auto& s : G.slot) np += s.size();
        std::printf("gear: %s  %zu pieces  judge=%s  offered a slot k=%d (MODEL) at or below his level, of his kit's armor type (MODEL)  perk readers held by followers %zu of %zu  foes with worn enchantments %d of %zu, summoned %d of %zu\n",
            G.file.c_str(), np, g_gearJudge == 1 ? "fitted" : "shipped", g_gearK, G.followerReads.size(), G.readers.size(), G.foes, D.specs.size(), G.summons, D.summonSpecs.size());
        std::printf("gear unmodelled (on pieces and foes, NOT played): %s; gem sockets; the engine's race flag for health recovery in a fight (not in the world's data: everybody keeps the share %.2f)\n", ListOf(G.unmodelled).c_str(), static_cast<double>(D.rules.combatHp));
        std::printf("gear dead (no perk of the wearer reads it): %s\n", ListOf(G.dead).c_str()); if (full) std::printf("gear without a part in a fight: %s\n", ListOf(G.noFight).c_str());
        for (const GearSwap& w : g_gearSwaps) std::printf("gear swap: the subject's %s is %s\n", SlotName(w.slot), w.id.empty() ? "empty" : w.id.c_str());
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

    [[nodiscard]] inline std::vector<SimClass> CellsNamed(const std::vector<SimClass>& classes, const std::string& names) { std::vector<SimClass> v; for (const SimClass& c : classes) if (("," + names + ",").find("," + c.name + ",") != std::string::npos) v.push_back(c); return v; }

    // --gear-list: what a follower of the cell at the top of the level band could wear, each piece alone as the wearers of the band see it (the mean of kN of them).
    inline int GearListReport(const Data& D, const std::vector<SimClass>& classes, const std::string& names, std::uint64_t seed) {
        if (!D.gear) { std::fprintf(stderr, "--gear-list: this world has no gear data, or gear is off\n"); return 2; }
        const std::vector<SimClass> v = CellsNamed(classes, names); if (v.empty()) { std::fprintf(stderr, "no class matches --gear-list %s\n", names.c_str()); return 2; }
        std::printf("GEARCOLS"); for (const GearRowName& c : kGearColumns) std::printf(" %s", c.name); std::printf(" harmful\n");
        constexpr int kN = 24; const int k0 = g_gearK;
        for (const SimClass& c : v) {
            std::vector<GJ::WearerFacts> who; for (int i = 0; i < kN; ++i) who.push_back(SampleOf(D, c, g_levelLo + i * (g_levelHi - g_levelLo) / (kN - 1), GearMix(seed + static_cast<std::uint64_t>(i))).d.w);
            g_gearK = 1 << 28; const Sample top = SampleOf(D, c, g_levelHi, GearMix(seed)); g_gearK = k0;
            for (int s = 0; s < GJ::kSlots; ++s) for (const std::string& id : top.d.offers[s]) { const GearPiece* p = D.gear->Find(id, s); double x[kGearCols] = {};
                for (const GJ::WearerFacts& w : who) { const GearFactRow r = FactsOfOutfit(*D.gear, w, { p }, 0.0f, c.kit.heavy); for (int q = 0; q < kGearCols; ++q) x[q] += r.x[q] / kN; }
                std::printf("GEARPIECE\t%s\t%s\t%d\t%u\t%g\t", c.name.c_str(), SlotName(s), p->level, GJ::PartsOf(p->f.slots), static_cast<double>(p->f.rating)); for (int q = 0; q < kGearCols; ++q) std::printf("%s%.6g", q ? " " : "", x[q]); std::printf("\t%s\n", id.c_str()); }
        }
        return 0;
    }

    // --gear-flip: THE MARGIN'S TEST. A follower looks at the same pieces again and again while the numbers he knows of himself move a little; each look starts from what he wears.
    // A FLIP is a piece put on again after it had been taken off for another: the swap for ever that the margin is there to stop. MODEL: how far his numbers move between two looks.
    inline constexpr double kFlipWobble = 0.03; inline constexpr int kFlipLooks = 16, kFlipWearers = 200;
    inline constexpr float kFlipMargins[] = { 0.01f, 0.02f, 0.03f, 0.05f, 0.075f, 0.1f, 0.15f, 0.2f, 0.3f };
    [[nodiscard]] inline int CountFlips(const Data& D, const SimClass& c, const GJ::GearTuning& table, float margin, std::uint64_t seed, int* wearers = nullptr) {
        int flips = 0; GJ::GearTuning t = table; t.swapMargin = margin;
        for (int i = 0; i < kFlipWearers; ++i) {
            const int level = g_levelLo + i * (g_levelHi - g_levelLo) / kFlipWearers; const std::uint64_t key = GearMix(seed + static_cast<std::uint64_t>(i)); const Sample s = SampleOf(D, c, level, key); const GJ::WearerFacts w0 = s.d.w;
            FollowerBuild fb = s.bare; std::vector<GJ::PieceFacts> cand; std::vector<const GearPiece*> of; CandidatesOf(D, fb, c.kit, w0, key, 1, false, cand, of, nullptr);
            Rng R; R.g.seed(key); const auto wob = [&](float x) { return x > 0.0f ? x * R.U(1.0f - static_cast<float>(kFlipWobble), 1.0f + static_cast<float>(kFlipWobble)) : x; }; int now[GJ::kSlots]; std::fill(std::begin(now), std::end(now), -2); std::vector<int> off[GJ::kSlots]; int mine = 0;
            for (int look = 0; look < kFlipLooks; ++look) {
                GJ::WearerFacts w = w0; for (float* p : { &w.health, &w.stamina, &w.magicka, &w.healthBack, &w.staminaBack, &w.magickaBack, &w.spellPrice, &w.armorRoom }) *p = wob(*p); for (float& p : w.schoolShare) p = wob(p); for (float& p : w.skill) p = wob(p);
                const GJ::Outfit o = GJ::PickOutfit({ cand.data(), static_cast<int>(cand.size()) }, w, t); if (o.why == GJ::Refusal::TooManyShapes) continue;
                for (std::size_t q = 0; q < cand.size(); ++q) cand[q].worn = false;
                for (int q = 0; q < GJ::kSlots; ++q) { const int p = o.pick[q]; if (p >= 0) cand[static_cast<std::size_t>(p)].worn = true;
                    if (p != now[q]) { if (std::find(off[q].begin(), off[q].end(), p) != off[q].end()) ++mine; if (now[q] != -2) off[q].push_back(now[q]); now[q] = p; } }
            }
            flips += mine; if (wearers) *wearers += mine > 0;
        }
        return flips;
    }
    inline int GearFlipReport(const Data& D, const std::vector<SimClass>& classes, const std::string& names, std::uint64_t seed) {
        if (!D.gear || g_gearJudge != 1) { std::fprintf(stderr, "--gear-flip: it needs a list with gear and --ship-set gearJudge=fitted --gear-set ...\n"); return 2; }
        const std::vector<SimClass> v = CellsNamed(classes, names); if (v.empty()) { std::fprintf(stderr, "no class matches --gear-flip %s\n", names.c_str()); return 2; }
        std::printf("GEARFLIP-HEAD %d wearers a cell, %d looks each, his numbers move up to %g%% (MODEL)\n", kFlipWearers, kFlipLooks, 100.0 * kFlipWobble);
        for (const SimClass& c : v) for (const float m : kFlipMargins) { int n = 0; const int f = CountFlips(D, c, g_gearFitted, m, seed, &n); std::printf("GEARFLIP %s %g %d %d %d\n", c.name.c_str(), static_cast<double>(m), f, n, kFlipWearers * kFlipLooks); }
        return 0;
    }

}
