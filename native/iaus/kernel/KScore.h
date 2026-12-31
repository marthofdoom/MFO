#pragma once
// native/iaus/kernel/KScore.h -- the IAUS scorer in the KERNEL SUBSET (GPU slice G3, Docs/research/2026-12/gpu-sim-plan.md 4 and 8): the curve
// (Eval), a consideration's input (Input), its role (RoleOf), the fact check (FactsFinite) and the section 4 combination (Score) as MFO_HD
// functions over VIEWS. One text for MSVC (the DLL), g++ (the CPU sim) and hipcc (the GPU sim).
//
// MOVED, NOT REWRITTEN: each body is the one that was in iaus/Curves.cpp (Eval), iaus/Catalogue.cpp (RoleOf, FactsFinite, PlayerRelevant,
// RetreatDangerOf, ChaseX, Input) and iaus/Score.cpp (ClassWeight, SchoolFactor, WeightFor, CurveFor, Score), the same operations in the same
// order. Only the reads changed shape: a Profile is a ScoreProfile (pointers + KSpans into the Profile's own arrays and vectors), a Tuning is a
// ScoreTuning (the curve table, the two weight rows and the scalars Input reads), the Mind is the KSpan of its variety ring, the consideration
// set is a KSpan, and the explain terms go into an InlineVec (TermList). The libm calls are K:: (std:: under MSVC and, until G7, in the CPU sim:
// MFO_K_STD; K::Port under hipcc), std::isnan / std::isfinite are K::IsNan / K::IsFinite (the same answer on every float).
// The host signatures the DLL and the sim call (detail::Score with a std::vector<Term>*, detail::ClassWeight(Candidate, Profile) ...) are thin
// adapters in iaus/Iaus_internal.h and iaus/Score.cpp: they build the views and forward, so each body exists once.
//
// TO ADD a consideration: its Cons row (KTypes.h, append only), its Input case below, its RoleOf case if it is a Gate or a Boost, its curve in
// DefaultTuning (Catalogue.cpp) and its place in a family set (kernel/KCatalogue.h). A Tuning scalar Input reads: a ScoreTuning member below
// and its line in TuneView (Catalogue.cpp).
#include "iaus/kernel/KTypes.h"

#include <algorithm>   // std::max: constexpr, so host and device (klint allows them by name)

namespace MFO::Iaus::Kernel {

    using detail::In;
    using detail::ScoreOut;
    using detail::Use;

    // A Profile as the scorer reads it (iaus/Iaus_internal.h ProfileView builds it): kFamilies / kRoleTags / kSchools floats, the two override
    // lists. Never owns.
    struct ScoreProfile {
        const float* family = nullptr;
        const float* role = nullptr;
        const float* school = nullptr;
        Kern::KSpan<const ProfileWeight> weights;
        Kern::KSpan<const ProfileCurve> curves;
        const float* spot = nullptr;   // kSpotKindCount, kHoldCons: the movement pass's (G5b, kernel/KSpots.h). The action scorer reads neither
        const float* hold = nullptr;
    };

    // A Tuning as the scorer reads it (iaus/Catalogue.cpp TuneView builds it; each scalar is the Tuning member of the same name, postureDist is
    // Catalogue.cpp's kPostureDist). Never owns.
    struct ScoreTuning {
        const Curve* curve = nullptr;          // kCons
        const float* actionWeight = nullptr;   // kFamilies
        const float* focus = nullptr;          // 5, rank I..V
        float postureDist = 0.0f;
        float waivedRangeX = 0.0f;
        float occlusionHoldSec = 0.0f;
        float softCooldownSec = 0.0f;
        bool  emergencyOnlyMastered = false;
        float emergencyStrictAt = 0.0f;
        float offClassBase = 0.0f;
        float offClassEmergencyLift = 0.0f;
        float offClassCap = 0.0f;
        float noHealRetreat = 0.0f;
        float noHealDrink = 0.0f;
        float urgencyHitsDiv = 0.0f;
        float blockBase = 0.0f;
        float dyingSelfHp = 0.0f;
        float dyingAllyHp = 0.0f;
        float dyingHitsToDown = 0.0f;
        float kiteDistance = 0.0f;
    };

    // kMaxSet bounds the largest consideration set (Score reads at most that many). The explain terms: at most one a consideration.
    inline constexpr int kMaxSet = 24;
    using TermList = Kern::InlineVec<Term, kMaxSet>;

