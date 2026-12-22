#pragma once
#include "PCH.h"

// INI + MCM Helper settings. DESIGN.md §7.
//
// Two files, LAST WINS:
//   Data/SKSE/Plugins/MFO.ini     (dev/seed defaults)
//   Data/MCM/Settings/MFO.ini     (MCM Helper's store -- lands in MO2 overwrite
//                                  and SURVIVES mod updates)
//
// The rules here are all scar tissue (INVARIANTS #37-#39):
//   - A key whose SEMANTICS change must be RENAMED. MCM Helper persists by key
//     name, so a stale value gets silently reinterpreted -- MEO cut an XP
//     stream ~100x this way and found the stale number live in a deployed
//     profile.
//   - RESET-then-parse every pass, so an ABSENT key reverts to default rather
//     than sticking at its last in-memory value.
//   - Skip unparseable values; NEVER let a failed parse become 0.0.
//   - Strip MCM Helper's UTF-8 BOM.
//
// Every value a live re-read can change is an ATOMIC (INVARIANTS #7).

namespace MFO::Config {

    // -- detection -----------------------------------------------------------
    inline std::atomic<bool>  g_allowSummons{ false };

    // -- rapport (BALANCE.md §5) --------------------------------------------
    inline std::atomic<float> g_rapportRate{ 2.0f };   // master rapport multiplier -- default doubled (marth)
    inline std::atomic<float> g_rapportKill{ 1.0f };
    inline std::atomic<float> g_rapportBossMult{ 5.0f };
    inline std::atomic<float> g_rapportDragonMult{ 10.0f };
    inline std::atomic<float> g_sharedRadius{ 3000.0f };
    // Levels ABOVE the player at which a kill counts as a boss. IsUnique()
    // alone missed generic dungeon bosses (a bandit chief with a boss bar).
    inline std::atomic<int>   g_bossLevelDelta{ 5 };

    inline std::atomic<int>   g_rank2{ 250 };
    inline std::atomic<int>   g_rank3{ 1000 };
    inline std::atomic<int>   g_rank4{ 2500 };
    inline std::atomic<int>   g_rank5{ 5000 };

    // Rank-up HUD toast (flair #13): one DebugNotification when a follower's
    // rapport RANK changes -- "Lydia fights beside you with new resolve."
    // Transition-only by construction (thresholds make rank changes rare), ON
    // by default: it is feedback on something that already happened, never an
    // engine act on the follower. bRapportToasts.
    inline std::atomic<bool>  g_rapportToasts{ true };

    // RAPPORT BIAS (card 1dfcuabc4pq, marth 2026-12-07): higher rapport RAISES a follower's own Confidence / Assistance
    // by whole steps, through generated ability spells (RapportBias.cpp). bRapportBias = the master toggle (default ON; OFF removes every ability it added);
    // fRapportBiasStrength = a multiplier on the whole curve (default 1.0, 0.0 to 2.0; 0 is the same as OFF).
    inline std::atomic<bool>  g_rapportBias{ true };
    inline std::atomic<float> g_rapportBiasStrength{ 1.0f };

    // -- diagnostics ---------------------------------------------------------
    inline std::atomic<bool>  g_enableLogging{ true };
    // Board skin 0..3 (DESIGN §6.7a): Ebony & Brass / Dwemer Parchment /
    // Soul Cairn / Quicksilver. Live, MCM dropdown.
    inline std::atomic<int>   g_menuStyle{ 0 };
    inline std::atomic<bool>  g_showHud{ false };

    // Writes test gambits onto a player-keyed record so the co-save round-trip
    // is provable without a UI. DEFAULT OFF: it is only meaningful if you
    // intend to SAVE with the mod active, and until that is on the table it
    // just puts a synthetic record in the Field Kit.
    //
    // An INI key rather than the compile-time constant INVARIANTS #37 would
    // normally ask for, because there is no local compiler here -- flipping a
    // constant costs a CI round-trip, flipping a key costs nothing.
    inline std::atomic<bool>  g_seedTestData{ false };

    // How long after a follower was last SEEN fighting they still count as
    // having shared a kill. A RAPPORT setting -- it covers the queued-task gap:
    // the fight is already over by the time a death event is processed (#51).
    inline std::atomic<float> g_sharedCombatGrace{ 15.0f };

    // Make the FOLLOWER cast (equip the spell, real animation) instead of
    // applying the effect silently. DESIGN §4.5b.
    // PROBE ONLY, DEFAULT OFF. DoCombatSpellApply turned out NOT to be a
    // commanded animated cast -- Actor.psc's own comment is "Apply a spell to a
    // target in combat", and every shipped call site uses it as an instant
    // silent apply (Bethesda's own Dawnguard shield script among them). It is
    // the Papyrus twin of CastSpellImmediate. Kept behind a flag only to
    // measure whether it deducts magicka; it is NOT the animation answer.
    inline std::atomic<bool>  g_commandCast{ false };
    // THE ATTACK VERB (ENGINE_NOTES §0.14). Installs a vfunc hook. Now ON by
    // default: it has been field-proven (the flagship Attack gambit no-ops
    // without it -- audit 2026-07-28), so #45's probe gate has been cleared.
    inline std::atomic<bool>  g_commandTarget{ true };
    // DIK code for the focus hotkey. 0x2B is backslash -- unbound in vanilla
    // Skyrim, so it will not fight an existing control. 0 disables.
    inline std::atomic<int>   g_focusKey{ 0x2B };
    // DIK codes for the interface hotkeys (INI iBoardKey / iHudKey, both also
    // MCM keymaps on the Interface page). iBoardKey toggles the Field Orders
    // board exactly like the Field Orders power (and closes it when open);
    // iHudKey toggles the combat HUD. -1 = unbound (the default for both; any value <= 0 is unbound).
    inline std::atomic<int>   g_boardKey{ -1 };
    inline std::atomic<int>   g_hudKey{ -1 };
    // Put the gambit spell in the follower's hand so they cast it with a real
    // animation, and -- crucially -- so Loadout::Prepare's HasSpell/affordability
    // gate runs (the silent path skips it and would cast an unknown spell). Now
    // ON by default: this is the honest cast path, and its competence gate is
    // required by DESIGN §5.4 / INVARIANTS #20 (audit 2026-07-28).
    inline std::atomic<bool>  g_equipToCast{ true };
    // How long MFO waits, after putting a spell in a follower's hand, for their
    // OWN AI to cast it before casting silently instead. Zero would recreate
    // the confound this exists to prevent.
    inline std::atomic<float> g_aiCastGrace{ 3.0f };
    // Fraction of magicka a gambit will not spend below. OFF by default, and
    // that default is deliberate: a follower healing to stay alive is EXACTLY
    // the case where a floor gets them killed, holding a spell they are not
    // allowed to cast. It exists for players who want casters to keep something
    // in reserve for utility, not as a rate limiter.
    inline std::atomic<float> g_magickaReserve{ 0.0f };

    // Minimum seconds between gambit casts for one follower. THE RATE LIMITER.
    //
    // MFO cannot tell a combat AI to cast less often -- but it decides what is
    // in the follower's hand, and they can only cast what they hold. So a cast
    // takes the spell back and the cooldown decides when it returns. Paces the
    // AI and MFO's own fallback with one number.
    //
    // Not a resource cap: a weak heal SHOULD be cast many times over a long
    // fight. What looked wrong in the field was the interval, not the total.
    //
    // IT NO LONGER PACES AN APMF-OWNED CAST, AND THAT IS CORRECT -- SETTLED, marth
    // 2026-09-07 (memory `cast-cooldown-inert-is-correct`). NOT a regression; do not
    // "restore" it and do not re-raise it as one.
    //
    // WHAT STILL USES THIS KEY (read the readers, do not infer from the owned path):
    //   * `Loadout::StartCooldown` (`Loadout.cpp:413`) -- stamps `g_coolUntil`,
    //     mirrors into `CasterConsent::NoteCooldown`, and `ReleaseSpell`s. Called
    //     from the `[cast]` SpellSink (`Diagnostics.cpp:263`) on every gambit cast,
    //     AI-fired or forced, plus `Actuation.cpp`'s own cast sites.
    //   * `Loadout::CoolingDown` -> `Ready::Debounced` (`Loadout.cpp:317`) -- MFO
    //     still declines to RE-EQUIP inside the window.
    //   * `CasterConsent`'s pacing deny (`CasterConsent.cpp:762-775`) -- still bites
    //     in full on the **APMF-ABSENT** path, and only that one. `bLegacyCastHybrid`
    //     and `bApmfCast`-off do NOT restore it (an earlier draft claimed they did;
    //     corrected by the re-review 2026-09-07): they gate `ownedCast` only, while
    //     `ComposedCast::Enabled` (`ComposedCast.cpp:38-45`) reads neither, so with
    //     APMF present and `bHealAnimPackage` ON a HEAL gambit still mints a claim on
    //     those paths and `ClientCastClaimed` stands the deny down the same way. See
    //     this file's own `bLegacyCastHybrid` entry, which already says that key does
    //     not gate `ComposedCast::Try`.
    //   * the direct-force FF apply beats (`Actuation_Direct.cpp:989`, `:1282`) and
    //     `CastAuto`'s broadcast interval (`:1509`).
    //
    // WHAT CHANGED, and only this: `CasterConsent::ClientCastClaimed`
    // (`CasterConsent.cpp:231-235`) early-passes while an APMF cast claim is live, so
    // the deny thunks never compute a verdict and the pacing deny cannot fire for a
    // claim-holding follower. On main a cooldown stretch left the claim un-refreshed,
    // `FacetExpiry` swept it and the deny re-engaged for the tail;
    // `fix/mfo-fourstate-followups` moved the APMF ask AHEAD of `Loadout::Prepare`
    // (so a refused claim leaves no equip/consent side effects standing), so the claim
    // is refreshed throughout and the deny stays stood down.
    //
    // WHY THAT IS RIGHT. marth, verbatim: *"the cast cool down is currently irrelevent
    // as you say. a cast can only cast as fast as a cast. No reason to be slower."*
    // The engine's own equip -> charge -> fire pipeline (~2.3-2.5 s measured for an
    // offense cast, 2.95 s claim-to-observed on the one heal that landed) already
    // paces casting at the fastest a cast can physically occur, so a cooldown on top
    // can only make a follower SLOWER than the engine allows -- it cannot make
    // anything safer. Losing it on the owned path is the ABSENCE OF A REDUNDANT
    // LIMITER, not a lost guard. Reviving it there needs a NEW justification (a
    // magicka economy, or a thrash the engine itself does not bound), never "it used
    // to fire". See the pre-flight's own comment in `Actuation.cpp`.
    inline std::atomic<float> g_castCooldown{ 4.0f };

    // AUTO fan-out DoT recast threshold (fix #4). For a HOSTILE duration spell
    // already ticking on a foe, MFO does not blanket-skip: it decomposes the
    // spell into instant BURST damage vs per-second DOT and recasts when
    //   burst >= dotRate * timeRemaining * fDotRecastBurstRatio.
    // 1.0 = recast once the up-front burst outweighs the DoT still to be
    // delivered; >1 waits longer (favours letting the tail run), <1 recasts
    // more eagerly. Pure-burst spells always fire; pure-DoT spells wait.
    inline std::atomic<float> g_dotRecastBurstRatio{ 1.0f };

    // BENEFICIAL DURATION recast suppression (fix #3/#6). A beneficial DURATION
    // buff (Candlelight/Magelight and other lights, wards, fortifies) must NOT be
    // re-cast until it is near real expiry -- the field bug was Magelight
    // respamming every ~2 s while magicka lasted (a light applied via
    // CastSpellImmediate never registers HasMagicEffect, so the already-active
    // gate never caught it). MFO suppresses re-firing that spell on that caster
    // until the elapsed time reaches the spell's own authored duration x a
    // JITTERED fraction, so the recast beat lands near true expiry AND looks
    // human (never a fixed cadence). INSTANT beneficial spells (duration 0, e.g.
    // instant heals) are EXEMPT -- they legitimately re-fire on demand.
    //   window = authoredDuration * fBeneficialRecastFrac * (1 +/- jitter),
    //   jitter uniform in [-fBeneficialRecastJitter, +fBeneficialRecastJitter].
    // 0.85 fires the recast at ~85% of the buff's life (a small safety margin so
    // it never lapses); the +/-20% jitter breaks the robotic cadence. Additive to
    // fCastCooldown, not a replacement.
    inline std::atomic<float> g_beneficialRecastFrac{ 0.85f };
    inline std::atomic<float> g_beneficialRecastJitter{ 0.20f };

    // PACKAGE ACTUATION (M9, DESIGN §4.5c). Fill MFO_CommandQuest's alias 0
    // with a follower so the engine instances MFO_CastPackage onto them --
    // vanilla's own follower mechanism, pointed at one action.
    //
    // NOW DEFAULT ON (v1.0.27): the mechanism #45 demanded be measured first
    // HAS been -- every target/castingType/delivery axis is field-proven
    // (§0.21-0.23), and it is the delivery route for the hybrid forced cast
    // below, which is inert without it. The save-serialization risk that kept
    // it off is now owned end-to-end: release is by marker eviction (never the
    // player, #73) and ReleaseAll's load sweep evicts a mid-cast save's latch
    // with a measured VerifyDetachedFrom readback. Neither shipped INI pins
    // this key, so the default is what runs.
    inline std::atomic<bool>  g_usePackages{ true };

