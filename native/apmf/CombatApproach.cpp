// apmf/CombatApproach.cpp -- the ch.24 HELD-HEAL APPROACH (ABI v19, kIntent_CombatApproach):
// MFO's client side of Harbinger's "Moving an NPC toward someone in a fight"
// (Harbinger Docs/INTEGRATION.md). ClickUp 86e3h871c. marth 2026-09-30: "If anything, instead
// of a cap it should do loots moveto towards the actor." The shape mirrors apmf/PursuitLeash.cpp.
//
// WHAT MFO DECLARES: X = the heal's RECIPIENT, R = Config::g_healApproachRadius
// (fHealApproachRadius), ival = kApproach_Hold (stay close until MFO releases). Harbinger owns ONLY
// the in-combat movement facet: the follower's combat area is bounded to (X, R), so the engine's own
// Return-To-Combat-Area behaviour walks him toward X while attacks, casts on both hands, target
// choice and blocking keep running. The held heal itself is unchanged: it stays held (no cap), the
// claim on the hand stands and the engine fires it when sight returns.
//
// WHO CALLS IT: cast/HealRoad.cpp NoteLosHold files the claim when the held heal's own-ray verdict is
// Occluded on two agreeing reads; it is released when sight returns, when the heal on that hand ends
// (HealHandEnded), on retreat start / combat end / dismissal / MFO off (Scheduler, Followers), and on
// load / revert (ClearTransientState). ONE claim per follower: a second hand's occluded recipient does
// not file a second claim; the same hand's NEW recipient Repoints.
//
// LOOP GUARD: a claim Harbinger ENDS with EngineDropped / TargetLost / Refused, one it reports
// Leashed (MFO's ch.23 leash excludes every point within R of X -- logged, never fought) or one that
// never goes live is released and its recipient is blocked for the rest of the fight (the sweep reads
// GetCombatApproachState for the reason; the block clears when the fight ends). Harbinger absent /
// older than v19 / the seat refused = no approach: exactly as before.
// Threads: the pump's AddTask worker for everything but ClearHealApproaches (the drained-pump load
// window); its OWN mutex, never g_mx (same lock-order note as apmf/PursuitLeash.cpp).
#include "APMFBridge.h"
#include "APMFBridge_internal.h"
#include "APMF_API.h"
#include "Config.h"
#include "cast/Actuation.h"   // HealStandsOnHand -- the sweep's "its heal ended elsewhere" test
#include "Packages.h"   // IsRetreating -- the sweep's retreat backstop

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <spdlog/spdlog.h>

namespace MFO::APMFBridge {

    namespace {
        constexpr std::uint32_t kApproachMinAbi = 19;   // the ABI that first serves intent 24

        // Same never-live floor as the sibling tables (see apmf/ReentryDeny.cpp, PursuitLeash.cpp).
        constexpr std::uint32_t kApproachNeverLiveSweeps = 15;
        // Heartbeat while a claim is Approaching / Holding: distance falling is the proof.
        constexpr std::chrono::milliseconds kApproachBeatMs{ 5000 };   // MFO-B231 F5b: was 1500; state changes (seq) still log at once
        // A claim Harbinger ended with CombatEnded is not re-filed for this long (one re-file per few seconds).
        constexpr std::chrono::seconds kApproachRefileGap{ 4 };

        // marth 2026-10-06 (closes MFO-B234): "without line of sight it stops the actual cast and healing, but
        // without full health its still active in harbinger and will restart the second line of sight is
        // restored, which wont be long because losing LOS restarts the healing moveto." The ch.24 bound is
        // (X, R): a follower already inside R is "Holding" and never moves, so an occluded recipient inside R
        // would be waited on forever. While the heal is held through lost sight the bound is therefore TIGHTENED:
        // R' = min(fHealApproachRadius, max(kApproachMinRadius, 0.6 x the current distance)), filed with the
        // claim and Repointed (every kApproachTightenGap) while the state reads Holding and sight is still lost.
        // Occlusion thus counts as "not arrived": he keeps closing until sight returns (the claim is then
        // released, as before) or the floor is reached.
        constexpr float                    kApproachMinRadius = 128.0f;
        constexpr float                    kApproachTightenFrac = 0.6f;
        constexpr std::chrono::seconds     kApproachTightenGap{ 3 };
        // marth 2026-10-11 (MFO-B234 / MFO-B238 R1): held at the floor (cannot tighten further) with sight still
        // lost for this long, the approach counts as BLOCKED (the same bar as the never-fired bound's 5 s line).
        constexpr std::chrono::seconds     kApproachFloorGiveUp{ 5 };

