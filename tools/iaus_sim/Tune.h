#pragma once
// iaus_sim/Tune.h -- runtime overrides of the IAUS tuning, so a weight or a curve can be searched WITHOUT a rebuild.
// HOST-ONLY. The values found here are then written into native/iaus/Catalogue.cpp by hand, with their evidence.
//
//   --set <param>=<value>[,<param>=<value>...]
//       w.<family>.<cons>     that family's weight on a consideration (Profile::WeightOverride)
//       aw.<family>           the family's action weight
//       c.<cons>.a | .b | .floor     the consideration's curve parameters (Core.h Curve)
//       t.<name>              a Tuning scalar (kTuneScalars below: momentum, preempt, actFloor, the cooldowns and holds, the heal lines; --list-params prints them)
//       sw.<field>            the spell-worth table (native/iaus/SpellWorthTable.h); read only while sw.live > 0
//       util.<name>           a term of U in marth's order (Oracle.h UtilityWeights; --utility team only; a table out of the ruled order is refused at load)
//       kit.<knob>            the any-class kit draw (Setup.h KitDraws: share, countLo, countHi, resists; --kits any only)
//     util.* and kit.* are WORLD knobs: they are not part of an alternative table (--regret-alt refuses them).
//     <family> / <cons> are INDEXES (--list-params prints them: several considerations share a display name).
//   --opt <param>[,<param>...] [--opt-passes N] [--opt-fights N]
//       coordinate search: each parameter in turn is tried at x0.5, x0.75, x1.33, x2 of its value (and +-0.15 for a
//       value near 0), the best mean utility is kept. Objective = mean U over the scenarios and the natural bracket.
#include "iaus_sim/Setup.h"
#include "iaus_sim/Oracle.h"   // the follow-up round: util.<name> (Oracle.h UtilityWeights)
#include "iaus/LootNeed.h"

#include <cstring>

namespace Sim {