    // THE HYBRID FORCED CAST (v1.0.27, the Marcurio/Firebolt fix). AI-first
    // stays: equip + consent + fAiCastGrace, the mobile animated path. But
    // when the AI MISSES -- casts a DIFFERENT spell during the grace (which
    // also resets the grace clock forever, so the miss was self-concealing),
    // or lets the grace elapse -- the CONFIGURED spell is forced through the
    // proven cast package at the rule's chosen target. ON by default: this is
    // what makes "cast Firebolt" mean Firebolt. The forced shot additionally
    // requires line of sight (Sightline) so it never fires into a wall.
    inline std::atomic<bool>  g_forceCastOnMiss{ true };

    // APMF CAST ASSIST (APMFBridge, Phase 3). When APMF.dll is present, the OWNED
    // cast model routes a HOSTILE cast gambit through APMF: it DRIVES the follower's
    // OWN combat AI to select/equip/charge/aim/fire/channel the gambit's EXACT spell
    // at the claimed target (kIntent_Cast/RequestCast, ch.8b -- ported feat/offense-
    // cast-seats, 2026-09-05, off an earlier ch.8 kIntent_SelectSpell claim that only
    // arbitrated/denied and let the AI pick its own spell) AND holds the combat
    // target, so the follower's own AI fires the right spell at the right target
    // ANIMATED (Docs/CAST-DELIVERY.md). ON by default but wholly INERT unless APMF is
    // in the load order (APMFBridge::Available()); this INI kill-switch (bApmfCast)
    // exists for A/B field testing. No save state.
    inline std::atomic<bool>  g_apmfCast{ true };

    // APMF CAST-SELECT CANDIDATE REFUSAL (INI bApmfSpellAllowList, fix/mfo-spell-
    // authority-0922). ON by default: while a follower is under continuous cast
    // control MFO holds a GATE-ONLY ch.8 kIntent_SelectSpell claim and attaches the
    // forms he is allowed to equip/charge (APMF ABI v4 SetSpellAllowList). That is
    // what stops the AI arming an UNGAMBITED spell in both hands and standing there
    // charging it while MFO's cast-time deny refuses every cast (field 2026-09-22,
    // Jesper: ~60% of party combat visibly inactive). marth, 2026-09-07: "MFO by
    // design ONLY is to allow the gambited spells to occur."
    // Wholly INERT unless APMF is present at ABI >= 4, unless bApmfCast is ON, and
    // unless cast control is on (which is what populates the gambit set this
    // mirrors). This kill switch exists for A/B field testing and to turn the gate
    // off without turning the rest of the cast facet off; it is INI-only (no MCM
    // entry), same as bApmfCast. No save state. See apmf/APMFBridge.h's block doc.
    inline std::atomic<bool>  g_apmfSpellAllowList{ true };

    // LEGACY CAST HYBRID (bLegacyCastHybrid, INI-only: read from SKSE/Plugins/MFO.ini ONLY, no MCM control). The owned cast model (above) is the
    // DEFAULT. Turn this ON to force MFO's ORIGINAL AI-first-wait + force-on-miss
    // package hybrid instead (the pre-APMF behaviour, unanimated force via the cast
    // package). FROZEN KEY (INVARIANTS #37): its semantics never change -- a new
    // behaviour gets a new key, never this one.
    //
    // WHAT IT ACTUALLY COVERS (corrected F3-8, marth's call 2026-09-07 -- this said
    // "ON, or APMF absent, -> the legacy hybrid, gracefully", which reads as a
    // fallback that exists while APMF is present. It does not). The four sites that
    // read this key are all OFFENSE/hybrid paths: `Actuation.cpp`'s `ownedCast` gate
    // and its melee/attack combat-target claim, and the two concentration
    // `ClaimOffenseCast` sites in `cast/Direct.cpp` (`CastSelfDirect` /
    // `CastTargetDirect`).
    //
    // IT DOES NOT GATE `ComposedCast::Try`, so it does not touch the APMF HEAL path
    // at all. Deliberate: with APMF present there is NO decline-fallback anywhere
    // (marth 2026-09-07 -- "With APMF theres no fallback for it. APMF shoudl work"),
    // and gating Try on this key would re-introduce exactly the decline-fallback
    // fix/mfo-no-decline-fallback removed.
    //
    // THE HEAL KILL SWITCH IS `bHealAnimPackage` OFF. That makes
    // `ComposedCast::Enabled` false, so MFO never claims the facet at all:
    // `ComposedCast::ChooseHealRoad` answers `DirectDegrade` and every heal caller
    // takes the direct road (the kInstant heal, no follower animation). That is MFO
    // NOT ASKING -- not a fallback from a refusal. (animheal phase 2, 2026-09-30:
    // the default is now ON; OFF is the kill switch.)
    //
    // WITH APMF PRESENT, A REFUSED CLAIM FAILS CLOSED and never degrades: the cast
    // visibly does not happen and one rate-limited `[apmf] ... APMF REFUSED ...`
    // error names the actor/spell/target/hand. Do not read anything here as
    // promising a fallback in that case.
    //
    // COVERAGE GAP, KNOWN AND ACCEPTED (marth 2026-09-07): the APMF-ABSENT path is
    // preserved byte-identical but is NOT part of the test plan -- marth does not
    // plan to exercise it. Whoever next touches that path should know it is
    // unexercised by design rather than discover it.
    inline std::atomic<bool>  g_legacyCastHybrid{ false };

    // APMF LOOT-TRAVEL (APMFBridge, ch.9 0x49 package-offer). When APMF.dll is
    // present, LootTravelFill/Retarget/Clear (Packages.cpp) route the walk through
    // APMF's package-offer channel instead of MFO's own alias/quest-priority --
    // the fix for a follower package-locked by an outranking custom AI framework
    // (the Cicero case), whose own package would otherwise beat MFO_LootQuest's
    // static priority 60. ON by default but wholly INERT unless APMF is in the
    // load order; this INI kill-switch exists for A/B field testing, same pattern
    // as bApmfCast. No save state (the offer claim is runtime-only, like the cast
    // claims). Falls back to the byte-identical legacy alias route when off/absent.
    inline std::atomic<bool>  g_apmfLootTravel{ true };

    // LOOT TRAVEL VIA APMF ch.19 kIntent_Travel -- A/B TEST SWITCH, INI-ONLY, NO
    // MCM, DEFAULT OFF (test/mfo-loot-travel-via-ch19, 2026-09-22).
    // OFF (default, THE CONTROL) = today's proven road: MFO writes the Near-Reference
    //   location of its OWN MFO_APMFLootTravelPackage<slot> record and offers it
    //   through ch.9 kIntent_OfferPackage (Packages::LootTravelFill/Retarget/Clear,
    //   gated by bApmfLootTravel above). Byte-identical to v2.0.10.
    // ON = MFO claims APMF's ch.19 kIntent_Travel facet instead (APMF v0.9.5+, ABI
    //   v10), passing the loot ref as the destination; APMF points ITS OWN package
    //   (Data/APMF.esl, 8 slots), writes the location, files its own internal ch.9
    //   offer at MFO's basis, and ends the leg on arrival / the actor entering
    //   combat / the destination going away.
    // THE TWO ROADS ARE MUTUALLY EXCLUSIVE PER EXCURSION and neither is a fallback
    // for the other's runtime failures: a REFUSED ch.19 claim (APMF absent or below
    // ABI v10, Data/APMF.esl missing, [Travel] bTravel=0, VR, or all eight APMF
    // travel slots busy) is the ONE case that drops to the control road, because a
    // refusal means APMF will do nothing at all and "no looting" is not an
    // acceptable answer to it. Flipping this mid-session never strands a traveller:
    // the road is re-decided only at a fresh DISPATCH, and a leg already in flight
    // is retargeted and released on whichever road started it.
    // Wholly inert unless APMF v0.9.5+ is in the load order. No save state.
    inline std::atomic<bool>  g_lootTravelViaApmfTravel{ true };

    // Same principle, the RETREAT counterpart: when APMF is present,
    // RetreatFill (Packages.cpp) -- shared by act.flee and the default-ON
    // auto-retreat leash safety -- routes the disengage through APMF's
    // package-offer channel instead of MFO_RetreatQuest's alias/static-
    // priority-60 race. ON by default but wholly INERT unless APMF is in the
    // load order; this INI kill-switch exists for A/B field testing, same
    // pattern as bApmfLootTravel/bApmfCast. No save state (the offer claim is
    // runtime-only). Falls back to the byte-identical legacy alias route when
    // off/absent.
    inline std::atomic<bool>  g_apmfRetreat{ true };

    // APMF EQUIP AUTHORITY (MCM bApmfEquipAuthority, feat/mfo-equip-authority,
    // 2026-09-15 -- port #1 of an MFO engine mechanism into APMF). Default ON.
    // With APMF present at ABI >= 7, MFO DECLARES each managed follower's worn
    // set to APMF's kIntent_EquipAuthority channel (Logistics_Economy.cpp's
    // RefreshEquipDeclaration) and APMF both equips the declared items and
    // REFUSES every other engine equip on that actor (the follower's own
    // combat AI putting a shield back on a dual-wielder, outfit re-apply,
    // RemoveItem re-equip). Where the authority is live MFO stops equipping
    // armor directly and lets the declaration carry it; the weapon hands are
    // declared first and then placed by MFO (the ABI carries no hand). Wholly
    // INERT unless APMF is in the load order at v7+; this kill-switch exists
    // for A/B field testing, same pattern as bApmfLootTravel/bApmfCast. OFF ->
    // the byte-identical direct equip paths run and any standing claim is
    // released on the next pump (APMFBridge::Tick). No save state (the claim is
    // runtime-only, re-made on the first service after a load).
    inline std::atomic<bool>  g_apmfEquipAuthority{ true };

    // WEAPON WEIGHTING (INI-only bWeighWeapons, batch D; marth 2026-10-12: "Lets revert armor and weapons to
    // unweighted. Lets only focus on weights where they actually help us"). Default OFF. EXPERIMENTAL. ON =
    // with Harbinger at ABI >= 22 MFO stops its direct weapon / shield / torch equips and uses ch.17 one-shot
    // placements plus ch.26 preferences (Actuation::WeighingEquips, cast/EquipWeigh.cpp). OFF = MFO equips
    // weapons itself, exactly the pre-W1 roads. Not in the MCM. Re-read with Config::Read (MCM close), and
    // flipping it OFF mid-session drops every ch.26 claim and pending placement (Actuation::ReconcileWeighSwitch).
    inline std::atomic<bool>  g_weighWeapons{ false };

    // TAUNT S0 PROBES (INI-only [Taunt] bTauntProbe, ClickUp 86e3g6duw, Docs/TAUNT-DESIGN.md section 6). Default
    // OFF. PASSIVE: rate-limited [taunt-probe] log lines on the worker tick (TauntProbe.cpp). No claim, no
    // animation, no engine write, not in the MCM.
    inline std::atomic<bool>  g_tauntProbe{ false };

    // STEALTH PROBE P1-P3 ([Debug] bStealthProbe, INI-only, default OFF; card G2, Docs/research/2026-11/g2-hide-design.md section 3).
    // PASSIVE: rate-limited [stealth-probe] self / seen / hit / q87 lines (StealthProbe.cpp). The follower's detection inputs, each
    // foe's group record of him, and every sneak hit with the expected multiplier. No claim, no engine write, not in the MCM.
    inline std::atomic<bool>  g_stealthProbe{ false };

    // STANCE PROBE ([Debug] bStanceProbe, INI-only, default OFF): PASSIVE [stance-probe] line, out of combat, 30 s per follower:
    // engine IsSneaking() beside the behaviour graph's "IsSneaking" variable (apmf/SneakClaims.cpp). No claim, no engine write, not in the MCM.
    inline std::atomic<bool>  g_stanceProbe{ false };

    // TAUNT MASTER SWITCH (INI-only [Taunt] bTaunt, ClickUp 86e3pyjk2). Default OFF: marth 2026-10-13, Taunt failed its
    // field test, so a Taunt gambit is skipped (Taunt::Fire, transparent) this release. The release-time cleanup
    // (Taunt::Clear / Tick / ClearTauntClaims) runs regardless. Not in the MCM.
    inline std::atomic<bool>  g_taunt{ false };

    // WARN WHEN APMF IS ABSENT (MCM bWarnNoApmf). Default ON. 2.0.0 makes APMF
    // (Harbinger) a recommended companion; MFO still runs its full legacy
    // fallback without it, but a player who forgot to install it should know
    // MFO is degraded, not silently different. When APMFBridge::Available() is
    // false, APMFBridge::MaybeWarnAbsence() (driven off the existing worker
    // pump, Diagnostics.cpp's SleeperLoop) posts one unobtrusive corner toast
    // (RE::DebugNotification, main-thread via MainThread::Post) roughly once
    // every 10 minutes -- never a modal, never spammy. OFF silences it
    // entirely for a player who deliberately runs without APMF. Zero cost and
    // never fires at all when APMF IS present, regardless of this toggle.
    inline std::atomic<bool>  g_warnNoApmf{ true };

