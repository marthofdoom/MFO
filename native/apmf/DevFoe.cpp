// apmf/DevFoe.cpp -- DEV BUILDS ONLY (DevFoe.h). Files, reads and releases what foe.probe asks of Harbinger: the pin (ch.20), a strict stand
// (ch.24, the implicit Stand order), the guard hold and the power attack (ch.31). No engine write here: every verb is a Harbinger claim.
// The strict stand is filed here and not through MoveOrderSend: that sender's table, heartbeat and run rules are for followers. A follower's
// stand is never filed here (apmf/MoveOrder.cpp is the only strict filer for them): foe.probe takes DevHoldFile for him.
#include "apmf/DevFoe.h"
#include "APMFBridge.h"
#include "APMF_API.h"
#include "apmf/APMFBridge_internal.h"   // g_apmf, kOwnBasis
#include "selftest/FoeProbeCalc.h"
#include "selftest/SelfTest.h"          // IsRunSpawn

#include <format>
#include <mutex>

namespace MFO::APMFBridge {

    namespace {
        using namespace SelfTest::Steer;
        constexpr std::uint32_t kMinAbi = 48;   // strict orders; the block (43), the power attack (44), CanServe (35) come before it

        std::mutex g_devFoeMx;   // LEAF of MFO's locks (Harbinger's enqueues are made under it, as TauntClaims.cpp does)
        Claims     g_claims;
        RE::FormID g_foe = 0;

        const APMF_API::APMF_API_v48* Api() {
            const auto* api = g_apmf.load(std::memory_order_acquire);
            return api && api->abiVersion >= kMinAbi ? reinterpret_cast<const APMF_API::APMF_API_v48*>(api) : nullptr;
        }
        constexpr const char* kNoApi = "Harbinger absent or older than ABI 48";

        // Why Harbinger answered with no handle (its dry run; nothing is filed).
        std::string Why(const APMF_API::APMF_API_v48* a_api, RE::FormID a_actor, APMF_API::Intent a_intent, const APMF_API::APMF_Param& a_p) {
            APMF_API::APMF_ServeQuery q{};
            q.size   = sizeof(q);
            q.call   = APMF_API::kServeCall_RequestEx;
            q.actor  = a_actor;
            q.intent = a_intent;
            q.basis  = kOwnBasis;
            q.param  = &a_p;
            APMF_API::APMF_ServeInfo info{};
            info.size = sizeof(info);
            const auto v = a_api->CanServe(&q, &info);
            info.why[sizeof(info.why) - 1] = '\0';
            return std::format("Harbinger gave no handle ({})", v == APMF_API::kServe_Refused && info.why[0] ? info.why : "its log says why");
        }
        RE::FormID TheFoe() {
            std::lock_guard lk(g_devFoeMx);
            return g_foe;
        }

