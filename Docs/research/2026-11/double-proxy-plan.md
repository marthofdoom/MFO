# Double proxy plan: an animated road for every spell that still has none

Fable 5.2, 2026-11-29. PLANNING ONLY, no code. Branch `docs/double-proxy-plan`. Read against MFO origin/main `0bd3fee1`
and Harbinger origin/main `e2fcfe0` (ABI 48, 49 is reserved for the placed plan's point seat H1).
marth 11-17: "the spell with no animated road is double proxied into a spell with one, but the same effect".
marth 11-23: "Once we pass this stage I would prioritize the double proxy we discussed".
Rulings held: every cast is animated, never pick a mechanism that makes animation impossible, composition not
substitution, deny-completeness, gate the source not the output, fix in Harbinger not MFO, no list-specific data.

Tags. DISASM = read in the 1.6.1170 unpacked binary for this plan today. CITED = disassembly recorded earlier in
Harbinger `MAP.md` / `Docs/STATUS.md` / `Docs/VERIFIED-ADDRESSES.md`, not re-read today. CODE = read in source.
FIELD = seen in a deck log (it RUNS). UNPROVEN = follows from the above, nobody has watched it run (principle 5).
All addresses are AE 1.6.1170 RVAs unless a line says otherwise.

## 0. The answer in one page

The "same row trap" (MFO `3dc099df`) is true only from MFO's side. The engine picks a spell's caster type per
EFFECT, from the key (archetype, actor value, hostile, self). A copy that shares the effects gets the same key. But
Harbinger already owns the function that computes that key (seat 0, the classify visitor), and it already hands a
row of its own choice to the engine for one case (`ServeRowless`: a claimed spell with no row at all is served the
Script row, FIELD). So the rule that breaks the trap is not a new engine seat. It is one more branch in a seat that
runs today.

The double proxy is therefore two layers on one pool form:

1. **Spell proxy (exists).** A Harbinger pool form that shares the source spell's `Effect*` by pointer, taught to the
   claimant for the life of the claim. Today it exists only to flip delivery (Self to TargetActor, or back).
2. **Animation proxy (new).** The same kind of pool form, minted for a claim that asks for it, with two properties
   the source lacks. (a) CARRIER ROW: seat 0 classifies this form, and only this form, on the Script row, the one
   caster type with no archetype logic of its own. (b) CARRIER SHAPE (second slice): the copy's spell type and equip
   slot are ones the combat inventory accepts, so a power or a both-hands ritual gets an item at all.

The hand still casts the copy with the engine's own cast, so the effects, magnitude, cost, perks, crime and
attribution are the engine's. The animation is the one the copy's delivery and casting type select, which is the
source's own animation for (a) and a one-hand animation for a ritual or power under (b).

What this plan does NOT cover with a row: a follower with no combat controller (retreat self heal, the party gap).
A row is no help when there is no combat AI to read it. Section 6 gives that its own road (the substrate) and one
research option (a package carrier).

Recommendation: build the carrier row in Harbinger as ABI 50 (one cast flag, one coverage bit, no new engine
address expected), adopt it in MFO for the shapes in section 1 that are named there, run the three passive probes
of section 8 first in one deck session, and keep the per-row admissions (Ward, Bound Item, the v46 hostile rows)
as the first choice wherever the native row works. Carrier is the road for a NAMED reason, never the default.

## 1. Census: what has no animated road today, and why

### 1.1 Field (what the logs say now)

Since the hold rules of the anim-residue plan landed, a cast without a road is mostly HELD or DROPPED, not cast on
the direct road. So the census reads four line shapes, not one.

| Line | 1119-jesper | 1123 | anim-1124c | strict-1125 |
|---|---|---|---|---|
| `UNANIMATED road` Mystic Wind (ambiguous row) | 7 | 8 | 0 | 0 |
| `UNANIMATED road` heal, no combat controller | 4 | 4 | 0 | 1 |
| `NEVER FIRED this fight` Lesser Ward | n/a | n/a | 2 | 3 |
| `NEVER FIRED this fight` Conjure Flame Atronach | n/a | n/a | 0 (155 claims churned, an MFO fault since fixed) | 4 |
| `[cast-hold]` party gap (Ward, Oakflesh, Mystic Wind) | n/a | n/a | 3 | 5 |
| `[spellbook] ... unanimated road only` / `blocked for now` | n/a | n/a | 4 spells | 3 spells |

Engine verdicts from Harbinger's `[t2a row verdict]` probe (strict-1125, the engine's own item `0x0F` answer for a
claim's driven form on a row without an admission): Lesser Ward on the Ward item NO 753 of 753. Conjure Flame Atronach
on the Summon item mixed (running tally YES 480 / NO 457 at its last line). Oakflesh on the Armor item mixed (both
answers seen, few samples).

Which caster types has a claim ever been answered on, over every `_evidence/*/APMF.log*` (the `FIRST claim answer`
lines, counted per log): Restore 27, Light 20, Offensive 19, Armor 18, Script 7, Cloak 6, Summon 1. Never: Ward,
Invisibility, Bound Item, Stagger, Disarm, TargetEffect, Paralyze. So seven of fourteen seated types are still
UNPROVEN as running, and the Script row, the carrier this plan leans on, is FIELD proven to answer seats `0x06`,
`0x07`, `0x0A` and `0x0D`.

### 1.2 Lists (what the records say)

Record-level key census of every TAUGHT fire-and-forget or concentration spell (a tome exists), from the
extractor's list files (`_tuning/placed-l1m1/cache2/{Vanilla,Tuxborn,LoreRim}.json`), keyed with Harbinger's own
23-row table (`core/CastClassify.cpp:358` `kExpectedRows`, the aliases for archetypes 4 / 5 / 32 / 34).
Limits, so a count is not mistaken for engine truth: primary actor value only, self = the spell's delivery (no seat
0 flip), no score model (a mixed spell is listed, not resolved), spell type and equip slot are NOT in the extract.

