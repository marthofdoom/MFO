// EngageOnSight.cpp -- the hidden out-of-combat gambit "nearest visible enemy"
// (ClickUp 86e3errnu). Contract, threads and the no-loop rule: EngageOnSight.h.
// Harbinger side: Docs/INTEGRATION.md "Starting a fight" (ch.21) and "The recipe:
// enter combat + pin"; MFO's ch.21 claim table is apmf/CombatEntry.cpp.
#include "PCH.h"
#include "EngageOnSight.h"
#include "APMF_API.h"             // AwareSense / AwareDetail bits (ABI v18 SenseActor)
#include "apmf/APMFBridge.h"      // ch.21 entry table (CombatEntryOffered / RequestCombatEntry / ...)
#include "Config.h"
#include "Runtime.h"   // G1: Runtime::Known(), the exact-build gate
#include "LocationTypes.h"        // IsCivilised: the shared location-type table (LP-M2)
#include "Confidence.h"           // LeashRadius (the enemy must be inside it, from the player) / OfFacing
#include "MainThread.h"
#include "Sightline.h"            // MeasureNow -- the SEES test, on the main thread
#include "Targeting.h"            // the ch.20 pin (or the latch) for the same target
#include "logistics/Logistics.h"  // ReleaseTravelOnCombat -- the engage ends his loot trip

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#ifdef MFO_DEV_SELFTEST
#include "selftest/SelfTest.h"   // dev builds only: ExclusiveActive / IsRunSpawn / NoteGated
#endif

namespace MFO::EngageOnSight {

    namespace {

        using Clock = std::chrono::steady_clock;

        // One probe per follower at most this often. Sightline's own per-viewer repost
        // floor (kRepostSeconds) -- the scan and up to kMaxMeasured sightline
        // measurements are bounded to the same ~3 Hz per follower the combat
        // selectors' LoS already runs at, not the 133 ms pump.
        constexpr float kProbeFloorSecs = 0.3f;
        // Nearest-first, the sightline is measured for at most this many non-given-up
        // candidates per probe (the first VISIBLE one wins). Each measurement is one
        // engine HasLineOfSight plus, only on a CLEAR, MFO's 3-sample ray.
        constexpr int kMaxMeasured = 3;
        // ABI v18 (Harbinger SenseActor): the same bound, sized from Harbinger's per-frame
        // synchronous sight cap (kLosMaxSyncPairsPerFrame = 8 pairs). One probe may spend at most
        // 4 candidate pairs here + 4 join-estimate pairs below = 8, so a lone follower never
        // exhausts the frame; past the cap Harbinger answers kAwareDetail_SightDeferred (see
        // RunProbe) and the next probe, 0.3 s on, asks again. Hearing / proximity / engaged cost
        // no ray, so a pair sensed by those never needed the budget.
        constexpr int kMaxMeasuredSensed = 4;
        // Status lines (why the gambit is not acting) are transition-only (#79) with
        // this floor between two lines for one follower, so a gate that flaps (the
        // player crouching, confidence at the floor) cannot flood the log.
        constexpr float kStatusFloorSecs = 5.0f;
        // THE JOIN ESTIMATE (review of 72a7964, SEV-3). The confidence gate counts only the
        // enemies that would plausibly join the fight he starts: within kJoinRadius of the
        // CHOSEN target AND in sight of him or of the chosen target, given-up ones excluded.
        // kJoinRadius is a DESIGN CONSTANT, not an engine value: the engine has no single
        // "allies join within X" setting (its joining is detection-driven; the 1.6.1170 GMST
        // names were searched for Ally / Alert / Assist / Alarm / Detection and none is that
        // radius). 1500u (~21 m) is about one encounter space -- a camp, a dungeon room and
        // the next -- and well under the leash ceiling (fLeashMax 4000), so a pack on another
        // floor or across a valley is not counted, while the sight test drops what a wall
        // hides. kMaxJoinMeasured bounds the extra sightline measurements per probe; a
        // nearby enemy left unmeasured past it COUNTS (the conservative side: a count too
        // high only holds the gambit back).
        constexpr float kJoinRadius      = 1500.0f;
        constexpr int   kMaxJoinMeasured = 6;
        constexpr int   kMaxJoinSensed   = 4;   // ABI v18: see kMaxMeasuredSensed

        // ── MAIN-THREAD PROBE MIRROR ─────────────────────────────────────────────
        // Written by the main-thread probe, read by the worker. A real lock (#4:
        // cross-thread); a LEAF -- nothing is called while it is held.
        // Engage-on-sight only STARTS an engagement on a target within this fraction of the reaction
        // range, while the FULL range goes to Harbinger as ch.21 fval (review R3-1): Harbinger drops a
        // held, not-hostile target the moment it is past fval with no debounce, so a fight begun right
        // at the edge would be dropped as soon as anyone moved a few units. A distance margin, not a wait.
        constexpr float kStartRangeMargin = 0.9f;
        // ENGAGE IN A PARTY FIGHT (ClickUp 1dfcuabc4du). A standing ch.21 entry / ch.20 pin is STALE, and released, when a
        // nearer foe that is fighting the party exists and the old target stands more than this many units farther from
        // him. 500u (~7 m): the 2026-11-01 13:59 case filed Auri and Sven on a Reaver 2146u / 2177u away while the foes
        // that then joined the party fight stood well inside that, and 500u is far above the jitter of two foes in one
        // melee (no churn between near-equal foes) yet far below the range itself.
        constexpr float kStaleFarMargin = 500.0f;
        // An own-OOC follower must stay own-OOC this long, inside party combat, before the in-fight road acts: his own
        // flag flaps false mid-fight on a LoS loss (Scheduler.cpp g_partyCombat doc), and a flap is not "oblivious".
        // FLOORS: the real thresholds are sized from the follower's actual service period (a_periodSecs = roster size x
        // the 133 ms pump, one follower per tick): settle = max(floor, 2 periods), gap = 2 periods + kInFightGapFloorSecs.
        constexpr float kInFightSettleSecs = 1.5f;
        // Two in-fight services further apart than the gap are not one continuous own-OOC stretch.
        constexpr float kInFightGapFloorSecs = 0.5f;