    MFO_HD inline float B(bool v) { return v ? 1.0f : 0.0f; }
    MFO_HD inline float Clamp(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

    // How a consideration takes part in the combination (KTypes.h Role; why in Catalogue.cpp).
    MFO_HD inline Role RoleOf(Cons c) {
        switch (c) {
        case Cons::CooldownHard: case Cons::WillWork: case Cons::TargetCond: case Cons::AlreadyActive:
        case Cons::HandFree: case Cons::SplashSafe: case Cons::FoeTaunted: case Cons::Unseen:
        case Cons::NoHealRetreat: case Cons::DisengageClass: case Cons::Stock: case Cons::NoHealDrink:
        case Cons::Ammo: case Cons::StaffCharge: case Cons::MeleeReach: case Cons::ClassWeapon:
        case Cons::FoeControlled: case Cons::HealReach: case Cons::SummonLive: case Cons::HoldStill: case Cons::BuffStealth:
        case Cons::LightVeto:
        case Cons::ConsumableWorth:   // feat/consumables fix F3: a veto only (worth >= floor scores as before; it must not enter the compensation n)
            return Role::Gate;
        case Cons::BoostCaster: case Cons::BoostDowned: case Cons::BoostOutnumbered:
        case Cons::BoostPlayerDying: case Cons::BoostRecipientDying: case Cons::BoostControlled:
        case Cons::MortalTaunt: case Cons::BoostMortalDanger: case Cons::BoostStrike: case Cons::BoostFleeHeal: case Cons::BoostGuardLine:
        case Cons::BoostBuffThreat: case Cons::BoostPosturePerks: case Cons::BoostSpellPerks: case Cons::BoostSpotCover:
        case Cons::HoldFoesOn: case Cons::HoldContact: case Cons::HoldFoeSpeed: case Cons::HoldFoeRanged: case Cons::HoldSight:
        case Cons::HoldCover: case Cons::HoldNarrow: case Cons::HoldAllyFront: case Cons::HoldPlayer: case Cons::HoldKept:
        case Cons::SidestepSwing: case Cons::SidestepFoes: case Cons::SidestepFriend: case Cons::SidestepMissed:
            return Role::Boost;
        default:
            return Role::Shape;
        }
    }

    // Every float fact is finite (sinceFired may be +inf, "not recently"). A candidate that fails is VETOED by the
    // scorer and counted in Decision::badFacts: a NaN would otherwise read as a passing or dropped term (review
    // round 1, finding 2) and a broken reader would look like a working one.
    MFO_HD inline bool FactsFinite(const Facts& f) {
        const float v[] = { f.dist, f.reach, f.foeLevelRatio, f.foeHpPct, f.cost, f.magicka, f.magickaMax,
                            f.hardCooldownSec, f.hardCooldownLeft, f.resist, f.foesInArea, f.selfHp, f.selfStamina,
                            f.selfMagicka, f.recipientHp, f.combatSec, f.emergency,
                            f.expDamage, f.bestDamage, f.expRate, f.foeHealth, f.expHeal, f.recipientMissing, f.chase, f.tauntChance,
                            f.controlSec, f.castsWanted, f.backOffNeed, f.buffThreat, f.buffRegenPct, f.consumableWorth, f.spellPerkEdge, f.handLost,
                            f.healRate, f.bestHealRate, f.effectRate, f.recipientLight, f.lightRank, f.selfLight,
                            f.sidestepStrikeSec, f.sidestepRoom, f.sidestepShots, f.sidestepShotHitSec, f.sidestepFollow, f.sidestepBlowSec };
        for (const float x : v)
            if (!K::IsFinite(x)) return false;
        // +inf is the documented "not recently" / "nothing is hitting" (the estimates' unknown)
        return !K::IsNan(f.sinceFired) && !K::IsNan(f.selfTtl) && !K::IsNan(f.tauntTtl) && !K::IsNan(f.playerTtl) &&
               !K::IsNan(f.recipientTtl) && !K::IsNan(f.recipientHitsToDown) && !K::IsNan(f.meleeThreatDist) && !K::IsNan(f.threatTtl);
    }

    // Focus relevance (section 5.2): heals or buffs the player (his death ends the game). Nothing against a foe: a companion's
    // target gets none, or he would leave whoever is hitting him (marth 2026-12-23, the player is one companion).
    MFO_HD inline bool FocusRelevant(const CandidateCore& c) {
        const bool support = c.family == Family::CastHeal || c.family == Family::CastBuff ||
                             (c.family == Family::Scroll &&
                              (c.scrollOf == Family::CastHeal || c.scrollOf == Family::CastBuff));
        return support && c.f.recipientIsPlayer;
    }

    MFO_HD inline std::size_t RankRow(std::uint8_t a_rank) {
        return a_rank < 1 ? 0u : (a_rank > 5 ? 4u : static_cast<std::size_t>(a_rank - 1));
    }

    // ── the curve library (contract in KTypes.h above Curve) ──
    MFO_HD inline float Clamp01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }

    MFO_HD inline float Eval(const Curve& c, float x) {
        if (K::IsNan(x)) return 0.0f;                          // a NaN input never scores
        if (x > c.zeroAbove || x < c.zeroBelow) return 0.0f;     // the Step veto
        float y = 0.0f;
        switch (c.kind) {
        case CurveKind::Lin:  y = c.a * x + c.b; break;
        case CurveKind::Pow:  y = K::Pow(Clamp01(x), c.a); break;
        case CurveKind::Logi: y = 1.0f / (1.0f + K::Exp(-c.a * (x - c.b))); break;
        case CurveKind::Inv:  y = 1.0f - K::Pow(Clamp01(x), c.a); break;
        case CurveKind::Bin:  y = x >= 0.5f ? c.b : c.a; break;
        case CurveKind::Piece: {
            if (c.np == 0) { y = 0.0f; break; }
            if (x <= c.px[0]) { y = c.py[0]; break; }
            const std::size_t last = static_cast<std::size_t>(c.np) - 1;
            if (x >= c.px[last]) { y = c.py[last]; break; }
            for (std::size_t i = 1; i <= last; ++i) {
                if (x <= c.px[i]) {
                    const float span = c.px[i] - c.px[i - 1];
                    const float t = span > 0.0f ? (x - c.px[i - 1]) / span : 1.0f;
                    y = c.py[i - 1] + t * (c.py[i] - c.py[i - 1]);
                    break;
                }
            }
            break;
        }
        }
        if (K::IsNan(y)) return 0.0f;
        return (std::max)(y, c.floor);
    }

