// cast/SubstrateRoad.cpp -- THE OUT-OF-COMBAT SUBSTRATE ROAD (substrate round R3 = slice S3; plan
// _evidence/2026-10-18-designs/SUBSTRATE-TO-OOC-PLAN.md "R3 detail"; rulings SUBSTRATE-RULINGS.md Q4 / Q6 / Q7).
// marth: followers cast heals, buffs and summons out of combat with the real cast animation; substrate combat is not
// combat for any client; the legacy direct cast is used only when Harbinger is absent.
//
// This file is the CAST side: which out-of-combat casts take the road (SubstrateRoadFor) and the per-cast gates in
// front of the file (FileSubstrateCast). The claim pair and its state machine are apmf/Substrate.cpp. The call
// sites stay minimal (logistics/Service.cpp, cast/Auto.cpp, cast/Summon.cpp); the logic lives here.
//
// WHICH CASTS. The road gives the CLAIM road a controller, so it serves exactly what the combat table's claim roads
// serve, minus the controller test: a Heal (ComposedCast::ChooseHealRoad's gates: bHealAnimPackage, a v5+
// Harbinger, bEquipToCast, a verified runtime) and a Buff / summon ChooseBuffRoad answers Claim or DirectNoCombat
// for (DirectNoCombat is its LAST test, so every seat / row / shape test before it passed). Not converted, by scope:
// concentration (slice S5) and hostile spells (round R4). Anything else keeps today's road and says why.
//
// NO FALLBACK (principle 7; Q4 "shouldn't happen"). Once a cast takes this road, a refusal is a logged no-cast this
// lap, never the direct road. Today's road runs only when the switch is OFF, Harbinger is absent, or Harbinger is
// present but reports the substrate unavailable (a loud once-per-session error, the declared degrade).
//
// THREADING. SubstrateRoadFor: WORKER only (ChooseBuffRoad's maps are worker-serial, and its party-combat hold reads
// the Scheduler's worker-only party-combat state). FileSubstrateCast: worker, or
// MAIN for a self recipient (the summon files from its main-thread gate; the reach gate, which reads the Sightline
// cache, runs only for another recipient). The maps here are guarded by g_roadMx (a leaf: never held across an
// APMFBridge call that takes g_subMx). The player / actor reads are the plain member
// reads the OOC table already makes on the worker (PlayerActivelyStealthing, HasMagicEffect, the AV reads).
#include "Actuation_internal.h"
#include "Scheduler.h"          // PartyCombat / PartyCombatSettling: the source gate for ooc opens
#include "Runtime.h"            // CastPathsVerified(): the ONE exact-version gate the cast paths share
#include "apmf/APMFBridge.h"    // the claim pair (apmf/Substrate.cpp), HealCastClaimSupported
#include "LocationTypes.h"      // TownAnchor: the errands' own town test (town-panic workaround)

#include <algorithm>
#include <format>
#include <string>
#include <chrono>
#include <map>
#include <mutex>
#include <tuple>
#include <unordered_map>

namespace MFO::Actuation {

    namespace {
        using RoadClock = std::chrono::steady_clock;

        // THE SUBSTRATE ROAD'S TUNABLES (principle 12: one named place). Both are LABELLED PLACEHOLDERS.
        //   kUnfiredBackoffMs: after a pair for (spell, target) CLOSES UNFIRED (field 1117: "the behaviour tree never
        //     ran within the start floor", 8 of 11 Candlelight windows, each re-filed ~1 s later), the same pair is not
        //     filed again for this long. A placeholder: 30 s is not derived from any measurement. The start floor
        //     is 10 s, so one retry per 3 floors.
        //   kOccludedTrustSec: how old an own-ray verdict may be and still refuse an open toward an OCCLUDED recipient
        //     (the heal road's kHealLosTrustSec shape).
        struct SubstrateTuning {
            static constexpr std::uint32_t kUnfiredBackoffMs = 30000;   // PLACEHOLDER
            static constexpr std::uint32_t kUnfiredRun       = 2;       // PLACEHOLDER: consecutive unfired closes before the back-off (a lone one retries: 10:25:22 / 10:30:13 fired after one)
            static constexpr float         kOccludedTrustSec = 3.0f;    // PLACEHOLDER (= kHealLosTrustSec)
        };

