// cast/BuffRoad.cpp -- THE ANIMATED SELF-BUFF CLAIM ROAD (feat/mfo-remaining-cast-kinds, batch A
// release gate "remaining in-combat cast kinds animated", ClickUp 86e3h87hd, checklist R6 / R8).
//
// WHAT IT IS. A cast_self of a NON-heal, NON-offense (Buff-kind) spell whose engine caster ROW
// exists natively -- Armor (Oakflesh / Stoneflesh class), Cloak, Invisibility, BoundItem (bound
// weapons) and Ward -- is a ch.8b cast claim (target 0, LEFT hand), cast by the follower's OWN AI,
// animated, exactly like the heal claim road (cast/HealRoad.cpp) but with none of the heal-only
// machinery (no recipient, no health bar). The claim is the SAME RequestCast claim every offense
// cast makes (APMFBridge::ClaimOffenseCast); the spell goes into the LEFT hand with Loadout::Prepare
// (the proven "once equipped it never failed" half) and consent is latched, as on every other claim.
//
// WHY THESE ROWS NEED NO NEW SEAT (the original scope; Harbinger Docs/STATUS.md "What the engine does", read from APMF main 7fd5908).
// The engine builds a caster only for a spell whose highest-scoring effect has a row in its 23-row
// table. A SELF-delivery spell keys its own row natively (no seat 0 needed). Harbinger seats WHETHER /
// WHERE / HOW LONG (0x06 / 0x0A / 0x07 / 0x0D) on the Restore and Offensive casters ONLY; 0x0F (the
// equip gate) covers every item type. So for Armor / Cloak / Invisibility / BoundItem / Ward the claim
// admits the item and the type's OWN CheckStartCast decides when it fires. That is ENGINE TIMING, not
// a Harbinger answer, and it is UNPROVEN until the `[ctcensus]` verdicts exist (Harbinger STATUS
// "Q-L"). It is NEVER masked: a claim that does not fire stays loud through the same `[cfc]`
// silent-claim warning every claim has, and nothing re-routes it to the direct road.
//
// FROM feat/mfo-claim-road-summon-ally-rowless (Harbinger main ff2f884 seats 0x06 / 0x07 / 0x0A / 0x0D on
// Ward, Summon, Cloak, Light, Invisibility, BoundItem, Armor and Script) the road also serves, behind
// APMFBridge::CastSeatsSupported() (ABI >= 19: no capability bit exists, see its note):
//   * SUMMON / REANIMATE (a placement spell, target 0): Harbinger places it natively; the engine decides
//     WHETHER (a Reanimate needs a corpse it finds itself, so a claim that never fires is the
//     never-fired release's case, F1 below). "Up" is SummonGate (cast/Summon.cpp: live / landing / the
//     summon LIMIT), made on the main thread like every up-read here.
//   * ROWLESS spells (Muffle, fortify / resist, Night Eye, Detect Life, cures, Courage ...): claimed
//     normally, served by Harbinger's Script row ("served as Script" on its side). An INSTANT rowless spell
//     has no effect to read, so its claim ends once a fire is observed (one cast per claim).
//   * LIGHT: a kSelf Candlelight now rides the claim (Harbinger's 0x06 also requires "not already
//     applied", which bounds the 55-light spam of 2026-08-19). Aimed / targeted Light (Magelight) and any
//     ambiguous (rowApprox) row with any candidate outside Harbinger's bounded allow-list stay direct.
//   * A BUFF AT AN ALLY OR THE PLAYER (a_recipient): claim target = the recipient (ClaimOffenseCast), the
//     delivery-flip proxy + seat 0 key the row and 0x0A / 0x0D aim at the recipient. One claim at a time on
//     the LEFT hand; AUTO's beneficial fan (cast/Auto.cpp) is a SERIES, lowest HP first, each recipient
//     handed to CastOn. The heal road's second-recipient RIGHT hand is NOT reused (it would need
//     HealRoad surgery); a buff's recipients take the LEFT in turn.
// Below ABI 19 those kinds keep the direct road with one `[buff]` line (DirectNoCap): on an older Harbinger such
// a claim never fires and the never-fired release has no direct fallback, so claiming there would silently
// stop the cast. A self Armor / Cloak / Invisibility / BoundItem / Ward claim needs none of it (native rows).
// A concentration cast at another recipient keeps its own claim road (cast/DirectTarget.cpp).
//
// Worker-serial (#4), like every cast-road decision: the log dedup and the channel ledger are
// unlocked on purpose.
#include "Direct_internal.h"   // Actuation_internal.h + LogApmfRefusal
#include "ComposedCast.h"
#include "Loadout.h"
#include "MainThread.h"
#include <cstring>
#include <unordered_set>
#include "Runtime.h"
#include "apmf/APMFBridge.h"
#include "apmf/CastGuardBits.h"   // MFO-B872 11: BlastStands
#include "SeatRows.h"   // ABI v47 FireOnceServed
#include "iaus/Prune.h"   // SummonHoldsCastChannel

namespace MFO::Actuation {

    // The pure table's order is EngineRow's ordinal (SeatRows::kEngineRowBit), and its bits are the header's.
    static_assert(static_cast<std::uint32_t>(EngineRow::Reanimate) == SeatRows::kReanimateRow && SeatRows::kReanimateRow == 16);
    static_assert(static_cast<std::uint32_t>(EngineRow::NoRow) == 0 && static_cast<std::uint32_t>(EngineRow::Unknown) == 1 &&
                  static_cast<std::uint32_t>(EngineRow::Offensive) == 2 && static_cast<std::uint32_t>(EngineRow::Restore) == 3 &&
                  static_cast<std::uint32_t>(EngineRow::Stagger) == 4 && static_cast<std::uint32_t>(EngineRow::Paralyze) == 7 &&
                  static_cast<std::uint32_t>(EngineRow::Script) == 8 && static_cast<std::uint32_t>(EngineRow::Armor) == 15);
    static_assert(SeatRows::kEngineRowBit[static_cast<int>(EngineRow::Restore)]    == APMF_API::kCastSeat_Restore &&
                  SeatRows::kEngineRowBit[static_cast<int>(EngineRow::Offensive)]  == APMF_API::kCastSeat_Offensive &&
                  SeatRows::kEngineRowBit[static_cast<int>(EngineRow::Script)]     == APMF_API::kCastSeat_Script &&
                  SeatRows::kEngineRowBit[static_cast<int>(EngineRow::NoRow)]      == APMF_API::kCastSeat_Script &&
                  SeatRows::kEngineRowBit[static_cast<int>(EngineRow::Ward)]       == APMF_API::kCastSeat_Ward &&
                  SeatRows::kEngineRowBit[static_cast<int>(EngineRow::Summon)]     == APMF_API::kCastSeat_Summon &&
                  SeatRows::kEngineRowBit[static_cast<int>(EngineRow::Cloak)]      == APMF_API::kCastSeat_Cloak &&
                  SeatRows::kEngineRowBit[static_cast<int>(EngineRow::Light)]      == APMF_API::kCastSeat_Light &&
                  SeatRows::kEngineRowBit[static_cast<int>(EngineRow::Invisibility)] == APMF_API::kCastSeat_Invisibility &&
                  SeatRows::kEngineRowBit[static_cast<int>(EngineRow::BoundItem)]  == APMF_API::kCastSeat_BoundItem &&
                  SeatRows::kEngineRowBit[static_cast<int>(EngineRow::Armor)]      == APMF_API::kCastSeat_Armor &&
                  SeatRows::kEngineRowBit[static_cast<int>(EngineRow::Stagger)]    == APMF_API::kCastSeat_Stagger &&
                  SeatRows::kEngineRowBit[static_cast<int>(EngineRow::Disarm)]     == APMF_API::kCastSeat_Disarm &&
                  SeatRows::kEngineRowBit[static_cast<int>(EngineRow::TargetEffect)] == APMF_API::kCastSeat_TargetEffect &&
                  SeatRows::kEngineRowBit[static_cast<int>(EngineRow::Paralyze)]   == APMF_API::kCastSeat_Paralyze &&
                  SeatRows::kEngineRowBit[static_cast<int>(EngineRow::Reanimate)]  == APMF_API::kCastSeat_Reanimate);

#ifdef MFO_DEV_SELFTEST
    namespace {
        std::mutex g_devBuffMx;   // leaf lock
        std::unordered_map<RE::FormID, std::pair<std::uint32_t, std::uint32_t>> g_devBuff;   // spell -> { claims filed, casts landed }
        void DevNoteBuffClaim(RE::FormID a_spell) { std::scoped_lock lk(g_devBuffMx); ++g_devBuff[a_spell].first; }
        void DevNoteBuffLanded(RE::FormID a_spell) { std::scoped_lock lk(g_devBuffMx); ++g_devBuff[a_spell].second; }
    }
    std::uint32_t DevBuffClaimCount(RE::FormID a_spell) {
        std::scoped_lock lk(g_devBuffMx);
        const auto it = g_devBuff.find(a_spell);
        return it == g_devBuff.end() ? 0 : it->second.first;
    }
    std::uint32_t DevBuffLandedCount(RE::FormID a_spell) {
        std::scoped_lock lk(g_devBuffMx);
        const auto it = g_devBuff.find(a_spell);
        return it == g_devBuff.end() ? 0 : it->second.second;
    }
#endif

    namespace {

