// apmf/Disengage.cpp -- THE DISENGAGE DRIVE (class plan card H3): run to a point mid-fight and stay there.
// Two Harbinger claims, filed and released together, each its own facet (Harbinger's intents stay orthogonal):
//   * ch.24 CombatApproach on a POINT (ABI v39, kApproach_Point | kApproach_Hold): the follower's combat area is the
//     small disc (point, R). He is outside it, so the engine's own Return To Combat Area takes the Movement half and
//     paths him there at its RUN speed (class-m0-re.md section 1: speed enum 3 on all three runtimes). kApproach_Hold
//     keeps the bound after he arrives, so he stays inside R until MFO releases it.
//   * ch.7 CombatAction deny (optional, a_deny; APMFBridge.h DisengageDeny): the HIDE RUN denies Offense | Cast (the
//     attack, bash and every cast leaf: he does not stop to swing or cast on the way and does not strike from the
//     point). The FLEE denies Offense alone, which from Harbinger ABI v40 means HOSTILE actions only (marth 2026-11-11):
//     attacks and hostile casts are denied, his own heals land. Below ABI 40 Offense would deny his heals too, so the
//     flee files NO ch.7 claim there (logged once). Without a deny he fights the whole way (the give-ground step,
//     apmf/GroundApproach.cpp).
// THE ORDER ROAD (M2 = S5b, Docs/research/2026-12/m1-move-order-adoption-plan.md 3.1; [Debug] bIausRunOrderRoad, OFF until
// strict.run_under_order has passed in the field). The ch.24 half is then a strict order (GoTo, a back-off Kite) sent by
// apmf/MoveOrder.cpp as OrderClient::Run: it takes over whatever order stands and gives it back at the release, and with none standing
// it files the claim for the run alone. The ch.7 deny is the same on both roads. How each kind of run is carried is its kRunRows row in
// MoveOrderRules.h. A run that is BLOCKED ends at its row's count (1 or 2), said as a failure, and he is handed back: never left standing.
// ONE RUN STAYS ON THE PLAIN ROAD: a back-off with a melee weapon in his right hand while no order stands (RunAsOrder there). Harbinger
// refuses melee attacks on the way under every strict mode, and he is to go on swinging while he gives way.
// A drive remembers the road it began on, so flipping the switch cannot strand one. With the switch OFF, or a Harbinger that serves
// no orders, everything below is the plain road.
// NOT CLAIMED: facing. Whether the engine runs him facing forward or keeps him facing his target (a strafe or a
// backpedal) is NOT known (class-m0-re.md: "Facing: UNPROVEN"). Harbinger's passive gait probe answers it in the field
// ([ch.24] GAIT PROBE lines, [CombatApproach] bApproachGaitProbe). The drive works either way: arrival is the engine's own
// "inside the area" answer, never a pose. A facing seat is NOT built (marth's default for B#16: only if the field shows a
// backpedal).
// MFO DECLARES the point; Harbinger does not test it. A point the engine cannot path to ends in Harbinger as
// EngineDropped (3 s, a warning there) and reads Failed here.
// PRECEDENCE (the table is apmf/MoveClaim.h; one ch.24 claim per follower, every MFO client files at kOwnBasis, the EARLIER claim keeps the channel):
// a held-heal approach outranks a disengage (never filed while it stands). The offense approach and the give-ground
// step are released once Harbinger has ACCEPTED this request (never before), so this claim owns. A claim that still never owns reads Failed after 700 ms.
// Also here: FindStandPoint, the one wrapper of Harbinger's FindEmptySpace space query (ABI v11, MAIN THREAD ONLY).
// Threads: Request / Service / Release on the pump's AddTask worker; own mutex g_disengageMx, a leaf: nothing is called
// under it (the sender is called before or after it). The one nesting is APMFBridge::ClearTransientState
// (g_mx -> g_disengageMx, as its siblings); this file never takes g_mx. Nothing is saved.
#include "APMFBridge.h"
#include "APMFBridge_internal.h"
#include "APMF_API.h"
#include "Config.h"
#include "Taunt.h"            // MeleeInRightHand: the one reader of "a melee weapon in his right hand"
#include "probes/Probes.h"   // N0 [probe-point]: the point claim watched as a general mover
#include "selftest/SelfTest.h"   // dev builds only: RunNote (the run.* tests)

