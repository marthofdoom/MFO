#pragma once
// iaus_sim/Dress.h -- WHAT THE FIGHTERS WEAR (EQ-3, Docs/research/2026-12/equipment-round-plan.md 2.2 to 2.4). HOST-ONLY.
//
//   gear=on         a follower is offered pieces of his list at or below his level and the game's own gear judge (native/iaus/kernel/KGear.h PickOutfit, the
//                   text the DLL compiles) dresses him; the foes wear the enchantments their records give them. Data: <World>.gear.json (tools/list_balance)
//   gearJudge       shipped = GearTuning{}, what the DLL ships. fitted = a table given by --gear-set (the live gear.txt is EQ-5's)
//   hmsSplit=on     his attribute points after the level he joined at go where the game puts them (native/progression/HmsRows.h, Hms.cpp's converge)
//
// NOTHING HERE MOVES A DRAW. A follower is built bare first, with every draw of before; his clothes come last, out of a hash of the fight's seed and his place in it.
// The strength bands read him, and the foes, bare (ActorSpec::strHp, strDps): the same seed is the same fight with gear on or off, and with either judge.
// WEARER FACTS ARE READ OFF THE BARE BUILD (trap T6), so what he wears can never change what he thinks of it.
//
// TO ADD AN EFFECT THE LAB CAN PLAY: FateOf (say so), Sum (add it up), Wear (put it on the body). FateOf is the ONE reader of what an effect does here: the run
// header lists everything it calls unmodelled, so an effect cannot be dropped in silence. TO CHANGE A MODEL NUMBER: kDress.
#include "iaus_sim/Load.h"
#include "iaus/kernel/KGear.h"
#include "progression/HmsRows.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Sim {

    namespace GJ = MFO::Iaus::Gear;

    // ── the switches (Ship.h) ──
    inline bool g_gear = false, g_hmsSplit = false;
    inline int  g_gearJudge = 0;                       // 0 shipped, 1 fitted
    inline int  g_gearK = 4;                           // MODEL (trap T3): pieces a slot he has had the chance to own. --gear-k
    inline GJ::GearTuning g_gearFitted{};              // gearJudge fitted: --gear-set <row>=<v>,...
    inline bool g_gearFittedGiven = false;
    inline bool g_gearParty = false;                   // ... for the whole party, not the subject alone (Dress). --gear-party subject|same
    // EQ-4's measure: these slots of the SUBJECT hold these pieces (or nothing) whatever the judge said. Everything else, his offers and the fight are the same. --gear-swap
    struct GearSwap { int slot = -1; std::string id; };   // id "" = left empty
    inline std::vector<GearSwap> g_gearSwaps;
    // ... and THE SUBJECT is offered exactly these pieces (those at or below his level that he could wear), no draw. A slot not named offers nothing but his kit. --gear-offer
    struct GearOffer { bool on = false; std::vector<std::string> ids[GJ::kSlots]; };
    inline GearOffer g_gearOffer;
    inline int g_joinLevel = 15;   // hmsSplit: the level he joined the player at (DressModel's note). --gear-join

    struct DressModel {
        // g_joinLevel (15), hmsSplit: the level he joined the player at. Before it his pools are his record's. Three followers in the field logs ([hms] lines: held pools
                                       // against the split of their class) had joined at 14 or later
        float classBias = 2.0f, perkBias = 1.25f;   // logistics/Logistics_internal.h kArmorClassBias, kArmorPerkBias (ship_rows.py CONSTS holds them equal)
        // The share of his fight actions that are casts, by what he is (WearerFacts::schoolShare). Read by a table with fromWearer = 1 only
        float castsMage = 0.9f, castsOther = 0.2f;
        float offence = 3.0f;          // ... and an attack spell of his book counts this much against any other spell of it
    };
    inline constexpr DressModel kDress;

    [[nodiscard]] inline std::uint64_t GearMix(std::uint64_t z) { z += 0x9E3779B97F4A7C15ULL; z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL; z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL; return z ^ (z >> 31); }

    // ── the world's gear ──
    // A perk entry that reads a skill's Modifier or PowerModifier value (gear.json `readers`).
    struct GearReader { int av = -1, ep = -1, on = -1; bool flat = false, partial = false; float per = 0, times = 1, lo = -1e9f, hi = 1e9f; };
    inline constexpr int kEpAttackDamage = 35, kEpSpellCost = 38, kEpSpellMagnitude = 29, kEpSpellDuration = 30;   // RE::BGSEntryPoint::ENTRY_POINT, the ones Wear plays
    [[nodiscard]] inline bool EpPlayed(int ep) { return ep == kEpAttackDamage || ep == kEpSpellCost || ep == kEpSpellMagnitude || ep == kEpSpellDuration; }
    // One effect as the lab needs it, beside the judge's EffectFact (MFO-B1131): which record, which actor value.
    struct GearEffect { std::string id; int arch = -1, av = -1, av2 = -1; float mag = 0; int cond = 0; };
    struct GearPiece { GJ::PieceFacts f; std::string id; int level = 1, listLevel = 1; std::vector<GearEffect> fx; };
    struct GearWorld {
        std::string file;
        std::vector<GearPiece> slot[GJ::kSlots];
        std::vector<GearReader> readers; std::vector<int> followerReads;
        std::map<int, ActorSpec> bare;                 // the undressed records of the foes that wear something (a named follower is read from here)
        int foes = 0, summons = 0;
        std::map<std::string, int> unmodelled, dead, noFight;   // what the header lists: effect -> how many pieces (and foes) have it
        [[nodiscard]] const GearPiece* Find(const std::string& id, int s) const { for (const GearPiece& p : slot[s]) if (p.id == id) return &p; return nullptr; }
    };
    [[nodiscard]] inline const char* SlotName(int s) { static constexpr const char* k[GJ::kSlots] = { "head", "body", "hands", "feet", "ring", "amulet", "shield" }; return k[s]; }

    // ── what an effect does HERE ──
    enum class Fate { Played, NoFight, Dead, Unmodelled };
    [[nodiscard]] inline int SkillOf(int av, int& part) { for (int p = 0; p < 3; ++p) { const int base = p == 0 ? 6 : p == 1 ? 96 : 135; if (av >= base && av < base + 18) { part = p; return av - base; } } return -1; }   // tools/list_balance SKILL_AV
    // part 0 = the skill, 1 = its Modifier, 2 = its PowerModifier. reads = the readers his perks hold.
    [[nodiscard]] inline Fate FateOf(const GearWorld& G, const GearEffect& e, const std::vector<int>& reads) {
        if (e.cond) return Fate::Unmodelled;                                                    // may be off now: the lab cannot tell
        if (e.arch != 0 && e.arch != 5 && e.arch != 34) return Fate::Unmodelled;                // not a plain change of a value
        if ((e.av >= 24 && e.av <= 29) || (e.av >= 155 && e.av <= 157) || (e.av >= 39 && e.av <= 44)) return Fate::Played;
        if (e.av == 32 || e.av == 45) return Fate::NoFight;                                     // carry weight, disease resistance
        int part = 0; const int s = SkillOf(e.av, part); if (s < 0) return Fate::Unmodelled;
        if (!GJ::IsFightSkill(s) && !GJ::IsSchool(s)) return Fate::NoFight;
        if (part == 0) return Fate::Played;
        bool any = false; for (int i : reads) { const GearReader& r = G.readers[static_cast<std::size_t>(i)]; if (r.av != e.av) continue; any = true; if (EpPlayed(r.ep) && !r.partial) return Fate::Played; }
        return any ? Fate::Unmodelled : Fate::Dead;
    }
    [[nodiscard]] inline std::string EffectName(const GearEffect& e) {
        int part = 0; const int s = SkillOf(e.av, part); char b[64];
        static constexpr const char* kPart[3] = { "", " modifier", " power modifier" };
        static constexpr const char* kSkill[GJ::kSkills] = { "one-handed", "two-handed", "archery", "block", "smithing", "heavy armor", "light armor", "pickpocket", "lockpicking", "sneak", "alchemy", "speech", "alteration", "conjuration", "destruction", "illusion", "restoration", "enchanting" };
        if (s >= 0) std::snprintf(b, sizeof b, "%s%s%s", kSkill[s], kPart[part], e.cond ? " (conditioned)" : "");
        else std::snprintf(b, sizeof b, "value %d%s%s", e.av, e.arch != 0 && e.arch != 5 && e.arch != 34 ? (" archetype " + std::to_string(e.arch)).c_str() : "", e.cond ? " (conditioned)" : "");
        return b;
    }

    // ── the sum of what a body wears ──
    struct GearSum { float pool[3] = {}, rate[3] = {}, rateMult[3] = {}, skill[18] = {}, resist[5] = {}, ar = 0; std::map<int, float> mod; bool any = false; };   // resist: poison, fire, shock, frost, magic (values 40 to 44). mod: Modifier values by number
    inline void Sum(const GearWorld& G, const std::vector<GearEffect>& fx, const std::vector<int>& reads, GearSum& o) {
        for (const GearEffect& e : fx) {
            if (FateOf(G, e, reads) != Fate::Played || e.mag == 0.0f) continue;
            o.any = true; int part = 0; const int s = SkillOf(e.av, part);
            if (e.av >= 24 && e.av <= 26) o.pool[e.av - 24] += e.mag; else if (e.av >= 27 && e.av <= 29) o.rate[e.av - 27] += e.mag;
            else if (e.av >= 155 && e.av <= 157) o.rateMult[e.av - 155] += e.mag / 100.0f;
            else if (e.av == 39) o.ar += e.mag; else if (e.av >= 40 && e.av <= 44) o.resist[e.av - 40] += e.mag;
            else if (part == 0) o.skill[s] += e.mag; else o.mod[e.av] += e.mag;
        }
    }
    // What his perks make of his Modifier values at one entry point for one skill or school (1 = nothing).
    [[nodiscard]] inline float ReadBy(const GearWorld& G, const std::vector<int>& reads, const GearSum& o, int ep, int on) {
        float m = 1.0f;
        for (int i : reads) { const GearReader& r = G.readers[static_cast<std::size_t>(i)]; if (r.ep != ep || r.partial || (r.on >= 0 && r.on != on)) continue;
            const auto v = o.mod.find(r.av); if (v == o.mod.end() || v->second < r.lo || v->second >= r.hi) continue;
            m *= std::max(0.0f, r.flat ? r.times : 1.0f + v->second * r.per); }
        return m;
    }
    // A spell as the wearer casts it: the lab's cost and the magnitudes. The engine's price is its owner's to work out (a follower's in Dress, a foe's in his spellPerk).
    inline void WearSpell(SimSpell& s, float power, float lasts) {
        if (power != 1.0f) { s.dmg *= power; s.dot *= power; s.heal *= power; s.hot *= power; s.mpDmg *= power; s.spDmg *= power; if (s.ctrlMaxLevel < 1e8f) s.ctrlMaxLevel *= power; }
        if (lasts != 1.0f) { s.buffDur *= lasts; s.summonDur *= lasts; s.areaDur *= lasts; }
    }
    // The body's own numbers. Armor from the pieces themselves is the caller's.
    inline void Wear(const GearWorld& G, const std::vector<int>& reads, const GearSum& o, ActorSpec& a) {
        a.hp = std::max(1.0f, a.hp + o.pool[0]); a.mp = std::max(0.0f, a.mp + o.pool[1]); a.sp = std::max(0.0f, a.sp + o.pool[2]);
        a.hpR += o.rate[0]; a.mpR += o.rate[1]; a.spR += o.rate[2]; for (std::size_t i = 0; i < 3; ++i) a.rateMult[i] += o.rateMult[i];
        for (std::size_t i = 0; i < 18; ++i) a.skill[i] = std::max(0.0f, a.skill[i] + o.skill[i]);
        a.rPoison += o.resist[0]; a.rFire += o.resist[1]; a.rShock += o.resist[2]; a.rFrost += o.resist[3]; a.rMagic += o.resist[4];
        a.ar = std::max(0.0f, a.ar + o.ar);
        if (a.melee.Has()) a.melee.dmg *= ReadBy(G, reads, o, kEpAttackDamage, a.melee.skill);
        if (a.ranged.Has()) { const float m = ReadBy(G, reads, o, kEpAttackDamage, a.ranged.skill); a.ranged.dmg *= m; a.ammoDmg *= m; }
    }

    // ── reading the file ──
    [[nodiscard]] inline GJ::EffectKind KindOf(const std::string& k) {
        static const std::map<std::string, GJ::EffectKind> m = { { "Health", GJ::EffectKind::Health }, { "Stamina", GJ::EffectKind::Stamina }, { "Magicka", GJ::EffectKind::Magicka }, { "HealRate", GJ::EffectKind::HealRate }, { "StaminaRate", GJ::EffectKind::StaminaRate },
            { "MagickaRate", GJ::EffectKind::MagickaRate }, { "HealRateMult", GJ::EffectKind::HealRateMult }, { "StaminaRateMult", GJ::EffectKind::StaminaRateMult }, { "MagickaRateMult", GJ::EffectKind::MagickaRateMult }, { "SchoolCost", GJ::EffectKind::SchoolCost },
            { "SchoolPower", GJ::EffectKind::SchoolPower }, { "SkillFortify", GJ::EffectKind::SkillFortify }, { "ResistFire", GJ::EffectKind::ResistFire }, { "ResistFrost", GJ::EffectKind::ResistFrost }, { "ResistShock", GJ::EffectKind::ResistShock },
            { "ResistMagic", GJ::EffectKind::ResistMagic }, { "ResistPoison", GJ::EffectKind::ResistPoison }, { "ResistDisease", GJ::EffectKind::ResistDisease }, { "ArmorRating", GJ::EffectKind::ArmorRating }, { "CarryWeight", GJ::EffectKind::CarryWeight }, { "Other", GJ::EffectKind::Other } };
        const auto i = m.find(k); return i == m.end() ? GJ::EffectKind::kCount : i->second;   // kCount: the judge refuses the piece and says so
    }
    inline constexpr int kGearSchema = 2;   // tools/list_balance/compile_world.py GEAR_SCHEMA
    // The gear file beside <list>.sim.json into Data::gear, and the foes dressed. Nothing with gear off, or in the built-in world (it has no gear data). strength = Setup.h
    // PowerOf, for the bands. false: it cannot be played as asked, said on stderr: never a quiet stand-in.
    template <class Strength> bool LoadGear(Data& D, const std::string& simPath, const std::string& gearPath, const Strength& strength) {
        const bool swap = !g_gearSwaps.empty();
        if (!g_gear) { if (swap || g_gearOffer.on || g_gearFittedGiven || !gearPath.empty()) { std::fprintf(stderr, "--gear-swap, --gear-offer, --gear-set and --gear-file need --ship-set gear=on\n"); return false; } return true; }
        if (g_gearJudge == 1 && !g_gearFittedGiven) { std::fprintf(stderr, "gearJudge=fitted: there is no fitted table to read yet (gear.txt comes with EQ-5). Give one: --gear-set <row>=<v>,...\n"); return false; }
        if (g_gearJudge == 0 && g_gearFittedGiven) { std::fprintf(stderr, "--gear-set gives the table of gearJudge=fitted, this run dresses by the shipped one\n"); return false; }
        if (g_gearJudge == 1 && GJ::WhyInvalid(g_gearFitted) != GJ::TableFault::None) { std::fprintf(stderr, "--gear-set: %s\n", GJ::WhyInvalid(g_gearFitted) == GJ::TableFault::NoMargin ? "swapMargin must be above 0 in a table with fromWearer=1" : "a reference value of the table is not above 0"); return false; }
        if (simPath.empty() && gearPath.empty()) { if (swap || g_gearOffer.on) { std::fprintf(stderr, "--gear-swap, --gear-offer: the built-in world has no gear\n"); return false; } return true; }
        std::string p = gearPath; if (p.empty()) { p = simPath; const std::string tail = ".sim.json";
            if (p.size() < tail.size() || p.compare(p.size() - tail.size(), tail.size(), tail) != 0) { std::fprintf(stderr, "gear=on: %s is not a <list>.sim.json, so its gear file is not known. Give it: --gear-file <list>.gear.json\n", p.c_str()); return false; }
            p.replace(p.size() - tail.size(), tail.size(), ".gear.json"); }
        std::ifstream f(p); if (!f) { std::fprintf(stderr, "gear=on: cannot open %s. Run extract_world.py and compile_world.py for this list, or play --ship legacy\n", p.c_str()); return false; }
        std::stringstream ss; ss << f.rdbuf(); const std::string txt = ss.str(); JP jp{ txt }; const J root = jp.val();
        if (root["schema"].num(0) < kGearSchema) { std::fprintf(stderr, "gear=on: %s has schema %d, this simulator reads %d (what the foes wear, which perks read an effect). Run compile_world.py for this list again\n", p.c_str(), static_cast<int>(root["schema"].num(0)), kGearSchema); return false; }
        auto W = std::make_shared<GearWorld>(); GearWorld& G = *W; const auto sl = p.find_last_of('/'); G.file = sl == std::string::npos ? p : p.substr(sl + 1);
        for (const J& r : root["readers"].a) { GearReader q; q.av = static_cast<int>(r["av"].num(-1)); q.ep = static_cast<int>(r["ep"].num(-1)); q.on = static_cast<int>(r["on"].num(-1)); q.partial = r["partial"].yes();
            q.flat = r["times"].has(); q.times = static_cast<float>(r["times"].num(1)); q.per = static_cast<float>(r["per"].num()); q.lo = static_cast<float>(r["lo"].num(-1e9)); q.hi = static_cast<float>(r["hi"].num(1e9)); G.readers.push_back(q); }
        auto reads = [&](const J& a, std::vector<int>& o) { for (const J& x : a.a) { const int i = static_cast<int>(x.num(-1)); if (i < 0 || static_cast<std::size_t>(i) >= G.readers.size()) return false; o.push_back(i); } return true; };
        if (!reads(root["followerReads"], G.followerReads)) { std::fprintf(stderr, "gear=on: %s names a perk reader it does not hold\n", p.c_str()); return false; }
        const J& avs = root["av"];
        auto effect = [&](const J& x) { GearEffect e; e.id = x["id"].s; const J& v = avs[e.id.c_str()]; e.arch = static_cast<int>(v[0].num(-1)); e.av = static_cast<int>(v[1].num(-1)); e.av2 = static_cast<int>(v[2].num(-1)); e.mag = static_cast<float>(x["mag"].num()); e.cond = static_cast<int>(x["cond"].num()); return e; };
        auto note = [&](const GearEffect& e, const std::vector<int>& rd, bool foe) { const Fate w = FateOf(G, e, rd); const std::string n = EffectName(e) + (foe ? " (worn by foes)" : "");
            if (w == Fate::Unmodelled) ++G.unmodelled[n]; else if (w == Fate::Dead) ++G.dead[n]; else if (w == Fate::NoFight) ++G.noFight[n];
            if (e.arch == 5 && e.av2 >= 0 && w == Fate::Played) ++G.unmodelled["the second value (" + std::to_string(e.av2) + ") of an effect with two" + (foe ? " (worn by foes)" : "")]; };
        const auto& slots = root["slots"].a; if (slots.size() != GJ::kSlots) { std::fprintf(stderr, "gear=on: %s holds %zu slots, not %d\n", p.c_str(), slots.size(), static_cast<int>(GJ::kSlots)); return false; }
        for (int s = 0; s < GJ::kSlots; ++s) for (const J& r : slots[static_cast<std::size_t>(s)].a) {
            GearPiece q; q.id = r["id"].s; q.level = static_cast<int>(r["level"].num(1)); q.listLevel = static_cast<int>(r["listLevel"].num(1));
            std::uint32_t h = 2166136261u; for (const char c : q.id) h = (h ^ static_cast<unsigned char>(c)) * 16777619u;   // any stable number: it only breaks ties
            q.f.id = h; q.f.slots = static_cast<std::uint32_t>(r["slots"].num()); q.f.slot = static_cast<std::uint8_t>(s); q.f.type = static_cast<GJ::ArmorType>(std::clamp(static_cast<int>(r["type"].num(2)), 0, 2));
            q.f.rating = static_cast<float>(r["rating"].num()); q.f.weight = static_cast<float>(r["weight"].num()); q.f.value = static_cast<std::int32_t>(r["value"].num());
            q.f.gemHost = false;   // whether this player's game has gem sockets is not in the world's data, and a gem is not modelled
            for (const J& x : r["fx"].a) { const GearEffect e = effect(x); q.fx.push_back(e); GJ::EffectFact ef; ef.magnitude = e.mag; ef.kind = KindOf(x["kind"].s); ef.cond = static_cast<std::uint8_t>(std::min(e.cond, 255));
                const int av = static_cast<int>(x["school"].has() ? x["school"].num() : x["skill"].num(-1)); ef.skill = av >= GJ::kFirstSkillAv && av < GJ::kFirstSkillAv + GJ::kSkills ? static_cast<std::uint8_t>(av - GJ::kFirstSkillAv) : static_cast<std::uint8_t>(GJ::kNoSkill);
                q.f.fx.Push(ef); note(e, G.followerReads, false); }
            G.slot[s].push_back(std::move(q)); }
        const auto known = [&](const char* sw, const std::string& id, int s) { if (id.empty() || G.Find(id, s)) return true; std::fprintf(stderr, "%s: %s has no piece %s for the slot %s\n", sw, G.file.c_str(), id.c_str(), SlotName(s)); return false; };
        std::uint32_t taken = 0;
        for (const GearSwap& w : g_gearSwaps) { if (!known("--gear-swap", w.id, w.slot)) return false; if (w.id.empty()) continue;
            const std::uint32_t parts = GJ::PartsOf(G.Find(w.id, w.slot)->f.slots); if (taken & parts) { std::fprintf(stderr, "--gear-swap: %s covers a body part of another piece named with it\n", w.id.c_str()); return false; } taken |= parts; }
        for (int s = 0; s < GJ::kSlots; ++s) for (const std::string& id : g_gearOffer.ids[s]) if (!known("--gear-offer", id, s)) return false;
        // the foes. A row names its spec: a file that belongs to another world file is refused, not half applied
        if (static_cast<std::size_t>(root["specs"].num(-1)) != D.specs.size()) { std::fprintf(stderr, "gear=on: %s was compiled beside another world file (%d specs, this one has %zu)\n", p.c_str(), static_cast<int>(root["specs"].num(-1)), D.specs.size()); return false; }
        auto dress = [&](const char* key, std::vector<ActorSpec>& to, int& n, bool keep) {
            for (const J& r : root[key].a) { const std::size_t i = static_cast<std::size_t>(r["spec"].num(-1)); if (i >= to.size() || to[i].name != r["name"].s || to[i].level != static_cast<int>(r["level"].num())) { std::fprintf(stderr, "gear=on: %s: the row of %s does not fit the world file\n", p.c_str(), r["name"].s.c_str()); return false; }
                std::vector<int> rd; if (!reads(r["reads"], rd)) return false; std::vector<GearEffect> fx; for (const J& x : r["fx"].a) { fx.push_back(effect(x)); note(fx.back(), rd, true); }
                GearSum o; Sum(G, fx, rd, o); if (!o.any) continue;
                ActorSpec& a = to[i]; if (keep) G.bare[static_cast<int>(i)] = a; const auto p0 = strength(D, a); Wear(G, rd, o, a); ++n;
                for (std::size_t k = 0; k < a.spells.size(); ++k) { SimSpell s = D.foeSpells[static_cast<std::size_t>(a.spells[k])]; const int sc = s.EngSchool(); const float c = ReadBy(G, rd, o, kEpSpellCost, sc), m = ReadBy(G, rd, o, kEpSpellMagnitude, sc), l = ReadBy(G, rd, o, kEpSpellDuration, sc);
                    if (c == 1.0f && m == 1.0f && l == 1.0f) continue;   // his own copy of the spell: the others who know it cast it as before
                    WearSpell(s, m, l); s.e.cost *= c; if (a.spellPerk.size() < a.spells.size()) a.spellPerk.resize(a.spells.size(), 1.0f); a.spellPerk[k] *= c; a.spells[k] = static_cast<int>(D.foeSpells.size()); D.foeSpells.push_back(std::move(s)); }
                const auto p1 = strength(D, a); a.strHp = static_cast<double>(p0.hpEff) / static_cast<double>(p1.hpEff); a.strDps = static_cast<double>(p0.dps) / static_cast<double>(p1.dps); }
            return true; };
        if (!dress("worn", D.specs, G.foes, true) || !dress("summonWorn", D.summonSpecs, G.summons, false)) return false;
        D.gear = W; return true;
    }

    // ── the follower ──
    // The attribute split. The game (native/progression/Hms.cpp RecomputeHMS): what a level gives, at the PLAYER's rate (the NPC's extra health a level is withheld), is shared
    // over the pools that are below their share of the new total, by how far below; a pool is never lowered. Mirrored for the levels after he joined.
    // Not mirrored: the pull towards an off-class pool he really uses (fHmsSkewMax: 0 to 3% on the field lines) and the cap at the player's total (it does not bind from here).
    inline void SplitHms(const Data& D, const FollowerBuild& fb, Cls fam, float (&pool)[3]) {
        const Rules& r = D.rules; const int level = fb.spec.level; if (level <= g_joinLevel || !(r.hmsPerLevel > 0.0f)) return;
        const MFO::ProgAllocator::BaseHmsRow& row = MFO::ProgAllocator::kBaseHmsByClass[static_cast<int>(fam)]; const float sum = row.w[0] + row.w[1] + row.w[2];
        for (int p = 0; p < 3; ++p) pool[p] = fb.base[p] + static_cast<float>(g_joinLevel - 1) * fb.perLevel[p];
        for (int lv = g_joinLevel; lv < level; ++lv) {
            const float budget = r.hmsPerLevel; float total = budget, short_[3], S = 0.0f; for (float x : pool) total += x;
            for (int p = 0; p < 3; ++p) { short_[p] = std::max(0.0f, row.w[p] / sum * total - pool[p]); S += short_[p]; }
            for (int p = 0; p < 3; ++p) pool[p] += S > 1e-4f ? budget * (short_[p] / S) : budget * row.w[p] / sum;
        }
    }

    struct Dressed { std::vector<std::string> offers[GJ::kSlots]; std::string worn[GJ::kSlots]; float plain[GJ::kSlots] = {}; GearSum sum; GJ::WearerFacts w; GJ::Refusal why = GJ::Refusal::None; int refused = 0; };   // for the report. worn: "" empty, "kit" his plain piece (its rating in plain), else the id

    // Everything the judge asks about him, off his BARE build (trap T6). TO CHANGE WHAT HE KNOWS OF HIMSELF: here.
    [[nodiscard]] inline GJ::WearerFacts FactsOf(const Data& D, const FollowerBuild& fb, Cls fam, const KitChoice& kc, bool casts) {
        const GearWorld& G = *D.gear; const Rules& r = D.rules; const ActorSpec& a = fb.spec; GJ::WearerFacts w;
        w.wearsClothing = !kc.heavy && !kc.light;
        float use[5] = {}, all = 0, price = 0;
        if (casts) for (const SimSpell& s : fb.spells) { if (s.e.source != SpellSource::Spell || s.e.drop != Prune::Drop::Keep) continue;
            const float n = s.e.nature == Prune::Nature::Offense ? kDress.offence : 1.0f, c = LabCosts() || s.price < 0.0f ? s.e.cost : s.price; all += n; price += n * c; if (const int sc = s.EngSchool() - 18; sc >= 0 && sc < 5) use[sc] += n; }
        w.caster = all > 0.0f;
        for (std::size_t i = 0; i < 18; ++i) w.skill[i] = a.skill[i] / 100.0f;
        const auto perk = [&](int av) { return PerkBest(D.pArmor, std::to_string(av), a.Skill(av)); };
        const bool heavy = a.Skill(kAvHeavy) > a.Skill(kAvLight); const float ph = perk(kAvHeavy), pl = perk(kAvLight);   // Gear.cpp ArmorPrefFor: the class of his higher skill, then the side his perks lean to. perkArmorWeight ships 0
        (heavy ? w.heavyBias : w.lightBias) *= kDress.classBias; if (ph > pl) w.heavyBias *= kDress.perkBias; else if (pl > ph) w.lightBias *= kDress.perkBias;
        w.health = a.hp; w.magicka = a.mp; w.stamina = a.sp; w.healthFight = r.combatHp; w.magickaFight = r.combatMp; w.staminaFight = r.combatSp;
        w.healthBack = a.hp * a.hpR / 100.0f * w.healthFight; w.magickaBack = a.mp * a.mpR / 100.0f * w.magickaFight; w.staminaBack = a.sp * a.spR / 100.0f * w.staminaFight;
        w.spellPrice = all > 0.0f ? price / all : 0.0f;
        const float share = all > 0.0f ? (fam == Cls::Mage ? kDress.castsMage : kDress.castsOther) / all : 0.0f;
        w.costPerks = w.powerPerks = 0; w.usesSkill = 0;
        for (std::size_t i = 0; i < 5; ++i) { w.schoolShare[i] = use[i] * share; if (use[i] > 0.0f) w.usesSkill |= 1u << (GJ::kFirstSchool + i); }
        for (int i : G.followerReads) { const GearReader& q = G.readers[static_cast<std::size_t>(i)]; if (q.partial || q.on < 18 || q.on > 22) continue; const std::uint8_t bit = static_cast<std::uint8_t>(1u << (q.on - 18));
            if (q.ep == kEpSpellCost) w.costPerks |= bit; if (q.ep == kEpSpellMagnitude || q.ep == kEpSpellDuration) w.powerPerks |= bit; }
        if (a.melee.Has()) { w.usesSkill |= 1u << (a.melee.skill - 6); w.usesSkill |= 1u << GJ::kBlock; } if (a.ranged.Has()) w.usesSkill |= 1u << (a.ranged.skill - 6);
        if (kc.heavy) w.usesSkill |= 1u << GJ::kHeavyArmor; if (kc.light) w.usesSkill |= 1u << GJ::kLightArmor;
        // What the list's ceiling leaves the whole outfit, in the judge's points (base rating x bias): the rating shown is base x his skill's factor
        w.armorPct = r.armorScale; const int av = kc.heavy ? kAvHeavy : kAvLight; const float shown = (r.armorSkillLo + (r.armorSkillHi - r.armorSkillLo) * a.Skill(av) / 100.0f) * perk(av);
        w.armorRoom = w.wearsClothing || !(r.armorScale > 0.0f) || !(shown > 0.0f) ? 0.0f : std::max(0.0f, (r.armorMax - static_cast<float>(a.shield ? 5 : 4) * r.armorBasePiece * 100.0f) / r.armorScale / shown) * (kc.heavy ? w.heavyBias : w.lightBias);
        return w;
    }

    inline constexpr std::uint32_t kSlotBits[GJ::kSlots] = { 0x2, 0x4, 0x8, 0x80, 0x40, 0x20, 0x200 };   // the biped slots of his plain kit
    // WHAT HE CHOOSES FROM: his plain kit (worn), then the offer. of: null = his plain kit. -> how many of them are his kit.
    inline std::size_t CandidatesOf(const Data& D, const FollowerBuild& fb, const KitChoice& kc, const GJ::WearerFacts& w, std::uint64_t key, int who, bool named, std::vector<GJ::PieceFacts>& cand, std::vector<const GearPiece*>& of, Dressed* out) {
        const GearWorld& G = *D.gear; const ActorSpec& a = fb.spec; const bool cloth = !kc.heavy && !kc.light;
        if (!cloth && !named) {   // the plain pieces he was built with (Load.h BuildFollower), worn
            const std::string ty = kc.heavy ? "heavy" : "light";
            for (int s : { GJ::kBody, GJ::kHead, GJ::kHands, GJ::kFeet, GJ::kShield }) { if (s == GJ::kShield && !a.shield) continue; const auto i = D.armor.find(ty + "_" + SlotName(s)); if (i == D.armor.end() || i->second.empty()) continue;
                GJ::PieceFacts p; p.slot = static_cast<std::uint8_t>(s); p.slots = kSlotBits[s]; p.type = kc.heavy ? GJ::ArmorType::Heavy : GJ::ArmorType::Light; p.worn = true; p.rating = LadderAt(i->second, a.level); cand.push_back(p); of.push_back(nullptr); }
        }
        const std::size_t kit = cand.size(); const bool exact = who == 1 && g_gearOffer.on;
        for (int s = 0; s < GJ::kSlots; ++s) {   // THE OFFER: of the pieces at or below his level that he could wear, the g_gearK a hash ranks lowest. A larger K only adds pieces
            const bool jewel = s == GJ::kRing || s == GJ::kAmulet; if ((named && !jewel) || (s == GJ::kShield && !a.shield)) continue;
            std::vector<std::pair<std::uint64_t, const GearPiece*>> can; const std::vector<std::string>& only = g_gearOffer.ids[s];
            for (const GearPiece& p : G.slot[s]) { if (p.level > a.level || (exact && std::find(only.begin(), only.end(), p.id) == only.end())) continue;
                if (!jewel && (cloth ? p.f.rating > 0.0f : !(p.f.rating > 0.0f) || p.f.type != (kc.heavy ? GJ::ArmorType::Heavy : GJ::ArmorType::Light))) continue;   // MODEL: his armor type is his class card's
                if (jewel && !GJ::Eligible(p.f, w)) continue;
                can.emplace_back(GearMix(key ^ GearMix((static_cast<std::uint64_t>(s) << 32) | p.f.id)), &p); }
            const std::size_t n = exact ? can.size() : std::min(can.size(), static_cast<std::size_t>(std::max(0, g_gearK))); std::partial_sort(can.begin(), can.begin() + static_cast<std::ptrdiff_t>(n), can.end(), [](const auto& x, const auto& y) { return x.first != y.first ? x.first < y.first : x.second->id < y.second->id; });
            for (std::size_t i = 0; i < n; ++i) { cand.push_back(can[i].second->f); of.push_back(can[i].second); if (out) out->offers[s].push_back(can[i].second->id); }
        }
        return kit;
    }

    // Dresses a bare follower. key = the fight's seed and his place in it: the same offers in every arm. who: his place, 0 the player, 1 the subject (--gear-swap acts on him), 2 .. the others.
    // THE TABLE UNDER TEST DRESSES THE SUBJECT ALONE (MFO-B1144, the owner 2026-12-23): his companions, the player and the followers alike, wear what one table that is the same in
    // every arm picks (the shipped one), so what two tables differ by is his clothes and never theirs. --gear-party same: the whole party by the subject's table.
    // named = his body is a record's (--named-follower): what armor that is made of is not known, so only a ring and an amulet are offered.
    inline void Dress(const Data& D, FollowerBuild& fb, Cls fam, const KitChoice& kc, bool casts, std::uint64_t key, int who, bool named, Dressed* out = nullptr) {
        const GearWorld& G = *D.gear; const Rules& r = D.rules; ActorSpec& a = fb.spec; const bool cloth = !kc.heavy && !kc.light;
        const GJ::WearerFacts w = FactsOf(D, fb, fam, kc, casts); const GJ::GearTuning t = g_gearJudge == 1 && (who == 1 || g_gearParty) ? g_gearFitted : GJ::GearTuning{};
        std::vector<GJ::PieceFacts> cand; std::vector<const GearPiece*> of; const std::size_t kit = CandidatesOf(D, fb, kc, w, key, who, named, cand, of, out);
        const GJ::Outfit o = GJ::PickOutfit({ cand.data(), static_cast<int>(cand.size()) }, w, t);
        if (out) { out->w = w; out->why = o.why; out->refused = o.refused; }
        const GearPiece* wear[GJ::kSlots] = {}; float plain[GJ::kSlots]; std::fill(std::begin(plain), std::end(plain), 0.0f);
        const bool none = o.why == GJ::Refusal::TooManyShapes;   // no outfit was chosen: he keeps what he wears
        for (int s = 0; s < GJ::kSlots; ++s) { const int i = o.pick[s]; if (!none && i >= 0) { wear[s] = of[static_cast<std::size_t>(i)]; if (!wear[s]) plain[s] = cand[static_cast<std::size_t>(i)].rating; } }
        if (none) for (std::size_t i = 0; i < kit; ++i) plain[cand[i].slot] = cand[i].rating;
        bool changed = false;
        if (who == 1) for (const GearSwap& sw : g_gearSwaps) { const int s = sw.slot; changed = true; wear[s] = sw.id.empty() ? nullptr : G.Find(sw.id, s); plain[s] = 0.0f;
            if (wear[s]) for (int q = 0; q < GJ::kSlots; ++q) { if (q == s) continue; const std::uint32_t parts = wear[q] ? wear[q]->f.slots : plain[q] > 0.0f ? kSlotBits[q] : 0u; if (GJ::PartsOf(parts) & GJ::PartsOf(wear[s]->f.slots)) { wear[q] = nullptr; plain[q] = 0.0f; } } }   // it covers that part too
        for (const GearPiece* p : wear) changed |= p != nullptr;
        if (out) for (int s = 0; s < GJ::kSlots; ++s) out->plain[s] = wear[s] ? 0.0f : plain[s], out->worn[s] = wear[s] ? wear[s]->id : plain[s] > 0.0f ? "kit" : "";
        if (!changed) return;   // his plain kit and nothing else: the build of before, to the bit
        GearSum sum; for (const GearPiece* p : wear) if (p) Sum(G, p->fx, G.followerReads, sum);
        // Armor: each piece's base rating x his skill in its type (a fortified skill counts) x the perk his own skill reaches; an effect on the rating comes on top
        if (!cloth && !named) {
            float base[3] = {}; int n = 0; for (int s : { GJ::kBody, GJ::kHead, GJ::kHands, GJ::kFeet, GJ::kShield, GJ::kRing, GJ::kAmulet }) { const float x = wear[s] ? wear[s]->f.rating : plain[s]; if (!(x > 0.0f)) continue; base[wear[s] ? static_cast<int>(wear[s]->f.type) : kc.heavy ? 1 : 0] += x; n += s != GJ::kRing && s != GJ::kAmulet; }
            const auto shown = [&](int av) { return (r.armorSkillLo + (r.armorSkillHi - r.armorSkillLo) * std::min(100.0f, a.Skill(av) + sum.skill[av - 6]) / 100.0f) * PerkBest(D.pArmor, std::to_string(av), a.Skill(av)); };
            a.ar = base[0] * shown(kAvLight) + base[1] * shown(kAvHeavy) + base[2] * r.armorSkillLo; a.pieces = n; a.shield = a.shield && (wear[GJ::kShield] || plain[GJ::kShield] > 0.0f);
        } else for (const GearPiece* p : wear) if (p && p->f.rating > 0.0f) a.ar += p->f.rating * r.armorSkillLo;
        Wear(G, G.followerReads, sum, a);
        for (std::size_t i = 0; i < fb.spells.size(); ++i) { SimSpell& s = fb.spells[i]; if (s.e.source != SpellSource::Spell) continue;   // a staff's and a scroll's are not his skill's
            const int sc = s.EngSchool(); const float c = ReadBy(G, G.followerReads, sum, kEpSpellCost, sc), m = ReadBy(G, G.followerReads, sum, kEpSpellMagnitude, sc), l = ReadBy(G, G.followerReads, sum, kEpSpellDuration, sc);
            const bool skilled = (sc >= 18 && sc <= 22 && sum.skill[sc - 6] != 0.0f) || (s.school >= 18 && s.school <= 22 && sum.skill[s.school - 6] != 0.0f);
            if (c != 1.0f || skilled) { s.e.cost = s.cost0 * SkillCostMult(r, a.Skill(s.school)) * s.perkCost * c;   // Load.h costOf, with what he wears
                const Prices p = SpellPrices(r, s, a.Skill(g_costCurve == 1 ? sc : s.school), s.perkCost * c, s.e.cost, fb.player); s.costEngine = p.engine; s.price = p.charge; }
            WearSpell(s, m, l); fb.book.entries[i].cost = s.e.cost; }
        if (out) out->sum = sum;
    }

    // ── the command line and the run's header ──
    struct GearRowName { const char* name; float GJ::GearTuning::* at; };