        std::mutex g_roadMx;
        // (follower, spell, recipient) -> this cast's pacing on this road. PER RECIPIENT, so AUTO's series reaches the
        // next ally in need while the one just served is paced. TWO windows (review F4 on 733c20cc): the SHORT floor
        // (max(fCastCooldown, 3 s)) always; the LONG one (duration x 0.9) only once Harbinger's pair for it FIRED
        // (APMFBridge::SubstrateFiredSince), so a refused / never-fired open is retried at the floor, not after the
        // buff's whole duration. Guarded by g_roadMx; cleared on revert (ResetSubstrateRoad).
        struct Pace { RoadClock::time_point filed{}; float longSecs = 0.0f; RE::FormID target = 0; };
        std::map<std::tuple<RE::FormID, RE::FormID, RE::FormID>, Pace> g_subPace;
        // (follower << 32 | spell) -> the last "stays on the direct road" line. Guarded by g_roadMx.
        std::unordered_map<std::uint64_t, RoadClock::time_point> g_directNoted;
        // follower -> the last "player sneaking" line. Guarded by g_roadMx.
        std::unordered_map<RE::FormID, RoadClock::time_point> g_sneakNoted;
        // (follower, spell, which check) -> the last "OPEN refused" reason line. Guarded by g_roadMx.
        std::map<std::tuple<RE::FormID, RE::FormID, int>, RoadClock::time_point> g_refuseNoted;

        std::uint64_t Key(RE::FormID a_f, RE::FormID a_s) { return (static_cast<std::uint64_t>(a_f) << 32) | a_s; }

        // Rate-limited line naming why an out-of-combat cast keeps today's road while the switch is on. 60 s per
        // (follower, spell): the OOC table asks every ~1 s.
        void NoteDirect(RE::Actor* a_f, RE::SpellItem* a_s, const char* a_why) {
            const auto now = RoadClock::now();
            {
                std::scoped_lock lock(g_roadMx);
                auto& t = g_directNoted[Key(a_f->GetFormID(), a_s->GetFormID())];
                if (t != RoadClock::time_point{} && now - t < std::chrono::seconds(60)) return;
                t = now;
            }
            spdlog::info("[substrate] {:08X} {} ({:08X}): stays on today's direct road (unanimated) -- {}",
                         a_f->GetFormID(), a_s->GetName() ? a_s->GetName() : "?", a_s->GetFormID(), a_why);
        }

        // Rate-limited (10 s per follower, spell, check) reason line for a follower-wide Refused: the check that said no
        // and its values. Silent refusals hid a 21 s gap in the field (2026-10-26d). Takes the already-formatted detail.
        void NoteRefused(RE::FormID a_f, RE::SpellItem* a_s, int a_check, const std::string& a_detail) {
            const auto now = RoadClock::now();
            {
                std::scoped_lock lock(g_roadMx);
                auto& t = g_refuseNoted[{ a_f, a_s->GetFormID(), a_check }];
                if (t != RoadClock::time_point{} && now - t < std::chrono::seconds(10)) return;
                t = now;
            }
            spdlog::info("[substrate] {:08X} OPEN refused this lap: {} -- {} ({:08X}) road=substrate-claim",
                         a_f, a_detail, a_s->GetName() ? a_s->GetName() : "?", a_s->GetFormID());
        }

        // The pacing windows. SHORT: fCastCooldown, at least 3 s (a refused or never-fired open is not re-filed every
        // lap). LONG: the shape the OOC table's own g_logiCastUntil uses (duration x 0.9, 300 s ceiling), applied only
        // after a FIRE, so a fired buff is not re-cast while its effect is up. A placement spell has none: SummonGate.
        float ShortPaceSecs() { return std::max(3.0f, Config::g_castCooldown.load()); }
        float LongPaceSecs(RE::SpellItem* a_s) {
            auto* ei = a_s->GetCostliestEffectItem();
            const float flo = ShortPaceSecs();
            const float dur = ei ? static_cast<float>(ei->GetDuration()) * 0.9f : 0.0f;
            return std::clamp(dur, flo, std::max(flo, 300.0f));
        }
    }

    namespace { constexpr std::uint32_t kTownFixMinAbi = 32; }   // Harbinger 0.16.0: the Spectator fix (same ABI as CastGuard kBystandersMinAbi)