        struct ProbeResult {
            std::uint32_t seq = 0;                  // the post sequence this answers (g_seq)
            std::vector<RE::FormID> candidates;     // every enemy in the leash, nearest (to him) first
            RE::FormID chosen   = 0;                // nearest non-given-up candidate measured VISIBLE
            float      dSelf    = 0.0f;             // chosen: distance from him
            float      dPlayer  = 0.0f;             // chosen: distance from the player
            float      leash    = 0.0f;             // the leash the probe used
            float      range    = 0.0f;             // the effective reaction distance: min(leash, fEngageOnSightRange)
            int        measured = 0;                // sightline measurements made
            int        occluded = 0;                // of those, OCCLUDED (or unknown); v18: senses == 0
            // ABI v18 (Harbinger SenseActor): the chosen target's AwareSense / AwareDetail bits
            // (0 / 0 when the probe used MFO's own Sightline), and how many candidates came back
            // kAwareDetail_SightDeferred with no other sense (NOT "no sense": asked again next probe).
            bool          sensed       = false;
            std::uint32_t senses       = 0;
            std::uint32_t detail       = 0;
            int           deferred     = 0;
            // Given-up targets this probe found GONE: unresolvable, dead, disabled,
            // unloaded, no longer hostile to the player or him (the bare engine read), or
            // farther from the player than the FIXED ceiling fLeashMax. Never keyed on the
            // confidence-scaled leash (review of 1c50696, SEV-3: a follower whose leash
            // shrank would forget a refused target still standing there, and loop).
            std::vector<RE::FormID> gone;
            // TOWN / INN FILTER (marth 2026-09-25): the player stands in a civilised place
            // and is not fighting -> no candidates at all this probe. civilSkipped = enemies
            // skipped because THEIR location is civilised (player not fighting).
            bool civilStandDown = false;
            int  civilSkipped   = 0;
            // The chosen target plus the candidates that would plausibly join (kJoinRadius).
            int  joiners        = 0;
            // The chosen target's Aggression and whether it was admitted as
            // unaggressive-but-fighting-the-party, for the ENGAGE line. (Skipped actors are
            // logged per actor, rate-limited, by IsEnemy's caller: SkipText / NoteSkip.)
            float chosenAggression    = 0.0f;
            bool  chosenUnaggressiveFighting = false;
            bool  inFight = false;   // the in-fight probe (party-fighting foes only), not the party-OOC one
            // OTHERS JOIN VIA THE FIGHTER (marth 2026-11-17): the chosen foe was admitted on a TEAMMATE's sense of it (he is
            // fighting it and senses it), not his own. 0 = his own sense. Set only by the in-fight probe.
            RE::FormID throughMate = 0;
        };
        std::mutex                                   g_probeMx;
        std::unordered_map<RE::FormID, ProbeResult>  g_probes;   // guarded by g_probeMx
        // Session generation: a probe posted before a revert/load that lands after it
        // writes nothing (ClearTransientState bumps it inside the StopPump bracket).
        std::atomic<std::uint32_t>                   g_gen{ 1 };
        // ONE monotonic post sequence for every follower, worker-only, NEVER reset (review
        // of 1c50696, SEV-3). A per-follower counter restarted at 0 when Forget erased his
        // note, so a probe still in flight from before landed with a HIGHER seq than his
        // new posts: the mirror's newer-wins guard then rejected every fresh result (he
        // was blind) until his counter caught up and matched the stale one, which then
        // engaged. With one monotonic counter a stale probe is always OLDER than any post
        // made after Forget: it can neither block a fresh result nor equal his latest post.
        std::uint32_t                                g_seq = 0;

        // ── WORKER STATE (worker-only, no lock -- #4) ────────────────────────────
        struct Note {
            std::uint32_t postedSeq   = 0;          // last probe this follower posted (a g_seq value)
            std::uint32_t consumedSeq = 0;          // last probe result acted on
            Clock::time_point lastPost{};
            // In-fight road: when the current continuous own-OOC stretch inside party combat began, and the last
            // in-fight service (a gap over kInFightGapSecs starts a new stretch).
            Clock::time_point oocSince{};
            Clock::time_point lastInFight{};
            // Given-up targets -> the postedSeq current when the entry ended. A target
            // leaves this map only when a probe posted AFTER that (seq > value) reports it
            // GONE (ProbeResult::gone).
            std::unordered_map<RE::FormID, std::uint32_t> givenUp;
            std::string       status;               // last status KEY (stable text, no live values)
            Clock::time_point statusAt{};
            // The target this gambit pinned through Targeting on its last engage (0 =
            // none). Released (if Targeting still holds that target) when the entry ends
            // and on the bEngageOnSight kill switch (review of 1c50696).
            RE::FormID        pinned = 0;
            bool              pinInFight = false;   // that pin was filed by the in-fight road (bJoinPartyFights)
            // The reaction range (ch.21 fval) of the entry filed last: lets Service tell a range drop apart.
            float             engageRange = 0.0f;
        };
        std::unordered_map<RE::FormID, Note> g_notes;
        // Followers whose LAST logistics-table evaluation stopped on a Wait rule
        // (NoteWaitRule, from logistics/Service.cpp -- the same worker). Worker-only.
        std::unordered_set<RE::FormID> g_waitHeld;

        const char* NameOf(RE::Actor* a_actor) {
            const char* n = a_actor ? a_actor->GetName() : nullptr;
            return (n && *n) ? n : "?";
        }

        float SecsSince(Clock::time_point a_t, Clock::time_point a_now) {
            if (a_t.time_since_epoch().count() == 0) return 1.0e9f;
            return std::chrono::duration<float>(a_now - a_t).count();
        }

        // Transition-only status line, floored per follower. a_key is STABLE text (the
        // transition key: no live value in it, or every changing number would be a
        // "transition"); a_detail carries the live values and is printed, never compared.
        // An EMPTY key resets silently (the toggle off is not news).
        void Status(Note& a_note, RE::Actor* a_f, RE::FormID a_id, const char* a_key, Clock::time_point a_now,
                    const std::string& a_detail = {}) {
            if (a_note.status == a_key) return;
            if (!*a_key) { a_note.status.clear(); return; }
            if (SecsSince(a_note.statusAt, a_now) < kStatusFloorSecs) return;   // keep the old key: re-tried next lap
            a_note.status   = a_key;
            a_note.statusAt = a_now;
            spdlog::info("[engage-on-sight] {} ({:08X}): {}{}", NameOf(a_f), a_id, a_key, a_detail);
        }

        const char* PinOutcomeName(Targeting::CommandOutcome a_o) {
            switch (a_o) {
            case Targeting::CommandOutcome::Changed:     return "pinned";
            case Targeting::CommandOutcome::Unchanged:   return "already pinned";
            case Targeting::CommandOutcome::Suppressed:  return "suppressed (Harbinger ended a pin on this foe)";
            default:                                     return "unavailable";
            }
        }

        // The pin this gambit filed, released if Targeting still holds it on that target
        // (once he fought, his own gambits may have moved it: then it is theirs).
        bool ReleaseOwnPin(Note& a_note, RE::FormID a_id) {
            const RE::FormID t = a_note.pinned;
            a_note.pinned = 0;
            if (!t) return false;
            if (auto cur = Targeting::Current(a_id).get(); cur && cur->GetFormID() == t) {
                Targeting::Clear(a_id);
                return true;
            }
            return false;
        }

        // A follower TOLD TO WAIT does not engage (marth 2026-09-25 kept this beside the
        // Wait-gambit gate). Vanilla "wait here" is exactly the WaitingForPlayer actor value
        // (the follower dialogue sets it and its wait package is conditioned on it; MFO's
        // [follower] state line already reads it). The earlier bare "any Sandbox package"
        // read is DROPPED: sandbox is also the ordinary follower relax/idle shape (the
        // player sitting, a follower pottering near you), so it was not that command's
        // package and blocked the gambit far more often than "told to wait" does.
        bool ToldToWait(RE::Actor* a_f) {
            auto* avo = a_f->AsActorValueOwner();
            return avo && avo->GetActorValue(RE::ActorValue::kWaitingForPlayer) > 0.0f;
        }

        // main thread (RunProbe) or the worker (Service's range-drop test); no main-thread-only state. The ENEMY test (review of 1c50696, SEV-2). Actor::IsHostileToActor
        // alone is the engine's "would attack" predicate (aggression x faction reaction,
        // disassembled AE 0x679F10 by the reviewer): with a bounty, as a stage-4 vampire or
        // a werewolf it names every guard and townsperson, and starting that fight is a
        // hold-wide crime. So, in this order:
        //   (b) a COMMANDED actor whose commander is the player or a teammate (a summon,
        //       a thrall) is never an enemy; and one whose commander has a crime faction
        //       (a guard's or townsperson's summon / thrall) counts only when it or its
        //       commander is already fighting the party (GetCrimeFaction is null for any
        //       commanded actor, so (a) below cannot see it -- review of 72a7964, SEV-4);
        //   (c) a restrained or bleeding-out actor, or one running an IgnoreCombat
        //       package, is not one to start a fight with. (A GHOST check is NOT here:
        //       Actor::IsGhost is an id call, RELOCATION_ID(36286, 37275), with no row in
        //       VerifiedAddresses.h -- backlogged as MFO-B111.);
        //   then hostile to the player OR to him (confirmed, below);
        //   (a) an actor with a CRIME FACTION (guards, townsfolk: anyone whose attack is a
        //       crime) counts only when it is ALREADY fighting the party: its
        //       currentCombatTarget resolves to the player or a teammate.
        // Hostile to HIM alone (not to the player) still counts -- CONFIRMED by marth
        // 2026-09-25: "yes, there will be fights without player involvement".
        // The Aggression actor value (0 Unaggressive, 1 Aggressive, 2 Very Aggressive,
        // 3 Frenzied). Same read as ToldToWait. main thread (RunProbe) or the worker (Service's range-drop test); no main-thread-only state.
        float AggressionOf(RE::Actor* a) {
            auto* avo = a->AsActorValueOwner();
            return avo ? avo->GetActorValue(RE::ActorValue::kAggression) : 0.0f;
        }

