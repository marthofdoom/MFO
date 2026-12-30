// logistics/Service.cpp -- the per-follower logistics TICK: ServiceFollower, the
// one out-of-combat action a follower takes per idle tick (drink, torch, shed,
// loot excursion and travel legs, economy probe), and the DRINK path it and
// DrinkPotion share (DrinkBest, file-local).
// Split out of the old native/Logistics*.cpp by the wave-2 subsystem-folder split
// (2026-09-25): a pure move, proven function by function with tools/splitcheck.
#include "PCH.h"
#include "Logistics.h"
#include "Logistics_internal.h"
#include "probes/Probes.h"   // N0 [probe-trust]: the lived signs of an ended ch.19 leg (log only)
#include "GemRules.h"   // the split modules' shared substrate
#include "Evaluator.h"
#include "Vocabulary.h"
#include "Config.h"
#include "cast/CostParity.h"   // ClickUp 1dfcuabcr0c: the direct deduct charges the player-curve cost
#include "cast/Actuation.h"   // cast-in-logistics: reuse the combat cast path (Fire)
#include "CasterConsent.h"  // ClassifySpell: beneficial-vs-hostile OOC cast routing
#include "apmf/APMFBridge.h"   // IsHealCastActive: label the OOC concentration log (F1/F4 fix)
#include "ComposedCast.h"  // HeldOffBy: an Applied that was a HOLD, not a delivery (amendment (b))
#include "TeleportCompat.h" // follower-teleport mod leash clamp + teleport recognition (86e3ec824)
#include "Lotd.h"          // LOTD awareness: the museum gambit + deposit trip (feat/mfo-lotd)
#include "Errand.h"        // town errands (R1a): Tick / TryStart
#include "Storage.h"       // off-class storage (86e3t212u): Tick
#include <algorithm>      // std::sort/std::min/std::erase_if (healing stock cap)
#include <cmath>          // std::sin/cos/sqrt for the view cone
#include <unordered_set>  // keepWeapons: best-of-each-class protection set
#include <array>          // P7: fixed-size per-slot travel-intent table
#include <cctype>         // std::tolower: keyword-name school match (v1.0.31)
#include <utility>        // std::pair: the school-name keyword table (v1.0.31)
#include <string_view>    // #coinfix: editorID string match on an item's own keywords
#include "Confidence.h"   // the confidence leash (core tenet)
#include "Packages.h"     // Option A: LootTravelFill / LootTravelClear
#include "Forms.h"        // g_travelPackage / g_lootQuest (WALK diagnostic)
#include "Probe.h"        // Probe::CrosshairTarget (the QuickLoot-aware claim signal)
#include "ItemCatalog.h"  // load-order item catalog: potion class + never-loot exclusions
#include "MEOBridge.h"    // MEO gem transfer on gear swap (#17) + WornUid
#include "Papyrus.h"      // route 2b acquire probe: VM-dispatched ObjectReference.Activate
#include "MainThread.h"   // the pump (§0.37): live-vendor reads MUST run on the main thread
#include "EngineOps.h"     // INVARIANTS #83: the drink runs on the main thread
#include "Sightline.h"    // LoS + line-of-fire gate on the OOC hostile-FF direct fallback
#include "Followers.h"    // #62 on-load beast-head sweep iterates g_active (main thread)
#include "Diagnostics.h"  // SEV-1: PumpTickGate/CurrentPumpEpoch to drain the loot-waiver sink
#include "EngageOnSight.h" // marth: a winning Wait rule here also stops engage-on-sight (NoteWaitRule)
#include <functional>     // #62 self-reposting on-load sweep closure
#include <memory>         // std::shared_ptr for that closure
#ifdef MFO_DEV_SELFTEST
#include "selftest/SelfTest.h"   // dev builds only: ExclusiveActive / NoteGated
#endif
#include "TradeBridge.h"  // #21 econ bridge: MFO_Trade Papyrus round-trip (Phase 0 self-test)
#include <mutex>          // #69: g_stockMx -- g_stockGear is a real cross-thread map (worker + co-save)

// <windows.h> is BANNED outside Board.cpp (it #defines GetObject and hijacks
// BGSDefaultObjectManager::GetObject<T>) -- so declare the one Win32 call we
// need by hand, exactly as Targeting.cpp does. Used only for QuickLoot presence.
extern "C" __declspec(dllimport) void* __stdcall GetModuleHandleA(const char* a_name);

// The logistics table. DESIGN.md §4.8. Out-of-combat upkeep: drink H/S/M
// potions, loot arrows / potions / better gear -- one action per idle tick,
// behind bLogistics, and NEVER interleaved with the combat table (§4.8).

namespace MFO::Logistics {

    namespace {

        // ── DRINK ───────────────────────────────────────────────────────────
        // Consume the BEST (highest-magnitude) restore potion of a_which the
        // follower already carries. The AlchemyItem equip path IS the vanilla
        // "drink" for an actor (DESIGN §4.5 Tier A). Reads/mutates the named
        // follower only.
        std::uint64_t drinkKey(RE::FormID a_fid, RE::ActorValue a_av) {
            return (static_cast<std::uint64_t>(a_fid) << 8) | static_cast<std::uint8_t>(a_av);
        }

        bool DrinkBest(RE::Actor* a_follower, RE::ActorValue a_which) {
            // CAN HE ACT (fix/mfo-can-act)? A bleeding-out / downed / paralysed
            // follower drinks nothing. Checked here (the worker's gate), and AGAIN on the
            // main thread right before the apply (EngineOps::Drink: the drink itself is
            // posted, INVARIANTS #83). Refused = no potion consumed, logged once.
            if (const char* why = Actuation::CannotActReason(a_follower)) {
                Actuation::NoteRefusedApply(a_follower->GetFormID(), "drink", why, 0, a_follower->GetFormID());
                return false;
            }
            // COOLDOWN: a restore potion works over its duration; do not chain-
            // drink the stack while the first is still active (M5).
            const auto key = drinkKey(a_follower->GetFormID(), a_which);
            if (auto it = g_drinkUntil.find(key);
                it != g_drinkUntil.end() && std::chrono::steady_clock::now() < it->second) {
                return false;
            }

            // IN COMBAT drink the STRONGEST (survival first). OUT of combat, drink the
            // WEAKEST potion that still covers the missing amount -- topping up with an
            // Ultimate potion to heal a scratch is the wasteful "burns the best potion"
            // tell (Fable P10). If nothing single-handedly covers the deficit, fall to
            // the strongest to close the most gap.
            const bool  inCombat = APMFBridge::InCombat(a_follower);   // a Harbinger substrate is not combat (ABI v26)
            float deficit = 0.0f;
            if (!inCombat) {
                if (auto* avo = a_follower->AsActorValueOwner())
                    deficit = std::max(0.0f, avo->GetPermanentActorValue(a_which) -
                                             avo->GetActorValue(a_which));
            }

            RE::AlchemyItem* strong = nullptr; float strongMag = -1.0f;
            RE::AlchemyItem* cover  = nullptr; float coverMag  = std::numeric_limits<float>::max();
            for (auto& [obj, data] : InvSnap::Items(a_follower)) {
                if (!obj || data.first <= 0) continue;
                auto* alc = obj->As<RE::AlchemyItem>();
                if (!alc || PotionRestores(alc) != a_which) continue;
                // Largest restore magnitude on the resource the potion is FOR (the same
                // value-modifier gate as PotionRestores), not the costliest effect's.
                const float mag = PotionMagnitude(alc);
                if (mag > strongMag) { strongMag = mag; strong = alc; }
                if (!inCombat && mag + 0.5f >= deficit && mag < coverMag) { coverMag = mag; cover = alc; }
            }
            RE::AlchemyItem* best = (!inCombat && cover) ? cover : strong;
            if (!best) {
                // REGRESSION GUARD [potprobe]: a wanted drink found no potion. If the
                // follower carries alchemy anyway, a classifier regression (a mod
                // reworking potion archetypes -> PotionRestores misreads them) is the
                // suspect -- dump the raw archetype/AV so it is diagnosable. Silent
                // when the follower simply has no alchemy. Rate-limited 15s/follower.
                static std::unordered_map<RE::FormID, Clock::time_point> s_nextPotProbe;
                auto& pn = s_nextPotProbe[a_follower->GetFormID()];
                const auto tnow = std::chrono::steady_clock::now();
                if (pn.time_since_epoch().count() == 0 || tnow >= pn) {
                    pn = tnow + std::chrono::seconds(15);
                    std::string dump;
                    for (auto& [obj, data] : InvSnap::Items(a_follower)) {
                        if (!obj || data.first <= 0) continue;
                        auto* alc = obj->As<RE::AlchemyItem>();
                        if (!alc || alc->IsFood() || alc->IsPoison()) continue;
                        const auto* eff = alc->GetCostliestEffectItem();
                        auto* mgef = eff ? eff->baseEffect : nullptr;
                        dump += std::format(" [{} x{} arch={} primAV={} -> restores={}]",
                            alc->GetFullName() ? alc->GetFullName() : "?", data.first,
                            mgef ? static_cast<int>(mgef->data.archetype) : -1,
                            mgef ? static_cast<int>(mgef->data.primaryAV) : -1,
                            static_cast<int>(PotionRestores(alc)));
                    }
                    if (!dump.empty())
                        spdlog::info("[potprobe] {:08X} want={} -- no match, but carries alchemy:{}",
                                     a_follower->GetFormID(), static_cast<int>(a_which), dump);
                }
                return false;
            }

            auto* mgr = RE::ActorEquipManager::GetSingleton();
            if (!mgr) return false;
            // Equipping a potion on an actor consumes it -- the documented Tier A
            // path. One unit; the engine removes it from the pack. INVARIANTS #83: the equip
            // runs on the MAIN thread (EngineOps::Drink: posted from this tick, one frame later,
            // re-checked there: he can still act and still holds one). It is queued ahead of this
            // tick's snapshot build pass, so the next tick reads his pack after the drink. The
            // cooldown and the [bleed] attribution below are the worker's ledger of what it ASKED.
            EngineOps::Drink(a_follower, best, "drink (restore potion)");
            if (a_which == RE::ActorValue::kHealth)   // [bleed] attribution (fix/mfo-can-act)
                Actuation::NoteHealLanded(a_follower->GetFormID(), a_follower->GetFormID(), best->GetFormID());
            // Gate this AV for the potion's own duration (min one logistics
            // interval), so the next tick does not drink the rest of the stack.
            float dur = 1.0f;
            if (const auto* eff = best->GetCostliestEffectItem())
                dur = std::max<float>(1.0f, static_cast<float>(eff->GetDuration()));
            g_drinkUntil[key] = std::chrono::steady_clock::now() +
                                std::chrono::milliseconds(static_cast<int>(dur * 1000.0f));
            return true;
        }

    }

    // ── public: actuation ───────────────────────────────────────────────────

    // Public forwarder so Actuation (the combat dispatcher) drinks through the
    // exact same cooldown-gated path as the logistics table. NOT gated on
    // bLogistics: that flag governs OUT-OF-COMBAT looting/drinking; an in-combat
    // drink is a combat gambit, and the gate is that the player assigned it.
    bool DrinkPotion(RE::Actor* a_follower, RE::ActorValue a_which) {
        if (!a_follower) return false;
        return DrinkBest(a_follower, a_which);
    }

    // target FormID -> last tick a corpse arrival was held by a PENDING guard answer (worker-only, like the slots); the excursion-cap sweep
    // reads it so a never-judged body is not MarkTravelFailed.
    static std::unordered_map<RE::FormID, Clock::time_point>& GuardHeldAt() {
        static std::unordered_map<RE::FormID, Clock::time_point> m;
        if (m.size() > 64) m.clear();
        return m;
    }
    // MUSEUM PRIORITY (review F1): when the rule loop last REALLY fired a heal for a
    // follower (worker-serial like g_nextTick). A steady-clock stamp read against a 6 s
    // window, so a stale entry after a load or a reused FormID expires on its own.
    static std::unordered_map<RE::FormID, Clock::time_point> g_healFiredAt;
    // ... and when a heal-rule CONDITION match last ended his deposit trip (review
    // R2-2): suppresses further match-yields until a heal really fires.
    static std::unordered_map<RE::FormID, Clock::time_point> g_healMatchYieldAt;

#ifdef MFO_DEV_SELFTEST
    // EXCLUSIVE SELF-TEST, THE RUN'S OWN LOGISTICS ROWS (1214b summon.count_*: the test's own logistics row never ran, because the
    // exclusive gate in ServiceFollower returned before the rule table). Called ONLY from that gate, so nothing else of the service
    // runs for him (no loot / errand / storage / potion / equip / economy, no stock snapshot, no travel backstop, no idle tail). It
    // walks the logistics table through Eval::Evaluate, which in exclusive mode already yields ONLY the run's own rows (Evaluator.cpp,
    // the RunRowUids filter), and runs ONE action shape: a summon cast (cast self / target / player naming a summon spell), on the
    // same call the rule loop below makes (Actuation::CastSummonOnce, its "SUMMON = ONE-SHOT CONJURE" branch). Any other action a
    // run row names is NOT run here (NoteGated); the runner refuses to start a test whose logistics temp row is not a summon cast
    // (selftest/Runner.cpp, REACHABILITY GUARD), so this path and that guard describe the same set. Same cadence (g_nextTick,
    // kLogisticsInterval), the same bLogistics switch and the same can-act gate as the real loop. WORKER, like ServiceFollower; no engine write (CastSummonOnce
    // posts its cast to the main thread).
    // EVIDENCE (review F3 of 1d9fca2b): every outcome, the skips included (cannot act, a substrate pair standing, the spell not on him),
    // is one `[logistics] ... self-test run row` line per change of outcome, and the de-dup starts over for each run (keyed by the run's
    // first row uid, unique per run), so a run that never casts always says why in its own lines.
    static void ServiceRunRowsOnly(RE::Actor* a_follower, const FollowerState& a_state, Clock::time_point a_now) {
        if (!Config::g_logistics.load()) return;   // the real loop's subsystem switch (bLogistics 0 = no logistics row runs)
        const auto id  = a_follower->GetFormID();
        auto&      due = g_nextTick[id];
        if (due.time_since_epoch().count() != 0 && a_now < due) return;
        due = a_now + kLogisticsInterval;
        struct LastWhy { std::uint32_t run = 0; std::string why; };
        static std::unordered_map<RE::FormID, LastWhy> s_lastWhy;   // worker-serial: one line per change of outcome, per run
        auto& last = s_lastWhy[id];
        {
            const auto uids = SelfTest::RunRowUids(id);
            const std::uint32_t run = uids.empty() ? 0 : uids.front();
            if (last.run != run) last = { run, {} };
        }
        const auto note = [&](int a_rank, RE::FormID a_spell, int a_want, const std::string& a_why) {
            if (last.why == a_why) return;
            last.why = a_why;
            spdlog::info("[logistics] {:08X} self-test run row {} (summon {:08X}, count {}): {}", id, a_rank, a_spell, a_want, a_why);
        };
        if (const char* why = Actuation::CannotActReason(a_follower)) {
            note(-1, 0, 0, std::string("skipped, he cannot act: ") + why);
            return;
        }
        for (int start = 0;;) {
            const auto choice = Eval::Evaluate(a_follower, a_state, Table::Logistics, start);
            if (choice.rank < 0) break;
            start = choice.rank + 1;
            const auto& op = choice.actionOpcode;
            RE::SpellItem* sp = nullptr;
            if (op == Vocab::kActCastSelf || op == Vocab::kActCastTarget || op == Vocab::kActCastPlayer)
                sp = RE::TESForm::LookupByID<RE::SpellItem>(choice.actionParam);
            if (!sp || !Actuation::IsSummonSpell(sp)) {
                SelfTest::NoteGated(id, "a run logistics row whose action is not a summon cast (exclusive mode runs only those)");
                continue;
            }
            // the rule loop's own skips, same order, each logged
            if (APMFBridge::SubstrateCastPending(id)) {
                note(choice.rank, sp->GetFormID(), choice.summonWant, "skipped, an out-of-combat substrate pair stands for him");
                continue;
            }
            if (!a_follower->HasSpell(sp)) {
                note(choice.rank, sp->GetFormID(), choice.summonWant, "skipped, he does not know the spell (the fixture's teach is gone)");
                continue;
            }
            const auto out = Actuation::CastSummonOnce(a_follower, sp, choice.rank, "logistics", op, choice.summonWant);
            if (out.reason != "summon dispatched to the main thread")   // a dispatch: the main thread's [summon] line says it
                note(choice.rank, sp->GetFormID(), choice.summonWant, out.reason);
            if (out.result == Actuation::Result::Fired) break;   // the rule loop's own stop (CastSummonOnce is transparent today)
        }
    }
#endif

