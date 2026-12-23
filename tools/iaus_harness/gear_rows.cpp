// tools/iaus_harness/gear_rows.cpp -- the gear judge (native/iaus/kernel/KGear.h, EQ-2). Host only.
//
// SHIPPED below is a COPY of the arithmetic the DLL runs today (logistics/EquipAuthority.cpp JewelryScore, ChooseJewelry, MageBestPerSlot, the rated
// slate and the declaration's accept order; TradeBridge.h ArmorScoreOf). The default table is held against it bit for bit, on random pieces and
// inventories. Every claim has its plant: a changed table, a wrong reader or a removed margin that must be SEEN. Until EQ-6 switches the game's
// consumers, a change of one of those functions needs the same change here.
// Alone: g++ -std=c++23 -O2 -DMFO_K_STD=1 -DGEAR_STANDALONE -I native tools/iaus_harness/gear_rows.cpp -o gear_rows && ./gear_rows
#include "iaus/kernel/KTuning.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <vector>

namespace {
    using namespace MFO::Iaus::Gear;
    int g_bad = 0;
    void Row(bool a_ok, const std::string& a_what) { std::printf("  %s %s\n", a_ok ? "ok  " : "FAIL", a_what.c_str()); if (!a_ok) ++g_bad; }
    bool Same(float a, float b) { return std::memcmp(&a, &b, sizeof a) == 0; }
    std::mt19937 g_rng(1222);
    int Roll(int a_n) { return static_cast<int>(g_rng() % static_cast<unsigned>(a_n)); }

    // ── the shipped judges ─────────────────────────────────────────────────────────────────────────────────────────────────────────
    namespace Shipped {
        enum AV { kNone = -1, kOneHanded = 6, kTwoHanded, kArchery, kBlock, kSmithing, kHeavyArmor, kLightArmor, kPickpocket, kLockpicking, kSneak, kAlchemy, kSpeech,
                  kAlteration, kConjuration, kDestruction, kIllusion, kRestoration, kEnchanting, kHealth = 24, kMagicka, kStamina, kHealRate, kMagickaRate, kStaminaRate, kSpeedMult,
                  kCarryWeight = 32, kDamageResist = 39, kPoisonResist, kResistFire, kResistShock, kResistFrost, kResistMagic, kResistDisease, kModifier = 96, kPowerModifier = 135,
                  kHealRateMult = 155, kMagickaRateMult, kStaminaRateMult };
        struct Effect { int av = kNone; float mag = 0.0f; bool detrimental = false; int conds = 0; };
        struct Actor { bool caster = false, mage = false; float base[18] = {}; float heavyBias = 1.0f, lightBias = 1.0f; };
        struct Item { std::uint32_t id = 0, slots = 0; int slot = 0, type = 2; float rating = 0.0f, weight = 0.0f; int value = 0; bool socketable = false, worn = false, enchanted = false; std::vector<Effect> ench; };

        int SkillLine(int av) { return av >= 6 && av < 24 ? av : av >= kModifier && av < kModifier + 18 ? av - kModifier + 6 : av >= kPowerModifier && av < kPowerModifier + 18 ? av - kPowerModifier + 6 : -1; }

        float JewelryScore(const Actor& a, const Item& it) {
            if (!it.enchanted) return it.socketable ? 0.05f : 0.0f;
            const auto standing = [&](int a_skill) { return std::clamp(a.base[a_skill - 6] / 100.0f, 0.0f, 1.5f); };
            float total = 0.0f;
            for (const auto& e : it.ench) {
                if (e.detrimental) continue;
                const float mag = e.mag;
                if (!(mag > 0.0f)) continue;
                if (const int school = SkillLine(e.av); school >= kAlteration && school <= kRestoration) {
                    if (a.caster) total += mag * standing(school);
                    continue;
                }
                float unit = 0.0f;
                float rel = 1.0f;
                switch (const int s = SkillLine(e.av); s >= 0 ? s : e.av) {
                case kOneHanded: case kTwoHanded: case kArchery: case kBlock: case kHeavyArmor: case kLightArmor: case kSneak: unit = 1.0f; rel = standing(s); break;
                case kHealth: case kStamina: unit = 0.5f; break;
                case kMagicka: unit = a.caster ? 0.5f : 0.0f; break;
                case kHealRate: case kStaminaRate: unit = 5.0f; break;
                case kMagickaRate: unit = a.caster ? 5.0f : 0.0f; break;
                case kHealRateMult: case kStaminaRateMult: unit = 1.0f; break;
                case kMagickaRateMult: unit = a.caster ? 1.0f : 0.0f; break;
                case kResistFire: case kResistFrost: case kResistShock: case kResistMagic: unit = 1.0f; break;
                case kPoisonResist: case kResistDisease: unit = 0.3f; break;
                case kDamageResist: unit = 0.3f; break;
                case kCarryWeight: unit = 0.3f; break;
                default: break;
                }
                total += mag * unit * rel;
            }
            return total;
        }
        float ArmorScoreOf(float a_rating, int a_type, float a_heavyBias, float a_lightBias) {
            if (a_rating <= 0.0f) return 0.0f;
            switch (a_type) {
            case 1: return a_rating * a_heavyBias;
            case 0: return a_rating * a_lightBias;
            default: return a_rating;
            }
        }

        // The slate and the accept order, as indexes into the inventory.
        std::vector<int> Slate(const Actor& a, const std::vector<Item>& inv) {
            std::vector<int> slot(6, -1);
            const auto wornIn = [&](int s) { for (std::size_t i = 0; i < inv.size(); ++i) if (inv[i].worn && inv[i].slot == s) return static_cast<int>(i); return -1; };
            const int n = static_cast<int>(inv.size()); const auto gold = [](const Item& i) { return (std::max)(i.value, 0); };
            if (a.mage) {   // MageBestPerSlot: value, then the higher FormID
                for (int i = 0; i < n; ++i) {
                    const Item& it = inv[i];
                    if (it.rating > 0.0f || it.slot > 5) continue;
                    int& b = slot[it.slot];
                    if (b < 0 || gold(it) > gold(inv[b]) || (gold(it) == gold(inv[b]) && it.id > inv[b].id)) b = i;
                }
            } else {   // the rated slate, then its incumbents
                float bestScore[4] = {};
                for (int i = 0; i < n; ++i) {
                    const Item& it = inv[i];
                    if (it.slot > 3 || it.rating <= 0.0f) continue;
                    const float sc = ArmorScoreOf(it.rating, it.type, a.heavyBias, a.lightBias);
                    int& win = slot[it.slot];
                    if (win < 0 || sc > bestScore[it.slot] || (sc == bestScore[it.slot] && it.id > inv[win].id)) { win = i; bestScore[it.slot] = sc; }
                }
                for (int s = 0; s < 4; ++s) {
                    const int w = wornIn(s);
                    if (w < 0 || inv[w].rating <= 0.0f) continue;
                    if (ArmorScoreOf(inv[w].rating, inv[w].type, a.heavyBias, a.lightBias) >= (slot[s] >= 0 ? bestScore[s] : 0.0f)) slot[s] = w;
                }
            }
            for (const int s : { 4, 5 }) {   // ChooseJewelry
                const int worn = wornIn(s); int best = -1; float bestScore = 0.0f; bool bestIsWorn = false;
                for (int i = 0; i < n; ++i) {
                    const Item& it = inv[i];
                    if (it.slot != s || (a.mage && it.rating > 0.0f)) continue;
                    const float sc = JewelryScore(a, it);
                    if (!(sc > 0.0f)) continue;
                    const bool isWorn = i == worn;
                    if (best < 0 || sc > bestScore || (sc == bestScore && isWorn && !bestIsWorn) || (sc == bestScore && !bestIsWorn && it.id > inv[best].id)) { best = i; bestScore = sc; bestIsWorn = isWorn; }
                }
                if (a.mage && slot[s] >= 0) {   // the copy of the mage's form the game asks: the worn one, else the first
                    for (int i = 0; i < n; ++i) if (inv[i].id == inv[slot[s]].id && (worn < 0 || inv[worn].id != inv[i].id || i == worn)) { slot[s] = i; break; }
                }
                if (best < 0) continue;
                if (a.mage && slot[s] >= 0 && !(bestScore > JewelryScore(a, inv[slot[s]]))) continue;
                slot[s] = best;
            }
            const auto head = [](std::uint32_t m) { return (m & (0x1u | 0x2u | 0x1000u)) != 0; };
            std::vector<int> out(6, -1);
            for (const int s : { 1, 0, 2, 3, 4, 5 }) {
                if (slot[s] < 0) continue;
                bool ok = true;
                for (const int o : out) if (o >= 0 && ((inv[o].slots & inv[slot[s]].slots) || (head(inv[o].slots) && head(inv[slot[s]].slots)))) ok = false;
                if (ok) out[s] = slot[s];
            }
            return out;
        }
    }
    using Shipped::Item;

