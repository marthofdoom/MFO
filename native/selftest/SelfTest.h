#pragma once
#include "PCH.h"

// THE DEV-BUILD SELF-TEST GAMBIT (ClickUp 1dfcuabcqr7, marth 2026-11-09). Docs/SELFTEST.md.
//
// "for dev builds just have a gambit that runs the tests and once a test is complete its not run by
// that gambit so on dev builds i just leave the gambit on and it tests each test when its possible"
//
// The ONLY header another subsystem may include from native/selftest/. Everything is compiled in
// ONLY when CMake's MFO_DEV_SELFTEST option is ON (it defines MFO_DEV_SELFTEST). In a release build
// the selftest .cpp files are not compiled at all and every entry below is an empty inline, so a
// release DLL carries no opcode, no string and no state of this mechanism.
//
// Wiring (each is one call / one entry, all named in MAP.md "selftest/"):
//   Scheduler::Tick           -> SelfTest::Tick()        (the AddTask worker, every pump tick)
//   Serialization SaveCallback -> SelfTest::CoSave()      (writes 'MFST', dev builds only)
//   Serialization LoadCallback -> SelfTest::CoLoad()      (dev builds only; a release build skips the
//                                                          record as an unknown type)
//   ResetAllState / LoadCallback top -> SelfTest::ClearAll()

#include <optional>

namespace MFO::SelfTest {

#ifdef MFO_DEV_SELFTEST

    // Worker (Scheduler::Tick, after Taunt::Tick, before the empty-party return): advances every
    // follower's running test, starts the next pending test whose preconditions hold, posts fixture
    // adds / removals to the main thread, logs the pending list after a load and after each completion.
    void Tick();

    // SaveCallback (main thread, pump paused): the 'MFST' record (completed results + fixture ledger).
    void CoSave(SKSE::SerializationInterface* a_intfc);
    // LoadCallback: read 'MFST' (a_version already checked <= kSelfTestVersion by the caller). Loaded
    // fixture ledger entries are ORPHANS (no run owns them after a load): the first Tick removes them.
    void CoLoad(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version);

    // ResetAllState (after StopPump + MainThread::Clear) and the top of LoadCallback: forget every run,
    // result and ledger entry. NO engine call: the world is being replaced, and the save being loaded
    // carries its own ledger.
    void ClearAll();

    // SaveCallback (main thread, pump paused), FLWR writer: rows a RUNNING self-test inserted into a follower's tables are skipped
    // so a save made mid-run never carries them (Docs/SELFTEST.md "Mid-run saves"). Leaf-locked reads.
    bool HasRunRows(RE::FormID a_follower);
    bool IsRunRow(RE::FormID a_follower, std::uint32_t a_uid);

    // magicka.direct (TestsMagickaDirect.cpp): the follower whose direct road deducts no magicka by hand for a trial; 0 = nobody.
    // Read by CostParity::Cost.
    inline std::atomic<RE::FormID> g_devNoDeduct{ 0 };
    // magicka.direct: the CASTER whose heal streams are not ended (nor refused) at a full recipient, for a held trial; 0 = nobody.
    // Read by cast/Actuation_internal.h HealStreamDone.
    inline std::atomic<RE::FormID> g_devHoldFull{ 0 };

    // EXCLUSIVE MODE (marth 2026-12-07: "When tests are running only test actions run"). True while a run that inserted temp
    // rows is active on this follower (exactly: the run-row registry holds a row for him). While it is true every autonomous action
    // source must do nothing for him except the test's own temp rows: IAUS off (CombatScan), his own gambit rows skipped
    // (Evaluator::Evaluate, the cast-control gambit list), the logistics service (loot / errands / potions / equip / storage) off,
    // engage-on-sight off. THE ONE READER: a new gated source calls this and, when it suppresses, NoteGated. Any thread (a leaf
    // lock, no engine call). Every call site is inside #ifdef MFO_DEV_SELFTEST: a release build has no symbol and no read.
    bool ExclusiveActive(RE::FormID a_follower);
    // A source was suppressed for an exclusive follower: logs one line per (follower, source) per exclusive episode. Any thread.
    void NoteGated(RE::FormID a_follower, const char* a_source);
    // One info line per (follower, key) per exclusive episode, for a fact that is NOT a suppression (same registry as NoteGated). Any thread.
    void NoteOnce(RE::FormID a_follower, const char* a_key, const char* a_message);
    // A copy of the run-row uids registered for him (empty when none): a hot loop takes it ONCE and tests rows locally instead of a lock per row.
    std::vector<std::uint32_t> RunRowUids(RE::FormID a_follower);
    // Is this ref a foe a run spawned (g_spawnRef)? EngageOnSight lets an exclusive follower (re)engage the test's own foe: that IS a test action. Any thread.
    bool IsRunSpawn(RE::FormID a_ref);

