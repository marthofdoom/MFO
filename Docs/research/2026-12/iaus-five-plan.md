# Five IAUS features before training round 2: joint plan, version 2 (2026-12-28)

> **NOT READY TO BUILD FROM (2026-12-28).** The Opus review [iaus-five-plan-v2-review.md](iaus-five-plan-v2-review.md) corrects this plan and wins where they differ:
> F5-K, S1, S2, S3, G1, G1b and G5 change first (A1 to A8 and its SEV-3 list); G2, G3 and S4 may be built after the corrected F5-K; HW waits for the Deck.
> The corrections are worked in once, together with the results of the Deck session. F5-P0 is merged (3a20914d).

Replaces `iaus-five-plan.md` (12-24) after `review-iaus-five-plan.md` (CHANGE FIRST). Plan only. Read at main `6f499e2d`. Opus codes, Opus reviews.
Cards: light 1dfcuabdwv3, areas 1dfcuabd246, Alteration 1dfcuabdwv4, weaknesses 1dfcuabcr8k, weapon pickup 1dfcuabh9vj.
Marks: READ = read for this version (file:line). INFERRED = concluded, not observed. UNKNOWN = not established. NEW = a name this plan proposes.
Paths are relative to the MFO repository; `H:` = Harbinger (ai-package-management-framework).

> **OWNER'S ANSWERS (2026-12-24, binding)**
> 1. Putting out a light without an animation: YES, the one exception to "every action has an animation".
> 2. Light is for PARTY MEMBERS ONLY. No foes, no other NPCs, no light thrown at a spot, no Harbinger work for it.
> 3. A weapon picked up in a fight is ordinary loot afterwards. His own dropped weapon always comes first.
> 4. `act.exploit` is built now, beside the round.
> Also binding (ruling 12-22, memory `iaus-loots-weapon-mid-fight`): the weapon is graded exact class > near class > any (G16) > fists, on the
> ground OR on a body, also for a bow without arrows; a caster with magicka casts first; fists stay the floor until he has it.

## 0. What changed against version 1

1. **Light has a home outside fights.** The IAUS decides only while the party fights (`scheduler/CombatScan.cpp:791`, `:931-934` READ). Version 1
   filled facts nobody would read in a quiet dark dungeon. Version 2 adds an out-of-combat light service (section 1.1). The substrate road it
   needs ships ON (`Config.cpp:464` READ), not OFF as version 1 said.
2. **No Harbinger work for the decast.** MFO already ends a spell's effects in production (`cast/Direct.cpp:212-225` READ). F5-H1 is gone.
3. **The research slices are built** (F5-R1 to R3, dev self-tests, `Docs/SELFTEST.md:366-460` READ). No Deck session has run (`:371`): section 6.
4. **Training mode decided:** round 2 trains the game as it ships on the record day (`--ship game`). Five INI keys, each with a ship row and a
   freeze row, land with F5-K. A road is trained only once its key is ON. So the game slices now come BEFORE the round, not during it.
5. **Light is not trained.** In the simulator a light only changes detection (`tools/iaus_sim/World.h:608-628` READ), so a search can only learn
   "never light". Its numbers are frozen and stay the owner's order (tiers). Circles are modelled from the hazard's own spell.
6. **The weapon pickup got its missing facts:** the danger of the WAY (foes near the walk, not only foes on him), "his own" on the offer,
   "nothing usable" instead of "nothing drawn", a walk as a run row, a take that exists in a fight, and a rule for the engine's own search.
7. **Cut** (question 1 asks the owner): the generic `UseKind` table, Detect, Slow and WaterBreath, `narrowU`, `submerged`, the fixed half of the
   "foes must cross our area" spot row, the foe as a recipient of light, the point light sum in release code.
8. Fewer kernel additions: armor and resist reuse rows that exist (`kernel/KSnap.h:244, 531`, `kernel/KGenerate.h:777` `ElementShare` READ).

## 1. The five features

### 1.1 Light and darkness

Today (READ):
- Kernel: readers `WantsNow / WantsDark / WantsLightEnded / RecipientRank / MayEnd / InParty` (`kernel/KLight.h:22-37`), the considerations
  (`kernel/KScore.h:403-407`), the tiers in `Decide` (`kernel/KDecide.h:301-325`), `Family::Decast` behind `decastRoad` (`kernel/KGenerate.h:488-503`).
- Game: nothing fills them. `Family::Decast` has "no action road" (`scheduler/IausSource.cpp:526-529`).
- Out of combat the IAUS does not run. `if (!g_partyCombat)` tears down and calls `Logistics::ServiceFollower` (`CombatScan.cpp:791`, `:931`).
  The only other `Candidates::Build` is the retreat self-heal (`IausSource.cpp:710-716`). Out-of-combat casts are the logistics table's rows
  (`logistics/Service.cpp:2163-2232`), animated through the substrate road (`cast/SubstrateRoad.cpp:402-408`).

Why he lights only himself, corrected: D0 (INFERRED, the likeliest): out of combat the light is whatever his logistics row says, and a "cast on
self" row lights himself; no light logic runs there at all. D1: in a fight a Self spell reaches an ally only through a proxy road
(`KGenerate.h:1322`, `cast/BuffRoad.cpp:687-690`). D2: the book never marks a light. D3: one road answer, the player's, for all
(`iaus/Candidates.cpp:285-287`). D4 (aimed light) is out of scope by answer 2. `[light-why] stops=` names the cause on the Deck (section 6).

What a real person does: in a dark place the mage lights the one who leads (the player), then a companion the player looks at, never someone
who sneaks or stands beside a sneaker. He lets the light go when a friend crouches. He lights nobody in daylight.

Decisions:
- **Scope line:** recipients are himself and `allies` (the player and active followers, `Candidates.cpp:464-471` READ; summons and other NPCs are
  not in that list, INFERRED). Self or actor delivery only. An aimed or thrown light stays refused (`BuffRoad.cpp:488-500`, read by the review).