        float ConfidenceOf(RE::Actor* a) {
            auto* avo = a->AsActorValueOwner();
            return avo ? avo->GetActorValue(RE::ActorValue::kConfidence) : 0.0f;
        }

        // NEVER ENGAGED PROACTIVELY (marth 2026-10-12): giants, mammoths, carriage drivers,
        // ferrymen, non-combatant servants -- unless FightingParty. The factions / races come
        // from Config::g_engageOnSightSkip, resolved ONCE on first use (a thread-safe magic static: the main thread via RunProbe, or the worker via Service's range-drop test).
        struct SkipSet {
            std::vector<RE::FormID> factions;
            std::vector<RE::FormID> races;
        };
        const SkipSet& SkipSetOnce() {
            static const SkipSet s_set = [] {
                SkipSet out;
                std::string text;
                { std::lock_guard lk(Config::g_engageOnSightSkipMx); text = Config::g_engageOnSightSkip; }
                auto* dh = RE::TESDataHandler::GetSingleton();
                std::size_t pos = 0;
                while (pos <= text.size()) {
                    auto end = text.find(',', pos);
                    if (end == std::string::npos) end = text.size();
                    std::string tok = text.substr(pos, end - pos);
                    pos = end + 1;
                    const auto b = tok.find_first_not_of(" \t");
                    if (b == std::string::npos) continue;
                    tok = tok.substr(b, tok.find_last_not_of(" \t") - b + 1);
                    RE::TESForm* form = nullptr;
                    if (const auto bar = tok.find('|'); bar != std::string::npos) {
                        try {
                            const auto local = static_cast<RE::FormID>(std::stoul(tok.substr(bar + 1), nullptr, 0));
                            if (dh) form = dh->LookupForm(local, tok.substr(0, bar));
                        } catch (...) {}
                    } else {
                        form = RE::TESForm::LookupByEditorID(tok);
                    }
                    if (form && form->Is(RE::FormType::Faction)) out.factions.push_back(form->GetFormID());
                    else if (form && form->Is(RE::FormType::Race)) out.races.push_back(form->GetFormID());
                    else spdlog::info("[engage-on-sight] skip list: '{}' did not resolve to a faction or race (plugin absent?)", tok);
                }
                spdlog::info("[engage-on-sight] skip list resolved: {} faction(s), {} race(s) never engaged proactively",
                             out.factions.size(), out.races.size());
                return out;
            }();
            return s_set;
        }

        bool IsNonCombatant(RE::Actor* a) {
            const auto& set = SkipSetOnce();
            if (const auto* race = a->GetRace();
                race && std::find(set.races.begin(), set.races.end(), race->GetFormID()) != set.races.end())
                return true;
            if (set.factions.empty()) return false;
            bool hit = false;
            a->VisitFactions([&](RE::TESFaction* f, std::int8_t a_rank) {
                if (f && a_rank >= 0 && std::find(set.factions.begin(), set.factions.end(), f->GetFormID()) != set.factions.end())
                    hit = true;
                return hit;
            });
            return hit;
        }

        // FACTION REACTION STAND-IN for the engine's GetFactionReaction (AE 0x689F30, disassembled
        // by the review of a40e2c3): ONE direction (a_from's own factions' XNAM lists), a_from's
        // factions with rank < 0 skipped, no matching entry = Neutral, an Ally / Friend entry
        // overrides Enemy. Data only, no engine call. NOT modelled: the relationship-rank-first
        // step (BGSRelationship::GetRelationship is an id call with no VerifiedAddresses row).
        // Returns fight reaction: kNeutral / kEnemy / kAlly (Ally and Friend both -> kAlly).
        RE::FIGHT_REACTION ReactionOf(RE::Actor* a_from, RE::Actor* a_to) {
            std::vector<const RE::TESForm*> toFactions;
            a_to->VisitFactions([&](RE::TESFaction* f, std::int8_t a_rank) {
                if (f && a_rank >= 0) toFactions.push_back(f);
                return false;
            });
            bool enemy = false, ally = false;
            a_from->VisitFactions([&](RE::TESFaction* f, std::int8_t a_rank) {
                if (!f || a_rank < 0) return false;
                for (const auto* g : f->reactions) {
                    if (!g || std::find(toFactions.begin(), toFactions.end(), g->form) == toFactions.end()) continue;
                    if (g->fightReaction == RE::FIGHT_REACTION::kEnemy) enemy = true;
                    else if (g->fightReaction == RE::FIGHT_REACTION::kAlly || g->fightReaction == RE::FIGHT_REACTION::kFriend) ally = true;
                }
                return false;
            });
            return ally ? RE::FIGHT_REACTION::kAlly : enemy ? RE::FIGHT_REACTION::kEnemy : RE::FIGHT_REACTION::kNeutral;
        }

        // TERRITORIAL TERM (marth 2026-10-12): the engine's own IsHostileToActor tail without its
        // runtime "radius entered" flag. Aggression 0 + the NPC's AIDT aggro-radius behaviour bit
        // + a non-zero attack radius (aggroRadius[1] warn-and-attack or [2] attack) + a reaction
        // to the player or him that is Neutral or Enemy (not Ally / Friend). This is what Requiem
        // gives skeevers, wolves and bears. main thread (RunProbe) or the worker (Service's range-drop test); no main-thread-only state.
        bool IsTerritorial(RE::Actor* a, RE::Actor* a_self, RE::Actor* a_pc) {
            if (AggressionOf(a) != 0.0f) return false;
            const auto* base = a->GetActorBase();
            if (!base || !base->aiData.aggroRadiusBehaviour) return false;
            if (!base->aiData.aggroRadius[RE::ACTOR_AGGRO_RADIUS::kWarnAndAttack] &&
                !base->aiData.aggroRadius[RE::ACTOR_AGGRO_RADIUS::kAttack])
                return false;
            // Ally / Friend to EITHER party member = not territorial (ReactionOf folds Friend into kAlly).
            return ReactionOf(a, a_pc) != RE::FIGHT_REACTION::kAlly && ReactionOf(a, a_self) != RE::FIGHT_REACTION::kAlly;
        }