    struct TuneState {
        Tuning t = DefaultTuning();
        std::vector<Profile::WeightOverride> weights;
        std::map<std::string, float> pkg;   // st.<stance>.<field> / pk.power / pk.leash: the class package under search
        std::array<float, MFO::Iaus::kSpotKindCount> spot = [] { std::array<float, MFO::Iaus::kSpotKindCount> a; a.fill(-1.0f); return a; }();   // spot.<kind>: a place kind's weight, every class (the game's name, per class: TuningFile.cpp). < 0 = unset
        std::array<float, MFO::Iaus::kHoldCons> hold = [] { std::array<float, MFO::Iaus::kHoldCons> a; a.fill(-1.0f); return a; }();   // spot.hold.<cons>: a hold consideration's exponent, every class. < 0 = the class's own
        MFO::Iaus::LootTuning loot{};       // loot.<field>: the IAUS loot scorer's table (iaus/LootNeed.h), read by the logistics world's IAUS arm
    };
    inline TuneState& Tune() { static TuneState s; return s; }
    inline TuneState& BaseTune() { static TuneState s; return s; }   // the base arm's (Data.h g_matesBase): Tune() as it stood at --base-ends
    // Every scalar of iaus/Core.h Tuning a search may move, by name (sim batch: the edge-number search reaches the cooldowns, holds and
    // heal lines too, not only the ten the first tuning rounds used). One table, so --set, --opt and --list-params cannot disagree.
    struct TuneScalar { const char* name; float Tuning::* m; };
    inline constexpr TuneScalar kTuneScalars[] = {
        { "t.momentum", &Tuning::momentum }, { "t.postureMomentum", &Tuning::postureMomentum }, { "t.preempt", &Tuning::preemptMargin }, { "t.actFloor", &Tuning::actFloor },
        { "t.softCd", &Tuning::softCooldownSec }, { "t.occHold", &Tuning::occlusionHoldSec }, { "t.kite", &Tuning::kiteDistance }, { "t.blockBase", &Tuning::blockBase },
        { "t.tauntCd", &Tuning::rowlessTauntCooldownSec }, { "t.powerCd", &Tuning::rowlessPowerCooldownSec }, { "t.disengageCd", &Tuning::disengageCooldownSec },
        { "t.noHealDrink", &Tuning::noHealDrink }, { "t.noHealRetreat", &Tuning::noHealRetreat }, { "t.emergencyHpHigh", &Tuning::emergencyHpHigh }, { "t.emergencyHpLow", &Tuning::emergencyHpLow },
        { "t.offClassBase", &Tuning::offClassBase }, { "t.groundCd", &Tuning::groundCooldownSec }, { "t.blockCd", &Tuning::blockCooldownSec }, { "t.bashCd", &Tuning::bashCooldownSec },
        { "t.backOffCd", &Tuning::backOffCooldownSec }, { "t.stepCd", &Tuning::stepCooldownSec }, { "t.regroupCd", &Tuning::regroupCooldownSec },
        { "t.sidestepCd", &Tuning::sidestepCooldownSec }, { "t.sidestepStep", &Tuning::sidestepStep }, { "t.sidestepMaxSec", &Tuning::sidestepMaxSec }, { "t.sidestepLateSec", &Tuning::sidestepLateSec }, { "t.sidestepBlowSec", &Tuning::sidestepBlowSec },   // K1: inert until K2 opens the road
        // sim mirror batch 11-17: the placeholders the game ships until the sim searches them. hand_lost (1dfcuabd22x; the game's tuning file knows the
        // first two by these names), the waived foe's range edge (fix/chase-waiver-veto), the bow's range past the chase cap (field 11-17 A3).
        { "t.concChannelSec", &Tuning::concChannelSec }, { "t.handRedrawSec", &Tuning::handRedrawSec }, { "t.waivedRangeX", &Tuning::waivedRangeX }, { "t.bowRange", &Tuning::bowWeaponRange },
        { "t.spellCastSec", &Tuning::spellCastSec }, { "t.dyingSelfHp", &Tuning::dyingSelfHp }, { "t.fireLineKeepSec", &Tuning::fireLineKeepSec },   // fix/field-1117b-choice placeholders
        // heal timing (native 2de581de..ad4578a8, mirrored by the v3 switch `burst`): live only while Combatant::grossPerSec / maxHit are filled. The names are
        // the game's own (iaus/Catalogue.cpp SetTuningScalar), so a found value ships.
        { "t.dyingAllyHp", &Tuning::dyingAllyHp }, { "t.dyingHitsToDown", &Tuning::dyingHitsToDown }, { "t.urgencyHitsDiv", &Tuning::urgencyHitsDiv },
        { "t.grossWindowSec", &Tuning::grossWindowSec }, { "t.maxHitWindowSec", &Tuning::maxHitWindowSec }, { "t.burstWindowSec", &Tuning::burstWindowSec },
        // sim v4 batch C (the fix/spell-worth mirror): what an offense spell with no measurable damage is worth, as a share of his best measured one. Live
        // since the lab has an unmeasured population (Policy.h SpellMeasured). The game's name (iaus/Catalogue.cpp SetTuningScalar), so a found value ships.
        { "t.unmeasuredDamage", &Tuning::unmeasuredDamage },
        // S2 (movement-plan.md): the movement pass's own rows. Flat while --position-road is off. The stage that searches them is S5's.
        { "t.moveDecisionSec", &Tuning::moveDecisionSec }, { "t.spotPinKinds", &Tuning::spotPinKinds }, { "t.spotMomentum", &Tuning::spotMomentum }, { "t.spotPreempt", &Tuning::spotPreempt },
        { "t.spotRadius", &Tuning::spotRadius }, { "t.spotSplitArea", &Tuning::spotSplitArea }, { "t.spotHighU", &Tuning::spotHighU }, { "t.spotExitU", &Tuning::spotExitU }, { "t.spotPeelU", &Tuning::spotPeelU },
        { "t.orderLeash", &Tuning::orderLeash }, { "t.orderLeashPin", &Tuning::orderLeashPin }, { "t.orderArrive", &Tuning::orderArrive }, { "t.orderHoldMomentum", &Tuning::orderHoldMomentum }, { "t.orderLeadSec", &Tuning::orderLeadSec },
        { "t.spotArriveU", &Tuning::spotArriveU }, { "t.spotFactMoveU", &Tuning::spotFactMoveU }, { "t.spotFactMaxAgeSec", &Tuning::spotFactMaxAgeSec }, { "t.spotKeptAgeSec", &Tuning::spotKeptAgeSec }, { "t.spotUnknownExposure", &Tuning::spotUnknownExposure },
        // S4 (iaus/Light.h): flat while --v4 light is off
        { "t.moveHealYield", &Tuning::moveHealYield }, { "t.spotActionMomentum", &Tuning::spotActionMomentum },
        { "t.lightNearU", &Tuning::lightNearU }, { "t.lightStoreyU", &Tuning::lightStoreyU }, { "t.lightMaxAgeSec", &Tuning::lightMaxAgeSec }, { "t.lightMinConf", &Tuning::lightMinConf }, { "t.lightLitLevel", &Tuning::lightLitLevel }, { "t.lightGenU", &Tuning::lightGenU }, { "t.lightDarkHoldSec", &Tuning::lightDarkHoldSec },
    };