    // ANIMATED FORCED CASTS -- experimental (MCM key bHealAnimPackage, KEPT).
    // The INI key name is a FROZEN MCM-Helper persistence identity (INVARIANTS /
    // CLAUDE.md #5), so it is NOT renamed -- but it is REPURPOSED (2026-09-04, the
    // Composed Forced Cast rework, SPEC-FORCED-CAST.md). It no longer routes a heal
    // through the M9 forced-casting PACKAGE (that package-substitution route --
    // HealAnimFill + the two UseMagic PACKs -- is DELETED; §0/§3 of the spec). It
    // is now the master enable for routing a HEAL-ONLY forced cast through APMF's
    // kIntent_Cast claim (ch.8b, ported feat/mfo-cast-port 2026-09-05, from an
    // interim kIntent_SelectSpell +ACT drive that APMF's own feat/ai-cast-seats-
    // impl retired in turn): ComposedCast (native/ComposedCast.cpp) claims the
    // facet naming spell/hand/target/stop-percent, and APMF answers five engine
    // vfunc seats so the follower's OWN AI equips, drives, and delivers the
    // animated cast natively -- MFO makes no engine call, and APMF fires nothing
    // either (no EquipSpell/CastSpell/CastSpellImmediate). This graduated from an
    // earlier OBSERVE-ONLY MFO-side hand-drive (DriveObservedCast) that force-
    // equipped the SAME hand APMF/the AI could touch and caused a cross-thread
    // use-after-free CTD in the field; that drive is fully retired.
    //
    // DEFAULT ON since animheal phase 2 (2026-09-30; marth's release gate: every
    // in-combat cast animated). The meaning, as it now is: ON + Harbinger present +
    // a combat controller on the follower = a heal gambit is a ch.8b claim cast by
    // the follower's own AI, animated (ComposedCast::ChooseHealRoad decides; out of
    // combat the direct road, labelled). OFF = the KILL SWITCH: every heal lands on
    // the direct road. The key name is frozen (MCM-Helper persistence identity), so
    // it keeps its historical name. UPGRADE: a store that still holds the old seeded
    // `bHealAnimPackage = 0` is flipped to 1 ONCE by EnsureMcmDefaults' migration
    // (marker key `bHealAnimMigrated`); a later OFF is kept. The older text below describes the claim's
    // outcome contract and still holds. ON: a
    // follower's forced heal (self or at an ally) is claimed via APMFBridge::
    // ClaimHealCast. **THE TWO NEGATIVE OUTCOMES ARE NOT THE SAME THING, and this
    // line used to conflate them into one false claim ("a refused claim degrades
    // to the existing kInstant apply so a heal never vanishes"), which is exactly
    // backwards for the case it names.** fix/mfo-no-decline-fallback split them
    // and ComposedCast::TryResult now says which is which:
    //   * NotApplicable -- APMF was NEVER ASKED (APMF absent, ABI too old, SE/VR,
    //     this toggle off, a non-Heal kind). Nothing arbitrated, so the caller's
    //     own kInstant apply runs: a DOCUMENTED DEGRADE, and here a heal really
    //     does not vanish.
    //   * ApmfRefused -- APMF is PRESENT and CAPABLE and it said NO. The caller
    //     FAILS CLOSED: the heal is NOT applied this tick and NOT re-routed to
    //     kInstant, and the refusal is logged loudly (LogApmfRefusal, 5s per
    //     follower+spell). A decline-fallback here would silently paper over an
    //     arbitration answer we asked for (#7); the gambit simply re-asks next lap.
    // And if a claim STANDS but the AI's seats never actually fire it,
    // ComposedCast.cpp logs a
    // rate-limited diagnostic rather than falling back (no delivery watchdog;
    // silence is the correct signal, not a bug to paper over). Offense and buff
    // casts are UNTOUCHED by this toggle -- ComposedCast is HEAL-ONLY-gated
    // (CasterConsent::SpellKind::Heal), they stay on the legacy AI-fired /
    // kInstant paths regardless. Wholly INERT without APMF and on SE/VR. No
    // save state. See native/ComposedCast.cpp.
    inline std::atomic<bool>  g_healAnimPackage{ true };

    // OUT-OF-COMBAT CASTS ON HARBINGER'S COMBAT SUBSTRATE (INI-only bSubstrateCasts, substrate round R3 = slice
    // S3, plan _evidence/2026-10-18-designs/SUBSTRATE-TO-OOC-PLAN.md). Default ON since 2026-10-26 (marth: "once it works, its certainly on"; the field run proved fired casts)
    // (was OFF until plan L8). ON = with Harbinger at ABI >= 27 reporting IsSubstrateAvailable(), the out-of-combat table files a
    // ch.27 combat substrate plus a ch.8b cast claim for an OOC heal / buff / summon (fire-and-forget only), so the
    // follower's own AI casts it with the real animation (cast/SubstrateRoad.cpp, apmf/Substrate.cpp). OFF, or
    // Harbinger absent = today's direct road, byte for byte. Harbinger present but the substrate unavailable = a loud
    // once-per-session error and today's road (marth 2026-10-19 Q4: "shouldn't happen"). Not in the MCM.
    inline std::atomic<bool>  g_substrateCasts{ true };
    // FOLLOWER SPELL COST PARITY (INI-only bFollowerSpellCostParity, ClickUp 1dfcuabcr0c, marth 2026-11-09: "if we know the real cost just
    // charge that, then follower reductions"). The engine's skill cost curve has a PLAYER branch and a (often cheaper) NPC branch; with this ON
    // a managed follower is charged what the PLAYER'S curve would cost at his own skill in the spell's school, then through his own cost perks:
    // MFO's direct casts charge it, and an animated cast (the engine already charged its NPC-curve cost) is topped up by the difference. Where the
    // player's curve is not the costlier one nothing changes. 0 = followers pay the engine cost. See CostParity.cpp. Not in the MCM.
    inline std::atomic<bool>  g_followerSpellCostParity{ true };
    // OPT-IN town hold (marth 2026-11-02 "Unblock, hotfix 2.8.1"; was the 2026-11-01 workaround, ClickUp 1dfcuabc4dn).
    // 1 = while the player is in a town no OOC substrate is requested (casts take the direct road). Default OFF:
    // Harbinger ABI 32 carries the town panic fix. With Harbinger below ABI 32 the hold is automatic whatever this
    // says (cast/SubstrateRoad.cpp). INI-only.
    inline std::atomic<bool>  g_substrateBlockedInTowns{ false };

    // INFLUENCE actuator (§0.28). Hook CheckStartCast so the follower's own
    // combat AI casts the gambit spell while staying mobile. Installs a vfunc
    // hook. Now ON by default (field-proven; audit 2026-07-28).
    inline std::atomic<bool>  g_casterHook{ true };
    // 0 = LOG only (observe the AI's answer, change nothing -- the read-only
    // experiment). 1 = FORCE (override a veto to YES when latched). Ships in
    // FORCE: LOG changes nothing, so the mod would not cast in LOG mode.
    inline std::atomic<int>   g_casterMode{ 1 };

    // PROBE, default off. Drive the MagicCaster state machine by hand instead
    // of applying the effect: SetCurrentSpell + desiredTarget + RequestCastImpl,
    // then let the engine advance it. marth's principle -- if the game code can
    // trigger a real cast, so can we; the question is which call the AI makes.
    inline std::atomic<bool>  g_driveCaster{ false };

    // P1 PROBE (v1.0.32), DEFAULT OFF -- dev opt-in ONLY, INI-only (no MCM;
    // it is an experiment, not a setting). While a cast rule is latched, the
    // consent hook swaps the follower's LIVE CombatController::combatStyle
    // (per-combat instance, offset 0x38 -- below the §0.29 AE divergence;
    // never the base record) to MFO_CastStyle, a caster-forward CSTY, and
    // restores it on latch release / combat end. Measures the single unknown
    // full cast control depends on: does a magic-inclined style make his own
    // AI cast MORE, and mobile (§0.28's melee bias)? Carries CTD risk by
    // nature of touching a live combat structure -- it must never run unless
    // marth armed it: bProbeCastStyle = 1 in Data/SKSE/Plugins/MFO.ini (the
    // seed file; sections are cosmetic to the parser), then a full restart.
    inline std::atomic<bool>  g_probeCastStyle{ false };

    // FORCED SELF-CAST GATE (Docs/SPEC-self-cast-forced.md), DEFAULT OFF --
    // dev/opt-in ONLY, INI-only (the bProbeCastStyle precedent). Arms the
    // dedicated no-QNAM targType-6 self package (MFO_CastPackageSelf, command-
    // quest alias 2): with it OFF, Packages::Begin's self route stays BARRED
    // (Decline::SelfRoute) exactly as it shipped, and an authored act.cast_self
    // gambit falls through to the silent legacy apply. With it ON, a cast_self
    // gambit -- concentration self-heal/self-ward OR fire-and-forget -- is
    // FORCED through the self package, bounded by the same CastHold discipline
    // as the target stream. §0.22 proved the record shape casts cleanly and
    // REVOKED #67; the gate exists because the PRODUCTION path (arbitrary self
    // spell, in combat, via alias fill/evict) is not yet deck-confirmed -- it
    // must not ship active until the isolation probe passes. bCastSelf = 1 in
    // Data/SKSE/Plugins/MFO.ini, then a restart.
    inline std::atomic<bool>  g_castSelf{ false };

