# MFO — Engine Notes

Engine mechanisms MFO depends on, and how much each is actually trusted.

**Read this before any native work.**

**HEADER CORRECTED 2026-09-07.** This paragraph used to say *"MFO has proven
nothing in-game"*, written in July 2026 before MFO had shipped anything. That
statement is now false and was false for months: **more than forty `PROVEN (MFO)`
sections follow it**, each with a date, a game version and an observed symptom,
and two months of field sessions on the deck behind them. It stayed because
nobody re-read the top of the file after adding to the bottom — the exact failure
`#49`/`#68` are about. The original caution was right about one thing and it
still stands: **the status on each entry is the most important field on it**, and
an entry with no date and no symptom is a design note, not a proof.

So this is both a **research ledger** and a proof record. Every entry carries a
status, and the status is the most important field on it.

| Status | Means | Trust |
|---|---|---|
| **PROVEN (sibling)** | Shipped and field-validated in MRO / MEO / MAO. Cited. | Build on it |
| **RESEARCHED** | Mapped from a primary source (SKSE64 `Actor.psc`, PapyrusUtil, po3, a reference repo) but **never run by anyone in this family** | Design against it; verify before relying |
| **UNKNOWN** | Named, not investigated | Do not plan around |
| **PROVEN (MFO)** | Validated in-game by MFO, with date, game version, and observed symptom | Build on it — 40+ entries below, Jul–Sep 2026 |

**PROVEN (MFO) — first entries below, from the 2026-07-21 session.** The
promotion protocol is §10.

---

## 0. PROVEN (MFO) — validated in-game

### 0.1 Follower detection via `IsPlayerTeammate` + `ProcessLists`
**2026-07-21, game 1.6.1170, MFO 0.0.1, `custom-modlist`/Requiem.**

Observed: a Bruma Guard set to `setplayerteammate 1` appeared within one 2 s
refresh as `[follower] + 1008B402 Bruma Guard (teammate)`; `setplayerteammate
0` produced `[follower] - 1008B402 (record and Rapport retained)`; re-setting
it re-added the same FormID. Cycled three times, deterministic each time.

Proves: the `highActorHandles` sweep filtered by `IsPlayerTeammate` detects
and un-detects reliably, `ActorHandle` round-trips without a stale resolve,
and dismissal is **non-destructive** — the record persisted in the STORED
list across all three cycles.

### 0.2 Form resolution and the power grant
**Same session.** `[forms] resolved MFO_FieldOrdersPower -> FE08F801` and
`MFO_GrantedSpell -> FE08F802` — note **`FE08`**, i.e. the ESL slot, which
also confirms the TES4 `0x200` flag and the `0x800`–`0xFFF` band are correct
end-to-end. `[setup] granted Field Orders power` fired once and the power was
usable, which proves **SPIT type 3 is right for a castable lesser power**.

### 0.3 The quirk table degrades correctly on an absent plugin
**Same session.** `[follower] quirk table: 0 active, 2 inactive (of 2)` —
Vilja/Tindra are not in this load order, and the absence was logged at info
without a single error. Proves the DYNAMIC_OR_DROP handling: an absent plugin
is normal, not a fault.

### 0.4 `TESSpellCastEvent` fires for a lesser power
**Same session.** Nine `STATE REPORT (power)` blocks, one per cast. Proves
the opener mechanism M7's board depends on.

### 0.5 Rapport crediting works end to end
**2026-07-21, game 1.6.1170, MFO 0.4.1.** Six kills with follower Cosnach
(`000198FA`) present: each logged `+1.0 (standard) -> N`, rapport climbing
1→2→3→4→5→6, exactly one award per kill. `TESDeathEvent`'s double-fire is
correctly guarded (no +2), the follower-shared gate credits, and kills before
recruitment credited nobody (correct). **This is the first time any of Rapport
has executed.** Still untested: the boss/dragon multipliers landing on the
right actors (see the boss-detection correction, §0.7), and rank-threshold
crossings.

### 0.6 RETENTION — CLOSED BY READING THE SOURCE, not by testing (2026-07-22)

**ANSWER: commanded targets are NOT sticky. The engine re-picks every combat
update.**

This is stated outright by the reference implementation: SmartTargetingNPC hooks
`Character::UpdateCombat` and rewrites `currentCombatTarget` /
`targetHandle` **after every single call**, because a one-shot write is
overwritten by the engine's own re-pick. That is its entire design premise.

**Nothing needed to be measured.** MFO's hook is correct *because* targeting is
not sticky — re-asserting at the engine's cadence is the mechanism, not a
workaround for it. §4.7's "does our target stick?" was answered in a public
source file the whole time.

**Cost of not looking: ~90 minutes of marth's play time**, across two sessions,
plus a probe, a crosshair sink, a hotkey and three builds — all to re-derive one
sentence. INVARIANTS #61.

The historical detail, kept because the confound is instructive:

### 0.6a (historical) the first retention test was confounded
**Same session, probe.** `StartCombat` held the commanded Boethiah Cultist for
7.0s with no defection — but **the cultist was the ONLY hostile present**
(marth's observation). Vanilla AI would have stuck to the only target
regardless, so this proves the engine keeps the *only* target, not that it
keeps *our commanded* one. **No evidence either way about the §4.7 model.**

To be meaningful the test must: (a) have **multiple** candidate hostiles, and
(b) command the follower onto one they are **not already fighting** — then see
whether our pick survives or the engine drifts back to its own. The v0.4.2
probe does exactly that (counts candidates, targets a non-current foe, and
says "inconclusive by construction" when only one exists). Until that runs in
a real multi-enemy fight, `StartCombat` retention is **UNKNOWN**, and §4.7
rests on nothing measured.

### 0.7 `EvaluatePackage()` NO-OPS when the package is unchanged — CONFIRMED
**Same session, probe.** `EvaluatePackage on Cosnach -> package 0005C84B ->
0005C84B (UNCHANGED)`. This is exactly the §4.5a hazard, now proven in-game:
re-evaluating when the same conditioned package would be chosen does nothing,
so **any native re-targeting will need the condition flicker** (set 0 →
evaluate → set 1 → evaluate). Promotes §4.5a rule 3 from RESEARCHED to PROVEN.

### 0.8 `CastSpellImmediate` applies the effect but plays NO ANIMATION
**Same session, probe + marth's report:** healing was cast (effect applied)
but the follower showed no casting animation. So `CastSpellImmediate` is a
**silent** effect application, not a visible combat action. Acceptable for a
self-heal; **not** acceptable as the primary "follower casts a spell at a foe"
verb, where a player expects to see it. The intended alternative
`DoCombatSpellApply` is Papyrus-only (§2.0), so a visible cast needs either VM
dispatch or `LaunchSpell` (po3) — an M5 verification-queue item, not a solved
one. **But test the cheap explanation first: §0.10.** This probe used
`kInstant`, which is by name the no-animation caster; a hand source may animate
and make both alternatives unnecessary.

### 0.9 `CastSpellImmediate` DOES deduct magicka — PROVEN 2026-07-21

**SETTLED for MFO's direct casts (2026-12-29, game 1.6.1170; MFO-B1192).**
The two readings are both right, for different casting types:
- **Fire and forget: the call takes nothing** (seen running: in the field
  `[cast]` lines the pool drop equals MFO's own deduct; read in the
  disassembly of 1.6.1170, 1.5.97 and 1.7.104: `CastSpellImmediate` sets state
  6 and never calls `SpellCast`, the only fire-and-forget pay path).
- **Concentration: the channel it leaves casting is paid by the engine** every
  frame at the engine cost E (seen running, `magicka.direct`: with MFO's deduct
  off and regeneration off, 37.7 magicka over 6.7 s, 97 % of E = 5.81/s).

So MFO's direct road deducts the full price for fire and forget, and price
minus E for a concentration while the channel is live
(`CostParity::DirectOwed`). A channel released inside MFO's prepaid first second
takes only the time it ran, so the settle takes the rest of E too
(`CostParity::SettleTake`); a heal is not started on a full recipient, whose
same-tick release leaves the engine no frame to take anything.
**marth's report:** firing a probe cast removed magicka from the caster.

This **refutes** the assumption carried into the M5 review. The reasoning there
was that `CastSpellImmediate` is the scripted/trap path — the same call MEO
uses for free follower-shares — and therefore a free cast. It is not.

Consequences, all favourable:

- DESIGN §5.3 ("competence is not permission") is **load-bearing, not
  decorative.** A gambit cast spends the follower's pool, so a caster with a
  heal rule genuinely runs dry and genuinely falls through to the rules below
  it. The resource economy the design assumes actually exists.
- MFO must **not** hand-write a deduction. The engine produces this state;
  writing it ourselves would double-spend (INVARIANTS #16).
- `Actuation::CastOn`'s pre-check against `CalculateMagickaCost` gates a real
  resource rather than being a tautology.

**RESOLVED 2026-07-21, and the answer matters:** the engine does **NOT** refuse.
marth cast repeatedly with no magicka — *unlimited* casting. So
`CastSpellImmediate` deducts while there is a pool to deduct from, and then
casts for free forever.

**MFO's own pre-check is therefore the ONLY gate that exists.** Not
belt-and-braces — the sole belt. `Actuation::CastOn`'s `CalculateMagickaCost`
comparison is what makes §5.3 true; delete it and every follower becomes an
infinite spell battery. The probe bypasses that check by design (it calls the
engine directly), which is exactly why it could demonstrate this.

### 0.10 Casting source does NOT explain the animation — HYPOTHESIS REFUTED 2026-07-21
**marth, all four sources fired from the probe:** `kLeftHand`, `kRightHand`,
`kOther` and `kInstant` **all cast with no animation.**

The hypothesis was that `kInstant` is by name the no-animation caster, so a
hand source would route through the animated path. It does not. The casting
source is not the variable — `CastSpellImmediate` is a silent effect
application *regardless* of which `MagicCaster` issues it.

`iCastSource` stays in the INI (it costs nothing and the next question may want
it) but is defaulted back to `3`/kInstant, which at least names what happens.

**A visible cast therefore still needs a different mechanism**, and §0.8's
options are back on the table unreduced: po3's `LaunchSpell`, Papyrus VM
dispatch of `DoCombatSpellApply`, or driving the animation separately via
`NotifyAnimationGraph` / an equipped-spell + AI-issued cast. All are their own
milestone. **This is the single biggest open problem in the mod** — the core
loop's most visible action currently has no visible action.

### 0.11 The populated co-save ROUND-TRIPS — PROVEN 2026-07-21, M1 CLOSED
**MFO 0.5.0, game 1.6.1170.** A save carrying Cosnach at rapport 5 was reloaded:

```
[cosave] loaded 1 follower(s); dropped 0 unresolvable actor(s), 0 unresolvable
override(s); disabled 0 rule(s) with missing targets; 0 id collision(s)
000198FA Cosnach   rapport 5  rank 1  slots 2c/1l
```

Rapport survived, the FormID resolved, nothing was dropped or disabled. This is
the **highest-blast-radius subsystem in the mod** — the "mod ate my save" class
— and it had been reviewed four times but never executed end to end. It is now
proven. **M1 is closed.**

Still untested within it: load-order remap (test A) and the downgrade guard
(test B), both of which need a deliberately perturbed load order.

### 0.12 `StartCombat` (po3 relocation) did NOT take — 2026-07-21
`[probe] StartCombat (nearest foe) on Cosnach -> OK (target Fox at 2792u, 4
candidates -- valid: commanded onto a foe they were NOT fighting)` was followed
0.4 s later by `Cosnach now on <none>` and then `NEVER ENTERED COMBAT --
StartCombat did not take`.

The call returned without error and had **no effect**. Note the earlier §0.6
session *looked* like it worked, but that was the confounded single-target
case. With a proper multi-candidate setup the honest answer is that the
relocation either resolved to the wrong function, needs different arguments, or
the engine rejected the target at 2792u.

**§4.7 standing orders rest on nothing.** Not building the target latch was the
right call.

### 0.13 THE CAST FLOW — why nothing animates, from the engine side (2026-07-21)

> **PARTLY SUPERSEDED (2026-09-06).** The analysis of the engine's own cast
> flow below still holds. Its conclusion — that MFO cannot get an animated
> cast — does NOT: with APMF's four `CombatMagicCaster` seats + `CheckShouldEquip`
> standing, the AI's discretion is answered and animated casts fire (17 animated
> offense fires in the 2026-09-06 deck session). See §0.41–§0.45 and
> `Docs/CAST-DELIVERY.md`.

Researched from primary sources after marth asked why this had not been done.
It had not, and that was a process failure: the animation problem was declared
"the biggest open problem in the mod" on the strength of guessing, without
reading the engine surface or looking at mods that already solved it.

**`MagicCaster` is a state machine, and `CastSpellImmediate` skips it.**

```
RequestCastImpl -> StartChargeImpl -> StartReadyImpl -> StartCastImpl -> FinishCastImpl
```

with `SetCurrentSpell(MagicItem*)`, `desiredTarget` (an ObjectRefHandle),
`castingTimer`, `currentSpellCost` and a `state` enum as members.

**And `ActorMagicCaster` inherits `SimpleAnimationGraphManagerHolder` AND sinks
`BSAnimationGraphEvent`.** That is the whole answer: an actor's caster is
*driven by the animation graph*. The animation is not a decoration on the cast
— the animation IS what advances the cast. `CastSpellImmediate` is the "apply
this now, from anywhere, no actor required" path (traps, scripts, enchantments)
and it necessarily bypasses the graph, which is why no `CastingSource` argument
could ever have made it animate. §0.10's refutation was predictable from the
class declaration.

**Prior art, and it points the other way.** [Dynamic Animation
Casting](https://github.com/LXIV-CXXVIII/DynamicAnimationCasting) and [Payload
Interpreter](https://github.com/D7ry/PayloadInterpreter) both cast from
animation events. DAC's call is *the same one MFO makes* -- 
`GetMagicCaster(kInstant)->Cast(spell, false, target, 1.0f, false, 0.0f, cause)`
-- deliberately using kInstant, because in DAC **the animation is already
playing** and the spell is applied to sync with it. Nobody tries to make
`CastSpellImmediate` animate. The pattern is: *animation first, effect second.*

(DAC also deducts its own costs via
`RestoreActorValue(kDamage, kMagicka, -cost)`, which is worth remembering
against §0.9.)

**What this means for MFO, and it is a design correction.** MFO was casting
*instead of* the follower. The doctrine in DESIGN §4.4 is to layer on top of
vanilla AI and never replace it -- and the vanilla flow is fully animated
already, because every enemy mage in the game casts with animation. The right
shape is to make the follower **want** to cast (equip/select the spell and let
combat AI drive it) rather than to reach in and apply the effect ourselves.
That is both the animated path and the one consistent with the mod's own rules.

Two candidate mechanisms, neither yet tested:
1. **Equip + let the AI cast.** `ActorEquipManager::EquipSpell` into a hand,
   `DrawWeaponMagicHands`, and let the combat controller fire it. Fully
   animated because it *is* the vanilla path. Less deterministic -- the AI
   chooses when, which is a feature under §4.4's layering doctrine and a
   problem under §4.3's one-rule-per-tick contract.
2. **Drive the caster state machine directly.** `SetCurrentSpell` + set
   `desiredTarget` + the `*Impl` sequence. More control, entirely unproven,
   and the `Impl` methods are virtuals whose preconditions are unknown.

**M4-style probe first, both mechanisms, before any design commitment.**

### 0.14 THE ATTACK VERB — found, with a shipped reference implementation (2026-07-21)

**`DoCombatSpellApply` is NOT a commanded animated cast.** It is the Papyrus
twin of `CastSpellImmediate`: an instant, silent effect apply. Three primary
sources, all local:

* Skyrim's own `Actor.psc`: `; Apply a spell to a target in combat`
* The Papyrus index positions it as the alternative to `Actor.AddSpell` — a
  *proc/apply* verb, not a cast verb
* Every shipped call site in ten modlists uses it that way, including
  **Bethesda's own Dawnguard** `DLC1dunHarkonShieldEffectScript` (instantly
  ejecting the player from a shield sphere) and a bow-draw self-stagger script
  that runs OUT of combat, where no animation is possible

**Papyrus cannot express commanded targeting AT ALL.** There is no combat-target
setter anywhere in `Actor.psc`, SKSE's additions, po3, or PapyrusUtil — only
`StartCombat`/`StopCombat` (entry/exit) and `GetCombatTarget` (a getter). The
target lives in `CombatController::targetHandle` and the actor's
`currentCombatTarget`: engine-internal data with no script binding.

That is why a survey of ten modlists found ZERO Papyrus attack commands, and
why "Swiftly Order Squad — Follower Commands UI" ships only Wait / Follow /
Inventory / Teleport. **Not convention — impossibility.** It also settles the
"should MFO grow a companion .psc?" question permanently: no. A script cannot
deliver the attack verb, and everything a script *could* deliver is reachable
from the DLL by VM dispatch with identical semantics.

#### The mechanism, and it is already installed on this machine

`Aggro Management in Skyrim` ships `SmartNPCTargetSelector.dll`, open source at
<https://github.com/RedyellowUnit/SmartTargetingNPC>, **running in LoreRim right
now**, tested by its author on 1.5.97 and 1.6.1170. It does exactly what MFO's
attack verb needs, for every NPC in the load order:

1. `write_vfunc` on `RE::VTABLE_Character[0]` index **`0xE4` (`UpdateCombat`)** —
   a VTABLE INDEX, not an AddressLib offset, so it does not drift across game
   versions.
2. Inside the hook, after calling the original: enumerate candidates from
   `combatGroup->targets` under `RE::BSReadLockGuard(combatGroup->lock)`, then
   write **both** `GetActorRuntimeData().currentCombatTarget` **and**
   `combatController->targetHandle` (plus `previousTargetHandle`).
3. **Only redirect when the engine already HAS a target.** If vanilla cleared it
   (target fled, undetected), respect that — this guard is what keeps the mod
   from fighting the engine's own validity logic.
4. Optional reinforcement: a call-hook on detection forcing the focus target's
   detection high and others low, which stops the AI drifting back via
   detection re-picks.

`actor->GetActorRuntimeData().combatController` reaches the controller directly;
`targetHandle` is at 0x2C, `previousTargetHandle` at 0x30, `combatGroup` at 0x00.

#### Consequences for MFO

* **Retention (§4.7) is a property of the MECHANISM, not the target.** The
  engine re-picks constantly — that is SmartTargetingNPC's whole premise — so a
  bare write from MFO's 7.5 Hz tick would drift in the gaps. The correct cadence
  is the engine's own: re-assert inside the hook, which is a handle
  compare-and-write, not a `StopCombat`/`StartCombat` reset (#22a preserved).
* **Do NOT hook the target selector.** `CombatTargetSelectorStandard` exists in
  NG only as a forward declaration — no vtable, no members. The post-`UpdateCombat`
  write achieves the same result with a published precedent.
* **KNOWN CONFLICT: SmartTargetingNPC itself.** LoreRim ships it, and it also
  steers follower targets via a hate table; its detection hook can suppress a
  follower's perception of MFO's chosen target. MFO must write only for
  followers under an active gambit latch, detect the DLL at startup, and say so
  in the log. TDM / SCAR / Valhalla / Precision / NPCsLearnToAim are all
  DOWNSTREAM consumers of the target and will simply act on MFO's choice.
* **Threading:** the hook body runs inside the engine's per-actor combat update,
  so writing there is safe by construction — but it READS MFO's latch, which is
  main-thread actuation state. That needs an atomics snapshot or a lock
  (INVARIANTS #4), designed before the probe, not after.

### 0.15 THE ANIMATION PATH — CONFIRMED IN THE FIELD (2026-07-22)

**marth, watching Cosnach with an MFO-equipped Heal Self:** *"he did actually
equip it and it seemed to instant cast and regular cast multiple times, he
managed to use 1000 magicka."*

**"Regular cast" is the animated one.** Both paths were visible in the same
fight and they look different:

| What was seen | Which path |
|---|---|
| **Regular cast** — the follower plays the casting animation | Their OWN AI firing a spell MFO put in their hand |
| **Instant cast** — the effect just happens | MFO's `CastSpellImmediate` fallback after the grace expired |

~1000 magicka spent confirms these were real casts arbitrated by the engine,
not free applies.

**So the architecture is right: MFO does not cast. It arranges the conditions
and the follower's own AI casts** — animated, magicka-arbitrated, correctly
aimed, because it IS the vanilla path. Three cast VERBS were refuted before
this (§0.8, §0.10, #56); the verb was never the missing piece. The
preconditions were: spell in hand (`Loadout`) plus a target.

**Still to settle:** the `[cast]` sink caught only ONE of those casts and
printed `?` for the spell, so the log cannot yet distinguish an AI-fired gambit
spell from the follower's own. Fixed by resolving as `TESForm` and flagging MFO
gambit spells explicitly. And the AI is ENTHUSIASTIC -- 1000 magicka is a lot of
casting, which is a balance question §5 will have to answer.

### 0.16 THE ANIMATED PATH IS AI-DISCRETIONARY — 2026-07-22

> **SUPERSEDED as a conclusion (2026-09-06), kept as the OBSERVATION.** "It
> cannot make them cast it" was true of MFO ALONE and is the correct reading of
> the v0.6.0 evidence below. It is no longer true of MFO + APMF: the seat model
> answers the AI's discretion at the point of decision instead of trying to
> override it afterwards. See §0.41–§0.45 and `Docs/CAST-DELIVERY.md`.

**MFO can put a spell in a follower's hand. It cannot make them cast it.**

v0.6.0 field session, Cosnach holding Heal Self (Rank I), a Requiem rank-1
restoration spell that heals very little: `[eval] fired rule 0 (act.cast_self)`
fired repeatedly across two fights, and **not one `*** MFO GAMBIT SPELL ***`
line appeared.** His own AI never chose to cast it. Every heal in that session
was MFO's silent fallback. marth: *"the heal is too weak to help him, and I
don't really see when he's casting it."*

The one AI-fired cast the sink caught was `Ale (00034C5E) formType=46` — a
potion he drank of his own accord, correctly reported as *not ours*.

**The consequence for the design, and it is not small:**

* **The RULE always fires.** `act.cast_self` executes whenever its condition is
  true, and the fallback guarantees the effect lands. Player sovereignty holds:
  a badly-chosen spell still runs (§4.3a), and MFO never second-guesses the
  list.
* **The ANIMATION does not always happen.** It requires the follower's combat
  AI to independently judge the spell worth casting. For a spell it does not
  value, MFO's silent path is what runs.

So §0.15's "the animated path works" is true and incomplete. It works **when
the AI agrees**. That is a property of the spell and the follower, not of MFO,
and it cannot be forced without going back to the refuted verbs.

**What MFO must NOT do about it:** make the seed prefer spells the AI likes, or
otherwise steer which spell a rule names. The rule says what it says. Ruled by
marth, 2026-07-22 — *"a bad gambit setting still needs to fire."*

**Open, and worth one cheap observation:** whether the AI casts a spell it DOES
value -- an offensive spell at a foe -- when MFO equips it. That would tell us
whether the animated path is broadly available or narrow. It needs a follower
who knows such a spell, not a change to MFO.

### 0.17 THE FORCED CASTING PACKAGE — the mechanism with shipped precedent (2026-07-22)

Found while reviewing the caster-drive probe, and it is probably the answer.

**[ALYSLC](https://github.com/Joessarian/Adventurers-Like-You-Skyrim-Local-Co-op)
(Skyrim local co-op) solves exactly MFO's problem** — making a companion NPC
body perform a full ANIMATED cast on demand — and it does **not** drive the
caster. For NPC players it pushes a **ranged casting package** onto the package
stack and evaluates (`SetUpCastingPackage`,
`src/PlayerActionFunctionsHolder.cpp:6219`). Only for the real player does it
synthesise button events.

That is consistent with everything MFO has proven: the release step is
graph-gated (`MRh_SpellFire_Event` -> `StartCastImpl`), and a package makes the
AI itself run the cast, which plays the animation, which fires the release.
It is the same shape as §0.15's confirmed path (arrange the conditions, let the
AI act) but with the AI's judgement REMOVED from the loop -- which is exactly
what §0.16 says is missing when the AI declines a spell it does not rate.

**Caveat MFO already owns:** §0.7 proved `EvaluatePackage()` NO-OPS when the
chosen package is unchanged, so a package approach needs the condition flicker
(§4.5a rule 3). And package overrides are §4.5a's "last resort" for good reason
-- they are the loudest thing MFO could do to another mod's follower.

#### The mechanism in full, read from ALYSLC's source

1. **A conditioned PACKAGE** — a ranged-attack/cast package whose conditions
   test a **global variable**.
2. **Arm it**: set the global (`lhCasting->value = 1.0f`).
3. **Attach it**: write the package into the actor's package stacks —
   `packageStackMap[kDefault]->forms[0]` and `[kCombatOverride]->forms[0]`.
   ALYSLC also clears the current scene, because scene packages override both
   run-once and package-stack packages.
4. **`EvaluatePackage()`**, and only when the package actually differs (§0.7's
   no-op finding, independently confirmed by their `a_evaluateOnlyIfDifferent`).
5. **`RequestCastImpl` is a RESTART NUDGE, not the trigger.** Their own comment:
   *"if a caster is stuck at state 1 for multiple frames, the casting package is
   either not being executed or has stalled... Request to cast again if this
   happens."* They call it only when `state == kUnk01`.

That last point is the review's prediction confirmed from their source before
MFO ever ran the probe: **state 1 IS the wedge.** The package drives the cast;
`RequestCastImpl` only unsticks it.

**Cost of applying this to MFO, stated honestly.** ALYSLC owns its actors and
ships per-player package FormLists. MFO attaches to *arbitrary* followers it
does not own, so it needs its own authored records:

| Piece | Status |
|---|---|
| GLOB — the casting condition variable | New record type for the generator |
| PACK — a conditioned cast package | **New, and the hardest record MFO would emit** (PKDT/PSDT/PLDT, conditions, package data) |
| QUST + alias pool — how a package reaches a follower MFO does not own | New |
| Runtime: arm global, set stack, evaluate, nudge | Straightforward once the records exist |

The FormID band was reserved for exactly this at project start (`0x80A-0x80F`
command QUST + alias pool + globals; `0x820+` MFO's own conditioned PACKAGEs,
both tagged *Tier B, M9*). **This is M9, and it is the largest single mechanism
in the project** — not a patch on M5.

#### THE ACTUAL RECORD, read from their shipped ESP (2026-07-22)

Downloaded `Data/ALYSLC.esp` and dumped it. 18 PACK records. The relevant pair:

```
01000894  type=19  __CoopPlayerRangedAttackPackageTemplate
01000866  type=18  __CoopPlayerRangedAttackPackage1   -> PKCU template=01000894
```

The instance is **2606 bytes**: `PKCU inputs=65 template=01000894`, 65
`ANAM`/`UNAM` data-input pairs, 35 `PTDA` target-data entries, 30 `CNAM`,
`PLDT`, `POBA`/`POEA`/`POCA` blocks, 3 `PDTO`. The template itself declares the
same 65 inputs including **20 TargetSelectors**.

**And there is NOT ONE `CTDA` on either record.** So the globals do NOT gate the
package by condition, which is what the earlier reading assumed. ALYSLC selects
the package by **swapping it into the stack** — the package IS the selection,
and the globals are their own bookkeeping. That simplifies MFO's runtime and
complicates the record.

#### What this means for MFO — honest assessment

**In favour:** the mechanism demonstrably produces uninterruptible animated
casts on an NPC body, it is the only mechanism not yet refuted, and we can now
read the exact byte layout rather than guess it.

**Against, and these are not small:**

1. **Size.** A working instance is ~2.6 KB with 65 data inputs, riding a custom
   template that is another large record. This would be by far the biggest
   record MFO has authored, and the ESP generator has only ever emitted MGEF /
   SPEL / KYWD / QUST — all trivial by comparison.
2. **ALYSLC owns its actors; MFO does not.** Their FormLists are attached to
   co-op bodies they configured. MFO must force an arbitrary follower — one
   already managed by NFF, Inigo, or another framework — into its own alias and
   override the package stack. §4.6 contention, a problem they never had.
3. **Their own code admits fragility:** the stacks *"seem to clear when going
   through load doors at times"*, so they re-assert defensively.
4. **Most of those 65 inputs are for things MFO does not want** — co-op aiming,
   dual-cast, shouts, 20 target selectors.

#### The question that decides the cost, and it is NOT yet answered

**Can a PACK instance point `PKCU.template` at a VANILLA Skyrim template
instead of a hand-authored one?** If yes, MFO supplies only the data inputs it
cares about and inherits the machinery — M9 shrinks from "author a package
system" to "author one instance". If no, the template must be built from
scratch and M9 is genuinely the largest thing in the project.

**Answer that before committing.** It is a read of `Skyrim.esm`'s PACK records,
costs no play time, and swings the estimate by an order of magnitude.

#### THE ANSWER: vanilla ships the templates. M9 is one record per action. (2026-07-22)

Dumped `Skyrim.esm`. **104 package templates (PACK type 19)**, and every action
MFO needs already exists:

| Vanilla template | FormID | MFO action |
|---|---|---|
| **UseMagic** | `000504F5` | `act.cast_self` / `act.cast_target` |
| UseMagicRepeat | `000F5842` | sustained casting |
| **UseWeapon** | `0001C338` | `act.attack` |
| **HoldPosition** | `000503D0` | hold position |
| **Travel** | `00016FAA` | move / formation |
| **Activate** | `00019B2D` | loot / use |

**So MFO does NOT author a template.** ALYSLC built their own 65-input monster
because a co-op body needs 20 target selectors and dual-cast and shouts. MFO
points `PKCU.template` at a vanilla one and supplies only the inputs it cares
about. This is the order-of-magnitude question, answered: **M9 is one PACK
instance per action, not a package system.**

##### `UseMagic` (`000504F5`) — 11 inputs, named

```
PKDT flags=0x00000000 type=19 interrupt=0
PKCU inputs=11 template=00000000 ver=1
  0  Place to Travel   (Location)
  1  Destination
  2  Location
  3  Spell             <- ours
  4  Target            <- ours
  5  HoldWhenBlocked   (Bool)
  6  CastTimeMin       (Float)
  7  CastTimeMax       (Float)
  8  CooldownTimeMin   (Float)
  9  CooldownTimeMax   (Float)
 10  NumToCastMin      (Int)
 11  NumToCastMax      (Int)
 12  DualCast          (Bool)
  +  Procedure "UseMagic"
```

**Vanilla already provides the rate limiting** MFO hand-rolled as
`fCastCooldown`: `CooldownTimeMin/Max` and `NumToCastMin/Max` are package
inputs. And `CastTimeMin/Max` bounds the action, which §4.5c requires
("every action gets a completion condition and a hard timeout").

##### The one design problem left

Data inputs are baked into the record, but MFO needs a DIFFERENT spell and
target per rule. Two routes:

1. **Mutate the package's inputs at runtime.** One PACK record; write the Spell
   and Target inputs in memory before pushing it. `TESPackage` is a live form.
2. **Alias for the target, one record per spell.** The Target slot can reference
   a quest alias MFO fills; the Spell cannot, so this needs a record per spell —
   unbounded, and therefore wrong.

**Route 1 was WRONG — superseded by §0.18.** Verify `TESPackage`'s runtime data-input surface in
CommonLibSSE-NG before building.

**Status: RESEARCHED, not built.** The caster-drive probe (§0.13 mechanism 2)
still ships first because it is cheap and it DISCRIMINATES: `CheckCast` refusing
means the engine rejected the cast outright; accepted-then-wedged means the
graph gating is real and the package is the way.

#### What the probe already taught, from the review rather than the field

* `RequestCastImpl` IS the engine's real entry point -- three shipped SKSE mods
  hook it at `ActorMagicCaster` vtable index 0x3. Calling it is not a category
  error the way sending `BeginCastLeft` would have been.
* But **no shipped mod calls it to trigger a cast.** Every public use is a hook.
* Its preconditions: `state == kNone`, `currentSpell` already selected by the
  equip, and `CheckCast` passing. MSCO's hook exists specifically to DENY the
  request once the caster is past its early states.
* `MagicCaster::SetCurrentSpell` **does not exist at the pinned rev** -- that is
  a current-master name, and §0.13 cited it from modern docs. Only
  `SetCurrentSpellImpl` (a no-op on `ActorMagicCaster`) and the public
  `currentSpell` member. Verify it; never write it by hand, or the engine's
  select/deselect bookkeeping desyncs.

### 0.15a (historical) the path as designed, before it was observed

Three cast VERBS have now been refuted: `CastSpellImmediate` (all four casting
sources, §0.8/§0.10), `Projectile::LaunchSpell` (no projectile on a
Self-delivery spell, #56), and `DoCombatSpellApply` (the Papyrus twin of
CastSpellImmediate, §0.14).

**The verb was never the missing piece.** `ActorMagicCaster` is driven by the
animation graph, and the graph is driven by the follower's own combat AI. So the
question is not "which call animates" but "what state does an NPC need to be in
before its AI casts?" — and the answer is the state every enemy mage in the game
is already in:

| Precondition | Provided by | Status |
|---|---|---|
| The spell is in their hand | `Loadout::Prepare` | Built |
| They have a target | `Targeting` (`UpdateCombat` hook) | Built |
| Something fires it | **their own combat AI** | Vanilla |

Both preconditions land in the same batch. When the AI fires an equipped spell
at a latched target, the cast is animated, magicka-arbitrated and correctly
aimed **because it is the vanilla path** — MFO is not casting at all, it is
arranging the conditions and letting the engine cast.

**What this costs:** the AI chooses the INSTANT. MFO commands the what and the
who, not the exact frame. That is consistent with §4.4's layering doctrine, and
the suppression window already absorbs the timing slop.

**NOT YET OBSERVED, and the distinction matters.** The `TESSpellCastEvent` sink
now logs follower casts (`[cast] ... AI-fired`), which is the only way to tell
an AI-fired cast from one MFO issued. Until a `[cast]` line appears for a
follower holding an MFO-equipped spell, this is an assembled hypothesis, not a
result — see #57, twice violated already.

**The governing principle (marth):** *if the game code can trigger it, we can
too.* The engine's combat AI makes actors cast with animation many times a
second. That code path is IN THE BINARY and is reachable — MFO has been hunting
for a *published verb* when the real question is which internal call the AI
makes. `MagicCaster`'s state machine is that call, and its members are public
virtuals. So the fallback below is not speculation; it is calling what the
engine calls.

**Fallback if the AI will not fire on a useful timescale:** drive the
`MagicCaster` state machine directly — `SetCurrentSpell` + `desiredTarget` +
`RequestCastImpl`/`StartChargeImpl`/`StartReadyImpl`/`StartCastImpl`/`FinishCastImpl`
(§0.13 option 2). Deterministic and animated IF the vfunc preconditions
cooperate; entirely unproven; one INI-gated probe.

### 0.18 THE PACKAGE ROUTE, AS SHIPPED — supersedes §0.17's conclusion (2026-07-22)

§0.17 concluded "Route 1 is the design" (mutate a package's inputs) and dismissed
the alias route as "unbounded, and therefore wrong". **Both judgements were
wrong, and the shipped records use the alias route.** §0.17 remains accurate on
everything it OBSERVED — the templates, the input names, ALYSLC's technique —
and wrong only in what it concluded. This section is the authority.

#### How a package reaches a follower MFO does not own

**A quest ALIAS carries packages via `ALPC`, and they apply to whoever fills
it.** 4,125 `ALPC` entries across 365 vanilla quests reference 2,070 distinct
packages: this is the mainline vanilla mechanism, not a corner of one.

The runtime carrier is **`ExtraAliasInstanceArray`** on the *reference*:

```cpp
struct BGSRefAliasInstanceData {
    TESQuest*                    quest;
    const BGSBaseAlias*          alias;
    const BSTArray<TESPackage*>* instancedPackages;
};
```

read by `Actor::CheckForCurrentAliasPackage()` (vfunc `0x049`).

**Two consequences that decide the architecture:**

1. **It is per-REFERENCE.** NFF's copy of the base NPC, other instances, the base
   record — untouched.
2. **It is ADDITIVE.** `BSTArray<BGSRefAliasInstanceData*>` — NFF's alias entries
   and MFO's coexist on the same actor. **MFO structurally cannot stomp another
   framework**, which is stronger than §4.6 dared assume.

#### Ruled out, with reasons

* **`AIProcess::currentPackage`** — `ActorPackageData` is opaque at the pinned
  rev; writing it desyncs `data` and `currentProcedureIndex`.
* **The base record's package lists** (`TESNPC::defaultPackList` DPLT,
  `TESAIForm::aiPackages` PKID) — **shared by every instance of that NPC.**
  This is what ALYSLC does, and they can only do it because they own their
  bodies.
* **ALYSLC's `packageStackMap` / `kCombatOverride`** — those symbols **do not
  exist at the pinned CommonLib rev at all.** They are ALYSLC's own map into
  FormLists they ship.

#### The target does NOT need an alias

`PackageTarget::targType == 0` takes an `ObjectRefHandle` at runtime, so an
arbitrary foe is named directly. The alias only ever DELIVERS the package.
**This deletes the alias-pool design and the `GLOB` record M9 was budgeted for.**

#### `EvaluatePackage`'s no-op finding does not apply here

§0.7 proved `EvaluatePackage()` no-ops when the chosen package is unchanged.
Filling or clearing an alias **changes the candidate set**, so no condition
flicker and no global are needed.

#### Record requirements, verified against Skyrim.esm

| Requirement | Evidence |
|---|---|
| `QNAM` (owner quest) whenever any input names an alias | 159 packages use `PTDA` targType 4; widened to include `PLDT` type 8 it is 626 — **all carry `QNAM`** |
| `kIgnoreCombat` (`0x00100000`), **not** `kMustComplete` | all 6 vanilla `UseMagic` instances meant to fire in a fight set it; `kMustComplete` appears on exactly 1, a stationary channeling thrall |
| `PLDT` type 12, not type 0 | type 0 means "near reference" and needs one — **0 of 4,048** vanilla type-0 entries have a null target |
| `ANAM` before the alias blocks | **1,607 of 1,607** vanilla quests with aliases |
| `DNAM` = flags u16, priority u8, pad, delay f32, type u32 | decoded across all 1,811 vanilla quests; delay is 0.0 in every one |

**The reference record to copy is `TG08BMercerCombatOverrideCastAtBrynjolf`
(`000FCC26`)** — `UseMagic` + `QNAM` + `PTDA` type 4, i.e. MFO's exact shape.
`MG07AncanoCastAtEye`, copied first, targets a *specific reference* and
therefore has no `QNAM` at all.

#### Priority is the contention lever

`QUEST_DATA::priority`. Vanilla spreads it deliberately: default 30,
`DialogueFollower` 50, scene quests 80–96. **MFO takes 60**, set once. §4.6
forbids escalating it in a fight with another mod. Detect contention with
`CheckForCurrentAliasPackage()` and `TESPackage::ownerQuest` names the
contender — so the log can say *which mod*.

#### Still unverified, and the first is load-bearing

1. **That filling an alias INSTANCES its `ALPC` packages onto the reference.**
   Structurally implied and matched by vanilla behaviour; the fill function's
   body was not read.
2. `GetHandleForObject(BGSRefAlias::VMTYPEID=140, alias)` yielding a usable VM
   handle for `ForceRefTo`.
3. `TESForm::CreateDuplicateForm` on `FormType::Package`.
4. Whether `ExtraAliasInstanceArray` survives a 3D unload / load door.

### 0.19 THE PACKAGE ROUTE IS PROVEN — an alias DOES instance its packages (2026-07-22)

**FIELD RESULT, and it settles §0.18's load-bearing assumption.**

marth, ESP-only PoC, no DLL code running: *"Its running and he is locked in
place and unresponsive."*

That single observation proves the entire delivery chain, every link of which
was unverified an hour earlier:

| Link | Proven by |
|---|---|
| A start-game-enabled quest starts on an EXISTING save via SEQ | `sqv` reported Running |
| `ALFR` fills the alias with a specific reference | alias 0 held CosnachREF |
| **Filling an alias INSTANCES its `ALPC` packages onto the reference** | **he was OWNED by the package** |
| Quest priority arbitrates against a follower framework | MFO at 60 beat Requiem's `DialogueFollower` at 50 |
| `kIgnoreCombat` runs the package out of combat | he was rooted while idle |

**MFO can take ownership of an arbitrary follower's behaviour for the duration
of an action.** That is DESIGN §4.5c's whole premise, and it is now a field
fact rather than a plan.

#### And the same test refuted the target model

He never cast. **No animation, no effect, and no magicka spent** -- the
procedure never attempted it. The Target input was `targType 4 -> alias 0`,
reasoning that since the alias holds the follower, alias 0 *is* himself.

**Vanilla never self-targets that way.** Of the 46 `UseMagic` instances:

* **8 use `targType 4` (reference alias) -- and every one names a DIFFERENT actor.**
* **7 use `targType 6`, value 0. That is SELF.** `WCollegeColettePracticeHeal13x2`
  is literally "practice healing on self"; also `DA16ErandurCastSpell`,
  `SprigganCallOverride`, and Colette's other practice packages.

So an alias is for pointing at SOMEONE ELSE. Self has its own target type, and
using an alias that happens to contain the caster is not a substitute --
the procedure resolves nothing and stalls silently, holding the actor.

**That silent stall is the signature to remember:** package owns the actor,
actor does nothing, no resource is consumed. It means the procedure's INPUTS
are unresolvable, not that delivery failed.

### 0.20 THE CTD — two unprecedented axes, not three (2026-07-22, CORRECTED TWICE)

This section has been wrong twice. Both errors came from extracting a rule from
too NARROW a population, which is the same mistake in two costumes.

* **v1 blamed concentration spells.** Refuted: 12 of the 46 vanilla `UseMagic`
  packages cast them, two with Flames. Cause: read `SPIT` offset 0x0C
  (`chargeTime`) as `castingType`.
* **v2 said "all 9 alias-delivered packages carry no QNAM, so QNAM must be
  absent".** True of those 9 and MISLEADING. Counted over all **5,857 PACK
  instances**:

```
delivered=Y  aliasInput=Y  QNAM=Y    356   <- MFO's generalized shape, SHIPPED by Bethesda
delivered=Y  aliasInput=-  QNAM=Y    611   <- QNAM on alias-delivered: NORMAL
delivered=*  aliasInput=Y  QNAM=-      0   <- the actual hard rule (626/626)
```

**QNAM is not forbidden. It is REQUIRED whenever any input names an alias, and
harmless otherwise.**

#### The crash's actually-unprecedented axes

1. **`targType 6` in the PROCEDURE TARGET slot of an alias-delivered package** —
   0 instances. (`t6` under `ALPC` in *auxiliary* slots ships 14 times, so the
   rule is slot-specific, not type-specific.)
2. **`QNAM` emitted AFTER `PKCU`** — 0 of 2,109; every vanilla record puts it
   immediately before.

The crash asm (`cmp [rbx+0x1A], 0x3E` with rbx null; 0x1A is `TESForm::formType`)
reads as *"is the resolved target an ACHR"* against a null resolution —
consistent with (1), and not statically verifiable.

#### And the "next problem" was already solved by Bethesda

§0.20 v2 said generalising to an arbitrary follower was unsolved. **Wrong the
day it was written.** `CWFinaleLeaderExecuteEnemyLeader` (`000D1E21`) is an
alias-delivered `UseWeapon` whose `Target to Attack` is `PTDA t4 -> alias 14`,
with QNAM, stage-gated: **follower-in-alias-A attacks actor-in-alias-B.** That
is exactly MFO's generalized shape, shipped. The WERoad quests are the same
architecture for movement (`Travel` + `PLDT t8 -> alias`, 263 instances).

### 0.21 M9 PROVEN — packages produce ANIMATED casts, at a CHOSEN target (2026-07-22)

**Field result, probe ladder, marth:** *"They all work except for 4... also 5,
cast on player... spells and animations are cast."*

| # | Spell | castingType | delivery | Target input | Result |
|---|---|---|---|---|---|
| 1 | Magelight | FireAndForget | Aimed | `t0` -> PlayerRef | **CASTS** |
| 2 | FastHealing | FireAndForget | Self | `t0` -> PlayerRef | **CASTS** |
| 3 | FastHealing | FireAndForget | Self | `t0` -> CosnachREF (himself) | **CASTS** |
| 4 | CollegePracticeWard | **Concentration** | Self | `t0` -> PlayerRef | **fails** |
| 5 | Magelight | FireAndForget | Aimed | **`t4` -> alias 1** | **CASTS** |

#### What this settles

**1. The architecture works.** A package MFO authored, delivered through a quest
alias, makes a follower cast **with a real animation**. That is DESIGN §4.5c's
premise and the end of the search that refuted `CastSpellImmediate`,
`LaunchSpell`, `DoCombatSpellApply`, animation events and driving `MagicCaster`.

**2. Probe 5 is the important one.** `PTDA t4 -> alias 1` + `QNAM`, with the
follower in alias 0 and the victim in alias 1, **casts at the aliased target**.
That is the `CWFinaleLeaderExecuteEnemyLeader` shape, and it means MFO can aim a
gambit at an actor chosen at runtime by filling an alias. Targeting is solved.

**3. Probe 3 REFUTES the stall hypothesis, and refines #65.** Both #65 and the
synthesis algorithm predicted "target == the runner" goes inert. It does not:
`t0` naming the caster's own reference casts fine. The rev-3 stall was
specifically **`t4` pointing at the DELIVERING alias** -- an alias indirection
back to itself -- not self-targeting in general. So `cast_self` HAS a proven
shape: **`t0` -> the follower's own reference.**

**4. Probe 4 was another ZERO-PRECEDENT cell, and it may be unreachable.**

marth's read -- *"how could Cosnach cast a ward on the player, no wonder it
failed"* -- points at the right area. The exact rule is sharper. For
SELF-delivery spells in vanilla `UseMagic`:

| castingType | targType | count |
|---|---|---|
| Concentration | **6 (self)** | 2 |
| FireForget | 6 (self) | 4 |
| FireForget | 0 (a ref) | **1** <- probe 2's precedent (`dunReachwaterRockGauldurReforgeAmulet`) |
| FireForget | 4 (alias) | 1 |
| **Concentration** | **0 (a ref)** | **0** <- probe 4 |

Probe 2 works because exactly one vanilla record does that. Probe 4 sits in an
empty cell. It is not "concentration is broken" -- it is *this combination* is
unshipped.

**AND THE OBVIOUS FIX IS BLOCKED.** Concentration+Self is only ever shipped with
`targType 6` (2 of 2) -- but `targType 6` in the TARGET slot of an
**alias-delivered** package is itself a zero cell, and is what CTD'd in rev 4
(§0.20). Vanilla's two concentration-self records are not alias-delivered.

**So concentration self-casts may be UNREACHABLE through alias delivery**, and
MFO must refuse them with a reason (§5.3's shape: the rule fails legibly) rather
than crash or stall. A cheap probe could still settle it: concentration + AIMED
at `t0`/`t4`, which vanilla does ship under `ALPC`.

#### Still open

* **Magicka consumption unverified** -- marth could not tell. It decides whether
  §5.3's competence gate is real for package casts or decorative.
* **A cast takes a few seconds to start.** Package evaluation is nowhere near
  §4.1's 133 ms budget. Gambits will respond on a package cadence, not a tick
  cadence, and BALANCE/DESIGN must say so rather than implying otherwise.
* **The actor stays ROOTED.** The package owns him, which §4.5c sanctions for an
  action's duration -- but the action must then END and hand him back. Nothing
  currently pops the package.

### 0.22 EVERY SHAPE WORKS — and package casts are FREE (2026-07-22)

**Probe group 2, field:** *"Magick is not being used, all 3 work."*

| # | Spell | castingType | delivery | Target | Result |
|---|---|---|---|---|---|
| 6 | CollegePracticeWard | Concentration | Self | **`t6` self** | **CASTS** |
| 7 | Thunderbolt (cost 343) | FireForget | Aimed | `t4` alias 1 | **CASTS** |
| 8 | HealingHands | Concentration | TargetActor | `t0` PlayerRef | **CASTS** |

Combined with group 1, **every axis MFO needs is now proven**:

| Axis | Proven values |
|---|---|
| Target | `t0` specific ref · `t4` reference alias · **`t6` self** |
| castingType | FireAndForget · **Concentration** |
| delivery | Self · Aimed · TargetActor |

**The synthesis algorithm has no unreachable cells left.** Any (verb, spell,
target) a gambit can name is expressible.

#### #67 IS REVOKED, and the rev-4 crash is re-explained

§0.20 concluded `targType 6` in an alias-delivered package was the crash axis,
and #67 forbade concentration self-casts on that basis. **Probe 6 is exactly
that shape and it casts.** So `t6` was never the problem.

Rev 4 had `t6` **and a QNAM** (misordered, after `PKCU`). Probe 6 has `t6` and
**no QNAM** — correct, because a `t6` target names no alias. So the crash was
the QNAM: either its position (0 of 2,109 vanilla put it after `PKCU`) or its
mere presence on a record whose inputs reference no alias. The generator now
gets both right, which is why this shape is safe today and was not then.

**Standing rule, unchanged and now load-bearing:** emit `QNAM` **only** when an
input names an alias, and **always immediately before `PKCU`**.

#### PACKAGE CASTS DO NOT COST MAGICKA — measured

This measured package casts only. MFO's direct `CastSpellImmediate` casts were
settled 2026-12-29 (note at §0.9): fire and forget takes nothing, a live
concentration channel is paid by the engine.

Thunderbolt costs **343**. With regen frozen and the pool forced to 1000,
Cosnach cast it and the pool read **1000 afterwards**.

**This is the third actuator to spend nothing**, and it decides §5.3. The
competence gate ("a follower who cannot afford a spell fails the rule") is
**decorative for package casts** unless MFO deducts. See §0.23.

### 0.23 THE THREE GAPS, and what the data already says about them (2026-07-22)

marth: *"they actually need to move during casting. And we know thats possible
because of vanilla. Deduct on fired is correct, but it needs to represent what
the spell would cost for them under their current skills and perks. cadence can
be flexible with casts."*

#### (a) Movement — the record is probably NOT the cause

**MFO's package already matches Mercer's combat override byte-for-byte:**
`PKDT flags = 0x00100000` (bit 20) and `PLDT type 12, radius 10000`. Mercer
moves while casting in that fight. Same flags, same location input.

Flag frequency across the 46 vanilla `UseMagic` packages, for the record:

```
bit 13 (0x00002000)  7      bit 20 (0x00100000)  6   <- MFO and Mercer
bit 10 (0x00000400)  7      bit  2 MustComplete  1
```

**Hypothesis, and it is cheap to test: the package does not root them — the
absence of COMBAT does.** In a fight the combat AI drives movement while the
package drives the casting; `kIgnoreCombat` is what lets the package keep
running through it. Every probe so far ran with Cosnach idle, which is the
artificial case — a gambit only ever fires in combat.

**Test:** select a probe, then start a fight. If he moves and casts, there is
nothing to fix and the rooting was an artefact of testing out of combat. If he
stays rooted mid-fight, the next candidate is the `Place to Travel` input
(currently type 12 = no destination) or a travel-capable template.

#### (b) The deduction must be THEIR cost, not the spell's

`SpellItem::CalculateMagickaCost(actor)` — the actor overload, which already
accounts for skill level and perks. MFO already calls it for §5.3's gate in
`Actuation::CastOn`; the same value is what gets deducted. A Destruction-perked
follower pays less for Thunderbolt than a novice, and the gambit must reflect
that or the "competence" gate is measuring the wrong thing.

**#16 does not block this.** That rule forbids hand-writing state a flow
produces. The package flow produces NO deduction at all (§0.22, measured), so
this fills a gap rather than duplicating one. DAC sets the precedent with
`RestoreActorValue(kDamage, kMagicka, -cost)`.

#### (c) Cadence is flexible — do not over-engineer it

marth's ruling: casts may take a variable few seconds. §4.1's 133 ms is the
**evaluator** cadence — how fast MFO DECIDES — and that stays. Actuation
latency is a separate, looser number, and DESIGN currently conflates them.
The package's own `CastTimeMin/Max` and `CooldownTimeMin/Max` are the knobs,
and they are already per-record.

### 0.24 AN ALIAS FILL IS NOT FREE — an empty alias ROOTS the actor (2026-07-22)

marth: *"hes been rooted to the exact same spot for several iterations, on
load"* — with `MFO_ProbeSelect = 0`, i.e. **before selecting any probe.**

Verified: every probe carries a correct gate (`GetGlobalValue(MFO_ProbeSelect)
== N`, func 74), and at 0 none is valid. Alias 0 carries probes only. So the
actor is in MFO's alias, MFO's quest outranks his own at priority 60, and the
alias supplies **nothing** — and he stands still.

**This is the first thing found that breaks a follower without MFO doing
anything.** The PoC's `ALFR` force-fill makes it permanent and therefore
visible; the real runtime would produce the same freeze in every window between
filling the alias and a package becoming valid.

#### Vanilla's fix, and why MFO must NOT copy it

Of 740 vanilla aliases carrying ≥2 packages, **299 end in an UNGATED package** —
Travel (123), Sandbox (63), Patrol (41), Follow (4). Gated on top, always-valid
at the bottom. That is the shape that keeps an actor sane when every gate fails.

**MFO must not do this.** An always-valid fallback on MFO's alias means MFO's
priority-60 quest ALWAYS supplies the winning package, which is precisely
"MFO owns the FOLLOWER" — the violation DESIGN §4.5c exists to forbid. It would
permanently override whatever framework actually manages that follower (§4.6).

#### The rule this creates

**Never leave a follower in MFO's alias without a valid package.** The alias is
filled for the duration of ONE action and cleared the moment it completes.
Between actions the follower is not in the alias at all — which is what §4.5c
already says, now with a mechanical reason rather than a doctrinal one.

Consequences for the runtime:

* **Clearing is not cleanup, it is correctness.** A missed or delayed clear is a
  frozen follower, not an untidy one.
* Fill and clear are async VM dispatches, so the fill→valid and
  complete→cleared windows are real. They must be measured, and the watchdog
  that clears on timeout is mandatory, not defensive.
* A crash or a save/load between fill and clear strands a rooted follower.
  `kPreLoadGame` release and post-load reconcile already exist for this and are
  now load-bearing.

**Not yet distinguished:** whether the freeze is "high-priority quest wins and
supplies nothing" or something narrower. Cheap test: drop the quest priority
below 50 and see whether he follows normally while still in the alias. That
also tells us whether priority 60 is even needed.

### 0.25 ARBITRATION IS BY QUEST PRIORITY, NOT PACKAGE VALIDITY — and that
resolves #69 (2026-07-22)

Two field results, same build, one byte apart:

| Quest priority | Probe selected | Probe at 0 |
|---|---|---|
| **60** (above `DialogueFollower`'s 50) | **casts** | **follower ROOTED** |
| **25** (below it) | **nothing happens** | — |

**So the engine does not pick "the highest-priority quest that HAS a valid
package". It picks the highest-priority quest whose ALIAS CLAIMS THE ACTOR, and
then asks that quest for a package.** MFO at 60 claims the follower; if no alias
package is valid, MFO supplies nothing and the actor idles. MFO at 25 never
claims him, so its packages are never consulted even when their conditions pass.

That is the mechanism behind §0.24, and it means the two facts are not in
tension — they are the same fact.

#### The resolution: ALIAS MEMBERSHIP IS THE GATE

MFO must be high-priority to act at all. It must therefore hold a follower in
the alias **only while it wants an action**, which is exactly what §4.5c and #69
already require — now with the mechanism understood rather than inferred.

**And the CTDA gates are a testing artefact.** The probe ladder needs them
because it force-fills the alias permanently via `ALFR` and switches probes with
a global. Production does the opposite:

```
fill alias  ->  package is UNGATED, so it is valid immediately  ->  action runs
clear alias ->  MFO no longer claims the follower               ->  normal AI
```

No condition, no global, and **no freeze window**: the package is valid the
instant the alias fills, because MFO fills the alias precisely when it wants
that package to run. There is never a moment where MFO claims a follower and
offers nothing.

| | Probe ladder | Production |
|---|---|---|
| Alias fill | permanent (`ALFR`) | per-action, cleared on completion |
| Package | gated on a GLOB | **ungated** |
| What selects | the global | **alias membership** |

#### Consequences

* **Priority 60 stays**, and it is not the cause of anything — it is the
  requirement.
* A follower is either mid-action-and-claimed, or free. There is no third state,
  and any code path that can produce one is a bug (#69).
* §4.6 contention gets simpler than feared: MFO does not permanently outrank
  another framework, it outranks it for the seconds an action takes.

### 0.26 CONDITIONAL ALIAS FILLS: half the answer, and the end of the ESP-only route (2026-07-22)

Gated the `ALFR` fill itself with `GetGlobalValue(MFO_ProbeSelect) > 0`.

**WORKS — the release half.** At `MFO_ProbeSelect = 0` the alias stays empty,
MFO never claims Cosnach, and he **followed and fought normally**: the log
credits three kills (Wolf, Bandit) while the quest was running at priority 60.
That is #69 answered at the ESP level — an unclaimed follower is genuinely free,
and the freeze is not inherent to MFO's quest existing.

**FAILS — the claim half.** Setting the global (with `resetquest`) produced **no
cast at all**, plus **performance problems**. MFO's own log is 49 lines with
nothing repeating, so the cost is in the ENGINE, not the DLL.

**Conclusion: alias fill conditions are evaluated when the quest starts, not
continuously** — the suspicion marth raised before the test. A conditional fill
can decide whether a follower is claimed AT LOAD; it cannot claim one on demand,
which is exactly what a gambit needs. And something about repeatedly
re-evaluating or re-filling is expensive.

#### This ends the ESP-only route, and that is fine

The ESP-only PoC has now delivered everything it can:

* alias delivery instances packages (§0.19)
* every target/casting/delivery shape works (§0.22)
* arbitration is by quest priority (§0.25)
* an unclaimed follower is free; a claimed one with nothing valid freezes
  (§0.24, and the release half here)

**The remaining piece requires the DLL: fill the alias on demand, clear it when
the action completes.** That was always the production design (#69, #70); the
conditional fill was an attempt to test without it, and it has now shown its
ceiling.

**The load-bearing unknown is therefore promoted to the critical path:** can
`ForceRefTo` be dispatched to a `BGSRefAlias` handle
(`GetHandleForObject(BGSRefAlias::VMTYPEID, alias)`)? Nothing else in the design
is blocked. If that route does not work, the fallback is a shipped `.psc` on the
command quest — which §4.7b ruled out on the grounds that a script could not
deliver the ATTACK verb, a judgement that does not apply to a one-line alias
filler.

### 0.27 THE DLL FILL WORKS — and the package DOES root them in combat (2026-07-22)

Native `TESQuest::ForceRefTo` (id 25052), no authored fill, no conditions.

**WORKS:** `MFO_ProbeSelect = 0` **returns control.** The claim/release cycle is
the production mechanism and it functions — MFO can take a follower, act, and
give them back.

**REFUTED — §0.23(a) was wrong.** The hypothesis was that the package does not
root them, the absence of combat does, and that combat AI would supply movement
while the package supplied casting. marth: *"He does still stop in combat."*
**A `UseMagic` package roots the actor even mid-fight**, with the same
`PKDT 0x00100000` / `PLDT type 12` that Mercer's combat override carries.

#### And "vanilla casters plant themselves too" is FALSE

marth: *"Vanilla casters certainly do not stand still."* Correct -- enemy mages
strafe, back off and close distance while casting. That kills the cheap answer.

**The reason is structural: vanilla combat casters are not running packages at
all.** They are running combat AI, which casts AND moves. A `UseMagic` package
is a "stand and cast" behaviour used by quest and scene NPCs -- Colette
practising, Ancano at the Eye, Mercer in a set-piece.

The `PLDT` "Place to Travel" data says the same thing:

| PLDT type | count | meaning |
|---|---|---|
| 0 near reference (radius 500/128/50/32) | 20 | walk to the marker, then cast |
| 12 NO LOCATION | 20 | cast where you stand -- **MFO's current value** |
| 6 object type / 2 near pkg start / 8 alias | 6 | |

Every one of those is *go there and stand*, or *stand*. **None is "cast while
moving freely".**

#### So this is a real architectural limit, and the choice is a design one

| | animated? | mobile? | deterministic? |
|---|---|---|---|
| Package (`UseMagic`) | yes | **NO** | yes -- MFO picks spell and target |
| Equip + let their AI cast | yes | yes | **NO** -- AI declines what it does not rate (§0.16) |

**MFO cannot currently have all three.** The honest options:

1. **Minimise the root.** Short `CastTime`, clear the alias the instant the cast
   fires. The follower stops for about a second per cast rather than standing
   through a whole exchange. Cheap, and worth measuring before anything else.
2. **`PLDT type 0` with a radius**, matching Ancano's shape (`radius 500`)
   instead of type 12. UNTESTED and it may only mean "walk there first", but it
   is a one-line change and 20 vanilla records use it.
3. **Hybrid:** equip-and-let-the-AI-cast as the normal path (mobile), and the
   package only when a rule must fire and the AI will not. Two actuators, and
   the board would have to say which one ran.
4. **Accept it** for casting specifically, and note that `act.attack` does not
   have this problem -- the targeting hook steers combat AI, which keeps moving.

**Not yet known:** whether option 2 changes anything. That is the next cheap
experiment and it needs no new mechanism.

#### The 10-second delay was ours, not the engine's

marth measured ~10 s between releasing the follower and getting control back.
The driver filled and cleared the alias and **never told the ACTOR to re-pick**,
so the engine got round to it on its own schedule.
`Actor::EvaluatePackage(true, false)` now runs immediately after both, with
`a_resetAI` FALSE always -- ALYSLC field-proved that resetting AI clears the
combat group and the next hit does zero damage, and this fires in combat by
definition.

### 0.28 THE INFLUENCE HOOK WORKS — and one caster symbol is not a caster (2026-07-22)

Hooked `CombatMagicCaster::CheckStartCast` (vtable 0x06) across the concrete
caster vtables. marth, force mode, in a fight: *"looked pretty good."* The
follower cast his own spell, mobile -- the mechanism the whole M9 arc was for.
MFO removes the AI's veto (§0.16) and the AI does the rest: movement, aim,
animation, magicka. Influence, not insertion.

**CTD, and it was a bad vtable in my list.** `mov ebx, [rsi+0x14]` with rsi = 1
is `magicItem->GetFormID()` on a garbage pointer -- `this+0x18` was not
magicItem because `this` was not a `CombatMagicCaster`. Cause:
**`VTABLE_CombatMagicCasterArmor` is a vtable symbol with NO class** in the
pinned headers; it does not derive `CombatMagicCaster`, so its index 6 is a
different function. The 14 that DO derive it all have headers. I added Armor
from a `grep VTABLE_CombatMagicCaster` on a guess -- #66a in C++: a symbol that
matches the name pattern is not proof it is the same kind of thing.

Removed, plus a guard: the thunk now returns immediately if the runtime vtable
is not one it recorded at install, so a future mis-hook is a no-op, not a crash.

#### The real finding: melee bias

marth: *"He didnt want to stop attacking with melee long enough to cast."* The
veto is removed, but a follower committed to melee does not ENTER the magic
branch often enough to notice the open permission. `CheckStartCast` only fires
when the AI is already considering a cast, and a sword-swinging combat style
rarely is.

This is the combat-style lever the §0.28 research flagged as a fallback,
promoted: a follower needs a magic-inclined disposition for the consent hook to
get frequent chances. Options, cheapest first:
1. Only expect reliable casting from followers whose style already favours magic
   (a court wizard, a Companions mage) -- the base case, and honest.
2. Nudge the combat style while a cast rule is latched -- surgically (clone,
   raise only `magicScoreMult`, restore on unlatch), accepting that it also
   shifts movement.
3. A stronger consent: also override the AVOID/attack decision so the follower
   breaks off melee to cast. Unexplored, and closest to "insertion".

**(1) is the right default.** A melee follower casting constantly would itself
look wrong; the gambit firing when the follower is disposed to cast is the
believable behaviour.

### 0.29 A CommonLibSSE-NG HEADER BUG shifts CombatController's AE layout (2026-07-22)

Two crashes, "fixed" twice, recurred identically -- because both fixes touched
the wrong side. Fable disassembled the deployed DLL and found the real cause.

**`CombatController.h` in the pinned NG guards its AE-only member
(`aimControllerLock`, a `BSSpinLock` at 0x68) on `#ifdef SKYRIM_SUPPORT_AE` --
a macro NG NEVER DEFINES.** NG's own build uses `ENABLE_SKYRIM_AE`;
`SKYRIM_SUPPORT_AE` appears in exactly one file and is dead in every build. So
the struct always compiles with the **SE layout**, and on the 1.6.1170 (AE)
runtime every member past 0x68 is **shifted +8**.

The consequence that crashed us: `cachedAttacker` compiles to 0xC8, but at
runtime 0xC8 holds `handleCount` -- an integer that equals **1 when the actor
fights a single enemy**. Our hook read `[cc+0xC8]` as an `Actor*`, got the
value 1, passed the null check, and faulted reading `formID` at `1+0x14 = 0x15`.
Deterministic; identical every time.

**The rule:** never dereference ANY `CombatController` member at offset >= 0x68
through this header -- `aimControllers`, `currentAimController`, `areas`,
`targetSelectors`, `cachedAttacker`, `cachedTarget` are all +8 at runtime on AE.
Use the members BEFORE 0x68 (`combatGroup` 0x00, `targetHandle` 0x2C,
`attackerHandle` 0x28), which are layout-stable, or read the shifted ones via
`REL::Module::IsAE()`-gated manual offsets.

**Scope fact, not a bug:** `CombatMagicCasterRestore` is also the caster for
POTION drinking (the drink-potion combat behavior uses it), so the CheckStartCast
consent hook governs a follower's potion use as well as spell casting. Worth
knowing when logistics and casting interact.

### 0.30 The Scheduler tick runs on a JOB WORKER thread, and TES::ForEachReferenceInRange tears its worldspace pointer (2026-07-22)

> **CORRECTED 2026-10-20 (`fix/mfo-temple-door-crash`): finding 1's "torn pointer" was a LAYOUT BUG, not a race.**
> The same fault (`sub_30B0B3 mov rdi,[rsi+0xF8]`, `rsi = 0x45505000_45723000`) hit on the MAIN thread in
> Markarth, from `RE::TES::ForEachReference` (TES.cpp:41) in the F4 temple door read. Both `rsi` values are two
> 32-bit floats (crash4's `0x450FE000` / `0x45242000`, this one's `3333.0f` / `3875.0f`), not a torn pointer.
> The fork's `include/RE/T/TES.h` declares an AE-only `unk140` before `worldSpace` under
> `#ifdef SKYRIM_SUPPORT_AE`, a macro nothing defines (the same dead macro as the CombatController note
> above), so every build reads `TES::worldSpace` at **+0x140**. The engine keeps it at **+0x148 on 1.6.1170**
> (all 39 callers of GetSkyCell 0x30B070 load `rcx` from `[reg+0x148]`, and TES::GetCell's grid fallback
> 0x19E64D reads `[rbx+0x148]`) **and on 1.7.104** (40 callers of GetSkyCell 0x311640), and at **+0x140 on
> 1.5.97** (35 callers of GetSkyCell 0x2B63B0). So on AE both CommonLib walks hand GetSkyCell (id 20095/20543,
> its first read is `[this+0xF8]` = `TESWorldSpace::skyCell` on all three builds) whatever sits at +0x140, and
> fault whenever that word is non-zero. Verified unaffected members: `interiorCell` +0xC0 (TES::GetCell
> 0x19E850 / 0x155090), `gridCells` +0x78, `GridArray::length` +0x10, `GridCellArray::cells` +0x18
> (slot accessor 0x221830, `cells[x*length + y]`). **Rule: MFO never calls `RE::TES::ForEachReference` or
> `ForEachReferenceInRange`;** it uses `Logistics::ForEachLoadedRef[InRange]` (`logistics/LootScan.cpp`),
> which reads `worldSpace` at the exact-build offset and the sky cell as the plain member (GetSkyCell would
> CREATE a missing one). Finding 2 (the SKSE task runs on a job worker) and the actor-anchored loot walk stand.

crash4: an `EXCEPTION_ACCESS_VIOLATION` inside the engine at
`TESWorldSpace::sub_30B0B3  mov rdi,[rsi+0xF8]`, with `rsi = 0x450FE000_45242000`
-- a **torn 64-bit pointer**, two mismatched 32-bit halves. Player in an exterior
(Wilderness), 9 min in, moving. The MFO frame above the engine was a `std::function`
inside `Logistics::LootNearby`.

**Two findings, one crash.**

1. **`RE::TES::ForEachReferenceInRange` is not safe in an exterior during a
   stream.** Its exterior branch walks `gridCells` and then ends with
   `worldSpace ? worldSpace->GetSkyCell() : nullptr` -- it dereferences
   `TES::worldSpace`. During a worldspace/cell transition that global was being
   rewritten, so the read tore and `GetSkyCell()` faulted on garbage. The fix:
   iterate the follower's OWN parent cell -- `GetParentCell()`, gated on
   `IsAttached()`, then `cell->ForEachReferenceInRange(pos, r, cb)`. The
   cell-level method walks only that cell's reference list under the cell's
   `BSSpinLock` and touches NO worldspace/grid/skycell pointer. Loot radius 600u
   fits one 4096u cell. Bonus: interiors were also being walked with
   `TES::interiorCell` (player-centered) at the FOLLOWER's origin -- the parent-cell
   walk fixes that latent mismatch too.

2. **The SKSE-task tick genuinely runs on a JOB WORKER thread**, not the main
   thread. crash4's stack is `... -> skse64 task delegate -> Job_Post_process ->
   BSJobs::JobThread`. So `Scheduler::Tick` and everything it calls
   (ServiceFollower, logistics, Loadout::Tick, PublishSnapshot) execute off the
   main thread, overlapping the cell-streaming threads. **The rule this sets:**
   any world walk must stay READ-ONLY inside the walk and MUTATE AFTER on
   re-resolved handles (LootNearby already does), and must iterate under an engine
   lock (an attached cell's list qualifies) -- never chase unlocked globals. See
   INVARIANTS #72.

> **AMENDED 2026-11-16 (`fix/worker-snapshots`, INVARIANTS #84): the worker reads no engine inventory list and no
> active-effect list.** Finding 2 above set "read-only inside the walk, mutate after". That rule protects the CELL's
> reference list (the cell spin lock). It does not protect what hangs off a reference:
> - an inventory is `ExtraContainerChanges::changes->entryList`, a `BSSimpleList<InventoryEntryData*>`, and each entry
>   holds a `BSSimpleList<ExtraDataList*>`. `RE::TESObjectREFR::GetInventory` (fork `src/RE/T/TESObjectREFR.cpp:331`)
>   walks both with no lock, and copies each entry, which walks the inner list again. `GetInventoryCounts`,
>   `Actor::GetWornArmor` and `Actor::GetGoldAmount` are that same walk.
> - an actor's effects are `MagicTarget::GetActiveEffectList()`, a `BSSimpleList<ActiveEffect*>`.
>   `MagicTarget::HasMagicEffect` walks it too.
> - the writers are not ours to stop: the owner's own update (an equip, an expiry), a spell hit, the container menu,
>   other plugins, and since #83 MFO's own main-thread transfer drain. `InventoryChanges::RemoveItem` (1.6.1170
>   0x228180) frees a node when a stack empties. A worker standing on that node reads freed memory.
> So both are read on the MAIN thread only, in the player-Update seat (`MainThread.cpp`), into value copies the worker
> reads: `logistics/InvSnapshot.*` and `iaus/EffectMirror.*`. No engine address, offset or vtable slot is new: the
> builders call the same CommonLib functions the readers called (`GetInventoryChanges`, `GetContainer`,
> `ForEachContainerObject`, `ExtraDataList::GetByType / HasType / HasQuestObjectAlias`, `InventoryEntryData::IsWorn /
> IsEnchanted / GetValue`, `GetActiveEffectList`, `HasMagicEffect`, `skyrim_cast`), on the thread that may.
> **`MagicTarget::HasMagicEffect` read from all three executables (2026-11-16):** 1.6.1170 0x5C2B80 (id 34517), 1.5.97
> 0x5530D0 (id 33733), 1.7.104 0x5D16D0 (MIT id table), the same 37 instructions on each. It calls vtable slot 0x38
> (`GetActiveEffectList`), walks the list's nodes, calls `ActiveEffect::GetBaseObject` (0x5AC560 / 0x53E110 / 0x5BB090)
> on each non-null effect and returns true when one equals the argument. No flag is tested: an inactive or dispelled
> effect still counts. So it is true for exactly the base MGEFs present in the list, which is what the mirror stores
> (`engineHas`: since review F7 of 35a8a778 it is the set of non-null bases the same walk sees, with no per-base engine
> call; this disassembly is the proof that the set IS the engine's answer).
> **Per runtime:** nothing differs between 1.5.97, 1.6.1170 and 1.7.104 here. The ids behind `GetValue` (15757 / 15995)
> and `HasQuestObjectAlias` (11913 / 12052) were already called by the readers this replaces. With no pump installed
> (VR, an unverified build) `MainThread::LiveReadsAllowed()` is true and every reader reads live, as before.
> **Whether the two threads ever overlap is still not proven (#74).** This branch ships the probe that settles it: the
> `[overlap]` line (MAP "P0 OVERLAP PROBE"). Read `overlappedPlayerUpdate` and `overlappedNpcUpdateCombat` after a
> looting session and a combat session. The same line carries #84's own two counts.
> **What is NOT covered:** a worker-side engine WRITE still runs on the worker with its own live read (two container
> transfers, the drinks, the tome, the board teach, the equips: stability audit M2 / M3), MEO's API walks the pack
> inside MEO.dll when MFO calls it from the worker (`MEOBridge::CarriedGems`), and `ProcessLists::highActorHandles`
> is still walked on the worker without a lock (audit M6: every handle is re-validated, so a reallocation yields a
> missed or wrong actor, not a fault. The effect mirror's own walk of that array is on the main thread).

> **AMENDED 2026-11-16c (`fix/alias-ops-main`, INVARIANTS #83 rule 9): what a quest alias fill writes. Read on all three
> executables (objdump over `binaries/1.6.1170` and `binaries/1.5.97` unpacked, `binaries/1.7.104` as shipped).**
> - **`TESQuest::ForceRefTo(aliasID, ref)`**: 1.6.1170 0x3CDEE0 (id 25052), 1.7.104 0x3D4FA0 (the fork's id table row 25052;
>   the SAME 20 calls in the same order as 1.6.1170), 1.5.97 0x375050 (id 24523; the same logic with the hash-map steps
>   inlined, 23 calls). It looks the alias up (0x3CC1A0), takes a global scoped lock (0x2000B0 / 0x2000E0, ids 15339 / 15340,
>   beside `BGSDynamicPersistenceManager`'s 15330 / 15331) and the quest's alias write lock (quest +0xD0, 0xCC9140 to
>   0xCC9390), makes the ref's handle, and returns at once when the alias already holds that handle.
> - **The old occupant is removed by 0x3CDB00** (id 25051; 1.7.104 0x3D4BC0; 1.5.97 0x374B20): erased from the quest's
>   ref-alias map; on that reference vfunc 0x4A / 0x4B (current scene: cleared when the scene is this quest's); 0x399150 (id
>   24012, the alias's clear-ref: an actor call 0x66CCF0, the alias factions out, `RemoveSpell` 0x6C14B0 for the alias spells,
>   the alias instance out of the reference's extra list 0x2E0300); the reserved count; the quest's promoted-refs array
>   (+0x250); `BGSDynamicPersistenceManager::DemoteReference` (0x1FF470).
> - **The new occupant**: appended to +0x250 and `PromoteReference` (0x1FF290); inserted in the ref-alias map (0x292160);
>   then **0x398D20** (id 24011; 1.7.104 0x39FDE0; 1.5.97 0x340500; the SAME 23 calls in the same order on all three):
>   0x2E02A0 = the reference's `TESForm::AddChange(0x80000000)` (vfunc 0xA) and the `ExtraAliasInstanceArray` entry carrying
>   the alias's packages (0x16D350, under the extra list's own lock); each alias faction (0x68A930) and alias spell
>   (`Actor::AddSpell` 0x6C12A0, id 38716); then, for an actor with a process (actor +0xF8): a test (0x6E25D0),
>   `Actor::EndInterruptPackage(false)` (0x6745C0, id 37474) and three more calls on the process (0x6D5690, 0x713CE0,
>   0x6E32F0) with NO lock held on the actor; the alias items (0x2E21F0) and the display name.
> - **Not reached for MFO's aliases** (no stored text, no scenes): the alias flag 0x100 branch (0x3D1A00 / 0x392A10 /
>   0x3D4870) and the quest's scene loop (+0x208, 0x3A1770).
> - **So the fill is not a quest-only edit.** The quest's lock covers the quest's maps. The change flag, the AI process
>   package state and the persistence manager are actor and world state with no lock of their own in this function. A
>   worker-side fill races the actor's own update exactly as a worker-side equip did. It runs on the main thread now.
>
> **AMENDED 2026-11-16b (`fix/worker-writes-main`, INVARIANTS #83 extended): the worker makes no engine write. What was read,
> on which executable.**
> - **An unequip edits the inventory on the calling thread, for every form type.** `InventoryChanges`' unwear, 1.6.1170
>   0x22CA20 (id 16067): the form-type dispatch found on 2026-11-15 (ARMO 0x711AC0 deferred flag; LIGH 0x2E9670 and AMMO
>   0x2E9AA0 direct biped detach; WEAP: `0x6D1EE0` "is this thread in the main mask", else queue task type 0x16 through
>   0x655FD0) is followed, on every path, by 0x22CDBB to 0x22CFEF: `0x15AB40` clears the worn extra under the list's lock
>   (0xCC90C0 / 0xCC9380), `0x15F360` reads and `0x15B1D0` (`ExtraDataList::SetCount`, id 11617) writes the count, `0x1557F0`
>   compares two lists, and an equal neighbour is merged: its node is unlinked from the entry's list and the list is destroyed
>   and freed (0x1C1870 / 0x151EE0 / 0x153AB8C). So "the engine queues a weapon equip itself" is true of the 3D only. The
>   same function on **1.5.97 is 0x1E0020** (id 15828: thread test 0x63F810, queue 0x5C4950, AMMO 0x295950, LIGH 0x2954F0,
>   ARMO 0x67E3B0, then 0x10DE90, the lock 0xC072D0 / 0xC07590, `SetCount` 0x10E570 = id 11471, the frees 0x1076D0 /
>   0x134A498) and on **1.7.104 it is 0x232330** (found by its first 24 bytes, which are unique next to the mapped
>   neighbour 16059 at 0x22DA70: thread test 0x6E49E0 = id 39033 mapped, queue 0x6689C0, `SetCount` 0x160760 = id 11617
>   mapped, the frees 0x157470 / 0x15A743C). The three have the same call order.
> - **`ActorEquipManager::EquipObject`, 1.6.1170 0x6C9820 (id 38894; 1.7.104 0x6DC310):** a null-object test, a worn test on
>   the passed extra list, then ONE global recursive spin lock (0x6C9883 to 0x6C990C, owner thread id + count) around the core
>   0x6CBE30 (id 38929). It serializes equips against equips. It is not a lock any inventory reader takes.
> - **NOT read (so nothing is claimed about them):** the equip core 0x6CBE30 beyond its call list, the ALCH (drink) branch,
>   `EquipSpell` 0x6C9A00, `Actor::DeselectSpell` 0x6C4300, `Actor::InterruptCast` 0x6C3BD0, `Actor::EvaluatePackage`
>   0x66CCF0, `NotifyAnimationGraph`. None of them needed a verdict: every one of these calls now runs on the main thread
>   (`native/EngineOps.*`, `MainThread::RunOrPost`), which is where the engine's own callers run them.
> - **`TESQuest::ForceRefTo`, 1.6.1170 0x3CDEE0 (id 25052), the one engine write MFO still makes on the worker
>   (`Packages.cpp` alias fills):** it takes the quest's alias lock for writing at 0x3CDF41 (0xCC9140) and releases it at
>   0x3CE18A (0xCC9390), with a read lock (0xCC90C0 / 0xCC9380) around the alias lookup inside. The inner calls (0x3CDB00,
>   0x398D20, 0x3D1A00, 0x3D4870, 0x3A1770) were not read. That is a self-guard for the alias table, not a proof for what
>   those calls touch on the reference. Docs/REVIEW-BACKLOG.md MFO-B859.
> - **Per runtime:** no address, offset or vtable slot is new in MFO. Every engine call is the CommonLib function the code
>   already called, on another thread. With no pump installed (VR, an unverified build) `EngineWritesAllowed()` is true and
>   every call runs in place, as before.

### 0.31 MCM Helper rejects a whole config for one bad field; bind with `id`, not `modSettingName` (2026-07-28)

The MFO MCM never appeared in-game. MCM Helper's log (`MCMHelper.log` in the
prefix's `Documents/My Games/.../SKSE/`, NOT the modlist overwrite) showed
`Registered 9 mod configs` while **10** enabled mods had a `config.json` --
MFO was the one silently thrown out. A malformed config is not partially
loaded; the ENTIRE mod is dropped, with no per-mod error line.

Three things a `config.json` must get right, learned by diffing MFO against the
sibling mods **MEO and MAO** (both marth's, both register fine) in the SAME
modlist -- installed working mods are the primary source (#64):

1. **Bind each control with a top-level `"id": "key:Section"`, NOT
   `"modSettingName"` inside `valueOptions`.** `modSettingName` is not a schema
   field; its presence fails validation and drops the whole config. MEO/MAO use
   `id` everywhere and `modSettingName` zero times. This was the actual bug --
   all 18 MFO controls used `modSettingName`.
2. **`minMcmVersion` is required at root** (MEO/MAO/every LoreRim config declare
   it; value 9 is safe for basic controls).
3. **`enum` options go in `valueOptions.options`** (with optional
   `shortNames`), never a top-level `enumOptions`.

ESP-less config-only mods work fine: `sourceType: ModSettingBool/Int/Float`
persists to `Data/MCM/Settings/<modName>.ini`, which is also the tell that a mod
registered -- if that settings file never appears, MCM Helper rejected the
config. `defaultValue` inside `valueOptions` is valid.

### 0.32 How "Followers Can Loot" (Nexus 4744) actually loots, and why loose-item pickup is a PACKAGE feature, not a tick feature (2026-07-28)

marth pointed at FCL (powerofthree) as prior art for follower looting. We use
the METHOD, not the code. Teardown of the shipped 1.8 archive (ESP + BSA with
`.psc` sources; 3 `PACK`, 3 `FACT`, 3 `QUST`, 2 `SPEL`, 1 `MGEF`, globals):

* **The looting itself is NOT scripted.** The follower physically walking to an
  item and picking it up is done by **3 native AI packages** (Sandbox/Find-type
  "acquire"). That is the whole product. Papyrus does only bookkeeping.
* **Category filter = faction membership.** ~13 factions (ammo/armour/potion/
  keys/misc/ingredients/gold/books/…); the MCM adds/removes the follower from
  them; package CONDITIONS read membership to decide what to grab.
* **Combat/sneak gate = a global the package conditions read.**
  `OnCombatStateChanged` and the player's `tailSneakIdle`/`tailSneakLocomotion`
  anim events flip `CheckForCombatGlobal`/`ManualLootGlobal`; the packages only
  run when out of combat and the player is not sneaking.
* **Looted items reroute to a hidden "chest" per follower.** `OnItemAdded` on the
  follower alias → `RemoveItem` from the actor, `AddItem` to a paired container;
  the player activates the chest to collect. Followers are pack-mules.
* **SKSE tune:** `fAIDistanceRadiusMinLocation = 200` — the sandbox acquire
  radius. Independently the same 200u we chose for `kLootRadius`.

**What we take:** the engine-AI-package acquisition (real navmesh pathing to the
item, satisfies marth's "the follower must GO to the item") and the don't-loot-
while-sneaking gate. **What we reject:** the chest stash — MFO followers USE
loot (equip the better weapon, drink the potion); and the faction/MCM category
system — our GAMBIT BOARD is the category selector, finer and conditional
("loot arrows only when out of arrows") where FCL is unconditional.

**The decisive consequence for our own code.** The one thing the package method
gets for free — walking to a LOOSE world item and grabbing it — we CANNOT do
from our tick, and this crash4-reinforced fact is why. Picking up a loose ref is
`PickUpObject`, which tears down the ref's 3D and mutates the cell. Our tick runs
on a BSJobs JOB WORKER (§0.30). We had written a "marshal to the main thread"
via `SKSE::GetTaskInterface()->AddTask` — **that does not reach the main thread
in this runtime.** `Scheduler::Tick` is ITSELF scheduled with that same `AddTask`
(`Diagnostics.cpp`), and crash4's stack proves the queue drains inside
`Job_Post_process` on `BSJobs::JobThread`. Re-queuing from inside the tick lands
right back on a worker, one drain later — a delayed crash4, not a fix. So
`AddTask` in this plugin is "run soon on a worker," NOT "run on the main thread."
A real main-thread hop needs a genuine main-thread hook (a `Main::Update`-class
hook), which we have not built or measured.

Therefore loose-item pickup was CUT from the v0.7.x tick-loot path. It belongs to
the package-acquisition feature (ROADMAP "Loot Option A"): the engine walks the
follower and grabs the item — no `PickUpObject` on our side at all, exactly as
FCL's packages do. The shipping tick-loot path stays on the proven pattern:
read-only cell walk, then inventory TRANSFER (`RemoveItem`/`AddItem`) from
corpses/containers after the walk on re-resolved handles (§0.30 / #72). Inventory
transfer does not tear 3D, so it is worker-safe; `PickUpObject`/`Activate` are
not, and there is no shortcut around that.

> **AMENDED 2026-11-15 (`fix/corpse-take-main`, INVARIANTS #83): "inventory transfer is worker-safe" holds for a
> CONTAINER source only. Removing an item from an ACTOR is NOT worker-safe when the actor wears it.** Read from
> the 1.6.1170 executable (the freeze deep dive of 2026-11-15 named MFO's corpse takes as the likely trigger of
> the SKEE lock leak):
> - `Actor::RemoveItem` (0x692800, id 37797) calls `TESObjectREFR::RemoveItem` (0x2E1750, id 19689), then for a
>   LIVING non-player actor re-arms a weapon (`IsDead` vfunc 0x99 gates it; `ActorEquipManager::EquipObject`
>   0x6C9820), and always marks the combat inventory dirty (0x559D90 on `[actor+0x160]`).
> - `TESObjectREFR::RemoveItem` calls `InventoryChanges::RemoveItem` (0x228180). When the copy it removes carries
>   ExtraWorn / ExtraWornLeft (test 0x15F0A0 at 0x2286BB, presence byte 2 bits 6 and 7) and the count covers it,
>   it calls **`ActorEquipManager::UnequipObject` (0x6CA010, id 38901) at 0x22A967**, synchronously, on the calling
>   thread (queueEquip 0, forceEquip 0, playSounds 1, applyNow 0), for any actor with a process, dead or alive.
> - The unequip (0x6CC810 -> 0x6CB550 -> Actor 0x6A02A0 -> 0x6A0E70 -> the unwear routine 0x22CA20) dispatches on
>   the form type: **ARMO (0x1A)** sets the deferred 3D flag (`AIProcess::Set3DUpdateFlag(1)`, 0x711AC0) and then
>   calls `Actor::WornArmorChanged` (vfunc 0x121); **LIGH (0x1F)** detaches the torch from the biped right there
>   (0x2E9670); **AMMO (0x2A)** removes the quiver from the biped / 3D right there (0x2E9AA0); **WEAP (0x29)** is
>   the one case the engine guards itself: 0x6D1EE0 asks whether the calling thread is outside the main-thread
>   mask and, if so, queues a task (0x655FD0, type 0x16) instead of calling vfunc 0x82.
> So a follower taking a dead archer's equipped arrows on the job worker edited that corpse's biped on the
> worker, and taking a worn cuirass + helmet + boots in one tick flagged the corpse's 3D rebuild while the worker
> was still rewriting the inventory that rebuild walks. Not observed executing (principle 5): this is static
> reading plus the freeze captures; the fix does not depend on which of these paths fired. **Rule: every transfer
> whose source is an actor runs on the main thread** (`TheftGate::Take` queues it; MAP.md "CORPSE TRANSFERS RUN ON
> THE MAIN THREAD"). A container -> follower transfer (which ADDS to the follower on the worker) is unchanged.

### 0.33 The Travel package for Option A — authored from the vanilla shape, locally verified (2026-07-29)

Option A (walk-to-loot) needs a PACK riding the vanilla **Travel template
`00016FAA`**. Rather than guess the byte layout (the §0.17-class trap), dumped
`Skyrim.esm` with `esp_inspect`:

* **Travel template `00016FAA`** — PKCU inputs=3, version=3. Settable inputs:
  `0` Location (PLDT), `2` RideHorseIfPossible (Bool), `4` PreferPreferredPath
  (Bool). UNAM run `0/2/4`, XNAM `3`.
* **Exemplar `VC01FalionAtSummoningCircle` (0010FF16)** — a shipped
  alias-delivered Travel: `PLDT locType 8 -> ALIAS INDEX n` (radius in units),
  `QNAM` naming the owner quest, subrecord order EDID/PKDT/PSDT/[CTDA]/QNAM/
  PKCU/(ANAM+value)*/UNAM*/XNAM/POBA·POEA·POCA. This is the 263-instance WERoad
  movement pattern (§0.20).

`build_travel()` reproduces that verbatim; `MFO_TravelPackage (0x828)` rides
`00016FAA` with `PLDT t8 -> alias 1`, radius 128 (~arm's reach so the engine
stops the follower ON the loot), `QNAM -> MFO_LootQuest (0x80C)`. PKDT flags **0,
NOT kIgnoreCombat** — a fight must be able to pull the follower off looting.

DELIVERY is a SEPARATE quest, `MFO_LootQuest`, not a second package on
`MFO_CommandQuest`'s alias 0: a follower is only ever loot-travelling OR
cast-commanded, so two one-package quests avoid ALPC arbitration (which would
need conditions and a probe ladder to trust). alias 0 = follower (carries the
travel package), alias 1 = the DLL-filled loot ref the PLDT points at.

VERIFIED OFFLINE (no game needed): `audit_esp.py` PASS, `esp_inspect --selftest`
PASS (52 assertions incl. travel-package existence + template), and a
`--dump 01000828` byte-match to the exemplar. The NATIVE driver
(`Packages::TravelTo` mirroring `CastAt` + distance-arrival + release) and the
logistics dispatch are the next step, and like the cast package (§0.21 probes
1–5) will want 1–2 deck cycles to tune walk/arrival/release.

### 0.34 A force-filled scriptless alias is UNCLEARABLE from native code — gate the package instead (2026-07-30)

**Failure (v0.8.0/v0.8.1, walk-to-loot shipped default-on).** The follower went
UNRESPONSIVE — a priority-60 travel loop. The deck log told the whole story:

```
[loot] 000656E2: travel dispatched to 0008C9D3
(12s) [error] [loot] travel Clear DISPATCH FAILED (stale) ...
[loot] 000656E2: travel dispatched to 0008C9D3      <- re-dispatched, forever
```

Three compounding bugs:
1. **Unreachable targets.** Travel was dispatched to any loot within `fLootRadius`
   (3000u); the fixed 12s deadline could not cover that walk, so the follower
   never arrived.
2. **The alias release NEVER FIRED.** `LootTravelClear` dispatched
   `ReferenceAlias.Clear` through the **Papyrus VM**. But MFO's command/loot
   aliases are DELIBERATELY scriptless (bare alias + ALPC package, filled from
   code). With no script instance bound, the VM has nothing to dispatch
   `Clear` to and `DispatchMethodCall2` returns false every time. The FILL only
   worked because it uses the *native* `TESQuest::ForceRefTo` (id 25052), not
   the VM. **So this is a latent bug across the whole M9 alias layer** — the
   command quest's `ClearAlias` has the identical defect; it is just never hit
   because the cast path is default-off.
3. **Churn.** The stale-expiry flipped the intent inactive and the same tick
   re-dispatched, re-tasking the follower every deadline.

**Fix attempt (v0.8.2) — DECK-DISPROVEN.** v0.8.2 cleared NATIVELY via
`ForceRefTo(aliasID, nullptr)` on the theory that the `ForceRefTo(None)` Papyrus
idiom empties a ref alias. A readback guarded it (log `NATIVE CLEAR DID NOT
TAKE` on no-op). The deck settled it — the readback FIRED:

```
[loot] 000656E2: travel dispatched to 000E5F7F
[error] [loot] NATIVE CLEAR DID NOT TAKE (arrived) -- ForceRefTo(None) did not empty it
[loot] 000656E2: arrived -- nothing to take
```

So `ForceRefTo` at id 25052 KEEPS the current ref when passed null (SKSE's own
caller null-guards and never passes null — now we know why). The alias stayed
latched, follower still stuck. The readback discipline paid off: one deck cycle,
definitive answer, no guessing.

**Fix attempt (v0.8.3) — ALSO DECK-DISPROVEN.** Cleared via `TESQuest::ResetQuest`
(id 25014, same address-library window). The same readback FIRED AGAIN:

```
[loot] 000656E2: travel dispatched to 000E5F7E
[error] [loot] CLEAR STILL FAILED (arrived) -- 000656E2 latched after ResetQuest
[loot] 000656E2: arrived -- nothing to take
[loot] 000656E2: travel dispatched to 000E5F7C   <- re-dispatched, churn
```

ResetQuest does NOT drop a force-filled ref either. The lesson across TWO deck
cycles: **a force-filled alias ref is STICKY.** ForceRefTo is designed to survive
quest state changes, so neither null-fill nor reset empties it, and the VM Clear
can't reach a scriptless alias. Stop trying to clear it.

**Rejected design (v0.8.4 pre-ship) — GATE THE PACKAGE.** The plan was: leave the
alias filled, add a GLOB + a CTDA (`GetGlobalValue(MFO_LootActive) >= 1`) on the
Travel package, and toggle the global to enable/disable the package. A review
caught it BEFORE it shipped, against THIS FILE: it is exactly the §0.24/§0.25
"rooted" configuration. A false CTDA does not un-claim the actor — the priority-60
quest still CLAIMS him and now supplies no valid package, and §0.25 measured that
as **follower ROOTED**, not released. Never resurrect the gate as a release
mechanism; it contradicts the measured arbitration model two sections up.

**Fix (v0.8.4) — RELEASE BY QUEST PRIORITY (the §0.25 escape).** §0.25's own
table is the answer: at quest priority **25** (below the follower framework's 50)
the follower **follows normally even while still in MFO's alias** — the sticky
ref becomes irrelevant because a higher-priority quest reclaims him. So:
- Ship `MFO_LootQuest` at priority **25** (below the framework).
- Dispatch: `quest->data.priority = 60` (above the framework) + fill aliases +
  `EvaluatePackage` → MFO claims, follower travels.
- Release: `quest->data.priority = 25` + `EvaluatePackage` → framework reclaims,
  follower follows. No clear needed; the alias stays filled.

`data.priority` is the LIVE arbitration field — the claim structs
(`ExtraAliasInstanceArray` / `BGSRefAliasInstanceData` = `{quest*, alias*,
instancedPackages*}`) cache no priority, so there is no stale-read path; MFO
already reads it live for contention (`Packages.cpp`). Two properties make this
the right call over an alias-script + VM `Clear` (also viable, but 3 unproven
build/runtime steps whose failure REPRODUCES the latch): (1) **fail-safe** — if a
runtime priority write were somehow not honoured, MFO never outranks the
framework and the follower simply never travels (a quiet no-op, not a latch); (2)
**no rooted window** — the follower is ALWAYS claimed by SOMEONE (MFO@60
travelling or framework@50 idle), never claimed-with-nothing.

CAUTION on "self-heals on load": priority is form data, but an IN-SESSION load
does NOT re-read the ESP — the form keeps whatever the DLL last wrote. Only a
fresh process start reads the shipped 25. So the reset is NOT automatic: it is
`ReleaseAll` force-writing idle priority on kPreLoadGame / post-load reconcile /
kNewGame / revert. That write is LOAD-BEARING for every in-session load (load an
earlier save mid-travel without quitting and the quest is still 60) — do not
delete it as "redundant".

**Dismissal is the one case priority can't cover:** a dismissed follower has no
framework claim to reclaim him, so at priority 25 MFO's alias is his SOLE claim
and he keeps travelling (and re-latches every load — the alias IS serialized).
There, EVICT him: force-fill alias 0 with the PLAYER (a REAL `ForceRefTo`, which
works — only the null clear is a no-op), removing his alias instance; the player
is not AI-package-driven so the slot is inert. *(The "inert" claim was later
DISPROVEN — a player in a package-carrying alias breaks furniture; the evicting
ref is a non-actor XMarker since v1.0.25, see §0.38.)* The churn LRU (arrival
marks a DONE corpse) and walkable radius / scaled deadline / closest-first all
stand.

TAKEAWAY: you cannot reliably CLEAR a force-filled scriptless alias from native
code with the natives we have — `ForceRefTo(None)` (25052) and `ResetQuest`
(25014) both no-op the drop, and the VM `Clear` can't reach a scriptless alias.
But you do NOT need to clear it. Per **§0.24/§0.25 (read them — arbitration is by
the priority of the quest whose alias CLAIMS the actor, NOT by package
validity)**, the way to release is to drop MFO's quest BELOW the follower
framework (25 < 50) so the framework reclaims him — the filled alias is then
harmless. Do NOT gate the package to release: a claimed quest that supplies no
valid package ROOTS the follower (§0.25, measured). For a DISMISSED follower
(no framework to reclaim) evict alias 0 with a real `ForceRefTo` — to the
player as first shipped; to the non-actor marker since v1.0.25 (§0.38).
The command-quest cast path's `ClearAlias` is latently broken the same way (VM
Clear on a scriptless alias) — it should adopt priority-release too, not a gate.

### 0.35 A package's preferredSpeed byte is INERT without the 0x2000 "Preferred Speed" flag (2026-07-30)

**Failure (v0.8.2, same deck run).** The follower reached loot but WALKED —
dispatch→arrive was ~8.6s for a near-room target (~89 u/s, walk speed) — despite
the travel package's PKDT byte 6 (preferredSpeed) set to `2 = Run`. Byte 6 alone
did nothing.

**Root cause.** In SSE's PKDT, `preferredSpeed` is honored ONLY when general
flag bit `0x00002000` is set. Our travel package shipped `flags=0x00000000`
because the VC01 exemplar comment had mislabelled `0x2000` as "AlwaysSneak" and
cleared it — so the Run byte was inert and the actor used its default gait.

**Proof (game data, not lore).** Scanned all 5,961 `PACK` records in Skyrim.esm:
- WITHOUT `0x2000`: byte 6 is `2` in 4,386 / 4,502 — the inert struct default.
- WITH `0x2000`: byte 6 spreads 124 / 282 / 703 / 350 across Walk/Jog/Run/FastWalk.
The speed byte only *means* anything when `0x2000` is set. Enum confirmed:
`0=Walk, 1=Jog, 2=Run, 3=FastWalk`.

**Fix (v0.8.3).** Travel package PKDT flags = `0x00002000` (Preferred Speed
enable) + byte 6 = `2` (Run). `0x2000` is NOT the ignore-combat bit, so a fight
can still pull the follower off travel — the "no logistics in combat" rule holds.

TAKEAWAY: when copying a vanilla package byte tail, do not trust an inherited
flag *label* — a mislabelled flag silently disabled a whole feature (the gait).
To make a package obey a preferredSpeed, SET `0x2000`. The Jog/Run MCM toggle
(task 16) picks byte 6; the flag must stay on for it to matter.

### 0.36 A RUNTIME priority change does NOT re-arbitrate an actor's owning quest — the claim is locked at ALIAS-FILL time (2026-07-30)

**The four-day walk-to-loot ghost, finally measured.** v0.8.4 released the loot
follower by "dynamic priority": ship the loot quest at 25, `quest->data.priority
= 60` at dispatch, drop to 25 to release (Fable's #3, chosen for its "fail-safe"
property over an alias-script + VM Clear). It never moved the follower. A WALK
diagnostic (log `GetCurrentPackage()` each travel tick) settled it:

```
WALK->000E5FC1: onTravelPkg=false curPkg=0005C84B prio=60 dist=633
```

`prio=60` (the field write took) but `onTravelPkg=false`, `curPkg=0005C84B` =
**PlayerFollowerPackage** — the follower stayed on his vanilla follow package and
`dist` never shrank. So MFO set priority 60 yet did NOT win the follower, even
though §0.25 says 60 > the framework's 50.

**The mechanism.** The engine locks in an actor's OWNING QUEST for package
arbitration when the ALIAS INSTANCE IS CREATED (the `ForceRefTo` fill), using the
quest's priority AT THAT MOMENT. A later write to `quest->data.priority` updates
the field but does NOT re-run owning-quest arbitration — `EvaluatePackage`
re-selects the package *within* the current owner, not *which quest owns* the
actor. The loot alias was filled while the quest was still 25 (< 50), so the
follower's owner stayed the framework; bumping to 60 afterwards changed nothing.
This directly contradicts the "arbitration reads priority live, no cache"
structural guess that made dynamic-priority look safe — the number IS read live
for *package* selection, but the *ownership* claim is snapshotted at fill.

Corroboration: the COMMAND quest, which ships at STATIC 60 and DOES make
followers cast (§0.25), proves the same fill under a fill-time-60 priority wins.
The only difference was static-vs-runtime priority.

**Fix (v0.8.8) — STATIC 60 + release by EVICTION.** Ship the loot quest at a
static 60. ENGAGE by filling alias 0 with the follower (owner locked at 60 > 50 →
MFO wins → travels). RELEASE by EVICTING him — `ForceRefTo(alias 0, PlayerRef)`
*(the evicting ref is the non-actor marker since v1.0.25 — PlayerRef in a
package alias breaks furniture, §0.38)* — which replaces his instance so the
framework reclaims him (dropping the number would not un-claim him either —
the mirror of the same law). Rooting is BOUNDED,
not impossible: alias 1 (corpse) fills before alias 0 (follower), so there is no
claim without a destination; the only claimed-with-no-destination state is a
corpse deleted mid-leg, caught on the next serviced tick (Holding → retarget or
evict, worst case one `fBatchLinger`) and overridden by combat regardless.
`ReleaseAll` evicts on load.

TAKEAWAY: to hand an actor between your quest and a framework at runtime, you
must change ALIAS OCCUPANCY (fill / evict-to-a-throwaway-ref), NOT the quest
priority number. Priority is a build-time dial; the alias is the runtime switch.

### 0.37 The main-thread pump: a queue drained from the player's Update vfunc — the only real road to main (2026-07-31)

`SKSE::GetTaskInterface()->AddTask` does NOT reach the main thread in this
runtime — the queue drains inside `Job_Post_process` on `BSJobs::JobThread`
(§0.32's crash4, re-proven twice today by the econ-probe vendor-read stacks).
Anything that must run where the engine mutates live state — a live merchant's
inventory, 3D teardown, cell mutation — therefore had NO road to main at all.

`native/MainThread.{h,cpp}` builds that road: `Post(std::function<void()>)`
enqueues under a mutex from any thread; a vfunc hook on the PLAYER's per-frame
`Update` swaps the queue out under the lock and runs the batch OUTSIDE it (so a
drained fn can re-Post without deadlock; the repost lands next frame). The hook
target is `RE::VTABLE_PlayerCharacter[0]` at index **0x0AD** —
`Actor::Update(float a_delta)`, read from the pinned CommonLibSSE-NG
(`include/RE/A/Actor.h:367`, vcpkg 3.7.0 = CharmedBaryon @ c4ab853), NOT
Targeting's 0xE4 (`UpdateCombat`). Hooking the PlayerCharacter vtable rather
than Character's means the thunk fires ONLY for the player: once per frame, on
the main thread, with zero per-NPC cost. `Update` is `SKYRIM_REL_VR_VIRTUAL`,
so on VR the install refuses (same doctrine as the §0.14 hook) and `Post`
becomes a dropping no-op instead of an unbounded leak.

First consumer: the economy probe (#21). `ServiceFollower` (worker) Posts the
probe with the follower captured by HANDLE (re-resolved main-side — a raw
pointer could dangle across the frame of delay) and the logistics gambits
copied BY VALUE (the worker's `FollowerState&` points into `g_followers`,
which the main thread itself edits via the board). The probe's own 15 s / 60 s
rate limits make the per-idle-tick Post cheap. This run doubles as the
measurement that pump-side vendor reads do not crash, ahead of any real barter.

TAKEAWAY: worker → main is `MFO::MainThread::Post`, never `AddTask`. Capture
handles and copies, not references — a frame passes before the fn runs.

### NOT yet proven, despite the session *(as of 2026-07; pruned 2026-09-07)*
- ~~**The populated co-save ROUND-TRIP.**~~ **CLOSED — see §0.11.** *(The
  sub-bullet below survived the strikethrough for two months and still said
  "this is the next test" about a question §0.11 had already answered. Kept
  only as history; it is NOT an open item.)*
- (historical, CLOSED by §0.11) v0.4.1 *saved* a real record twice
  (`saved 1 follower record(s), schema v2`) and *loaded* empty saves cleanly,
  but the save-with-a-record was never reloaded in-session.
- **Boss/dragon multipliers on the right actors.** The boss test surfaced a
  bug (§0.7 / the v0.4.2 fix), so the corrected classification is untested.
- **`TESCombatEvent` volume** at scale — no large battle occurred.
- **The retention answer at all** — the one test was confounded (§0.6). Genuinely open.

The living truth for behavior will always be `native/plugin.cpp`. When this
file and the code disagree, the code is right.

### 0.38 PROVEN: evicting with the PLAYER breaks furniture — displace with a non-actor XMarker, and sweep the player latch out of old saves (2026-08-05, v1.0.25/26)

**Failure (deck, v1.0.24 line).** The player was ejected from furniture
(chairs, mining, workbench) ~1/sec. Two stacked causes, both field-measured:

1. **The eviction ref was the PLAYER.** Release-by-eviction (§0.36) displaces
   the follower by force-filling the ACTOR alias with another ref — and we
   used the player. But the alias CARRIES a travel/flee package, and an actor
   in a package-carrying alias gets pulled out of furniture to run it. The
   engine does this to the player exactly as it would an NPC.
2. **Churn armed it ~1/sec.** Logistics' arm gate measured the CORPSE to the
   player, but the release gate measured the FOLLOWER (leash ×1.15) — a
   follower parked past the leash armed toward an in-leash corpse and was
   instantly released "left leash", every tick (deck: 5× in 8 s).

**Fix (v1.0.25):** displace with a session-minted, force-persisted, NON-ACTOR
XMarker (base 0x3B, `PlaceObjectAtMe` at kPostLoadGame/kNewGame — main thread
only). The follower is released identically (his alias instance is replaced),
but nothing runs a package on a non-actor. Plus the churn guard: never ARM a
new excursion when the follower is already beyond the release margin.

**The second half (v1.0.26), and the bigger lesson:** the alias fill is
ENGINE-SERIALIZED, so every save written by ≤1.0.24 already carried the player
latched in up to five package aliases — and v1.0.25's sweep skipped the player
(`held != player`), so the symptom survived the fix. Deck log signature of a
standing latch vs live churn: **"marker minted, zero evictions all session,
symptom persists."** The sweep now displaces ANY actor occupant including the
player (only once a real marker exists to displace with) and proves it with
the `VerifyDetachedFrom` readback on the player.

TAKEAWAY: (a) never force ANY actor you don't intend to drive into a
package-carrying alias — "the player is inert in the slot" was false; a
non-actor is the only inert occupant. (b) A fix to future writes never cleans
engine-serialized state old versions saved: stop writing it AND sweep it on
load. (c) A stored `ObjectRefHandle` can resolve to a different ref after a
cross-save load — validate the base form before trusting it.

### 0.39 A runtime package instance's nameMap carries TYPES, not names — the v1.0.27 forced cast NEVER fired (2026-08-05, v1.0.32)

**Field finding (deck, v1.0.30/31, Marcurio session 15:14–15:33).** Every
force-on-miss died with

```
[error] [pkg] template input 'Spell' is not declared on package FE090820
```

~12+ times in 19 minutes, zero `[cast] … FORCED` lines ever — and each error
was followed by `[eval] fired rule N`, i.e. the miss fell through to the
INVISIBLE `CastSpellImmediate` apply. **The hybrid's force half was dead in
the field from the day v1.0.27 shipped**; the runtime input-mutation surface
was flagged "verify before building" in §0.17 and never was (#57's shape,
again).

**Root cause.** `FindInput` resolved the input NAME ("Spell") through
whichever nameMap it found FIRST, falling back to the template's map only
when the instance's map POINTER was null. At runtime the instance's map is
NON-null but carries the ESP instance's `ANAM` strings — which are input
**TYPES** ("TargetSelector", "SingleRef", "Bool"), not names; the names
("Spell" = uid 3, "Target" = uid 4) live only on the vanilla UseMagic
template `000504F5` (§0.17's dump). Miss ≠ missing map, and the fallback
never ran.

**Fix (v1.0.32):** instance map first, template map **on a lookup miss**,
statically-known template uids (Spell=3, Target=4) as last resort with a
one-time dump of what both maps really held — the dump line is the next deck
session's confirmation of the runtime shape. A wrong uid cannot silently
stomp: `ReadTarget` validates the resolved slot's reported type name before
anything is written (the guard doing exactly the job it was built for).

**Three adjacent findings, same session:**

1. **The permit needed pacing, not just the deny.** v1.0.30's
   cooldown-spanning latch kept the DENY up but also the force-YES:
   `fCastCooldown` only ever gated the re-EQUIP (`Loadout::Prepare`), and
   with the spell still in hand the AI machine-gunned it — deck: **4 gambit
   casts in 2.2 s** (15:32:13–15). v1.0.32 stamps `permitAfter` onto the
   latch entry (`NoteCooldown`, from `Loadout::StartCooldown`); within the
   window the thunk denies the WANTED spell too. Deny and permit are two
   dials on one latch.
   **CORRECTION 2026-09-23: THIS MECHANISM IS DELETED.** `permitAfter`,
   `NoteCooldown` and the pacing deny are gone from `CasterConsent.cpp`. The
   owned-cast model makes the engine's own cast timing the floor (marth's
   ruling, [[cast-cooldown-inert-is-correct]]), and the pace was NOT inert as
   that ruling assumed: consent stands down only while a client cast claim
   LIVES, so in every no-claim window the deadline paced a spell the follower
   had already charged — measured 3.7 s of a 5.3 s hold, field 2026-09-23. The
   burst this fixed (4 casts in 2.2 s) has not been re-observed since the
   owned model landed; if it returns, the fix is NOT a cast-time pace here.
   `Loadout::StartCooldown`'s `g_coolUntil` re-EQUIP debounce is untouched.
2. **The deny was suppressing combat potions.** `CombatMagicCasterRestore`
   is also the drink-potion caster (§0.29 scope fact, now load-bearing): the
   unconditional !isWanted deny covered a latched follower's own combat
   drinking. v1.0.32 denies only `formType == Spell`.
3. **H3 release flicker was a sub-tick leak.** The [cast]-then-DENIED pairs
   10 ms apart (15:29:06.876/.887, 15:30:36.179/.189) were casts slipping
   through single-service-tick latch drops (condition flicker) and
   in-flight releases. The consent latch now holds for the COMBAT'S
   duration once armed; H3 still releases the SPELL (hand occupancy is
   pacing), but the deny releases only at combat end / dismissal / revert.

**Deliberately NOT armed: the package self route.** Fixing FindInput would
have armed `CastSelf`'s runtime mutation for the first time — writing
`targType 6` into the shipped record, which carries an **authored QNAM**
(its authored target is t4 → alias 1). QNAM on a record none of whose live
inputs names an alias is the rev-4 CTD's surviving suspect (§0.22), a
zero-precedent cell. `Begin()` now declines self (`Decline::SelfRoute`) and
cast_self misses stay on the silent fallback until a dedicated probe (P4)
clears QNAM+t6.

**UNPROVEN until the next deck soak:** *(written pre-v1.0.33; RESOLVED
2026-09-07 — see the note under this list)* the fixed foe-route force
actually casting (watch `[cast] … FORCED … at …` with no `template input`
errors); the static-uid last resort ever running (the dump line); `[consent] …
pacing` once per window; and the P1 combat-style probe (`bProbeCastStyle`,
`MFO_CastStyle` 0x832 — `CombatController::combatStyle` at 0x38, below the
§0.29 divergence, pinned-header-verified) answering whether a caster-forward
style raises the CheckStartCast ask rate. Promotion waits on the log (#57).

> **RESOLVED (recorded 2026-09-07, never promoted at the time).** The forced
> foe-route cast was deck-verified in **v1.0.32** and the **P1 combat-style
> probe was largely OBVIATED by v1.0.33** (`Docs/STATUS.md`, the v1.0.32/33
> entries). This paragraph is retained for the reasoning trail; it is not an
> open test. The cast question that IS open is the one in §0.45 (claim TTL)
> and RC1 of `Docs/DIAG-2026-09-06-deny-heal-failures.md` (heal-slot thrash).

### 0.40 The CasterConsent HARD-ABORT root cause, and why the forced-cast trigger is OBSERVE-AND-REPLICATE, not the guessed TESActionData drive (2026-09-04)

**The HARD-ABORT.** Deck logs (`0002F3B8` / `FF001BA4`, the Mysticism Fast Healing
Conc+Self shape) recorded MFO's own exact-bounding gate hard-aborting a follower's
OWN forced cast mid-stream. Root cause: `CasterConsent::ConcUnboundedDeny` bars a
tracked follower's concentration cast at `iCastControl` Exact unless MFO can prove
the stream is one it is itself metering. The ONLY proof that gate recognized was
the legacy alias-package stream (`Packages::StreamLive`, written exclusively by
`Packages::Begin`). Every other cast MFO arranges — `ConcProxy`'s delivery-flipped
direct force, and the new `ComposedCast` executor — reaches the combat thread
through the same `CheckCast` (0x0A) thunk, but neither one was ever registered as
"MFO's own" anywhere the gate could see. Exact-bounding read them as an unbounded
AI stream and vetoed them. That is the HARD-ABORT.

**The fix.** `CastBounds` (`native/CastBounds.h/.cpp`) generalizes the one-slot
`g_liveStream` contract into a lock-free 8-slot `{atomic key, atomic expiry}`
registry: writers (worker or main thread) `Arm(actor, spell, proxy, ttlMs)` before
an executor touches the hand, the combat-thread `Live(actor, spell)` reader is a
couple of relaxed atomic loads (no lock, no engine call), and a torn, cleared, or
expired slot reads as no-match — the fail-safe direction is always toward a deny,
never toward a false permit. Three sites in `CasterConsent.cpp` now check
`CastBounds::Live` ahead of a deny: `ConcUnboundedDeny` itself, the
`CheckStartCast` advisory thunk, and `CheckCastThunk` (0x0A) — a registered cast
early-passes all three, exactly as the legacy package stream always did for the one
route it covered. `CastBounds::Reset()` runs beside `ConcProxy::Reset()` at
`kPreLoadGame`.

**Why `ComposedCast::Try` is the only caller, by design.** `CastBounds::Arm`
today has exactly ONE caller. `ConcProxy`'s plain `kInstant` `CastSpellImmediate`
direct force never calls it and needs to: `CastSpellImmediate` skips the
`MagicCaster` state machine entirely (§0.13's `RequestCastImpl → StartChargeImpl
→ StartReadyImpl → StartCastImpl → FinishCastImpl`), so it never reaches the
hooked `CheckStartCast`/`CheckCast` thunks in the first place — those thunks fire
only when the ENGINE deliberates a cast through that state machine. `ConcProxy`
has SHIPPED and heals correctly at `iCastControl` Exact with no HARD-ABORT; the
deck HARD-ABORT (`0002F3B8`/`FF001BA4`) was specific to the AI-deliberated
heal-anim PACKAGE build (the shelved `feat/heal-anim-proxy`), never the plain
kInstant path. `ComposedCast`'s future hand cast is the one MFO-driven cast that
WILL deliberate through the real state machine — that is the whole point of the
trigger, a real animated cast — so it is correctly the only path that needs the
bound.

**The trigger decision — record this honestly.** `SPEC-FORCED-CAST.md`'s original
design guessed the forced-cast TRIGGER would be a hand-built
`RE::TESActionData::Process` call driving `ActionRightAttack`/`ActionRightRelease`
through the four authored `BGSAction` FormIDs — an "action seat" drive. **That guess
was NOT built.** It was never proven against a real engine call, and a hand-built
`TESActionData::Process` invocation is exactly the kind of version-fragile,
offset-shaped mechanism this codebase tries to avoid when a safer alternative
exists.

The steering call (2026-09-04, marth-approved) replaces it with
OBSERVE-AND-REPLICATE: a parallel APMF passive observer, seated at the same 0xAD
`Actor::Update` hook APMF already uses, will passively CAPTURE the engine's own
real full-animation NPC cast sequence during a normal deck combat cycle — the
`MagicCaster` state machine transitions, the animation-graph cast events, and the
charge/fire boundary, all as the engine itself actually drives them, not as
guessed from static analysis. MFO's executor will then REPLICATE that captured,
field-proven sequence in the one isolated seam `ComposedCast::DriveObservedCast`
(`native/ComposedCast.cpp`).

> ## ⚠ SUPERSEDED 2026-09-06 — DO NOT PLAN AGAINST THE STATUS BELOW
>
> The OBSERVE-AND-REPLICATE plan above was **abandoned, not completed**.
> `Docs/CAST-DELIVERY.md:281-289`: *"the MFO-side hand-drive is RETIRED …
> `native/ComposedCast.cpp`'s `DriveObservedCast` family … were retired from MFO
> entirely."* There is no `DriveObservedCast` symbol in `native/` on `main`;
> `ComposedCast::Try` now claims through APMF (`ClaimHealCast` →
> `APMFBridge::RequestCast`) and the animated cast is driven by **APMF's four
> `CombatMagicCaster` seats + `CheckShouldEquip`**, not by an MFO hand-drive.
> The animated path is FIELD-PROVEN (17 animated offense fires in the
> 2026-09-06 deck session). Read `Docs/CAST-DELIVERY.md` and §0.41/§0.42 below
> for the mechanism that actually shipped. The paragraphs beneath are kept for
> the reasoning trail only.

**Status: UNPROVEN, awaiting the observer's captured sequence.** *(HISTORICAL —
see the SUPERSEDED banner above; every present-tense claim in this paragraph was
true on 2026-09-04 and is false on `main` today.)* Nothing about the
trigger has been field-tested. `DriveObservedCast` today is a stub that
unconditionally returns `kNotImplemented`; `ComposedCast::Try` degrades to the
caller's `kInstant` apply on every call. The executor scaffold around it — the
APMF `kIntent_Cast` claim (ABI v5, `APMF_API.h`/`APMFBridge`), the `CastBounds` arm,
the observe hand-off into `Diagnostics::SpellSink`, the restore path, and the
per-follower degrade backoff — is built and wired, but the whole module is
runtime-inert (byte-identical to today's heal) until the captured sequence lands
and `DriveObservedCast` is filled in against it. Do not treat any part of the
trigger as implemented until that happens.

---

### 0.41 `CombatMagicCasterRestore` is a caster the engine builds rarely, and built NONE until APMF's seat-0 classify keyed the spell into the Restore row (2026-09-05/06)

**Status: PROVEN (MFO).** AE 1.6.1170, deck (Tuxbornrc1). **Read the census by
DATE and by SEAT CONFIGURATION — the three counts below are from different
sessions with different code, and reading them as one number produces a false
"never".** Each line is what the passive `[obs]` / `[ch.8b seat 0x0A]`
`GetMagicTarget[ENTER]` probes actually counted:

| session | seats installed on | Offensive | Reanimate | Restore |
|---|---|---|---|---|
| 2026-09-05, run 1 | Restore ONLY | 69 | 3 | **0** |
| 2026-09-05, run 2 | Restore ONLY | 56 | 0 | **0** |
| **2026-09-06 (`APMF.log`, re-counted 2026-09-07)** | **Restore + Offensive** | **120** | **5** | **3** |

**What the three rows together say.** Restore is a caster the engine builds
**rarely but really**: **3 Restore constructions for every 120 Offensive in one
8-minute session — 2.5% of the Offensive count (3 ÷ 120; as a share of the 123
Restore+Offensive constructions together it is 2.4%).** Name the denominator when
you quote it.

**Why the two zero rows are zero — ONE explanation, not two (corrected 2026-09-07).**
An earlier draft of this section said they "measure a period when the observation
machinery on that vtable was itself inert … an artefact of the instrument". **That
is WRONG and is retracted.** In those runs the seats were installed on Restore
**ONLY**, so the Restore vtable was precisely the thing being watched, and the same
probes still counted Offensive at 69 and 56 — the instrument was working. The real
explanation is the one under "Minting the ITEM is not sufficient" below: **the
engine genuinely constructed no Restore caster until APMF's seat-0 classify forced
the claimed spell's effect to key into the Restore row `(Health, self=1,
hostile=0)`.** Before that the engine never considered a Restore caster warranted,
so there was nothing to observe. **Do not quote the 0-Restore figures as current,
and do not say "never".**

**Why it matters more than the number.** Five cast seats were designed, written,
reviewed, CI-green and DEPLOYED onto the Restore caster's vtable — and in the two
sessions that followed they executed ZERO times, because the engine built no such
caster to seat. The lesson survives the corrected count intact and is if anything
sharper: even once the classify makes the caster appear, a 2.5%-of-Offensive
construction rate is far too thin to hang a mechanism on, and none of it was
visible until somebody counted. That is the incident behind CLAUDE.md principle 5,
*"disassembly proves a path EXISTS, not that it RUNS"*, and it is the reason
this file's PROVEN-vs-RESEARCHED distinction is load-bearing rather than
bureaucratic.

**The mechanism, CONFIRMED (2026-09-05 disassembly, AE 1.6.1170).** There is no
persistent "caster set". `CombatMagicCasterRestore` is minted **per cast, from
whatever item occupies the behaviour EQUIP SLOT**:
`CombatBehaviorThread` → equip slot → `CombatBehaviorEquipContext` →
`CreateContextNode1<CombatBehaviorContextMagic, EquipContext::GetItem()>` →
ctor `0x89eae0` → item vtable slot `0x15` `CreateCaster` → `0x81f710` → caster
vtable `0x18cc890`. Restore caster vtable `0x18cc890` / Offensive `0x18cc4a0`;
Restore ITEM vtable `0x18d0570` / Offensive twin `0x18d0ff0` (23 slots; slot
`0x15` = `CreateCaster`, slot `0x0B` = `GetCategory`, Restore returns 1,
Offensive 0). Two hypotheses were KILLED by this: "the caster set is built once
at combat start" and "we hooked the wrong caster family".

**Minting the ITEM is not sufficient.** A later run confirmed a Restore
`CombatInventoryItem` present and STILL 0 Restore casters in THAT run: the item
table and the caster construction are populated by different mechanisms. Restore only
began to be constructed once APMF's **seat 0 classify** forced the claimed
spell's effect to key into the Restore row `(Health, self=1, hostile=0)` —
i.e. the engine had to be persuaded a Restore caster was warranted at all.

**Practical rule:** before installing a seat on ANY caster category, take a
census first (a passive, rate-limited count of constructions per vtable,
including the ZERO case — `#46`). A category with a zero census is not a seat
site, it is an open research question. **And record the seat configuration
beside every census**, because an observation probe that only fires from the
seat you are trying to justify cannot distinguish "the engine never built it"
from "we were not looking" — which is exactly how the 0-Restore figure above
came to be quoted as "never".

---

### 0.42 Weapon/spell EQUIP arbitration is TWO-LEVEL: a real score compare WITHIN a category, first-come and score-BLIND ACROSS categories (2026-09-06)

**Status: PROVEN (MFO).** AE 1.6.1170. Confirmed by disassembly (Opus "PASS S",
2026-09-06) AND field-observed running the same day: 259 probe lines from the
GROUP C `[AiCastSeats] EnableWeaponScoreProbe` on the deck caught real followers
scoring real named weapons (`'Cicero' WEAPON-SCORE class=Melee cat=0
item='Ebony Dagger'`, `item='Scimitar' engineScore=29`, `'Jesper the Guard' …
item='Elven Dagger'`).

**Level 1 — WITHIN a category: a real comparison.** The candidate array is
sorted ASCENDING by `itemScore` (comparator `0x815220` on `+0x18`) and the
selector **pops from the END** (`0x813998 dec ecx`), so the highest score wins.
Per-class `CalculateScore` is vfunc `0x0C` at `vt+0x60` and is separately
hookable:

| class | vtable RVA | `CalculateScore` | category |
|---|---|---|---|
| Melee | `0x18c9028` | `0x8183e0` | **0** |
| Ranged | `0x18c90d8` | `0x8188b0` | **0** |
| Shield | `0x18c9188` | `0x818df0` | **3** |
| OneHandedBlock | `0x18c9238` | `0x819250` | **6** |
| Torch | `0x18c92e8` | `0x819480` | **3** |

Melee and Ranged SHARE category 0, so a score bias DOES decide melee-vs-ranged
and which-sword. Torch and Shield share category 3.

**Level 2 — ACROSS categories: first-come-first-served, score-blind.** The walk
is the fixed order table `[1, 2, 4, 0, 3, 5, 0, 6]` plus a slot-bitmask
occupancy test (`0x8139b4 … test [r15+0x130],eax; jne skip`). No score is
compared across categories at all. **Weapons (cat 0) are walked AFTER 1/2/4, so
a weapon score can NEVER beat a spell that already claimed the hand** — and
conversely, Restore is category 1 and therefore walked FIRST, before Offensive
(0). Confirmed loop head `0x813970`.

**Two traps this closes.**
- **Weapon-vs-magic is NOT a score problem.** Steering the score cannot move
  that decision; the lever is `CheckShouldEquip` (`0x0F`) admission, i.e. a
  per-facet deny, not a bias.
- **`+0x40` is NOT the weapon score.** Score is `itemScore` at **`+0x18`**
  (`sizeof(CombatInventoryItem) == 0x30`, so `+0x40` is past the base object);
  `+0x40` is a derived magic-class field written by `0x819d30`.

**The pipeline is COMBAT-ONLY** (exhaustive rel32 caller scan): `0x8134c0` ←
Init `0x80f010` / Update `0x80f380`; `0x80f380` ← ONLY `0x558a84`
(`CombatController::Update` `0x5589b0`) ← ONLY `0x6b7042` (per-actor combat tick
`0x6b6e70`), which at `0x6b6edc` skips the whole block when `actor+0x160`
(the `CombatController`) is null. Out of combat, score-steering is unreachable.

**Calibration warning:** real engine scores measured on the deck sit in the
~0.08–29 range. APMF's `kScoreSteerBias` is `100000.0f` — that does not steer a
comparison, it obliterates it. Size any bias to the observed range before
enabling it.

**Still open** (do NOT state as fact): what categories 1/2/4/5 individually are
(only `0` = weapons, `3` = shield+torch, `6` = OneHandedBlock, and "1/2/4
precede 0" are confirmed); the steady-state `rescoreInterval`; whether the
duplicate cat-0 entry in the order table is an off-hand fill.

**CORRECTION (2026-10-12, RE 10-12, both runtimes; `Docs/WEIGHTING-INVENTORY.md` "Disassembly evidence"
and SUMMARY item 1). Two statements above are WRONG and are superseded here (left in place as the record):**
- **OFFENSIVE MAGIC IS CATEGORY 0, WITH THE WEAPONS.** `CombatInventory::AddItem` (AE `0x811AC0`) files every
  item into `inventoryItems[GetCategory()]` (vfunc `0x0B`, call `0x811BA1`, index `0x811BA7`). Melee, Ranged and
  every OFFENSIVE magic or staff item return **0**. Restore returns 1, Ward 2 or 3, the buff and utility casters
  (Summon, Armor, Cloak, Invisibility, BoundItem, Stagger, Paralyze, Reanimate) 4 or 5, Disarm and Light 4,
  Shield and Torch 3, OneHandedBlock 6. So "a weapon score can NEVER beat a spell that already claimed the
  hand" holds only for Restore / Ward / buff spells (categories 1/2/4, walked first). **Weapon versus OFFENSIVE
  spell is a real score comparison inside category 0.** "Weapon-vs-magic is NOT a score problem" is likewise true
  only across categories. The "still open" line above is answered for 1/2/4/5 by the same disassembly.
- **THE SCORE RANGE IS NOT 0.08–29 IN GENERAL.** That range is the 09-06 Tuxborn run only. The LoreRim deck logs
  of 2026-10-12 (game 1.6.1170, 4629 `WEAPON-SCORE` lines: Melee 917, Ranged 3562, Shield 94, Torch 56) span
  **0.22 to 1320** (median **147**, p90 154, max 1320 `Harbinger's Battleaxe`); spell items scored 10.08, 504
  (Healing) and 1008 (an unclaimed proxy). Between two rescore passes an item's score drifts about **±2%**, and the
  largest single rise seen was **3.94%**. That is why Harbinger's ABI 22 lift is RELATIVE (D1, "a step above" the
  best competitor: 5% + 0.01, `APMF_API::kEquipPrefStepRel` / `kEquipPrefStepAbs`) and not an additive constant:
  the old `+1000` steer loses to a 1320 battleaxe or a 1008 spell. Size nothing against a fixed range.
- The rescore cadence is about once a second per actor in combat (`0x80F573 mov [r14+0x198], 1.0f` after each
  pass; `dirty` at `+0x1C4` resets the timer at `0x80F3B8`). A top-scored item out of range is skipped by the
  selector's range gate (`0x813A2F`, vfunc 6 max range): a preferred bow at melee range is the engine being right.

---

### 0.43 `0x811a10` is a DEAD TWIN with zero callers; the live rescore is inlined in `CombatInventory::Update` (2026-09-06)

**Status: PROVEN (MFO)** — by exhaustive caller scan, 2026-09-06.

The score pass at **`0x811a10`**, which an earlier notebook cited as the rescore
entry point, **has ZERO CALLERS**. The LIVE rescore is **inlined in
`CombatInventory::Update` `0x80f380`**:
`0x80f40e call [rax+0x60]` (the per-class `CalculateScore`) →
`0x80f415 movss [rax+0x18], xmm0` (store into `itemScore`) →
`0x80f444 sort` → `0x80f55d call 0x8134c0` (the selector).

**Hooking `0x811a10` would have shipped another dead seat**, the second time in
one week that the same shape nearly cost a field cycle (the first was §0.41's
Restore seats). The static analysis behind §0.42 was checked against this and
IS on the live path — that is what the GROUP C field probe proved.

**Rule: verify CALLERS before hooking anything.** A function that disassembles
beautifully and is called by nobody is indistinguishable, in a review, from one
the engine runs every frame.

---

### 0.44 APMF's `0x49` `CheckForCurrentAliasPackage` redirect fires ONLY when NUDGED with a PUBLISHED claim — the engine never re-asks on its own (2026-09-06)

**Status: PROVEN (MFO).** Deck session 2026-09-06, MFO `843490ac` / APMF
`84872e0d`. Full accounting: `Docs/DIAG-2026-09-06-loot-travel.md` §2.

The hook wins when it is consulted: `claimedHits=16 winHits=16`, `won=true`
16/16. **But every one of those 16 hits reconciles, hit by hit, to an explicit
MFO or APMF nudge** — a `Release()`/leg/clear call that ran while a claim was
visible. Four heartbeat checkpoints (0, 8, 14, 16) each match the nudge ledger
EXACTLY, across roughly 75 s of cumulative claim time on three followers. There
is no room for a single hit from the engine's own package-evaluation cadence.

So the correct statement is: **`0x49` redirects on every nudge while a claim is
published. It does not redirect on the engine's own cadence, and it says nothing
at all about windows where it was never consulted.** Two consequences the field
already paid for:

- A claim that is published and then never re-nudged does NOT hold itself. Any
  design that treats a standing claim as self-healing is unsupported.
- A nudge that runs BEFORE the claim is published does nothing at all. That is
  RC#1 of the loot DIAG: **0 of 6 loot dispatches engaged the travel package**,
  because both dispatch-time nudges ran ahead of APMF's publish/drain.

The pass criterion for the fix is NOT `[ch.9-redirect]` within one frame (it
dedups on transition and false-negatives a repeat dispatch of the same package
form). It is `[ch.9-nudge] … curPkg now 0x<pkg>` equal to the claim form, plus
MFO's `onTravelPkg=true` on the first WALK line with no `TRAVEL PKG NOT ENGAGED`.

---

### 0.45 An APMF cast claim hard-expires at its TTL with no notice to the client — MFO's is 6 s and is NOT renewed (2026-09-06)

**CORRECTION (2026-12-24): MFO renews the claim now.** Since `505bcb8d`
(2026-09-08) `EnsureCastClaimLocked` sends a `Repoint` heartbeat on an unchanged,
live claim once `CastHeartbeatInterval()` has passed (ABI >= 6; both in
`native/apmf/Bridge.cpp`, the old `native/APMFBridge.cpp`; `kHealCastTtlMs` is in
`native/apmf/APMFBridge.h`). APMF's renewal is in its tags from `v0.9.3`. The
TTL still expires a claim whose rule stops winning. The text below, "NOT renewed"
and "the 6 s gap is still open" included, is the 2026-09-06/07 state.

**Status: PROVEN (MFO).** Deck session 2026-09-06;
`Docs/DIAG-2026-09-06-deny-heal-failures.md` RC2.

`MFO::APMFBridge` requests every `kIntent_Cast` claim with
`req.ttlMs = kHealCastTtlMs` = **6000 ms** (`native/APMFBridge.h:543`,
`native/APMFBridge.cpp:491`). APMF then expires that claim **on its own clock,
silently** — `APMF_API.h`'s `IsClaimLive` doc is explicit that the client is
never told.

What the field measured: **6.0 s claim lives, and a recurring 0.3–1.2 s
UNCLAIMED gap every 6 s**, inside which foreign spells equip and charge on the
"claimed" hand. Every seat, gate and steer correctly chains to the engine during
that gap, because there is no claim to enforce.

**What a client must take from this.** A TTL is a crash guardrail, not a lease
you can hold by doing nothing (CLAUDE.md principle 9: *a floor is safe, an expiry
is not*). Size it against the REAL re-request cadence, or renew it. On `main`
today MFO does neither: `EnsureCastClaimLocked`
(`native/APMFBridge.cpp:339-534`; the unchanged-claim fast path is `:346-397`,
and `:397` is its `return`) returns early on an unchanged claim that
`IsClaimLive` reports as still live, and that early return performs no renewal —
so the claim runs out its 6 s and MFO only notices on the tick AFTER expiry.
The ABI v6 `IsClaimLive` check does close the worse bug it was added for (MFO
believing a long-dead handle was still in force for 23 s), but it converts a
silent permanent failure into a periodic gap; it does not remove the gap.

**Pending, NOT SHIPPED — corrected 2026-09-07 after checking BOTH repos.** The
earlier wording here called the APMF work "unmerged"; that was wrong, and it was
wrong because the re-check only looked at the MFO repo. The facts, from
`ai-package-management-framework`:

- `fix/apmf-claim-renew-denyhand-spellsteer` **IS merged to APMF `main`**
  (`ed637fe`, 2026-09-07 10:08 PDT) and `fix/apmf-offerpackage-nudge-ordering`
  is an ancestor of APMF `main` too (`8daa27f` is that branch's head, a
  `docs(status)` commit; the nudge fix itself is `3b9b29c`/`e27e22a`). APMF's `ApplyRepoint` renews on
  `main`.
- **Neither is in any tagged APMF release.** `git tag --contains ed637fe` is
  empty; the newest release tag is `v0.9.2`, dated 2026-09-06, which predates
  both. MFO ships against a RELEASE, not against APMF `main`.
- **The MFO side of F2 — the heartbeat — does not exist at all.**
  **⚠ The rest of that header comment is STALE:** `APMFBridge.h:672-673` goes on to say "APMF main's `ApplyRepoint` does not touch expiresMs. The APMF-side renewal this doc used to warn about lives on an unmerged branch." BOTH clauses are FALSE on today's APMF `main` (`ControlMap.cpp`'s TTL RENEWAL; `ed637fe` is an ancestor). Only the "MFO never Repoints" clause quoted here is still true. That header needs its own comment-only fix.

  `native/APMFBridge.h:670` states it plainly: *"MFO never Repoints a
  `kIntent_Cast` claim"*, and the unchanged fast path in `EnsureCastClaimLocked`
  (`native/APMFBridge.cpp:346-397`) performs no renew. A renewing APMF that is
  never asked to renew changes nothing.

**So the 6 s gap is still open**, and stays open until BOTH a newer APMF release
ships AND MFO heartbeats its live cast claims. Do not describe it as closed
before both.

What DID land on the MFO side is only the DETECTION of a dead handle (ABI v6
`IsClaimLive` on the unchanged fast path) plus F1/F4 — none of which renews
anything.

### 0.46 The engine's auto-equip is the WEARER of a follower's armor; MFO had no wear decision at all (2026-09-14)

**Status: PROVEN (field, Deck log on MFO `69c5b3c`; Fable diagnosis).**

marth: "after respec the followers still wont stop wearing the wrong armor. One
even equipped more heavy armor." The respec itself was correct — Adelinda
`00015D09` read Heavy 15 / Light 69, Cicero `0009BCB0` Heavy 20 / Light 77 —
and both stayed in heavy; Cicero then BOUGHT the heavy Falkreath Helmet
(rating 18) over the vendor's light 13s.

**What the engine does.** An NPC's worn set is the engine's own auto-equip:
highest armor rating per biped slot, out of whatever the inventory holds,
**skill-blind** — Heavy Armor vs Light Armor skill never enters it. Hand a
light-skilled follower a heavier-rated heavy piece and he wears it; there is no
engine mechanism that takes it off again.

**What MFO did (on `69c5b3c`).** MFO never un-wore anything. Every rated-armor
compare it ran was rating-vs-worn-rating with NO class term: `ArmorIsBetter`
(`native/Logistics_Loot.cpp:222-253`, the worn compare at `:243-245`), the
`EquipBestOwnedGear` rated branch (`native/Logistics_Economy.cpp:355-369`,
silent — no log), the keep buckets (`:675-680` worn always kept; `:706-712`
slot-best by raw rating then gold), the redundant-inferior force-sell
(`:857-876`, which sold a worn LIGHT piece when a heavier-rated heavy piece was
carried) and the whole buy path (`native/TradeBridge.cpp:91-102` classifier +
`PlanBuy` armor `:258-271`, thresholds `native/Logistics_Economy.cpp:431-449`),
which was fully class-blind — Cicero's head baseline was 0, so the heavy 18
beat the light 13. `ArmorClassSuits` (`native/Logistics_Loot.cpp:206-220`) was
the ONLY skill read, and it was a candidate-side FILTER (with `GetActorValue`,
the actual value, not base) gating what MFO would LOOT — never what the
follower wore. `StyleVotes::armor[]` was consumed only on an exact skill tie
(`:214-218`) and for shield detection (`:515-516`). So MFO judged loot by
class, then handed the piece to an engine that wears by rating, and the
follower's wardrobe was the engine's decision from then on.

**What a client must take from this.** If you want a follower to wear a
CLASS of armor, the decision has to be an ACTIVE equip of the in-class piece
over the worn off-class one (`ActorEquipManager::EquipObject` auto-unequips
the displaced piece) — filtering what you loot for him changes nothing he
already owns or is handed, and the engine will keep him in the heavier piece
forever. The fix (branch `fix/mfo-armor-class-score`) puts ONE judge,
`ArmorScore` = rating × class bias × perk bias, under every rated-armor
compare, and makes `EquipBestOwnedGear` the wear decision: it equips the
highest-scored owned piece that beats the worn piece's score, through the
existing `AcquireEquip` `MainThread::Post` path (#62). The trade's
`RemoveItem` on a force-sold redundant inferior remains the other proven
un-wear. See `MAP.md` Logistics family, "ARMOR CLASS BY SKILL + PERKS".

**ADDENDUM (2026-09-22, field): the auto-equip is not the only wearer — the
load-time OUTFIT APPLY is the other, and it fires on CELL TRANSITIONS.**
`OutfitApply` (AE id `418622`, 1.6.1170 `@0x3BD380`) re-applies the follower's
SPID/base outfit whenever the cell around him loads, which shoves off whatever
MFO dressed him in. Two consequences MFO has to live with: the displaced piece
is not worn at the next service, so anything keyed on "what he is wearing" loses
it; and the outfit piece it put on IS worn, so anything keyed on "what he is
wearing" adopts it. Both bit `MFO-B63`. The denial of the outfit piece (APMF's
ch.17 seat) is NOT a removal — disassembly shows no `RemoveItem` after the denied
call at `0x3BD690`, so why the shield and hood helmet then VANISHED from
`GetInventory()` is still NOT DETERMINABLE and wants a
`TESContainerChangedEvent` probe.

### 0.47 `Actor::combatController` is freed INLINE by `Actor::StopCombat`, on BSJobs WORKER threads, with no refcount and no lock; the `CombatGroup` outlives it and is freed by the CombatManager on MAIN (2026-09-21, disassembly of both unpacked runtimes)

**Why this was traced.** The 2026-09-21 party-combat gate (`Scheduler.cpp` `Tick`) read every
active follower's `combatController->combatGroup->lock` every 133 ms, in AND out of combat --
through every controller teardown/rebuild -- and Fable's field diagnosis flagged it as the one
tier-A candidate for the 21:57:58 death (no proof; the window was silent). The question was:
which thread frees the controller, and does the engine give a reader anything to hold it with.
Evidence from `binaries/1.6.1170/SkyrimSE.unpacked.exe` (AE) and `binaries/1.5.97/SkyrimSE.unpacked.exe`
(SE), `objdump -d -M intel` + the Address Library (`versionlib-1-6-1170-0.bin`, `version-1-5-97-0.bin`).
RVAs below; VA = 0x140000000 + RVA. The tools and the two listings are in the session scratchpad
(`re/vt.py`, `re/fn.py`, `re/callers.py`); nothing here needs them to re-verify.

**The vtable slots (Character and Actor share them; SE index == AE index -- CommonLib's
`RelocateVirtual(0xE3, 0xE5, ...)` second index is VR, not AE):**

| slot | what | SE 1.5.97 | AE 1.6.1170 | body |
|---|---|---|---|---|
| 0xE3 | `IsInCombat` | `0x625660` | `0x6b6dd0` | `cc = [this+0x158 / +0x160]; return cc && cc->inactive(+0x43) == 0` -- **it dereferences the controller** |
| 0xE4 | `UpdateCombat` | `0x625700` (id 37612) | `0x6b6e70` | |
| 0xE5 | `StopCombat` | `0x625920` (id 37613) | `0x6b70a0` | frees the controller inline, below |

`combatController` = `Actor+0x158` (SE) / `+0x160` (AE); `currentCombatTarget` = `+0xFC` / `+0x104`
(the CommonLib `RUNTIME_DATA_CONTENT` comments are absolute Actor offsets, runtime data starts at
`+0xE0` / `+0xE8`).

**1. `StopCombat` frees the controller inline and nulls the two fields.** SE `0x625a88-0x625ac6`:
`cmp [rsi+0x158],0; je; call 0x5ed420(this); rbx=[rsi+0x158]; if (rbx) { call 0x4fcde0(rbx)
/*~CombatController*/; call delete(rbx, 0xD8) }; [rsi+0x158]=0; [rsi+0xFC]=0`. AE `0x6b71fe-0x6b7243`:
same shape, `~CombatController = 0x558500`, `delete(..., 0xE0)`, `[rdi+0x160]=0; [rdi+0x104]=0`.
0xD8 / 0xE0 are exactly `sizeof(CombatController)` on SE / AE (pinned `CombatController.h`, the
0.29 AE +8 layout). No refcount is touched anywhere on that path; the pointer is a plain field.

**2. The group is NOT freed with the controller.** `~CombatController` (SE `0x4fcde0`) calls
`0x76b0f0(combatGroup, ...)` and `0x76aa00(combatGroup, ...)` -- removal of the actor's target /
member entries from the group -- then frees `behaviorController` (+0x20, 0x78), `state` (+0x08,
0xC0), `inventory` (+0x10) ... and never `delete`s `[this+0]`. `CombatGroup` (`sizeof 0x168`,
pinned `CombatGroup.h:110`) is freed by the CombatManager's group prune `0x7a5a50` (id 45570):
`for each group in this->combatGroups: if (0x76b070(group)) { ~CombatGroup 0x76a030;
delete(group, 0x168) }` (`0x7a5aa0-0x7a5ac9`). Its two callers are `0x5b2ff0+0x3d6` (id 35565 --
the frame driver that owns the "Hitched from shader compile" string, i.e. `Main::Update`) and
`0x5b50e0+0xc0` (id 35586). **So a group outlives its members' controllers and is freed on the
MAIN thread, from the frame driver.** Reading `cc->combatGroup->lock` therefore faces two
different frees: the controller (worker threads, any time StopCombat runs) and the group (main,
once empty).

**3. `UpdateCombat` -- the path that ends most fights -- runs as a JOB on the BSJobs worker
threads, several actors in parallel.** It has exactly ONE call site on each runtime: SE
`0x7a8390+0x3c` (id 45602), AE `0x83f5e0+0x3c` (id 46902) -- a callback `(ActorHandle) ->
resolve -> actor->UpdateCombat()`. That callback is pushed as a job `{fn, handle}` by the
CombatManager walker (SE `0x7a8500`, id 45604: `for each combatGroups[i]: for each members[j]:
push`; AE `0x83d070`, singleton `0x31ab798` = id 405246) from the frame job **"Combat and magic"**
(SE `0x640250`, id 38109; AE `0x6d2920`, id 39065). That job submits the list (SE `0xc32770`:
`SetEvent` IAT `0x15090e0`) and then WAITS for it (SE `0xc32890`, AE `0xcf76b0`:
`GetCurrentThreadId` -> run jobs on the calling thread -> `SwitchToThread` ->
`WaitForSingleObjectEx`; IAT `0x15092a0/0x1509328/0x15090f0` SE, `0x174f4b8/0x174f288/0x174f120`
AE). The frame job table (`.data` SE `0x1dee210`, id 508691; AE entry "Combat and magic" at
`0x2011ac0`) is the engine's per-frame job graph: named jobs separated by `JobListEnd` markers
("Ragdoll animation, VM update, Ragdoll signal/sync, ClonePools Update, **Combat and magic**,
Destructible, JobListEnd" ... "Non render-safe AI, Anim SG signal/sync, Animated cell object
update, Cell update signal/sync, **Post process**, Poll controls, JobListEnd"). "Post process" (SE
`0x640db0`, id 38136; AE `0x6d34b0`, id 39092) is the job the SKSE task queue drains in (§0.30) --
MFO's worker tick. **The two are in different job lists of the same graph.**

**4. `StopCombat` is not confined to that job.** It is virtual (slot 0xE5, vtable offset `0x728`)
and has 34 call sites on SE, among them `Actor::EvaluatePackage` (`0x5db310+0xc3`),
`Actor::KillImmediate` (`0x5fb640+0x1ac`) and the Papyrus native `Actor.StopCombat`
(`0x94d7b0+0x2a`, registered at `0x95229b` with the `"StopCombat"` string). A script, a package
evaluation or a kill can free a controller from whatever thread runs those.

**NOT FOUND (stated, not guessed):** (a) a proof that the job graph runs its lists strictly in
sequence with a barrier between "Combat and magic" and "Post process" -- the graph is built from
the table by `0x575210` (id 34547) via `0x576a10`, and the executor was not traced; the
`JobListEnd` naming suggests a barrier and suggestion is not proof; (b) which thread executes the
Papyrus `Actor.StopCombat` native (tasklet thread vs the VM update job); (c) whether the game's
allocator ever unmaps a freed 0xD8/0xE0 block (a stale read is UB either way: a garbage
`combatGroup` pointer, or a `BSReadLockGuard` spinning on freed memory -- the shape of a FREEZE,
not a crash).

**What MFO does with this (branch `fix/mfo-field-batch-0921`, item H).** There is no engine
guard a worker can take: no refcount, no lock covering the pointer, and `IsInCombat()` itself is
the same unguarded deref. So the PARTY BLOCK's read is gated on a same-lap `IsInCombat()` -- the
pre-build shape (`FoeCount` ran only inside the combat branch) -- which drops THAT block's
out-of-combat group read to zero. It is not the only worker group read: the Evaluator's own-OOC
foe selectors, the `[sense]` line, and item F's `EquipRangeUndecidable` call `FoeCount` too, and
all of them still read the group during the controller-INACTIVE phase (the controller allocated,
`+0x43` set by `CombatController::SetInactive`, SE `0x4ff290`). Total worker group reads after
the gate are fewer than on `main`, not zero.

**Fable's judgement (tier-A review of `3315848`, verified on both images):** the same-lap
`IsInCombat()` gate is a STRICT REDUCTION, not a fix. It removes two phases -- the NULL phase
(no controller: `IsInCombat()` is false, nothing derefs) and the allocated-but-INACTIVE phase
(`+0x43` set: `IsInCombat()` is false, the group is not read) -- and leaves the live phase, where
a `StopCombat` on a worker thread between the flag read and the group read still frees the
controller under the reader. A bare controller EPOCH (an atomic bumped from a StopCombat seat,
validated after the read) is INSUFFICIENT: validate-after-read still dereferences
`cc->combatGroup->lock` first, and that first deref is the fault. **The sound next brief is the
combat-thread MIRROR:** the existing `UpdateCombat` seat (the per-actor job callback above)
publishes `foeCount` / `inCombat` into per-follower atomics keyed by FormID; a `StopCombat` seat
on slot 0xE5 (SE `0x625920` / AE `0x6b70a0`) clears them; the worker reads ONLY the mirror and
never touches `combatController` at all. That is the same shape `Targeting` / `CasterConsent`
already use for combat-thread state (FormIDs and atomic mirrors, never the follower lists), and
it retires every worker-side controller deref -- the party block, the `[sense]` line, the
Evaluator selectors and `EquipRangeUndecidable` -- in one move. Recorded in STATUS as "MFO-next:
FoeCount/inCombat mirror"; cross-referenced from MAP's Scheduler "What breaks".

---

### 0.49 Skyrim 1.7.104.0 (Steam): every MFO seat and every CommonLib layout MFO reads, proven by disassembly (F2b, 2026-10-05)

No 1.7.104 install exists. Everything here is disassembly of `binaries/1.7.104/SkyrimSE.exe` (plaintext, md5
`113faeb7...`) against `binaries/1.6.1170/SkyrimSE.unpacked.exe`, the same way 1.5.97 was opened. The 1.7.104
RVAs come from the CommonLib fork's MIT id table (`data/mit-idtable-v1-1-7-104-0.bin`, revision 3). Since fork
`57be9d67` that table is BUILT INTO the DLL, so players install nothing extra. "Identical" means the two function bodies have the same instruction count and
every normalized instruction equal: every `[reg+disp]` displacement and every immediate kept, only rip-relative
and branch targets masked. So an identical body proves every struct offset, size and constant it touches.
Tools: a scratch capstone compare (pdata function bounds, difflib alignment), not shipped.

**Method, two layers.** (1) Class hierarchies: the RTTI base-class arrays of EVERY class were diffed between
the two executables (8,557 classes in 1.6.1170, 8,636 in 1.7.104). Only five hierarchies differ, and only two
change layout: `PlayerCharacter` (one new sink base, its own members move +8) and `SkyrimVM` (two new sink bases,
its own members move +0x10). In the other three (`AudioLoadForPlaybackTask`, `AudioLoadToCacheTask`,
`BShkbUtils::ProspectiveEventClipAddingFunctor`) only an anonymous-namespace base name changed. This is the
CommonLib fork README section "How the 1.7.104 layouts are proven". A class whose hierarchy is unchanged can still
move a member, so (2) every class MFO reads was also compared member by member below (ctor stores, reader bodies,
vtable slot bodies).

**Verdict.** Two engine classes MFO depends on change layout on 1.7.104, and both are handled by the fork's
exact-build accessors, not by MFO code: `SkyrimVM` (impl `+0x200` -> `+0x210`, row below; the tier-A review's
SEV-2 against 250f247, fixed in fork `90e8efe6` / `11a5858b` and adopted here through registry #20) and
`PlayerCharacter` (own members +8, MFO reads none). Everything else MFO reads or hooks is the same value. The
other 1.7.104 differences are in places MFO does not touch: PlayerCharacter's own members move +8 (a new `BSTEventSink<BSSystemEvent>` base at +0x2D8, and
MFO uses no PlayerCharacter-declared member), the input stack (six devices, the event queue head at +0x558,
three event kinds appended as types 6 to 8), the default-object array (366 -> 372, handled by the fork), and
the fork gap `ExtraDataList::GetRuntimeSize()` with no 1.7.104 arm (fatal on `new ExtraDataList`, which MFO
never does). Two extra zero stores in the 1.7.104 Actor ctor (+0x128 / +0x130) are a value-init of the existing
`editorLocCoord` NiPoint3, not a layout change. One proof is weaker than the rest: `CombatState::isFleeing`
(+0x04) has no reader pair, only the identical ctor and the identical 0xC0 allocation.

**Id coverage.** Every function and global id anywhere in the fork's include/ and src/ (9,416 distinct AE ids)
is MAPPED in revision 3. The 676 absent and 122 missing are all VTABLE_/RTTI_ entries, and none is one MFO names
or casts through (84 names checked: native/ VTABLE_/RTTI_ uses, every `As<>` / `skyrim_cast` target and source).
MFO's own ids 68545, 68617, 25052, 38561, 20226, 40056 and 403330 are mapped and in VerifiedAddresses.h.

#### SkyrimVM (the one layout change MFO's paths go through)

| item | 1.6.1170 | 1.7.104 | proof (1.6.1170 / 1.7.104) | verdict |
|---|---|---|---|---|
| SkyrimVM hierarchy | 58 bases | 60 bases: `BSTEventSink<TESAmiiboTouchEvent>` and `BSTEventSink<TESAmiiboForcedStopDetectionEvent>` at +0x180 / +0x188 | RTTI base-class arrays (fork README "How the 1.7.104 layouts are proven"); id-table layout flags on VTABLE_SkyrimVM[0..51] | DIFFERS |
| SkyrimVM::impl (what `BSScript::Internal::VirtualMachine::GetSingleton()` returns) | +0x200 | +0x210 | the singleton (id 400475: 0x20FBA70 / 0x21A36E0) is loaded and then dereferenced at +0x200 by 56 engine sites on 1.6.1170 (e.g. 0x1B9B21) and at +0x210 by 56 sites on 1.7.104 (e.g. 0x1BF0D1), counted within three instructions of the load (the fork's wider count is 59 / 59); a second member moves the same way, +0x190 -> +0x1A0 (2 / 2 sites) | DIFFERS, every member it declares +0x10 |
| How MFO reads it | fork `SkyrimVM::GetRuntimeData()` with exact arms (`57be9d67`); `VirtualMachine::GetSingleton()` goes through it; the inherited event-source API is deleted (`AsStatsEventSource()` instead) | same | fork `src/RE/V/VirtualMachine.cpp`; MFO calls no SkyrimVM member directly (grep: only `VirtualMachine::GetSingleton()`) | HANDLED (fork) |
| MFO paths that depend on it | Papyrus dispatch (`Papyrus.cpp` VM()), alias / quest script dispatch (`Packages.cpp` VM()), LOTD script calls (`logistics/Lotd.cpp`), TradeBridge's 10 natives (registered through SKSE's Papyrus interface onto the same VM) | same | before the fork fix each would have read +0x200 on 1.7.104, a pointer into the wrong member | covered by the fork arm |

#### Seats MFO owns

| seat (MFO site) | 1.6.1170 | 1.7.104 | proof (1.6.1170 / 1.7.104) | 1.7.104 |
|---|---|---|---|---|
| Targeting: Character vtable [0] slot 0xE4 UpdateCombat (`Targeting.cpp`) | vt 0x18A5558, slot -> 0x6B6E70 | vt 0x1923258, slot -> 0x6C98F0 | 298 = 298 slots; slot bodies identical; row Targeting.Character.UpdateCombat | OPEN |
| MainThread: PlayerCharacter vtable [0] slot 0xAD Update (`MainThread.cpp`) | vt 0x18AB9C0, -> 0x732660 | vt 0x19296C0, -> 0x745200 | 303 = 303 slots; same function (PlayerCharacter::Update), its only differences are the PlayerCharacter-own fields uniformly +8 (0x740..0xBE4) and stack frame; hook signature (this, float) unchanged | OPEN |
| CasterConsent: ActorMagicCaster [0] slot 0x0A CheckCast | -> 0x5B1610 | -> 0x5C0150 | 30 = 30 slots, body identical | OPEN |
| CasterConsent: 14 CombatMagicCaster* [0] slot 0x06 CheckStartCast | 0x81E7B0 .. 0x823010 | 0x833CA0 .. 0x838500 | 14 = 14 slots each, all 14 bodies identical (Docs/VERIFIED-ADDRESSES.md rows) | OPEN |
| CombatStyle: 30 CombatInventoryItemMagicT* [0] slot 0x0F CheckShouldEquip | 0x827690 .. 0x834270 | 0x83CB80 .. 0x849760 | 23 = 23 slots each, all 30 bodies identical | OPEN |
| Board: PollInputDevices (68617) +0x7B E8 input trampoline | 0xCD8FBB -> 0xCD9E00 | 0xCF966B -> 0xCFA650 | generator callsite row (E8 + call target id); callee identical; caller stack slot `[rsp+0x40]`; Feed's event layouts in the Board rows below | OPEN (Board.cpp exact 1.7.104 arm) |
| Board: ToggleControls (68545) | 0xCD5650 | 0xCEFAA0 | body identical (34 ins) | OPEN |
| Board: Present / ResizeBuffers (DXGI slots 8 / 13) and the renderer reads | renderer data +0x10 | same | DXGI COM ABI; renderer rows below | OPEN |
| Packages: TESQuest::ForceRefTo (25052) | 0x3CDEE0 | 0x3D4FA0 | body identical (203 ins) | OPEN |
| Probe: Actor::StartCombat (38561) | 0x6B6930 | 0x6C93B0 | body identical (313 ins) | OPEN |
| Lockpick: Unlock (20226) | 0x2FAF00 | 0x301500 | body identical (16 ins) | OPEN |
| Upkeep: Actor/Character vtable slot 0xCB DropObject (through the live vptr) | 0x6781D0 | 0x68ACB0 | 296 / 298 slots in both; body identical (282 ins) | OPEN |
| Summon: AddCommandedActor (40056) +0xA1 `mov rax,[rip+g]` and global 403330 +0x340 bit 1 | 0x717800 +0xA1, g 0x317ABA8 | 0x72A370 +0xA1, g 0x3223E18 | ripref row (15 bytes incl. `8B 88 40 03 00 00 D1 E9`); body identical (156 ins); Summon.cpp exact arm 0xA1 | OPEN |
| Sightline: HasLineOfSight (53829, via CommonLib) | 0x9BA120 | 0x9D19F0 | body identical (169 ins) | OPEN |
| CommonLib form-map read lock 68233 / 68239 | 0xCC90C0 / 0xCC9380 | 0xCE3250 / 0xCE3510 | bodies identical | OPEN |
| Actor vtable slot 0x5C GetMagicCaster, MagicCaster slot 0x01 CastSpellImmediate | 0x6C20D0, 0x5BB9C0 | 0x6D4B90, 0x5CA500 | bodies identical | OPEN |
| EngageOnSight / Rapport / Packages retreat (`Known()` -> MainThread pump) | | | ride the pump seat above plus the Actor / combat rows below | OPEN |

#### Actor, AIProcess, process data, ProcessLists, PlayerCharacter (and backlog MFO-B225)

| item | 1.6.1170 | 1.7.104 | proof (1.6.1170 / 1.7.104) | verdict |
|---|---|---|---|---|
| Actor sizeof / base subobjects | 0x2B8; MagicTarget +0xA0, ActorValueOwner +0xB8, ActorState +0xC0, sinks +0xD0/+0xD8/+0xE0 | same | Actor ctor 0x65E270 / 0x670C60: every store equal; base vtables stored at +0xA0/+0xB8/+0xC0/+0xD0/+0xD8/+0xE0 resolve (COL base name) to MagicTarget / ActorValueOwner / ActorState / ... in both; CRITICAL_SECTION init at +0x290 in both. 1.7.104 adds `mov [rsi+0x128],rbp` + `mov [rsi+0x130],ebp` = RT+0x40/+0x48 = editorLocCoord x,y / z zero-init (value-init of an existing NiPoint3, no layout change; MFO never reads editorLocCoord) | SAME |
| AsMagicTarget +0xA0 / AsActorValueOwner +0xB8 / AsActorState +0xC0 | +0xA0/+0xB8/+0xC0 | same | ctor stores above; Actor secondary vtables: col 0xB8 9/9 identical bodies, col 0xC0 22/22 identical, col 0xA0 10/12 identical (slot 5 = switch table; slot 0xB `mov ecx,0xcb` -> `0xcc`, an engine immediate, not a layout read) | SAME |
| RT.currentProcess | +0xF8 | +0xF8 | Actor vslot 0xE 0x686710/0x699230 (identical) `mov rax,[rdi+0xf8]` @6867C0/6992E0; slot 0x3F 0x664EE0/0x677920 `mov rcx,[rcx+0xf8]` | SAME |
| RT.combatController | +0x160 | +0x160 | vslot 0x10 0x687720/0x69A240 (identical) `mov rcx,[rdi+0x160]` @68793A/69A45A; vslot 0x56 0x692800/0x6A5370 @692930/6A54A0 | SAME |
| RT.currentCombatTarget | +0x104 | +0x104 | vslot 0xEF 0x6B7900/0x6CA380 (identical) `mov eax,[rcx+0x104]` @6B7914/6CA394; vslot 0xE5 store @6B723C/6C9CBC | SAME |
| RT.magicCasters[] | +0x1A8 | +0x1A8 | vslot 0x5C (GetMagicCaster) 0x6C20D0/0x6D4B90 identical `mov rax,[rsi+0x1a8]` @6C219A/6D4C5A; vslot 0x110 `lea rbx,[rcx+0x1a8]` @6C3C4C/6D670C | SAME |
| RT.addedSpells (BSTSmallArray) | +0x190 | +0x190 | vslot 0x0 0x6A9A60/0x6BC4E0 identical `cmp dword [rbx+0x190],0` @6A9B69/6BC5E9; vslot 0xE @686C20/699740 | SAME |
| RT.boolBits (IsPlayerTeammate = bit 26) | +0xE8 | +0xE8 | vslot 0x10 identical `mov eax,[rdi+0xe8]` @68786D/69A38D; vslot 0x40 0x67B690/0x68E150 @67B76A/68E22A. Bit 26: 52 sites in each build load `[reg+0xE8]` and test bit 0x1A within three instructions, e.g. `mov eax,[rsi+0xe8]; shr eax,0x1a; test al,1` at 0x2EC398 / 0x2F2928 | SAME |
| RT.boolFlags | +0x204 | +0x204 | vslot 0x13 0x692560/0x6A50D0 identical `or dword [rbx+0x204],0x4000000` @692628/6A5198; vslot 0x4A `and dword [rcx+0x204],~1` @6621DE/674BFE | SAME |
| ActorState actorState1 (lifeState bits) / actorState2 | Actor+0xC8 / +0xCC | same | vslot 0x99 0x674ED0/0x6879A0 identical `mov r8d,[rcx+0xc8]`; vslot 0x6C `and dword [rsi+0xc8],0xfffffff` @65EC63/671663; +0xCC vslot 0x10 @687997/69A4B7; ActorState vtable (col 0xC0) 22/22 identical | SAME |
| AIProcess layout (sizeof 0x140) | middleHigh +0x08, high +0x10, currentPackage +0x18 (package ptr +0x20), processLevel +0x137 | same | alloc `mov edx,0x140` in vslot 0x10 (identical) @6877F9/69A319 -> ctor 0x6D3AF0/0x6E66A0 identical (64 ins, all stores equal); proc+0x137: vslot 0xE `movzx eax,[rax+0x137]` @6867D1/6992F1, vslots 0x6C/0x8A `cmp byte [rcx+0x137],1`; proc+0x18/+0x20: vslots 0xF1/0xF2/0xF3/0xF4/0xD8 identical (`lea rcx,[rax+0x18]` @681FA2/694A72, `mov rax,[rcx+0x20]` @6829B7/695487) | SAME |
| middleHigh +0x08 / high +0x10, sizes | MH 0x338 at proc+8, HPD 0x478 at proc+0x10 | same | promote fn 0x6DD7C0/0x6F0370 identical (89 ins): `mov edx,0x338` / `mov edx,0x478` allocs; 0x6DD4F0/0x6F00A0 `mov [rsi+0x10],r15` / `mov [rsi+8],r15` after the 0x478/0x338 allocs; 40056 `mov rdx,[rcx+8]` @717827/72A397 | SAME |
| MiddleHighProcessData layout (runOncePackage +0x58, commandedActors +0x100 data / +0x110 count, elem 0x10, effect +8) | as listed | same | MH ctor 0x7202D0/0x732DE0 identical (251 ins); AddCommandedActor 40056 0x717800/0x72A370 identical: `mov eax,[rdx+0x110]` @717836/72A3A6, `mov rdx,[rdx+0x100]` @717840/72A3B0, `[rdx+8]` elem @717869/72A3D9 | SAME |
| HighProcessData layout (pathingCurrentMovementSpeed +0x88 NiPoint3, cachedActorHeight +0x1E4) | as listed | same | HPD ctor 0x708AB0/0x71B5F0 (325 ins; only diff one rip-relative lea): stores +0x88/+0x8C/+0x90 dword in both; id 39588 0x6EF7D0/0x7023A0 identical `movss [rax+0x1e4],xmm1` @6EF7D9/7023A9 (proc->high chain) | SAME |
| AIProcess InHighProcess / GetCachedHeight / GetRunningPackage | inline CommonLib reads of processLevel / high->+0x1E4 / mh->runOncePackage, currentPackage | same offsets | covered by the rows above (all inline, no id) | SAME |
| AIProcess::PlayIdle -> SetupSpecialIdle 38290/39256, kActionIdle=64 | 0x6DDE70 | 0x6F0A20 | id in table; bodies identical (263 ins). kActionIdle 64 < 188, below every 1.7.104 DOBJ insertion (fork BGSDefaultObjectManager.cpp:84), so the raw enum passed to the engine is the same object. Used by APMF only (MFO comments) | SAME |
| AIProcess::SetHeadtrackTarget 38850/39887 | 0x7109D0 | 0x723510 | identical (18 ins). APMF only | SAME |
| other AIProcess ids 39504/39484/39895/39257 | | | all identical bodies; 39286 (SetActorsDetectionEvent) codegen differs (register choice) with equal displacements, not used by MFO | SAME |
| ProcessLists singleton 514167/400315 | 0x20F69B0 | 0x219E570 | in the rev 3 table; 441 code xrefs in each build | SAME (id mapped) |
| ProcessLists highActorHandles (+0x30 data, +0x40 size) | +0x30/+0x40 | same | 41410 0x7738F0/0x786610 identical: `mov rcx,[rsi+0x30]` @773920/786640, `mov edi,[rsi+0x40]` @773974/786694; 41408 0x773630/0x786350 identical @773671/786391 | SAME |
| B225: AMMO GetRuntimeData (RelocateMember 0x110 SE/AE, 0x100 VR) data.projectile/flags/damage | +0x110/+0x118/+0x11C | same | TESAmmo vslot 0x6 (Load) 0x263280/0x268B00 identical: `mov rax,[r14+0x110]` @263374/268BF4, `or byte [r14+0x118],4` @26367F/268EFF, `mov eax,[r14+0x11c]` @263385/268C05; vslot 0x19 `movzx eax,[rcx+0x118]` @263D70/2695F0; 75/83 TESAmmo slots identical | SAME |
| B225: TESObjectCELL GetRuntimeData (+0x68, 1.7.104 > 1.6.629) worldSpace | +0x128 | +0x128 | TESObjectCELL vslot 0x24 0x2BEF40/0x2C4CC0 identical `mov rcx,[rbx+0x128]` @2BEF67/2C4CE7; 52/59 cell slots identical | SAME |
| B225: GetActorRuntimeData in Scheduler/Evaluator/Hands | RT +0xE8 | RT +0xE8 | rows above | SAME |
| PlayerCharacter-declared members used by MFO | none | none | grep native/: no GetPlayerRuntimeData / GetInfoRuntimeData / GetCrimeValue / GetRaceData / GetGameStatsData / PC event-sink accessors / tint / grab / PC crime vfuncs. Every `pc->`/`player->` use is Actor/REFR API (GetPosition, IsInCombat, GetLevel, GetActorRuntimeData().currentCombatTarget Scheduler.cpp:281 Probe.cpp:340, AsActorState LootTake.cpp:960 TeleportCompat.cpp:202, ...). PC subobjects 0x0..0x2D0 identical in both (COL offsets); 1.7.104 adds BSTEventSink<BSSystemEvent> at +0x2D8, so PC-own members move +8 (seen: 0x6B8->0x6C0, 0x8D0->0x8D8, 0x9C0->0x9C8, 0xAD0->0xAD8, 0xB0A->0xB12, 0xB10->0xB18, 0xBE0/0xBE4->+8 via the 403521 singleton). MFO reads none of them | SAME for everything MFO reads |

#### Combat, magic casters, animation graph, form records

| item | 1.6.1170 | 1.7.104 | proof (1.6.1170 / 1.7.104) | verdict |
|---|---|---|---|---|
| CombatController members below 0x68 (combatGroup 0x00, state 0x08, inventory 0x10, blackboard 0x18, behaviorController 0x20, attackerHandle 0x28, targetHandle 0x2C, previousTargetHandle 0x30, unk34/startedCombat 0x34, combatStyle 0x38, stoppedCombat/ignoring/inactive 0x40-0x43, unk44 0x44, aimControllers 0x50) | as declared | same | ctor 0x558070 / 0x55FEE0: 288 = 288 instructions, identical (stores +0x00,+0x10,+0x18,+0x20,+0x28,+0x2C,+0x34 word,+0x38,+0x40..+0x4C; state new(0xC0) stored at +0x08, 16:0x55816D) | SAME |
| CombatController tail (fork GetRuntimeData arm, 1.7.104 offset 0x70) | new(0xE0), tail +0x68..+0xD8 | new(0xE0), same stores | same ctor pair; tail stores +0x68,+0x70,+0x78,+0x98,+0xB8,+0xC0,+0xC8 dword,+0xD0,+0xD8 identical; CMC GetMagicTarget slot 0x0A 0x81E020 / 0x833510 identical (reads +0xC8/+0xD0/+0xD8) | SAME (fork arm 0x70 correct) |
| CombatState (isFleeing +0x04), size | new(0xC0), ctor 0x840A90 | new(0xC0), ctor 0x855990 | ctor pair identical 74 = 74 ins (stores +0x00, +0x0A, +0x0C); allocation size 0xC0 is an immediate inside the identical CC ctor. No reader of +0x04 cited (ctor does not write it) | SAME (ctor + size; byte +0x04 inferred from unchanged struct, no direct reader pair) |
| CombatGroup::targets (BSTArray @0x08, elem 0xA8), lock @0x160, size 0x168 | as declared | same | ctor 0x803240 / 0x8180A0 identical (BSReadWriteLock init at +0x160, +0x150/+0x158/+0x15C); readers identical: 0x803A10/0x818870, 0x803DF0/0x818C50, 0x803EA0/0x818D00 (lea rbx,[rcx+0x160]; [rsi+8]; imul 0xA8), 0x805090/0x819EF0, 0x80BBD0/0x820AB0 | SAME |
| CombatTarget::targetHandle @0x00 (elem 0xA8) | 0x00 | same | covered by the identical reader bodies above (stride 0xA8 immediates equal) | SAME |
| MagicCaster desiredTarget 0x20, currentSpell 0x28, state 0x30, castingTimer 0x34 | as declared | same | base ctor 0x5BB410 / 0x5C9F50 identical (stores +0x20,+0x28,+0x30,+0x34); slot 0x01 CastSpellImmediate-path 0x5BB9C0 / 0x5CA500 identical (writes +0x20/+0x28/+0x30); ActorMagicCaster Update slot 0x1D 0x5B0DA0 / 0x5BF8D0 identical (reads +0x28, cmp [+0x30]) | SAME |
| ActorMagicCaster vtable + ctor | 30 slots, ctor 0x5B05F0 | 30 slots, ctor 0x5BF120 | ctor identical 49 ins; 27/30 slots identical, 3 (0x13, 0x1B, 0x1C-area) differ only in `cmp ecx/edx, 0x16E` -> `0x174` (default-object count 366 -> 372, not a member offset); CheckCast slot 0x0A 0x5B1610 / 0x5C0150 identical | SAME |
| MagicCaster vtable | 29 slots | 29 slots | 25/29 identical; 4 differ only in image-base-relative global table addresses (`[rdx+r10+0x3169ad0]` vs `+0x3211770`), no member offset | SAME |
| CombatMagicCaster / Offensive / Restore vtables (incl. GetMagicTarget 0x0A) | 14 slots each | 14 slots each | 14/14 identical for all three | SAME |
| Actor vslot 0x5C GetMagicCaster(slot) | magicCasters at this+0x1A8 (+slot*8), new(0x100) | same | 0x6C20D0 / 0x6D4B90 identical 56 ins | SAME |
| MagicCaster vslot 0x01 (CastSpellImmediate) | slot 1 | slot 1 | ActorMagicCaster slot 1 0x5BB9C0 / 0x5CA500 identical; slot counts equal | SAME |
| BSAnimationGraphManager graphs (BSTSmallArray @0x40: +0x40/+0x48/+0x50), RT @0xA0 (updateLock 0xA0, 0xA8) | as declared (AE arm) | same | vtable 2/2 identical; xref fns 0xBA35B0 / 0xBBFFD0 and 0xBA3850 / 0xBC0280 identical (lea [rdi+0x40], [rcx+0x40]/[+0x48]/[+0x50], [rdi+0xA0], [r14+0xA8]); 0xBA3690 / 0xBC00B0 ratio 0.966, differs only in a reordered compare/branch, same offsets | SAME |
| Actor -> IAnimationGraphManagerHolder (MFO GetAnimationGraphManager) | base @0x38, holder slot 2 | same | Actor RTTI hierarchy identical (holder mdisp 0x38 both); Actor vt col 0x38 slot 2 0x6A3500 / 0x6B60B0 identical | SAME |
| BShkbAnimationGraph -> BSTEventSource<BSAnimationGraphEvent> (MFO static_cast) | base @0x68 | base @0x68 | RTTI BaseClassArray both builds, hierarchy identical | SAME |
| TESAmmo data @0x110 (projectile 0x110, flags 0x118, damage 0x11C) | as declared | same | GetPlayable slot 0x19 0x263D70 / 0x2695F0 `movzx eax, byte [rcx+0x118]` both; Load slot 6 0x263280 / 0x268B00: [r14+0x110], [r14+0x11C], or byte [r14+0x118],4 identical; vtable 75/83 identical, ctors (4 xref fns) identical | SAME |
| TESObjectWEAP weaponData @0x168, criticalData @0x1A0 (0x1B8), TESAttackDamageForm @0xC0 | as declared | same | Load slot 6 0x284050 / 0x289810: lea rbx,[r12+0x168], [r12+0x190], [r12+0x194], [r12+0x1B8] identical (19 = 19 instance accesses in 0x168-0x1C0); base TESAttackDamageForm mdisp 0xC0 both; vtable 74/83 identical, rest only switch-table addressing; ctors 0x283780/0x288F40, 0x283B50/0x289310 identical | SAME |
| TESObjectARMO armorRating @0x200, TESBipedModelForm @0xB0, BGSBipedObjectForm (slot mask) @0x1B0 | as declared | same | Load slot 6 0x278340 / 0x27DB00: [r12+0x200] (word/dword), [r12+0x1B8] identical; bases identical (0xB0, 0x1B0); vtable 74/83 identical, rest switch-table only; 3 ctor xrefs identical | SAME |
| SpellItem data @0xC0 (size 0x28: spellType/chargeTime/castingType/delivery/range...) | as declared | same | GetData1/2 slots 0x6C/0x6D 0x14F770 / 0x154D00, 0x14F760 / 0x154CF0: `lea rax,[rcx+0xC0]`, data size `mov eax,0x28`, `[rcx+0xD4]` identical; vtable 107/113 identical (6 switch-table only); 4 ctor xrefs identical | SAME |
| EffectSetting data @0x68 (EffectSettingData 0xF0: flags, archetype, primaryAV, secondaryAV, delivery, castingType, associatedSkill, projectileBase, explosion ...) | as declared | same | Load slot 6 0x144AC0 / 0x14A050: lea rcx,[r12+0x68], [r12+0xB8], [r12+0xE0], [r12+0x100], [r12+0x110], [r12+0x118] identical; vtable 55/59 identical (rest switch-table / int3 padding); 3 ctor xrefs identical | SAME |
| TESNPC perks/perkCount (BGSPerkRankArray @0x138: perks +0x08 = 0x140, perkCount +0x10 = 0x148) | as declared | same | base BGSPerkRankArray mdisp 0x138 both; NPC Load 0x3B5070 / 0x3BC130 `lea rcx,[r12+0x138]`, `movups xmm1,[rbp+0x140]` identical; perk-array subobject vtable (col 0x138) slots 0-3 identical (reads [rax+0x10]); vtable 77/87 identical, others switch-table or PlayerCharacter-singleton fields | SAME |
| TESObjectBOOK (data.teaches), BGSPerk (data.numRanks), ScrollItem, EnchantmentItem | as declared | same | vtables 74/83, 56/59, 107/113, 107/113 identical, remainder switch-table only; all ctor xrefs identical; hierarchies identical | SAME |

#### References, extra data, cells, UI, form lookup

| item | 1.6.1170 | 1.7.104 | proof (1.6.1170 / 1.7.104) | verdict |
|---|---|---|---|---|
| TESObjectREFR parentCell / loadedData / extraList | +0x60 / +0x68 / +0x70 | +0x60 / +0x68 / +0x70 | REFR ctor 0x2D7280 / 0x2DD7D0: identical store set (0x60, 0x68, `lea rcx,[rdi+0x70]; call ExtraDataList ctor` 0x151E90 / 0x157420); 1.7.104 only adds a redundant zero of data +0x48..+0x58 before the same stores. Readers: vtable slot 0x44 (+0x60) 0x2DD790 / 0x2E3D10, slot 0x45 (+0x70) 0x2DD8F0 / 0x2E3E70, bodies identical | SAME |
| REFERENCE_RUNTIME_DATA (RT +0x90: unk88, refScale +0x98, modelState +0x9A, preDestroyed +0x9B) | RT +0x90 | RT +0x90 | same ctor stores 0x90/0x98/0x9A/0x9B both builds; vtable 162/162 slots, 150 bodies identical, the rest differ only in stack frame, jump tables, register allocation, or PlayerCharacter-singleton fields (0xAD0->0xAD8) | SAME |
| TESObjectREFR data.location / angle | +0x54..0x5C / +0x48..0x50 | same | slot 0x6 (InitItemImpl) 0x2D7DE0 / 0x2DE330: identical r15 (this) displacement set, incl. movss [r15+0x48..0x5C] | SAME |
| ExtraDataList ctor (fork #108) id 11583 | 0x151E90 | 0x157420 (table) | bodies identical 17/17 ins: vtable +0, zero +8/+0x10, lock ctor at +0x18 | SAME |
| ExtraDataList heap size | 0x20 | 0x20 | 61 ctor call sites per build, 38 with `lea edx,[r9+0x20]` alloc size before the call (ex. 0x22273C / 0x22802C) | SAME (engine). FORK GAP: `ExtraDataList::GetRuntimeSize()` (src/RE/E/ExtraDataList.cpp:24) has arms only for 1.6.1170/1.5.97 and report_and_fails on 1.7.104. MFO never does `new ExtraDataList` (grep native: none), so not reachable from MFO |
| TESObjectCELL GetRuntimeData base | +0x68 | +0x68 | cell ctor 0x2B2070 / 0x2B7CE0 identical (142 ins), store set identical: {0x40 cellFlags, 0x44 cellState, 0x68.., 0x80 navMeshes (RT+0x18), 0xB8, 0x120 spinLock (RT+0xB8), 0x128 worldSpace (RT+0xC0), 0x130..0x140}; 2nd vtable-ref fn 0x2B22A0 / 0x2B7F10 identical; vtable 59/59, 52 identical, rest jump tables / regalloc | SAME |
| cell worldSpace / spinLock / navMeshes / cellFlags (MFO: Lotd.cpp:683,691; LootTake.cpp:902; IsInterior/ExteriorCell) | 0x128 / 0x120 / 0x80 / 0x40 | same | as above | SAME |
| UI menuMap (BSTHashMap @0x128) | 0x128 | 0x128 | UI ctor 0xFA32F0 / 0x1169070 (176/176 ins, 2 rip-lea diffs only); this-store set identical {0x134, 0x13C, 0x140, 0x150, 0x158, 0x160, 0x168, 0x170, 0x17C, 0x1C0} | SAME |
| UI numPausesGame | 0x160 | 0x160 | 0x3CA4C8 / 0x3D1588 `mov rax,[UI 0x20F6A00/0x219E5C0]; cmp dword [rax+0x160],0`, functions identical | SAME |
| IMenu menuFlags (OnStack bit 0x40, used by IsMenuOpen) | +0x1C | +0x1C | 0x93504A / 0x94B6AA `test byte [rcx+0x1C],0x40` after `cmp [rcx+0x10],0` (uiMovie), same function (ratio 0.988) | SAME |
| TESForm::LookupByID globals allForms 400507 / lock 400517 | 0x20FBB88 / 0x20FC018 | 0x21A3808 / 0x21A3C98 | engine fns using both: 0x1E01A0 / 0x1E5860 and 0x1E06A0 / 0x1E5D60, identical bodies | SAME |
| LookupByEditorID globals 400509 / 400518 | 0x20FBFE0 / 0x20FC020 | 0x21A3C60 / 0x21A3CA0 | 0x1E0250 / 0x1E5910 identical | SAME |
| TESDataHandler singleton 400269, files list +0xD60 (LookupModByName), +0xD70 | 0x20F6320, 0xD60, 0xD70 | 0x219DED8, 0xD60, 0xD70 | files walker 0x1C7180 / 0x1CC840 identical (`lea r10,[rcx+0xD60]`, TESFile +0x438 test); +0xD70 reader 0x606C90 / 0x619670 identical | SAME |
| TESFile compileIndex / smallFileCompileIndex (LookupForm) | 0x478 / 0x47A | 0x478 / 0x47A | `mov/cmp byte [rcx+0x478],0xFF` leaf fns 0x1C7030,0x1C7040 / 0x1CC6F0,0x1CC700; `movzx [..+0x47A]` 3 sites each build 0x1C8D95,0x1C9BA3,0x1CA0EC / 0x1CE465,0x1CF273,0x1CF7BC (uniform +0x56D0) | SAME |
| HasLineOfSight 53829 (CommonLib Actor::HasLineOfSight, Sightline) | 0x9BA120 | 0x9D19F0 | bodies identical (169 ins) | SAME |

#### The Field Kit board: input trampoline, event layouts, ControlMap, renderer

| item | 1.6.1170 | 1.7.104 | proof (1.6.1170 / 1.7.104) | verdict |
|---|---|---|---|---|
| 1a PollInputDevices (68617) +0x7B is the dispatch call | `E8` at +0x7B, rcx=rsi=manager, rdx=`lea [rsp+0x40]` filled at +0x6C/+0x73 from [queue+0x380] | `E8` at +0x7B, same registers, filled from [queue+0x558] | CD8FBB->CD9E00 / CF966B->CFA650. The same instruction offsets +0x00..+0xC8. Diffs: device loop 4->6 (+0x1E), queue head +0x380->+0x558 (+0x4C, +0x6C), manager +0xE0->+0xF0, +0x88->+0x98 | SAME (the call site and its ABI) |
| 1b dispatch callee = BSTEventSource<InputEvent*> notify | uses src +0x10 (sinks size), +0x18/+0x28 (pendingRegisters), +0x48 lock, +0x50 notifying | identical | CD9E00 / CFA650, 199 vs 199 instructions, ratio 1.000 | SAME |
| 1c `*a_events = nullptr` scope | the caller's stack slot [rsp+0x40] | the caller's stack slot [rsp+0x40] | +0x67 `lea rdx,[rsp+0x40]`, +0x73 store in both | SAME |
| 1d queue singleton (407374) is the global PollInputDevices reads | 0x31B1468 | 0x325A7D8 | rip targets at +0x3E/+0x60/+0x80 in both = the table's 407374 | SAME |
| 2a InputEvent device +0x08, eventType +0x0C, next +0x10 | | same | element ctors (eh-vector-ctor in manager init CD8C02 / CF91D2): 79E040/7B1350 (Button), CD9830/CF9F70 (Char), CD98F0/CFA070 (MouseMove), 95B3F0/972660 (Thumbstick) store dev at +8 and type at +0xC. Add* link at +0x10 (CDA9B0/CFB3D0) | SAME |
| 2b INPUT_EVENT_TYPE values MFO compares (kButton 0, kMouseMove 1, kThumbstick 3) | Button 0, MouseMove 1, Char 2, Thumbstick 3, Connect 4, Kinect 5 | Button 0, MouseMove 1, Char 2, Thumbstick 3, Connect 4, Kinect 5. NEW kinds are APPENDED: 6 (0x90-byte Sixaxis-type event, ctor 7B1380, dev 2), 7 (MotionGesture, CFA030, dev 3), 8 (Amiibo, CF9A40, dev 2) | the ctor `mov [rcx+0xC], imm` values above | SAME for every value MFO reads. The new kinds 6/7/8 fail MFO's eventType tests and are skipped |
| 2c ButtonEvent idCode +0x20, userEvent +0x18, value +0x28, heldDownSecs +0x2C (IsDown/IsUp/GetIDCode) | | same | AddButtonEvent CDA920/CFB340 (array base +0x20/+0x28): value elem+0x28, held +0x2C, device +0x08, idCode +0x20, userEvent +0x18. The two button helpers that call it, CDD010/D6F410 and CDD130/D6F530, are identical | SAME |
| 2d MouseMoveEvent mouseInputX +0x28 / Y +0x2C, device 1 | | same | AddMouseMove CDAA30/CFB460 (elem 0x2A0 / 0x2A8). The only caller, CDE95A/E1316A, is identical | SAME |
| 2e ThumbstickEvent xValue +0x28 / yValue +0x2C, idCode +0x20 (IsLeft = idCode kLeftThumbstick), device 2 | | same | AddThumbstick CDAAD0/CFB510 (elem 0x2D0 / 0x2D8). All 4 callers are identical (CDEC9A/E7AE0A, CDEE54/E7AFC4, CDFEF2/E7C062, CE00C9/E7C239) | SAME |
| 2f INPUT_DEVICE stamped: keyboard 0, mouse 1, gamepad 2 | 0 / 1 / 2 | 0 / 1 / 2 | keyboard ctor CDDCC0/E124D0 `xor ecx,ecx; mov [rbx+8],ecx`. mouse ctor CDE780/E12F90 `[rbx+8]=1`. gamepad (BSGamepadDevice) CDAD40/CFBA80 `[rsi+8]=2` (CDAE18/CFBB58). Button events take device from [device+8] (helpers above). The device Process slot 2 is identical in BSWin32Keyboard/Mouse/GamepadDevice and BSPCGamepadDeviceHandler (9/9 slots identical). The other differing slots are tiny leaf functions whose bytes are equal (pdata artifact) | SAME. The enum GREW elsewhere: the default "none" device 5->7, Kinect 6->8. The virtual keyboard ctor CE02F0/E7C460 reuses the keyboard ctor (dev 0) in both builds. MFO matches only 0/1/2 |
| 2g gamepad key codes (BSWin32GamepadDevice::Key::kB etc.) | | same | come from the identical gamepad Process and handler code above | SAME |
| 3a ControlMap singleton (400863) | 0x30FDA10 | 0x31A5690 | the rip target at PollInputDevices+0x45 in both = table | SAME |
| 3b ControlMap layout: controlMap[] +0x60 (18 contexts), enabledControls +0x120, stack +0x108/size +0x118, +0x128..0x12A, +0x12C | 18 ctx, 0x120 | 18 ctx, 0x120 (= the fork's 1.7.104 arm "as 1.6.1170") | ctor in CD4680/CEEAA0: memset +0x60 len 0x90 and +0x12C both. Mapping pass (68542, not in the table, the PollInputDevices+0x53 callee) CD4F70/CEF3B0 has the same displacement set {+0x60 ctx, +0x108, +0x118, +0x120, +0x128..+0x12A}. Push/Pop 68543/68544 identical. ToggleControls 68545 identical (parent) | SAME. One code diff in the ctor function: 1.7.104 passes `r8d=7` to the mappings loader (CEEBEB). No layout effect |
| 3c GetMappedKey path: context->deviceMappings[device] (stride 0x18), UserEventMapping | ctx + dev*0x18 (+0x10 size) | same | mapping pass CD50EA / CEF52B `[ctx + dev*0x18 + 0x10]` | SAME (MFO reads index 0 = keyboard) |
| 3d UserEvents singleton (402638), `shout` +0x98 | 0x315CC30 | 0x32048D0 | UserEvents ctor CDBF50/D04050: 430 vs 430 instructions, identical | SAME |
| 4 Renderer (411393): data +0x10, forwarder +0x48, context +0x50, renderWindows +0x58, window0.swapChain +0x70 | | same | Init 77226 E423E0/1007B70 identical (writes this+0x48). CreateSwapChain 77228 E42E10/10085A0 reads [this+0x50], [this+0x48], `lea [this+0x70]` in both (only a data-global displacement differs, with an equal offset from the renderer: -0x1D60). 77236/77237/77238/77239 identical ([+0x70], [+0x58]). All 20 Renderer.cpp ids are in the table except one non-file-backed global row (16 0x3286A08, .bss) that is not a function | SAME |
| 5 UI dependency | Board reads `UI::GameIsPaused()` (numPausesGame) at Board.cpp:918-919 only. No IsMenuOpen in Board.cpp | | | dependency on group C (UI) |
| 6 sink fallback: BSInputDeviceManager singleton (402776), BSTEventSource at manager +0 | 0x315CEA0 | 0x3204B30 | manager init CD8AF0/CF90C0: the source region +0x00..+0x58 is built identically (+0x48 lock, +0x50 flag). Manager fields after the device array shift +0x10 (+0x80->+0x90, +0x88->+0x98, +0xE0->+0xF0, 4->6 devices). The notify body is identical (1b). The CommonLib BSTEventSource template (sinks +0x00, pendingRegisters +0x18, pendingUnregisters +0x30, lock +0x48, notifying +0x50) matches it | SAME for what Board uses (GetSingleton + AddEventSink). Board reads no manager field past the source |

**What breaks:** this proof covers the 1.7.104.0 Steam executable only (the built-in id table is bound to its PE
timestamp and image size, so another 1.7.104 build is refused by the fork at load). A new MFO seat or a new
CommonLib layout read needs its own 1.7.104 compare before it ships, exactly like 1.5.97 (`Runtime::Known()`
includes 1.7.104 on the strength of this table). Re-run the compare if MFO starts reading a PlayerCharacter
member (they move +8 on 1.7.104; use the fork's accessors) or constructs an `ExtraDataList` (needs the fork arm).

### 0.50 An NPC's pickup sound IS built at the NPC; the item SNDR's output model makes it heard as the player's (batch A 86e3haxqx, 2026-10-05, disassembly of all three builds)

Status: PROVEN by disassembly; the field log line `[pickupsnd]` is the observation (principle 5).

The path MFO's loose pickup takes (`TESObjectREFR::ActivateRef(follower)` on main, `logistics/Service.cpp`):
`TESBoundObject::Activate` (vslot 0x37, 1.6.1170 0x273690 id 17670) casts the activator to Actor and calls its
`PickUpObject` (vslot 0xCC, 0x678600 id 37521) with playSound = 1, which calls `this->PlayPickUpSound(base, 1, 0)`
(vslot 0xA3). Actor and Character share vslot 0xA3 = **Actor::PlayPickUpSound** (1.6.1170 0x65FE90 id 37196,
1.5.97 0x5CF8E0 id 36216, 1.7.104 0x6728B0, AE id NOT in the MIT table revision 3); PlayerCharacter overrides it
(0x743EB0 / 0x6AF620 / 0x756B10). The Actor version picks the SNDR (BGSPickupPutdownSounds, else per form type a
default object, ALCH "use" = consume sound), then `BuildSoundDataFromDescriptor(handle, sndr+0x20, 0x11)` (+0x14A
on 1.6.1170 and 1.7.104, +0x73 on 1.5.97 where the pick is an out-of-line helper 0x5CF9B0), `SetPosition(actor
+0x54/58/5C)`, `SetObjectToFollow(Get3D())`, `Play`. The PlayerCharacter version builds the same SNDR with 0x1A
and no position.

BuildSoundDataFromDescriptor flags (0xCB11A0 id 67666): the low 3 bits, when nonzero, REPLACE the descriptor's
mode; bits 0x3800 likewise; the rest is ORed. The descriptor fill (BGSStandardSoundDef vslot 1, 1.6.1170 0x325CD0,
1.5.97 0x2D0600, 1.7.104 0x32C330) sets mode 2 (2D) unless the output model (+0x48) has NAM1 flag 0x01
("attenuates with distance", model +0x28): then 1 (HRTF, model +0x2C type 0) or 4 (defined speakers). So
0x11 = forced 3D HRTF at the actor, 0x1A = forced 2D. BGSStandardSoundDef is the only BGSSoundDescriptor class on
all three builds (one registered creator).

Skyrim.esm: every vanilla item pickup SNDR uses SOMMono01400Player1st (000B4058: NAM1 flags 0x02 = no
attenuation, MNAM 1 defined speaker output, no ANAM) or SOMUIDefault (000B75FB, flags 0): ITMGoldUpSD 0003E952
(Gold001), ITMClothingUpSD, ITMPotionUpSD, ITMKeyUpSD, ITMArrowsUpSD, ITMCoinPouchUp, ITMGenericUpSD,
ITMNoteUp, the ITMIngredient*Up family. With no distance attenuation the 3D sound plays at full volume
anywhere: an NPC's pickup sounds exactly like the player's. (A few MISC use PHYGenericMetalHeavyH on
SOMMono01400 0005A28A, which attenuates: those were already positional.)

The engine's own way to change a handle's model: `BSSoundHandle::SetOutputModel(handle, model + 0x20)`
(1.6.1170 0xCAF660 id 67624, 1.5.97 0xBED740 id 66363, 1.7.104 0xCC97E0; body identical) between build and
play, e.g. the UI sound helper 1.6.1170 0x97AD20 (id 52940, Build 0x10 -> SetOutputModel(DOBJ 0x97) -> Play) and
1.5.97 0x2864BE (after SetPosition/Follow, before Play). It takes the BSISoundOutputModel subobject: CommonLib's
`SetOutputModel(const BGSSoundOutput*)` passes the form pointer itself (principle 6: do not call it).

A coin PURSE is flora: the harvest (TESProduceForm, 1.6.1170 0x1E8EF0) plays its sound only when the harvester
is the player; an NPC harvest plays none. Container takes (`RemoveItem` into the follower): a depth-4 static
call-graph search from TESObjectREFR::RemoveItem (0x2E1750), Actor::RemoveItem (0x692800) and
Actor::AddObjectToContainer (0x678F90) finds no call through vslot 0xA3 (not observed in the field).

MFO's seat (`logistics/PickupSound.cpp`): a call-site trampoline on that one Build call; inside MFO's own
ActivateRef scope (main thread) a non-attenuating model is replaced with SOMMono01400 0005A28A. Rows: see
`Docs/VERIFIED-ADDRESSES.md` PickupSound.*; the 1.7.104 function is a raw-RVA row (evidence:
`tools/verified_addresses/idmap-1.7.104-mfo.csv`).

Side finding (fixed in the follow-up commit): `logistics/Lockpick.cpp` PlayAtFollower built with CommonLib's
default flags 0x1A, which FORCES mode 2 (2D) whatever the MFO.esp SNDR's model says, so its SetPosition had no
effect. It now builds with 0x11 (forced 3D), as Actor::PlayPickUpSound does.

### 0.51 An NPC's ActivateRef on an unlocked LOAD door carries him through it (stuck-at-origin rescue, 2026-10-19, Opus review of fb883fe3: disassembly of 1.6.1170 and 1.5.97)

`TESObjectDOOR::Activate` (vslot 0x37): 1.6.1170 0x14027DA50 (vtable 0x14179EDE8), 1.5.97 0x14022CB50. For a NON-player activator whose process is high, the first call sets fadeState kTeleportOut (4) through SetFade (1.6 0x1406EB4F0, 1.5 0x140658970) and RETURNS FALSE. About 1 s later the high-process fade update re-activates the door (1.6 0x1406EB82B when alpha reaches 0; 1.5 0x140658C2B / 0x140658CA7), `Activate` sees fadeState == 4, and the teleport path (1.6 0x14027DF92; 1.5 0x14022D079: set position + the cell change) moves the actor to the linked door. A non-high process teleports at once. There is NO distance check. Refused for a mounted or interacting actor (ExtraInteraction), a locked door without the key, or an actor with no process. Papyrus precedent: Adventurer's Start `DoorRef.Activate(npc)`. MFO call: `logistics/StuckAtOrigin.cpp` (`TESObjectREFR::ActivateRef` id 19369 SE / 19796 AE, a verified-address row). The author of this entry did not re-derive the disassembly; the addresses are the review's.

### 0.52 Faction PLVD place, location special refs (LCSR) and the torch updater's furnitureIdle: one layout on 1.6.1170, 1.5.97 and 1.7.104, each proven on its own addresses (2026-10-20, disassembly of all three builds)

The town errands (`logistics/Errand.cpp` BuildTownShops, `logistics/ErrandRest.cpp` InnFactionsOf / ResolveViaData, `logistics/Errand_internal.h` ShopPlaceName) and the torch declaration (`logistics/Upkeep.cpp` TorchSeatedReason) used to read these on 1.6.1170 only. Each build below was disassembled from its own executable (`binaries/<ver>/SkyrimSE.unpacked.exe`, plain `SkyrimSE.exe` for 1.7.104); functions were located from RTTI vtables (TESFaction, BGSLocation, PackageLocation), not from Address Library files. **No 1.5.97 or 1.7.104 list is installed: this is disassembly proof only, not a field result.**

**Faction PLVD (`TESFaction::vendorData.vendorLocation`, faction +0xB8).** TESFaction::Load (vtable slot 6) allocates 0x18 bytes, the PackageLocation ctor stores the type byte at +0x08, the radius at +0x0C and the raw form id at +0x10, and the pointer goes to faction+0xB8. TESFaction::InitItemImpl (slot 0x13) passes `[faction+0xB8]` to a resolver that turns type 1 (kInCell) into `dynamic_cast<TESObjectCELL*>(LookupByID(id))` in `data.object` and type 0 (kNearReference) into a 32-bit CreateRefHandle'd handle in `data.refHandle` (TypeDescriptors read from the `lea r9` targets).

| | 1.6.1170 | 1.5.97 | 1.7.104 |
|---|---|---|---|
| TESFaction vtable | 0x17E1FC0 | 0x159D218 | 0x185BE90 |
| Load / store to +0xB8 | 0x3AC9C0 / 0x3ACDAB | 0x354670 / 0x354996 | 0x3B3A80 / 0x3B3E6B |
| PackageLocation ctor (vtable) | 0x49BE80 (0x185C1D0) | 0x441160 (0x16177E0) | 0x4A33A0 (0x18D6170) |
| InitItemImpl / `mov rcx,[rdi+0xB8]` | 0x3AD2E0 / 0x3AD56E | 0x354DE0 / 0x355067 | 0x3B43A0 / 0x3B462E |
| resolver | 0x49C630 | 0x441850 | 0x4A3B50 |
| CreateRefHandle (kNearReference) | 0x23B780 | 0x1EE670 | 0x240F50 |

**Location special refs (`BGSLocation::specialRefs`, LCSR).** BGSLocation::Load (vtable slot 6) takes the array as `lea rcx,[r12+0x70]` and, per LCSR element (stride 0x18: `lea rcx,[rsi+rsi*2]` / `lea rbx,[r12+rcx*8]`), remaps the file form ids at element +0x0C (`parentSpaceID`) and +0x08 (`refID`) before appending 0x18 bytes. Load: 1.6.1170 0x292D10 (array 0x292E41, remap 0x293D02), 1.5.97 0x240FE0 (0x241102, 0x2420F0), 1.7.104 0x2984E0 (0x298611, 0x2994D2); BGSLocation vtables 0x17A3B58 / 0x155F2F8 / 0x181CFD8. 1.6.1170's InitItemImpl 0x293EE0 walks `[loc+0x70]` data and `[loc+0x80]` size with the same stride.

**The torch updater's furnitureIdle (`MiddleHighProcessData` +0x228).** The engine torch updater (AE id 39948) does `mov rax,[rbp+8]` (AIProcess::middleHigh) and `cmp qword ptr [rax+0x228],0` on all three: 1.6.1170 0x713A80 (compare 0x713AB9), 1.5.97 0x6801D0 (0x680209; found by the unique timer-block signature `f3 0f 10 88 ?? ?? 00 00 0f 57 c0 0f 2f c8 0f 83`), 1.7.104 0x7265C0 (0x7265F9; the fork idmap row and a unique head signature agree). leftHand +0x220 and the timer +0x2C4 match too.

CommonLib's structs compile to these same offsets (static_asserts beside each read), so the code keeps the struct reads and gates each one on the three exact builds (`PlvdPlaceVerified`, `LcsrRefsVerified`, `FurnitureIdleVerified`); any other build refuses the read and logs once. Re-confirmed the same day, unchanged: `cast/Summon.cpp`'s skip-cap read (`mov rax,[rip+g]; mov ecx,[rax+0x340]` at 1.6.1170 0x7178A1, 1.5.97 0x683DC1, 1.7.104 0x72A411) and `logistics/LootScan.cpp`'s TES offsets (see its comment block).

### 0.53 Location unique NPCs (LCUN): one layout on 1.6.1170, 1.5.97 and 1.7.104, each proven on its own addresses (2026-10-21, disassembly of all three builds)

**NOT read by any code** (kept as a proof): it was proven to place vendor factions whose PLVD is type 12 'near self' (no place in the record: the College tome vendors, Farengar) at their unique NPC's placed ref; marth chose the merchant chest's cell instead (the vendor moves about, the chest is fixed; `logistics/Errand.cpp` BuildTownShops), which needs no new layout. A future reader must add an exact-build gate and static_asserts beside the read. Found the way §0.52 found LCSR: BGSLocation vtables (RTTI) 0x17A3B58 / 0x155F2F8 / 0x181CFD8, slot 6 Load, slot 0x13 InitItemImpl. **Disassembly proof only, no 1.5.97 or 1.7.104 list is installed.**

**Load.** One switch case serves `ACUN` and `LCUN` (`sub eax,0x4D414E52` = RNAM, then `sub eax,0x113F4EF` = ACUN, `cmp eax,0xB` = LCUN). It allocates `(size/12)*0x18` bytes and, per 12-byte file entry, writes dword 0 as a qword at +0x00, dword 1 at +0x08, dword 2 as a qword at +0x10. Then per entry: +0x00 (the NPC form id) is remapped and replaced by `__RTDynamicCast(LookupByID(id), TESForm, TESNPC)` (the `lea r9` / `lea r8` TypeDescriptors read `.?AVTESNPC@@` / `.?AVTESForm@@`); an entry with a null NPC is dropped; +0x08 (the placed ref id) is remapped to a runtime id; the 0x18 bytes are appended to the BSTArray at `[loc+0x88]` (size at `+0x98`).

**InitItemImpl.** Walks `[loc+0x88]` with size `[loc+0x98]` and stride 0x18: removes an entry whose NPC is null or deleted (`formFlags` bit 5), and replaces +0x10 with `LookupByID(remapped id)` when its formType byte (`+0x1A`) is 0x68 (BGSLocation), else 0.

| | 1.6.1170 | 1.5.97 | 1.7.104 |
|---|---|---|---|
| Load / LCUN case | 0x292D10 / 0x293306 | 0x240FE0 / 0x24177B | 0x2984E0 / 0x298AD6 |
| TESNPC cast call | 0x2934A8 | 0x24190B | 0x298C78 |
| append to +0x88 | 0x293509 (inline copy) | 0x241938 (`call 0x245A80`) | 0x298CD9 (inline copy) |
| InitItemImpl / loop / location resolve | 0x293EE0 / 0x294149 / 0x2941AE | 0x2422D0 / 0x24252B / 0x242598 | 0x2996B0 / 0x299919 / 0x29997E |
| LoadGame / Revert (no +0x88..+0x9F access) | 0x296190 / 0x296380 | 0x2444E0 / 0x244650 | 0x29B960 / 0x29BB50 |

So an entry is `{ TESNPC* npc; FormID ref; u32 pad; BGSLocation* editorLoc; }`. **The fork's `RE::UniqueNPCData` declares +0x00 as `Actor*`: wrong type, right offset** (principle 6). A reader must take it as a `TESForm*` and `As<TESNPC>()`, never as an Actor. Vanilla data (Skyrim.esm, `tools/esp_inspect.py`): `WinterholdCollegeLocation` 00076F3A lists Drevis, Colette, Faralda, Phinis (refs in Hall of Countenance 0001380F, editor location the Dormitory 0001EB74), Tolfdir (Hall of Attainment 000CAB91) and Urag (Arcanaeum 00013810); `WhiterunLocation` lists Farengar (Dragonsreach).

### 0.54 Which perk entry points the executable applies only to the player (HandleEntryPoint call-site census, 2026-11-09, disassembly of all three builds)

**Method.** `BGSEntryPoint::HandleEntryPoint` (fork `BGSEntryPoint.h:112`, `RELOCATION_ID(23073, 23526)`) is at 1.6.1170 `0x385F30`, 1.5.97 `0x32ECE0`, 1.7.104 `0x38CFF0`; not a thunk, no thunks. Every `call/jmp rel32` to it was found, the holding function taken from `.pdata`, and the function disassembled up to the call while tracking `ecx` (entry point) and `rdx` (perk owner). An owner loaded straight from the PlayerCharacter singleton (`Offsets.h:457` `RELOCATION_ID(517014, 403521)`: AE `0x31874F8`; 1.7.104 `0x3230778`, derived from the EP59 lockpick site `0x94EB79`) is "owner = player". Seven sites pass the entry point in a register; all were resolved by hand. `Actor::HasPerkEntries` (vfunc 0xFF, +0x7F8) and `ForEachPerkEntry` (0x100, +0x800) have only 3 indirect call sites on 1.6.1170 (two inside HandleEntryPoint, one EP18 check), so HandleEntryPoint is the only road for entry-point effects. Tooling: `tools/entrypoint_census/`.

**Counts.** 1.6.1170: 115 call sites. 1.7.104: 115, identical classification. 1.5.97: 109 (differs only in site counts for EP 6/10/12/46/82/83/84, inlining). No EP changes class between runtimes. The engine's EP table (AE `0x1FF6110`) is zero-filled in the image and built by a static initializer, so the condition-argument count (arity) comes from the call-site argument setup, per EP.

**Class 1: player-only BY ENGINE CODE** (every site passes the player singleton as owner, all three runtimes). "Function" is the AE Address Library id of the holder.

| EP | Name | AE site | Function (AE id), context | Cond args |
|---|---|---|---|---|
| 8 / 60 | ModBuyPrices / ModSellPrices | 0x8EAFCA / 0x8EAFE5 | 50945 BarterMenu | 1 (vendor ref) |
| 59 | ModLockpickSweetSpot | 0x9381E5 | 51964 LockpickingMenu | 1 (lock ref) |
| 63 | SetLockpickStartingArc | 0x9382A7 | 51964 | 0 |
| 65 | MakeLockpicksUnbreakable | 0x938D72 | 51975 pick damage | 0 |
| 86 | ModLockpickingCrimeChance | 0x939AE9 | 51981 | 1 (lock ref) |
| 90 | ModLockpickingKeyRewardChance | 0x938807 | 51968 | 1 |
| 16 | IgnoreBrokenLock | 0x17B793 | 12402 | 0 |
| 61 | CanPickpocketEquippedItem | 0x8FEBC0 (register-passed `mov ecx,0x3D`) | pickpocket item filter | 2 |
| 75 | CanDualCastSpell | 0x6C3F4A, 0x6C415D (register-passed `lea ecx,[rax+0x4B]`, rax = 0; owner = player) | magic caster | 1 (spell) |
| 22 | ModSkillUse | 0x77AFB8 | 41561 PlayerSkills | 0 visible; the skill is passed through `PlayerCharacter+0xAF4`, written just before the call |
| 5 | AdjustBookSkillPoints | 0x27AB7F | 17842 skill book read | 0 |
| 9 | AddLeveledListOnDeath | 0x697B61 | 37896 death handler, gated `killer == player && victim != player` | 2 |
| 72 | ModInitialIngredientEffectsLearned | 0x6C2B34 (register-passed) | eating, gated actor == global id 401069 and form type INGR | 1 |
| 76 | ModTemperingHealth | 0x90BA85 | 51360 smithing | 1 (item) |
| 66 / 73 / 89 | AlchemyEffectiveness / PurifyAlchemyIngredients / PotionsCreated | 0x906EE7, 0x906F66 / 0x90336D / 0x909B98 | 51289 / 51239 / 51354 alchemy | 0 / 0 / 1 |
| 77 / 79 / 80 | EnchantmentPower / SoulGemEnchanting / NumberAppliedEnchantmentsAllowed | 0x906A47 / 0x9113C4 / 0x90519D | 51283 / 51449 / 51242 enchanting | 2 / 2 / 0 |
| 49 | ModSoulGemRecharge | 0x92DD88, 0x92E0E9 | 51858 / 51859 | 1 |
| 83 | ModPoisonDoseCount | 0x7367DD | 40482 apply poison | 2 |
| 43 / 46 | ModPlayerIntimidation / ModBribeAmount | 0x675BC8 / 0x67595F, 0x675ACC | 37500 / 37498-37499 speech | 1 |
| 14 / 74 / 81 | Activate / FilterActivation / SetActivateLabel | 0x757B91 / 0x4031AD, 0x744F5C / 0x744FC7 | 41003 / 26127, 40621 activation | 2 / - / - |
| 82 | ModShoutOK | 0x7455EC, 0x745863 | 40628 / 40631 | 0 |
| 3 / 19 | MineExplodeChance / ModMaxPlaceableMines | 0x7EE160 / 0x41AEBF | 44217 / 26521 | 1 / 0 |
| 21 | ModRecoverArrowChance | 0x7DF990 | 44031 (the player's arrows only) | 0 |
| 24 / 25 | TelekinesisDamageMult / TelekinesisDamage | 0x5D75E8 / 0x7DB719 | 35052 / 44005 | 0 / 1 |
| 84 | ShouldApplyPlacedItem | 0x8FC555, 0x8FDB84 | 51141 / 51151 | 2 |
| 20 | ModBowZoom | 0x733051 (PlayerCharacter-only vfunc 173), 0x7B9454 | player camera | - |

**EP22.** The call is `HandleEntryPoint(22, player, &v)` right after `mov [player+0xAF4], skill`. The perk conditions find "which skill" through that player field, so a follower evaluation cannot supply it without writing the player's field.

**Class 2: applies to ANY actor** (generic owner; the engine applies it once the perk is on the actor): 0 CalculateWeaponDamage, 1/2 crit chance and damage, 4 AdjustLimbDamage, 6 ModRecoveredHealth (AV-indexed table at 0x6B2124), 7 GetShouldAttack, 10 GetMaxCarryWeight (2 generic sites + 1 player site), 11/12 addiction, 15 IgnoreRunningDuringDetection, 17/18 enemy crit / sneak attack mult, 23 TK distance, 26 bash damage, 27 power-attack stamina (one generic site + PlayerCharacter vfunc 173), 28 power-attack damage, 29/30 spell magnitude/duration (the player-owned sites at 51900/51905 are only ItemCard description text), 31/32 weights, 33/34 stagger, 35-42 attack/incoming damage, resist, spell cost, block, deflect, incoming spell magnitude/duration, 47/48/57 detection, 50 sweep, 51/52/53/67/69 apply-spell EPs, 54/55 graph var / cast sound, 56 ModPickpocketChance (owner is the thief argument; only the player pickpockets in vanilla, so player-only by activity), 58 falling, 68 commanded-actor limit, 70 magic slowdown, 71 ward absorb, 78 soul to weapon, 85 ModArmorRating, 87 ingredients harvested, 88 spell range, 91 mount.

**Class 3: never evaluated by the executable** (no immediate site on any runtime): 13 ModPositiveChemDuration, 44 ModPlayerReputation, 45 ModFavorPoints, 62 ModLockpickLevelAllowed, 64 SetProgressionPicking. Every register-passed site resolves to a known EP except two data-driven dispatchers (`0x38766E` reads the EP from a data byte; `0x6B2124` maps an actor value to an EP, sentinel 0x5C).

EP7 and EP52 are generic despite a player compare elsewhere in the function. This is class data for `progression/Inherit.cpp`; a new runtime regenerates it with the tools above and diffs it.

### 0.55 Which thread is "main", and which thread each SKSE message arrives on (fix/main-thread-id, 2026-11-16)

**Field (Deck 11-16, Tuxborn, 1.6.1170):** MFO logged `main thread 1908` at kDataLoaded; the frame thread was 1364
(Harbinger's `[threadcheck] PlayerCharacter/Drain thread 1364`, MFO's kPostLoadGame load repair `thread 1364`). MFO had
recorded "the main thread" as the thread kDataLoaded arrived on, so the whole first kPostLoadGame was judged off-main.

**The main thread is the WinMain thread, and the engine records its id itself.** Offline disassembly of our three
executables (capstone, `.pdata` bounds, direct-call xrefs; RVAs, image base 0x140000000):

| | 1.5.97 | 1.6.1170 | 1.7.104 |
|---|---|---|---|
| WinMain (called from the CRT's main) | 0x5ACBD0 | 0x63E970 | 0x651300 |
| creates `Main` (calls the constructor) | 0x5AE010, call at 0x5AE905 | 0x640120, call at 0x640DBC | 0x652AB0, call at 0x65374C |
| `Main` constructor | 0x5ACC20 | 0x63EB50 | 0x6514E0 |
| `call GetCurrentThreadId` + `mov [this+0x28], eax` | 0x5AD88A | 0x63F7FE | 0x65218E |
| `Main` singleton global, stored right after the constructor returns | 0x2F26BF8 | 0x31872C0 | 0x3230530 |
| init (starts `InitTESThread`, then `Sleep` + `PeekMessage` until it ends) | 0x5AEC80 | 0x641190 | 0x653B40 |
| the frame loop (`PeekMessage` / `DispatchMessage`, then `Main::Update`) | 0x5AF3D0 | inline in WinMain | inline in WinMain |
| `Main::Update` | 0x5B2FF0 | 0x645EA0 | 0x658870 |

The constructor also stores the window handle at `+0x18` and the instance at `+0x20` (1.6.1170 0x63F805 / 0x63F809):
the fork's `RE::Main` (`wnd` 0x18, `threadID` 0x28). The singleton globals equal the fork's `Offset::Main::Singleton`
(`RELOCATION_ID(516943, 403449)`): Address Library 1.5.97 and 1.6.1170 decode to the values above, and the fork's
1.7.104 id map row for 403449 is 0x3230530. WinMain runs all of it in sequence on one thread, so `Main::threadID` is
the id of the thread that calls `Main::Update` from the frame loop. (1.6.1170 has a second direct caller of
`Main::Update`, 0x641AD0 at 0x641BEF, with no direct caller and no `lea` reference; not traced.)

**kDataLoaded is sent from `InitTESThread`, not from the main thread.** Disassembly of the two SKSE builds here:

| | skse64_1_5_97.dll | skse64_1_6_1170.dll |
|---|---|---|
| sha256 (first 8) | 20627f8f | c9a2c8a8 |
| `Dispatch_Message` | 0x81000 | 0x82A80 |
| kDataLoaded (8) hook body: calls the game function, then dispatches | 0xA560 (game 0x1713D0) | 0xA680 (game 0x1BCBC0) |
| installed as an `E8` call at game RVA | 0x5B0508 | 0x642FC7 |
| inside the game function | 0x5B0120 | 0x642BD0 (AE id 36553) |
| whose only direct caller is | 0x5B85E0 | 0x64C5A0 |
| which is slot 1 of the `.?AVInitTESThread@@` vtable | 0x164D900 | 0x18966A8 |
| kInputLoaded (6) hook site, inside `Main`'s constructor | 0x5AD96B | 0x63F8CA |
| kPreLoadGame / kPostLoadGame (2 / 3) hook site | not resolved | 0x61564F in 0x615300 <- 0x6130B0 <- `Main::Update` (call at 0x645F3A) |
| kNewGame (7) hook site | not resolved | 0x9426F9 in 0x9426A0 (no direct caller) |

So on both runtimes kDataLoaded runs on the data-load worker while the main thread sits in its message pump, and that
worker is torn down when the load ends: its id never matches a later thread except by reuse. 1.7.104 has the same
engine shape (`InitTESThread` vtable 0x1914350, thread proc 0x65EF90 -> 0x655580); there is no SKSE build for it here.
`SKSEPluginLoad`'s thread was not traced. The load messages are reached from `Main::Update` on 1.6.1170 (other callers
of 0x6130B0's callee chain exist and were not all traced); the field log agrees (kPostLoadGame on the frame thread).

**What MFO does with it:** `MainThread::SeedMainThread` (INVARIANTS #84 rule 8) reads `Main::threadID` once at
`MainThread::Install`, never the calling thread. Harbinger (0.20.5, report only): `hook::OnMainThread` learns the thread
from its player-Update seat only, so it answers "no" until the first frame (the same first-load window, by omission);
`papyruscaller` stores the calling thread at kDataLoaded (the wrong one) and again at kPostLoadGame / kNewGame.

## 1. Actor control — Tier A primitives

**Status: PROVEN (sibling).** Each has a working call site in shipped code.

| Mechanism | Call | Cited |
|---|---|---|
| Cast a spell as an actor | `ActorMagicCaster::CastSpellImmediate` | MEO Echo follower-share; MAO flask payload |
| Grant / revoke a spell | `Actor::AddSpell` / `RemoveSpell` | MEO startup grants |
| Remove an active effect | `ActiveEffect::Dispel(true)` | MEO `DispelStaleGemEffects` |
| Equip / unequip | `ActorEquipManager::UnequipObject` → `EquipObject`; hand slots from `BGSDefaultObjectManager` (`kLeftHandEquip` / `kRightHandEquip`); armor is slotless | MEO worn-ability cycle |
| Drink a potion | the equip path on an `AlchemyItem` | MAO consume intercept |
| Read actor state | `AsActorValueOwner()`, `HasSpell`, `HasPerk`, active-effect walk | all three siblings |
| Per-actor passives | `AddPerk` / `RemovePerk` | MRO — "the way to give player/follower-only passives" |

**Load-bearing details carried over:**

- **`Dispel` — collect the full list BEFORE dispelling.** Never dispel while
  walking the active-effect list.
- **The unequip→equip cycle is idempotent**: unequip drops all old abilities,
  equip installs exactly one, so repeated passes cannot accumulate. This is
  why it is the *only* complete teardown — `Update*Ability` early-outs on
  teardown, so a strip-and-restamp leaves old abilities alive and effects
  doubled.
- **`BGSBipedObjectForm::HasPartOf(mask)` is `.all()`** — a combined
  multi-slot mask is always false. Test each slot and OR.
- **`TESDataHandler::LookupForm<T>` takes CONCRETE record classes only.** It
  gates on `form->Is(T::FORMTYPE)`, and abstract intermediates like
  `TESBoundObject` inherit `FormType::None`, so it returns nullptr **100% of
  the time** — compiles clean, fails silently. Use `TESForm::LookupByID<T>`
  (routes through `As<T>()`) or the non-template lookup plus `->As<T>()`.
  *This one cost MEO a 10,146-row table that resolved "0 live."*

**Addendum 2026-11-16 (ClickUp 1dfcuabd2pk, `feat/perk-effects`): six more argument shapes, decoded with `tools/entrypoint_census` (`ep_census.py` -> `arity.py` -> `dz.py`) on all three executables. Identical on all three.** Sites are 1.6.1170 / 1.5.97 / 1.7.104.

| EP | Name | Call | Seed and use at the site | Sites |
|---|---|---|---|---|
| 35 | kModAttackDamage | `(owner, TESObjectWEAP* weapon, Actor* target, &v)` | display read (holder AE id 40291 / SE 39215): target = the PlayerCharacter singleton, owner = `this`. Real hit (HitData::Populate chain): target = the victim | `0x72816E` / `0x6943A6` / `0x73AC9E`; `0x7DCB86` / `0x744391` / `0x7F1856` |
| 85 | kModArmorRating | `(owner, TESObjectARMO* armor, &v)` | the piece's form type byte (+0x1A) is compared with 0x1A and its armor type (+0x1BC) with 2 (clothing: skipped) before the call; `v` is seeded with the piece's skill-scaled rating and ADDED into the actor's running total after | `0x726BDD`, `0x728346` / `0x692DCD`, `0x694576` / `0x73970D`, `0x73AE76` |
| 38 | kModSpellCost | `(owner, MagicItem* spell, &v)` | `MagicItem::CalculateCost`: seeded with the skill-adjusted cost | `0x14C2C8` / `0x101B0B` / `0x151858` |
| 39 | kModPercentBlocked | `(owner, &v)` | seeded with the computed share of the blow the guard stops (written through the same pointer just before) | `0x7DC153` / `0x74395D` / `0x7F0E03` |
| 75 | kCanDualCastSpell | `(player, MagicItem* spell, &v)` | register-passed id (`lea ecx,[rax+0x4B]`, rax = 0); `v` is seeded integer 0 and compared with 0.0 after: any other value = may dual cast. Player only (class 1 above) | `0x6C3F4A` / `0x63214D` / `0x6D6A0A` |
| 29 | kModSpellMagnitude | `(owner, MagicItem* spell, target, &v)` | already recorded (`iaus/Fills.cpp`); the two ItemCard description sites pass `r9 = 0` as the target (`0x93306D`, `0x934016`), which is the only place the engine itself passes a null condition argument. MFO never does | `0x5ABE68` / `0x53DADF` / `0x5BA998` |

Shipped as `logistics/TradePerks.cpp ProvenCondArgs` / `ArgKindOf`; the reader is `iaus/PerkEffects.cpp` (INVARIANTS #85, `Docs/research/2026-11/perk-effects.md`).

### 1.1 The Tier-A trap MFO steps on constantly

**Equip/unequip dispatch is SYNCHRONOUS into every registered sink.** Cycling
gear on a follower hands control, mid-call, to follower AI and to third-party
outfit managers — **guaranteed present in a Lorerim-class order** — which
mutate the same inventory. MEO ate a node use-after-free here.

Discipline, non-negotiable on MFO's equip path: snapshot `(object, xList,
key)` tuples first, act second, **re-find live records by key at act time**,
hold actors by `ActorHandle` re-resolved at act time.

`INVARIANTS.md` #2/#3. Status: PROVEN (sibling) — the *trap* is proven, which
is the part that matters.

---

## 2. Actor control — Tier B

**Status: RESEARCHED.** Mapped from SKSE64's `Actor.psc`, PapyrusUtil's
`ActorUtil.psc`, and po3's `PO3_SKSEFunctions.psc` — all of which ship their
sources inside the LoreRim install. **No one in this family has run any of
it.** Per the standing doctrine, the Papyrus native names the engine flow;
the implementation path is to read SKSE64 / po3 / PapyrusUtil source for what
each native actually calls.

| Capability | Papyrus native | Notes |
|---|---|---|
| Positioning | `KeepOffsetFromActor(target, x,y,z, angX,angY,angZ, catchUpRadius, followRadius)` / `ClearKeepOffsetFromActor()` | **Preferred.** A state set, not a journey. No package involved, explicitly reversible, composes with vanilla AI |
| Hold ground | `SetDontMove(bool)` | Trivially reversible |
| Combat targeting | `StartCombat(target)`, `StopCombat()`, `GetCombatTarget()`, `GetCombatState()` | State: 0 not in combat, 1 in combat, 2 searching |
| Combat-context cast | `DoCombatSpellApply(spell, target)` | Likely a better fit than `CastSpellImmediate` for gambit casts — verify which the engine treats as a real combat action |
| Projectile-level cast | `PO3.LaunchSpell(actor, spell, source)` | Alternative |
| Hand assignment | `EquipSpell(spell, source)` (0 left, 1 right), `EquipShout(shout)` | |
| Look-at | `SetLookAt(target, pathingLookAt)` / `ClearLookAt()` | Cheap, cosmetic, high perceived value |
| Stance | `StartSneaking()`, `DrawWeapon()`, `IsWeaponDrawn()`, `IsSneaking()` | |
| Package control | `EvaluatePackage()`, `GetCurrentPackage()`, `PO3.GetRunningPackage()`, PapyrusUtil `AddPackageOverride(actor, pkg, priority 0–100, flags)` / `RemovePackageOverride` / `CountPackageOverride` | **Last resort** — see the three rules below |
| Combat observation | `TESCombatEvent` (== `OnCombatStateChanged`), `OnPackageStart` / `OnPackageChange` / `OnPackageEnd` | |
| Full AI disable | `EnableAI(bool)` | Documented; **not used by MFO** — it is exactly the "seize control" this design refuses |

### 2.0 A Papyrus native is NOT a C++ binding (2026-07-21, review-found)

Before any of §2's table can be called RESEARCHED-and-reachable, note what a
Fable review of the M4 harness established by grepping the real headers:

**`KeepOffsetFromActor`, `ClearKeepOffsetFromActor`, `SetDontMove` and
`DoCombatSpellApply` do not exist in CommonLibSSE-NG or po3's fork.** They are
Papyrus-only natives. **`StartCombat` exists only in po3's fork**, as a
relocation thunk at `RelocationID(37608, 38561)` (SE/AE; no sourced VR id).

The research method was sound and the flows are real — but *"a Papyrus native
exists"* and *"I can call it from C++"* are separate claims, and only the
first had been checked. Reaching the rest means VM dispatch or a sourced
relocation; see `DESIGN.md` §4.5aa.

**Generalised rule: verify the BINDING, not just the mechanism.** Grep the
pinned library's headers before a design depends on a call being available.

### 2.1 Three facts found while mapping, each of which changed the design

1. **`PathToReference` is LATENT.** Its own doc: *"this method doesn't return
   until the goal is reached or pathing failed or was interrupted."* A call
   from the tick would stall the main thread for the duration of a walk.
   **Banned outright** (`INVARIANTS.md` #17) — there is no safe caller in
   this architecture.
2. **Package overrides PERSIST THROUGH SAVES.** PapyrusUtil states it
   plainly. An unledgered override outlives the mod and breaks the
   clean-uninstall promise. Hence the co-save ledger and the
   `CountPackageOverride` reconcile (`INVARIANTS.md` #19).
3. **`ClearPackageOverride` removes overrides added by OTHER MODS.** Banned
   (`INVARIANTS.md` #18). Same shape as NG's `RemoveByType`: a library call
   whose contract is wider than the caller's intent — obeyed before the
   crash, for once, rather than after.

### 2.2 Verification each Tier-B item needs before it ships

Per `DESIGN.md` §4.5, one mechanism per release, in reversibility order.
Each needs, minimally: does the call reach the actor at all (log the return);
does vanilla AI resume cleanly when released; does anything persist across a
save/load cycle that shouldn't; does it fight a follower framework's own
packages.

---

## 3. Follower enumeration and lifetime

**Status: PROVEN (sibling).**

- **Native:** iterate `RE::ProcessLists::highActorHandles`, filter to
  teammates. MEO's `ReapplyFollowerSockets` shape.
- **Papyrus cross-check:** `PO3_SKSEFunctions.GetPlayerFollowers()` — no
  quest alias needed. The documented fix for "works for player, not
  followers."
- **Hold by `ActorHandle`, re-resolve at act time.** Followers cross cells,
  get dismissed, and die mid-tick.

**RESEARCHED additions MFO wants:**
`PO3.GetCombatAllies(actor)` / `GetCombatTargets(actor)` (engine-maintained
target sets — prefer over hand-rolled hostility scans),
`PO3.GetCommandedActors(actor)` (summons),
`PO3.GetAllActorPlayableSpells(actor)` (**the action-vocabulary query**,
exactly), `PO3.CanActorDetect` / `CanActorBeDetected` / `IsDetectedByAnyone`
(stealth conditions), `PO3.EvaluateConditionList(form, actionRef, targetRef)`
(would let conditions be authored as engine CTDA data — the open option in
`DESIGN.md` §3.2).

---

## 4. Event sinks

**Status: PROVEN (sibling)** except where noted. Register on
`RE::ScriptEventSourceHolder`; **defer all mutation to `AddTask`.**

**CORRECTION (2026-12-24):** `AddTask` drains on a job worker, not the main
thread (§0.30, §0.37). A sink only queues; an engine write goes to the main
thread through `MainThread::Post` / `EngineOps` (INVARIANTS #1, #83).

| Event | Shape | Gotcha |
|---|---|---|
| `TESDeathEvent` | `{actorDying, actorKiller, dead}` | **Fires twice — act only on `dead == true`** |
| `TESCombatEvent` | combat state change | **UNKNOWN to this family.** No sibling has used it. Verify: does it fire for followers as well as the player's targets; does it fire on searching↔combat transitions; does it fire during load |
| `TESSpellCastEvent` | `{object, spell}` | Fires for lesser powers too — this is what makes the power-opener work |
| `SKSE::CrosshairRefEvent` | `{crosshairRef}` | via `GetCrosshairRefEventSource()` |
| `MenuOpenCloseEvent` | menu name + opening | **LoadingMenu-CLOSE is the "gameplay resumed" anchor** — never a blind timer; one fired during a long load is swallowed |
| `TESEquipEvent` | `{actor, baseObject, uniqueID, equipped}` | Synchronous into follower AI (§1.1). Plain items report `uniqueID = 0` |

**The load-wide performance warning that shaped `DESIGN.md` §4.2:** MRO found
that a *global* SKSE actor event (`RegisterForActorAction`) fires for **every
actor in the load order**, and each firing is dispatched to the handler even
when it bails immediately. **The cost is the dispatch, not the handler body,
so filtering inside the handler does not help.** On a large list this tanked
FPS. MFO's sinks are all low-frequency by comparison, but the lesson governs
any future "watch every actor do X" idea.

---

### 0.48 The force-equip "prevent-removal lock" is `ExtraCannotWear` (extra type `0x3D`), and `UnequipObject` clears it UNCONDITIONALLY — the force flag on an UNequip is not what frees a locked hand (2026-09-22, disassembly)

**Status: PROVEN (disassembly, Fable spot check on `fix/mfo-spell-authority-0922`).**
Recorded because MFO re-derived this wrong and then carried the wrong reason in a
comment for months. Addresses are **AE 1.6.1170**.

**WHAT THE LOCK IS.** `ExtraCannotWear`, **extra data type `0x3D`**, living on the
**WORN ITEM's** `ExtraDataList` — not on the actor, and not on the
`ActorEquipManager` (MFO's comments said "the lock lives on the
ActorEquipManager"; that was wrong too, and the only thing that mattered about it
was that the lock does not die with the combat controller, which is still true).

**WHERE IT IS WRITTEN — exactly one place in the equip flow.** `0x22C1B2`, inside
`0x22B970`, through a `SetCannotWear(bool)` at `0x15AF60` that is fed **the
forceEquip byte**. Call chain: `EquipObject` (id 38894) -> the equip worker
(id 38929) -> `0x69F9C0` -> `0x6A0AA0` -> `0x22B970`. So `forceEquip = false`
does not merely "not set" the lock: the same call **actively clears a stale one**,
because the byte is written, not OR-ed.

**THE QUEUED PATH CANNOT SET IT EITHER.** A queued equip copies the flag verbatim
into its AIProcess task (task at `middleHigh + 0x188`, the forceEquip byte at
`task + 0x31`) and re-issues with `queue = false`, landing on the same
`SetCannotWear`. There is no road on which `a_queueEquip = true` upgrades a
non-forced equip into a locking one.

**AND THE UNEQUIP SIDE CLEARS IT WHATEVER YOU PASS.** `UnequipObject`'s dispatcher
(`0x6CB550`, at `0x6CB5DA`) clears `ExtraCannotWear` **unconditionally, with a
constant zero, before it even reads the force byte**. So a plain unequip releases
the lock exactly as a forced one does. **The comment that stood in
`Actuation.cpp`/`Actuation.h`/`MAP.md` — "a plain unequip would be REFUSED against
a forced item and the follower would stay stuck holding the weapon" — is FALSE and
has been corrected in all three places.** "Stuck holding it forever" was never a
reachable state on that path.

**THE ONE REAL NON-FORCED REFUSAL is on the EQUIP side and MFO never meets it.**
`0x69FB2A`: an equip with `!forceEquip` is refused when the **CALLER-SUPPLIED**
`extraData` carries `kCannotWear`. MFO passes `nullptr` for `extraData` on every
equip, so that gate is skipped entirely.

**WHAT THIS LICENSES.** Re-arming a released hold with
`EquipObject(..., a_forceEquip = false)` is safe and is the correct shape: it
leaves no lock, clears any stale one, and hands the item back to the AI. That is
what `Actuation::ReleaseForcedWeapon`'s `a_standDown` re-arm does.
**WHAT IT DOES NOT LICENSE:** dropping the force flag from the existing
force-UNequips. They are harmless, they keep one call shape across every release
path in that file, and if the dispatcher's unconditional clear ever turns out to
be version-specific they are still correct. Keep them; just do not claim they
prevent a freeze.

---

## 5. Co-save serialization

**Status: PROVEN (sibling).** Full rules in `INVARIANTS.md` §B; the
mechanisms:

- Versioned records; **keep readers for every shipped version forever**;
  write only the newest.
- **Every stored FormID through `SerializationInterface::ResolveFormID`.**
  Applies to dynamic FF ids too — an unresolvable one means the object is
  gone; recreate, never reuse.
  **CORRECTION (2026-12-24):** wrong for FF ids. `ResolveFormID` passes `0xFF`
  ids through as resolved, so check the `0xFF` prefix yourself, on the way in
  (`ANTI_PATTERNS.md` "Persistence"; INVARIANTS #9).
- **SKSE does NOT round-trip unread records** — a downgraded DLL destroys
  newer ones on its next save.
- Store **stable string identities**, never enumeration indexes.
- `RevertCallback` zeroes everything save-scoped.
- **One-time grants:** consume the latch only when the grant actually
  succeeded — a missing ESP must retry next load, not burn it.

**GlobalVariable values are save-persisted.** A DLL that writes a global at
`kDataLoaded` is overwritten when a save loads. Re-assert on `kPostLoadGame`
**and** `kNewGame`. (MRO lost a release to this on its DR handshake.)

---

## 6. The ImGui board

**Status: PROVEN (sibling)** — MEO shipped and field-validated this under an
ENB/Community Shaders stack on 1.6.1170, verified against `D7ry/wheeler`.
MFO copies it wholesale; full implementation brief in `DESIGN.md` §6 and the
hook table in `ARCHITECTURE.md` §5.

Facts worth repeating here because they are engine-level, not design-level:

- **`io.DisplaySize` lies under Proton and upscalers** — the Win32 backend
  reads `GetClientRect`, which disagrees with the backbuffer. Cache
  `sd.BufferDesc.{Width,Height}` and overwrite every frame between
  `ImGui_ImplWin32_NewFrame()` and `ImGui::NewFrame()`.
- **Renderer access (NG 3.7):**
  `RE::BSGraphics::Renderer::GetSingleton()->data.{forwarder, context,
  renderWindows[0].swapChain}`; hwnd from `swapChain->GetDesc().OutputWindow`.
- **Input:** while open, walk the event list into ImGui IO and set
  `*a_events = nullptr`. The game sees nothing — no vanilla bleed-through, no
  control-flag toggling, no stuck-controls failure mode.
- **`SKSE::AllocTrampoline(256)`** — MEO's ENGINE_NOTES says 64; **the
  shipped code uses 256. Trust the code.**
- **Build traps:** `d3d11.h` pulls `windows.h` (which NG never includes) —
  `WIN32_LEAN_AND_MEAN` + `NOMINMAX` or its min/max macros break
  `std::max`/`std::clamp` everywhere; and `wingdi.h` `#define`s
  `GetObject`→`GetObjectW`, hijacking
  `BGSDefaultObjectManager::GetObject<T>()` — **`#undef GetObject` after the
  D3D includes.**
- **Hiding a vanilla menu fires that menu's own CLOSE event.** Any "that menu
  closed → close mine" coupling must be gated or it kills the menu you just
  opened.

---

## 7. Records and forms

**Status: PROVEN (sibling).** MFO's record needs (MGEF, SPEL, KYWD, QUST +
VMAD, SEQ) are a strict subset of what MEO's
`MANUAL_MOD_CREATION_GUIDE.md` already documents. Copy that file rather than
re-deriving.

The two that bite:
- **SPEL type must be 4 (Ability) for a constant ability**; type 3 is Lesser
  Power. A lesser power is what MFO's Field Orders opener actually wants.
- **The engine drops malformed records silently.** Dump a vanilla twin and
  diff subrecords — type, order, size, bytes.

---

## 8. Traps inherited that will reach MFO

Listed because each is a live hazard on a path MFO will walk:

- **`ExtraDataList::RemoveByType` null-derefs when the removal empties the
  list** (disasm-proven, MEO m50, a deterministic every-load CTD). Never call
  it. MFO touches extra data far less than MEO, but any code that strips
  extras must own its empty-list behavior.
- **`AddObjectToContainer` LINKS the `ExtraDataList` pointer — it does not
  copy.** The entry takes ownership. Two owners of one allocation, one of
  them freeing, is the whole bug class. *"When a fix hands memory across an
  API boundary, prove who owns it, don't infer it from behavior."*
- **`PlaceObjectAtMe` refs have no owner** — `SetOwner(player)` before any
  pickup, or it is witnessed theft.
- **Never give an item two live effect sources.**
- **po3 Tweaks' editorID caching populates the map for ALL forms, and LoreRim
  ships it** — so an editorID lookup that works on this machine may fail for
  Nexus users. **Never validate an editorID lookup on the dev deck alone.**
- **po3 per-form events only deliver to scripts extending ObjectReference,
  ActiveMagicEffect, or ReferenceAlias.** Registering a Quest script
  "succeeds" and never delivers. (Relevant only if MFO ever grows a Papyrus
  surface — it currently must not.)

---

## 9. The verification queue

What MFO must actually establish in-game, in phase order. **This is the real
content of this document right now.**

| # | Question | Phase | Method |
|---|---|---|---|
| 1 | Does the co-save round-trip a rule list across a load-order change? | P0 | Add/remove a plugin between saves; check `ResolveFormID` drops cleanly |
| 2 | Does teammate detection catch NFF/AFT-managed followers? | P1 | Install a framework; log the detected set vs `GetPlayerFollowers()` |
| 3 | Does `TESCombatEvent` fire usefully for followers? | P1 | Log every event with actor/state; watch a real fight |
| 4 | Real kills/hour on a Requiem-class list | P1 | Instrument Rapport income for several sessions |
| 5 | Does the evaluator hold its budget under a real fight? | P2 | `bProfileEvaluator`, Lorerim order, multi-follower, worst-case rule list |
| 6 | Is per-tick cost flat from 1→12 followers? | P2 | Same run, vary party size |
| 7 | Does the frame clock adapt (7.5 ticks/s at 30/60/144)? | P2 | Same run, cap framerate |
| 8 | Does `CastSpellImmediate` or `DoCombatSpellApply` read as a real combat action? | P2 | Both, on the same spell, observe AI and animation |
| 9 | Does a load screen produce a tick burst? | P2 | Instrument tick timestamps across a load |
| 10 | Does controller nav reach every board action including reorder? | P3 | Gamepad only, no keyboard |
| 11 | Does `IsItemActivated()` hold against the task-pump race? | P3 | Rapid clicks on a delete row; count actual deletions |
| 12 | Does uninstall leave zero MFO spells on a follower? | P5 | Tutor, uninstall, inspect save |
| 13 | Do package overrides survive a save/load, and does the ledger catch it? | P6+ | Apply, save, reload, `CountPackageOverride` |
| 14 | Does a commanded target actually **stick** — does the combat controller keep it, or re-pick within seconds? | P6+ | Issue once, log `GetCombatTarget()` every tick for 60 s without re-issuing. **This is the load-bearing question for §4.7** — if the AI re-picks, the standing-order model needs a refresh cadence rather than pure invalidation |
| 15 | Does `EvaluatePackage()` need the §4.5a condition flicker from native code, and does it need the delay? | P6+ | Set global, evaluate, read `GetCurrentPackage()`; then flicker and compare |
| 16 | Does an alias `ForceRefTo` from native code drive a conditioned package the same way Papyrus' does? | P6+ | The whole declarative route rests on this |

---

## 10. Promotion protocol

An entry moves to **PROVEN (MFO)** only when it has:

1. A **date** and the **game version** it was tested on.
2. The **observed symptom** that constitutes proof — not "it worked," but
   what was seen. *"Follower cast Fast Healing within 400 ms of the ally
   dropping below 50%, logged 14 times across 3 fights"* is proof;
   *"healing works"* is not.
3. A **log line or console command** that reproduces the observation.

Then, per `INDEX.md`, the mechanism is written up **here and into
Linux-Native-Tools in the same release that ships it** — MFO is the project
that owes the family an actor-AI document, and that debt is paid
incrementally or not at all.

**Instrument, don't eyeball.** Temporary `spdlog::info` dumping the values in
question, reproduce in-game, read the log, strip before release. A mechanism
"confirmed" by watching a follower and feeling good about it is not confirmed.