    // ── a reader: a record's effect -> EffectFact, as compile_world.py fortifies / effect_fact ──
    EffectFact Fact(const Shipped::Effect& a_e) {
        EffectFact f; f.magnitude = a_e.detrimental ? -a_e.mag : a_e.mag; f.cond = static_cast<std::uint8_t>(a_e.conds);
        if (const int s = Shipped::SkillLine(a_e.av); s >= 0) {
            f.skill = static_cast<std::uint8_t>(s - kFirstSkillAv);
            f.kind = a_e.av < 24 || !IsSchool(f.skill) ? EffectKind::SkillFortify : a_e.av >= Shipped::kPowerModifier ? EffectKind::SchoolPower : EffectKind::SchoolCost;
            return f;
        }
        switch (a_e.av) {
        case 24: f.kind = EffectKind::Health; break;            case 25: f.kind = EffectKind::Magicka; break;          case 26: f.kind = EffectKind::Stamina; break;
        case 27: f.kind = EffectKind::HealRate; break;          case 28: f.kind = EffectKind::MagickaRate; break;      case 29: f.kind = EffectKind::StaminaRate; break;
        case 32: f.kind = EffectKind::CarryWeight; break;       case 39: f.kind = EffectKind::ArmorRating; break;      case 40: f.kind = EffectKind::ResistPoison; break;
        case 41: f.kind = EffectKind::ResistFire; break;        case 42: f.kind = EffectKind::ResistShock; break;      case 43: f.kind = EffectKind::ResistFrost; break;
        case 44: f.kind = EffectKind::ResistMagic; break;       case 45: f.kind = EffectKind::ResistDisease; break;    case 155: f.kind = EffectKind::HealRateMult; break;
        case 156: f.kind = EffectKind::MagickaRateMult; break;  case 157: f.kind = EffectKind::StaminaRateMult; break; default: break;
        }
        return f;
    }
    PieceFacts Facts(const Item& a_i) {
        PieceFacts p; p.id = a_i.id; p.slots = a_i.slots; p.slot = static_cast<std::uint8_t>(a_i.slot); p.type = static_cast<ArmorType>(a_i.type); p.gemHost = a_i.socketable; p.worn = a_i.worn;
        p.rating = a_i.rating; p.weight = a_i.weight; p.value = a_i.value;
        for (const auto& e : a_i.ench) p.fx.Push(Fact(e));
        return p;
    }
    WearerFacts Wearer(const Shipped::Actor& a_a) {
        WearerFacts w; w.caster = a_a.caster; w.wearsClothing = a_a.mage; w.heavyBias = a_a.heavyBias; w.lightBias = a_a.lightBias;
        for (int i = 0; i < kSkills; ++i) w.skill[i] = a_a.base[i] / 100.0f;
        return w;
    }

    // ── random input ──
    const int kAvs[] = { 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 32, 39, 40, 41, 42, 43, 44, 45, 155, 156, 157,
                         96, 97, 98, 99, 101, 102, 105, 108, 109, 110, 111, 112, 113, 135, 136, 137, 138, 140, 141, 144, 147, 148, 149, 150, 151, 53 };
    const std::uint32_t kMasks[6][4] = { { 0x2, 0x1000, 0x1002, 0x3003 }, { 0x4, 0x4, 0x6, 0x1c }, { 0x8, 0x8, 0x18, 0x8 }, { 0x80, 0x80, 0x180, 0x80 }, { 0x40, 0x40, 0x40, 0x40 }, { 0x20, 0x20, 0x20, 0x20 } };
    Shipped::Actor RandomActor() {
        Shipped::Actor a; a.caster = Roll(2) == 0; a.mage = Roll(2) == 0;
        for (float& b : a.base) b = static_cast<float>(Roll(1800)) / 10.0f;   // past the 1.5 cap too
        a.heavyBias = 1.0f + static_cast<float>(Roll(4)) * 0.125f; a.lightBias = 1.0f + static_cast<float>(Roll(4)) * 0.2f;
        return a;
    }
    Item RandomItem(std::uint32_t a_id, bool a_coarse) {   // a_coarse: few different numbers, so ties are common
        Item it; it.id = a_id; it.slot = Roll(6); it.slots = kMasks[it.slot][Roll(4)]; it.socketable = Roll(3) == 0;
        it.rating = it.slot > 3 ? (Roll(8) ? 0.0f : 7.0f) : Roll(2) ? static_cast<float>(1 + Roll(a_coarse ? 3 : 900)) * (a_coarse ? 10.0f : 0.1f) : 0.0f;
        it.type = it.rating > 0.0f ? Roll(3) : 2; it.weight = static_cast<float>(Roll(200)) * 0.1f; it.value = a_coarse ? Roll(4) * 50 - 50 : Roll(4000) - 40;   // some below 0: MageApparelBuyKey reads those as 0
        const int n = a_coarse ? Roll(3) : Roll(14); it.enchanted = n > 0;
        for (int i = 0; i < n; ++i) {
            Shipped::Effect e; e.av = a_coarse ? (Roll(2) ? 24 : 25) : kAvs[Roll(static_cast<int>(std::size(kAvs)))]; e.mag = a_coarse ? 10.0f : static_cast<float>(Roll(10000)) / 97.0f;
            e.detrimental = !a_coarse && Roll(9) == 0; e.conds = Roll(6) == 0 ? 1 + Roll(3) : 0; it.ench.push_back(e);
        }
        return it;
    }
    std::vector<Item> RandomInventory() {
        std::vector<Item> v; const int n = Roll(16);
        for (int i = 0; i < n; ++i) {
            v.push_back(RandomItem(static_cast<std::uint32_t>(1 + ((i * 7919) % 101)), Roll(8) != 0));
            if (Item it = v.back(); it.slot > 3 && Roll(3) == 0) {   // another copy of the same ring, gemmed
                it.enchanted = true; it.ench.push_back({ 24, 10.0f * static_cast<float>(Roll(2)), false, 0 }); v.push_back(it);
            }
        }
        for (int s = 0; s < 6; ++s) {   // he wears at most one piece a slot
            std::vector<int> in; for (std::size_t i = 0; i < v.size(); ++i) if (v[i].slot == s) in.push_back(static_cast<int>(i));
            if (!in.empty() && Roll(2)) v[static_cast<std::size_t>(in[static_cast<std::size_t>(Roll(static_cast<int>(in.size())))])].worn = true;
        }
        return v;
    }
    float Worth(const PieceFacts& a_p, const WearerFacts& a_w, const GearTuning& a_t) { return PieceWorth(a_p, a_w, a_t).worth; }   // of a sound piece. The refused ones: NothingLost()
    Outfit Pick(const std::vector<PieceFacts>& a_v, const WearerFacts& a_w, const GearTuning& a_t) { return PickOutfit({ a_v.data(), static_cast<int>(a_v.size()) }, a_w, a_t); }

    // How often the kernel and the shipped judges disagree under a table.
    struct Misses { int worth = 0, pick = 0, pieces = 0, picks = 0; };
    Misses AgainstShipped(const GearTuning& a_t, int a_pieces, int a_inventories) {
        g_rng.seed(1222); Misses m;
        for (int i = 0; i < a_pieces; ++i) {
            const Shipped::Actor a = RandomActor(); const Item it = RandomItem(static_cast<std::uint32_t>(i + 1), false);
            const float want = it.slot > 3 ? Shipped::JewelryScore(a, it) : it.rating > 0.0f ? Shipped::ArmorScoreOf(it.rating, it.type, a.heavyBias, a.lightBias) : static_cast<float>((std::max)(it.value, 0));
            ++m.pieces; m.worth += !Same(Worth(Facts(it), Wearer(a), a_t), want);
        }
        for (int i = 0; i < a_inventories; ++i) {
            const Shipped::Actor a = RandomActor(); const std::vector<Item> inv = RandomInventory(); std::vector<PieceFacts> f; for (const Item& it : inv) f.push_back(Facts(it));
            const Outfit o = Pick(f, Wearer(a), a_t); const std::vector<int> want = Shipped::Slate(a, inv);
            ++m.picks; for (int s = 0; s < 6; ++s) if (o.pick[s] != want[static_cast<std::size_t>(s)]) { ++m.pick; break; }
        }
        return m;
    }

    // Every row of the table. The assert is what makes a new row without a test here fail the build.
    struct TableRow { const char* name; float GearTuning::*at; };
#define G(n) { #n, &GearTuning::n }
    const TableRow kRows[] = { G(unitHealth), G(unitStamina), G(unitMagicka), G(unitHealRate), G(unitStaminaRate), G(unitMagickaRate), G(unitHealRateMult), G(unitStaminaRateMult),
        G(unitMagickaRateMult), G(unitSchoolCost), G(unitSchoolPower), G(unitSkill), G(unitOtherSkill), G(unitResistElement), G(unitResistMagic), G(unitResistPoison), G(unitResistDisease),
        G(unitArmorRating), G(unitCarry), G(castingLead), G(castNeedCap), G(standingCap), G(harmful), G(conditioned), G(emptyHostScore), G(armorWeight), G(weightPenalty), G(swapMargin), G(clothingByValue), G(goldTie),
        G(ratedEffects), G(fromWearer), G(wholeOutfit), G(refPool), G(refBack), G(refFight), G(refPrice), G(refArmorPct) };
#undef G
    static_assert(std::size(kRows) * sizeof(float) == sizeof(GearTuning), "a new GearTuning row needs its line in kRows");

