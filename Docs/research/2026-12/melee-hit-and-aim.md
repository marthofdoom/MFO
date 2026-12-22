# Who a melee swing hits, and what holds the aim while a path runs (movement slice R1)

## Corrections from the spot check (2026-12-22, 1.6.1170; these win over the text below)

An Opus reviewer re-derived the five main claims from the bytes: all confirmed. Read these with them (log `_agentlogs/mfo/review-move-r1.md`).

- **Only candidate (0x851180):** the rule is "the combat target handle RESOLVES", not "a target is set". Zero or a stale handle falls into the loop at 0x85125F: the smallest
  angle error over loaded actors with NO hostility test, so allies count. The Sweep loop (0x6B97E0) has no hostility test either and skips only the main victim: a sweeper can hit friends.
- **Distance (0x851520):** flag 0x400 is swimming. 2D is used when (both swim, OR the single-target call with a height difference >= 48) AND the attacker's top or bottom lies inside the
  target's height span; otherwise 3D. Reach takes scale once. Each radius carries its own scale once. Mounted 135 replaces reach, unscaled. A miss is a plain "farther than reach".
- **Heading (0x11AE090 / 0x1228830 / 0x1208670):** highest weight wins, the first wins a tie, no blend. A config override can force the aim to 1.0; the normal motion-driven set writes 0 there.
- **Aim precedence (0x7F5570):** flag 0x40 (worth 256 priority steps), priority, both 0xC bits, 0x100, 0x4; first added wins a tie. Priority <= 0 never wins, not even with 0x40. A controller
  needs flag 0x1 set and 0x2 clear. So a disable-aim controller at priority 6 beats melee's 5 and loses to any 0x40 holder (only projectile aim, 0x7F74F7, was found setting it).
- **Second-chance ray:** reached after any failed pick, cone or distance (0x6B9743 -> 0x6BADD0). For an NPC it must meet the same target, and the first thing on it decides, so a bystander
  absorbs it unhurt. Lengths 150 / 112 / 64; a bash uses `iActivatePickLength` (150). **K2 must model the ray**, or dagger and fist swings outside the arc miss too often.
- Not traced: attack data that carries a spell with no victim (0x6B9F10), and 0x662C90 (its true result also sends a victim to the ray).

Research note for `movement-plan.md` slice R1. Feeds F3 (Deck measurement), K2 (simulator) and H3 (Harbinger H-M3).
Read from the shipped game, 2026-12-22. No product code.

Grades: **[R]** read in the binary at the address given, **[M]** measured in the field, **[I]** inferred.
**A read proves that a path exists, not that it runs.** Nothing here was observed running for this note. The only [M]
items are quoted from `tight-movement-plan.md`. Addresses are RVAs on 1.6.1170 unless another runtime is named.
Setting values are the defaults in the image. A plugin or INI can change them, so read them by name at runtime.

## 1. The answer

### A. The hit rule

One swing makes **one test per HitFrame event**, on **live positions**, using **distance and the body's heading**. There
is no weapon collision sweep in this path and no time window.

```
on HitFrame(attacker, leftHand):                       # one test per event in the clip
  if attacker is dead: return
  A = attacker's current BGSAttackData
  reach = bashing         ? fCombatBashReach (128)
        : right weapon    ? fCombatDistance (128) * weapon.reach       # the RIGHT hand, also for a left swing
        :                   race.unarmedReach                          # fHandReachDefault 64 if there is no race
  reach *= attacker.scale;  if mounted: reach = fMountedAttackRange (135)

  inReach(T) = dist(attacker.pos, T.pos) - radius(attacker) - radius(T) <= reach
               # 3D. 2D when the bodies overlap in height and the slope rule applies (2.3)
  inCone(T)  = |attacker.heading + A.attackAngle - bearing(attacker -> T)| <= (A.strikeAngle, or fCombatHitConeAngle 35)
               # yaw only, a HALF angle. attackAngle is ignored for a rotating attack. x2 against a corpse

  if attacker has a combat target:  victim = that target if inCone and inReach, else none
  else:                             victim = smallest angle error among loaded actors inReach and inCone
                                    # the player attacker also needs line of sight

  if no victim:                                        # second chance, straight ahead
     ray along the eye vector, length 150 (weapon) | 112 (two-hander) | 64 (fists)
     an NPC accepts the actor it finds only if it is his combat target. The player accepts anyone

  if the Sweep Attack perk entry is on: also hit every actor inReach with a cone twice as wide
```