    // FOLLOWER-PROGRESSION SINKER PROBE (design doc §13 P1/P2/P3), DEFAULT
    // OFF — dev opt-in ONLY, INI-only (an experiment, not a setting; the
    // bProbeCastStyle precedent). Arms ProgProbe: a LOG-ONLY throwaway that
    // adds one real perk to a follower's BASE via the SPID pattern, writes a
    // known base-AV allocation, and verifies the guarded reapply at
    // kPostLoadGame. Mutates one perk + one skill on ONE follower when the
    // hotkey is pressed — nothing is serialized by MFO, but the actor's AV
    // write lands in any save taken after. bProgProbe = 1 in
    // Data/SKSE/Plugins/MFO.ini, then trigger with iProgProbeKey below.
    inline std::atomic<bool>  g_progProbe{ false };
    // [atk-obs] PASSIVE ATTACK-EVENT PROBE -- DEFAULT OFF everywhere, like every
    // sibling probe flag in this block (the Deck test INI sets it to 1 for the
    // 2026-09-21 cycle). INI-only (no MCM face, like bWeaponStyleControl). Counts every
    // animation-graph attack event a managed follower's own graphs fire during a
    // fight (attackStart / power / bash / MCO / BFCO / SCAR / PIE / Parkour tags)
    // and prints one [atk-obs] histogram line per follower per fight, plus an
    // idle-in-reach measure. Observation ONLY: it sends no events, holds no
    // hands, touches no roster from the sink. bAttackObserve = 1 in
    // Data/SKSE/Plugins/MFO.ini arms the sink and the tick. See Diagnostics.cpp.
    inline std::atomic<bool>  g_attackObserve{ false };
    // [probe-*] N0 PASSIVE FIELD PROBES for the movement AI (Docs/research/2026-11/iaus-sim-v4.md 10.2 row N0; native/probes/).
    // ONE INI section, [Probes], INI-only (no MCM face). DEFAULT ON only in a MFO_DEV_SELFTEST (dev) DLL, OFF in a release DLL. Every
    // probe is LOG-ONLY and rate limited: it sends nothing, holds nothing, adds no hook, thread or engine query on the worker.
    //   bProbeTraversal  [probe-trav]  graph traversal events (the SkyParkour family) of followers, start to stop, with positions + heights
    //   bProbeDrop       [probe-drop]  a follower who loses height with no graph event (a navmesh drop link, or a fall)
    //   bProbeRayCost    [probe-ray]   the cost of the engine rays the DLL already casts (Sightline, main thread)
    //   bProbeTrust      [probe-trust] the lived trust signs (8.9): blocked / dropped / stuck ends, position jumps, falls
    //   bProbePoint      [probe-point] the ch.24 POINT claims already filed (give ground, disengage) watched as a general mover
    //   iProbeLinesPerMin  cap on lines per probe per minute (the rest are counted and said once a minute)
#ifdef MFO_DEV_SELFTEST
    inline constexpr bool kProbesDefaultOn = true;
#else
    inline constexpr bool kProbesDefaultOn = false;
#endif
    inline std::atomic<bool>  g_probeTraversal{ kProbesDefaultOn };
    inline std::atomic<bool>  g_probeDrop{ kProbesDefaultOn };
    inline std::atomic<bool>  g_probeRayCost{ kProbesDefaultOn };
    inline std::atomic<bool>  g_probeTrust{ kProbesDefaultOn };
    inline std::atomic<bool>  g_probePoint{ kProbesDefaultOn };
    inline std::atomic<int>   g_probeLinesPerMin{ 60 };
    // [crime-probe] PASSIVE BOUNTY PROBE (ClickUp 1dfcuabc4dp) -- DEFAULT OFF, INI-only (no MCM face). Once a second
    // on the main thread it reads the player's violent / non-violent crime gold per faction and, on any
    // increase, logs the cell, location, faction and every managed follower's state. Read-only: changes
    // nothing. bCrimeGoldProbe = 1 in Data/SKSE/Plugins/MFO.ini arms it. 1.6.1170 only. See CrimeProbe.cpp.
    inline std::atomic<bool>  g_crimeGoldProbe{ false };
    // [perk-probe] PASSIVE PERK-ENTRY PROBE (ClickUp 1dfcuabcrqq) -- DEFAULT OFF, INI-only (no MCM face). At each
    // Progression perk change (grant, reapply, strip, restore, respec, roster removal) it counts, for ONE follower
    // (the first to reach such a site this session), the live entries of one entry point before and after, plus a
    // census of every base perk's entry-point entries (duplicated / missing). Read-only, at most 64 lines a session.
    // bPerkEntryProbe = 1 in Data/SKSE/Plugins/MFO.ini arms it. See progression/PerkGate.cpp.
    inline std::atomic<bool>  g_perkEntryProbe{ false };
    // [inherit-census] hidden player-only perk census (ClickUp 86e3eevgz, card C1) -- DEFAULT ON, LOG-ONLY, INI-only
    // ([Debug] bInheritPerkCensus). Lists the perks the player holds that sit in no ActorValueInfo perk tree, with a
    // classification per perk, on load and on a change of the player's perk lists. Changes nothing in the game.
    // See progression/Inherit.cpp.
    inline std::atomic<bool>  g_inheritPerkCensus{ true };
    // [hb] HEARTBEAT -- DEFAULT ON (one line per 5 s). The sleeper thread prints
    // `[hb] worker ticks=N main drains=M ...` so a freeze names the thread that
    // stopped (a stalled worker freezes ticks, a stalled main freezes drains).
    // INI-only (no MCM face), [Debug] bHeartbeat. See Diagnostics.cpp.
    inline std::atomic<bool>  g_heartbeat{ true };
    // SPELL SHAPE CENSUS ([Debug] bSpellShapeCensus, INI-only, default ON; ClickUp 86e3dmtr1 C0). Once at kDataLoaded
    // (SKSE main thread) every castable SPEL is classified and the per-(shape, predicted row, two-handed) counts are
    // written as `[shape-census]` lines. LOG-ONLY: no road reads the result. See cast/Archetype.cpp RunSpellShapeCensus.
    inline std::atomic<bool>  g_spellShapeCensus{ true };
    // IAUS EXPLAIN ([Debug] bIausExplain, INI-only, default OFF; IAUS card I7). 1 = the combat IAUS source writes
    // one `[iaus-why]` line per top-3 candidate (every consideration's input and value) after each `[iaus]` line.
    // LOG-ONLY: the board's Thinking panel does not read it. Read by scheduler/IausSource.cpp on the worker.
    inline std::atomic<bool>  g_iausExplain{ false };
    // IAUS ENGINE FILLS ([Debug], INI-only; Armor / Hit / Loss / Swing / Spells default ON since 11-17b (the INI key is the kill switch), the rest OFF; iaus/Fills.h, Docs/research/2026-11/iaus-engine-fills.md).
    // The phase-2 considerations read measured inputs (how hard a foe hits, armor, what a spell does, who is mid-swing).
    // The engine side that measures them is PROBE FIRST (principle 5):
    //   bIausFillProbe = 1  -> every input is measured and LOGGED (`[iaus-fill]` lines, rate-limited) next to what really
    //                          happened (the health a hit took). It changes no score.
    //   bIausFill<Input> = 1 -> that ONE input is also written into the Snapshot, so the considerations that read it go
    //                          live. Each stays OFF until a field log has shown its `[iaus-fill]` numbers are right.
    // Read on the worker (iaus/Candidates.cpp Gather), on the main thread (iaus/SpellBook.cpp Measure) and in the hit
    // sink (any thread): plain atomic loads.
    inline std::atomic<bool>  g_iausFillProbe{ false };
    inline std::atomic<bool>  g_iausFillArmor{ true };      // (default ON, marth 11-17b) Combatant::armor, magicResist
    inline std::atomic<bool>  g_iausFillHit{ true };        // Combatant::hit, hitsPerSec, hitIsMagic, rangedWeapon
    inline std::atomic<bool>  g_iausFillLoss{ true };       // (default ON, marth 11-17b) Combatant::lossPerSec
    inline std::atomic<bool>  g_iausFillSwing{ true };      // Combatant::swinging
    inline std::atomic<bool>  g_iausFillCasting{ false };   // Combatant::casting
    inline std::atomic<bool>  g_iausFillSpells{ true };     // (default ON, marth 11-17b) SpellEntry::damage, heal, controlSec, measured
    inline std::atomic<bool>  g_iausFillMortal{ false };    // Snapshot::mortal
    // [Debug] bIausReachLearn (INI-only, default ON since marth 2026-11-17; the key is the KILL SWITCH). 1 = the reach is
    // LEARNED to the foe's EDGE from his own hits and misses, keyed per (follower, weapon, attack SEQUENCE: a combo chain of swings
    // the list does not let him steer), seeded from the weapon's value and then fMeleeReach (iaus/Reach.h, iaus/ReachBook.h,
    // iaus/SwingSeq.h). Snapshot::weaponEdge (one blow, no lunge) feeds the height line and StrikeReady; Snapshot::comboEdge (the
    // sequence, lunge included) feeds the attack's range test, the swing gate of the power attack and the bash, and the executors'
    // close-or-swing limit. 0 = every one of those reads the flat fMeleeReach, as before. The learner itself runs, and logs
    // `[iaus-fill] swing`, with this key OR bIausFillProbe on.
    inline std::atomic<bool>  g_iausReachLearn{ true };
    // COMBAT MOVE PROBE ([Debug] bCombatMoveProbe, INI-only, default OFF; Harbinger ch.31, ABI v38). 1 = a follower in
    // combat whose combat target is inside melee reach asks Harbinger for a BASH every 6 s, whatever his gambits or
    // Sentient AI would do. DEV-ONLY: it proves the road (apmf/CombatMove.cpp CombatMoveProbeTick), nothing ships on it.
    inline std::atomic<bool>  g_combatMoveProbe{ false };
    // POWER ATTACK ROAD ([Debug] bPowerAttackEngineRoad, INI-only, default ON; T2 batch M item 2, marth Q82). 1 = the
    // "Power attack" gambit asks Harbinger for the engine's real power attack (ch.31 kCombatMove_PowerAttack, needs ABI
    // 44); 0, or an older Harbinger = MFO's own animation event (attackPowerStartInPlace), the road before. Every power
    // attack logs which road ran. Both stay selectable until the field probe (iaus-sim-v2 29.1) decides.
    inline std::atomic<bool>  g_powerAttackEngineRoad{ true };
    // IAUS BASH ROAD ([Debug] bIausBashRoad, INI-only, default OFF until the field run proves the road). 1 = for a
    // follower on Sentient AI the Bash family is generated (Snapshot::bashRoad) while Harbinger serves ABI v38, and a
    // chosen bash is sent through apmf/CombatMove.cpp. Read by iaus/Candidates.cpp on the worker.
    inline std::atomic<bool>  g_iausBashRoad{ false };
    // IAUS GIVE-GROUND ROAD ([Debug] bIausGroundRoad, INI-only, default OFF until the field run proves the road). 1 = for
    // a follower on Sentient AI the GiveGround family is generated (Snapshot::groundRoad) while Harbinger serves ABI v39,
    // and a chosen step back is filed through apmf/GroundApproach.cpp. Read by iaus/Candidates.cpp on the worker.
    inline std::atomic<bool>  g_iausGroundRoad{ false };
    // IAUS HIDE ROAD ([Debug] bIausHideRoad, INI-only, default OFF until a field run proves the drive, principle 5).
    // 1 = for a SNEAK-CLASS follower on Sentient AI (class tree ON) whom a foe has found, Concealment.cpp picks a point no
    // listed foe can see (MFO's own rays, main thread) and the Disengage family is generated (Snapshot::concealRoad /
    // concealPoint) while Harbinger serves ABI v39; a chosen run goes through apmf/Disengage.cpp (card H3), then the G1
    // stance claim. Read by iaus/Candidates.cpp on the worker.
    inline std::atomic<bool>  g_iausHideRoad{ false };
    // RUNS AS MOVE ORDERS ([Debug] bIausRunOrderRoad, INI-only; M2 = S5b). 1 = a run (flee, hide, back-off, hidden step: every
    // RequestDisengage) is a strict order through apmf/MoveOrder.cpp: it takes over a standing order and gives it back. One exception: a back-off
    // with a melee weapon in hand and no order standing stays plain, so he can swing on the way (MoveOrderRules.h RunAsOrder). 0 = the plain
    // ch.24 point claim, exactly as before M2. The ruling is "runs always go as orders", but the default flips only after the dev row
    // strict.run_under_order has passed in the field. THE FLIP IS THIS ONE CONSTANT (and the key's line in MFO.ini / Docs/INI-REFERENCE.md).
    // The old road and this switch are kept for one release after it. Read by apmf/Disengage.cpp when a run starts, on the worker.
    inline constexpr bool     kRunOrderRoadDefault = false;
    inline std::atomic<bool>  g_runOrderRoad{ kRunOrderRoadDefault };
    // IAUS SPELL RANGE ([Debug] bIausSpellRange, INI-only, default ON; batch I item 1 / card H4). 1 = a caster in the spell phase gets a ch.24
    // approach to the foe he casts at, bounded by the range of the spell in his hand (apmf/RangeApproach.cpp; ch.24 on a foe is field-proven for
    // healers). 0 = off: the engine's own combat movement alone. The back-off half of H4, the Mercenary's back-off and the hidden step ride the
    // hide road's switch (bIausHideRoad), because they are H3 drives.
    inline std::atomic<bool>  g_iausSpellRange{ true };
    // IAUS AVAILABLE ([General] bIausAvailable, MCM "Combat & Casting", default ON; marth Q71). The global gate over
    // the per-follower IAUS combat switch (FollowerState::iausCombat, default OFF). 0 = no follower runs the IAUS
    // source whatever his bit says; the bit is KEPT (co-save untouched), so turning this back on restores each
    // follower's choice. ANDed into `iausOn` in scheduler/CombatScan.cpp Tick, so the existing IausToggleEdge stands
    // a running follower down. Read on the worker (scan) and the render thread (board button grey-out).
    inline std::atomic<bool>  g_iausAvailable{ true };
    // SUMMONS AND HORSES BLOCK AREA SPELLS ([General] bAreaSummonsBlock, MCM "Combat & Casting", default OFF; marth 2026-11-24 ruling on placed-spells review F2).
    // OFF = a summon the party commands and the player's horse are NOT bystanders of an area spell (Harbinger's cast guard parity, "Bystanders only"): the
    // area guard's table still lists them and the ONE census reader (iaus/AreaCensus.h CountsAsBystander) skips them. ON = they close an area as any bystander does.
    // Read on the worker (iaus/Candidates.cpp Gather fills Snapshot::areaPartyOwnedBlock).
    inline std::atomic<bool>  g_areaSummonsBlock{ false };
    // IAUS LOOTING ([General] bIausLoot, INI-only, default ON, ClickUp 1dfcuabd18f). For a follower whose Sentient AI switch is on
    // (FollowerState::iausCombat, under g_iausAvailable): LootScan still FINDS the loot, but the act.loot_* gambit rows (except museum /
    // steal / pick locks) are skipped and logistics/LootNeed.cpp scores WHAT he takes by his current inventory (iaus/LootNeed.h).
    // 0 = his loot gambit rows run exactly as before. Read on the worker (ServiceFollower).
    inline std::atomic<bool>  g_iausLoot{ true };
    // THIEF NEED-STEAL ([General] bIausThiefNeedSteal, MCM, default ON; marth 2026-11-13 "Thief class always"). Under IAUS looting, a follower whose
    // equipped class is a Thief-line class (logistics/LootNeed.cpp IsThiefLine) also considers STEALING an owned lockpick / soul gem / drinkable
    // potion he needs (sneaking only). 0 = no need-steal at all (his own act.steal row, if any, is unchanged). Read on the worker.
    inline std::atomic<bool>  g_iausThiefNeedSteal{ true };
    // IAUS TOWN ([General] bIausTown, INI-only, default ON; town redo T1, ClickUp 1dfcuabd3m2). For EVERY managed follower (his Sentient AI switch is
    // NOT read: marth 11-30 "town is IAUS"), under g_iausAvailable: town restocks the restore potions and his ammo to the IAUS restock target
    // (iaus/TownNeed.h: his usage / accrual since the last restock, at least the loot side's fixed targets), with no supply gambit row, and the
    // trip planner reads its numbers from TownTuning (MFO_Tuning/town.txt). 0 = today's hand rules byte for byte (the supply gambit rows set the
    // buys, the compiled trip constants). A documented degrade switch for the field cycles, deleted by T5. Read on the worker (logistics/TownPlan.cpp).
    inline std::atomic<bool>  g_iausTown{ true };
    // DIK code for the probe trigger. 0x27 is semicolon — unbound in vanilla
    // (the focus key holds 0x2B backslash). 0 disables the trigger.
    inline std::atomic<int>   g_progProbeKey{ 0x27 };