#define SIM_GEAR_ROW(n) { #n, &GJ::GearTuning::n }
    inline constexpr GearRowName kGearRows[] = { SIM_GEAR_ROW(unitHealth), SIM_GEAR_ROW(unitStamina), SIM_GEAR_ROW(unitMagicka), SIM_GEAR_ROW(unitHealRate), SIM_GEAR_ROW(unitStaminaRate), SIM_GEAR_ROW(unitMagickaRate), SIM_GEAR_ROW(unitHealRateMult), SIM_GEAR_ROW(unitStaminaRateMult),
        SIM_GEAR_ROW(unitMagickaRateMult), SIM_GEAR_ROW(unitSchoolCost), SIM_GEAR_ROW(unitSchoolPower), SIM_GEAR_ROW(unitSkill), SIM_GEAR_ROW(unitOtherSkill), SIM_GEAR_ROW(unitResistElement), SIM_GEAR_ROW(unitResistMagic), SIM_GEAR_ROW(unitResistPoison), SIM_GEAR_ROW(unitResistDisease),
        SIM_GEAR_ROW(unitArmorRating), SIM_GEAR_ROW(unitCarry), SIM_GEAR_ROW(castingLead), SIM_GEAR_ROW(castNeedCap), SIM_GEAR_ROW(standingCap), SIM_GEAR_ROW(harmful), SIM_GEAR_ROW(conditioned), SIM_GEAR_ROW(emptyHostScore), SIM_GEAR_ROW(armorWeight), SIM_GEAR_ROW(weightPenalty),
        SIM_GEAR_ROW(swapMargin), SIM_GEAR_ROW(clothingByValue), SIM_GEAR_ROW(goldTie), SIM_GEAR_ROW(ratedEffects), SIM_GEAR_ROW(fromWearer), SIM_GEAR_ROW(wholeOutfit), SIM_GEAR_ROW(refPool), SIM_GEAR_ROW(refBack), SIM_GEAR_ROW(refFight), SIM_GEAR_ROW(refPrice), SIM_GEAR_ROW(refArmorPct) };