    GearTuning Useful() { GearTuning t; t.clothingByValue = 0.0f; t.goldTie = 1.0f; return t; }   // the owner's rule of 2026-12-22: most useful first, gold breaks ties

    PieceFacts Piece(std::uint32_t a_id, int a_slot, std::uint32_t a_slots, int a_value, std::initializer_list<EffectFact> a_fx = {}, float a_rating = 0.0f, bool a_worn = false) {
        PieceFacts p; p.id = a_id; p.slot = static_cast<std::uint8_t>(a_slot); p.slots = a_slots; p.value = a_value; p.rating = a_rating; p.worn = a_worn; p.type = a_rating > 0.0f ? ArmorType::Heavy : ArmorType::Clothing;
        for (const auto& e : a_fx) p.fx.Push(e);
        return p;
    }
    EffectFact Fx(EffectKind a_k, float a_m, int a_skill = kNoSkill, int a_cond = 0) { return { a_m, a_k, static_cast<std::uint8_t>(a_skill), static_cast<std::uint8_t>(a_cond) }; }
    WearerFacts Mage() { WearerFacts w; w.caster = w.wearsClothing = true; for (float& s : w.skill) s = 0.5f; return w; }

    void Casts(WearerFacts& a_w, float a_destruction, float a_illusion) {
        for (float& s : a_w.schoolShare) s = 0.0f;
        a_w.schoolShare[kDestruction - kFirstSchool] = a_destruction; a_w.schoolShare[kIllusion - kFirstSchool] = a_illusion;
    }

    void Defaults() {
        const Misses m = AgainstShipped(GearTuning{}, 2000, 6000);
        Row(m.worth == 0, "the default table is the shipped judge: " + std::to_string(m.pieces) + " random pieces, the same worth to the bit (" + std::to_string(m.worth) + " differ)");
        Row(m.pick == 0, "...and the shipped choice: " + std::to_string(m.picks) + " random inventories, the same piece in every slot (" + std::to_string(m.pick) + " differ)");
        std::string quiet;   // THE PLANT: one row moved at a time must be seen
        for (const TableRow& r : kRows) {
            if (!std::strncmp(r.name, "ref", 3) || !std::strcmp(r.name, "castNeedCap")) continue;   // read only with fromWearer = 1: Computed()
            GearTuning t; t.*(r.at) = t.*(r.at) > 0.0f ? t.*(r.at) * 0.5f : 1.0f;
            if (!std::strcmp(r.name, "clothingByValue")) t.clothingByValue = 0.0f;
            // standard rows of an effect or a piece show in the worth, the choosing ones in the pick. fromWearer needs a wearer with known facts: Computed()
            if (!std::strcmp(r.name, "fromWearer")) continue;
            const Misses p = AgainstShipped(t, 2000, 6000);
            const bool chooses = !std::strcmp(r.name, "swapMargin") || !std::strcmp(r.name, "goldTie") || !std::strcmp(r.name, "wholeOutfit");
            if (!(chooses ? p.pick > 0 : p.worth > 0)) quiet += std::string(" ") + r.name;
        }
        Row(quiet.empty(), "planted: every other row of the table moved alone is seen against the shipped judge" + (quiet.empty() ? "" : ", NOT seen:" + quiet));
    }

    void NothingLost() {
        // one piece with every field of <World>.gear.json the judge reads (not level, listLevel and the effect ids: MFO-B1131) at once and 13 effects, the most the lists read hold
        PieceFacts p = Piece(0x39d22, kBody, 0x4, 150, {}, 25.0f); p.type = ArmorType::Heavy; p.weight = 4.0f; p.gemHost = true;
        const EffectFact fx[13] = { Fx(EffectKind::SchoolCost, 25, kAlteration), Fx(EffectKind::SchoolCost, 25, kConjuration), Fx(EffectKind::SchoolCost, 25, kDestruction), Fx(EffectKind::SchoolCost, 25, kRestoration),
            Fx(EffectKind::SchoolPower, 25, kIllusion), Fx(EffectKind::MagickaRateMult, 250), Fx(EffectKind::Health, 25), Fx(EffectKind::CarryWeight, 35), Fx(EffectKind::Stamina, -25), Fx(EffectKind::Magicka, 200),
            Fx(EffectKind::ResistMagic, 25, kNoSkill, 3), Fx(EffectKind::SkillFortify, 12.5f, kEnchanting), Fx(EffectKind::Other, 100) };
        for (const auto& e : fx) p.fx.Push(e);
        bool same = p.fx.size() == 13 && !p.fx.overflow && WhyRefused(p) == Refusal::None;
        for (int i = 0; same && i < 13; ++i) same = p.fx[i].kind == fx[i].kind && Same(p.fx[i].magnitude, fx[i].magnitude) && p.fx[i].skill == fx[i].skill && p.fx[i].cond == fx[i].cond;
        Row(same, "13 effects on one piece are all held (kind, magnitude with its sign, school or skill, conditions)");
        GearTuning t = Useful(); t.ratedEffects = 1.0f; WearerFacts w = Mage(); w.wearsClothing = false;
        const float all = Worth(p, w, t); float seen = 0; int silent = 0;
        for (int i = 0; i < 13; ++i) { PieceFacts q = p; q.fx[i].magnitude = 0.0f; const float d = all - Worth(q, w, t); seen += d; silent += !(d > 0.0f); }
        Row(silent == 3 && std::fabs(seen + 25.0f - all) < 1e-3f, "...and each of them counts (but the harmful one, the unknown one and the craft skill)");

        PieceFacts full = Piece(1, kRing, 0x40, 10); for (int i = 0; i < kMaxEffects; ++i) full.fx.Push(Fx(EffectKind::Health, 1));
        PieceFacts over = full; over.id = 2; over.value = 9999; over.fx.Push(Fx(EffectKind::Health, 1000));
        const std::vector<PieceFacts> v{ over, full }; const Outfit o = Pick(v, WearerFacts{}, GearTuning{});
        Row(WhyRefused(full) == Refusal::None && Worth(full, WearerFacts{}, GearTuning{}) == 16.0f, "a piece at the limit of " + std::to_string(kMaxEffects) + " effects is judged in full");
        Row(WhyRefused(over) == Refusal::TooManyEffects && PieceWorth(over, WearerFacts{}, GearTuning{}).why == Refusal::TooManyEffects && o.pick[kRing] == 1 && o.refused == 1 && o.firstRefused == 0 && o.why == Refusal::TooManyEffects,
            "one effect more: the piece is refused with its reason and counted, not cut to what fits");
        const auto why = [](auto a_f) { PieceFacts q = Piece(1, kRing, 0x40, 10, { Fx(EffectKind::SchoolCost, 5, kIllusion) }); a_f(q); return WhyRefused(q); };
        const float nan = std::numeric_limits<float>::quiet_NaN();
        Row(why([](PieceFacts&) {}) == Refusal::None && why([](PieceFacts& q) { q.slot = kSlots; }) == Refusal::BadSlot && why([](PieceFacts& q) { q.slots = 0; }) == Refusal::BadSlot
            && why([](PieceFacts& q) { q.fx[0].skill = kBlock; }) == Refusal::BadEffect && why([](PieceFacts& q) { q.fx[0].skill = kNoSkill; }) == Refusal::BadEffect && why([](PieceFacts& q) { q.fx[0].kind = EffectKind::kCount; }) == Refusal::BadEffect
            && why([&](PieceFacts& q) { q.fx[0].magnitude = nan; }) == Refusal::BadNumber && why([&](PieceFacts& q) { q.rating = nan; }) == Refusal::BadNumber,
            "a piece without a slot, with a kind or school that does not exist, or a number that is none is refused with its reason");
    }