        // One request on the foe, under the lock. a_verb kept in the ledger; nullptr = a one-shot.
        std::string File(APMF_API::Intent a_intent, const APMF_API::APMF_Param& a_p, const Verb* a_verb, std::uint32_t& a_handle) {
            a_handle        = APMF_API::kInvalidHandle;
            const auto* api = Api();
            if (!api) return kNoApi;
            const auto foe = TheFoe();
            if (!SelfTest::IsRunSpawn(foe)) return "he is no spawn of a running self-test any more";   // takes the self-test's own lock: never under ours
            std::lock_guard lk(g_devFoeMx);
            if (!g_claims.IsOpen() || g_foe != foe) return "the probe's run is over";
            const auto h = api->RequestEx(foe, a_intent, kOwnBasis, &a_p);
            if (h == APMF_API::kInvalidHandle) return Why(api, foe, a_intent, a_p);
            if (a_verb) {
                const Slot slot{ *a_verb, foe, h };
                if (!g_claims.Add(slot)) api->Release(h);
            }
            a_handle = h;
            return {};
        }
        APMF_API::APMF_Param MoveParam(std::uint32_t a_move, float a_sec, RE::FormID a_target) {
            APMF_API::APMF_Param p{};
            p.ival   = static_cast<std::int32_t>(a_move);
            p.fval   = a_sec;
            p.target = a_target;
            return p;
        }
        struct Real {   // ReleaseAll's hands
            const APMF_API::APMF_API_v48* api;
            void Release(std::uint32_t a_h) const { api->Release(a_h); }
            void Lower(RE::FormID a_actor) const {
                const auto p = MoveParam(APMF_API::kCombatMove_BlockEnd, 0.0f, 0);
                (void)api->RequestEx(a_actor, APMF_API::kIntent_CombatMove, kOwnBasis, &p);
            }
        };
        struct Named { const char* name; bool permanent; };
        Named NameOf(std::uint32_t a_why) {
            using namespace APMF_API;
            switch (a_why) {
            case kCombatMoveWhy_None:              return { "none", false };
            case kCombatMoveWhy_ActorGone:         return { "ActorGone", false };
            case kCombatMoveWhy_NotReady:          return { "NotReady", false };
            case kCombatMoveWhy_Busy:              return { "Busy", false };
            case kCombatMoveWhy_NotAttackReady:    return { "NotAttackReady", false };
            case kCombatMoveWhy_TargetGone:        return { "TargetGone", false };
            case kCombatMoveWhy_NoAttackData:      return { "NoAttackData", false };   // this foe has none: the next run takes another base form
            case kCombatMoveWhy_OffenseDenied:     return { "OffenseDenied", false };
            case kCombatMoveWhy_SubstrateHeld:     return { "SubstrateHeld", false };
            case kCombatMoveWhy_Outranked:         return { "Outranked", true };
            case kCombatMoveWhy_EngineRefused:     return { "EngineRefused", false };
            case kCombatMoveWhy_NotApplied:        return { "NotApplied", false };
            case kCombatMoveWhy_Error:             return { "Error", false };
            case kCombatMoveWhy_NoBlockItem:       return { "NoBlockItem", false };    // the same: this foe's hands
            case kCombatMoveWhy_HeldByOther:       return { "HeldByOther", false };
            case kCombatMoveWhy_NoHold:            return { "NoHold", false };
            case kCombatMoveWhy_HoldTableFull:     return { "HoldTableFull", false };
            case kCombatMoveWhy_HoldExpired:       return { "HoldExpired", false };
            case kCombatMoveWhy_HoldEndedByClient: return { "HoldEndedByClient", false };
            case kCombatMoveWhy_HoldRenewed:       return { "HoldRenewed", false };
            case kCombatMoveWhy_HoldBroken:        return { "HoldBroken", false };
            case kCombatMoveWhy_GuardHeld:         return { "GuardHeld", false };
            default:                               return { "?", false };
            }
        }
        constexpr Verb kPin = Verb::Pin, kStand = Verb::Stand, kGuard = Verb::Guard;
    }

    std::string DevFoeOpen(RE::FormID a_foe) {
        if (!Api()) return kNoApi;
        if (!a_foe || a_foe == 0x14 || !SelfTest::IsRunSpawn(a_foe)) return "the foe is no spawn of a running self-test";
        (void)DevFoeReleaseAll("another run began");
        std::lock_guard lk(g_devFoeMx);
        g_foe = a_foe;
        g_claims.Open();
        return {};
    }

    namespace {
        // The claim of this verb, out of the ledger and released: an ended claim is never repointed (TauntClaims.cpp), it is filed anew.
        void DropOld(Verb a_verb) {
            std::uint32_t old = 0;
            {
                std::lock_guard lk(g_devFoeMx);
                old = g_claims.Find(a_verb, g_foe);
                g_claims.Drop(a_verb, g_foe);
            }
            if (const auto* api = Api(); api && old) api->Release(old);
        }
    }

    std::string DevFoePin(RE::FormID a_target) {
        DropOld(kPin);
        APMF_API::APMF_Param p{};
        p.form = a_target;
        std::uint32_t h = 0;
        return File(APMF_API::kIntent_TargetPin, p, &kPin, h);
    }