In plain words: **an NPC's swing can only land on his own combat target**, unless a perk gives him a sweep. That foe
escapes by being too far (body edge to body edge) or outside the arc **at the hit moment**. Where he stood when the swing
started does not count.

### A.4 Turning and commitment

Whether an attacker keeps turning is decided by **two animation graph booleans**, read every actor update [R 0x669760]:

| `bAnimationDriven` | `bAllowRotation` | the engine runs | can he turn to follow the foe | who moves him |
|---|---|---|---|---|
| 0 | 0 | motion driven | yes, at the turn rate below | his path |
| 1 | 0 | animation driven | **no. This is the commitment** | the clip's root motion (the lunge) |
| any | 1 | animation driven, rotation allowed | yes | the clip's root motion |

So there is no commitment setting. The clip and its behaviour graph decide, and an animation mod can change it. Both
booleans can be read at runtime on any actor. Which attacks set them, and when, is F3's main job.

### B. What holds the aim

- The combat controller keeps a list of **aim controllers** and hands the winner's point to the movement controller.
- On each movement update two agents offer a heading. The **aim** offers weight **1.0** if his movement type can strafe,
  else 0.1. The **path** offers weight **0.5**. The highest weight wins.
- A humanoid can strafe, so 1.0 beats 0.5: he keeps facing the foe and the path carries him backwards.
- **Clear the aim and the path's 0.5 wins: he turns and runs.** The engine does this itself in its Flank behaviours, with
  a `CombatDisableAimController`. That is the leading H-M3 candidate (section 6).

## 2. Evidence: the hit test

### 2.1 When it runs
- `HitFrameHandler` slot 1, 0x7B81B0 (id 42828): not dead, then the hit function 0x6B9460 (38603), then attack state 2
  becomes 3. [R]
- The hit function starts with a thread check (0x6D1EE0). On the wrong thread it queues itself (0x655840) and returns. The
  queue runner 0x656F30 calls it again at 0x65786E. Positions are read when it really runs. [R] The delay is probably a
  frame or less. [I]
- Several HitFrame events in one clip are several full tests. [R for the handler, I for which clips do it]
- `AnticipateAttackHandler` 0x7B8240 runs the same pick earlier and tells the victim to consider a block. It does not
  choose who is hit. [R]

### 2.2 Reach, 0x6B5630 (38538) [R]
- Bash state (actor +0xC8, top four bits == 6) gives `fCombatBashReach`.
- Otherwise the equipped weapon of the RIGHT hand (0x70DB20 with 0): `fCombatDistance` times weapon +0x174.
- Otherwise race +0x14C (unarmed reach).
- Times the reference scale (0x2E09C0). Times `fVATSMeleeReachMult` 2 for the player in VATS only.
- `fCombatGiantCreatureReachMult` exists as a setting, but no code reference to it was found.

### 2.3 Distance, 0x851520 (47273) [R]
- Reference positions, centre to centre, minus both body radii (0x8518C0).
- The radius is a cached value in the actor's process, else `boundMax.y * scale`, fallback 16 (0x672F30, 0x694FB0).
- 3D by default. It becomes 2D only when BOTH hold:
  - the attacker's top or bottom lies within the target's height span, and
  - both actors carry movement flag 0x400 (meaning not identified), or this is the single combat-target test and the
    height difference is at least `fAICombatSlopeDifference` 48.
- This is the only height test. The cone ignores height.

### 2.4 Cone, 0x852C30 (47297) [R]
- Heading comes from actor slot 0xA4: the **body** yaw. For an ordinary NPC it is angle Z, not the aim point or the head.
- `attackAngle` is BGSAttackData +0x2C, `strikeAngle` is +0x30, and flag 0x10 at +0x28 skips `attackAngle`.
- The angle is wrapped to 0..180 and compared with `strikeAngle`, so the full arc is twice that number.
- A dead target gets `fCombatDeadActorHitConeMult` 2.
- An unmounted player attacker gets an extra yaw correction. It was not traced further.