    // A piece nobody can judge must not look worthless: he keeps it.
    void Refused() {
        GearTuning own = Useful(); own.fromWearer = 1.0f; const WearerFacts w = Mage(); const GearTuning ships{};
        PieceFacts bad = Piece(1, kRing, 0x40, 5000, { Fx(EffectKind::Health, std::numeric_limits<float>::quiet_NaN()) }); PieceFacts drain = Piece(2, kRing, 0x40, 1, { Fx(EffectKind::Health, -90) });
        GearTuning harm = own; harm.harmful = 1.0f; const PieceFacts dull = Piece(3, kRing, 0x40, 1), fine = Piece(4, kRing, 0x40, 1, { Fx(EffectKind::Health, 30) });
        // a seller as EQ-6 will write one: of what he does not keep, the piece of the least worth goes first
        const std::vector<PieceFacts> bag{ fine, bad, drain, dull };
        const auto sold = [&](bool a_asks) { int first = -1; float least = 0.0f; for (std::size_t i = 0; i < bag.size(); ++i) { const PieceVerdict v = PieceWorth(bag[i], w, harm); const float x = v.Keep() ? -1.0e30f : v.worth;
            if ((a_asks && v.Keep()) || (first >= 0 && x >= least)) continue; first = static_cast<int>(i); least = x; } return first; };
        bool clear = true; for (const GearTuning& t : { ships, own, harm }) clear = clear && PieceWorth(bad, w, t).Keep() && PieceWorth(bad, w, t).why == Refusal::BadNumber && PieceWorth(bad, w, t).worth == 0.0f && !PieceWorth(fine, w, t).Keep() && !PieceWorth(dull, w, t).Keep() && !PieceWorth(drain, w, t).Keep();
        Row(clear, "a refused piece answers KEEP with its reason and no worth, a judged one never does, not even one worth less than nothing");
        Row(sold(true) == 2, "...so a seller lets the harmful ring go and keeps the one nobody can judge");
        Row(sold(false) == 1, "planted: with the old worth of -1e30 the seller sells that one first");

        GearTuning t = own; const auto why = [](GearTuning a_t, auto a_f) { a_f(a_t); return WhyInvalid(a_t); };
        t.swapMargin = 0.05f; const float nan = std::numeric_limits<float>::quiet_NaN();
        Row(WhyInvalid(ships) == TableFault::None && WhyInvalid(Useful()) == TableFault::None && WhyInvalid(t) == TableFault::None, "the shipped table, the owner's switches and his own numbers with a margin may be loaded");
        Row(WhyInvalid(own) == TableFault::NoMargin && why(t, [&](GearTuning& x) { x.swapMargin = nan; }) == TableFault::NoMargin && why(ships, [](GearTuning& x) { x.swapMargin = -0.1f; }) == TableFault::NoMargin,
            "his own numbers WITHOUT a margin are refused, and a margin below 0 or that is no number under any table");
        Row(why(t, [](GearTuning& x) { x.refPool = 0.0f; }) == TableFault::BadReference && why(t, [](GearTuning& x) { x.refBack = 0.0f; }) == TableFault::BadReference && why(t, [](GearTuning& x) { x.refFight = 0.0f; }) == TableFault::BadReference
            && why(t, [](GearTuning& x) { x.refPrice = 0.0f; }) == TableFault::BadReference && why(t, [&](GearTuning& x) { x.refArmorPct = nan; }) == TableFault::BadReference && why(t, [](GearTuning& x) { x.castNeedCap = 0.0f; }) == TableFault::BadReference
            && why(t, [&](GearTuning& x) { x.fromWearer = nan; }) == TableFault::BadReference, "...as is one with a reference he cannot be measured by");
    }

    void DeadEffects() {
        GearTuning own = Useful(); own.fromWearer = 1.0f; const GearTuning ships{};
        const EffectFact cost = Fx(EffectKind::SchoolCost, 20, kDestruction), power = Fx(EffectKind::SchoolPower, 20, kDestruction), pool = Fx(EffectKind::Magicka, 50), blade = Fx(EffectKind::SkillFortify, 20, kOneHanded);
        WearerFacts w = Mage(); const int d = kDestruction - kFirstSchool;
        WearerFacts noCost = w; noCost.costPerks = static_cast<std::uint8_t>(0x1f & ~(1u << d));
        Row(EffectWorth(cost, w, own) > 0.0f && EffectWorth(cost, noCost, own) == 0.0f && EffectWorth(power, noCost, own) > 0.0f, "a school cost effect is worth something with the perk that reads it and 0 without (the power effect has its own perk)");
        Row(EffectWorth(cost, noCost, ships) == EffectWorth(cost, w, ships) && EffectWorth(cost, w, ships) > 0.0f, "...the default table does not ask, as shipped");
        WearerFacts other = w; other.schoolShare[d] = 0.0f; WearerFacts noBlade = w; noBlade.usesSkill &= ~(1u << kOneHanded); WearerFacts warrior = w; warrior.caster = false;
        Row(EffectWorth(cost, other, own) == 0.0f && EffectWorth(power, other, own) == 0.0f && EffectWorth(Fx(EffectKind::SkillFortify, 9, kDestruction), other, own) == 0.0f, "a school he does not cast is worth 0");
        Row(EffectWorth(blade, w, own) > 0.0f && EffectWorth(blade, noBlade, own) == 0.0f, "a skill he does not use is worth 0");
        bool dead = true; for (const GearTuning& t : { own, ships }) for (const EffectFact& e : { cost, power, pool, Fx(EffectKind::MagickaRate, 5), Fx(EffectKind::MagickaRateMult, 50) }) dead = dead && EffectWorth(e, warrior, t) == 0.0f;
        Row(dead && EffectWorth(pool, w, own) > 0.0f, "magicka and school effects are worth 0 to one who does not cast, under both tables");
        GearTuning t = Useful(); const EffectFact drain = Fx(EffectKind::Health, -50), maybe = Fx(EffectKind::Health, 50, kNoSkill, 2);
        const bool off = EffectWorth(drain, w, t) == 0.0f && EffectWorth(maybe, w, t) == 25.0f; t.harmful = 1.0f; t.conditioned = 0.5f;
        Row(off && EffectWorth(drain, w, t) == -25.0f && EffectWorth(maybe, w, t) == 12.5f, "a harmful effect and one with conditions count at the table's shares (0 and 1 as shipped)");
        t = Useful(); const float before = EffectWorth(Fx(EffectKind::Stamina, 40), w, t); t.unitHealth = 4.0f;
        const bool apart = EffectWorth(Fx(EffectKind::Stamina, 40), w, t) == before; t.unitStamina = 1.0f;
        Row(apart && EffectWorth(Fx(EffectKind::Stamina, 40), w, t) == 2.0f * before, "stamina has its own weight, health's does not move it");
    }