    // tune 2.11.1: the worth-the-gold table (iaus/ConsumableWorth.h WorthTable, carried in Tuning::worth) and the loot table
    // (iaus/LootNeed.h LootTuning), each field by its native name: worth.<field>, loot.<field>. One name = one native member, nothing else.
    struct WorthKnob { const char* name; float MFO::Iaus::WorthTable::* m; };
    inline constexpr WorthKnob kWorthKnobs[] = {
        { "worth.ratioCap", &MFO::Iaus::WorthTable::ratioCap }, { "worth.pressureFull", &MFO::Iaus::WorthTable::pressureFull }, { "worth.dangerSpan", &MFO::Iaus::WorthTable::dangerSpan },
        { "worth.hurtWeight", &MFO::Iaus::WorthTable::hurtWeight }, { "worth.magickaWinLine", &MFO::Iaus::WorthTable::magickaWinLine }, { "worth.staminaWinLine", &MFO::Iaus::WorthTable::staminaWinLine },
        { "worth.winNeed", &MFO::Iaus::WorthTable::winNeed }, { "worth.ttlFloorSec", &MFO::Iaus::WorthTable::ttlFloorSec }, { "worth.ttlSpanSec", &MFO::Iaus::WorthTable::ttlSpanSec },
        { "worth.wealthFrac", &MFO::Iaus::WorthTable::wealthFrac }, { "worth.wealthFloor", &MFO::Iaus::WorthTable::wealthFloor }, { "worth.costWeight", &MFO::Iaus::WorthTable::costWeight },
        { "worth.scarcityRate", &MFO::Iaus::WorthTable::scarcityRate }, { "worth.restoreCostScale", &MFO::Iaus::WorthTable::restoreCostScale }, { "worth.restoreUseWeight", &MFO::Iaus::WorthTable::restoreUseWeight },
        { "worth.floor", &MFO::Iaus::WorthTable::floor }, { "worth.foodMinGain", &MFO::Iaus::WorthTable::foodMinGain },
        // the per-type buff rule (marth 11-30, WorthTable "BUFF TYPES": rulings, never searched); --utility v1 sets buffTypeRule 0 (the rule off) unless --set names it (sim.cpp)
        { "worth.buffTypeReserve", &MFO::Iaus::WorthTable::buffTypeReserve }, { "worth.buffTypeBuyBelow", &MFO::Iaus::WorthTable::buffTypeBuyBelow },
        { "worth.buffTypeAim", &MFO::Iaus::WorthTable::buffTypeAim }, { "worth.buffTypeRule", &MFO::Iaus::WorthTable::buffTypeRule },
        { "worth.buffTypeWeightShare", &MFO::Iaus::WorthTable::buffTypeWeightShare },   // the loot side's buff-potion weight cap (placeholder; Logistics.h FillBuffTypes)
        // THE RANKED KEEP's rank rows (loot side, placeholders; iaus/LootNeed.h BuffRankRow, Logistics.h FillBuffTypes)
        { "worth.buffRankFortifyHealth", &MFO::Iaus::WorthTable::buffRankFortifyHealth }, { "worth.buffRankResist", &MFO::Iaus::WorthTable::buffRankResist }, { "worth.buffRankAttack", &MFO::Iaus::WorthTable::buffRankAttack }, { "worth.buffRankSkill", &MFO::Iaus::WorthTable::buffRankSkill }, { "worth.buffRankPool", &MFO::Iaus::WorthTable::buffRankPool }, { "worth.buffRankRegen", &MFO::Iaus::WorthTable::buffRankRegen }, { "worth.buffRankInvisibility", &MFO::Iaus::WorthTable::buffRankInvisibility },
    };
    struct LootKnobF { const char* name; float MFO::Iaus::LootTuning::* m; };
    struct LootKnobI { const char* name; int MFO::Iaus::LootTuning::* m; };
    using LT = MFO::Iaus::LootTuning;
    inline constexpr LootKnobF kLootKnobsF[] = {
        { "loot.takeThreshold", &LT::takeThreshold }, { "loot.needBase", &LT::needBase }, { "loot.needSlope", &LT::needSlope }, { "loot.roomKnee", &LT::roomKnee },
        { "loot.saleGoldPerWeight", &LT::saleGoldPerWeight }, { "loot.saleWeight", &LT::saleWeight }, { "loot.gold", &LT::gold }, { "loot.equipment", &LT::equipment },
        { "loot.valuables", &LT::valuables }, { "loot.jewelry", &LT::jewelry }, { "loot.gemChargeTrigger", &LT::gemChargeTrigger }, { "loot.buffScale", &LT::buffScale },
        { "loot.foodScale", &LT::foodScale }, { "loot.poisonPowerRef", &LT::poisonPowerRef }, { "loot.poisonWeakScale", &LT::poisonWeakScale },
        // sim v4 batch L: the rows the loot world reads (Loot.h): the thief's steal-by-need, the guard answer cache, the batch hold, the gate rows
        { "loot.stealNeedMin", &LT::stealNeedMin }, { "loot.stealRiskWeight", &LT::stealRiskWeight }, { "loot.stealBountyPerGold", &LT::stealBountyPerGold }, { "loot.stealBountyRef", &LT::stealBountyRef },
        { "loot.guardBarFloorSec", &LT::guardBarFloorSec }, { "loot.guardFreshSec", &LT::guardFreshSec }, { "loot.guardUnreadMaxSec", &LT::guardUnreadMaxSec }, { "loot.guardRepostSec", &LT::guardRepostSec },
        { "loot.batchHoldMinSec", &LT::batchHoldMinSec }, { "loot.offClassDwellSec", &LT::offClassDwellSec }, { "loot.gateConeDeg", &LT::gateConeDeg }, { "loot.gateBeyondU", &LT::gateBeyondU },
        { "loot.gateReadmitSec", &LT::gateReadmitSec }, { "loot.gateReadmitMoveU", &LT::gateReadmitMoveU }, { "loot.gateRepeatU", &LT::gateRepeatU }, { "loot.gateShortU", &LT::gateShortU }, { "loot.gateNearU", &LT::gateNearU },
    };
    inline constexpr LootKnobI kLootKnobsI[] = {
        { "loot.soulGemTarget", &LT::soulGemTarget }, { "loot.healthTarget", &LT::healthTarget }, { "loot.staminaTarget", &LT::staminaTarget },
        { "loot.staminaTargetNoWeapon", &LT::staminaTargetNoWeapon }, { "loot.magickaTarget", &LT::magickaTarget }, { "loot.resistTarget", &LT::resistTarget },
        { "loot.fortifyTarget", &LT::fortifyTarget }, { "loot.regenTarget", &LT::regenTarget }, { "loot.invisTarget", &LT::invisTarget },
        { "loot.lockpickTarget", &LT::lockpickTarget }, { "loot.poisonTarget", &LT::poisonTarget },
    };
    inline void ApplyWeights(Profile& p, const TuneState& s) { for (const auto& o : s.weights) SetWeight(p, o.family, o.cons, o.w); for (std::size_t k = 0; k < MFO::Iaus::kSpotKindCount; ++k) if (s.spot[k] >= 0.0f) p.spot[k] = s.spot[k]; for (std::size_t k = 0; k < MFO::Iaus::kHoldCons; ++k) if (s.hold[k] >= 0.0f) p.hold[k] = s.hold[k]; }
    inline void ApplyWeights(Profile& p) { ApplyWeights(p, Tune()); }
    inline void ApplyBaseWeights(Profile& p) { ApplyWeights(p, BaseTune()); }
    [[nodiscard]] inline std::size_t HoldIndex(std::string_view name) { for (std::size_t k = 0; k < MFO::Iaus::kHoldCons; ++k) if (name == Name(static_cast<Cons>(MFO::Iaus::kHoldFirst + k))) return k; return MFO::Iaus::kHoldCons; }   // spot.hold.<cons>