### 2.5 The pick, 0x851180 (47272) [R]
- A set combat target (actor +0x104, +0xFC on 1.5.97) is the ONLY candidate. If it fails, the pick returns nobody.
- With none set, it loops the loaded high-process actors. It skips himself, his mount or rider, and the dead (unless the
  attacker is the player).
- **No line of sight test for an NPC attacker in this function.** The player gets one (0x68FD00).
- Before the pick, an actor out of combat that carries a forced target (extra data 0x9D) hits it with no test. [R]

### 2.6 Second chance, 0x6BADD0 (38628) [R]
- Eye vector ray: `fObjectHitWeaponReach` 150, `fObjectHitTwoHandReach` 112, `fObjectHitH2HReach` 64.
- It matters most for short weapons: 150 along the view can exceed a dagger's normal reach. How often it saves a real
  swing is unknown.

### 2.7 Several targets, power attacks, the player
- Several targets: only the perk entry point 50 path in 0x6B9460. It loops all high actors at `fMeleeSweepViewAngleMult`
  2 times the cone. [R]
- Power attacks have no special branch. They differ through their own attack data (angles) and clip. [R]
- NPC and player share the handler, hit function, reach, distance and cone. The player differs in four ways: no single
  target when none is set, a line of sight test, any actor on the ray, and the VATS multiplier. [R]

## 3. Evidence: turning, commitment, lunge

- 0x669760 (37355) reads both booleans from the graph and raises StartMotionDriven, StartAnimationDriven or
  StartAllowRotation when the mode must change. [R]
- Those go to three handlers (0x7B9C60, 0x7B9CD0, 0x7B9D40), which swap the movement controller's whole set of agents
  (vtable 0x18B1460, slots 4, 3, 5). [R]

| Set (builder) | Path Follower | Angle Controller | Animation Driven tweener |
|---|---|---|---|
| motion driven (0x789190) | yes | yes | no |
| animation driven (0x78A110) | **no** | **no** | yes |
| allow rotation (0x78C5A0) | yes | yes | yes |

  [R] With no Angle Controller, nothing outside the clip turns him. The clip's own root rotation still applies.
- **Lunge.** The tweener 0x797ED0 takes translation and rotation from the clip (0x540990), scaled by the actor's scale. [R]
  The combat AI knows it: 0x8A2EE0 (49171) predicts the end point of a moving attack from per-attack motion data before it
  picks it. A moving attack must end inside the combat area, with reach x 0.9 and cone x 1.5. [R]
- **Starting a swing** is stricter than landing one. 0x8A28B0 (49170) uses `fCombatAttackStrikeAngleMult` 0.67 of the
  strike angle. [R]
- **Turn rate.** The combat aim asks for normalized speed `fCombatPathingNormalizedRotationSpeed` 2.25 and acceleration
  `(1 / race.angleAccelerate) * fCombatPathingRotationAccelerationMult` 2 (0x55BCE0). [R]
  - Standing or strafing: 1.25 x the movement type's rotate-in-place run speed (0x11F2D80). [R]
  - Moving without strafing: 1.125 x its rotate-while-moving run speed (0x11F2E30). [R]
  - Which movement type is current during an attack was not traced.
- **Dead band.** Standing still and settled on the foe, he does not turn again until the error passes the race's aim angle
  tolerance, at least `fCombatAngleTolerance` 1 degree (0x11AE090). [R]
- **Tracking data.** The melee aim copies the target's position every 0.25 s, or 0.1 s when the target is the player at
  close range (`fCombatAimMeleeUpdateTime`, `fCombatAimMeleeHighPriorityUpdateTime`, 0x7F6320). [R] A side step just
  before the hit is therefore seen up to 0.25 s late.

## 4. What can be read, and what must be measured

| Input | Source, per foe at runtime |
|---|---|
| reach | weapon record reach, race unarmed reach, reference scale, the settings by name |
| angles | the current attack data while he swings, the race's attack data map before that |
| heading, position, combat target | the actor |
| commitment, live | graph booleans `bAnimationDriven` and `bAllowRotation` |
| body radius | bound max Y times scale, or the cached process value |
| turn rate | the current movement type, race angle acceleration and tolerance |
| **only on the Deck** | time from swing start to HitFrame, the span in which he cannot turn, the lunge distance, per attack clip |