| | Vanilla | Tuxborn | LoreRim |
|---|---|---|---|
| Taught FF / Conc spells | 110 | 1242 | 1065 |
| Every effect keys one seated row | 68 | 634 | 335 |
| Keys the Script row natively (alone or with rowless effects) | 3 | 214 | 219 |
| ROWLESS (no effect keys a row with a creator) | 30 | 158 | 158 |
| MIXED (effects key two or more different rows) | 9 | 236 | 353 |
| Self delivery with a hostile effect (blasts, circles) | 6 | 50 | 57 |
| Self delivery, concentration | 9 | 45 | 36 |
| of those, rowless or Script | 4 | 23 | 16 |
| Target Location (summons included) | 20 | 374 | 263 |
| Touches the Ward row | 3 | 5 | 6 |
| Touches Summon / Bound Item / Armor / Cloak | 14 / 4 / 8 / 5 | 311 / 34 / 68 / 44 | 224 / 25 / 30 / 44 |

Most MIXED spells are Offensive + Script on an aimed hostile spell (Tuxborn 142, LoreRim 150 plus 28 with Paralyze).
Those fire today through the Offensive seat (FIELD). The mixed shapes that matter here are the beneficial ones:
Armor / Ward (every ward), Armor / Script, Armor / Cloak, Restore / Script (Mystic Wind's class), Armor / Restore.

### 1.3 The residue, per shape

| # | Shape | Why there is no animated road | Evidence | Road |
|---|---|---|---|---|
| S1 | Rowless spell, any delivery but Location (Muffle, Calm, Fear, Detect Life, Waterbreathing) | none missing: `ServeRowless` serves the Script row | FIELD (Longstride, Detect Life served and cast, 1119) | exists. It is the template for everything below |
| S2 | Seated row, the row's ITEM gate (`0x0F`) says NO for the claim's situation | Each row's item has its own equip test. Ward: Magicka share, target is a threat (`0x856200`), a duration ladder (CITED, `0x8334D0` to `0x81ECC0`). Summon `0x8318F0` to `0x8201F0`, Bound Item `0x82C760` to `0x821710` have their own | FIELD: Ward NO 753 / 753, 25 ward claims and 0 casts in all evidence | per-row admission (`core/RowEquipLogic.h`, built for Ward and Bound Item in `e2fcfe0`, NOT field run). Carrier row is the fallback when a row keeps refusing after admission |
| S3 | Mixed-row beneficial spell whose best row is one that refuses or re-casts (Mystic Wind: Script + Restore) | KEEP-BEST picks one row by score, MFO cannot read the score | FIELD 15 lines. Fire-once (ABI 47) claims it now, fire UNPROVEN (`anim.fire_once` ended at seat `0x06` YES, fight over) | fire-once first. Carrier row makes the row certain |
| S4 | Self delivery, hostile area, fire-and-forget (Frost Nova, Fire Storm, Harmony, Mass Paralysis) | Key (x, self=1, hostile=1) exists in no row. Fully rowless ones are served Script row 9. MFO's mirror reads an `Unknown` row for a self-keyed Paralyze rider and answers `DirectNoSeat`, so the spell is dropped from the book | M4 built, 0 fires ever watched (MFO-B872 1). Lists: 6 / 50 / 57 | carrier row (certain row, no mirror guess) |
| S5 | Self delivery, concentration, non-heal (Blur, Clairvoyance, Telekinesis, circles held) | Blur was never classified at all in field 1119 while Longstride was. CITED cause candidates: the add-item tests that run BEFORE classification (`0x811CC0`, SPEL case `0x812156`): spell type, equip slot, minimum skill | FIELD 1 spell, cause open. Lists 9 / 45 / 36 | probe P1 names the test. Then carrier row, plus carrier shape if the test is type or slot |
| S6 | Both-hands ritual (Fire Storm, thralls, master spells) | The pool copy does not copy the equip slot (CODE, `CastProxy` keeps EitherHand), the original is BothHands. No both-hands cast under a claim was ever seen (S9 / C3) | 0 field casts. Count unknown, the extract has no equip slot | carrier shape (one-hand copy), decision D2 |
| S7 | Powers and lesser powers (spell type not Spell) | CITED: add-item test 1 admits only spell type Spell or Poison (vfunc `0x53`), so a power never gets a combat item | not exercised. Count unknown, the extract has no spell type | carrier shape, decision D3 |
| S8 | No combat controller: retreat self heal, party-gap heal, the out-of-combat residues | No combat AI exists to cast. Rows are irrelevant | FIELD: 3 retreat heals 11-17, party-gap heals 4 / 4 / 1 | section 6: substrate, not a row |
| S9 | Target Location non-summon (runes, bursts), aimed Light (Magelight) | No point reaches an NPC cast. A copy that shares the effects hits the same effect-delivery gate (placed plan 2.1) | dropped before the cast | placed plan H1 / H2. NOT this plan |
| S10 | Summon claimed, selected, then interrupted | Not a row fault: fails after selection (Harbinger STATUS, "Summon interrupt") | FIELD 4 NEVER FIRED | its own diagnosis, already specified there. NOT this plan |

## 2. Mechanism

### 2.1 How the engine picks the caster type (the row)

- CITED. Add-item `0x811CC0`, SPEL case `0x812156`, runs three tests before any classification: spell type is Spell
  or Poison (vfunc `0x53`), the equip slot is one the inventory carries (`0x810340`), and
  `CombatMagicItemSkillChecker` (vtable `0x18D5138`, slot 1 `0x81DE80`). A failure means NO item. Harbinger's skill
  gate (ABI 46) already answers the third.
- CITED. The classify visitor `CombatMagicItemData` slot 1 (`0x81D830`, id 45321) runs once per effect. Key =
  `archetype<<16 | avByte<<8 | hostile<<1 | self`. `self` is the resolver byte `+0x4c`, set by the constructor from
  `GetDelivery() == kSelf`. The 23-row table is at `0x20163B0`, the lookup map is built by `0x81DCA0`, and
  `KeepBestRow` (`0x81DBA0`, FIELD address from the install line) keeps a row only on a strictly higher score.
- CODE + FIELD. Harbinger's seat 0 (`core/CastClassify.cpp` `ClassifyThunk :705`) already does four things in that
  visitor for a live claim's driven form: forces `self` for a non-hostile spell (`:760` to `:800`), serves the
  Restore row to an unclassed heal, serves the Script row to a rowless spell (`ServeRowless :424`, rows
  `0x20167D0` beneficial / `0x2016560` hostile), and classifies only the main effect on a zero tie (`ZeroTieMain
  :668`, which answers the visitor's own continue value 1 for the skipped effects).
- So the row is chosen in a function Harbinger already interposes, per (actor, form). That is the lever.

### 2.2 Why the Script row is the carrier

- CITED. Script's creator builds a bare `CombatMagicCasterScript` (0x20 bytes). Its slots read nothing
  archetype-specific.
- DISASM. Script caster `0x06` CheckStartCast (`0x823010`): `0x81E500(this, controller)` and then NOT
  `0x81E6C0(this, controller)` (the shared "already applied on the target" walk). Nothing else. Harbinger answers
  this seat from the claim anyway (FIELD on Script).
- DISASM. Script ITEM `0x0F` CheckShouldEquip (`0x827C30`): `0x8199A0` (returns 1) and then `0x822E50(controller,
  item)`, which is, in order: (1) `0x559490(controller)` true ends it with NO (CITED as the fleeing test of every
  row), (2) a blackboard timer under the static key `0x1431AB780` must have run out (now minus the stamp greater
  than the stored delay), (3) the target is the ATTACKER when the item's spell answers 0 (Self) on its vfunc at
  `+0x2B8`, else the controller's COMBAT TARGET, (4) `0x81E170` (CITED: can afford), (5) NOT `0x81E400(target,
  spell)` (CITED: an active effect whose spell is this item), (6) `0x81E290(controller, target, item)` (CITED: the
  effect applies to that target). No threat test, no health or actor-value percent, no distance, no per-archetype
  rule. It is the mildest item gate of the fifteen types read so far.
- DISASM. Script item GetCategory (`0x827B50`): category 0 when `item+0x38` (tactical duration) is under the
  constant at `0x141FFF6A8` (CITED as 30.0), else category 4. So a short carrier competes in the offensive list and
  a long one in list 4. FIELD: that is why Requiem's Candlelight sat in the wrong list on 10-28.
- The same timer key is loaded by the function right after the Script caster's `0x06` (`0x823080`, DISASM, key
  `0x1431AB780`). CITED: the Script caster's `0x0C` "sets a blackboard timer from the effect's own aiDelayTimer".
  Whether `0x823080` is that slot was not checked against the vtable today. It is one timer per actor, shared by
  every Script item he has. Consequence in 2.6 and in the deny section.

### 2.3 How the cast animation is chosen

- FIELD. Under claims the hands emitted `MLh_SpellFire_Event` 1393 and `MRh_SpellFire_Event` 560 times, with the
  graph tags `PreAimedOut` 314, `PreAimedConcentrationOut` 38, `PreSelfConOut` 37, `PreWardLoopOut` 38,
  `PreChargeOut` 574. The graph distinguishes aimed, aimed concentration, self concentration and ward.
- DISASM (string table only). The executable holds the fire handlers' names (`MLh_SpellFire_Event` `0x1789A38`,
  `MRh_SpellFire_Event` `0x1789A50`, `Voice_SpellFire_Event` `0x1789A68`) and NO literal for any cast START event.
  So the start animation is not picked by engine code from the caster type. It comes from data (the action and idle
  records that test the hand's equipped spell).
- UNPROVEN, probe P2. Exactly which spell fields the start animation reads. The working model is: hand slot,
  delivery, casting type, and the ward keyword. The caster ROW is not among them.
- What follows if P2 confirms it: a carrier ROW changes nothing visible, because the copy keeps the source's
  delivery and casting type. A carrier SHAPE changes the animation on purpose: an EitherHand copy of a ritual plays
  the one-hand cast for its delivery.

### 2.4 How the copy's effects are applied (same effect)

- CODE. `castproxy::Configure` copies the source's `data` block and pushes the source's `Effect*` pointers into the
  copy. The hand casts the copy through the engine's own `CastSpell`. No Harbinger cast call exists (INVARIANTS #0).
- FIELD. The delivery-flip copy has healed allies for months, and the self-flip copy logs `LANDED on the caster`.
- So magnitude, duration, area, conditions and the costliest effect are read from the very same effect objects.

### 2.5 Attribution

| What | Carried how | Tag | Open point |
|---|---|---|---|
| Magnitude, duration, area, effect conditions | shared `Effect*` | CODE, FIELD for heals | none |
| Magicka cost, half-cost perk, charge time, auto-calc flag | `data` copied (`castingPerk`, `chargeTime`, flags are in it) | CODE | MFO's cost parity keys on the spell form. It must map the copy to its source with `GetCastProxy(handle)` (`APMF_API.h:1968`). Brief check |
| School and skill used | the costliest effect, shared | CODE | none |
| Perk entry points on magnitude / cost / duration | conditions on effect keywords are shared. Keywords on the SPELL form are not copied (APMF-B206) | CODE | close B206 in the carrier package (copy the keyword list as an owned array, cleared in `ResetAll` like `effects`) |
| Skill XP | followers earn none from the engine. MFO progression reads its own events | CODE | same map as cost parity |
| Crime, aggression, hit attribution | the caster is the actor and the cast is the engine's, so alarms and hit events name him | FIELD for flip copies | the hit event's SOURCE form is the copy's 0xFF id. MFO readers that compare a spell id must map it |
| "Already applied" bound | the active effect's spell is the copy. Harbinger's bound and the fire-once ledger read the copy | CODE | a copy re-minted with a new id forgets an effect the old id left. Use fire-once for instant spells and the source-effect walk (`EffectAlreadyOn`) by MGEF for lasting ones |
| Scripts that test the source spell (`HasSpell`, `Dispel` by spell, toggles) | not carried | UNPROVEN | failure mode F6 |
| Name and inventory art | `fullName`, `menuDispObject` copied | CODE | none |
| Save | INVARIANTS #19: `PreSaveSweep`, `RepairAfterLoad` | CODE, FIELD since 11-15 | every new pool kind is covered by the same sweep because it is the same pool. Review must confirm |

### 2.6 The options, and the recommendation

| | Option | What it is | For | Against |
|---|---|---|---|---|
| A | **Carrier row at seat 0** (recommended) | A claim flag. Harbinger mints a same-delivery pool copy and classifies that form on the Script row only | No new engine address. Composes two shipped branches (`ServeRowless`, `ZeroTieMain`). The Script row is FIELD proven under claims. Scope is one 0xFF form that exists only while the claim lives | The Script timer is shared with his own Script spells. Category by tactical duration needs the lift to hold in list 0 and list 4 |
| B | Carrier EFFECT | The copy's effect list gets one extra do-nothing effect (a Script MGEF shipped in `APMF.esl`) whose score wins KEEP-BEST | No classify branch | Adds an effect to every cast (an active effect on the target, a second MGEF delivery to keep equal to the spell's on four deliveries and two casting types, hostile and beneficial variants), needs the ESL in every install, and still needs the item admission. It changes the spell, which marth's "same effect" forbids in spirit |
| C | Delivery flip everywhere | Reuse today's flip to move a spell to a row that works | Exists | The row key reads `self`, not the full delivery, so a flip reaches only self or not-self. A flipped area spell centres on the target, not the caster (MFO-B 11-17 round 2). It changes the spell |
| D | Per-row admissions only | Keep adding `RowEquipLogic` pairs and seat rows | Native row logic keeps its floors (ward Magicka floor) | One tier-A round per row, and S4 / S5 / S6 / S7 have no row to admit |
| E | Package carrier | A `UseMagic` package procedure casts the spell with no combat AI | The only candidate with no combat state at all (S8) | Nothing read yet. A package is closer to substitution. Research only, section 6 |

Recommendation: A for rows, with D kept as the first choice where a native row works, and B, C rejected. E is a
research probe for S8 only.

### 2.7 The carrier row rule, exactly

Declare, then enforce. The client declares the wish with a cast flag. Harbinger does the rest.

1. `ControlMap::ApplyRequest` (writer thread): a claim with `kCastFlag_CarrierRow` takes a pool form of a new kind
   (`Flip::kNone`, a same-delivery copy), unless the claim already takes a flip copy, in which case that copy is
   marked carrier. The kind is part of the pool key (owner, source, hand, flip), so a carrier copy and a plain copy
   of one spell never share a form. A claim that cannot get a form keeps an invalid target handle, as an overflow
   does today, so no seat drives the original.
2. Seat 0 (`ClassifyThunk`): for a form that is a live carrier copy of the deliberating actor and whose claim
   outranks the seat's source (the Harbinger 1b test, unchanged), no effect is chained to the engine's keying. The
   FIRST effect is handed to `KeepBestRow` with the Script row (row 9 when any effect of the spell is hostile, else
   row 22) and every effect answers the visitor's continue value 1. The score is whatever the engine computes for
   the Script row from that effect's `aiScore`, the explained-zero lift already covers a zero.
3. `EquipGate` (`0x0F`): the two Script item vtables (`MagicScript 0x18CBF80`, `StaffScript 0x18CBD80`, both
   VerifiedAddresses rows today) join the row-admission list with their own pair in `RowEquipLogic::Decide`: the
   engine's NO becomes YES for a carrier copy on its claim's hand, EXCEPT fleeing, already applied (on the claim's
   target, by `EffectAlreadyOn`), or cannot afford. That overrides the shared Script timer and the "applies to the
   combat target" test, which read the FOE for a non-Self copy and are the policy the claim replaces.
4. Seats `0x06`, `0x07`, `0x0A`, `0x0D` on the Script caster are unchanged. Fire-once composes as today.
5. Capability: `kCastSeat_CarrierRow` in `APMF_ServeInfo::castSeats`, set only when the rowless self-check
   (`KeepBestRow`, all 23 live rows equal `kExpectedRows`) passed AND both Script item hooks are in.
6. NOT allowed with the flag, refused at the call by name: a heal claim through the heal entry (Restore's stop
   percent logic is the heal road's), a placement spell (`IsPlacementSpell`: Summon and Reanimate keep their native
   rows and native placement), `kCastFlag_CorpseTarget`, a deny-only claim.

Extension point for MAP: "to change which row carries, edit `CarrierRowFor` in `core/CarrierLogic.h`. To admit a
carrier past one more engine reason, edit the Script pair in `core/RowEquipLogic.h`".

### 2.8 The carrier shape rule (second slice, only if P1 / P3 say so)

A second flag, `kCastFlag_CarrierShape`. The copy's `data.spellType` is written Spell and its equip slot stays the
factory's EitherHand (today's behaviour, now a declared one). Nothing else differs. It makes a power (S7) and a
ritual (S6) pass add-item tests 1 and 2. It is its own flag because it changes what the player SEES (a one-hand
cast) and what the engine tracks (a greater power's once-a-day rule is tracked on the power's own form, UNPROVEN
where), so a client must ask for it by name.

## 3. Deny completeness

For each facet the carrier switches on, the deny, and the holes found.

| Facet switched on | Complete deny | Hole |
|---|---|---|
| A new castable form on the actor | The form is taught only while a claim holds a ref (`Acquire` / `Unref`). `0x0F` already denies any spell item that is not the winning claim's driven form on that hand. NEW, required: a carrier form's item is refused whenever no live claim drives it on this hand, with the `dirty` write, the SKILL-GATE DENY pattern (`EquipGate.cpp` block 2) | none known. Review must walk the one-hop gap between claim end and the posted `Unref` |
| The source spell's own item while its copy is driven | existing N4 exactness: the original's item is denied while its copy is driven | none |
| The row override | scoped to (actor, pool form of carrier kind, live claim, claim outranks). Never to a form by flag alone, never to the original | none by construction: no claim, no form |
| The Script delay timer | NOT denied. A carrier cast writes the actor's one Script timer (the Script caster's own slot, 2.2), so his NATIVE Script spells wait that long, and his native Script casts delay nothing of ours (admission overrides it) | HOLE H1, small and bounded by the cast effect's own `aiDelayTimer`. Probe P1 measures it. If it matters, the fix is to seat that Script caster slot for carrier forms (chain, then restore the timer value), a compose step, sized inside the package as optional |
| List placement (category 0 or 4) | the hand claim and the score lift already put the claim's item first in its list. Other spell items on that hand are denied by the hand claim | UNPROVEN in list 4 (never exercised). Probe P1 |
| A hostile copy on the Script hostile row, target = the claimant (S4) | `0x0A` answers the claimant, the Self branch of FindTargets lands on `desiredTarget` when it is an actor (CITED, all three builds) | UNPROVEN whether a self blast then also applies its hostile effect to the caster. The native cast has the same shape. MFO-B872 1 is the field look |
| Bystanders and line of fire (ch.25) | the guard reads the cast's own effects, which are shared, and ABI 40 made "offense" mean hostile for every cast | review check: `castguard::HoldStartCast` must not key on the caster TYPE being Offensive. If it does, a hostile carrier on the Script caster is unguarded. STOP item for the author |
| Crime | unchanged: same effects, same caster, the client owns the consequences | none new |
| Save | INVARIANTS #19 covers every pool form | review confirms the new kind is inside `SweepActors` and `RepairAfterLoad`'s `TypeFits` |

## 4. Failure modes

- F1. The carrier is selected, charged, never fires. MFO's never-fired bound releases it and holds the rule off (no
  direct fallback, principle 7). The `[buff] ... NEVER FIRED` line must name `carrier` so the census can count it.
- F2. Pool pressure. Every carrier claim holds a slot (cap 64). A party of mages with carrier claims on both hands
  is still far under it, but the overflow line must name the kind.
- F3. `KeepBestRow` or a table row fails its install self-check on some runtime. Then `kCastSeat_CarrierRow` is not
  reported and MFO holds or drops the spell as it does today. Refusing is the only reaction (seat verify or refuse).
- F4. The engine re-keys the item mid-claim (inventory rebuild) while the hand is charging. Same exposure as every
  flip copy today, no new one.
- F5. A carrier copy of a concentration spell. `0x07` stops from the claim. The Script timer is written at each
  start. Field step 3 below watches a 10 s hold.
- F6. Spells whose scripts test the SOURCE form on the caster (toggle spells that dispel themselves by spell id). The
  copy's effect would not be found. Mitigation: MFO does not ask for a carrier when the source has a Script effect
  AND a native row would serve it. Otherwise it is a known limit, logged once per spell.
- F7. 1.5.97 and 1.7.104. No new address is expected: the visitor, `KeepBestRow`, the table check and both Script
  item vtables are verified rows on all three builds today. If the author needs any new id, that is a STOP and a
  re-size. Each runtime keeps its own verified offsets (principle 11).
- F8. A wrong-looking animation under carrier shape (a master ritual cast with one hand). That is a design choice,
  decision D2, not a defect to mask.

## 5. ABI and MFO adoption

### 5.1 ABI (Harbinger, mirrored byte for byte in MFO's `APMF_API.h`, append only)

49 stays reserved for the placed plan's H1. The coordinator assigns final numbers at brief time. Proposed:

- **ABI 50, carrier row.** `kCastFlag_CarrierRow = 1u << 18` (the next free cast flag after FireOnce, bit 17).
  `kCastSeat_CarrierRow = 1u << 19` in `CastSeatCoverage` (the next free bit after FireOnce, bit 18). No new slot,
  no struct change, the interface object stays as it is and `abiVersion` reports 50. An older Harbinger refuses an
  unknown cast flag at the call (the FireOnce precedent, to be confirmed by the author in `ControlMap::EnqueueRequest`).
- **ABI 51, carrier shape** (only if D2 / D3 say build it). `kCastFlag_CarrierShape = 1u << 19`,
  `kCastSeat_CarrierShape = 1u << 20`.
- **ABI 52, reserved** for the no-controller road of section 6 if it needs a bit.

### 5.2 MFO adoption (tier B, one reader)

- `cast/SeatRows.h` gains the one reader `CarrierServed(abi, castSeats)` beside `FireOnceServed`. `apmf/Bridge.cpp
  :334` sets the flag the way it sets FireOnce. `apmf/CastClaims.cpp` refuses the pair carrier + heal entry.
- `cast/BuffRoad.cpp`: `BuffRowServed :359`, `FireOnceServes :428` and `BuffAmbiguousRowWhy :448` are where a
  spell is refused for its row today. With the capability present, a row answer of `Unknown`, an ambiguous row with
  an unbounded candidate, or a self blast whose rows include an unseated one becomes "Claim, carrier" in place of
  `DirectNoSeat` / `DirectNoRow`. A native single seated row is NOT touched (native first).
- One table decides who asks for a carrier: `CarrierTuning` in `cast/SeatRows.h`, rows = (reason, on / off):
  unknown row, ambiguous row, self blast, never fired on the native row this fight (S2 fallback), power (shape),
  ritual (shape). "To send another shape through the carrier, add a row."
- `iaus/Prune.h :186` (`Drop::Unanimated`) and the Teach page read the same road chooser, so a spell the carrier
  serves returns to the book with no second rule.
- Readers that compare a spell id against a cast or hit event (cost parity, heal observation, progression, the
  never-fired bound) resolve a 0xFF id through `GetCastProxy`. The brief must list each reader it touched.
- Add-ons own their code: nothing class-specific goes in. The carrier is a cast road.

## 6. The no-controller shapes (S8)

A row cannot help a follower with no combat AI. Three roads, in order of proof:

1. **Party gap** (he has not joined the fight): the anim-residue plan's H-B (a party-tolerant substrate pair) and
   A3. Not built at `e2fcfe0`. It stays that plan's package, nothing new here.
2. **Retreat self heal**: the substrate again, with two written exceptions: one self claim may open a substrate
   under the ch.22 re-entry deny, and the player-in-combat refusal is waived for a holder who is retreating
   (MFO-B, 11-17 round 2). The deny-complete set of the substrate is unchanged, the triggers that turn it real
   stay. Package H-C3 below. This is principle 1: combat as a substrate, with a portal for one facet.
3. **Package carrier** (research only, probe P4): the engine's `UseMagic` package procedure makes an NPC cast with
   animation and no combat. Harbinger already offers a templated package for travel (ch.19) and the retreat itself
   runs on one. If a cast step can ride that same package, the retreat heal needs no combat state at all. Nothing
   is read yet: not the procedure's code, not whether it accepts a 0xFF spell, not what it does to the package
   stack. It is listed so it is researched once and written down, not so it is built.

## 7. Packages, in order

Fable plans (this document and one mechanism note per tier-A package), a fresh Opus agent codes, another Opus
reviews. Sizes are author plus review tokens, rough.

| # | Package | Repo | Tier, author | Size | Needs |
|---|---|---|---|---|---|
| P | The three passive probes of section 8 behind `[Probe] bCarrierProbe`, plus one MFO dev gambit step that files the census claims | Harbinger + MFO dev build | B (log lines inside existing thunks, no answer changes). Opus codes, Opus focused review | 250k | nothing |
| F | One deck session with the probes on. Coordinator gathers, Opus concludes | deck | n/a | 80k | P |
| H-C1 | Carrier row: flag, coverage bit, pool kind, seat 0 branch, Script item admission pair, the leftover-item deny, B206 keywords, host tests (`core/CarrierLogic.h`, `tools/carrier`), MAP / INVARIANTS #20 text, three runtimes | Harbinger + mirrored header | A. Opus codes, Opus tier 3 | 700k to 900k | F's answers to P1 |
| M-C1 | Adopt the carrier row: `CarrierServed`, `CarrierTuning`, the three `BuffRoad` refusals, id mapping in the readers, book and Teach page, dev self-tests | MFO | B. Opus codes (brief rule), Opus one pass | 350k | H-C1 |
| L-C1 | Lab parity (section 10) and the extractor fields (spell type, equip slot, the record-level row key) | MFO tools | B, Opus (sim rule) | 200k | M-C1's chooser as a pure function |
| H-C2 | Carrier shape: the second flag, spell type and slot on the copy, the power bookkeeping answer | Harbinger | A. Opus, Opus tier 3 | 400k to 500k | D2 / D3, F's answers to P1 and P3 |
| M-C2 | Adopt carrier shape for rituals and, if ruled, lesser powers | MFO | B. Opus, Opus one pass | 250k | H-C2 |
| H-C3 | Retreat-tolerant substrate (section 6 item 2) | Harbinger | A. Opus, Opus tier 3 | 600k to 800k | D4, anim-residue H-B (same file, land H-B first) |
| M-C3 | Retreat self heal on the substrate road | MFO | B, with a tier 3 look at the scheduler read | 300k | H-C3 |
| C | Census: the A5 table of the anim-residue plan gains a carrier column, then its D2 flip (refuse, never direct) | MFO | B. Flip is C sized | 200k | all above |

Order: P, F, then H-C1, then M-C1, one deck session, then L-C1 and H-C2 in
parallel, M-C2, then H-C3 / M-C3 behind H-B, then C. A tuning round follows M-C1 and M-C2 before any release
(release needs a tuning round), because the book changes.

## 8. Probes to run first (all passive, one session)

`[Probe] bCarrierProbe`, default 0, rate limited, no answer changed, no hotkey.

- **P1, the item's life for a claimed form.** For a claim's driven form, once per (actor, form, stage): which
  add-item test refused it (type, slot, skill) or that an item was built, the row and the category it got, the
  Script item's `0x0F` engine answer with the sub-reason replicated from form data (fleeing, timer left in ms,
  afford, applied, applies), and the timer value before and after a Script fire. Answers S5 (Blur), hole H1, and
  the list-4 question. The v46 `CLAIMED` line and the `bRowVerdict` probe already do half of this.
- **P2, what picks the start animation.** `CastObserve`'s existing tag sink logs the first graph tag after
  `BeginCast` per (form, hand slot, delivery, casting type, caster type). One session with Oakflesh (Armor row),
  Muffle (served Script), Flames, a ward, Detect Life gives the table. If two spells of one shape on different
  caster types show the same tags, 2.3 is proven.
- **P3, hands.** For a both-hands spell under a claim (Fire Storm through M4's road): the slot the item carried,
  which hand items were built, and whether the engine's dual / ritual start was ever asked. Sizes S6 and tells D2
  what "wait for the both-hands road" would cost.
- **P4, package cast (research, no code in the game).** Read the `UseMagic` procedure in the 1.6.1170 binary and
  one vanilla package that uses it. Output is a note in `Docs/research` and the Linux-Native-Tools repo, DISASM
  tagged. No build until a second plan.

The MFO side of the session is the dev gambit: it lends each spell (vanilla forms, plus one spell per shape found
at runtime in the load order), files the claim, and prints one RESULT line per shape. Any follower, any place.

## 9. Dev self-tests (prove it with any follower, anywhere)

Each test lends what it needs, spawns its own foe, restores the follower after, and judges from log lines and
state, never from a specific NPC or cell. A list without a spell of a shape gives SKIP with the reason, not FAIL.

| Test | Does | PASS needs |
|---|---|---|
| `carrier.served` | reads the capability | `kCastSeat_CarrierRow` set, or SKIP naming the Harbinger version |
| `carrier.mixed_buff` | lends Lesser Ward and a mixed Armor / Script buff found at runtime, files carrier claims in his own fight | `[ch.8b seat 0] ... carrier` line, Script caster seat `0x06` YES, a `SpellFire` tag, the effect up on him, zero `UNANIMATED`, zero `NEVER FIRED` |
| `carrier.self_blast` | a Self hostile area spell found at runtime (else the vanilla ritual, then SKIP without carrier shape), foe inside the radius, area census clear | one fire, the foe hit, the caster's health unchanged by his own blast, fire-once spent, no second cast in 30 s |
| `carrier.conc_self` | Detect Life, then a rowless concentration self buff found at runtime, 10 s | held 10 s, stopped by the claim, the Script timer line present |
| `carrier.deny_leftover` | ends the claim mid-fight | within 2 s: the copy is not in his spell list, no Script item for it, no cast of it, `[castproxy]` unref line |
| `carrier.native_first` | Oakflesh (single seated row) | NO carrier flag on the claim, Armor seat answers as today |
| `carrier.attribution` | one carrier cast with cost parity on | Magicka spent equals the source's cost for him within the parity tolerance, the cast is logged under the SOURCE's name and id |
| `carrier.shape_ritual` (after H-C2) | a both-hands spell | one-hand fire, effect applied, the original still BothHands in his list |
| `carrier.save` | save with a carrier claim live, reload | `PreSaveSweep` CLEAN, `tools/esscheck.py` finds no pool form |
| `anim.session` (exists) | whole session | zero unanimated lines, and the new count "carrier never fired" is 0 |

## 10. Sim and lab parity

- The lab's book must equal the game's book. The chooser that decides "carrier serves this" is written as a PURE
  function over record bits (the pattern of `Prune::IsPlacement`), called by native and by `tools/iaus_sim`
  (`Data.h`). No second rule. The lab assumes the capability present, like it assumes Harbinger present.
- The extractor (`tools/list_balance/extract.py`) must export spell type and equip slot, and `book_census.py`
  gains the record-level row key so the table of 1.2 is reproducible and gated by a schema bump (`check_world`
  refuses a stale list).
- Cast time: a carrier copy keeps the source's charge time, so the lab's cast time does not move. Under carrier
  shape a ritual keeps its charge time too. The one-hand ritual frees the other hand in the game, the lab should
  not model a second action in that hand until the field shows the engine uses it.
- The shared Script timer (hole H1) is a pacing term the lab does not have. If P1 shows delays over one decision
  lap, it becomes a labelled placeholder in the lab and a sim search, not a hand value.
- Self blasts are still dropped in the lab (placed plan section 7). They return together with the game's book when
  `carrier.self_blast` passes in the field, in one baseline rewrite explained by name.
- Fable plans the sim rule, a fresh Opus codes it (11-24 ruling).

## 11. Decisions for marth

1. **D1, the mechanism.** A carrier row at seat 0 (recommended), B a carrier effect shipped in the ESL, D per-row
   admissions only. Recommendation: A, with D kept as the first choice where a native row works. A adds no engine
   address and changes nothing about the spell.
2. **D2, rituals (Fire Storm, thralls, master spells).** A: carrier shape, a one-hand cast with the full effect,
   until a real both-hands road exists. B: keep them out of the AI's book until the both-hands road (C3) is built.
   Recommendation: A after probe P3, because your 11-17 wording accepts a different animation with the same effect,
   and B leaves every master spell uncast for an unknown time.
3. **D3, powers.** A: lesser powers through carrier shape, greater powers stay out until the once-a-day rule is
   read. B: no powers. C: both. Recommendation: A. A greater power cast through a copy may not spend the day's use,
   which would be an exploit.
4. **D4, the retreat self heal.** A: the retreat-tolerant substrate (H-C3). B: wait for the package research (P4)
   and decide then. C: keep today's hold (no heal while retreating). Recommendation: A, with P4 read in parallel
   because it costs no game build.
5. **D5, how wide the carrier goes.** A: only for a named reason (unknown row, ambiguous row, self blast, native
   row never fired). B: every non-heal, non-offense, non-summon claim, which would retire the per-row admissions.
   Recommendation: A now. B is a later choice the field data can make, the table of 5.2 makes it one row.
6. **D6, order against the placed plan.** Carrier row (ABI 50) before H1 (ABI 49 reserved), or after.
   Recommendation: before. It unblocks 50 to 60 self blasts and the mixed buffs per list, H1 serves location
   bursts that the lists barely teach.

## 12. Sources read, and what was not verified

MFO: `Docs/research/2026-11/anim-residue-plan.md`, `placed-spells-plan.md` (sections 0 to 4), REVIEW-BACKLOG
(fix/unservable-claims, fix/field-1117-cast round 2, MFO-B872), `cast/BuffRoad.cpp`, `cast/Archetype.cpp`,
`iaus/Prune.h` (symbols and lines only), `_agentlogs/mfo/diag-anim-1124c.md`, `_evidence/deck-anim-1124c`,
`deck-strict-1125`, the `FIRST claim answer` and anim-tag counts over all evidence. Harbinger: MAP entries for
CastProxy, CastClassify, CastSeats, EquipGate, `core/CastClassify.cpp` (table, `ServeRowless`, the hostile guard),
`core/RowEquipLogic.h`, `APMF_API.h` (cast flags, `CastSeatCoverage`), `Docs/STATUS.md` (add-item tests, strict-1125
fixes), `Docs/VERIFIED-ADDRESSES.md` (Script rows). Binary 1.6.1170: `0x827C30`, `0x822E50`, `0x823010`, `0x8199A0`,
`0x81E500` (head), `0x827B50`, the string table.

Not verified here, left to the probes or the package briefs: 1.5.97 and 1.7.104 bodies of the Script item gate
(the vtable rows exist, the bodies were not re-read), what `0x81E290` and `0x559490` test (cited names only), the
constant at `0x141FFF6A8`, which fields the start animation reads (P2), the cause of Blur's missing item (P1),
whether an older Harbinger refuses an unknown cast flag, `castguard::HoldStartCast`'s definition of offensive,
where a greater power's daily use is tracked, every MFO reader that compares spell ids, and the whole package
carrier (P4). The row census script is a scratch derivation from the extract, its limits are stated in 1.2.
