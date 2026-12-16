# Bound bow, charge guard and ch.18 window: plan (cross-repo)

Opus plan (high), 2026-12-15, continuing the cut-off Fable planner (log
`_agentlogs/mfo/plan-bound-bow.md`). **Plan only. No code in this branch.** One fresh Opus codes Harbinger,
one fresh Opus codes MFO (after Harbinger), a third Opus reviews each (tier A: engine seat behaviour,
byte-shared header, combat-thread deny).

Read against MFO origin/main `4dd27904` and Harbinger origin/main `d715de1` (`kABIVersion` 50, project
0.20.5). Line numbers drift: re-verify every `file:line` before editing.

Evidence: `_agentlogs/mfo/t2-diagnosis.md` items 2a, 2b and the MixGate note in item 4, deck folder
`_deploy/1215a/live/{APMF,MFO}.log` (DLL 88fa88d3). Older context: `_agentlogs/apmf/fable-plan-boundbow.md`
(H1 rebuild ask + H2 claim product, both merged), `_agentlogs/field-1214c.md` F-BOUNDBOW.

## 0. Summary

| Item | Decision | Where | ABI |
|---|---|---|---|
| 1 bound product refused | **(a)**: Harbinger treats the bound weapon a live ch.8b claim's spell conjures as that client's own declared item, at ch.17 (sink + 0x0F) and ch.15 (0x0F), for as long as the product stays in a hand. MFO adds one small change: a bound weapon held in a hand counts as live at once. (b) rejected. | Harbinger H1, MFO M1 | none |
| 2 melee swing breaks the charge | Harbinger **charge guard**: while a driving ch.8b claim's spell is in a hand being cast, the actor's melee attack leaves fail at entry (the ForceFail pair ch.7/ch.25/ch.31 already use). Default scope: bound-weapon and both-hands spells. | Harbinger H2 | none |
| 3 ch.18 inert for 8 attacks | One shared rule, a **sliding-window budget** checked before the attack (prospective) from the first recorded start, opted into by a new `AttackMixFlags` bit. Harbinger keeps its per-actor window (verified: it already carries across fights). The sim mirrors the rule through one byte-shared pure header. | Harbinger H3, MFO M2 + M3 | new bit, no bump (#14b) |

Self-tests (MFO DEV): `bound_bow.held_hand` already reproduces item 1 and stays. New `bound_bow.charge_guard`
(item 2) and `mix.window_bound` (item 3). All bounded, all inherit the runner's attempt budget.

## 1. Item 1: the bound weapon a claim conjures is refused at equip

### 1.1 What happened (1215a, Cicero, `bound_bow.held_hand`, 09:44)

The test's rows were `foe_any -> equip_melee`, `foe_any -> cast_self Bound Bow`, `foe_any -> attack`
(MFO.log:4657-4659). The order mattered:

1. 09:44:13.269 MFO `[wstyle]` made a ch.15 equipment claim naming his sword FE25DBEA
   (`CombatStyle::ServiceOrderClaim`, `native/CombatStyle.cpp:284-311`, `HeldOrderWeapon` :103-110). Its
   purpose is "t2a denies spell/staff re-arms" (MFO.log:4671).
2. 09:44:14.061 ch.8b SELF claim h=98 on Bound Bow 000211ED, left hand (APMF.log:4605).
3. 09:44:16.118 the claim's hand-claim block recognised the product: `[handblock] item 0x00058F60 'Bound
   Bow' is the product of the claim's own spell` (the H2 rule, `core/HandBlock.cpp:884-895`, one reader
   `equipgate::IsClaimProduct`, `core/EquipGate.cpp:1611`).
4. Same ms: **ch.17 sink refused it**: `equip-obs ... path=BoundItem ... cat=Right+Left owned=1 verdict=deny`.
   MFO's declared set owned a hand and did not list the bow (rule 5, `core/EquipSink.cpp:922`,
   `DeclaredSetVerdict` :1244-1260). MFO declares a bound weapon only once `LiveBoundWeapons` sees its effect
   in the main-built mirror (`native/logistics/EquipAuthority.cpp:1036-1054`, rule 1b :1251-1311). The
   engine's BoundItemEffect equips the weapon in the same frame the effect starts
   (`EquipSink.cpp:156` AE 38898 / :195 SE 37942, "a conjured bound weapon equipping itself"), so a
   declaration made from the mirror is always late. The comment in `cast/Equip.cpp:1297-1301` ("DECLARED
   before the engine's BoundItemEffect equip would be refused") states an ordering that cannot happen.
5. 09:44:16.143 **ch.15 0x0F refused it too**: `CheckShouldEquip Ranged item=0x00058F60 'Bound Bow'
   competes=Right+Left claimed=0xFE25DBEA hands=Right -> NO (another weapon for a hand the ch.15 claim
   holds)` (`core/HandBlock.cpp:550-700`, deny line :677).

The bow sat unused in his inventory. Both refusals came from MFO's own claims refusing MFO's own declared cast.
1214c run 1 shows what happens after: a bow that does get into a hand is then refused at the combat
inventory's next evaluate. The AI picks the sword back and the bow is destroyed (field-1214c "CombatNode
re-equipped the sword 1.6 s later").

### 1.2 Decision: (a), Harbinger admits the product

**Why not (b)** (MFO pre-declares the spell's bound WEAP for the claim's life and ServiceOrderClaim stands down):

- A ch.17 declaration is an order to Harbinger's enforce pass (`channels/EquipAuthority.cpp:351 Enforce`,
  run on every declaration event). A declared bow that does not exist yet is "not worn" and not carried. A
  set holding both the sword and a both-hands bow is not wearable (the header's own rule). Pre-declaring makes
  the pass chase an item that is not there.
- It still loses the race after the claim ends. MFO's fire-and-forget claim releases at fire (MFO.log:4719,
  0.5 s after the equip). From then until MFO's next lap and mirror refresh (Adelinda 09:39: 3.5 s,
  MFO.log:1411 -> 1471), ch.15 refuses the held bow at every evaluate.
- It fixes MFO only. Any client that claims ch.8b next to ch.15 or ch.17 (every NPC, the Radiant AI goal)
  hits the same hole. "Fix in Harbinger, not MFO".

**Why (a) is principled (DECLARE -> ENFORCE, principle 4).** The client declared the cast. The weapon the
spell's BoundWeapon effect conjures is the cast's own outcome, as the hand-claim block already rules
(card 1dfcuabcr7c H2). So the client's other equipment claims read it as declared by the same client for as
long as it exists. Nothing is invented. The client named the spell, the engine names the item
(`MGEF.associatedForm`), and Harbinger only joins the two. MFO's decision is in its API output: the ch.8b claim.

### 1.3 The rule, exactly (deny-completeness: what is admitted, and why nothing else slips through)

ONE new reader in `core/EquipGate.{h,cpp}`, next to `IsClaimProduct`. Proposed name: `equipgate::ProductAdmission`.

```
struct ProductWhy { bool admit; bool live; APMF_API::Handle castHandle; sources::SourceId client; RE::FormID spell; };
ProductWhy ProductAdmission(RE::FormID actor, RE::FormID item, APMF_API::Handle refusingClaim, bool requireHeld, bool heldNow);
```

- **Live case.** A LIVE driving ch.8b claim on `actor` (any hand, a dual claim included, deny-only floors
  excluded) whose spell's product is `item`: `IsClaimProduct(claim.spell, item)`. A proxy shares its source's
  effects (`core/CastProxy.cpp`), so the spell answers for it as in HandBlock. Walk the live claims through a
  new ControlMap reader that copies them out with their handles, modelled on `TryGetCastSeatClaimForForm`
  (`core/ControlMap.h:340`, `.cpp:2704-2746`). That one fills `handle`. `TryGetCastClaimForHand` does not.
  Proposed: `std::size_t LiveCastClaims(RE::FormID actor, CastSeatClaim* out, std::size_t max) const`.
  Call `IsClaimProduct` OUTSIDE the RCU read (it does a LookupByID on a cache miss).
- **Grant case.** A `(actor, item)` grant recorded when the sink LET a BoundItem-path equip of a live
  claim's product through (any verdict reason, see the sink below). It holds `{client, spell, castHandle}`.
  It is honoured **only while the item is in one of the actor's hands at the read**
  (`GetEquippedObject(false/true) == item`, the plain actor-local read `DeclaredSetAnswer` already makes at
  `core/HandBlock.cpp:262-265`). A bound weapon is destroyed when it leaves the hand, so a grant cannot
  outlive its product. A read that finds it not held erases it. The map is bounded (clear at 1024, the file's
  pattern) and emptied by `ResetProducts` (kPreLoadGame + revert, `EquipGate.cpp:1655`). Leaf mutex, FormIDs
  only, no engine call under it.
- **Who may be overridden.** Only a refusing claim of the **same client** as the cast claim
  (`sources::ClientForHandle`, `core/Sources.h:179`, both non-`kNoSource`). A different client's ch.15 or ch.17
  claim is not overridden. There the equip is **attributed** to the cast claim's client (the source that
  caused it) instead of `kEngineSource`, and the existing ranking decides (`RankEquipDeny` at the sink,
  `facetattr::Decide` at 0x0F), so the user's sliders arbitrate as for every other equip (D2). Two clients
  disagreeing is arbitration, not a hole.
- **What is never overridden:** a DENIED category or the per-item deny list (`dv.blacked`, rule 2). An
  explicit deny is a stronger statement than set membership. Log it once per (actor, item): "the client
  denies a category its own cast's product needs".
- **What stays exactly as today:** every non-product item, a product of a spell no live claim names (the AI's
  own uncontrolled bound cast), any equip path at the sink other than `BoundItem` for the live case, another
  client's claim that outranks.

**Call sites (each a few lines, each logs once per (actor, item, site) with the claim handle and spell):**

| Site | File | Where | What changes |
|---|---|---|---|
| ch.17 sink | `core/EquipSink.cpp` | verdict block :903-934, before `if (!handBlock && dv.refuse)` :922 | `caller.known && strcmp(caller.name, "BoundItem") == 0` and the live case: same client with `dv.refuse && !dv.blacked` -> `verdict = "allow (the product of the client's own cast claim)"`, no ranking. Different client -> `eqSrc` = that client before `ranked()`. Whenever the equip is let through on that path (callWorker true) for a live product: **record the grant**. |
| ch.17 0x0F | `core/HandBlock.cpp` `DeclaredSetAnswer` :247-330 | after `dv` :266, before the deny branch | same-client product (live or held grant) with `dv.refuse && !dv.blacked` -> YES (NoteHandAnswer yes). |
| ch.15 0x0F | `core/HandBlock.cpp` `Ch15Refuses` :550-700 | before "A competitor for a claimed hand" :601 | same-client product -> line `-> ADMIT (the product of the client's own cast claim 0x<spell>)`, return false. Different client -> the existing `facetattr::Decide` with the cast claim's client as source. |
| ch.17 enforce pass | `channels/EquipAuthority.cpp` `Enforce` :351 | where a declared, not-worn item is issued | a declared WEAPON entry whose hands hold a granted product of the **claim's own client** is skipped this pass (counted, one line). Harbinger's own pass is a competing source on those hands too. Without this, a client re-declaration computed before the bow landed puts the sword back and destroys the bow. |

The hand-claim block (`HeldFor`) keeps its own product rule unchanged and calls the same `IsClaimProduct`.
Do not fold it into the new reader: it has no client question (its claim IS the cast claim).

**Deny-completeness enumeration for the hands while a product is live** (record it in
`Docs/DENY-COMPLETENESS-AUDIT.md`): the sink, every path (admitted only on `BoundItem`, live case). 0x0F ch.15
and ch.17 (live or held grant). The hand-claim block (unchanged). The ch.17 enforce pass (skip). The ch.26 force
step (unchanged: a forced preference is a separate, ranked, client statement, keep it. Flag it in the doc as
the one remaining same-client conflict to look at if a client ever forces a hand while casting a bound spell).

### 1.4 MFO side (M1, small)

- `Logistics::LiveBoundWeapons` (`native/logistics/EquipAuthority.cpp:1036`): also return any WEAP held in
  either hand with `IsBound()` (fork `RE/T/TESObjectWEAP.h:242`). A held bound weapon IS a live effect. The
  mirror lags, the hand does not. `GetEquippedObject` on the worker is already read by rule 1b (:1284-1285).
  Effect: `ReconcileForcedWeapon`'s lap compare (`cast/Equip.cpp:1305-1316`) re-declares on the first lap
  after the bow lands, rule 1b then owns both hands and drops the hand entries, and 1c leaves the Left
  placement out (`boundBothHands`). That is the "MFO then declares an off-hand top-up sword" line in item 2a.
- Fix the comment at `cast/Equip.cpp:1297-1301` (it claims a pre-equip ordering that cannot happen).
- **No** change to `ServiceOrderClaim`. It already names whatever weapon is in hand (`HeldOrderWeapon`, a
  bound bow included) on its next lap, and Harbinger now admits the product before that.
- MAP.md: the equip-authority entry (around :4274 "BOUND WEAPONS (round 4)") and the CombatStyle row (:65)
  get one sentence each.

### 1.5 Traps

- The cast claim may already be released when the sink runs on a slow frame. The live case then fails and
  the old refusal returns. In 1215a the claim was live (handblock line, same ms). The grant covers everything
  after a let-through, but not a refusal at the first equip. Acceptance check 1.7(4) catches it. If it is
  ever seen, the fix is a short "released claim still answers for its product" window on the claim record,
  not a guess here.
- `IsClaimProduct` does a LookupByID on a cache miss. Never call it under the RCU read or any APMF lock (F1b).
- `ClientForHandle` takes a shared lock: fine on the sink and the combat thread (it is already called there).
- The internal floors (`InheritClient`, `core/Sources.h:174`) rank as their owner. The 1215a idle-hand floor
  (MFO.log:4680) is MFO's, so same-client holds through it.
- Do not widen the live case to other sink paths. The `CombatNode` path re-equipping the bound bow does not
  exist (destroyed on unequip). A script equip of a bound WEAP form is a script's own statement and is ranked.

### 1.6 Per-runtime (1.5.97 / 1.6.1170 / 1.7.104)

No new address, offset or vfunc. The sink's `BoundItem` caller rows exist for AE (38898) and SE (37942). 1.7.104
reads the AE table through the fork's MIT id table ("the 37 path call sites still classify to their own path
id", `EquipSink.cpp:1369-1377`). **Coder checks** that 38898 is among those 37 in
`Docs/VERIFIED-ADDRESSES.md` "1.7.104 proof". If it is not, the live case on 1.7.104 sees `Unknown(<id>)` and
does not admit: log that once at install and record it as a gap. Never widen the path test to make it pass.
HandBlock's 0x0F seats are already per runtime (`HandBlock.cpp:979-1001`, `SeatVerified`).
`GetEquippedObject` and `MGEF.associatedForm` are layout-free CommonLib reads used today on all three.

### 1.7 Acceptance (item 1)

1. Harbinger host test (new, `tools/product_grant/`, pure logic in a std-only header like `core/FireOnce.h`):
   grant add / honoured only while held / erased when not held / same-client vs other-client / blacked never
   admitted / reset clears.
2. `bound_bow.held_hand` PASS on the deck (an arrow hit while MFO owns a weapon hand). APMF.log shows, in order:
   the handblock product line, `[apmf][equip-obs] ... path=BoundItem ... verdict=allow (the product of the
   client's own cast claim)`, then a `[ch.15 0x0F] ... ADMIT (the product ...)` and NO `NO (another weapon
   ...)` for 00058F60.
3. `bound_bow.fires` PASS (same build, no equip row).
4. No `equip-obs ... path=BoundItem ... verdict=deny` for a bound WEAP while a same-client ch.8b claim on its
   spell is live, across the run (grep the whole log, not the test window).
5. The bow is not displaced while held: no `path=CombatNode` or `path=External` equip into a hand holding it,
   and MFO.log has no `inv-probe lost WEAP 'Bound Bow' -> world/destroyed` before the effect's duration.

## 2. Item 2: a melee swing mid-charge interrupts the claimed cast

### 2.1 What happened (1215a, Cicero, `bound_bow.fires`, 09:39:27)

0x06 YES and BoundItem caster BUILT at +4214 ms, BeginCastLeft, hand L Charging at +4288 ms
(APMF.log:1012-1019). His right-hand sword hit at 27.304 (`[t2c ench] ... hand=R PASSED: a weapon hit`,
:1037). InterruptCast at 27.347, and INTERRUPT-ATTRIB names the leaf: `Attack -26ms` (:1039). He had closed
to 97 units (:1043). One clean sample. A second `Attack -26ms` interrupt (Adelinda 09:39:15.481, a modded
self spell recast right after a fire) is muddier. 12 other interrupts in the log name no attack leaf.

### 2.2 What would a real person do (principle 13)

A conjurer who has begun a one-second conjuring does not swing the sword in his other hand. He knows the
swing ends the spell. He either finishes the cast or decides not to cast (and drops the spell, which is the
client releasing its claim). The engine AI swinging mid-charge is not a choice anyone makes. It is two AI
branches (melee and magic) not knowing about each other. Whether to begin a bow conjuring with a foe at 97
units is a separate, decision-layer question (section 2.6).

### 2.3 Decision: a Harbinger charge guard, on the claim's own charge, melee leaves only

This is the ch.8b claim's deny-completeness: the claim switches on "this hand charges and fires S". The AI's
melee attack leaf is a competing source that ends that facet, and nothing denies it today (`ActionGate.cpp`
header: a `kIntent_Cast` claim is invisible to the leaf gate). It is the same shape as marth's 2026-10-06
hand-claim ruling ("harbinger taking a hand for an action means other actions on that hand are blocked for
the duration"). It applies to the actor's body, not to an equip.

**Mechanism (`core/ActionGate.cpp` act thunk, beside ch.25 :1306-1320 and ch.31 :1336-1351):**

- Leaves: the melee weapon leaves `g_weaponLeaf` already classifies as `kWeaponMelee`
  (`ActionGate.cpp:1636-1645`: Attack, AttackLow, Bash, SpecialAttack, AttackFromCover's melee half) plus
  `BlockAttack` as STRICT ORDER does (:1323-1324). PAIRED leaves only (the `g_weaponLeaf` rule). The deny is the
  ForceFail act()/pop() pair, armed in `t_pending` (INVARIANTS #18, "deny in PAIRS").
- Predicate `castseats::ChargeGuardHolds(RE::Actor*)` (new, in `core/CastSeats.cpp`, declared in
  `CastSeats.h`), true when ALL hold:
  1. a LIVE, DRIVING ch.8b claim on the actor (not deny-only, not a concentration claim: a concentration
     channel is open-ended, see Q2),
  2. its spell is in the guarded shape set (2.4),
  3. a hand is casting the driven form right now: `magicCasters[L or R]->currentSpell == driven`. This is
     exactly `FoHandCasting` (`CastSeats.cpp:469-475`, the read seat 0x06 relies on: "a hand holding the driven
     form as currentSpell is a cast already under way"). Expose it, do not copy it. It goes false by itself
     when the cast fires or is interrupted, so there is **no timer and no expiry** (principle 9).
- The actor pointer: `cbt::ResolveController(a_control, NiPointer<Actor>&)` (`core/BehaviorTreeCatalog.h:151`),
  not a LookupByID.
- Ranked: the hold stands only while the cast claim outranks the Engine's tree:
  `ClaimOutranksTree(castHandle, fid, "ch.8b guard", 0x8B << 8)` (`ActionGate.cpp:915`), as ch.7 does.
- Logged: one line per (actor, claim) on the first held leaf ("charge guard: held <leaf> while <spell> charges
  in hand <h>"), and counters in the existing ch.7/ch.25 heartbeat.
- Cost when idle: one relaxed `ControlledCount()` and the `g_weaponLeaf` map hit already paid by ch.25.

**INVARIANTS amendment (write it, do not slip it in):** `ActionGate.cpp`'s header SCOPE says the ch.7 deny has
"Exactly ONE source ... never an implicit deny inferred from another intent". The guard is a second, scoped
source, like ch.25 and ch.31 already are. It denies MELEE leaves only, never a cast leaf, so it cannot silence
the claim's own cast (the reason the 2026-09-05 implicit Cast deny was retired). Amend the header and add a #18
row to `Docs/DENY-COMPLETENESS-AUDIT.md`: "ch.8b charge: competing source = the actor's own melee attack
leaves -> denied for the guarded shapes while the hand casts the driven form".

### 2.4 Scope: one table row per shape

One table in `CastSeats.cpp` (principle 12: tunables in one named table): `kChargeGuardShapes`.

| Shape | How it is read | Default |
|---|---|---|
| BoundProduct | the spell has a BoundWeapon effect (`equipgate` product cache: add `HasWeaponProduct(spell)`, same cache, same lock) | ON |
| BothHands | the claim carries `kCastFlag_DualCast`, or the spell's equip slot is the BothHands slot (`BGSEquipType::GetEquipSlot`, fork `RE/B/BGSEquipType.h:30`, compared to the engine's BothHands slot form: coder verifies how that form is resolved in the fork, never by a hard-coded id) | ON |
| AnyFireAndForget | every other driving fire-and-forget claim | OFF (Q2) |

INI kill switch `[CastSeats] bChargeGuard=1` (the file's own INI pattern). No ABI bit: this is part of what a
ch.8b claim means, and an older Harbinger simply lacks it (the status quo).

### 2.5 Traps

- The claimed hand may be Left while the weapon is Right (Cicero). The guard is actor-wide on purpose: the
  attack leaf has no hand field (`ActionGate.cpp` PER-HAND note). It only runs while a guarded cast is under
  way, so the actor-wide scope lasts at most one charge.
- BlockAttack's pop() lowers a guard. Pair it the way STRICT ORDER does, never act()-only.
- A claim whose hand never starts (no caster built) never sets `currentSpell`, so it never holds a swing. The
  guard cannot freeze a melee fighter on a dead claim.
- 1215a also shows `InterruptCast` with no attack leaf (EquipSpell, none). The guard does not touch those.
  Do not read a falling interrupt count as proof of anything beyond the attack-attributed ones.

### 2.6 MFO side: decision layer

No code. A player-authored row (`foe_any -> cast Bound Bow`) is the player's order and is not second-guessed.
The class rows that conjure (Sorcerer `kCondAlways -> cast_self BoundWeapon`, `classes/ClassTable.cpp:227`)
mean a melee bound weapon (G17), which is right at melee range. IAUS never picks a bound-weapon cast today (no
`BoundWeapon` in `native/iaus/`). That does not generalize to all NPCs: a Radiant-AI mage conjures weapons, so
a future IAUS family `cast_bound` must carry the timing rule (a bound BOW before contact or after stepping back,
a bound SWORD at any range). Record it in the IAUS backlog, do not build it here.

### 2.7 Per-runtime

No new seat. The guard runs inside the existing act()/pop() thunks on the leaves `apmf::cbt::kLeaves` already
places per runtime. `magicCasters` and `currentSpell` +0x28 are already `static_assert`ed in `CastSeats.cpp`
(:463-466) and read by 0x06 on all three runtimes. `ResolveController` is the field-proved resolver.

### 2.8 Acceptance (item 2)

1. Harbinger host test for the pure predicate parts (shape table, the concentration exclusion).
2. New MFO DEV test **`bound_bow.charge_guard`** (2.9) PASS.
3. APMF.log over the run: no `INTERRUPT-ATTRIB` whose `action` names `Attack`, `AttackLow`, `Bash` or
   `SpecialAttack` within 100 ms before the tag while a BoundItem claim's hand was Charging. At least one
   `charge guard: held` line.
4. `b1a.weapon_stays_right` still PASS (a heal claim is not a guarded shape, his sword stays and swings).

### 2.9 Self-test `bound_bow.charge_guard` (MFO, `selftest/Tests.cpp` beside the bound_bow pair)

- Pre: the bound-bow preconditions (`BowPre`) plus a one-handed melee weapon in his RIGHT hand that his AI
  owns (`IsMeleeWeapon`, `TestsDrive.cpp:333`). No equip row: the AI's own sword is the competitor.
- Fixtures: Bound Bow taught and magicka lent (`BowFix`). Spawned foe. Temp row 0
  `kCondFoeWithinRange 250 -> kActCastSelf Bound Bow`, so the cast starts in melee reach. Temp row 1
  `foe_any -> attack`.
- Step: for each row fire, a charge window `[fire, fire + chargeTime + 1.5 s]` (`SpellItem::data.chargeTime`,
  fork `RE/S/SpellItem.h:52`). Count his own melee hits inside it (the hit sink the bound tests already use,
  cause = him, source = a non-bound melee WEAP) and whether the spell's cast event came (`CastsSince`, the
  TESSpellCastEvent sink in `TestsCarrier.cpp`).
  - PASS: a window opened with the foe within 250 u ends with the cast event and zero own melee hits before it.
  - FAIL: two windows with an own melee hit inside the window and no cast event (the swing broke the charge).
  - RetryCant: the foe never came within 250 u, or no window opened in 60 s.
- Timeout 90 s, `onTimeout` = Retry (never a timer FAIL). Inherits `kAttemptCap` (Docs/SELFTEST.md 8.1).
- The test needs the Harbinger build with H2. Paired deploy only (Harbinger + MFO together).

## 3. Item 3: the ch.18 window

### 3.1 Verified facts

**Harbinger** (`core/AttackSelect.cpp`):
- The window is per ACTOR: `g_actors` FormID -> `ActorState` ring of 32, `fill`, `head` (:212-221). It is
  **not** reset per fight, per claim or per handle. It is cleared only by `ResetAll` (revert / kPreLoadGame,
  :692-704) and by the 512-actor overflow clear (:325).
- A start is pushed only when a governed roll samples (`EvaluateRoll` :317-335): "current attack data changed
  since the last sample". The start is recorded at the NEXT governed roll. Attacks made while no ch.18 claim is
  live are not seen. Exact repeats of the same attack entry are not seen (documented, 2 of 44).
- `Share()` (:255-262) answers -1 until `fill >= window`, so neither deny engages before 8 recorded starts
  after a load. After that the window carries from fight to fight. The test is RETROSPECTIVE: deny Power while
  the share is above the ceiling (:341-342).
- The contract states both (`APMF_API.h:3161-3172`: "While it is ABOVE the ceiling ... Neither share deny
  engages before the window is full").

**Sim** (`tools/iaus_sim/World.h`): `Ctl::atkWin[8] / atkN` (:372) live in a fresh `Ctl` per fight. Fights are
independent parallel jobs (`sim.cpp:251-262`), so the window is empty at every fight start and `MixGate`
(:1159-1171) is inert for each fight's first 8 attacks. Fights run about 8 to 12 attacks, so the gate barely
acts (diagnosis: knight 23-35 against a 25 cap). The sim does NOT mirror Harbinger's lifetime. The diagnosis's
"real gap if Harbinger's window also starts empty each fight" is NOT the case in the game. It is a first-fight-
after-load effect only. The retrospective residual IS real in both (merc 20 against a 15 cap: with W = 8, "above
0.15" first trips at 2 of 8, so the share oscillates between 1 and 2 of 8).

### 3.2 Decision: one rule, a prospective sliding-window budget, engaged from the first start

**The rule** (both repos, one pure function):

```
W        = the declared window (MFO declares it, Harbinger clamps [4, 32])
recent   = the last min(fill, W - 1) recorded Power-or-Normal starts (partial while fill < W - 1)
powerBud = floor(powerShareMax * W + 1e-6)          (ceiling declared)
normBud  = W - ceil(powerShareMin * W - 1e-6)       (floor declared)
deny Power  if powerShareMax declared and  power(recent) + 1 > powerBud
deny Normal if powerShareMin declared and normal(recent) + 1 > normBud
```

In words: "of any W consecutive starts, at most powerBud are Power and at most normBud are Normal", checked
BEFORE the start, from the first start. A cold window is the most permissive state, so an opener can be a
power attack (a real fighter's opener is not forced by bookkeeping). It holds for a full or a partial window,
so carried (game) and cold (sim) windows give the same bound. Only the starting state differs. The stamina rule
(4) and the floor rule (5) stay exactly as they are and run after it.

**Why not "carry the window across fights" in the sim:** fights are independent parallel jobs. Carrying would
make results depend on job order and thread count. **Why not "reset per fight" in Harbinger:** it needs a
fight-boundary signal on the combat thread (a CombatController pointer can be reused at the same address), and
nothing gains from it once the rule is prospective.

**Quantization (Q3).** With W = 8 the budgets are 0.15 -> 1, 0.20 -> 1, 0.25 -> 2 (12.5 / 12.5 / 25 %), and
the warrior floor 0.40 -> at least 4 of 8. With W = 20: 3, 4, 5 and 8 of 20 (15 / 20 / 25 / 40 %). The rule
is exact at W = 20. MFO declares the window as one named constant (`kAttackMixWindow` in
`native/apmf/AttackMix.cpp`, today `mix.window = 0` at :127). Default it to **20**, recommended, pending Q3.

### 3.3 Harbinger (H3)

- New pure header `native/core/AttackMixRule.h` (std only, no engine type, like `core/FireOnce.h`): `struct
  MixVerdict { bool denyPower, denyNormal; }` and `MixVerdict Prospective(const uint8_t* ringNewestFirst,
  uint32_t fill, uint32_t window, float maxShare, float minShare)`. Host test `tools/attack_mix/` with a vector
  table: cold start, partial, full, both caps, exact budgets for 0.15 / 0.20 / 0.25 / 0.40 at W = 8 and W = 20.
- `APMF_API.h` `AttackMixFlags` (:3151): append `kAtkMix_Prospective = 1u << 1` with a doc block (the rule
  above, "engages from the first recorded start"). **No `kABIVersion` bump** (#14b: a new bit in a frozen word.
  An older Harbinger masks it off with its "unknown flag bits masked off" warning, `AttackSelect.cpp:663`, and
  keeps the old rule. That is a correct, logged degrade.)
- `AttackSelect.cpp`: accept the bit (:663-664 mask), and in `EvaluateRoll` (:336-343) call `Prospective` when
  the declaration carries it, else the old code byte for byte. `GetState` (:720-745): `powerShare` keeps its
  contract (-1 until full). Add nothing to `APMF_AttackMixInfo` (frozen, 80 bytes).
- Update the file header (:60-67) and MAP.md's ch.18 entry.

### 3.4 MFO (M2 client, M3 sim)

- **M2** `native/apmf/AttackMix.cpp` `FileLocked` (:111-138): `mix.flags |= kAtkMix_Prospective`,
  `mix.window = kAttackMixWindow`. Also re-file once on the first sweep after this change for claims already
  standing? No: claims are RAM-only and filed fresh after a load. MAP.md :9489 gets the bit and the window.
- **M3** sim:
  - Copy `AttackMixRule.h` byte for byte to `tools/iaus_sim/AttackMixRule.h`. Acceptance: md5 equal on both
    sides (as `APMF_API.h`), and the host vector table copied verbatim into an MFO sim test (`tools/iaus_sim`
    has python tests. Add a tiny C++ check compiled by `run.sh`'s build, or a `--self-check-mix` flag that
    runs the table. Coder picks one and says which).
  - `World.h` `Ctl`: `atkWin` grows to a 32 ring with `fill` (mirrors `ActorState`), `MixGate` (:1159) calls
    `Prospective` (newest first) with the class's window. Push stays at the started attack (:1241). The sim
    pushes at the start, Harbinger at the next roll, which is the same order for the next decision.
  - `Data.h:142` `g_mixPartial` and `sim.cpp:986` `--mix-partial`: retire. Add `--mix-retro` (the old
    full-window retrospective rule, for comparison runs only) and put it in the `#meta` options string
    (`sim.cpp:335`).
  - The window constant comes from the same place the DLL takes it (`kAttackMixWindow`). The sim compiles
    native code already (`RealClasses.cpp`). If `AttackMix.cpp` is not in the sim build, move the constant to
    a header both include (`classes/ClassTable.h` beside `powerShareMax`, one named table).
  - Baselines: the class metrics move (powCount%, pow/min). Rewrite the affected `baseline_*_builtin.txt`
    the way `feat/sim-batch-t2` did, with a key-by-key proof that only mix-driven keys moved
    (`--mix-retro` reproduces the old keys exactly).
  - Docs: `Docs/research/2026-11/iaus-sim-v2.md` T2 section (C8 row) and the MAP sim paragraph (:9828).

### 3.5 Self-test `mix.window_bound` (MFO DEV, `selftest/TestsT2.cpp`)

- Pre: Harbinger ch.18 live (ABI >= 34) and the class add-on active.
- Fixtures: class snapshot + `ApplyClass` Knight (ceiling 0.25), a one-hand melee weapon lent, a spawned foe,
  temp row `foe_any -> attack`.
- Step: every tick read Harbinger's state for him (the `GetAttackMixState` call `AttackMix.cpp` already makes
  for its log, :211). Track `windowFill`, `windowPower`, `floorStood`, `rankStood`.
  - FAIL: at a read with `windowFill == W`, `windowPower > powerBud`, and neither `floorStood` nor `rankStood`
    rose since the previous read.
  - PASS: at least W + 4 recorded starts with no violation.
  - INFO: a violation explained by a stood count (the floor rule let the engine's weights stand).
  - Retry: the fight ended before W starts.
- Timeout 120 s, `onTimeout` = Retry. Peace: no (a spawn run).

### 3.6 Acceptance (item 3)

1. `tools/attack_mix` host test green. The same vectors pass in the sim check. md5 of the two
   `AttackMixRule.h` equal.
2. Sim class report (`--world v4 --fights 8 --seed 1 --class-oracle 0 --rating 0`, the diagnosis run): knight
   powCount% <= 25, merc <= 15, great knight <= 20 at W = 20. `--mix-retro` reproduces the diagnosis numbers.
3. Deck: `mix.window_bound` PASS. APMF.log `[ch.18] ... active deny now Power` lines from the first fight
   after a load, not only after 8 starts.
4. An old Harbinger with the new MFO: one `unknown flag bits masked off` warning per handle and the old
   behaviour (manual check of the log only, no deploy needed: read the code path).

## 4. Conflicts

- **Harbinger `feat/summon-count-s2`** (plan only, 2026-12-13): appends ABI **v51** to `APMF_API.h` (cast
  flag bits 19-21, `kCastSeat_ApplyCount`). H3 adds one `AttackMixFlags` bit and no bump. The two header edits
  are in different blocks. Whichever lands second rebases and re-mirrors MFO's copy (md5 on both).
- Harbinger other unmerged branches (`proof/commonlib-0b904231`, `feat/apmf-unequip-observe`,
  `split/apmf-travel`) are old and touch none of the H files' regions that matter. Confirm with
  `git diff --stat` at code time.
- **MFO `feat/s5-f`** (2026-12-15) touches `tools/iaus_sim/sim.cpp` (and Env.h, ModeSet.h, Oracle.h), not
  `World.h` or `Data.h`. `sim.cpp` flag parsing will conflict textually. Land M3 after s5-f or rebase.
- `plan/sim-batch-t2`, `docs/*` plans: docs only. `fix/mfo-bound-bows` (2026-11-09): stale and superseded
  (its premise, "the engine builds no BoundItem caster for bows", is refuted by 1215a's BUILT line). Do not
  revive.

## 5. Execution: two coders, one pass each

**Harbinger coder (Opus, tier A), one branch `fix/bound-product-charge-mix` off origin/main:**
H1 (1.3: reader, ControlMap copy-out reader, four call sites, grant, host test), H2 (2.3-2.4: predicate,
thunk hold, shape table, INI, host test), H3 (3.3: rule header, bit, seat, host test). Docs: CHANGELOG,
`Docs/STATUS.md`, `Docs/DENY-COMPLETENESS-AUDIT.md` rows (1.3, 2.3), `Docs/CHANNEL-MAP.md`, the ActionGate
header amendment, MAP.md entries for EquipGate / HandBlock / EquipSink / EquipAuthority / ActionGate /
CastSeats / AttackSelect, `INTEGRATION.md` ("a ch.8b claim's product is the client's own declared item"; "the
charge guard"). Version: project 0.20.5 -> **0.21.0** (`native/CMakeLists.txt:7`, behaviour change on three
facets). CI green on its own SHA (Harbinger compile is CI-only).

**MFO coder (Opus; M3 is sim = Opus codes per the 11-24 ruling), branch `fix/bound-product-mix` off
origin/main, AFTER the Harbinger branch has its CI-green SHA:** mirror `APMF_API.h` byte for byte (md5),
M1 (1.4), M2 + M3 (3.4), the two new tests (2.9, 3.5) and a code-retest marker for `bound_bow.fires`,
`bound_bow.held_hand` (their 1215a FAILs were product defects: `Runner.cpp`'s `ApplyCodeRetest*` pattern, new
marker `_retest.1215bb`). Docs: MAP.md entries named above, `Docs/SELFTEST.md` (two rows), the sim doc.
Local MSVC build green on the final SHA, CI green.

**Deploy:** paired (Harbinger DLL + MFO DEV DLL together), one boot + load. Tests that run themselves:
`bound_bow.fires`, `bound_bow.held_hand`, `bound_bow.charge_guard`, `mix.window_bound`, plus the
`b1a.weapon_stays_right` regression.

**Reviews:** Opus tier 3 on each branch (H1 is equip-seat behaviour, H2 a combat-thread deny, the header is
byte-shared). Reviewer questions to answer: (1) can any non-product equip reach the admission (path test,
same-client test, blacked)? (2) is the grant's "held" read safe on every thread the 0x0F seat runs on? (3) does
the charge guard pair every leaf it denies? (4) the window rule's vectors against the formula, both repos.

## 6. Generalization (Radiant AI for all NPCs)

- H1, H2 and H3 are actor-generic and client-generic. Nothing reads "is a follower".
- The same-client restriction in H1 is the general arbitration rule. A cross-client conflict is ranked like
  every other equip.
- M1 is MFO's equip-authority layer (followers only), a client detail.
- IAUS has no bound-weapon family (2.6). The all-NPC version needs one.
- The sim's per-fight cold window is a lab artifact. It is documented, and the prospective rule keeps it
  harmless.

## 7. Open questions for marth

**Q1. Equip row against his own conjured weapon.** With the fix, Adelinda's pattern shows: an `equip_melee`
row ranked above a `cast Bound Bow` row fires every ~2 s while the bow is in hand (MFO.log 1215a :1473-1650),
re-declaring a dagger that rule 1b then drops (the bow wins, nothing moves, just log churn).
- (A) **Recommended:** while a bound weapon from his OWN gambit cast is live, an equip row of the other
  category is satisfied-transparent. He conjured it on purpose, and putting it away destroys it.
- (B) FFXII order: the higher equip row wins, the bow is put away (destroyed) on the next lap.
- (C) Leave as is (churn only).

**Q2. Charge-guard scope.**
- (A) **Recommended now:** bound-weapon and both-hands spells only (the default above). Widen after the next
  field run counts attack-attributed interrupts on other shapes (INTERRUPT-ATTRIB already logs them).
- (B) Every fire-and-forget charge (a real caster never cancels his own spell by swinging, whatever the spell).
- (C) Also concentration channels (stops all melee while he channels, much bigger behaviour change).

**Q3. ch.18 window size.**
- (A) **Recommended:** W = 20. Every class cap is exact (15 / 20 / 25 / 40 %).
- (B) W = 8 (today's default). Caps quantize down: Merc and Great Knight both become 1 in 8 (12.5 %).
- (C) Let the next sim tuning round pick W per class (a `ClassDef` column).

## HANDOFF

See `_agentlogs/mfo/plan-bound-bow.md`. Nothing coded, nothing merged. Remaining: marth's Q1-Q3 (the plan's
defaults stand without them: Q1 is out of the coders' scope unless answered A or B, Q2 = A, Q3 = A), then the
two coders in order (Harbinger, then MFO), reviews, the paired deploy.