    bool SubstrateRoadFor(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient, bool a_oocTable,
                          bool& a_held) {
        a_held = false;
        if (!Config::g_substrateCasts.load()) return false;   // OFF: today's road, byte for byte (nothing else read)
        if (!a_oocTable || !a_follower || !a_spell) return false;
        if (APMFBridge::SubstrateAvailability() != APMFBridge::SubstrateAvail::Available)
            return false;   // absent: silent; too old / unavailable: logged once per session inside

        const bool other = a_recipient && a_recipient != a_follower;
        const char* why = nullptr;
        // TOWN HOLD (marth 2026-11-01 workaround, ClickUp 1dfcuabc4dn; marth 2026-11-02 "Unblock, hotfix 2.8.1"):
        // Harbinger ABI 32 (0.16.0) refuses a held substrate holder at the Spectator gate, which is the town panic fix,
        // so the hold is now OFF by default. It still applies (a) when the connected Harbinger is below ABI 32 (no fix,
        // automatic) and (b) when the player sets bSubstrateBlockedInTowns = 1 (opt-in). In a hold the substrate is
        // not requested while the player is in a town: the cast takes the direct road (this function's false), the same
        // road as the switch OFF / Harbinger refusing. Same town test as the errands (Errand.cpp PlayerTownId).
        // Logged by NoteDirect (never masked). The rule in force is logged once.
        const std::uint32_t abi = APMFBridge::ErrandApiVersion();   // the existing abiVersion accessor (0 = absent)
        const bool oldHarbinger = abi < kTownFixMinAbi;
        const bool optIn = Config::g_substrateBlockedInTowns.load();
        {
            static std::atomic<bool> s_ruleNoted{ false };
            if (!s_ruleNoted.exchange(true)) {
                if (optIn)
                    spdlog::info("[substrate] town substrate casts: held (bSubstrateBlockedInTowns = 1)");
                else if (oldHarbinger)
                    spdlog::info("[substrate] town substrate casts: held (Harbinger ABI {} < {}, no Spectator fix)", abi, kTownFixMinAbi);
                else
                    spdlog::info("[substrate] town substrate casts: allowed (Harbinger ABI {})", abi);
            }
        }
        if (optIn || oldHarbinger) {
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (pc && LocationTypes::TownAnchor(pc->GetCurrentLocation()))
                why = optIn ? "the player is in a town and bSubstrateBlockedInTowns is 1 (opt-in hold)"
                            : "the player is in a town and Harbinger is below ABI 32 (no Spectator fix for the town panic, ClickUp 1dfcuabc4dn)";
        }
        if (why) {
            // fall through to the shared log + direct road below
        } else if (!Runtime::CastPathsVerified()) {
            why = "the cast roads are verified on 1.6.1170 / 1.6.1179 / 1.5.97 / 1.7.104 only";
        } else if (a_spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration) {
            why = "a concentration spell (its substrate road is slice S5)";
        } else {
            switch (CasterConsent::ClassifySpell(a_spell)) {
            case CasterConsent::SpellKind::Offense:
                why = "an attack spell (out-of-combat hostile casts are round R4)";
                break;
            case CasterConsent::SpellKind::Heal:
                // ChooseHealRoad's gates without the controller test (ComposedCast.cpp): the animated heal road.
                if (!APMFBridge::HealCastClaimSupported() || !Config::g_equipToCast.load())
                    why = "the animated heal road is switched off (bHealAnimPackage / bEquipToCast)";
                else if (a_spell->GetDelivery() == RE::MagicSystem::Delivery::kTargetLocation)
                    why = "a target-location heal (rune-shaped: no claim serves it)";
                // ChooseHealRoad's self-flip bar (review SEV-4 (e) on 733c20cc): a non-Self heal at its own caster whose
                // self-flip claim fired and never landed stays direct, as on the combat table.
                else if (!other && a_spell->GetDelivery() != RE::MagicSystem::Delivery::kSelf &&
                         HealSelfFlipBarred(a_follower->GetFormID(), a_spell->GetFormID()))
                    why = "its self-flip claim fired but never landed earlier (barred, as ChooseHealRoad bars it)";
                break;
            case CasterConsent::SpellKind::Buff: {
                // ChooseBuffRoad, log-free. DirectNoCombat is its LAST answer (every seat / row / shape test passed,
                // only the controller is missing): exactly the cast the substrate gives a controller.
                const char* bw = nullptr;
                const auto road = ChooseBuffRoad(a_follower, a_spell, /*a_log=*/false, other ? a_recipient : nullptr, &bw);
                if (road != BuffRoad::Claim && road != BuffRoad::DirectNoCombat)
                    why = bw ? bw : "the buff claim road does not serve this spell";
                break;
            }
            }
        }
        if (why) {
            NoteDirect(a_follower, a_spell, why);
            return false;
        }
        // PARTY COMBAT HOLD (fix/iaus-field-1): this cast takes the substrate road, but party combat is on, or went OFF
        // under kOocCastDebounceSecs ago. Not cast this lap (a_held), never the direct road. Asked HERE, on the worker,
        // because g_partyCombat / g_serviceClock / g_partyOffAt are worker-only (#4) and the summon files its pair on main.
        const char* hold = Scheduler::PartyCombat()
            ? "party combat is on (a follower's fight: an open here is dropped as party-combat and delays his join, field 2026-11)"
            : Scheduler::PartyCombatSettling()
                ? "party combat went OFF under 5 s ago (debounce, Scheduler::PartyCombatSettling)"
                : nullptr;
        if (hold) {
            a_held = true;
            NoteRefused(a_follower->GetFormID(), a_spell, 9, hold);
            return false;
        }
        return true;
    }