    // The default weight of (family, cons) is not reachable from outside Catalogue.cpp; the search starts a weight at 1 unless told.
    inline bool SetParam(const std::string& name, double v) {
        TuneState& s = Tune(); const float f = static_cast<float>(v);
        auto idx = [&](std::size_t from) { return static_cast<std::size_t>(std::atoi(name.c_str() + from)); };
        if (name.rfind("w.", 0) == 0) { const auto dot = name.find('.', 2); if (dot == std::string::npos) return false; const std::size_t fi = idx(2), ci = idx(dot + 1); if (fi >= kFamilies || ci >= kCons) return false;
            for (auto& o : s.weights) if (o.family == static_cast<Family>(fi) && o.cons == static_cast<Cons>(ci)) { o.w = f; return true; }
            s.weights.push_back({ static_cast<Family>(fi), static_cast<Cons>(ci), f }); return true; }
        if (name.rfind("spot.hold.", 0) == 0) { const std::size_t k = HoldIndex(std::string_view(name).substr(10)); if (k >= MFO::Iaus::kHoldCons || !(f >= 0.0f)) return false; s.hold[k] = f; return true; }
        if (name.rfind("spot.", 0) == 0) { for (const MV::SpotKindRow& r : MV::kSpotKinds) if (name.substr(5) == r.name && f >= 0.0f) { s.spot[static_cast<std::size_t>(r.kind)] = f; return true; } return false; }
        if (name.rfind("aw.", 0) == 0) { const std::size_t fi = idx(3); if (fi >= kFamilies) return false; s.t.actionWeight[fi] = f; return true; }
        if (name.rfind("c.", 0) == 0) { const auto dot = name.find('.', 2); if (dot == std::string::npos) return false; const std::size_t ci = idx(2); if (ci >= kCons) return false; Curve& c = s.t.curve[ci]; const std::string fld = name.substr(dot + 1);
            if (fld == "a") c.a = f; else if (fld == "b") c.b = f; else if (fld == "floor") c.floor = f; else return false; return true; }
        if (name.rfind("st.", 0) == 0 || name.rfind("pk.", 0) == 0 || name.rfind("row.", 0) == 0) { s.pkg[name] = f; return true; }
        for (const TuneScalar& k : kTuneScalars) if (name == k.name) { s.t.*(k.m) = f; return true; }
#ifdef MFO_SIM_KNOBS   // run.sh builds; tools/iaus_sim/const_probe.sh (the rebuild road) does not
        if (name == "const.kCloseSlack") { SimKnob_kCloseSlack = f; return true; }   // run.sh RUNTIME CONSTANTS: native's constexpr, a sim global here
        if (name == "const.kMinimumFrac") { SimKnob_kMinimumFrac = f; return true; }
        if (name == "const.kRangeVeto") { SimKnob_kRangeVeto = f; return true; }
        if (name == "const.kPostureDist") { SimKnob_kPostureDist = f; return true; }
#endif
        if (name.rfind("sw.", 0) == 0) return f >= 0.0f && MFO::Iaus::SetSpellWorthKnob(s.t.spellWorth, name, f);   // S11b: native's own name table (SetTuningScalar's range)
        for (const WorthKnob& k : kWorthKnobs) if (name == k.name) { s.t.worth.*(k.m) = f;
            if (k.m == &MFO::Iaus::WorthTable::floor) s.t.curve[static_cast<std::size_t>(Cons::ConsumableWorth)].zeroBelow = f;   // Catalogue.cpp builds the veto from the same member
            return true; }
        for (const LootKnobF& k : kLootKnobsF) if (name == k.name) { s.loot.*(k.m) = f; return true; }
        for (const LootKnobI& k : kLootKnobsI) if (name == k.name) { s.loot.*(k.m) = static_cast<int>(std::lround(v)); return true; }
        for (const UtilKnob& k : kUtilKnobs) if (name == k.name) { g_util.*(k.m) = v; return true; }
        for (const KitKnob& k : kKitKnobs) if (name == k.name) { if (k.f) g_kitDraws.*(k.f) = f; else g_kitDraws.*(k.i) = static_cast<int>(std::lround(v)); return true; }
        return false;
    }
    inline double GetParam(const std::string& name, double unset = 1.0) {
        const TuneState& s = Tune();
        auto idx = [&](std::size_t from) { return static_cast<std::size_t>(std::atoi(name.c_str() + from)); };
        if (name.rfind("w.", 0) == 0) { const auto dot = name.find('.', 2); const std::size_t fi = idx(2), ci = dot == std::string::npos ? 0 : idx(dot + 1);
            for (const auto& o : s.weights) if (o.family == static_cast<Family>(fi) && o.cons == static_cast<Cons>(ci)) return o.w; return unset; }
        if (name.rfind("spot.hold.", 0) == 0) { const std::size_t k = HoldIndex(std::string_view(name).substr(10)); return k < MFO::Iaus::kHoldCons ? (s.hold[k] >= 0.0f ? s.hold[k] : 1.0) : unset; }
        if (name.rfind("spot.", 0) == 0) { for (const MV::SpotKindRow& r : MV::kSpotKinds) if (name.substr(5) == r.name) return s.spot[static_cast<std::size_t>(r.kind)] >= 0.0f ? s.spot[static_cast<std::size_t>(r.kind)] : 1.0; return unset; }
        if (name.rfind("aw.", 0) == 0) return s.t.actionWeight[idx(3) % kFamilies];
        if (name.rfind("c.", 0) == 0) { const auto dot = name.find('.', 2); const Curve& c = s.t.curve[idx(2) % kCons]; const std::string fld = dot == std::string::npos ? "" : name.substr(dot + 1); return fld == "a" ? c.a : fld == "b" ? c.b : c.floor; }
        if (name.rfind("st.", 0) == 0 || name.rfind("pk.", 0) == 0 || name.rfind("row.", 0) == 0) { auto i = s.pkg.find(name); return i == s.pkg.end() ? unset : i->second; }
        for (const TuneScalar& k : kTuneScalars) if (name == k.name) return s.t.*(k.m);
        if (float v = 0.0f; name.rfind("sw.", 0) == 0) return MFO::Iaus::GetSpellWorthKnob(s.t.spellWorth, name, v) ? static_cast<double>(v) : unset;
        for (const WorthKnob& k : kWorthKnobs) if (name == k.name) return s.t.worth.*(k.m);
        for (const LootKnobF& k : kLootKnobsF) if (name == k.name) return s.loot.*(k.m);
        for (const LootKnobI& k : kLootKnobsI) if (name == k.name) return s.loot.*(k.m);
        for (const UtilKnob& k : kUtilKnobs) if (name == k.name) return g_util.*(k.m);
        for (const KitKnob& k : kKitKnobs) if (name == k.name) return k.f ? double(g_kitDraws.*(k.f)) : double(g_kitDraws.*(k.i));
        return unset;
    }
    // The package overrides onto a follower (st.<0 melee|1 ranged|2 cast>.<off|def|avoid|fallback|circle|powBlock|powStag|bash>, pk.power, pk.leash).
    inline void ApplyPackage(Ctl& c) {
        for (const auto& kv : Tune().pkg) { const std::string& n = kv.first; const float v = kv.second;
            if (n == "pk.power") { c.powerShare = v; continue; } if (n == "pk.leash") { c.leash = v; c.leashScale = 0.0f; continue; }
            if (n.rfind("row.", 0) == 0) { const std::size_t ri = static_cast<std::size_t>(std::atoi(n.c_str() + 4)); if (ri < c.rows.size()) c.rows[ri].param = v; continue; }   // a default row's threshold
            const int s = n.size() > 3 ? n[3] - '0' : -1; if (s < 0 || s > 2 || n.size() < 6) continue; Style& y = c.pkg[s]; const std::string f = n.substr(5);
            if (f == "off") y.off = v; else if (f == "def") y.def = v; else if (f == "avoid") y.avoidThreat = v; else if (f == "fallback") y.fallback = v; else if (f == "circle") y.circle = v;
            else if (f == "powBlock") y.powBlocking = v; else if (f == "powStag") y.powStaggered = v; else if (f == "bash") y.bash = v; }
    }