        float TightRadius(RE::FormID a_follower, RE::FormID a_recipient, float a_radius) {
            const auto* f = RE::TESForm::LookupByID<RE::Actor>(a_follower);
            const auto* r = RE::TESForm::LookupByID<RE::Actor>(a_recipient);
            if (!f || !r) return a_radius;
            const float d = f->GetPosition().GetDistance(r->GetPosition());
            return std::min(a_radius, std::max(kApproachMinRadius, kApproachTightenFrac * d));
        }

        struct ApproachClaim {
            std::chrono::steady_clock::time_point lastTighten{};
            APMF_API::Handle handle         = APMF_API::kInvalidHandle;
            std::size_t      hand           = 0;      // the hand whose held heal filed it
            RE::FormID       recipient      = 0;      // X as last sent
            float            radius         = 0.0f;
            std::uint32_t    unpausedSweeps = 0;
            bool             everLive       = false;
            std::uint32_t    lastSeq        = 0;      // GetCombatApproachState's seq at the last log
            std::chrono::steady_clock::time_point floorSince{};   // Holding with R at the floor since (zero = not)
            std::chrono::steady_clock::time_point lastBeat{};
        };
        std::mutex                                                          g_approachMx;
        std::unordered_map<RE::FormID, ApproachClaim>                       g_approach;   // guarded by g_approachMx
        // follower -> recipients Harbinger gave up on / refused / never served THIS fight.
        std::unordered_map<RE::FormID, std::unordered_set<RE::FormID>>      g_approachBlocked;   // guarded by g_approachMx
        // follower -> recipients whose approach was just given up AT THE FLOOR (also in g_approachBlocked); the
        // held heal takes the entry once (HealApproachStuckTake) and releases with `approach-blocked`.
        std::unordered_map<RE::FormID, std::unordered_set<RE::FormID>>      g_approachStuck;     // guarded by g_approachMx

        // follower -> earliest time a new claim may be filed (after a CombatEnded end).
        std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> g_approachRefileAfter;   // guarded by g_approachMx

        std::atomic<bool> g_approachSeatRefused{ false };   // session-stable, like the ch.21 / ch.22 / ch.23 tables

        const APMF_API::APMF_API_v19* ApproachApi() {
            auto* api = g_apmf.load(std::memory_order_relaxed);
            if (!api || api->abiVersion < kApproachMinAbi) return nullptr;
            return reinterpret_cast<const APMF_API::APMF_API_v19*>(api);
        }

        bool ApproachGamePaused() {
            auto* ui = RE::UI::GetSingleton();
            return ui && ui->GameIsPaused();
        }

        const char* StateWord(std::uint32_t a_state) {
            switch (a_state) {
            case APMF_API::kApproachState_None:          return "NONE";
            case APMF_API::kApproachState_Waiting:       return "WAITING (not in combat)";
            case APMF_API::kApproachState_Approaching:   return "APPROACHING";
            case APMF_API::kApproachState_Holding:       return "HOLDING";
            case APMF_API::kApproachState_Yielded:       return "YIELDED (a HOLD POSITION package owns the area)";
            case APMF_API::kApproachState_Disabled:      return "DISABLED (fleeing / not high process)";
            case APMF_API::kApproachState_Leashed:       return "LEASHED (the ch.23 leash excludes every point in R)";
            case APMF_API::kApproachState_Arrived:       return "ARRIVED";
            case APMF_API::kApproachState_TargetLost:    return "TARGET LOST";
            case APMF_API::kApproachState_CombatEnded:   return "COMBAT ENDED";
            case APMF_API::kApproachState_EngineDropped: return "ENGINE DROPPED (its own path to X failed)";
            case APMF_API::kApproachState_ActorGone:     return "ACTOR GONE";
            case APMF_API::kApproachState_Released:      return "RELEASED";
            case APMF_API::kApproachState_Refused:       return "REFUSED";
            default:                                     return "?";
            }
        }

