#include "PCH.h"
#include "State.h"
#include "Serialization.h"
#include "Forms.h"
#include "Config.h"
#include "Followers.h"
#include "cast/CostParity.h"
#include "iaus/Fills.h"
#include "iaus/PerkEffects.h"
#include "cast/Actuation.h"
#include "Rapport.h"
#include "Diagnostics.h"
#include "Board.h"
#include "i18n/Strings.h"
#include "ItemCatalog.h"
#include "Probe.h"
#include "ProgProbe.h"
#include "Progression.h"
#include "progression/ProgAllocator.h"
#include "classes/Classes.h"
#include "Vocabulary.h"
#include "Loadout.h"
#include "Runtime.h"
#include "Targeting.h"
#include "CasterConsent.h"
#include "CombatStyle.h"
#include "Packages.h"
#include "logistics/Logistics.h"
#include "logistics/GemRules.h"
#include "logistics/Lotd.h"   // LOTD awareness: detection, sinks, post-load snapshot (feat/mfo-lotd)
#include "logistics/PlayerGiven.h"   // the player-given / player-put-on record (batch L)
#include "Gait.h"
#include "MEOBridge.h"
#include "apmf/APMFBridge.h"
#include "MainThread.h"
#include "TradeBridge.h"

// MFO — marth's Follower Overhaul.
// Scope as of M3 (DESIGN.md §10, ROADMAP.md): the DLL loads, resolves its
// forms, grants the Field Orders power, detects followers, accrues Rapport,
// and round-trips all of it through the co-save.
//
// Hooks: THREE, all for the Field Kit overlay (Board.cpp) -- D3DInit,
// DXGIPresent, InputDispatch. No GAMEPLAY hooks; Tier A actuation needs none
// (ARCHITECTURE.md §5). Event sinks: death + combat (Rapport), spell-cast
// (the Field Kit opener).
//
// Read before editing: Docs/INVARIANTS.md, Docs/ARCHITECTURE.md.

namespace {

    // Log to the GAME-ROOT-RELATIVE path, not SKSE::log::log_directory().
    //
    // Why: under MO2 + USVFS, a game-root-relative write is redirected into
    // the profile's Overwrite folder, which is where every other SKSE plugin's
    // log in this setup actually lands (ActorLimitFix.log, BugFixesSSE.log,
    // ScrambledBugs.log, ...). log_directory() resolves instead to the Proton
    // prefix's My Games\...\SKSE\ — a different filesystem entirely, which on
    // this machine is a umu prefix (~/Games/umu/489830/...) that holds only
    // skse64's own logs. A log nobody can find alongside the others is a log
    // that does not get read.
    //
    // MRO documents the same trick. Fall back to log_directory() if the
    // redirect target is not writable (e.g. running outside MO2).
    // LOG ROTATION (2026-09-21): the previous session's MFO.log becomes
    // MFO.log.1 BEFORE the sink truncates the live file (now five
    // generations, see below). The case this exists for is a session that
    // ended in a freeze or a hard crash, followed by a relaunch to check -- the
    // relaunch used to truncate the only evidence (the 2026-09-21 freeze
    // session was lost exactly that way). Same path resolution as the sink:
    // rotate wherever the sink is about to open. std::filesystem::rename
    // replaces an existing target on Windows (MoveFileEx REPLACE_EXISTING),
    // and under MO2/USVFS the rename is redirected like the write is.
    // FIVE GENERATIONS (2026-09-28): MFO.log -> .1 -> .2 -> .3 -> .4 -> .5, the
    // oldest dropped. One generation lost a Deck crash session's log.
    // Shift oldest first (.4 -> .5 replaces .5, then .3 -> .4, ...), then the
    // live file -> .1. A failed step is recorded and skipped, never fatal: the
    // sink still opens either way.
    // `live` is 1 rotated, 0 nothing to rotate, -1 the live rename failed.
    // Failures are reported after the logger is up, so no line is lost.
    constexpr int kLogGenerations = 5;
    struct LogRotation {
        int                      live = 0;
        std::vector<std::string> failed;
    };
    LogRotation RotateLog(const std::filesystem::path& a_live) {
        LogRotation r;
        std::error_code ec;
        auto gen = [&](int n) {
            std::filesystem::path p = a_live;
            p += "." + std::to_string(n);
            return p;
        };
        for (int n = kLogGenerations - 1; n >= 1; --n) {
            const auto from = gen(n);
            ec.clear();
            if (!std::filesystem::exists(from, ec) || ec) continue;
            std::filesystem::rename(from, gen(n + 1), ec);
            if (ec) r.failed.push_back(from.filename().string() + ": " + ec.message());
        }
        ec.clear();
        if (!std::filesystem::exists(a_live, ec) || ec) return r;
        std::filesystem::rename(a_live, gen(1), ec);
        r.live = ec ? -1 : 1;
        return r;
    }