    // ── a consideration's input (Catalogue.cpp has the sets and DefaultTuning) ──
    // The retreat's danger (RetreatDanger) as one number: shared by the Retreat family and by card G3's non-sneak flee need.
    MFO_HD inline float RetreatDangerOf(const Facts& f, const ScoreTuning& t) {
        // The 30% health gate as it was (1 - hp^3 under 0.30, nothing above), or seconds to live under 8.
        const float hp = Clamp(f.selfHp, 0.0f, 1.0f);
        const float byHp = hp <= 0.30f ? 1.0f - hp * hp * hp : 0.0f;
        const float byTtl = K::IsFinite(f.selfTtl) ? Clamp(1.0f - f.selfTtl / 8.0f, 0.0f, 1.0f) : 0.0f;
        // KITE: he fights at range and a foe that has to close is nearly on him. Distance alone is not danger (a
        // skeever is no reason to stop shooting): it counts by how little he could afford the trade, 0 when he would
        // live 20 s and more with the foes that target him on him, all of it under 8 s. Unknown = no kite.
        float byKite = 0.0f;
        if (t.kiteDistance > 0.0f && f.rangedDrawn && K::IsFinite(f.meleeThreatDist) && K::IsFinite(f.threatTtl))
            byKite = Clamp(1.0f - f.meleeThreatDist / t.kiteDistance, 0.0f, 1.0f) * Clamp((20.0f - f.threatTtl) / 12.0f, 0.0f, 1.0f);
        return (std::max)((std::max)(byHp, byTtl), byKite);
    }

    // act.attack's range x = distance / cap. A chase-waived foe is past the cap by definition, so the cap's own veto would drop it
    // and the pin the waiver needs would lapse: it is scored at the cap's edge instead (x = 1.0, the curve's value there), which
    // still ranks every nearer foe above it. A ranged act.attack reads RangeSpell, whose curve is ~0.18 at 1.0 (under the act floor), so its edge is
    // Tuning::waivedRangeX (0.5 on the curve, parity with melee). Only act.attack: a spell's own range veto is its reach, not the chase cap.
    MFO_HD inline float ChaseX(const CandidateCore& c, float x, float a_edge) { return (c.family == Family::Attack && c.f.foeChaseWaived) ? K::Min(x, a_edge) : x; }