    // The wearer's own pools, recovery, prices and schools (fromWearer = 1).
    void Computed() {
        GearTuning t = Useful(); t.fromWearer = 1.0f; const GearTuning flat = Useful();
        WearerFacts w = Mage(); const auto worth = [&](EffectKind k, float m, const WearerFacts& a_w, int s = kNoSkill) { return EffectWorth(Fx(k, m, s), a_w, t); };
        bool unknown = true; for (int k = 1; k < static_cast<int>(EffectKind::kCount); ++k) if (const auto e = static_cast<EffectKind>(k); e != EffectKind::SchoolCost && e != EffectKind::SchoolPower)
            unknown = unknown && Same(EffectWorth(Fx(e, 7, kSneak), w, t), EffectWorth(Fx(e, 7, kSneak), w, flat));
        Row(unknown && worth(EffectKind::SchoolCost, 10, w, kIllusion) == 10.0f, "facts nobody filled leave the flat weight, never a 0");
        w.health = 100; w.stamina = 100; w.magicka = 100; w.healthBack = w.staminaBack = w.magickaBack = 1; w.healthFight = w.staminaFight = w.magickaFight = 0.33f; w.spellPrice = 50; w.armorPct = 0.12f;
        Casts(w, 0.75f, 0.25f);
        const EffectKind kMana[] = { EffectKind::Magicka, EffectKind::MagickaRate, EffectKind::MagickaRateMult };
        WearerFacts deep = w; deep.magicka = 300; WearerFacts steep = w; steep.spellPrice = 100; WearerFacts quick = w; quick.magickaBack = 2;
        Row(worth(EffectKind::SchoolCost, 10, w, kDestruction) == 3.0f * worth(EffectKind::SchoolCost, 10, w, kIllusion) && worth(EffectKind::SchoolCost, 10, w, kAlteration) == 0.0f, "a cheaper school is worth its share of what he casts");
        // THE OWNER'S RULE (2026-12-22): steep prices make a mage need MORE magicka, recovery and cheaper spells. (EQ-2 had this row the wrong way round.)
        bool rises = worth(EffectKind::SchoolCost, 10, steep, kDestruction) == 2.0f * worth(EffectKind::SchoolCost, 10, w, kDestruction); for (const EffectKind k : kMana) rises = rises && worth(k, 10, steep) == 2.0f * worth(k, 10, w);
        Row(rises, "at twice the spell price magicka, its recovery (points and percent) and cheaper spells are worth twice as much");
        Row(worth(EffectKind::Magicka, 30, deep) == worth(EffectKind::Magicka, 10, w) && std::fabs(worth(EffectKind::MagickaRateMult, 30, deep) - worth(EffectKind::MagickaRateMult, 10, w)) < 1e-4f,
            "a point of magicka, and of what he recovers, is worth less the larger his pool: at three times the pool a third");   // (this one too)
        Row(std::fabs(worth(EffectKind::SchoolCost, 10, deep, kDestruction) - worth(EffectKind::SchoolCost, 10, w, kDestruction)) < 1e-4f, "...a cost cut saves the same magicka at any pool");
        Row(worth(EffectKind::SchoolPower, 10, w, kDestruction) == 7.5f && worth(EffectKind::SchoolPower, 10, steep, kDestruction) == 7.5f && worth(EffectKind::SchoolPower, 10, deep, kDestruction) == 7.5f, "stronger spells count by the school's share alone, whatever they cost");
        Row(worth(EffectKind::MagickaRateMult, 50, quick) == 2.0f * worth(EffectKind::MagickaRateMult, 50, w), "percent on the recovery counts by what he recovers");
        // the edges of the need
        const auto need = [&](float a_price, float a_pool) { WearerFacts x = w; x.spellPrice = a_price; x.magicka = a_pool; return CastNeed(x, t); };
        Row(need(-1, 100) == 1.0f && need(50, -1) == 1.0f && need(100, -1) == 2.0f && need(-1, 200) == 0.5f && need(-1, -1) == 1.0f, "a price or a pool nobody knows counts as the reference one");
        Row(need(5000, 100) == 4.0f && need(50, 0) == 4.0f && need(50, 0.001f) == 4.0f && need(-1, 0) == 4.0f, "...no price and no pool, not even one of 0, lifts magicka past castNeedCap");
        Row(need(1, 100) > 0.0f && need(1, 100) < 0.03f && need(0, 100) == 0.0f && need(0, 0) == 0.0f, "...and very cheap spells make it worth next to nothing, free ones nothing");
        WearerFacts none = w; none.magicka = 0; Row(worth(EffectKind::MagickaRate, 10, none) == 0.0f && worth(EffectKind::SchoolCost, 10, none, kDestruction) == 0.0f && worth(EffectKind::Magicka, 10, none) == 20.0f, "...a caster with no pool wants magicka, not a percent of nothing");

        // 0 IS 0 (review F2), and what kills the flat rate is the fight, not a race that recovers nothing (the engine's sum: KGear.h WearerFacts)
        struct Rate { EffectKind points, percent; float WearerFacts::*back; float WearerFacts::*fight; };
        bool zero = true, flatLives = true, both = true, unk = true;
        for (const Rate& q : { Rate{ EffectKind::HealRate, EffectKind::HealRateMult, &WearerFacts::healthBack, &WearerFacts::healthFight }, Rate{ EffectKind::StaminaRate, EffectKind::StaminaRateMult, &WearerFacts::staminaBack, &WearerFacts::staminaFight },
                               Rate{ EffectKind::MagickaRate, EffectKind::MagickaRateMult, &WearerFacts::magickaBack, &WearerFacts::magickaFight } }) {
            WearerFacts x = w; x.*(q.back) = 0.0f; zero = zero && worth(q.percent, 40, x) == 0.0f; flatLives = flatLives && worth(q.points, 1, x) == worth(q.points, 1, w) && worth(q.points, 1, x) > 0.0f;
            x.*(q.fight) = 0.0f; both = both && worth(q.points, 1, x) == 0.0f && worth(q.percent, 40, x) == 0.0f;
            x.*(q.back) = x.*(q.fight) = -1.0f; unk = unk && worth(q.points, 1, x) == 5.0f && worth(q.percent, 40, x) == 40.0f;
        }
        Row(zero, "percent on a recovery of 0 is worth 0, for health, stamina and magicka");
        Row(flatLives, "...flat points of recovery still count for him: they add to the rate, the percent multiplies it");
        Row(both, "...where a fight leaves nothing of the recovery neither does anything");
        Row(unk, "...and -1 is not known: the flat weight");

        // castingLead: one who wears clothing, and nobody else
        GearTuning lead = t; lead.castingLead = 3.0f; WearerFacts plate = w; plate.wearsClothing = false; bool led = true, others = true;
        const EffectFact serves[] = { Fx(EffectKind::Magicka, 9), Fx(EffectKind::MagickaRate, 9), Fx(EffectKind::MagickaRateMult, 9), Fx(EffectKind::SchoolCost, 9, kIllusion), Fx(EffectKind::SchoolPower, 9, kIllusion), Fx(EffectKind::SkillFortify, 9, kIllusion) };
        for (const EffectFact& e : serves) { led = led && EffectWorth(e, w, lead) == 3.0f * EffectWorth(e, w, t) && EffectWorth(e, w, t) > 0.0f; others = others && EffectWorth(e, plate, lead) == EffectWorth(e, plate, t); }
        for (int k = 1; k < static_cast<int>(EffectKind::kCount); ++k) if (const EffectFact e = Fx(static_cast<EffectKind>(k), 9, kOneHanded); !ServesCasting(e) && e.kind != EffectKind::SchoolCost && e.kind != EffectKind::SchoolPower) others = others && EffectWorth(e, w, lead) == EffectWorth(e, w, t);
        Row(led, "castingLead lifts all six casting kinds of one who wears clothing"); Row(others, "...none of an armored caster's, and none of anybody's other effects");
        const auto beats = [&](const WearerFacts& a_w) { return EffectWorth(Fx(EffectKind::SchoolCost, 25, kDestruction), a_w, t) > EffectWorth(Fx(EffectKind::Magicka, 60), a_w, t); };
        Row(!beats(w) && beats(deep), "so the ring he wants depends on him: 60 magicka at a small pool, 25% cheaper Destruction at a large one");
        WearerFacts hard = w; hard.wearsClothing = false; hard.armorPct = 0.06f; hard.armorRoom = 40.0f; const PieceFacts cuirass = Piece(1, kBody, 0x4, 1, {}, 100.0f);
        WearerFacts capped = w; capped.armorRoom = 0.0f;
        Row(Worth(cuirass, w, t) == 100.0f && Worth(cuirass, hard, t) == 20.0f && Worth(cuirass, capped, t) == 0.0f && Worth(cuirass, hard, GearTuning{}) == 100.0f, "a point of armor counts by what the list makes it stop, and only up to the list's ceiling");
        std::string quiet; WearerFacts full = w; full.armorPct = 0.1f;
        const PieceFacts all = Piece(1, kRing, 0x40, 1, { Fx(EffectKind::Magicka, 10), Fx(EffectKind::MagickaRateMult, 10), Fx(EffectKind::SchoolCost, 10, kDestruction), Fx(EffectKind::ArmorRating, 10), Fx(EffectKind::MagickaRate, 3) });
        for (const TableRow& r : kRows) if (!std::strncmp(r.name, "ref", 3)) { GearTuning p = t; p.*(r.at) *= 2.0f; if (Same(Worth(all, full, p), Worth(all, full, t))) quiet += std::string(" ") + r.name; }
        { WearerFacts poor = full; poor.spellPrice = 5000; GearTuning p = t; p.castNeedCap *= 0.5f; if (Same(Worth(all, poor, p), Worth(all, poor, t))) quiet += " castNeedCap"; }
        Row(quiet.empty() && !Same(Worth(all, full, t), Worth(all, full, flat)), "planted: each reference row and fromWearer itself moved alone is seen" + quiet);

        // THE READER'S TRAP (T6): 100 magicka against 20% cheaper spells for one with a bare pool of 200. Read bare, one answer whatever he wears.
        const auto wearOut = [&](bool a_live) {   // 20 builds, he puts on what the judge says, the reader reads his pool again
            int on = -1, changes = 0;
            for (int i = 0; i < 20; ++i) {
                std::vector<PieceFacts> v{ Piece(1, kRing, 0x40, 1, { Fx(EffectKind::Magicka, 100) }), Piece(2, kRing, 0x40, 1, { Fx(EffectKind::SchoolCost, 20, kDestruction) }) };
                if (on >= 0) v[static_cast<std::size_t>(on)].worn = true;
                WearerFacts r = Mage(); Casts(r, 1.0f, 0.0f); r.spellPrice = 50; r.magicka = 200.0f + (a_live && on == 0 ? 100.0f : 0.0f);
                const int now = Pick(v, r, t).pick[kRing]; changes += i > 0 && now != on; on = now;
            }
            return changes;
        };
        Row(wearOut(false) == 0, "the wearer read WITHOUT his worn pieces: he settles on one ring");
        Row(wearOut(true) > 10, "planted, the reader's trap: read with the worn ring in his pool he swaps for ever");
    }