#include <chrono>
#include <cmath>
#include <mutex>
#include <unordered_map>

#include <spdlog/spdlog.h>

namespace MFO::APMFBridge {

    namespace {
        constexpr std::uint32_t kDisengageMinAbi = 39;   // the ABI that first reads kApproach_Point
        constexpr std::uint32_t kSpaceMinAbi     = 11;   // FindEmptySpace
        constexpr std::uint32_t kHostileOffenseMinAbi = 40;   // ch.7: Offense means hostile (a beneficial cast passes)
        std::atomic<bool> g_oldOffenseLogged{ false };

        struct Drive {
            APMF_API::Handle approach = APMF_API::kInvalidHandle;   // ch.24, the point
            APMF_API::Handle deny     = APMF_API::kInvalidHandle;   // ch.7, Offense (kInvalidHandle = not asked / refused)
            RE::NiPoint3     point{};
            float            radius = 0.0f;
            bool             arrived = false;
            bool             asOrder = false;   // the ch.24 half is the move order (approach stays invalid)
            RunKind          kind = RunKind::Hide;   // its kRunRows row
            std::chrono::steady_clock::time_point stalledAt{};   // since when the drive is not carried ({} = it is)
            std::chrono::steady_clock::time_point at{};
        };
        std::mutex g_disengageMx;
        std::unordered_map<RE::FormID, Drive> g_drives;   // follower -> his standing drive

        const APMF_API::APMF_API_v19* DisengageApi() {
            const auto* api = g_apmf.load(std::memory_order_relaxed);
            if (!api || api->abiVersion < kDisengageMinAbi) return nullptr;
            return reinterpret_cast<const APMF_API::APMF_API_v19*>(api);
        }

        const char* EndName(std::uint32_t a_state) {
            switch (a_state) {
            case APMF_API::kApproachState_Arrived:       return "Harbinger ended it as arrived (the hold bit was not kept)";
            case APMF_API::kApproachState_TargetLost:    return "he left the point's cell space";
            case APMF_API::kApproachState_CombatEnded:   return "combat ended";
            case APMF_API::kApproachState_EngineDropped: return "the engine dropped the bound (no path to the point)";
            case APMF_API::kApproachState_ActorGone:     return "actor gone";
            case APMF_API::kApproachState_Released:      return "released";
            case APMF_API::kApproachState_Refused:       return "refused";
            default:                                     return "ended";
            }
        }

        constexpr auto kStallWait = std::chrono::milliseconds(1500);   // not carried this long = the run fails (both roads)

        // M2: the order road for him now (the switch or a dev test's road, and a Harbinger that serves orders).
        bool OrderRoadOpen(RE::FormID a_follower) {
            bool on = Config::g_runOrderRoad.load(std::memory_order_relaxed);
#ifdef MFO_DEV_SELFTEST
            on = on || SelfTest::DevRoadOpen(a_follower, SelfTest::DevRoad::RunOrder);   // DEV run.*_order tests: him alone
#else
            (void)a_follower;
#endif
            return on && MoveOrderUnservedWhy() == nullptr;
        }

        // Would this run of his be a strict order (the road open), or stay on the plain claim (RunAsOrder there)?
        bool RunIsOrder(RE::Actor* a_follower, RunKind a_kind) {
            auto*      rh = a_follower->GetEquippedObject(false);
            auto*      lh = a_follower->GetEquippedObject(true);
            auto*      rw = rh ? rh->As<RE::TESObjectWEAP>() : nullptr;
            const bool swings = MoveOrderRules::SwingsOnTheWay(Taunt::MeleeInRightHand(a_follower), !rh || (rw && rw->IsHandToHandMelee()),
                                                               lh && lh->Is(RE::FormType::Spell));
            return MoveOrderRules::RunAsOrder(a_kind, swings, MoveOrderStands(a_follower->GetFormID()));
        }

        const char* StallText(std::uint32_t a_approachState) {
            return a_approachState == APMF_API::kApproachState_Leashed   ? "the point lies outside his ch.23 leash"
                   : a_approachState == APMF_API::kApproachState_Yielded ? "a package's hold position outranks the bound"
                                                                         : "he has no standard combat area (fleeing, or not high process)";
        }