    std::string DevFoeStand(const RE::NiPoint3& a_point, float a_radius) {
        DropOld(kStand);
        APMF_API::APMF_Param p{};
        p.ival = static_cast<std::int32_t>(APMF_API::kApproach_Point | APMF_API::kApproach_Hold | APMF_API::kApproach_Strict);
        p.fval = a_radius;
        p.posX = a_point.x;
        p.posY = a_point.y;
        p.posZ = a_point.z;
        std::uint32_t h = 0;
        return File(APMF_API::kIntent_CombatApproach, p, &kStand, h);
    }

    std::string DevFoeGuard(float a_sec, std::uint32_t& a_handle) {
        return File(APMF_API::kIntent_CombatMove, MoveParam(APMF_API::kCombatMove_Block, a_sec, 0), &kGuard, a_handle);
    }
    std::string DevFoePower(RE::FormID a_target, std::uint32_t& a_handle) {
        return File(APMF_API::kIntent_CombatMove, MoveParam(APMF_API::kCombatMove_PowerAttack, 0.0f, a_target), nullptr, a_handle);
    }
    void DevFoeLower() {
        const auto* api = Api();
        std::lock_guard lk(g_devFoeMx);
        if (!g_claims.Find(kGuard, g_foe)) return;
        g_claims.Drop(kGuard, g_foe);
        if (api) Real{ api }.Lower(g_foe);
    }

    DevMove DevFoeMove(std::uint32_t a_handle) {
        DevMove     m;
        const auto* api = Api();
        if (!api || !a_handle) return m;
        APMF_API::APMF_CombatMoveStateInfo i{};
        i.size       = sizeof(i);
        const auto s = api->GetCombatMoveState(a_handle, &i);
        const auto n = NameOf(i.why);
        m.live       = s == APMF_API::kCombatMoveState_Started;
        m.refused    = s == APMF_API::kCombatMoveState_Refused || s == APMF_API::kCombatMoveState_Failed || s == APMF_API::kCombatMoveState_Unknown;
        m.over       = s == APMF_API::kCombatMoveState_Ended;
        m.permanent  = m.refused && n.permanent;
        m.why        = s == APMF_API::kCombatMoveState_Unknown ? "no record" : n.name;
        return m;
    }

    bool DevFoePinLive(std::uint32_t& a_endReason) {
        a_endReason     = 0;
        const auto* api = Api();
        std::uint32_t h = 0;
        {
            std::lock_guard lk(g_devFoeMx);
            h = g_claims.Find(kPin, g_foe);
        }
        if (!api || !h) return false;
        if (api->IsClaimLive(h)) return true;
        a_endReason = api->GetClaimEndReason(h);
        return a_endReason == APMF_API::kClaimEnd_None;   // not engaged yet: the claim is enqueued and live a frame later
    }

    const char* DevFoeStandState(bool& a_there) {
        a_there         = false;
        const auto* api = Api();
        if (!api) return kNoApi;
        APMF_API::APMF_CombatApproachInfo i{};
        i.size = sizeof(i);
        const auto s = api->GetCombatApproachState(TheFoe(), &i);
        a_there      = s == APMF_API::kApproachState_Holding;
        constexpr const char* k[] = { "None", "Waiting", "Approaching", "Holding", "Yielded", "Disabled", "Leashed", "Arrived", "TargetLost", "CombatEnded",
                                      "EngineDropped", "ActorGone", "Released", "Refused", "Unreachable" };
        static_assert(APMF_API::kApproachState_Unreachable == std::size(k) - 1);
        return s < std::size(k) ? k[s] : "?";
    }

    std::size_t DevFoeReleaseAll(const char* a_why) {
        const auto* api = Api();
        std::size_t n   = 0;
        {
            std::lock_guard lk(g_devFoeMx);
            if (api) n = ReleaseAll(g_claims, Real{ api });
            else n = g_claims.Close().size();
        }
        if (n) spdlog::info("[probe-claims] steered=1 released={} why={}", n, a_why ? a_why : "?");
        return n;
    }
}