- **WHO decides out of combat: the same kernel text.** NEW `native/iaus/LightService.cpp`, called once from the party-out-of-combat branch before
  `Logistics::ServiceFollower` (`CombatScan.cpp:931`). It builds the set (`Candidates::Build`, as the retreat heal does, no foe needed:
  `Candidates.cpp:222, 601-603` READ), keeps only light buffs and `Family::Decast`, and lets the kernel's `Decide` order them. No second rule
  text, nothing follower-only in it. It returns before `Build` when he knows no light spell and no party member wears a light of ours.
- **HOW OFTEN:** once per 2 s per follower: the engine refreshes an NPC's level every 2 s (`SELFTEST.md:386` READ). At once when a party
  member's `sneaking` changes, so a decast is not 2 s late. Sized from the real refresh, not guessed (principle 9).
- **WHICH ROAD:** the cast goes through `Actuation::TrySubstrateCast` (`SubstrateRoad.cpp:402`), the animated out-of-combat road. The
  per-recipient answer `allyRoadOn` is `Actuation::SubstrateRoadFor` out of combat (`cast/Actuation.h:698`, the read `selftest/TestsLight.cpp:407`
  already makes) and `BuffServedAtAlly` in a fight, asked per recipient (closes D3).
- **WHAT ENDS IT:** the spell's own time. A decast when the wearer `WantsLightEnded`. The service stops for him when the party fights (the fight's
  IAUS has the same rows), when he is dismissed, dead, cannot act, or `bIausLightRoad` is off. No recast while the effect is up (`activeOn`).
- **Known level only (S2-12).** A recipient whose level is unknown is not offered, himself included: one line in the filler. Level = the
  engine's cached value (`HighProcessData::lightLevel`, fork `RE/H/HighProcessData.h:311`, written at +0x3A8, `SELFTEST.md:384`) with its age
  (+0x3B0, `:385`). Older than 4 s = unknown. Outdoors the game refreshes followers only on demand (`:387`), so there only the player is lit.
  That is right: his level is always fresh. The point sum of `light.point` stays a dev probe; release code needs it only for SPOTS, when the
  movement pass runs (cut from this plan).
- **Neighbours.** The veto also holds when anyone of the party inside `lightRadius` of the recipient wants the dark. Kernel text, behind a NEW
  snapshot row `lightNeighbours` (default false), so no recorded board moves (S2-3).
- **Decast.** Road = a main-thread dispel of the effects of ONE spell by ONE caster on ONE wearer, through `MainThread::RunOrPost`. It widens
  `DispelSpellEffectsOn` (`Direct.cpp:212`), which today matches the spell only, by the caster (`ActiveEffect::caster`, fork
  `RE/A/ActiveEffect.h:100`; verify the offset in the binary, principle 6). `MayEnd` already bars the player's own and an item's light.

### 1.2 Active area spells

Today (READ):
- Simulator: a cast circle is pushed to `active` (`World.h:1629`), becomes `activeOn` (`Policy.h:214`), and the generator drops the candidate
  before any consideration (`KGenerate.h:1325-1328`). A circle gives armor only (`World.h:1596`), a hazard touches only the other side (`:1535`),
  and "a circle stays" is read from the editor id (`Data.h:685`).
- Game: a self buff that leaves no effect of its own is locked out for its whole authored life (`Candidates.cpp:274-282`, `Direct.cpp:578-582`).
  The claim road has no such lock (`BuffRoad.cpp:592-593`). So after the fight moved 2,000 units away he may not cast the circle again.
- Runes and target-location bursts are no IAUS candidate (`iaus/Prune.h:128-131`). Walls are kept (`:125-127`).

What a real person does: he fights from his circle while the fight is there and casts a new one when the fight has moved on. Wearing a flame
cloak he walks into the enemy. He never leads a friend through his own fire.

Decisions:
- **One owner of "is it still doing its job" (S2-5).** For an entry marked NEW `areaFixed`, a live-area list on the snapshot replaces `activeOn`
  and the lockout, in both programs. A cloak keeps `activeOn`: it is an effect on him.
- Fact `areaLive` = the share of the fighters (party and the foes they fight) inside the live area of THIS spell, times the share of its life
  left. Consideration `AreaLive`: a falling curve, a gate at "covered and fresh". 0 covered = cast again.
