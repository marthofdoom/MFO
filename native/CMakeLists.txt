# MFO native plugin — structure copied from MEO/MAO, which copied it from the
# SkyrimDev/HelloWorld-using-CommonLibSSE-NG template. Doctrine: adapt working
# sources, never write a build system from memory.
#
# imgui carries the dx11-binding feature for the in-game Field Kit. The win32
# platform backend is NOT taken from vcpkg: imgui_impl_win32.cpp is vendored
# here (upstream v1.92.8, byte-exact — must match the vcpkg-pinned imgui) and
# compiled into this target with IMGUI_IMPL_WIN32_DISABLE_GAMEPAD, so the
# backend's own XInput poll is compiled OUT. The input hook in Board.cpp is the
# single gamepad source; the XInput poll went deaf on Steam Input kb<->pad mode
# flips and its per-frame HasGamepad rewrite killed gamepad nav (v1.0.59).
# Re-adding vcpkg's win32-binding feature would duplicate every
# ImGui_ImplWin32_* symbol at link — the loud failure is intentional.
# The gambit VOCABULARY is still codegen'd into a header (no parser for
# that) — but the load-order ITEM CATALOG (mfo_items.json, produced by the
# MFO.Synthesis patcher) is read at runtime, so nlohmann_json now ships, exactly
# as it does in MAO for mao_tiers.json. Categorizing items from real records
# beats guessing their type at runtime (Requiem-proof).
cmake_minimum_required(VERSION 3.21)

project(MFO VERSION 2.11.10 LANGUAGES CXX)