        bool BuffYieldLeft(RE::Actor* a_actor, RE::TESBoundObject** a_left, RE::TESBoundObject** a_right) {
            return YieldForcedLeftHand(a_actor, "a self-buff cast claim is taking the left hand", false, a_left, a_right);
        }

        // One line per (follower, spell, road) per 15 s -- a road that answers every lap must not flood.
        std::unordered_map<std::uint64_t, std::pair<std::uint8_t, std::chrono::steady_clock::time_point>> g_roadLog;
        bool RoadLogDue(RE::FormID a_fid, RE::FormID a_spell, BuffRoad a_road) {
            const auto now = std::chrono::steady_clock::now();
            auto& e = g_roadLog[(static_cast<std::uint64_t>(a_fid) << 32) | a_spell];
            if (e.first == static_cast<std::uint8_t>(a_road) && now - e.second < std::chrono::seconds(15))
                return false;
            e = { static_cast<std::uint8_t>(a_road), now };
            return true;
        }

        // THE "BUFF IS UP" READ IS MADE ON THE MAIN THREAD (review F6): HasMagicEffect walks the live
        // active-effect list, which the engine mutates on the main thread, so the worker never reads
        // it. MainThread::Post makes the read and LATCHES the verdict per (recipient, spell) under
        // g_upMx; the worker reads the latch (the heal road's proxy-check shape, HealRoad.cpp
        // ProxyUnlearnedRelease). STALE-WHILE-REVALIDATE (review R2-3, principle 9): the worker always
        // gets the LAST verdict, or Unknown when there has never been one; a verdict older than
        // kUpRefresh only posts a fresh read and is never discarded for its age (a party whose service
        // lap exceeds any fixed window would otherwise never see a fresh verdict). At most one read is
        // pending per key. ResetBuffRoad clears it all.
        // The RECIPIENT is the actor the effect lands on (the follower for a self buff, the ally or the
        // player for a buff at one). A SUMMON / REANIMATE spell's "up" is SummonGate on the caster
        // (live, landing, or the summon LIMIT: Blocked), not a magic effect on the recipient.
        constexpr auto kUpRefresh = std::chrono::milliseconds(2000);
        enum class Up : std::uint8_t { Unknown, No, Yes, Blocked };   // Blocked: a summon the list's limit refuses
        struct UpLatch { bool pending = false; Up up = Up::Unknown; std::chrono::steady_clock::time_point at{}; };
        std::mutex                                    g_upMx;
        std::unordered_map<std::uint64_t, UpLatch>    g_up;   // under g_upMx

        // (recipient, spell): one id for "this spell on this actor", the key of every per-spell set below.
        constexpr std::uint64_t SK(RE::FormID a_recipient, RE::FormID a_spell) {
            return (static_cast<std::uint64_t>(a_recipient) << 32) | a_spell;
        }

        Up BuffUp(RE::Actor* a_recipient, RE::SpellItem* a_spell, bool a_placement) {
            const auto rid = a_recipient->GetFormID();
            const auto sid = a_spell->GetFormID();
            const std::uint64_t key = SK(rid, sid);
            Up out = Up::Unknown;
            bool post = false;
            {
                std::scoped_lock lock(g_upMx);
                auto& l = g_up[key];
                const bool seen = l.at.time_since_epoch().count() != 0;
                if (seen) out = l.up;
                if (!l.pending && (!seen || std::chrono::steady_clock::now() - l.at >= kUpRefresh)) {
                    l.pending = true;
                    post = true;
                }
            }
            if (post)
                MainThread::Post([rid, sid, key, a_placement] {
                    Up up = Up::No;
                    auto* a  = RE::TESForm::LookupByID<RE::Actor>(rid);
                    auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(sid);
                    if (a && sp) {
                        if (a_placement) {
                            // a summon / reanimate: the CASTER's own gate (the recipient is the caster)
                            switch (SummonGate(a, sp).v) {
                            case SummonGateVerdict::Clear: up = Up::No; break;
                            case SummonGateVerdict::Limit: up = Up::Blocked; break;
                            default:                       up = Up::Yes; break;   // live or landing
                            }
                        } else {
                            auto* ei   = sp->GetCostliestEffectItem();
                            auto* mgef = ei ? ei->baseEffect : nullptr;
                            auto* mt   = a->AsMagicTarget();
                            up = (mgef && mt && mt->HasMagicEffect(mgef)) ? Up::Yes : Up::No;
                        }
                    }
                    std::scoped_lock lock(g_upMx);
                    auto it = g_up.find(key);
                    if (it == g_up.end()) return;   // reset while the read was queued: dropped
                    it->second = { false, up, std::chrono::steady_clock::now() };   // pending cleared
                });
            return out;
        }

        // A claim that never fired is RELEASED once and then HELD OFF (review F1): per follower, the
        // spells whose claim NEVER fired this fight (a set, review R2-4: two rules must not ping-pong).
        // A spell stays transparent until a state change: the follower loses its CombatController or
        // ClearCastLock(follower) (combat end, dismiss), or the load reverts (ResetBuffRoad). The
        // g_unsightedCharge pattern. Worker-serial (#4).
        std::unordered_map<RE::FormID, std::unordered_set<std::uint64_t>> g_neverFired;   // follower -> SK(recipient, spell)

        // BUFFROAD'S OWN "FIRED THIS FIGHT" SET (review R3-1): the [cfc] watch's `observed` latch is
        // wiped by six things (EndBuffClaim's own watch clear, WatchArmed's re-arm for another spell,
        // APMFBridge::Tick's expiry sweep, the Scheduler's ClearWatch, dismissal, End/EndHand), so it
        // is not a fight-wide record. A spell is inserted whenever a fire is observed recently on a
        // refresh lap, or the up-read says the buff landed; it is the ONLY input to the
        // fired-earlier / never-fired split. Erased by ResetBuffFollower / ResetBuffRoad.
        // Worker-serial (#4).
        std::unordered_map<RE::FormID, std::unordered_set<std::uint64_t>> g_fired;   // follower -> SK(recipient, spell)

        // D6 (field 2026-12-22, bound_bow.held_hand): a self claim sat 6.5 s with nothing charging while he swung every 0.6 s. The release
        // line alone cannot tell "the swings held the hands" from "the spell was in a free hand and the caster never charged", so the
        // claim's laps are tallied and written on that line. Keyed (follower << 32) | spell; a new claim stamp restarts it. Worker only.
        struct ClaimHands { std::chrono::steady_clock::time_point stamp{}; int laps = 0, attacking = 0, inHand = 0; };
        std::unordered_map<std::uint64_t, ClaimHands> g_claimHands;

        // FIRED BUT NEVER LANDED (review R2-1; marth: every spell is exactly bounded). Per follower, SK(recipient,
        // spell) -> when a fire of this claim was FIRST observed. The refresh lap releases the claim (WARN, held off
        // for the fight) when the up-read has still not said Yes kHoldLastSeenCapMs after that: a claim that fires but
        // never lands (an explicit-self claim whose self-flip proxy did not land, or an older Harbinger without that proxy aiming a projectile at its own shooter) would otherwise be
        // re-cast until the magicka runs dry, holding LEFT. Erased when the claim ends. Worker-serial (#4).
        std::unordered_map<RE::FormID, std::unordered_map<std::uint64_t, std::chrono::steady_clock::time_point>> g_fireSeen;

        // BUFF, THEN BOW (marth 11-12): a fire-and-forget buff claim lets go of LEFT the moment its fire is observed (BuffRefreshGate), so
        // the weapon is not denied for the claim's TTL. That release ends g_fireSeen's "fired but never landed" bound, so this keeps it: per
        // follower, SK(recipient, spell) -> the release (the actor the up-read is made on, the spell, whether it is a placement spell, when).
        // The verdict is made WHEN THE WINDOW CLOSES, by TickBuffLanded (one call per combat lap): the up-read says Yes -> landed, entry erased;
        // kHoldLastSeenCapMs after the release with no Yes -> what R2-1 did (WARN, g_neverFired: held off for the fight), entry erased; else
        // keep waiting. BuffClaim declines while an entry is pending and claims normally with none (IAUS never asks for an active buff, so
        // the claim can not be the judge). Erased by ResetBuffRoad and EndFightBuffBounds (the fight's real end, CombatScan's two-OOC-service
        // edge); the per-lap ResetBuffFollower (a !castSeen lap) does NOT touch it. Worker-serial (#4).
        struct FireRelease { RE::FormID upActor = 0, spell = 0; bool placement = false; std::chrono::steady_clock::time_point at{}; };
        std::unordered_map<RE::FormID, std::unordered_map<std::uint64_t, FireRelease>> g_fireReleased;