        // ENEMY TEST (marth 2026-10-12: "game's hostility + territorial"; field 2026-10-12: the old
        // Aggression gate skipped every skeever in Dustman's Cairn on LoreRim, where Requiem sets
        // them to Aggression 0 and makes them territorial; a faction-Enemy-only test (a40e2c3) was
        // blocked: LoreRim's faction data names almost no enemies). An actor is an enemy when it
        // is ALREADY FIGHTING THE PARTY (FightingParty -- marth 2026-09-26: "If I attack a deer it's
        // marked"), or the engine's IsHostileToActor says it is hostile to the player OR to him, or
        // it is TERRITORIAL. Never engaged proactively unless FightingParty: a Confidence-0
        // (Cowardly) creature and any crime-faction actor (guards, townsfolk); the Config skip list
        // (giant, mammoth, carriage driver, ferryman, servant ...) bars every branch, the engine's
        // hostility included (marth 2026-10-27; it barred only the territorial term before). a_why names the
        // skip reason for the log (static text, never owned).
        bool IsEnemy(RE::Actor* a, RE::Actor* a_self, RE::Actor* a_pc, const char*& a_why) {
            if (a->IsCommandedActor()) {
                auto cmd = a->GetCommandingActor();   // HOLD the NiPointer
                if (cmd && (cmd->IsPlayerRef() || cmd->IsPlayerTeammate())) { a_why = "commanded by the party"; return false; }
                if (cmd && cmd->GetCrimeFaction() && !FightingParty(a) && !FightingParty(cmd.get())) {
                    a_why = "crime faction (commander)";
                    return false;
                }
            }
            if (const auto* st = a->AsActorState()) {
                if (st->GetLifeState() == RE::ACTOR_LIFE_STATE::kRestrained || st->IsBleedingOut()) {
                    a_why = "restrained / bleeding out";
                    return false;
                }
            }
            if (const auto* pkg = a->GetCurrentPackage();
                pkg && pkg->packData.packFlags.any(RE::PACKAGE_DATA::GeneralFlag::kIgnoreCombat)) {
                a_why = "IgnoreCombat package";
                return false;
            }
            if (FightingParty(a)) return true;   // fighting the party: counts, whatever else it is
            if (ConfidenceOf(a) <= 0.0f) { a_why = "cowardly"; return false; }
            // The skip list bars EVERY proactive branch (marth 2026-10-27, his 10-12 ruling "giants: never
            // proactively"): a giant or mammoth the engine already judges hostile (Gornak, field 2026-10-27)
            // is not engaged either. One that is fighting the party still counts (FightingParty above).
            if (IsNonCombatant(a)) { a_why = "skip list (giant / mammoth / carriage / ferry / servant ...): never engaged proactively"; return false; }
            if (a->IsHostileToActor(a_pc) || a->IsHostileToActor(a_self)) {
                if (a->GetCrimeFaction()) { a_why = "crime faction"; return false; }
                return true;
            }
            if (!IsTerritorial(a, a_self, a_pc)) { a_why = "not hostile (engine: no; territorial: no)"; return false; }
            if (a->GetCrimeFaction()) { a_why = "crime faction"; return false; }
            return true;
        }

        // MAIN THREAD ONLY: Service (the worker) must NEVER call NoteSkip (its static map is unlocked).
        // Per-actor rate limit for the skip line (main thread only, like RunProbe): one line per
        // actor per kSkipLogSecs. Bounded: the map is cleared past kSkipLogMax entries.
        constexpr float kSkipLogSecs = 30.0f;
        constexpr std::size_t kSkipLogMax = 512;
        void NoteSkip(RE::Actor* a, const char* a_why) {
            static std::unordered_map<RE::FormID, Clock::time_point> s_last;
            const auto now = Clock::now();
            auto it = s_last.find(a->GetFormID());
            if (it != s_last.end() && std::chrono::duration<float>(now - it->second).count() < kSkipLogSecs) return;
            if (s_last.size() >= kSkipLogMax) s_last.clear();
            s_last[a->GetFormID()] = now;
            spdlog::info("[engage-on-sight] skipped {} ({:08X}): {} (aggression {:.0f}, confidence {:.0f})",
                         NameOf(a), a->GetFormID(), a_why, AggressionOf(a), ConfidenceOf(a));
        }

        // MAIN THREAD. TOWN / INN FILTER (marth 2026-09-25: "filter out enemies in Inns or
        // Towns, UNLESS the player is in a battle"). The keyword table, the innermost-first rule
        // and their reasoning moved UNCHANGED to LocationTypes.h (LP-M2 closing round), shared
        // with the lockpick load-door bar so the two never disagree on a lived-in place.
        bool IsCivilised(const RE::BGSLocation* a_loc) {
            return LocationTypes::Classify(a_loc) == LocationTypes::Kind::kCivilised;
        }

        // Log text for SenseActor's bits (the ENGAGE line): "sight+hearing(noise)" etc.
        std::string SenseText(std::uint32_t a_senses, std::uint32_t a_detail) {
            std::string s;
            const auto add = [&](const char* n) { if (!s.empty()) s += '+'; s += n; };
            if (a_senses & APMF_API::kSense_Sight)     add("sight");
            if (a_senses & APMF_API::kSense_Hearing) {
                add("hearing");
                if (a_detail & APMF_API::kAwareDetail_HeardNoise)  s += "(noise)";
                if (a_detail & APMF_API::kAwareDetail_HeardCombat) s += "(combat)";
            }
            if (a_senses & APMF_API::kSense_Proximity) add("proximity");
            if (a_senses & APMF_API::kSense_Engaged)   add("engaged");
            if (s.empty()) s = "none";
            if (a_detail & APMF_API::kAwareDetail_NearAnchor)    s += " [heard-by-you]";
            if (a_detail & APMF_API::kAwareDetail_EngagedAnchor) s += " [fighting-you]";
            if (a_detail & APMF_API::kAwareDetail_SightDeferred) s += " [sight-deferred]";
            return s;
        }

        // The join estimate's "can a see b" (MAIN THREAD). ABI v18: SenseActor's SIGHT bit (omnidirectional
        // own ray, no hearing: a sound is not a line of sight). kAwareDetail_SightDeferred (the frame's sync
        // cap is spent) is NOT "no sense": the pair counts, the conservative side the budget code already
        // takes. Falls back to MFO's own MeasureNow when Harbinger cannot answer.
        // MFO-B229 F7: SenseOf failing (no origin, bad args, a race to unarmed) falls back to MFO's own ray;
        // said ONCE per session (main thread only, like SenseOf itself) so the field shows the fallback ran.
        void NoteSenseFallback(bool a_v18) {
            static bool s_said = false;
            if (!a_v18 || s_said) return;
            s_said = true;
            spdlog::info("[engage-on-sight] Harbinger SenseOf could not answer (no origin / bad args / service unarmed): "
                         "falling back to MFO's own sightline measure (said once)");
        }

        bool JoinSees(bool a_v18, RE::FormID a_viewer, RE::FormID a_target) {
            if (a_v18) {
                APMFBridge::SenseReading s;
                if (APMFBridge::SenseOf(a_viewer, a_target, 0, 0.0f, s))
                    return (s.senses & APMF_API::kSense_Sight) || (s.detail & APMF_API::kAwareDetail_SightDeferred);
            }
            NoteSenseFallback(a_v18);
            return Sightline::MeasureNow(a_viewer, a_target) == Sightline::Verdict::Visible;
        }

        // OTHERS JOIN VIA THE FIGHTER (marth 2026-11-17: a follower in a fight "calls" the others). In-fight probe only,
        // MAIN THREAD. A teammate (not him, not the player) inside the leash of the PLAYER whose combat target IS a_foe
        // and who SENSES it (Harbinger SenseActor, or MFO's own ray below ABI 18) lends the joiner that sense. Returns
        // the teammate's FormID with a_out filled (the teammate's reading), 0 = none.
        RE::FormID TeammateSensing(RE::ProcessLists* a_pl, RE::Actor* a_foe, RE::Actor* a_self, RE::Actor* a_pc, float a_leash,
                                   bool a_v18, APMFBridge::SenseReading& a_out) {
            for (auto& hh : a_pl->highActorHandles) {
                auto  ptr = hh.get();          // HOLD the NiPointer
                auto* m   = ptr.get();
                if (!m || m == a_self || m == a_foe || m->IsPlayerRef() || !m->IsPlayerTeammate()) continue;
                if (m->IsDead() || m->IsDisabled() || !m->Is3DLoaded()) continue;
                if (m->GetPosition().GetDistance(a_pc->GetPosition()) > a_leash) continue;
                auto  tp = m->GetActorRuntimeData().currentCombatTarget.get();   // HOLD
                if (tp.get() != a_foe) continue;   // "in combat with it": HIS combat target is this foe
                if (a_v18 && APMFBridge::SenseOf(m->GetFormID(), a_foe->GetFormID(), a_pc->GetFormID(), 0.0f, a_out)) {
                    if (a_out.senses != 0) return m->GetFormID();
                    continue;
                }
                NoteSenseFallback(a_v18);
                if (Sightline::MeasureNow(m->GetFormID(), a_foe->GetFormID()) == Sightline::Verdict::Visible) {
                    a_out = {};
                    a_out.senses = APMF_API::kSense_Sight;
                    return m->GetFormID();
                }
            }
            return 0;
        }

