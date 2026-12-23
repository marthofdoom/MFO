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
    Outfit Pick(const std::vector<PieceFacts>& a_v, const WearerFacts& a_w, const GearTuning& a_t) { return PickOutfit({ a_v.data(), static_cast<int>(a_v.size()) }, a_w, a_t); }

    // How often the kernel and the shipped judges disagree under a table.
    struct Misses { int worth = 0, pick = 0, pieces = 0, picks = 0; };
    Misses AgainstShipped(const GearTuning& a_t, int a_pieces, int a_inventories) {
        g_rng.seed(1222); Misses m;
        for (int i = 0; i < a_pieces; ++i) {
            const Shipped::Actor a = RandomActor(); const Item it = RandomItem(static_cast<std::uint32_t>(i + 1), false);
            const float want = it.slot > 3 ? Shipped::JewelryScore(a, it) : it.rating > 0.0f ? Shipped::ArmorScoreOf(it.rating, it.type, a.heavyBias, a.lightBias) : static_cast<float>((std::max)(it.value, 0));
            ++m.pieces; m.worth += !Same(PieceWorth(Facts(it), Wearer(a), a_t), want);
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
        G(unitArmorRating), G(unitCarry), G(standingCap), G(harmful), G(conditioned), G(emptyHostScore), G(armorWeight), G(weightPenalty), G(swapMargin), G(clothingByValue), G(goldTie),
        G(ratedEffects), G(fromWearer), G(wholeOutfit), G(refPool), G(refBack), G(refPrice), G(refArmorPct) };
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
            if (!std::strncmp(r.name, "ref", 3)) continue;   // read only with fromWearer = 1: Computed()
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
        // one piece with every field of <World>.gear.json at once and 13 effects, the most the lists read hold
        PieceFacts p = Piece(0x39d22, kBody, 0x4, 150, {}, 25.0f); p.type = ArmorType::Heavy; p.weight = 4.0f; p.gemHost = true;
        const EffectFact fx[13] = { Fx(EffectKind::SchoolCost, 25, kAlteration), Fx(EffectKind::SchoolCost, 25, kConjuration), Fx(EffectKind::SchoolCost, 25, kDestruction), Fx(EffectKind::SchoolCost, 25, kRestoration),
            Fx(EffectKind::SchoolPower, 25, kIllusion), Fx(EffectKind::MagickaRateMult, 250), Fx(EffectKind::Health, 25), Fx(EffectKind::CarryWeight, 35), Fx(EffectKind::Stamina, -25), Fx(EffectKind::Magicka, 200),
            Fx(EffectKind::ResistMagic, 25, kNoSkill, 3), Fx(EffectKind::SkillFortify, 12.5f, kEnchanting), Fx(EffectKind::Other, 100) };
        for (const auto& e : fx) p.fx.Push(e);
        bool same = p.fx.size() == 13 && !p.fx.overflow && WhyRefused(p) == Refusal::None;
        for (int i = 0; same && i < 13; ++i) same = p.fx[i].kind == fx[i].kind && Same(p.fx[i].magnitude, fx[i].magnitude) && p.fx[i].skill == fx[i].skill && p.fx[i].cond == fx[i].cond;
        Row(same, "13 effects on one piece are all held (kind, magnitude with its sign, school or skill, conditions)");
        GearTuning t = Useful(); t.ratedEffects = 1.0f; WearerFacts w = Mage(); w.wearsClothing = false;
        const float all = PieceWorth(p, w, t); float seen = 0; int silent = 0;
        for (int i = 0; i < 13; ++i) { PieceFacts q = p; q.fx[i].magnitude = 0.0f; const float d = all - PieceWorth(q, w, t); seen += d; silent += !(d > 0.0f); }
        Row(silent == 3 && std::fabs(seen + 25.0f - all) < 1e-3f, "...and each of them counts (but the harmful one, the unknown one and the craft skill)");

        PieceFacts full = Piece(1, kRing, 0x40, 10); for (int i = 0; i < kMaxEffects; ++i) full.fx.Push(Fx(EffectKind::Health, 1));
        PieceFacts over = full; over.id = 2; over.value = 9999; over.fx.Push(Fx(EffectKind::Health, 1000));
        const std::vector<PieceFacts> v{ over, full }; const Outfit o = Pick(v, WearerFacts{}, GearTuning{});
        Row(WhyRefused(full) == Refusal::None && PieceWorth(full, WearerFacts{}, GearTuning{}) == 16.0f, "a piece at the limit of " + std::to_string(kMaxEffects) + " effects is judged in full");
        Row(WhyRefused(over) == Refusal::TooManyEffects && PieceWorth(over, WearerFacts{}, GearTuning{}) == kRefusedWorth && o.pick[kRing] == 1 && o.refused == 1 && o.firstRefused == 0 && o.why == Refusal::TooManyEffects,
            "one effect more: the piece is refused with its reason and counted, not cut to what fits");
        const auto why = [](auto a_f) { PieceFacts q = Piece(1, kRing, 0x40, 10, { Fx(EffectKind::SchoolCost, 5, kIllusion) }); a_f(q); return WhyRefused(q); };
        const float nan = std::numeric_limits<float>::quiet_NaN();
        Row(why([](PieceFacts&) {}) == Refusal::None && why([](PieceFacts& q) { q.slot = kSlots; }) == Refusal::BadSlot && why([](PieceFacts& q) { q.slots = 0; }) == Refusal::BadSlot
            && why([](PieceFacts& q) { q.fx[0].skill = kBlock; }) == Refusal::BadEffect && why([](PieceFacts& q) { q.fx[0].skill = kNoSkill; }) == Refusal::BadEffect && why([](PieceFacts& q) { q.fx[0].kind = EffectKind::kCount; }) == Refusal::BadEffect
            && why([&](PieceFacts& q) { q.fx[0].magnitude = nan; }) == Refusal::BadNumber && why([&](PieceFacts& q) { q.rating = nan; }) == Refusal::BadNumber,
            "a piece without a slot, with a kind or school that does not exist, or a number that is none is refused with its reason");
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
        w.health = 100; w.stamina = 100; w.magicka = 100; w.healthBack = w.staminaBack = w.magickaBack = 1; w.spellPrice = 50; w.armorPct = 0.12f;
        Casts(w, 0.75f, 0.25f);
        WearerFacts deep = w; deep.magicka = 300; WearerFacts steep = w; steep.spellPrice = 100; WearerFacts quick = w; quick.magickaBack = 2;
        Row(worth(EffectKind::SchoolCost, 10, w, kDestruction) == 3.0f * worth(EffectKind::SchoolCost, 10, w, kIllusion) && worth(EffectKind::SchoolCost, 10, w, kAlteration) == 0.0f, "a cheaper school is worth its share of what he casts");
        Row(worth(EffectKind::SchoolCost, 10, deep, kDestruction) == 3.0f * worth(EffectKind::SchoolCost, 10, w, kDestruction) && worth(EffectKind::MagickaRate, 1, deep) == 3.0f * worth(EffectKind::MagickaRate, 1, w)
            && worth(EffectKind::Magicka, 10, deep) == worth(EffectKind::Magicka, 10, w), "cost cuts and recovery points grow with his own pool, a point of magicka does not");
        Row(worth(EffectKind::MagickaRateMult, 50, quick) == 2.0f * worth(EffectKind::MagickaRateMult, 50, w), "percent on the recovery counts by what he recovers");
        Row(worth(EffectKind::Magicka, 10, steep) == 0.5f * worth(EffectKind::Magicka, 10, w) && worth(EffectKind::SchoolCost, 10, steep, kDestruction) == 0.5f * worth(EffectKind::SchoolCost, 10, w, kDestruction),
            "magicka is counted in casts: at twice the price a point buys half");
        const auto beats = [&](const WearerFacts& a_w) { return EffectWorth(Fx(EffectKind::SchoolCost, 25, kDestruction), a_w, t) > EffectWorth(Fx(EffectKind::Magicka, 60), a_w, t); };
        Row(!beats(w) && beats(deep), "so the ring he wants depends on him: 60 magicka at a small pool, 25% cheaper Destruction at a large one");
        WearerFacts hard = w; hard.armorPct = 0.06f; hard.armorRoom = 40.0f; const PieceFacts plate = Piece(1, kBody, 0x4, 1, {}, 100.0f);
        WearerFacts capped = w; capped.armorRoom = 0.0f;
        Row(PieceWorth(plate, w, t) == 100.0f && PieceWorth(plate, hard, t) == 20.0f && PieceWorth(plate, capped, t) == 0.0f && PieceWorth(plate, hard, GearTuning{}) == 100.0f, "a point of armor counts by what the list makes it stop, and only up to the list's ceiling");
        std::string quiet; WearerFacts full = w; full.armorPct = 0.1f;
        const PieceFacts all = Piece(1, kRing, 0x40, 1, { Fx(EffectKind::Magicka, 10), Fx(EffectKind::MagickaRateMult, 10), Fx(EffectKind::SchoolCost, 10, kDestruction), Fx(EffectKind::ArmorRating, 10) });
        for (const TableRow& r : kRows) if (!std::strncmp(r.name, "ref", 3)) { GearTuning p = t; p.*(r.at) *= 2.0f; if (Same(PieceWorth(all, full, p), PieceWorth(all, full, t))) quiet += std::string(" ") + r.name; }
        Row(quiet.empty() && !Same(PieceWorth(all, full, t), PieceWorth(all, full, flat)), "planted: each reference row and fromWearer itself moved alone is seen" + quiet);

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
            const std::vector<PieceFacts> v{ x, y }; tied += Pick(v, m, t).pick[kHead] == 1; broken += !Same(PieceWorth(x, m, raw), PieceWorth(y, m, raw));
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
            const auto sum = [&](const std::vector<int>& s) { Sum r; for (const int k : s) { const auto& p = v[static_cast<std::size_t>(k)]; r.worth += static_cast<double>(PieceWorth(p, who, t)); r.gold += t.goldTie > 0.0f ? Gold(p) : 0; r.filled += p.worn ? 3 : 2; } return r; };
            const auto may = [&](const PieceFacts& p) { const float x = PieceWorth(p, who, t); return Eligible(p, who) && (x > 0.0f || (who.wearsClothing && x == 0.0f)); };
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

        std::vector<PieceFacts> many;   // the body and two of nine more parts: 36 shapes, none inside another
        for (int i = 0; i < 9; ++i) for (int j = 0; j < i; ++j) if (static_cast<int>(many.size()) <= kMaxShapes) many.push_back(Piece(static_cast<std::uint32_t>(many.size() + 1), kBody, 0x4u | 1u << (16 + i) | 1u << (16 + j), 5, { Fx(EffectKind::Magicka, 10) }));
        const Outfit o = Pick(many, w, use); many.pop_back(); const Outfit fits = Pick(many, w, use); bool none = true; for (const int k : o.pick) none = none && k < 0;
        Row(o.why == Refusal::TooManyShapes && none && fits.why == Refusal::None && fits.pick[kBody] >= 0, "more different shapes in one slot than it can weigh: no outfit and the reason, not a guess");

        g_rng.seed(5); std::vector<PieceFacts> worst;   // seven slots of pieces that all get in each other's way
        for (int s = 0; s < kSlots; ++s) for (int k = 0; k < kMaxShapes; ++k) worst.push_back(Piece(static_cast<std::uint32_t>(s * 100 + k + 1), s, (1u << (s + 2)) | (1u << Roll(24)) | (1u << Roll(24)) | (1u << Roll(24)), 5, { Fx(EffectKind::Magicka, 10.0f + static_cast<float>(Roll(900)) * 0.01f) }, s == kShield ? 5.0f : 0.0f));
        use.ratedEffects = 1.0f; const auto t0 = std::chrono::steady_clock::now(); const Outfit slow = Pick(worst, w, use);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        Row(slow.why == Refusal::None && ms < 250.0, "a hostile wardrobe (224 pieces, each over four parts) is still answered in time: " + std::to_string(ms) + " ms");
    }
}

int GearRows() {
    g_bad = 0; std::printf("\nThe gear judge (kernel/KGear.h, EQ-2)\n");
    Defaults(); NothingLost(); DeadEffects(); Computed(); MageClothing(); Ties(); SeveralParts();
    const MFO::Iaus::Kernel::GearTuningView v; Row(Same(v.gear.unitHealth, GearTuning{}.unitHealth), "KTuning.h carries the table");
    return g_bad;
}

#ifdef GEAR_STANDALONE
int main() { const int bad = GearRows(); std::printf("\n%d gear check(s) failed\n", bad); return bad; }
#endif