        // The order half of a run's service. Worker.
        DisengageState ServiceOrder(RE::FormID a_follower, const Drive& a_d, std::string& a_why) {
            namespace R = MoveOrderRules;
            const OrderView v = MoveOrderRead(a_follower);
            R::RunFacts f;
            f.live         = v.live;
            f.isRun        = v.live && v.client == OrderClient::Run;
            f.refused      = v.wantRefused;
            f.inForce      = v.ours && v.wantInForce && !v.ackGenPending && v.gen == v.ackGen;
            f.uncarried    = v.approachState == APMF_API::kApproachState_Yielded || v.approachState == APMF_API::kApproachState_Leashed ||
                             v.approachState == APMF_API::kApproachState_Disabled;
            f.cannotStart  = v.cannotStartWhy != 0;
            f.phase        = v.phase;
            f.arrivedCount = v.arrivedCount;
            f.blockedCount = v.blockedCount;
            f.maxBlocks    = R::RunRowOf(a_d.kind).maxBlocks;
            f.dist         = v.dist;
            f.radius       = a_d.radius;
            const R::RunReads r = R::ReadRun(f);
            const auto now = std::chrono::steady_clock::now();
            bool first = false, stalledLong = false;
            {
                std::scoped_lock lk(g_disengageMx);
                const auto it = g_drives.find(a_follower);
                if (it == g_drives.end()) return DisengageState::None;
                Drive& live = it->second;
                if (r != R::RunReads::Stalled) live.stalledAt = {};
                else if (live.stalledAt == std::chrono::steady_clock::time_point{}) live.stalledAt = now;
                else stalledLong = now - live.stalledAt > kStallWait;
                if (r == R::RunReads::Arrived && !live.arrived) first = live.arrived = true;
            }
            switch (r) {
            case R::RunReads::Running:
                return DisengageState::Running;
            case R::RunReads::Arrived:
                if (first) {
#ifdef MFO_DEV_SELFTEST
                    SelfTest::RunNote(a_follower, SelfTest::RunEv::Arrived, "drive");
#endif
                    spdlog::info("[disengage] {:08X}: ARRIVED at the point after {:.1f} s (the order's gen {}, distance {:.0f}, stop error {:.0f}). "
                                 "The order keeps him there until the run is released.", a_follower,
                                 std::chrono::duration<float>(now - a_d.at).count(), v.gen, v.dist, v.stopError);
                }
                return DisengageState::Arrived;
            case R::RunReads::Blocked:
                a_why = fmt::format("his way to the point is blocked ({} counted block(s), why {}, {:.0f}u short): the run ends here", v.blockedCount,
                                    v.lastBlockWhy, v.dist);
                return DisengageState::Failed;
            case R::RunReads::Stalled:
                if (!stalledLong) return DisengageState::Running;
                a_why = f.uncarried ? StallText(v.approachState)
                                    : v.phase == R::kPhaseYielded ? "something the order never overrides owns his movement"
                                                                  : "his combat area does not carry the point";
                return DisengageState::Failed;
            case R::RunReads::Refused:
                a_why = fmt::format("Harbinger refused the run's order (SetMoveOrder result {})", v.lastResult);
                return DisengageState::Failed;
            case R::RunReads::CannotStart:
                a_why = fmt::format("the run's order CANNOT START: {}", R::WhyName(v.cannotStartWhy));
                return DisengageState::Failed;
            case R::RunReads::Replaced:
                a_why = "a higher-ranked client's move order took over";
                return DisengageState::Failed;
            case R::RunReads::Ended:
                break;
            }
            a_why = v.endState == APMF_API::kApproachState_Unreachable ? "no path to the point (3 counted blocks)"
                                                                       : v.ended ? v.ended : "the move order is gone";
            return DisengageState::Failed;
        }

        void ReleaseBoth(const Drive& a_d) {
            const auto* api = g_apmf.load(std::memory_order_relaxed);
            if (!api) return;
            if (a_d.approach != APMF_API::kInvalidHandle) api->Release(a_d.approach);   // a no-op on a claim Harbinger ended
            if (a_d.deny != APMF_API::kInvalidHandle) api->Release(a_d.deny);
        }
    }