### What F3 must measure
1. Per attack: times of swing start, each HitFrame and the end, with both graph booleans sampled every frame. This gives
   the commitment span.
2. Heading rate inside and outside that span, against 1.25 x rotate-in-place run.
3. Displacement from swing start to HitFrame with no path running (the lunge).
4. At each HitFrame: centre distance, both radii, height difference, angle error, strike angle, landed or missed. Check
   the rule in section 1 against it.
5. Hits the rule says should miss. Those are the second-chance ray, a sweep, or an error in this note.
6. Whether an NPC in combat ever hits someone who is not his combat target.

### What K2 should model
1. Test at the hit moment, on live positions, against the swing's target only.
2. Distance: `centre distance - radii <= reach`. Today it is `Dist > Reach x 1.2` with a flat 70 for both bodies
   (`World.h:538`, `World.h:1258`). The engine has **no 1.2 slack**. For a sword (reach 1.0) the simulator allows about 238
   units centre to centre. The engine allows 128 plus the two radii.
3. Arc: miss when the angle error exceeds the strike angle. The simulator has no arc, so a side step never works today.
4. A commitment span per attack in which heading is frozen, then the turn rate. Until F3, label both as placeholders.
5. Move the attacker by the lunge before the test.
6. Aim data up to 0.25 s old.
7. Unarmed reach has a floor of 96 in the simulator. The engine has none.
8. Walls: the engine's NPC pick has no line of sight test. Keep the simulator's wall rule as a labelled MODEL choice, or
   have F3 check it.
9. No multi-target hits without the sweep perk.

## 5. Evidence: what holds the aim

**The aim list** [R]
- CombatController +0x50 holds the list and +0x78 the current winner. The selector is 0x55BCE0 (33274).
- With a winner it calls 0x693FA0 (37834) at 0x55BEE6, which sets the aim point. With no winner, or when the winner has
  flag 0x10 (disable aim), it calls 0x694110 (37839) at 0x55BEF0, which clears it.
- Order of precedence (0x7F5570): flag 0x40 first, then priority, then smaller flags. On a tie the first added wins.

| Aim source | Priority |
|---|---|
| dodge a threat | 1 |
| watch or track target, advance, chase, stalk, close and ranged movement, face angle, **Flank's disable aim** | 2 |
| melee attack, wait behind cover | 3 |
| melee attack when the foe is near (reach + 128) | 5 |
| projectile aim | set by its caller. Only this class was seen setting flag 0x40 (0x7F74F0, together with its shot offset) |

**The weights** [R]
- Aim: `MovementAgentActorState` planner slot 2, 0x11AE090. Weight 1.0 if all four strafe speeds are above zero, or if the
  aim is at least `fBackPedalAngle` 160 degrees off the travel direction. Otherwise 0.1.
- Path: 0x1228830 offers 0.5 with a "face the way I go" marker. The arbiter is 0x1208670 (92401), highest weight wins.
- `bFacePathVector` 1 resolves the marker to the path direction.

This fits the field result: every return sample was a backpedal at 177 to 180 degrees, 60 to 193 units a second
[M, `tight-movement-plan.md` 3].

**Open point.** Harbinger refuses new melee attacks while a strict order travels (its `APMF_API-REFERENCE.md`, ch.24). So the
holder on the way may be a priority 2 tracker rather than the melee aim. [I] The fix must beat both.

## 6. H-M3 candidates (turn and run)

Candidates only. None may be built before the probe below has seen its path run.

| # | Seat | What else goes through it | Holes |
|---|---|---|---|
| **C1** | Add the engine's own `CombatDisableAimController` (vtable 0x18C5A08, constructor 0x7F51C0, flags 0x11) to his combat controller for the order's life, remove it at the end | Only this actor's combat aim. Nothing global | Flank's priority 2 loses to melee 3 and 5, so it needs more than 5. Projectile aim's flag 0x40 beats any priority, so it needs that flag too, or ranged held. Package procedures bypass it (below). It is a combat object with a save factory, so it may be written into a save: remove it before saving |
| **C2** | The call at 0x55BEE6: for an actor under a travelling Disengage order, call the clear instead | Every combat aim source, all classes, in one place | Package procedures bypass it. The same call serves every fighting actor, so the per-actor gate must be exact. The selector acts only when the winner changes or refreshes, so the turn can start up to 0.25 s late |
| C3 | The aim agent's offer, 0x11AE090: weight 0 for this actor | Every aim source, packages included. The most complete deny | Runs for every moving actor on the movement path. The rest of the engine still believes he is aiming (query slot 0x11AE4D0) |
| C4 | The set-aim entry 0x693FA0, refused for this actor | Combat and packages | Also used by package magic, weapon and shout procedures, whose waits may depend on it. Needs one explicit clear at the start |
| not advised | Suspend each controller (flag 0x2), or clear the aim every tick | | New controllers keep appearing, and it fights a 0.1 to 0.33 s refresh. It would mask a failure |