        // MAIN THREAD ONLY (posted). The highActorHandles walk (resized by the main
        // thread, §0.30) and the sightline measurement (a physics query, §0.30) both
        // run here. Everything crosses back as FormIDs.
        void RunProbe(RE::FormID a_id, std::uint32_t a_seq, std::uint32_t a_gen, float a_leash, float a_range,
                      float a_goneRadius, const std::vector<RE::FormID>& a_givenUp, bool a_inFight) {
            if (g_gen.load(std::memory_order_relaxed) != a_gen) return;
            auto* self = RE::TESForm::LookupByID<RE::Actor>(a_id);
            auto* pc   = RE::PlayerCharacter::GetSingleton();
            auto* pl   = RE::ProcessLists::GetSingleton();
            if (!self || self->IsDead() || !self->Is3DLoaded() || !pc || !pl) return;   // does not land
            const auto selfPos = self->GetPosition();
            const auto pcPos   = pc->GetPosition();

            // TOWN / INN FILTER, on unless the PLAYER is fighting (read here on main; in the
            // party-OOC branch that calls Service the player is normally out of combat, so
            // this mostly reads false -- the "unless" is honoured for the frame it is not).
            const bool pcFighting = pc->IsInCombat();
            ProbeResult r;
            r.seq   = a_seq;
            r.inFight = a_inFight;
            r.leash = a_leash;
            // REACTION DISTANCE (fEngageOnSightRange, marth 2026-09-26): how far from HIM he
            // spots and charges, capped by the leash. The leash-from-PLAYER test below stays.
            r.range = std::min(a_leash, a_range);
            // IN-FIGHT probe: joining a fight the party is in, so no town / inn stand-down (it is for starting a new one).
            r.civilStandDown = !a_inFight && !pcFighting && IsCivilised(pc->GetCurrentLocation());

            std::vector<std::pair<float, RE::FormID>> found;
            std::unordered_set<RE::FormID> mateOnly;   // in-fight candidates beyond his own reaction distance
            for (auto& hh : pl->highActorHandles) {
                if (r.civilStandDown) break;
                auto  ptr = hh.get();          // HOLD the NiPointer
                auto* a   = ptr.get();
                if (!a || a == self) continue;
                if (APMFBridge::IsSubstrateAnchor(a->GetFormID())) continue;   // Harbinger's substrate anchor is never a foe (v26)
                if (a->IsPlayerRef() || a->IsPlayerTeammate()) continue;
                if (a->IsDead() || a->IsDisabled() || !a->Is3DLoaded()) continue;
                if (a->GetPosition().GetDistance(pcPos) > a_leash) continue;   // the leash is from the PLAYER
                // the reaction distance is from HIM; the in-fight road keeps a farther foe as a candidate that only a TEAMMATE's
                // sense can admit (below: others join via the fighter), still inside the leash from the player (above)
                const bool beyondHim = a->GetPosition().GetDistance(selfPos) > r.range;
                if (beyondHim && !a_inFight) continue;
                const char* why = "";
                if (a_inFight && !FightingParty(a)) continue;   // the in-fight road admits ONLY foes fighting the party
                // ...and only HOSTILE ones: a brawl partner, or a townsperson / ally who turned on the player after a
                // stray hit, has the player as currentCombatTarget but is not hostile (the brawl rule of
                // Evaluator.cpp CurrentTargetIfTrackable and Taunt.cpp: hostile to the party or to him). IsEnemy admits
                // FightingParty before its hostility test, so the in-fight road re-asserts it here.
                if (a_inFight && !a->IsHostileToActor(pc) && !a->IsHostileToActor(self)) continue;
                if (!IsEnemy(a, self, pc, why)) { NoteSkip(a, why); continue; }
                if (!a_inFight && !pcFighting && IsCivilised(a->GetCurrentLocation())) { ++r.civilSkipped; continue; }
                found.emplace_back(a->GetPosition().GetDistance(selfPos), a->GetFormID());
                if (beyondHim) mateOnly.insert(a->GetFormID());
            }
            std::sort(found.begin(), found.end());

            r.candidates.reserve(found.size());
            for (const auto& [d, fid] : found) r.candidates.push_back(fid);
            // ABI >= 18: Harbinger answers "does he SENSE it" (sight by its own omnidirectional ray,
            // hearing, proximity, engaged), anchored on the player. Below it, or when Harbinger's
            // service is not armed, MFO's own Sightline MeasureNow stays the test.
            const bool v18 = APMFBridge::LosSupported();
            const int  maxMeasured = v18 ? kMaxMeasuredSensed : kMaxMeasured;
            for (const auto& [d, fid] : found) {
                if (r.measured >= maxMeasured) break;
                if (std::find(a_givenUp.begin(), a_givenUp.end(), fid) != a_givenUp.end()) continue;
                ++r.measured;
                APMFBridge::SenseReading sr;
                RE::FormID mate = 0;        // in-fight: the teammate whose sense admitted this foe (his own did not)
                bool ownSensed = false, viaSense = false, deferred = false;
                if (!mateOnly.contains(fid)) {   // a foe beyond his reaction distance is admitted on a teammate's sense alone
                    if (v18 && APMFBridge::SenseOf(a_id, fid, pc->GetFormID(), r.range, sr)) {
                        viaSense = true;
                        ownSensed = sr.senses != 0;
                        // Deferred sight (the frame's sync cap spent, no fresh verdict) is not "no sense": counted apart; the next probe asks again.
                        deferred = !ownSensed && (sr.detail & APMF_API::kAwareDetail_SightDeferred);
                    } else {
                        NoteSenseFallback(v18);
                        ownSensed = Sightline::MeasureNow(a_id, fid) == Sightline::Verdict::Visible;
                    }
                }
                auto* t = RE::TESForm::LookupByID<RE::Actor>(fid);
                if (!ownSensed && a_inFight && t) {
                    APMFBridge::SenseReading mr;
                    if ((mate = TeammateSensing(pl, t, self, pc, a_leash, v18, mr)) != 0) { sr = mr; ownSensed = true; viaSense = v18; deferred = false; }
                }
                if (!ownSensed) { if (deferred) ++r.deferred; else ++r.occluded; continue; }
                if (viaSense) {
                    r.sensed = true;
                    r.senses = sr.senses;
                    r.detail = sr.detail;
                }
                r.throughMate = mate;
                if (mate) r.range = a_leash;   // admitted on a teammate's sense: the leash is his reach (the edge-band test and the entry's range drop read r.range)
                r.chosen  = fid;
                r.dSelf   = d;
                r.dPlayer = t ? t->GetPosition().GetDistance(pcPos) : 0.0f;
                r.chosenAggression = t ? AggressionOf(t) : 0.0f;
                r.chosenUnaggressiveFighting = t && r.chosenAggression <= 0.0f && FightingParty(t);
                break;
            }
            // THE JOIN ESTIMATE (kJoinRadius): the chosen target + every other non-given-up
            // candidate near it that he or the chosen target can see.
            if (r.chosen) {
                r.joiners = 1;
                auto* ct = RE::TESForm::LookupByID<RE::Actor>(r.chosen);
                const auto cpos = ct ? ct->GetPosition() : RE::NiPoint3{};
                int budget = v18 ? kMaxJoinSensed : kMaxJoinMeasured;
                for (const auto& [d, fid] : found) {
                    if (fid == r.chosen) continue;
                    if (std::find(a_givenUp.begin(), a_givenUp.end(), fid) != a_givenUp.end()) continue;
                    auto* o = RE::TESForm::LookupByID<RE::Actor>(fid);
                    if (!o || !ct || o->GetPosition().GetDistance(cpos) > kJoinRadius) continue;
                    if (budget <= 0) { ++r.joiners; continue; }   // unmeasured: counts (conservative)
                    --budget;
                    if (JoinSees(v18, a_id, fid)) { ++r.joiners; continue; }
                    if (budget <= 0) { ++r.joiners; continue; }
                    --budget;
                    if (JoinSees(v18, r.chosen, fid)) ++r.joiners;
                }
            }
            // Given-up targets that are GONE (see ProbeResult::gone). Hostility here is the
            // bare engine read, not IsEnemy: a target stays given up while the engine still
            // calls it hostile, whatever the filters make of it.
            for (const RE::FormID fid : a_givenUp) {
                auto* g = RE::TESForm::LookupByID<RE::Actor>(fid);
                const bool gone = !g || g->IsDead() || g->IsDisabled() || !g->Is3DLoaded() ||
                                  g->GetPosition().GetDistance(pcPos) > a_goneRadius ||
                                  (!g->IsHostileToActor(pc) && !g->IsHostileToActor(self));
                if (gone) r.gone.push_back(fid);
            }

            std::lock_guard lk(g_probeMx);
            if (g_gen.load(std::memory_order_relaxed) != a_gen) return;
            auto& slot = g_probes[a_id];
            if (slot.seq >= a_seq) return;   // an older post landing late (seq starts at 1)
            slot = std::move(r);
        }