    void ServiceFollower(RE::Actor* a_follower, const FollowerState& a_state) {
        if (!a_follower) return;
        if (!InvSnap::Ready(a_follower)) return;   // INVARIANTS #84: nothing here is decided, confirmed or pruned on an unread pack (never inside a tick for a party member: the tick gate)
        // #78: per-follower MFO master switch. The Scheduler already gates the
        // whole tick (combat + this OOC path) on mfoEnabled and releases held
        // state on the OFF edge, so this is pure defence-in-depth: a disabled
        // follower gets no logistics / economy / loot even if reached another way.
        if (!a_state.mfoEnabled) return;
#ifdef MFO_DEV_SELFTEST
        // EXCLUSIVE SELF-TEST (selftest/SelfTest.h ExclusiveActive): while a run with temp rows is active on him, no loot / errand /
        // storage / potion / equip-authority / economy action runs ("When tests are running only test actions run"). A loot trip armed
        // before the run began is ended the way his own combat ends it, so nothing keeps walking him away from the test.
        // The run's OWN logistics rows (only summon casts) still run, through ServiceRunRowsOnly and nothing else.
        if (SelfTest::ExclusiveActive(a_follower->GetFormID())) {
            SelfTest::NoteGated(a_follower->GetFormID(), "logistics service (loot, errands, storage, potions, equip, economy)");
            ReleaseTravelOnCombat(a_follower);
            ServiceRunRowsOnly(a_follower, a_state, Clock::now());
            return;
        }
#endif
        g_svc = &a_state;   // loot code reads the gambit table through this (worker-sequential)
        ++g_svcSeq;         // IAUS loot: a new tick, so its per-tick inventory read is stale

        // #69: snapshot the follower's OWN gear the very FIRST time MFO manages
        // them -- before HealExcludedWeapon/ShedOffRoleWeapon/loot touch a
        // single item. First management is recruit for a new follower (nothing
        // looted yet); a no-op for anyone already snapshotted this session or
        // loaded from the co-save.
        EnsureStockSnapshot(a_follower);

        const auto id  = a_follower->GetFormID();
        const auto now = Clock::now();

        // R1: the gate re-admit sweep (timer / near / player-moved-through) runs EVERY service lap, ahead of every early return below, so the
        // player's pass sample is never starved by a walking leg, a stuck cooldown, a sneak hold or a party fight (NoteInCombat feeds it there). Worker,
        // like LootNearby; one atomic load when no gate exists.
        GateReadmitSweep(now);

        // STUCK AT HIS OWN ORIGIN (StuckAtOrigin.cpp): the episode's evidence window and the door rescue tick on every
        // service, independent of whether any loot rule dispatches (the loot suppression would otherwise starve them).
        StuckAtOriginTick(a_follower, now);

        // Undo a wrongly-looted non-playable weapon (invisible on a follower) before
        // anything else this tick -- cheap + rate-limited (5 s), a no-op once healed.
        {
            static std::unordered_map<RE::FormID, Clock::time_point> s_nextHeal;
            auto& hn = s_nextHeal[id];
            if (hn.time_since_epoch().count() == 0 || now >= hn) {
                hn = now + std::chrono::seconds(5);
                HealExcludedWeapon(a_follower);
            }
        }

        // LOCKPICK (LP-M1): abandon any pick whose excursion no longer drives it
        // (ended, retargeted, or its arrival step stopped) -- the hold is released
        // and nothing is consumed. Cheap: a map of at most one job per follower.
        Lockpick::SweepStale(now);

        // GLOBAL travel-intent BACKSTOP, keyed to NO follower in particular, and
        // run BEFORE the logistics early-return on purpose. The per-follower
        // arrival branch below only runs when the TRAVELLER is serviced out of
        // combat -- but a traveller who died, was dismissed, dropped off the
        // roster, or got pulled down the combat branch is never serviced there,
        // so its intent (and the loot quest's raised priority) would stick all
        // session. This fires for EVERY follower, and also when the subsystem is
        // toggled OFF mid-travel -- otherwise turning bLogistics/bLootTravel off
        // would strand a traveller at priority 60. (An in-session load does NOT
        // revert the raised priority -- form data keeps the runtime value -- so
        // ReleaseAll's kPreLoadGame write is the real reset, not this; this is
        // the LIVE release. See ReleaseAll.)
        // Keyed to the whole-EXCURSION cap, not the per-leg deadline: during a
        // Hold the leg deadline is stale and would wrongly fire this. The cap
        // catches an excursion whose traveller is no longer being serviced.
        // (THIS follower's OWN combat yield is NOT here -- ServiceFollower is
        // skipped for a follower whose OWN IsInCombat() is true (the Scheduler's
        // own-OOC road services him inside a party fight only while his own
        // flag is false), so this backstop never runs for the traveller
        // himself once he's personally fighting; that yield lives in the
        // Scheduler's combat branch, ReleaseTravelOnCombat, keyed on his own
        // flag. The
        // PLAYER's combat is a DIFFERENT signal, checked below -- see
        // playerInCombat.)
        const bool off = !Config::g_logistics.load() || !Config::g_lootTravel.load();
        // PLAYER-COMBAT INTERRUPT (marth: "player entering combat must
        // immediately cancel a loot excursion and pull followers back").
        // Read once per sweep, not per slot -- one PlayerCharacter, one
        // combat state. A traveller can be a full room away from the fight
        // for several ticks before his OWN IsInCombat() flips (the gap
        // ReleaseTravelOnCombat can't close, since it only fires off THIS
        // follower's combat transition) -- this backstop already sweeps
        // EVERY active slot on EVERY out-of-combat service call, so as long
        // as at least one follower isn't yet personally fighting, checking
        // the PLAYER's state here catches every live excursion within that
        // same fast (~133 ms-scale) cadence, not the ~1 s logistics cadence
        // the per-follower branch below runs at. LootNearby (Logistics_Loot.cpp)
        // separately refuses to arm or continue any loot action while the
        // player is in combat, so the two can never fight over the same tick.
        // marth 2026-11-17 "Stop looting in party combat": the player OR any party member fighting ends every excursion (the one shared
        // reader, LootPartyInCombat); LootNearby refuses to start or continue one while it holds. The end reason is logged once per trip
        // (LootTravelClear names it).
        const bool playerInCombat = LootPartyInCombat();
        // P7: sweep EVERY slot -- each traveller has his own excursion cap, and a
        // subsystem toggle-off must free them all. (Global backstop, keyed to no
        // follower in particular; runs once per serviced follower, idempotent.)
        for (int i = 0; i < Packages::kMaxLootSlots; ++i) {
            auto& tr = g_travelSlots[i];
            if (!tr.active) continue;
            const bool capped = now > tr.startTime + std::chrono::seconds(
                                          static_cast<int>(Config::g_excursionMax.load()));
            if (capped || off || playerInCombat) {
                // On a cap hit blacklist the current target so it isn't re-picked
                // immediately. NOT on toggle-off or a player-combat interrupt --
                // neither one means the corpse "failed"; it is still there,
                // un-penalized, the moment the player is done fighting (or the
                // subsystem comes back on).
                if (!off && !playerInCombat) {
                    if (auto tp = tr.target.get()) {
                        // A body held by a PENDING guard answer was never judged: keep it (not blacklisted), say so.
                        const auto gh = GuardHeldAt().find(tp->GetFormID());
                        if (gh != GuardHeldAt().end() && now - gh->second < std::chrono::seconds(5))
                            spdlog::info("[loot] {:08X}: excursion cap while the guard check on {:08X} was still pending -- body kept, not blacklisted",
                                         tr.follower, tp->GetFormID());
                        else
                            MarkTravelFailed(tp->GetFormID(), now, "excursion cap: target blacklisted");
                    }
                }
                Packages::LootTravelClear(playerInCombat ? "party combat"
                                          : (off ? "subsystem off" : "excursion cap"),
                                          nullptr, i);
                tr = TravelIntent{};
            }
        }

        if (!Config::g_logistics.load()) {   // whole subsystem off by default (#45)
            EngageOnSight::NoteWaitRule(id, false);   // no table evaluated -> no Wait holds
            // act.sneak (card G1): a switched-off table is a lap that reaches no rule, so a sneak hold it owned, or a
            // combat table's hold once the fight is over, is released (apmf/SneakClaims.cpp, WHICH LAPS COUNT).
            APMFBridge::NoteSneakTableLap(id, APMFBridge::SneakTable::Logistics, false);
            return;
        }

        // CADENCE GATE (~1 s). Cheap early-out on the frames between logistics
        // ticks -- the Scheduler calls this every time it services the follower
        // out of combat (up to ~7.5 Hz), but logistics only acts at the idle rate.
        auto& due = g_nextTick[id];
        if (due.time_since_epoch().count() != 0 && now < due) return;
        due = now + kLogisticsInterval;

        // CAN HE ACT (fix/mfo-can-act)? A follower who is bleeding out, down,
        // knocked down, paralysed or in a kill move takes NO logistics action this
        // tick -- no cast, no drink, no loot step, no deposit, no declaration. The
        // global travel backstop above has already run (it is keyed to no follower).
        // Every road below re-checks nothing else, so this is the one gate.
        if (Actuation::CannotActReason(a_follower)) return;

        // APMF EQUIP AUTHORITY (feat/mfo-equip-authority, 2026-09-15): the OOC
        // road of the declaration. CLAIM on the first service (the claim alone
        // changes nothing -- APMF_API.h), then DECLARE the worn set when this
        // tick is done, whatever it did: the scope guard runs at every exit
        // below (the excursion driver, the empty-rules return, the fall-through
        // scan, the economy tail), so a loot/buy/owned-upgrade that changed the
        // inventory THIS tick is declared THIS tick, and only when the set
        // changed. Rides the logistics cadence (~1 s) on purpose: one inventory
        // walk per tick is the affordable rate (kLogisticsInterval's doc), and
        // a declaration is a change event, not a heartbeat. In the follower's
        // OWN combat the Scheduler never reaches this branch --
        // Actuation::EquipWeapon refreshes from the gambit equip itself; inside
        // a PARTY fight an own-OOC follower reaches it on the laps where the
        // combat table took no action and no cast rule's condition held
        // (Scheduler's serviceOwnOoc), so the cast lock is clear here and the
        // claim-only leftReserved below is exact. a_leftReserved: an OOC heal/offense
        // claim on the left (ComposedCast, the OOC cast rule) must not have a
        // left item declared under it -- the bridge's own live-claim reads,
        // since Actuation's CastHandHeld is not visible here. THE HOLDS come
        // from Actuation's ledger (ForcedHoldFor), never 0/0 (ABI v9, Fable F1
        // on 7857446): this road runs on ANY out-of-combat service and the T#76
        // two-tick debounce guards only ReleaseForcedWeapon, so a one-tick
        // IsInCombat flap declaring 0/0 would send `owned=Armor`, drop the hand
        // entries, and leave a STANDING hold unowned for the rest of the fight.
        // The scope follows the ledger on every road; once ReleaseForcedWeapon
        // erases it, the next OOC tick declares Armor-only on its own.
        APMFBridge::ClaimEquipAuthority(id);   // no-op unless supported; refusal logged once
        struct DeclareAtExit {
            RE::Actor* f; const FollowerState& st; RE::FormID id;
            ~DeclareAtExit() {
                const bool leftReserved = APMFBridge::IsHealCastActive(id) ||
                                          APMFBridge::IsOwnedCastActiveOnHand(id, APMFBridge::kApmfHandLeft);
                const auto [holdRight, holdLeft] = Actuation::ForcedHoldFor(id);
                RefreshEquipDeclaration(f, st, holdRight, holdLeft, leftReserved, /*judgeArmor*/true, "service");
            }
        } declareAtExit{ a_follower, a_state, id };

        // Hand back one off-role weapon per idle tick (AI-usable wrong-role gear /
        // pre-1.0.12 leftovers). Cheap when the pack is clean; stops on its own.
        ShedOffRoleWeapon(a_follower, a_state);

        // LOTD MUSEUM DEPOSIT (logistics/Lotd.cpp): while THIS follower is on a deposit
        // trip it owns his logistics tick, exactly as a loot excursion does below.
        // MUSEUM PRIORITY (marth 2026-09-28): it yields only to combat and to HEALS that
        // ACTUALLY happen (review F1 on f2c8e2b: a heal rule whose condition holds but
        // whose action does nothing -- an AUTO heal with nobody hurt, an unknown spell,
        // an effect already on, no target, a Held claim -- must not starve the deposit).
        // START: a heal is in flight (APMFBridge::IsHealCastActive) or the rule loop
        // REALLY fired one within kHealYieldWindow (g_healFiredAt, stamped at the loop's
        // tail from the rule that ACTED). kHealYieldWindow = 6 s (review R2-2), sized
        // from the real cadence (principle 9): a heal rule that still holds re-fires at
        // most every 3 s (the OOC cast pacing window's floor, g_logiCastUntil's clamp
        // below), and the loop that re-fires it runs on the ~1 s logistics cadence
        // (kLogisticsInterval) behind a ~133 ms round-robin pump, so the next real fire
        // can land up to two service ticks after the floor: 3 s + 2 x 1 s = 5 s, rounded
        // up to 6 s.
        constexpr auto kHealYieldWindow = std::chrono::seconds(6);
        const auto healWants = [&]() -> bool {
            if (APMFBridge::IsHealCastActive(id)) return true;
            const auto it = g_healFiredAt.find(id);
            return it != g_healFiredAt.end() && now - it->second < kHealYieldWindow;
        };
        // DURING A TRIP (Walking) the rule loop does not run, so no heal can be stamped:
        // there a heal rule's CONDITION matching (review R2-2) pulls him back -- a
        // logistics rule that drinks a health potion he has, or casts a spell with a
        // beneficial Health effect (the cast/Direct.cpp IsHealEffect read). Only the
        // condition is read (Eval::Evaluate, the evaluator's pure scan), never the loop's
        // skip logic. So an idle-matching heal cannot churn the trip (end, restart, end),
        // a match-yield that the loop then answers with NO real heal suppresses further
        // match-yields until a heal really fires or kTripMatchQuiet (90 s, one trip's
        // maximum, Lotd.cpp kTripMax) passes.
        constexpr auto kTripMatchQuiet = std::chrono::seconds(90);
        const auto healRuleMatches = [&]() -> bool {
            for (int start = 0;;) {
                const auto c = Eval::Evaluate(a_follower, a_state, Table::Logistics, start);
                if (c.rank < 0) return false;
                start = c.rank + 1;
                const auto& op = c.actionOpcode;
                if (op == Vocab::kActDrinkHealthPotion) {
                    if (CountPotions(a_follower, RE::ActorValue::kHealth) > 0) return true;
                    continue;
                }
                if (op != Vocab::kActCastSelf && op != Vocab::kActCastTarget && op != Vocab::kActCastPlayer) continue;
                auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(c.actionParam);
                if (!sp) continue;
                for (auto* eff : sp->effects) {
                    auto* mgef = eff ? eff->baseEffect : nullptr;
                    if (mgef && mgef->data.primaryAV == RE::ActorValue::kHealth && !mgef->IsDetrimental() &&
                        !mgef->IsHostile())
                        return true;
                }
            }
        };
        const auto tripHealWants = [&]() -> bool {
            if (healWants()) return true;
            if (!healRuleMatches()) return false;
            if (const auto y = g_healMatchYieldAt.find(id); y != g_healMatchYieldAt.end()) {
                const auto f = g_healFiredAt.find(id);
                const bool firedSince = f != g_healFiredAt.end() && f->second >= y->second;
                if (!firedSince && now - y->second < kTripMatchQuiet) return false;   // the last match-yield healed nobody
            }
            g_healMatchYieldAt[id] = now;
            return true;
        };
        if (Lotd::DepositTick(a_follower, now, tripHealWants)) return;
        // TOWN ERRAND (logistics/Errand.cpp): while THIS follower is on a shopping errand it owns his logistics
        // tick, exactly as a deposit trip does. It yields to combat (Sweep / its own checks) and to heals.
        Town::NoteStock(a_follower, a_state, now);   // town redo T1: the usage / accrual ledger's sampler (own cadence; skips while he is on an errand)
        Storage::KeepChestRead(id);   // beside MEO: a trip skips Storage::Tick below, and its trade has to find the chest read
        if (Errand::Tick(a_follower, a_state, now, healWants)) return;
        // MUSEUM DEPOSIT = TOP PRIORITY when a crate is inside his leash (marth
        // 2026-09-28). Checked EVERY service tick HERE -- ahead of the excursion driver
        // and the rule loop, so the board order and the pass-0 dibs deferral no longer
        // decide it. A running loot excursion is ENDED through its own clear path
        // (Packages::LootTravelClear + a reset slot, exactly the hard-interrupt shape
        // below) -- only AFTER the deposit walk is claimed (review SEV-4: never end his
        // excursion for a trip Harbinger then refuses) -- EXCEPT a leg fetching a MUSEUM
        // item (walking to it, or its pickup still being read back): the deposit waits
        // for that item to land. With no crate in his leash (or no relic to ship)
        // nothing here changes the tick.
        {
            Lotd::DepositGate gate;
            gate.healWants = healWants;
            gate.excursionBlocks = [&]() -> bool {
                const int slot = SlotIndexOf(id);
                if (slot < 0) return false;
                const TravelIntent& tr = g_travelSlots[slot];
                return tr.active && tr.cat == Category::Museum &&
                       (tr.phase == TravelPhase::Walking || tr.acquirePending);   // a museum item on its way in
            };
            gate.endExcursion = [&]() {
                const int slot = SlotIndexOf(id);
                if (slot < 0) return;
                TravelIntent& tr = g_travelSlots[slot];
                spdlog::info("[loot] {:08X} excursion ({}) ENDED for the museum deposit (top priority)", id,
                             CatName(tr.cat));
                Packages::LootTravelClear("museum deposit", a_follower, slot);
                tr = TravelIntent{};
                g_actorDefer.erase(id);   // loot M1: a reorder lives one excursion
            };
            if (Lotd::PriorityDeposit(a_follower, a_state, now, gate)) return;
        }

        // ── BATCH EXCURSION driver. While THIS follower is on a loot excursion
        // (claimed at priority 60), drive it: walk to the current target, grab it
        // on arrival, then seek the NEXT target and retarget WITHOUT releasing --
        // he hoovers a batch instead of returning to the player after each corpse.
        // Release only on combat, the excursion cap, leaving the leash, or the
        // batch running dry (after a short dibs linger).
        TheftGate::GuardKeepWarm(a_follower);   // field 11-17c F1: the follower-level guard answer never lapses while he loots
        if (SlotIndexOf(id) < 0) g_actorDefer.erase(id);   // loot M1: a reorder lives one excursion
        if (const int slot = SlotIndexOf(id); slot >= 0) {
            TravelIntent& tr = g_travelSlots[slot];
            auto* pc = RE::PlayerCharacter::GetSingleton();
            // loot M1: a leg this tick SKIPPED (emptied / gated) names its next item
            // once the Holding scan below has picked it (noteNext).
            RE::FormID  skippedRef = 0;
            const char* skipWhy    = "";
            auto noteNext = [&](const char* a_none) {
                if (!skippedRef) return;
                const RE::FormID nxt = tr.active && tr.phase == TravelPhase::Walking
                                           ? [&] { auto t = tr.target.get(); return t ? t->GetFormID() : 0u; }() : 0u;
                spdlog::info("[loot] {:08X} target {:08X} {} -- next item {}", id, skippedRef, skipWhy,
                             nxt ? std::format("{:08X}", nxt) : std::string(a_none));
            };
            // HARD interrupts -> END the excursion.
            const bool overCap = now > tr.startTime + std::chrono::seconds(
                                          static_cast<int>(Config::g_excursionMax.load()));
            // HYSTERESIS on the leash (×1.15): a corpse near the leash edge puts
            // the follower in a thin band (>leash from player, still walking to an
            // in-leash target) where a bare check would release then instantly
            // re-fill to the same corpse and oscillate. The margin ends the batch
            // only once he is clearly past the leash.
            // TELEPORT-MOD CLAMP (86e3ec824): while a detected follower-teleport
            // mod's condition holds (AFT: the player's weapon drawn) the release
            // distance is also capped under that mod's teleport distance, so MFO
            // ends the trip before the other mod yanks him. Unclamped this is
            // exactly LeashRadius x1.15, as before.
            const TeleportCompat::LeashView leashView = TeleportCompat::View(a_follower);
            const RE::NiPoint3 fposNow = a_follower->GetPosition();
            const float toPlayer = pc ? fposNow.GetDistance(pc->GetPosition()) : 0.0f;
            const bool outOfLeash = pc && toPlayer > leashView.release;
            // TELEPORT RECOGNITION (86e3ec824) -- GENERIC, on every install: a
            // follower moved mid-leg by AFT (the draw from past fDrawDistance), fast
            // travel, a door, or any other mod's MoveTo re-plans cleanly instead of
            // stalling or striking. Without a teleport mod it changes behaviour ONLY
            // for a real position jump. Compared against the previous excursion
            // tick's observation, which is then refreshed every tick whatever the
            // phase. A MOUNTED follower is excluded (a gallop is not a teleport);
            // IsOnMount reads his extra list under its lock, on this worker, the
            // same class of read as TeleportCompat's player IsOnMount.
            bool  teleported = false;
            float tpJump = 0.0f, tpDt = 0.0f, tpPrevDist = 0.0f;
            if (pc) {
                if (tr.obsAt.time_since_epoch().count() != 0) {
                    tpDt       = std::chrono::duration<float>(now - tr.obsAt).count();
                    tpJump     = tr.obsPos.GetDistance(fposNow);
                    tpPrevDist = tr.obsPlayerDist;
                    teleported = !a_follower->IsOnMount() &&
                                 TeleportCompat::LooksTeleported(tr.obsPos, tr.obsPlayerDist, tpDt,
                                                                 fposNow, toPlayer);
                }
                tr.obsPos        = fposNow;
                tr.obsPlayerDist = toPlayer;
                tr.obsAt         = now;
            }
            const bool inHome = !Config::g_lootInPlayerHomes.load() && InPlayerHome();
            const bool folFighting = APMFBridge::InCombat(a_follower);   // a Harbinger substrate is not combat (v26)
            if (folFighting || overCap || outOfLeash || inHome) {
                if (outOfLeash && leashView.clamped && !folFighting && !overCap && !inHome)
                    spdlog::info("[loot] {:08X} left the TELEPORT-SAFE leash: {:.0f} u from the player > "
                                 "{:.0f} (capped under {}'s {:.0f} while his weapon is drawn) -- excursion ends "
                                 "(best-effort: that mod may already have teleported him; recognition is the "
                                 "backstop)", id, toPlayer, leashView.release,
                                 TeleportCompat::DetectedName(), leashView.teleportAt);
                Packages::LootTravelClear(folFighting ? "combat"
                                          : (overCap ? "excursion cap"
                                          : (inHome ? "player home"
                                          : (leashView.clamped ? "left leash (teleport-mod clamp)"
                                                               : "left leash"))),
                                          a_follower, slot);
                tr = TravelIntent{};
                // fall through to a normal eval this tick (combat table / follow).
            } else if (tr.acquirePending) {
                // ── ACQUIRE READBACK (route 2b probe). One tick after the
                // Activate dispatch, observe what the VM call actually did --
                // dispatch is asynchronous (Papyrus.h), so the previous tick's
                // call has had its frame(s) by now. Ref gone / inventory up =
                // the engine took it natively; ref standing with a flat count =
                // the activation was a no-op.
                tr.acquirePending = false;
                auto aptr = tr.target.get();
                auto* aref = aptr.get();
                // COIN PURSE readback (86e3f9pkg, principle 5): the first field log must
                // PROVE an NPC harvest credits the follower -- harvested flag + his coin
                // before/after. A harvest that credited nothing is said loudly (WARN),
                // never counted as a take.
                if (tr.acquireFlora) {
                    tr.acquireFlora = false;
                    const bool harvested = aref &&
                        (aref->GetFormFlags() & RE::TESObjectREFR::RecordFlags::kHarvested) != 0;
                    const std::int32_t coinPost = CoinCount(a_follower);
                    const std::int32_t gained   = coinPost - tr.acquirePre;
                    if (gained > 0) {
                        spdlog::info("[acquire] {:08X}: HARVESTED coin purse {:08X} -- harvested={} coin {} -> {} ({:+})",
                                     id, tr.acquireRefID, harvested ? 1 : 0, tr.acquirePre, coinPost, gained);
                        MarkJustLooted(id, now);   // [L] glyph: CONFIRMED credit
                    StuckAtOriginResetRun(id);   // a pickup breaks the 'consecutive' run
                    } else if (harvested) {
                        // PROVEN: the engine harvested the purse for him and his coin did not
                        // rise. Latch the flora road OFF for the session (carve-out b).
                        g_coinFloraLatched = true;
                        spdlog::error("[acquire] {:08X}: coin purse {:08X} HARVESTED but NOT credited -- coin {} -> {}. "
                                      "An NPC harvest does not reach the follower: the coin-purse road is LATCHED OFF "
                                      "for this session (regional coins in containers are unaffected)",
                                      id, tr.acquireRefID, tr.acquirePre, coinPost);
                        MarkTravelSticky(tr.acquireRefID, now);
                    } else {
                        spdlog::warn("[acquire] {:08X}: coin purse {:08X} NOT credited -- harvested=0 coin {} -> {} "
                                     "(the activation did not harvest it -- the purse is left)",
                                     id, tr.acquireRefID, tr.acquirePre, coinPost);
                        // Reached but not acquired: straight to the sticky window (the
                        // Activate-failed verdict), never a 25 s re-walk loop.
                        MarkTravelSticky(tr.acquireRefID, now);
                    }
                    MarkTravelFailed(tr.acquireRefID, now, "acquire readback: leg done (taken or the activation was a no-op)");
                    tr.phase = TravelPhase::Holding;
                    tr.lingerUntil = now + BatchLingerDur();
                    return;
                }
                const bool refGone = !aref || aref->IsDeleted() || aref->IsDisabled();
                std::int32_t post = 0;
                for (auto& [obj, data] : InvSnap::Items(a_follower))
                    if (obj && obj->GetFormID() == tr.acquireBase) { post = data.first; break; }
                const std::int32_t delta = post - tr.acquirePre;
                if (refGone || delta != 0) {
                    spdlog::info("[acquire] {:08X}: TOOK {:08X} -- ref {}, inv {:+}",
                                 id, tr.acquireRefID,
                                 refGone ? "gone" : "persists", delta);
                    MarkJustLooted(id, now);   // [L] glyph: CONFIRMED pickup, not the travel-slot proxy
                    StuckAtOriginResetRun(id);   // a pickup breaks the 'consecutive' run
                } else
                    spdlog::info("[acquire] {:08X}: ACTIVATE NO-OP -- ref persists, inv unchanged",
                                 id);
                // Either way this leg is DONE: blocklist the ref (a persisting
                // no-op must not be re-picked every tick) and continue the batch.
                MarkTravelFailed(tr.acquireRefID, now, "acquire readback: leg done (taken or the activation was a no-op)");
                tr.phase = TravelPhase::Holding;
                tr.lingerUntil = now + BatchLingerDur();
                return;
            } else if (tr.phase == TravelPhase::Walking && teleported) {
                // ── TELEPORTED MID-LEG (86e3ec824). Something moved him to the
                // player's side in one tick. The leg is over, and it is nobody's
                // FAILURE: not the ref's (no blocklist, no gate), not the walk's (no
                // stall strike, no steal strike). End it cleanly and re-plan from
                // where he stands now, inside the current (possibly clamped) leash.
                auto t = tr.target.get();
                skippedRef = t ? t->GetFormID() : 0u;
                // The SOURCE is INFERRED from where he landed, never read from the mover (field 2026-10-19: a Swiftly
                // Order Squad MoveTo(player) was logged as Automatic Follower Teleporter NG): within ~50 u of the
                // player = MoveTo(player) (e.g. Swiftly Order Squad); ~450 u (+-75) behind = AFT NG's fBehindOffset.
                const char* tpSource = toPlayer <= 50.0f ? "a MoveTo(player), e.g. Swiftly Order Squad"
                                       : std::fabs(toPlayer - 450.0f) <= 75.0f ? "Automatic Follower Teleporter NG"
                                                                              : "unknown";
                spdlog::warn("[loot] {:08X} leg->{:08X}: TELEPORTED to the player mid-leg -- jumped {:.0f} u in "
                             "{:.1f}s, {:.0f} -> {:.0f} u from the player (source INFERRED from the landing: {}; "
                             "teleport mod detected in the load order: {}; weapon-drawn clamp {}). "
                             "Leg ended cleanly: no stall, no strike, no blocklist; re-planning inside the leash",
                             id, skippedRef, tpJump, tpDt, tpPrevDist, toPlayer, tpSource, TeleportCompat::DetectedName(),
                             leashView.clamped ? "ON -- the clamp did NOT prevent this teleport" : "off");
                skipWhy         = "TELEPORTED to the player (leg ended cleanly)";
                StuckAtOriginResetRun(id);   // a non-GATED end breaks the 'consecutive' run
                tr.blockedSince = {};
                tr.stolenSince  = {};
                tr.phase        = TravelPhase::Holding;
                tr.lingerUntil  = now + BatchLingerDur();
                // no return -- fall into Holding (the next item inside the leash, same tick)
            } else if (tr.phase == TravelPhase::Walking && leashView.clamped && pc && [&] {
                           // ── TARGET PAST THE TELEPORT-SAFE LEASH (86e3ec824). The
                           // player drew his weapon (or walked off) while this leg's
                           // TARGET lies beyond the clamped release distance from
                           // him: walking there would cross the teleport mod's
                           // distance. Re-plan to an item inside the clamp instead
                           // of walking into the yank. Not a failure: no blocklist,
                           // no strike -- the ref is fine once the weapon is sheathed.
                           auto t = tr.target.get();
                           auto* r = t.get();
                           if (!r || r->GetPosition().GetDistance(pc->GetPosition()) <= leashView.release)
                               return false;
                           skippedRef = r->GetFormID();
                           return true;
                       }()) {
                spdlog::info("[loot] {:08X} leg->{:08X}: target lies past the TELEPORT-SAFE leash ({:.0f} u, "
                             "{} active while his weapon is drawn, teleports past {:.0f}) -- re-planning inside it",
                             id, skippedRef, leashView.release, TeleportCompat::DetectedName(),
                             leashView.teleportAt);
                skipWhy         = "past the teleport-safe leash (weapon drawn)";
                StuckAtOriginResetRun(id);   // a non-GATED end breaks the 'consecutive' run
                tr.blockedSince = {};
                tr.stolenSince  = {};
                tr.phase        = TravelPhase::Holding;
                tr.lingerUntil  = now + BatchLingerDur();
                // no return -- fall into Holding (the next item inside the clamp, same tick)
            } else if (tr.phase == TravelPhase::Walking && [&] {
                           // ── EMPTIED-TARGET CORRECTION (loot M1, marth: "a smooth
                           // correction if they aren't first to the item where it
                           // immediately continues on the list"). Another follower or
                           // the player emptied the container/corpse he is walking to:
                           // `gone` never fires for that (the ref stays), so he used to
                           // walk the whole leg to "nothing to take". Peek the SAME
                           // HasLoot the scan picked it with, every Walking tick; if
                           // the trip's reason is gone, drop to Holding and let
                           // RunExcursionScan take the next item THIS tick. No grace,
                           // no deadline, no blocklist, no strike: the ref is neither
                           // unreachable nor failed, and an empty ref fails the scan's
                           // own HasLoot gate, so it is never re-picked (while one it
                           // still holds for ANOTHER rule is, naturally). Loose refs
                           // are covered by `gone` (a pickup disables them).
                           auto t = tr.target.get();
                           auto* r = t.get();
                           if (!r || r->IsDisabled() || r->IsMarkedForDeletion() || LooseRef(r) ||
                               Lockpick::IsDoor(r) ||   // LP-M2: a door leg carries no loot
                               HasLoot(a_follower, r, tr.cat, tr.want))
                               return false;
                           skippedRef = r->GetFormID();
                           return true;
                       }()) {
                skipWhy        = "NOTHING LEFT to take before arrival (emptied or no longer fits)";
                StuckAtOriginResetRun(id);   // a non-GATED end breaks the 'consecutive' run
                tr.phase       = TravelPhase::Holding;
                tr.lingerUntil = now + BatchLingerDur();
                // no return -- fall into Holding (the next item, same tick)
            } else if (tr.phase == TravelPhase::Walking) {
                auto tptr  = tr.target.get();
                auto* tref = tptr.get();
                const float dist = tref ?
                    a_follower->GetPosition().GetDistance(tref->GetPosition()) : 1e9f;

                // ── APMF LEG ENGAGEMENT OBSERVABLE (DIAG-2026-09-06, fixes 3 + 4).
                // The ONE thing the field log could not answer without inference:
                // did the engine actually ADOPT the offered travel package for this
                // leg? `IsTravelPackage(GetCurrentPackage())` is a direct engine-state
                // read and is exactly the signal the WALK line below already prints
                // as onTravelPkg -- read it ONCE here, per tick, so the engagement
                // record, the not-engaged report and the theft-guard decision below
                // all agree on the same observation instead of three separate reads.
                //
                // Sticky by design: `legEngaged` records that the package HAS run for
                // this leg, not that it is running right now. A later tick that finds
                // it displaced is a DIFFERENT condition (RC#3) and is reported as such
                // in the theft-guard block below.
                auto*      curPkg      = a_follower->GetCurrentPackage();
                const bool onTravelNow = Forms::IsTravelPackage(curPkg);
                const bool apmfLeg     = Packages::IsAPMFTravelHeld(slot);
                // 86e3dpn66: name the road the leg is REALLY on. A ch.19 leg (the
                // Harbinger travel channel, APMF-side record per slot) used to print
                // "legacy alias route" because only the ch.9 flag was consulted.
                const bool  ch19Leg = APMFBridge::HasLootTravelLeg(slot);
                const char* route   = ch19Leg ? "CH19 route" : (apmfLeg ? "APMF ch.9 route" : "legacy alias route");
                // ── loot M2: HARBINGER'S OWN WORD ON A CH19 LEG (ABI v12 GetTravelLegState).
                // APMF ends a leg (arrived, blocked, destination gone, ...) but never
                // releases MFO's claim, so without this read an ended leg looked like a
                // package theft. `ch19State` false = nothing to read (APMF < v12, or no
                // ch.19 leg): every road then keeps MFO's own observations, unchanged.
                // `ours` also rejects the state that stood before our latest
                // RequestEx/Repoint (APMFBridge.h), so a previous leg's end never
                // speaks for this one.
                APMFBridge::LootLegState leg19{};
                const bool ch19State = ch19Leg && APMFBridge::ReadLootTravelLeg(slot, leg19);
                const bool ch19Mine  = ch19State && leg19.ours && tref && leg19.dest == tref->GetFormID();
                const bool ch19Ended = ch19Mine && leg19.state >= APMF_API::kLeg_Arrived &&
                                       leg19.state <= APMF_API::kLeg_Released;
                const bool ch19Arrived  = ch19Mine && leg19.state == APMF_API::kLeg_Arrived;
                const bool ch19Blocked  = ch19Mine && leg19.state == APMF_API::kLeg_Blocked;
                const bool ch19DestGone = ch19Mine && leg19.state == APMF_API::kLeg_DestGone;
                if (ch19Ended && (!tr.ch19SeqLoggedSet || tr.ch19SeqLogged != leg19.seq)) {
                    // Each END once (seq changes on every state change and never repeats).
                    tr.ch19SeqLogged    = leg19.seq;
                    tr.ch19SeqLoggedSet = true;
                    static constexpr const char* kEnd[] = { "none", "pending", "walking", "ARRIVED",
                        "BLOCKED", "COMBAT-CANCELLED", "DESTINATION GONE", "STUCK-TIMEOUT (2 min)",
                        "ACTOR GONE", "FAILED", "RELEASED" };
                    static constexpr const char* kBlk[] = { "none (static block)", "the player",
                        "a teammate", "an actor" };
                    const char* reaction =
                        ch19Arrived  ? "arrival (MFO's distance test takes the loot; if he drifted away, the leg restarts)" :
                        ch19Blocked  ? (leg19.blockerKind != APMF_API::kBlocker_None
                                           ? "actor block -- REORDER, next item at once"
                                           : "static block -- GATED, next item at once") :
                        ch19DestGone ? "transient skip, next item at once" :
                                       "MFO's own observation decides (no M2 reaction for this end)";
                    std::string blk;
                    if (ch19Blocked)
                        blk = fmt::format(", blocked {:.1f}s at ({:.0f},{:.0f},{:.0f}), blocker {} {:08X}",
                                          leg19.blockedMs / 1000.0f, leg19.stall.x, leg19.stall.y,
                                          leg19.stall.z,
                                          leg19.blockerKind < std::size(kBlk) ? kBlk[leg19.blockerKind] : "?",
                                          leg19.blocker);
                    if (ch19Blocked && leg19.blockerKind == APMF_API::kBlocker_None)   // N0 passive: the plan said walkable, a STATIC stopped him
                        Probes::NoteLived(Probes::Lived::LegBlockedStatic, id, fmt::format("leg->{:08X} blocked {:.1f}s at ({:.0f},{:.0f},{:.0f}), no actor in the lane", tref->GetFormID(), leg19.blockedMs / 1000.0f, leg19.stall.x, leg19.stall.y, leg19.stall.z).c_str());
                    else if (leg19.state == APMF_API::kLeg_StuckTimeout)
                        Probes::NoteLived(Probes::Lived::LegStuckTimeout, id, fmt::format("leg->{:08X} STUCK-TIMEOUT after {:.1f}s in that state", tref->GetFormID(), leg19.msInState / 1000.0f).c_str());
                    spdlog::info("[loot] {:08X} leg->{:08X}: CH19 leg ended {} ({:.1f}s in that state, seq {}, "
                                 "gait {}{}) -- {}",
                                 id, tref->GetFormID(), leg19.state < std::size(kEnd) ? kEnd[leg19.state] : "?",
                                 leg19.msInState / 1000.0f, leg19.seq,
                                 leg19.speed <= 3 ? static_cast<int>(leg19.speed) : -1, blk, reaction);
                }
                // loot M1 actor-block REORDER: the deferred item was dispatched again,
                // i.e. its turn came -> the reorder is done.
                if (auto dit = g_actorDefer.find(id);
                    dit != g_actorDefer.end() && tref && dit->second.item == tref->GetFormID()) {
                    spdlog::info("[loot] {:08X} deferred {:08X} back in its turn (actor-block reorder done)",
                                 id, dit->second.item);
                    g_actorDefer.erase(dit);
                }
                // ENGAGE WINDOW (86e3dpn66): measured engage is 1.1-1.6 s on the first
                // Walking tick and ~2.4 s on the second (deck-0924b, field-0923b), so a
                // leg is not "not engaged" before kEngageWindow. The same window gates
                // the theft guard below: a healthy leg never starts a steal episode
                // (strike + nudge) before it could have engaged.
                const bool legClock       = tr.legStart.time_since_epoch().count() != 0;
                const bool inEngageWindow = !tr.legEngaged && legClock && now - tr.legStart < kEngageWindow;
                if (onTravelNow && !tr.legEngaged) {
                    tr.legEngaged = true;
                    const bool late = legClock && now - tr.legStart >= kEngageWindow;
                    spdlog::info("[loot] {:08X} leg->{:08X}: TRAVEL PKG ENGAGED{} -- curPkg={:08X} "
                                 "after {:.1f}s, dist={:.0f} ({})",
                                 id, tref ? tref->GetFormID() : 0u, late ? " LATE" : "",
                                 curPkg ? curPkg->GetFormID() : 0u,
                                 legClock ? std::chrono::duration<float>(now - tr.legStart).count() : -1.0f,
                                 dist, route);
                }
                // NOT ENGAGED. This is the line the diagnosis asked for: a dispatch
                // whose package never took used to be indistinguishable from a
                // follower who walked and failed, because the only trace either left
                // was a stall/deadline verdict against the CORPSE. Fires on the first
                // Walking tick past kEngageWindow (nextLegPkgDiag is zeroed at dispatch),
                // then at most every 4 s -- the same throttle shape as the WALK
                // diagnostic below, but stored PER LEG so a new dispatch is never
                // swallowed by the previous leg's window. It stops entirely the
                // moment the leg engages, so a healthy excursion prints one line at
                // most. No re-assert, no retry, no fallback: it reports, nothing else.
                // LoreRim round 2: on a CH19 leg the engagement truth is HARBINGER'S leg state, not MFO's
                // curPkg probe. By the time this check runs (past kEngageWindow, ~3.5 s) Harbinger has often
                // ENDED/released the leg (arrived, blocked, ...), so curPkg reads the follower's ordinary
                // package (e.g. 0005C84B) and the line misreports a package that was never meant to run.
                // Only a leg Harbinger still holds at Pending (never started) is a real NOT ENGAGED.
                const bool ch19Speaks = ch19Mine && leg19.state != APMF_API::kLeg_Pending;
                if (tref && !tr.legEngaged && !inEngageWindow && !ch19Speaks &&
                    (tr.nextLegPkgDiag.time_since_epoch().count() == 0 || now >= tr.nextLegPkgDiag)) {
                    tr.nextLegPkgDiag = now + std::chrono::seconds(4);
                    spdlog::warn("[loot] {:08X} leg->{:08X}: TRAVEL PKG NOT ENGAGED -- still on "
                                 "curPkg={:08X} {:.1f}s after dispatch ({}); dist={:.0f}. The "
                                 "offered travel package has never run for this leg -- any "
                                 "stall/deadline verdict below is about the FOLLOWER not moving, "
                                 "NOT about the ref being unreachable.",
                                 id, tref->GetFormID(), curPkg ? curPkg->GetFormID() : 0u,
                                 legClock ? std::chrono::duration<float>(now - tr.legStart).count() : -1.0f,
                                 route, dist);
                }
                // DIAGNOSTIC (v0.8.6): is MFO's travel package driving him, and is
                // he closing on the target? onTravelPkg=true + shrinking dist =
                // working; onTravelPkg=true + flat dist = UNREACHABLE (no path).
                // WALK diagnostic -- RATE-LIMITED to ~once per 4 s per follower
                // (was every ~1 s tick: ~60 lines a session). The claim + gate are
                // proven now; this is kept only as a debugging surface for a future
                // freeze, so it need not be dense. dist shrinking is the real
                // signal; pathSpeed is noisy (reads 0 mid-walk) and kept only as a
                // hint. navdist calibrates the gate.
                if (tref) {
                    static std::unordered_map<RE::FormID, Clock::time_point> s_nextWalkDiag;
                    auto& nxt = s_nextWalkDiag[id];
                    if (nxt.time_since_epoch().count() == 0 || now >= nxt) {
                        nxt = now + std::chrono::seconds(4);
                        auto* cur = curPkg;   // one read per tick (see the engagement block above)
                        float pathSpeed = -1.0f;
                        if (auto* proc = a_follower->GetActorRuntimeData().currentProcess)
                            if (auto* high = proc->high)
                                pathSpeed = high->pathingCurrentMovementSpeed.Length();
                        spdlog::info("[loot] {:08X} WALK->{:08X}: onTravelPkg={} curPkg={:08X} prio={} "
                                     "dist={:.0f} pathSpeed={:.1f} navdist={:.0f}",
                                     id, tref->GetFormID(),
                                     Forms::IsTravelPackage(cur),
                                     cur ? cur->GetFormID() : 0u,
                                     Forms::g_lootQuest ? static_cast<int>(Forms::g_lootQuest->data.priority) : -1,
                                     dist, pathSpeed, NavmeshReach(a_follower, tref));
                    }
                }
                // Track real movement for the no-progress check below (update on
                // any >kMoveEps world move since the last note).
                const RE::NiPoint3 fpos = a_follower->GetPosition();
                if (tref && fpos.GetDistance(tr.lastPos) > kMoveEps) {
                    tr.lastPos    = fpos;
                    tr.progressAt = now;
                }
                // loot M2: Harbinger's DESTINATION GONE (deleted, disabled, died during
                // travel) is `gone` too: the same transient skip, next item this tick.
                const bool gone = !tref || tref->IsDisabled() || tref->IsMarkedForDeletion() || ch19DestGone;
                if (ch19DestGone) {
                    skippedRef = tref->GetFormID();
                    skipWhy    = "DESTINATION GONE (Harbinger ch.19)";
                StuckAtOriginResetRun(id);   // a non-GATED end breaks the 'consecutive' run
                }

                // THEFT GATE PREFETCH: within ~600 u of the target, ask the guard question every logistics tick (~1 s, not the 133 ms pump; the 500 ms repost limit throttles the
                // main-thread scan) so the answer is already cached when he arrives, instead of the first read being at arrival. PEEK: it only posts
                // the scan and stamps nothing (readAt / unread / log untouched), so the arrival gates decide and start the visit.
                if (!gone && tref && dist <= 600.0f)
                    (void)TheftGate::GuardCheck(a_follower, tref, LooseRef(tref) ? TheftGate::Road::Loose : TheftGate::Road::Corpse, false, /*a_peek*/ true);

                // ARRIVAL is checked BEFORE the stall/deadline giveup: a follower
                // standing ON the corpse has ARRIVED, not "stalled walking" -- and
                // the considering/sneak HOLD below legitimately keeps him stationary
                // (he's waiting out YOUR QuickLoot). Letting the no-progress timer
                // fire during that hold would falsely blacklist a corpse he reached
                // and is politely waiting on (audit).
                // #(loose-loot fix): a LOOSE item Activates from a longer reach
                // (g_looseAcquireDist, default 300) -- the engine picks it up
                // regardless of physical distance, so a follower who walked as
                // close as the navmesh allows still grabs a pile the corpse-tight
                // 200u arm's reach would strand (marth: reachable gold, pickup
                // distance too small). A corpse gets its GROWN grab radius
                // (stall cure): each path-fail against it widened the from-range
                // reach up to kGrabRadiusMax, so a leg that stalls short of a
                // body on rubble converts to an arrival next tick instead of
                // striking toward the blocklist. A grown (beyond plain arm's
                // reach) arrival honours the player bubble -- never hoover a
                // body the player is standing over.
                float arrivalDist = kArrivalDist;
                // A CONTAINER is measured against its NEAR FACE (field 2026-11-17 L2): the engine's activation reach plus the base's
                // smaller horizontal half-extent, from the LOTD crate's reader (Lotd::WithinInteractionReach, one reader), on the same
                // floor. A big strongbox whose origin sits 225-306 u away while he stands at its face is arrived; the take is a direct
                // transfer, not a physical reach. Corpses (actors) and loose refs keep their own tests.
                bool  faceReach = false;
                float faceD = 0.0f, faceR = 0.0f;
                if (tref && !LooseRef(tref) && !tref->As<RE::Actor>())
                    faceReach = Lotd::WithinInteractionReach(a_follower, tref, &faceD, &faceR);
                if (tref && LooseRef(tref)) {
                    arrivalDist = Config::g_looseAcquireDist.load();
                } else if (tref) {
                    const float grown = GrabRadiusFor(tref->GetFormID());
                    if (grown > arrivalDist) {
                        auto* pcG = RE::PlayerCharacter::GetSingleton();
                        // Clutter (arrows/bolts/lockpicks) is exempt from the
                        // bubble -- tr.cat carries this leg's category.
                        if (IsClutterCat(tr.cat) || !pcG ||
                            pcG->GetPosition().GetDistance(tref->GetPosition()) >
                                        Config::g_playerBubble.load())
                            arrivalDist = grown;
                    }
                }
                // Arrival is ALWAYS MFO's own distance test: StripCorpse / the loose
                // Activate never run from afar (closing round, review SEV-3). Harbinger's
                // ARRIVED radius (128 u) sits inside kArrivalDist (200 u), so a genuine
                // ARRIVED passes this same tick; an ARRIVED he has since drifted away
                // from is restarted below (ch19FarArrival), never looted remotely.
                // 11-17g: the guard answer was still Pending at the arrival take and Harbinger's leg has ENDED (ARRIVED): the follow package
                // resumes and drifts him off (the museum book: 659 u, later GATED). Drop to Holding with no blocklist and no strike so the
                // scan re-picks the same ref and ClaimLootTravel re-points the ended same-ref leg (sameEnded) -- he stays until the answer lands.
                // No new timeout: the guard timers (guardFresh / guardUnreadMax) and the excursion cap bound it.
                auto RepointEndedLegForGuard = [&](RE::FormID a_ref) {
                    static std::unordered_map<RE::FormID, Clock::time_point> s_nextRepointLog;   // throttled like the guard-hold log (3 s)
                    auto& nxtR = s_nextRepointLog[id];
                    if (nxtR.time_since_epoch().count() == 0 || now >= nxtR) {
                        nxtR = now + std::chrono::seconds(3);
                        spdlog::info("[loot] {:08X}: arrived at {:08X}, guard answer still pending and Harbinger's leg has ended -- holding, "
                                     "re-pointing the leg at the same ref (no blocklist, no strike)", id, a_ref);
                    }
                    tr.phase       = TravelPhase::Holding;
                    tr.lingerUntil = now + BatchLingerDur();
                };
                if (!gone && (dist <= arrivalDist || faceReach)) {
                    // REACHED it -> this body is provably reachable: clear any stall
                    // strike so a merely-transient earlier block (boxed in by an actor,
                    // a door) never accumulates toward the sticky verdict. Only bodies
                    // he can NEVER close on keep striking -> those go sticky (above).
                    g_stallStrikes.erase(tref->GetFormID());
                    g_stealStrikes.erase(StealKey(id, tref->GetFormID()));   // reachable -> reset steal back-off
                    g_farArrivals.erase(StealKey(id, tref->GetFormID()));    // a real arrival ends the far-arrival run
                    // MUTATION BAR (#22g / #22g-QL) + sneak courtesy hold.
                    if (PlayerIsConsidering(tref->GetFormID()) || PlayerActivelyStealthing())
                        return;   // arrived, holding under the bar -- retry next tick
                    // ── ACQUIRE PROBE (route 2b): a LOOSE ref has no inventory
                    // to transfer -- StripCorpse/LootHere would no-op on it.
                    // Dispatch ObjectReference.Activate(follower) through the VM
                    // instead: the ENGINE runs the pickup on its own scheduling.
                    // NO PickUpObject and NO SKSE AddTask -- both land on the
                    // §0.30 worker, the crash4 class. Readback next tick.
                    if (LooseRef(tref)) {
                        auto* base = tref->GetBaseObject();
                        const char* iname = tref->GetDisplayFullName();
                        const auto icount = tref->extraList.GetCount();
                        // A COIN PURSE is FLORA (86e3f9pkg): the activation HARVESTS it and
                        // the produce (a leveled list of coins) lands in the activator. The
                        // before-count is therefore his COIN, not the flora base.
                        const bool flora = base && base->Is(RE::FormType::Flora);
                        // ARRIVAL RE-CHECK (closing round, SEV-5): the ref's situation may have
                        // changed during the walk (the player took it, its cell's owner, a quest
                        // flag). The same source bar as the scan, and for a purse: still NOT
                        // harvested (someone -- the player -- may have harvested it mid-leg, which
                        // would turn the readback into a false "not credited" verdict).
                        bool guardPending = false;
                        // act.steal (card G13): the leg was planned by the Steal category, so the owner bars give way to the
                        // WITNESS PRE-CHECK (Steal::LooseBarred, its source bars + Steal::Check); every other leg keeps the theft gate.
                        const bool stealLeg = tr.cat == Category::Steal;
                        const char* arrivalBar = stealLeg
                            ? Steal::LooseBarred(a_follower, tref, /*a_arrival*/ true, &guardPending)
                            : TheftGate::LooseBarred(a_follower, tref, flora ? TheftGate::Road::Flora : TheftGate::Road::Loose, /*a_arrival*/ true, &guardPending);
                        // THEFT GATE: the guard answer is not back yet (the scan runs on main, one frame): a retry next tick, NOT a verdict. No
                        // blocklist, no travel-fail, the phase is untouched so this arrival is re-entered.
                        if (guardPending) {
                            if (ch19Arrived) RepointEndedLegForGuard(tref->GetFormID());
                            return;
                        }
                        if (!arrivalBar && flora &&
                            (tref->GetFormFlags() & RE::TESObjectREFR::RecordFlags::kHarvested) != 0)
                            arrivalBar = "already harvested on arrival";
                        if (arrivalBar) {
                            spdlog::info("[acquire] {:08X}: loose ref {:08X} skipped at ARRIVAL -- {}",
                                         id, tref->GetFormID(), arrivalBar);
                            MarkTravelFailed(tref->GetFormID(), now, "loose ref skipped at arrival (bar)");
                            tr.phase = TravelPhase::Holding;
                            tr.lingerUntil = now + BatchLingerDur();
                            return;
                        }
                        std::int32_t pre = 0;
                        if (flora) {
                            pre = CoinCount(a_follower);
                        } else {
                            for (auto& [obj, data] : InvSnap::Items(a_follower))
                                if (obj && base && obj->GetFormID() == base->GetFormID()) { pre = data.first; break; }
                        }
                        // NATIVE activate on the MAIN THREAD (loose-loot fix, marth:
                        // "it's simple -- check other looting mods"). The VM
                        // ObjectReference.Activate dispatch returned false for EVERY
                        // gold pile (field: Xelzaz reached them, `ACTIVATE dispatch
                        // FAILED` x9, never picked up). TESObjectREFR::ActivateRef is
                        // the exact call the engine runs when the PLAYER presses
                        // activate -- the reliable path loot mods use -- marshalled
                        // to the main thread via MainThread::Post so it stays off the
                        // §0.30 job worker (no PickUpObject/AddTask; the same hop
                        // #62's equip uses). Fire-and-forget: the readback next tick
                        // (inventory delta) decides took vs no-op.
                        const RE::FormID refID = tref->GetFormID();
                        const RE::FormID folID = a_follower->GetFormID();
                        // MEO-aware: a loose item recognised as gemmed by its MEO title is probed after the pickup.
                        const bool gemLoose = GemRules::NoteLoosePickup(tref);
                        const bool gemSell  = gemLoose && GemRules::SellGambitActive(a_follower);
                        auto doActivate = [refID, folID, flora, gemLoose, gemSell, stealLeg]() {
                            auto* r = RE::TESForm::LookupByID<RE::TESObjectREFR>(refID);
                            auto* f = RE::TESForm::LookupByID<RE::Actor>(folID);
                            // act.steal: the proof is re-run HERE, on the main thread, immediately before the take, so nothing can
                            // change between the pre-check and the act. Anything but Take = the take does not happen (never a refund).
                            if (r && f && stealLeg) {
                                std::string why;
                                if (const auto v = Steal::CheckNow(f, r, TheftGate::Road::Steal, &why); v != Steal::Verdict::Take) {
                                    spdlog::info("[steal] F={:08X} ref={:08X}: take SKIPPED at the write -- {}", folID, refID,
                                                 v == Steal::Verdict::Pending ? "the pre-check is not conclusive this frame" : why);
                                    return;
                                }
                                TheftGate::NoteAction(folID, TheftGate::Road::Steal, refID, "take (owned item)");
                            } else if (r && f) {
                                // ClickUp 1dfcuabczbg: every other loose take re-asks the ENGINE'S OWN crime tests here, on the main thread,
                                // immediately before the activation (TheftGate::PickupCrime), so nothing that changed since the worker's
                                // arrival verdict can make this pickup a theft charged to the player. Refused = no activation; the readback
                                // next tick sees a no-op and ends the leg as it does for any no-op.
                                if (const char* why = TheftGate::PickupCrime(f, r, flora ? TheftGate::Road::Flora : TheftGate::Road::Loose)) {
                                    spdlog::info("[acquire] F={:08X} ref={:08X}: take REFUSED at the write -- {}", folID, refID, why);
                                    return;
                                }
                            }
                            if (r && f) {
                                // 86e3haxqx: the engine's pickup sound for THIS activation plays at the
                                // follower, not as the player's (logistics/PickupSound.cpp).
                                const PickupSound::Scope sound(folID, refID, flora);
                                const auto cap = gemLoose ? GemRules::CaptureLoose(r) : GemRules::LooseCapture{};
                                r->ActivateRef(f, 0, nullptr, 1, false);   // full processing = the pickup
                                if (gemLoose) GemRules::BeginLooseProbe(f, cap, gemSell);
                            }
                        };
                        if (!MainThread::IsInstalled()) {
                            // NO main-thread pump (VR): ActivateRef is a loose-item
                            // pickup / 3D teardown that must NEVER run on this job
                            // worker (the crash4 class). Don't fall back to doActivate()
                            // off-thread -- sticky the ref and move on, so the batch
                            // isn't churned re-attempting an unpickable pile.
                            MarkTravelSticky(tref->GetFormID(), now);
                            spdlog::info("[acquire] {:08X}: loose ref {:08X} STICKY -- no main-thread pump for ActivateRef",
                                         id, tref->GetFormID());
                            tr.phase = TravelPhase::Holding;
                            tr.lingerUntil = now + BatchLingerDur();
                            return;
                        }
                        MainThread::Post(doActivate);
                        if (flora)
                            spdlog::info("[acquire] {:08X}: HARVEST (native/main-thread) coin purse {:08X} ('{}', "
                                         "flora {:08X}) -- his coin before = {}",
                                         id, tref->GetFormID(), iname ? iname : "?", base->GetFormID(), pre);
                        else
                            spdlog::info("[acquire] {:08X}: ACTIVATE (native/main-thread) ref {:08X} ('{}' x{})",
                                         id, tref->GetFormID(), iname ? iname : "?", icount);
                        tr.acquirePending = true;
                        tr.acquireRefID   = tref->GetFormID();
                        tr.acquireBase    = base ? base->GetFormID() : 0;
                        tr.acquirePre     = pre;
                        tr.acquireFlora   = flora;
                        return;   // the activate IS this tick's action; readback next tick
                    }
                    // ── LOCKPICK (LP-M1, logistics/Lockpick.cpp): a LOCKED chest is
                    // picked here first -- snapshot, simulation, ch.1 + ch.12 v2
                    // IdleLockPick for the simulated seconds, then the engine Unlock --
                    // and only an open lock reaches the transfer below.
                    // A job already running for this ref is driven to its end even once the
                    // ref reads unlocked (its posted Unlock landed: the PICKED line and the
                    // job's own cleanup run in Step's kUnlocking phase).
                    if (tref->IsLocked() || Lockpick::HasJob(id, tref->GetFormID())) {
                        const auto pick = Lockpick::Step(a_follower, tref, now,
                            tr.startTime + std::chrono::seconds(static_cast<int>(Config::g_excursionMax.load())),
                            /*a_allowOwned*/ tr.cat == Category::PickLocks);   // G14: an owned chest only through Steal::Check (Q-L-6)
                        if (pick == Lockpick::StepResult::kHold) return;   // the pick IS this tick's action
                        if (pick == Lockpick::StepResult::kRefused) {
                            MarkTravelFailed(tref->GetFormID(), now, "lockpick step refused it");        // transient skip, never sticky
                            tr.phase = TravelPhase::Holding;
                            tr.lingerUntil = now + BatchLingerDur();
                            return;
                        }
                        // kProceed: open now -> the transfer below
                    }
                    // ── OWNED CHEST picked by act.pick_locks (Q-L-6, marth 2026-11-12): its loot-kind contents are STOLEN, on main, behind a fresh
                    // Steal::CheckNow before each item batch. The loot rules below never touch it (the theft gate bars every owned copy there), and
                    // neither does StripCorpse: an owned chest is done here. Posted / Retry = ask again next tick (the phase is untouched).
                    if (tr.cat == Category::PickLocks && !Lockpick::IsDoor(tref) && Steal::IsOwnedChest(tref)) {
                        std::string stealWhy;
                        const auto st = Steal::TakeOwnedContents(a_follower, tref, &stealWhy);
                        if (st == Steal::OwnedTake::Posted || st == Steal::OwnedTake::Retry) return;
                        if (st == Steal::OwnedTake::Took) { MarkJustLooted(id, now); StuckAtOriginResetRun(id); }
                        spdlog::info("[loot] {:08X}: arrived at OWNED chest {:08X} -- {}{}{}", id, tref->GetFormID(),
                                     st == Steal::OwnedTake::Took ? "stole its contents" : st == Steal::OwnedTake::Nothing ? "nothing of the steal kinds to take"
                                                                                                                         : "steal CUT (nothing more moves)",
                                     stealWhy.empty() ? "" : ": ", stealWhy);
                        MarkTravelFailed(tref->GetFormID(), now, "owned chest: steal visit done");   // done (Took / Nothing) or a transient skip (Cut): never sticky
                        tr.phase = TravelPhase::Holding;
                        tr.lingerUntil = now + BatchLingerDur();
                        return;
                    }
                    // A DOOR leg (LP-M2) has nothing to transfer: once it is open (picked,
                    // keyed, or unlocked by someone else meanwhile) the leg is done, the gate
                    // re-admits on the lock-changed event, and the Holding scan re-picks the item.
                    if (Lockpick::IsDoor(tref)) {
                        // F-L3 OBSERVABLE (principle 7): a door leg that finds its door open
                        // with no MFO pick or key having run means something else unlocked it
                        // -- possibly the engine's NPC door Activate (unlocks with no skill
                        // check). Said loudly, never a silent pass.
                        if (!Lockpick::ConsumeOpenedByUs(id, tref->GetFormID()))
                            spdlog::warn("[lockpick] {:08X}: F-L3: door unlocked without a pick -- door leg "
                                         "{:08X} arrived and the door was already unlocked (no MFO pick or key "
                                         "ran for it). Report this with the log.", id, tref->GetFormID());
                        tr.phase = TravelPhase::Holding;
                        tr.lingerUntil = now + BatchLingerDur();
                        return;
                    }
                    // Take EVERYTHING his gambits want in this one visit, not just
                    // the category the trip was for -- else gold trips strand the
                    // arrows (marth's 340u/382u bodies). Only THEN is the corpse
                    // genuinely DONE and safe to blocklist -- UNLESS a Gear/Valuables
                    // tier is still under the player's dibs (#2): then DON'T mark it
                    // DONE, so the linger revisits it once the claim releases.
                    bool leftWaiting = false, guardHeld = false;
                    const auto guardN0 = TheftGate::GuardRefusalInfo().n;
                    const bool moved = StripCorpse(a_follower, a_state, tref, now, &leftWaiting, &guardHeld);
                    const auto guardAfter = TheftGate::GuardRefusalInfo();
                    if (moved) MarkJustLooted(id, now);   // [L] glyph: CONFIRMED pickup
                    StuckAtOriginResetRun(id);   // a pickup breaks the 'consecutive' run
                    if (moved || !leftWaiting)
                        g_grabGrow.erase(tref->GetFormID());   // handled -> stale grow verdict
                    // THEFT GATE (guard check): Pending = the answer is not back yet (the scan runs on main): a WAIT, never "nothing to take" and
                    // never DONE; the phase is untouched so this arrival is re-entered next tick (TheftGate.h: Pending = RETRY), bounded by the
                    // excursion cap (the slot sweep at the top of the service tick ends it, WITHOUT blocklisting a guard-held body: GuardHeldAt()).
                    // Seen = a guard sees him or the body: the body is KEPT (leftWaiting, never DONE) but the batch moves on (Holding), as before.
                    if (!guardHeld && guardAfter.n != guardN0 && guardAfter.state == TheftGate::GuardState::Seen) {
                        TheftGate::BarCorpse(tref->GetFormID(), guardAfter.guard, now);   // L1: party-wide, so the others stop cycling to it
                        spdlog::info("[loot] {:08X}: arrived at {:08X} -- guard sees {:08X} (follower or body), corpse kept, batch continues",
                                     id, tref->GetFormID(), guardAfter.guard);
                        tr.phase = TravelPhase::Holding;
                        tr.lingerUntil = now + BatchLingerDur();
                        return;
                    }
                    if (guardHeld) {
                        GuardHeldAt()[tref->GetFormID()] = now;
                        if (guardAfter.state == TheftGate::GuardState::Pending && ch19Arrived) RepointEndedLegForGuard(tref->GetFormID());
                        if (guardAfter.landing) RearmForLanding(id, now);   // a landing lands next frame: retry soon, not in 1 s
                        static std::unordered_map<RE::FormID, Clock::time_point> s_nextGuardHoldLog;
                        auto& nxtG = s_nextGuardHoldLog[id];
                        if (nxtG.time_since_epoch().count() == 0 || now >= nxtG) {
                            nxtG = now + std::chrono::seconds(3);
                            spdlog::info("[loot] {:08X}: arrived at {:08X} -- {}, corpse kept, retrying next tick (until the excursion cap)",
                                         id, tref->GetFormID(),
                                         guardAfter.notYet ? "its inventory snapshot is not readable yet (built on the main thread, INVARIANTS #84)"
                                         : guardAfter.landing ? "a take of this visit is still landing (queued to the main thread)" : "guard check pending");
                        }
                        return;
                    }
                    if (!leftWaiting)
                        MarkTravelFailed(tref->GetFormID(), now, "visited and fully stripped (done)");   // fully stripped -> DONE
                    tr.phase = TravelPhase::Holding;
                    tr.lingerUntil = now + BatchLingerDur();
                    spdlog::info("[loot] {:08X}: arrived -- {}{} (batch continues)", id,
                                 moved ? "looted" : "nothing to take",
                                 leftWaiting ? " (loot still under player's dibs -- corpse kept)" : "");
                    return;   // the transfer IS this tick's action; seek next tick
                }

                // ── PACKAGE-THEFT GUARD (RC#4, deck 12:25:18): the loot alias was
                // still filled at 60 yet curPkg flipped to a runtime FF package (a
                // scene / dialogue / framework claim) and pathSpeed died -- the
                // follower stood there while the stall clock convicted the REF and
                // 5-min stickied a perfectly reachable gold pile. An external hold
                // is NOT a reachability verdict: pause the stall/deadline clocks,
                // re-assert the claim (EvaluatePackage; the fill is intact, so the
                // engine re-picks travel the moment the scene lets go), and only
                // after kStealGrace concede the leg -- TRANSIENT blocklist, never
                // sticky/strike. Arrival above still runs during the hold, so a
                // steal beside the pile still grabs it.
                //
                // QUIET HOLD -- NOW CONDITIONED ON AN OBSERVATION, NOT ON A CLAIM
                // (DIAG-2026-09-06 fix 4). The bypass below used to fire for every
                // APMF-routed leg on the premise that APMF's 0x49
                // CheckForCurrentAliasPackage hook "overrode the package back every
                // tick", so a momentary framework curPkg was a benign gap rather than
                // a theft and the guard was redundant. That premise was true under
                // the AliasPkgProbe and FALSE in the shipped build: the field session
                // in Docs/DIAG-2026-09-06-loot-travel.md had 0 of 6 dispatches ever
                // put the follower on the travel package, so the "self-healing hold"
                // being trusted here did not exist. The follower was simply following
                // the player, with the guard that would have noticed switched off.
                //
                // So the bypass now requires the hold to have been SEEN (legEngaged,
                // set above off a direct GetCurrentPackage read) rather than merely
                // requested. Three cases:
                //   * APMF leg, engaged        -> bypass. NOTE the bypass rests on an
                //                                OBSERVATION, not on a re-assert: legEngaged
                //                                proves the package was seen running ONCE.
                //                                0x49 redirects only when NUDGED with a
                //                                PUBLISHED claim -- the engine never re-asks
                //                                on its own (ENGINE_NOTES 0.44, loot DIAG
                //                                section 2: all 16 wins reconcile to explicit
                //                                nudges). So the hold does NOT re-assert
                //                                itself, and a later displacement is
                //                                REPORTED, not recovered (RC#3).
                //   * APMF leg, never engaged  -> fall into the normal guard: the
                //                                clocks and the strike/grace machinery
                //                                apply exactly as on any other leg.
                //   * legacy alias-route leg   -> normal guard, unchanged.
                //   * CH19 leg (86e3dpn66)     -> normal guard OBSERVES only: Harbinger
                //                                owns the leg, so MFO never posts its own
                //                                EvaluatePackage there. A never-engaged
                //                                CH19 leg concedes at kCh19Concede (5 s); a
                //                                displaced one waits the grace un-nudged.
                //   * any leg, first kEngageWindow, not yet engaged -> no guard at all.
                //
                // MOVEMENT BLOCKED BACKSTOP (loot M1) runs FIRST, on every road. The
                // engine's own kMovementBlocked runtime package (type 36, fork
                // TESPackage.h) is its collision resolution: never fought, never
                // nudged, never a theft. Held < kBlockedGate it is a blip (healthy legs
                // show ~1 s) and the leg keeps walking, clocks untouched. Held >=
                // kBlockedGate (freezes held 39-45 s in deck-0924b) the target is GATED
                // with the items behind the same block (MarkGated) and the excursion
                // CONTINUES with the next reachable item -- never a retarget along the
                // same route, never a strike; back to follow only when nothing valid is
                // left (the Holding scan below).
                bool stealAbandon = false;
                // loot M2 closing round: Harbinger says ARRIVED but he is no longer within
                // MFO's arrival test (a dibs/sneak hold let the ended leg drift him back
                // toward the player). The leg has ended, so drop to Holding with NO
                // blocklist: the scan re-picks the item and ClaimLootTravel re-points the
                // ENDED same-ref leg (sameEnded), whose stale ARRIVED is then rejected by seq.
                const bool ch19FarArrival = ch19Arrived && !gone && tref;   // arrival above returned otherwise
                const bool mbNow = curPkg && curPkg->packData.packType.get() ==
                                                 RE::PACKAGE_PROCEDURE_TYPE::kMovementBlocked;
                if (!mbNow) {
                    tr.blockedSince = {};
                } else if (tr.blockedSince.time_since_epoch().count() == 0 || tr.blockedLeg != tr.legStart) {
                    tr.blockedSince = now;   // onset (or a new leg under a lingering MB)
                    tr.blockedLeg   = tr.legStart;
                }
                // loot M2: while Harbinger reads THIS CH19 leg live (ch19Live: ours,
                // Pending/Walking, ABI v12) the BLOCKED verdict is HARBINGER'S (its ch.19
                // Poll, 3 s of running game time, blocker found at the verdict). Every
                // other case keeps MFO's own M1 timer: road 1 (ch.9), the legacy alias
                // road, a CH19 leg on an APMF below v12, and a CH19 reading that is not
                // ours or not live. Both share ONE reaction below: an actor in front =
                // REORDER, none = GATED.
                bool                 blockVerdict = false;
                float                held         = 0.0f;
                ActorBlocker         ab{};
                RE::NiPoint3         stallPos{};
                const RE::NiPoint3*  blockPos     = nullptr;
                if (ch19FarArrival) {
                    // handled in the if-chain below (restart the ended leg)
                } else if (ch19Blocked && !gone && tref) {
                    blockVerdict = true;
                    held         = leg19.blockedMs / 1000.0f;
                    stallPos     = leg19.stall;
                    if (stallPos.x != 0.0f || stallPos.y != 0.0f || stallPos.z != 0.0f)
                        blockPos = &stallPos;   // where it stalled, not where he drifted since
                    if (leg19.blockerKind != APMF_API::kBlocker_None && leg19.blocker) {
                        ab.id = leg19.blocker;
                        // blockerPos feeds the reorder (items toward the blocker sort
                        // later): the blocker's own position now, else the stall point.
                        const RE::NiPoint3 from = blockPos ? stallPos : a_follower->GetPosition();
                        auto* b = RE::TESForm::LookupByID<RE::Actor>(ab.id);
                        ab.pos  = b ? b->GetPosition() : from;
                        ab.dist = ab.pos.GetDistance(from);
                    }
                } else if (mbNow && !gone && tref) {
                    held = std::chrono::duration<float>(now - tr.blockedSince).count();
                    // Harbinger owns this verdict ONLY while it reads THIS leg as live
                    // (ours, Pending/Walking); any other reading (not ours, stale, an end
                    // M2 does not react to) leaves the verdict to MFO's own M1 timer.
                    const bool ch19Live = ch19Mine && (leg19.state == APMF_API::kLeg_Pending ||
                                                       leg19.state == APMF_API::kLeg_Walking);
                    if (ch19Live) {
                        // Stay walking, no guard, no stall. Not masked: a Movement Blocked
                        // that outlives Harbinger's 3 s by another 3 s while it still reads
                        // the leg as live is said once.
                        if (now - tr.blockedSince >= 2 * kBlockedGate && tr.ch19MbWarnedLeg != tr.legStart) {
                            tr.ch19MbWarnedLeg = tr.legStart;
                            spdlog::warn("[loot] {:08X} leg->{:08X}: Movement Blocked held {:.1f}s on a CH19 leg "
                                         "and Harbinger still reads it live (leg state {}, not BLOCKED). MFO "
                                         "waits for Harbinger's verdict (its own timer is off while Harbinger "
                                         "reads this leg live); the excursion cap still bounds it. Once per leg.",
                                         id, tref->GetFormID(), held, leg19.state);
                        }
                        return;
                    }
                    if (now - tr.blockedSince < kBlockedGate)
                        return;   // a blip: still walking, no guard, no stall verdict
                    blockVerdict = true;
                    ab = FindActorBlocker(a_follower, tref);
                }
                if (ch19FarArrival) {
                    // L2: the 2nd consecutive far arrival that closed no ground is a stall strike (blocklist; the 2nd strike is sticky).
                    auto& fa = g_farArrivals[StealKey(id, tref->GetFormID())];
                    if (fa.n > 0 && dist > fa.lastDist - kFarArrivalProgress) ++fa.n; else fa.n = 1;
                    fa.lastDist = dist;
                    const bool farStrike = fa.n >= kFarArrivalMax;
                    if (g_farArrivals.size() > 64) g_farArrivals.clear();
                    spdlog::info("[loot] {:08X} leg->{:08X}: Harbinger ARRIVED but he is {:.0f} u away now "
                                 "(> {:.0f}{}) -- the leg ended, {}",
                                 id, tref->GetFormID(), dist, arrivalDist,
                                 faceR > 0.0f ? std::format(", near-face reach {:.0f}", faceR) : std::string(),
                                 farStrike ? "no progress on the 2nd far arrival in a row: STRIKE (blocklisted)"
                                           : "re-dispatching (no blocklist, no strike)");
                    if (farStrike) {
                        g_farArrivals.erase(StealKey(id, tref->GetFormID()));
                        MarkTravelStalled(tref->GetFormID(), now);
                    }
                    skippedRef      = tref->GetFormID();
                    skipWhy         = farStrike ? "ARRIVED per Harbinger but drifted away twice with no progress (struck)"
                                                : "ARRIVED per Harbinger but drifted away (leg restarted)";
                StuckAtOriginResetRun(id);   // a non-GATED end breaks the 'consecutive' run
                    tr.blockedSince = {};
                    tr.stolenSince  = {};
                    stealAbandon    = true;   // not a failure: skip the stall/deadline blame path
                    tr.phase        = TravelPhase::Holding;
                    tr.lingerUntil  = now + BatchLingerDur();
                    // no return -- fall into Holding (the scan re-picks it, same tick)
                } else if (blockVerdict) {
                    // ACTOR or GATE (review R2, marth): a living actor right in front
                    // of him is a jam, not a gate -> REORDER his list (the item stays
                    // valid, goes later, the way away from the blocker first); no
                    // GATED verdict, no cone, nothing shared with other followers.
                    bool feedStuck = true;   // false: he closed ground since his previous block (F3), not stuck evidence
                    if (ab.id) {
                        g_actorDefer[id] = ActorDefer{ tref->GetFormID(), ab.id, ab.pos, now };
                        spdlog::info("[loot] {:08X} target {:08X} ACTOR-BLOCKED -- Movement Blocked {:.1f}s, "
                                     "actor {:08X} {:.0f} u in front: REORDER (item kept, later in his list, "
                                     "items away from the blocker first), not a gate", id, tref->GetFormID(),
                                     held, ab.id, ab.dist);
                        skipWhy = "ACTOR-BLOCKED (reordered, not dropped)";
                StuckAtOriginResetRun(id);   // a non-GATED end breaks the 'consecutive' run
                    } else {
                        // 11-17g (marth: "most loot was never blocked at all"): a 3 s Movement Blocked is a GATE only when a REAL obstacle stands
                        // on the way (FindGateObstacle: locked door / activator, the reader the door rescue also uses). Otherwise it is a bump /
                        // repath: nothing recorded against the target or its cone, and stuck evidence only when he closed no ground since his
                        // previous block (NoteBlockGround); no ground across two blocks defers the target like an actor block (a reorder); the SAME target twice is a stall strike (N2).
                        const RE::NiPoint3 bp = blockPos ? *blockPos : a_follower->GetPosition();
                        const bool real = FindGateObstacle(a_follower, tref, bp).Any();
                        const BlockGround ground = NoteBlockGround(id, tref->GetFormID(), bp, tref->GetPosition(), now);
                        if (real) {
                            const LiveGate liveGate = LiveGateAtPoint(tref, bp);
                            if (liveGate == LiveGate::Same) {
                                // N3: blocked again at a LIVE gate's point: the same locked door with another item behind it. That is a gate
                                // fact, not stuck evidence: gate the new target only (no second cone) and keep it out of the stuck run.
                                skipWhy = MarkGated(a_follower, tref, held, now, blockPos, /*a_targetOnly*/ true)
                                    ? "GATED (a live gate stands at this point; this target only)"
                                    : "BLOCKED, obstacle probe empty (not gated)";
                                feedStuck = false;
                            } else if (liveGate == LiveGate::Jammed || StuckAtOriginRepeatsBlock(id, bp, now)) {   // R2: a live gate here but the target is NOT behind it = he is jammed himself
                                // blocked again within gateRepeatU of his previous block point: HE is stuck, not the target. No gate (it froze
                                // all outdoor loot until unload); the block feeds the stuck-at-origin record below.
                                spdlog::info("[loot] {:08X} target {:08X} blocked again within {:.0f} u of his previous block point after "
                                             "{:.1f}s Movement Blocked -- stuck evidence, NOT gated", id, tref->GetFormID(),
                                             Iaus::DefaultLootTuning().gateRepeatU, held);
                                skipWhy = "BLOCKED again at the same point (stuck evidence, not gated)";
                            } else {
                                const bool gated = MarkGated(a_follower, tref, held, now, blockPos);
                                skipWhy = gated ? "GATED (Movement Blocked, a real obstacle on the way)"
                                                : "BLOCKED, obstacle probe empty (not gated)";
                                if (gated) feedStuck = false;   // N3: a real GATE is a fact about the door, not stuck evidence (the next item at it was "stuck himself")
                            }
                        } else if (ground == BlockGround::Closed) {
                            spdlog::info("[loot] {:08X} target {:08X} Movement Blocked {:.1f}s, no door/activator on the way, and he closed ground "
                                         "on it since his previous block: a bump / repath -- not gated, not stuck evidence, the leg retries",
                                         id, tref->GetFormID(), held);
                            skipWhy   = "BLOCKED, no obstacle, ground closed (bump / repath)";
                            feedStuck = false;
                            StuckAtOriginResetRun(id);   // progress breaks the 'consecutive' run
                        } else {
                            if (ground == BlockGround::NoGroundSame) {
                                // N2: the SAME item blocked again with no ground closed: a reorder only moves it later in a list it may be alone
                                // in (it was re-dispatched at once, 27 legs for one potion, lab freeze-1117g). That is a stall on it: a strike
                                // (blocklist; the 2nd is sticky), and stuck evidence still.
                                MarkTravelStalled(tref->GetFormID(), now);
                                g_lastBlock.erase(id);   // the strike is the verdict: a retry from another side starts fresh, not a 2nd strike
                                spdlog::info("[loot] {:08X} target {:08X} Movement Blocked {:.1f}s, no door/activator on the way, and NO ground closed "
                                             "on the SAME item since his previous block: stall strike (blocklisted), stuck evidence, not gated",
                                             id, tref->GetFormID(), held);
                                skipWhy = "BLOCKED, no obstacle, no ground closed on the same item (stall strike)";
                            } else if (ground == BlockGround::NoGround) {
                                g_actorDefer[id] = ActorDefer{ tref->GetFormID(), 0u, bp, now };
                                spdlog::info("[loot] {:08X} target {:08X} Movement Blocked {:.1f}s, no door/activator on the way, and NO ground closed "
                                             "since his previous block: REORDER (item kept, later in his list), stuck evidence, not gated",
                                             id, tref->GetFormID(), held);
                                skipWhy = "BLOCKED, no obstacle, no ground closed (reordered, stuck evidence)";
                            } else {
                                spdlog::info("[loot] {:08X} target {:08X} Movement Blocked {:.1f}s, no door/activator on the way: a bump / repath, "
                                             "not gated (first block, stuck evidence only)", id, tref->GetFormID(), held);
                                skipWhy = "BLOCKED, no obstacle (bump / repath, not gated)";
                            }
                        }
                    }
                    skippedRef      = tref->GetFormID();
                    tr.blockedSince = {};
                    tr.stolenSince  = {};
                    stealAbandon    = true;   // skip the stall/deadline blame path below
                    tr.phase        = TravelPhase::Holding;
                    tr.lingerUntil  = now + BatchLingerDur();
                    // LP-M2 (logistics/Lockpick.cpp): a LOCKED DOOR at the block becomes the
                    // next leg (pick, unlock -> its lock-changed event re-admits the gate).
                    if (!ab.id && Lockpick::DispatchGateDoor(a_follower, slot, tref,
                                                             blockPos ? *blockPos : a_follower->GetPosition(), now)) {
                        skipWhy = "GATED by a LOCKED DOOR (door leg dispatched)";
                        StuckAtOriginResetRun(id);   // a door leg is the way on, not "stuck"
                    }
                    // Stuck at his OWN origin: kStuckTargets (2) blocked ends (the same target counts) within ~300 u of one point
                    // (StuckAtOrigin.cpp). Only when no pickable locked door at the block took the lap (a door leg
                    // is not "stuck"). End the excursion, release the road, back to follow.
                    else if (!ab.id && feedStuck && StuckAtOriginNoteBlock(a_follower, tref->GetFormID(),
                                                              blockPos ? *blockPos : a_follower->GetPosition(), now)) {
                        Packages::LootTravelClear("stuck at his own origin", a_follower, slot);
                        tr = TravelIntent{};
                        return;
                    }
                    // no return -- fall into Holding (the next reachable item, same tick)
                } else if (!gone && tref && apmfLeg && tr.legEngaged) {
                    // The hold is real for this leg: the 0x49 override has been
                    // observed. Fall through to the arrival/stall/deadline checks
                    // unconditionally -- a genuinely stuck APMF leg (path fail, not a
                    // package steal) still stalls/deadlines out the normal way.
                    //
                    // RC#3 OBSERVABLE, not a recovery: an ENGAGED travel package that
                    // is displaced by a runtime package (Cicero's FF001F36 in six
                    // [obs] samples) stays displaced, and with the guard bypassed
                    // nothing notices. Whether that is transient or permanent is the
                    // open question the diagnosis flags as the NEXT fail mode. Say it
                    // out loud; do NOT re-assert, strike, or abandon on it -- building
                    // a recovery here is a separate design decision.
                    if (!onTravelNow &&
                        (tr.nextLegPkgDiag.time_since_epoch().count() == 0 || now >= tr.nextLegPkgDiag)) {
                        tr.nextLegPkgDiag = now + std::chrono::seconds(4);
                        spdlog::warn("[loot] {:08X} leg->{:08X}: TRAVEL PKG DISPLACED after "
                                     "engaging -- curPkg={:08X}, dist={:.0f}. Theft guard is bypassed "
                                     "for this leg (observed hold), so nothing re-asserts; if this "
                                     "line repeats, the displacement is NOT transient.",
                                     id, tref->GetFormID(), curPkg ? curPkg->GetFormID() : 0u, dist);
                    }
                } else if (!gone && tref && !inEngageWindow) {
                    if (!onTravelNow) {
                        const auto skey = StealKey(id, tref->GetFormID());
                        if (tr.stolenSince.time_since_epoch().count() == 0) {
                            tr.stolenSince = now;
                            const int strikes = ++g_stealStrikes[skey];
                            // Say WHICH condition this is. "Stolen" is only true if
                            // the leg was ever engaged; an APMF leg that never engaged
                            // reaching here (fix 4) was never held in the first place,
                            // and calling that a theft is how the last diagnosis got
                            // pointed at the wrong subsystem.
                            spdlog::info("[loot] {:08X} travel pkg {} "
                                         "(curPkg={:08X}, {}) -- {}, grace {}s (strike {}/{})",
                                         id,
                                         tr.legEngaged ? "STOLEN mid-walk"
                                                       : "NEVER ENGAGED (not a theft -- it never ran)",
                                         curPkg ? curPkg->GetFormID() : 0u, route,
                                         ch19Leg ? "Harbinger owns the leg, MFO does not nudge"
                                                 : "re-asserting claim",
                                         std::chrono::duration_cast<std::chrono::seconds>(kStealGrace).count(),
                                         strikes, kStealStrikeMax);
                        }
                        // BACK-OFF (deck RC): a claim stolen kStealStrikeMax times is
                        // fighting a package that will not release -- stop re-asserting,
                        // abandon the leg to the transient blocklist and move on. Also
                        // concede immediately IN COMBAT: a combat package legitimately
                        // outranks loot-travel and must never be fought (the Scheduler
                        // clears loot on combat anyway, but this tick may beat it).
                        const bool tooManySteals = g_stealStrikes[skey] >= kStealStrikeMax;
                        const bool folInCombat   = APMFBridge::InCombat(a_follower);   // substrate: not combat (v26)
                        // CH19, never engaged by kCh19Concede (5 s, R4): Harbinger
                        // owns the leg and MFO may not nudge it, so there is nothing
                        // to wait for -- concede now and let the Holding scan re-point
                        // the leg (ClaimLootTravel) at the next item, or release it.
                        const bool ch19NoEngage  = ch19Leg && !tr.legEngaged && legClock &&
                                                   now - tr.legStart >= kCh19Concede;   // R4
                        if (tooManySteals || folInCombat || ch19NoEngage) {
                            MarkTravelFailed(tref->GetFormID(), now, "leg conceded (too many steal strikes / follower in combat / ch.19 never engaged)");   // transient only -- ref was reachable
                            g_stealStrikes.erase(skey);
                            spdlog::info("[loot] {:08X} leg {:08X} abandoned -- {} -- transient skip",
                                         id, tref->GetFormID(),
                                         folInCombat ? "in combat, conceding to combat package"
                                         : (tooManySteals ? "claim stolen too many times, backing off"
                                                          : "CH19 leg never engaged within 5 s, "
                                                            "Harbinger owns it (no MFO nudge)"));
                            tr.stolenSince = {};
                            stealAbandon = true;
                            tr.phase = TravelPhase::Holding;
                            tr.lingerUntil = now + BatchLingerDur();
                            // no return -- fall into Holding
                        } else if (now - tr.stolenSince <= kStealGrace) {
                            tr.progressAt = now;   // stolen time never counts against the ref
                            if (tr.deadline < now + std::chrono::seconds(4))
                                tr.deadline = now + std::chrono::seconds(4);
                            // RE-ASSERT ON THE MAIN THREAD. This tick runs on the
                            // AddTask job worker (CLAUDE.md threading), and
                            // EvaluatePackage is an engine AI write -- MainThread::Post
                            // is the only road to the true main thread. It was an
                            // inline off-thread call here; fix 4 above additionally
                            // routes APMF legs that never engaged into this branch, so
                            // the hop is now load-bearing on a path it was not on
                            // before. Look the actor up by FormID inside the lambda,
                            // never capture the pointer. No pump (VR) -> no nudge and
                            // the grace simply expires; the failure is not masked.
                            // NEVER on a CH19 leg (86e3dpn66, the Harbinger rule):
                            // Harbinger owns that leg; MFO observes and decides only.
                            if (!ch19Leg && MainThread::IsInstalled()) {
                                const RE::FormID nid = id;
                                MainThread::Post([nid]() {
                                    if (auto* a = RE::TESForm::LookupByID<RE::Actor>(nid))
                                        a->EvaluatePackage(true, false);   // never resetAI
                                });
                            }
                            return;   // hold the leg -- reclaim pending
                        }
                        // External claim outlasted the grace: give the LEG up, keep
                        // the ref honest (25s transient only) and seek/release below.
                        MarkTravelFailed(tref->GetFormID(), now, "package held externally past the grace");
                        g_stealStrikes.erase(skey);
                        spdlog::info("[loot] {:08X} leg {:08X} abandoned -- package held "
                                     "externally past grace -- transient skip",
                                     id, tref->GetFormID());
                        tr.stolenSince = {};
                        stealAbandon = true;
                        tr.phase = TravelPhase::Holding;
                        tr.lingerUntil = now + BatchLingerDur();
                        // no return -- fall into Holding
                    } else if (tr.stolenSince.time_since_epoch().count() != 0) {
                        // Reclaimed: resume the leg with a fresh movement budget
                        // AND a fresh distance-scaled deadline (the steal-era one
                        // was only ever nudged 4 s ahead -- too short to walk out).
                        tr.stolenSince = {};
                        tr.progressAt  = now;
                        tr.deadline    = TravelDeadline(dist, now);
                    }
                }

                // NOT arrived: leg fails on vanished target, no-progress (no path),
                // or the leg deadline. Blacklist it and seek another leg THIS tick.
                const bool stalled = tref && now - tr.progressAt > kNoProgress;
                if (stealAbandon) {
                    // handled above -- skip the stall/deadline blame path
                } else if (gone || stalled || now > tr.deadline) {
                    if (tref) {
                        // A stall (zero progress) is a reachability verdict -> strike
                        // toward sticky; a vanished target or a plain deadline is not.
                        // A LOOSE pile that stalls is beyond even the generous
                        // g_looseAcquireDist Activate reach AND never moves -> a
                        // single verdict is geometric, so sticky it straight off
                        // rather than strike-accrue across a cluster (the churn loop).
                        if (stalled) {
                            if (LooseRef(tref)) MarkTravelSticky(tref->GetFormID(), now);
                            else {
                                MarkTravelStalled(tref->GetFormID(), now);
                                // A REAL walked-and-couldn't-close verdict: widen
                                // this body's from-range grab radius so the next
                                // scan (or this excursion's next leg) takes it
                                // from where he can actually stand (stall cure).
                                NotePathFail(tref->GetFormID());
                            }
                        } else {
                            MarkTravelFailed(tref->GetFormID(), now, "leg deadline expired or target gone");
                        }
                    }
                    if (stalled && tref)
                        spdlog::info("[loot] {:08X} unreachable {:08X} (no progress, dist={:.0f}) -- skipping",
                                     id, tref->GetFormID(), dist);
                    // PLAIN DEADLINE -- previously SILENT (DIAG-2026-09-06 fix 2,
                    // CLAUDE.md principle 7). `stalled` printed "unreachable"; a leg
                    // that simply ran out of clock printed nothing at all, so three of
                    // the five "batch done" releases in the field session had no trace
                    // of WHY beyond a [lootskip] blocklist on the next scan. The
                    // decisive field is legEngaged: a deadline on a leg that never
                    // engaged is not a statement about the ref at all.
                    //
                    // THROTTLE: at most one line per follower per 2 s. A leg's deadline
                    // is TravelDeadline()-clamped to a 6 s MINIMUM, so two genuine,
                    // consecutive deadline verdicts for one follower can never fall
                    // inside that window -- this cannot swallow a real failure, it only
                    // caps a pathological re-entry. (Same static-map idiom as
                    // s_nextHeal / s_nextWalkDiag; worker-tick-only, no lock.)
                    else if (!gone && tref) {
                        static std::unordered_map<RE::FormID, Clock::time_point> s_nextDeadlineDiag;
                        auto& dn = s_nextDeadlineDiag[id];
                        if (dn.time_since_epoch().count() == 0 || now >= dn) {
                            dn = now + std::chrono::seconds(2);
                            const float budget = tr.legStart.time_since_epoch().count() ?
                                std::chrono::duration<float>(tr.deadline - tr.legStart).count() : -1.0f;
                            const float over = std::chrono::duration<float>(now - tr.deadline).count();
                            spdlog::warn("[loot] {:08X} leg->{:08X} DEADLINE EXPIRED (cat={}, budget={:.1f}s, "
                                         "over by {:.1f}s, dist={:.0f}, curPkg={:08X}, route={}, "
                                         "legEngaged={}) -- transient skip. {}",
                                         id, tref->GetFormID(), CatName(tr.cat), budget, over, dist,
                                         curPkg ? curPkg->GetFormID() : 0u,
                                         route, tr.legEngaged,
                                         tr.legEngaged
                                             ? "He was on the travel package and did not close the "
                                               "distance in time -- a verdict about the WALK."
                                             : "The travel package NEVER ran for this leg -- this is "
                                               "NOT a reachability verdict about the ref.");
                        }
                    }
                    tr.phase = TravelPhase::Holding;
                    tr.lingerUntil = now + BatchLingerDur();
                    // no return -- fall into Holding
                } else {
                    return;   // still walking to the current target
                }
            }

            // ── HOLDING: seek the next leg (retarget to a walkable corpse) or
            // grab one within arm's reach; else the batch is exhausted -> release
            // and return to the player. marth's "no pauses" loot-ordering spec:
            // a category that's still under the player's dibs (g_scanSawWaiting)
            // no longer earns a linger-and-re-scan hold here -- that WAS a real,
            // if short (fBatchLinger-bounded), stall-in-place. That "release at
            // once" was SUPERSEDED by marth's 2026-11-17 ruling ("Keep 3 s"): a
            // leg-boundary scan that finds nothing holds LootTuning::batchHoldMinSec
            // (3 s) in place, rescans ONCE, then releases (see below); the
            // dibs-waiting item re-enters naturally (TierReleased
            // flips, normal-mode loot picks it up) once it clears -- ordering
            // (free-tier swept first, see the pass-0/pass-1 split above) is what
            // keeps the follower busy in the meantime, not holding position.
            if (tr.active && tr.phase == TravelPhase::Holding) {
                // The two loot bars (a ContainerMenu open, or the player sneaking)
                // make LootNearby early-return BEFORE it scans, so the excursion
                // scan would come back empty with g_scanSawWaiting false and be
                // misread as "batch exhausted" -> premature release. Treat them as
                // a HOLD (bounded by the excursion cap), the same courtesy arrival
                // gives -- don't let a menu/crouch gut the batch.
                auto* ui = RE::UI::GetSingleton();
                if ((ui && ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME)) ||
                    PlayerActivelyStealthing()) {
                    noteNext("pending (holding: container menu open / player sneaking)");
                    return;   // hold, retry next tick
                }
                const auto& lt = Iaus::DefaultLootTuning();
                const auto holdMin = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(lt.batchHoldMinSec));
                // MINIMUM BATCH DWELL (field 11-17c, "stops and restarts more than the old system"): after "no valid item left" he holds in place
                // for batchHoldMinSec and rescans ONCE before the release; no scan runs inside the window.
                if (tr.emptySince.time_since_epoch().count() != 0 && now - tr.emptySince < holdMin) {
                    noteNext("holding (minimum batch dwell, one rescan before the release)");
                    return;
                }
                if (RunExcursionScan(a_follower, a_state, now)) {
                    // Retargeted (phase now Walking) or grabbed a cluster corpse
                    // (still Holding) -- productive, so extend the linger.
                    if (tr.phase == TravelPhase::Holding)
                        tr.lingerUntil = now + BatchLingerDur();
                    tr.emptySince = {};
                    tr.guardHoldSince = {};
                    noteNext("none walked (took one within reach, scanning on)");
                    return;
                }
                // A PENDING guard answer dropped candidates unjudged (g_scanGuardPending): the batch is not empty. Keep it, fail-closed for the
                // take itself; bounded by guardUnreadMaxSec and the excursion cap, and said loudly when the bound ends it.
                if (g_scanGuardPending) {
                    if (tr.guardHoldSince.time_since_epoch().count() == 0) tr.guardHoldSince = now;
                    const auto bound = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(lt.guardUnreadMaxSec));
                    if (now - tr.guardHoldSince < bound) {
                        noteNext("pending (holding: the guard answer is not back)");
                        return;
                    }
                    spdlog::warn("[loot] {:08X} guard answer still PENDING after {:.1f}s of holding the batch -- releasing it", id, lt.guardUnreadMaxSec);
                } else tr.guardHoldSince = {};
                // The dwell has run and the rescan found nothing: release below. (An actor-blocked item needs no fallback here: SortLootCandidates
                // keeps it as tier 2, so the scan already offered it if it was eligible.)
                if (tr.emptySince.time_since_epoch().count() == 0 && lt.batchHoldMinSec > 0.0f) {
                    tr.emptySince = now;
                    noteNext("none -- holding the minimum batch dwell before the rescan");
                    return;
                }
                noteNext("none -- no valid item left, back to follow");
                // The dwell ran and the rescan was empty: release (tr.lingerUntil is still written above in the productive-scan case but no
                // longer gates a release).
                Packages::LootTravelClear("batch done", a_follower, slot);
                tr = TravelIntent{};
                return;
            }
        }

        // engage-on-sight reads the OUTCOME of this evaluation (marth: "If wait is higher
        // than anything it stops all gambits below it"): cleared here, set at the Wait exit.
        EngageOnSight::NoteWaitRule(id, false);
        // act.sneak (card G1): THE ONE "the table ran" signal of the logistics hold. Every early return above (the
        // cadence gate, cannot act, a LotD deposit, an errand tick, a loot walk, a lockpick or activate step) runs no
        // lap, so it never ages the hold. Before the empty check: an emptied table is a lap that reaches no rule.
        APMFBridge::NoteSneakTableLap(id, APMFBridge::SneakTable::Logistics, false);
        if (a_state.logistics().empty()) return;   // no rules -> nothing to run

        // FALL-THROUGH scan. Try matching rules in order until one ACTUALLY
        // acts. A rule that matches but whose action finds nothing -- "loot
        // potions" with no potions nearby, "loot better gear" with no upgrade,
        // a drink on cooldown -- must NOT shadow the useful rules below it. That
        // shadow was why looting looked dead: the near-always-true low-potions
        // rule (a Requiem follower rarely carries >=2) won every tick and found
        // nothing, so "loot equipment" was never reached. Still at most ONE real
        // action per tick (§4.8.3); the loop only skips PAST non-acting matches.
        bool  acted = false;
        int   fired = -1;
        std::string label;   // a COPY -- `choice` is loop-scoped; c_str() would dangle
        // LOOT RUN ORDERING (marth: "no-dibs + closest only first, then the
        // dibs items later in the runs, no pauses"). Pass 0 walks the gambit
        // table with dibs-tier loot ops (Equipment/Gold/Jewelry/SoulGems/
        // Valuables) deferred, so free-tier loot -- and drink/cast/torch,
        // untouched -- always gets first crack at the tick regardless of the
        // player's gambit-table order. Pass 1 is the original unrestricted
        // walk: a released dibs item still loots normally once nothing
        // free-tier fired. Ordering only -- TierReleased's timing is untouched.
        // IAUS LOOTING (ClickUp 1dfcuabd18f, logistics/LootNeed.cpp): with it on, his act.loot_* rows (IsIausNeedLootOp) are skipped,
        // never run beside it (marth: "replaced, never stacked"), and the IAUS pass below picks what to loot after the walk.
        const bool iausLoot = IausLootOn(a_state);
        bool iausDone[2] = { false, false };   // the IAUS pass runs once per PASS per tick: at the first skipped loot row, else after the walk
        std::string iausLabel;
        // Same dibs-tier ordering as the rows (marth: no-dibs first): pass 0 runs the plan MINUS the dibs-tier categories, pass 1 runs it whole.
        const auto runIausLoot = [&](bool a_restrictFree) {
            for (const Category cat : IausLootPlan(a_follower, a_state)) {
                if (a_restrictFree && IsDibsTierCat(cat)) continue;
                const IausStealScope stealScope(cat == Category::Steal);   // thief-need: LootScan's Steal case filters to owned needed items
                if (!LootNearby(a_follower, cat, now)) continue;
                iausLabel = std::string("IAUS loot ") + CatName(cat); MarkJustLooted(id, now);
                return true;
            }
            return false;
        };
        for (int pass = 0; pass < 2 && !acted; ++pass) {
        const bool restrictFree = (pass == 0);
        for (int start = 0; ; ) {
            const auto choice = Eval::Evaluate(a_follower, a_state, Table::Logistics, start);
            if (choice.rank < 0) break;          // nothing (more) matched
            const auto& op = choice.actionOpcode;
            fired = choice.rank;
            label = op;

            // IAUS looting owns every need-loot row: the first one the walk reaches is where the IAUS pass runs (review F5), so the
            // rows above it (drinks, casts, ...) still come first and the rows below it (and any Wait below) only after it found nothing.
            if (iausLoot && IsIausNeedLootOp(op)) {
                if (!iausDone[pass]) {
                    iausDone[pass] = true;
                    if (runIausLoot(restrictFree)) { acted = true; fired = choice.rank; label = iausLabel; break; }
                }
                start = choice.rank + 1; continue;
            }
            if (restrictFree && IsDibsTierLootOp(op)) {
                start = choice.rank + 1; continue;   // dibs-tier: defer to pass 1
            }

            if      (op == Vocab::kActDrinkHealthPotion)  acted = DrinkBest(a_follower, RE::ActorValue::kHealth);
            else if (op == Vocab::kActDrinkStaminaPotion) acted = DrinkBest(a_follower, RE::ActorValue::kStamina);
            else if (op == Vocab::kActDrinkMagickaPotion) acted = DrinkBest(a_follower, RE::ActorValue::kMagicka);
            else if (op == Vocab::kActLootArrows)         acted = LootNearby(a_follower, Category::Arrows, now);
            else if (op == Vocab::kActLootBolts)          acted = LootNearby(a_follower, Category::Bolts,  now);
            else if (op == Vocab::kActLootPotions)        acted = LootNearby(a_follower, Category::Potions, now);   // any drinkable
            else if (op == Vocab::kActLootHealthPotion)   acted = LootNearby(a_follower, Category::Potions, now, RE::ActorValue::kHealth);
            else if (op == Vocab::kActLootStaminaPotion)  acted = LootNearby(a_follower, Category::Potions, now, RE::ActorValue::kStamina);
            else if (op == Vocab::kActLootMagickaPotion)  acted = LootNearby(a_follower, Category::Potions, now, RE::ActorValue::kMagicka);
            else if (op == Vocab::kActLootEquipment)      acted = LootNearby(a_follower, Category::Equipment, now);
            else if (op == Vocab::kActLootGold)           acted = LootNearby(a_follower, Category::Gold, now);
            else if (op == Vocab::kActLootJewelry)        acted = LootNearby(a_follower, Category::Jewelry, now);
            else if (op == Vocab::kActLootSoulGems)       acted = LootNearby(a_follower, Category::SoulGems, now);
            else if (op == Vocab::kActLootLockpicks)      acted = LootNearby(a_follower, Category::Lockpicks, now);
            else if (op == Vocab::kActLootIngredients)    acted = LootNearby(a_follower, Category::Ingredients, now);
            else if (op == Vocab::kActLootValuables)      acted = LootNearby(a_follower, Category::Valuables, now);
            else if (op == Vocab::kActLootMuseum)         acted = Lotd::RunGambit(a_follower, now);   // LOTD: museum loot (the deposit is PriorityDeposit, above)
            else if (op == Vocab::kActSteal)              acted = LootNearby(a_follower, Category::Steal, now);       // batch L, card G13 (witness pre-check at arrival and at the write)
            else if (op == Vocab::kActPickLocks)          acted = LootNearby(a_follower, Category::PickLocks, now);   // batch L, card G14 (existing LP-M1 pick; owned locks through Steal::Check)
            else if (op == Vocab::kActEquipTorch)         acted = EquipTorch(a_follower);   // #35: torch is upkeep
            else if (op == Vocab::kActCastSelf || op == Vocab::kActCastTarget ||
                     op == Vocab::kActCastPlayer) {
                // CAST IN LOGISTICS: out-of-combat gambit casting -- candlelight on
                // SELF or on the PLAYER (light follows you), magelight, self-buffs,
                // out-of-combat heals. Out of combat the follower's AI never casts
                // on its own, so the combat AI-grace path never fired (deck
                // 2026-08-06). ROUTING:
                //   * SELF + bCastSelf ON  -> Actuation::CastSelfDirect, the
                //     UNIVERSAL direct trigger (SPEC-self-cast-forced): equip +
                //     drive the caster + apply the effect + spend magicka, no
                //     package/alias so it drives package-locked custom followers
                //     too. This is the ONLY self route while the gate is on -- a
                //     concentration ward instant-applied here had no channel and
                //     STUCK forever, even after the rule was disabled (deck
                //     2026-08-17); the direct trigger is a bounded one-shot.
                //   * ANY CONCENTRATION spell at a NON-SELF target (player, ally,
                //     foe) -> Actuation::CastTargetDirect, the KNOWN-WORKING DIRECT
                //     FORCE (CastSpellImmediate straight onto the target + magicka
                //     deduct + bounded stream). NO package -- so it beats a package-
                //     locked custom follower's §4.6 alias lock (Lucien 2F00591F: the
                //     package route [pkg]-DECLINED every tick and his on-player heal
                //     never landed; deck build 5f8e873). Bounded/released by
                //     TargetCastReconcile (hostile 1-4s LoS+LoF-gated, heal 6s but
                //     re-applies while wounded, utility 4s + dispel-on-stop); the
                //     apply beats at ~1s (kConcApplyPeriod -- per-second authored
                //     magnitude, the heal cadence contract).
                //   * SELF (gate off) CONCENTRATION -> skipped legibly (self needs
                //     bCastSelf); never direct-applied on self behind the toggle.
                //   * SELF (gate off) + PLAYER, FIRE-AND-FORGET -> CastSpellImmediate
                //     (applies the effect to any target; no animation, but it lands),
                //     posted to the MAIN thread (#14).
                //   * FIRE-AND-FORGET hostile at a FOE -> the animated package (CastAt),
                //     with a DIRECT-FORCE fallback when the package §4.6-declines
                //     (package-locked follower) so the cell still delivers.
                // THE SUBSTRATE PENDING LATCH COVERS EVERY CAST OP (slice S3, review F2 on 733c20cc): while an
                // out-of-combat substrate pair stands for him (open in flight, held, or its close grace), his live
                // substrate controller would open the concentration claim branches (CastSelfDirect /
                // CastTargetDirect) and a second LEFT claim would stand beside the pair's (the MFO-B173 class). No
                // cast rule runs until the pair has closed; loot / drink / torch rules still do. Always false with
                // bSubstrateCasts OFF (no pair is ever filed).
                if (APMFBridge::SubstrateCastPending(id)) {
                    start = choice.rank + 1; continue;
                }
                auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(choice.actionParam);
                if (!sp || !a_follower->HasSpell(sp)) {
                    start = choice.rank + 1; continue;   // unknown spell -> next rule
                }
                // SUMMON SPAM GUARD (v1.1.1). A conjured/reanimated creature is a
                // COMMANDED ACTOR, not a caster-side magic effect, so every already-
                // active guard below (each reads a magic effect on the cast TARGET)
                // misses it and this gambit re-summons every cadence (marth, field).
                // Suppress while the follower already commands a LIVE summon from
                // THIS spell -- caster-side, per-spell, keyed on the live actor so a
                // killed/expired summon recasts at once. No-op for any non-summon
                // spell (candlelight/buffs/heals carry no summon archetype), so the
                // beneficial/light routing below is unchanged. Fall to the next rule
                // exactly like the "buff still on the target" skip.
                // SUMMON = ONE-SHOT CONJURE on every target setting, the same single
                // path the combat table uses (fix/mfo-summon-oneshot). It returns a
                // transparent result (the cast itself is decided on the main thread),
                // so the scan always continues to the next rule.
                if (Actuation::IsSummonSpell(sp)) {
                    if (Actuation::CastSummonOnce(a_follower, sp, choice.rank, "logistics", op, choice.summonWant)
                            .result == Actuation::Result::Fired) {
                        acted = true;
                        break;
                    }
                    start = choice.rank + 1; continue;
                }
                if (Actuation::CasterHasLiveSummon(a_follower, sp)) {
                    start = choice.rank + 1; continue;
                }
                // Resolve the EFFECT target: self, the player, or the current foe.
                RE::Actor* tgt = a_follower;
                if (op == Vocab::kActCastPlayer) {
                    tgt = RE::PlayerCharacter::GetSingleton();
                } else if (op == Vocab::kActCastTarget) {
                    // AUTO (marth): the board's default "Auto" pick (Subject::Self,
                    // no subject actor, no selector target) infers the set from the
                    // spell. Out of combat only the BENEFICIAL branches have targets
                    // -- a self-delivery buff (Candlelight) -> the caster, an aimed
                    // heal/buff -> injured/uncovered party -- and the hostile branch
                    // finds no combat group and NoOps. Actuation::CastAuto owns the
                    // whole routing/cadence/magicka/already-active guard, so run it
                    // and fall through (fired -> stop this tick; NoOp -> next rule).
                    auto p = choice.target.get();
                    // AUTO on a nature-undeclared spell never casts, selector target or not (as in Fire).
                    if (choice.subjectActorForm == 0 &&
                        static_cast<Vocab::Subject>(choice.subject) == Vocab::Subject::Self &&
                        Actuation::AutoNatureUndeclared(a_follower, sp)) {
                        start = choice.rank + 1; continue;
                    }
                    const bool autoPick =
                        choice.subjectActorForm == 0 &&
                        static_cast<Vocab::Subject>(choice.subject) == Vocab::Subject::Self &&
                        !p.get();
                    if (autoPick) {
                        acted = (Actuation::CastAuto(a_follower, sp->GetFormID()).result ==
                                 Actuation::Result::Fired);
                        if (acted) break;
                        start = choice.rank + 1; continue;
                    }
                    // Target Enemy / Self (appended Vocab::Subject) are ABSOLUTE: they override a selector's
                    // pick, so they always take the ladder (its rung 0). Enemy with no commanded foe -> nullptr
                    // -> next rule (out of combat the board does not offer Enemy).
                    if (p.get() && !Vocab::IsAppendedSubject(choice.subject)) {
                        tgt = p.get();
                    } else {
                        // NOT auto, and no selector target this tick: a MANUAL pick
                        // (Target = Ally: Nearest / a named follower / Player).
                        // Resolve it through the SAME ladder the combat Fire path
                        // uses (Actuation::ResolveCastTarget) so a logistics "Cast
                        // on target, Target = Ally: Nearest" rule actually FIRES out
                        // of combat instead of being silently dropped (Wave 3 #9 /
                        // review SEV-2). A foe selector that found nobody OOC already
                        // routed through the AUTO branch above (Self + no-actor +
                        // no-target -> CastAuto, which NoOps with no combat group),
                        // so reaching here is a beneficial manual pick -- the ladder's
                        // player fallback rung is safe, never a hostile self-cast.
                        bool castFallbackPlayer = false;
                        tgt = Actuation::ResolveCastTarget(a_follower, choice, castFallbackPlayer);
                        if (!tgt) { start = choice.rank + 1; continue; }   // unresolvable -> next rule
                    }
                }
                if (!tgt) { start = choice.rank + 1; continue; }
                const bool conc = sp->GetCastingType() ==
                                  RE::MagicSystem::CastingType::kConcentration;
                // FORCED SELF-CAST (SPEC-self-cast-forced): a bCastSelf-armed SELF
                // cast routes to Actuation::CastSelfDirect (direct effect apply +
                // magicka, self-paced channel, NO package/equip/animation), NOT the
                // silent immediate apply -- so self never takes the immediate route
                // while the gate is on. `selfPkg` is a legacy name for that route.
                // Target "Self" (Subject::Caster) on a cast_target row resolved tgt to the follower above:
                // it takes exactly the act.cast_self routing (marth 2026-10-06: "A self cast is valid if its
                // needed"), never the immediate apply that a cast_self with bCastSelf on never takes.
                const bool casterPick = op == Vocab::kActCastTarget && tgt == a_follower &&
                                        static_cast<Vocab::Subject>(choice.subject) == Vocab::Subject::Caster;
                const bool selfPkg   = (op == Vocab::kActCastSelf || casterPick) && Config::g_castSelf.load();

                // ── CONCENTRATION -> DIRECT FORCE (package-lock-proof) ──────────
                // marth's ruling after the deck fail: OOC concentration delivery
                // must "always use the known working force" and "avoid the package
                // route for anything." The package route c539257 added here
                // §4.6-DECLINED every tick for package-locked custom followers
                // (Lucien 2F00591F -- prio-80 quest owns the cast alias), so his
                // on-PLAYER heal never landed. So every NON-self concentration cast
                // (player, ally, foe) now delivers through Actuation::CastTargetDirect
                // -- CastSpellImmediate straight onto the target + magicka deduct, NO
                // package -- the SAME force that already heals SELF (CastSelfDirect).
                // It is bounded/released by TargetCastReconcile (hostile 1-4s
                // LoS+LoF-gated, heal 6s but re-applies while the HP rule wins so a
                // wounded target is topped up, utility 4s + dispel-on-stop for a
                // lingering ward). SELF is NOT delivered here: selfPkg (bCastSelf on)
                // took CastSelfDirect above; a self target with the gate OFF is
                // skipped legibly (never direct-applied on self behind the toggle).
                // The stream self-paces at ~1s (kConcApplyPeriod -- a concentration
                // magnitude/cost is authored PER SECOND, so the 4s fCastCooldown
                // would quarter heal throughput, the "heals feel broken" bug), so
                // it bypasses the FF already-active pre-skip and the
                // g_logiCastUntil window below.
                if (!selfPkg && conc) {
                    if (tgt == a_follower) {
                        // Self with the gate off -- self-casting is disabled; decline
                        // legibly rather than direct-apply behind bCastSelf's back.
                        spdlog::info("[cast] {:08X} self concentration {:08X} skipped -- "
                                     "needs bCastSelf", id, sp->GetFormID());
                        start = choice.rank + 1; continue;
                    }
                    // Same SEV-3 seed as the FF-at-foe branch below: CastTargetDirect's
                    // offense gate reads Sightline::Check (Actuation_Direct), and OOC
                    // nothing else Want()s this pair. Warm it a frame ahead so an OOC
                    // damage STREAM (Flames at a foe) actually holds on a wall instead
                    // of channelling through it. Only for a HOSTILE target -- a heal
                    // stream at an ally is never LoS-gated, so skip the raycast there.
                    if (tgt->IsHostileToActor(a_follower))
                        Sightline::Want(id, { tgt->GetFormID() }, Sightline::Basis::Own);
                    const auto r = Actuation::CastTargetDirect(a_follower, sp, tgt);
                    // HELD OFF -- its OWN outcome now (Fable SEV-2, 2026-09-06),
                    // not a delivery wearing Applied's clothes. ComposedCast::Try
                    // held this spell off because a DIFFERENT spell's live claim
                    // owns the follower's single heal slot, so nothing was claimed
                    // and nothing was applied here. Amendment (b) already stopped
                    // this LINE from lying about it (by asking HeldOffBy), but the
                    // return value still said Applied, so this branch still counted
                    // a no-op as this tick's action (`acted = true; break`) and
                    // walled off every rule below it. Log it, then fall through
                    // TRANSPARENTLY like a Refreshed/Declined tick. HeldOffBy still
                    // names WHICH incumbent won the slot, for the log only.
                    if (r == Actuation::SelfCast::Held) {
                        // DEDUPED at 2s per (follower, held-off spell) -- the SAME
                        // window and shape as its [cfc] twin (ComposedCast.cpp's
                        // LogHealHoldOff) and cast/Hands.cpp's [eval] LogCastLockHold
                        // (Fable diff review, 2026-09-06: this was unthrottled). A
                        // rule held off on every round-robin lap logged once per
                        // service, and up to TWICE per service, since the `pass < 2
                        // && !acted` dibs-tier wrapper above re-runs the whole scan
                        // when nothing acted -- and a hold never sets `acted`. Kept
                        // rather than dropped for the twin: it names the TARGET,
                        // which the [cfc] line does not carry.
                        //
                        // KEYED ON THE PAIR, not on the follower with the spell as
                        // a reset condition (round-3 review, 2026-09-07: the first
                        // cut did the latter, so two rules above the incumbent
                        // holding DIFFERENT heal spells flipped the entry on every
                        // call, the window never applied, and it printed twice per
                        // pass -- the spam this dedup exists to stop). One entry per
                        // (follower, held-off spell); the key is the two FormIDs
                        // packed into 64 bits.
                        //
                        // Function-local static, read+written only from the
                        // serialized AddTask job worker (#4) -- the same
                        // worker-serial-unlocked discipline as ComposedCast's own
                        // g_lastHoldLog and this file's other per-follower log
                        // throttles (s_nextHeal, s_nextWalkDiag).
                        static std::unordered_map<std::uint64_t, Clock::time_point>
                            s_lastHeldLog;
                        const auto heldNow  = Clock::now();
                        const auto heldSpel = sp->GetFormID();
                        const auto heldKey  = (static_cast<std::uint64_t>(id) << 32) |
                                              static_cast<std::uint64_t>(heldSpel);
                        auto&      heldSeen = s_lastHeldLog[heldKey];
                        if (heldNow - heldSeen >= std::chrono::milliseconds(2000)) {
                            heldSeen = heldNow;
                            spdlog::info("[logistics] {:08X} OOC concentration {:08X} -> {:08X} "
                                         "(HELD OFF -- incumbent heal {:08X} owns the claim; this "
                                         "spell was NOT delivered)",
                                         id, heldSpel, tgt->GetFormID(),
                                         ComposedCast::HeldOffBy(id, heldSpel));
                        }
                        start = choice.rank + 1; continue;
                    }
                    if (r == Actuation::SelfCast::Applied) {
                        // F1 label fix: CastTargetDirect's Applied return can mean
                        // EITHER the kInstant direct-force apply below in that
                        // function, OR ComposedCast::Try's APMF kIntent_Cast claim
                        // (the heal-only engine-seat path, tried FIRST inside
                        // CastTargetDirect) -- the old unconditional "(direct
                        // force, bounded)" label was wrong for the latter. Applied
                        // now means ONE of those two and never a hold (see above),
                        // so bare claim liveness is a safe read again here: the live
                        // heal claim on this follower IS this spell's.
                        //
                        // "APMF CLAIMED", NOT "APMF DELIVERED" (Fable diff review,
                        // 2026-09-06). After the SEV-2 tri-state, an Applied whose
                        // IsHealCastActive is true means exactly "a live APMF cast
                        // claim exists for this spell" -- and a claim may sit
                        // UNOBSERVED for its whole window while the engine never
                        // casts it (the RC1/RC7 field failure this branch exists to
                        // diagnose). Saying "delivered" of a claim would put that
                        // failure mode's own log line on the wrong side of #7. The
                        // claim FIRING is a separate, independently-logged signal:
                        // Diagnostics.cpp's SpellSink -> ComposedCast's watch, and
                        // the "[cfc] ... NO observed cast" warning when it does not.
                        //
                        // LABEL FROM THE ROAD, NOT FROM CLAIM LIVENESS (fix/mfo-combat-
                        // restoration-direct, 2026-09-21). `IsHealCastActive` answers
                        // "does ANY live heal claim stand on this follower" -- deck
                        // 2026-09-21 08:09:39/40: rule 0's Fast Healing claim was live
                        // while THIS Healing Hands went direct, and the line said
                        // "(APMF claimed)" of a cast the direct force had just
                        // delivered. The direct road's footprint is its own stream
                        // registry entry (Actuation::TargetStreamLive); an APMF claim
                        // never creates one. (Restoration now always takes the direct
                        // road -- IsRestorationSpell -- so "APMF claimed" is what a
                        // non-restoration heal-kind spell would print, which does not
                        // exist today; the read stays honest either way.)
                        spdlog::info("[logistics] {:08X} OOC concentration {:08X} -> {:08X} ({})",
                                     id, sp->GetFormID(), tgt->GetFormID(),
                                     Actuation::TargetStreamLive(id, sp->GetFormID(), tgt->GetFormID())
                                         ? "direct force, bounded" : "APMF claimed");
                        // acted = true (NOT just `break`): this `break` only exits the
                        // INNER start-scan; the OUTER "for (pass < 2 && !acted)" loot-
                        // ordering wrapper above (marth's dibs-tier pass 0/1 split) does
                        // not know this delivered, so leaving `acted` false let pass 1
                        // re-run the WHOLE scan from start=0, re-match this same rule
                        // (never deferred -- it isn't a dibs-tier loot op), and re-fire
                        // CastTargetDirect a SECOND time this tick -- the double
                        // "[logistics] ... OOC concentration ..." line (and a doubled
                        // APMFBridge::ClaimHealCast call under it) the deck captured
                        // 2026-09-05. One winning cast is one tick's action, exactly
                        // like the selfPkg/immediate branches below.
                        acted = true;
                        break;                          // delivered -> done this tick
                    }
                    // Refreshed (paced this tick) OR Declined (unaffordable / off-AE /
                    // LoS+LoF-held for offense): both TRANSPARENT -- fall to the next
                    // rule (Held is handled with its own log above, same fall-through).
                    // NEVER the FF direct-apply below (a per-second effect there
                    // has no bounded channel and would stick, the old stuck-ward bug).
                    start = choice.rank + 1; continue;
                }

                // ── FIRE-AND-FORGET from here down (concentration handled above) ──
                // ROUTE A kActCastTarget CAST (field 2026-08-18: "logistics when ally
                // hp below doesn't seem to count player"). The ally SELECTOR already
                // resolves the wounded PLAYER as `tgt` (Evaluator::PickAlly considers
                // the player), but this branch used to send EVERY cast_target through
                // Packages::CastAt -- the animated FOE package (alias 0, a QNAM foe-
                // target). A beneficial heal aimed through the foe package does NOT
                // beneficially land on the player/ally, so the heal never happened.
                // FIX: only a HOSTILE spell aimed at an actual FOE takes the foe
                // package. A beneficial spell, OR ANY spell aimed at an ally/player,
                // is applied DIRECTLY to `tgt` (CastSpellImmediate) exactly like the
                // self/player immediate route below -- MFO applies effects directly,
                // bypassing engine delivery, the same way CastAuto/CastSelfDirect and
                // combat's CastOn already land a heal on whoever needs it.
                const bool hostileSpell =
                    CasterConsent::ClassifySpell(sp) == CasterConsent::SpellKind::Offense;
                const bool foeTarget = tgt != a_follower && tgt->IsHostileToActor(a_follower);
                const bool castAtFoe = (op == Vocab::kActCastTarget) && hostileSpell && foeTarget;
                // self(gate off)/player -> immediate; beneficial-or-ally cast_target
                // -> immediate (direct heal); hostile-on-foe cast_target -> CastAt.
                const bool immediate = !selfPkg && !castAtFoe;
                // Skip re-casting a buff still on the TARGET (candlelight up on him
                // or the player), then pace by the spell's DURATION (a 60s light
                // refreshes as it expires; a 3s floor keeps instant spells off the
                // ~1s tick -- heals stay condition-gated). The package self route
                // does NOT skip on effect-present: a still-active channel is paced
                // by its own hold below, and a stuck instant-applied ward from an
                // old build must not block the animated re-cast that replaces it.
                // (Concentration never reaches here -- it routed to the bounded
                // stream above -- so `immediate` is a FIRE-AND-FORGET beneficial
                // cast whose duration buff must not be re-stacked while still up.)
                if (immediate) {
                    auto* ei   = sp->GetCostliestEffectItem();
                    auto* mgef = ei ? ei->baseEffect : nullptr;
                    // INVARIANTS #84: the engine's HasMagicEffect answer from the main-built mirror (iaus/EffectMirror.h). Not yet
                    // = treated as "still up": this cast waits a lap, the next rule is tried (never a re-stack on an unread target).
                    if (mgef)
                        if (const auto fx = EffectMirror::Get(tgt); !fx || fx->HasMagicEffect(mgef)) {
                            start = choice.rank + 1; continue;
                        }
                }
                // Pace per (follower, SPELL) -- keying on the follower alone would
                // let one cast's window starve a sibling cast rule (candlelight
                // blocking an OOC heal). Composite key like g_drinkUntil. The window
                // map is g_logiCastUntil at namespace scope (cleared on revert).
                const std::uint64_t castKey = (static_cast<std::uint64_t>(id) << 32) | sp->GetFormID();
                // SELF bypasses this window: it is a self-PACED channel that must
                // be re-fired every service to stay refreshed (the channel's own
                // registry paces the effect + releases when the rule stops). The
                // window would starve those re-fires and tear the channel down.
                if (!selfPkg)
                    if (auto it = g_logiCastUntil.find(castKey); it != g_logiCastUntil.end() && now < it->second) {
                        start = choice.rank + 1; continue;   // within this spell's window
                    }
                // THE SUBSTRATE ROAD (bSubstrateCasts, substrate round R3 = slice S3; cast/SubstrateRoad.cpp): the
                // self and the immediate branches below file a Harbinger ch.27 substrate + a ch.8b claim instead, so
                // the follower's own AI casts with the animation. NotTaken = today's branches below, unchanged (the
                // switch OFF, Harbinger absent or the substrate unavailable, or a spell the claim road does not
                // serve). Skipped = a transparent no-cast this lap, NEVER the direct road (a pair already stands,
                // the player sneaks, paced, refused: cast/Actuation.h SubstrateTry). The hostile-at-foe branch is
                // round R4 and never asks.
                const auto subRoad = (selfPkg || immediate)
                    ? Actuation::TrySubstrateCast(a_follower, sp, tgt, /*a_oocTable=*/true,
                                                  selfPkg ? "ooc-self" : "ooc-immediate")
                    : Actuation::SubstrateTry::NotTaken;
                if (subRoad == Actuation::SubstrateTry::Skipped || subRoad == Actuation::SubstrateTry::Refused) {
                    start = choice.rank + 1; continue;
                }
                if (subRoad == Actuation::SubstrateTry::Filed) {
                    acted = true;   // the pair is filed (road=substrate-claim): this tick's action
                } else if (selfPkg) {
                    // The UNIVERSAL DIRECT TRIGGER (SPEC-self-cast-forced).
                    // Actuation::CastSelfDirect applies the effect DIRECTLY
                    // (CastSpellImmediate, kInstant) + spends magicka -- NO equip,
                    // NO package, NO animation (deferred): a held light spell let
                    // the follower's AI spam-cast it into a light-limit CTD, so the
                    // equip/channel scaffolding was removed. It drives package-
                    // locked custom followers too. Re-fire it EVERY service so the
                    // channel stays alive while the rule wins -- no s_logiCastUntil
                    // window here. F3: it returns Applied / Refreshed / Declined /
                    // Held, so a mere pacing REFRESH (no effect applied this tick)
                    // does NOT count as this tick's action -- otherwise an "always ->
                    // cast_self" would break the scan every tick and starve
                    // loot/drink. Only a real Applied is the action.
                    const auto r = Actuation::CastSelfDirect(a_follower, sp);
                    if (r == Actuation::SelfCast::Applied) {
                        acted = true;
                    } else {
                        // Refreshed (channel kept alive, paced out this tick),
                        // Declined (unaffordable / off-AE), or Held (Fable SEV-2:
                        // a different spell's live claim owns this follower's heal
                        // slot, so NOTHING was claimed or applied -- ComposedCast
                        // logs the [cfc] hold line itself) -- all TRANSPARENT: fall
                        // through to let the rules below run this tick.
                        start = choice.rank + 1; continue;
                    }
                } else if (immediate) {
                    // FIRE-AND-FORGET beneficial direct-apply (self-gate-off / player /
                    // ally). Concentration can NEVER reach here -- it delivered via the
                    // direct-force stream (CastTargetDirect) above -- so there is no
                    // stuck-per-second-effect hazard on this path: an FF spell's effect
                    // has its own authored duration and releases itself.
                    // CastSpellImmediate applies the effect to `tgt` for any delivery.
                    // No charge animation, but the light/buff/heal lands. Spends no
                    // magicka, so gate on affordability and deduct the cost by hand.
                    // THREADING (#14): the engine cast MUST run on the MAIN thread --
                    // this block used to call CastSpellImmediate INLINE on the AddTask
                    // job worker (the prime suspect for the queued 1.5.x act.cast_target
                    // AV crash reports). Post it like ApplySelfEffect/ApplyTargetEffect
                    // do: re-resolve by FormID inside (never carry an Actor* across
                    // threads) and clamp the deduct to the main-thread pool so it can
                    // never drive magicka negative.
                    const float cost = CostParity::GateCost(a_follower, sp);
                    auto* avo = a_follower->AsActorValueOwner();
                    if (avo && avo->GetActorValue(RE::ActorValue::kMagicka) < cost) {
                        start = choice.rank + 1; continue;   // can't afford it
                    }
                    // NORMAL REACH FOR A HEAL on someone else (fix/mfo-can-act, marth
                    // 2026-09-29): as far as the player's own cast of the spell, with
                    // line of sight (Actuation::HealInReach). Out of reach -> next rule.
                    if (tgt != a_follower && Actuation::HealsHealth(sp)) {
                        Sightline::Want(id, { tgt->GetFormID() }, Sightline::Basis::Own);
                        if (!Actuation::HealInReach(a_follower, tgt, sp)) {
                            start = choice.rank + 1; continue;
                        }
                    }
                    // onMain: false on the VR inline fallback below, where doCast runs on
                    // the WORKER -- [heal-obs] (GetPosition, main-thread reads) is skipped there.
                    const bool onMain = MainThread::IsInstalled();
                    auto doCast = [casterID = id, tgtID = tgt->GetFormID(),
                                   spID = sp->GetFormID(), onMain] {
                        auto* f = RE::TESForm::LookupByID<RE::Actor>(casterID);
                        auto* t = RE::TESForm::LookupByID<RE::Actor>(tgtID);
                        auto* s = RE::TESForm::LookupByID<RE::SpellItem>(spID);
                        if (!f || !t || !s) return;
                        // fix/mfo-can-act: re-checked right before the apply -- the
                        // caster can act, and a heal on someone else is still in reach
                        // with line of sight. Refused = no cast, no deduct.
                        if (const char* why = Actuation::CannotActReason(f)) {
                            Actuation::NoteRefusedApply(casterID, "OOC cast", why, spID, tgtID);
                            return;
                        }
                        if (Actuation::RefuseHealApplyOnMain(f, t, s, "OOC cast")) return;
                        auto* caster = f->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant);
                        if (!caster) return;   // F4: no caster -> no cast, no deduct
                        auto* mavo = f->AsActorValueOwner();
                        const float pool = mavo ? mavo->GetActorValue(RE::ActorValue::kMagicka) : 0.0f;
                        const float hpBefore = Vocab::HealthPct(t);   // [heal-obs] (feat/mfo-animheal-p0)
                        Actuation::NoteArchetypeRoad(f, s, Actuation::ArchRoad::Direct);   // [archetype] probe (passive)
                        Actuation::CastBreadcrumb("ooc-cast", f, s, tgtID);   // [cast-call], flushed
                        caster->CastSpellImmediate(s, false, t, 1.0f, false, 0.0f, f);
                        const float c     = CostParity::Cost(f, s);   // parity: the player-curve cost (CostParity.h)
                        const float spend = mavo ? std::min(c, pool) : 0.0f;   // never negative
                        if (mavo && spend > 0.0f)
                            mavo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage,
                                                    RE::ActorValue::kMagicka, -spend);
                        if (Actuation::HealsHealth(s)) {
                            Actuation::NoteHealLanded(tgtID, casterID, spID);   // [bleed]
                            // An OOC fire-and-forget heal: no read-back here (it prints no
                            // "applied" line), the [heal-obs] HP read ~1 s later answers it.
                            if (onMain)
                                Actuation::HealObsNote(f, t, s, s, "OOC FF", hpBefore,
                                                       Actuation::HealAttach::Instant);
                        }
                    };
                    // VR has no pump (Post is a documented no-op there): fall back
                    // to the old inline call rather than silently casting nothing.
                    if (onMain) MainThread::Post(doCast);
                    else        doCast();
                    acted = true;   // optimistic, same as the posted self/target applies
                } else {
                    // FF HOSTILE at a FOE -> the animated alias-0 foe package. For a
                    // PACKAGE-LOCKED custom follower (Lucien 2F00591F) that claim
                    // §4.6-declines every tick, and "packages off" declines it too --
                    // either way the cell must still deliver (marth: no combo may
                    // silently not work). DIRECT-FORCE fallback: silent one-shot
                    // CastSpellImmediate, LoS + line-of-fire gated (never a firebolt
                    // into a wall or through a teammate), affordability-gated, posted
                    // to the main thread with the deduct clamped -- the same delivery
                    // combat's silent force-half uses when ITS package declines.
                    //
                    // SEED THE LoS CACHE (2026-08-18 review SEV-3). This is the
                    // ONLY Sightline::Check in the OOC path, and nothing here ever
                    // Want()ed the pair -- so the cache stayed cold, Check read
                    // Unknown forever, and "!= Occluded" passed every time: the
                    // wall-gate was INERT (an OOC firebolt into masonry, or through
                    // a tent that HAS LoS collision, was never held). The combat
                    // paths all warm one tick ahead (Evaluator Want->Check, the F7
                    // auto-cast Want->Check); the OOC path never joined that pattern
                    // because PickFoe -- its only other seeder -- walks the COMBAT
                    // target list and does not run for a follower who is casting at
                    // a hostile while out of combat. Want() the pair EVERY service
                    // (unconditional, before the package attempt) so the measurement
                    // lands next frame and the fallback's Check gates on a real
                    // verdict. Fail-open is preserved: the FIRST tick still reads
                    // Unknown and passes, exactly like the combat gates on their
                    // first sighting -- walls do not move, so the second tick holds.
                    Sightline::Want(id, { tgt->GetFormID() }, Sightline::Basis::Own);
                    acted = Packages::Available() &&
                            Packages::CastAt(a_follower, sp, tgt) == Packages::Decline::None;
                    if (!acted &&
                        Sightline::Check(id, tgt->GetFormID(), Sightline::Basis::Own) != Sightline::Verdict::Occluded &&
                        !Sightline::TeammateInFireLine(id, tgt->GetFormID())) {
                        const float cost = CostParity::GateCost(a_follower, sp);
                        auto* avo = a_follower->AsActorValueOwner();
                        if (!avo || avo->GetActorValue(RE::ActorValue::kMagicka) >= cost) {
                            auto doCast = [casterID = id, tgtID = tgt->GetFormID(),
                                           spID = sp->GetFormID()] {
                                auto* f = RE::TESForm::LookupByID<RE::Actor>(casterID);
                                auto* t = RE::TESForm::LookupByID<RE::Actor>(tgtID);
                                auto* s = RE::TESForm::LookupByID<RE::SpellItem>(spID);
                                if (!f || !t || !s) return;
                                // fix/mfo-can-act: the caster may have gone down since the
                                // worker decided -- no cast, no deduct.
                                if (const char* why = Actuation::CannotActReason(f)) {
                                    Actuation::NoteRefusedApply(casterID, "OOC hostile FF", why, spID, tgtID);
                                    return;
                                }
                                auto* caster = f->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant);
                                if (!caster) return;
                                auto* mavo = f->AsActorValueOwner();
                                const float pool = mavo ? mavo->GetActorValue(RE::ActorValue::kMagicka) : 0.0f;
                                Actuation::NoteArchetypeRoad(f, s, Actuation::ArchRoad::Direct);   // [archetype] probe (passive)
                                Actuation::CastBreadcrumb("ooc-hostile", f, s, tgtID);   // [cast-call], flushed
                                caster->CastSpellImmediate(s, false, t, 1.0f, false, 0.0f, f);
                                const float c     = CostParity::Cost(f, s);   // parity: the player-curve cost (CostParity.h)
                                const float spend = mavo ? std::min(c, pool) : 0.0f;
                                if (mavo && spend > 0.0f)
                                    mavo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage,
                                                            RE::ActorValue::kMagicka, -spend);
                            };
                            if (MainThread::IsInstalled()) MainThread::Post(doCast);
                            else                           doCast();   // VR: no pump
                            spdlog::info("[logistics] {:08X} OOC hostile FF {:08X} at {:08X} -- "
                                         "package declined, DIRECT FORCE fallback",
                                         id, sp->GetFormID(), tgt->GetFormID());
                            acted = true;
                        }
                    }
                }
                if (acted && !selfPkg) {
                    auto* ei = sp->GetCostliestEffectItem();
                    // 3s floor keeps instant spells off the ~1s tick; 300s ceiling
                    // mirrors the cast duration cap so a pathological effect duration
                    // can't open an unbounded window (which a stale FF-reused key
                    // would then carry into the next save).
                    // The substrate road (slice S3) takes only the 3 s floor here: its own pacing
                    // (cast/SubstrateRoad.cpp) holds the duration window only once the pair FIRED, so a
                    // refused or never-fired open is not held off for the buff's whole duration
                    // (review F4 on 733c20cc).
                    const float dur = subRoad == Actuation::SubstrateTry::Filed ? 3.0f : std::clamp(
                        ei ? static_cast<float>(ei->GetDuration()) * 0.9f : 3.0f, 3.0f, 300.0f);
                    g_logiCastUntil[castKey] = now + std::chrono::duration_cast<Clock::duration>(
                                                        std::chrono::duration<float>(dur));
                    const char* route =
                          subRoad == Actuation::SubstrateTry::Filed     ? "substrate-claim (animated)"
                        : op == Vocab::kActCastPlayer                   ? "player (immediate)"
                        : (op == Vocab::kActCastTarget && immediate && !casterPick) ? "ally/player (immediate)"
                        : immediate                                     ? "self (immediate)"
                                                                        : "foe (package)";
                    spdlog::info("[logistics] {:08X} OOC cast {:08X} ({}), refresh in {:.0f}s",
                                 id, sp->GetFormID(), route, dur);
                }
            }
            else if (op == Vocab::kActSneak) {
                // SNEAK (card G1, apmf/SneakClaims.cpp): hold the ch.3 stance claim while this rule stands. Never this
                // tick's action: the scan goes on to the rule below, exactly like a matched rule that found nothing.
                APMFBridge::ServiceSneakRule(a_follower, APMFBridge::SneakTable::Logistics);
                start = choice.rank + 1;
                continue;
            }
            else if (op == Vocab::kActWait) {
                EngageOnSight::NoteWaitRule(id, true);   // engage-on-sight sits BELOW the table
                return;   // Wait consumes the tick and suppresses below (#3.3) -- stops the scan.
            }
            else {
                // Unknown / non-logistics opcode: skip PAST it so a stray rule
                // cannot shadow the rest (does not fall through to a real action).
                spdlog::info("[logistics] {:08X} rule {} has non-logistics action '{}' -- skipped",
                             id, choice.rank, op);
                start = choice.rank + 1;
                continue;
            }

            // [L] glyph: a CONFIRMED arm's-reach pickup (LootNearby's own true
            // return, no travel excursion involved) -- exactly the acquisition
            // IsLooting's slot-only proxy could never see (#activity-glyph-fix).
            if (acted && IsLootOp(op)) MarkJustLooted(id, now);

            if (acted) break;                  // did something real -> done this tick
            start = choice.rank + 1;      // matched but no-op -> try the next rule
        }
        }   // end pass loop (no-dibs-first loot ordering)

        // IAUS LOOTING: a table with no need-loot row at all reaches the IAUS pass here, after every rule found nothing to do (a Wait rule
        // returned above, so a deliberate STOP still wins); otherwise it ran at its first loot row. Same LootNearby road (claims, dibs
        // tiers, theft gate unchanged).
        for (int p = 0; p < 2 && !acted && iausLoot; ++p)
            if (!iausDone[p] && runIausLoot(p == 0)) { acted = true; fired = -1; label = iausLabel; }

        // TOWN PHASE 2 R8 (marth: "regardless of gambits a follower will loot or buy whats needed for town errand smithing"): after every
        // gambit rule found nothing to do, a follower whose smithing want list still lacks materials takes them (ruling Q5: only the
        // forms on that list) -- a free-tier category with no gambit behind it. A Wait rule returned above, so a deliberate STOP wins.
        if (!acted && Errand::Smith::WantsMaterials(a_follower)) {
            acted = LootNearby(a_follower, Category::SmithMats, now);
            if (acted) { fired = -1; label = "loot smithing materials (want list)"; MarkJustLooted(id, now); }
        }

        if (acted) {
            g_idleCycles.erase(id);   // productive -> not idle
            spdlog::info("[logistics] {:08X} rule {} fired: {}", id, fired, label);
            // MUSEUM PRIORITY, review F1: stamp a heal that REALLY fired (the rule
            // that acted drinks a health potion, or casts a spell with a beneficial
            // Health effect), so the deposit yields to heals that happen, never to a
            // heal rule that only matches.
            if (fired >= 0 && static_cast<std::size_t>(fired) < a_state.logistics().size()) {
                const auto& g = a_state.logistics()[static_cast<std::size_t>(fired)];
                bool heal = g.actionOpcode == Vocab::kActDrinkHealthPotion;
                if (!heal && (g.actionOpcode == Vocab::kActCastSelf || g.actionOpcode == Vocab::kActCastTarget ||
                              g.actionOpcode == Vocab::kActCastPlayer)) {
                    if (auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(g.actionParamForm))
                        for (auto* eff : sp->effects) {
                            auto* mgef = eff ? eff->baseEffect : nullptr;
                            if (mgef && mgef->data.primaryAV == RE::ActorValue::kHealth && !mgef->IsDetrimental() &&
                                !mgef->IsHostile()) { heal = true; break; }
                        }
                }
                if (heal) g_healFiredAt[id] = now;
            }
        } else {
            // IDLE this tick. After a few idle ticks with no excursion running,
            // wipe the travel blocklist so previously-skipped bodies (the 340u/382u
            // arrow corpses, or ones that were unreachable before he moved) get a
            // fresh assessment -- bounded to once per kReassessCooldown so a
            // genuinely-unreachable body can't drive a re-attempt loop.
            if (!AnyTravelActive()) {
                const int ic = ++g_idleCycles[id];
                // GATED records are NOT lifted here (marth 2026-11-24: real events or the player moving through only; GateReadmitSweep).
                if (ic >= kIdleReassessCycles && !g_travelFailed.empty() &&
                    (g_lastBlocklistReassess.time_since_epoch().count() == 0 ||
                     now - g_lastBlocklistReassess >= kReassessCooldown)) {
                    // AGE-GATED wipe (RC#4 churn): the map is GLOBAL, so follower
                    // B's idle reassess used to erase a verdict follower A recorded
                    // 200 ms earlier (deck 12:25:09.988) -- A instantly re-picked
                    // the just-failed target and burned another whole trip on it.
                    // Only entries that have aged past kReassessMinAge are cleared;
                    // fresh verdicts ride out their own cooldown.
                    constexpr auto kReassessMinAge = std::chrono::seconds(10);
                    const size_t before = g_travelFailed.size();
                    std::erase_if(g_travelFailed, [&](const auto& kv) {
                        return now - kv.second >= kReassessMinAge;
                    });
                    const size_t n = before - g_travelFailed.size();
                    // NOTE: g_stallStrikes deliberately SURVIVES the reassess. Wiping
                    // it here defeated the 2-strike sticky entirely: a geometrically
                    // unreachable body (navmesh path ends short -- e.g. deck 0002CFBF
                    // navdist=148 < gate 300, dist frozen every walk) stalls once per
                    // excursion, but the reassess reset its strike to 0 before the 2nd
                    // could promote it, so it was re-picked forever and burned whole
                    // excursions. Strikes now accumulate across excursions; a body that
                    // proves reachable has its strike cleared on ARRIVAL (below), so a
                    // merely-transient block never falsely reaches sticky.
                    if (n > 0) {
                        // Commit only on a real wipe: an all-fresh map keeps the
                        // idle counter armed and retries once entries age, without
                        // burning the cooldown on a no-op.
                        g_lastBlocklistReassess = now;
                        g_idleCycles[id] = 0;
                        spdlog::info("[loot] {:08X} idle {} ticks -- cleared {} blocklisted "
                                     "bodies to reassess", id, ic, n);
                    }
                }
            }
            // Heartbeat so "serviced, nothing to do" is distinguishable from
            // "never ran" (#53) -- promoted from debug (never written at info
            // level) to a RATE-LIMITED info line, once per follower per ~30 s.
            static std::unordered_map<RE::FormID, Clock::time_point> s_nextIdleLog;
            auto& nxt = s_nextIdleLog[id];
            if (nxt.time_since_epoch().count() == 0 || now >= nxt) {
                nxt = now + std::chrono::seconds(30);
                spdlog::info("[logistics] {:08X} serviced -- nothing to loot/drink right now", id);
            }
            // ECONOMY PROBE (#21) -- DISABLED again 2026-07-31 after the MAIN-THREAD
            // run STILL crashed (crash-2026-07-31-15-49-45, vendor Ma'dran). That
            // is the decisive result: the vendor CTD is NOT a thread race. The pump
            // is proven live ("[mainthread] first drain ..."), the probe ran ON the
            // main thread, and it still null-derefed inside chest->GetInventory()
            // on the merchant's chest (RSI=Chest, a form cast -> null -> deref). The
            // chest is a persistent merchant container that no barter menu has
            // populated, so its InventoryChanges is not set up and native
            // GetInventory faults on it -- on ANY thread. GetContainer() passes (it
            // IS a real container); the fault is deeper.
            //
            // So the real barter cannot read merchant stock via native
            // TESObjectREFR::GetInventory on an unpopulated merchant chest. It needs
            // a safe merchant-read (Papyrus, which is what the game's own barter menu
            // uses; or force-initialising the chest's InventoryChanges first). The
            // main-thread pump (§0.37) is still correct + needed for the TRANSACTION
            // (mutations must run on main), just not sufficient for the READ.
            // See [[economy-vendor-detection-excludes-teammates]] + ENGINE_NOTES.
            // #21 econ scan. GATED behind bEconomy (off by default) AND po3 presence
            // (Fable RC#3): with the toggle off, nothing runs -- no dispatch, no
            // Papyrus, no log -- so a user who hasn't opted in (or lacks po3) never
            // touches the merchant path. Runs on the WORKER, not MainThread::Post
            // (Fable #1/#4): the reads (follower GetInventory / CountPotions /
            // g_travel) must share the thread with the loot/heal/loadout mutations in
            // this same task or they race InventoryChanges (the Actor.cpp:445 CTD
            // class). The merchant read + transaction run in Papyrus (VM), so nothing
            // here needs main; dispatch is worker->VM, like DispatchActivate.
            // #21 AUTO-LEARN carried spell tomes -- a mage-build follower studies any
            // castable tome it carries (bought OR handed over by the player), on the
            // WORKER. Independent of the economy master + the buy toggle (learning a
            // tome you own is always desirable); gated to CASTERS so warriors don't
            // eat tomes. One tome per tick (see LearnCarriedTomes).
            if (HasCastGambit(a_state))
                LearnCarriedTomes(a_follower);
            // #21 College tome-gate unlock: generalize the vanilla player-skill gate to
            // the party (flip the tier global to 0 once the player OR any follower
            // reaches the skill). Rate-limited GLOBALLY inside; part of the follower
            // tome-access feature, so gated on the tome-buy toggle (no new setting).
            if (Config::g_economy.load() && Config::g_economyBuyTomes.load())
                UnlockCollegeTomes();
            // #21 PART 2A: wear the best owned upgrade the follower isn't wearing yet
            // (bought / looted-as-valuable jewelry / player-handed), via the shared
            // safe equip path. Idempotent + one-per-tick, so it converges and never
            // thrashes; dolls mode (handled inside) is the manual-dress escape hatch.
            EquipBestOwnedGear(a_follower, a_state);
            // GEM RECONCILE (MEO v3). Decoupled from the ungem-then-sell event: each
            // idle management scan, re-socket a follower's OWN loose gems into his worn
            // gear's empty sockets so a gem extracted for a sale never stays loose.
            // CONSERVATION always runs; the effect-aware tier is gated on bMeoAwareGems.
            // Posts to the main thread inside; a full no-op when MEO < v3 (the loose
            // gem simply stays as it does today -- no regression).
            // POST-LOAD GATE (ClickUp 86e3t1gfv, diag 4a): the effect-aware tier reads the perk-vote
            // mirror (GemReconcilePrefsFor), which is EMPTY until its first main-thread tally lands --
            // reconciling on the empty answer swapped gems to the wrong direction and back ~10 s later
            // (Conjuration, then back). Wait for the stamp; VR has no pump, so it never waits.
            if (MEOBridge::GemReconcileSupported() &&
                (!Config::g_meoAwareGems.load() || !MainThread::IsInstalled() || StyleVotesReady(a_follower))) {
                const MEOBridge::GemReconcilePrefs prefs = GemReconcilePrefsFor(a_follower, a_state);   // Gear.cpp (F3 perk direction)
                MEOBridge::RequestGemReconcile(a_follower, Config::g_meoAwareGems.load(), prefs);
            }
            GemRules::PumpProbes(a_follower);   // looted-gear gem probes: keep or put back once the strip landed
            // OFF-CLASS STORAGE (feat/offclass-storage, ClickUp 86e3t212u): learn a storage chest from the cell he stands in, move
            // the pieces the sale path held to it, and bring a stored piece back on a class change or when it beats what he
            // carries -- from anywhere, no trip (marth 2026-11-12). Own cadence inside; out of combat; a no-op with bOffClassStorage 0.
            Storage::Tick(a_follower, a_state, now);
            // TOWN ERRANDS (Harbinger ABI >= 24): the planner owns the economy; the instant proximity trade runs
            // ONLY when errands are off or Harbinger is absent / too old (TryStart returns false then).
            // bProximityTrading (INI-only, default OFF) gates ONLY the instant proximity trade below; the errand planner (TryStart) is unchanged.
            if (Config::g_economy.load() && Po3Present() && !Errand::TryStart(a_follower, a_state, now) && Config::g_proximityTrading.load())
                EconomyProbe(a_follower, a_state, now);
        }
    }

}