    MFO_HD inline In Input(Cons k, const CandidateCore& c, Kern::KSpan<const std::uint32_t> recent, float bestHeal, const ScoreTuning& t) {
        const Facts& f = c.f;
        const bool melee = f.posture == PostureKind::Melee || f.posture == PostureKind::Silver;
        switch (k) {
        case Cons::RangeMelee:    return (f.reach > 0.0f && f.meleeRange) ? f.dist / f.reach : In::Off();
        case Cons::RangeSpell:    return (f.reach > 0.0f && !f.meleeRange) ? ChaseX(c, f.dist / f.reach, t.waivedRangeX) : In::Off();
        case Cons::RangeTaunt:    return (f.reach > 0.0f && c.family == Family::Taunt) ? f.dist / f.reach : In::Off();
        case Cons::Los:
            switch (f.sight) {
            case Sight::None:     return In::Off();
            case Sight::Visible:  return 1.0f;
            case Sight::Unknown:  return 0.5f;
            case Sight::Occluded:
                // KEEP THE CURRENT ATTACK (marth Q93): a running attack on the foe he is already on is not
                // dropped by a short occlusion. Bounded by Tuning::occlusionHoldSec. f.occludedSec is the age of the
                // ray f.sight reads (own or engine, Generate's Foe), and 0 = untracked, which takes no hold.
                if ((c.family == Family::Attack || c.family == Family::PowerAttack) && f.currentTarget &&
                    t.occlusionHoldSec > 0.0f && f.occludedSec > 0.0f && f.occludedSec < t.occlusionHoldSec)
                    return 1.0f;
                return 0.0f;
            }
            return In::Off();
        case Cons::FoeThreat:     return Clamp(f.foeLevelRatio, 0.0f, 2.0f) / 2.0f;
        case Cons::FoeOnMe:       return B(f.foeOnMe);
        case Cons::OnPlayerRetired: return B(false);   // KTypes.h: the retired slot
        case Cons::FoeOnCompanion:  return B(f.foeOnCompanion);
        case Cons::CompanionTarget: return B(f.companionTarget);
        case Cons::CurrentTarget: return B(f.currentTarget);
        case Cons::FoeFinish:     return Clamp(f.foeHpPct, 0.0f, 1.0f);
        case Cons::Affordable:
        case Cons::MpReserve:
            if (!(f.cost > 0.0f) || !(f.magickaMax > 0.0f)) return In::Off();
            return (f.magicka - f.cost) / f.magickaMax;
        case Cons::CooldownHard:
            if (!(f.hardCooldownSec > 0.0f)) return In::Off();
            return f.hardCooldownLeft > 0.0f ? 0.0f : 1.0f;
        case Cons::CooldownSoft:
            if (c.form == 0 || !(t.softCooldownSec > 0.0f)) return In::Off();
            return K::Min(1.0f, (std::max)(0.0f, f.sinceFired) / t.softCooldownSec);
        case Cons::Variety: {
            if (c.form == 0) return In::Off();
            int same = 0;
            for (int i = 0; i < recent.size(); ++i)   // the Mind's variety ring, its first recentN entries (RecentView)
                if (recent[i] == c.form) ++same;
            return static_cast<float>(same) / 4.0f;
        }
        case Cons::WillWork:      return f.willWork == Tri::No ? 0.0f : 1.0f;
        case Cons::TargetCond:    return f.targetCond == Tri::No ? 0.0f : 1.0f;
        case Cons::AlreadyActive: return B(!f.alreadyActive);
        case Cons::HandFree:      return B(f.handFree);
        case Cons::SplashSafe:
            if (!f.areaGuardOk) return B(false);   // M2: a bystander in the area (AreaCensus.h)
            if (c.family == Family::CastControl) return In::Off();   // control reads the area guard alone; its line of fire is the willWork note (Candidates.cpp g_fireRefused)
            return (f.hasArea || !f.splashSafe) ? B(f.splashSafe) : In::Off();   // 11-17b: a blocked line of fire (no area) vetoes too
        case Cons::Exploit:       return f.resist;
        case Cons::ClassFit:
            // Ruling Q34. On-class: not applicable (no shading), unless the strict reading is on and this is
            // an emergency and the class is not mastered. Off-class: only a MASTERED class's ability is valid
            // at all; it scores low, and an emergency lifts it (capped).
            if (f.onClass) {
                if (t.emergencyOnlyMastered && !f.fromMastered && f.emergency >= t.emergencyStrictAt) return 0.0f;
                return In::Off();
            }
            if (!f.fromMastered) return 0.0f;
            return K::Min(t.offClassCap, t.offClassBase + t.offClassEmergencyLift * Clamp(f.emergency, 0.0f, 1.0f));
        case Cons::FoeBlocking:   return B(f.foeBlocking);
        case Cons::SelfStamina:   return f.selfStamina;
        case Cons::FoeStronger:   return B(f.foeStronger);
        case Cons::FoeTaunted:    return B(!f.foeTaunted);
        case Cons::TauntSelfHp:   return K::IsFinite(f.tauntTtl) ? In::Off() : In(f.selfHp);   // superseded by survive once measured
        case Cons::Unseen:
            if (f.unseen == Tri::Unknown) return In::Off();
            return B(f.unseen == Tri::Yes);
        case Cons::HoldStill:     return (c.family == Family::Sneak || c.family == Family::Step) ? B(!f.strikeReady) : In::Off();
        case Cons::BoostStrike:   return B(f.selfSneaking && f.foeUnaware == Tri::Yes);
        case Cons::FightStart:
            if (c.family == Family::DrinkBuff && !f.buffOpener) return In::Off();   // a fortify only; the resist / regen / stealth kinds are not openers
            return (std::max)(0.0f, f.combatSec) / 6.0f;
        case Cons::RetreatHp:     return f.selfHp;
        case Cons::NoHealRetreat: return bestHeal > t.noHealRetreat ? 0.0f : 1.0f;
        case Cons::DisengageClass: return B(f.disengageClass);
        case Cons::DisengageNeed:
            if (c.family != Family::Disengage) return In::Off();
            return f.disengageFlee ? RetreatDangerOf(f, t) : Clamp(f.detectShare, 0.0f, 1.0f);
        case Cons::BoostFleeHeal: return B(f.fleeHeal);
        case Cons::BoostGuardLine: return c.family == Family::Block ? In(B(f.tauntedOnMe >= kGuardLineFoes)) : In::Off();
        case Cons::BuffThreat:    return (c.family == Family::DrinkBuff && f.buffThreat >= 0.0f) ? In(Clamp(f.buffThreat, 0.0f, 1.0f)) : In::Off();
        case Cons::BuffStealth:   return (c.family == Family::DrinkBuff && f.buffStealth != Tri::Unknown) ? In(B(f.buffStealth == Tri::Yes)) : In::Off();
        case Cons::BoostPosturePerks: return c.family == Family::Posture && f.perkShare >= 0.0f ? In(f.perkShare) : In::Off();
        case Cons::HandLost:      return f.handLost >= 0.0f ? In(Clamp(f.handLost, 0.0f, 1.0f)) : In::Off();   // only a concentration buff / ward carries it (Generate.cpp)
        case Cons::BoostSpellPerks: return f.spellPerkEdge >= 0.0f ? In(Clamp(f.spellPerkEdge, 0.0f, 1.0f)) : In::Off();   // only a spell cast carries it (Generate.cpp)
        case Cons::BoostBuffThreat: return c.family == Family::CastBuff ? In(static_cast<float>(K::Min((std::max)(f.foeCount, 0), 4)) / 4.0f) : In::Off();
        case Cons::DrinkNeed:
            if (c.family == Family::DrinkBuff) return f.buffRegenPct >= 0.0f ? In(Clamp(f.buffRegenPct, 0.0f, 1.0f)) : In::Off();   // a regen kind reads its resource's pct
            if (c.family == Family::DrinkStamina) return f.selfStamina;
            if (c.family == Family::DrinkMagicka) return f.selfMagicka;
            return f.selfHp;
        case Cons::ConsumableWorth: return f.consumableWorth >= 0.0f ? In(Clamp(f.consumableWorth, 0.0f, 1.0f)) : In::Off();
        case Cons::Stock:         return f.stock < 0 ? In::Off() : In(B(f.stock > 0));
        case Cons::NoHealDrink:   return bestHeal > t.noHealDrink ? 0.0f : 1.0f;
        case Cons::PostureRanged:
            return (f.posture == PostureKind::Bow || f.posture == PostureKind::Staff) ? f.dist / t.postureDist : In::Off();
        case Cons::PostureMelee:  return melee ? f.dist / t.postureDist : In::Off();
        case Cons::Ammo:          return f.posture == PostureKind::Bow ? B(!f.outOfAmmo) : In::Off();
        case Cons::StaffCharge:   return f.posture == PostureKind::Staff ? B(f.staffCharged) : In::Off();
        case Cons::MeleeReach:    return melee ? B(!f.foeOutOfMeleeReach) : In::Off();
        case Cons::Unholy:        return f.posture == PostureKind::Silver ? B(f.foeUnholy) : In::Off();
        case Cons::MundaneVsUnholy: return f.posture == PostureKind::Melee ? B(f.foeUnholy) : In::Off();
        case Cons::ClassWeapon:   return B(f.classAllowsWeapon);
        case Cons::AreaValue:     return f.hasArea ? (std::max)(0.0f, f.foesInArea) / 3.0f : In::Off();
        case Cons::FoeControlled: return B(!f.foeControlled);
        case Cons::FoeCountControl: return B(f.foeCount >= 2);
        case Cons::HealNeed:      return f.recipientHp;
        case Cons::HealReach:     return f.inHealReach == Tri::No ? 0.0f : 1.0f;
        case Cons::BuffEarly:     return (std::max)(0.0f, f.combatSec) / 20.0f;
        case Cons::BuffMelee:     return f.meleeBuff ? B(f.recipientInMelee) : In::Off();
        case Cons::SummonLive:    return B(!f.liveSummon);
        case Cons::SummonFoes:    return static_cast<float>(K::Min((std::max)(f.foeCount, 0), 4)) / 4.0f;
        case Cons::WardCaster:    return B(f.casterOnMe);
        case Cons::WardHp:        return f.selfHp;
        case Cons::ScrollStock:   return f.stock < 0 ? In::Off() : In(static_cast<float>(f.stock) / 5.0f);
        case Cons::ScrollMpLow:   return f.selfMagicka;
        case Cons::FoeEngaged:
            // One foe has ONE combat target, so on_me / on_companion are exclusive: coded 2/3 / 1/3,
            // 0 = it targets none of us. (1 was the player's own code; the curve keeps the point, nothing reads it.)
            if (f.foeOnMe) return 2.0f / 3.0f;
            if (f.foeOnCompanion) return 1.0f / 3.0f;
            return 0.0f;
        case Cons::BoostCaster:   return B(f.foeCaster);
        case Cons::BoostDowned:   return B(f.recipientDowned);
        case Cons::BoostOutnumbered: return B(f.foeCount > f.partyCount);
        case Cons::DamageValue:
            // Not applicable only while NOTHING he can cast has a measured damage on this target. Once his best is known,
            // a spell that does no damage (a noise, a debuff) is 0 against it: unmeasured must not read as "as good as any".
            // MFO-B684: a spell whose own damage was NOT measured (expDamage < 0) is not applicable either. Only a
            // MEASURED 0 scores 0.
            // fix/spell-worth F5: both sides in effect per CAST SECOND (a stream, a bolt and a long DoT compare on one unit); Overkill keeps the raw cast.
            if (!(f.bestDamage > 0.0f) || f.expRate < 0.0f) return In::Off();
            return Clamp(f.expRate / f.bestDamage, 0.0f, 1.0f);
        case Cons::Overkill:
            if (!(f.expDamage > 0.0f) || !(f.foeHealth > 0.0f)) return In::Off();
            return Clamp(f.foeHealth / f.expDamage, 0.0f, 1.0f);
        case Cons::TauntSurvive:
            if (!K::IsFinite(f.tauntTtl)) return In::Off();
            return Clamp(f.tauntTtl / 12.0f, 0.0f, 1.0f);
        case Cons::RetreatDanger: return RetreatDangerOf(f, t);
        case Cons::HealSize:
            if (!(f.expHeal > 0.0f)) return In::Off();
            return Clamp(f.recipientMissing / f.expHeal, 0.0f, 1.0f);
        case Cons::HealRate:
            if (!(f.healRate > 0.0f) || !(f.bestHealRate > 0.0f)) return In::Off();
            return Clamp(f.healRate / f.bestHealRate, 0.0f, 1.0f);
        case Cons::RangeChase:
            if (!f.meleeRange) return In::Off();
            if (!(f.chase > 0.0f)) return (f.reach > 0.0f) ? In(ChaseX(c, f.dist / (f.reach * 20.0f), 1.0f)) : In::Off();   // no cap known: 20 reaches
            return ChaseX(c, f.dist / f.chase, 1.0f);
        case Cons::BoostControlled:     return B(f.foeHelpless);
        case Cons::TauntChance:         return f.tauntChance < 0.0f ? In::Off() : In(Clamp(f.tauntChance, 0.0f, 1.0f));
        // Off when nobody else is healing him: an input that is on counts toward n (the I4 rule), and a
        // constant 1.0 on every heal raised each heal's compensation (review of 303c14d, F4).
        case Cons::HealClaimed:         return f.recipientBeingHealed ? In(1.0f) : In::Off();
        case Cons::HealUrgency: {
            // 11-17g: the lower of the seconds-to-live read and the hits-to-down read (a burst downs him before the rate says so)
            float x = kInf;
            if (K::IsFinite(f.recipientTtl)) x = f.recipientTtl / 10.0f;
            if (K::IsFinite(f.recipientHitsToDown) && t.urgencyHitsDiv > 0.0f) x = K::Min(x, f.recipientHitsToDown / t.urgencyHitsDiv);
            return K::IsFinite(x) ? In(Clamp(x, 0.0f, 1.0f)) : In::Off();
        }
        case Cons::GroundNeed: {
            if (c.family != Family::GiveGround) return In::Off();
            // BEATEN: what is hitting him now leaves him seconds (6 s and more = no need).
            float need = K::IsFinite(f.selfTtl) ? Clamp(1.0f - f.selfTtl / 6.0f, 0.0f, 1.0f) : 0.0f;
            // KITE: he fights at range, a foe that has to close is inside 450 units, and he could not afford it on him.
            if (f.rangedDrawn && K::IsFinite(f.meleeThreatDist) && K::IsFinite(f.threatTtl))
                need = (std::max)(need, Clamp(1.0f - f.meleeThreatDist / 450.0f, 0.0f, 1.0f) * Clamp((20.0f - f.threatTtl) / 12.0f, 0.0f, 1.0f));
            return need;
        }
        case Cons::BackOffNeed:
            return c.family == Family::BackOff ? In(Clamp(f.backOffNeed, 0.0f, 1.0f)) : In::Off();
        case Cons::BlockNeed:
            if (c.family != Family::Block) return In::Off();
            // Q-S-5: two or more taunted foes on the line = the full need whatever the time-to-live estimate says (it is unknown by default).
            if (f.tauntedOnMe >= kGuardLineFoes) return 1.0f;
            if (!f.foeSwinging) return In(0.0f);
            // A swing is in the air: half the need for that alone, the rest by how few seconds he has.
            return t.blockBase + (1.0f - t.blockBase) * (K::IsFinite(f.selfTtl) ? Clamp(1.0f - f.selfTtl / 8.0f, 0.0f, 1.0f) : 0.0f);
        case Cons::BashNeed:
            if (c.family != Family::Bash) return In::Off();
            return f.foeCasting ? 1.0f : (f.foeOnMe ? 0.4f : 0.15f);
        case Cons::RegroupNeed: {
            if (c.family != Family::Regroup) return In::Off();
            float need = 0.0f;
            // PEEL: the player is being hit and has seconds left (10 s = no need, 0 s = all of it)
            if (f.recipientIsPlayer && K::IsFinite(f.recipientTtl)) need = (std::max)(need, Clamp(1.0f - f.recipientTtl / 10.0f, 0.0f, 1.0f));
            // FALL BACK: he has seconds left himself and the anchor stands away from what is hitting him
            if (f.anchorSafer && K::IsFinite(f.selfTtl)) need = (std::max)(need, Clamp(1.0f - f.selfTtl / 8.0f, 0.0f, 1.0f));
            // TO THE HEALER: he is hurt (under 60 percent) and the anchor heals
            if (f.anchorHealer) need = (std::max)(need, Clamp((0.6f - Clamp(f.selfHp, 0.0f, 1.0f)) / 0.6f, 0.0f, 1.0f));
            return need;
        }
        case Cons::RegroupFar:    return c.family == Family::Regroup ? In(f.dist / 1000.0f) : In::Off();
        case Cons::PostureTrade:
            if (!melee || !K::IsFinite(f.selfTtl)) return In::Off();
            return Clamp(f.selfTtl / 10.0f, 0.0f, 1.0f);
        case Cons::MortalTaunt:
            if (!f.mortal || !K::IsFinite(f.tauntTtl)) return In::Off();
            return Clamp(f.tauntTtl / 12.0f, 0.0f, 1.0f);
        case Cons::BoostMortalDanger: return B(f.mortal);
        case Cons::ControlWorth:
            if (!(f.controlSec > 0.0f)) return In::Off();
            return Clamp(f.controlSec / 10.0f, 0.0f, 1.0f) * (0.4f + 0.6f * Clamp(f.foeHpPct, 0.0f, 1.0f));
        case Cons::MagickaBuys:
            if (c.family != Family::DrinkMagicka || f.castsWanted < 0.0f) return In::Off();
            return Clamp(f.castsWanted / 3.0f, 0.0f, 1.0f);
        case Cons::BoostPlayerDying:    return B(K::IsFinite(f.playerTtl) && f.playerTtl < kDyingSec);
        case Cons::BoostRecipientDying:
            // seconds to live under 5, or (11-17b, Jesper died from full health in one burst with no hit rate known) his OWN health under Tuning::dyingSelfHp
            // 11-17g: or the next hit of the size he has been taking downs him (burst), or an ALLY's health under Tuning::dyingAllyHp (was his own only)
            return B((K::IsFinite(f.recipientTtl) && f.recipientTtl < 5.0f) || (f.recipientSelf && f.recipientHp < t.dyingSelfHp) ||
                     (!f.recipientSelf && f.recipientHp < t.dyingAllyHp) ||
                     (K::IsFinite(f.recipientHitsToDown) && f.recipientHitsToDown <= t.dyingHitsToDown));
        // LIGHT (S4)
        case Cons::LightVeto:      return f.lightBuff ? B(f.recipientWantsDark) : In::Off();
        case Cons::LightNeed:      return f.lightBuff && f.recipientLight >= 0.0f ? In(f.recipientLight) : In::Off();
        case Cons::LightRank:      return f.lightBuff && f.lightRank >= 0.0f ? In(f.lightRank) : In::Off();
        case Cons::SelfLight:      return c.family == Family::Sneak && f.selfLight >= 0.0f ? In(f.selfLight) : In::Off();
        case Cons::LightOnStealth: return B(f.lightOnStealth);
        // SIDESTEP (K1): in no other family's set. A fact that was not read = Off: no bonus, no veto, not counted
        case Cons::SidestepStrike: return f.sidestepStrikeSec >= 0.0f ? In(f.sidestepStrikeSec) : In::Off();
        case Cons::SidestepAim:    return f.sidestepShotHitSec >= 0.0f ? In(f.sidestepShotHitSec) : In::Off();
        case Cons::SidestepFollow: return f.sidestepFollow >= 0.0f ? In(f.sidestepFollow) : In::Off();
        case Cons::SidestepRoom:   return f.sidestepRoom >= 0.0f ? In(f.sidestepRoom) : In::Off();
        case Cons::SidestepHp:     return Clamp(f.selfHp, 0.0f, 1.0f);
        case Cons::SidestepShot:   return f.sidestepShots >= 0.0f ? In(f.sidestepShots) : In::Off();
        case Cons::SidestepSwing:  return f.sidestepBlowSec >= 0.0f ? In(f.sidestepBlowSec) : In::Off();   // no blow in the air, or none whose time was read: the same
        case Cons::SidestepFoes:   return f.sidestepFoes > 0 ? In(static_cast<float>(f.sidestepFoes)) : In::Off();
        case Cons::SidestepFriend: return B(f.sidestepFriend);
        case Cons::SidestepMissed: return f.sidestepMissed == Tri::Unknown ? In::Off() : In(B(f.sidestepMissed == Tri::Yes));
        // MOVEMENT (S1): read from SpotFacts by Spots.cpp, in no action family's set
        case Cons::SpotPath: case Cons::SpotSight: case Cons::SpotExposure: case Cons::SpotFireLine: case Cons::SpotRange: case Cons::SpotPathExposed:
        case Cons::SpotExits: case Cons::SpotAllyDist: case Cons::SpotHostileArea: case Cons::SpotLeash: case Cons::SpotClimb: case Cons::SpotDrop:
        case Cons::SpotDetected: case Cons::SpotLight: case Cons::SpotFoeReach: case Cons::SpotLane: case Cons::SpotPortalBusy: case Cons::SpotServes:
        case Cons::BoostSpotCover: case Cons::SpotRegionTrust: case Cons::SpotPathTrust: case Cons::SpotPathLight:
        case Cons::HoldFoesOn: case Cons::HoldContact: case Cons::HoldFoeSpeed: case Cons::HoldFoeRanged: case Cons::HoldSight:
        case Cons::HoldCover: case Cons::HoldNarrow: case Cons::HoldAllyFront: case Cons::HoldPlayer: case Cons::HoldKept: return In::Off();
        case Cons::kCount:        break;
        }
        return In::Off();
    }