        // End this follower's buff claim on a_spell: the claim, its [cfc] watch, the LEFT lock that
        // names it, and (a_takeBack) MFO's equipped spell. Idempotent.
        void EndBuffClaim(RE::Actor* a_actor, RE::SpellItem* a_spell, bool a_takeBack) {
            const auto id = a_actor->GetFormID();
            // MFO-B230 F8: the LEFT offense slot is released unless the left lock names a DIFFERENT spell
            // (a stranger's claim holds it); no lock, or this spell's lock, releases as before.
            const auto lit = g_castLock.find(id);
            const RE::FormID leftLock = lit == g_castLock.end() ? 0 : lit->second.hand[kHandLeft].spell;
            if (leftLock == 0 || leftLock == a_spell->GetFormID()) {
                APMFBridge::ReleaseCastClaimOnHand(id, APMFBridge::kApmfHandLeft);
                ComposedCast::ClearWatchHand(id, APMFBridge::kApmfHandLeft);
            }
            ClearLeftCastLockIf(id, a_spell->GetFormID());
            if (SelfBlastClaimSpell(a_spell)) APMFBridge::SetSelfBlastGuard(id, false);   // MFO-B872 11: the hold ends with the claim
            if (const auto fs = g_fireSeen.find(id); fs != g_fireSeen.end())
                for (auto it = fs->second.begin(); it != fs->second.end();)
                    it = (static_cast<RE::FormID>(it->first & 0xFFFFFFFFu) == a_spell->GetFormID()) ? fs->second.erase(it) : std::next(it);
            if (a_takeBack) Loadout::ReleaseSpellIf(id, a_spell->GetFormID());
        }


        // An INSTANT spell (no effect has a duration, not a concentration stream) leaves nothing a "buff is
        // up" read can see (a cure, a dispel, an instant restore): its claim ends once a fire is observed.
        bool InstantSpell(RE::SpellItem* a_spell) {
            if (a_spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration) return false;
            if (SelfBlastClaimSpell(a_spell)) return true;   // M4: a blast leaves nothing on HIM an up-read could see (Frost Nova's rider has a duration, on the foes): one cast per claim
            for (auto* eff : a_spell->effects)
                if (eff && eff->effectItem.duration > 0) return false;
            return true;
        }

        // A claim lap's label for the `[buff]` line: which kind of claim this is.
        const char* ClaimLabel(const SpellArchetype& a_arch, bool a_other) {
            switch (a_arch.row) {
            case EngineRow::Summon:    return "summon";
            case EngineRow::Reanimate: return "reanimate";
            case EngineRow::NoRow: case EngineRow::Unknown: case EngineRow::Script:
                return a_other ? "rowless ally-buff (served as Script by Harbinger)"
                               : "rowless self-buff (served as Script by Harbinger)";
            case EngineRow::Light:     return a_other ? "light at an ally" : "light";
            default:                   return a_other ? "ally-buff" : "self-buff";
            }
        }

    }

    void ResetBuffRoad() {
        g_roadLog.clear();
        g_neverFired.clear();
        g_fired.clear();
        g_fireSeen.clear();
        g_fireReleased.clear();
        g_claimHands.clear();
        std::scoped_lock lock(g_upMx);
        g_up.clear();
    }

    // The per-lap reset (ClearCastLock, also run on a !castSeen lap): g_neverFired and g_fireReleased are PER-FIGHT bounds and are NOT
    // cleared here, only by EndFightBuffBounds (the fight's end), ChooseBuffRoad's controller-lost erase and ResetBuffRoad.
    void ResetBuffFollower(RE::FormID a_follower) {
        g_fired.erase(a_follower);
        g_fireSeen.erase(a_follower);
    }