    inline bool ParseSets(const char* spec) {   // "a=1,b=2" (a weight may give its start as  w.9.60=1.5)
        std::string s = spec; std::size_t p = 0;
        while (p < s.size()) { const auto q = s.find(',', p); const std::string kv = s.substr(p, q == std::string::npos ? std::string::npos : q - p); const auto eq = kv.find('=');
            if (eq == std::string::npos || !SetParam(kv.substr(0, eq), std::atof(kv.c_str() + eq + 1))) { std::fprintf(stderr, "bad --set entry '%s'\n", kv.c_str()); return false; }
            if (q == std::string::npos) break; p = q + 1; }
        return true;
    }
    inline void ListParams() {
        std::printf("families:"); for (std::size_t i = 0; i < kFamilies; ++i) std::printf(" %zu=%s", i, std::string(Name(static_cast<Family>(i))).c_str());
        std::printf("\nconsiderations:"); for (std::size_t i = 0; i < kCons; ++i) std::printf(" %zu=%s", i, std::string(Name(static_cast<Cons>(i))).c_str());
        std::printf("\nparams: w.<family>.<cons>  aw.<family>  c.<cons>.a|b|floor  spot.<kind>  spot.hold.<cons> "); for (const TuneScalar& k : kTuneScalars) std::printf(" %s", k.name);
        for (std::size_t i = 0; !MFO::Iaus::SpellWorthKnobName(i).empty(); ++i) std::printf(" %s", std::string(MFO::Iaus::SpellWorthKnobName(i)).c_str());
        for (const WorthKnob& k : kWorthKnobs) std::printf(" %s", k.name); for (const LootKnobF& k : kLootKnobsF) std::printf(" %s", k.name); for (const LootKnobI& k : kLootKnobsI) std::printf(" %s", k.name); for (const UtilKnob& k : kUtilKnobs) std::printf(" %s", k.name); for (const KitKnob& k : kKitKnobs) std::printf(" %s", k.name); std::printf("\n");
    }

}