    // ── the combination (design section 4.1-4.3) ──
    // classWeight(candidate) = Profile::family[f] x Profile::role[tag] (section 4.9).
    MFO_HD inline float ClassWeight(const CandidateCore& c, const ScoreProfile& p) {
        const auto fi = static_cast<std::size_t>(c.family);
        const auto ri = static_cast<std::size_t>(c.role);
        const float fw = fi < kFamilies ? p.family[fi] : 1.0f;
        const float rw = ri < kRoleTags ? p.role[ri] : 1.0f;
        return fw * rw;
    }

    // School affinity factor: min(1, Profile::school[s] + Candidate::schoolBump); 1.0 with no school. A multiplier, never a veto.
    MFO_HD inline float SchoolFactor(const CandidateCore& c, const ScoreProfile& p) {
        // Mastered casting classes bump the wave at their own school, clamped at the peak weight 1.0 (+ 0 is exact: weights are <= 1).
        return (c.school >= 0 && static_cast<std::size_t>(c.school) < kSchools)
            ? K::Min(1.0f, p.school[static_cast<std::size_t>(c.school)] + (std::max)(0.0f, c.schoolBump)) : 1.0f;
    }

    // A consideration's weight for this family: the Profile override, else the set's default.
    MFO_HD inline float WeightFor(Family f, const Use& u, const ScoreProfile& p) {
        for (const ProfileWeight& o : p.weights)
            if (o.family == f && o.cons == u.cons) return o.w;
        return u.w;
    }