    // FOUR WORKED WEARERS and the ring each picks: health, magicka, magicka recovery or cheaper spells. The rings are the lists' own of about level 30
    // (<World>.gear.json). The mages are the simulator's mage at level 30 as shipped, the mean of 400 books (pool, recovery, the price he pays: BuildFollower).
    void Wearers() {
        GearTuning t = Useful(); t.fromWearer = 1.0f; t.swapMargin = 0.05f;
        struct Rings { float health, magicka, recovery, cost, blade; };
        const Rings vanilla{ 50, 50, 80, 20, 30 }, lorerim{ 70, 70, 140, 14, 15 };   // points, points, percent, percent of Restoration, points of One-Handed
        struct Who { const char* name; bool mage, caster; float health, magicka, back, price, one; float share[kSchoolCount]; Rings r; };
        const Who all[4] = { { "Vanilla mage", true, true, 292, 243, 2.41f, 50.8f, 0.18f, { 0.14f, 0.11f, 0.24f, 0.10f, 0.41f }, vanilla }, { "LoreRim mage", true, true, 226, 216, 1.17f, 94.8f, 0.18f, { 0.13f, 0.16f, 0.29f, 0.03f, 0.39f }, lorerim },
                             { "fighter", false, false, 388, 50, 0.50f, -1.0f, 0.81f, {}, vanilla }, { "fighter with one heal", false, true, 388, 50, 0.50f, 49.5f, 0.81f, { 0, 0, 0, 0, 0.05f }, vanilla } };   // MODEL: 1 action in 20 is the heal
        const auto facts = [](const Who& a_h) { WearerFacts w; w.caster = a_h.caster; w.wearsClothing = a_h.mage; w.health = a_h.health; w.magicka = a_h.magicka; w.magickaBack = a_h.back; w.spellPrice = a_h.price; w.skill[kOneHanded] = a_h.one;
            for (int i = 0; i < kSchoolCount; ++i) w.schoolShare[i] = a_h.share[i]; return w; };
        const auto rings = [](const Rings& r) { return std::vector<PieceFacts>{ Piece(1, kRing, 0x40, 100, { Fx(EffectKind::Health, r.health) }), Piece(2, kRing, 0x40, 100, { Fx(EffectKind::Magicka, r.magicka) }), Piece(3, kRing, 0x40, 100, { Fx(EffectKind::MagickaRateMult, r.recovery) }),
            Piece(4, kRing, 0x40, 100, { Fx(EffectKind::SchoolCost, r.cost, kRestoration) }), Piece(5, kRing, 0x40, 100, { Fx(EffectKind::SkillFortify, r.blade, kOneHanded) }) }; };
        int pick[4]; float worth[4][5];
        for (int i = 0; i < 4; ++i) {
            const WearerFacts w = facts(all[i]); std::vector<PieceFacts> v = rings(all[i].r); for (int k = 0; k < 5; ++k) worth[i][k] = Worth(v[static_cast<std::size_t>(k)], w, t);
            v.pop_back(); pick[i] = Pick(v, w, t).pick[kRing];
            static const char* const kName[] = { "health", "magicka", "recovery", "cost" };
            std::printf("       %-22s health +%.0f %5.1f   magicka +%.0f %5.1f   recovery +%.0f%% %6.1f   Restoration -%.0f%% %5.1f   (One-Handed +%.0f %4.1f)   picks %s\n", all[i].name, static_cast<double>(all[i].r.health), static_cast<double>(worth[i][0]), static_cast<double>(all[i].r.magicka), static_cast<double>(worth[i][1]),
                static_cast<double>(all[i].r.recovery), static_cast<double>(worth[i][2]), static_cast<double>(all[i].r.cost), static_cast<double>(worth[i][3]), static_cast<double>(all[i].r.blade), static_cast<double>(worth[i][4]), pick[i] < 0 ? "none" : kName[pick[i]]);
        }
        Row(pick[0] == 2 && pick[1] == 2 && pick[2] == 0 && pick[3] == 0, "four wearers under the default units: both mages take the recovery ring, both fighters health");
        bool more = true; for (const EffectFact& e : { Fx(EffectKind::Magicka, 50), Fx(EffectKind::SchoolCost, 20, kRestoration), Fx(EffectKind::SchoolCost, 20, kDestruction) }) more = more && EffectWorth(e, facts(all[1]), t) > 1.5f * EffectWorth(e, facts(all[0]), t);
        const EffectFact point = Fx(EffectKind::MagickaRateMult, 80); const float per0 = EffectWorth(point, facts(all[0]), t) / all[0].back, per1 = EffectWorth(point, facts(all[1]), t) / all[1].back;
        Row(more && per1 > 1.5f * per0, "the same magicka, the same point of recovery and the same cost cut are worth over half as much again to the LoreRim mage as to the Vanilla one");
        Row(worth[1][1] / worth[1][0] > worth[0][1] / worth[0][0] && worth[1][2] / worth[1][0] > worth[0][2] / worth[0][0], "...with each list's own rings he leans further from health to magicka and to recovery");
        Row(worth[2][1] == 0.0f && worth[2][2] == 0.0f && worth[2][3] == 0.0f && worth[3][1] < 0.2f * worth[3][0] && worth[3][2] < 0.2f * worth[3][0] && worth[3][3] < 0.2f * worth[3][4], "the fighters lean to none of the three, and the one heal does not buy a cost ring over a weapon bonus");
        Who counted = all[3]; counted.share[4] = 1.0f; std::vector<PieceFacts> v = rings(vanilla); v.pop_back();
        Row(Pick(v, facts(counted), t).pick[kRing] == 2, "planted: with his one heal read as all of his casting he dresses as a mage");
    }

    void MageClothing() {
        const WearerFacts w = Mage(); const GearTuning ships{}, use = Useful();
        const auto pick = [&](const PieceFacts& a, const PieceFacts& b, const GearTuning& t) { const std::vector<PieceFacts> v{ a, b }; return Pick(v, w, t).pick[a.slot]; };
        const PieceFacts dear = Piece(9, kHead, 0x2, 1000000), cheap = Piece(1, kHead, 0x2, 3, { Fx(EffectKind::Magicka, 0.01f) });
        Row(pick(dear, cheap, ships) == 0, "default: the dearest hood, whatever the other does (shipped)");
        Row(pick(dear, cheap, use) == 1, "most useful first: a hundredth of a point of magicka beats a million gold");
        const PieceFacts a = Piece(9, kHead, 0x2, 40, { Fx(EffectKind::Magicka, 30) }), b = Piece(1, kHead, 0x2, 41, { Fx(EffectKind::Magicka, 30) });
        GearTuning noGold = use; noGold.goldTie = 0.0f; PieceFacts onA = a; onA.worn = true;
        Row(pick(a, b, use) == 1 && pick(onA, b, use) == 1 && pick(a, b, noGold) == 0, "gold breaks an exact tie, against the worn one too (planted: without the switch the higher id wins)");
        // equal effects written in another order are an exact tie. The plant: summed in the piece's order some of them are not
        GearTuning t = use, raw = noGold; t.fromWearer = raw.fromWearer = 1.0f; WearerFacts m = w; m.spellPrice = 37.3f; m.magicka = 213.7f; m.magickaBack = 1.9f; m.schoolShare[2] = 0.31f; m.schoolShare[3] = 0.69f;
        int tied = 0, broken = 0; std::vector<EffectFact> fx{ Fx(EffectKind::Magicka, 33.3f), Fx(EffectKind::MagickaRateMult, 12.7f), Fx(EffectKind::SchoolCost, 7.1f, kDestruction), Fx(EffectKind::SchoolCost, 9.9f, kIllusion), Fx(EffectKind::Health, 3.3f), Fx(EffectKind::Stamina, 0.7f) };
        g_rng.seed(7);
        for (int i = 0; i < 200; ++i) {
            PieceFacts x = Piece(9, kHead, 0x2, 40), y = Piece(1, kHead, 0x2, 41); for (const auto& e : fx) x.fx.Push(e);
            std::shuffle(fx.begin(), fx.end(), g_rng); for (const auto& e : fx) y.fx.Push(e);
            const std::vector<PieceFacts> v{ x, y }; tied += Pick(v, m, t).pick[kHead] == 1; broken += !Same(Worth(x, m, raw), Worth(y, m, raw));
        }
        Row(tied == 200 && broken > 0, "the same effects in another order are an exact tie, the dearer wins 200 of 200 (planted: summed as written " + std::to_string(broken) + " are not)");
        const std::vector<PieceFacts> plain{ Piece(1, kFeet, 0x80, 0), Piece(2, kFeet, 0x80, 0, {}, 12.0f), Piece(3, kRing, 0x40, 5), Piece(4, kRing, 0x40, 6) };
        const Outfit o = Pick(plain, w, use), s = Pick(plain, w, ships); WearerFacts tank; const Outfit k = Pick(plain, tank, use);
        Row(o.pick[kFeet] == 0 && o.pick[kRing] == 3 && s.pick[kFeet] == 0 && s.pick[kRing] == 3, "one who wears clothing fills a bare slot with plain clothes and the dearer plain ring, never with rated boots");
        Row(k.pick[kFeet] == 1 && k.pick[kRing] == -1, "one who wears armor takes the rated boots and no useless ring");
    }

    void Ties() {
        const auto ring = [](std::uint32_t id, bool worn) { return Piece(id, kRing, 0x40, 5, { Fx(EffectKind::Health, 20) }, 0.0f, worn); };
        const auto pick = [](std::vector<PieceFacts> v) { return Pick(v, WearerFacts{}, GearTuning{}).pick[kRing]; };
        Row(pick({ ring(3, false), ring(1, true), ring(9, false) }) == 1, "of equal rings the worn one stays");
        Row(pick({ ring(3, false), ring(9, false), ring(1, false) }) == 1, "...with none worn the higher id");
        Row(pick({ ring(3, false), ring(3, false) }) == 0 && pick({ ring(3, false), ring(3, true) }) == 1, "...of two copies of one ring the worn one, else the first");

        // THE FLIP TEST: his magicka price wobbles, two rings change places in worth by less than the margin
        GearTuning t = Useful(); t.fromWearer = 1.0f; t.swapMargin = 0.05f;
        const auto flips = [](const GearTuning& a_t, float a_wobble) {
            int on = 0, n = 0;
            for (int i = 0; i < 100; ++i) {
                std::vector<PieceFacts> v{ Piece(1, kRing, 0x40, 5, { Fx(EffectKind::Magicka, 40) }), Piece(2, kRing, 0x40, 5, { Fx(EffectKind::Health, 40) }) }; v[static_cast<std::size_t>(on)].worn = true;
                WearerFacts w = Mage(); w.spellPrice = 50.0f * (i % 2 ? 1.0f + a_wobble : 1.0f - a_wobble);
                const int now = Pick(v, w, a_t).pick[kRing]; n += now != on; on = now;
            }
            return n;
        };
        GearTuning none = t; none.swapMargin = 0.0f;
        Row(flips(t, 0.02f) == 0, "inputs that wobble by 2% under a margin of 5%: 0 swaps in 100 builds");
        Row(flips(none, 0.02f) > 90, "planted: without the margin he swaps nearly every build");
        Row(flips(t, 0.4f) > 0, "...and a piece better by more than the margin is still put on");

        // an exactly equal piece gets the worn one's bonus too: gold still decides a true tie under a margin (planted: goldTie off, he keeps what he wears)
        const auto equal = [&](float a_gold, float a_other) { GearTuning g = t; g.goldTie = a_gold; PieceFacts on = Piece(1, kRing, 0x40, 5, { Fx(EffectKind::Health, 40) }), dear = Piece(2, kRing, 0x40, 500, { Fx(EffectKind::Health, a_other) }); on.worn = true;
            int picks = 0; for (const float whole : { 0.0f, 1.0f }) { g.wholeOutfit = whole; picks = picks * 2 + Pick({ on, dear }, Mage(), g).pick[kRing]; } return picks; };
        Row(equal(1.0f, 40.0f) == 3 && equal(0.0f, 40.0f) == 0, "a dearer ring of exactly the worn one's worth is put on under a margin, by gold");
        Row(equal(1.0f, 39.9f) == 0 && equal(1.0f, 40.1f) == 0, "...one a hair better or worse is not: the margin holds");
    }