#undef SIM_GEAR_ROW
    static_assert(std::size(kGearRows) * sizeof(float) == sizeof(GJ::GearTuning), "a new GearTuning row needs its line in kGearRows");
    // --gear-set row=v[,row=v...] on top of the shipped table
    inline bool SetGearTable(const std::string& text) {
        std::size_t p = 0;
        while (p <= text.size()) { const std::size_t q = std::min(text.find(',', p), text.size()); const std::string tok = text.substr(p, q - p); const std::size_t eq = tok.find('='); char* end = nullptr; const float v = eq == std::string::npos ? 0.0f : std::strtof(tok.c_str() + eq + 1, &end);
            const GearRowName* row = nullptr; for (const GearRowName& r : kGearRows) if (tok.substr(0, eq) == r.name) row = &r;
            if (!row || !end || *end || end == tok.c_str() + eq + 1 || !std::isfinite(v)) { std::fprintf(stderr, "--gear-set %s: <row>=<v>. Rows:", tok.c_str()); for (const GearRowName& r : kGearRows) std::fprintf(stderr, " %s", r.name); std::fprintf(stderr, "\n"); return false; }
            g_gearFitted.*(row->at) = v; g_gearFittedGiven = true; p = q + 1; }
        return true;
    }
    [[nodiscard]] inline int SlotOf(const std::string& name) { for (int s = 0; s < GJ::kSlots; ++s) if (name == SlotName(s)) return s; return -1; }
    // <slot>=<value>[,<slot>=<value>...] (no piece id of a list holds a comma): each(slot, value) says whether it takes it
    template <class Each> bool SlotList(const char* sw, const char* what, const std::string& text, const Each& each) {
        std::size_t p = 0;
        while (p <= text.size()) { const std::size_t q = std::min(text.find(',', p), text.size()); const std::string tok = text.substr(p, q - p); const std::size_t eq = tok.find('='); const int s = SlotOf(tok.substr(0, eq)); const std::string v = eq == std::string::npos ? "" : tok.substr(eq + 1);
            if (s < 0 || v.empty() || !each(s, v)) { std::fprintf(stderr, "%s %s: <head|body|hands|feet|ring|amulet|shield>=<%s>, a slot once\n", sw, tok.c_str(), what); return false; }
            p = q + 1; }
        return true;
    }
    // --gear-swap <slot>=<piece id | none>[,...]
    inline bool SetGearSwap(const std::string& text) {
        return SlotList("--gear-swap", "piece id of the gear file | none", text, [](int s, const std::string& v) { for (const GearSwap& g : g_gearSwaps) if (g.slot == s) return false; g_gearSwaps.push_back({ s, v == "none" ? "" : v }); return true; });
    }
    // --gear-offer <slot>=<id>[|<id>...][,...]
    inline bool SetGearOffer(const std::string& text) {
        return SlotList("--gear-offer", "piece id[|piece id...]", text, [](int s, const std::string& v) { std::vector<std::string>& to = g_gearOffer.ids[s]; if (!to.empty()) return false; g_gearOffer.on = true;
            for (std::size_t p = 0; p <= v.size();) { const std::size_t q = std::min(v.find('|', p), v.size()); if (q > p) to.push_back(v.substr(p, q - p)); p = q + 1; } return !to.empty(); });
    }
    // For the run's label (Ship.h State::world): what of the clothes the ship switches do not say. "" with gear off.
    [[nodiscard]] inline std::string GearLabel(const Data& D) {
        if (!g_gear || !D.gear) return g_gear ? "gear=none(no gear data)" : "";
        std::string s = "gear=" + D.gear->file + ",k=" + std::to_string(g_gearK);
        if (g_gearJudge == 1) { const GJ::GearTuning d; s += ",table["; bool first = true; for (const GearRowName& r : kGearRows) if (g_gearFitted.*(r.at) != d.*(r.at)) { char b[64]; std::snprintf(b, sizeof b, "%s%s=%g", first ? "" : ";", r.name, static_cast<double>(g_gearFitted.*(r.at))); s += b; first = false; } s += g_gearParty ? "],party=same" : "]"; }
        for (const GearSwap& w : g_gearSwaps) s += std::string(",swap[") + SlotName(w.slot) + "=" + (w.id.empty() ? "none" : w.id) + "]";
        if (g_gearOffer.on) { s += ",offer["; for (int q = 0; q < GJ::kSlots; ++q) for (const std::string& id : g_gearOffer.ids[q]) s += std::string(s.back() == '[' ? "" : ";") + SlotName(q) + "=" + id; s += "]"; }
        if (!g_guardRefuse) s += ",refusal=off";
        if (g_joinLevel != 15) s += ",join=" + std::to_string(g_joinLevel);
        return s;
    }

}