    bool DisengageSupported() { return DisengageApi() != nullptr; }

    bool DisengageWouldOrder(RE::Actor* a_follower, RunKind a_kind) {
        return a_follower && OrderRoadOpen(a_follower->GetFormID()) && RunIsOrder(a_follower, a_kind);
    }

    bool DisengageStands(RE::FormID a_follower) {
        std::scoped_lock lk(g_disengageMx);
        return g_drives.contains(a_follower);
    }

    const char* RequestDisengage(RE::Actor* a_follower, const RE::NiPoint3& a_point, float a_radius, DisengageDeny a_deny,
                                 RunKind a_kind) {
        const auto* api = DisengageApi();
        if (!a_follower) return "no follower";
        if (!api) return "no disengage road (Harbinger absent or older than ABI 39)";
        if (!std::isfinite(a_point.x) || !std::isfinite(a_point.y) || !std::isfinite(a_point.z) || !(a_radius > 0.0f))
            return "the declared point or radius is not a finite number";
        const RE::FormID id = a_follower->GetFormID();
        if (const auto v = MoveClaim::Ask(MoveClaim::Client::Disengage, MoveClaim::When::Entry, id))   // the table: apmf/MoveClaim.h
            return v.by == MoveClaim::Client::Disengage ? "a disengage already stands"
                                                        : "a held heal's walk to its recipient stands (it outranks a disengage)";
        Drive d;
        d.kind = a_kind;
        if (OrderRoadOpen(id)) {
            d.asOrder = RunIsOrder(a_follower, a_kind);
            if (!d.asOrder)
                spdlog::info("[disengage] {:08X}: a melee weapon or bare fists and no order stands: this back-off stays on the plain claim, so he can swing on the way", id);
        }
        if (d.asOrder) {
            OrderSpec  spec;
            spec.mode    = static_cast<OrderMode>(MoveOrderRules::RunRowOf(a_kind).mode);
            spec.point   = a_point;
            spec.leashR  = a_radius;
            spec.arriveR = MoveOrderRules::RunArriveR(a_kind, a_radius);
            spec.client  = OrderClient::Run;
            spec.claimR  = a_radius;   // only when the run files the claim itself: under a standing order the claim keeps its own R
            if (const char* why = MoveOrderSend(a_follower, spec)) return why;
            // Sent now, not one lap later: this lap's Service (scheduler/CombatScan.cpp) ran before the scan that began the run. Only a claim
            // that already stands can be sent to yet; a fresh filing's implicit Stand walks him there meanwhile.
            MoveOrderService(id);
        } else {
            APMF_API::APMF_Param prm{};
            prm.ival = static_cast<std::int32_t>(APMF_API::kApproach_Point | APMF_API::kApproach_Hold);   // target stays 0
            prm.fval = a_radius;
            prm.posX = a_point.x;
            prm.posY = a_point.y;
            prm.posZ = a_point.z;
            d.approach = api->RequestEx(id, APMF_API::kIntent_CombatApproach, kOwnBasis, &prm);
            if (d.approach == APMF_API::kInvalidHandle) return "Harbinger refused the point approach at the call (its log says why)";
        }
        // ACCEPTED. Only now does anything of his change: one ch.24 claim per follower, ours must be the standing one, so the
        // offense approach and the give-ground step end here (a refused request above leaves them exactly as they were, which
        // is what keeps cast/Fire.cpp's "transparent" answer true).
        MoveClaim::Take(MoveClaim::Client::Disengage, MoveClaim::When::Accepted, id, "disengaging");   // offense, ground, then range (H4). Order road: the filing did it already
        // The ch.7 deny of the leg. `said` is what the start line reports.
        std::string said = "not asked";
        std::uint32_t cats = 0;
        if (a_deny == DisengageDeny::OffenseAndCast) {
            cats = APMF_API::kCombatActionCat_Offense | APMF_API::kCombatActionCat_Cast;
        } else if (a_deny == DisengageDeny::HostileOffense) {
            if (api->abiVersion >= kHostileOffenseMinAbi) {
                cats = APMF_API::kCombatActionCat_Offense;
            } else {
                // An older Harbinger denies EVERY cast under Offense, his heals included: not the deny this leg declares.
                // No claim at all, said once; never a mask that does something else than asked (principle 7).
                said = fmt::format("NOT FILED (Harbinger ABI {} < {})", api->abiVersion, kHostileOffenseMinAbi);
                if (!g_oldOffenseLogged.exchange(true))
                    spdlog::warn("[disengage] Harbinger ABI {} is older than {}: its ch.7 Offense deny also denies beneficial "
                                 "casts, which would stop a fleeing follower's own heals. A flee files NO ch.7 deny on this "
                                 "Harbinger: he runs to the point and may still swing or cast on the way (MFO itself names "
                                 "no offense during a flee). Update Harbinger for the hostile-only deny. Said once.",
                                 api->abiVersion, kHostileOffenseMinAbi);
            }
        }
        if (cats != 0) {
            const char* what = a_deny == DisengageDeny::OffenseAndCast ? "Offense|Cast (attacks and every cast)"
                                                                       : "Offense (attacks and hostile casts; his heals pass)";
            APMF_API::APMF_Param deny{};
            deny.ival = static_cast<std::int32_t>(cats);
            d.deny = api->RequestEx(id, APMF_API::kIntent_CombatAction, kOwnBasis, &deny);
            if (d.deny == APMF_API::kInvalidHandle) {
                said = fmt::format("{} REFUSED", what);
                spdlog::warn("[disengage] {:08X}: Harbinger refused the ch.7 deny {} at the call (its log says why): he "
                             "runs to the point but may still swing or cast on the way", id, what);
            } else {
                said = fmt::format("{} h={}", what, d.deny);
            }
        }
        d.point  = a_point;
        d.radius = a_radius;
        d.at     = std::chrono::steady_clock::now();
        {
            std::scoped_lock lk(g_disengageMx);
            g_drives[id] = d;
        }
        Probes::PointOpen(id, "disengage", a_point, a_radius);   // passive watch, log only
#ifdef MFO_DEV_SELFTEST
        SelfTest::RunNote(id, SelfTest::RunEv::DenyFiled, "drive", said, false, static_cast<std::uint32_t>(d.deny));
#endif
        const RE::NiPoint3 me = a_follower->GetPosition();
        spdlog::info("[disengage] {:08X} '{}': running to {:.0f},{:.0f},{:.0f} ({:.0f}u away, R {:.0f}; ch.24 {} h={}, "
                     "ch.7 deny: {})",
                     id, a_follower->GetName() ? a_follower->GetName() : "?", a_point.x, a_point.y, a_point.z,
                     me.GetDistance(a_point), a_radius, d.asOrder ? "move order" : "point+hold",
                     d.asOrder ? MoveOrderRead(id).handle : d.approach, said);
        return nullptr;
    }