    // THE ARMOR CEILING caps the outfit, not each piece.
    void Ceiling() {
        GearTuning t = Useful(); t.fromWearer = t.ratedEffects = t.wholeOutfit = 1.0f; WearerFacts w; w.armorPct = 0.12f; w.armorRoom = 100.0f;
        const int slotOf[4] = { kBody, kHead, kHands, kFeet }; const std::uint32_t maskOf[4] = { 0x4, 0x2, 0x8, 0x80 };
        std::vector<PieceFacts> v; for (int i = 0; i < 4; ++i) { v.push_back(Piece(static_cast<std::uint32_t>(i + 1), slotOf[i], maskOf[i], 5, {}, 90.0f)); v.push_back(Piece(static_cast<std::uint32_t>(i + 11), slotOf[i], maskOf[i], 5, { Fx(EffectKind::Health, 60) }, 30.0f)); }
        const auto light = [&](const Outfit& o) { int n = 0; for (const int s : slotOf) n += o.pick[s] >= 0 ? (o.pick[s] & 1 ? 1 : 100) : 0; return n; };   // 1 = the 30 rating piece with health, 100 = the 90 one
        WearerFacts open = w; open.armorRoom = -1.0f; GearTuning slots = t; slots.wholeOutfit = 0.0f;
        Row(light(Pick(v, open, t)) == 400 && light(Pick(v, w, t)) == 4, "room for 100: four pieces of 30 with 60 health each, not four of 90 (alone each of the 90 is worth more)");
        Row(light(Pick(v, w, slots)) == 103, "...slot by slot: the 90 on his body, and in the 10 that are left the health pieces");
        WearerFacts full = w; full.armorRoom = 0.0f; const std::vector<PieceFacts> two{ v[0], v[2], Piece(9, kRing, 0x40, 5) }; const Outfit b = Pick(two, full, t), c = Pick(two, full, slots);
        Row(b.pick[kBody] == 0 && b.pick[kHead] == 1 && b.pick[kRing] == -1 && c.pick[kBody] == 0 && c.pick[kHead] == 1 && c.pick[kRing] == -1, "...with no room left a piece of armor still fills a bare slot, a useless ring does not");

        // against every combination
        g_rng.seed(41); int wrong = 0, perPiece = 0, moved = 0, bound = 0;
        for (int i = 0; i < 3000; ++i) {
            GearTuning q = t; q.goldTie = static_cast<float>(Roll(2)); q.harmful = static_cast<float>(Roll(2)); q.armorWeight = 0.5f * static_cast<float>(1 + Roll(3)); q.swapMargin = 0.0f;
            WearerFacts who = w; who.heavyBias = 1.25f; who.armorRoom = static_cast<float>(Roll(12)) * 10.0f; std::vector<PieceFacts> z; const int n = Roll(12);
            for (int k = 0; k < n; ++k) { PieceFacts p = Piece(static_cast<std::uint32_t>(k + 1), Roll(4), 1u << Roll(7), Roll(3) * 10, {}, static_cast<float>(1 + Roll(6)) * 10.0f, Roll(4) == 0); if (Roll(2)) p.slots |= 1u << Roll(7); p.type = static_cast<ArmorType>(Roll(3));
                if (Roll(2)) p.fx.Push(Fx(EffectKind::Health, static_cast<float>(Roll(9) - 1) * 10.0f)); z.push_back(p); }
            GearTuning bare = q; bare.armorWeight = 0.0f;
            struct Sum { double worth = 0; long long gold = 0; int filled = 0; bool operator<(const Sum& o) const { return worth != o.worth ? worth < o.worth : gold != o.gold ? gold < o.gold : filled < o.filled; } };
            const auto sum = [&](const std::vector<int>& s, bool a_each) { Sum r; double armor = 0; const double room = static_cast<double>(who.armorRoom) * static_cast<double>(q.armorWeight);
                for (const int k : s) { const auto& p = z[static_cast<std::size_t>(k)]; r.worth += static_cast<double>(Worth(p, who, bare)); const double a = static_cast<double>(ArmorScore(p.rating, p.type, who.heavyBias, who.lightBias) * q.armorWeight); armor += a_each ? std::min(a, room) : a; r.gold += q.goldTie > 0.0f ? Gold(p) : 0; r.filled += p.worn ? 3 : 2; }
                bound += armor > room; r.worth += a_each ? armor : std::min(armor, room); return r; };
            Sum best, each; std::vector<int> bestEach;
            for (int set = 1; set < 1 << n; ++set) {
                std::vector<int> s; bool ok = true;
                for (int k = 0; ok && k < n; ++k) if (set >> k & 1) { const auto& p = z[static_cast<std::size_t>(k)]; ok = Worth(p, who, q) >= 0.0f; for (const int o : s) ok = ok && !(PartsOf(z[static_cast<std::size_t>(o)].slots) & PartsOf(p.slots)) && z[static_cast<std::size_t>(o)].slot != p.slot; s.push_back(k); }
                if (!ok) continue;
                if (const Sum x = sum(s, false); best < x) best = x;
                if (const Sum x = sum(s, true); each < x) { each = x; bestEach = s; }
            }
            const auto chosen = [](const Outfit& o) { std::vector<int> s; for (const int k : o.pick) if (k >= 0) s.push_back(k); return s; };
            const Outfit o = Pick(z, who, q); const Sum g = sum(chosen(o), false); wrong += best < g || g < best; perPiece += sum(bestEach, false) < best;
            std::vector<PieceFacts> mixed = z; std::shuffle(mixed.begin(), mixed.end(), g_rng); const Outfit m = Pick(mixed, who, q); const Sum h = [&] { std::vector<int> s; for (const int k : m.pick) if (k >= 0) s.push_back(static_cast<int>(mixed[static_cast<std::size_t>(k)].id) - 1); return sum(s, false); }(); moved += h < g || g < h;
        }
        Row(wrong == 0 && bound > 1000, "3000 random wardrobes under a ceiling: the chosen outfit is the best of every combination (" + std::to_string(wrong) + " are not)");
        Row(perPiece > 100, "planted: capped piece by piece, as it was, it misses the best " + std::to_string(perPiece) + " times");
        Row(moved == 0, "...and the order of the candidates changes nothing");
    }