        APMF_API::APMF_CombatApproachInfo ReadState(const APMF_API::APMF_API_v19* a_api, RE::FormID a_follower) {
            APMF_API::APMF_CombatApproachInfo info{};
            info.size = sizeof(info);
            if (a_api->GetCombatApproachState) a_api->GetCombatApproachState(a_follower, &info);
            return info;
        }

        bool IsEndState(std::uint32_t a_state) {
            return a_state >= APMF_API::kApproachState_Arrived && a_state <= APMF_API::kApproachState_Refused;
        }

        // A reason that must not be answered by filing the same recipient again in this fight.
        bool BlocksRecipient(std::uint32_t a_state) {
            return a_state == APMF_API::kApproachState_EngineDropped ||
                   a_state == APMF_API::kApproachState_TargetLost ||
                   a_state == APMF_API::kApproachState_Leashed ||
                   a_state == APMF_API::kApproachState_Refused;
        }
    }

    bool HealApproachStands(RE::FormID a_follower) {
        std::scoped_lock lock(g_approachMx);
        const auto it = g_approach.find(a_follower);
        return it != g_approach.end() && it->second.handle != APMF_API::kInvalidHandle;
    }

    void ServiceHealApproach(RE::FormID a_follower, std::size_t a_hand, RE::FormID a_recipient) {
        const auto* api = ApproachApi();
        if (!api || g_approachSeatRefused.load(std::memory_order_relaxed)) return;
        if (a_follower == 0 || a_recipient == 0 || a_recipient == a_follower) return;
        // ONE ch.24 claim per follower: who yields and who is released is the table's (apmf/MoveClaim.h). Here, on every call and
        // BEFORE g_approachMx is taken, that is the offense approach. Nothing outranks the heal today, so the ask refuses nothing.
        if (MoveClaim::Ask(MoveClaim::Client::Heal, MoveClaim::When::Entry, a_follower)) return;
        MoveClaim::Take(MoveClaim::Client::Heal, MoveClaim::When::Entry, a_follower, "a held heal needs the ch.24 approach");
        const float radius = Config::g_healApproachRadius.load();
        if (!(radius > 0.0f) || !std::isfinite(radius)) return;   // Harbinger refuses these; never send one

        std::scoped_lock lock(g_approachMx);
        const auto it = g_approach.find(a_follower);
        if (const auto bit = g_approachBlocked.find(a_follower);
            bit != g_approachBlocked.end() && bit->second.count(a_recipient)) {
            // The loop guard: Harbinger gave up on this recipient this fight. A claim on THIS hand that still
            // names the OLD recipient must not keep its bound standing while the hand is aimed elsewhere.
            if (it != g_approach.end() && it->second.hand == a_hand && it->second.recipient != a_recipient) {
                const RE::FormID old = it->second.recipient;
                const auto h = it->second.handle;
                g_approach.erase(it);
                if (h != APMF_API::kInvalidHandle) api->Release(h);   // APMF's lock only, never g_mx
                spdlog::info("[heal-approach] {:08X}: ch.24 approach to {:08X} released (the hand's recipient is now "
                             "{:08X}, which Harbinger gave up on this fight)", a_follower, old, a_recipient);
            }
            return;
        }
        if (it == g_approach.end()) {
            if (const auto rit = g_approachRefileAfter.find(a_follower);
                rit != g_approachRefileAfter.end() && std::chrono::steady_clock::now() < rit->second)
                return;   // CombatEnded just ended one: not more than one re-file per few seconds
        }
        if (it == g_approach.end()) {
            // batch I F1 (re-check of b0b7bb0): the spell-range close is the EARLIER same-basis claim and would keep the channel, so it ends
            // HERE, on the branch that really files a heal approach, never on the early returns above (no approach is filed there, and the
            // close would re-file every lap). The nesting g_approachMx -> g_rangeMx is safe: apmf/RangeApproach.cpp never takes g_approachMx
            // while holding g_rangeMx (it asks the table before its lock) and ReleaseRangeClose calls Harbinger outside its own.
            MoveClaim::Take(MoveClaim::Client::Heal, MoveClaim::When::File, a_follower, "a held heal needs the ch.24 approach");
            // M-1: the held heal wins over a strict order too (plan 3). Same branch, same reason: only where a heal approach is really
            // filed. g_approachMx -> g_orderMx is safe: MoveOrder.cpp's g_orderMx is a leaf and it never takes g_approachMx.
            MoveOrderClear(a_follower, "a held heal needs the ch.24 approach");
            APMF_API::APMF_Param prm{};
            prm.target = a_recipient;                 // X
            prm.fval   = TightRadius(a_follower, a_recipient, radius);   // R, game units (tightened: see kApproachMinRadius)
            prm.ival   = APMF_API::kApproach_Hold;    // stay close: MFO releases when sight returns
            const APMF_API::Handle h = api->RequestEx(a_follower, APMF_API::kIntent_CombatApproach, kOwnBasis, &prm);
            if (h == APMF_API::kInvalidHandle) {
                if (!g_approachSeatRefused.exchange(true)) {
                    spdlog::warn("[heal-approach] Harbinger REFUSED the ch.24 combat approach for {:08X} at the "
                                 "call: no held-heal approach this session (VR, a runtime other than 1.6.1170 / 1.6.1179 / "
                                 "1.5.97 / 1.7.104, [CombatApproach] bCombatApproach=0 in APMF.ini, or its address "
                                 "self-check; APMF's '[ch.24]' line names it). The held heal still waits.",
                                 a_follower);
                }
                return;
            }
            ApproachClaim c{};
            c.handle    = h;
            c.hand      = a_hand;
            c.recipient = a_recipient;
            c.radius    = prm.fval;
            c.lastTighten = std::chrono::steady_clock::now();
            g_approach.emplace(a_follower, c);
            spdlog::info("[heal-approach] {:08X}: ch.24 combat approach CLAIMED (h={}, X {:08X}, R {:.0f}, Hold) "
                         "-- the held heal on the {} hand stays held; he walks toward the recipient",
                         a_follower, h, a_recipient, prm.fval, a_hand == 0 ? "LEFT" : "RIGHT");
            return;
        }
        auto& c = it->second;
        if (c.handle == APMF_API::kInvalidHandle) return;
        if (c.hand != a_hand) return;                 // ONE claim per follower: the first hand's recipient owns it
        if (c.recipient == a_recipient) {
            // Sight is still lost and he is inside the bound (Holding): close in (see kApproachMinRadius).
            const auto now = std::chrono::steady_clock::now();
            if (now - c.lastTighten < kApproachTightenGap) return;
            if (ReadState(api, a_follower).state != APMF_API::kApproachState_Holding) { c.floorSince = {}; return; }   // still walking
            const float r2 = TightRadius(a_follower, a_recipient, radius);
            if (r2 >= c.radius - 1.0f) {
                // AT THE FLOOR, Holding, sight still lost (marth 2026-10-11, MFO-B234 / B238 R1): he cannot
                // close in any further. After kApproachFloorGiveUp the approach is counted BLOCKED.
                if (c.floorSince == std::chrono::steady_clock::time_point{}) { c.floorSince = now; return; }
                if (now - c.floorSince < kApproachFloorGiveUp) return;
                spdlog::info("[heal-approach] {:08X}: ch.24 approach to {:08X} is BLOCKED at the floor (R {:.0f}, "
                             "Holding, sight still lost for {} s) -- released and not re-filed for him this fight; "
                             "the held heal is released (approach-blocked) and may claim again",
                             a_follower, a_recipient, c.radius,
                             std::chrono::duration_cast<std::chrono::seconds>(now - c.floorSince).count());
                g_approachBlocked[a_follower].insert(a_recipient);
                g_approachStuck[a_follower].insert(a_recipient);
                const auto h = c.handle;
                g_approach.erase(it);   // c is dead past here
                api->Release(h);        // APMF's lock only, never g_mx
                return;
            }
            c.floorSince = {};
            APMF_API::APMF_Param tp{};
            tp.target = a_recipient;
            tp.fval   = r2;
            tp.ival   = APMF_API::kApproach_Hold;
            api->Repoint(c.handle, &tp);
            spdlog::info("[heal-approach] {:08X}: ch.24 approach to {:08X} TIGHTENED R {:.0f} -> {:.0f} (inside the "
                         "bound but sight is still lost: the heal's move-to restarts)",
                         a_follower, a_recipient, c.radius, r2);
            c.radius      = r2;
            c.lastTighten = now;
            c.lastSeq     = 0;
            return;
        }
        APMF_API::APMF_Param prm{};
        prm.target = a_recipient;
        prm.fval   = TightRadius(a_follower, a_recipient, radius);
        prm.ival   = APMF_API::kApproach_Hold;
        api->Repoint(c.handle, &prm);
        spdlog::info("[heal-approach] {:08X}: ch.24 combat approach X {:08X} -> {:08X} (Repoint, h={}, R {:.0f})",
                     a_follower, c.recipient, a_recipient, c.handle, prm.fval);
        c.recipient = a_recipient;
        c.radius    = prm.fval;
        c.lastTighten = std::chrono::steady_clock::now();
        c.floorSince  = {};
        c.lastSeq   = 0;
    }