- Spot rows: `SpotFriendArea` (the spot lies in an area that helps him), `SpotFoeInCloak` (foes inside his cloak's radius of the spot).
  `SpotHostileArea` (`KMovePass.h:210-212`) also gets the party's own areas that harm the party. **Cut:** the fixed half ("foes must cross our
  rune"): no spell stands behind it but walls (S3-5). **These three rows train nothing in the game yet:** the movement pass has no caller
  (`movement-plan.md:40`); their values wait for movement G3a/G3b (S3-6).
- Where the live list comes from in the game is a Deck decision (section 6, `[area-live]`): read from the world, or remembered from his fire.

### 1.3 Alteration by surroundings (reduced to what round 2 can value)

Today (READ): a buff cast reads `BuffEarly, BuffMelee, AlreadyActive, HandLost`, `BoostBuffThreat` (foe count) and the price terms
(`kernel/KCatalogue.h:96-101`). `BuffEarly` never falls under 0.3 (`iaus/Catalogue.cpp:221-223`). The resist share of the incoming element exists
for potions only (`KScore.h:266`, `KGenerate.h:824`). Class tables override curves per consideration (`iaus/ClassCurves.cpp:65`).

What a real person does: an armor spell when blades and arrows are coming, a fire ward against fire, neither when the fight is nearly won.

Decisions:
- **One consideration per need, no kind table (S3-1).** NEW `NeedArmor`: the physical share of the damage coming at the recipient
  (`hitsPerSec`, `hitIsMagic`, `KSnap.h:179-180`), for an entry with `buffArmor > 0`. NEW `NeedResist`: `ElementShare` for the entry's
  `buffResists`, the potion's reader reused for the cast (one reader). Each is reachable by a class table and by `shared.txt` as any other row.
- **Fight left (S3-2).** Both needs are multiplied by `min(1, expected fight seconds left / the buff's seconds)`. NEW pure reader in NEW
  `kernel/KNeed.h`: the kept foes' health over the party's damage per second on them (`KEstimate.h:29` `Dps`). INFERRED to be good enough; F5-S4
  checks it against the fights' real ends and names the error.
- **No double count.** Where `NeedArmor` applies, `BuffMelee` is off for that candidate (it stays for cloaks).
- "To add a need": one consideration (appended), one reader in `KNeed.h`, one line in `kBuff`. Written into MAP.
- Cut from round 2 (question 1): WaterBreath, Detect, Slow. The simulator has no water, no "unseen but known" mechanic and no slow, and the game
  has no fill for a doorway width. They come back with the navmesh query and a world that has them, as three more rows of the same shape.

### 1.4 Exploiting weaknesses: `act.exploit` (coded separately, F5-G4)

State (READ `the author's log`): branch `feat/act-exploit` at main, host only: `iaus/ExploitPick.h`, `scheduler/ExploitRow.{h,cpp}`, a
`cast/Fire.cpp` branch, the board, `exploit.weak`. No kernel change; an unknown opcode is a transparent "unknown action" in an older DLL
(`cast/Fire.cpp:783`, its log). This plan stays clear of it: F5-K does not touch `Family::Exploit` or `kExploit`; `IausSource.cpp:523` keeps
"no action road" for the IAUS family (the row belongs to the gambit table); F5-G5 adds its `Arm` case after that merge. Round 2 needs nothing.

### 1.5 Picking up a weapon in the fight

Today (READ):
- No posture for a category he does not carry (`KGenerate.h:1088-1092`). `Drawn()` says None for spells in hand too (`Candidates.cpp:215`).
- Loot refuses while anyone of the party fights (`logistics/LootScan.cpp:126`), his trip is ended (`CombatScan.cpp:1058`), and the service that
  takes on arrival is not called in his own fight (`:1025-1028`). The take is inside the service (`Service.cpp:1120-1136`).
- `ThreatOn` sums only foes that target HIM (`kernel/KEstimate.h:53-60`).
- The engine has its own search (`weapon-search-re.md:11-15`, enter `0x8610C0`): loose weapons 512 to 2048 units, no ownership test seen (`:24`),
  a pick-up animation action (`:29-31`). Harbinger already seats that leaf (`H: native/channels/CombatApproach.cpp:708-711, 912-963`) and lists the
  pick-up and its walk as deniable leaves (`H: native/core/BehaviorTreeCatalog.h:242, 252`). Whether it ever runs for a follower: UNKNOWN.

What a real person does: with nothing to fight with he looks for the nearest usable thing, his own weapon first, and weighs the run against who
is on him AND who stands in the way. A mage with magicka casts instead. An archer out of arrows draws his knife. He steals nothing.

Decisions:
- **`armState`** = Armed, NothingUsable, NoAmmo. NothingUsable = no weapon of any category in the kit AND no castable offense spell (S3-3). NoAmmo =
  a bow or crossbow and no ammunition AND no other weapon; with another weapon the existing posture rows switch him. Version 1's "holding an
  off-class piece" state is cut: nobody leaves a fight to swap a working weapon. The kit is re-read after the take (the book refreshes every 5 s,
  `iaus/SpellBook.h:38`).
- **Offers:** up to 4 rows: reference, place, walking seconds, take seconds, kind (loose weapon, weapon on a body, ammunition), match (exact,
  near, off), damage per second gained over what he has, `own`. The host offers only what passes the theft gate as Clear now and the class
  rule. "Near" is one table in the class resolver (same skill, then same category); no half damage for near (ruling 12-22).
- **Danger of the way (S2-7).** NEW fact `armWayDps`: the damage per second of foes NOT targeting him that stand within their strike distance
  of the straight line from him to the weapon (`KEstimate.h:136` `SegmentDist`, `:39` `StrikeDistance`). `ArmDanger` reads
  (walk + take seconds) over `Ttl(health, ThreatOn + armWayDps)` (`:119`). At 1 or more it is a veto: he would not arrive. The straight line is a
  labelled approximation of the walk; F5-S3 has a "round the corner" row that measures what it costs. `armNear` (undefined in version 1) is gone.
- **His own weapon first (S2-8).** `own` on the row. Generation: when an own offer passes the danger veto, no other offer is generated. A tier
  by construction, like `CastTier`: no weight and no search gets past the owner's rule. The host remembers the reference when a weapon leaves
  his hand to the ground: the container event with no new container (the sink exists, `logistics/Sinks.cpp`; the event's shape for a disarm is
  INFERRED, `arm.own` proves it). After the fight the weapon in his pack is ordinary loot (answer 3): nothing to build. His own weapon still on
  the ground at combat end goes to the loot road as its first target (the call site in `LootScan.cpp` is UNKNOWN: the slice names it or reports).
- **The walk:** a run, NEW row `RunKind::Arm` in `kRunRows` (`apmf/MoveOrderRules.h:148-153`; GoTo, arrive 24, one block, `fights` false). A run
  takes over from any client and gives the order back (`:74`). Not a new client row, as the review asked: the run table is the extension point.