    // PROGRESSION CATALOG DUMP (component 1 of the ESL addon), DEFAULT OFF —
    // dev opt-in ONLY, INI-only (a verification aid, not a setting; the
    // bProgProbe precedent). The production catalog reader (Progression.cpp)
    // only builds when MFO_Progression.esl is detected — which does not exist
    // yet — so this FORCES the build at kDataLoaded and emits the [prog]
    // census (per-skill node/filter counts, every filtered perk + reason,
    // spot-check nodes) for on-deck verification of the reader against the
    // real merged trees. Read-only over the load order: builds an in-memory
    // catalog and logs — mutates no actor, form, or save. bProgCatalogDump = 1
    // in Data/SKSE/Plugins/MFO.ini, then a restart (read at kDataLoaded).
    inline std::atomic<bool>  g_progCatalogDump{ false };

    // PROGRESSION DEV HARNESS (component 2 of the ESL addon), DEFAULT OFF —
    // dev opt-in ONLY, INI-only (the bProgProbe precedent). One hotkey that
    // exercises the ALLOCATOR on the current follower before the board (comp
    // 3) exists; the verb comes from the addon's MFOP_DevCmd GLOB, set from
    // the console (`set MFOP_DevCmd to N`): 0=status 1=enroll 2=cycle-class
    // 3=skills 4=alloc-next-perk 5=respec 6=economy. Inert without
    // MFO_Progression.esl (the allocator is). bProgHarness = 1 in
    // Data/SKSE/Plugins/MFO.ini, trigger with iProgHarnessKey below.
    inline std::atomic<bool>  g_progHarness{ false };
    // DIK code for the harness trigger. 0x28 is apostrophe — unbound in
    // vanilla (focus holds 0x2B backslash, the probe 0x27 semicolon).
    // 0 disables the trigger.
    inline std::atomic<int>   g_progHarnessKey{ 0x28 };

    // v1.1: SHARED GROWTH (§15) moved OUT of the DLL — it is now an add-on-owned
    // economy toggle (ProgAllocator g_econ.sharedGrowthEnabled, read from the
    // add-on's own MCM/INI by ApplyEconomyOverride). No progression Config global
    // remains here (governing rule). Was inline std::atomic<bool> g_sharedGrowth.

    // #56 COMBAT-OVERLAY POSITION (mage update). The compact combat HUD
    // (Board::DrawHud) is pinned to the top-right with a top-right pivot; these
    // are its margins in PIXELS from the right edge (X) and the top (Y), so a
    // player can move it clear of another mod's HUD. Default 12/12 = unchanged.
    inline std::atomic<int>   g_overlayX{ 12 };
    inline std::atomic<int>   g_overlayY{ 12 };

    // #61 FASHIONRIM / "my followers are dolls" (mage update). Default OFF.
    // ARMOR-ONLY debug toggle: when on, MFO stops ARMOR ACQUISITION + fitting --
    // armor looting, the mage school-robe loadout, armor auto-equip, MEO gem
    // transfer on armor swaps, and armor BUYING -- so the player dresses
    // followers by hand. SELLING is unaffected (marth: skip acquisition only;
    // worn + MEO-socketed gear is never sold anyway). WEAPONS untouched entirely.
    inline std::atomic<bool>  g_dollsMode{ false };

    // CAST CONTROL SLIDER (mage update). How tightly a follower's OWN spell
    // picks are overridden toward the gambit's spell, graduated (marth):
    //   0 off              -- no control (observe only)
    //   1 ignore buffs+heals -- MFO forces the gambit for OFFENSE; AI keeps buffs+heals
    //   2 ignore heals (DEFAULT/center) -- MFO takes offense+buffs; AI keeps heals
    //   3 ignore self-heals -- MFO takes offense+buffs+heal-others; AI keeps self-heals
    //   4 exact            -- only the gambit spell is ever cast (deny all else)
    // "ignore X" = MFO EXEMPTS category X, leaving it to the AI; tighter toward
    // exact. Applied in the CheckStartCast consent hook (CasterConsent).
    //
    // SHELVED 2026-09-04 (marth): levels 1-3 above are the GRADUATED middle
    // (dormant, not deleted -- see CasterConsent.cpp's kGraduatedShelved next
    // to CastExempt). A stored/selected 1-3 now behaves like 4 (exact): only
    // the gambit spell is ever cast. 0 (off) is untouched. The MCM slider's
    // labels still describe the graduated behavior; that's a stale-until-
    // revival cosmetic, not a functional gap.
    inline std::atomic<int>   g_castControl{ 2 };

    // FRIENDLY-FIRE HOLD (v1.0.35), DEFAULT ON. In the SpellCast hook, hold a
    // follower's OFFENSIVE cast when one of the player's own teammates is in the
    // AoE blast at the target or on the caster->target projectile line -- the
    // engine's HasLineOfSight passes through allies, so without this a mage
    // fires into a teammate's back in a hallway. INI kill-switch (no MCM yet).
    inline std::atomic<bool>  g_friendlyFireHold{ true };

    // #63 QUASH ALLY COMBAT, DEFAULT ON. Followers must never fight EACH OTHER.
    // Friendly fire (a forced offensive cast catching a teammate) can aggro one
    // follower onto another; the built-in friendly-fire hold above is inert on
    // this runtime (its hook runs off-main), so rather than only PREVENT the
    // induction we DETECT AND QUASH the result: whenever a player teammate enters
    // combat with -- or is actively targeting -- another player teammate, MFO ends
    // that combat on both sides (StopCombat). Event-driven (TESCombatEvent, catches
    // the start) plus a per-follower tick backstop (catches crossfire when both
    // were already fighting). Self-heals regardless of what induced the aggro.
    // INI kill-switch bQuashAllyCombat. Watch "[peace]" in MFO.log.
    inline std::atomic<bool>  g_quashAllyCombat{ true };

    // WEAPON-STANCE OWNERSHIP (v1.0.33), DEFAULT ON -- a standard feature, not a
    // probe, so no MCM toggle (T#55); INI-only as a debug kill-switch. When an
    // equip gambit wins a follower's hand, the DLL swaps their LIVE
    // CombatController::combatStyle (0x38 -- below the §0.29 AE divergence,
    // never the base record) to a stance-matched MFO CSTY, applied on the
    // combat thread from the UpdateCombat hook. Stops the engine re-drawing the
    // weapon MFO didn't pick (the Auri bow<->mace ping-pong). Reverts with the
    // per-combat controller at battle end. Set bWeaponStyleControl = 0 in
    // Data/SKSE/Plugins/MFO.ini to disable. See CombatStyle.cpp.
    inline std::atomic<bool>  g_weaponStyleControl{ true };
    // Seconds a two-handed wielder must go between weapon swaps. The off-hand
    // swap is free and ungated; stowing a greatsword is not.
    inline std::atomic<float> g_twoHandedDebounce{ 6.0f };

    // CSTY RE-ASSERT (Docs/SPEC-COMBATSTYLE-SOURCEGATE.md), DEFAULT ON -- byte-
    // identical to pre-toggle behavior. CombatStyle::ApplyTick's branch C
    // re-writes cc->combatStyle every tick the engine has re-derived the base
    // style away from MFO's owned stance (CombatStyle.cpp:189-219, branch C) --
    // the suspected cause of combat-only, intermittent follower positioning
    // stutter (MFO's stance style and the engine's re-derived style prefer
    // different combat distances, so the movement planner's goal flips tick
    // to tick). ON (default): re-assert every tick as today. OFF (proof/fix
    // mode): branch C stops writing -- the one-shot stance set at controller-
    // acquire (branch A, CombatStyle.cpp:165-176) stands, and the existing
    // equip gate (CombatStyle.cpp's EquipGateThunk) is relied on to hold the
    // weapon instead of the per-tick fight. MCM-exposed (unlike the P1-probe
    // precedent) because
    // this IS the field A/B: marth flips it mid-battle via the dev hotkey
    // below to compare positioning smoothness with the loop on vs. off.
    inline std::atomic<bool>  g_cstyReassert{ true };
    // DIK code for the bCstyReassert live-flip hotkey (mirrors iProgProbeKey/
    // iFocusKey). 0x47 is Numpad 7 -- unbound in vanilla. 0 disables the
    // trigger. INI-only, no MCM control (same precedent as iProgProbeKey):
    // this is a dev A/B instrument, not a player-facing binding.
    inline std::atomic<int>   g_cstyReassertKey{ 0x47 };

    // -- evaluator (M5) ------------------------------------------------------
    inline std::atomic<bool>  g_seedEvaluatorRules{ false };
    inline std::atomic<bool>  g_profileEvaluator{ false };

    // DEBUG: unlock every gambit slot regardless of rank/rapport, so all
    // gambits are assignable without grinding. SlotsForRank returns the Rank V
    // allowance when set. Default off.
    inline std::atomic<bool>  g_debugUnlockSlots{ false };
    inline std::atomic<float> g_suppressWindow{ 1.5f };
    // -- logistics (DESIGN §4.8) ---------------------------------------------
    // The non-combat table (drink/loot/restock). Now ON by default: a follower
    // who tidies up after a fight is core to the mod feeling like a real person,
    // and every action is gated by ownership, locks and the first-dibs delay
    // below (audit 2026-07-28).
    inline std::atomic<bool>  g_logistics{ true };
    // FIRST DIBS BY DELAY (#22h). A corpse/container is not eligible for
    // follower looting until it has been in the follower's consideration radius
    // this many seconds -- long enough that a player who wants the good sword
    // has walked over and taken it. 4s, not 25: the clock only ticks OUT of
    // combat (logistics runs post-fight), so 25 meant the player had walked away
    // and looting looked dead. 4s reads as "the follower tidies up once the
    // fight is over" while still leaving the player first pick. (DESIGN §4.8.3
    // names this fLootDelaySeconds; the shipped key is fFirstDibsDelay.)
    inline std::atomic<float> g_firstDibsDelay{ 4.0f };
    // THE WAIVER, collapsed but NEVER zeroed (#22h). Once the player takes from
    // a ref its delay drops to this -- not to 0, because QuickLoot IE (Nexus
    // 181813, in 4 of 5 lists here) takes items ONE AT A TIME over several
    // seconds, and the waiver timer RESETS on every take, so the follower moves
    // in this many seconds after the player's LAST take, not their first.
    inline std::atomic<float> g_quickLootWaiver{ 4.0f };

    // ── CLAIM-AND-RELEASE loot priority (dibs redesign; Fable + marth 2026-07-30)
    // The follower may take a value-tier from a source only once the PLAYER's
    // claim on it RELEASES -- driven by evidence about the player (proximity,
    // facing, a take, departure), not a wall clock. These are the tuning knobs;
    // the model that reads them lands with the Logistics rewrite. Defaults are
    // Fable's. When the model lands, g_firstDibsDelay/g_quickLootWaiver above are
    // renamed g_gearGrace/g_rejectionLinger (same meaning).
    // (v1 tiers by CATEGORY: gold = Valuable, equipment = Gear. Treating
    //  high-VALUE gear as a Valuable too -- an fValuableThreshold with a per-item
    //  value peek -- is a ROADMAP refinement, not wired here, so no dead knob.)
    inline std::atomic<float> g_chanceRadius{ 512.0f };       // player "had a chance" within this of the source
    inline std::atomic<float> g_fairChance{ 6.0f };           // seconds near (facing or not, 2026-11-24) before valuables release
    inline std::atomic<float> g_abandonDelay{ 45.0f };        // never-approached backstop before valuables release
    inline std::atomic<float> g_departRadius{ 700.0f };       // player must leave this far for "moved on"
    // 150 (was 256, marth field-test): clutter (arrows/bolts/lockpicks) is
    // exempt from this gate entirely (IsClutterCat, logistics/Logistics_internal.h) --
    // only non-clutter loot defers this close to the player.
    inline std::atomic<float> g_playerBubble{ 150.0f };       // convergence yield: defer within this of a target

    // VALUABLES eligibility (kActLootValuables, logistics/LootTake.cpp): a MISC
    // item qualifies when its gold-value / weight ratio clears this. 20 puts
    // raw gemstones and similar high-density loot in; ordinary clutter (most
    // MISC is well under 5/unit) stays out. fValuablesRatio.
    inline std::atomic<float> g_valuablesRatio{ 20.0f };

    // How far a follower REACHES for loot. Until active pathing lands (the
    // deferred "Option A"), this is a TELEPORT-GRAB radius: the follower takes
    // from any eligible corpse/container within it. At arm's-reach (200u)
    // looting almost never fired -- a corpse is rarely that close once a fight
    // ends (marth, deck test 2026-07-29). Raised, and made a KEY so it is
    // tunable by editing the synced INI with no rebuild. The parent-cell walk
    // (§0.30) still iterates only the follower's OWN cell, so values past one
    // cell (~4096u) gain nothing real. fLootRadius.
    inline std::atomic<float> g_lootRadius{ 3000.0f };   // ~4-5 rooms (1 unit ~= 1.4cm; cell = 4096)

    // OPTION A -- engine-pathed loot: the follower WALKS to the loot instead of
    // teleport-grabbing it. DEFAULT ON. The v0.8.1 strand (unreachable targets,
    // a release that never fired, churn) is fixed in v0.8.2: a NATIVE alias clear
    // (ForceRefTo None -- the VM Clear failed because MFO's aliases carry no
    // script), a short WALKABLE radius (g_travelRadius, not fLootRadius) with a
    // distance-scaled deadline, closest-first, and a travel-failed skip so an
    // unreachable target is not re-tried into a loop.
    inline std::atomic<bool>  g_lootTravel{ true };