    // A consideration's curve for this family: the Profile's per-class override, else the shared Tuning curve (a_shared = Tuning::curve).
    MFO_HD inline const Curve& CurveFor(Family f, Cons k, const ScoreProfile& p, const Curve* a_shared) {
        for (const ProfileCurve& o : p.curves)
            if (o.family == f && o.cons == k) return o.curve;
        return a_shared[static_cast<std::size_t>(k)];
    }

    // The section 4 combination for one candidate over its family's consideration set (a_set: kernel/KCatalogue.h SetOf). a_cutoff > 0 enables
    // the P5 early-out (never with a_terms). a_terms (optional) receives every consideration that was read, in order: at most one each, so a
    // TermList (kMaxSet) never overflows.
    MFO_HD inline ScoreOut Score(const CandidateCore& c, Kern::KSpan<const std::uint32_t> a_recent, const ScoreProfile& p, const ScoreTuning& t,
                                 Kern::KSpan<const Use> set, std::uint8_t rank, float bestHeal, float momentum, float cutoff, TermList* terms) {
        ScoreOut out;
        if (set.empty()) { out.vetoed = true; return out; }
        // A NaN / inf fact is a reader bug: veto, never drop or pass the term (review round 1, finding 2).
        if (!FactsFinite(c.f)) { out.vetoed = true; out.badFact = true; return out; }

        // Inputs once (every consideration reads cheap, already-read facts). kMaxSet bounds the largest set.
        In xs[kMaxSet];
        const int ns = K::Min(set.size(), kMaxSet);
        for (int i = 0; i < ns; ++i) {
            xs[i] = Input(set[i].cons, c, a_recent, bestHeal, t);
            if (xs[i].on && K::IsNan(xs[i].x)) {   // finite facts can still divide into a NaN: same rule
                out.vetoed = true; out.badFact = true; out.vetoBy = set[i].cons;
                return out;
            }
        }

        auto curveOf = [&](Cons k) -> const Curve& { return CurveFor(c.family, k, p, t.curve); };
        auto veto = [&](Cons k) { out.vetoed = true; out.vetoBy = k; out.score = 0.0f; return out; };

        // (P4) hard gates first, and the boosts: both are one comparison each.
        float boost = 1.0f;
        int n = 0;
        for (int i = 0; i < ns; ++i) {
            if (!xs[i].on) continue;
            const Cons k = set[i].cons;
            const float x = xs[i].x;
            switch (RoleOf(k)) {
            case Role::Gate: {
                const float s = Eval(curveOf(k), x);
                if (terms) terms->Push(Term{ k, x, s, 1.0f, s, s });
                if (!(s > 0.0f)) return veto(k);
                break;
            }
            case Role::Boost: {
                const float s = Eval(curveOf(k), x);
                if (terms && s != 1.0f) terms->Push(Term{ k, x, s, 1.0f, s, s });
                boost *= s;
                break;
            }
            case Role::Shape:
                ++n;
                break;
            }
        }

        const auto fi = static_cast<std::size_t>(c.family);
        const float aw = fi < kFamilies ? t.actionWeight[fi] : 0.0f;
        out.focus = FocusRelevant(c) ? t.focus[RankRow(rank)] : 1.0f;
        // School affinity: a multiplier only (1.0 when flat or no school), never a veto of its own.
        const float schoolW = SchoolFactor(c, p);
        const float base = aw * ClassWeight(c, p) * out.focus * boost * momentum * schoolW;
        if (!(base > 0.0f)) return veto(Cons::kCount);   // a zero weight disables the family

        // (4.2) Dave Mark's compensation: mod = 1 - 1/n, s' = s + (1 - s) * mod * s. Every s' <= 1, so the
        // product only falls as terms multiply in, which is what makes the P5 bound below sound.
        const float mod = n > 0 ? 1.0f - 1.0f / static_cast<float>(n) : 0.0f;
        float prod = 1.0f;
        for (int i = 0; i < ns; ++i) {
            if (!xs[i].on) continue;
            const Cons k = set[i].cons;
            if (RoleOf(k) != Role::Shape) continue;
            const float x = xs[i].x;
            const float raw = Eval(curveOf(k), x);
            if (!(raw > 0.0f)) {
                if (terms) terms->Push(Term{ k, x, raw, WeightFor(c.family, set[i], p), 0.0f, 0.0f });
                return veto(k);
            }
            const float w = WeightFor(c.family, set[i], p);
            const float s = K::Pow(K::Min(raw, 1.0f), w);
            const float comp = s + (1.0f - s) * mod * s;
            prod *= comp;
            if (terms) terms->Push(Term{ k, x, raw, w, s, comp });
            // (P5) multiplicative early-out against the current k-th best.
            if (!terms && cutoff > 0.0f && base * prod < cutoff) {
                out.pruned = true;
                out.score = base * prod;
                return out;
            }
        }
        out.score = base * prod;
        return out;
    }

}