- **WHO takes it in a fight (S2-9).** NEW `native/logistics/ArmTake.cpp`: on the main thread, the engine's crime test again
  (`TheftGate::PickupCrime`, `logistics/TheftGate.h:150`, the ONE crime reader), the pick-up sound scope, `ActivateRef`; for a body, the corpse
  road's transfer (its site in the service is UNKNOWN: the slice names it). The review's "lift the take out of `Service.cpp`" is NOT done:
  that file is 2,619 lines, past the 2,500 backstop, and `ServiceFollower` stays whole (CLAUDE.md). The composition is three calls; the crime
  rule stays in one place. MAP gets "a take has two callers". If the Deck shows the engine's own pick-up clip, the take is Harbinger's instead
  (section 6) and `ArmTake` keeps only the crime test before the ask.
- **The engine's own search (S2-10).** One source only (principle 2). If the Deck shows a follower setting off by himself, Harbinger denies that
  leaf for an MFO follower while `bIausArmRoad` is on (F5-HW1, on the seat it already has), BEFORE F5-G5 ships. If he also took an owned sword,
  the deny ships at once as a crime fix, key or no key. If he never sets off: nothing to deny, nothing built.
- Table (gambit) followers get no `Arm` in this plan: the family is the IAUS's.

## 2. F5-K: the one kernel slice (everything behind a row that is off)

After K1 (which appends `Family::Sidestep` first, `movement-plan.md:197`; not landed: no such id in `KTypes.h:26-60` READ) and before RC-S5.
`KGenerate.h` is 1,511 lines: new bodies go into new files, `KGenerate.h` gets calls only.

| What | Added (all NEW, all appended) | For |
|---|---|---|
| Family | `Arm`, after `Sidestep` (S4-1) | 1.5 |
| Considerations, one run | `AreaLive`, `NeedArmor`, `NeedResist`, `ArmNeed`, `ArmGain`, `ArmPath`, `ArmDanger`, `SpotFriendArea`, `SpotFoeInCloak` | 1.2, 1.3, 1.5 |
| Candidate facts | `areaLive`, `needArmor`, `needResist`, `fightLeft`, `armNeed`, `armGain`, `armPathSec`, `armWayDps`, `armOwn` (each "not applicable" by default) | same |
| Spell entry rows | `areaFixed`, `areaSec`, `areaHelps` | 1.2 |
| Snapshot rows | switches `lightNeighbours`, `areaRoad`, `needRoad`, `armRoad` (all false), `armState`; lists `liveAreas` (8), `arms` (4) | all |
| Movement types | `Move::Area` (`KMoveTypes.h:112`) gains owner, follows, harms party, helps party; `SpotFacts` gains `inFriendArea`, `foesInCloak` | 1.2 |
| Rule text | NEW `kernel/KNeed.h`, `kernel/KArm.h`, `kernel/KAreaLive.h`; the neighbour loop at `KGenerate.h:1362-1366`; `activeOn` not read for an `areaFixed` entry while `areaRoad` (`:1325`); rows in `kBuff / kOffense / kControl`, NEW `kArm`, the spot sets; `KTuning.h` scalars `t.arm*`, `t.area*` | all |
| Pin (S2-11) | `static_assert`s on the ids of the last old entries (`Family::Decast` == 25 READ by count `KTypes.h:27-58`, `Cons::HoldKept`, and K1's last). The tuning file reader checks ranges only (`iaus/TuningFile.cpp:155-175`), so an insertion would re-aim old numbers in silence | all |
| Not in F5-K | `UseKind`, `useCurve[]`, `submerged`, `narrowU`, `armNear`, `SpotFoeInArea`'s fixed half, any foe recipient of a light | cut |

With it, in the SAME slice or it does not merge (the K1 rule): `tools/gpu/dense/*`, the `dllequiv` fill table, `tools/iaus_sim/Digest.h`, the tune
app's names, `tools/iaus_harness`, MAP. And the five keys of section 3 in `native/Config.cpp` with their ship rows (a key without a row fails
the ship check, `tools/iaus_sim/shipped/ship_rows.py:4` READ; so no game slice can add its key earlier).
Cost: at most 4 `Arm` candidates, only while `armState` is not Armed; cap 2,048 (`KTypes.h:429`). Each push site gets its `GenTermsOf` term.
Nothing is saved: `Mind` and the scorer are runtime only.
Proof to paste: `dllequiv` base against new bit for bit; the simulator's three baselines and the graphics copy's recorded boards unchanged
with every new row off, INCLUDING `lightNeighbours` (run it: the review did not, and version 1 claimed it without a switch).
Planted faults, each must be caught: the neighbour loop ignores the switch (a baseline moves); `AreaLive` reads another spell's area; `Arm`
generated while Armed; an own offer does not suppress the others; `armWayDps` counts only foes on him; `NeedArmor` and `BuffMelee` both score;
a consideration inserted mid-enum (the build must fail); a push site without its `GenTermsOf` term.
Tier A, tier 3 review. Merge: NOT while any round runs; not before the gear round is finished.

## 3. INI keys, ship rows, training mode

Every simulator switch without a key is played as "a rule of the engine" in every mode (`ship_rows.py:8, 93` READ), and light is played today
with no row at all (`Env.h:94` on by default; no `light` in `Ship.h:35-44`). So each road gets a key, a `fight` row and a freeze row:

| INI key (NEW, INI only, OFF until its Deck test passes, then ON by default) | Simulator switch | Gates in the game | Freeze row (`ship_config.py:39` `FROZEN`) |
|---|---|---|---|
| `bIausLightRoad` | `light` (`g_v4.light`) and `lightNeighbours` as one JOINT switch (`ship_rows.py:110`) | the light fill, the service, the neighbour rule | ALWAYS frozen, see below |
| `bIausDecastRoad` | `decastRoad` (`Policy.h:208`) | `Family::Decast`'s road | with light |
| `bIausAreaRoad` | NEW `areaRoad` | the live list, `AreaLive`, the three spot rows | `AreaLive`, `t.area*`, the spot rows |
| `bIausNeedRoad` | NEW `needRoad` | `NeedArmor`, `NeedResist`, fight left | those two rows |
| `bIausArmRoad` | NEW `armRoad` | offers, `Family::Arm`, the run, the take | `family.arm`, the four `Arm*` rows, `t.arm*` |