    // LOOT IN PLAYER HOMES. Default OFF: a follower rifling your own house reads
    // as theft, not battlefield tidying, so looting is suppressed in any cell
    // whose LOCATION carries the vanilla LocTypePlayerHouse keyword (bought
    // houses, Hearthfire builds, and the home mods that set it). Turn ON to let
    // them loot everywhere. Only LOOTING is gated -- drinking/supply still run.
    // bLootInPlayerHomes.
    inline std::atomic<bool>  g_lootInPlayerHomes{ false };

    // LOOT ARTIFACTS + SELL SOCKETED GEAR. Default ON (permissive, marth:
    // "never hoard"). This ONE toggle lifts TWO protections at once:
    //   1. Catalog::IsExcluded artifact/unique-item loot-ACQUISITION exclusion
    //      (logistics/LootTake.cpp) -- never touches the "don't strip a worn
    //      artifact off a follower" site, which stays unconditional.
    //   2. The vendor SELL path's socketed-gear guard (gemHold,
    //      Logistics_Economy.cpp): MEO v3 (can unsocket) already never hoards
    //      -- extracts gems to the follower's own inventory, then sells the
    //      item ungemmed, unconditionally. MEO v2-only (can detect a socketed
    //      gem but not extract it) is what this toggle actually governs -- ON
    //      sells the item AS-IS (gems included, since v2 has no extraction
    //      path); OFF protects it (holds, never sells -- the shipped
    //      behavior). ShedOffRoleWeapon's socketed-gear shed guard is gated
    //      the same way, consistent with the sell side.
    // OFF restores the shipped v1.1.x behavior on both. Quest items stay
    // engine-protected regardless of this toggle. bLootSpecialItems.
    inline std::atomic<bool>  g_lootSpecialItems{ true };

    // LOTD AWARENESS (feat/mfo-lotd, ClickUp 86e3edghj). Default OFF. Meaningful
    // only when Legacy of the Dragonborn is DETECTED (logistics/Lotd.cpp; the MCM
    // control is hidden otherwise, via the MFO_LOTDDetected GLOB). ON: MFO reads
    // what the museum still needs, the "Loot museum items" gambit is offered on the
    // board, a needed relic a follower carries is never sold, and turning it on
    // shows LOTD's own Museum Shipments intro (one crate is initialised through).
    // bLootLOTD.
    inline std::atomic<bool>  g_lootLOTD{ false };

    // #21 FOLLOWER ECONOMY. Default ON. When on, a follower standing at a merchant
    // sells its junk (Phase 2) and buys supplies it's short on (Phase 3), via the
    // MFO_Trade Papyrus bridge. OFF makes the econ scan a DRY RUN -- it logs the
    // plan ([econ] WOULD sell...) but mutates nothing, so it's safe to leave the
    // scan enabled while tuning. bEconomy.
    inline std::atomic<bool>  g_economy{ true };

    // #21 ECONOMY SUB-TOGGLES (weapon/armor buy + spell-tome buy/learn). Both
    // default ON, both gated under bEconomy (the master): with the master off,
    // nothing here runs. Split out so a player can keep supply restock (potions/
    // ammo) while opting out of gear or tome purchasing.
    //   bEconomyBuyGear: a follower buys ONE best-affordable weapon / armor /
    //     mage-apparel upgrade per trade window (each only when its value is <=
    //     50% of its remaining purse, so it never goes broke). OFF = supplies only.
    //   bEconomyBuyTomes: a MAGE follower (has a cast gambit) buys spell tomes for
    //     its top-2 magic schools it does not yet know. The AUTO-LEARN pass (a
    //     mage consuming a carried tome to learn the spell) is independent of THIS
    //     toggle -- a mage always learns a tome handed to it -- but tome PURCHASING
    //     is gated here.
    inline std::atomic<bool>  g_economyBuyGear{ true };
    inline std::atomic<bool>  g_economyBuyTomes{ true };

    // TOWN ERRANDS (ClickUp 86e3t1mx7, R1a; Docs/TOWN-DESIGN in the evidence folder). With Harbinger
    // (ch.19 + ch.12 idle v2 + GetIdleState, ABI >= 24) present the follower no longer trades INSTANTLY
    // with any vendor near him: when the player is in a City / Town / Settlement and he has a reason
    // (junk to sell, a supply need, an affordable upgrade) he WALKS to an open shop's vendor, plays the
    // talk / give / take idles, trades, and rejoins. Harbinger absent = no trade, unless bProximityTrading = 1 (INI-only, off by default) brings back the old proximity trade.
    //   bTownErrands: master switch for the above (default ON). OFF = no trade, unless bProximityTrading = 1 (INI-only, off by default) brings back the old proximity trade.
    //   iErrandMinSellGold: the sellable rows a candidate vendor accepts must be worth at least this
    //     much (capped by that chest's last-seen gold) for a SELL errand. INI-only.
    //   iErrandMinPurse: the purse needed for an UPGRADE errand (gear / apparel / tome wishes). INI-only.
    //   fErrandSettleSec: the player must have been in the town this long before anyone shops. INI-only.
    //   fErrandCooldownSec: real seconds between one follower's errands. INI-only.
    //   fErrandMaxGameMin: an errand older than this many GAME minutes ends (REJOIN). INI-only.
    inline std::atomic<bool>  g_townErrands{ true };
    //   bProximityTrading (INI-only, no MCM control; marth 2026-10-26 "Proximity Trading stays as an ini switch", default OFF): the PRE-TOWN
    //   proximity trade -- a follower trading because he happens to stand near a vendor (Service.cpp's idle branch calling EconomyProbe when the
    //   errand planner declined). Gates ONLY that call; town errand trades are unchanged and still follow bEconomy / bTownErrands.
    inline std::atomic<bool>  g_proximityTrading{ false };
    //   bFollowerCatchUp: a follower the engine left behind on a world transition (fast travel / load door) is moved to the
    //     player ~3 s after it (FollowerCatchUp.cpp). Default ON; INI-only.
    inline std::atomic<bool>  g_followerCatchUp{ true };
    //   bTownToasts: one informational HUD corner line when a follower begins trading at a shop
    //     ("Auri is trading with Niranye."). One-shot per errand, never per tick. OFF by default (marth 2026-10-19); feedback only, drives nothing.
    inline std::atomic<bool>  g_townToasts{ false };
    //   bClassTree / bClassStrict (class add-on, classes/; marth 2026-10-27): the class TREE is an optional part, ON by default, and
    //     inert unless the add-on ESL (MFO_Classes.esl) is loaded. OFF (or ESL absent) = today's three classes exactly. bClassStrict =
    //     strict adherence to the equipped class; it only means anything while the tree is active. Both have an MCM key in the add-on's own MCM (MFO_Classes, card C11).
    inline std::atomic<bool>  g_classTree{ true };
    inline std::atomic<bool>  g_classStrict{ true };
    //   fClassXpRate / bClassInfo / fPriestSunPerSec / fSaintHealPerSec / fSaintUndeadPerSec (class add-on MCM, card C4 / C11,
    //     marth 2026-11-11): the add-on's own MCM store (Data/MCM/Settings/MFO_Classes.ini, read by Read() after the MFO store) or
    //     the seed MFO.ini. fClassXpRate = multiplier on every class XP award (1.0 = the sized 3 h / 6 h / 10 h / 13 h pace; 0 = no
    //     XP). bClassInfo = the class-info combat-GUI toggle (the combat HUD shows each follower's class, level and XP to the next level, Board_Classes.cpp ClassInfoLine). The three /s values are the
    //     Priest sun damage to undead / Daedra, the Saint aura heal to allies and the Saint aura damage to undead, all PER SECOND;
    //     classes/Auras.cpp scales them at runtime into the aura ability effects (never a per-list table).
    inline std::atomic<float> g_classXpRate{ 1.0f };
    inline std::atomic<bool>  g_classInfo{ true };
    inline std::atomic<float> g_priestSunPerSec{ 2.0f };
    inline std::atomic<float> g_saintHealPerSec{ 30.0f };
    inline std::atomic<float> g_saintUndeadPerSec{ 30.0f };
#ifdef MFO_DEV_SELFTEST
    //   sDevClassEquip (card C5c, DEV BUILDS ONLY, INI-only, [Debug]): the dev class-equip list, raw text, applied once per load by
    //     selftest/Runner.cpp (DevClassEquipTick). Written by the config reader (SKSE task / main), read on the pump worker: under
    //     the mutex. Absent from a release DLL entirely (this member, the key name and the code).
    inline std::mutex         g_devClassEquipMx;
    inline std::string        g_devClassEquip;
#endif
    //   bAimBudget (card H5, 2026-11-10, INI-only, default ON): a managed follower of a RANGED class gets a Harbinger ch.29
    //     projectile-aim claim (ABI v36) whose budget is the MOST misses allowed among his last 10 shots; Harbinger re-aims the
    //     launch at the engine's own unscattered solution when the window is spent (apmf/AimClaims.cpp). Inert without the class
    //     add-on ESL, without Harbinger >= 0.19.0, or when its seat refused. iAimBudget<Class> = the per-class budget, 0..10
    //     (0 = never miss, 10 = observe only). bAimProbe (default OFF): one "[aim]" state line per claimed follower every 30 s.
    inline std::atomic<bool>  g_aimBudget{ true };
    inline std::atomic<int>   g_aimBudgetArcher{ 5 };
    inline std::atomic<int>   g_aimBudgetScout{ 4 };
    inline std::atomic<int>   g_aimBudgetWitchhunter{ 4 };
    inline std::atomic<int>   g_aimBudgetRanger{ 3 };
    inline std::atomic<int>   g_aimBudgetJaqspur{ 1 };
    inline std::atomic<bool>  g_aimProbe{ false };
    //   bClassAversion (card H2, 2026-11-11, INI-only, default ON): a managed follower who carries the Conjurer or Healer class
    //     passive gets a Harbinger ch.32 aversion claim (ABI v41): when a foe's target selection lands on him, the foe picks its next
    //     best valid target instead in a share of time equal to the weight (apmf/AversionClaims.cpp). fAversionConjurer /
    //     fAversionHealer = the class weight, 0..0.95 (0 = that class files nothing); a mastered, unequipped passive gives none (equipped class only).
    //     Inert without the class add-on ESL, without Harbinger ABI >= 41, or when its seats refused.
    inline std::atomic<bool>  g_classAversion{ true };
    inline std::atomic<float> g_aversionConjurer{ 0.25f };
    inline std::atomic<float> g_aversionHealer{ 0.25f };
    //   Card C8 (class combat packages, 2026-11-11), all INI-only. bClassStyles (default ON): a follower with a TIER 2+ class
    //     equipped fights on that class's own per-stance CSTY (MFO_Classes.esl) instead of MFO_*Style (CombatStyle.cpp); tier 1 and
    //     classes OFF are unchanged. bClassAttackMix (default ON): the class's ch.18 power-share ceiling / floor as a Harbinger
    //     kIntent_AttackSelection claim, ABI >= 34 (apmf/AttackMix.cpp). fClassLeashMult (default 0.5): the factor on the confidence
    //     leash radius for a class flagged kShortLeash / kNearPlayer (never below fLeashMin). bAttackMixProbe (default OFF): one
    //     "[mix]" state line per claimed follower every 30 s.
    inline std::atomic<bool>  g_classStyles{ true };
    inline std::atomic<bool>  g_classAttackMix{ true };
    inline std::atomic<float> g_classLeashMult{ 0.5f };
    inline std::atomic<bool>  g_attackMixProbe{ false };
    //   bSneakInCombat (card G1, DEV SWITCH, INI-only, default OFF): act.sneak may hold its Harbinger ch.3 stance claim while
    //     the follower is IN COMBAT. Off = a follower in combat files no sneak claim and a standing one is released (the
    //     out-of-combat road is field-proven, the in-combat one is not, principle 5). The [sneak] lines in MFO.log show
    //     the claim filed, IsSneaking true / false, every re-file and the release, so one field run proves the road.
    inline std::atomic<bool>  g_sneakInCombat{ false };
    //   bClassCoSaveSelfTest (class update C3, DEBUG, INI-only, default OFF): at every game load, round-trip a synthetic class
    //     state (every field, stored gambit tables included) and then the loaded state through the 'MCLS' codec in memory and log
    //     PASS / FAIL with the first mismatch. Pure memory, writes nothing to the save or the world.
    inline std::atomic<bool>  g_classCoSaveSelfTest{ false };
    // The ONE place the iErrandMinSellGold / iErrandMinPurse defaults live: the initializers here, Config.cpp's reset, and IAUS town's INI seeding
    // (logistics/TownPlan.cpp Town::MinSellGold / MinPurse: "changed from the default" is read against these) all use them (town-t1 review F4).
    inline constexpr int      kErrandMinSellGoldDefault = 100, kErrandMinPurseDefault = 200;
    inline std::atomic<int>   g_errandMinSellGold{ kErrandMinSellGoldDefault };
    inline std::atomic<int>   g_errandMinPurse{ kErrandMinPurseDefault };
    inline std::atomic<float> g_errandSettleSec{ 10.0f };
    inline std::atomic<float> g_errandCooldownSec{ 120.0f };
    inline std::atomic<float> g_errandMaxGameMin{ 120.0f };
    //   fErrandTradeRealSec (2026-10-26, INI-only): REAL seconds an OFF-SCREEN (simulated) errand spends at the vendor, scaled by the live
    //     timescale onto the game clock (default 8, about the on-screen give beat + trade); the walk there and back is distance / 150 u/s in real
    //     seconds with a ~2 s real floor, scaled the same way. iErrandTradeGameMin (R1b) is still READ (so an old INI parses) but no longer used:
    //     a flat game-minute cost made a 500 u walk 4x and a trade ~8x slower than the same errand on screen at the stock timescale.
    //   (The design's H1(a) hold package, bErrandHoldPackage, is NOT built: it needs a new PACK record and the passive
    //     [errand-pos] drift line decides whether it is needed at all, principle 5.)
    inline std::atomic<int>   g_errandTradeGameMin{ 10 };   // legacy key, read and ignored (see fErrandTradeRealSec)
    inline std::atomic<float> g_errandTradeRealSec{ 8.0f };
    //   TOWN PHASE 2 R8 (smithing / tempering errands, INI-only; features ship ON):
    //     bErrandSmith: a follower with a worn weapon/armor piece his Smithing can temper higher takes the materials and the
    //       work into his town trip (a smith stop: sharpening wheel / armor table). 0 = no smithing errand, no material wishes.
    //     iSmithWorkGameMin: game minutes the work takes at the station (off screen it is the SMITH_SIM stage's time cost).
    //     bErrandSmithFurniture: 1 = offer the station's furniture animation through Harbinger (probe P-SMITH-1);
    //       0 = do the work without it.
    inline std::atomic<bool>  g_errandSmith{ true };
    inline std::atomic<int>   g_smithWorkGameMin{ 20 };   // legacy key, read and ignored (see fSmithWorkRealSec)
    //     fSmithWorkRealSec (2026-10-26, INI-only): REAL seconds the smithing work takes at the station (on screen and as the SMITH_SIM stage), scaled by the
    //       live timescale off screen. Default 60 = what the old 20 game minutes took at the stock timescale (20), so the on-screen pace is unchanged.
    inline std::atomic<float> g_smithWorkRealSec{ 60.0f };
    inline std::atomic<bool>  g_errandSmithFurniture{ true };
    //   OFF-CLASS STORAGE (feat/offclass-storage, ClickUp 86e3t212u; INI-only, features ship ON):
    //     bOffClassStorage: a piece the sale path would sell that belongs to a class he MASTERED or one ahead on his own tree line
    //       (weapons, shields, armor) goes to a storage chest instead when the economy says keeping it beats selling it, and comes
    //       back on a class change or when it beats what he carries. The chest is the followers' OWN MFO chest (MFO.esp 0x919,
    //       marth 2026-11-13), reached from anywhere. Needs the class add-on and the current MFO.esp.
    //       0 = everything sells as before (stored pieces stay in the chest; their entries are kept for when it is turned back on).
    inline std::atomic<bool>  g_offClassStorage{ true };
    //   TOWN PHASE 2 R7 (inn + temple, all INI-only; logistics/ErrandRest.cpp):
    //   bErrandInn: the inn is the LAST stop of every trip (default ON). He buys a small food stock, eats a meal, and STAYS at
    //     the inn (resting, sitting, sleeping at night) until the player leaves town (marth 2026-10-19), or combat starts.
    //   iInnMeals: meals he eats at the inn (default 1). iInnFoodStock: foods he carries after the inn (default 3, bought at the
    //     innkeeper; the combat-start eating is a separate behaviour, not built). iTempleGameMin: game minutes an OFF-SCREEN temple
    //     visit takes (default 10).
    inline std::atomic<bool>  g_errandInn{ true };
    inline std::atomic<int>   g_innMeals{ 1 };
    inline std::atomic<int>   g_innFoodStock{ 3 };
    inline std::atomic<int>   g_templeGameMin{ 10 };   // legacy key, read and ignored (see fTempleRealSec)
    //     fTempleRealSec (2026-10-26, INI-only): REAL seconds an OFF-SCREEN temple visit takes (TEMPLE_SIM), scaled by the live timescale. Default 12: the
    //       on-screen prayer is a walk, a ~2.5 s kneel hold and the shrine activation, about this long; no on-screen clock exists to measure it against.
    inline std::atomic<float> g_templeRealSec{ 12.0f };

