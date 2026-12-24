# The game's own weapon search of a fighter without a weapon

Slice F5-R3 of the iaus-five plan, 2026-12-24. READ = seen in the disassembly of our own executables, INFERRED = concluded from it, UNKNOWN = open.
Nothing here was observed running yet: the self-test `arm.search` (Docs/SELFTEST.md section 16) is there for that.

## Where it is

| What | 1.6.1170 | 1.5.97 | Mark |
|---|---|---|---|
| Builder of the behaviour tree "AcquireWeapon". The plan named this address as the search; it only builds the nodes | id 47595, `0x8627C0` | tree vtable id 265819, builder NOT looked up | READ |
| The search: node `CombatBehaviorFindWeapon`, node vtable | id 212262, `0x18D99D0` | id 265838, `0x1692F60` | READ |
| ... its enter: walks the loose weapons and scores them (reached from vtable slot 2 in both) | id 47587, `0x8610C0` | id 46345, `0x7C9A40` | READ |
| ... its update: hands the winner to the tree's context (vtable slot 4) | id 47676, `0x865000` | id 46346, `0x7CA530` | READ |
| The pick-up: node `CombatBehaviorAcquireItem`, update | id 47592, `0x8620E0` | NOT looked up | READ |
| Search radius | id 50695, `0x8DD510` | NOT looked up | READ |

## What it does (1.6.1170)

1. The tree (READ): Repeat > context > sequence: **Find Weapon**, take the movement resource, then in parallel (aim off + **Move to Weapon**), then take
   the action resource, **Acquire Weapon**, if wanted Acquire Ammo, and a 0.01 s idle. It hangs as "Acquire Weapon Link" beside the movement selector, so
   it competes with ordinary fight movement and is no part of attacking (INFERRED from its place).
2. The candidates (READ): references of form type weapon that lie loose around him, radius 512 to 2048. Dropped: not playable, bound, forbidden for his
   race (id 37519), outside the area of the fight (id 33261), a score under 1.5 times that of the weapon he has, and a bow with no arrows within 384.
3. No test of ownership was seen in that loop (READ of the loop; a test in a callee is not excluded: INFERRED that a foe takes owned weapons).
4. The choice (READ): each candidate is 0x38 bytes (weapon handle, base, count; ammunition handle, base, count; score at +0x30) with a path request at
   +0x18. The winner is copied to `CombatBehaviorContextAcquireWeapon`: weapon handle +0x00, ammunition handle +0x18, path +0x30.
5. **Where it is kept (READ): on the behaviour thread's own stack** (thread-local block +0x6A0, stack at +0x128). Another thread cannot find or read it
   safely. A read would need a seat inside the node (a new hook), which this slice does not make. So the log has no line for "the search chose X".
6. The pick-up (READ): the node starts an animation action (`BGSActionData`, `0x7F92D0`, argument 9) with the weapon as its target, uses the weapon
   (ActivateRef, id 19796) at the moment the clip says so, and ends with the clip. So the game HAS an animation for it. Which clip plays in a given
   animation set is UNKNOWN until seen.

## What can be seen without a hook

His distance to the weapon every frame (when he set off: INFERRED from his feet), "used" (`TESActivateEvent`), "changed owner"
(`TESContainerChangedEvent`), "equipped" (`TESEquipEvent`), his animation events between reaching the weapon and having it, and his first blow.
`arm.search` logs these for one bandit, three times. For a follower to do the same on purpose, the pick-up action is the thing to reach (a Harbinger
ask); the search itself need not be copied.

## Open

- UNKNOWN: how often the game enters this branch in a real fight, and the conditions above it in the movement selector.
- UNKNOWN: whether a loaded animation mod removes or replaces the clip.