    void SetupLog() {
        std::shared_ptr<spdlog::sinks::basic_file_sink_mt> sink;
        LogRotation           rotated;
        std::filesystem::path logPath;

        try {
            logPath = "Data/SKSE/Plugins/MFO.log";
            rotated = RotateLog(logPath);
            sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logPath.string(), true);
        } catch (const spdlog::spdlog_ex&) {
            if (auto dir = SKSE::log::log_directory()) {
                try {
                    logPath = *dir / "MFO.log";
                    rotated = RotateLog(logPath);
                    sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logPath.string(), true);
                } catch (const spdlog::spdlog_ex&) {
                    return;   // no log is survivable; a crash here is not
                }
            } else {
                return;
            }
        }

        auto log = std::make_shared<spdlog::logger>("global", std::move(sink));
        log->set_level(spdlog::level::info);
        // FLUSH POLICY (2026-09-21): flush on EVERY line again (flush_on(info)).
        // The previous policy -- buffered writes, a 1 s background flusher, only
        // warn+ flushed at once -- was chosen for disk-write efficiency (marth:
        // per-line fflush in a combat/loot burst = many small writes and micro-
        // stalls). It cost the 2026-09-21 21:57:58 death its last second: the
        // process ended without an SEH crash report, so no handler ran, the
        // flusher never got its next turn, and the tail that would have named
        // the dying thread was still in the FILE* buffer. The [fatal] hook
        // (Diagnostics.cpp) closes that hole for SEH crashes, but a fast-fail
        // abort, a hang followed by a kill, or an OS-level teardown never
        // reaches any handler -- only a per-line flush survives those.
        // Cost, by reasoning: one WriteFile per line. MFO logs ~10-20 lines/s in
        // a fight (worker + main + combat thread together); a WriteFile on an
        // already-open file is ~20-50 us on the deck (Proton; USVFS redirects
        // the CreateFile, the handle then writes natively). That is ~0.5-1 ms
        // per second, spread across threads -- below the noise of one AddTask
        // tick. The one burst that lands on a single frame is DumpReport (Field
        // Orders cast, ~150 lines on main) at ~5-8 ms once, on an explicit
        // debug action. Accepted. If the deck ever shows hitching that tracks
        // the log rate, the fallback is `flush_on(warn)` + `flush_every(250ms)`
        // (a 250 ms exposure instead of none), one line each.
        // Stays SYNCHRONOUS on purpose: an async queue would be lost with the
        // process on a hard crash, defeating the [bc] crash-pin method. With a
        // per-line flush the background flusher thread is redundant, so it is
        // not started.
        log->flush_on(spdlog::level::info);
        spdlog::set_default_logger(std::move(log));
        spdlog::set_pattern("[%H:%M:%S.%e] [%l] %v");

        for (const auto& f : rotated.failed)
            spdlog::warn("[startup] could not shift an older MFO.log generation ({}) -- skipped", f);
        if (rotated.live > 0)
            spdlog::info("[startup] rotated the previous MFO.log to MFO.log.1, keeping {} generations ({})",
                         kLogGenerations, logPath.string());
        else if (rotated.live < 0)
            spdlog::warn("[startup] could not rotate the previous MFO.log to MFO.log.1 ({}) -- it was truncated",
                         logPath.string());
    }

    // Test seam, now `bSeedTestData` in MFO.ini and DEFAULT OFF.
    //
    // NOTHING MFO HOLDS REACHES A SAVE UNLESS YOU SAVE. The co-save callbacks
    // only fire on save/load, so with this off and no saving, MFO is purely
    // observational -- it reads state and draws it, and leaves nothing behind.
    void SeedTestData() {
        if (!MFO::Config::g_seedTestData.load()) return;

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return;

        // Deliberately keyed on the player so P0 needs no follower present.
        // Two rules, one with a form param and one without, so the load path
        // exercises both ResolveFormID branches.
        auto& st = MFO::g_followers[player->GetFormID()];
        if (!st.combat().empty() || !st.logistics().empty()) return;   // seeded or loaded

        st.rank = 1;
        st.rapport = 0;

        // Combat table: one rule with no form param, one with, so the load
        // path exercises both ResolveFormID branches.
        MFO::Gambit g1{};
        g1.conditionOpcode = MFO::Vocab::kCondSelfHpBelow;
        g1.conditionParam  = 0.5f;
        g1.actionOpcode    = "act.wait";
        st.combat().push_back(g1);

        MFO::Gambit g2{};
        g2.conditionOpcode = "cond.always";
        g2.actionOpcode    = MFO::Vocab::kActCastSelf;
        g2.actionParamForm = 0x00012FCC;   // Healing (Skyrim.esm). NOT 0x12FCD -- that is FLAMES.
        st.combat().push_back(g2);

        // Logistics table (DESIGN.md 4.8) -- proves both tables round-trip
        // independently, which is the point of P0.
        MFO::Gambit g3{};
        g3.conditionOpcode = MFO::Vocab::kCondSelfLowHealthPotion;
        g3.conditionParam  = 3.0f;   // "fewer than 3 health potions"
        g3.actionOpcode    = MFO::Vocab::kActLootPotions;
        st.logistics().push_back(g3);

        spdlog::info("[p0] seeded {} combat + {} logistics gambit(s) on {:08X}",
                     st.combat().size(), st.logistics().size(), player->GetFormID());
    }

    // M5 test seam: a default combat table, so the evaluator is testable
    // before the board exists (M7). `bSeedEvaluatorRules`, default OFF.
    //
    //   rule 0:  Self HP < 40%  ->  Cast Healing on self
    //   rule 1:  Always         ->  Wait
    //
    // Rule 1 matters: it proves first-match-wins by CONSUMING the tick, so a
    // healthy follower demonstrably reaches rule 1 and stops rather than
    // falling out of the scan.
    void SeedEvaluatorRules() {
        if (!MFO::Config::g_seedEvaluatorRules.load()) return;

        int seeded = 0;
        for (const auto& h : MFO::Followers::g_active) {
            auto* a = h.get().get();
            if (!a) continue;
            auto* rec = MFO::Followers::TryEnsureRecord(a->GetFormID());
            if (!rec) continue;

            // ALWAYS RESEED WHEN THE FLAG IS ON.
            //
            // This used to try to be clever -- keep existing rules unless every
            // cast rule named an unknown spell -- and the cleverness kept
            // fighting the test it exists to serve: a stale Healing rule
            // survived in the co-save and blocked a session, and adding the
            // attack rule would have made a record reseed on every single load.
            //
            // The flag IS the guard. It defaults off and never runs in normal
            // play, so "authored rules are safe" is enforced by not turning it
            // on, not by a heuristic that has to guess which rules were mine.
            if (!rec->combat().empty()) {
                spdlog::info("[eval] {:08X} {} -- replacing {} existing rule(s) (bSeedEvaluatorRules)",
                             a->GetFormID(), a->GetName(), rec->combat().size());
                rec->combat().clear();
            }
            // Clear LOGISTICS too. It was appended unconditionally below, so
            // every load with the flag on used to DUPLICATE the four defaults
            // (4, then 8, then 12 ...). Reseed means replace, both tables.
            rec->logistics().clear();

            // SEED A SPELL THEY ACTUALLY KNOW.
            //
            // The first seed hardcoded Healing (0x12FCC), and the field proved
            // why that is useless: Cosnach is a Markarth brawler who neither
            // knows it nor could afford it (29 magicka against a cost of 78).
            // The competence gate correctly refused every tick -- and the
            // animation test it was blocking never got to run. A rule the
            // follower CANNOT run is a fine thing to test once; it is a
            // terrible default.
            //
            // So: pick the cheapest spell from their OWN list. That also makes
            // the seed honest about §5.3 -- what a follower can do is a property
            // of the follower, not of MFO's hardcoded FormID.
            RE::SpellItem* chosen = nullptr;
            float bestCost = std::numeric_limits<float>::max();

            class Cheapest : public RE::Actor::ForEachSpellVisitor {
            public:
                Cheapest(RE::Actor* a_actor, RE::SpellItem*& a_out, float& a_best)
                    : actor(a_actor), out(a_out), best(a_best) {}
                RE::BSContainer::ForEachResult Visit(RE::SpellItem* a_spell) override {
                    if (!a_spell) return RE::BSContainer::ForEachResult::kContinue;
                    if (!MFO::Vocab::IsCastableSpell(a_spell))
                        return RE::BSContainer::ForEachResult::kContinue;
                    const float cost = MFO::CostParity::Price(actor, a_spell);
                    if (cost < best) { best = cost; out = a_spell; }
                    return RE::BSContainer::ForEachResult::kContinue;
                }
                RE::Actor* actor; RE::SpellItem*& out; float& best;
            } visitor(a, chosen, bestCost);
            a->VisitSpells(visitor);

            if (!chosen) {
                spdlog::info("[eval] {:08X} {} knows no castable spell -- seeding Wait only",
                             a->GetFormID(), a->GetName());
            } else {
                MFO::Gambit heal{};
                heal.conditionOpcode = MFO::Vocab::kCondSelfHpBelow;
                heal.conditionParam  = 0.60f;   // generous: this is a test seam
                heal.actionOpcode    = MFO::Vocab::kActCastSelf;
                heal.actionParamForm = chosen->GetFormID();
                rec->combat().push_back(heal);
                spdlog::info("[eval] {:08X} {} -> rule 0 casts {} ({:08X}, {:.0f} magicka)",
                             a->GetFormID(), a->GetName(),
                             chosen->GetName() ? chosen->GetName() : "?",
                             chosen->GetFormID(), bestCost);
            }

            // rule 1: Foe: Lowest HP -> Attack. The FFXII opener, and the
            // reason the whole targeting mechanism exists. Costs nothing when
            // out of combat: no combat group means no candidate means the rule
            // is simply false and the tick falls through.
            MFO::Gambit attack{};
            attack.conditionOpcode = MFO::Vocab::kCondFoeLowestHp;
            attack.actionOpcode    = MFO::Vocab::kActAttack;
            rec->combat().push_back(attack);

            MFO::Gambit wait{};
            wait.conditionOpcode = MFO::Vocab::kCondAlways;
            wait.actionOpcode    = MFO::Vocab::kActWait;
            rec->combat().push_back(wait);

            // DEFAULT LOGISTICS TABLE -- the base gambits a follower should have
            // out of the box. Drink a health potion when hurt, keep arrows and
            // potions topped up, grab a better piece of gear. These do nothing
            // unless bLogistics is on, but they should EXIST so the board is not
            // empty and the behaviour is available.
            auto logi = [&](const char* cond, float p, const char* act) {
                MFO::Gambit g{};
                g.conditionOpcode = cond; g.conditionParam = p; g.actionOpcode = act;
                rec->logistics().push_back(g);
            };
            logi(MFO::Vocab::kCondSelfHpBelow,          0.50f, MFO::Vocab::kActDrinkHealthPotion);
            logi(MFO::Vocab::kCondSelfOutOfArrows,      10.0f, MFO::Vocab::kActLootArrows);
            logi(MFO::Vocab::kCondSelfLowHealthPotion,   2.0f, MFO::Vocab::kActLootPotions);
            logi(MFO::Vocab::kCondAlways,               0.0f,  MFO::Vocab::kActLootEquipment);

            ++seeded;
            spdlog::info("[eval] seeded default rules on {:08X} {}", a->GetFormID(), a->GetName());
        }
        if (seeded == 0) {
            spdlog::info("[eval] seed pass: no followers to seed");
        }
    }

    void OnMessage(SKSE::MessagingInterface::Message* a_msg) {
        switch (a_msg->type) {
        case SKSE::MessagingInterface::kInputLoaded:
            // SEED THE MCM STORE HERE, not at kDataLoaded. MCM Helper registers its
            // ModSettings from the store at ITS OWN kDataLoaded -- and SKSE dispatches
            // kDataLoaded in plugin order, so seeding at MFO's kDataLoaded ran AFTER
            // MCM Helper had already registered a new key UNBOUND (the slider stuck at
            // -1, unsettable, until a reload). kInputLoaded is dispatched to EVERY
            // plugin before ANY kDataLoaded, so the new key is in the store when MCM
            // Helper reads it -> the control binds on the FIRST load, no reload. Pure
            // file I/O, safe this early. (marth: iMinPotionMag showed/set -1.)
            // OPEN (2026-12-24): tools/audit_mcm.py says MCM Helper registers from
            // Config/MFO/settings.ini at plugin load, not from this store at its
            // kDataLoaded. Not settled; MFO does both fixes. To settle it, on a first
            // load see which binds: a key only in settings.ini, or only in the store.
            spdlog::info("[startup] kInputLoaded -- MCM self-heal");
            MFO::Config::EnsureMcmDefaults();
            break;

        case SKSE::MessagingInterface::kDataLoaded:
            // ARCHITECTURE.md §9 order: config -> forms -> sinks -> vocabulary.
            // Sinks must come AFTER form resolution or they fire against
            // unresolved forms.
            spdlog::info("[startup] kDataLoaded");
            MFO::Config::EnsureMcmDefaults();  // idempotent belt-and-suspenders (the real
                                               // seed ran at kInputLoaded, before MCM Helper)
            MFO::Config::Read();            // config first -- everything else reads it
            spdlog::info("[equip] weapon weighting {} (bWeighWeapons={}; batch D) -- MFO equips weapons {}",
                         MFO::Config::g_weighWeapons.load() ? "ON" : "OFF",
                         MFO::Config::g_weighWeapons.load() ? 1 : 0,
                         MFO::Config::g_weighWeapons.load() ? "through Harbinger when ABI >= 22" : "directly");
            MFO::Str::Reload("kDataLoaded");   // display text table (InitTESThread, not main: #84 rule 8; published
                                               // once; the render thread only ever reads the immutable result)
            spdlog::info("[wstyle] bCstyReassert={} -- Numpad 7 (DIK {:#04x}) flips it live for the "
                         "A/B combat-style-reassert proof (Docs/SPEC-COMBATSTYLE-SOURCEGATE.md)",
                         MFO::Config::g_cstyReassert.load() ? "ON" : "OFF",
                         MFO::Config::g_cstyReassertKey.load());
            MFO::Forms::Resolve();          // then forms
            MFO::CostParity::StartupCheck();   // follower spell cost parity: GMST curves compared once, after Config + Forms
            MFO::Iaus::Fills::StartupCheck();  // IAUS engine fills: the damage GMSTs + the entry-point row, [iaus-fill] status line
            MFO::PerkEffects::Startup();       // perk-effect reader (1dfcuabd2pk): the generic probe items + the entry-point row, [perk-fx] status line
            {
                // THE RUNTIME PATHS IN FORCE, in one line, so a deck log proves
                // which paths are live (feat/mfo-1.5.97-pass, 2026-09-15). The
                // predicate is THE SAME Runtime::CastPathsVerified() the cast gates
                // (Actuation::CastOn, CastSelfDirect / CastTargetDirect / CastAuto,
                // ComposedCast::Enabled) and Packages' ForceRefToNativeAvailable()
                // evaluate -- exactly 1.6.1170, 1.6.1179, 1.5.97 (G1) or 1.7.104 (F2b); VR and every
                // other build read gated/fallback with the reason (Runtime::GateReason).
                // "1.6.1170" / "1.5.97" / "1.7.104" name the measured builds; any other build
                // prints "unsupported" (G1: no "AE (not 1.6.1170)" bucket label, that
                // bucket no longer opens anything). The equip slot is the FormID
                // lookup Loadout::LeftHandSlot() makes (0x00013F43, Skyrim.esm
                // EQUP LeftHand) -- after Forms::Resolve so the form is loadable;
                // a null here is a real fault (principle 7: every spell equip
                // would then pass no slot), so it is an error line, never a
                // quiet blank.
                const bool  open   = MFO::Runtime::CastPathsVerified();
                const char* build  = MFO::Runtime::BuildLabel();   // 1.6.1170 / 1.5.97 / 1.7.104 / unsupported
                const std::string gates = open ? "open"
                                               : std::string("gated (") + MFO::Runtime::GateReason() + ")";
                const auto* slot = MFO::Loadout::LeftHandSlot();
                if (slot) {
                    spdlog::info("[runtime] {} [{}]: cast gates {}, ForceRefTo {}, equip-slot {:08X}",
                                 REL::Module::get().version().string(), build, gates,
                                 open ? "native" : "fallback", slot->GetFormID());
                } else {
                    spdlog::error("[runtime] {} [{}]: cast gates {}, ForceRefTo {}, equip-slot MISSING "
                                  "(EQUP 0x00013F43 did not resolve -- spell equips will carry no slot)",
                                  REL::Module::get().version().string(), build, gates,
                                  open ? "native" : "fallback");
                }
            }
            MFO::Gait::Apply();             // gait onto the (just-resolved) travel package -- Read() ran too early for it
            MFO::Catalog::Load();           // load-order item catalog (mfo_items.json); needs the data handler
            MFO::Progression::Init();       // addon detection + frozen perk catalog (§1/§2/§3); read-only pass
            MFO::ProgAllocator::Init();     // allocator economy + class lists from the addon ESL; inert if absent
            MFO::APMFBridge::Acquire();     // APMF cast-selection API (Phase 3); nullptr if APMF absent (degrades). BEFORE Classes::OnDataLoaded: the class add-on does not start without a usable Harbinger
            MFO::Classes::OnDataLoaded();   // class add-on ESL presence (logged once) + class table self-check; inert if absent
            MFO::Actuation::RunSpellShapeCensus();   // C0 [shape-census], log-only, gated by bSpellShapeCensus
            MFO::Logistics::ComputeWeakPotionFloor();   // derive the low-power potion cutoff from the load order
            MFO::Logistics::PrimeSilverRules();         // read the live SilverPerk / silver enchantment once ([silver] lines)
            MFO::MEOBridge::Acquire();      // MEO gem-transfer API (task #17); nullptr if MEO absent
            MFO::Logistics::GemRules::LogStatus();   // [gems] rules ACTIVE / inactive (<why>)
            MFO::Lotd::Detect();            // LOTD awareness: detect Legacy of the Dragonborn (after Forms + APMF)
            MFO::Diagnostics::RefreshFatalModules();   // [fatal]: every plugin DLL is loaded now -- resolve APMF.dll's range
            MFO::Followers::ResolveQuirks();
            MFO::MainThread::Install();      // the main-thread pump (§0.37) -- the only real
                                             // road to main; AddTask drains on a worker here
            MFO::Targeting::InstallHook();   // vfunc hook: once, never per-load
            MFO::CasterConsent::InstallHook();   // the influence hook, likewise
            MFO::CombatStyle::InstallEquipGate();  // T#75: equip orders own the hands, likewise
            MFO::Rapport::RegisterSinks();  // sinks LAST, or they fire against unresolved forms
            MFO::Logistics::RegisterSinks();   // the player-looted waiver sink (§4.8.3)
            MFO::Lotd::RegisterSinks();        // LOTD: the museum's SKSE ModEvents -> snapshot rebuild
            MFO::PlayerGiven::RegisterSinks(); // player -> follower transfers + menu equips (never shipped)
            MFO::MEOBridge::RegisterSink();  // equip sink: flush follower gem moves onto worn loot
            MFO::Diagnostics::Install();
            MFO::Board::Install();           // Field Kit overlay: swapchain-vtable Present/Resize
                                             // hooks, plus the input sink IF the input trampoline
                                             // did not take (see InstallInputHook at plugin load).
                                             // Here, NOT at plugin load: the vtable path needs the
                                             // swapchain LIVE (it polls for it), the opposite of
                                             // the input trampoline, which must patch before the
                                             // input thread exists.
            break;

        case SKSE::MessagingInterface::kPreLoadGame:
            // THE ONE EDGE WHERE MFO STILL OWNS THE OUTGOING WORLD.
            //
            // Every other piece of MFO state is session-scoped and dies with a
            // revert. An alias fill does not: the engine SERIALIZES IT INTO THE
            // .ess, so a follower who is in MFO's alias when the player loads a
            // different save is written into that transition and comes back
            // latched -- carrying a package MFO has no memory of handing out.
            //
            // This is #22d's shape ("the latch is never serialized, and is
            // cleared on load") inverted, and the inversion is what makes it
            // dangerous: the engine persists this one FOR us, so the bug
            // outlives the session instead of ending with it.
            spdlog::info("[startup] kPreLoadGame — releasing package alias before the world swaps");
            // Stop + drain the worker pump for the whole load window BEFORE
            // touching shared state: ReleaseAll here (and the revert's clears
            // that follow) would otherwise race an in-flight tick on g_holder /
            // the save-scoped maps (audit). Restarted at kPostLoadGame/kNewGame.
            MFO::Diagnostics::StopPump();
            MFO::Packages::ReleaseAll("kPreLoadGame");
            // Runtime-only APMF cast-select claims: drop them now the pump is drained
            // (no worker races the map). APMF wipes its own control map at its
            // kPreLoadGame too, so a stale handle Release is a harmless no-op.
            MFO::APMFBridge::ClearTransientState();
            break;

        case SKSE::MessagingInterface::kSaveGame:
            // INVARIANTS #82 (fix/save-integrity-mfo): a save must never hold one of MFO's runtime
            // 0xFF ConcProxy spells. SKSE64 sends this message synchronously BEFORE the engine writes
            // any record (SaveGame_Hook: Dispatch_Message, then the original); the co-save save
            // callback runs AFTER the records, so this is the only seat that can keep them out.
            // Main thread, inside the save call. Silent while no proxy is minted.
            //
            // FIRST (review of ca0465c9, F1): no posted engine write is pending across the save. The worker's ledgers move when
            // it ASKS for an engine write (INVARIANTS #83: the write itself is posted), so a save written before the post drains
            // records the ledger after the write and the engine before it (the FWPN case: the hold erased, the weapon still
            // locked). Hold the worker (it bails at its gate and the one tick in flight finishes), then run what it posted, once
            // (MainThread::DrainForSave: one swap, FIFO, so a re-post waits for the next frame and the drain is bounded). The hold
            // lasts until SaveCallback ends (or the next frame, posted here, if the co-save callback never runs). The proxy sweep
            // runs AFTER the drain, because a drained cast may mint a proxy.
            // Only where the pump exists (review of 9ea0ec36 F2): on a no-pump build (VR, unverified runtime) Post is a no-op, the
            // release would be dropped, and a failed save would leave the hold set forever. There nothing was ever posted either.
            // The posted release carries the hold's generation (F1): a leftover one from an earlier save cannot lift a later hold.
            if (MFO::MainThread::IsInstalled()) {
                const auto holdGen = MFO::Diagnostics::HoldPumpForSave();
                MFO::MainThread::DrainForSave();
                MFO::MainThread::Post([holdGen] { MFO::Diagnostics::ReleaseSaveHold(holdGen); });
            }
            MFO::Actuation::ConcProxyPreSaveSweep();
            break;

        case SKSE::MessagingInterface::kPostLoadGame:
        case SKSE::MessagingInterface::kNewGame:
            // INVARIANTS #82, FIRST, before anything reads an actor: a save written before the
            // kSaveGame sweep existed can leave a caster pointing at a destroyed runtime form. This
            // message is synchronous when the engine's load returns, before the first frame of the
            // loaded game. Posted once more for the first pump (a form destroyed in between).
            if (a_msg->type == SKSE::MessagingInterface::kPostLoadGame) {
                MFO::Actuation::ConcProxyLoadRepair("kPostLoadGame");
                MFO::MainThread::Post([] { MFO::Actuation::ConcProxyLoadRepair("first pump after load"); });
            }
            // MUST run AFTER the co-save has loaded, or ledgers look empty and
            // reconcile revokes nothing (ARCHITECTURE.md §9).
            //
            // Also the anchor for re-asserting GlobalVariables: their values
            // are SAVE-PERSISTED, so a kDataLoaded write is overwritten when a
            // save loads (INVARIANTS.md, MRO's DR-handshake incident).
            {
                // The Scaleform translator may not have held MFO_<LANGUAGE>.txt at
                // kDataLoaded. One retry per session, here, on the main thread.
                static bool s_strRetried = false;
                if (!s_strRetried && !MFO::Str::HasOverrides()) {
                    s_strRetried = true;
                    MFO::Str::Reload("post-load retry");
                }
            }
            spdlog::info("[startup] {} — {} follower record(s) live",
                         a_msg->type == SKSE::MessagingInterface::kNewGame ? "kNewGame" : "kPostLoadGame",
                         MFO::g_followers.size());
            // INVARIANTS #12: a downgraded DLL DESTROYS newer co-save records
            // on its next save. A log line is not enough -- the user never
            // reads it until the data is gone.
            if (MFO::ConsumeNewerSaveWarning()) {
                RE::DebugMessageBox(
                    "MFO: this save was written by a NEWER version of the mod.\n\n"
                    "Its follower data could not be read, and SAVING NOW WILL DESTROY IT.\n\n"
                    "Load an older save, or reinstall the newer MFO before saving.");
            }
            // Class update C3, review F-1: a kept newer 'MCLS' record makes class progress READ-ONLY this session
            // (nothing is destroyed: it is written back unchanged). Its own message, because the one above says
            // saving destroys data, which is not true for MCLS.
            if (MFO::Classes::ConsumeReadOnlyNotice()) {
                RE::DebugMessageBox(
                    "MFO: class progress is read-only this session.\n\n"
                    "This save's class data is from a newer MFO. It is kept and saved back unchanged, "
                    "but nothing new is recorded until you update MFO.");
            }
            MFO::Probe::ReleaseAll();   // nothing the probe did outlives a session
            // F2 (feat/mfo-equip-authority, Fable round 2): a New Game started
            // from a RUNNING session gets no kPreLoadGame, so the kPreLoadGame
            // release above never ran and APMFBridge still holds last session's
            // handles -- the same base FormIDs come back, the first service
            // "keeps" a handle APMF has forgotten, and SetEquipSet on it is a
            // silent no-op. Drop every claim here too (the pump is stopped: the
            // revert callback's ResetAllState ran StopPump and Logistics::
            // ClearTransientState, which dropped the declaration change
            // detectors, before this message). Harmless on a first launch.
            if (a_msg->type == SKSE::MessagingInterface::kNewGame)
                MFO::APMFBridge::ClearTransientState();
            // Mint the eviction marker (#48) BEFORE the reconcile below, so its
            // evictions displace with the marker, not the player. Main-thread
            // here (PlaceObjectAtMe), player guaranteed in-world; the once-
            // guard makes the repeat call free.
            MFO::Packages::EnsureEvictMarker();
            // Sweep an alias fill restored FROM the save we just loaded. The
            // kPreLoadGame release above only covers saves this session wrote;
            // a save from an earlier session, or from a build before the
            // release paths existed, arrives already latched. Reconciling on
            // the way IN is the only thing that can clean those up.
            MFO::Packages::ReleaseAll("post-load reconcile");
            MFO::Forms::EnsurePlayerSetup();
            MFO::Followers::Refresh();
            SeedTestData();
            SeedEvaluatorRules();   // after Refresh(): it iterates g_active
            MFO::Classes::MigrateLateDefaultsOnLoad();   // class defaults that gained rows (Conjurer summons): untouched old tables get them; the pump is still stopped
            MFO::Logistics::SweepBeastHeadsOnLoad();   // #62: reattach beast heads on load (self-retries)
            MFO::Loadout::Reconcile();  // undo a save taken mid-cast
            MFO::ProgProbe::OnPostLoad();   // P3 guarded reapply — no-op unless bProgProbe armed + probe ran
            MFO::ProgAllocator::OnPostLoad();   // progression: start level poll + queue guarded reapply
                                                // (after the co-save load — ARCHITECTURE §9)
            MFO::Board::SetHud(MFO::Config::g_showHud.load());
            MFO::Lotd::OnPostLoad(a_msg->type == SKSE::MessagingInterface::kNewGame);   // GLOB + museum snapshot
            MFO::Diagnostics::StartPump();
            MFO::Diagnostics::DumpReport("load");
            break;

        default:
            break;
        }
    }

}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse) {
    SKSE::Init(a_skse);
    // F2b: on 1.7.104.0 the ids come from the fork's MIT id table, built into
    // this DLL since fork 57be9d67 (no file to install). MFO's 1.7.104 column
    // (VerifiedAddresses.h) and every id it reaches were verified against
    // revision 3, so this checks the built-in table is at least that (it can
    // only fail if MFO were built against an older fork). On every other build
    // this only records the value.
    REL::IDDatabase::RequireMitTableRevision(3);
    SetupLog();
    // [fatal] passive hook: needs the logger (above) and REL::Module (SKSE::Init).
    // Vectored handler LAST + std::terminate on this thread; never handles.
    MFO::Diagnostics::InstallFatalHook();

    const auto* plugin = SKSE::PluginDeclaration::GetSingleton();
    const auto  ver    = plugin->GetVersion();

    // A STALE BINARY VOIDS EVERY TEST (INVARIANTS.md #44). This header is the
    // mandatory first check before believing any in-game result — MEO was
    // bitten twice. Keep it as the first line the log ever prints.
    spdlog::info("=== MFO {}.{}.{} loading — game {} ===",
                 ver.major(), ver.minor(), ver.patch(),
                 REL::Module::get().version().string());

    // G1: name the runtime and whether this build supports it (exact 1.6.1170.0,
    // 1.6.1179.0, 1.5.97.0 or 1.7.104.0). Anything else: every version-dependent seat is refused.
    MFO::Runtime::LogRuntime();

    // mit-3.7 F1: compare the loaded Address Library with our own table of every
    // hooked / called address (VerifiedAddresses.h). Every install below asks
    // MFO::Runtime::SeatVerified() and refuses a seat whose row failed.
    MFO::Runtime::LogSelfCheck();

    // The Field Kit overlay's RENDER hooks install at kDataLoaded (swapchain
    // vtable, v1.1) -- that path needs the swapchain LIVE, so it cannot go here.
    // See OnMessage's kDataLoaded case.
    //
    // Its INPUT trampoline has to go here, though, and only here (v2.0.4). It
    // rewrites five live bytes inside BSInputDeviceManager::PollInputDevices,
    // which runs on a dedicated input thread; at plugin load that thread does not
    // exist, so the patch cannot race a thread executing those bytes. It is a
    // logged no-op on any runtime whose in-function offset is unverified, so
    // calling it unconditionally is safe.
    MFO::Board::InstallInputHook();

    // Batch A 86e3haxqx: the pickup-sound call-site seat inside Actor::PlayPickUpSound. Here for the
    // same reason as the input trampoline: it rewrites five live bytes of engine code, and at plugin
    // load no game thread can be executing them. A logged no-op wherever a row is refused.
    MFO::Logistics::PickupSound::Install();

    auto* serialization = SKSE::GetSerializationInterface();
    serialization->SetUniqueID(MFO::kSerID);
    serialization->SetSaveCallback(MFO::SaveCallback);
    serialization->SetLoadCallback(MFO::LoadCallback);
    serialization->SetRevertCallback(MFO::RevertCallback);

    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);

    // #21 econ bridge: register MFO_Trade's Papyrus natives. Must go here, at
    // plugin load -- the Papyrus interface runs the callback when the VM
    // initialises (each game load); registering at kDataLoaded would be too late.
    if (auto* papyrus = SKSE::GetPapyrusInterface())
        papyrus->Register(MFO::TradeBridge::RegisterFuncs);

    spdlog::info("=== MFO loaded (M3 + Field Kit overlay) ===");
    return true;
}