    // §HMS class-redistribution (v1.0.68). On level-up MFO measures the engine's
    // per-level Health/Magicka/Stamina award and re-grants it reshaped to the
    // follower's class profile (mage -> Magicka, archer -> Stamina, warrior ->
    // Health), with an off-class SKEW toward a pool the follower actually
    // exercises in battle. This is the MAIN-MFO source of truth for the feature
    // (ProgAllocator::RecomputeHMS reads these, NOT the addon g_econ path).
    //   bHmsRedistribute (default ON): the whole feature's master switch. OFF =
    //     no measure, no write -- vanilla per-level HMS stands untouched.
    //   fHmsSkewMax: the skew ceiling as a FRACTION of each level's HMS budget
    //     (0.20 = at most 20% pulled from the class-primary pool toward the
    //     exercised off-class pool). The MCM slider stores it as a PERCENT
    //     (0-100); Config::ReadFile scales /100 into this fraction.
    inline std::atomic<bool>  g_hmsRedistribute{ true };
    inline std::atomic<float> g_hmsSkewMaxFrac{ 0.20f };
    //   bHmsCapToPlayerTotal (default ON, INI only, ClickUp 1dfcuabc4dv, marth
    //     2026-11-01): a follower's held H/M/S TOTAL never exceeds the player's base
    //     H+M+S total as sampled at each player level-up (never per poll, so a
    //     temporary dip or rise does not move it); a save above it is swept down on load
    //     (ProgAllocator::RecomputeHMS, progression/Hms.cpp). OFF = no cap, the
    //     adopted total is kept as before.
    inline std::atomic<bool>  g_hmsCapToPlayerTotal{ true };

    // #21 SELL-side pricing/bypass (INI-only advanced settings, NO MCM control --
    // deliberately, to avoid toggle-linkage churn). All gated under bEconomy.
    //   bSpeechPricing (default ON): the follower's OWN barter prices -- Speech via the real
    //     GMSTs plus his buy/sell price perks -- on BOTH sides (logistics/Pricing.h, town
    //     phase 2 R2). OFF: base value both ways.
    //   bMerchantPerkBypass (default ON): a follower who holds the merchant perk
    //     (xMerchantPerkID) may sell items OUTSIDE the vendor's normal buy filter
    //     (the vanilla Merchant/Salesman "sell anything" perk), mirroring the
    //     player. OFF: only the vendor's VEND-filtered categories sell.
    //   xMerchantPerkID: the "sell anything" perk FormID. Default 0x00058F7A =
    //     vanilla Merchant (this modlist's Ordinator "Salesman"), Skyrim.esm index 00.
    inline std::atomic<bool>          g_speechPricing{ true };
    inline std::atomic<bool>          g_merchantPerkBypass{ true };
    inline std::atomic<std::uint32_t> g_merchantPerkID{ 0x00058F7A };
    //   iFencePerkID (town phase 2 R6, INI-only): the perk a follower must own before a town errand visits a FENCE (a vendor
    //     faction that buys only stolen goods). Default 0x00058F79 = vanilla "fence" (Skyrim.esm). The fence's own conditions
    //     (e.g. Tonilia: the Thieves Guild stage) must ALSO pass. Stolen goods sell ONLY to a fence. Hex ok.
    inline std::atomic<std::uint32_t> g_fencePerkID{ 0x00058F79 };

    // #21 MAGE DRESS-UP toggles (govern the mage clothing/jewelry APPAREL path, in
    // BOTH loot and economy-buy). These are independent of the economy master --
    // bMageWearRobes gates looting robes too.
    //   bMageWearRobes (DEFAULT ON): a caster/mage-build follower wears the school
    //     clothing + jewelry dress-up (with the villain blacklist + strict sub-
    //     toggle). OFF: a caster is treated like any other class for apparel and
    //     picks/buys real ARMOR by rating instead (no clothing/jewelry dress-up).
    //     It gates APPAREL only -- the mage still keeps its weapon contract and
    //     still buys/learns tomes.
    //   bMageApparelStrictSchool (DEFAULT OFF): when set, an ENCHANTED apparel piece
    //     is only taken/bought if it fortifies one of the follower's top-2 magic
    //     schools; plain clothing / non-school jewelry is unaffected (so a slot is
    //     never left bare). OFF: pure value-driven (wear the most expensive piece).
    inline std::atomic<bool>  g_mageWearRobes{ true };

    // bWearHelmets (DEFAULT ON, ClickUp 86e3phy41, marth 2026-10-12): the GLOBAL "Wear helmets"
    //   switch. OFF = a follower does not loot or buy helmets (town errands included), MFO never
    //   picks one to wear, under Harbinger's equip authority a helmet is left out of the declared set
    //   (so the seat refuses its re-equip; MFO does not unequip a worn one), and carried helmets are
    //   kept, never sold. A per-follower board override (FollowerState::helmetOverride) wins over it;
    //   read through Logistics::WearsHelmets. A helmet = Logistics::IsHelmetPiece (keywords).
    inline std::atomic<bool>  g_wearHelmets{ true };
    inline std::atomic<bool>  g_mageApparelStrictSchool{ false };

    // bMeoAwareGems (DEFAULT ON, fix/gem-picker 2026-11-30: features ship on): "MEO aware followers." Layers effect-aware gem
    // optimization on top of the always-on gem CONSERVATION reconcile (a follower
    // re-sockets a loose gem back into his own worn gear). ON: the follower knows
    // gem effects, picks the best gem per empty socket (class-appropriate) and swaps
    // up a socketed gem a better loose gem beats. OFF: conservation still runs -- a
    // loose gem is simply socketed into any empty socket. Both tiers need MEO ABI v3
    // and no-op without it.
    inline std::atomic<bool>  g_meoAwareGems{ true };

    // AUTO-RETREAT (combat-sense 3, the outnumbered DEFAULT rule). ON by default
    // (marth): a follower who is badly outnumbered/hurt (confidence below the 0.25
    // floor -- foe count feeds confidence) AND far from you in combat falls back to
    // your side under kIgnoreCombat travel. This is the one place MFO acts without
    // an authored rule; the MCM toggle is the override (turn OFF to require an
    // authored fall-back rule instead). Not once per fight: after a retreat ends
    // (or a fill is declined) a cooldown gates the next one, and after arrival
    // he STAYS at your side while the fight's confidence is still under the
    // floor (Scheduler.cpp kRetreatCooldown* / kRetreatStayMax). bAutoRetreat.
    inline std::atomic<bool>  g_autoRetreat{ false };

    // ENGAGE ON SIGHT (ClickUp 86e3errnu, 2026-09-25): the hidden, built-in
    // out-of-combat gambit "nearest visible enemy". Not a Gambit record, not in
    // the board list, not editable. While the party is out of combat (logistics
    // included) a follower who SEES a foe (Sightline VISIBLE) inside the leash
    // (Confidence::LeashRadius, measured from the player) enters combat against
    // the nearest one through Harbinger ch.21 (kIntent_CombatEntry, ABI v14).
    // No MFO direct road: Harbinger absent / older than v14 = inert. Runs only
    // whether or not g_autoRetreat is on (marth 2026-10-11: run it without retreat; it used to need it, as a follower who starts a fight could break it
    // off). EngageOnSight.cpp. bEngageOnSight (default OFF).
    inline std::atomic<bool>  g_engageOnSight{ false };
    // JOIN PARTY FIGHTS (ClickUp 1dfcuabc4du, marth 2026-11-01): while the PARTY is in combat and a follower is not,
    // he joins the nearest foe that is fighting the party, and a stale far entry / pin is re-pointed
    // (EngageOnSight::ServiceInFight). NOT gated by bEngageOnSight (the player is in combat first). bJoinPartyFights (default ON).
    inline std::atomic<bool>  g_joinPartyFights{ true };
    // Whether the gambit also fires while the PLAYER is sneaking (marth's open
    // question -- default NOT: a sneaking player is choosing not to fight yet).
    // bEngageOnSightSneaking (default OFF).
    inline std::atomic<bool>  g_engageOnSightSneaking{ false };
    // The REACTION distance (marth 2026-09-26): an engage-on-sight candidate must be
    // within min(leash-from-player, this) of the FOLLOWER -- how far he spots and
    // charges. The leash-from-player test on the enemy stays as it is.
    // fEngageOnSightRange (default 2000 units, MCM 500-4000 step 100).
    inline std::atomic<float> g_engageOnSightRange{ 2000.0f };
    // NEVER-ENGAGED-PROACTIVELY list (marth 2026-10-12): giants, mammoths, carriage drivers,
    // ferrymen and non-combatant servants. A comma-separated list of FACTION or RACE forms,
    // each `Plugin.esp|0xLOCALFORMID` (load-order safe) or an EditorID; resolved ONCE by
    // EngageOnSight on first use (a restart picks up an edit). sEngageOnSightSkip. The default
    // is every vanilla FormID found by the 2026-10-12 LoreRim scan (EngageOnSight.cpp).
    inline std::mutex   g_engageOnSightSkipMx;
    inline std::string  g_engageOnSightSkip =
        "Skyrim.esm|0x4359A,Skyrim.esm|0x4359B,Skyrim.esm|0x131F9,Skyrim.esm|0x131FF,"   // Giant/Mammoth faction + race
        "Skyrim.esm|0x17F04,CFTO.esp|0xAA05,Dawnguard.esm|0x16849,"                      // carriage system, Kmod carriage, ferry system
        "Skyrim.esm|0xB2D37,"                                                             // Blackreach falmer servants (FSLE)
        "HearthFires.esm|0x7890,WaitCarriageInns.esp|0x847,CFTO.esp|0xDA68B,Skyrim.esm|0xDDDA8,"   // other carriage drivers
        "Hendraheim - Tweaks and Enhancements.esp|0x9B1,"                                 // Hendraheim carriage driver
        "Skyrim.esm|0xCD131,Skyrim.esm|0xA3909,Skyrim.esm|0xC2473,Meridia.esp|0x1B23C,"   // castle / palace / Dragonsreach / Meridia servants
        "Hendraheim - Tweaks and Enhancements.esp|0xC1C,Hendraheim - Tweaks and Enhancements.esp|0xC1D,"   // Hendraheim servant, cleaner
        "Skyrim.esm|0x51596,Skyrim.esm|0x522B6,"                                          // merchants, generic crime-faction townsfolk
        "Skyrim.esm|0xAA784";                                                             // prisoners / trapped animals