        void PostProbe(Note& a_note, RE::FormID a_id, float a_leash, Clock::time_point a_now, bool a_inFight) {
            if (SecsSince(a_note.lastPost, a_now) < kProbeFloorSecs) return;
            a_note.lastPost = a_now;
            const std::uint32_t seq = ++g_seq;   // global and monotonic (see g_seq)
            a_note.postedSeq = seq;
            const std::uint32_t gen = g_gen.load(std::memory_order_relaxed);
            // The FIXED "gone" radius: the leash ceiling, read now (the MCM may change it).
            const float goneRadius = Config::g_leashMax.load();
            std::vector<RE::FormID> givenUp;
            givenUp.reserve(a_note.givenUp.size());
            for (const auto& [fid, s] : a_note.givenUp) givenUp.push_back(fid);
            // ABI v31: the targets given up after a NOT ENGAGED end (the bridge's registry, lift checked
            // now, on this worker) are skipped exactly like this gambit's own. Empty below ABI 31.
            for (const RE::FormID fid : APMFBridge::EngageGiveUpsOf(a_id))
                if (!a_note.givenUp.contains(fid)) givenUp.push_back(fid);
            // Capture by value: FormIDs and numbers only (the frame re-resolves).
            const float range = Config::g_engageOnSightRange.load();   // read now (the MCM may change it)
            MainThread::Post([a_id, seq, gen, a_leash, range, goneRadius, givenUp = std::move(givenUp), a_inFight]() {
                RunProbe(a_id, seq, gen, a_leash, range, goneRadius, givenUp, a_inFight);
            });
        }

    }

    // Declared in EngageOnSight.h (the area guard shares it); the body was file-local until placed-spells M3.
    bool FightingParty(RE::Actor* a_actor) {
        auto  tp = a_actor->GetActorRuntimeData().currentCombatTarget.get();   // HOLD
        auto* t  = tp.get();
        return t && (t->IsPlayerRef() || t->IsPlayerTeammate());
    }