    bool HealApproachBlocked(RE::FormID a_follower, RE::FormID a_recipient) {
        if (!ApproachApi() || g_approachSeatRefused.load(std::memory_order_relaxed)) return true;
        std::scoped_lock lock(g_approachMx);
        const auto bit = g_approachBlocked.find(a_follower);
        return bit != g_approachBlocked.end() && bit->second.count(a_recipient) != 0;
    }

    bool HealApproachStuckTake(RE::FormID a_follower, RE::FormID a_recipient) {
        std::scoped_lock lock(g_approachMx);
        const auto it = g_approachStuck.find(a_follower);
        if (it == g_approachStuck.end()) return false;
        const bool had = it->second.erase(a_recipient) != 0;
        if (it->second.empty()) g_approachStuck.erase(it);
        return had;
    }

    void ReleaseHealApproach(RE::FormID a_follower, const char* a_why, std::size_t a_hand, bool a_fightOver) {
        APMF_API::Handle h = APMF_API::kInvalidHandle;
        RE::FormID       x = 0;
        {
            std::scoped_lock lock(g_approachMx);
            if (a_fightOver) { g_approachBlocked.erase(a_follower); g_approachStuck.erase(a_follower); g_approachRefileAfter.erase(a_follower); }
            const auto it = g_approach.find(a_follower);
            if (it == g_approach.end()) return;
            if (a_hand != kApproachAnyHand && it->second.hand != a_hand) return;   // another hand's claim stands
            h = it->second.handle;
            x = it->second.recipient;
            g_approach.erase(it);
        }
        if (auto* api = g_apmf.load(std::memory_order_relaxed); api && h != APMF_API::kInvalidHandle)
            api->Release(h);   // no-op on an ended claim
        spdlog::info("[heal-approach] {:08X}: ch.24 combat approach to {:08X} released ({})", a_follower, x, a_why);
    }