**Recommended to probe first: C1, with C2 as the fallback.** C1 is the engine's own way and touches one actor.

Outside C1 and C2 [R]: direct callers of 0x693FA0 at 0x350840, 0x47C650, 0x487CB0 (UseMagic), 0x48A470 (UseWeapon),
0x6ED080, 0x6F20A0, 0x9EA410. Whether any of them runs for a follower in combat is not known.

With any of them:
- **Attacks and casts must be held.** Aim is one facet of an attack. An animation-driven swing also ignores the path
  completely, because that agent set has no Path Follower. A flee starts only after the current swing ends.
- He turns his back. Blocking and warding stop covering him.
- Restore the aim on arrival, on release and when combat ends.

### What a passive probe must see first
1. During return travel: the class (vtable), priority and flags of the winner at CombatController +0x78. This names the real
   holder.
2. The same for a vanilla NPC in Flank: a disable-aim winner together with heading equal to travel direction. **This is the
   proof that clearing the aim gives turn and run.** If heading does not follow travel there, C1 and C2 are dead.
3. Whether the follower's movement type can strafe, and his forward run speed against his backward speed.
4. Whether any direct caller of 0x693FA0 fires for him while an order runs.
5. The graph booleans at order start, to size the wait for a swing to end.

## 7. The three runtimes

All setting defaults in this note are the same in the three binaries [R].

| Function | 1.6.1170 | 1.5.97 | 1.7.104 |
|---|---|---|---|
| HitFrameHandler slot 1 | 0x7B81B0 | 0x7211B0 | 0x7CCCC0 |
| hit function | 0x6B9460 | 0x627930 (sweep in 0x62B870) | 0x6CBEE0 |
| pick | 0x851180 | 0x7BA290 | 0x866260 |
| reach | 0x6B5630 | 0x623F10 | 0x6C80B0 |
| distance | 0x851520 | 0x7BA630 | 0x866600 |
| cone | 0x852C30 | 0x7BBB50 | 0x867CA0 |
| second-chance ray | 0x6BADD0 | 0x629090 | 0x6CD850 |
| graph booleans | 0x669760 | 0x5D8680 | 0x67C210 |
| animation driven / allow rotation | 0x7838B0 / 0x783920 | 0x6EE1A0 / 0x6EE210 | 0x796760 / 0x7967D0 |
| aim selector | 0x55BCE0 | 0x500310 | 0x563B50 |
| its set / clear calls | 0x55BEE6 / 0x55BEF0 | 0x500479 / 0x500483 | 0x563D56 / 0x563D60 |
| aim agent offer | 0x11AE090 | 0x10B8AE0 | 0x11CA920 |
| path offer (0.5) | 0x1228830 | 0x112E090 | 0x1245E80 |
| heading arbiter | 0x1208670 | 0x110FFF0 | 0x1225280 |
| CombatDisableAimController vtable | 0x18C5A08 | 0x167E328 | 0x1943FA8 |

How each was checked:
- **1.7.104**: hit function, pick, reach, distance, cone, selector, melee aim and the two mode functions match 1.6.1170
  instruction for instruction (mnemonics and structure offsets). The aim agent, arbiter and ray differ slightly. In the
  aim agent and the path offer the weights were read again and are the same.
- **1.5.97**: pick, reach, distance, cone, the selector's set / clear choice, the aim agent and the path offer's weight were
  read and follow the same rule. The hit function, ray, arbiter and mode functions were matched by their settings, vtables and shape, not read line
  by line. Actor offsets are 8 lower.
- The three agent sets of section 3 were read on 1.6.1170 only.