    void TickBuffLanded(RE::Actor* a_follower) {
        if (!a_follower) return;
        const auto id = a_follower->GetFormID();
        const auto fr = g_fireReleased.find(id);
        if (fr == g_fireReleased.end()) return;
        const auto now = std::chrono::steady_clock::now();
        for (auto it = fr->second.begin(); it != fr->second.end();) {
            const FireRelease rel = it->second;
            auto* recip = RE::TESForm::LookupByID<RE::Actor>(rel.upActor);
            auto* sp    = RE::TESForm::LookupByID<RE::SpellItem>(rel.spell);
            if (!recip || !sp) { it = fr->second.erase(it); continue; }   // the actor or the spell is gone: nothing to judge
            const Up up = BuffUp(recip, sp, rel.placement);
            if (up == Up::Yes || up == Up::Blocked) {   // landed (Blocked: the summon limit is reached, nothing to recast)
                it = fr->second.erase(it);
                continue;
            }
            const auto ageMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - rel.at).count();
            if (ageMs >= static_cast<long long>(APMFBridge::kHoldLastSeenCapMs)) {
                spdlog::warn("[buff] {:08X} {} ({:08X}) at {:08X} FIRED but NEVER LANDED: released {} ms ago after its fire, the buff is "
                             "still not up -- the rule is held off until the next cast-rule reset (no direct fallback; rule {})",
                             id, sp->GetName() ? sp->GetName() : "?", rel.spell, rel.upActor, ageMs, g_firingRule);
                g_neverFired[id].insert(it->first);
                it = fr->second.erase(it);
                continue;
            }
            ++it;   // inside the window, not up yet: keep waiting
        }
        if (fr->second.empty()) g_fireReleased.erase(fr);
    }

    void EndFightBuffBounds(RE::FormID a_follower) {
        g_neverFired.erase(a_follower);
        g_fireReleased.erase(a_follower);
    }

    bool BuffPlacementSpell(RE::SpellItem* a_spell) {
        if (!a_spell) return false;
        const auto shape = ClassifyArchetype(a_spell).shape;   // any Summon / Reanimate effect (Harbinger's IsPlacementSpell)
        return shape == SpellShape::Summon || shape == SpellShape::Reanimate;
    }

    // PLACED SPELLS M4 (Actuation_internal.h). The shape test is on the RECORD: Self delivery, fire-and-forget, Offense kind (ClassifySpell: a hostile flag on an effect, or a
    // control archetype). The BOOK decides whether IAUS offers it (area, the census); this only says which ROAD an IAUS pick of it takes.
    bool SelfBlastClaimSpell(RE::SpellItem* a_spell) {
        return a_spell && a_spell->GetDelivery() == RE::MagicSystem::Delivery::kSelf &&
               a_spell->GetCastingType() == RE::MagicSystem::CastingType::kFireAndForget &&
               CasterConsent::ClassifySpell(a_spell) == CasterConsent::SpellKind::Offense;
    }
    void NoteSelfBlastDeferred(RE::Actor* a_follower, RE::SpellItem* a_spell, const char* a_why) {
        static std::unordered_map<std::uint64_t, std::chrono::steady_clock::time_point> s_log;   // worker-serial
        const auto now = std::chrono::steady_clock::now();
        auto& at = s_log[(static_cast<std::uint64_t>(a_follower->GetFormID()) << 32) | a_spell->GetFormID()];
        if (at != std::chrono::steady_clock::time_point{} && now - at < std::chrono::seconds(15)) return;
        at = now;
        spdlog::info("[buff] {:08X} self blast {} ({:08X}) DEFERRED -- {}: the IAUS pick waits for the animated claim road, never the unanimated self-stream",
                     a_follower->GetFormID(), a_spell->GetName() ? a_spell->GetName() : "?", a_spell->GetFormID(), a_why ? a_why : "no claim road for this spell");
    }

    // CARD G7 (Actuation_internal.h). The effect test is Harbinger's own (core/CastClassify.cpp IsReanimateSpell:
    // ANY effect with the Reanimate archetype), the same one the bridge's request builder uses to set the flag.
    RE::FormID BuffCorpseTarget(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_corpse) {
        if (!a_follower || !a_spell || !a_corpse || a_corpse == a_follower || !a_corpse->IsDead()) return 0;
        if (!APMFBridge::CorpseTargetSupported()) return 0;
        for (const auto* e : a_spell->effects)
            if (e && e->baseEffect && e->baseEffect->GetArchetype() == RE::EffectArchetypes::ArchetypeID::kReanimate)
                return a_corpse->GetFormID();
        return 0;
    }

    bool BuffCorpseHeldOff(RE::FormID a_follower, RE::FormID a_corpse, RE::FormID a_spell) {
        const auto nf = g_neverFired.find(a_follower);
        return nf != g_neverFired.end() && nf->second.count(SK(a_corpse, a_spell)) != 0;
    }

    // The caster rows the buff claim serves. a_needCap: the kinds that exist only with Harbinger's buff / summon / rowless seats (ABI 19).
    static constexpr const char* kBuffRowElsewhere = "its row belongs to another road (Offensive / Restore / Stagger / Disarm / TargetEffect / Paralyze)";
    static bool BuffRowServed(EngineRow a_row, bool* a_needCap = nullptr) {
        switch (a_row) {
        case EngineRow::Armor: case EngineRow::Cloak: case EngineRow::Invisibility:
        case EngineRow::BoundItem: case EngineRow::Ward:
            return true;
        case EngineRow::Light: case EngineRow::Summon: case EngineRow::Reanimate:
        case EngineRow::NoRow: case EngineRow::Unknown: case EngineRow::Script:
            if (a_needCap) *a_needCap = true;   // Light / placement / rowless (Harbinger serves a rowless spell as Script)
            return true;
        default:
            return false;
        }
    }

    // The static (spell-record-only) fallbacks of ChooseBuffRoad, shared with the board's spell picker
    // (cast/SpellSupport.cpp) so the two can never disagree. Declared in Actuation.h.
    // A SELF cast of a NON-kSelf, non-placement buff (marth 2026-10-05: "a self cast is valid if its needed, just
    // needs to be animated"). Harbinger leaves a TARGET-0 claim of such a spell unresolved (APMF-B39: the seats would
    // not serve it), but an EXPLICIT self FormID resolves to the claimant's handle (core/ControlMap.cpp), seat 0
    // flips the row's self bit for the driven form and 0x0A answers the claimed target = the caster. It is
    // therefore claimed like an ally buff with target = the caster's own FormID. Aimed, Touch and TargetActor
    // are all served (marth 2026-10-05: "proxy aimed buffs, and touch buffs"): Harbinger's self-flip proxy
    // (feat/apmf-self-delivery-proxy, no ABI bump) mints a kSelf copy of the spell for a claim whose target is
    // the claimant's own FormID, so no ray is aimed at the shooter. A kTargetLocation non-placement spell
    // stays direct (rune-shaped, batch D); a FLAGGED hostile / detrimental spell is never a Buff kind (CasterConsent::ClassifySpell tests the
    // effect flags only; an unflagged Calm / Frenzy / Demoralize / Paralysis / TurnUndead archetype is Offense too since 2026-11-09, ClassifySpell; an unflagged Stagger still classifies Buff: MFO-B233 F1).
    bool ExplicitSelfBuff(RE::SpellItem* a_spell) {
        return a_spell->GetDelivery() != RE::MagicSystem::Delivery::kSelf &&
               a_spell->GetCastingType() != RE::MagicSystem::CastingType::kConcentration &&   // keeps the Task-1 target-0 claim
               !BuffPlacementSpell(a_spell);
    }

    // ALLOW-LIST. A mixed row (several effects mapping to different rows, the classifier then picks the costliest) takes
    // the claim road only when EVERY candidate row is one Harbinger bounds keyed on the SPELL (target-checked Light,
    // Script, Armor, Cloak, Ward, Invisibility; caster-checked Summon, BoundItem), so which caster the engine builds no
    // longer matters (Requiem Candlelight: Script + Light + Light, field 2026-10-28). Any other row (Restore, Offensive:
    // no already-on-target bound, so a wrong caster could re-cast, the 55-light spam shape; Unknown, NoRow, Stagger,
    // Disarm, TargetEffect, Paralyze, or any future row) keeps the refusal -- UNLESS the claim carries its own bound
    // (BuffFireOnce below, ABI v47).
    static constexpr const char* kAmbiguousUnbounded =
        "an ambiguous row with a candidate Harbinger does not bound (outside Light / Script / Armor / Cloak / "
        "Ward / Invisibility / Summon / BoundItem / Reanimate: a wrong caster could re-cast)";
    static bool AmbiguousUnbounded(const SpellArchetype& a_arch) {
        if (!a_arch.rowApprox) return false;
        const auto bit = [](EngineRow r) { return 1u << static_cast<std::uint32_t>(r); };
        // CARD G7: Reanimate joins the set. Its caster is bounded by the ENGINE, not by Harbinger: its own 0x06 runs
        // in full under a claim (a valid corpse is required and a raised corpse is no corpse), with or without the
        // ABI v42 corpse seat. Without this a Reanimate spell that also carries an effect of another bounded row
        // never reached the claim road, so its corpse rule fell on the direct roads (MFO-B770).
        const std::uint32_t bounded = bit(EngineRow::Light) | bit(EngineRow::Script) | bit(EngineRow::Armor) |
                                      bit(EngineRow::Cloak) | bit(EngineRow::Ward) | bit(EngineRow::Invisibility) |
                                      bit(EngineRow::Summon) | bit(EngineRow::BoundItem) | bit(EngineRow::Reanimate);
        return (a_arch.rowMask & ~bounded) != 0;
    }

    // THE ONE PLACE THAT DECIDES "THIS CLAIM IS FIRE-ONCE" (anim-residue plan A2, principle 12). Harbinger ABI v47
    // (APMF_API.h kCastFlag_FireOnce): the claim casts AT MOST ONCE on any caster type, so the bound belongs to the CLAIM and
    // an ambiguous row (Mystic Wind: Script + Restore) no longer needs every candidate to be a bounded caster. Every reader
    // calls this: ChooseBuffRoad (the refusal), BuffClaim and the substrate open (set the bit), the dry run, the picker's
    // SummonClaimUnservedWhy. True only for a claim that WOULD HAVE BEEN REFUSED before the 2026-12-07 widening: an ambiguous row the bounded set
    // refused, or (Buff-kind only) a single exact row outside BuffRowServed such as Restore (so every claim the bounded set
    // already served is filed byte for byte as before), and only when ALL hold:
    //   * a FIRE-AND-FORGET spell (a concentration counts its one cast at channel start: it is no bound for a stream);
    //   * the resolved Harbinger serves the flag (abi >= 47, castSeats carries kCastSeat_FireOnce, bApmfCast);
    //   * EVERY candidate row of the spell has its OWN seat bit (SeatRows::FireOnceServed); a Reanimate candidate also needs
    //     a corpse claim (kCastFlag_CorpseTarget), which this chooser cannot promise, so it is not fire-once.
    // It is never set on a Heal-kind spell (ChooseBuffRoad answers NotBuff for one), never with RequestEx or a deny-only
    // floor (the bridge's builder only writes it on RequestCast, never for a floor). If the gate fails the answer is the
    // refusal it has always been. To serve another row, edit SeatRows::kEngineRowBit; nothing here changes.
    // The seat half of the test (the resolved Harbinger serves the flag AND every candidate row has its own seat): shared by BuffFireOnce and a SELF BLAST's claim (M4).
    static bool FireOnceServes(const SpellArchetype& a_arch) {
        if (a_arch.casting == RE::MagicSystem::CastingType::kConcentration) return false;
        if (!APMFBridge::FireOnceSupported()) return false;
        return SeatRows::FireOnceServed(APMFBridge::AbiVersion(), APMFBridge::CastSeatCoverage(), a_arch.rowMask,
                                        /*a_corpseClaim=*/false);
    }
    bool BuffFireOnce(const SpellArchetype& a_arch) {
        // An ambiguous mask the bounded set refused is fire-once when its seats serve it. A SINGLE exact row outside the set (Fortify Health =
        // Restore, field 2026-12-07) is too, but ONLY for a Buff-kind spell: an Offense self blast that keys Restore through a beneficial side
        // effect must keep the M4 gate (BlastServed -> BuffRowOk) exactly as it was (review F1). A row the set serves keeps its own bound.
        if (!AmbiguousUnbounded(a_arch)) {
            if (BuffRowServed(a_arch.row)) return false;
            if (std::strcmp(a_arch.kindName, "Buff") != 0) return false;   // kindName: ClassifySpell's kind, set by ClassifyArchetype
        }
        return FireOnceServes(a_arch);
    }

    // The claim of a_spell at a_other (null / the follower = self) is fire-once? The same classification BuffClaim and
    // ChooseBuffRoad make (a non-Self buff at self is keyed with seat 0's self flip).
    bool BuffClaimFireOnce(RE::SpellItem* a_spell, bool a_other) {
        // M4: a SELF BLAST's claim is ALWAYS fire-once (one blast per claim; the engine's caster for a rowless spell has no bound of its own), whatever its rows.
        if (!a_other && SelfBlastClaimSpell(a_spell)) return FireOnceServes(ClassifyArchetype(a_spell, /*a_seat0=*/false));
        if (!a_spell || CasterConsent::ClassifySpell(a_spell) != CasterConsent::SpellKind::Buff) return false;
        return BuffFireOnce(ClassifyArchetype(a_spell, /*a_seat0=*/a_other || ExplicitSelfBuff(a_spell)));
    }

    const char* BuffAmbiguousRowWhy(const SpellArchetype& a_arch) {
        if (!AmbiguousUnbounded(a_arch) || BuffFireOnce(a_arch)) return nullptr;
        return kAmbiguousUnbounded;
    }

    // The row test shared by ChooseBuffRoad and the picker: a fire-once claim is served whatever row the classifier picked
    // among its candidates (the bound is the claim's), else the caster rows the buff claim serves.
    static bool BuffRowOk(const SpellArchetype& a_arch, bool* a_needCap) {
        if (BuffFireOnce(a_arch)) { if (a_needCap) *a_needCap = true; return true; }
        return BuffRowServed(a_arch.row, a_needCap);
    }

    const char* SummonClaimUnservedWhy(RE::SpellItem* a_spell, const SpellArchetype& a_arch) {
        if (!a_spell) return nullptr;
        if (CasterConsent::ClassifySpell(a_spell) != CasterConsent::SpellKind::Buff)
            return "a summon whose other effects make it an offense or a heal: no claim road";
        if (const char* why = BuffAmbiguousRowWhy(a_arch)) return why;
        return BuffRowOk(a_arch, nullptr) ? nullptr : kBuffRowElsewhere;
    }

    const char* BlastClaimUnservedWhy(RE::SpellItem* a_spell, const SpellArchetype& a_arch) {
        if (!SelfBlastClaimSpell(a_spell)) return nullptr;
        return Iaus::Prune::BlastServed(FireOnceServes(a_arch), BuffRowOk(a_arch, nullptr)) ? nullptr
                   : "a self blast no Harbinger row serves fire-once: no claim road";
    }

    const char* BuffAimedLightWhy(RE::SpellItem* a_spell, const SpellArchetype& a_arch) {
        bool anyLight = false;
        for (auto* eff : a_spell->effects)
            if (eff && eff->baseEffect && eff->baseEffect->data.archetype == RE::EffectArchetype::kLight)
                anyLight = true;
        // Harbinger's Light seat serves Self and TargetActor delivery (the self-flip proxy's TargetActor included) and
        // refuses the rest; only a truly aimed or location-delivered Light (Magelight) stays direct.
        const auto delivery = a_spell->GetDelivery();
        if ((anyLight || a_arch.shape == SpellShape::Light || a_arch.row == EngineRow::Light) &&
            (delivery == RE::MagicSystem::Delivery::kAimed || delivery == RE::MagicSystem::Delivery::kTargetLocation))
            return "aimed / location Light (Magelight): Harbinger's Light seat serves Self and TargetActor delivery only";
        return nullptr;
    }

    const char* BuffSelfRuneWhy(RE::SpellItem* a_spell, bool a_explicitSelf) {
        if (a_explicitSelf && a_spell->GetDelivery() == RE::MagicSystem::Delivery::kTargetLocation)
            return "self cast of a target-location buff: rune-shaped, Harbinger's self-flip proxy does not serve it (batch D)";
        return nullptr;
    }

    bool BuffUpTransparent(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient, RE::Actor* a_corpse) {
        if (!a_follower || !a_spell) return false;
        const bool other = a_recipient && a_recipient != a_follower;
        RE::Actor* recip = other ? a_recipient : a_follower;
        if (ChooseBuffRoad(a_follower, a_spell, /*a_log=*/false, other ? recip : nullptr) != BuffRoad::Claim) {
            // fix/mage-buff-loop item 3: the direct road gets the same "already up" latch, for a SELF buff (CastOn's self
            // fork; the ally fork's direct road keeps the already-active guard in ApplyTargetEffect). Two sources: the
            // recast lockout of a landed apply (a buff whose effect leaves no active effect of its own, which no read can
            // see), and the same main-thread HasMagicEffect latch the claim road reads. Unknown is NOT transparent here
            // (the claim road's pending-read guess protects a preempt; this road makes none), only a read that says Yes.
            if (other || a_spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration ||
                BuffPlacementSpell(a_spell) || CasterConsent::ClassifySpell(a_spell) != CasterConsent::SpellKind::Buff)
                return false;
            if (SelfBuffRecastLocked(a_follower->GetFormID(), a_spell->GetFormID())) return true;
            if (InstantSpell(a_spell)) return false;
            return BuffUp(recip, a_spell, /*a_placement=*/false) == Up::Yes;
        }
        // A never-fired hold-off (F1) is transparent without a preempt too. G7: keyed by the corpse for a corpse claim.
        const RE::FormID corpseTarget = BuffCorpseTarget(a_follower, a_spell, a_corpse);
        if (const auto nf = g_neverFired.find(a_follower->GetFormID());
            nf != g_neverFired.end() &&
            nf->second.count(SK(corpseTarget ? corpseTarget : recip->GetFormID(), a_spell->GetFormID())))
            return true;
        if (a_spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration) return false;
        // nothing an up-read could see -- except a placement spell, whose "up" is SummonGate whatever its duration
        if (InstantSpell(a_spell) && !BuffPlacementSpell(a_spell)) return false;
        // Unknown (the read is posted, no verdict yet) is transparent too: a guess here would preempt.
        return BuffUp(recip, a_spell, BuffPlacementSpell(a_spell)) != Up::No;
    }

    bool SummonHoldsCastChannel(RE::Actor* a_follower, RE::SpellItem* a_spell) {
        if (!a_follower || !a_spell || !IsSummonSpell(a_spell)) return false;
        // No controller, no claim road: ChooseBuffRoad would erase the per-fight g_neverFired latch on this read-only ask.
        if (!a_follower->GetActorRuntimeData().combatController) return false;
        // The channel is held only while the claim would actually fire: a body already up / landing, the summon limit (Up::Blocked)
        // and a never-fired hold-off are all BuffUpTransparent, where the claim road makes no cast and no hand is held.
        return Iaus::Prune::SummonHoldsCastChannel(ChooseBuffRoad(a_follower, a_spell, /*a_log=*/false) == BuffRoad::Claim, Config::g_castSelf.load()) &&
               !BuffUpTransparent(a_follower, a_spell);
    }

    bool BlastWithoutCastChannel(RE::Actor* a_follower, RE::SpellItem* a_spell) {
        if (!a_follower || !SelfBlastClaimSpell(a_spell)) return false;
        // No controller, no claim road (and ChooseBuffRoad would erase the per-fight g_neverFired latch on this read-only ask).
        if (!a_follower->GetActorRuntimeData().combatController) return true;
        // The chooser judges a blast as an IAUS pick only while g_firingIaus is set (worker-serial; restored on every exit).
        struct AsIaus { bool was = g_firingIaus; AsIaus() { g_firingIaus = true; } ~AsIaus() { g_firingIaus = was; } } asIaus;
        return !Iaus::Prune::BlastHoldsCastChannel(ChooseBuffRoad(a_follower, a_spell, /*a_log=*/false) == BuffRoad::Claim, Config::g_castSelf.load(),
                                                   BuffUpTransparent(a_follower, a_spell));
    }

    RE::FormID StandingSelfBlast(RE::FormID a_follower) {
        const auto it = g_castLock.find(a_follower);
        const RE::FormID spell = it == g_castLock.end() ? 0 : it->second.hand[kHandLeft].spell;
        if (spell == 0 || CastLockClaimStamp(a_follower, kHandLeft, spell) == std::chrono::steady_clock::time_point{}) return 0;
        return SelfBlastClaimSpell(RE::TESForm::LookupByID<RE::SpellItem>(spell)) ? spell : 0;
    }

    bool SelfBlastGuardStands(RE::FormID a_follower) {
        const bool lock = StandingSelfBlast(a_follower) != 0;
        return CastGuardBits::BlastStands(lock, lock ? g_castLock.find(a_follower)->second.hand[kHandLeft].owningRule : kNoRule,
                                          lock && APMFBridge::IsOwnedCastActiveOnHand(a_follower, APMFBridge::kApmfHandLeft));
    }

    void ServiceStandingBlast(RE::Actor* a_follower, RE::FormID a_spell, bool a_open) {
        auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(a_spell);
        if (!a_follower || !sp) return;
        const auto id = a_follower->GetFormID();
        switch (Iaus::Prune::StandingBlastVerdict(a_open, CastInFlightOnHand(a_follower, kHandLeft, a_spell, CastProxyOnHand(id, kHandLeft)))) {
        case Iaus::Prune::StandingBlast::Keep:
            return;
        case Iaus::Prune::StandingBlast::InFlight:
            spdlog::info("[buff] {:08X} self blast {} ({:08X}): its area closed while the charge is in flight -- not cut by MFO", id, sp->GetName() ? sp->GetName() : "?", a_spell);
            return;
        case Iaus::Prune::StandingBlast::Release:
            spdlog::info("[buff] {:08X} self blast {} ({:08X}): its area is not open this lap (somebody in or near it, or no foe in it) -- the standing claim is released",
                         id, sp->GetName() ? sp->GetName() : "?", a_spell);
            EndBuffClaim(a_follower, sp, /*a_takeBack=*/true);
            return;
        }
    }

    bool BuffServedAtAlly(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient) {
        if (!a_follower || !a_spell || !a_recipient || a_recipient == a_follower) return false;
        // A SelfHazard / ScriptRider spell leaves no active effect carrying its own spell, so neither the book's activeOn nor
        // the claim road's up-read can ever see it up on an ally; the self-apply lockout does not cover a claim. Never offered.
        const auto shape = ClassifyArchetype(a_spell, /*a_seat0=*/true).shape;
        if (shape == SpellShape::SelfHazard || shape == SpellShape::ScriptRider) return false;
        // 1dfcuabd309: a CONCENTRATION Self buff at another recipient is not this chooser's claim (it answers DirectNoSeat for
        // it), but CastOn still serves it: its concentration fork (ConcentrationCast -> CastTargetDirect) claims it through
        // Harbinger's concentration cast claim (its delivery-flip proxy) in combat, else streams MFO's own delivery-flipped
        // ConcProxy (Direct.cpp DeliverySpell). The proxy is minted on the main thread only (none under VR).
        // ANIMATIONS ARE REQUIRED FOR ALL ACTIONS (review F4): the ConcProxy fallback streams UNANIMATED, so the candidate is
        // offered only while the ANIMATED concentration claim's gates are open -- a pure read of CastTargetDirect's claim
        // site (cast/DirectTarget.cpp: CastSeatsSupported, Harbinger present, bApmfCast, not legacy hybrid, a combat
        // controller; NOT g_firingRule, which is per fire). Else false, as a fire-and-forget Self buff gets.
        if (a_spell->GetDelivery() == RE::MagicSystem::Delivery::kSelf &&
            a_spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration)
            return CasterConsent::ClassifySpell(a_spell) == CasterConsent::SpellKind::Buff && MainThread::IsInstalled() &&
                   APMFBridge::Available() && APMFBridge::CastSeatsSupported() && Config::g_apmfCast.load() &&
                   !Config::g_legacyCastHybrid.load() && a_follower->GetActorRuntimeData().combatController;
        return ChooseBuffRoad(a_follower, a_spell, /*a_log=*/false, a_recipient) == BuffRoad::Claim;
    }

    BuffRoad ChooseBuffRoad(RE::Actor* a_follower, RE::SpellItem* a_spell, bool a_log, RE::Actor* a_recipient,
                            const char** a_why) {
        if (!a_follower || !a_spell) return BuffRoad::NotBuff;
        // M4: an IAUS pick of a SELF BLAST is judged like a self buff (target 0). A gambit rule's road is unchanged (g_firingIaus is false there): NotBuff, its stream.
        const bool blast = g_firingIaus && SelfBlastClaimSpell(a_spell) && !(a_recipient && a_recipient != a_follower);
        if (!blast && CasterConsent::ClassifySpell(a_spell) != CasterConsent::SpellKind::Buff) return BuffRoad::NotBuff;
        const auto fid     = a_follower->GetFormID();
        const auto spellID = a_spell->GetFormID();
        const auto name    = a_spell->GetName() ? a_spell->GetName() : "?";
        auto say = [&](BuffRoad r, const char* why) {
            if (a_why) *a_why = why;
            if (a_log && RoadLogDue(fid, spellID, r))
                spdlog::info("[buff] {:08X} {} ({:08X}): {} -- no claim road (the [cast] / [cast-hold] line after it says what the cast does instead)", fid, name, spellID, why);
            return r;
        };

        // The documented degrade contract: Harbinger absent / too old / claims switched off.
        if (!APMFBridge::Available() || !APMFBridge::OffenseCastClaimSupported() ||
            !Config::g_apmfCast.load() || Config::g_legacyCastHybrid.load() || !Config::g_equipToCast.load()) {
            if (a_why) *a_why = "Harbinger absent / too old, or the claim road is switched off (bApmfCast, "
                                "bLegacyCastHybrid, bEquipToCast)";
            return BuffRoad::DirectDegrade;
        }

        const bool other = a_recipient && a_recipient != a_follower;
        // A concentration cast at another recipient keeps its own claim road (cast/DirectTarget.cpp); quiet.
        if (other && a_spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration) {
            if (a_why) *a_why = "a concentration cast at another recipient (its own claim road, cast/DirectTarget.cpp)";
            return BuffRoad::DirectNoSeat;
        }

        // A buff at another recipient is keyed with seat 0's self flip (a_seat0: the claim's driven form),
        // as the heal claim road is; a self buff keys its own row natively.
        const bool explicitSelf = !other && ExplicitSelfBuff(a_spell);   // keyed like an ally claim (seat 0 flip)
        const auto arch = ClassifyArchetype(a_spell, /*a_seat0=*/other || explicitSelf);
        const bool placement = arch.shape == SpellShape::Summon || arch.shape == SpellShape::Reanimate;
        if (other && placement)   // CastOn hands a placement spell the follower as its recipient; defensive
            return say(BuffRoad::DirectNoSeat, "a summon / reanimate names no recipient (target 0)");

        // A spell with several effects mapping to different rows (the classifier then picks the costliest,
        // which can name Armor for a spell that also lights) may be built as another caster than the one
        // the claim was judged for: the 55-light spam shape. Direct.
        if (const char* why = BuffAmbiguousRowWhy(arch))
            return say(BuffRoad::DirectNoSeat, why);
        // M4: a blast's claim IS fire-once (one blast per claim: the "cast pace" of plan 3.3 is the claim's own bound). A Harbinger that does not serve the flag
        // for every candidate row of the spell cannot bound it, so the pick is held rather than claimed unbounded.
        if (blast && !FireOnceServes(arch))
            return say(BuffRoad::DirectNoSeat, "a self blast's claim is fire-once and the resolved Harbinger does not serve fire-once for every row of it (ABI 47, kCastSeat_FireOnce, "
                                               "the row's own seat)");
        const auto delivery = a_spell->GetDelivery();
        if (!placement) {
            if (const char* why = BuffAimedLightWhy(a_spell, arch))
                return say(BuffRoad::DirectNoSeat, why);
            // A self cast of a non-Self buff is claimed with the caster's own FormID as the target (see
            // ExplicitSelfBuff); Aimed / Touch / TargetActor drive Harbinger's self-flip proxy. Only a
            // kTargetLocation (non-placement, rune-shaped) spell stays direct.
            if (!other && !explicitSelf && delivery != RE::MagicSystem::Delivery::kSelf)
                return say(BuffRoad::DirectNoSeat, "not Self delivery (a concentration self cast of a non-Self spell "
                                                   "keeps the target-0 claim of CastSelfDirect)");
            if (const char* why = BuffSelfRuneWhy(a_spell, explicitSelf))
                return say(BuffRoad::DirectNoSeat, why);
        }
        // needCap: the kinds that exist only with Harbinger's buff / summon / rowless seats. The native-row
        // self buffs (Armor / Cloak / Invisibility / BoundItem / Ward at self) need none.
        bool needCap = other || explicitSelf;
        bool rowNeedsCap = false;
        if (!BuffRowOk(arch, &rowNeedsCap))
            return say(BuffRoad::DirectNoRow, kBuffRowElsewhere);
        needCap |= rowNeedsCap;
        if (needCap && !APMFBridge::CastSeatsSupported())
            return say(BuffRoad::DirectNoCap, "Harbinger lacks the buff / summon / rowless seats (ABI < 19): this "
                                              "kind stays direct until Harbinger is updated (an older Harbinger "
                                              "would never fire the claim)");

        // THE TEST IS THE OBJECT THE SEATS HANG OFF (CastTargetDirect's note): no controller, no caster.
        if (!a_follower->GetActorRuntimeData().combatController) {
            g_neverFired.erase(fid);   // the fight ended: a never-fired hold-off is a per-fight latch
            return say(BuffRoad::DirectNoCombat, "no combat controller (the animated cast needs the "
                                                 "follower's own combat AI)");
        }
        return BuffRoad::Claim;
    }

    // The target a buff claim is filed with (BuffClaim), and the one its fire-once latch is keyed by.
    static RE::FormID BuffClaimTarget(RE::SpellItem* a_spell, bool a_other, RE::FormID a_recip, RE::FormID a_corpseTarget) {
        if (a_corpseTarget) return a_corpseTarget;
        return (a_other || ExplicitSelfBuff(a_spell)) ? a_recip : 0;
    }

    SelfCast BuffClaim(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient, RE::Actor* a_corpse) {
        const bool other = a_recipient && a_recipient != a_follower;
        RE::Actor* recip = other ? a_recipient : a_follower;
        const auto id      = a_follower->GetFormID();
        const auto spellID = a_spell->GetFormID();
        const auto rid     = recip->GetFormID();
        // CARD G7: a Reanimate claim that names its corpse (Harbinger ABI >= 42), else 0. The fired / never-fired
        // sets are then keyed by the corpse; "up" stays SummonGate on the caster (recip).
        const RE::FormID corpseTarget = BuffCorpseTarget(a_follower, a_spell, a_corpse);
        const auto sk      = SK(corpseTarget ? corpseTarget : rid, spellID);
        const bool conc    = a_spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration;
        const bool placement = BuffPlacementSpell(a_spell);
        const bool instant   = !placement && InstantSpell(a_spell);   // a zero-duration summon still gets SummonGate
        NoteArchetypeRoad(a_follower, a_spell, ArchRoad::ConcClaim);   // [archetype] probe (passive)

        // A duration buff already up is not cast again (the direct road's already-active guard; the
        // claim must not make the AI stack it). A concentration ward is ACTIVE while it channels, so
        // the guard is for fire-and-forget only; the channel is bounded by BuffRefreshGate.
        // A claim that never fired this fight stays released (review F1): transparent until the fight
        // ends or the load reverts (the latch is cleared there). Never the direct road.
        if (const auto nf = g_neverFired.find(id); nf != g_neverFired.end() && nf->second.count(sk))
            return SelfCast::Declined;
        // 11-25 deck-strict: the claim was released (or replaced) by another road after Harbinger said Fired, before this gate read it.
        // The bridge read the Fired end at the release; it counts as the fire the refresh gate would have seen (never a second cast).
        // Keyed by the claim's target, and the never-landed window runs from the LATCH (review A2). Not taken before the up-read has
        // an answer (Unknown declines this lap anyway, below): TickBuffLanded must not judge an aged latch on a read never made.
        if (const auto spent = (!conc && !instant && BuffUp(recip, a_spell, placement) != Up::Unknown)
                                   ? APMFBridge::TakeFireOnceSpent(id, spellID, BuffClaimTarget(a_spell, other, rid, corpseTarget))
                                   : std::nullopt) {
            g_fired[id].insert(sk);
            g_fireReleased[id][sk] = { rid, spellID, placement, *spent };
            spdlog::info("[buff] {:08X} {} ({:08X}): his fire-once claim had FIRED before it was released -- counted as fired, not cast again",
                         id, a_spell->GetName() ? a_spell->GetName() : "?", spellID);
            return SelfCast::Declined;
        }
        // Released after its fire (BuffRefreshGate) and the window still open (TickBuffLanded judges it): not cast a second time on a guess.
        if (const auto fr = g_fireReleased.find(id); fr != g_fireReleased.end() && fr->second.count(sk)) return SelfCast::Declined;
        // The up-read is made on the main thread and latched (F6); no verdict yet is a transparent
        // no-cast this lap (the read is posted), never a guess. An INSTANT spell has nothing to read.
        if (!conc && !instant) {
            const Up up = BuffUp(recip, a_spell, placement);
            if (up == Up::Yes) {
                g_fired[id].insert(sk);   // R3-1: it landed
                EndBuffClaim(a_follower, a_spell, /*a_takeBack=*/true);
                return SelfCast::Declined;
            }
            if (up == Up::Blocked) {   // a summon the commanded-actor list refuses: not cast, not "fired"
                EndBuffClaim(a_follower, a_spell, /*a_takeBack=*/true);
                spdlog::debug("[buff] {:08X} {:08X}: summon limit reached -- not claimed", id, spellID);
                return SelfCast::Declined;
            }
            if (up == Up::Unknown) return SelfCast::Declined;
        }

        std::string why;
        switch (Loadout::Prepare(a_follower, a_spell, why, BuffYieldLeft)) {
        case Loadout::Ready::AlreadyReady:
        case Loadout::Ready::Equipped:
            break;
        case Loadout::Ready::Debounced:
        case Loadout::Ready::Failed:
            spdlog::debug("[buff] {:08X} {:08X}: not claimed this lap -- Loadout::Prepare: {}", id, spellID, why);
            return SelfCast::Declined;
        }
        CasterConsent::Want(id, spellID);

        // target 0 = self (Harbinger resolves a self claim to the claimant for a Self-delivery spell,
        // APMF 85a8f2f, and a placement spell's target 0 to the claimant too); a buff at another recipient, or a
        // non-kSelf buff at the caster (explicitSelf), names that actor. LEFT, the hand Prepare equipped; stopPct 0 (a heal-only concept).
        const bool explicitSelf = !other && ExplicitSelfBuff(a_spell);
        // G7: a corpse claim names the corpse; the bridge's request builder sets kCastFlag_CorpseTarget for a
        // Reanimate spell claimed at another actor (apmf/Bridge.cpp BuildCastRequestLocked).
        const RE::FormID target = BuffClaimTarget(a_spell, other, rid, corpseTarget);
        // ABI v47: an ambiguous-row buff the bounded set refused is filed fire-once (the claim's own bound), decided by BuffFireOnce.
        const bool fireOnce = BuffClaimFireOnce(a_spell, other);
        // MFO-B872 11: the party hold is asked BEFORE the blast claim, so the two reach Harbinger's same drain. Only an IAUS pick comes here with a blast.
        const bool blast = g_firingIaus && !other && SelfBlastClaimSpell(a_spell);
        if (blast) APMFBridge::SetSelfBlastGuard(id, true);
        if (!APMFBridge::ClaimOffenseCast(id, spellID, target, APMFBridge::kApmfHandLeft, conc, /*stopPct=*/0, fireOnce)) {
            if (blast) APMFBridge::SetSelfBlastGuard(id, false);
            // Present and capable means APMF REFUSED: fail closed, loudly, never the direct road.
            LogApmfRefusal(id, "buff cast", spellID, target, "left");
            return SelfCast::Declined;
        }
        ComposedCast::WatchClaim(id, spellID, APMFBridge::kApmfHandLeft,
                                 APMFBridge::GetOffenseCastProxy(id, APMFBridge::kApmfHandLeft));
#ifdef MFO_DEV_SELFTEST
        DevNoteBuffClaim(spellID);
#endif
        if (RoadLogDue(id, spellID, BuffRoad::Claim)) {
            const auto arch = ClassifyArchetype(a_spell, /*a_seat0=*/other || explicitSelf);
            spdlog::info("[buff] {:08X} {} ({:08X}): {} CLAIM at {:08X}{}{} (animated; the engine's own {} caster "
                         "decides when it fires)", id, a_spell->GetName() ? a_spell->GetName() : "?", spellID,
                         SelfBlastClaimSpell(a_spell) ? "SELF BLAST (the area census closed any bystander in it)" : ClaimLabel(arch, other), corpseTarget ? corpseTarget : rid,
                         corpseTarget ? " (the rule's corpse, kCastFlag_CorpseTarget)" : "",
                         fireOnce ? " FIRE-ONCE (kCastFlag_FireOnce: the claim casts at most once, whatever caster the engine builds)" : "",
                         EngineRowName(arch.row));
        }
        return SelfCast::Applied;
    }

    SelfCast BuffSelfClaim(RE::Actor* a_follower, RE::SpellItem* a_spell) {
        return BuffClaim(a_follower, a_spell, nullptr);
    }

    std::optional<Outcome> BuffRefreshGate(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient,
                                           RE::Actor* a_corpse) {
        const bool other = a_recipient && a_recipient != a_follower;
        RE::Actor* recip = other ? a_recipient : a_follower;
        const auto id      = a_follower->GetFormID();
        const auto spellID = a_spell->GetFormID();
        // THE SAFETY LIMITS FOLLOW THE CLAIM, NOT THE CONFIG (marth 2026-10-11, MFO-B230 F5): a mid-claim flip
        // of bApmfCast / bLegacyCastHybrid / bEquipToCast makes ChooseBuffRoad answer DirectDegrade, but a
        // claim this road filed still stands (its lock names the spell on LEFT), and its ward stream cap and
        // never-fired bound must keep running until the claim ends. Every other non-Claim road is the record
        // or the situation, not a config flip: nothing to bound.
        if (const auto road = ChooseBuffRoad(a_follower, a_spell, /*a_log=*/false, other ? recip : nullptr);
            road != BuffRoad::Claim) {
            // THE CONTROLLER IS GONE UNDER A STANDING CLAIM (field 11-24c, buff.animated_claim_road): no seat can run it and the cap / never-fired bound
            // below are skipped for this road, so it stood "SATISFIED IN FLIGHT" 15 s. End it through the ordinary release; the rule re-claims when a
            // controller is back (ChooseBuffRoad answers Claim again). Never a watchdog: it is the claim's own precondition, named on a line.
            if (road == BuffRoad::DirectNoCombat &&
                CastLockClaimStamp(id, kHandLeft, spellID) != std::chrono::steady_clock::time_point{}) {
                spdlog::info("[buff] {:08X} {} ({:08X}): his combat controller is gone -- the standing claim is released (no seat can run it)",
                             id, a_spell->GetName() ? a_spell->GetName() : "?", spellID);
                EndBuffClaim(a_follower, a_spell, /*a_takeBack=*/true);
                return Outcome{ Result::NoOp, "buff claim released: no combat controller", true };
            }
            if (road != BuffRoad::DirectDegrade ||
                CastLockClaimStamp(id, kHandLeft, spellID) == std::chrono::steady_clock::time_point{})
                return std::nullopt;
        }
        const auto rid     = recip->GetFormID();
        // CARD G7: a corpse claim's sets are keyed by the corpse (BuffClaim's rule, the same answer).
        const RE::FormID corpseTarget = BuffCorpseTarget(a_follower, a_spell, a_corpse);
        const auto sk      = SK(corpseTarget ? corpseTarget : rid, spellID);
        const bool conc    = a_spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration;
        const bool placement = BuffPlacementSpell(a_spell);
        const bool instant   = !placement && InstantSpell(a_spell);   // a zero-duration summon still gets SummonGate

        // ABI v47 FIRE ONCE: Harbinger itself says this claim's one cast has fired (GetClaimEndReason == kClaimEnd_Fired, readable
        // while the claim stands). False for every claim not filed fire-once. It counts as a fire OBSERVED SINCE THIS CLAIM below,
        // so the release (and the never-landed window) are the ones the observed-fire road already makes; the claim is then
        // released, and a re-cast is a NEW claim.
        const bool fireOnceFired = APMFBridge::OffenseCastFired(id, APMFBridge::kApmfHandLeft, spellID);

        // R3-1: a fire observed within the recency window is recorded in BuffRoad's own set.
        if (fireOnceFired || ComposedCast::ObservedFiring(id, APMFBridge::kApmfHandLeft, spellID,
                                         APMFBridge::kObservedFiringRecencyMs))
            g_fired[id].insert(sk);

        // R2-1: remember when this claim's fire was first observed (the bound below).
        if (!conc && !instant && (fireOnceFired || ComposedCast::ObservedFiring(id, APMFBridge::kApmfHandLeft, spellID,
                                                              APMFBridge::kObservedFiringRecencyMs)))
            g_fireSeen[id].emplace(sk, std::chrono::steady_clock::now());

        // AN INSTANT SPELL leaves no effect for an up-read to see (a cure, a dispel): its claim ends once a
        // fire is observed SINCE THIS CLAIM (the lock's stamp, the shape CastOn's own bound uses), one cast
        // per claim. The rule re-claims next lap if it still wins.
        if (instant) {
            if (const auto stamp = CastLockClaimStamp(id, kHandLeft, spellID);
                stamp != std::chrono::steady_clock::time_point{}) {
                const auto ageMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - stamp).count();
                if (fireOnceFired || ComposedCast::ObservedFiring(id, APMFBridge::kApmfHandLeft, spellID,
                                                 static_cast<std::uint32_t>(ageMs + 1))) {
                    g_fired[id].insert(sk);
                    spdlog::info("[buff] {:08X} {} ({:08X}): instant cast fired -- claim released (one cast per "
                                 "claim)", id, a_spell->GetName() ? a_spell->GetName() : "?", spellID);
                    EndBuffClaim(a_follower, a_spell, /*a_takeBack=*/true);
                    APMFBridge::TakeFireOnceSpent(id, spellID, BuffClaimTarget(a_spell, other, rid, corpseTarget));   // this gate saw the fire itself: drop the release-time latch
                    return Outcome{ Result::NoOp, "instant buff cast fired: claim released", true };
                }
            }
        }

        // BUFF, THEN BOW (marth 11-12): a FIRE-AND-FORGET claim (not a concentration, not instant, which has its own release above) lets go
        // of LEFT as soon as a fire is observed SINCE THIS CLAIM, not when the up-read says Yes or the claim's TTL runs out; the weapon can
        // be equipped straight away. takeBack follows the landed release below (a fan series keeps the spell in hand for its next
        // recipient). The up-read still decides "landed": BuffClaim declines a re-claim inside the never-landed cap (g_fireReleased).
        if (!conc && !instant) {
            if (const auto stamp = CastLockClaimStamp(id, kHandLeft, spellID);
                stamp != std::chrono::steady_clock::time_point{}) {
                const auto ageMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - stamp).count();
                if (fireOnceFired || ComposedCast::ObservedFiring(id, APMFBridge::kApmfHandLeft, spellID,
                                                 static_cast<std::uint32_t>(ageMs + 1))) {
                    g_fired[id].insert(sk);
                    g_fireReleased[id][sk] = { rid, spellID, placement, std::chrono::steady_clock::now() };
                    spdlog::info("[buff] {:08X} {} ({:08X}): fired -- left hand released at once (fire-and-forget; the weapon can be "
                                 "equipped now){}", id, a_spell->GetName() ? a_spell->GetName() : "?", spellID,
                                 g_autoBuffSeries ? " (fan series: the spell stays in hand)" : "");
                    EndBuffClaim(a_follower, a_spell, /*a_takeBack=*/!g_autoBuffSeries);
                    APMFBridge::TakeFireOnceSpent(id, spellID, BuffClaimTarget(a_spell, other, rid, corpseTarget));   // this gate saw the fire itself: drop the release-time latch
                    return Outcome{ Result::NoOp, "buff cast fired: left hand released", true };
                }
            }
        }

        // NEVER FIRED (review F1), the heal road's NeverFiredRelease shape (HealRoad.cpp): the claim's
        // lock stamp is older than kHoldLastSeenCapMs, no fire observed on LEFT within
        // kObservedFiringRecencyMs, and nothing charging or casting. Released ONCE with a WARN and the
        // rule held off for this fight (g_neverFired); NEVER the direct road (no decline-fallback).
        // A claim that has fired, or is charging (a held charge is in flight), is never cut here.
        if (const auto stamp = CastLockClaimStamp(id, kHandLeft, spellID);
            stamp != std::chrono::steady_clock::time_point{}) {
            const auto ageMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - stamp).count();
            auto& th = g_claimHands[(static_cast<std::uint64_t>(id) << 32) | spellID];
            if (th.stamp != stamp) th = { stamp };
            {
                ++th.laps;
                const auto* st = a_follower->AsActorState();
                if (st && st->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone) ++th.attacking;
                auto* held = a_follower->GetEquippedObject(true);
                const auto proxy = CastProxyOnHand(id, kHandLeft);
                if (held && (held->GetFormID() == spellID || (proxy && held->GetFormID() == proxy))) ++th.inHand;
            }
            if (ageMs >= static_cast<long long>(APMFBridge::kHoldLastSeenCapMs) &&
                !ComposedCast::ObservedFiring(id, APMFBridge::kApmfHandLeft, spellID,
                                              APMFBridge::kObservedFiringRecencyMs) &&
                !CastInFlightOnHand(a_follower, kHandLeft, spellID, CastProxyOnHand(id, kHandLeft))) {
                // "NEVER fired" is BuffRoad's own fired-this-fight set (g_fired), NOT the recency window
                // (review R2-1) and NOT the [cfc] watch latch (R3-1, wiped by six things): an
                // Invisibility broken by an attack, or a reactive ward idle between triggers, fired
                // and worked.
                if (const auto fi = g_fired.find(id); fi != g_fired.end() && fi->second.count(sk)) {
                    spdlog::info("[buff] {:08X} {} ({:08X}): fired earlier this fight, idle for {} ms with "
                                 "nothing charging -- claim released (no hold-off; the rule re-claims when it "
                                 "wants it again)", id, a_spell->GetName() ? a_spell->GetName() : "?", spellID,
                                 ageMs);
                    EndBuffClaim(a_follower, a_spell, /*a_takeBack=*/!g_autoBuffSeries);   // R3-2: a fan series keeps the spell in hand
                    return Outcome{ Result::NoOp, "buff claim idle after a fire: released", true };
                }
                spdlog::warn("[buff] {:08X} {} ({:08X}) at {:08X} NEVER FIRED this fight: claimed {} ms ago, "
                             "nothing charging -- claim RELEASED and the rule held off until the next cast-rule "
                             "reset (no direct fallback; the engine's {} caster did not fire it: see "
                             "Harbinger's [ctcensus] verdict; rule {}); over {} lap(s) of the claim: in an attack on {}, the spell in "
                             "his left hand on {}",
                             id, a_spell->GetName() ? a_spell->GetName() : "?", spellID, corpseTarget ? corpseTarget : rid, ageMs,
                             EngineRowName(ClassifyArchetype(a_spell, /*a_seat0=*/other || ExplicitSelfBuff(a_spell)).row), g_firingRule,
                             th.laps, th.attacking, th.inHand);
                g_neverFired[id].insert(sk);
                EndBuffClaim(a_follower, a_spell, /*a_takeBack=*/true);
                return Outcome{ Result::NoOp, "buff claim never fired: released, held off this fight", true };
            }
        }

        if (conc) {
            // THE WARD'S STREAM CAP, on the lock's own channel clock (HealChannelCapped: the clock runs
            // only while the engine channels it; a cap drawn once per channel from DrawConcCap's non-
            // offense band, 8-15 s). Release + re-stream while the rule wins, never a stop or a
            // cooldown. THE RANK STAYS (F4, MFO-B177's mechanism): the lock is kept with `restreamAt`
            // for the gap to this rule's re-claim, so a lower-ranked rule cannot take the left hand on
            // this transparent lap; HoldCastLock clears it on the re-claim.
            float capSec = 0.0f;
            if (!HealChannelCapped(a_follower, kHandLeft, spellID, capSec)) return std::nullopt;
            spdlog::info("[buff] {:08X} {:08X}: concentration self-buff reached its {:.1f} s stream cap -- claim "
                         "released, re-streams while the rule wins (the spell stays in hand, the lock keeps "
                         "its rank)", id, spellID, capSec);
            APMFBridge::ReleaseCastClaimOnHand(id, APMFBridge::kApmfHandLeft);   // the watch stays: it HAS fired
            if (auto it = g_castLock.find(id); it != g_castLock.end()) {
                auto& lk = it->second.hand[kHandLeft];
                if (lk.spell == spellID && g_firingRule != kNoRule && lk.owningRule == g_firingRule) {
                    lk.restreamAt   = std::chrono::steady_clock::now();
                    lk.channelSince = {};
                    lk.channelCap   = 0.0f;
                } else {
                    ClearLeftCastLockIf(id, spellID);
                }
            }
            return Outcome{ Result::NoOp, "self-buff stream cap", true };
        }
        if (instant) return std::nullopt;   // no up-read for an instant spell; the fire release is above
        const Up up = BuffUp(recip, a_spell, placement);
        if (up == Up::Blocked) {
            spdlog::info("[buff] {:08X} {:08X}: the summon limit is reached -- claim released", id, spellID);
            EndBuffClaim(a_follower, a_spell, /*a_takeBack=*/true);
            return Outcome{ Result::NoOp, "summon limit reached: claim released", true };
        }
        if (up != Up::Yes) {
            // FIRED BUT NEVER LANDED (R2-1): a fire was observed and the up-read still says No after the cap.
            if (const auto fs = g_fireSeen.find(id); fs != g_fireSeen.end()) {
                if (const auto it = fs->second.find(sk); it != fs->second.end() && up == Up::No) {
                    const auto ageMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - it->second).count();
                    if (ageMs >= static_cast<long long>(APMFBridge::kHoldLastSeenCapMs)) {
                        spdlog::warn("[buff] {:08X} {} ({:08X}) at {:08X} FIRED but NEVER LANDED: first fire observed "
                                     "{} ms ago, the buff is still not up -- claim RELEASED and the rule held off "
                                     "until the next cast-rule reset (no direct fallback; rule {})",
                                     id, a_spell->GetName() ? a_spell->GetName() : "?", spellID, corpseTarget ? corpseTarget : rid, ageMs,
                                     g_firingRule);
                        g_neverFired[id].insert(sk);
                        EndBuffClaim(a_follower, a_spell, /*a_takeBack=*/true);
                        return Outcome{ Result::NoOp, "buff claim fired but never landed: released, held off this fight", true };
                    }
                }
            }
            return std::nullopt;
        }
        g_fired[id].insert(sk);   // R3-1: it landed
#ifdef MFO_DEV_SELFTEST
        DevNoteBuffLanded(spellID);
#endif
        spdlog::info("[buff] {:08X} {:08X}: buff is up on {:08X} -- claim released (the cast landed)", id, spellID, rid);
        EndBuffClaim(a_follower, a_spell, /*a_takeBack=*/!g_autoBuffSeries);   // R3-2: a fan series keeps the spell in hand
        return Outcome{ Result::NoOp, "buff already up: claim released", true };
    }

}