Each row carries `target=ON` and `needs=` its game slice and Deck test, like `bIausHideRoad` (`ship_rows.py:31`). The light sampler
(`MoveWorld.h:122`) gets a MODEL entry "off: the movement pass has no caller in the game", a label like `blockStaggerTerm` (`:97`).

**Mode: round 2 trains `--ship game`.** That is the standing rule: the table that ships is tuned on the game that ships, `target` is a
"loses nothing" gate (`sim-matches-game-plan.md:190-191`, `ship_config.py:32`), and a road that has not passed its field test is trained later
as a delta (`:326`). So "round 2 trains the roads that will ship" is met by SHIPPING them first: F5-G1, G2, G3, G5 and their Deck session come
before the record day (SG-5's re-record). A road that misses it trains OFF, its rows are frozen by its freeze row and named in the round's
summary, and it gets its delta round at the flip. Version 1's "light ON and decast ON in round 2 whatever the game has" is withdrawn. Whether
the owner answered that plan's question 1 this way is UNKNOWN to me: question 2 below.

**Light is ordered, not trained (S2-2).** Lit or dark changes nothing but detection in the simulator. A light costs magicka and time and wins
nothing, and `cast_buff`'s weight is searched and shared with armor spells (`tune_driver.py:3481`). Decision: (a) `frozen()`
(`ship_config.py:53-58`) gains rows that hold in every mode, and the light rows are the first: "the owner's order, no fight benefit modelled".
(b) Scored cells carry no light spell in any book; light has its own pass/fail scenarios (F5-S2). Check: a scored cell's result is the same
with and without a light spell in the list data. Modelling a "benefit" was rejected: the real one is that the PLAYER sees, which no fight
outcome measures, and an invented number would be trained as if it were a fact.

## 4. What the simulator learns (all after the gear round and F5-K; one agent at a time in this tree)

| Slice | Content | Acceptance, with its planted fault |
|---|---|---|
| F5-S1 areas | The live list is the owner for `areaFixed` entries (no push to `active`, `World.h:1629`). "Fixed" from the record (a spawned hazard at the caster), and `Data.h:685`'s name test is DELETED, not kept beside it. A circle does what its hazard's own spell does through the existing classifier (`Data.h:622`): heal, armor and harm per tick, to the right side (`World.h:1535, 1596`). A spell whose hazard effect the classifier cannot express (turn undead, a script) is "not modelled": out of scored books, named in the summary (S2-6). The party's own areas enter the picture (`MoveWorld.h:105`) | He does not recast while the fight is in the circle; the fight moves 2,000 units, he casts again (S2-5). A healing circle heals. Plants: the area never expires; the list ignores the spell id; heal applied to foes |
| F5-S2 light | The JOINT switch, the ship rows, the always-frozen rows, no light spell in scored books, the neighbour scenarios | The ship check refuses a round whose light switches differ from the table (plant: flip one). A lit mate beside a sneaker is not cast at (plant: neighbours off). `cast_buff`'s searched weight is unchanged by adding a light spell to a list (plant: leave it in the books) |
| F5-S3 weapon | A weapon as an object in the place and on a body; starts: disarmed with his own weapon near and a better one farther, unarmed with one behind three foes that fight the PLAYER, round a corner, archer out of arrows with and without a knife, mage with magicka, nothing to find. The walk as a run, the take with a duration, blows taken on the way. Durations are labels until the Deck gives them (`[arm]`, section 6). A foe disarms only if its record has such an attack | He takes his own first. Behind three foes he does not go. The mage casts. Plants: a free pickup (0 s); `armWayDps` zeroed (he must then walk through, and the test fails); `own` ignored |
| F5-S4 needs | `needRoad`: armor against swordsmen and archers, not against mages; a fire resist against fire; neither with 5 s of fight left. The fight-left estimate against the real end, error printed | Plants: physical and magic share swapped; fight left fixed at 1 |

The player is one more companion, foes get no new cleverness (rulings 12-23). Tier A for all four. They merge between rounds only.
Order: S1, S3 (same files), S2, S4; all before SG-5's one re-record.

## 5. Game and Harbinger slices

"Round: yes" = it may MERGE while a training round runs (it touches nothing under `native/iaus/kernel` or `tools/iaus_sim`). A key FLIP moves
the ship table: flips are one tier C commit before the record day. `iaus/Snapshot.h` and `iaus/Core.h` are compiled into the simulator:
only F5-K edits them; a game slice that needs a row there stops and reports.

**F5-P0, probes (mfo, B, dev builds only). Start: NOW. Round: yes.**
Files: `native/selftest/TestsArmSearch.cpp`, `ArmCalc.h`, `TestsArea.cpp`, `AreaCalc.h`, `tools/iaus_harness/probe_rows.cpp`, `Docs/SELFTEST.md` 16.
Adds: (a) a follower arm of `arm.search`: the test stores HIS weapons, lays one unowned sword and one owned by a stranger's base, a foe is
set on him; line `[arm-f] setOff= took= ownedTaken=` (S2-10). (b) `area.live` watches the circle's reference to its end (bounded 90 s) and
counts his casts of it in the fight: `[area-live] end ... gone= casts=` (review section 6). End points: the test's own teardown, as today
(`TestsArmSearch.cpp:8-9`); his weapons are given back on every exit, a save keeps at most the swords lying there. Conflicts: none (test rows only).
Plants (harness rows): an owned take reported as unowned; a second cast not counted.

**F5-G1, light fill and the out-of-combat service (mfo, A: new mechanism, engine offsets, worker and main). After F5-K. Round: yes.**
Files: NEW `native/iaus/LightService.cpp`; `scheduler/CombatScan.cpp` (one call before `:931`); `iaus/EffectMirror.{h,cpp}` (the main-built
mirror gains each member's level, its age and the lights he wears with caster and "from an item"; INVARIANTS #84); `iaus/Candidates.cpp` and
`Fills.cpp` (combatant rows, `allyRoadOn` per recipient replacing `:285-287`, the known-level line); `iaus/SpellBook.cpp` (`light`, `lightRadius`,
set only together with the combatant rows: MAP.md:9929); `native/VerifiedAddresses.h` (the two offsets per runtime: 1.6.1170, 1.5.97, 1.7.104; a
runtime without them refuses loudly and the road stays off there); `Config.cpp` reads the key F5-K added.
Ends: save: it posts nothing of its own; the substrate pair it files is ended by that road's own save handling (not re-read here: the
slice does). Load and revert: its map (last lap, last sneak state per follower) is cleared in `ResetAllState` after `StopPump` (`Serialization.cpp:1198,
1204`). Cell change: nothing held but times. Death: a dead recipient is not in `allies` (`Candidates.cpp:464`), a dead caster cannot act.
Dismissal: `IausSweep` (`IausSource.cpp:697-707`) erases his entry. Combat start: the branch is not entered; no teardown needed.
Conflicts: a logistics row that casts the same light (`Service.cpp:2186-2200`): both read "effect present" from the mirror, so the second
finds it up; the service runs first. Sneaking player: the substrate road already refuses (`Actuation.h:690-693`). Town hold: the road's own rule.
Acceptance (self-tests in F5-P1): `light.others` (dark interior, the test lends Candlelight only (S3-7), no fight: the player is lit first, with
the animation), `light.never_sneaker` (the player sneaks: no cast, the line names the veto), `light.neighbour`, `light.daylight` (noon outdoors:
no cast at all). Plants: write 0 for an unknown level (the "whole world dark" check of MAP.md:9929 must fire, and `light.daylight` must fail);
drop the known-level line (`light.daylight` fails on a follower); ask the road once for all (`[light-why]` shows D3).

**F5-G1b, decast (mfo, A: threading, a main-thread engine write). After F5-G1. Round: yes.** Replaces version 1's F5-H1.
Files: `cast/Direct.cpp` (the dispel by spell AND caster, exported), `cast/Actuation.h`, `scheduler/IausSource.cpp` (`Family::Decast`'s case,
`:526`), `Candidates.cpp` (`decastRoad` from the key), the sentence "the decast is the one action without an animation (owner, 12-24)" in
`Docs/INVARIANTS.md` where the animation rule stands (UNKNOWN whether it is numbered there: the slice finds it or adds it to MAP's entry).
Ends: one posted call, no state. Not pending across a save (INVARIANTS #83: the slice proves which drain covers it, or uses `EngineOps`' road).
Conflicts: a light the logistics row recasts while the player still sneaks: the substrate refuses while he sneaks, so no loop (INFERRED;
`light.decast` runs 20 s to show it). Acceptance: `light.decast` (lit, the player crouches: dark within one service lap), the player's own
light and a torch are never ended. Plants: drop the `fromItem` test; match the spell only (another caster's light ends, the test must fail).

**F5-G2, live areas (mfo, B author, full adversarial review: a new mechanism). After F5-K and the Deck's `[area-live]`. Round: yes.**
Files: NEW `native/iaus/LiveAreas.cpp`; `iaus/SpellBook.cpp` (`areaFixed`, `areaSec`, `areaHelps` from the record, never the name);
`Candidates.cpp` (the list onto the snapshot; the lockout at `:274-282` not applied to an `areaFixed` entry while the road is on).
Ends: load and revert: cleared in `ResetAllState` (the list holds FormIDs, which are reused across loads). Cell change: rows of another cell
are dropped. Owner's death or dismissal: a fixed area stays until its time (it still helps the others); a cloak ends with him by `activeOn`.
Save: not saved. After a load a live circle is unknown unless the world read finds it (section 6); else he may cast one circle too many,
once. Named, and accepted over a co-save change.
Conflicts: the direct road's lockout and the claim road's missing one (`BuffRoad.cpp:592`): both are replaced by the list for these entries,
nothing else. `AreaCensus` at cast time is untouched. Acceptance: `area.no_recast`, `area.recast_far` (he walks 2,000 units off with a foe:
second cast). Plants: lose the list on a cell change; keep the lockout.

**F5-G3, needs fill (mfo, B: one row, but logic).** `Candidates.cpp` sets `needRoad` from the key; the facts are kernel-made from rows that are
filled today. Ends: none. Acceptance: `need.armor` (an archer and a mage foe: armor is cast against the archer). Plant: the row always on with
the key off. After F5-K. Round: yes.

**F5-HW, Harbinger (harb, A). After the Deck. Round: yes.** HW1: deny the weapon-search leaf for an actor an MFO claim names (the seat exists,
`H: CombatApproach.cpp:912-963`); built ONLY if `[arm-f] setOff` says a follower goes by himself. HW2: "pick up THIS reference with the engine's
action" (`weapon-search-re.md:29-31`); built ONLY if `[arm] events=` shows a clip. Both per runtime, self-checking seats, an ABI row appended
and mirrored in `native/APMF_API.h`. Ends: with the claim, on Harbinger's save sweep. Acceptance: Harbinger's own probe rows plus `arm.pickup`.

**F5-G5, weapon offers and the executor (mfo, A: move claim, threading, new mechanism). After F5-K, HW, the order road (movement M1). Round: yes.**
Files: NEW `native/logistics/ArmOffer.cpp` (the scan: loose weapons, bodies of this fight, his own dropped reference; theft gate Clear only),
NEW `native/logistics/ArmTake.cpp`, `logistics/Sinks.cpp` (remember his dropped weapon), `apmf/MoveOrderRules.h` (the `Arm` run row, `:148`, and
`RunRowsSound`'s count), `scheduler/IausSource.cpp` (the family's case), `Candidates.cpp` (`armState`, `arms`, `armRoad`), the class resolver's near
table, the equip authority's declaration (the piece is DECLARED, never force-equipped; G16's notice still fires, `logistics/Logistics.h:374-382`).
Ends: load and revert: offers, the own-weapon handle and the phase are cleared in `ResetAllState`; handles are never saved, so after a load his
dropped weapon is plain loot (named). Combat end: the run ends with the fight's teardown (`CombatScan.cpp:791ff`); his own weapon still lying
goes to the loot road first. Cell change: offers dropped, the own-weapon handle forgotten. His death: all cleared, the weapon lies. Dismissal:
`IausSweep`. Save: no order and no posted take pending (#83; the run is cleared by the claim's save rule, re-read by the slice).
Conflicts: loot's fight refusal (`LootScan.cpp:126`) is not passed through: `Arm` is not loot. `ReleaseTravelOnCombat` (`CombatScan.cpp:1058`)
ends loot trips, not runs. Block and Bash holds: a run takes over and gives back. The engine's search: HW1. The theft gate's answer ages: asked
again at the take (`ArmTake`). Acceptance (F5-P1): `arm.pickup` (fetches, wears, strikes; prints the durations the simulator labelled),
`arm.own` (the test drops his weapon and lays a better one farther: he takes his own), `arm.theft` (an owned weapon, a guard: no offer),
`arm.way` (three foes on the player between him and the sword: no run), `arm.mage` (magicka and a spell: no run), `arm.fists` (nothing
anywhere: he keeps attacking). Plants: Pending treated as Clear; `ArmTake` without `PickupCrime`; `own` not set; the take posted from the worker.

**F5-P1, the self-test rows above (mfo, B, dev only):** with each game slice. **F5-G4 `act.exploit`:** separate brief, running, Round: yes.
Order. NOW (gear round running): F5-P0, the Deck session, F5-G4 (separate), then F5-HW as the session decides. AFTER THE GEAR ROUND:
K1, F5-K, then in the sim tree S1, S3, S2, S4, RC-S5, RC-S6; beside them in the mfo tree G1, G1b, G2, G3, G5 with P1; Deck session 2; key flips;
SG-5's re-record; round 2. At most two agents at once (ruling 11-30), one per tree.

## 6. What waits for the Deck

| Decision | Log line (test) | If yes | If no |
|---|---|---|---|
| Are followers' cached light levels fresh indoors? | `[light-follow] where=indoors age=` (light.point) | G1 as written (age over 4 s = unknown) | if `[light-cmp]` passed (95 of 100): G1 uses our own sum at each member's point, main thread, per runtime; else light goes to the player only |
| Outdoors stale? | `[light-follow] where=outdoors age=` | as planned: outdoors only the player is lit | followers are lit outdoors too, nothing to build |
| Which cause did the owner see on 11-24? | `[light-why] stops= oocRoad=` | D0/D1: the service is the fix | another cause: it is fixed in G1 before the service is credited |
| Does the out-of-combat road serve a Self light at the player? | `[light-why] to=00000014 fight=0 oocRoad=1` | G1 as written | G1 ships for fights only and himself out of combat; STATUS says so; a Harbinger ask is filed (the substrate's delivery flip) |
| Simulator light scale | `[light-follow] game=` per kind of place | fit `g_lightScale` (a MODEL, `World.h:628`) in F5-S2 | keep the label |
| Can a live fixed area be read from the world? | `[area-live] area= seen=1 areaMoved=0`, and P0's `gone=` | `LiveAreas` reads hazards near the party each second on main: survives load and cell change | it remembers his own fires with the record's time |
| Does the claim road cast a circle twice? | P0's `[area-live] casts=` | confirms S2-5's game half; `area.no_recast` is the fix's proof | nothing changes |
| Which spells follow, stay, or are unknown | `[area-census] kind= why=` | rows as read | an unknown kind is never `areaFixed`: it keeps today's lockout |
| Pick-up durations | `[arm] setOff= reach= took= worn= swing=` (a bandit) | F5-S3's labels | labels stay "not measured", named in the summary |
| Does the game animate a pick-up? | `[arm] events=` | HW2, and the take is the engine's | `ArmTake` activates on arrival, as loot does today; the missing clip is the game's |
| Does a follower search by himself, and steal? | P0's `[arm-f] setOff= ownedTaken=` | HW1 before G5; with `ownedTaken=1` at once as a crime fix | no deny is built |

## 7. Conflicts and traps

- `fix/player-counts-like-any` and `feat/foe-ranged` are NOT merged (READ `git branch`, 12-28). The first renames kernel ids in place: F5-K starts
  from its merge. The second edits the simulator files of S1 to S4: they follow it.
- K1, then F5-K, then RC-S5 and RC-S6 (`real-cover-plan.md:297-299`), then SG-5. Never two agents in `KSpots.h` or `KMoveTypes.h`. A round is
  keyed by the binary's sha (`tune_driver.py:344`); kernel and simulator merges wait for the gear round's end regardless.
Traps: (1) unknown light is negative, never 0 (MAP.md:9929); (2) `SpellEntry::light` only together with the combatant rows; (3) the `"Circle"`
name test dies in S1, `PickupCrime` stays the one crime rule; (4) light gets no weight in `Decide`, tiers only; (5) the engine's per-light
function writes a field the renderer shares (`SELFTEST.md:379`): never called; (6) `Arm` never fights the equip authority; (7) released MFO
never steers enemies; (8) a key flip moves the ship table: never during a round; (9) the spot rows train nothing until the movement pass has
a caller; (10) no lift out of `Service.cpp` inside F5-G5; (11) a cloak "follows" by record only: no Deck test casts one (`SELFTEST.md:424`).

## 8. Questions for the owner

1. **Spells that react to surroundings: only armor and resist spells in round 2?** The card also meant waterbreathing when he goes under,
   detect life when something unseen is near, and slowing spells at a doorway. The training simulator has no water, no "known but unseen"
   enemy and no slowing, so round 2 could not learn when those are worth casting, and the game cannot yet measure a doorway. Recommended:
   yes, armor and resist now; the other three come back as three more rows when the navmesh query and a simulator world with water exist.
2. **Round 2 trains the game as it ships that day.** A feature of these five whose Deck test has not passed by then is left switched off in
   the round and gets a short follow-up round when it is switched on. The other way would be to train with all five on, whatever the game
   has. Recommended: as it ships (it is the rule the round plan already uses). This plan proceeds on that unless you say otherwise.

## 9. Findings of the review

| Finding | Verdict, evidence | Where |
|---|---|---|
| S2-1 light does not run out of combat | ACCEPTED. `CombatScan.cpp:791, 931` READ; substrate ON `Config.cpp:464`, `MFO.ini:359` READ | 0.1, 1.1, F5-G1 |
| S2-2 round 2 would learn "never light" | ACCEPTED. `World.h:608-628` READ; `tune_driver.py:3481` READ | 3 |
| S2-3 the neighbour veto moves baselines | ACCEPTED. `Env.h:94`, `Policy.h:216-217`, `KGenerate.h:1362` READ; not run | 1.1, 2 |
| S2-4 the ship table trains the wrong game | ACCEPTED (`ship_rows.py:8, 93`, `ship_config.py:32` READ). REFUTED in one part: `--ship target` is not needed; the standing rule is `game` (`sim-matches-game-plan.md:190, 326`) and the roads ship first | 3, question 2 |
| S2-5 `AreaLive` is never scored | ACCEPTED. `KGenerate.h:1325`, `World.h:1629`, `Candidates.cpp:274-282`, `BuffRoad.cpp:592` READ | 1.2, 2, S1, G2 |
| S2-6 a circle is armor only | ACCEPTED. `World.h:1596, 1535`, `Data.h:685` READ. What the extracted Guardian Circle row holds: UNKNOWN | S1 |
| S2-7 the danger ignores foes on the way | ACCEPTED. `KEstimate.h:53-60` READ | 1.5, 2, S3 |
| S2-8 no fact for his own weapon | ACCEPTED | 1.5, 2, S3, G5 |
| S2-9 no take exists in a fight | ACCEPTED (`LootScan.cpp:126`, `CombatScan.cpp:1025, 1058`, `Service.cpp:1120-1136` READ; `LootTake.cpp:246` is a comment). REFUTED in two parts: no lift (`Service.cpp` is 2,619 lines), and the walk is a run row (`MoveOrderRules.h:148`), not a client row | 1.5, G5 |
| S2-10 the engine's search may steal | ACCEPTED, and Harbinger already seats the leaf (`H: CombatApproach.cpp:708-711`) | 1.5, P0, HW1, 6 |
| S2-11 the "inserted id" plant cannot pass | ACCEPTED. `TuningFile.cpp:155-175` READ | 2 |
| S2-12 a candle in daylight | ACCEPTED. `KScore.h:404`, `KDecide.h:320` READ | 1.1, G1 |
| S3-1 kinds out of a class table's reach | ACCEPTED (`ClassCurves.cpp:65`): one consideration per need | 1.3 |
| S3-2 armor as the fight ends, double count | ACCEPTED (`Catalogue.cpp:223` READ) | 1.3, S4 |
| S3-3 `armState` = nothing usable | ACCEPTED (`Candidates.cpp:215`, `SpellBook.h:38` READ) | 1.5 |
| S3-4 no end points | ACCEPTED | 5, each slice |
| S3-5 runes are not in the book | ACCEPTED (`Prune.h:128-131` READ) | 1.2 |
| S3-6 spot rows train a pass without a caller | ACCEPTED | 1.2, 7.9 |
| S3-7 aimed light out | ACCEPTED | 1.1, G1 |
| S4-1, S4-2, S5-1 | ACCEPTED (`movement-plan.md:197`; no cloak is cast, `SELFTEST.md:424-425`; MAP.md:9929, `weapon-search-re.md:12`, `SELFTEST.md:379` READ). "A cloak follows" stays unproven on the Deck: by record only, named | 2, 6, 7 |
| Not from the review | F5-H1 dropped: MFO has the dispel (`Direct.cpp:212`). Version 1's four-kind `armState` and ammunition-as-fifth-candidate folded into the offer rows | 0.2, 1.5 |

## 10. Least certain, and HANDOFF

1. `LightService` on `Candidates::Build` out of combat: seen running only for the retreat heal (`IausSource.cpp:716`). Its cost every 2 s per
   follower and its behaviour with no foe are not measured. If `Build` is too dear, the service needs a slim gather, which is new host code.
2. The cached level's age at +0x3B0 is a field the fork names differently (`SELFTEST.md:385`). One runtime read, by a test. 1.7.104: not read.
3. `armWayDps` over a straight line (section 1.5): wrong round corners. S3's corner row measures it; the fix would be waypoints on the offer.
4. The disarm event's shape and the loot road's "first target" call (`Sinks.cpp`, `LootScan.cpp`): both named UNKNOWN in 1.5.
5. That the game slices and a Deck session fit before SG-5's record day. If not, question 2's rule decides, road by road.
Not checked: whether the baselines really stay with every row off (nothing was run), the extracted circle rows, the corpse transfer's site.
HANDOFF. State: version 2 written, nothing coded, no repository file touched. Read at `6f499e2d`. Next: the owner's two answers (neither
blocks); brief F5-P0 now (dev tests only); run the Deck session (an install script of 12-28 exists, its log is empty: whether it ran is UNKNOWN) and fill section 6;
F5-K's brief after K1's, once the gear round is finished.