    DisengageState ServiceDisengage(RE::FormID a_follower, std::string& a_why) {
        Drive d;
        {
            std::scoped_lock lk(g_disengageMx);
            const auto it = g_drives.find(a_follower);
            if (it == g_drives.end()) return DisengageState::None;
            d = it->second;
        }
        const auto* api = DisengageApi();
        if (!api || !api->GetCombatApproachState) {
            a_why = "Harbinger is gone";
            return DisengageState::Failed;
        }
        if (d.asOrder) return ServiceOrder(a_follower, d, a_why);
        APMF_API::APMF_CombatApproachInfo info{};
        info.size = sizeof(info);
        api->GetCombatApproachState(a_follower, &info);
        const auto now = std::chrono::steady_clock::now();
        const auto age = now - d.at;
        const bool ours = info.ownerHandle == d.approach;
        const bool stalled = ours && (info.state == APMF_API::kApproachState_Yielded || info.state == APMF_API::kApproachState_Leashed ||
                                      info.state == APMF_API::kApproachState_Disabled);
        bool stalledLong = false;   // timed from the first stalled lap, never from the drive's start
        {
            std::scoped_lock lk(g_disengageMx);
            const auto it = g_drives.find(a_follower);
            if (it != g_drives.end() && it->second.approach == d.approach) {
                if (!stalled) it->second.stalledAt = {};
                else if (it->second.stalledAt == std::chrono::steady_clock::time_point{}) it->second.stalledAt = now;
                else stalledLong = now - it->second.stalledAt > kStallWait;
            }
        }
        if (ours && info.state >= APMF_API::kApproachState_Arrived && info.state <= APMF_API::kApproachState_Refused) {
            a_why = EndName(info.state);
            return DisengageState::Failed;
        }
        if (!ours && age > std::chrono::milliseconds(700)) {
            a_why = "another ch.24 claim owns him (ours never applied)";
            return DisengageState::Failed;
        }
        if (ours && info.state == APMF_API::kApproachState_Holding && info.applied != 0) {
            bool first = false;
            {
                std::scoped_lock lk(g_disengageMx);
                const auto it = g_drives.find(a_follower);
                if (it != g_drives.end() && it->second.approach == d.approach && !it->second.arrived) {
                    it->second.arrived = true;
                    first = true;
                }
            }
#ifdef MFO_DEV_SELFTEST
            if (first) SelfTest::RunNote(a_follower, SelfTest::RunEv::Arrived, "drive");
#endif
            if (first)
                spdlog::info("[disengage] {:08X}: ARRIVED at the point after {:.1f} s (the engine's own inside-the-area answer; "
                             "distance {:.0f}, the area carried the bound {} time(s)). The hold keeps him inside R {:.0f}.",
                             a_follower, std::chrono::duration<float>(age).count(), info.distance, info.applied, d.radius);
            return DisengageState::Arrived;
        }
        if (stalledLong) {
            a_why = StallText(info.state);
            return DisengageState::Failed;
        }
        return DisengageState::Running;
    }