    void SeveralParts() {
        const WearerFacts w = Mage(); const GearTuning ships{}; GearTuning use = Useful(); use.wholeOutfit = 1.0f;
        const auto hooded = [](float m, int gold) { return Piece(1, kBody, 0x4 | 0x2, gold, { Fx(EffectKind::Magicka, m) }); };
        const auto robe = Piece(2, kBody, 0x4, 300, { Fx(EffectKind::Magicka, 40) }), hood = Piece(3, kHead, 0x2, 250, { Fx(EffectKind::Magicka, 30) }), circlet = Piece(4, kHead, 0x1000, 90, { Fx(EffectKind::Magicka, 10) });
        const auto is = [](const Outfit& o, int head, int body) { return o.pick[kHead] == head && o.pick[kBody] == body; };
        const std::vector<PieceFacts> lesser{ hooded(60, 500), robe, hood }, better{ hooded(80, 500), robe, hood }, alone{ hooded(45, 500), robe, circlet };
        Row(is(Pick(lesser, w, use), 2, 1), "a hooded robe worth less than the robe and the hood together stays off, though it beats the robe alone");
        Row(is(Pick(better, w, use), -1, 0), "...worth more than both it is worn, and no hood goes under it");
        Row(is(Pick(alone, w, use), 2, 1), "a circlet is a head piece too, even on another biped slot than the robe's hood");
        Row(is(Pick(lesser, w, ships), -1, 0), "the default table keeps the shipped rule: the best robe first, a hood whose place is taken is dropped");
        const std::vector<PieceFacts> gold{ hooded(70, 500), robe, hood }, gold2{ hooded(70, 600), robe, hood };
        Row(is(Pick(gold, w, use), 2, 1) && is(Pick(gold2, w, use), -1, 0), "of two outfits of equal worth the dearer");

        // the total against every combination, on random pieces with random masks
        g_rng.seed(99); int wrong = 0, shared = 0, moved = 0, greedy = 0; const auto conflict = [](const PieceFacts& a, const PieceFacts& b) { return (PartsOf(a.slots) & PartsOf(b.slots)) != 0; };
        for (int i = 0; i < 3000; ++i) {
            GearTuning t; t.clothingByValue = static_cast<float>(Roll(2)); t.goldTie = static_cast<float>(Roll(2)); t.ratedEffects = static_cast<float>(Roll(2)); t.harmful = static_cast<float>(Roll(2)); t.wholeOutfit = 1.0f;
            Shipped::Actor a = RandomActor(); if (t.clothingByValue > 0.0f) a.mage = false;   // the dearest-piece fallback of rings is Defaults()' subject
            const WearerFacts who = Wearer(a); std::vector<PieceFacts> v; const int n = Roll(13);
            for (int k = 0; k < n; ++k) { Item it = RandomItem(static_cast<std::uint32_t>(k + 1), true); it.slot = Roll(7); it.slots = 1u << Roll(7); if (Roll(2)) it.slots |= 1u << Roll(7); if (Roll(4) == 0) it.slots |= 0x1000; it.worn = Roll(4) == 0; if (it.slot == 6 && Roll(2)) it.rating = 20.0f; v.push_back(Facts(it)); }
            struct Sum { double worth = 0; long long gold = 0; int filled = 0; bool operator<(const Sum& o) const { return worth != o.worth ? worth < o.worth : gold != o.gold ? gold < o.gold : filled < o.filled; } };
            const auto sum = [&](const std::vector<int>& s) { Sum r; for (const int k : s) { const auto& p = v[static_cast<std::size_t>(k)]; r.worth += static_cast<double>(Worth(p, who, t)); r.gold += t.goldTie > 0.0f ? Gold(p) : 0; r.filled += p.worn ? 3 : 2; } return r; };
            const auto may = [&](const PieceFacts& p) { const float x = Worth(p, who, t); return Eligible(p, who) && (x > 0.0f || (who.wearsClothing && x == 0.0f)); };
            Sum best; for (int set = 1; set < 1 << n; ++set) {
                std::vector<int> s; bool ok = true;
                for (int k = 0; ok && k < n; ++k) if (set >> k & 1) { const auto& p = v[static_cast<std::size_t>(k)]; ok = may(p); for (const int o : s) ok = ok && !conflict(v[static_cast<std::size_t>(o)], p) && v[static_cast<std::size_t>(o)].slot != p.slot; s.push_back(k); }
                if (ok) if (const Sum x = sum(s); best < x) best = x;
            }
            const auto chosen = [](const Outfit& o) { std::vector<int> s; for (const int k : o.pick) if (k >= 0) s.push_back(k); return s; };
            const std::vector<int> got = chosen(Pick(v, who, t)); const Sum g = sum(got); wrong += best < g || g < best;
            for (std::size_t x = 0; x < got.size(); ++x) for (std::size_t y = 0; y < x; ++y) shared += conflict(v[static_cast<std::size_t>(got[x])], v[static_cast<std::size_t>(got[y])]);
            GearTuning one = t; one.wholeOutfit = 0.0f; const std::vector<int> first = chosen(Pick(v, who, one)); greedy += sum(first) < best;
            for (std::size_t x = 0; x < first.size(); ++x) for (std::size_t y = 0; y < x; ++y) shared += conflict(v[static_cast<std::size_t>(first[x])], v[static_cast<std::size_t>(first[y])]);
            std::vector<PieceFacts> mixed = v; std::shuffle(mixed.begin(), mixed.end(), g_rng); const Outfit m = Pick(mixed, who, t), o = Pick(v, who, t);
            for (int s = 0; s < kSlots; ++s) moved += (m.pick[s] < 0 ? 0u : mixed[static_cast<std::size_t>(m.pick[s])].id) != (o.pick[s] < 0 ? 0u : v[static_cast<std::size_t>(o.pick[s])].id);
        }
        Row(wrong == 0, "3000 random wardrobes: the chosen outfit is the best of every combination (" + std::to_string(wrong) + " are not)");
        Row(greedy > 100, "planted: the slot by slot rule misses it " + std::to_string(greedy) + " times, so the check can see");
        Row(shared == 0, "no two chosen pieces share a body part, under either rule");
        Row(moved == 0, "the order of the candidates changes nothing");

        // the slot by slot order: hands before feet, as the declaration accepts them (Shipped::Slate has the same order, but no random piece covers both)
        const PieceFacts gloves = Piece(1, kHands, 0x8 | 0x80, 5, {}, 10.0f), boots = Piece(2, kFeet, 0x80, 5, {}, 50.0f); const WearerFacts tank;
        const Outfit hf = Pick({ boots, gloves }, tank, ships); GearTuning sum = ships; sum.wholeOutfit = 1.0f; const Outfit hw = Pick({ boots, gloves }, tank, sum);
        std::vector<Item> inv(2); inv[0].id = 2; inv[0].slot = kFeet; inv[0].slots = 0x80; inv[0].rating = 50.0f; inv[0].type = 1; inv[1] = inv[0]; inv[1].id = 1; inv[1].slot = kHands; inv[1].slots = 0x88; inv[1].rating = 10.0f;
        const std::vector<int> old = Shipped::Slate(Shipped::Actor{}, inv);
        Row(hf.pick[kHands] == 1 && hf.pick[kFeet] == -1 && old[2] == 1 && old[3] == -1, "long gauntlets that cover the feet too: hands are taken before feet, as shipped, and the better boots are dropped");
        Row(hw.pick[kHands] == -1 && hw.pick[kFeet] == 0, "...by the total the better boots win");

        Ceiling();

        std::vector<PieceFacts> many;   // the body and two of nine more parts: 36 shapes, none inside another
        for (int i = 0; i < 9; ++i) for (int j = 0; j < i; ++j) if (static_cast<int>(many.size()) <= kMaxShapes) many.push_back(Piece(static_cast<std::uint32_t>(many.size() + 1), kBody, 0x4u | 1u << (16 + i) | 1u << (16 + j), 5, { Fx(EffectKind::Magicka, 10) }));
        const Outfit o = Pick(many, w, use); many.pop_back(); const Outfit fits = Pick(many, w, use); bool none = true; for (const int k : o.pick) none = none && k < 0;
        Row(o.why == Refusal::TooManyShapes && none && fits.why == Refusal::None && fits.pick[kBody] >= 0, "more different shapes in one slot than it can weigh: no outfit and the reason, not a guess");

        g_rng.seed(5); std::vector<PieceFacts> worst;   // seven slots of pieces that all get in each other's way
        for (int s = 0; s < kSlots; ++s) for (int k = 0; k < kMaxShapes; ++k) worst.push_back(Piece(static_cast<std::uint32_t>(s * 100 + k + 1), s, (1u << (s + 2)) | (1u << Roll(24)) | (1u << Roll(24)) | (1u << Roll(24)), 5, { Fx(EffectKind::Magicka, 10.0f + static_cast<float>(Roll(900)) * 0.01f) }, s == kShield ? 5.0f : 0.0f));
        use.ratedEffects = 1.0f; const auto t0 = std::chrono::steady_clock::now(); const Outfit slow = Pick(worst, w, use);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        WearerFacts armored; armored.armorPct = 0.12f; armored.armorRoom = 200.0f; use.fromWearer = 1.0f; std::vector<PieceFacts> heavy = worst; for (PieceFacts& p : heavy) { p.fx[0].kind = EffectKind::Health; if (p.slot <= kFeet || p.slot == kShield) p.rating = static_cast<float>(20 + Roll(60)); }
        const auto t1 = std::chrono::steady_clock::now(); const Outfit slower = Pick(heavy, armored, use); const double ms1 = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
        Row(slower.why == Refusal::None && ms1 < 250.0, "...and one of armor under a ceiling: " + std::to_string(ms1) + " ms");
        Row(slow.why == Refusal::None && ms < 250.0, "a hostile wardrobe (224 pieces, each over four parts) is still answered in time: " + std::to_string(ms) + " ms");
    }
}

int GearRows() {
    g_bad = 0; std::printf("\nThe gear judge (kernel/KGear.h, EQ-2)\n");
    Defaults(); NothingLost(); Refused(); DeadEffects(); Computed(); Wearers(); MageClothing(); Ties(); SeveralParts();
    const MFO::Iaus::Kernel::GearTuningView v; Row(Same(v.gear.unitHealth, GearTuning{}.unitHealth), "KTuning.h carries the table");
    return g_bad;
}

#ifdef GEAR_STANDALONE
int main() { const int bad = GearRows(); std::printf("\n%d gear check(s) failed\n", bad); return bad; }
#endif