find_package(CommonLibSSE CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

add_commonlibsse_plugin(${PROJECT_NAME} SOURCES
    plugin.cpp
    Serialization.cpp
    Forms.cpp
    Config.cpp
    Followers.cpp
    cast/CostParity.cpp
    FollowerCatchUp.cpp
    Rapport.cpp
    RapportBias.cpp
    Diagnostics.cpp
    CrimeProbe.cpp
    Board.cpp
    Board_Progression.cpp
    Board_Click.cpp
    Board_Iaus.cpp
    Board_Classes.cpp
    Board_FieldKit.cpp
    i18n/Strings.cpp
    Probe.cpp
    TauntProbe.cpp
    StealthProbe.cpp
    Taunt.cpp
    PrecisionBridge.cpp
    ProgProbe.cpp
    Progression.cpp
    progression/Allocator.cpp
    progression/SkillScale.cpp
    progression/PerkGate.cpp
    progression/BoardViews.cpp
    progression/Poll.cpp
    progression/Inherit.cpp
    progression/Harness.cpp
    progression/Verbs.cpp
    progression/Hms.cpp
    progression/Manifest.cpp
    progression/VanillaSmithing.cpp
    Evaluator.cpp
    SelfStatus.cpp
    cast/Fire.cpp
    cast/Roads.cpp
    cast/CastOn.cpp
    cast/Equip.cpp
    cast/EquipSilver.cpp
    cast/EquipWeigh.cpp
    cast/Direct.cpp
    cast/ProxySave.cpp
    cast/DirectSelf.cpp
    cast/DirectTarget.cpp
    cast/CanAct.cpp
    cast/HealObs.cpp
    cast/Summon.cpp
    cast/BuffRoad.cpp
    cast/SpellSupport.cpp
    cast/Archetype.cpp
    cast/WillWork.cpp
    cast/NoEffect.cpp
    cast/Corpse.cpp
    cast/SummonProbe.cpp
    cast/Auto.cpp
    cast/Hands.cpp
    cast/HealRoad.cpp
    cast/Unanimated.cpp
    cast/PartyGap.cpp
    cast/SubstrateRoad.cpp
    Scheduler.cpp
    scheduler/CombatScan.cpp
    scheduler/IausSource.cpp
    scheduler/ExploitRow.cpp
    Cooldowns.cpp
    iaus/Curves.cpp
    iaus/Catalogue.cpp
    iaus/ClassCurves.cpp
    iaus/TuningFile.cpp
    iaus/Score.cpp
    iaus/Decide.cpp
    iaus/Explain.cpp
    iaus/Engine.cpp
    iaus/Generate.cpp
    iaus/SpellBook.cpp
    iaus/AreaActors.cpp
    iaus/EffectMirror.cpp
    iaus/PerkEffects.cpp
    iaus/Candidates.cpp
    iaus/Fills.cpp
    iaus/SwingSeq.cpp
    probes/Probes.cpp
    probes/Traversal.cpp
    probes/RayCost.cpp
    probes/PointWatch.cpp
    iaus/Hide.cpp
    iaus/EnvQuery.cpp
    iaus/PathSearch.cpp
    iaus/EnvTrust.cpp
    iaus/Spots.cpp
    iaus/MovePass.cpp
    iaus/SpellWorth.cpp
    EngageOnSight.cpp
    logistics/Upkeep.cpp
    logistics/PotionFx.cpp
    logistics/LootNeed.cpp
    logistics/Sinks.cpp
    logistics/TheftGate.cpp
    logistics/InvSnapshot.cpp
    logistics/Steal.cpp
    logistics/Service.cpp
    logistics/Cast.cpp
    logistics/ClassResolve.cpp
    logistics/Economy.cpp
    logistics/Pricing.cpp
    logistics/Errand.cpp
    logistics/ErrandSim.cpp
    logistics/ErrandTrip.cpp
    logistics/TownPlan.cpp
    logistics/ErrandPlace.cpp
    logistics/ErrandShops.cpp
    logistics/ErrandSmith.cpp
    logistics/ErrandRest.cpp
    logistics/ErrandReopen.cpp
    logistics/ErrandVendors.cpp
    logistics/GemRules.cpp
    logistics/EquipAuthority.cpp
    logistics/LootTake.cpp
    logistics/Gear.cpp
    logistics/LootScan.cpp
    logistics/LootReach.cpp
    logistics/LootEquipment.cpp
    logistics/TeleportCompat.cpp
    logistics/Lotd.cpp
    logistics/PlayerGiven.cpp
    logistics/Storage.cpp
    logistics/SwapUp.cpp
    logistics/Silver.cpp
    logistics/Lockpick.cpp
    logistics/StuckAtOrigin.cpp
    logistics/PickupSound.cpp
    logistics/TradePerks.cpp
    classes/Auras.cpp
    classes/Carriers.cpp
    classes/ClassTable.cpp
    classes/Classes.cpp
    classes/Defaults.cpp
    classes/Mastery.cpp
    classes/Package.cpp
    classes/Presence.cpp
    classes/State.cpp
    classes/StealthEntry.cpp
    classes/Xp.cpp
    Loadout.cpp
    Papyrus.cpp
    TradeBridge.cpp
    Targeting.cpp
    MainThread.cpp
    EngineOps.cpp
    Packages.cpp
    Gait.cpp
    CasterConsent.cpp
    CastBounds.cpp
    ComposedCast.cpp
    CombatStyle.cpp
    Sightline.cpp
    Concealment.cpp
    NavWalk.cpp
    ItemCatalog.cpp
    MEOBridge.cpp
    apmf/Bridge.cpp
    apmf/CastClaims.cpp
    apmf/Equip.cpp
    apmf/Excursion.cpp
    apmf/CombatEntry.cpp
    apmf/ReentryDeny.cpp
    apmf/PursuitLeash.cpp
    apmf/AimClaims.cpp
    apmf/AversionClaims.cpp
    apmf/AttackMix.cpp
    apmf/CombatApproach.cpp
    apmf/OffenseApproach.cpp
    apmf/SpellAllowList.cpp
    apmf/CastGuard.cpp
    apmf/EquipPreference.cpp
    apmf/Deposit.cpp
    apmf/ErrandClaims.cpp
    apmf/Place.cpp
    apmf/RangeApproach.cpp
    apmf/CombatMove.cpp
    apmf/BlockClaims.cpp
    apmf/StyleClaims.cpp
    apmf/GroundApproach.cpp
    apmf/MoveOrder.cpp
    apmf/MoveClaim.cpp
    apmf/Disengage.cpp
    apmf/ErrandWork.cpp
    apmf/TauntClaims.cpp
    apmf/SneakClaims.cpp
    apmf/HideClaims.cpp
    apmf/Los.cpp
    apmf/Substrate.cpp
    imgui_impl_win32.cpp
)

# DEV-BUILD SELF-TEST GAMBIT (ClickUp 1dfcuabcqr7, Docs/SELFTEST.md). OFF for every release. ON compiles
# native/selftest/ in and defines MFO_DEV_SELFTEST, which exposes the "DEV: run self-tests" action and the
# 'MFST' co-save record. With it OFF those sources are not compiled and every SelfTest:: call is an empty
# inline, so a release DLL holds no opcode, string or state of the mechanism. CI builds it as its own job
# (.github/workflows/native.yml `build-dev`, artifact MFO-dll-DEV-SELFTEST).
option(MFO_DEV_SELFTEST "Dev builds only: compile the self-test gambit runner (native/selftest). Never ship it." OFF)
if(MFO_DEV_SELFTEST)
    target_sources(${PROJECT_NAME} PRIVATE
        selftest/Runner.cpp
        selftest/Fixtures.cpp
        selftest/Record.cpp
        selftest/Tests.cpp
        selftest/TestsDrive.cpp
        selftest/TestsT2.cpp
        selftest/TestsBuffPotion.cpp
        selftest/TestsPerkEffects.cpp
        selftest/TestsStorage.cpp
        selftest/TestsSummon.cpp
        selftest/TestsTown.cpp
        selftest/TestsCarrier.cpp
        selftest/TestsChecks.cpp
        selftest/TestsSweep.cpp
        selftest/Intruder.cpp
        selftest/Measure.cpp
        selftest/MeasureRays.cpp
        selftest/TestsLight.cpp
        selftest/TestsArea.cpp
        selftest/TestsArmSearch.cpp
        selftest/Repeat.cpp
        selftest/StrictKit.cpp
        selftest/TestsStrict.cpp
        selftest/TestsStrictOrders.cpp
        selftest/TestsRuns.cpp
        selftest/TestsEquip.cpp
        selftest/TestsFoeWatch.cpp
        selftest/FoeWatch.cpp
        selftest/TestsFoeProbe.cpp
        selftest/FoeProbe.cpp
        selftest/TestsMagickaDirect.cpp
        selftest/TestsExploit.cpp
        selftest/Setup.cpp
        apmf/DevCarrier.cpp
        apmf/DevHold.cpp
        apmf/DevFoe.cpp
    )
    # The commit the [residue] lines name. Read at configure time; "unknown" outside a git checkout.
    execute_process(COMMAND git rev-parse --short=12 HEAD WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                    OUTPUT_VARIABLE MFO_BUILD_SHA OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(NOT MFO_BUILD_SHA)
        set(MFO_BUILD_SHA "unknown")
    endif()
    target_compile_definitions(${PROJECT_NAME} PRIVATE MFO_DEV_SELFTEST=1)
    set_source_files_properties(selftest/StrictKit.cpp selftest/MeasureRays.cpp PROPERTIES COMPILE_DEFINITIONS "MFO_BUILD_SHA=\"${MFO_BUILD_SHA}\"")   # those two only: a new commit rebuilds two TUs
    message(STATUS "MFO: DEV SELF-TEST BUILD (MFO_DEV_SELFTEST=ON) -- not a release DLL")
endif()

# Windows VERSIONINFO resource (product metadata; an unsigned DLL with none scores
# badly with heuristic AV models). Generated from native/version.rc.in using the
# project() VERSION, so a version bump needs no edit to the template.
if(WIN32 AND MSVC)
    configure_file(${CMAKE_CURRENT_SOURCE_DIR}/version.rc.in
                   ${CMAKE_CURRENT_BINARY_DIR}/version.rc @ONLY)
    target_sources(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/version.rc)
endif()

target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
target_precompile_headers(${PROJECT_NAME} PRIVATE PCH.h)
# The vendored backend TU compiles standalone, exactly as vcpkg compiled it:
# no PCH (it must not inherit CommonLibSSE's headers/macros). The gamepad
# define only touches guarded regions of imgui_impl_win32.cpp, so applying it
# target-wide is safe and keeps the TU's build identical to a per-file define.
# /w: third-party code compiled under OUR flag set for the first time -- no
# warning may become an error we'd have to patch upstream code for.
set_source_files_properties(imgui_impl_win32.cpp PROPERTIES
    SKIP_PRECOMPILE_HEADERS ON
    COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:MSVC>:/w>")
target_compile_definitions(${PROJECT_NAME} PRIVATE IMGUI_IMPL_WIN32_DISABLE_GAMEPAD)

# Emit a PDB even in Release so a field crash symbolizes to a source line. /Zi
# adds debug info; /DEBUG writes the .pdb; /OPT:REF,ICF undo the size cost the
# linker would otherwise skip once /DEBUG is on. The CI already uploads MFO.pdb
# beside the DLL -- it was just never being generated.
target_compile_options(${PROJECT_NAME} PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/Zi>)
target_link_options(${PROJECT_NAME} PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/DEBUG /OPT:REF /OPT:ICF>)
target_link_libraries(${PROJECT_NAME} PRIVATE imgui::imgui d3d11 nlohmann_json::nlohmann_json)
target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