    // a_inFight (ClickUp 1dfcuabc4du): the same gambit run while the PARTY is in combat and HE is not (Scheduler's
    // party-combat branch). Joins a fight instead of starting one: the probe admits only foes FIGHTING THE PARTY, and the
    // sneak, town / inn and confidence gates (which are for starting a NEW fight) do not apply. Commanded / restrained /
    // IgnoreCombat (IsEnemy), ToldToWait, the Wait rule and the retreat cooldown still do. Also releases a standing entry /
    // pin on a far foe when a nearer foe is fighting the party (kStaleFarMargin).
    static bool ServiceImpl(RE::Actor* a_f, RE::FormID a_id, bool a_retreatCooling, float a_minConfidence, bool a_inFight,
                            float a_periodSecs = 0.0f) {
        if (!a_f || !a_id) return false;
        const auto now = Clock::now();
        auto& note = g_notes[a_id];
        // bJoinPartyFights turned OFF while the party is out of combat: release the in-fight pin now, not at the next
        // in-fight lap (the party-OOC road runs every service).
        if (!a_inFight && note.pinned && note.pinInFight && !Config::g_joinPartyFights.load() && ReleaseOwnPin(note, a_id))
            spdlog::info("[engage-on-sight] {} ({:08X}): bJoinPartyFights off -- released the pin it filed",
                         NameOf(a_f), a_id);

        bool       standing       = false;   // in-fight only: he holds a standing entry
        RE::FormID standingTarget = 0;

        // 1) HIS ENTRY, if he holds one. Runs whatever the gates say, so an entry the
        //    Harbinger sweep ended is always recorded as given up.
        {
            RE::FormID    et     = 0;
            std::uint32_t endWhy = APMF_API::kClaimEnd_None;
            const auto st = APMFBridge::CombatEntryStateOf(a_id, &et, &endWhy);
            if (st == APMFBridge::EntryState::Standing) {
                if (!a_inFight) return true;   // pending: his lap, no logistics
                standing = true;               // in a party fight: kept unless stale (step 3), the gates still apply
                standingTarget = et;
            }
            if (st == APMFBridge::EntryState::Ended && APMFBridge::ClaimEndReasonOffered()) {
                // ABI >= 31 (marth 2026-10-27): Harbinger SAYS why it ended the entry, so nothing is guessed.
                // A NOT ENGAGED end (past the range, or no path progress) was given up by the bridge sweep the
                // moment it was noticed (APMFBridge::EngageGivenUp, lifts on state only), so it is NOT put in
                // this gambit's own given-up set. Every other end keeps today's rule: given up until GONE.
                const bool notEngaged = APMFBridge::IsNotEngagedEnd(endWhy);
                if (!notEngaged) note.givenUp[et] = note.postedSeq;
                const bool pinCleared = note.pinned == et && ReleaseOwnPin(note, a_id);
                APMFBridge::ForgetCombatEntry(a_id);
                // A "no path progress" end of a follower who is down gives nothing up (apmf/CombatEntry.cpp).
                const bool down = endWhy == APMF_API::kClaimEnd_NoPathProgress && a_f->AsActorState() &&
                                  a_f->AsActorState()->IsBleedingOut();
                if (notEngaged)
                    spdlog::info("[engage-on-sight] {} ({:08X}): entry on {:08X} ended, {}. {}{}",
                                 NameOf(a_f), a_id, et, APMFBridge::ClaimEndReasonName(endWhy),
                                 down ? "He is down: not given up"
                                      : "Given up until it moves, he closes in, or it turns on the party",
                                 pinCleared ? ", its pin released" : "");
                else
                    spdlog::info("[engage-on-sight] {} ({:08X}): entry on {:08X} is over ({}). Target given up until "
                                 "it dies, unloads, stops being hostile or is past fLeashMax from you{}",
                                 NameOf(a_f), a_id, et, APMFBridge::ClaimEndReasonName(endWhy),
                                 pinCleared ? ", its pin released" : "");
            } else if (st == APMFBridge::EntryState::Ended) {
                // THE ABI-30 PATH (Harbinger 0.15.1 and older: no GetClaimEndReason), unchanged.
                // A RANGE DROP is not a give-up (marth 2026-10-12, no waiting): Harbinger ended the
                // entry because the target is beyond fval and not hostile to the party. It cannot be
                // read through the API, so detect it here: the target is alive, still an enemy by
                // MFO's own test, and now beyond the range the entry was filed with. It then stays
                // eligible and is engaged again once it is back inside kStartRangeMargin * range.
                bool rangeDrop = false;
                if (auto* tt = RE::TESForm::LookupByID<RE::Actor>(et);
                    tt && note.engageRange > 0.0f && !tt->IsDead() && !tt->IsDisabled()) {
                    const char* why = "";
                    rangeDrop = IsEnemy(tt, a_f, RE::PlayerCharacter::GetSingleton(), why) &&
                                tt->GetPosition().GetDistance(a_f->GetPosition()) > note.engageRange;
                }
                if (!rangeDrop) note.givenUp[et] = note.postedSeq;
                // The recipe drops both handles. Release the pin only if it is still OURS.
                const bool pinCleared = note.pinned == et && ReleaseOwnPin(note, a_id);
                APMFBridge::ForgetCombatEntry(a_id);
                if (rangeDrop) {
                    spdlog::info("[engage-on-sight] {} ({:08X}): entry on {:08X} ended past the {:.0f}u range "
                                 "(Harbinger's range drop) -- NOT given up, engaged again once it is back inside "
                                 "{:.0f}u{}", NameOf(a_f), a_id, et, note.engageRange,
                                 note.engageRange * kStartRangeMargin, pinCleared ? "; its pin released" : "");
                } else
                spdlog::info("[engage-on-sight] {} ({:08X}): entry on {:08X} is over -- target given up until it "
                             "dies, unloads, stops being hostile or is past fLeashMax from you{}",
                             NameOf(a_f), a_id, et, pinCleared ? "; its pin released" : "");
            }
        }

        // 2) GATES. Off is silent (and releases the pin this gambit filed: the kill
        //    switch; the entry claims are released by the bridge's sweep). Every other
        //    stand-down is a transition line with a STABLE key.
        // Each road has its own switch (in-fight: bJoinPartyFights, NOT bEngageOnSight), and releases only the pin it filed.
        if (!(a_inFight ? Config::g_joinPartyFights.load() : Config::g_engageOnSight.load())) {
            if (note.pinned && note.pinInFight == a_inFight && ReleaseOwnPin(note, a_id))
                spdlog::info("[engage-on-sight] {} ({:08X}): {} off -- released the pin it filed",
                             NameOf(a_f), a_id,
                             (!Config::g_joinPartyFights.load() && !Config::g_engageOnSight.load())
                                 ? "bJoinPartyFights and bEngageOnSight"
                                 : (a_inFight ? "bJoinPartyFights" : "bEngageOnSight"));
            Status(note, a_f, a_id, "", now);
            return false;
        }
        if (!Runtime::Known()) {   // G1: exact builds only (was VR-only); the IsVR() below is a label
            Status(note, a_f, a_id,
                   REL::Module::IsVR() ? "inert: VR (Harbinger serves no ch.21 there, and MFO has no direct road)"
                                       : "inert: runtime not supported by this build",
                   now);
            return false;
        }
        // marth 2026-10-11: engage-on-sight runs WITHOUT auto-retreat ("a, run it without retreat"). It
        // used to stand down while bAutoRetreat was OFF (a follower who starts a fight could break it
        // off); retreat is off by default until its rework (ClickUp 86e3m5feu), so the gate made the
        // gambit dead. A follower who engages now fights the fight out, as vanilla followers do.
        if (!APMFBridge::CombatEntryOffered()) {
            Status(note, a_f, a_id, "inert: Harbinger ch.21 combat entry unavailable (Harbinger absent, older "
                                    "than ABI 14, or its ch.21 seat refused) -- MFO has no direct road", now);
            return false;
        }
        if (!a_inFight && !Config::g_engageOnSightSneaking.load()) {
            if (auto* pc = RE::PlayerCharacter::GetSingleton(); pc && pc->IsSneaking()) {
                Status(note, a_f, a_id, "standing down: you are sneaking (bEngageOnSightSneaking is OFF)", now);
                return false;
            }
        }
        if (ToldToWait(a_f)) {
            Status(note, a_f, a_id, "standing down: told to wait (WaitingForPlayer set)", now);
            return false;
        }
        if (g_waitHeld.contains(a_id)) {
            // marth 2026-09-25: "If wait is higher than anything it stops all gambits below
            // it." This gambit sits BELOW his list; the table's own last result says Wait won.
            Status(note, a_f, a_id, "standing down: a Wait rule in his gambit list holds (it outranks this gambit)", now);
            return false;
        }
        if (a_retreatCooling) {
            Status(note, a_f, a_id, "standing down: auto-retreat cooldown", now);
            return false;
        }

        // IN-FIGHT SETTLE: a continuous own-OOC stretch of kInFightSettleSecs inside party combat before acting.
        bool settled = true;
        if (a_inFight) {
            if (SecsSince(note.lastInFight, now) > 2.0f * a_periodSecs + kInFightGapFloorSecs) note.oocSince = now;
            note.lastInFight = now;
            settled = SecsSince(note.oocSince, now) >= std::max(kInFightSettleSecs, 2.0f * a_periodSecs);
        }

        // 3) THE NEWEST PROBE RESULT (the one answering his last post), once.
        ProbeResult r;
        bool have = false;
        {
            std::lock_guard lk(g_probeMx);
            if (auto it = g_probes.find(a_id);
                it != g_probes.end() && it->second.seq == note.postedSeq && it->second.seq > note.consumedSeq &&
                it->second.inFight == a_inFight) {
                r    = it->second;
                have = true;
            }
        }
        bool engaged = false;
        if (have) {
            note.consumedSeq = r.seq;
            // A given-up target leaves the set once a probe posted AFTER it was given up
            // reports it GONE. Seeing it again after that is a FRESH sighting.
            for (auto it = note.givenUp.begin(); it != note.givenUp.end();) {
                const bool gone = std::find(r.gone.begin(), r.gone.end(), it->first) != r.gone.end();
                if (r.seq > it->second && gone) {
                    spdlog::info("[engage-on-sight] {} ({:08X}): {:08X} is gone (dead, unloaded, no longer hostile "
                                 "or past fLeashMax) -- no longer given up", NameOf(a_f), a_id, it->first);
                    it = note.givenUp.erase(it);
                } else {
                    ++it;
                }
            }
            // STALE FAR ENTRY (in-fight, B): the standing entry / pin names a foe that is more than kStaleFarMargin
            // farther from him than the nearest sensed foe fighting the party. Release it through the existing paths
            // (ReleaseOwnPin + ForgetCombatEntry) and fall through to engage the nearer one this lap.
            if (standing && settled && r.chosen && r.chosen != standingTarget &&
                !note.givenUp.contains(r.chosen) && !APMFBridge::EngageGivenUp(a_id, r.chosen)) {
                auto* old = RE::TESForm::LookupByID<RE::Actor>(standingTarget);
                const float dOld = old ? old->GetPosition().GetDistance(a_f->GetPosition()) : 1.0e9f;
                if (dOld > r.dSelf + kStaleFarMargin) {
                    const bool pinCleared = note.pinned == standingTarget && ReleaseOwnPin(note, a_id);
                    APMFBridge::ForgetCombatEntry(a_id);
                    spdlog::info("[engage-on-sight] {} ({:08X}): entry on {:08X} ({:.0f}u from him) is stale: {:08X} "
                                 "({:.0f}u) is fighting the party -- released{}",
                                 NameOf(a_f), a_id, standingTarget, dOld, r.chosen, r.dSelf,
                                 pinCleared ? ", its pin released" : "");
                    standing = false;
                }
            }
            if (standing) {
                // kept: still the best (or not yet comparable)
            } else if (!settled) {
                // flap guard: not yet a continuous own-OOC stretch
            } else if (r.civilStandDown) {
                Status(note, a_f, a_id, "standing down: in a town/inn, player not fighting", now);
            } else if (!r.chosen) {
                if (r.civilSkipped > 0 && r.candidates.empty())
                    Status(note, a_f, a_id, "standing down: the enemies in view are in a town/inn, player not fighting",
                           now, fmt::format(" -- {} skipped", r.civilSkipped));
                else
                    Status(note, a_f, a_id, "armed: watching for a visible enemy inside the leash", now);
#ifdef MFO_DEV_SELFTEST
            } else if (SelfTest::ExclusiveActive(a_id) && !SelfTest::IsRunSpawn(r.chosen)) {
                // EXCLUSIVE SELF-TEST: only the test's own spawned foe is a test action to (re)engage; any other foe stays gated.
                SelfTest::NoteGated(a_id, "engage-on-sight (a foe that is not the test's spawn)");
#endif
            } else if (!note.givenUp.contains(r.chosen) && !APMFBridge::EngageGivenUp(a_id, r.chosen)) {
                // (EngageGivenUp: a not-engaged give-up recorded after this probe was posted, ABI v31.)
                // The confidence gate on the IN-COMBAT estimate (review of 1c50696): the Of()
                // he would read once fighting as many foes as the probe counted, against the
                // engage bar (the retreat floor + 0.15) -- so he never starts a fight he would
                // flee at the first damage.
                const int   foes = std::max(1, r.joiners);   // the join estimate, not every enemy in the leash
                const float conf = Confidence::OfFacing(a_f, foes);
                auto* t = RE::TESForm::LookupByID<RE::Actor>(r.chosen);
                if (!a_inFight && conf < a_minConfidence) {
                    Status(note, a_f, a_id, "standing down: his in-combat confidence estimate is under the engage "
                                            "bar (he would start a fight only to flee it)", now,
                           fmt::format(" -- estimate {:.2f} against {} foe(s) that would join, bar {:.2f}", conf, foes,
                                       a_minConfidence));
                } else if (r.dSelf > r.range * kStartRangeMargin) {
                    Status(note, a_f, a_id, "armed: nearest enemy is in the edge band (beyond 0.9 x range)", now);
                } else if (t && !t->IsDead() && !t->IsDisabled() && !APMFBridge::FileStyleBeforeEntry(a_id)) {
                    // His class style claim goes in BEFORE the entry (the new controller reads it when built); a heavy-armor read
                    // is outstanding: the entry waits this lap, the next probe asks again.
                    Status(note, a_f, a_id, "armed: waiting for his armor read before filing the entry's combat style", now);
                } else if (t && !t->IsDead() && !t->IsDisabled()) {
                    std::uint32_t h = 0;
                    switch (APMFBridge::RequestCombatEntry(a_id, r.chosen, &h, r.range, a_inFight)) {
                    case APMFBridge::EntryResult::Filed: {
                        note.engageRange = r.range;
                        // The recipe's second handle: pin the same target (ch.20 waits until the
                        // entry has made it a combat-group target). Through Targeting, so there is
                        // ONE pin per follower and his foe gambits re-point it once he fights.
                        const char* pin = "off (bCommandTarget)";
                        if (Targeting::Commandable()) {
                            const auto o = Targeting::CommandEx(a_id, t->GetHandle());
                            pin = PinOutcomeName(o);
                            if (o == Targeting::CommandOutcome::Changed || o == Targeting::CommandOutcome::Unchanged)
                            { note.pinned = r.chosen; note.pinInFight = a_inFight; }
                        }
                        // Preempt logistics the way player combat does: his loot trip ends now.
                        Logistics::ReleaseTravelOnCombat(a_f);
                        Status(note, a_f, a_id, "armed: watching for a visible enemy inside the leash", now);
                        // ABI v18: the senses that fired (Harbinger SenseActor) replace the sightline text.
                        const std::string basis = r.sensed
                            ? fmt::format("senses={} (detail {:#x})", SenseText(r.senses, r.detail), r.detail)
                            : std::string("sightline=VISIBLE");
                        if (a_inFight) {
                            // Others join via the fighter (marth 2026-11-17): said once, with the entry.
                            std::string via;
                            if (r.throughMate) {
                                auto* m = RE::TESForm::LookupByID<RE::Actor>(r.throughMate);
                                via = fmt::format("; JOINS THROUGH TEAMMATE {} ({:08X}), who fights it and senses it (his own sense found none "
                                                  "or it is past his reaction distance; reach = the leash)", NameOf(m), r.throughMate);
                            }
                            spdlog::info("[engage-on-sight] {} ({:08X}) joins the party's fight: {} ({:08X}) {:.0f}u from him "
                                         "(range {:.0f}u), {}, {} candidate(s); ch.21 entry h={}; ch.20 pin: {}{}",
                                         NameOf(a_f), a_id, NameOf(t), r.chosen, r.dSelf, r.range, basis,
                                         r.candidates.size(), h, pin, via);
                        }
                        else
                        spdlog::info("[engage-on-sight] {} ({:08X}) ENGAGE {} ({:08X}): nearest {} enemy, "
                                     "{:.0f}u from him (range {:.0f}u), {:.0f}u from you (leash {:.0f}u), {} "
                                     "({} measured, {} not sensed/visible, {} sight-deferred), {} candidate(s), {} would join; ch.21 entry "
                                     "h={}; ch.20 pin: {}; in-combat confidence estimate {:.2f}; target aggression "
                                     "{:.0f}{}",
                                     NameOf(a_f), a_id, NameOf(t), r.chosen, r.sensed ? "sensed" : "visible",
                                     r.dSelf, r.range, r.dPlayer, r.leash, basis,
                                     r.measured, r.occluded, r.deferred, r.candidates.size(), foes, h, pin, conf,
                                     r.chosenAggression,
                                     r.chosenUnaggressiveFighting ? " (unaggressive, but fighting the party: counts)" : "");
                        engaged = true;
                        break;
                    }
                    case APMFBridge::EntryResult::Standing:
                        engaged = true;   // cannot happen (checked above); treat as pending
                        break;
                    case APMFBridge::EntryResult::SeatAbsent:   // logged once by the bridge
                    case APMFBridge::EntryResult::Invalid:
                    default:
                        break;
                    }
                }
            }
        }
        if (engaged) return true;

        // 4) THE NEXT PROBE. The leash is read here, on the worker, exactly as the loot
        //    leash is (Confidence::LeashRadius -- out of combat it is vitality only).
        PostProbe(note, a_id, Confidence::LeashRadius(a_f), now, a_inFight);
        return standing;   // a standing in-fight entry is still his lap (pending), like the party-OOC early return
    }