    // Tick()'s pass (declared in APMFBridge_internal.h). Takes g_approachMx itself; g_mx NOT held.
    void SweepHealApproaches() {
        const auto* api = ApproachApi();
        if (!api) return;
        std::vector<RE::FormID> retreating;
        std::vector<std::pair<RE::FormID, std::size_t>> standing;   // (follower, hand) to re-check below
        {
            std::scoped_lock lock(g_approachMx);
            if (g_approach.empty()) return;
            const bool paused = ApproachGamePaused();
            const auto now    = std::chrono::steady_clock::now();
            std::vector<RE::FormID> done;
            for (auto& [fid, c] : g_approach) {
                if (Packages::IsRetreating(fid)) { retreating.push_back(fid); continue; }
                if (c.handle == APMF_API::kInvalidHandle) continue;
                const bool live = api->IsClaimLive(c.handle);
                if (!live && !c.everLive && (paused || ++c.unpausedSweeps <= kApproachNeverLiveSweeps)) continue;
                const auto info = ReadState(api, fid);
                if (live) {
                    c.everLive = true;
                    if (info.ownerHandle == c.handle && info.state == APMF_API::kApproachState_Leashed) {
                        spdlog::info("[heal-approach] {:08X}: ch.24 approach to {:08X} is LEASHED by MFO's ch.23 "
                                     "pursuit leash (no point within R {:.0f} of him lies inside it) -- not "
                                     "fought; released and not re-filed for him this fight, the held heal waits",
                                     fid, c.recipient, c.radius);
                        g_approachBlocked[fid].insert(c.recipient);
                        api->Release(c.handle);
                        c.handle = APMF_API::kInvalidHandle;
                        done.push_back(fid);
                        continue;
                    }
                    if (info.seq != c.lastSeq || now - c.lastBeat >= kApproachBeatMs) {
                        if (info.state == APMF_API::kApproachState_Approaching ||
                            info.state == APMF_API::kApproachState_Holding ||
                            info.seq != c.lastSeq) {
                            spdlog::info("[heal-approach] {:08X}: ch.24 {} -> {:08X}: distance {:.0f} / R {:.0f} "
                                         "(engine {}, area carried the bound {} time(s))",
                                         fid, StateWord(info.state), c.recipient, info.distance, info.radius,
                                         info.engineInside == 2 ? "INSIDE" : info.engineInside == 1 ? "OUTSIDE" : "unseen",
                                         info.applied);
                        }
                        c.lastSeq  = info.seq;
                        c.lastBeat = now;
                    }
                    standing.emplace_back(fid, c.hand);
                    continue;
                }
                // Not live: Harbinger ended it (or it never went live). The state is THIS claim's only when
                // its ownerHandle says so; a never-live claim whose own end state is already readable took
                // the ended branch (it did go live and end between two sweeps).
                const bool ours = info.ownerHandle == c.handle;
                if (!c.everLive && !(ours && IsEndState(info.state))) {
                    spdlog::warn("[heal-approach] {:08X}: ch.24 approach to {:08X} NEVER WENT LIVE (h={}, {} unpaused "
                                 "sweeps) -- released; not re-filed for him this fight. APMF's log should say why.",
                                 fid, c.recipient, c.handle, c.unpausedSweeps);
                    g_approachBlocked[fid].insert(c.recipient);
                } else {
                    const bool block = ours && BlocksRecipient(info.state);
                    if (ours && info.state == APMF_API::kApproachState_CombatEnded)
                        g_approachRefileAfter[fid] = now + kApproachRefileGap;
                    spdlog::info("[heal-approach] {:08X}: ch.24 approach to {:08X} ENDED BY HARBINGER: {} (distance "
                                 "{:.0f} / R {:.0f}, h={}){}",
                                 fid, c.recipient, StateWord(info.state), info.distance, info.radius, c.handle,
                                 block ? " -- not re-filed for him this fight" : "");
                    if (block) g_approachBlocked[fid].insert(c.recipient);
                }
                api->Release(c.handle);
                c.handle = APMF_API::kInvalidHandle;
                done.push_back(fid);
            }
            for (const auto fid : done) g_approach.erase(fid);
        }
        for (const auto fid : retreating) ReleaseHealApproach(fid, "retreating", kApproachAnyHand, false);
        // F1: a heal that ended OUTSIDE the heal road (the bridge's per-hand expiry after the ally was healed
        // by a potion or another healer, ComposedCast::End on the cannot-act path) never reaches HealHandEnded.
        // g_approachMx is dropped here: HealStandsOnHand takes the bridge's g_mx.
        for (const auto& [fid, hand] : standing)
            if (!Actuation::HealStandsOnHand(fid, hand))
                ReleaseHealApproach(fid, "its heal ended outside the heal road (expiry / cannot-act / healed elsewhere)",
                                    hand, false);
    }

    void ClearHealApproaches() {
        auto* api = g_apmf.load(std::memory_order_relaxed);
        std::scoped_lock lock(g_approachMx);
        for (auto& [fid, c] : g_approach)
            if (api && c.handle != APMF_API::kInvalidHandle) api->Release(c.handle);
        g_approach.clear();
        g_approachBlocked.clear();
        g_approachStuck.clear();
        g_approachRefileAfter.clear();
    }

}