    // MOVEMENT RUN TESTS (selftest/TestsRuns.cpp, run.*). The IAUS stays gated under exclusive mode EXCEPT for a follower under one of these:
    // then it is served with only the families in this mask (bit = static_cast<int>(Iaus::Family); 0 = not under such a test).
    // Read by CombatScan.cpp (serve the IAUS) and IausSource::Next (skip the other families), inside #ifdef MFO_DEV_SELFTEST. Any thread.
    std::uint64_t IausFamilyMask(RE::FormID a_follower);
    // A [Debug] road a run test opened for the follower under test ALONE (the INI switch is never written, so nothing is left to restore
    // and no other follower sees it): Concealment::RoadOpen, the Candidates gather's bash / ground roads,
    // apmf/Disengage.cpp's run-order road (bIausRunOrderRoad). Any thread.
    enum class DevRoad : std::uint8_t { Hide, Ground, Bash, RunOrder };
    bool DevRoadOpen(RE::FormID a_follower, DevRoad a_road);
    // What a production movement road did for a follower a run test watches (nothing is kept for anybody else). a_road: "hide", "flee",
    // "back-off", "step", "ground", "bash", or "drive" (apmf/Disengage.cpp, whose caller knows the kind). a_flag: Ended = it was a
    // failure; Pick = no point (a_handle: kPick*, 0 = it really searched); BashOutcome = it did not start. a_handle: the ch.7 deny (0 = none); for BashOutcome, Harbinger's why code.
    // a_point: Started of a run with a point = that point (the owner's near rule, MeasureStats.h RoughlyThere). Any thread (a leaf lock, no engine call).
    inline constexpr std::uint32_t kPickAborted = 1;       // Pick: dropped before it could search (no loaded foe, he is gone)
    inline constexpr std::uint32_t kPickNothingRead = 2;   // Pick: the navmesh read gave no points at all
    enum class RunEv : std::uint8_t { Offered, Fired, Refused, Pick, Started, Arrived, Ended, DenyFiled, DenyReleased, BashOutcome };
    void RunNote(RE::FormID a_follower, RunEv a_ev, const char* a_road, std::string_view a_text = {}, bool a_flag = false, std::uint32_t a_handle = 0,
                 const RE::NiPoint3* a_point = nullptr);

    // A ch.17 test (selftest/TestsEquip.cpp) is declaring for this follower itself: RefreshEquipDeclaration sends nothing for him
    // and forgets what it last sent, so its first rebuild afterwards sends everything again. Any thread (a leaf lock).
    bool DeclarationHeld(RE::FormID a_follower);

    // DEV RANK OVERRIDE (rapport.bias_abilities): the rank RapportBias::Tick uses for this follower INSTEAD of his stored rank, so the check
    // never writes FollowerState::rank (it is serialized and drives slot clamps / OnRankUp). Set per stage by the test, erased by its teardown
    // and by ClearAll. Worker thread (leaf lock). The one reader is RapportBias.cpp, inside #ifdef MFO_DEV_SELFTEST.
    std::optional<std::uint8_t> RapportRankOverride(RE::FormID a_follower);
    void SetRapportRankOverride(RE::FormID a_follower, std::uint8_t a_rank);
    void ClearRapportRankOverride(RE::FormID a_follower);

    // DEV IAUS SWITCH OVERRIDE (iaus.follower_toggle): the per-follower IAUS combat switch the combat scan (CombatScan.cpp, one #ifdef read) uses INSTEAD of
    // FollowerState::iausCombat (FLWR bit 3, co-saved), so the check never writes the player's setting. Set/erased by the test, erased by its teardown and
    // by ClearAll. Worker thread (leaf lock). LootNeed.cpp keeps reading the real field.
    std::optional<bool> IausCombatOverride(RE::FormID a_follower);
    void SetIausCombatOverride(RE::FormID a_follower, bool a_on);
    void ClearIausCombatOverride(RE::FormID a_follower);

#else

    inline void Tick() {}
    inline void CoSave(SKSE::SerializationInterface*) {}
    inline void ClearAll() {}

#endif

}