    bool Service(RE::Actor* a_f, RE::FormID a_id, bool a_retreatCooling, float a_minConfidence) {
        return ServiceImpl(a_f, a_id, a_retreatCooling, a_minConfidence, false);
    }

    bool ServiceInFight(RE::Actor* a_f, RE::FormID a_id, bool a_retreatCooling, float a_minConfidence, float a_periodSecs) {
        return ServiceImpl(a_f, a_id, a_retreatCooling, a_minConfidence, true, a_periodSecs);
    }

    void NoteWaitRule(RE::FormID a_id, bool a_waitHolds) {
        if (a_waitHolds) g_waitHeld.insert(a_id);
        else             g_waitHeld.erase(a_id);
    }

    void Forget(RE::FormID a_id) {
        APMFBridge::ForgetCombatEntry(a_id);
        APMFBridge::ForgetEngageGiveUps(a_id);   // ABI v31 not-engaged give-ups (also the pin table's)
        g_notes.erase(a_id);
        g_waitHeld.erase(a_id);   // g_seq is NOT reset: a probe still in flight stays older than any new post
        std::lock_guard lk(g_probeMx);
        g_probes.erase(a_id);
    }

    void ClearTransientState() {
        g_gen.fetch_add(1, std::memory_order_relaxed);
        g_notes.clear();
        g_waitHeld.clear();
        std::lock_guard lk(g_probeMx);
        g_probes.clear();
    }

}