    // MAGIC LOADOUT (v1.0.29). A magic-user follower -- anyone with at least
    // one ENABLED cast gambit; role is GAMBIT-DRIVEN here, never skill-guessed
    // -- loots the gear a mage actually wants: enchanted apparel that boosts
    // his most-cast school (a Destruction robe for a destruction mage, judged
    // by school match then fanciness, never by the armor-rating gate that
    // can't see rating-0 clothing), plus ONE one-handed melee backup for when
    // his magicka runs dry -- vanilla AI draws a weapon at zero magicka, and a
    // caster with nothing to draw just swings fists. Master switch for both;
    // OFF restores the old rating-only loot for everyone. bMagicLoadout.
    inline std::atomic<bool>  g_magicLoadout{ true };
    // The mage backup is DAGGERS ONLY by default (a dagger reads as a caster's
    // sidearm; a looted war axe turns him into a bad warrior). OFF opens the
    // backup to the best of ANY one-handed weapon. bMageDaggersOnly.
    inline std::atomic<bool>  g_mageDaggersOnly{ true };

    // #62 BEAST-RACE HEAD FIX, DEFAULT ON -- a debug kill-switch (INI-only, like
    // bWeaponStyleControl). Beast-race followers (Khajiit/Argonian, incl. custom
    // ones like Inigo) go HEADLESS when MFO equips looted gear on them: beast head
    // parts attach during the full 3D build, not during a scripted armor-addon
    // swap, so the head is left detached. When ON, MFO forces a 3D rebuild
    // (Actor::DoReset3D) on the MAIN thread right after equipping on a beast-race
    // follower, which reattaches the head. Beast-gated so human followers never
    // eat the rebuild. Set bBeastHeadFix = 0 in Data/SKSE/Plugins/MFO.ini to
    // disable (e.g. if the rebuild's 1-frame refresh is unwanted). See Logistics.cpp.
    inline std::atomic<bool>  g_beastHeadFix{ true };

    // LOW-POWER POTION FLOOR (marth: "ignore low power potions entirely, loot
    // strongest to weakest"). A restore potion whose magnitude is below this is
    // never looted; the rest are taken strongest-first. 0 = AUTO -- use the floor
    // derived from the load order's weakest restore tier (Logistics::
    // ComputeWeakPotionFloor). A positive value is an explicit magnitude floor
    // across all restore types. Fortify/cure potions are never filtered. iMinPotionMag.
    inline std::atomic<int>   g_minPotionMag{ 0 };

    // HARD CEILING on the walk-to-loot distance (units). The real limit is the
    // confidence LEASH (walkLimit = min(leash, this)); this is only for anyone
    // who wants to clamp the walk BELOW the leash. Default high so the leash
    // rules -- the old fixed 768 hid most in-leash bodies (deck: 6 eligible, only
    // the 2 inside 768 ever attempted). fTravelRadius.
    inline std::atomic<float> g_travelRadius{ 4096.0f };

    // LOOSE-ITEM PICKUP DISTANCE (fLooseAcquireDist). A loose world item (gold/
    // ammo pile) is acquired by dispatching ObjectReference.Activate, which the
    // ENGINE runs regardless of physical reach -- so a follower who walked as
    // close as the navmesh allows and STALLED short of a corpse's arm's-reach
    // (kArrivalDist 200) still grabs it. Bigger than kArrivalDist because the
    // navmesh often ends well off a pile sitting on a table/shelf (marth field
    // report: Xelzaz stalled ~221 from reachable gold and never triggered the
    // grab). Corpses still need real arm's reach (a transfer, not an Activate),
    // so this is LOOSE-only. Tune up if piles beyond this still get skipped.
    inline std::atomic<float> g_looseAcquireDist{ 300.0f };

    // BATCH EXCURSION (walk-to-loot batching). A follower stays CLAIMED (loot
    // quest at priority 60) across multiple corpses instead of returning to the
    // player between each, retargeting closest-first. Two bounds:
    //  - fBatchLinger: DEAD since 11-17c -- TravelIntent::lingerUntil is still written but
    //    nothing reads it; the hold before a release is LootTuning::batchHoldMinSec (one
    //    rescan after the minimum dwell, Service.cpp Holding block). The key stays for the INI.
    //  - fExcursionMax: whole-excursion hard cap (seconds). The follower returns
    //    to the player after this no matter what, so a batch can't run away.
    // (No batch-size/leg count and no separate "zone" radius: the confidence
    // leash IS the zone, and a time cap subsumes a leg cap -- fewer knobs.)
    inline std::atomic<float> g_batchLinger{ 1.5f };   // perf pass: was 4.0 -- snappier retarget between corpses
    inline std::atomic<float> g_excursionMax{ 60.0f };

    // WALK-TO-LOOT GAIT (task 16, ENGINE_NOTES §0.35). The travel package's
    // PKDT byte 6: 0=Walk, 1=Jog, 2=Run, 3=FastWalk. Meaningful ONLY because
    // the ESP ships the 0x2000 Preferred-Speed-enable flag (v0.8.3) -- without
    // it the byte is inert (measured: 4,386/4,502 flagless vanilla PACKs carry
    // an inert 2). Applied to the live TESPackage record by Gait::Apply(),
    // which runs at the end of every Config::Read() -- NOT read per-tick, so
    // it is derived engine state, not a live atomic. iTravelGait.
    // THIS ATOMIC IS THE ENGINE BYTE; THE INI VALUE IS THE MCM OPTION (field
    // 2026-09-29): the stored iTravelGait is 0=Walk 1=Jog 2=Run in speed order,
    // mapped at parse to engine Walk / FastWalk / Jog (Config.cpp's
    // GaitEngineFromSetting, which carries the why and the legacy-value rule).
    // Default: MCM "Run" (stored 2) = engine Jog (1). Engine Run is no longer
    // reachable from the MCM.
    inline std::atomic<int>   g_travelGait{ 1 };   // engine Jog = MCM "Run" (the default)
    // mfo-273 (marth 2026-10-26: "town walking speed, separate from regular looting"): the TOWN ERRAND walk gait, iErrandGait. Same MCM option scale
    // (0=Walk 1=Jog 2=Run) and the same GaitEngineFromSetting mapping as iTravelGait; this atomic is the ENGINE byte too. Read by the errand ch.19
    // claims (apmf/ErrandClaims.cpp TravelFlags) ONLY; looting keeps g_travelGait. Default = the loot default (MCM "Run" = engine Jog) so nothing
    // changes until it is set.
    inline std::atomic<int>   g_errandGait{ 1 };

    // NAVMESH GATE (units). Before dispatching a walk, MFO checks the nearest
    // navmesh vertex to the loot ref; if it's farther than this, the ref is
    // OFF the navmesh (a corpse clipped into geometry / on furniture) and the
    // Travel package could never path to it -- skip it before he freezes. 300
    // ~= kArrivalDist + half a large floor triangle edge, since nearest-VERTEX
    // overestimates nearest-surface. Raise if reachable bodies get skipped.
    inline std::atomic<float> g_navmeshGate{ 300.0f };

    // THE CONFIDENCE LEASH (DESIGN core tenet). How far from the PLAYER a
    // follower will range to engage/loot is not fixed -- it scales with the
    // follower's confidence to survive alone (Confidence::Of). Bold in an easy
    // fight (leash -> max, pushes ahead), cautious in a hard one (leash -> min,
    // falls back to the player). These bound that leash, in game units.
    // Units: 1 ~= 1.4cm, ~70/m; a room ~600-1000, an exterior cell 4096. So the
    // scared floor is ~one room and the confident ceiling is several rooms.
    inline std::atomic<float> g_leashMin{ 512.0f };    // scared: ~one room from the player
    inline std::atomic<float> g_leashMax{ 4000.0f };   // confident: several rooms, near a full cell
    // Held-heal approach (Harbinger ch.24, ABI v19; apmf/CombatApproach.cpp): the radius R a follower
    // whose heal is held behind a wall closes to around the recipient. fHealApproachRadius, game units.
    inline std::atomic<float> g_healApproachRadius{ 384.0f };
    // TAUNT (slice S2, Docs/TAUNT-DESIGN.md, ClickUp 86e3g6duw; Taunt.cpp). fTauntDuration = how long a taunted foe
    // stays pinned to the taunter, seconds (MCM slider 5-60, default 15). fTauntRadius = how far from the taunter an
    // extra foe may be (INI-only, units, default 1024). iTauntMaxFoes = foes per taunt INCLUDING the chosen one
    // (INI-only, default 4 = the chosen foe plus up to 3).
    inline std::atomic<float> g_tauntDuration{ 15.0f };
    inline std::atomic<float> g_tauntRadius{ 1024.0f };
    inline std::atomic<int>   g_tauntMaxFoes{ 4 };
    // Combat chase radius (#22): how far from HIMSELF a follower engages a foe,
    // confidence-scaled. Floor well above melee so he always fights an adjacent
    // foe; ceiling lets a bold follower range the field. Stops the distance-blind
    // "attack the weakest" from marching him across a pack.
    inline std::atomic<float> g_chaseMin{ 600.0f };    // scared: only what's on top of him
    inline std::atomic<float> g_chaseMax{ 3000.0f };   // confident: ranges across the field

    // Melee reach -- the power-attack RANGE GATE. How close a follower must be to
    // the CHOSEN foe before the "-> Power attack" action actually swings. A power
    // attack is a melee lunge, so firing "attackPowerStartInPlace" from range just
    // swings at air (marth, field: the follower power-attacked whenever ANY foe
    // blocked, at whatever distance). The action LATCHES the foe and the engine's
    // own combat AI walks him in (same approach plain Attack relies on); the anim
    // fires only once GetDistance(follower, foe) <= this. Two adjacent humanoids
    // read ~80-130u origin-to-origin, so ~200u leaves margin for the lunge without
    // swinging at a foe a room away -- matches the authored melee thresholds
    // (GAMBIT_FLOWS §3.2/3.3, 150/200u). fMeleeReach -- tunable by editing the
    // synced INI with no rebuild.
    inline std::atomic<float> g_meleeReach{ 200.0f };
    // act.block ([Evaluator] fBlockHoldSeconds, INI-only, 0.25..10, default 2.5): how long one "Block" gambit fire holds
    // the follower's guard up (Harbinger ch.31 kCombatMove_Block, ABI 43; the same clamp as Harbinger's own). The row's
    // cooldown (default 4 s on the class rows) is the time from one raise to the next.
    inline std::atomic<float> g_blockHoldSeconds{ 2.5f };

    // Which caster a gambit spell goes through. PROVEN 2026-07-21: NO source
    // animates -- kLeftHand/kRightHand/kOther were all tried in the field and
    // behave like kInstant (ENGINE_NOTES §0.10). Kept configurable because it
    // costs nothing and the next engine question may need it; defaulted back to
    // 3 (kInstant), which at least names what actually happens.
    inline std::atomic<int>   g_castSource{ 3 };


    // Reset-then-parse both files, seed then MCM. Safe to call repeatedly.
    // Called at kDataLoaded AND on Journal-Menu (MCM) close -- Diagnostics'
    // MenuSink re-reads so MCM edits apply on closing the menu, not at next
    // load. NOTE: settings read live from these atomics take effect
    // immediately; a setting mirrored into derived UI state (g_showHud ->
    // Board's g_hud) must be RE-APPLIED after Read() by whoever re-reads.
    void Read();

    // MCM migration self-heal: ensure the MCM Helper store (Data/MCM/Settings/
    // MFO.ini) has every ModSetting key, appending any a mid-playthrough update
    // added so its toggle binds on an EXISTING save (MCM Helper does not seed
    // missing keys). Call ONCE at kDataLoaded, BEFORE Config::Read and before MCM
    // registration. Idempotent + degrades safely; see the .cpp for the key table.
    void EnsureMcmDefaults();

}