    SubstrateTry FileSubstrateCast(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient,
                                   const char* a_site) {
        if (!a_follower || !a_spell) return SubstrateTry::Refused;
        RE::Actor* recip = a_recipient ? a_recipient : a_follower;
        const bool other = recip != a_follower;
        const auto fid     = a_follower->GetFormID();
        const auto spellID = a_spell->GetFormID();
        const auto rid     = recip->GetFormID();
        const char* site   = a_site ? a_site : "?";

        // ── FOLLOWER-WIDE gates (Refused: nothing for ANY recipient this lap) ──
        // 1. THE PENDING LATCH: one pair per follower. Its open is in flight (next frame, entry one frame later), it
        //    is held, or its close grace runs: the direct road must not fire beside it, and nor may a second pair.
        if (APMFBridge::SubstrateCastPending(fid)) {
            NoteRefused(fid, a_spell, 1, std::format("a substrate pair already stands for him (pending latch, site {})", site));
            return SubstrateTry::Refused;
        }

        // 2. THE PLAYER SNEAKING (marth 2026-10-19 Q6: "refuse the open while the player sneaks"). Not cast this lap.
        if (auto* pc = RE::PlayerCharacter::GetSingleton(); pc && pc->IsSneaking()) {
            const auto now = RoadClock::now();
            bool say = false;
            {
                std::scoped_lock lock(g_roadMx);
                auto& t = g_sneakNoted[fid];
                if (t == RoadClock::time_point{} || now - t >= std::chrono::seconds(10)) { t = now; say = true; }
            }
            if (say)
                spdlog::info("[substrate] {:08X} OPEN refused: the player is sneaking (ruling Q6) -- {} ({:08X}) is "
                             "not cast while you sneak, never the direct road road=substrate-claim",
                             fid, a_spell->GetName() ? a_spell->GetName() : "?", spellID);
            return SubstrateTry::Refused;
        }

        // 2b. THE PRECONDITIONS HARBINGER'S OPEN REFUSES BY RULE (80 refusals in one 2026-10-27 session, each one applying
        //     the cast stance, minting a proxy and filing a ch.8b claim before the no). Asked here, at the source, so a
        //     request Harbinger always refuses is never filed: the player is in real combat (no substrate), he is not
        //     loaded / not high process, he is in a scene, the dialogue menu is open. Cheap plain reads only. Not cast
        //     this lap, never the direct road. What is left as an [error] now is unexpected.
        {
            const char* pre = nullptr;
            auto* pc   = RE::PlayerCharacter::GetSingleton();
            auto* proc = a_follower->GetActorRuntimeData().currentProcess;
            if (pc && pc->IsInCombat())                   pre = "the player is in combat (real combat: Harbinger opens no substrate)";
            else if (!a_follower->Is3DLoaded())           pre = "he is not loaded";
            else if (!proc || !proc->InHighProcess())     pre = "he is not in high process";
            else if (a_follower->GetCurrentScene())       pre = "he is in a scene";
            else if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME))
                                                          pre = "the dialogue menu is open";
            if (pre) {
                NoteRefused(fid, a_spell, 8, std::format("{} (site {})", pre, site));
                return SubstrateTry::Refused;
            }
        }

        // 3. CAN HE ACT (fix/mfo-can-act; plain member loads), DOES HE KNOW IT (INVARIANTS #20, the competence gate, asked
        //    here so no recipient is tried), and COMPETENCE (§5.3, CastSelfDirect's gate: the real cost and the
        //    reserve floor). The engine's own cast spends the magicka on this road.
        if (const char* cant = CannotActReason(a_follower)) {
            NoteRefused(fid, a_spell, 3, std::format("he cannot act ({})", cant));
            return SubstrateTry::Refused;
        }
        if (!a_follower->HasSpell(a_spell)) {
            NoteRefused(fid, a_spell, 4, "he does not know the spell (HasSpell false)");
            return SubstrateTry::Refused;
        }
        if (auto* avo = a_follower->AsActorValueOwner()) {
            const float cost = a_spell->CalculateMagickaCost(a_follower);
            const float have = avo->GetActorValue(RE::ActorValue::kMagicka);
            if (cost > have) {
                NoteRefused(fid, a_spell, 5, std::format("magicka {:.0f} is below the cost {:.0f}", have, cost));
                return SubstrateTry::Refused;
            }
            const float reserve = Config::g_magickaReserve.load();
            if (reserve > 0.0f) {
                const float mx = avo->GetPermanentActorValue(RE::ActorValue::kMagicka) +
                    a_follower->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kMagicka);
                if (mx > 0.0f && (have - cost) < reserve * mx) {
                    NoteRefused(fid, a_spell, 6, std::format("magicka {:.0f} - cost {:.0f} would breach the reserve floor "
                                                              "{:.0f} ({:.2f} x max {:.0f})", have, cost, reserve * mx, reserve, mx));
                    return SubstrateTry::Refused;
                }
            }
        }

        // ── PER-RECIPIENT gates (Skipped: another recipient may still be served) ──
        // 4. NORMAL REACH FOR A HEAL on someone else (HealInReach, the immediate branch's gate). Want()ed so the
        //    verdict lands next frame.
        if (other && HealsHealth(a_spell)) {
            Sightline::Want(fid, { rid }, Sightline::Basis::Own);
            if (!HealInReach(a_follower, recip, a_spell)) return SubstrateTry::Skipped;
        }

        // 4b. NEVER OPEN TOWARD AN OCCLUDED RECIPIENT (A7, field 1117: Cicero 2000 u away behind geometry, 10:24:46): the
        //     tree starts, the spell cannot reach him, the pair closes unfired. Own-ray verdict (Basis::Own, every MFO spell
        //     decision); Unknown opens as today (fail-open by design, Sightline.h). Want()ed so the verdict lands next frame.
        if (other) {
            Sightline::Want(fid, { rid }, Sightline::Basis::Own);
            if (Sightline::CheckWithin(fid, rid, SubstrateTuning::kOccludedTrustSec, Sightline::Basis::Own) ==
                Sightline::Verdict::Occluded) {
                NoteRefused(fid, a_spell, 10, std::format("the recipient {:08X} reads OCCLUDED on his own ray (site {})", rid, site));
                return SubstrateTry::Skipped;
            }
        }

        // The ch.8b target convention (BuffClaim / ComposedCast::Try): 0 = self for a Self-delivery or placement
        // spell; the caster's own FormID for a self cast of any other delivery (Harbinger's self-flip proxy, substrate
        // S1 R2 / ExplicitSelfBuff); the recipient otherwise.
        const bool placement = BuffPlacementSpell(a_spell);
        RE::FormID target = rid;
        if (!other && (placement || a_spell->GetDelivery() == RE::MagicSystem::Delivery::kSelf)) target = 0;

        // 4c. BACK OFF AN UNFIRED CLOSE (A7): this (spell, target) pair closed without firing within the backoff (a tree
        //     that never ran): not re-filed on the next lap. Logged by NoteRefused (10 s per check). Placement spells too.
        // A heal that heals health is exempt: its retry is what lands the heal.
        if (!HealsHealth(a_spell) &&
            APMFBridge::SubstrateUnfiredWithin(fid, spellID, target, SubstrateTuning::kUnfiredBackoffMs, SubstrateTuning::kUnfiredRun)) {
            NoteRefused(fid, a_spell, 11, std::format("this pair closed UNFIRED {} times in a row, the last within {} s (the substrate's tree "
                                                      "never ran?): backing off, never the direct road (site {})",
                                                      SubstrateTuning::kUnfiredRun, SubstrateTuning::kUnfiredBackoffMs / 1000, site));
            return SubstrateTry::Skipped;
        }

        // 5. PACING and ALREADY UP (not for a placement spell: SummonGate decides a summon).
        const auto now = RoadClock::now();
        if (!placement) {
            Pace pace{};
            bool have = false;
            {
                std::scoped_lock lock(g_roadMx);
                if (const auto it = g_subPace.find({ fid, spellID, rid }); it != g_subPace.end()) { pace = it->second; have = true; }
            }
            if (have) {
                const float age = std::chrono::duration<float>(now - pace.filed).count();
                if (age < ShortPaceSecs()) return SubstrateTry::Skipped;
                if (age < pace.longSecs && APMFBridge::SubstrateFiredSince(fid, spellID, pace.target, pace.filed))
                    return SubstrateTry::Skipped;
            }
            auto* ei   = a_spell->GetCostliestEffectItem();
            auto* mgef = ei ? ei->baseEffect : nullptr;
            // INVARIANTS #84: the engine's HasMagicEffect answer from the main-built mirror (iaus/EffectMirror.h). Not yet = Skipped
            // (asked for now; the next lap has it), never a re-stack on an unread recipient.
            if (mgef && ei->GetDuration() > 0)
                if (const auto fx = EffectMirror::Get(recip); !fx || fx->HasMagicEffect(mgef))
                    return SubstrateTry::Skipped;
        }

        // 6. FILE THE PAIR. MFO PUTS NOTHING IN HAND (marth 2026-10-19: "Remember we are porting everything to
        //    harbinger, so having MFO do something will just need redoing later"): the equip of the claimed spell is
        //    Harbinger's (a separate APMF round lets the engine's own AI equip it while a driving claim stands). The
        //    one line below tells the field run whether the spell was already in the left hand at the open.
        // ABI v47: an ambiguous-row buff ChooseBuffRoad let through only because its claim is fire-once (cast/BuffRoad.cpp
        // BuffFireOnce, the one decision) is opened fire-once too, so the pair's claim is bounded whatever caster is built.
        const bool filed = APMFBridge::OpenSubstrateCast(fid, spellID, target, site, BuffClaimFireOnce(a_spell, other));
        if (filed) {
            auto* left  = a_follower->GetEquippedObject(true);
            auto* right = a_follower->GetEquippedObject(false);
            spdlog::info("[substrate] {:08X} OPEN: spell in left hand = {} (left {:08X}, right {:08X}; MFO equips "
                         "nothing, Harbinger's substrate owns the equip) road=substrate-claim",
                         fid, left == a_spell ? "yes" : "no", left ? left->GetFormID() : 0u,
                         right ? right->GetFormID() : 0u);
        }
        if (!placement) {
            std::scoped_lock lock(g_roadMx);
            if (g_subPace.size() > 64)
                for (auto it = g_subPace.begin(); it != g_subPace.end();)
                    it = now - it->second.filed > std::chrono::seconds(310) ? g_subPace.erase(it) : std::next(it);
            g_subPace[{ fid, spellID, rid }] = Pace{ now, LongPaceSecs(a_spell), target };
        }
        if (!filed)
            NoteRefused(fid, a_spell, 7, std::format("Harbinger refused the open (site {}, target {:08X})", site, target));
        return filed ? SubstrateTry::Filed : SubstrateTry::Refused;   // refused: logged as an ERROR, no direct road
    }

    bool SubstrateLastWindowUnfired(RE::FormID a_follower, RE::FormID a_spell, RE::FormID a_recipient) {
        Pace pace{};
        {
            std::scoped_lock lock(g_roadMx);
            const auto it = g_subPace.find({ a_follower, a_spell, a_recipient });
            if (it == g_subPace.end()) return false;
            pace = it->second;
        }
        return !APMFBridge::SubstrateFiredSince(a_follower, a_spell, pace.target, pace.filed);
    }

    void ResetSubstrateRoad() {
        std::scoped_lock lock(g_roadMx);
        g_subPace.clear();
        g_directNoted.clear();
        g_sneakNoted.clear();
        g_refuseNoted.clear();
    }

    SubstrateTry TrySubstrateCast(RE::Actor* a_follower, RE::SpellItem* a_spell, RE::Actor* a_recipient,
                                  bool a_oocTable, const char* a_site) {
        bool held = false;
        if (!SubstrateRoadFor(a_follower, a_spell, a_recipient, a_oocTable, held))
            return held ? SubstrateTry::Refused : SubstrateTry::NotTaken;
        return FileSubstrateCast(a_follower, a_spell, a_recipient, a_site);
    }
}
