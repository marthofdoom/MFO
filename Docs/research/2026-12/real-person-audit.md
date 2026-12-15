# Real-person audit of MFO (principle 13), 2026-12-15

Read-only audit against CLAUDE.md principle 13: for every step, is this how a capable, well-informed person would act, given the WIDE set of options (every player verb, every Harbinger facet, runtime-detected mods). Classes only tint. Method: MAP.md and file:line reads, Docs/STATUS.md, the 2026-11 and 2026-12 research docs, the Harbinger repo (APMF_API.h, Docs/FACETS.md, STATUS.md). Disk log: `_agentlogs/mfo/real-person-audit.md`.

How to read it. "Classes-OFF" = matters for a player without the classes add-on (marth's priority). Size S under a day of agent work, M one slice, L several slices or a new mechanism. Nothing here is new design that marth ruled against. Where a row touches a ruling it says so. Evidence is from code read, not from field logs, so every "never" means "no caller or no candidate found by grep and a read of the named site". Marked UNVERIFIED where the engine side was not checked.

## What MFO already does well (coverage, one line each)

- Combat choice is a real utility brain: about 100 considerations, 25 action families, burst-aware heal timing, foe element resists, taunt chance, control worth, overkill (`iaus/Core.h:44,100`, `iaus/Catalogue.cpp`).
- Target facts are rich: foe on me, on the player, on an ally, casting, blocking, helpless, fleeing, downed, chase waiver (`iaus/Snapshot.h:301`).
- Spell choice reads real damage, rider effects, area census so he never hits a bystander, summon limits, hand cost of a concentration buff (`iaus/SpellWorth.cpp`, `iaus/AreaActors.cpp`, `HandLost`).
- Potions: restore, resist by the foe's element, fortify by worth-the-gold, regen, invisibility, per-type stock rules (`iaus/PotionBuff.h`, `ConsumableWorth.h`).
- Hide, disengage, back off, quiet step to a strike for sneak classes (Concealment, G2, G3, batch I).
- Weapon, shield, torch, jewelry and silver choice through Harbinger equip authority with a jewelry usefulness score (`cast/EquipWeigh.cpp`, `logistics/EquipAuthority.cpp:700`).
- Looting is need-driven by IAUS with crime pre-checks, lockpicking by the engine's own odds simulation with the animation, steal follows loot, carry weight respected (`logistics/Lockpick.cpp`, `Steal.h`, `LootTake.cpp:40`).
- Town: sell to the best payer, restock, tomes, tempering at the wheel, temple blessing, inn meal and bed, all with Harbinger animations, off-screen simulation and an NPC-first shop model (`ErrandRest.cpp`, `ErrandSmith.cpp`, T1 `TownPlan.cpp`).
- Social: rapport sharpens decisions, unlocks slots, biases Confidence and Assistance, and focus on the player's target (`Catalogue.cpp:534`, `RapportBias.h`).
- Staying with the player: catch-up after fast travel and load doors (`FollowerCatchUp.cpp`).

## Ranked table (most impactful first)

| # | Area | Gap (a real person would...) | Fix class | Size | Classes-OFF |
|---|---|---|---|---|---|
| 1 | 2 | Position himself: cover, flanking, line of fire, not stand in the open. The whole movement pass (`iaus/MovePass`, `Spots`, `EnvQuery`) has NO caller in the DLL, M-1 only builds the strict-order sender | [MFO] M-2 plus [HARBINGER] strict orders (exist, ABI 48) | L | yes |
| 2 | 3 | Drink a cure when poisoned or diseased, and a water breathing potion before going under. All three kinds are catalogued and never candidates | [MFO] | S | yes |
| 3 | 3 | Apply a poison to his weapon before a fight. He loots and carries poisons (`LootNeed.h:141`) and never uses one | [MFO] (engine write UNVERIFIED) maybe [HARBINGER] equip or idle | M | yes |
| 4 | 2 | Flee when hurt and outmatched. The flee run needs the class tree ON (`Candidates.cpp:617` `gate.treeOn`) so a classes-OFF follower never runs to a hidden point | [MFO] gate change | S | YES (fixed on fix/classless-flee 2026-12-15: the flee no longer reads gate.treeOn; Disengage::FleeWanted) |
| 5 | 3 | Eat food as supplies: heal over time, keep stamina up, eat when not in town. Food is carried and valued and "IAUS does not eat yet" (`LootNeed.h:139`) | [MFO] plus ch.9 Eat package exists | M | yes |
| 6 | 2 | Step back, close on the healer or the player, bash a caster, raise the guard. Roads are built but INI default OFF (`Config.cpp:505`) or never set (`regroupRoad` has no setter) | [MFO] field-proof then default ON, [HARBINGER] exists | S each | yes |
| 7 | 1 | Use his Voice: shout and power when the fight asks (Unrelenting Force at 3+ foes, Fire Breath, Dragonrend on a flying dragon, Slow Time). Not built, G8 is a todo row (`classes/ClassTable.cpp:67`) | [HARBINGER] ch.14 is arbitration only (`FACETS.md:1272`), needs an execution facet, then [MFO] | L | yes (any follower with a shout, Dragonborn mods) |
| 8 | 5 | Change gear for the fight: fire or frost resist piece against a known breather, a ward-boosting piece before a mage fight, waterbreathing amulet to swim. Worn set is chosen once by rating | [MFO] decision, uses ch.17 declare | M | yes |
| 9 | 3 | Recharge a drained enchanted weapon with a soul gem, or swap off it. No charge awareness found | [MFO] (engine call UNVERIFIED) | M | yes |
| 10 | 7 | Hand a spare potion to the player or a downed friend, at high rapport. Nothing gives potions to the player | [MFO] RemoveItem to player, optional [HARBINGER] idle | M | yes |
| 11 | 10 | Anticipate the player at high rapport: buff the player before a big fight, pre-heal, follow his line of sight, call out an enemy he has not seen. Rapport today = sharper scoring, slots, confidence, focus | [MFO] | M | yes |
| 12 | 9 | Rest when the player rests: eat, sit or sleep at a camp, not stand idle for hours. Inn only works in town | [MFO] plus [HARBINGER] ch.9 Eat/Sleep/Sandbox (exist) | M | yes |
| 13 | 8 | Steal before buying, buy buff potions, route by price. Rulings say steal-before-buy is the stealing round, buff buys not built (`town-redo-plan.md` rows 8, 10) | [MFO] T2..T5 | M | yes (already planned) |
| 14 | 7 | Brew potions from the ingredients he finds at an alchemy table, cook at a pot. Ingredients score 0 and are not even looted (`LootNeed.h:550`) | [MFO] effect plus [HARBINGER] ch.9 Activate (the smith stop is the pattern) | L | yes |
| 15 | 1 | Know a foe's special danger: paralysing or poisoning touch, stagger giants, breath, a necromancer behind his summons, a totem. No summoner or archetype reading in the snapshot | [MFO] | M | yes |
| 16 | 1 | Sensible target order: kill the healer or summoner first, break off from a fleeing foe he cannot catch, leave neutral or yielding actors. Partly there (fleeing, downed, helpless flags) | [MFO] weights, sim-tuned | M | yes |
| 17 | 4 | Read scrolls and tomes of spells he lacks, enchant a gear piece, use a staff he finds. Tomes bought, scrolls ruled by Q36 | [MFO] | S | partly |
| 18 | 9 | Know which doors lead where: open an unlocked door to reach loot, pick a locked chest-room door (LP-M2). Doors are not admitted (`Lockpick.cpp` "a chest, not a door") | [MFO] LP-M2 | M | yes |
| 19 | 2 | Swim and ride sensibly: use water breathing when the player dives, mount when the player rides. Followers only skip catch-up when mounted | [MOD] mount frameworks detected at runtime, [HARBINGER] Travel | M | yes |
| 20 | 6 | Pickpocket a mark the player points at, or lift a coin from a sleeping NPC. Cut by ruling (pickpocket cut, 11-02) | none, do not build | none | n/a |
| 21 | 9 | Use furniture, read a skill book, sharpen at a grindstone outside town (smith stop only runs in a town trip) | [MFO] plus ch.9 | M | yes |
| 22 | 4 | Dual cast a big spell, cast on the move, ready a ward before a mage's charge ends. Dual cast not seen in IAUS | [MFO]/[HARBINGER] cast flags (UNVERIFIED) | M | partly |
| 23 | 7 | Sell smartly across towns, remember who paid best, hold goods for a better merchant (memory over time, vision pt 6). Town restock memory is session-only | [MFO] needs a co-save record, tier A | L | yes |
| 24 | 11 | Needs beyond supplies: hunger, sleep, social contact, safety, wealth. Today only supplies and the inn | [MFO] a general needs model, see area 11 | L | yes |

(24 rows. Row 20 is a no-build record so the next audit does not re-propose it.)

## Per-area sections

### 1. Combat choices and target picking
Person: picks the foe that matters (the caster, the healer, the summoner, the one on a friend), knows what a creature does (a frostbite spider poisons, a giant staggers, a wraith needs magic), opens with the right tool, uses his Voice.
MFO: strong scoring (`iaus/Core.h` Family and Cons lists, `Candidates.cpp:391-415`), shout used only as a foe-spell read (`Candidates.cpp:168`). Nothing reads a summoner link or an archetype danger.
Gaps: rows 7, 15, 16. The Voice is the largest: `ClassTable.cpp:67` has `todo.act.shout (G8)`, Harbinger `kIntent_ShoutPower` records the owner and "makes no equip write" (`FACETS.md:1272-1292`), `APMF_API.h:195`. A missing engine action is a Harbinger ask: a shout-fire execution facet (select, cast, cooldown read) is the ask. Classes-OFF: any follower who knows a shout (Dragonborn-style mods, LoreRim) benefits.

### 2. Positioning, movement, retreat, flee, hide
Person: takes cover, spreads out, does not stand in a doorway, gets behind the tank, runs to the healer when hurt, backs off from a brute.
MFO: the pass exists (S1 to S5, `iaus/MovePass.cpp`, `Spots.cpp`) but `grep` finds no caller outside `iaus/` (the plan `m1-move-order-adoption-plan.md` says M-1 "ships no player-visible tactic"). Live pieces: hide and flee through Concealment, back off, quiet step (`Candidates.cpp:604-640`). Bash and give-ground roads default OFF (`Config.cpp:505-506`), `regroupRoad` is read (`Generate.cpp:345`) but nothing sets it, Light and decast roads likewise.
Gap: rows 1, 4, 6, 19. Row 4 is the one that is a plain decision change: flee requires `a_out.gate.treeOn` (`Candidates.cpp:617`), so a follower with no class never flees to a hidden point. Check against ruling Q63 (11-10: tree OFF = no class restrictions). The flee line is a class-free survival act, so I read this as a bug against Q63, not a ruling.

### 3. Healing, buffs, potions, poisons
Person: cures what ails him, uses a poison on the blade, eats, drinks water breathing before a dive, shares with a friend.
MFO: restore, resist, fortify, regen, invisibility are candidates. `Generate.cpp:497` says "waterbreathing, cure_* catalogued, never a candidate (nothing in the snapshot says he is under water, poisoned or diseased)". But `SelfStatus::Poisoned` exists (`SelfStatus.cpp:102`) and a test of its callers shows only the gambit condition reads it (cure_* have no IAUS family, `PotionBuff.h:39`). Poisons: `LootNeed.h:105,141` carry target 3 for weapon users, no apply anywhere (`grep apply.*poison` empty). Food: valued and carried, never eaten in the field.
Gaps: rows 2, 3, 5, 9, 10. For poison application the engine route is UNVERIFIED (NPC `EquipObject` of a poison onto the wielded weapon vs a player-only menu path). Tell the coder to disassemble first (principle 5, 6). Shared reader rule (principle 12): add the new kinds as rows next to the buff kinds, one reader.

### 4. Spells and casting choices
Person: matches school and element to the foe, saves magicka, pre-wards, uses a staff or scroll when low.
MFO: spell worth by damage and rider, area safety, summons, wards, scroll candidates (Family::Scroll), staff charge veto. Good.
Gaps: rows 17, 22. Dual cast and "learn from a spell tome he just found" (tomes are bought and auto-learned via `logistics/Cast.cpp` but the loot side does not rank them) are small. No evidence of a cast on the move. UNVERIFIED which cast flags allow dual cast.

### 5. Equipment choice and swaps
Person: swaps for the situation.
MFO: worn set by rating, jewelry by enchant usefulness vs his skills (`EquipAuthority.cpp:700-740`), silver switch, shield top-up, torch, weapon posture by posture trade. No per-fight gear swap and no enchant-charge read.
Gaps: rows 8, 9. A fire dragon fight is exactly where a person puts on the resist piece. The data exists: `Combatant.incomingAv` already holds the foe's element (`Snapshot.h:340`), used for potions only. One reader, two consumers (principle 12). Declare through ch.17 or ch.26 (both exist).

### 6. Looting and stealing
MFO strong (rows in the coverage list). Gaps: none new above the rulings. Pickpocket was cut by ruling, row 20 records it. Ingredients are not looted at all because "no use, no sell road" (`LootNeed.h:550`), that follows from row 14.

### 7. Logistics: carry, storage, selling
MFO: carry weight, off-class storage chest, per-class tables, sell loops with keep guards.
Gaps: rows 10, 14, 23. Memory over time (who paid best, restock history) is session-only by design ("session-only ledger", T1), so a save and load forgets it. A co-save record is tier A and not a classes-OFF blocker, park it.

### 8. Town errands
T1 is merged (`logistics/TownPlan.cpp`, `iaus/TownNeed.h`). The plan's T2..T5 and the stealing round cover steal-before-buy and buff buys (row 13). Not duplicated here. Additional person-level notes for the T2 brief: a real person checks what a merchant has before walking there (one shop read per visit, NPC-first model already does this), and buys for the next trip's known destination (needs a hint from the player, so out of scope).

### 9. Rest, idle, travel, doors, locks
MFO: inn, temple, smith in a town trip, catch-up after travel, chest locks with the real minigame odds, doors blacklisted on town runs.
Gaps: rows 12, 18, 21. The ch.9 packages (Eat, Sandbox, Sleep, Activate) already run inside the inn stay, so the field version is a new trigger (player rests, waits, or sits at a camp) over an existing road. Doors: `Lockpick.cpp` header says chests only, LP-M2 for doors is not built.

### 10. Rapport effects
Today: sharper scoring with rank (`Catalogue.cpp:534`: rank I randomises more, rank V least), combat slots, Confidence and Assistance bias, focus on the player's target. All reflect ruling Q33 and Q35.
Gap: row 11. "So well informed at high rapport" reads as anticipation of the player, not only as fewer mistakes. Candidates: buff the player before a fight he is walking into (the player's stance and a visible foe), heal the player earlier, warn of a foe the player cannot see through a bark or a head-track (ch.5 Headtrack and ch.12 Idle exist). Each is one candidate or one reader.

### 11. What would not generalize to all NPCs
Evidence of follower-only coupling, each with the generalizing step:
- "Ally" means the party: `Combatant.targetIsAlly` "a party member other than the follower and the player" (`Snapshot.h:314`), `healer` "party member" (`:325`), area census treats `IsPlayerTeammate` as the ally kind (`AreaActors.cpp:51,71`). All-NPC: ally = relationship and faction read from the actor.
- Roster scheduling: the combat scan and tick run over `Followers`. All-NPC: a loaded-actor census with a distance budget (vision pt 8).
- Rapport is per-follower and earned by fighting with the player. All-NPC: a relationship record per pair, rapport as one instance.
- Town trip is "the player enters a town". All-NPC: the same planner keyed by the actor's own home and needs.
- Needs: only supplies. No hunger, sleep, safety, social contact, wealth (row 24). `TownNeed.h` and `LootNeed.h` are the seed, both already pure and actor-agnostic in shape (they read the actor's inventory and tables), which is good.
- Morality as cost: followers "never commit detected crimes" is a hard pre-check (`Steal.h`). All-NPC: a score term by morality and witness chance, with the pre-check kept as the floor.
Fix class [MFO] design, size L, record only. This is not a classes-OFF item.

## Notes on rulings checked
- Q33 (no emergency exemption for low-rapport randomness): row 11 does not touch it.
- Q63: row 4 appears to contradict it, see area 2.
- Pickpocket cut, followers never commit detected crimes (11-02): row 20 and row 18 stay inside the witness pre-check.
- "Fix in Harbinger, not MFO" for engine actions: rows 3, 7, 19 name the Harbinger facet to ask for.
- "Animations required for ALL actions": any row that hands over an item (row 10) or applies a poison (row 3) needs an idle or package, not a bare inventory write.
- Gate the source, not the output: rows 2, 3, 5 add inputs to the existing scorer, not overrides.

## Unverified items for the reviewer
1. Poison application: whether `EquipObject` of an AlchemyItem poison on an NPC applies it to the wielded weapon (row 3).
2. Whether any non-IAUS path (gambit rows, a Harbinger potion allowance) already drinks cure potions for a poisoned follower, I only checked IAUS candidates and `SelfStatus` callers (row 2).
3. Whether flee for classes-OFF is deliberately served by Retreat instead of Disengage (row 4).
4. Dual cast and recharge engine calls (rows 9, 22).
5. That no caller of MovePass exists in the shipped DLL: I grepped `native/` outside `iaus/` and `selftest/` only.

## Coordinator verification (2026-12-15)

- Row 4 CONFIRMED: `iaus/Candidates.cpp` flee = `!sneakClass && gate.treeOn && disengage && hp <= kFleeHealthLine && Threatened`. With the class tree off no follower flees to a hidden point. Retreat (backing off) is a separate family and still runs, so this is a missing flee, not a missing step back.
- Row 2 CONFIRMED: `iaus/Generate.cpp` buff block says "waterbreathing, cure_* catalogued, never a candidate (nothing in the snapshot says he is under water, poisoned or diseased)". The gap is the snapshot (the engine knows his active effects and his water state), not the engine.
- Row 1 CONFIRMED in shape: outside `iaus/` and `selftest/` the DLL names MovePass only in the Harbinger API enum. This matches the plan: positioning is the M-1/M-2 slices plus the tactics stage.
- Row 20 CORRECTED: pickpocket is NOT cut. The 11-30 ruling ("stealing follows looting") says pickpocket comes later. It belongs to the stealing round.
- Row 3 and row 9 (apply poison, recharge an enchanted weapon): whether the engine does this for an NPC is unverified. If the engine has no NPC road, it is a Harbinger ask, not a limit (principle 13).