    void ReleaseDisengage(RE::FormID a_follower, const char* a_why) {
        Drive d;
        {
            std::scoped_lock lk(g_disengageMx);
            const auto it = g_drives.find(a_follower);
            if (it == g_drives.end()) return;
            d = it->second;
            g_drives.erase(it);
        }
        ReleaseBoth(d);   // the ch.7 deny, on every path; the point claim on the plain road
        if (d.asOrder) MoveOrderRunEnd(a_follower, a_why);   // what the run took over comes back, or the claim is released
#ifdef MFO_DEV_SELFTEST
        SelfTest::RunNote(a_follower, SelfTest::RunEv::DenyReleased, "drive", a_why ? a_why : "", false, static_cast<std::uint32_t>(d.deny));
#endif
        Probes::PointClose(a_follower, a_why);   // passive watch, log only
        spdlog::info("[disengage] {:08X}: drive released (ch.24 {}, ch.7 h={}; {}) after {:.1f} s{}", a_follower,
                     d.asOrder ? std::string("move order") : fmt::format("h={}", d.approach), d.deny, a_why ? a_why : "",
                     std::chrono::duration<float>(std::chrono::steady_clock::now() - d.at).count(),
                     d.arrived ? ", he had arrived" : ", he had NOT arrived");
    }

    void ClearDisengage() {
        std::scoped_lock lk(g_disengageMx);
        g_drives.clear();   // revert / load: Harbinger drops every claim of the outgoing world itself
    }

    bool FindStandPoint(RE::FormID a_origin, float a_heading, float a_distance, float a_clearance, RE::NiPoint3& a_out,
                        std::uint32_t& a_status) {
        a_status = APMF_API::kQuery_Unsupported;
        const auto* api = g_apmf.load(std::memory_order_relaxed);
        if (!api || api->abiVersion < kSpaceMinAbi) return false;
        const auto* v11 = reinterpret_cast<const APMF_API::APMF_API_v11*>(api);
        if (!v11->FindEmptySpace) return false;
        APMF_API::APMF_SpaceQuery q{};
        q.size      = sizeof(q);
        q.origin    = a_origin;
        q.heading   = a_heading;
        q.distance  = a_distance;
        q.clearance = a_clearance;
        q.maxDrop   = 0.0f;   // Harbinger's default (128)
        q.flags     = APMF_API::kSpaceFlag_UseHeading | APMF_API::kSpaceFlag_ClampToWall;
        APMF_API::APMF_SpaceResult r{};
        r.size   = sizeof(r);
        a_status = v11->FindEmptySpace(&q, &r);
        if (a_status != APMF_API::kQuery_Ok) return false;
        a_out = RE::NiPoint3{ r.x, r.y, r.z };
        return std::isfinite(r.x) && std::isfinite(r.y) && std::isfinite(r.z);
    }
}
