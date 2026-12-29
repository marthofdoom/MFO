# MFO — Changelog

Versions are immutable once released. Bump `VERSION` for every build that
reaches the game.

Newest first. Header form is `## vX.Y.Z -- Title`.

## v2.11.11 -- Enchanted gear and Marth's Enchanting Overhaul

This is a small release on top of 2.11.10 with one fix. It matters if you also use Marth's Enchanting Overhaul (MEO). Without MEO nothing changes. The Harbinger you need is the same as for 2.11.10. The saves are unchanged.

- **Followers no longer lose enchanted gear in their storage chest when MEO is installed.** A follower puts gear his class can't use into MFO's hidden chest. MEO turns some enchanted pieces in a chest into the plain piece and a gem, and then MFO could not find the piece again. Followers now carry their enchanted pieces instead, and MFO does not sell a piece because it can't be stored.
- **Spare copies.** With MEO, a follower sells a spare copy of such a piece only if none of the copies has anything special about it. Otherwise he keeps them all.
- **Pieces that are already stuck.** If MFO still has a record of the piece and can tell which one is his, he gets it back when he needs it, or when you remove him from the roster. The old enchantment and any tempering are gone from it. If MFO can't tell, it moves nothing and says so in the log. Pieces that an older version had already given up on can't be found again.
- **How this was checked.** I found this by reading the code of both mods and tested the rules outside the game. It has not been seen in the game yet.

## v2.11.10 -- Skyrim 1.6.1179 (GOG) support

This is a small release on top of 2.11.9. On GOG it needs Harbinger v0.20.6, which adds the same support on its side. On the other versions v0.20.5 still works. The saves are unchanged.

- **MFO now runs on the GOG version of Skyrim, 1.6.1179.** You need the Address Library for that version (`versionlib-1-6-1179-0.bin`) and the GOG build of SKSE 2.2.6. It is the same MFO file for every version, there is no separate GOG download.
- **How this was checked.** The GOG and Steam executables were compared function by function. Everything MFO hooks, calls or reads is the same code at a new address, so each address got its own checked entry for GOG. It has not been run on a GOG install yet. If something is off there, send me MFO.log and APMF.log.
- The other supported versions (1.6.1170, 1.5.97 and 1.7.104) use the same addresses as before.
- **A possible bad read when picking an action is closed.** I found it in the code, not in a crash report. If a follower had choices but none of them could be picked, and nothing was running, MFO read past its own list. Now he waits for the next look.

## v2.11.9 -- Casters get their spells off

This is a real release on top of 2.11.8. It needs Harbinger v0.20.5 (unchanged). The saves are unchanged.

- **A spell that never starts no longer holds the caster.** Some spells were picked and claimed, and then the game never began the cast, while every other spell waited behind them. A cast that has not started is now released: after 4 seconds for a spell the game can't start through Harbinger yet, which is then left out for the rest of the fight, and after 6.5 seconds for any other spell, which is left out for the fight on that foe only after it fails twice in a row.
- **Control spells are judged on the effect that counts.** Turn Undead, Calm, Fear, Frenzy and Rally spells are not picked against a foe whose level is too high for them, even when another effect on the spell would still land. Turn Lesser Undead is no longer aimed at a Draugr Deathlord.
- Turn Undead, Banish, Command, Stagger, Disarm and Paralyze spells still can't be started through Harbinger. They get one try a fight and then step aside. Harbinger support for them is planned.

## v2.11.8 -- Retuned against the new oracle

This is a real release on top of 2.11.7. It needs Harbinger v0.20.5 (unchanged). The saves are unchanged. Only the tuning files change: no code changes since 2.11.7.

- **Every tuned class is retuned** in the sim against the new oracle, which may try as many plans as it likes but only with the class's own abilities. The fifteen tuned cells (melee, ranged, mage and their off-class rows, knight, warrior, mercenary, archer, thief, evoker, conjurer, healer, warlock) ship their new values as defaults.
- **The sim's damage now comes in bursts like the field's,** and the survival targets for each class are set from what the oracle achieves, not from fixed numbers. The healer's old "heal at 60%" target is gone: the oracle heals at about 70%.
- The other classes still run on the shared defaults. They get their own tuning round next.

## v2.11.7 -- Looting fixed, heals land in time and casters stop stuttering

This is a real release on top of 2.11.6. It needs Harbinger v0.20.5 (unchanged). The saves are unchanged: no new co-save record and no new layout.

- **Heals see bursts coming.** A single hit can take a third of a follower's health or more, and the old danger read could not see it. A follower now tracks the biggest burst he took lately and how many more like it would put him down. One more burst from down counts as dying, so the heal comes before the hit, not after it.
- **Real incoming damage.** The danger read now counts the damage actually taken, so a heal running on someone no longer hides that he is still being hit. Party heals and buffs are not counted as damage.
- **Allies get the dying fallback too.** An ally under 25% health is treated as dying for heal choice, the same as the healer himself.
- **Looting works again.** Loot was being marked as blocked whenever a follower stalled for a moment on the way (a bump into a teammate or the player, or a path re-plan), and a whole cone of loot behind that spot went with it, until the area unloaded. Now only a real obstacle on the way (a locked door or a gate) blocks loot, and only that item. A stall with nothing in the way is a retry, and a follower who truly cannot make ground gets the stuck rescue. Blocks also lift when something real changes. Coin, museum items and potions on bodies are taken again.
- **A follower waits for the guard check on the spot** instead of wandering off with the item still on the floor. The check is asked when he sets off.
- **No more spell stuttering.** A cast claimed on a foe he can't see is released after 4 seconds, and he keeps moving to get a line on the foe. Heal claims stay fresh while they run and no longer flap at the edge of the heal radius. A buff no longer steals the hand of a buff that is charging.
- **Approaches the engine drops are retried closer,** and stop after three drops instead of looping.
- An Evoker still heals later than a healer class. That is his school, by design.

## v2.11.2 -- Heal, cloak and caster fixes, mages stay on spells, thieves steal by need, quieter looting

This is a real release on top of 2.11.1. It needs Harbinger v0.20.2 (ABI v45, unchanged). The saves are unchanged too: there is no new co-save record and no new layout, so the 2.11.1 save note still applies and nothing new is added to it. The Classes add-on alpha v1.0.1 pairs with this release.

- **Heals no longer stall while the combat AI is inactive.** A heal claim used to wait for a combat controller that Harbinger builds inactive at first, so a follower sat on a heal for 3 to 9 seconds with no cast. Heals now use the direct road until the AI is live.
- **No second-hand heal beside a live one.** A second heal claim for the other hand queues behind the first instead of stacking on it.
- **A heal he can't see is released and re-picked.** A heal held through a target he can't see is released after 2 seconds and not claimed again until the target is in view.
- **The cloak thrash is fixed.** Frost Cloak and Flame Cloak swapped the left hand 22 times in 10 seconds with no cast. A cast that has just been picked and not fired now holds its hand against anything but a heal. Frost Nova no longer holds the left hand for 3 seconds after it fires.
- **A buff or debuff that would only replace one is never picked until it runs out.** The follower reads the game's own replace rules for each magic effect, so a weaker or equal buff already on the target is left alone. It works the same for spells, scrolls, staves and proxy spells. Illusion and control debuffs on foes follow it too. Damage over time is never blocked.
- **Casters stay on spells.** A follower of the Mage line (Evoker, Warlock, Wizard, Arch-Mage and the rest) no longer draws a dagger and charges in while he can pay for an attack spell. The dagger comes back only when his magicka can't pay or his book has no attack. The posture weapon is taken out again when the fight ends, and his own weapon and shield come back.
- **Close spells only when he would survive closing.** A touch spell, a concentration spell or a short range spell is refused unless he would outlast the foes who are hitting him while he closes. Frostbite counts as ranged. His back-off distance comes from his ranged spells while a close one is refused.
- **Damage casters rank attacks above buffs.** An Evoker, Warlock, Wizard or Arch-Mage never scores a buff higher than his best attack he can see.
- **Thieves steal what they need (`bIausThiefNeedSteal`, default on).** With Sentient AI looting on, a Thief line follower (Thief, Master Thief, Nightingale, Listener) can steal an owned lockpick, soul gem or potion that his inventory needs, while he sneaks. Never coin, valuables or jewellery. It is an MCM toggle on the General page. Off means no need based stealing at all.
- **Museum drop-off is the first town errand.** A follower carrying museum relics takes them to the Museum Shipments crate before his other town errands.
- **The guard check is skipped for unowned corpse loot outside towns.** A body nobody owns, in a wilderness cell, no longer waits on a guard check. Owned items keep every check. The log now names the guard who saw it.
- **Looting stutter is reduced.** A follower now scans the area once per check instead of once for every kind of loot, and the scan no longer runs under the cell lock.
- **A crouch after a sneak release is fixed.** MFO waits for a follower's attack to end before it releases his sneak, and Harbinger 0.20.2 confirms he stood up. Before, a follower released mid shot could stay crouched.
- **New opt-in probe `bStanceProbe`** in the INI. It only logs a follower's stance state, and it is off by default.
- **The shipped tuning files carry the final 2.11.1 round.** All 15 class cells and the potion values are updated.

## v2.11.6 -- Followers fight smarter, loot properly and find a way to the enemy

Use it with Harbinger v0.20.5.

- **Followers now reach enemies they cannot see or reach.** A follower whose enemy is behind a wall or up a tower keeps moving in until he can see it, and a melee fighter paths up the stairs to an enemy he cannot strike from below. Melee fighters prefer an enemy they can actually reach.
- **Archers keep shooting.** A ranged follower keeps enemies in bow range in mind and shoots or retreats instead of standing idle. A class combat style is now set before a follower opens a fight himself, so a bow user no longer holds her bow without shooting.
- **The party fights together.** A follower who cannot sense an enemy joins the fight through a teammate who is fighting it, inside your leash. Loot trips stop while anyone in the party is in combat.
- **Casters pick better spells and heals.** Spells are now measured, so the stronger spell or heal wins instead of the cheapest one. A heal stops the moment its target is full. A caster no longer channels a heal while standing where he would die, and heals himself first when he is badly hurt. Casters stop picking a spell the line of fire guard will refuse.
- **Melee reach is learned.** Each follower learns how far his weapon and his combo chains reach from his own hits and misses, so he knows which enemies he can hit from where he stands. The learning is on by default.
- **Looting no longer ignores items or stops and starts.** A guard check that had not answered yet used to drop every item in a place with no guards. It now waits for the answer. Museum items are taken right away. Corpses of enemies that attacked you can be looted in town (the crime check still applies), and a corpse a guard is watching is skipped by the whole party instead of being visited again and again.
- **Museum deposits are fixed.** A deposit could crash the game, and some items were planned for the crate but never moved. Both are fixed, and any item left behind now says why in the log.
- **No more false off-class weapon warnings** when a follower briefly holds a museum weapon while loading in.
- **Retreats that do not move give up quickly,** and a paused game no longer counts against a retreat.
- **Thread safety.** MFO now reads the game's own main thread id, so the first load of a session is no longer treated as off the main thread.

## v2.11.5 -- Stability: every engine change MFO makes now happens on the game's main thread

This is a stability release. It needs Harbinger v0.20.4. No new co-save record and no change to your saves.

- **MFO's background thread no longer touches live game data.** Followers' decisions are still made in the background, but every read of an inventory or of active effects now comes from a copy built on the main thread, and every change (equips, drinks, spell teaching, item moves, package and alias changes) is sent to the main thread and checked again there. Before, some of these ran beside the game's own updates of the same data, which could crash or freeze in rare timing.
- **Quest alias fills run on the main thread.** The game's alias call edits the follower directly, so it is no longer made from the background.
- **Nothing MFO queued is left half done in a save.** Before a save, MFO finishes its current background pass and runs every queued change, so the save never holds a change that was only half applied.
- **A failure stops only its own part, loudly.** If one part of MFO's update ever throws an error, only that part stops, the log names it, followers are released to the game's own AI if it was a core part, and a notice tells you. It comes back on the next load.
- **Looting stays smooth.** A follower's pack is rebuilt once per frame after a take, and your own pack is only read when the follower menu needs it.
- **New diagnostics.** An [overlap] line every minute counts any background work that ran beside the game's updates, and any engine change made off the main thread. Both should read 0.

## v2.11.4 -- No more freezes while followers loot

This is a bug fix release. It works with Harbinger v0.20.3. No new co-save record.

- **The game could freeze while followers looted corpses.** When a follower took armor, arrows or a torch the corpse was still wearing, the game unequipped it on MFO's background thread and changed the corpse's 3D there. RaceMenu updates bodies on its own threads, and when its morph code hit a broken shape mid-change it left the body locked, so the next frame waited forever. Every item taken from a corpse now moves on the main thread, the same way the game's own Take All does. Theft and guard checks are unchanged.
- **Looting stays quick.** A follower waiting for a take to land retries within a fraction of a second instead of waiting a full second.
- **No transfers while an inventory menu is open,** so the menu's lists stay in step.

## v2.11.3 -- Saves are safe again: no more crash on loading a save made mid-cast

This is a bug fix release. It needs Harbinger v0.20.3. No new co-save record.

- **A save made while a follower was casting through a temporary spell could crash on load.** Harbinger and MFO both cast some spells through short-lived stand-in copies. The cleanup that removed them before a save ran too late, after the game had already written the characters, so a stand-in could be saved in a hand or on an effect and point at nothing after loading. Immersive Equipment Displays then crashed on it. Both mods now clean up before the game writes anything, check again right after, and say CLEAN or warn in the log.
- **Saves already affected load again.** After every load, a hand, spell slot or caster that points at a spell that no longer exists is cleared before anything touches it, with one LOAD REPAIR line per character.
- **MFO's own concentration heal stand-in is cleaned up the same way.** A caster streaming a heal at an ally is stopped for the save and resumes on its next beat.
- **A follower in Harbinger's internal combat state no longer loads still in combat.** That state is closed before every save.

## Classes add-on v1.0.1 -- Alpha, tiers 1 and 2 tuned

The class add-on is its own download (`MFO-Classes-Addon-v1.0.1.zip`, GitHub tag `classes-addon-v1.0.1`) and is not part of the MFO zip. It needs MFO v2.11.1 with its tuning update files, and Harbinger v0.20.1.

- 35 classes in four tiers. Tiers 1 and 2 are tuned by the simulator. Tiers 3 and 4 are built and untuned.
- Same ESL layout as before. The version stamp in the ESL moves from 1.000 to 1.001. Nothing in MFO.esp or MFO_Progression.esl changes.
- Uninstall by disabling `MFO_Classes.esl`. Class data in saves is kept.

## v2.11.1 -- Looting fixed, followers keep fighting far foes, Sentient AI beta (Melee, Ranged, Mage, Auto), live tuning files

This is a real release, and it is the first one since 2.8.2. It folds in everything from the 2.9.0, 2.10.0 and 2.11.0 test builds, whose own entries stay below as history. It needs Harbinger v0.20.1 (ABI v45). The Classes add-on is a separate download and is not part of this release.

**Sentient AI is a beta.** It is the utility AI that picks a follower's next action by scoring everything he could do. It is built for the three main combat classes, Melee, Ranged and Mage, and for Auto (the combat class MFO reads from what a follower carries). It was tuned in a simulator against the game's real enemies, and it has had little time in the field. Switch it on per follower on the board's Gambit tab or on the Logistics page, and tell me what it gets wrong. With it off, a follower runs his gambits exactly as before. The ideas behind it come from LandingCrew's Auto mode and all-NPC utility AI mod, and I'm grateful for them.

**Save note. Read this before you load a save.** This release writes the follower gambit data in the FLWR v6 layout (the cooldown on each rule) and adds the class data record MCLS v2 and the off-class storage record STOR v1. An older MFO cannot read a save this build wrote, and an older MFO that saves over it wipes the follower boards and loses track of stored gear. Keep a copy of your saves from before you try it, and do not go back to 2.8.2 on a save that this version has written.

- **Followers loot corpses and containers again.** Since 2.11.0 the guard check refused every corpse and chest take, even in a wilderness cell with no guards, so followers walked to a body, took nothing and came back to it again and again. The check now waits for its answer at the body, a real guard sighting skips that body and moves on, and the log says "guard check pending" or "guard sees" instead of "player's dibs".
- **Followers no longer pile onto the same loot.** A follower skips an item another follower is already walking to, unless it is within arm's reach.
- **Looting by need takes the free loot first.** Items he has free access to come before items the player has dibs on, the same order the loot gambits use.
- **Followers keep fighting a far foe that is fighting you.** A hurt follower used to drop his pinned target once it moved past his chase range unless it was fighting him, so a circling dragon was ignored. A pinned foe that is fighting him or the player now stays his target.
- **Hot-swappable tuning files.** Every Sentient AI number now lives in a plain text file in `Data/SKSE/Plugins/MFO_Tuning`, one file per class (`melee.txt`, `ranged.txt`, `mage.txt`, and a `-off` file for each when the class tree is off), plus `shared.txt`, `potions.txt` and `looting.txt`. Edit a file and save it, and the change is live a few seconds later with no restart. A missing file or a deleted line means the built-in value. A bad line is skipped with a warning in `MFO.log` and the rest of the file still applies.
- **Tuned values for the main classes.** The files for Melee, Ranged and Mage, and the `-off` files for Ranged and Mage, ship with values found by the simulator against the real enemies. Every other class file ships as comments only.
- **The Sentient AI switch works from the Logistics page too.** Before, the switch only took effect from one page.
- **Looting by need.** Finding loot is unchanged, but what a follower goes for follows what he needs. Ammo by class and launcher, potions, food, drink and poisons by all their effects, and soul gems only while a weapon he carries is below 50% charge (at most 3). Setting: `bIausLoot` (default on).
- **Food, drink and potions are used with sense.** Food and drink are used in fights. Buff potions are used only when they are needed (resist potions against the incoming element, fortify at the start of an even fight, regen when low, invisibility while sneaking). A potion is weighed against what it costs, a scarce one is kept, and a follower won't drink what can't win him the fight.
- **A smarter fight.** The engine fills the AI's facts directly (armor, hits, losses, swings, casting, mortal, learned reach). Knight line followers guard at a floor, the spell range hold uses the shortest range and the chosen cast, and aversion, occlusion holds, calm foe give up and target pin ends were fixed after field runs. Posture values for ranged, archer, evoker and healer are in.
- **Proxied spell versions.** A self heal or a concentration buff can be offered at an ally. An unflippable self heal at an ally is refused loudly.
- **Off-class storage.** A follower keeps gear that doesn't fit his class in his own MFO chest and takes it back when the class fits again (`bOffClassStorage`). The chest is in an override of the vanilla cell 001052FD, so MFO.esp changed.
- **Mages and buffs.** A self buff no longer loops (a buff the game can't read back is locked per spell, casts are paced per follower, and a fire and forget buff lives out its life). A fire and forget buff releases the hand when it fires, and a foe that reads fully occluded sends the follower in.
- **The theft gate.** One check covers stolen copies, guards, locked and off limits doors and stations. Followers never commit a crime they would be seen doing. Two new gambits, `act.steal` and `act.pick_locks`, let a follower steal and pick locks on purpose, with a witness check.
- **Melee and corpses.** `act.block` and power attacks run through Harbinger. A new condition, `cond.corpse_within`, and a corpse cast road let a follower raise the corpse you chose. A follower can hide when he is unseen and disengage to somewhere out of sight (both default off until field proven).
- **Power attack cooldowns, will-work skips and AUTO.** Each power attack rule has a Cooldown cell. A targeted spell rule is skipped, with the reason on the board, when its target's level cap or the spell's effect conditions mean it could never work. AUTO treats Calm, Frenzy, Demoralize, Paralysis and Turn Undead as hostile. A rule with a spell for the right hand no longer takes a weapon from the left.
- **Followers no longer drink Skooma** in a fight.
- **Progression no longer duplicates perks.** The game's own "apply the base perks" call ran after every grant, load and strip, and each load gave an enrolled follower a second copy of every entry-point perk. MFO now changes only the perk that changed, and loads start clean, so no save needs fixing.
- **Follower spell cost matches yours.** A managed follower pays what your own cost curve would charge at his skill, then his own cost perks apply (`bFollowerSpellCostParity`).
- **Animated Oakflesh, wards, frost and shock spells.** MFO files them under the same engine row as the game does.
- **A retreat at full health waits for the game's Flee to end,** and followers who join above your HMS total gain nothing until you catch up.
- **Hand planner fix.** A sword in the right hand is seen while the left holds a spell.
- **Harbinger v0.20.1.** Mixed spells such as Holy Spirit now fire, because Harbinger no longer forces them onto the self row.
- **Under the hood.** MFO uses Harbinger's `CanServe` dry run before it displaces a spell that is being cast. The CommonLibSSE-NG fork is on registry c8b6612 with the member function return fix.

## v2.11.0 -- Classes beta groundwork, mage buffs and clothing, the theft gate and a smarter fight (PRERELEASE)

This is a Deck test prerelease for the T2 field session. It needs Harbinger v0.20.0 (ABI v45). With an older Harbinger the base mod still works, but the classes add-on will not start (one log line and one notice say so, and its saved data is kept).

**Save note.** The follower gambit data is still the FLWR v6 layout from 2.9.0. This build adds one new co-save version, MCLS v2 (the classes add-on record: per-class logistics tables, the picked tier 4 class and the classes-off tables). An older MFO cannot read a save that this build wrote with class data, and a v1 class record is read and written back as v2. The per-follower combat IAUS switch lives in a spare bit of the existing FLWR byte, so FLWR did not change. Keep a copy of your saves from before you try it.

- **Mages wear clothing, and the class decides.** The mage line now wears clothing instead of armor, a worn relic never holds a slot when a follower is claimed again, and a rated piece from the wrong category no longer does either.
- **Self buffs no longer loop.** A buff the game cannot read back is locked per spell after it is cast, casts are paced per follower, and a fire and forget buff lives out its authored life. Self buffs that other people can take are offered to allies through the proxy road. New log lines show the readback and each lockout.
- **Buff, then bow.** A fire and forget self buff releases the hand at the moment it fires. A foe that reads fully occluded sends the follower in (the approach now outranks the spell range hold).
- **The theft gate.** One check covers stolen copies, guards, locked and off limits doors and stations. Followers never commit a crime they would be seen doing, and a refused check never counts as theft. An owned copy a follower cannot carry stays in the chest.
- **Followers can steal and pick locks on purpose.** Two new gambits, `act.steal` (with a witness check for the follower and for you) and `act.pick_locks` (unowned chests), plus the owned chest pick and steal take. A follower can also use an off class weapon on purpose.
- **Melee moves.** `act.block` and power attacks now run through Harbinger, and a follower's class combat style comes through Harbinger too. Mercenary Avoid Threat is 0.3.
- **Hiding, disengaging and corpses.** A follower can hide when he is unseen (stealth entry, a blow from stealth, silent casters keep casting). He can disengage to somewhere out of sight, and a held holder no longer drags a teammate's fight with him. A new condition `cond.corpse_within` and a corpse cast road let a follower raise the corpse you chose.
- **Class aversion.** Conjurer and Healer line followers are less likely to be targeted (weight 0.25, only while the class is equipped).
- **Class add-on, now playable for testing (still a beta, tiers 1 and 2).** Class combat packages (a combat style per stance, attack mixes, leash scale), class XP from fights won (kills, assists, observed heals, summon uptime, `fClassXpRate`), a Classes tab on the board, the class MCM, default gambits per class, per class dodge rates (heavy armor gets zero dodge twins) and a per class school wave over the School Circle. The add-on ships as its own archive (MFO-Classes-Addon-v1.0.0). Without Harbinger v0.20.0 it does not start.
- **A smarter fight (Sentient AI).** The engine fills the AI's facts directly (armor, hits, losses, swings, casting, mortal, learned reach). Step weight is 1.197, the spell range hold uses the shortest range and the chosen cast, and knight line followers guard at a floor (their own taunts, and drink first when hurt). Aversion, occlusion holds, calm foe give up and target pin ends were fixed after the first field run. Every new constant was searched in the simulator against the real enemies.
- **Dev builds only.** The DEV self-test gained the T2 tests (6 automatic, 16 manual). The release DLL has none of them.
- **Under the hood.** The CommonLibSSE-NG fork is on registry c8b6612 with the member function return fix (id table revision 5).

## v2.10.0 -- Perk duplication fix, follower spell cost, animated wards and the first ranged miss budgets (PRERELEASE)

This is a Deck test prerelease. It needs Harbinger v0.19.0 (ABI v36) for the ranged miss budgets. With an older Harbinger everything else works, and each new Harbinger call is gated on its ABI.

**Save note, carried over from 2.9.0.** The follower gambit data is written in the FLWR v6 layout (the cooldown on each rule), which 2.9.0 introduced. A save written by 2.9.0 or this build cannot be loaded by an older MFO, and an older MFO that saves over it wipes the follower boards. This build adds no new co-save layout. Keep a copy of your saves from before you try it.

- **Progression no longer duplicates perks.** The game's own "apply the base perks" call was being run after every grant, every load and every strip or respec, and the game never checks whether an entry-point perk is already there. Each load gave an enrolled follower a second copy of every entry-point perk. MFO now changes only the perk that changed, and a removed perk stops working at once. Loads start clean, so no save needs fixing. This is also the candidate hotfix for the Progression add-on.
- **Follower spell cost matches yours.** A managed follower pays what your own skill cost curve would charge at his skill in the spell's school, and then his own cost perks apply. A direct cast charges it, and an animated cast is topped up by the difference. Setting: `bFollowerSpellCostParity` (default on).
- **The hand planner sees a sword in the right hand.** With a heal spell in the left hand and a sword in the right, a rule no longer plans the right hand for an offense cast over the sword.
- **A retreat at full health holds until the game's Flee ends.** A follower who reaches you healed no longer drops the hold while his Flee package is still running. The wait is bounded at 20 seconds and logs loudly if it hits the bound.
- **Followers who join above your HMS total gain nothing until you catch up.** A leveling follower's Health, Magicka and Stamina award is also capped at the gap to your total. Nothing is ever lowered by this.
- **Oakflesh, wards, frost and shock spells take the animated road.** MFO now files these under the same engine row as the game does, so they are claimed and animated instead of being cast direct.
- **Ranged miss budgets per class (needs Harbinger 0.19.0 and the class add-on).** A follower of a ranged class gets a budget over his last 10 shots: Archer 5, Scout 4, Witchhunter 4, Ranger 3, Jaqspur 1. When the budget is spent, Harbinger aims that shot at the game's own unscattered solution. Settings: `bAimBudget`, `iAimBudget*` and the log-only `bAimProbe`.
- **Class add-on groundwork continues, still inert and not for players yet.** The add-on ESL generator (`MFO_Classes.esl`), class level caps by tier (T1 10, T2 15, T3 20, T4 25), free class switching, a strict Auto picker and the passive carriers (21 class passives, 23 ability spells (Scout speed ladder 21, Mercenary 2), three marker spells, a per-follower ON/OFF) are in. Nothing happens without the add-on ESL.
- **Two log-only censuses.** One counts every castable spell by shape and logs it at load (`bSpellShapeCensus`). One lists hidden perks that only the player has (`bInheritPerkCensus`). They change nothing in game.

## v2.9.0 -- Power attack cooldowns, right-hand spells, a "will this work" check and the class add-on groundwork (PRERELEASE)

This is a Deck test prerelease. It needs Harbinger v0.18.0 (ABI v35) for the attack mixes and the CanServe check. With an older Harbinger everything else works, and each new Harbinger call is gated on its ABI.

**One-way save upgrade. Read this before you load a save.** This version writes the follower gambit data in a new layout (FLWR v6, the cooldown on each rule). A save made with 2.9.0 cannot be loaded by an older MFO. If an older MFO loads it and then saves over it, the follower boards are wiped. Keep a copy of your saves from before you try this build, and do not go back to 2.8.2 on a save that 2.9.0 has written.

- **Power attack rules have a cooldown.** Each power attack rule on the board gets a Cooldown cell, set in seconds, so a follower doesn't use the same power attack over and over. The board shows "cooling down" when a rule is skipped for it.
- **A spell that can't work is skipped.** Before a targeted spell rule fires, MFO checks the target's level cap and the spell's effect conditions. If the spell could never affect that target, the rule is skipped and the board says "will not work" with the reason. If MFO can't tell, the spell fires like before.
- **AUTO treats control spells as hostile.** Calm, Frenzy, Demoralize, Paralysis and Turn Undead are cast at enemies on AUTO, not at your party. The "will it work" check runs per enemy when AUTO picks its targets.
- **Followers no longer drink Skooma.** A potion with a harmful effect is not named on the combat potion list, so the game's AI can't pick it in a fight. This holds while that list is in force, and Harbinger will get a proper potion allowance later.
- **Right-hand spell equips are fixed.** A spell claimed for the right hand only goes into the right hand and never takes a weapon out of the left. Taking a spell back also puts the right hand back the way it was.
- **Harbinger ABI v35.** MFO mirrors the new API and asks Harbinger's CanServe dry run before it displaces a spell that is already being cast, so a spell that would be refused anyway no longer knocks out the one that was running. Below ABI 35 it behaves as before.
- **Class add-on groundwork, inert for now.** The 35 class table, the class save record (MCLS) and the settings `bClassTree`, `bClassStrict` and `bClassCoSaveSelfTest` are in, but nothing happens until the class add-on ESL ships. Class progress is kept in the save and written back unchanged while the ESL is absent.
- **Dev builds only: a self-test gambit.** A separate DEV DLL (not part of the release zip) can run the in-game checks itself and log PASS or FAIL for each. The release DLL doesn't have it.

## v2.8.2 -- Community Shaders crash fix

Needs Harbinger v0.17.0 (ABI v33) for the never-wield deny. With an older Harbinger everything else works.

- **Fixed a crash with Community Shaders.** The board's window hook called the previous window procedure directly. When another mod (Community Shaders is one) had subclassed the game window with the Unicode API, that handle was not a callable function and the game crashed with an access violation. The hook now dispatches through `CallWindowProcA`, which is the only safe way to call it.
- **The DLL now carries version info.** Product, company, description and version are embedded in `MFO.dll`, after a Kaspersky false positive on Harbinger. Nothing changes in the game.
- **Weapon class and magic school picks judge by base skill.** A Fortify One-Handed socket or enchant no longer raises the number the follower picks a class by. On an exact tie the perks the follower owns break it.
- **Never-wield artifacts are refused by Harbinger.** With Harbinger v0.17.0 the per item equip deny stops the engine from putting a never-wield item in a follower's hand. MFO's own combat weapon pick and best owned weapon pick skip those items too, whatever the loot special items setting says.
- **Equip preference state is read per entry.** With Harbinger v0.17.0 MFO reads each equip preference entry's own state instead of one answer for the whole follower.
- **An older Harbinger keeps the old behaviour.** Every new Harbinger call is gated on ABI 33 and newer, and the earlier once-only unequip stays for older versions.

## v2.8.1 -- Town casts animate again

Needs Harbinger v0.16.0 (ABI v32) for the town fix. With an older Harbinger the old hold stays on by itself.

- **Out of combat casts in towns animate again.** v2.8.0 held substrate casts back in towns as a workaround for the town panic. Harbinger v0.16.0 carries the real fix, so the hold is now off by default and casts in towns use the hand animation like everywhere else.
- **An older Harbinger keeps the hold automatically.** With Harbinger below ABI 32 the town hold stays on, and the log says so once per session.
- **`bSubstrateBlockedInTowns = 1` in MFO.ini keeps the hold** for anyone who wants it. The default is now 0.

## v2.8.0 -- Town trips on the board, fights joined, and a lock gate for town crime

Needs Harbinger v0.16.0 (ABI v32) for the bystander hold. With an older Harbinger everything else works and the bystander bit is not sent.

- **Followers hold fire on bystanders.** With Harbinger v0.16.0, the friendly fire hold also stops a weapon attack or an area spell centered on the follower that would hit a bystander who is not you and not in your party. MFO asks for it with Harbinger's new Bystanders guard bit, on Harbinger ABI 32 and newer only.
- **Locked doors close a shop for the visit.** On a town errand a follower no longer tries a shop behind a locked door. The shop is dropped for that visit, with no retry and no teleport past the door. Loot and museum deposit walks in a town refuse an interior behind locked doors too. Doors you own are exempt, and the same lock check now covers the live need, reopen, late sell and off screen trade stops.
- **Solitude errands.** Off screen walk times in a town now count the time spent inside the space, and the inn stop is kept when the game is reloaded mid trip.
- **A shop near a workstation is named by its vendor or stall,** not by the tanning rack or forge beside it.
- **Followers stay on the board while they are away in town mode.** A follower out on a town trip used to drop out of the HUD list and the Gambits tab. They now stay listed with "On an errand" or "Away", and the Followers tab shows the trip under their name. Their gambits stay fully editable while they are away, and spell teaching and taunt still work.
- **The follower menu shows the gold each follower carries while you are in a town.** It sits under the follower's name on the Followers tab and counts the gold coins, the same purse the town trips spend.
- **Player conditions in the gambit list open as a popout.** "Player: HP below" and "Player: Sneaking" now sit under one "Player:" row, the same as the Self: and Ally: rows. The conditions and your saved gambits do not change.
- **A follower away on a town errand keeps leveling with you.** Leveling up while a follower was off trading or resting in town used to count that follower as benched, so the level was banked at the Shared Growth rate and often missed. A follower on an errand, or briefly out of sight after a load or a door, now counts as in the party. Levels already missed this way are not given back yet.
- **Followers join a fight the party is in.** A follower who was not in combat while you fought used to stand by and watch, and a pin on a far foe could hold the follower there. While you fight, a follower who is out of the fight now sees the foes that are fighting your party and joins the nearest one in sight or earshot. The checks for starting a new fight, such as sneaking, towns and confidence, do not apply. Waiting, the Wait rule, retreat, and town trips still do. A far target is dropped when a nearer foe is fighting the party, and a target the follower is not actually fighting no longer counts as handled. It has its own INI switch, bJoinPartyFights, on by default, and does not need Engage on sight.
- **Follower perk requirements are checked more truthfully.** A perk that needs another perk the follower can never own, such as Stunning Precision, now counts the matching perk in the tree. Exclusions such as "must not have rank 1" no longer let a follower with rank 2 through. One unusual requirement no longer makes the whole perk fall back to the game, only that one requirement does. Perks that need an item in the inventory are no longer offered to followers, and perks that read world progress read yours.
- **Follower Health, Magicka and Stamina follow the class you picked.** A follower enrolled in a class now grows toward that class's shape, so a follower enrolled as a mage gets a mage's Magicka even while fighting with a bow. Attacks made with a spell or a staff in hand count as Magicka use, and when a fight uses several pools the one used most decides it. A follower's Health, Magicka and Stamina total is now capped at your own, sampled when you level up. A follower already above it is brought down when the save loads, from the pools furthest over the class shape. `bHmsCapToPlayerTotal = 0` in MFO.ini turns the cap off.
- **Out of combat substrate casts are held back in towns.** A temporary workaround for the panic some towns showed. While you are in a town, out of combat casts take the instant road with no hand animation. `bSubstrateBlockedInTowns = 0` in MFO.ini turns the hold off. It is removed once Harbinger fixes the panic.
- **A passive crime gold probe for debugging.** `bCrimeGoldProbe = 1` in MFO.ini logs every bounty rise and every hit on a bystander as `[crime-probe]` lines. It is off by default and changes nothing.
- **Internal.** The INI key reader was split so the compiler can build it.

## v2.7.5 -- Followers use the vanilla Smithing tree

Needs Harbinger v0.15.2 (ABI v31), as v2.7.4 did.

- **Followers use the vanilla Smithing tree on every list.** MFO now reads the Smithing tree from Skyrim.esm for followers, with the vanilla skill levels and prerequisites. Lists such as Requiem and LoreRim lock their Smithing perks behind books, and that lock no longer stops a follower from taking them.
- **A follower's own Smithing perks are kept.** The Smithing perks a follower starts with are no longer stripped.
- **Saves that were already stripped get them back.** On load, MFO puts back the vanilla Smithing perks an earlier version took away. The save format does not change.

## v2.7.4 -- Animated Candlelight, new conditions and giving up targets that cannot be reached

Needs Harbinger v0.15.2 (ABI v31). The give up of unreachable targets and the animated Candlelight need it. Everything else works with an older Harbinger.

- **Progression Add-On v1.1.6: Smithing and Speech perks can be picked.** The perks that change what the town smith and the shops read (tempering strength, buying and selling prices) were marked as having no effect on a follower, so the Progression tab hid them. They are now listed. Alchemy and Enchanting perks stay hidden until a town errand uses them. Install the new add-on file beside MFO.
- **Foe: Dragon flying and Foe: Dragon landed.** Two new conditions, listed under Foe: Dragon, which still means any dragon. Flying is a dragon in the air (taking off, cruising or hovering). Landed is a dragon on the ground, perched on a word wall, or coming down to land. Use them to hold a melee follower back while a dragon circles and send it in when the dragon lands, or to keep casters and archers busy while it flies.
- **New foe conditions: Daedra and Summoned.** Foe: Daedra picks a Daedra (for Banish and Expel). Foe: Summoned picks a conjured or raised creature (for Banish and Dispel). Vampires already count as Foe: Undead.
- **New state conditions.** Self: Underwater is true when the water is over the follower's head (for Waterbreathing). Self: Poisoned is true while a poison is working on the follower (for Cure Poison). Player: Sneaking is there too (for Muffle or Invisibility). They are in the Combat and the Logistics lists.
- **New Ally conditions: Downed, Paralysed, Poisoned and Underwater.** The nearest ally in that state becomes the target of the rule, and the player counts as an ally. A downed or paralysed follower cannot act, so those two are Ally only.
- **Self: and Ally: open as their own lists.** In the When list, Self: and Ally: now open a menu of their conditions, the same way Foe: does. Self: holds the follower's own conditions (HP, Magicka, Stamina, supplies, carry weight, Underwater, Poisoned). Ally: holds HP below and the new ally states.
- **A follower gives up a target that cannot be reached.** With Harbinger's newest build (ABI 31), when Harbinger drops a fight because the follower made no path progress toward the target, or the target is out of the engage range, the follower drops combat and gives that target up at once. The follower is no longer pinned straight back onto it, and the combat gambits stop choosing it, so the other rules keep working. The target is taken on again when it moves well away from where it was given up, when the follower gets a good deal closer to it, when a target that was out of range comes back inside the engage range, or when it turns hostile to the party or starts fighting one of you. A follower may still chase past the leash to engage. With an older Harbinger (v0.15.1) nothing changes.
- **Engage on sight never starts a fight with giants or mammoths.** This now holds even when the game already calls them hostile, and the same goes for everything else on the `sEngageOnSightSkip` list (carriage drivers, ferrymen, servants and so on). They are still fought when they attack the party.
- **The stall log shows when a follower is down.** The `[stall-probe]` line now says whether the follower is in bleedout or essential down.
- **No more out of combat casts filed during your fight.** While you are in combat, a follower who is not in their own fight no longer files an animated out of combat cast that Harbinger always refuses. The same goes for a follower who is not loaded or not in high process, one in a scene, and any cast while the dialogue menu is open. Each one now says why in an `[info]` line instead of an `[error]`, and no cast stance, proxy or claim is made for it.
- **Candlelight and the other Light spells cast animated.** A follower now casts Candlelight with the real hand animation, on you or on an ally, in lit towns and outside combat. This includes Requiem's Candlelight, which the game scores as zero because of its data. Harbinger lifts such a spell so the game can pick it, and MFO files the cast the same way as any other buff. Needs Harbinger v0.15.2. Field tested on LoreRim.
- **A buff with several kinds of effect is animated too.** A buff whose effects are a mix of Script and Light (Candlelight in Requiem) used to go direct with no animation. It now takes the animated road whenever Harbinger bounds every kind of effect in it. Anything else still goes direct.
- **A Script spell casts again.** A hostile spell the game scores only as a pure Script caster, such as Cicero's Arcane Pull, files its cast claim again. If it never fires, the claim is let go after a wait and held off for the rest of the fight, with a warning in `MFO.log`, so a refused cast cannot hold the hand.

## v2.7.3 -- Animated casts out of combat by default, and town trips that find their stock

Needs Harbinger v0.15.1.

- **Out of combat animated casts are ON by default.** A heal, buff or summon cast out of combat now plays the real hand animation through Harbinger's combat substrate. `bSubstrateCasts` is now 1. This needs Harbinger v0.15.1. Without it, or with the setting at 0, casts use the old road.
- **A failed cast no longer locks the spell out.** A substrate cast no longer starts the follower wide recast wait when it is filed. A target whose cast did not fire goes first on the next lap, so the missed target is served before the others.
- **A refused cast says why.** Every refused cast now logs its reason.
- **A shop counts only if its vendor would trade now.** MFO asks the game whether the vendor offers services at this moment, and uses the shop relative merchant job. A vendor who is loaded is judged the same way. A walk is never measured across two spaces.
- **Potions need stock evidence.** A shop is a buy stop for potions only when it is an apothecary or has been seen with stock. A chest seen with nothing in it is not stock. A need with no stockist is carried to the next town.
- **Potions are capped at half the trip purse.** All potion kinds share one half purse budget, and the materials pass takes half of what is left.
- **Shops without stock are still used for selling.** They are skipped for buying only.
- **Blacksmiths and archery shops sell ammo.** They rank above a shop that only has a vendor claim for arrow and bolt buy stops.
- **An unmet need is queued again during the trip.** When gold allows, a need that was missed at one shop is put on another stop of the same trip.
- **The need is checked again live.** A follower who is still missing potions after a trip starts again. A need that no shop in town could fill is carried to the next town.
- **One shop naming rule.** A shop is named by its place, then its chest cell, then "<vendor>'s stall", then its faction.
- **Off screen trips run in real seconds.** Trade, temple and smith time off screen is now timed in real seconds with `fErrandTradeRealSec`, `fTempleRealSec` and `fSmithWorkRealSec`. The old game minute keys are ignored.
- **Town walk speed.** `iErrandGait` sets the gait of the town walk.
- **The old proximity trade is INI only and OFF.** The trade done by standing near a vendor before town now runs only with `bProximityTrading=1` in `MFO.ini`. It has no MCM entry.

## v2.7.2 -- Town errands, vendors and walking

- **Shops are planned from the person who runs them.** MFO now asks who runs a shop, whether it is open and where that person is right now, and the follower walks to the vendor himself. A vendor who moves is found again on arrival and when he leaves.
- **A vendor in more than one faction is found.** A vendor who belongs to several vendor factions, such as Adrianne at the Warmaidens, now counts as a member of each of them. Before, only the first one counted and the shop looked empty.
- **A stuck walk is always placed.** When a walk to a stop is blocked and retried, the follower is now placed at the stop every time, not only when he stood still between blocks. A smith stop is placed too.
- **The hold is kept while a follower waits for a vendor.** The claim that holds him is kept while the retries run, so his follow package no longer takes him back out.
- **Followers walk through doors to the vendor (Harbinger ABI v30).** MFO now sets `kTravel_CrossCells` on the walk to a vendor, so Harbinger walks the follower through doors the game's own way. This needs Harbinger v0.15.0. With an older Harbinger the walks work as before, without the cross cell walk.
- **Gear a follower may not equip is sold, and not bought (Harbinger ABI v29).** If you set EquipWeapon or EquipArmor to 0 for MFO on the Harbinger page, a looted upgrade in that category is marked for selling. The shop no longer buys melee weapons, off hand items, silver weapons, ranged weapons or shields when EquipWeapon is 0, and no armor or mage apparel when EquipArmor is 0. Ammo is untouched. Older Harbinger versions behave as before.
- **The out of combat substrate cast got its own stance.** While the substrate pair stands, the follower takes the cast combat style through its own bit, and a real fight restores the style the engine had. The backstop counts 27.5 seconds of unpaused game time, and the cast claim lasts 15 seconds. Substrate casts stay OFF by default (`bSubstrateCasts=0`) until the field test. Needs Harbinger v0.15.0 to work.
- **Progression Add-On v1.1.5 goes with this release.** It carries the crafting perk pool setting, "Levels per crafting perk point" (`iLevelsPerCraftPerkPoint`, default 4, 0 disables). Install the new add-on file beside MFO.

## v2.7.1 -- Town errands fixes

- **Town shops are no longer cut off by the travel radius.** A shop in the town the player stands in is planned even when its door is far from the player. The shops are ordered nearest first before the plan limit is applied.
- **Potions and food are bought again.** They read as worth nothing, so the buy plan dropped every potion and meal. They now use their game value.
- **Followers reach the shop after being placed.** A stuck follower is placed inside the walk radius, and a follower standing close to the shop counts as arrived. A follower who loads in town after a finished stop continues to the next stop, such as the inn, instead of ending the trip.
- **Only real innkeepers count.** A vendor placed in an inn, such as a spell vendor, is no longer taken for the innkeeper. The inn's vendor must trade food.
- **No empty sell rows.** Items with no name or no value are no longer offered for sale.

## v2.7.0 -- Town errands

- **Town errands.** Followers now run errands in town on their own. They plan a trip of several stops (shops, fences, spouse stores, the temple, smithing and the inn), walk it, trade across the counter, and stay at the inn until you leave town or a fight starts. Town errands are ON by default.
- **Prices come from the follower.** A follower's own Speech and perks set what he pays and gets, with one quote per trade. The plan waits for the quotes before it starts.
- **Shops opening and closing.** A shop that opens later re-plans the trip. A follower who finds a shop shut tries again later, and routing retries or retries from the inn. A trip only counts once it reaches the inn.
- **Stuck followers get unstuck.** A follower who cannot reach his destination is teleported there through Harbinger's Place facet. A follower placed at a counter off screen stands across it.
- **Missed sells.** A sell blocked because the vendor ran out of gold is planned again after the vendor restocks. Items freed during a trip get a buyer stop.
- **College of Winterhold.** The College has its own town. Chest placed shops with no vendor present trade with the merchant chest, and conditioned vendors that are not spouses now check their own conditions. Shop and temple door reads never run off the main thread.
- **Catch-up.** A follower left behind by a world transition (a door, fast travel) is moved to the player.
- **Crafting perk pool.** Followers get a separate stream of crafting perk points (1 per 4 levels for Smithing, Alchemy and Enchanting). There is no save change.
- **Errand claims hold.** The claims an errand makes are held for the whole event and released at every end.
- **Wear helmets toggle.** A new setting, with a per follower override on the board.
- **The torch is a standing declaration.** It is held only while the torch rule applies, never in combat, seated or asleep.
- **MCM.** A Guide page comes first in the MFO MCM. Legacy cast controls are INI only and there is a new Debug page.
- **1.5.97 and 1.7.104.** Three more engine reads are proven and enabled on both runtimes.
- **Temple door crash fixed.** The temple door lock check no longer crashes.
- **Release defaults.** Town errands are ON. Out of combat substrate casting is OFF (`bSubstrateCasts=0`). Town toasts are OFF. Harbinger v0.14.0 is recommended.

## v2.6.2 -- Taunt, animated combat casts and held engagements

- **Needs Harbinger 0.13.1 or newer (ABI 24).** Install it together with Harbinger 0.13.1. The Taunt gambit waits on its idle check, which older Harbingers do not have.
- **Taunt gambit.** A new action, Taunt, and a new condition, Foe: Targeting an ally. The follower plays a taunt animation. When it has really played, the foe you chose and up to 3 more nearby foes that are already fighting your party each roll to be pulled onto him. The chance is 50 percent at equal level and moves 5 points for each level of difference, between 10 and 90 percent. A foe that is pulled in fights him for 15 seconds, then picks its own target again. It lets go sooner if he goes down, the foe dies, the fight ends or a save loads. Taunt is melee only, so it is offered while a melee weapon is in the right hand. It needs the Harbinger release after 0.13.0, which can say whether the animation played. It rolls only when Harbinger reports the animation played. A taunt does not repeat while any foe is still pulled onto the follower. The 15 seconds is an MCM slider named Taunt: how long foes stay on the taunter. Two plain INI keys, `fTauntRadius` and `iTauntMaxFoes`, set how far and how many.
- **Taunt probes, logging only.** A new plain INI key, `bTauntProbe`, set to 0, turns on log lines that show whether a taunt animation could play for a follower in combat and how firmly each foe holds its target. It changes nothing in the game and is not in the MCM.
- **More combat casts are animated.** These used to land with no hand animation. They now go through the follower's own casting, like heals and fire spells already do. Not yet tested in game.
- **A heal at the follower himself works with any delivery.** A heal like Healing Hands aimed at its own caster used to land instantly. It is now a real cast.
- **Wards and Restoration buffs held as a channel at an ally or the player are real casts too.** They were kept on the instant road by a rule from 21 September. The problem that rule guarded against was fixed in Harbinger.
- **Auto on an attack spell casts at one enemy at a time.** It picks the nearest enemy in range and sight and finishes that cast before the next. Before, it hit every enemy in range in the same moment with no animation. A spell with no target to aim at, like a self cloak, still hits every enemy at once.
- **The log now names every combat cast that is still not animated.** Look for `UNANIMATED road` in MFO.log. Each line gives the spell, the road and the reason, at most once every 30 seconds per spell. The usual reasons are a follower with no combat of his own yet, a Harbinger that is too old or switched off, and a spell the game has no caster for.
- **Clearer equip logging.** A torch that does not land now says how many times in a row, and no longer blames Harbinger when something may have removed it. The torch skipped line names what is in the left hand and no longer repeats while MFO's own placement is waiting. A combat with nothing to prefer for weapons now says so once.
- **Engage on sight drops a target that is too far away.** Needs the Harbinger build with held engagements. MFO now tells Harbinger how far the follower may react. It only starts a fight on a target inside 90 percent of that range, so a fight at the edge is not dropped at once. A target dropped for being too far is engaged again when it walks back in. With an older Harbinger, a target that ends far away is also engaged again when sighted again. A target past that range that is not hostile to you is dropped, and the follower's combat ends. Not yet tested in game.
- **Weapon weighting is off by default.** MFO equips weapons, shields and torches itself, exactly as before. The Harbinger road is still built and sits behind a new plain INI key, `bWeighWeapons`, set to 0. It is experimental and not in the MCM. With it on and a Harbinger at ABI 22 (0.13.1), MFO stops those direct equips and tells Harbinger what it wants instead. Turning it off in game releases everything it had asked for. Armor was never weighted. Not yet tested in game.
- **With weighting on, in a fight the game picks MFO's weapon by its own rules.** MFO names the weapon for each hand. Harbinger raises that weapon's score just above the best other choice, so the follower's own AI equips it. A bow is still not drawn while the foe stands next to them.
- **With weighting on, a hand that is casting holds only the spell.** MFO names no weapon for it.
- **With weighting on, MFO only pushes harder after about 2 seconds.** If the chosen weapon is still not in hand after the game scored it on top, MFO asks Harbinger to block the other picks. Every push is in the log. A push that would overrule a mod ranked above MFO is not sent. It is logged as something to look into.
- **With weighting on, shields, torches, the switch back from a silver weapon and gear upgrades go through Harbinger too.** Harbinger places each one, and shields and torches go in the left hand. The log says when it lands. One that does not land in 10 seconds is logged and not retried.
- **Followers keep their weapon after you load a save made mid-fight.**
- **Silver arrows and bolts work as before.** MFO still puts them on the bow itself.
- **No more re-equip loop with weighting on.** MFO used to re-send a weapon every 3 seconds when the game took it away in a fight. That is gone.
- **The focus key no longer points followers at another follower.** When your combat target was one of your own followers, the rest were sent after them. That target is now skipped like it already was for the crosshair.
- **Foe: Unholy is now Foe targeted: Unholy.** It checks only the foe the follower is fighting. It no longer looks for an Unholy foe nearby and switches the target to it. Existing rules keep working.
- **Followers heal a downed ally in combat.** An essential ally on the ground was skipped by the heal. Now the heal keeps going until they are back on their feet and topped up.

## v2.6.1 -- Archers heal without dropping to melee

- **Needs Harbinger 0.12.0 or newer (ABI 21).** Harbinger 0.13.0 is current.
- **Archers dual-cast their heals.** A follower with a bow or crossbow heals with both hands when their magicka covers it. The game has no free hand to put a melee weapon in.
- **Short on magicka, they still heal.** The heal goes in one hand and the other hand stays empty. They no longer swap to a mace or skip the heal.
- **An archer stays an archer for the whole fight.** A heal that put the bow away does not change that. Drawing a melee weapon does.
- **Heals that really fired are no longer cut short.** MFO now counts the hand's own spell fire as proof the heal went off. Its waits are sized from measured cast timings.

## v2.6.0 -- Roster removal, gem choice and attack on sight

- **Needs Harbinger 0.12.0 or newer (ABI 21).** Install it together with Harbinger 0.13.0. The new gem choice needs MEO 1.0.20.
- **Remove a follower from MFO's roster.** The Follower tab has a new remove button. It asks for a confirm inside the page, and that works on a gamepad. It is refused while the follower is following you or is still your teammate. Not yet tested in game.
- **Remove undoes what MFO did.** The perks MFO added are taken back and the native perks MFO stripped come back. The skill and health, magicka and stamina values MFO wrote are undone. A value that something else changed since is left alone.
- **Remove erases MFO's data for that follower.** Every claim is released. The record of relics you gave them goes too.
- **Remove cannot undo everything.** Spells learned from tomes, items looted or bought, gem sockets and the stats of followers who level on their own stay. The log lists them.
- **Gem choice follows perks.** Needs MEO 1.0.20 and `bMeoAwareGems` on. Otherwise MFO behaves as before. Skill gems follow the follower's perk direction, so a two handed fighter gets no One-Handed gem. Crafting and social skill gems sit one tier lower. Not yet tested in game.
- **Every follower gets one Health gem first.** After that the order is Health, Stamina, Stamina Rate, Heal Rate, Carry Weight. Casters go Magicka, then Magicka Rate. Without the progression add-on the follower's own perks count.
- **Followers never use Conduit gems.** They never move a gem you placed because of one.
- **Followers upgrade to their best owned weapon out of combat.** They move to the best weapon of the right class they own, so bought upgrades get their gems. It never overrides a weapon you gave or equipped, a silver or gambit weapon, a bound weapon or a museum relic.
- **Perks that only change weapon or armor style now count as marginal.** They are buyable and still steer the choice.
- **Spell pickers are sorted by school, then effect.** Each school has a header.
- **Attack on sight finds territorial creatures.** Skeevers, wolves and bears with an aggro radius now count, along with anything the game treats as hostile. Not yet tested in game.
- **Attack on sight never engages first.** Cowards, guards and townsfolk (crime factions) and the skip list are left alone. The skip list covers giants, mammoths, carriage drivers, ferrymen, servants, merchants and prisoners. Edit it in `sEngageOnSightSkip`.
- **The log says why each nearby actor was skipped.**

## v2.5.0 -- Silver ammo and perks followers can use

- **Needs Harbinger 0.12.0 or newer (ABI 21).** Install it together with Harbinger 0.13.0.
- **Switch to silver weapon uses silver ammo for bows and crossbows.** A follower with a bow or crossbow equips their best matching silver arrows or bolts, and the old ammo goes back afterwards. A pure archer no longer keeps a spare silver melee weapon. Not yet tested in game.
- **A follower with no silver ammo restocks 20 from loot or buys a stack.** Silver ammo is never sold or dropped.
- **Silver restocking from loot follows the gear buying rule.** Silver weapons and silver ammo are picked up only with `bEconomy` and `bEconomyBuyGear` on.
- **Harbinger equips the silver ammo.** Under Harbinger's equip authority the ammo is declared, so Harbinger puts it on.
- **Silver arrows need the right perks to do extra damage.** LoreRim and Requiem give the bonus through the Unholy creature's trait perks, which check the attacker's worn silver ammo. A load order with only the vanilla silver perk may get no extra damage from silver arrows.
- **Perks that only work for the player show as marginal.** MFO now spots the parts of a perk that a follower cannot use. Such a perk reads "part player-only" instead of effective. Not yet tested in game.
- **The fighting alone perks are dead for a follower.** Lone Wolf, Solo, Maverick and the One Man Legion family need the follower to be alone in its combat group. A follower who already has one loses it on load and gets the points back. The log says so.
- **Perk descriptions on the board are written from the follower's point of view.** Each has an "Affects:" line. Leader says: "Affects: nearby allies, you included, not Lydia".
- **The rewrite is English only.** Other languages get the "Affects:" line unless a translation supplies its own rewrite strings.
- **Perks a follower owns stay visible** when marginal perks are hidden.
- **Perk point income is unchanged.**

## v2.4.0 -- Silver weapons and cast fixes

- **Needs Harbinger 0.12.0 or newer (ABI 21).** Install it together with Harbinger 0.13.0.
- **New gambit action: Switch to silver weapon.** It goes with a new condition, **Foe: Unholy**. A foe is Unholy when the silver weapons and enchantments in your load order hurt it more. If the load order has none, undead, werewolves and vampires count. While the follower's own target is Unholy, the best silver weapon they carry goes in the main weapon's hand. Two seconds after the target is no longer Unholy, the main weapon comes back. A one handed silver weapon is used when the off hand is busy, and that hand is left alone.
- **A follower keeps a silver weapon for this.** It is never sold or replaced, and followers pick up or buy a silver weapon when they have none. Nothing new is saved, so old saves load as they were. Not yet tested in game.
- **Perks with no listed effect now count.** A perk that adds no entry of its own, or an ability with no spell, is effective when a perk condition the follower can meet refers to it. Fire perk tiers are no longer marked marginal.
- **Right hand first works for an Auto spell with weapon style control off.** The hand check follows the enabled equip gambit.
- **Concentration spells on Auto are billed for the seconds they ran.** The follower pays for each second channeled since the last fan, inside the spell budget and reserve, instead of one flat cast. The lapse test allows the normal gap between casts.

## v2.3.0 -- Gems, heal reach and Harbinger client mode

- **Needs Harbinger 0.12.0.** Install both together.
- **MFO now works as a Harbinger client.** With Harbinger present MFO installs no hooks of its own on the cast and equip seats. The friendly fire hold, the concentration limit and weapon order all go through Harbinger. A large mod list loses about sixty seat conflicts per session. With an older Harbinger MFO keeps one small guard hook.
- **Heals reach allies again.** A spell range under 300 units is ignored and the projectile range is used. Requiem Magic Redone gives Heal Other a range of 30, which stopped followers healing anyone not at their feet.
- **A heal on a target that dies lets the attack spell go.** The concentration claim is released at once.
- **A blind heal at the approach floor is released after 5 seconds.**
- **A left hand weapon that a heal pushed out is given back when the heal ends.**
- **AUTO refuses a spell only when every effect of it is undeclared.**
- **An AUTO buff series keeps the spell in hand between casts.** Changing the setting mid cast keeps the buff's safety limits.
- **Gem rules for MEO.** A follower never sells, drops, donates or removes a socketed item. Gems are taken out first. Socketed loot that is not an upgrade is picked up for its gems. The gear is kept only if it passes the loot to sell value and weight rule, and with no such rule only the gems are kept. Loose gemmed gear is found by MEO's exact title and fetched for its gems.
- **The log says whether the gem rules are active.** A `[gems]` line is printed at load and after an MCM change.
- **Engage on sight works without auto retreat.**
- **One mouse cursor.** The double cursor and the misclicks it caused are fixed.
- **Followers skip loot they cannot reach.** A navmesh island check runs on the main thread and caches the answer. An unknown answer means go. The false NOT ENGAGED warning is gone.
- **Followers move toward a foe they cannot see.** When every foe of an offensive rule is out of sight, the follower walks closer. The standoff is 1024 units and touch spells close to 128. Inside the standoff and still blind, the follower lets go for 15 seconds of regular movement.
- **The readme and docs are updated.** New: a reference for every `MFO.ini` key.
- **The MCM settings file is still not shipped.** Updating keeps your settings.

## v2.2.2 -- Retreat needs a sustained low, and is off by default

- **Followers no longer retreat after a single hard hit.** Retreat needs a sustained low confidence, ignores magicka, and never happens while you are out of combat.
- **Auto retreat is off by default while retreat is reworked.** Existing settings are kept. Engage on sight also stays idle while retreat is off.
- **Needs Harbinger 0.11.2.** Install both together.

## v2.2.1 -- Heals that finish, and fixes from the field

- **Needs Harbinger 0.11.1.** Install both together.
- **Heals keep going until the target is full.** The rule's condition only decides when healing starts.
- **Losing sight of a heal target makes the follower move closer.** This now works even inside the approach radius.
- **Running out of magicka ends a held heal.**
- **Offense can cast on the other hand while a held heal cannot see its target or is only topping up.**
- **Combat spells wait until the follower is ready.** They no longer fire an unanimated cast at the start of a fight.
- **A self-only buff is never cast at an enemy.**
- **A follower's freshly charged attack spell is no longer cancelled by its own other attack spell.**
- **Cloaks are back in the spell picker.**
- **Updating no longer resets your MCM settings.** The 2.2.0 zip shipped a settings file that overwrote yours. The zip no longer carries it.

## v2.2.0 -- Animated casts in combat

- **Requires Harbinger 0.11.0 for the full feature set.** Install both together. Without it MFO falls back to the old direct cast for the new casts below.
- **Followers cast in combat with the real animation.** Buffs, wards, cloaks, bound weapons, invisibility, summons, reanimates and self buffs aimed at the caster now play the game's own cast animation. They go through Harbinger instead of being fired from nowhere. Light spells and a few ambiguous ones stay on the direct cast.
- **Buffs on allies and the player are animated too.** A follower buffs the party in a series, lowest health first, and includes themself. A buff that never lands is dropped instead of retried forever.
- **Heals are no longer interrupted.** A healer holds attack spells off the other hand until the heal is seen firing, so the game stops cancelling it. This works per hand. A second hurting ally can take the right hand, and the follower goes back to attacking once everyone is served. A heal that never fires lets go and stops blocking the attacks.
- **A healer walks toward an ally they cannot see.** When the heal recipient is behind cover, the follower closes the distance while their other hand keeps fighting. They stop when sight returns or the heal ends. The distance is the new `fHealApproachRadius` in the MCM (384 by default).
- **A melee follower keeps a one-handed weapon while the other hand casts.** The idle hand is reserved for spells only, so a sword or mace is no longer refused. This needs Harbinger 0.11.0.
- **The spell picker hides spells MFO cannot cast properly.** Spells that would only fire without the animation, like an aimed Magelight, no longer show in the picker or the teach list. A buff that targets a location stays listed.
- **Spell tooltips show the real effect description.** The text comes from each effect's own description with the magnitude, duration and area filled in. Hidden effects are skipped. The old name and numbers only appear when a spell has no description.
- **New Enemy and Self targets.** A TARGET rule can now aim at the gambit's enemy or at the caster. Enemy is offered on the combat table.
- **AUTO no longer guesses on a spell whose purpose the record does not declare.** Spells like Lamb of Mara and Pacify are never cast on AUTO, and the picker offers no Auto for them. Pick a target yourself and they cast as asked.
- **Going back to 2.1.0 turns the rules that use the new targets off.** They load disabled instead of aiming at the player.
- **Followers use their own line of sight and hearing in a fight.** MFO now asks Harbinger whether a follower can see or hear an enemy, instead of trusting the game's saved answer. This needs Harbinger 0.11.0.
- **Pickups play at the follower.** When MFO makes a follower pick something up, the sound comes from the follower. Lockpick sounds are fixed to play at them as well.
- **Board clicks no longer get lost.** A click released near the item it started on now counts, even when the mouse drifts a little. Destructive confirms still use the normal click.

## v2.1.0 -- Skyrim 1.7.104 support

- **MFO supports Skyrim 1.7.104 (Steam).** There is no Address Library for 1.7.104, so MFO carries its own table of game addresses for it inside the DLL. You install nothing extra. Every hook, address and game structure MFO uses was checked by hand against the 1.7.104 game files. Two game structures moved in 1.7.104 (the player and the script engine), and MFO handles both. Nobody has played MFO on 1.7.104 yet, so please report anything odd. Harbinger supports 1.7.104 in its own update. `MFO.log` names the game version and the table revision at startup.
- **The engine can no longer raise skills MFO did not give a follower.** Many follower mods use the game's auto-calc stats, which recompute skills from the class and level every time you level up. MFO already cancelled that for skills it manages. Every other skill kept drifting, which took Jesper's Light and Heavy Armor from 46 to 100. MFO now holds all 18 skills of a follower it manages at where they started, and its own points still raise them. A skill another mod trains on that follower is held back too. This follows the same setting that already cancels the engine's level-up gains.
- **MFO now runs its engine features only on the game versions it was tested on.** That is 1.6.1170, 1.5.97 and now 1.7.104. On any other version MFO says so in `MFO.log` at startup and keeps those features off, the Field Orders board included, instead of guessing.
- **The menu is safer around other overlays and display changes.** MFO now draws only on the game's own display and leaves any other one alone. If the game recreates its display, for example after a fullscreen or borderless switch, the menu turns itself off and closes so your controls are never locked with nothing on screen, and `MFO.log` says so clearly. If the menu cannot get a render target it says that too, with the error code. Nothing changes when all is well.
- **Mage clothing is the most expensive piece in every slot.** Without MEO installed, mages used to prefer school robes even with the school setting off. Now school robes only matter when the strict school option is on.
- **A follower with a cast spell no longer drops their armor for clothes.** MFO used to treat anyone with a cast rule as a mage and dress them in clothing only. Cicero got Arcane Pull and went back to the jester outfit. Now the class decides. A Melee or Ranged pick stays in armor. A Mage pick wears mage clothing. On Auto the highest base skill decides, and magic has to beat both melee and archery. MFO.log says which way each follower went.
- **Followers no longer swap a worn helmet over and over.** The sell code could mark a worn piece as surplus while the armor choice kept it. It then pulled the gem and the gem put it back on, 89 times for Cicero. The sell code now asks the armor choice first and leaves a worn piece it keeps alone.
- **Class based health, magicka and stamina growth is now part of MFO itself.** Every follower MFO manages grows by their class when they level, with or without the progression add-on. A Melee follower leans on health, a Ranged follower on stamina and a Mage on magicka. A follower on Auto gets a class too. MFO picks it from their gambits first, then their best combat skill, then their game class. Their growth also stays at your own rate, as it already did for progression followers. The add-on can still fine tune the split for its classes. A follower left on Auto is no longer marked as a fixed stat follower by mistake.
- **Followers whose growth MFO never shaped keep what they have.** A progression follower left on Auto, or without a class, was skipped before. MFO now takes their current health, magicka and stamina as their new starting point. Nothing is taken away. A wrong fixed stat mark on them is cleared. This happens once, for followers loaded from a save. A follower you enroll now keeps the usual protection on their first level jump.
- **Going back to an older MFO loses this growth record.** Versions 2.0.12 to 2.0.16 do not keep the new record for followers outside the progression add-on. Their next save drops it. Coming back to this version starts those followers fresh from their current stats.
- **The menu can be translated without touching the DLL.** Every word on the Field Orders board, the Followers and Gambits tabs, the Progression tab and the on-screen strip is now a named line in a text file. Make `MFO_<LANGUAGE>.txt` in `Data/Interface/Translations/` (the same place and format MCM Helper uses) and the menu follows the game's language. A line you leave out stays English. `MFO_ENGLISH.txt` ships as the template and `Docs/TRANSLATING.md` explains the rest.
- **Columns grow to fit longer words.** A translated header or state no longer gets cut off in the Followers, Gambits and skill lists. Controller navigation works the same.
- **Bad translation lines cannot break the game.** A line with a missing or wrong `{1}` marker is skipped and MFO says so in `MFO.log`. The English text is used for that line.
- **Archers pick the ranged weapon that has ammo.** A follower with a bow and a crossbow now draws the one they can actually fire. A weapon with no matching ammo sorts below any that has some. If none has ammo, the old order stands. Perks that test for a bow or a crossbow in hand nudge the pick toward that kind. The vanilla Archery perks name the bow keyword that both kinds share, so they favour both alike. Modded guns work the same way, because the match comes from the weapon's own record. Loot and shopping then chase the ammo for the weapon they picked.
- **The board and HUD hotkeys start empty.** They no longer show a key in the MCM until you pick one. `iBoardKey` and `iHudKey` default to -1, and any value of 0 or less means no key. If your MCM still holds the old 0, MFO clears it to -1 once on upgrade. Pick a key and it stays.
- **Followers make lockpicking sounds.** While a follower works a lock you hear the pick at their position, and a pick snaps with the vanilla break sound at them for each pick they break. The sound gets quieter with distance, so a follower picking a lock far away is faint. MFO.esp carries its own copies of the two vanilla sounds for this, because the vanilla ones always play in your ears. They follow your sound effects volume.
- **Follower pickup sounds play at the follower.** When MFO sends a follower to pick up gold or an item, you now hear it from where they stand, and it gets quieter with distance. Before, it sounded as if you had picked it up yourself. The game does place that sound at the follower, but the item sounds have no falloff, so they play at full volume anywhere. For the pickups MFO starts, MFO gives the sound the game's own positional setting. Your own pickups and everyone else's are unchanged. `MFO.log` notes each one with `[pickupsnd]`.
- **Lockpicking sounds really come from the follower now.** The lock and pick break sounds were still playing in your ears at full volume, whatever the distance. They now play at the follower and fade with distance.
- **The Followers tab shows where retained followers are.** A follower you are not currently travelling with now lists their current cell next to their name, or the location name if the cell has none.
- **A healer's heal is no longer starved by their own attack spells.** While a heal waits to start, it holds for up to 4 seconds. Attack rules ranked below it let go of the other hand, so the heal can start. Rules ranked above the heal still win. Normal play resumes the moment the heal fires.
- **A retreating follower finishes the spell they are casting.** The retreat waits a moment for a cast in flight, up to one and a half seconds, so a heal is no longer cut off mid-cast. When the retreat starts, any heal they had lined up is dropped at once instead of lingering.
- **A retreating follower can still heal themself.** While they fall back, a self heal rule keeps working once they are out of combat. They never heal others, attack or buff while retreating, and the walk is not disturbed.
- **A follower no longer ends up wearing the outfit the game forces back on them.** With Harbinger installed, followers in armor now ask for the best armor they own in every slot at once. An outfit piece the game puts back on them is no longer kept just because they are wearing it. A piece you put on them yourself still stays.
- **The Logistics MCM page no longer shows a blank row without Legacy of the Dragonborn.** The controls that only matter with that mod installed now sit at the end of the page, so nothing is left empty in the middle.

## v2.0.16 -- Heals are animated in combat again

- **Smarter gem choices for followers.** With the effect-aware gem option on (it is off by default), a follower no longer swaps a good gem for a Focus, Echo or Conduit that would do nothing. They keep a support gem that works and drop one that does not when a better gem turns up. They stop pairing a gem with gear it does not suit. A follower with two identical weapons now carries the right weapon's gems over when they replace one, with no more failed retries on the second weapon.
- **Fewer gem warnings, and no socket bounce.** A gem a follower's gear keeps refusing no longer re-warns every time something unrelated changes in their pack. A fully socketed item no longer pulls out a worn gem every minute and puts it back for a gem it cannot take. An item with an open socket can still warn about a refused gem about once a minute.
- **Museum deposits work again.** Followers finish the hand-over at the crate and the items ship, instead of the trip ending the moment the give animation starts.
- **Lockpicking works again, with one animation per lock.** A follower picks a lock in one go. They no longer enter and leave the animation over and over, and a failed attempt waits before they try the lock again.
- **A follower no longer wastes a heal on an ally who cannot be healed yet.** A heal stops on an ally who is down and out, where it cannot land, instead of casting into them.
- **A heal on an ally lying on the ground no longer restarts every few seconds.** A follower keeps healing the same downed ally through a flickering line of sight, so the heal lands instead of starting over. The follower keeps the heal ready and casts it the moment the ally is back in sight.
- **Followers judge line of sight themselves for spells and bows.** A heal or a shot no longer waits on the game's stale sight answer, so heals stop hopping between targets and heals aimed at you get served.
- **The menu remembers where you put it.** The Field Orders window reopens at the position and size you left it, even after you restart the game. It is saved in `Data/SKSE/Plugins/MFO_UI.ini`. Delete that file to go back to the centred default. If your resolution changes, the window is kept on screen.
- **Heals are animated in combat again.** With Harbinger installed, a follower in combat casts their heal gambits with their own hands and the real cast animation. Self heals, heals on an ally, heals on you and Auto heals all work this way. Out of combat heals still land instantly for now.
- **One heal at a time, lowest health first.** An Auto heal no longer lands on the whole party at once. The follower heals whoever is lowest, finishes that cast, then picks again. A channelled heal like Healing Hands runs until the target is full.
- **Heals use the left hand.** An attack spell or a weapon keeps the right hand. A weapon an equip rule holds in the left hand steps aside for the heal and comes back after. The follower's own off-hand weapon or torch comes back when the fight ends, as before.
- **Gambit order decides the left hand.** An equip rule above a heal keeps its weapon, and the heal waits. A heal above an equip rule borrows the hand, casts, and gives the weapon back. A shield or two-hander no longer knocks a heal out of the hand mid-cast. A two-hander comes back right after the heal. A shield comes back right after the heal if the follower was hit during the cast, otherwise on the next hit or when the fight ends.
- **An equip rule's shield is held by gambit order too.** A shield an equip rule puts on a follower for their perks is now kept against a heal that sits below that rule, the same as a weapon. A heal above the rule still borrows the hand.
- **A channelled heal keeps the left hand between bursts.** A long heal like Healing Hands restarts every 8 to 15 seconds. A lower attack rule no longer grabs the left hand in that moment, so the heal carries on without a gap.
- **One heal road at a time.** When a follower enters combat while an instant heal is still running on them, that heal stops as the animated heal takes over, so the two never overlap. Out of combat a follower no longer starts an animated heal that the end of the fight would cancel right away.
- **A heal stops when it can't land.** If the ally dies, runs out of reach or goes behind a wall, the follower lets the heal go and moves to the next rule. A wall has to be seen twice in a row, and never while the heal is still getting ready to cast.
- **Heals no longer hop between allies.** A line of sight that flickers no longer makes the follower swap the ally they are healing every second. They keep the hurt ally until the heal has had time to start, and an ally at or above the rule's health threshold is never picked.
- **A held charge no longer blocks a heal.** An attack spell the follower has fully charged but cannot fire, because every foe is out of sight, steps aside for a higher heal rule at once. The charge is let go after a few seconds and is not started again until the foe is in view.
- **The MCM toggle now says what it does.** "Animated heals in combat" is on by default. Turn it off and every heal lands instantly with no animation. If you update from an older version, it is switched on once for you. Turn it off again and it stays off.
- **New log lines.** [heal] says when a heal takes the instant road and why. [heal-obs] now also reports animated heals, with road=claim.
- **The menu only drags by its title bar, and resizes from any edge.** Before, you could drag the Field Orders window from anywhere in it, which fought with sliders and lists. Now you grab the title bar to move it. Drag any edge, or a bottom corner, to resize it. The combat HUD stays fixed.
- **Hotkeys for the board and the HUD.** Two new keys in the MCM Interface page, or `iBoardKey` and `iHudKey` in the INI. The board key opens and closes the Field Orders board, the same as casting the Field Orders power. The HUD key turns the combat HUD on and off. Both are unbound until you pick a key.
- **New condition: Foe: Multiple within.** It is true when a foe has at least 2 other foes within the distance you set of it. That is a cluster of 3 or more. The follower picks the middle of the cluster, the foe with the most others near it, and it has to be one they can see. If two tie, they pick the one closest to them. Use it for area spells like Fireball, Chain Lightning or a Fear shout. It is in the Combat gambit list next to Foe: Count at least.
- **A heal takes the hand at once.** A heal rule near the top of the list no longer waits behind an attack spell lower down. If the ally is down or under the rule's threshold, the follower drops the attack mid-charge and heals. Any other higher rule gets the hand as soon as the attack in progress fires (before, a follower who kept recasting Incinerate never let the heal above it through).
- **Heals pick an ally they can see.** An Ally HP below rule with a heal skips an ally behind a wall and heals the most hurt ally in sight. If nobody hurt is in sight, the rule passes to the next one. Before, the follower kept picking the ally behind the wall and every cast was refused.
- **Walk-to-loot gait works, and reads right.** The MCM offers Walk, Jog and Run, slowest to fastest, named for what you see in game. Run is the default. The old sprint is gone (it looked like a sprint, not a run). A saved Fast walk becomes Jog, which is the same speed.
- **Fewer false alarms in the log.** The [heal-obs] line no longer calls a heal missed when it landed. A heal counts as landed if its effect was on the ally, or their health went up.
- **New log line: [stall-probe].** While the party fights and a follower is not in combat themselves, MFO.log notes every 2 seconds how far they moved, their AI package, and what you are fighting. It changes nothing. It is there to explain followers standing around after a fight.
- **A load screen no longer drops a follower.** A follower who is missing from the party list while a loading screen is up is held, not counted as gone. They are no longer released and stripped of their orders just because the load took a while.
- **A melee or ranged follower no longer casts with the weapon hand when style control is off.** With the weapon style debug switch off, a follower who is briefly empty handed keeps their right hand for the weapon. Before, the spell took it and the weapon pushed it back out.
- **A free off-hand perk no longer counts as a fists perk.** A one-hand perk that only asks for an empty left hand does not make a follower with a weapon drop it. Only a perk that needs the right hand empty counts.
- **A caster no longer keeps a spare dagger they never fetch.** What a follower keeps to sell or hold now follows the same melee rule as buying and looting, so a base caster does not hold on to a second one-hander.

## v2.0.15 -- Followers pick locks and ship relics to the museum

- **NEWEST HARBINGER REQUIRED: use Harbinger 0.9.10.** Lockpicking, museum drop-offs, the fight leash and staying out of the fight during a retreat all need it. MFO still runs with Harbinger 0.9.5 or newer. Those features just stay off.
- **A downed follower does nothing.** A follower who is bleeding out, knocked down, paralysed or stuck in a kill move no longer casts, drinks, loots or runs any gambit. Before, Jesper could lie in bleedout and still throw instant heals at himself and the rest of the party. A heal he was channeling stops the moment he goes down. His rules run again once he is back on his feet.
- **Healing a downed ally still works.** A follower who can act can still heal a friend who is down.
- **Heals have their normal reach.** A heal on someone else reaches as far as your own cast of that spell would, and needs line of sight. Healing Hands and Heal Other reach across a room. A self spell like Fast Healing or Close Wounds cast on an ally reaches as far as Heal Other. Before, a follower healed anyone within 3000 units, through walls. An Ally HP below rule with a heal picks the most hurt ally he can reach, not one he can't.
- **New log line: [bleed].** MFO.log notes when a follower goes down and when he gets back up, with his health, and which MFO heal or potion landed on him last.
- **Melee followers stop chasing dragons in the sky.** A melee follower no longer picks or runs after a foe flying out of his reach. He attacks a foe he can reach if there is one. If every foe is up in the air, he stays close to you (with Harbinger installed) until one comes down or lands. A dragon hovering low enough to hit still counts, and so do netch, wispmothers and other floating creatures.
- **Followers stop swapping relics when a companion falls behind.** A follower left in another room still counts toward the museum. His companions no longer strip their own gear to cover for him.
- **No more "player put on" for a relic MFO took off.** A relic MFO takes off and later allows again is not mistaken for your choice.
- **No lockpicking mid-fight.** A follower never starts picking a lock while he or you are in combat. With his weapon out, he puts it away first.
- **Followers finally sell ammo.** Arrows and bolts now pass the vendor's check. Before, every blacksmith turned them down.
- **Fewer empty trips to the vendor.** Another follower's trade no longer sends a follower back to a vendor who still cannot pay for anything he offers.
- **Foe: Ranged covers casters at range.** It now means a bow, a crossbow, a staff, or a spell cast from a distance. Foe: Spellcaster stays the same.
- **New condition: Foe: Mechanical.** Picks the nearest Dwemer construct: spiders, spheres, centurions and the like. Ghosts, skeletons and ash spawn do not count.
- **Gambit labels read one way now.** Every condition that starts with a subject is written the same: Foe: Dragon, Foe: Targeting me, Ally: HP below, Self: Magicka below. The % sign left the labels, since the value already shows it. Cast at foe/ally is now Cast on target, and Dark is In the dark. Your gambits keep working (only the text changed).
- **Museum drop-offs come first.** A follower with the Loot museum items gambit who carries relics the museum needs heads for a Museum Shipments crate as soon as one is inside his leash. He stops a loot run for it, unless he is fetching a museum item. Then he drops that off too. Only combat and heals come first.
- **Several followers can drop off at once.** Each follower runs his own trip. A failed walk only holds back that follower at that crate.
- **The leash is the limit for drop-offs.** A follower only walks to a crate inside his leash, and turns back as soon as you move out of it.
- **Blocked crates still get their delivery.** A follower whose walk stops within reach of the crate hands it over from where he stands, as long as he is on the crate's floor. Each failed walk lets him deliver from a little further out next time, like looting. The Riften crate's own collision box stopped every walk 11 units short.
- **Relics are not for wearing.** A follower with the Loot museum items gambit no longer puts on armor or a shield the museum still needs, and outfit refreshes can no longer put relic armor on him. A relic the game or his own AI put on him is shipped at the next drop-off. A relic you gave him stays, and so does his only bow, crossbow or melee weapon.
- **Followers sell ammo they cannot fire.** Bolts with no crossbow, or arrows with no bow, go to the vendor. A follower keeps as many as his own ammo gambit asks for.
- **No more empty trips to the vendor.** After a visit that sold and bought nothing, a follower leaves that vendor alone until something changes or the vendor restocks. He also skips a vendor who cannot afford anything he offers when he has nothing to buy, until the vendor restocks.
- **Mages and archers keep their hands off shields.** A follower who fights with a two-hander or a bow, or a pure mage with no shield perks, no longer equips a shield. Spellswords and sword-and-board fighters keep theirs.
- **Mages no longer swap their clothes back and forth.** A mage follower wears his best piece for every clothing and jewelry slot at once. When an outfit refresh strips them, they all go back on together.
- **MFO no longer takes over equipment when Harbinger turns its equip control down.** If Harbinger's equip control is not installed, the game equips the follower as usual. MFO never strips a weapon it cannot replace.
- **MFO keeps its last five logs.** At launch MFO.log moves to MFO.log.1, the older ones move up to MFO.log.5 and the oldest is dropped. A crash or freeze session's log now survives a few relaunches. A log that cannot be moved is noted in the new log and startup goes on.
- **Loot museum items picks up loose relics too.** A relic the museum still needs, lying on a table or a shelf, is looted the same as one in a chest. Every other loot gambit already took loose items.
- **Loose arrows and bolts follow the trade-up rule.** A follower passes over a loose stack worse than anything he carries, the same as in a chest.
- **Loose items are safe to leave around.** A follower never takes a museum display, anything in your home or the museum halls, a quest item, or anything owned. In a town, inn, house or shop he takes a loose item only when neither the item nor the room has an owner. The log names the reason once for each item he leaves.
- **Followers pick up COIN coin purses.** With Coins of Interesting Natures installed, a follower with a gold or valuables loot gambit harvests the coin purses he finds. COIN's regional coins in chests and on bodies count as gold loot too.
- **Followers leave wildlife alone.** Engage on sight no longer sends a follower after elk, deer, rabbits, foxes or any other animal that never attacks. If you attack one first, he joins in.
- **Museum relics stay in the pack.** A follower no longer fights with a relic he is carrying for the museum while he has another weapon of that kind. If the relic is his only one, he uses it until he ships it.
- **A relic a follower picked up and put on himself still gets shipped.** Only relics he would have dropped anyway, and only while he still carries a weapon he can fight with.
- **What you drop on the ground is fair game.** A follower may pick up an item you dropped, like any other loose item.
- **A museum relic you give a follower is never shipped.** MFO remembers each relic you hand over or put on him in the trade or gift menu, until he no longer carries it. A relic you gave him stays in his hand. The record is kept in the save, so it survives a reload. Ordinary items you give him are fair game and are not recorded.
- **A follower carrying lots of potions keeps MFO's spell control.** Before, too many potions switched off MFO's say over which spells he picks in combat. Now he keeps the best potion of each kind for his own combat drinking and the control stays on.
- **Bow users stop buying and looting bolts.** Arrows and bolts are told apart correctly again without the ItemCatalog patcher.
- **A follower who is losing now runs back to you.** Confidence watches how fast he is losing health. A duel he is losing badly sends him back well before he is nearly dead.
- **Strong enemies count for more, weak ones for less.** A dragon weighs about four times a mudcrab. A pack of mudcrabs no longer sends a healthy follower running.
- **A crowd alone no longer forces a retreat at full health.** Five even enemies keep him fighting while he holds his own. If the pack starts hurting him, he falls back.
- **Engage on sight needs a margin.** A follower only starts a fight he could keep fighting after the first hits. At full health that is about five even enemies.
- **The combat log line shows the new inputs.** The [sense] line now reads his own combat state, the weighted enemy load, his health loss per second and the trend factor.
- **Followers pick locks on chests.** A follower out looting walks to a locked chest, picks it with the lock picking animation and then loots it. His odds come from his own Lockpicking skill and perks, worked out the way the game's own lock picking works. Picks he breaks come out of his own pack.
- **He never starts a lock he would fail.** If the lock needs more picks than he carries, he leaves it alone and spends nothing. He tries again once he carries more picks or his skill goes up.
- **Owned chests stay off limits.** A follower never picks a lock that would be a crime.
- **It needs Harbinger 0.9.10 (API v17).** Without it, or with an older Harbinger, followers skip locked chests. They no longer loot through a lock.
- **Followers pick locked doors that block a loot trip.** When a locked door stops a follower on his way to an item, he walks to it, picks it with the same animation and odds, and carries on to the item. Owned doors, and doors into houses, shops, inns or other lived-in places, are left alone.
- **New option: Legacy of the Dragonborn awareness.** Off by default, and only shown when LOTD is installed. Turn it on and followers know what your museum still needs. LOTD's own shipping message shows once when you turn it on.
- **New loot gambit: Loot museum items.** It appears on the board while the option is on. A follower takes the relics the museum still needs and nothing it already has, counting what you and the other followers carry and what is already on its way.
- **Followers ship museum items for you.** A follower with that gambit, carrying needed relics, walks to a nearby Museum Shipments crate, hands them over with a proper give animation and puts them in. LOTD delivers them to the museum as usual. It needs Harbinger 0.9.10 (API v17). Without it the gambit does nothing.
- **A relic the museum needs is never sold or dropped.** Selling, making room for better gear and trading up ammo all leave it alone. Relics you gave a follower are never shipped.
- **The walk-to-loot gait setting works on Harbinger's travel road.** With Harbinger 0.9.8 or newer, a loot trip walks, jogs, runs or fast-walks as the setting says. A changed setting applies from the next trip leg. MFO's own travel packages (Harbinger absent) are unchanged until that road's gait is proven.
- **Loot trips on Harbinger's road now listen to why a walk stopped.** Arrived means loot now. A vanished target means the next item at once. Blocked by someone standing in the way means the item goes later in his list. Blocked by a gate means the item is skipped until the gate changes. MFO no longer runs its own blocked timer on that road.
- **A follower sent back to the same item walks again.** Before, a second trip to an item whose first walk had ended never started.
- **The loot log says why each Harbinger trip leg ended, once per leg.**
- **Loot trips respect Automatic Follower Teleporter.** When that mod is installed, MFO reads its distances and logs them. While your weapon is drawn, MFO never plans a loot trip past its teleport distance, and it ends a trip that drifts toward it. A trip that crosses it anyway can still be teleported. Sheathed, the normal leash returns.
- **A follower moved mid-trip carries on cleanly, with or without a teleport mod.** Fast travel, a door, a mod's teleport or any other sudden jump to your side ends the trip leg, and he picks the next item near him. The item is not marked as failed. Nothing changes unless he really jumps.
- **New option: followers engage enemies on sight.** Off by default. Turn it on and a follower who can see an enemy near you starts the fight with the nearest one, even in the middle of a loot run. His own gambits take over from there.
- **It needs Harbinger 0.9.9 or newer.** Without it the option does nothing.
- **New slider: how far they react.** Engage on sight range is the farthest a follower will spot and charge an enemy, measured from him. Default 2000 units, about 29 m. The leash from you still caps it.
- **It only works while Auto-retreat is on.** A follower who starts a fight can still fall back. He also holds off while his last retreat is cooling down or while he is too hurt for the enemies that would join the fight.
- **He does not start fights while you sneak.** A second option lets him.
- **He never starts a fight with guards or townsfolk.** Anyone whose attack would be a crime is left alone unless they are already fighting you or a follower. Your summons and thralls, and enemies who are tied up, bleeding out or scripted to ignore fights are left alone too.
- **A follower you told to wait stays put.** So does one whose gambit list has a Wait rule that is winning.
- **No fights started in towns, inns, houses or other lived-in places.** Unless you are already fighting, followers do not start a fight while you are in one, or with an enemy standing in one. A dungeon under a town still counts as a dungeon.
- **No endless re-tries.** If the game refuses the fight, or the fight ends with the enemy still around, he leaves that enemy alone until it dies, leaves, stops being hostile or is far from you.
- **Followers swap up while looting and shopping, arrows and bolts included.** Ammo is ranked by damage, then by value. Only the kind a follower shoots is judged: arrows for a bow, bolts for a crossbow. A follower keeps his best rounds up to his "arrows below" number, and never fewer than 50. Anything weaker than that is obsolete. The weakest goes first. Enchanted and elemental ammo, and ammo you gave him, is never dropped or sold.
- **A follower drops obsolete arrows into the body when he loots better ones.** He no longer picks up arrows he would drop straight back.
- **A follower sells obsolete arrows and bolts at a vendor, and buys better ones.** An archer with a stock of iron buys steel or better after his gear, with at most a quarter of what is left in his purse. The iron sells on the next visit.
- **A follower with the Loot equipment gambit also takes better ammo of his kind from a body.**
- **A better weapon or armor piece that is too heavy to carry is still taken when dropping gear he already replaced makes room.** This needs the economy on. The least valuable replaced gear goes back into the body first, and only once the new piece is in his pack. Nothing worth more than the new piece is dropped. Worn gear, enchanted gear, his own signature gear, quest items, gear you put on him, and gear that may hold gems are never dropped.
- **With Harbinger's equip authority, an archer MFO holds on his bow gets his best arrows, when he has at least 20 of them.** Arrows you hand him through the trade menu stay on. Before, he kept whatever arrows he last had equipped.
- **A mage no longer sells the backup dagger he just looted.**
- **A retreating follower stays out of the fight on the way back.** With Harbinger 0.9.10, the game cannot pull him back into combat while he walks to you. MFO takes him out of the fight once, the moment Harbinger holds the door shut. Enemies can still hit him on the way. Once he reaches you he fights again if the enemies come to him. Older Harbinger or none: the retreat works as before.
- **Followers do not chase too far from you in a fight.** With Harbinger 0.9.10, a follower who is farther from you than his confidence leash does not run after a foe that would take him farther still. A confident follower ranges wide. A hurt or outnumbered one stays close. He still fights whatever comes to him. Older Harbinger or none: no change.
- **Not all of this has been played yet.** Lockpicking, museum drop-offs, loose loot, engage on sight, retreat and the fight leash ran in a test session. The fixes made after it (downed followers, heal reach, flying foes, relic swaps, ammo sales, the new gambit labels) have not been tested in game yet.

## v2.0.14 -- Followers fight the foe you picked and fall back when losing

- **Use Harbinger 0.9.9.** It adds the target pin this version uses. MFO still works with 0.9.8, just without the pin.
- **With a Harbinger that has the target pin (ABI v13), Harbinger holds the foe your gambit picks.** An Attack, power attack or offensive spell gambit now tells Harbinger which foe to fight, and Harbinger answers the game's own target choice with it. MFO no longer writes the target itself when that Harbinger is installed. Without it, or with an older Harbinger, MFO steers the target the old way.
- **A lost or dead foe lets go by itself.** When the foe dies, is lost, unloads, or the follower dies, Harbinger ends the pin. The follower's gambits then pick again in their normal order. A foe that was only lost for a moment is pinned again once the gambit can see it and still wants it.
- **Gambits no longer pick a foe that is too far away to be loaded.** Harbinger cannot hold a foe like that, and the follower could not reach it anyway.
- **A losing follower runs back to you.** Auto-retreat used to cancel itself. Pulling the follower out of the fight often ended the whole fight on paper, and MFO then called the retreat off half a second later. Now a retreat ends when he reaches you, when no enemy near him is still fighting, or after 30 seconds.
- **He fights at your side, not back out there.** A follower who reaches you while the fight is still going badly for him stays by you for about ten seconds, or until he is fully healed, instead of walking straight back in. If the enemies come to him he fights them beside you. He is never held out of a fight at your side.
- **More than one follower can retreat at once.** With Harbinger installed each follower retreats on his own. Without it only one can retreat at a time, as before.
- **Retreat is no longer once per fight.** After a retreat ends MFO waits at least 10 seconds before the next one. A retreat that could not start is tried again after the same wait.
- **Safer disengage.** The call that pulls a follower out of combat now runs on the game's main thread, once when the retreat starts and again only if an enemy drags him back in.
- **Clearer retreat log.** The `[retreat]` line shows the confidence that triggered it, and `[sense]` lines show the distance to the player.
- **Behind the scenes the loot, cast, progression and Harbinger code moved into their own folders.** Every function was proven identical to before. Nothing should behave differently.

## v2.0.13 -- Summons stay up, loot trips work around gates, Japanese names show

- **MFO now checks every game address it uses when the game starts.** Each hook and engine call is compared against a table checked by hand for Skyrim 1.6.1170 and 1.5.97. If one does not match, that one feature switches off and the log says which. On a game version MFO has no table for, its hooks stay off and the log says so. Harbinger does the same.
- **Use Harbinger 0.9.8 with this version.** MFO 2.0.13 still runs with Harbinger 0.9.5 or newer.
- **Followers leave your museum shipping crates alone.** With Legacy of the Dragonborn installed, a follower could loot the items you had put in a town, inn or house shipping crate for the museum. Those crates are now off limits, the same as the museum's own drop-off boxes.
- **Summons stay summoned.** A summon gambit set to cast on the follower himself kept dismissing its own creature about three seconds after casting it, then cast it again. One fight could burn through twenty of them and all of his magicka. MFO was treating the summon like a spell he holds, and ended it when he stopped holding it. Now a summon is cast once and left alone. It lasts its full duration or until it is killed.
- **A summon is cast once, whatever it targets.** Self, the player, an enemy or Auto all mean the same thing for a summon: the follower conjures it one time. On Auto it used to be cast once for every member of the party at the same moment.
- **A killed summon comes back right away.** When the creature dies, the follower summons it again the next time his gambits run.
- **Each summon spell tracks its own creature, and the list decides how many he can have.** A live familiar only stops the familiar rule. A second summon spell is only cast if the follower has room for another creature. That limit is the one your load order sets (the game setting plus perks like Twin Souls), the same number the game uses. If he is full, the second rule waits until one of his creatures dies. The one he summoned first keeps its place.
- **Summons no longer lock the follower's hand.** A summon used to hold his left hand, which kept his heal and damage spells from firing.
- **In and out of combat work the same.** The only difference is which gambit list the rule is on.
- **This may be what froze the game with Serana.** Her summon, cast from a gambit, could hard freeze the game. It is not proven yet that this was the cause. Please try it. Bound weapons and raise dead spells are not affected.
- **Japanese names show on the board.** On a Japanese game, follower, item, spell and skill names drew as rows of diamonds. The board's fonts have no Japanese letters. MFO now ships a Japanese fallback font (Noto Sans JP) and uses it for any letter the main fonts lack. The game's own names now show in Japanese and in any other language that font covers. Korean and Simplified Chinese are not covered yet. MFO's own labels are still English.
- **Names on the HUD line up.** The name column was padded by bytes, so a Japanese name pushed the rest of its row out of line. It is now padded by width.
- **Looking up a form from a background thread is safe now.** MFO finds items, spells and actors by ID from its worker thread and from combat hooks. The library underneath read the game's list of forms there without taking its lock. If the game added a form at the same moment (a spawned actor, a placed marker, a dropped item), the read could land on memory the game had just moved and crash, or come back empty. It now holds the game's own lock for the lookup, the same way the game does. Nothing else changes. A lookup only waits while the game is in the middle of adding or removing a form.
- **A follower who gets beaten to a chest goes straight to the next one.** When another follower or you emptied the urn or body he was walking to, he used to walk the whole way there and find nothing. Now he notices on the way, within a second, and turns to the next item on his list. Several followers can head for the same thing, and whoever is late just moves on.
- **A follower stuck at a gate skips what is behind it and keeps looting.** When a follower walks into a closed gate or a jammed doorway, the game holds him in place (it calls this Movement Blocked). He used to stand there for up to 45 seconds and then try the next item the same way, into the same gate. Now after 3 seconds of that he looks at what is in front of him. If nobody is there, it is a real gate: he skips the item, and the other items in the room past the block, and goes on to the next one he can reach. He only comes back to you when nothing he can reach is left.
- **Skipped items come back when the way opens.** Pull the lever, open or close a door or gate near them, or leave and come back, and the items behind it are back on his list. There is no timer. A follower walking through a door does not count, so he does not talk himself back into the gate he just skipped.
- **A follower blocked by a person changes his order instead.** If it is you, another follower or any NPC standing in his way, nothing is skipped. That item moves later in his list and he takes his next one first, preferring one that leads away from whoever is in the way. Two followers jammed in a doorway both turn around this way and get unstuck. The item comes back in its turn.
- **With Harbinger, MFO no longer pokes a loot trip Harbinger is running.** On a trip that goes through Harbinger, MFO used to push its own package re-check at the follower when the walk had not started. That is Harbinger's job. If the trip has not started within 5 seconds, MFO moves on to the next item through Harbinger instead.
- **No more false "not engaged" warnings.** The log warned that a loot trip had not started about a second after it was sent, which is before the game usually starts it. It now waits 3 seconds, and says so when a trip starts late. Harbinger trips are labeled as Harbinger (CH19) trips in the log instead of "legacy alias route".
- **The gem swap-up no longer spends one loose gem twice.** With the swap-up on, two items could each pop out their weakest gem for the same single loose gem. One got it and the other put its old gem back. Now the gem is reserved for the first item.
- Built on CommonLib mit-3.7 F1b (registry 3.7.0#4). The startup self-check now also verifies the two lock functions on both runtimes. The log line reads 53/53.

## v2.0.12 -- Loot trips walk on Harbinger, and followers grow at your rate

- **Followers walk to loot through Harbinger.** With Harbinger 0.9.7 or newer installed, the walk to a corpse or a chest now goes through Harbinger's travel command instead of MFO's own packages. Without Harbinger, or with an older one, MFO walks them there itself, the same as before. A follower can still loot a corpse. A trip only ends early if the target dies while he is on his way there. The setting is bLootTravelViaApmfTravel in MFO.ini and it is on by default.
- **Update Harbinger along with this version.** MFO 2.0.12 expects Harbinger 0.9.5 or newer. With Harbinger 0.9.4 or older it runs as if Harbinger were not installed.
- **The [L] on the board now lights while a follower walks to loot.** Before, it only lit for a moment when he actually picked something up. It now also stays lit for the whole walk, but only once he is really on his way. A trip that has been sent but that he has not started yet stays dark.
- **Followers pay the full magicka for a held heal.** A follower channeling a heal or a damage stream on MFO's direct road paid for about half of it. He was charged one second of the spell's cost per beat, but beats land more than a second apart, and the heal kept running for a few seconds after the last beat. He now pays for every second the spell actually ran, and the rest is settled when the stream ends. He can never be charged more magicka than he has. When he runs dry the stream stops, as before.
- **The cost itself was already right.** MFO asks the game for the spell's price, and that price already includes the caster's skill and his cost perks. It is the same number the game uses when a follower casts on his own.
- **The walk-to-loot gait setting is marked as not working.** Followers run on loot trips whatever the setting says, and it looks like it never changed anything. Run is the speed built into the travel packages and also the default, so it only ever appeared to work. The MCM now says so instead of pretending. A real fix is planned.
- **Followers' health, magicka and stamina grow at the player's rate.** The game gives a leveling NPC 15 points a level (the 10 you get plus a 5 point health bonus for NPCs). MFO passed all 15 through, so a follower pulled 5 points further ahead of you every level. By level 27 that is 130 points. Now a follower gets no more per level than you actually gained that level, reshaped by his class the same way as before. The points the game hands out past that are held back and remembered, so a later level or a save and reload never counts them again. A follower who does not level on his own (fixed stats) is untouched. He already tracked the player.
- **Existing saves are corrected once.** The first time you load an older save, each leveling follower's past growth is recomputed at the player's rate and the extra comes back off. He never drops below where he was when he joined. If he is hurt when the correction lands, he is healed by the health it took, so it can never knock him down. The log prints one line per follower with the old and new numbers. Saves made after that carry the new record and are never corrected again. (Load the save in an older MFO and it skips the progression record, the same as any newer save.)

## v2.0.11 -- A follower who ends up bare gets dressed again

- **Gear MFO asked for and did not get is asked for again.** Skyrim puts a follower's own starting outfit back on whenever the cell around him loads, which shoves off whatever MFO dressed him in. MFO and Harbinger between them had the right answer the whole time, but MFO only spoke up when its gear list changed, so once the right list had been sent nothing was ever sent again, even with not one piece of it on the follower's body. On the deck that left a follower standing bare for two and a half minutes while MFO worked out the right robes seven times over and said nothing. A piece that is on the list and not on the follower is now treated as a change and the list goes out again, at most once every three seconds. This is the same fix the forced weapon in a follower's hand already had, now covering armor and clothing.
- **MFO no longer dresses a follower who is not there yet.** During a load screen the follower exists but his body does not, and a gear list sent in that window is filed and never worn. MFO now waits until he is really loaded in and sends the list then.

## v2.0.10 -- A follower with two spell gambits casts both of them

- **A follower with two spell gambits now casts both of them.** MFO picked one spell, put it in a hand and then refused every cast of any other spell for as long as that pick stood. The second spell you gave that follower was one of the spells being refused. So a mage set up with a heal and two attack spells cast the first attack spell over and over and never once cast the other, even while holding it charged and ready in the free hand. A spell you gave a follower as a gambit is now allowed to cast whenever the game reaches for it. Only spells you never gave them are refused. There are two hands and both of them work now.
- **A charged spell fires as soon as the game is ready to fire it.** MFO paced its own casts on a timer of its own, on top of the game's. A spell already charged in the follower's other hand sat there waiting on that timer instead of firing. On the deck it cost 3.7 seconds out of a 5.3 second hold. The game's own cast timing sets the rate now, which is what it was always going to be once MFO stopped fighting it. The separate hold that stops MFO putting the same spell back in a follower's hand every second is untouched.

## v2.0.9 -- Followers use the spells you gave them, gear follows the perks, and Skyrim 1.5.97 joins

- **Followers only put a spell in their hands if you gave them that spell as a gambit.** Until now MFO stopped a follower casting anything ungambited, but it never stopped them picking it up. So a mage would arm a spell you never asked for, hold it charged in both hands, and stand there doing nothing for most of the fight because every cast was refused. MFO now tells Harbinger exactly which spells that follower is allowed to hold, so the ungambited one is never armed in the first place. The list is built from the same gambits the cast refusal already reads, so the two can never disagree. Staves, scrolls and powers are untouched, exactly as their casts always were. The list lifts the moment the fight ends. Needs Harbinger. There is a toggle if you want the old way.
- **A follower whose spell takes a while to get off the ground keeps his other hand closed.** MFO holds the follower's free hand shut so the AI cannot slip its own spell in. That hold used to be dropped after four seconds if no cast had been seen yet, and the deck logs show a real attack spell takes closer to six seconds from the order to the cast, with the weapon swap in front of it. So the hold was being dropped on every single attack spell, and the AI armed its own spell in the freed hand under a second later. MFO now reads the game directly: while the follower is actually charging the spell you asked for, the other hand stays shut no matter how long it takes. The timer behind it was resized from the measured figure as well.
- **The log stopped crying wolf about spells that were firing perfectly well.** A warning said the framework's seats might not be firing a cast, after two seconds of no cast. A normal cast takes longer than that to even start charging, so the warning fired on every single one. It now waits longer and stays quiet entirely while the game is visibly charging that spell.
- **A shield a dual wielding follower can never use again gets sold.** MFO tells Harbinger not to put a shield back on a follower whose perks vote for two weapons. Nothing ever took the shield off, though, and the shop pass keeps anything a follower is wearing. So it sat on his arm forever, unusable and unsellable. A worn item in a category MFO itself has ruled out now goes through the same sale route that already handles gear MFO wants gone, and the sale takes it off his arm. A follower who has taken up dual wielding will sell the shield he was carrying, including one you gave him. His own signature gear is kept, and so is a shield holding a gem or one on the excluded list.
- **A follower whose forced weapon is released at the end of a fight puts it away instead of losing it.** MFO has to unlock a forced weapon when the fight ends, and unlocking it took it off the follower entirely, so he walked around with empty hands and nothing on his back until the next fight armed him again. The weapon now goes straight back on unlocked and he sheathes it. His own AI is free to switch weapons from that point, which is the whole reason the lock comes off.

- **A forced weapon no longer vanishes mid fight when the game loses the follower's target.** The equip gambits that read "foe within range" and "foe beyond range" measure the follower's current target. The game drops that target for a few seconds on a lost line of sight or a group retarget. MFO read that as "no foe in range" and after a short wait took the weapon out of the follower's hands while the fight went on around him. Now a dropped target while his group still has foes counts as unknown, not false, and the weapon stays. The weapon still comes off when the group is empty or the fight is over. The log says when a hold is kept this way.
- **The end of a fight is checked twice before anything is let go.** The game restarts a follower's combat from scratch at times, which reads as a fight ending and starting again inside a fraction of a second. The forced weapon already waited for two clear ticks before it was released. The rest did not: the cast lock, the spell consent and the weapon stance were dropped on the first tick, so a caster could lose his spell in the middle of a fight. Everything now waits for the same two clear ticks.
- **The previous log is kept.** At startup MFO.log becomes MFO.log.1 before the new log opens. A crash or freeze followed by a relaunch no longer wipes the only record of it.
- **Every log line reaches the disk at once, and a crash writes one last line.** The log used to be flushed once a second, so a hard crash lost the last second, which is the second that matters. Each line is now written through as it happens. On a crash MFO also writes one line with the fault code, the address as module and offset, and the thread, then hands the crash on untouched. Crash Logger still writes its report exactly as before.

- **Followers join a fight the party is in, even when the game has not flagged them.** The game's own "in combat" flag on a follower drops out for stretches of a fight. A lost line of sight to a dragon is enough. MFO used to read that flag alone, so a follower whose flag was off sat out the fight and only his heal rule could act. He looked frozen except for heals. The combat rules now run for every follower while the party is fighting: you, any follower, or a foe in the party's sights. A follower the game has not flagged yet still runs his rules, and his loot and upkeep keep going on the ticks where no combat rule acts. The same flag flap used to make a forced weapon vanish and come back mid fight, since the release keyed on it. Forced weapons now come off when the party's fight ends, not when one follower's flag blinks. The log prints one line when party combat starts and ends.
- **Healing followers no longer freeze in a fight waiting on a heal that never fires.** A follower with a heal gambit in combat used to hand the cast to the game's own AI and wait for it. The AI kept picking a different heal, the request was refused, and while the wait stood MFO also kept the other hand shut, so the follower stood there with no heal and no weapon. Heals and other Restoration casts in combat now go straight through MFO's own delivery, the same one that heals the party out of combat. Attack spells still go through the game's AI. When an attack spell request sits for four seconds with no cast, MFO opens the other hand again and says so in the log. If you had the animated heal package switched on, combat heals now land instantly instead of playing the hand cast. That toggle no longer changes anything.
- **Followers' gear is now declared to Harbinger, which keeps the game from putting other things on them.** With Harbinger installed, MFO tells it what each follower wears: the weapons in their hands, their ammo, the armor MFO picked and everything else they have on. Harbinger equips that set and refuses any other equip the game tries on that follower. So a dual wielder no longer gets a shield shoved back into the left hand by their own combat AI a second after MFO put the second weapon there, and a follower stops swapping back into the outfit the game wants. The first build only logs what it would have refused, so you can check the log before it is switched on for real. Harbinger also places the weapons in the hands MFO names, so a dual wielder gets the second weapon in the left hand from Harbinger itself. A piece you put on a follower by hand is kept. MFO leaves it on until it owns something strictly better for that slot, and then it stays in the pack instead of being sold. MFO without Harbinger equips gear directly, exactly as before. There is a toggle (on by default) if you want the old way. Harbinger now guards only the gear MFO chose, so followers still switch weapons on their own.
- **Loose gems always go into a free socket on worn gear.** A follower with a gem in his pack and an empty socket on something he wears fills it, including the second weapon of a matched pair. The pass only looks at gear MEO can socket and follows MEO's own rules, so a support gem waits for a two socket item and a weapon gem never tries a ring. When a gem stays loose the log says why in one line.
- **Skill points stay where they were placed. All of them.** A follower's automatic class skills used to move around every time they picked up or put on something, so a skill could drop a few seconds after it rose. Now every skill point is permanent once placed, whether the class placed it or you did. Each level adds its points by the class weights of that moment and nothing later moves them. Changing a follower's class only steers the levels still to come.
- **Every follower you already had gets one free respec after this update.** Their skill points were placed by the old system, which moved them around, and the update freezes them where they stand. The first respec on each of those followers costs no rapport, so points the old system placed in the wrong skill can be moved. Followers who join after the update do not get one.
- **The board tells you when a respec is free.** The respec line on the Progression board reads "free (one time)" for a follower who still has their free respec, and the confirm box says no rapport is lost. Once it is spent the line goes back to showing the rapport cost.
- **Respec returns everything.** A respec clears the perks as before and also returns every skill point since the follower joined, the automatic ones and yours. With manual points on, the whole pool is yours to place. With manual points off, the class spends it again straight away.
- **Unchecking a follower freezes them as they are.** Unchecking a follower in the box turns MFO off for them. Progression stops touching them the moment you do it. Their perks, skills and every point stay exactly as they were, and everything is remembered. Checking them again picks up where it left off and credits the levels they gained meanwhile, in skill points and perk points. No rapport is credited for the time away.
- **List perks come off when a follower joins progression.** Perks a follower already had in the trees the Progression board shows are removed when they join, so every tree perk they hold is one you gave them. Nothing outside those trees is touched. They stay off while the follower is enrolled, benched or not. No points are handed out for them. Each removal is written to the log. The removed perks are remembered so they can all be put back in one clean step when the mod is uninstalled. That step is not on the board yet.
- **Fixed a perk you could never finish.** A follower who came with the first rank of a perk could never be given the second. The rank they came with is now removed like the rest, so you can give them every rank yourself.
- **Followers fight with what they are perked for.** The perks a follower owns now decide their style inside a weapon class. Perks in greatswords make a follower strongly prefer greatswords when looting, keeping and buying weapons. Perks in swords do the same for swords. It is a strong preference, not a rule. A follower with greatsword perks and only a warhammer in the pack still fights with the warhammer. The class itself still goes to the higher skill, one handed against two handed, heavy against light. On an exact tie the perks break it. A follower with no style perks behaves exactly as before. This reads the perks themselves, so it works with any perk overhaul.
- **Followers wear the armor class of their higher skill and swap out of the wrong one.** A follower with more Light Armor than Heavy Armor now judges every piece by its rating times a strong bias toward light, and the other way round for a heavy follower. So a leather cuirass beats a steel one for a light follower, and he puts it on even when he is already wearing the steel. The old system only filtered what he looted, and the game itself dresses a follower by raw rating, so a follower who owned or was handed a heavy piece stayed in it forever. Perks nudge the choice inside the class. It is a strong preference, not a rule. A bare slot still takes any armor over nothing, and a real tier up in the other class still wins. The decision is written to the log.
- **Followers stop buying the wrong armor class.** Buying used the raw rating too, so a light follower with nothing on his head bought a heavy helmet over a light one. Buying now ranks by the same score as looting and keeping, and the trade line in the log names what was bought and sold.
- **The weapon a follower draws in a fight is the one they are perked for.** The perk preference used to steer only what a follower looted, kept and bought. In combat they still drew whatever hit hardest. Now the combat pick uses the same rule as the pack. A follower with sword perks who carries a sword and a slightly stronger mace draws the sword. It is the same strong preference, not a rule, so a big step up in damage still wins. A follower with no style perks draws exactly what they did before.
- **Followers dual wield when their perks say so.** A follower whose perks lean toward a weapon in the left hand now fights with two one handed weapons. They draw their best one hander in the right and the next best in the left, judged by the same perk preference. A follower whose perks lean toward a shield draws their best shield instead. No perks either way means nothing changes. The left hand always gives way to a spell, so a follower who casts keeps casting, and the weapon comes back when the cast is done. This reads the perks themselves, so it works with any perk overhaul.
- **Helmets count now.** Most vanilla helmets (the Imperial, Elven, Leather and Iron helmets, the Shrouded Cowl) are flagged as hair and circlet in the game data, not as head. MFO only looked for the head flag, so it never bought, kept or looted them, sold them as junk, and read a follower wearing one as bare headed. One follower swapped a Dwemer Helmet over a better Shrouded Cowl because of that. All three flags mean head now, everywhere: looting, wearing, keeping, selling and buying.
- **Dual wielders get and keep a second weapon.** A follower whose perks put a weapon in the left hand now loots a second one hander and buys one at a vendor, and keeps the best two instead of selling the spare. The second weapon goes in the pack, and the follower draws it in the left hand at the next fight. A dual wielder no longer picks up or buys a shield either. Two copies of the same weapon count as a pair.
- **Perks that decide gear are never marginal.** A perk whose conditions name a weapon type, an armor class or a hand is what MFO reads to decide a follower's weapon, armor and wielding style. Those perks now always count as effective, so a missing or odd verdict in the add on can't switch the style decision off. (The cause in the field was a stale progression add on with no verdicts at all. It is being redeployed.)
- **MEO gem problems are reported instead of retried silently.** MFO used to log a gem socket as done the moment it was queued, and one request could be retried every second forever when MEO refused it. MFO now logs what MEO answered, and when the same socket request keeps failing it says so once, points you at the MEO log, and backs off for a minute before trying again.
- **Fixed a follower dropping their only weapon.** Every actor carries a hidden "unarmed" weapon. The rule that clears a follower's off role weapons after a fight counted those fists as a weapon in role, so a follower whose one real weapon was off role could drop it and fight bare handed. Fists no longer count. A follower keeps their only weapon even when it is the wrong class for their skills. The exception is a follower with unarmed perks placed through the Progression board. Fists of Steel counts, and so does any perk that only works with empty hands. They can fight with their fists and the shed treats their weapons accordingly. The decision is written to the log.
- **Loot travel, the retreat probe and the cast alias fills now work on Skyrim 1.5.97.** The game call that fills a quest alias was only wired up for Skyrim 1.6. On 1.5.97 every feature built on it stayed off: followers never walked to loot, the retreat probe never ran, and the self and foe cast packages declined. The 1.5.97 address for that call is now verified against the game itself and wired in. It is wired for 1.5.97 exactly. Other 1.5 builds and VR still decline, since nothing was checked on them. The 1.6 call is the same one as before.
- **The left hand slot is looked up by its form now, and on 1.6.1170 that changes what your followers do.** MFO used to ask the game's default object table for the LeftHand slot through a library call. That call reads the table at the wrong place. On Skyrim 1.5.97 it turns up a bad pointer, so a follower equipping a gambit spell there would have crashed the game. On 1.6.1170 it read a flag off an unrelated form (a form list from Update.esm) and that flag is always zero, so on 1.6.1170 the call has always answered "no slot". That means every spell MFO equipped on 1.6.1170 was handed to the game with no slot, and the game picked the hand itself. It also means the dual wield off hand equip added in the last update could never run on 1.6.1170, and neither could the left hand unequips that go with it. The slot is the LeftHand form in Skyrim.esm on every version, and that is what the game itself fills the table from, so MFO asks for the form directly now. This is the first build where the LeftHand slot actually reaches the game on 1.6.1170. What you should see on 1.6.1170 for the first time: gambit spells land in the left hand, the log prints "GAMBIT equip off-hand" lines for followers whose perks favour a weapon in the left hand, a weapon MFO moved out of the left hand for a cast comes back to the left hand when the fight ends, and the per hand cast claims and left hand debts now get exercised for real. The log also stops claiming an off hand equip that did not happen. The equip line used to print "+ off-hand" whether or not the left hand hold went through, and on 1.6.1170 it never did. Now it says "+ off-hand" only when the hold happened, says "NOT held" and why when it did not, and a refused hold is an error line of its own. Checked against both the 1.5.97 and 1.6.1170 game binaries.
- **Followers cast on Skyrim 1.5.97 the same way they do on 1.6.1170.** The whole cast control path (heals, offense, buffs, the AUTO target pick, the animated heal claim) was switched off on 1.5.97 since v1.0.48 because of a crash in the spell equip step. That crash was the default object table read above, and it is gone. Every other address the cast path touches on 1.5.97 has been checked against the 1.5.97 game itself, so the gate is open on 1.5.97 exactly. Other 1.5 builds and VR keep the follower's own AI casting, and the log says so. The log prints one line at load that names your game version and says which paths are live, so a 1.5.97 log proves it. Skyrim 1.7 is not supported yet, there is no address library for it.
- **The log now counts every attack move a follower makes in a fight.** One line per follower per fight lists each attack, power attack, bash and swing the follower's own animation played, by name, with how long he stood next to his target with weapons out and did nothing. It also names which attack frameworks are loaded. This is for reading the log after a fight where a follower keeps doing the same move. It changes nothing in the game. Off by default. Turn it on with bAttackObserve = 1 in MFO.ini.

## v2.0.8 -- A follower dropping a weapon no longer crashes the game

- **A follower setting down an off role weapon no longer crashes the game.** When a follower dropped a weapon that did not fit its role, the game could crash on the spot. It happened every time a drop ran. The call that hands the weapon to the game was passing its arguments in the wrong order, and the game read a scrap of stack memory as the follower. The drop now calls the game directly and hands it exactly what it expects. Checked against both Skyrim 1.6.1170 and 1.5.97. This build is v2.0.5 plus this one fix.

## v2.0.7 -- The weapon shed no longer crashes the game

- **A follower setting down an off role weapon no longer crashes the game.** When a follower dropped a weapon that did not fit its role, the game could crash on the spot. It happened every time a drop ran. The call that hands the weapon to the game was passing its arguments in the wrong order, and the game read a scrap of stack memory as the follower. The drop now calls the game directly and hands it exactly what it expects. Checked against both Skyrim 1.6.1170 and 1.5.97.

## v2.0.6 -- The board takes the controller on Skyrim 1.5.97 too

- **The follower board now takes every button on Skyrim 1.5.97, the same way it does on 1.6.1170.** Nothing gets through to the game underneath. The favorites bar no longer opens on d pad up, and the game does not wake up confused after you close the board. 1.5.97 was left on the older, weaker input path in v2.0.4 because its offsets had not been checked. They have been checked now, against the 1.5.97 game itself, and 1.5.97 gets its own path. The 1.6.1170 path is untouched. Other game versions keep the v2.0.3 behaviour.

## v2.0.5 -- Heals are recognised as our own

- **A follower no longer throws away a heal it is already casting.** Another heal rule could take the hand out from under a cast that was part way through, and the game then refused the spell it had just started. The follower now keeps the hand until that cast finishes.
- **Heals land out of combat again.** Out of combat the animated cast path has nothing to drive it, so the heal was claimed and then never cast. Out of combat the follower goes straight back to the delivery that always worked. In combat the animated cast is untouched.

## v2.0.4 -- The board takes the controller outright

- **The follower board now takes every button while it is open.** Nothing gets through to the game underneath. The favorites bar no longer opens on d pad up, and the game does not wake up confused after you close the board. This is the exact mechanism the board used through v1.1.4, brought back. It runs on Skyrim 1.6.1170. Other game versions keep the v2.0.3 behaviour until their offsets are checked.

## v2.0.3 -- The board takes the whole controller again

- **Fixed controls staying dead after the board was closed.** The board was writing the game's own saved control state, which menus and the favorites bar restore from. It now only changes the live controls and puts them back when it closes.
- **Fixed the follower board not fully capturing the controller.** The board blocks the game's controls while it is open. It was only blocking nine of the game's twelve control categories, so anything mapped to the other three still reached the game underneath. This is why the d pad did not behave. It now blocks all of them, which is what the board did before v2.0.0.

## v2.0.2 -- The crash is gone and the casting holds together

- **Fixed a crash that ended sessions after a few minutes.** Opening and closing the follower board was corrupting one of the game's own input tables. The game then walked that table off its end on the next controller press and died. If you play on a controller you were hitting this every session.
- **Followers pick the right spell far more often.** Your gambit order now decides which spell wins a hand. A heal near the top of the list takes the hand from an attack spell instead of waiting behind it.
- **Followers stop throwing away spells they already charged.** A follower that was part way through a cast used to abandon it when another rule wanted the same hand.
- **A follower's free hand is now held rather than left to the game's AI**, so it stops equipping something you did not ask for in the middle of a fight.
- **Fixed a heal that could hold a hand forever without ever firing.** A held spell now has to show it is still casting to keep its claim.

## v2.0.1 -- Followers cast heals for real

- **Your followers now cast healing spells with real animations, at you and at each other.** The follower's own combat AI does the casting, so the charge, the aim and the animation style are the game's own rather than something faked on top. This is the first time a follower has been able to heal anyone but themselves through the game's own casting logic.
- **A heal tops you off instead of stopping early.** The gambit's own health threshold decides when to stop.
- **Fixed followers standing around unarmed out of combat.** A timing budget was expiring while a follower was still using it. The same bug was killing heals before they could start.
- **A follower set to loot valuables now grabs gold too**, from a container or a loose pile on the ground. Loot valuables always meant "grab what is worth money" and coin is the plainest case, but it used to need its own separate "loot gold" rule that almost nobody set. If you already use loot valuables your followers will start picking up coin they did not before. "Loot gold" still works on its own if that is all you want.
- **A loose gem lying out in the open counts as valuables too**, not just ones already sitting in a container or on a corpse.
- Loose soul gems, jewellery, ingredients and equipment lying out in the open are still not picked up. Generalizing "loose on the ground" to every item type is a later step.
- **Fixed an MCM toggle that could not be changed.** The legacy cast fallback switch was never registering itself with the menu, so setting it did nothing. (Shipped in v2.0.1 as commit `12962ba`; this bullet was missing from the changelog and is added 2026-09-07.)
- Requires Harbinger (APMF) v0.9.1 or newer. This is a beta build.

## v2.0.0 -- Followers cast for real, and Harbinger arrives

- **MFO now runs on Harbinger (APMF), a new framework of mine.** It is a required file. Harbinger is a control layer that lets several mods drive the same follower without fighting over them, and MFO is its first and biggest user. With it installed, MFO routes a follower's casting, combat target, packages and gear through Harbinger so nothing gets clobbered. Without it MFO still runs on its old fallback paths and quietly reminds you every so often that it is missing. Grab Harbinger from its own page.
- **Followers cast their gambit spells for real now.** A caster set to throw Firebolt actually throws Firebolt, animated, on the move, aimed, because their own AI fires it. MFO no longer force-applies the effect and calls it done. It arranges the follower's hand so the chosen spell is the one their AI casts. You see the cast, not just the result.
- **A follower locked into another mod's routine still loots.** A follower that a framework or a quest keeps parked (a Cicero, a custom follower on a tight package) used to lose the tug of war and never walk to loot. Harbinger hands MFO the follower's movement cleanly for the trip and hands it back after, so those followers now loot the same as any other, and they hold the walk instead of stuttering back and forth over it.
- **Loot runs do not pause on your dibs anymore.** A follower used to stand and wait out the timer on loot you might still want. Now the free loot (arrows, potions, lockpicks, ingredients) is swept first and the items you have a claim on are picked up later in the run once their timer clears, so the follower keeps moving the whole time.
- **Followers sell their odds and ends.** Value-dense clutter a follower picked up (gems, dice, the odd trinket) used to just pile up because the sell routine only ever looked at weapons and armor. It sells that misc now, so a "loot valuables" follower actually turns it into coin.
- **New loot rules and a cleaner gambit board.** Followers can loot ingredients and value-dense valuables, the potion and misc loot actions group into submenus, and there is a toggle for looting artifacts and selling gem-socketed gear (on by default). The Foe target conditions get their own submenu with new "highest level" and "stronger than me" picks, and the HP conditions now read "HP %" so it is clear they mean current health as a percent.
- **Ranged followers train light armor, not heavy.** A follower set to Ranged was leveling Heavy Armor because the class listed both and picked whichever they were already better at. Ranged is light now. And a follower who is not a mage is no longer dressed like one just because they carry a utility spell, so an archer with a heal keeps their light kit.
- **Retreat is cleaner.** A fleeing follower now disengages through the same clean Harbinger path, and retreat always wins over a loot run so a follower never tries to do both at once.
- **Two experimental toggles this release.** Animated heals (off by default, needs Harbinger) route a heal through a real cast animation instead of applying the effect silently. And a combat-positioning diagnostic (on by default, Numpad 7 flips it live) that I am using to confirm a fix for occasional repositioning stutter. Both are safe at their defaults.

## v1.1.4 -- Faster looting and no more standing around

- **Followers stop freezing up near a pile of bodies.** After a fight a follower could stand and do nothing for minutes while lootable corpses sat right next to it. That happened when a body was somewhere it could not quite path to (on rubble, on stairs, on a heap of other bodies) and the mod wrongly wrote that body off as unreachable for five whole minutes. Now a body it cannot path to grows the follower's reach a little on each try and it just takes the loot from where it stands, and the give-up window dropped from five minutes to one. The dead time is gone.
- **A follower clears a room in one pass.** Standing among several bodies it used to take a single category of loot per second. Now it drains everything it wants from every body within reach in one go, so a cleared room gets picked over in a fraction of the time it used to.
- **Loot it cannot walk right up to still gets taken.** A body on a ledge or a slope the navmesh stops short of used to get abandoned. Picking loot up is only a transfer and never actually needed the follower to touch the body, so now it reaches out and takes it from as far as it can stand (up to a limit). Anything you have a claim on is still left for you.
- **Selling and buying is quicker.** The merchant routine ran on slow timers, a shop scan every six seconds and a re-trade every twenty. Those are tighter now (two and eight), so a follower gets its selling and restocking done in a few seconds at the counter instead of dragging it out.

## v1.1.3 -- Per-follower toggle and cleaner line of sight

- **The Field Kit board no longer risks a crash on other Skyrim versions.** The board used to draw itself by patching three exact spots in the game's code that only line up on the current build (1.6.1170), so on an older or newer Skyrim it could patch the wrong place and crash the moment you loaded. It now hooks the display through a path that is identical on every build (the Direct3D swapchain the game already hands it) and reads keyboard and controller input through the game's own input system, so there are no build-specific spots left to get wrong. It also refuses to load on Skyrim VR (where it was never supported). Nothing changes on the version you play now (same board, same hotkey, same controller navigation, input still stops reaching the game while the board is open). This is the groundwork for the board running on other Skyrim builds.
- **You can now turn the mod off for a single follower.** The Followers tab has a new checkbox in its first column, on by default. Uncheck it and the mod leaves that follower completely alone (no gambits, no logistics, no buying or selling, no forced casting or equipping), and it hands back anything it was holding on them (a forced weapon, an AI package it parked them in, any leftover cast or retreat state) so they go back to a plain vanilla follower. Check it again to put them back under the mod. The choice is saved per follower and carries over between saves.
- **Perk usefulness ratings live in the add-on now, not the mod.** The perk board marks which perks actually do something for a follower and which are dead weight for one. That call used to be baked into the mod itself. It is add-on data now, so the progression add-on carries its own ratings and the mod keeps only a general perk reader any add-on can use. Nothing changes on screen (the shipped add-on declares the same ratings it always used). Remove the add-on and the mod holds no ratings at all, which is the point.
- **Mages stop firing spells through walls out of combat.** A follower casting at a hostile while not yet in the fight was never actually checking line of sight (the check was there but it never ran, so it passed every time), and a bolt would go into the wall or tent between them. The check works now, so an out-of-combat forced cast holds until they can actually see the target (a solid wall or a tent with real collision blocks it, the same check the in-combat casts already used). Line of sight it cannot read (an unloaded area, or Skyrim VR where the check cannot run) still lets the cast through, so nothing goes quiet on you.
- **Casters see tents and stairs the way you do.** Skyrim's own line-of-sight check reads straight through camp tents and cloth (it is how bandit archers shoot out of their tents), so a follower would happily fire a spell into a tent wall at a foe behind it. MFO now runs its own sight check on top of the engine's. When the engine says the target is visible, MFO fires a thin ray of its own and blocks the cast if solid geometry (a wall, a tent with real collision, a closed door) is actually in the way. An open doorway or a low railing does not block it (the ray reads at head and torso height, so it clears a rail or a foe standing one step up or down). It only ever tightens the engine's answer, never loosens it, and anything it cannot read (an unloaded area, or VR) still lets the cast through so nobody goes quiet. This is casts only (melee and archery are the engine's to handle).
- **Followers stop looping on loot another package keeps grabbing.** When a follower walked to pick something up and a scene or another mod's package kept yanking them off the walk, MFO used to fight for the item forever and never finish. Now it tries a few times, then gives up on that item for a bit and moves on to the rest. A follower who gets pulled into combat lets the fight take over instead of arguing with it. Loot that walks and picks up cleanly is unchanged.

## v1.1.2 -- Plugin cleanup for xEdit and Vortex

- **MFO's plugins are clean in xEdit and Vortex now.** The records were written in an order the game reads fine but xEdit and Synthesis reject, so opening MFO in xEdit could throw errors and crash it. The records are now built in the correct order and validate cleanly. Nothing about how the mod plays changes, and your saves carry over.

## v1.1.1 -- Summoners stop spamming

- **A follower with a summon gambit stops re-casting it.** A conjurer set to summon a familiar or an atronach used to re-summon it over and over instead of leaving the one it already had. It now knows its summon is still out and holds off until that creature is gone or dead, then summons again. Two different summons (or a Twin Souls pair) are tracked apart, so one never blocks the other. Buffs and candlelight are unchanged.
- **The same hold now covers combat.** The check first shipped only for casts made out of combat. A follower summoning during a fight now holds off the same way (the creature stays out instead of being re-summoned every few seconds), and does something else useful in the meantime.

## v1.1.0 -- Class growth that works, and a clean add-on

- **Class actually shapes level-up growth now.** Set a follower to Mage and they gain Magicka when they level, set them to Ranged and they gain Stamina, instead of following their vanilla class. It reads how much your own setup awards each level and reshapes that, so it fits whatever leveling mod you run, and it settles toward the class over several levels. The class was being read wrong before, so a mage grew like a fighter. That's fixed.
- **Fixed-stat followers grow too.** A lot of unique followers have hand-set stats that never move on level-up. Those followers scale now. Once your own Health, Magicka and Stamina total reaches theirs, they start gaining alongside you at your rate, shaped to their class. Recruit one when you're already high level and they catch up in a single step, then track you from there.
- **The progression add-on installs cleanly in Vortex.** It had a load-order conflict Vortex couldn't resolve, because the add-on depended on the main plugin and the main plugin was referenced back. The add-on is fully self-contained now. One file, no juggling.
- **Progression is a real add-on now.** The class system, leveling and the perk board run off the add-on's own data, not baked into the mod. Remove the add-on and everything else works exactly the same. For mod authors, this is the worked example: the mod exposes a general follower API and reads an add-on that declares what it is.
- **The town-update alpha is folded in.** Followers run their own economy, buy, wear and sell their own gear, keep the best item per slot, dress casters by value, leave shields to sword-and-board followers, tidy loose gems into empty sockets, and shop faster. If you'd rather they leave their gear alone, turn off Follower economy in the MCM.
- Your saves carry over. This is a big update under the hood, so there are likely still some rough edges I haven't found.

## v1.0.68 -- Town Update Alpha

- **Followers run their own economy now (this is the town update alpha).** They buy the gear and supplies they've run short on, wear the best they own in each slot, and sell the rest, all out of their own gold. This is the groundwork for followers handling their own town errands.
- **No more hoarding.** A follower keeps one item per slot (the best by value) and sells the spares, even one it happens to be wearing if a better piece is sitting in its pack. Standard starting junk sells too, like a spare iron dagger. Only signature gear stays: a follower's unique named pieces, enchanted uniques, and artifacts.
- **Mage followers dress by value.** A caster keeps and wears the most valuable outfit per slot and sells the extras, instead of hanging onto two robes at once.
- **Shields know their owner.** A ranged or caster follower won't buy, loot, or keep a shield it can never use. Sword-and-board followers still get theirs.
- **Followers tidy their own gem sockets.** A loose gem gets moved into an empty socket on gear the follower wears, so gems never sit stranded. Turn on "MEO Aware Followers" (off by default) and they also pick the best gem for each slot. Needs MEO.
- **Class shapes level-up growth.** Set a follower's class and their Health, Magicka and Stamina grow toward that class instead of their vanilla defaults. A mage gains Magicka, an archer gains Stamina. It reads how much your own setup awards each level and reshapes that, so it fits whatever leveling mod you run, and it settles toward the class over several levels. An off-class gambit nudges it a little. Turn it off with "Class HMS on level-up", and there's a skew-cap slider.
- **Shopping is faster.** Followers notice a merchant and trade in a few seconds instead of a minute.
- **You can blacklist annoying apparel.** The light-emitting Circlet of Light is no longer worn or kept. More can be added over time.
- This is an alpha. It is a big change to how followers manage their own gear, so expect some rough edges, and if you'd rather they leave their inventory alone, turn off Follower economy in the MCM.

## v1.0.67 -- Followers shop for their own gear

- **Followers buy their own gear now.** The economy runs both ways. A follower short a helmet, or one who could use better boots, buys them from a merchant out of his own gold on the same pass that sells his junk. On by default (Follower economy). Warriors buy armor, mages buy what a mage actually wears.
- **Mages dress like mages.** A caster follower picks up and wears robes, hoods, circlets and rings that suit his school instead of standing around in whatever he started in. On by default (Mage robes in the MCM). Turn it off and he wears armor like anyone else.
- **Followers buy and learn spell tomes.** A mage follower buys tomes he can actually use (matched to his skill) and reads them to learn the spell. College-locked tomes appear on the shelf as his skill grows, the same way they unlock for you.
- **Gemmed items can be sold.** A follower who wants to sell an item with a gem socketed in it now pulls the gem out first and keeps it, then sells the plain item. You don't lose the gem anymore. This needs MEO. (Followers filling and managing their own sockets comes in a later update.)
- **Coin purses count as gold.** The coin purse items followers pick up are counted as spending money now.
- **Rapport grows twice as fast.** The default rate is doubled. If you liked the slower climb, turn it back down in the MCM.
- **The board shows more.** The spell picker lists each spell's magicka cost with a short tooltip, and the Followers tab now shows Health, Magicka and Stamina.
- A follower carrying a Merchant or Fence perk can sell to any merchant, the way you can with the perk. Without it the merchant's normal buy filter still applies.

## v1.0.66 -- Follower economy on by default
- Follower economy is on out of the box now. Followers sell their unworn junk at merchants and buy the supplies they've run short on, out of their own gold. It was opt-in before, so if you don't want it, turn off Follower economy in the MCM.
- Removed the "count summon kills" option from the menu. It stays off.

## v1.0.65 -- followers reliably heal the party, cast on themselves, and power-attack the foe blocking them

- Concentration heals now WORK, and they stop when they should. A caster follower on a
  "heal" gambit reliably channels its heal onto you and onto hurt teammates -- not just
  onto itself. The heal stops the moment the target hits full health, stops when the caster
  runs out of magicka, and never gets stuck streaming forever or quietly draining the caster
  dry. (This is the fix for Fast Healing / Healing Hands casters like Lucien and Serana who
  used to heal nobody.)
- One caster, one heal channel at a time -- so an AUTO heal now works down the WHOLE hurt
  party: it heals the most-wounded member first (followers, you, and the caster itself), then
  moves to the next as each one tops off, instead of only ever healing you. A brief stickiness
  keeps it from flip-flopping between two similarly-hurt allies every second, but a teammate
  who suddenly drops critically still gets picked up right away.
- AUTO casting reads the spell and picks targets for you. Set a "Cast at foe/ally" gambit's
  target to **Auto**: a heal or buff goes to whichever party members actually need it, a
  self-only buff like Candlelight lights the whole party, and an offensive spell is spread
  across nearby enemies, each cast paying its own magicka. Candlelight, flesh spells, and
  other self-buffs fan across everyone correctly.
- An AUTO heal now respects YOUR rule. If the gambit says "heal an ally below 40%", only
  allies actually below 40% are healed -- a party member sitting at full health is no longer
  swept into the heal just because someone else is hurt.
- NEW (on by default): followers can cast on THEMSELVES -- self-heals, self-wards, and
  self-buffs, including a "When Dark -> Candlelight" gambit. Off switch: bCastSelf. (No cast
  animation yet -- a later polish pass; the effect, magicka cost, and timing are all real.)
- Self-buffs no longer spam and no longer crash. A follower won't re-cast Candlelight,
  Magelight, or any duration buff that's still active until it's near expiry (with a little
  human jitter so the party doesn't refresh in robotic unison), and a held self-cast light
  spell can no longer overload into a crash.
- The "foe blocking -> power attack" gambit now actually reaches the foe. Instead of throwing
  a power attack into empty air whenever any enemy raised a block, the follower now closes to
  melee range on the specific blocking foe and swings only once it's in reach. Tunable reach:
  fMeleeReach.
- Smarter damage-over-time: a follower won't waste magicka re-casting a DoT that's still
  ticking unless the spell's up-front hit outweighs the tail still to be delivered. Tunable
  with fDotRecastBurstRatio.
- Followers no longer hand you a looted weapon in the middle of a fight. Dropping a low-value
  off-role weapon now waits until the battle is genuinely over (a short out-of-combat dwell,
  so a lull mid-fight doesn't trigger it) -- and the surplus weapon is dropped on the floor
  rather than shoved into your inventory.
- Looting is more efficient and less prone to getting stuck: a follower walking to fetch an
  item no longer gets its errand hijacked and abandoned, the search now reaches loose items
  and potions sitting just across a cell border (a table in the next room), and two followers
  no longer thrash trying to grab the same pile.
- Progression fix: a perk prerequisite on a multi-rank skill is now satisfied when the
  follower owns that rank OR any higher rank of the same chain, so later perks stop reading
  their prerequisites as unmet.
- Fixed a board condition that displayed as "When When dark" -- now "When Dark".
- Large stability & correctness pass (a full internal code review): closed a class of rare
  threading crashes around the follower roster, an "Ally HP -> Attack" gambit that could turn
  a follower on a wounded teammate, several loot/economy edge cases (dibs timing, selling a
  follower's own signature gear), and progression save-data edge cases. No save-format change
  -- existing saves are unaffected.

## v1.0.64 -- followers hold the weapon you ordered, and dress the slots they're missing

- Fixed a caster ordered to melee (or ranged) OSCILLATING between the weapon and a
  spell: MFO would draw the dagger, the follower's own AI would swap straight back to
  a spell, and the next tick re-drew the dagger -- visible thrash for the whole fight.
  While a switch-to-melee / switch-to-ranged order is in force, the ordered weapon is
  now HELD in hand and the follower's combat stance is clamped to it, for exactly as
  long as that order's condition is true; the moment it goes false (or the fight ends)
  the hold releases and the follower goes back to normal -- a mage can cast again. Off
  switch: bWeaponStyleControl.
- A follower's melee/ranged ORDER now overrides their assigned combat class while it's
  true -- a follower you've set to the Mage class actually draws and holds the dagger
  when you order it, instead of its caster class quietly cancelling the order (the
  reason a mage-classed follower still thrashed). A higher-priority cast gambit still
  fires in between -- they left-hand-cast the ordered spell without dropping the
  weapon.
- The weapon/stance swap now reads HUMAN: when an order goes false the follower commits
  to the stance for a short beat before switching back, so a foe stepping in and out of
  range no longer makes them flick between spell and blade every second. Each follower's
  commit is slightly their own, so the party never swaps in robotic unison.
- Followers now loot gear for equip slots they have EMPTY, not only slots they're
  already wearing something in -- a helmetless follower will pick up a helmet instead
  of ignoring every one until you place one on them first. Still never downgrades real
  worn armour.
- Your follower's COMBAT CLASS now decides their melee sidearm: a base Mage keeps a
  DAGGER (loots and draws daggers only, never a full sword or mace) even when it has a
  melee order, while a base warrior or archer who also casts -- a spellsword -- gets
  the full weapon role. Off switch: bMageDaggersOnly.
- Followers now walk to and pick up LOOSE potions sitting out in the world -- on
  tables, shelves, altars -- not just potions inside containers and corpses. Owned
  inn / shop / home stock is still left alone.
- Coin purses are now counted as lootable gold, not just loose septims.
- The "ally" gambit target now includes the PLAYER, so an ally-targeted order (e.g.
  heal the lowest-health ally) can target you.
- "Ally health below %" is now available as a Logistics gambit condition (heal/support
  an ally -- including you -- out of combat).
- The manual skill-point apply menu keeps its place when you apply a point instead of
  jumping back to the top of the list.

## v1.0.63 -- casters cast the spell you chose, and only that one

- Fixed a follower on exact cast control still slipping their own spells in between
  the ones you told them to cast -- most visibly a caster like Serana firing an Ice
  Spike or throwing down a summon in the gaps. Cast control is now a CONTINUOUS
  takeover: while the follower is in combat under exact control, only your chosen
  spell is cast, and every other spell they know -- any school, fire-and-forget or
  summon -- is held, not just concentration spells and not only during the forced
  cast itself. The lighter (partial) cast-control settings now filter continuously
  the same way. Out of combat is untouched, and it all switches off when cast
  control is off.

## v1.0.62 -- followers commit to an ordered weapon (no more re-draw thrash)

- Fixed weapon thrash under an equip order: a follower you've told to "equip melee"
  or "equip ranged" -- most visibly a caster ordered to melee -- could re-draw the
  same weapon every second as their own combat AI kept trying to put a spell back
  in hand. Two fixes: the "already holding it" check now looks at BOTH hands (a
  caster keeps a spell in one and the weapon in the other), and an explicit equip
  order now truly OWNS the weapon hand for the fight -- the AI can't re-arm a spell
  over it, so the ordered weapon sticks instead of flickering. Scoped strictly to
  explicit equip gambits: a mage naturally backing off to spells when low on
  magicka, or a class set to Mage, is unchanged. Off-switch: bWeaponStyleControl.

## v1.0.61 -- creature weapons are deleted, not handed to you

- Follow-up to v1.0.60: when MFO relieves a follower of a creature weapon (a
  giant's club, a Dwarven Sphere's crossbow, etc.), it's now DELETED rather than
  handed to you -- it's non-playable, so it would just be invisible, unusable
  clutter in your inventory (the same rule the armor fix already uses: creature
  junk is deleted, a real wrong-fit piece is handed back). A genuine playable
  quest/unique weapon MFO can't use is still returned to you, as before.

## v1.0.60 -- followers stop looting creature weapons (giant clubs et al.)

- Fixed followers looting weapons only creatures use -- the reported case was a
  giant's club, which Skyrim leaves un-flagged so it reads as a huge two-handed
  "upgrade" (and would be invisible/broken in a follower's hands). Known vanilla
  offenders (the giant clubs, the Dwarven Sphere's built-in crossbow, the Benthic
  Lurker's fist) are now refused outright by the DLL, so even a no-Synthesis
  install is covered. With the Synthesis patcher, MFO additionally detects
  creature weapons across your whole load order -- conservatively, requiring both
  creature-only usage AND a creature record convention, so genuine dungeon loot
  (Ancient Nord / draugr weapons, Falmer gear) is provably never affected.

## v1.0.59 -- controller: Field Orders back/close fixed

- Fixed the Field Orders board breaking on a controller when the game switches
  between keyboard and gamepad input (frequent on Steam Deck): B would stop working
  as back/close, navigation got erratic, and only keyboard Esc could close the
  board. B -- and all controller nav -- now runs entirely off the game's own
  controller input stream instead of a separate poll that went deaf on a mode
  flip, so back and close stay reliable through keyboard/gamepad switches, docked
  or handheld. B also responds on the first press every time you reopen the board.

## v1.0.58 -- concentration spells: bounded, and no more freeze

- Fixed a hard freeze (the game hangs, no crash log) that could strike when a
  follower ran a cast gambit for a concentration spell like Flames. The spell
  became a permanent held stream that sprayed a nearby teammate; that friendly
  fire made the two followers fight, and the "followers stop fighting each other"
  safety then deadlocked the game trying to break up the endless re-aggro. The
  whole chain is closed -- the ally-combat quash can no longer lock up, and the
  stream that started it is bounded (below).
- Concentration spells now cast PROPERLY BOUNDED instead of streaming forever:
  hostile streams (Flames, Frostbite, Sparks) hold ~1-4 seconds, healing streams
  hold until the target is topped off, utility holds while it's relevant -- each
  with a clean cut-off. A follower never rakes an ally: the stream won't start,
  and cuts out mid-cast, if a teammate (or you) crosses its line of fire.
- At the "Exact spell" cast-control setting, concentration spells are now held to
  the same rule as every other spell -- no spell class can slip the exact bound.
  Lower cast-control settings leave a follower's own concentration casting alone.

## v1.0.53 -- combat pathing fix: melee/ranged followers stop moving like casters

- Fix: a follower forced to melee or ranged now MOVES like one. MFO's combat-style
  records were copying their close-range positioning (how tightly to circle a foe,
  how readily to fall back) byte-for-byte from a vanilla MAGE style, so a
  sword-and-board or archer follower kited and back-pedalled like a caster even
  though it was picking the right attacks -- which is why battle movement felt
  worse than vanilla. Each style now carries its MATCHING vanilla positioning:
  melee circles in close and holds ground, ranged keeps a bowman's spacing, casters
  are unchanged. ESP-only fix; no settings to touch.

## v1.0.52 -- loose loot: followers actually PICK IT UP now

- Fix: a follower who walks to loose gold/ammo now actually collects it. The
  pickup was dispatched through a Papyrus VM Activate call that silently failed on
  every gold pile (field: the follower reached the gold, logged `ACTIVATE dispatch
  FAILED` nine times, and never grabbed any). MFO now uses the engine's NATIVE
  activate -- the exact thing that happens when YOU press the activate key -- run
  on the main thread so it stays safe off the worker. (v1.0.50 raised the pickup
  reach so he gets close enough; this makes the grab itself work. Tunable
  fLooseAcquireDist still applies.)

## v1.0.51 -- un-equippable-gear eviction now covers ALL slots + weapons (not just heads)

- Fix (#62 follow-up): the "take off gear that can't be equipped" fix now covers
  EVERY worn slot, not just the head. Creature/non-playable ARMOR is deleted and
  creature WEAPONS are swapped out in any slot/hand (both were already the case);
  and a foreign wrong-race piece that renders NOTHING is now handed back to you
  from any VISIBLE slot -- chest, body, hands, feet, shield, head -- so an
  invisible chest piece is corrected the same way an invisible head is. Rings and
  amulets are deliberately left alone (their render test is unreliable on custom
  races and an invisible ring is negligible; a non-playable creature ring is still
  deleted anywhere).

## v1.0.50 -- combat-class override; "when dark" condition; loose-loot pickup fix

- New (#65): a per-follower COMBAT CLASS override on the board -- set a follower to
  Melee / Ranged / Mage, or leave it Auto. Auto is the default and changes nothing,
  so a follower you don't reclass is never touched (custom followers stay safe). An
  override forces the combat stance, superseding whatever the gambits inferred.
- New: a "When dark" gambit condition (dark = interior/dungeon OR night) -- so you
  can author "when dark -> cast Magelight". (The existing "In an interior" and "At
  night" conditions remain; this is just the combined convenience in one rule.)
- Fix: followers no longer get stuck cycling reachable loose gold/ammo without ever
  picking it up. Loose piles are now grabbed from a longer, tunable reach
  (fLooseAcquireDist, default 300) -- the engine's pickup is distance-independent,
  so a follower who walked as close as the navmesh allows now grabs the pile
  instead of stalling just short of it. A pile that's genuinely out of reach or
  won't pick up is abandoned cleanly instead of looping forever.

## v1.0.49 -- followers keep their own gear; cast gambits target smarter

- Fix (#69): MFO no longer gives away a follower's OWN gear. A custom follower's
  signature weapon (Feris's Gauldurbow) or a 1h/bow hybrid's off-hand sidearm was
  being handed to the player whenever it read as "off-role." MFO now snapshots a
  follower's gear the first time it manages them and NEVER sheds or displaces that
  stock gear -- only gear MFO itself looted is ever managed. And the loot and
  hand-back-off-role systems now judge a follower's weapon role from ONE stable
  signal (their gambits + what they actually carry), not whatever weapon is drawn
  that instant -- so they can't disagree and thrash (loot a 1h, then shed it while
  the bow is out). Pure casters are unchanged (still just their one sidearm).
- New (#68): cast gambits target smarter. A cast whose target is "questionable" --
  e.g. "when dark -> cast Magelight" with no foe around -- now falls through to
  YOU (the player) and lights up, instead of failing to cast at all. Cast rows get
  a Target picker: Auto (the foe/ally if any, else you), the player by name,
  Nearest ally, or a specific follower by name. A cast aimed at an obvious target
  that's beyond the spell's range is skipped cleanly so the rule below it still runs.

## v1.0.48 -- LOTD drop-off boxes left alone (towns/inns/museum); SE 1.5.97 cast-control crash gated

- Fix (#66): followers no longer loot from Legacy of the Dragonborn drop-off /
  income / sell / shipment boxes. The reported case -- the drop-off boxes in
  TOWNS and INNS -- is matched by the container base form (they sit in ordinary
  public cells with no owner/keyword, so nothing else caught them) and skipped
  UNCONDITIONALLY; inert if LOTD isn't installed. Separately, containers in the
  player's own space (the museum halls + every vanilla/Hearthfire/mod player
  home) are skipped too, detected by LocTypePlayerHouse + player ownership and
  governed by the existing bLootInPlayerHomes toggle (default OFF).
- Fix (#67): a crash on Skyrim Special Edition 1.5.97 when the cast-control slider
  was in use. The mage cast-control path is AE-developed and faulted on SE 1.5.97
  (crash log pinned it to the follower service tick -> Fire -> CastOn); it's now
  gated to AE only, mirroring the existing VR guards. On SE/VR, mage followers
  cast through their own vanilla AI instead -- no crash, graceful fallback. AE
  (the primary target) is unaffected.

## v1.0.46 -- invisible head: the ROOT CAUSE (creature/draugr armor eviction)

- Fix: a follower's head (or another slot) going invisible. ROOT CAUSE, this time
  verified at the save + plugin-record level: MFO had looted a NON-PLAYABLE
  creature item off a corpse -- e.g. a draugr's helmet -- and equipped it. Those
  items render on no playable race, so they hide the slot but draw nothing (Inigo's
  "Ancient Nord Helmet" was in fact a draugr helmet, count 2, worn). It's the armor
  version of the old creature-WEAPON bug, is NOT beast-specific, and has nothing to
  do with 3D rebuilds -- the whole v1.0.39-45 line of fixes was chasing the wrong
  layer. MFO now, on load and after any equip/trade, takes OFF worn gear that
  renders nothing on the follower's race: creature/draugr junk is DELETED, a
  foreign wrong-race helmet is HANDED BACK to you, and a custom follower's OWN
  intentional invisible gear is left untouched. (Prevention was already in place --
  MFO stopped looting non-playable armor back in v1.0.41 -- so this is the cleanup
  for gear a pre-fix build stuck on, plus trades.) Toggle bBeastHeadFix. Watch
  "[evict]" in MFO.log.

## v1.0.45 -- phantom head-item cleaner (fixes beast-race headless)

- New: MFO now identifies and clears "phantom" head gear -- a worn head-slot item
  that renders nothing on the follower's race and doesn't belong to the follower's
  own mod (e.g. a stuck vanilla helmet on a custom Khajiit). That's the invisible-
  head cause. A custom follower's OWN intentional invisible gear is identified by
  plugin ownership and left completely untouched. Runs on load and after equips,
  beast-race followers, toggle bBeastHeadFix. Watch "[phantom]" in MFO.log.

## v1.0.44 -- beast-race headless: route trade-equips through MFO's safe path

- Fix: beast-race followers (Khajiit/Argonian, e.g. Inigo) going headless when you
  TRADE them gear. MFO's own looting already equips on a safe path that never drops
  the head; the trade path didn't get that treatment. MFO now re-does a traded
  piece's equip through that same safe path. Inventory-hidden native items (a custom
  follower's own invisible gear) are left completely untouched. Toggle bBeastHeadFix.

## v1.0.43 -- beast-race headless: the real fix (light repair, never a forced rebuild)

- Fix: beast-race followers (Khajiit/Argonian, incl. custom ones like Inigo) going
  headless. Root cause: MFO was FORCING a heavy 3D rebuild on equip, which is
  exactly what detaches a beast follower's head (vanilla never does this, which is
  why it was an MFO-only problem). MFO now does the opposite -- it only acts when a
  head is ALREADY missing, and then uses the light reattach the community headless-
  NPC fixer uses (no forced rebuild, no items touched, healthy followers untouched).
  Runs on load and after equips. Toggle bBeastHeadFix.

## v1.0.42 -- followers stop fighting each other; stronger beast-head rebuild

- New: followers no longer fight EACH OTHER. If one follower ever aggros another
  (usually from a stray area-of-effect spell), MFO immediately ends that fight on
  both sides. Toggle bQuashAllyCombat.
- Fix: strengthened the beast-race head rebuild (a v1.0.41 follow-up) -- the reset
  now does a full rebuild, which the lighter one didn't. Plus a diagnostic that
  logs whether a worn piece lacks a mesh for the follower's race, to pin any
  remaining case.

## v1.0.41 -- beast heads fix themselves on load; stop looting creature "skins"

- Fix: a beast-race follower who loads a save with a broken/invisible head now has
  it rebuilt automatically on load -- no need to trade or loot to trigger the fix.
  So an existing save with a headless follower comes up correct.
- Fix: MFO no longer loots non-playable creature "skin" armor (e.g. More Nasty
  Critters' "BearBrownSoft") -- these carry an armor rating and a body slot but are
  a creature's invisible body, not gear a follower can wear. Same non-playable
  check the mod already uses for creature weapons.

## v1.0.40 -- beast-race head fix now covers TRADING and AI re-equips, not just looting

- Fix: a beast-race follower (Khajiit/Argonian, e.g. Inigo) still lost their head
  when you TRADED them a weapon/armor, even though MFO's own looting no longer
  broke it (v1.0.39). The head rebuild now fires on the equip EVENT itself, so it
  covers every way gear gets equipped -- MFO looting, you handing/trading gear, or
  the follower's own AI re-dressing. Runs out of combat only (no in-combat
  flicker), just for beast-race followers. Still toggleable with bBeastHeadFix.

## v1.0.39 -- fix: beast-race followers (Khajiit/Argonian) no longer go headless

- Fix: Khajiit/Argonian followers (including custom ones like Inigo) losing their
  HEAD when MFO equipped looted gear on them. Beast-race heads detach when
  equipment is changed by a script and have to be explicitly rebuilt; MFO now
  forces that head rebuild right after equipping on a beast-race follower. Only
  beast races are touched (human followers are unaffected), and it can be turned
  off with bBeastHeadFix = 0 in the INI. Builds on the v1.0.38 main-thread equip
  fix below.

## v1.0.38 -- fix: followers no longer lose their head when they equip armor

- Fix: a follower's HEAD (or body) disappearing after MFO put a piece of armor on
  them. MFO was equipping looted gear from a background thread, and the engine's
  head/body 3D rebuild has to happen on the main thread -- off it, the head node
  was torn down and never rebuilt. It happened with perfectly good armor (even
  plain chainmail), because the bug was in HOW the armor was equipped, not the
  armor itself. MFO now equips looted armor and weapons on the main thread.
  (This also removes one likely source of graphics/memory crashes.)

## v1.0.37 -- mage follow-up: cast control that sticks, out-of-combat casting that works

- Fix: "Cast control" now actually STOPS a follower's own spells at the level you
  set. The wrong spell is denied BEFORE it charges (no wrong-spell cast animation),
  and MFO keeps the gambit spell in their hand so they cast what you told them --
  no more standing there with the wrong spell in hand doing nothing.
- Fix: Absorb Health (and other drain/absorb spells) count as OFFENSE, not heals,
  so they obey "ignore buffs & heals". Spell category is read from the spell's own
  effects now, not guessed from which caster the engine happened to use.
- Fix: cast-in-logistics (out-of-combat cast gambits) now fires. Self casts apply
  the effect directly (the forced-package route can't deliver self-only spells);
  a foe target uses the animated package. Candlelight/Magelight at night and
  out-of-combat self-buffs/heals all work now, paced by the spell's own duration.
- New: "Cast on player" logistics action -- the follower applies a spell's effect
  to YOU (e.g. Candlelight, so the light follows the player).

## v1.0.35 -- casters obey "exact", and stop firing into your allies' backs

- Fix: "Cast control: Exact spell" (and the other levels) now actually STOPS a
  follower's own spells. The old hook only ADVISED the AI not to cast -- it still
  slipped spells through (a latched mage cast Icy Shard / Mage Armor in "exact").
  MFO now hard-aborts a denied cast at the moment it fires, via the engine's own
  interrupt (magicka refunded, no freeze). Watch "[consent] ... HARD-ABORTED".
- Fix: Absorb Health (and other drain/absorb spells) count as OFFENSE, not heals,
  so they obey "ignore buffs & heals". Spell category is now read from the spell's
  own effects -- anything that harms a target is offense -- instead of guessing
  from which caster the engine happened to use.
- New: friendly-fire hold (default ON, INI bFriendlyFireHold). Followers no longer
  fire offensive spells into a teammate standing in the line or blast -- the mage
  holds the cast instead (the game's line-of-sight check ignores allies, so this
  was firing Fireballs into a follower's back in a corridor). A decay valve lets a
  shot through after several holds so a mage in a tight formation can't be muted.
  The gambit's own chosen spell is never held. Watch "... (friendly fire)".

## v1.0.34 -- the mage update: full cast control, casting out of combat, spell teaching

- New: CAST CONTROL SLIDER (MCM, "Cast control", default "Ignore heals"). Graduates
  how tightly a follower's own spellcasting is overridden toward the gambit's spell:
  Off (no control) -> Ignore buffs & heals (force the gambit for offense, let them
  buff/heal) -> Ignore heals -> Ignore self-heals -> Exact spell (only the gambit
  spell is ever cast). The consent hook classifies each of the AI's own spells by
  the engine's own caster category and denies just the ones your slider level says.
- New: MFO_CastStyle -- while a cast gambit owns a follower, MFO swaps their live
  combat style to a pure-mage one so their AI actually casts (and stays mobile),
  and swaps them to pure MELEE the moment magicka runs dry, back to caster when it
  regenerates. Cast till dry, then steel. Rides the same proven combat-style rails
  as v1.0.33's weapon stances.
- New: CAST IN LOGISTICS -- cast gambits (cast on self / at foe-ally) now run in the
  logistics table too, so a follower can self-buff, light a candle, or heal out of
  combat as upkeep. A still-active self-buff is not re-cast.
- New: TEACH SPELLS FROM SPELLBOOKS -- the gambit spell picker now also lists spells
  you carry a spellbook for that the follower does not know, as "Name (spellbook)".
  A second click (warned: it DESTROYS the book) teaches the spell and sets it as the
  gambit's spell in one step.
- New: MCM "Fashionrim" toggle (default off) -- stop MFO acquiring and fitting ARMOR
  (armor looting, mage robe loadout, auto-equip, gem transfer, armor buying) so you
  dress followers by hand. Selling still works (worn/socketed gear is never sold);
  weapons are entirely unaffected.
- New: MCM combat-HUD position sliders -- nudge the combat overlay clear of another
  mod's HUD (right/top margin in pixels), clamped on-screen.
- Fix (#55): MCM toggles added in an update now REGISTER on existing saves. MFO now
  ships the MCM Helper defaults file (MCM/Config/MFO/settings.ini) it always should
  have -- the mutable user store MO2 was shadowing with a stale copy was never the
  registration source. A new release gate (audit_mcm.py) blocks shipping any MCM
  control that isn't wired in all five places.

## v1.0.33 -- weapon-stance ownership: followers hold the stance their gambit picked

- Fix: an archer told to switch to melee at close range (Auri) would flicker
  bow<->mace and never attack -- "switch back and forth without doing anything."
  Root cause was a tug-of-war: MFO's act.equip_melee gambit forced the mace into
  her hands, but her OWN combat AI -- weighted ranged -- re-drew the bow the
  instant the equip's suppression window lapsed, so every action window was
  eaten by a re-equip and she never reached the attack rule. A one-shot
  EquipObject cannot win against a ranged-forward combat style.
- New: WEAPON-STANCE OWNERSHIP (bWeaponStyleControl, default ON). When an equip
  gambit wins a follower's hand, MFO swaps their LIVE per-combat combat style
  (CombatController::combatStyle, never the base record) to a stance-matched
  style -- MFO_MeleeStyle (bow starved, avoidThreat 0, so the AI closes and
  swings) or MFO_RangedStyle (keeps distance and shoots). The engine stops
  fighting MFO over which weapon the follower holds. The swap is applied on the
  ENGINE COMBAT THREAD from the UpdateCombat hook (the one callback that hands a
  live controller to every combatant every tick -- an archer's own AI barely
  touches the caster hook), and it reverts with the per-combat controller at
  battle end. Held until battle end or the next equip gambit flips it.
- The stance follows the WINNING GAMBIT, not the follower's class: tell a mage
  to melee and they get the melee stance; hand a mage a bow with a ranged gambit
  and they keep distance and shoot. No per-follower special-casing.
- Debug kill-switch only: set bWeaponStyleControl = 0 in Data/SKSE/Plugins/
  MFO.ini to disable. Not exposed in the MCM -- this is expected behaviour, not
  a setting. Watch "[wstyle]" in MFO.log.

## v1.0.32 -- mage fixes: forced casts actually fire, paced, and potions flow again

- Fix: the v1.0.27 force-on-miss had NEVER fired -- every forced cast died on
  "[pkg] template input 'Spell' is not declared" and fell silently to the
  invisible apply, which is why "cast Firebolt at nearest" still felt ignored.
  Root cause was a package-input name lookup: the live instance's name map is
  non-null but carries input TYPES ("TargetSelector"/"SingleRef"), while the
  input NAMES ("Spell"/"Target") live on the vanilla UseMagic template -- and
  the code only consulted the template when the instance map was MISSING, not
  when the lookup missed. The search now tries the instance, then the template,
  then falls back to the template's statically-known input ids (safe: the slot
  type is still independently verified before anything is written). A miss on
  a cast-at-foe gambit now produces a real, animated "[cast] ... FORCED ... at"
  package cast of the CONFIGURED spell. cast_self stays on the silent fallback
  deliberately: its runtime shape (targType 6 on a QNAM-carrying record) is a
  zero-precedent cell of the class that CTD'd in the field, and it stays barred
  until a dedicated probe clears it.
- Fix: cast cadence is now actually paced by fCastCooldown. The consent hook's
  force-permit had no cooldown consult -- with the spell still in hand it said
  YES on every caster tick, so casts came in bursts (deck: 4 in ~2.2s). The
  cooldown deadline now rides the latch itself (stamped on every cast, read on
  the combat thread under the hook's own lock) and the gambit spell is held
  until due; the deny of competing spells is untouched -- exclusivity and
  pacing are separate dials. One "[consent] ... pacing" line per window.
- Fix: a latched follower's own combat potion-drinking is no longer suppressed.
  The deny hook also fires on the combat POTION caster (CombatMagicCasterRestore
  drives drinking too), so exclusive cast control was silently vetoing his
  emergency drinks. The hook now only ever denies actual SPELLS; potions,
  scrolls, and anything else get the AI's own answer.
- Fix: the AI can no longer slip its own spell in through a condition flicker.
  The suppression latch used to drop on any single service tick where the cast
  condition momentarily didn't hold -- a sub-tick window the combat casters,
  ticking far faster than the scheduler, happily used. Once a cast rule has
  been winning, exclusive control now holds for the combat's duration and
  releases only at combat end, dismissal, or revert/load -- never later.
- New (dev probe, DEFAULT OFF): bProbeCastStyle swaps a latched follower's
  live per-combat style to a new caster-forward MFO_CastStyle record (magic
  branch strongly preferred, melee starved) and restores it on release, to
  measure whether a magic-inclined disposition makes his own AI cast more --
  and mobile -- ahead of the full cast-control work. INI-only, off everywhere
  by default, inert unless armed; "[probe cstyle]" lines carry the data.

## v1.0.31 -- pure casters: no armor looting, and school robes that actually register

- Fix: a magic user no longer loots RATED armor at all -- heavy OR light
  (marth: PURE CASTER). v1.0.29's mage-apparel gate handed any "no school
  match but rated" piece back to the plain by-rating path, which is exactly
  how Marcurio, a correctly detected Destruction user, looted a Dwarven Heavy
  Cuirass and Chitin Heavy Boots. The whole rating path is now skipped for a
  magic user: his loot is clothing/robes (rating 0) only. Armor he ALREADY
  wears is untouched -- nothing strips gear; it simply stops being replaced
  by more armor, and a valid school robe naturally displaces it on that slot
  once one is found (the MEO gem carry-over on that swap is unchanged).
- Fix: school-robe detection now recognises modded/enchanted robes. v1.0.29
  matched only each effect's primary AV against the vanilla school-modifier
  AVs, so LoreRim's re-authored robe enchantments scored 0 and a genuine
  Destruction robe read as junk -- never preferred, which is why Marcurio
  would not switch to his robe and a plain circlet won as "best". The school
  is now the FIRST read that resolves: primary AV; then the MGEF's "Magic
  Skill" (associatedSkill -- the same field the spell side already trusts);
  then the secondary AV on value-modifier archetypes (Value/DualValue/
  PeakValue, where the second AV is a real target); then a keyword naming the
  school on the MGEF, the enchantment, or the armor record itself. Curses
  (Detrimental/Hostile effects) still never read as a boost.
- Fix: no junk picks. A score-0 plain piece must now be a GENUINE upgrade:
  dress a bare clothing slot (head/body/hands/feet) or strictly beat worn
  rating-0 rags on value. It never fills an empty circlet/hair bit (a plain
  circlet is jewellery -- the player's Valuables tier) and never replaces
  real worn gear, so with nothing valid on the corpse the follower keeps
  what he wears.
- New diagnostics: every apparel candidate a magic user evaluates dumps its
  real record data once per base form + target school ("[loot] apparel ...
  primAV/assocSkill/secAV/arch/mag/kw -> school"), so if detection still
  misses a robe the next fix comes from the log, not another guess. Deduped
  session-wide -- no per-tick spam.

## v1.0.30 -- cast control holds through the pause between casts

- Fix: v1.0.28's exclusive cast control had a between-casts leak. The moment the
  gambit's spell fired, the suppression latch was dropped and only came back
  when that follower's next service tick re-asserted it -- and during the cast
  cooldown it never came back at all, so for that whole window (over half a
  second in a full party, the entire cooldown in the worst case) his AI was
  free to slip in its own spell: Chain Lightning between two commanded
  Firebolts. Suppression now persists CONTINUOUSLY for exactly as long as the
  cast gambit keeps winning: the latch holds through the cast and its cooldown
  and releases only when the rule stops winning, combat ends, the follower is
  dismissed, or the game reverts (dismissal and combat end are new explicit
  release points -- a latch must never outlive the fight or the party slot
  that armed it). Nothing but the gambit's spell ever leaves his hands, even
  between the paced casts. Spell choice, cast pacing (fCastCooldown), the
  AI-first grace, the miss detector, force-on-miss, melee fallback when out of
  magicka, and observe/log mode are all unchanged -- this closes the gaps; it
  does not add casts.
- New log, throttled to cast cadence: "[consent] holding exclusive control
  through the cast cooldown" (one line per gambit cast), and the DENIED line's
  dedup now resets each cast so a suppressed own-spell logs once per cooldown
  window -- the deck log shows the gap staying closed without tick-rate spam.

## v1.0.29 -- magic users loot like mages (school robes + a backup dagger)

- New: a magic-user follower -- anyone with at least one enabled cast gambit;
  role stays gambit-driven, never skill-guessed -- now loots SCHOOL-APPROPRIATE
  apparel. Enchanted robes/hoods/gloves/boots that boost his most-cast school
  (weighted across his cast gambits' spells, read from each spell's magic
  effect at loot time -- no catalog regen needed) beat raw armor rating on
  those slots, so a destruction mage finally upgrades into Destruction robes
  the old rating gate could never even see (rating-0 clothing was rejected
  outright). School match is the primary key; among matches the FANCIER piece
  wins (gold value + fortify strength), so with MEO's finer enchanted stock in
  the world the richer robe is the one he takes -- and his socketed gems carry
  over to the new piece through the existing MEO gem transfer. Non-magic slots
  keep the plain rating rules, and a plain piece can never strip worn school
  gear (no loot thrash).
- New: a magic user with no melee role of his own loots ONE one-handed melee
  backup -- daggers only by default -- so when his magicka runs dry the
  vanilla AI has something to draw instead of leaving him swinging fists.
  Stocked in the pack (never equipped over his casting hands), never shed as
  off-role, and never duplicated: one sidearm, not an armory.
- New: two MCM toggles under Logistics, both ON by default: "Magic loadout
  (school gear + backup)" (bMagicLoadout, the master switch) and "Mage backup:
  daggers only" (bMageDaggersOnly; OFF = the best of any one-handed weapon).
  Seeded and self-healed into the MCM store so they bind on existing saves.

## v1.0.28 -- cast gambits take full control (no more casting his own spell too)

- Fix: v1.0.27 made the follower cast the gambit's spell, but he still cast his
  OWN spell alongside it -- an improvement, not the control the premise dictates.
  While a cast gambit owns him, MFO now SUPPRESSES every other spell: the AI is
  denied its own casts (Chain Lightning, favourites) so the gambit's spell is the
  only thing that ever leaves his hands. The AI-first animated path is unchanged
  when he casts the RIGHT spell; only competing casts are cut. Melee fallback when
  he is out of magicka is untouched (that is not a cast), and this only acts while
  MFO is actively driving casting -- observe/log mode still just watches.

## v1.0.27 -- cast gambits cast YOUR spell (hybrid forced cast) + line of sight

- Fix: "cast Firebolt at nearest foe" finally means Firebolt. The old path only
  EQUIPPED the chosen spell and waited ~3 s for the follower's own AI to cast it
  -- and a mage with his own favorites (Marcurio) cast Chain Lightning instead,
  which swapped the equipped spell, forced a re-equip, and RESET the grace clock
  forever; the configured spell was ~never cast. The AI-first window stays (it is
  the mobile, animated path when the follower cooperates), but a MISS -- the AI
  cast a DIFFERENT spell during the grace, or cast nothing by grace end -- now
  forces the configured spell through the field-proven cast package
  (MFO_CastPackage, animated, aimed at the rule's chosen target). New
  "Force the chosen spell" MCM toggle, ON by default.
- New: the cast package's Claim-and-Release pop. Nothing previously ENDED a cast
  package -- it rooted the follower while it owned him. The commanded cast is now
  observed by the [cast] sink and the follower is handed back a moment later
  (backstopped by a 12 s hard timeout); release evicts the alias with the
  non-actor marker (never the player -- the furniture lesson), and the load sweep
  now evicts the cast alias too with the same measured detach readback, so a save
  written mid-cast self-heals on load.
- New: line-of-sight gating. Foe selectors now prefer a foe the follower can
  actually SEE (nearest sighted wins; if every candidate is occluded he still
  engages, as before), and the FORCED cast requires sight -- no more firebolts
  into walls. The raycast runs on the main thread only (the worker reads a
  cached verdict), per the job-thread invariant.

## v1.0.26 -- furniture fix part 2: un-latch the PLAYER from old saves

- Fix: v1.0.25 stopped NEW releases from parking you in the package-carrying
  aliases, but any save written by v1.0.24 or earlier already had you serialized
  INTO them (up to five travel/flee alias packages on the player) -- and the load
  sweep deliberately skipped the player, so the latch survived every load and
  furniture stayed broken even with everything else idle (deck log: marker minted,
  zero evictions all session, still ejected). The load sweep now displaces the
  player with the eviction marker too, and proves the detach with the same
  readback every follower release gets. One load on v1.0.26 cleans the save.

## v1.0.25 -- no more being yanked out of chairs (furniture ejection fix)

- Fix: sitting, mining or smithing could eject you ~once per second. Releasing a
  follower from a loot/retreat excursion works by force-filling the quest's ACTOR
  alias with another ref to displace him -- and that ref was YOU. The alias carries
  a travel/flee package, and forcing the player into a package-carrying alias makes
  the engine pull you out of furniture to run it. Releases now displace with a
  non-actor XMarker (minted once per session): the follower is freed identically,
  but nothing runs a package on a marker, so nothing ejects you.
- Fix: the churn that fired it -- the arm gate measured the CORPSE to the player,
  the release gate measured the FOLLOWER (leash x1.15). A follower parked past the
  leash armed an excursion toward an in-leash corpse, was judged "left leash", and
  released -- every tick. A new excursion no longer arms when the follower is
  already beyond the release margin; arm's-reach grabs are unaffected.

## v1.0.24 -- retreat actually disengages (was firing but not moving)

- Fix: auto-retreat fired but the follower kept fighting in place -- she never
  walked back. A kIgnoreCombat travel package only lets the package run; an actor
  with a live combat target keeps fighting and out-competes it. The retreat now
  calls StopCombat (breaks HER target, not the group) on dispatch and each tick, so
  the travel wins and she actually falls back to you. The [retreat] log now reports
  moved= (her real displacement) instead of only dPlayer, which also closed when
  YOU walked toward her (the false-positive that hid this).

## v1.0.23 -- MCM self-heal runs early (new settings bind on first load)

- Fix: a new MCM setting added by an update (e.g. "Ignore weak potions") could show
  and set -1 -- unbindable -- because MFO seeded the MCM store at kDataLoaded, but
  MCM Helper registers its settings at ITS kDataLoaded, which SKSE dispatched first.
  The self-heal now runs at kInputLoaded (before ANY plugin's kDataLoaded), so the
  key is in the store when MCM Helper reads it and the control binds on the first
  launch -- no game restart needed for the next update's new settings.

## v1.0.22 -- multi-follower loot excursions (P7)

- Up to FOUR followers now walk off to loot at the same time, instead of one at a
  time while the rest waited. A post-fight battlefield reads like a competent party
  sweeping it, not one looter with spectators. The loot quest carries four
  independent excursion slots; each follower claims a free slot and the others keep
  grabbing what is already at arm's reach. Single-follower behaviour is unchanged.

## v1.0.21 -- auto-retreat on by default (combat-sense 3)

- Followers now fall back to your side by default when badly outmatched (low
  confidence -- foe count, level and health feed it) and far from you in combat,
  the confidence leash taken to its conclusion. This is combat-sense 3's default
  rule; the "Auto-retreat when outmatched" MCM toggle is the override -- turn it
  OFF to require an authored fall-back rule instead. Fires once per fight.

## v1.0.20 -- logging efficiency + regression-guard probes

- LOGGING: keep every line but stop flushing per-line. Info now batches to a 1s
  background flush (warn/err still flush at once), cutting per-line disk writes and
  the micro-stalls they caused, with only a ~1s trailing-info risk on a hard CTD.
- [ownprobe]/[potprobe] restored as LEAN regression guards: they fire only on the
  anomaly (a killed corpse read as owned; a follower with alchemy but no drink
  match), so proven features stay watched without log bloat.

## v1.0.19 -- looting competence pass (Fable review P1-P6) + potion rework

- POTIONS: ignore low-power restore potions entirely, loot strongest-first, no cap.
  "Low power" auto-derives from your load order's weakest tier ([potfloor] at
  startup); iMinPotionMag overrides. Applies to all restore types + the buy side.
- ECONOMY (fix): followers no longer sell MEO-socketed weapons (gems were being
  discarded with the sale). Also sell/buy honour the low-power floor and best-first.
- AMMO: same-tier restock finally works -- "restock arrows if < N" was upgrade-only,
  so a low archer never refilled from corpses full of his own arrows.
- DIBS: gold/jewelry you walked past but never took now releases a few seconds after
  you leave, instead of the follower waiting on it forever.
- STEALTH: crouch-walking no longer blocks all looting; a follower only holds off
  while you're actively stealthing (sneaking + weapon drawn or in combat).
- Armor upgrades now pick the best piece, not the first found. Config ini inline
  comments parse correctly. Out of combat a follower now drinks the WEAKEST potion
  that covers the deficit (not its best), and tells you when it hands you an off-role
  weapon. [ownprobe]/[potprobe] diagnostics retired (their questions are settled).

## v1.0.18 -- B back-out reads ImGui's real nav state

- BOARD: B now steps back through ImGui's actual nav layers -- an open picker, a
  focused scrolling child/list, or the menu layer -- and closes the board only at
  the true top, instead of the board's narrower popup-only guess (which exited the
  whole board from the Gambits section). Also logs the full nav state ([bcancel])
  on each B/Esc so any remaining "closes from the wrong level" case is pinned.

## v1.0.17 -- board close: no Tween leak; sturdier B back-out

- BOARD: closing the board no longer pops Skyrim's Tween menu. The board is an
  ImGui overlay with no game menu, so the button PRESS that closed it was leaking
  its release to the game. Now a short input-swallow grace runs from the close
  until that button is released, so nothing leaks.
- BOARD: the B back-out guard now reads ImGui's authoritative open-popup state on
  the render thread (not just our per-frame flag), so B can't misjudge a picker as
  closed and exit the whole board. Added a [bcancel] log line on each B/Esc to
  pin any remaining case.

## v1.0.16 -- B cascade fix, real root cause (single B path)

- BOARD: found why the last two B fixes did nothing. ImGui's Win32 backend polls
  the controller over XInput ITSELF, on the render thread, and feeds physical B as
  its native nav-cancel -- so B reached ImGui TWICE (once from the backend, once
  from MFO's input hook) on two racing threads, and no input-side logic could win.
  Fix: stop adding a second B path. The input hook no longer touches gamepad B
  (the backend's nav-cancel closes the open picker); the board-close is decided on
  the render thread, off that SAME keypress, only when no picker was on screen.
  One signal, one thread -- picker up: B backs out of it; root: B closes the board.
  Keyboard Esc/Tab still forward Escape (the backend does gamepad only). Verified
  by adversarial review.

## v1.0.15 -- B cascade fix, healing-potion stock cap

- BOARD: B now truly cascades. It was closing the whole board even with a list-
  picker open, because the input hook read ImGui's popup state cross-thread (that
  state lives on the render thread) and always saw "nothing open". The render
  thread now publishes the busy state to the input thread, so B closes the open
  picker first and exits the board only at the root. Keyboard Esc shares the fix.
- HEALING STOCK CAP: a follower loots at most N Restore-Health potions (MCM
  "Healing potion stock", default 4), STRONGEST available first -- a small reserve
  of the best rather than a hoard of every weak potion. The loot scan honours it,
  so a stocked follower won't even walk over for another. 0 = no limit; stamina
  and magicka loot as before.
- [ownprobe] diagnostic: when a potion source is skipped as owned, log whether it
  was a dead actor's corpse or an owned container -- to settle whether killed
  corpses are wrongly read as owned vs. legitimately-owned shop/townsfolk loot.

## v1.0.14 -- FFXII-faithful gambit board

The Field Orders board now really copies FFXII's Gambits menu:
- NO DROPDOWNS: highlight a slot, press A, and a large full-height scrolling LIST
  of every condition / action / value / spell opens -- scroll, pick, B backs out.
  Every slider/combo/text widget is gone (the value is a preset list-pick too).
- DENSE FFXII LAYOUT: a tight 7-column table (~11 rows visible) so a full page
  reads like FFXII's, with a party-context bar (name + rank, prev/next) and a
  Combat/Logistics page selector.
- CONTROLLER FLOW: R1 opens (guarded); inside, R1/L1 switch party member, A picks,
  B is a CASCADED back (closes the innermost picker, exits only at the root), the
  View button switches Followers<->Gambits, Y toggles a gambit line on/off. R1 no
  longer closes the board (it's swallowed for party-switch) -- B closes.
- SKINS UNCHANGED: the condition->action two-tone and the picker overlay pull from
  the active skin, so all four (Ebony & Brass / Dwemer Parchment / Soul Cairn /
  Quicksilver) keep their identity. Presentation only -- frozen opcodes and the
  co-save schema are untouched.

## v1.0.13 -- target-relative range, weapon cleanup, MCM self-heal

- RANGE CONDITIONS ARE TARGET-RELATIVE: "foe within/beyond range" now measure the
  distance to the follower's CURRENT combat target, not the nearest foe of that
  range. The any-foe scan let a DISTANT foe satisfy "beyond" while the follower was
  meleeing a CLOSE one, so an equip-ranged (bow) gambit won every tick even in
  melee and MFO fought its own AI for the bow -- the equip re-fire thrash the soak
  showed. Now the within/beyond pair keys off the SAME foe; the board relabels them
  "Foe targeted within/beyond range" (opcodes unchanged, existing gambits adopt it).
- OFF-ROLE WEAPON SHED: a follower carrying a weapon of a role they don't maintain
  (a 2H on a 1H fighter, a crossbow on a bow user) -- default-loadout or a pre-1.0.12
  leftover the game AI kept equipping -- is handed back to the player, one per idle
  tick. Same gambit-driven roles as loot; skips socketed/quest/creature/staff; never
  disarms. [shed] logs each hand-back.
- MCM SELF-HEAL: on load the DLL seeds any missing MCM key into the settings store,
  so a new toggle in an update binds on a player's EXISTING save with no hand-
  editing (retires the per-toggle band-aid; the same gap is queued for MEO/MAO).
- MCM shows the build version (Interface > Debug), stamped from VERSION.

## v1.0.12 -- weapon stability, combat fall-through, and human texture

WEAPON THRASH FIXED (marth: "Erik switches melee weapons for no reason"):
- Loot no longer chooses weapons by SKILL (which force-equipped melee onto a
  bow-user and thrashed with the AI). What a follower maintains is GAMBIT-driven:
  equip-melee -> best melee skill class; equip-ranged -> a bow/crossbow by ammo;
  neither -> upgrade the role they already wield, in place. Loot STOCKS cross-role
  weapons; only equip gambits move them into the hand (Fable-reviewed: arsenal-wide
  baseline, StripCorpse drains a corpse fully).
- The economy NEVER sells a socketed weapon (an unworn gemmed spare was the leak).

COMBAT FALL-THROUGH (D1, the big correctness fix; Opus-reviewed):
- The combat table now falls through a rule it CANNOT act on (unaffordable cast,
  empty potion, satisfied equip, cast cooldown, 2H debounce) to the rules below,
  instead of that top rule silently shadowing everything for the rest of the fight.
  A follower no longer dies holding a heal he can't afford; spellsword/hybrid lists
  are buildable. Still one gambit action per tick. Satisfied-equip hand-claim stops
  melee<->ranged thrash; spell loans survive fall-through.

FLAIR (feel more human / FFXII): per-follower temperament so the party isn't a
metronome; a brief "ready beat" on entering combat; a weapon-ready flourish on
equip; "sizing up" hesitation before switching targets; the board pulses a rule
as it fires + condition->action coloring; follower names in the log; a rapport
rank-up toast.

## v1.0.11 -- brawl gate + combat sense + loot fix (Opus-reviewed)

- BRAWL GATE (#34): a follower no longer attacks a foe it is not actually hostile
  to. Eval::PickFoe skips any combat-group member failing IsHostileToActor, so a
  tavern brawl or the Companions' proving fight (Vilkas) can't be turned into a
  real assault -- one gate covers attack / power-attack / cast-target. Logs
  [brawl] "held fire" only when a non-hostile opponent was the sole candidate.
- COMBAT SENSE (#23): foe count now folds into the confidence leash -- being
  MOBBED reads less safe than a duel. A five-foe pack drops a full-health follower
  under the auto-retreat floor; a two-foe fight matches the old value, so existing
  leash/chase tuning is unchanged at the common case. New shared CombatSense::
  FoeCount; [sense] tuning log.
- LOOT EFFICIENCY (#30): a follower now grabs loot already at its own feet even
  when it sits a hair past the player-leash bubble -- the "found the potion right
  in front of him only after several runs" report. The leash bounds travel, not
  what he picks up where he stands.
- CURE CATALOG (#35, data layer only): the Synthesis patcher classifies cure-
  poison / cure-disease potions (CurePoison/CureDisease archetypes) and the DLL
  recognises them, so they are not mis-sold. The "drink a cure" gambit is
  deferred until requested. Needs a Synthesis re-run to populate.
- Auto-retreat transition logs raised to info so a field test can see them.
- FIX (Opus review): a combat-group read-lock was nested inside itself via the
  new foe-count read (PickFoe -> ChaseRadius -> FoeCount), which could deadlock
  the game mid-combat if the engine took the write lock between the two reads.
  The chase cap is now computed once before the lock. Caught before shipping.

## v1.0.10 -- release-readiness fixes (Fable RC review)

A Fable "is this good enough to ship to the world?" pass judged the ENGINE ready
but the SHIPPING SURFACE not; the seven blockers it named are fixed here.
- LICENSING (RC#1): THIRD-PARTY-NOTICES.md now enumerates the real statically-linked
  set (CommonLibSSE-NG, Dear ImGui, nlohmann/json, spdlog, fmt -- all MIT) instead of
  leaving transitive deps "OUTSTANDING"; added OFL.txt (SIL OFL 1.1 + per-font copyright)
  for the two board fonts, Cinzel and EB Garamond, which ship in the repo.
- DOCS (RC#2): README gains Requirements + Installation -- SKSE, Address Library, SkyUI +
  MCM Helper >=9, po3 (economy only), Synthesis (catalog); SE/AE only, VR unsupported,
  act.flee is AE-only.
- ECONOMY GATE (RC#3): the merchant scan now runs only when bEconomy is ON *and*
  po3_papyrusextender.dll is loaded (logged once if absent), instead of an always-on
  constexpr probe.
- AUTO-RETREAT (RC#4): the retreat probe is promoted to a real, opt-in leash behavior
  behind a new **bAutoRetreat** toggle (default OFF): a badly-outmatched follower far from
  you in combat falls back to your side. Per-tick diagnostic spam cut to transition-only
  debug lines; the combat-controller observation block removed.
- WAIT IN LOGISTICS (RC#5): "Wait" is now selectable as a logistics action (a deliberate
  no-op that gates lower rules), matching combat.
- PLAYER-HP HEAL (RC#6): a "Player HP% below -> Cast on target" rule now targets the PLAYER,
  not the casting follower -- the condition's subject was being dropped. Gated to the
  cast-on-target action so "Player HP% below -> Attack" can't turn a follower on you.
- SE/AE HONESTY: README + the new toggle's help now state that the walk-to-it behaviours
  (walk-to-loot, Flee, Auto-retreat) are Anniversary-Edition-only; they no-op on SE 1.5.97.
  Combat gambits, restocking, looting, and the economy work on both.

## v1.0.9 -- Fable review fixes for the gambit-v2 tags (#35)

Two adversarial Fable passes over v1.0.1-v1.0.8 found real bugs; all fixed:
LOOT: keep-set now protects the best of EACH weapon class (1H/2H/bow/crossbow/staff)
separately -- merging them let a junk greatsword/crossbow win the keep and the real
weapon get SOLD (staves were also unprotected). LootAmmo peek now agrees with the take
(was walking followers back to corpses holding only shed junk, forever). TableHasAction
respects the enabled flag (a toggled-OFF equip gambit no longer loots). The equip-melee
loot arm is MELEE-ONLY (was handing archers bolt-less crossbows). Legacy COMBAT "equip
torch" rules migrate to logistics on load (would otherwise block every lower combat rule).
COMBAT: power-attack returns Fired only if the anim graph accepts it + requires a drawn
melee weapon (no more passive burned windows); "foe attacking me: melee" excludes staff
foes. REVERTED keep-distance / flee-from-foe (1.0.8): KeepOffsetFromActor's offset is in
the FOE's frame, so "away from foe" is inexpressible -- it flanked instead. Needs a real
travel-away package (deferred). Flee-to-player + power-attack (experimental) remain.

## v1.0.8 -- gambit v2 (4/n): keep-distance + flee-from-foe [EXPERIMENTAL] (#35)

Two new combat actions via Actor.KeepOffsetFromActor (Papyrus dispatch): "Keep distance"
(hold ~450u behind the selected foe) and "Flee from foe" (~1500u, run). A per-follower
latch releases the offset (ClearKeepOffsetFromActor) the instant the follower picks any
other action or leaves combat (Logistics tick), and on revert. EXPERIMENTAL: whether the
combat controller honours the movement override for an AI follower is unproven -- field-verify.
Distinct from 1.0.6 "Flee to player" (retreat package).

## v1.0.7 -- gambit v2 (3/n): arrow quality-trade + torch to logistics (#35)

- ARROW TRADE (#3): each arrow loot now TRADES worst-for-better, count-neutral -- takes
  up to the number of better arrows available off a body, best-first, and sheds an equal
  count of the follower's worst (given back to the body), never shedding one as good as
  what it took. Empty-handed = clean restock; a junk stack gets upgraded in place.
- TORCH -> LOGISTICS (#4): "Equip torch" moved out of the combat table (never needed in
  combat) into logistics; added "In an interior"/"At night" to the logistics conditions
  to pair it. Combat executor no longer dispatches it.

## v1.0.6 -- gambit v2 (2/n): flee + power-attack combat actions [EXPERIMENTAL] (#35)

- FLEE (act.flee): disengage by reusing the retreat package (travel to player under
  kIgnoreCombat). Solid reuse of proven machinery.
- POWER ATTACK (act.power_attack): EXPERIMENTAL -- no engine verb exists, so it aims
  via the latch then fires the standing power-attack anim event; logs whether the
  graph accepted it. Field-verify.

DROPPED from the batch: in-combat potion looting (breaks combat). DEFERRED:
keep-distance (needs its own travel-away package, like retreat); arrow-at-quota trade;
lockpick-doors (needs a verified unlock call). Foe melee/ranged conditions shipped in 1.0.5.

## v1.0.5 -- gambit v2 (1/n): foe-attacking-me melee/ranged split (#35)

New combat conditions "Foe attacking me: melee" and "Foe attacking me: ranged" --
foe targeting the follower, filtered by weapon (steel vs bow/xbow), reusing the
existing FoeTargets/FoeIsRanged/FoeIsCaster helpers. First slice of the vocab-v2 batch.

## v1.0.4 -- keep both weapons of a hybrid (bow+melee) follower (#35)

A follower who uses both a bow and a melee weapon only has one WORN at a time, so
the sheathed other read as unworn junk and got sold. The sell list now protects the
BEST weapon of EACH class (melee + ranged); only worse duplicates are sold.

## v1.0.3 -- equip-melee followers loot a melee weapon regardless of skill (#35)

A follower whose table has an "equip melee" gambit now loots a best-class melee
weapon even at poor skill / empty-handed (they use it occasionally), mirroring the
existing equip-ranged override.

## v1.0.2 -- no shields for two-hander/bow followers

Farkas (two-handed) looted a shield -- useless with no free off-hand. Armor loot
now skips shield-slot gear when the follower's best weapon class is two-handed or
ranged.

## v1.0.1 -- loot armour by class skill (#21 follow-up)

Auri (Heavy Armor skill 5) kept looting heavy plate: ArmorIsBetter compared raw
armour rating only, ignoring class. Now gated by ArmorClassSuits -- a follower takes
heavy armour only when STRICTLY more heavy- than light-skilled, and light whenever
at least as light-skilled; ties and casters fall to light, never heavy. Clothing
(rating 0) unaffected.

## v1.0.0 -- Follower economy + magnum-opus milestone (#21)

First 1.0. Followers now run a full autonomous ECONOMY at merchants -- sell their
unworn junk (highest-value first, capped at the vendor's barter gold) and buy the
supplies they're short on (best affordable, up to the number needed, from the
vendor's ACTUAL enumerated stock) -- via a native<->Papyrus bridge that keeps the
crash-prone merchant reads out of C++ (Fable's ECON_PAPYRUS_PLAN, phases 0-4).
Gated by the bEconomy MCM toggle (off = dry-run plan in the log).

Hardened for release: a full save-safety audit (revert now clears the pump queue,
MEO gem map, probe handles, trade orders) and an adversarial Fable audit of the
bridge -- econ scan moved to the worker thread (no inventory race), a per-chest
in-flight guard (no gold duplication with two followers at one vendor), cross-save
token guard, live-count clamps on every transaction line, and stale-order reaping.

Builds on everything since 0.8.x: loot-travel efficiency (sticky-unreachable churn
fixed), invisible-weapon heal, no-looting-in-player-homes, the MCM economy toggle,
and the Papyrus compile pipeline (Source/ + tools/compile.sh).

## v0.8.49 -- Fable audit fixes (1.0 RC hardening, #21)

Adversarial Fable audit of the econ bridge + save-safety. All findings fixed:
- CRIT #1/#4: econ scan runs on the WORKER now (direct call, not MainThread::Post),
  so follower inventory + g_travel reads share the thread with the loot/heal/loadout
  mutations instead of racing them (the Actor.cpp:445 CTD class). Transaction stays
  in Papyrus (VM); dispatch is worker->VM like DispatchActivate.
- MAJOR #2: per-chest in-flight guard -- two followers can no longer hold live orders
  on one vendor chest (was minting gold: both read the same barter gold, chest paid twice).
- MAJOR #3: g_nextToken jumps +1e6 on revert so a save-suspended RunTrade token can
  never collide with a reissued one (resumes -> no chest -> aborts safe).
- #5/#6: sell/buy clamp to the LIVE follower count/purse at execution (no paying for
  undelivered goods, no delivering unpaid goods if state shifted since dispatch).
- #7: econ cadence clocks hoisted to namespace scope + cleared on revert.
- #8: trade cooldown burned only on a CONFIRMED dispatch; stale orders reaped at 30 s
  (so a leaked order cannot block a chest forever via the new guard).
- #10: [econ] log reports the ORIGINAL purse, not the post-PlanBuy remainder.

## v0.8.48 -- save-safety audit fixes

Audit found three mutable states that outlived a revert (neither serialized nor
cleared), each able to act on a REUSED FormID/handle in the next session:
- MEOBridge g_pending (pending gem-move map) -> new MEOBridge::ClearTransientState.
- MainThread pump queue -> new MainThread::Clear (drops queued closures whose
  captured handles would re-resolve against the next session).
- Probe watch handles -> Probe::ReleaseAll now runs on revert too (was kPostLoadGame only).
All three wired into ResetAllState. Quest alias fills were already covered by
Packages::ReleaseAll on every lifecycle edge.

## v0.8.47 -- econ Phase 4 hardening + save-safety (#21)

- POTIONS: PlanBuy classifies stock with Logistics::PotionRestores (catalog +
  heuristic), the SAME classifier the follower counts/drinks with -- catalog-only
  left an alchemist's potions unbought despite a real need (field: Arcadia BUY 0).
- ANTI-THRASH: per-follower trade cooldown (20s) + one trade per scan, so a
  purchase settles before the need is re-evaluated -- stops the same-scan double-buy
  across two nearby vendors (field: Erik +17 @ Ysolda AND +22 @ Adrianne, one second).
- DON'T-TRADE-MID-LOOT: a follower walking to loot skips trading until the excursion ends.
- SAVE-SAFETY: TradeBridge::ClearTransientState now runs on revert (pending orders
  hold session-only handles; a resumed RunTrade with a dead token aborts safe). The
  BUY loop now pays PER-ITEM (move+pay together, token-free GetFormValue) so a save
  landing mid-loop leaves a consistent partial trade, never free items.

## v0.8.46 -- econ: buy potions via the follower's own classifier (#21)

At an alchemist a follower with a potion NEED bought 0 (field: Arcadia). PlanBuy
classified stock catalog-only, but the follower COUNTS/drinks potions with the
runtime classifier (catalog-first + archetype heuristic) -- so a potion the catalog
didn't know was invisible to buying yet counted toward the need. PlanBuy now uses
Logistics::PotionRestores (the same one), so buy matches count. Arrows unaffected.

## v0.8.45 -- econ Phase 3: follower BUYING via vendor-stock enumeration (#21)

Buy the supplies a follower is short on. Native names the NEED (which supply gambit
is below N, by how much); MFO_Trade ENUMERATES the vendor's actual stock (po3
AddAllItemsToArray -- guessing candidates gave stock=0 everywhere) and hands it to
TradeBridge::PlanBuy, which classifies it via the catalog and picks the BEST
affordable, up to the number needed, bounded by the purse (marth's rule). Papyrus
executes: goods chest->follower, gold follower->chest. Gated by bEconomy (off = dry
run that still enumerates+plans, so the new read is proven before any purchase).

## v0.8.44 -- econ Phase 2: follower SELL at merchants (#21)

Bridge proven (Phase 1, crash-free Papyrus read), so wire the SELL transaction.
Native builds the follower's sell list (unworn, un-excluded, VEND-tradeable gear,
highest-value first) and dispatches it; MFO_Trade reads the chest's barter gold and
sells down that list capped at the chest gold (RemoveItem follower->chest, pay the
follower, deduct chest gold), reporting what moved. New MCM toggle bEconomy (default
OFF = dry-run log only; ON = actually trade). BUY (Phase 3) needs vendor-stock
enumeration (candidate-guessing gave stock=0 everywhere) -- next.

## v0.8.43 -- FIX Phase 1 CTD: count purse from GetInventory, not GetGoldAmount (#21)

Breadcrumb [bc]3 + the PDB pinned the v0.8.40/0.8.42 vendor crash to
RE::Actor::GetGoldAmount(bool) (Actor.cpp:445) -- a null-deref reading the
follower purse, on the InventoryChanges the worker tick may be mutating. The
GetInventory snapshot in the same frame is safe, so the probe now sums Gold001
(0x0000000F) straight from it and never calls GetGoldAmount. Probe stays enabled;
[bc] breadcrumbs kept for one verify run.

## v0.8.42 -- DIAGNOSTIC: re-enable econ probe with PDB + breadcrumbs (#21)

Pins the v0.8.40 vendor CTD. CMake now emits MFO.pdb in Release (CI uploads it), and
EconomyProbe logs [bc] 1..6 before each risky step (resolve, sell GetInventory,
purse GetGoldAmount, buy-walk, dispatch). The last [bc] before a crash = the exact
faulting step; the PDB symbolizes the address. Expected to crash once more, on
purpose, to capture that.

## v0.8.41 -- HOTFIX: disable econ probe (Phase 1 CTD)

v0.8.40 re-enabled the econ probe; it CTD'd on the main thread near a real vendor
(Bannered Mare), a null-deref in the probe build path (NOT the Papyrus dispatch --
Phase 0 proved that). Disabled again so testing can continue. Phase 1 returns once
the crash is pinned with symbols (CI PDB fix pending) + per-step breadcrumbs.

## v0.8.40 — econ bridge Phase 1: read-only merchant probe (#21)

The crash gate. Native resolves the vendor (teammate skip, VisitFactions
IsVendor+OffersServices, GetContainer gate) and builds the plan from SAFE reads --
the follower's own inventory (WOULD SELL) and catalog-walked buy candidates ranked
by value (WOULD BUY) -- then dispatches a token'd order to MFO_Trade. The script
does the crash-prone reads in Papyrus (`chest.GetItemCount(Gold001)` + per-candidate
stock, the barter-safe path C.O.I.N. proves) and reports back; native logs the full
`[econprobe] WOULD SELL / WOULD BUY` plan. ZERO transactions. This is the read the
old native probe kept CTD-ing on (disabled since v0.8.31) -- now crash-free.
TradeBridge gains the pull accessors (GetVendorChest/Actor/BuyCandidates/ProbeOnly)
+ ReportProbe; the Phase 0 NativePing self-test is retired.

## v0.8.39 — econ bridge Phase 0: the native↔Papyrus round trip (#21)

First increment of Fable's ECON_PAPYRUS_PLAN. The merchant read/transaction can't
live in C++ (native GetInventory on an unpopulated merchant chest CTDs), so it moves
to Papyrus; native keeps the decision. This build stands up and PROVES the bridge
before any merchant is touched:

- ESP: new `MFO_TradeQuest` (0x80E) carrying `MFO_Trade` (VMAD), start-game-enabled
  + SEQ (audit_esp updated; frozen-id table + SEQ_EXPECTED).
- Papyrus pipeline (NEW): `Source/Scripts/MFO_Trade.psc` + `Source/Stubs/` (mirrors
  MAO/MEO) + `tools/compile.sh` (Proton-wine + Nemesis PapyrusCompiler). release.sh
  recompiles + ships `MFO_Trade.pex` every build.
- Native `TradeBridge.{h,cpp}`: registers MFO_Trade's Papyrus natives (Phase 0:
  `NativePing`), and a self-test that dispatches `RunTrade(1)` once the quest is
  running. `Papyrus::DispatchTradeRun` adds custom-class dispatch. Forms resolves
  `g_tradeQuest`.
- Proof = the log shows `[trade] registered …`, `[trade] self-test: dispatching …`,
  then `[trade] NativePing token=1 -- bridge round-trip OK`. Phases 1–4 (read-only
  probe → sell → buy → harden) build on this.

## v0.8.38 — no looting in player homes (default; MCM toggle)

marth: followers shouldn't rifle your own house. Looting is now suppressed in any
cell whose LOCATION carries vanilla LocTypePlayerHouse (0x01CB85, Skyrim.esm) --
bought houses, Hearthfire builds, and the home mods that set it. New MCM toggle
`bLootInPlayerHomes` (Logistics page), DEFAULT OFF; turn it on to loot there too.
Only LOOTING is gated -- drinking/supply still run. An excursion already underway
is cleared ("player home") the moment you step inside. Gate lives in LootNearby's
early-out + the excursion driver's hard-interrupt block.

## v0.8.37 — stall strikes survive the reassess (kill the unreachable-body churn)

The [lootskip] capture proved the real efficiency killer: a follower burned whole
excursions re-walking to a GEOMETRICALLY UNREACHABLE body (deck 0002CFBF, navdist=148
< off-navmesh gate 300, so the gate passed it; the navmesh path ends ~148u short and
`dist` froze at 975/979 every walk). The 2-strike sticky blocklist should have caught
it, but the idle reassess called `g_stallStrikes.clear()` every ~15s, resetting the
strike to 0 before the 2nd stall could promote it -> re-picked forever.

- Stall strikes now SURVIVE the reassess, so a body that stalls once per excursion
  accumulates to the 2nd strike and goes sticky (5 min, won't re-pick).
- A body the follower actually REACHES has its strike cleared on arrival, so a merely
  transient block (boxed in by an actor/door) never falsely accumulates to sticky.

Known-remaining (measuring next): a reachable-but-empty body ("arrived, nothing to
take", deck 0007F61D) still re-picked after the reassess; and the single global loot
alias serialises the two followers (aliasBusy in [lootskip]) -- a 2nd alias is an ESP
change, tracked separately.

## v0.8.36 — loot skip-reason diagnostic ([lootskip])

marth: "not sure why loot efficiency was so bad" -- Eric grabbed a potion right in
front of him only after several runs. The scan log shows candidates were eligible
but the per-candidate SKIP reasons in the act loop (player-bubble convergence yield,
fail/sticky blocklist, single-alias busy, player-considering, off-navmesh) were
silent. Added a rate-limited `[lootskip]` line: when a tick collects candidates but
loots nothing, it recomputes and logs WHY the CLOSEST eligible body was passed over.
Diagnostic only -- no behaviour change. Prime suspect: the 256u convergence bubble
(a body near YOU is deferred to you) plus the single global loot alias serialising
the two followers.

## v0.8.35 — heal evicts the creature weapon (stop the re-wield loop)

The v0.8.34 heal only *unequipped* the non-playable creature weapon, leaving it in
the follower's pack. The engine re-wielded it as "best weapon" within seconds, so
the 5 s poll churned forever (field: the same Dwarven Sphere Crossbow re-healed
3 min apart). The heal now RemoveItem()s every copy to the player (kStoreInContainer),
so nothing can re-select it.

## v0.8.34 — heal + block wrongly-looted non-playable (creature) weapons

Confirmed via MEO's [wdiag] logging: MFO looted a "Dwarven Sphere Crossbow" (an
automaton's built-in weapon, no humanoid model) off a corpse and equipped it on
both followers -> invisible weapon that still fires (ExtraWorn intact; the MEO
two-hander slot bug was a separate, now-fixed issue).

- Catalog (patcher) now excludes every NON-PLAYABLE weapon, so LootEquipment's
  IsExcluded skip stops looting creature/automaton gear + Bound weapons going
  forward (re-run Synthesis to regenerate; 473 -> 723 excluded).
- HEAL (DLL): a follower found wielding an excluded weapon has it swapped for their
  best carried PLAYABLE weapon (or unequipped if they carry none). Rate-limited 5 s,
  no-op once healed. Reuses Catalog::IsExcluded, so it needs the regenerated catalog.
Both the loot filter and the heal ALSO use a direct runtime non-playable check
(record-header flag bit 2, GetFormFlags), so this works off the DLL alone -- no
catalog regen required. Reload and the crossbows swap out and never return.

## v0.8.32 — fix: followers churning unreachable loot legs forever

Root cause of both followers looping unreachable corpses (v0.8.31, pathSpeed=0,
navdist<<dist, act.loot_equipment re-firing for minutes): the excursion RETARGET
resets the no-progress tracker (progressAt) every tick, and it re-picked the
closest walkable ref every ~2-4 s -- faster than the 7 s stall timer -- so an
unreachable leg NEVER accumulated the stall that sticky-blocklists it (the v0.8.30
fix could never trigger). The follower ping-ponged legs indefinitely.

- Excursion now COMMITS to the current leg: while already walking to a still-valid,
  not-yet-stalled target, it does not retarget. The Walking-phase arrival/stall
  logic finishes the leg first, THEN the scan picks the next. So a stall finally
  accumulates -> 2 strikes -> sticky-unreachable -> excluded -> the loop converges
  and he returns to the player. Arm's-reach grabs and reachable multi-corpse
  looting are unchanged.

Note: does not by itself address the invisible-drawn-weapon report (under separate
investigation); it stops the loot-travel churn that co-occurred with it.

## v0.8.31 — econprobe disabled again: the vendor CTD is NOT a thread race

The v0.8.29 pump ran the econprobe on the MAIN thread and it STILL crashed
(crash-2026-07-31-15-49-45, vendor Ma'dran) with the identical signature -- a
null cast-deref inside chest->GetInventory() on the merchant's chest (RSI=Chest).
Decisive: the fault is native GetInventory on a persistent merchant container
whose InventoryChanges no barter menu has populated -- it faults on ANY thread,
not a race. GetContainer() passes; the fault is deeper.

- Econprobe disabled (kept compiled behind if(false)). The main-thread pump
  (§0.37) stays -- it's still correct + needed for the barter TRANSACTION
  (mutations must run on main), just not sufficient for the READ.
- Real barter needs a SAFE merchant-stock read (Papyrus, as the game's own
  barter menu uses; or force-initialising the chest inventory) -- not native
  GetInventory on an unpopulated merchant chest. Tracked under #21.
No gameplay change; loose-item/retreat probes unaffected.

## v0.8.30 — fix: frozen follower looping on an unreachable loot item

Erik froze ping-ponging between two arrows he could never reach (00020169
navdist=18 vs dist=630, and 0002016A) -- an off-navmesh item gives a short
navmesh path that ends far from the item, so he walks "there", can't close the
last gap, and the idle reassess (which wipes the 25 s block so bodies reachable
AFTER moving get re-tried) kept resurrecting them into an infinite re-attempt
loop. Not related to the v0.8.29 pump; pre-existing loot-travel.

- A 2nd STALL on the same ref now promotes it to a STICKY unreachable set: a
  5-minute cooldown the idle reassess does NOT clear. One stall is still just
  transient (a momentary block); two is a verdict. Logs "[loot] .. STICKY-
  unreachable". Sticky set clears on revert/load. Both the walk-stall and the
  two dispatch-time off-navmesh guards feed it.
Loot now gives up on a genuinely unreachable item and moves on / returns to you.

## v0.8.29 — main-thread pump (MFO::MainThread) + econprobe on it

The foundational fix behind #21. MFO's tick runs on a BSJobs job worker and
AddTask stays on a worker in this runtime, so reading a live merchant's
inventory raced the main thread and CTD'd (v0.8.26-28). New primitive:
MFO::MainThread::Post(fn) runs fn on the MAIN thread, drained from a vfunc hook
on the player's per-frame Update (VTABLE_PlayerCharacter[0] idx 0x0AD, verified
against pinned CommonLibSSE-NG; VR-refused since the index shifts). Reusable —
retreat actuation and future engine work can hop to main through it.

- The economy probe is re-enabled, now Posted to the main thread (follower by
  handle, gambits by-value copy). Still LOG-ONLY — this run VALIDATES that
  pump-side vendor reads (Ulfberth/Warmaidens, the exact CTD case) don't crash,
  before any real barter is built. Watch for [mainthread] first drain ... pump
  is live, then clean [econprobe] lines near a real merchant.
No transactions yet; loose-item/retreat probes unchanged.

## v0.8.28 — hotfix: disable economy probe (off-thread vendor read CTD)

The v0.8.27 teammate skip removed one trigger but not the real bug: the
[econprobe] read a LIVE vendor's inventory (chest->GetInventory /
vendor->GetGoldAmount) from the logistics JOB WORKER, racing the main thread
that manages the merchant. A form cast returns null mid-race and is dereferenced
-> CTD on REAL vendors too (Ulfberth/Warmaidens, crash-2026-07-31-13-12-39).
Corpse loot is safe on the worker (static inventory); a live merchant is not.

- EconomyProbe is DISABLED (kept compiled behind if(false), so it can't bitrot).
  #21's real barter/buy system must read vendor inventory on the MAIN thread --
  and SKSE AddTask does not reach main in this runtime, so it needs a genuine
  main-thread mechanism, not AddTask.
- Loose-item [acquire] and retreat [retreat] probes are UNAFFECTED (they touch
  static world refs / packages, never a live actor's inventory off-thread) and
  keep instrumenting.

## v0.8.27 — hotfix: economy probe CTD on a follower-as-vendor

The [econprobe] treated any nearby actor whose faction passes IsVendor() &&
OffersServices() as a merchant. A fellow FOLLOWER (Auri) carries a stray vendor
faction but a malformed merchant container; reading it null-derefs a form cast
inside GetInventory and crashes to desktop (EXCEPTION_ACCESS_VIOLATION at
MFO.dll, on the logistics job worker). Reproducible.

- Vendor candidates now skip teammates (a follower is never a merchant; teammates
  trade through the player, not each other) — kills the exact trigger.
- The merchant-chest read is gated on chest->GetContainer() (a real container
  REFR) before walking it — defense-in-depth so any other stray-vendor actor
  can't recur the same fault.
Instrument-only still; no transactions. Loose-item and retreat probes unchanged.

## v0.8.26 — three engine probes (loose-item, retreat, economy) — instrument-only

Log-only builds to reveal three mechanisms in natural play (no deliberate test):
- [acquire] LOOSE-ITEM: an archer's spent arrows / dropped gold now route through
  the proven travel walk, then a VM-dispatched ObjectReference.Activate picks them
  up (engine does it — no PickUpObject on our thread). Logs dispatch + a next-tick
  ref-gone/inventory-delta readback.
- [retreat] RETREAT: at low confidence + in combat + >400u from you, a new alias
  Travel package (kIgnoreCombat, static-60 + eviction) tries to pull the follower
  back to you. Logs whether the travel package holds DURING combat vs the combat
  controller keeping locomotion; a [retreat-b] rider logs the vanilla isFleeing state.
- [econprobe] ECONOMY: near a merchant, logs what MFO WOULD sell (unworn gear +
  jewellery the vendor buys) and WOULD buy (logistics quotas), plus the vendor's
  gold. Zero transactions — validates detection/filter before any gold moves.
No behaviour change beyond the loose-item pickup; probes come out once read.

## v0.8.25 — new gambit vocabulary + loot depth (big-patch batch 1)

New COMBAT conditions: Foe is a spellcaster / is ranged / is weaker than me / is
blocking / is fleeing (all read the foe's live state — e.g. "Foe is fleeing ->
Wait" so he stops chasing runners; "Foe is a spellcaster -> Cast at foe" to shut
down mages). New LOGISTICS: Loot soul gems, Loot lockpicks, and a "Carry weight %
above N" condition (guard rule: above 90% -> Wait, so he doesn't loot himself
immobile). Ammo restock now takes the HIGHER-QUALITY arrows/bolts first to fill a
quota. And the jewellery slot heuristic now supplements the catalog instead of
going dead once a catalog loads (catches mod rings added after the last patcher
run). Soul gems are catalogued (quest gems like Azura's Star excluded).

## v0.8.24 — combat sense 1: confidence-scaled chase range (dev)

Erik no longer charges 20 Falmer solo to reach the weakest one. Confidence now
feeds combat (the second consumer this system was always meant to have): a
follower only auto-picks a foe within a confidence-scaled CHASE RADIUS of
himself. Hurt or mobbed -> it shrinks, he fights only what's on top of him and
holds near you; healthy and safe -> it widens, he ranges. The "attack the
weakest foe" order can't march him across a pack anymore. Floor stays above
melee so he always defends against an adjacent foe; your own explicit
within/beyond-range gambits bypass it. Tunable via fChaseMin/fChaseMax.

(First of the combat-sense stack; foe-count-into-confidence and a real retreat
follow.)

## v0.8.23 — gem transfer only replaces same-role gear

Fix: a follower with a fire enchant on his MELEE weapon lost it to a looted BOW.
The gem-transfer captured the equipped weapon as the "replaced" item for ANY
weapon pickup, so a new ranged weapon stole the melee's gems even though it
replaces nothing. Now gems move only between items of the same role — melee to
melee, bow to bow, crossbow to crossbow (armour was already slot-matched). A new
bow no longer touches the sword's enchant.

## v0.8.22 — ranged looting tells bows from crossbows

The equip-ranged loot pickup no longer lumps bows and crossbows together (they
feed different ammo — a crossbow-user handed a bow is stuck with no bolts). The
follower now loots only the kind it can actually use: whichever ranged weapon it
already carries (upgrading the better of the two), else the kind matching the
ammo it holds (arrows -> bow, bolts -> crossbow), else a bow by default.

## v0.8.21 — carry your gems onto looted gear (MEO API) + loot bows for archers

- **Gem transfer on gear swap (#17).** When a follower upgrades to looted gear,
  their socketed enchant gems come with them — via MEO's new inter-plugin API
  (`IMEO::MoveGems`). Captured at the swap and fired once the new piece is worn
  (so MEO can mint its instance id); gems that don't fit return to the shared
  pouch with their XP intact. Fully optional — no-ops cleanly if MEO isn't in the
  load order. Also exposes a "with my gems" preview (`PreviewWithGems`) for the
  board to show compared stats with the current gems simulated.
- **Ranged-weapon looting (marth).** A follower whose gambits include "equip
  ranged" now loots a bow/crossbow off corpses even when they aren't already
  wielding a weapon or their melee class isn't ranged — so an archer actually
  gets a bow to use. Covers vanilla and modded ranged weapons.

## v0.8.20 — loot jewellery + a walk/jog/run gait toggle

Two features built in parallel:

- **Loot jewellery (#11).** A new "Loot jewellery" logistics gambit. Jewellery is
  identified from the catalog (`mfo_items.json`), falling back to the amulet/ring
  slot with no armour rating. It rides the same valuables dibs as gold (you get
  first pick), and never touches catalogued never-loot items.
- **Walk/jog/run gait (#16).** A "Walk-to-loot gait" MCM option on the Behaviour
  Layer page. It sets the walk-to-loot excursion's gait by writing the travel
  package's preferred-speed byte (the mechanism ENGINE_NOTES §0.35 measured) —
  no hook, re-applied from config each session. Default Run, matching the shipped
  package, so nothing changes unless you pick Walk or Jog. Normal following is
  unaffected (that's the follower framework's own package, which MFO never edits).

## v0.8.19 — arrows, solved: the catalog fixes them too

The arrow probe finally caught it: a corpse the follower was standing on held
`Iron Arrow x11, Steel Arrow x2, Ancient Nord Arrow x3` — and every one reported
`IsBolt()==true`. So it was never adjacent-cell scanning; the engine's own
`IsBolt()` mislabels vanilla arrows as bolts here, and the follower's "loot
arrows" gambit (which wants non-bolts) rejected all of them. The `bolts=1` we
kept seeing was him picking these arrows up *as bolts*.

The catalog already had them right — arrows are `arrow`. So MFO now classifies
ammo through the catalog (arrow vs bolt from the real record), falling back to
`IsBolt()` only for uncatalogued ammo. He'll finally strip a body's arrows.

Needs the catalog present (run MFO.Synthesis); with v0.8.18's potion fix in the
same build, one relaunch should give you both drinking AND arrow looting.

## v0.8.18 — the item catalog: read the load order, stop guessing

The follower kept refusing to drink health potions he was carrying: the runtime
classifier keys off MGEF archetypes, and Requiem builds its restore potions
differently, so they read as "not a potion." The fix is architectural, borrowed
from MAO: a **Synthesis patcher** (`installer/MFO.Synthesis`) reads the ACTUAL
records of your whole load order and writes `Data/SKSE/Plugins/MFO/mfo_items.json`
— which potions restore health/stamina/magicka (by effect flags, not archetype,
so Requiem/CACO work), arrows vs bolts, jewellery, and a "never loot" list of
quest items, artifacts/unique enchantments, and scripted items.

This build is the DLL half: MFO now loads that catalog at startup and trusts it —
`PotionRestores` becomes a catalog lookup (falling back to the old heuristic when
no catalog is present, so the mod still works standalone), and the follower skips
catalogued "never loot" gear. Run the MFO.Synthesis patcher (added in Synthesis
from this repo) after installing MFO and after any load-order change.

(Arrows are unaffected — they were never a classification problem; the catalog
confirms they're seen correctly, so that fix is the separate multi-cell scan.)

## v0.8.17 — probes: why potions and arrows read as "not there"

Two confirmed detection misses to pin down. He carries 5 health potions but the
log shows `potH=0` and he won't drink; and bodies that visibly hold arrows are
called empty by the loot scan. Both are classification/read questions that depend
on the live inventory (this is a Requiem list, which reworks potions), so this
build adds two temporary probes rather than a blind fix:

- `[potprobe]` — when a wanted drink finds nothing, dumps every alchemy item he
  carries with its raw MGEF archetype, primary actor value, food/poison flags,
  and what our classifier decides. This reveals the exact archetype Requiem's
  restore potions use so `PotionRestores` can be widened to match — precisely,
  without also swallowing fortify/regen/poison.
- `[arrowprobe]` — when an arrow scan calls a lootable body empty, if that body
  actually holds ammo it logs it (name + isBolt + count). Tells us whether
  `HasLoot(arrows)` is wrong on a body that has them, or the arrow bodies are
  simply never in the scanned set.

Probes only; no behaviour change. Removed once both causes are pinned.

## v0.8.16 — supply-state conditions in the combat table (#10)

The combat gambit editor can now gate on what the follower is *carrying*, not
just health bars. Five conditions that previously existed only in the logistics
table are now offered in the combat table too: **Health / Stamina / Magicka
potions below**, and **Arrows below** / **Bolts below**. So you can finally
author things like "Arrows below 5 → Equip melee weapon" (the archer who draws
his sword when the quiver runs low) or "Health potions below 2 → Cast heal on
self" (conserve the last potions with magic). The engine already evaluated these
the same in either table — this exposes them in the editor. The drink-potion
actions were already available in the combat table; this completes the set.

Includes everything in v0.8.15 (full-body loot on arrival + idle reassess).

## v0.8.15 — strip the whole body, and reassess skipped ones when idle

The arrow probe pinned it: he'd walk to a corpse for its GOLD, take only the
gold, flag the corpse "done" (blocklisted ~25s), and walk back to you — leaving
its Iron Arrows behind in a body now out of arm's reach AND on the skip-list, so
the arrow gambit could never return for them (the 340u/382u arrow bodies in the
deck test). The trip was single-category.

Now on arrival he **strips the whole body**: everything his gambits currently
want — gold, arrows, potions, gear — in the one visit he's already standing
there for, respecting each gambit's condition (arrows only if he's short, etc.).
Only then is the corpse genuinely done.

And, per your note, a fairness backstop: when a follower finds nothing to do for
a few idle seconds, he **wipes the travel skip-list and reassesses every nearby
body fresh** (bounded to once per ~15 s so a truly unreachable body can't spin
him). A body that was skipped because he couldn't path to it from where he stood,
or one mistakenly shelved, gets another look once he's moved.

## v0.8.14 — arrow probe: dump what the scan actually sees on a body

v0.8.13 proved the arrow scan runs and finds every nearby corpse "empty" — even
one that visibly holds "Iron Arrow (9)" and that he already looted the gold from.
The `IsBolt()` classification is verified correct against the CommonLibSSE-NG
source, so the miss is in the runtime inventory read, not the logic. This build
adds a temporary `[arrowprobe]` line: during an arrow scan, for every corpse
within 300u it logs the body's id, distance, dead/container flags, item count,
and EVERY ammo item with its `isBolt` flag + count. That distinguishes the three
possibilities in one look — the body isn't being scanned (cell/range), the
inventory read comes back without the arrows, or the arrows carry an unexpected
flag. Probe only; no behaviour change. Removed once the cause is pinned.

## v0.8.13 — see which loot category he's actually hunting

Chasing "he has zero arrows and ignores the arrows on bodies, but loots potions
and gold just fine." Everything in the arrow path checks out on inspection, so
this build makes the loot diagnostic tell the truth: the `[loot]` line now names
the category it scanned (`cat=arrows`, `cat=gold`, …) and logs once **per
category** instead of once per follower — before, only the first category
scanned in each 10-second window ever reached the log, which is exactly why the
arrow scan's own counts were invisible. One deck cycle now says whether the
arrow scan finds nothing (detection / bodies genuinely carry no arrows) or finds
them but the walk/pickup fails.

Also: the attack log prints the chosen foe's HP% so we can confirm the "fight
the weakest foe" gambit is picking the lowest-HP target (it fires correctly —
the "already on that target" lines just mean no visible switch was needed).
Router polish: the no-progress "unreachable" giveup relaxes 4s→7s to stop
transient stalls being mistaken for dead ends, and the per-body WALK diagnostic
is rate-limited so it no longer floods the tick.

## v0.8.12 — the freeze fixed at the source: skip bodies that are off the navmesh

The research settled why he'd freeze staring at a body: it was physics-settled
OFF the navmesh (clipped into geometry, on furniture, a disconnected ledge), so
the game's pathfinder had no ground triangle to aim at and never even started
walking. No amount of package tuning fixes that — the destination itself is
unwalkable.

Now MFO checks the game's own navmesh data *before* he sets out: if there's no
navmesh near a body, it's skipped on the spot (a quick data lookup) instead of
committing him to a walk he can't complete. So he only heads for bodies he can
actually reach. Tunable on the Behaviour Layer page ("Off-navmesh skip"); the
diagnostic now also logs the engine's own path-speed, so if any freeze remains
we can see instantly whether it's a path that never built.

## v0.8.11 — audit hardening (crash-safety, the freeze softened, cleanups)

A multi-agent audit of the whole loot system produced these fixes:
- **Crash-safety:** on save-revert/load the background worker could write to state
  the main thread was clearing at the same moment (undefined behavior). The worker
  is now stopped and drained before any of that happens.
- **The "stares at a body across a wall" freeze is softened:** if he can't reach a
  target, he now gives it up quickly instead of committing to it, and only ever
  heads for a body that actually holds what he wants — so far fewer bad trips. (A
  proper "don't even pick unreachable bodies" pass is next — see below.)
- Fixed a regression where he'd abandon a corpse you were browsing via QuickLoot.
- He no longer drops a *near* body in favor of a far one when many are around.
- Config/MCM cleanups (slider range, a stray default, tooling coverage).

Next: the routing research found there's no native "walk here" call — every mod
uses the package approach MFO already does; the freeze is bodies physics-settled
OFF the navmesh, which no package can path to. The fix is to detect off-navmesh
bodies and skip them before he sets out (using the game's navmesh data), landing
in a follow-up.

## v0.8.10 — only walk to a body that actually has what he wants

A follower no longer walks over to a corpse or barrel that doesn't hold the thing
his gambit is looting for. Before, he'd trek to every nearby body, arrive, find no
arrows (or whatever he was after), and move on — wasting the trip and, when the
next candidate was unreachable, stalling. Now the check happens before he sets
out: bodies without the wanted category are skipped outright, so he only makes
trips that pay off. This also sharply cuts the unreachable-body problem, since a
far body with nothing he wants is never a target in the first place.

## v0.8.9 — walk-to-loot works; stop over-committing to unreachable bodies

v0.8.8 landed the real fix — the follower now genuinely walks to and loots
reachable bodies. This tunes what was left: he'd keep trying to reach bodies with
no path to them (across a gap, another level) for ~15s each and cycle to the
next, so a loot run dragged to its 60s cap and he wouldn't come back to you. Now
if he isn't actually moving toward a body (no path), he gives up in a few seconds
and moves on — so the run ends and he returns to you promptly. (Distances he'll
walk are still the full confidence leash; this only drops ones he physically
can't reach.)

## v0.8.8 — walk-to-loot: the actual root cause fixed

The diagnostic from v0.8.6/0.8.7 finally caught it: the follower was never
receiving MFO's travel package at all — he stayed on his normal follow package
even though MFO's priority read 60. The reason: the engine decides which quest
"owns" a follower at the moment his alias is filled, and MFO was raising its
priority to 60 *after* that, which the engine ignores for ownership. So he never
walked to loot; he only ever grabbed what he ended a fight next to.

Fix: MFO now claims the follower at the correct priority from the start (the same
way the combat-casting system — which works — always has), and releases him by
handing the slot back rather than lowering a number that doesn't un-claim him.
This is the fix the whole walk-to-loot saga was circling; the built-in diagnostic
will confirm it on the next run (the follower should finally close the distance to
bodies).

## v0.8.7 — combat no longer interrupted by loot runs (+ carries the v0.8.6 diagnostic)

Fixed a real regression from batching: a loot run could last up to 60s and ran
**right through a fight** — the follower stayed committed to looting at high
priority instead of fighting, which read as "less aggressive in combat." Now the
instant a follower is in combat, any loot run he's on ends immediately and he
fights. (Includes the v0.8.6 walk diagnostic and the leash-based walk range, so a
single relaunch gets everything.)

## v0.8.6 — walk-to-loot diagnostic + wider walk range

Walk-to-loot still isn't working — the follower doesn't head for bodies a short
walk away, only grabs what he ends a fight next to. Everything checkable is
correct (the travel package matches a vanilla one that works, the wiring, the
priority), so this build adds a targeted log line to catch the one thing left:
whether he's actually running MFO's travel package or still just following. That
tells us exactly what to fix next instead of guessing.

Also: walk range is now the **confidence leash** (was a fixed 768u / one room),
so bodies anywhere in his leash are fair game — the old cap was hiding most of
them.

## v0.8.5 — batched loot runs (no more return-trip per corpse)

A follower now loots in a **batch**: he stays out and visits each valid corpse in
one trip — closest first — instead of turning back toward you after every single
pickup. He returns when the loot is exhausted, when you walk away (past his
confidence leash), after a safety time cap, or when combat starts.

- **Waits for your dibs mid-run.** If nearby loot is still under your first-dibs
  timer, he holds in place briefly (re-checking) rather than abandoning it — so a
  corpse you were about to pass on still gets picked up once you clearly move on.
  Tunable: *Batch: wait for your dibs* (Behaviour Layer, default 4s; 0 = never
  wait).
- **Can't run away.** *Batch: max loot-run length* (default 60s) caps any single
  run, and the confidence leash still bounds how far he'll roam from you.
- **Respects your gambits.** A "Wait" rule that starts matching mid-run stops the
  batch immediately, and opening a container or crouching pauses it (he doesn't
  loot out from under your menu or blow your stealth) without ending the run.
- No carry-weight cap — MFO only ever takes the item types your gambits name, so
  there's nothing to hoover; carry weight stays your load order's business.

## v0.8.4 — walk-to-loot release fixed for real: hand the follower back by priority

v0.8.3's `ResetQuest` clear was disproven on the deck exactly like v0.8.2's
`ForceRefTo(None)` before it — the readback fired again (`CLEAR STILL FAILED`),
the follower stayed latched and wouldn't follow or come on cell change. Two
failed clears settle it: **a force-filled alias ref is sticky and can't be
cleared** from native code with the natives available. A first attempt to work
around that with a package condition was caught in review before shipping — it
would have *rooted* the follower (the engine keeps him claimed with nothing to
do), so it was scrapped.

### The real fix — release by quest priority
The follower is handed back by making MFO's loot quest **outrank** the follower
framework while he walks to loot (so MFO drives him) and **drop below** it to
release (so the framework takes him back and he follows). The alias staying
filled no longer matters — whoever outranks wins. This has no "stuck" state: he's
always driven by *someone*, and if anything about the hand-off ever misbehaves it
fails toward "doesn't bother looting," never toward "frozen." A save stranded by
an older build heals itself on load.

### Edge cases closed
- Turning the loot/logistics toggle **off mid-walk** now releases him immediately
  instead of stranding him.
- A follower **dismissed mid-walk** is properly let go (otherwise he'd keep
  wandering off to loot, even across reloads).

### Also fixed — the corpse-shuffle churn
A follower who arrived at a corpse and found nothing he wanted used to be re-sent
to the same nearby corpses every few seconds, forever. Arriving at a source
(looted or not) now puts it on a short cooldown, so he moves on.

## v0.8.3 — walk-to-loot actually works: reliable clear + real Run gait

The v0.8.2 walk-to-loot fixes were disproven by the deck in one run (the
readback discipline earned its keep). Two blind theories were wrong; both are
now settled against evidence.

### The follower stopped going unresponsive — the alias clear is fixed for real
v0.8.2 cleared the loot alias with `ForceRefTo(None)`. The guard readback fired:
`NATIVE CLEAR DID NOT TAKE` — that native (id 25052) KEEPS the current ref when
passed null, so the alias stayed latched and the follower stayed stuck. v0.8.3
clears via **`ResetQuest`** (id 25014), which empties every alias fill natively;
the bare start-game-enabled loot quest re-inits empty and running for the next
fill. A second readback confirms the quest is still running after the reset.

### The follower runs to loot now instead of a slow walk
The travel package's `preferredSpeed = Run` byte was **inert** because the
"Preferred Speed" general flag (`0x2000`) wasn't set — it had been mislabelled
"AlwaysSneak" and cleared. Proven by scanning all 5,961 Skyrim.esm packages
(speed only varies when `0x2000` is set). v0.8.3 sets the flag, so followers
actually **Run** to loot and rejoin. `0x2000` is not the ignore-combat bit, so
combat still interrupts looting.

### Recovery
A follower latched by a v0.8.1/v0.8.2 build frees itself on the next load
(`ReleaseAll` now runs the working `ResetQuest` clear).

## v0.8.2 — loot priority redesign (Claim-and-Release) + walk-to-loot fixed

Two big loot changes: the "first dibs" system is redesigned into **Claim-and-
Release**, and the v0.8.1 walk-to-loot strand is fixed.

### Claim-and-Release — how a follower decides it may take your loot
The old flat first-dibs timer measured the wrong thing (it counted from when the
FOLLOWER saw a corpse, so a distant player lost the race). Now every source is
under an implicit **player claim**, released only by evidence about YOU:
- **Tiers**: consumables (arrows/potions) are free; ordinary gear waits a short
  grace; **valuables (gold) release only by rejection, fair-chance, or
  abandonment** — no timer a distant player can lose to.
- **Rejection**: you looted the source and moved to another / walked away / went
  quiet after your last take.
- **Fair chance**: you were near AND facing a source (3× while you're viewing it)
  and left it; or you never came near it at all (abandonment cleanup).
- **Convergence yield**: a follower never walks to loot right next to you — you
  win the race for the corpse you're heading to.
- **QuickLoot-aware**: detects QuickLoot in the load order; your crosshair on a
  corpse (its HUD up) counts as considering it — the follower won't take from a
  source you're viewing, and yields to it. Falls back to the vanilla menu.
- Tuned on a new, grouped **Loot Priority** MCM page.

### Walk-to-loot fixed (the v0.8.1 strand)
A follower went **unresponsive** — a priority-60 loop toward loot it could never
reach and never release (root cause in ENGINE_NOTES §0.34):
- **Native alias release** (`ForceRefTo(None)`) — the old Papyrus-VM `Clear`
  failed every time (MFO's aliases have no script) and left the follower latched.
  Also **self-heals a latched v0.8.1 save on load**.
- **Walkable radius** (`fTravelRadius`, ~one room) with a distance-scaled
  deadline; farther loot is left. **Closest loot first**; a **travel-failed skip**
  stops the churn.
- Followers now **run** (not walk) to loot. Off-switch: **Walk to loot** in the
  Behaviour Layer MCM.

## v0.8.1 — board font parity, elemental weakness gambits

- **The board bakes real typefaces** (MEO's, at backbuffer scale) instead of
  scaling ImGui's default bitmap font — the header uses the display face, the
  body the text face. This was the last "less polished than MEO" tell. Falls
  back to the scaled default if the fonts are missing.
- **`Foe: weak to fire / frost / shock`** — foe-selector conditions that pick
  the nearest enemy whose resistance to that element is negative (a race trait
  or active weakness), read from the actor's own resist value. Pair with a
  matching Cast action for the FFXII "exploit the weakness" play.
- Docs: README brought current to the shipped feature set (it was stuck at
  v0.3.0), and its stale figures corrected (real slot counts per rank, the
  Field Orders board name, first-dibs timing, removed the cut spell-teaching).

## v0.8.0 — logistics comes alive: followers loot, walk to it, and know their limits

The arc from v0.6.0 (the cast pipeline) through the v0.7.x field builds and into
Option A. The headline: the logistics table is no longer inert — followers
restock, loot, and equip on their own, they *walk* to loot instead of teleport-
grabbing it, and how far they'll range is governed by a new core tenet.

### The confidence leash — a core tenet (invisible strings)
How far a follower operates *from the player* is never a fixed number; it is a
live readout of how confident they are to survive alone (`native/Confidence.h`:
`Of()` → `LeashRadius()`, from vitality, dampened in a fight). Bold in an easy
zone (leash grows, they push ahead and range out to loot), cautious in a hard
one (leash shrinks, they fall back to the player). The player never sees a
number — they feel it. One primitive; the loot leash today, combat target-
distance next. See DESIGN "Core principles".

### Option A — engine-pathed loot acquisition
Followers now WALK to loot via the vanilla Travel package (`MFO_LootQuest` +
`MFO_TravelPackage`, authored from Skyrim.esm's own shape — ENGINE_NOTES §0.33),
transfer on arrival, and release cleanly (arrival / combat / timeout / vanished
target / open container menu / sneak / a global stale-expiry / unconditional
release on every load — the #55 alias latch self-heals). On by default; one MCM
toggle off. Off-AE falls back to arm's-reach transfer.

### Looting, made real
- **Dumb consumables**: loot arrows, bolts (own gambit), and potions (any, plus
  per-resource loot health/stamina/magicka). Arrows/potions skip first-dibs.
- **Loot gold**, and **skill-based "loot better equipment"** — weapon upgrades
  judged in the follower's dominant weapon-skill class (1H/2H/Archery); armor by
  rating. Casters don't hoover up random weapons.
- **Locked containers are Lockpicking-skill-gated** (Novice→Expert; Master and
  key-required never open). Owned loot stays a crime.
- **Confidence leash + "don't loot while you're sneaking"** courtesy.
- Loot reach is a tunable `fLootRadius` (~4–5 rooms); leash bounds and walk-to-
  loot live on a new **Behaviour Layer** MCM page.

### The board — "Follower Overhaul / Field Orders"
Retitled, trimmed to the two player-facing tabs (Followers, Gambits), restyled
on MEO, and given a full-width read-only gambit summary so a whole rule is
legible on the Steam Deck. Per-rule value steppers for pad control.

### Fixes
- **MCM finally works**: the missing compiled `MFO_MCM.pex` (the config's
  binding script) now ships, the settings store seeds every control (no more
  −1), and controls bind by `id` (ENGINE_NOTES §0.31).
- Removed the `MFO_ProbeSelect` diagnostic switchboard (no longer needed).

## v0.6.0 — followers cast, with animations, at targets you choose

**The headline: MFO does not cast. It arranges the conditions and the
follower's own AI casts** — animated, magicka-arbitrated, correctly aimed,
because it is the vanilla path. Confirmed in the field: with a spell MFO put in
his hand, Cosnach cast it himself, repeatedly, with the normal casting
animation and real magicka cost.

Three cast *verbs* were refuted getting here — `CastSpellImmediate` (all four
casting sources), `Projectile::LaunchSpell` (no projectile on a self-heal), and
`DoCombatSpellApply` (the Papyrus twin of the first). The verb was never the
missing piece. `ActorMagicCaster` is driven by the animation graph, and the
graph is driven by the follower's combat AI, so the real question was what
*state* an NPC needs before its AI casts: a spell in hand, and a target.

### New — the attack verb

`act.attack`, with foe selectors that also choose the target, the way FFXII
gambits do:

```
Foe: lowest HP   ->  Attack
Self HP < 60%    ->  Cast <spell>
Always           ->  Wait
```

Candidates come from the follower's own combat group, not a world sweep — the
engine already knows who is in the fight, and a swept list could name someone
they are not engaged with.

**Papyrus cannot express commanded targeting at all.** There is no
combat-target setter in `Actor.psc`, SKSE, po3 or PapyrusUtil — only
`StartCombat`/`StopCombat` and a *getter*. A survey of ten installed modlists
found zero Papyrus attack commands. So MFO hooks `Character::UpdateCombat` and
writes the latched target after the engine's own re-pick, the technique the
open-source SmartTargetingNPC uses. This also settles a question two field
sessions failed to answer: **targets are not sticky** — the engine re-picks
continuously, which is why the hook re-asserts rather than writing once.

Off by default (`bCommandTarget`), because it installs a vfunc hook. VR is
refused outright: the vtable index is verified for SE/AE only.

### New — the equip policy

A gambit spell goes in the follower's **off hand**, which costs a one-handed
fighter nothing. A displaced shield returns when they take a hit, when combat
ends, or on dismissal — deferred, never abandoned. A two-hander must be stowed,
so that swap is debounced.

### New — cast rate limiting

`fCastCooldown` (4s). MFO cannot tell a combat AI to cast less often, but it
decides what is in the follower's hand and they can only cast what they hold.
A cast takes the spell back; the cooldown decides when it returns. Applies to
the follower's own casts as well as MFO's.

`fMagickaReserve` exists but defaults to **0**, deliberately: a follower
healing to stay alive is exactly who a floor gets killed.

### Also

- The evaluator's cadence is its own constant, not the diagnostics pump's — a
  HUD refresh rate was silently setting how fast gambits fire.
- Suppression is positional: a higher-priority rule always preempts.
- The combat table runs only in combat.
- HP% is computed over true maximum, including fortify effects, so heals no
  longer fire late on buffed followers.
- Rapport no longer loses a follower's kill when the fight ends before the
  death event is processed.
- The co-save round-trip is proven in the field: a save carrying rapport
  reloaded intact.

## v0.5.1 — first field session. M1 closed, one hypothesis dead.

### M1 is closed

A save carrying Cosnach at **rapport 5 reloaded with the record intact** —
nothing dropped, no collisions, rapport preserved. The co-save is the
"mod ate my save" subsystem; it had been reviewed four times and never once
executed end to end. It is now proven (ENGINE_NOTES §0.11).

### The animation hypothesis is refuted

**All four casting sources — kLeftHand, kRightHand, kOther, kInstant — cast
with no animation.** `CastSpellImmediate` is a silent effect application
regardless of which `MagicCaster` issues it; the casting source is not the
variable. `iCastSource` stays configurable but defaults back to `3`/kInstant,
which at least names what happens.

A visible cast still needs `LaunchSpell`, Papyrus VM dispatch, or a separate
animation event. **This is now the biggest open problem in the mod** — the core
loop's most visible action has no visible action (§0.10).

### The engine does not gate casts on magicka

Casting works **unlimited times at zero magicka**. So `CastSpellImmediate`
deducts while a pool exists, then casts free forever — which makes MFO's own
`CalculateMagickaCost` pre-check **the only gate that exists**, not
belt-and-braces. Delete it and every follower is an infinite spell battery
(§0.9).

### Rapport was losing followers' kills

Cosnach fought and killed a fox ~2792u away and earned nothing.

The shared-kill test ran from a **queued** death task and asked `IsInCombat()`
— but killing the last enemy *ends combat*, so a follower who fought the whole
battle reads `false` at the only instant the test gets to look. The radius
fallback then measured to the **player**, and the follower who did the work is
the one most likely to be far from them. Both checks failed.

Combat participation is now **sampled on the sweep** and tested as "was
fighting within `fSharedCombatGrace` (15s)", with proximity to the **victim**
as a third clause. The zero-credit case now logs why, per follower (#51).

Review caught that the first fix left the same signature reachable: a
held-but-unresolvable handle was skipped by both the award loop and the new
diagnostic, though neither needs the actor — the kill test is a FormID compare
and `Award` takes a FormID. Both are index-aligned now, and the unresolvable
case reports itself instead of printing an empty block under "0 credited".

### The HUD contradicted itself

It read `0 rap` directly above a follower showing `5`. Both correct — session
versus lifetime — but together they say the mod lost your save. Now labelled
`session` and `total` (#52).

### Also

`StartCombat` **did not take**: returned OK, then `NEVER ENTERED COMBAT`. The
earlier result that looked like success was the confounded single-target case,
so §4.7 standing orders rest on nothing measured (§0.12). Seeds are enabled in
the shipped INI.

## v0.5.0 — the evaluator. Gambits execute.

**First playable.** A follower with a rule list now acts on it: round-robin one
follower per tick, top-down first-match, one action per tick — the FFXII
contract. Conditions are self HP/MP/SP % and player HP % plus `always`; actions
are cast (self/target) and wait.

Set `bSeedEvaluatorRules = 1` to seed `Self HP < 40% -> Cast Healing` and
`Always -> Wait` onto every follower; the rule board arrives at M7.

**The evaluator only runs in combat.** A wounded follower standing in town is
supposed to do nothing — the combat and logistics tables never interleave
(§4.8). Testing out of combat reads as "broken" when it is behaving.

### Deliberately not in this slice

Jitter, urgency tiers, distance LOD, standing orders, drink/equip, and the
logistics table. Each is designed and each is its own build. Standing orders in
particular wait on §4.7's retention question, which is still confounded — no
target latch gets built on an unproven assumption.

### What the reviews caught

Two Fable passes. The first found two blockers that would have made the whole
milestone test nothing:

- **The seed was never called.** Defined, wired to a config key, documented in
  the test guide — and no call site. With no board until M7 that seam is the
  only way a follower ever gets rules, so every follower would have returned on
  an empty table forever. M5 would have shipped, run, logged nothing, and
  looked like a design failure.
- **The "133 ms" tick ran at 500 ms.** It rode the diagnostics pump, whose
  interval existed to pace a HUD redraw, so the self-gate was dead code — the
  caller never arrived faster than it. When that constant moved 2000 -> 500 ms
  for the Field Kit, it silently quadrupled how fast gambits fire. A display
  constant must never set behaviour (#46).

Also fixed: suppression was **absolute**, so a just-fired low-priority rule
deafened a follower to a higher one for the full window — the priority
inversion #26 exists to forbid. It is positional now; a higher rule always
preempts. HP% used `GetPermanentActorValue`, which omits the temporary modifier
where fortify-health gear lives, so heals came late on any buffed follower
(#47) — the Field Kit's bars now share the one formula, because a HUD that
disagreed with the evaluator would lie exactly when consulted. Repeating
failures logged every tick with a synchronous flush (#48). A fast revert->load
could leave two pump threads running (#49).

The verification pass then caught a bug the **first round's own fix**
introduced: the new identity-keyed cursor did not advance past a held null
handle, so one unresolvable follower pinned the entire rotation for up to
~1.6 s — in combat, the only time it matters (#50).

### Engine findings

- **`CastSpellImmediate` DOES deduct magicka** (§0.9). This refutes the
  standing assumption that it is a free scripted cast. §5.3's competence gate
  is load-bearing rather than decorative, and MFO must **not** hand-write a
  deduction — the engine produces that state (#16).
- **`kInstant` is by name the no-animation caster** (§0.10), which likely
  explains the missing cast animation. The probe now fires one variant per
  casting source, and `iCastSource` selects the winner **without a rebuild**.
  This may make `LaunchSpell`/VM dispatch unnecessary.

Folded in from the held batch: level-relative boss detection, `PickFoe`
candidate counting.

## v0.4.1 — review fixes. **Save on this one, not v0.4.0.**

v0.4.0 shipped without a Fable review — a process failure, since the same
build changed the save schema. The review that should have run first came back
with the schema **verified clean** (read/write symmetry, the v1 compatibility
reader, version handling and hostile-input bounds, checked against the actual
shipped v0.1.0–v0.3.0 writers) but found four real defects around it. Two of
them cost you data during ordinary play.

**A follower's miss-streak survived across saves.** The hysteresis that stops
a transiently-unresolvable follower being dropped is keyed by FormID — and the
same NPC has the same FormID in every save, so a streak from one save applied
to the next. From the second save load onward, that re-opened the exact
"a kill in the drop window credits nobody" bug the hysteresis exists to fix.

**A cloned or spawned teammate's first kill created a doomed record.** The
award path used the unguarded record accessor, so an actor with a runtime
FormID — routine in a big load order, and *not* covered by the summon check —
got a record that the save layer then had to throw away every single save.

**The downgrade warning is now on screen**, not only in the log. If a save was
written by a newer MFO than the DLL reading it, saving over it destroys that
data — and nobody reads a log until after they have lost something.

Also: a write failure now says plainly that the save's MFO data is truncated
and to re-save, rather than looking normal; a follower whose handle briefly
fails to resolve now gets the hysteresis hold instead of vanishing silently;
truncation at the rule and override caps logs instead of dropping quietly; and
`iBossLevelDelta` is floored at 1, since 0 would have made every equal-level
kill a boss.

Everything in v0.4.0 below still applies.

## v0.4.0 — scope cut, co-save v2, and the probe harness

**Read this one before installing** — it changes the save schema and removes a
feature.

### Spell acquisition is out of scope

MFO does gambits. It no longer teaches followers spells. *A Fun Way To Level
Followers* (TrumanAE, SKSE, open source) already does that properly — skill
points per player level, perks and spells at 20/40/50/60/80/100, configurable
so it works with any perk or spell overhaul.

The split: **they own acquisition** (how a follower comes to know Fireball),
**MFO owns deployment** (when they should cast it).

This is synergy rather than deconfliction. MFO's aptitude gate reads a
follower's skills to decide what vocabulary they're offered, and without a
levelling system those values barely move — the gate is nearly static. Their
mod makes it live: spend skill points, and MFO's vocabulary opens in response.

Deleted with it: the tutored-spell ledger, the revoke path, the
`RemoveAddedSpells` backstop, and the reconcile-on-load. **That was the
largest remaining surface in MFO that could damage another mod's state** — a
mis-scoped revoke would have eaten spells another mod granted. MFO now adds no
spells or perks to any actor, ever.

MFO's derived action vocabulary still reads whatever a follower knows, so a
spell from a levelling mod, a perk overhaul, or a quest all appear identically
with no patch.

### Co-save schema v2

**v1 saves are still readable**; the v1 reader consumes and discards the old
tutored block. Nothing is lost that MFO owned, and spells already on an actor
are untouched — MFO never held them, it only remembered granting them.

*Why the bump:* the tutored block was first removed at v1 without one, on the
reasoning that no save had ever held an MFO record. That was true when written
and expired as soon as saving with the mod active was on the table — and
v0.3.0 already writes v1 *with* that block, so a v0.3.0 save read by this
build would have misparsed with no guard able to catch it. "Nobody has data
yet" is a fact with an expiry date; a version number is not.

What a save actually carries right now is 14 bytes per follower, all
fixed-width: FormID, rapport, rank, table count, two zero rule counts, zero
overrides. No strings, no form references — those arrive with the evaluator.

### The Probe tab (M4)

A new tab in the Field Kit: pick a follower, fire one engine primitive, watch
what happens. Nothing persists. Its centrepiece is the **target-retention
watch** — press *StartCombat*, and it samples the follower's actual combat
target every tick, comparing by handle rather than name, distinguishing "the
commanded target died" (invalidation) from "the engine re-picked" (a problem),
and reporting how long the commanded target actually survived.

That single measurement decides whether the standing-order model in the design
holds or needs a refresh cadence, and it cannot be answered by reading any
source.

**It already produced its most valuable finding before running.** Review
established that **five of the twelve primitives the design lists as Tier B
have no C++ binding in CommonLibSSE-NG**: `KeepOffsetFromActor`,
`ClearKeepOffsetFromActor`, `SetDontMove` and `DoCombatSpellApply` are
Papyrus-only, and `StartCombat` exists only in po3's fork. The research was
sound — the Papyrus surface named the right engine flows — but *"a Papyrus
native exists"* and *"I can call it from C++"* are different claims and only
the first had been checked. Positioning probes are therefore **blocked** and
shown as such in the UI rather than quietly omitted.

### Also
- `bSeedTestData` writes synthetic rules onto a player-keyed record. Leave it
  **off** for real play; turn it on to exercise the co-save.
- FormID `0x802` shipped as the granted-spell keyword and is now reserved and
  unused. FormIDs are never recycled.

## v0.3.0 — kills actually get credited

Field fixes from reading a real session log. The reported symptom was "boss
multiplier didn't apply"; the log showed something worse underneath it.

**Kills were being silently dropped.** A follower transiently absent from the
engine's high-actor list was removed from the tracked set instantly — and the
death sink refreshes that set *before* awarding, so a kill landing in that
window credited nobody at all. The log signature was a remove and re-add
**117 ms apart**, far tighter than the 500 ms refresh. Now held for three
consecutive missed sweeps: one miss is not evidence of absence.

**The log had gone blind to Rapport.** Awards only logged on a rank change,
so the overlay made Rapport visible in game and invisible in the log in the
same release. Every award and every credited kill now logs at info —
including the zero case — with victim name, both levels, and classification.

**Boss detection was wrong, as reported.** `IsUnique()` means *named one-off
actor*, not *hard fight*; generic dungeon bosses are leveled and not unique,
so a bandit chief with a boss bar read as standard. Now unique **or** at
least `iBossLevelDelta` levels above you (default 5) — relative, so a chief
is a boss at level 8 and an inconvenience at 50. Tunable in `MFO.ini`.

**The panel explains itself.** Measurements now shows the last credited kill:
name, its level, your level, the classification, and what was awarded to how
many followers. "Why wasn't that a boss?" is answerable without a log.

*Two of these became this project's first invariants earned in the field
rather than inherited from a sibling (#22i, #22j).*

*Note: `[cosave] saved 0 follower record(s)` appeared in a session with no
manual save — autosave and quicksave fire regardless of intent. Harmless with
seeding off, but worth knowing that "not saving" is not under your control.*

## v0.2.0 — the Field Kit (in-game overlay)

Everything v0.1.0 had, now **visible in game**. Reading a log after the fact
is a hopeless loop for a behaviour mod, so the overlay was pulled forward
from M7.

**⚠ First code hooks in the project.** Three trampoline hooks (D3DInit,
DXGIPresent, InputDispatch) install at plugin load, **before** the renderer
exists, and they install regardless of any INI setting. Offsets and thunk
shapes are transcribed from MEO's shipped, field-validated implementation and
were confirmed against it in review — but **this build has never run**. If the
game hard-crashes on launch, this is the suspect, and `bShowHud = 0` will not
help because the hooks are already in by then.

**The HUD** — top-right, passive, draws every frame and takes **no input**, so
it stays readable while fighting. Per follower: name, combat flag, rank,
rapport, live health/magicka/stamina bars, distance. Plus session kills,
rapport, and rapport/hour. This is the primary observation surface; the panel
is for detail. `bShowHud` in `MFO.ini`.

**The panel** — the **Field Orders** power opens it; Esc, gamepad B, or the
shout key closes it. Three tabs:
- *Followers* — the full table, **including retained-but-inactive records**,
  so dismissal being non-destructive is visible rather than taken on faith.
- *Measurements* — the two numbers this build exists to take: the
  teammate-filtered combat-event rate, and kills/rapport per hour. The
  rapport/hr figure turns amber below 30, which is the case where
  `BALANCE.md`'s rank ladder needs redoing.
- *Config* — what is actually in force, plus quirk-table resolution.

Full controller parity throughout (family standing rule): gamepad nav, stick
edge-triggered into d-pad, B to close.

**Also**
- Test seeding moved to `bSeedTestData` in `MFO.ini`, **default off**. With it
  off and no saving, **MFO writes nothing anywhere** — it reads state and
  draws it.
- Detection refresh 2 s → 500 ms so the HUD reads as live.
- Log now lands in the MO2 profile's `overwrite/SKSE/Plugins/MFO.log`,
  alongside every other plugin's, rather than in the wine prefix.

**Validated in-game (from v0.1.0 testing)** — follower detect/undetect across
three cycles with records retained, form resolution to the ESL band, SPIT
type 3 correct for a castable lesser power, `TESSpellCastEvent` firing for
lesser powers. See `ENGINE_NOTES.md` §0.

**Still unproven, deliberately:** the co-save (no saving with MFO active yet),
all of Rapport (no kills have occurred), and combat-event volume.

**Review:** Fable pre-CI review found one blocker — a software mouse cursor
that would have been composited over ordinary gameplay from the moment the
renderer came up — plus four majors including a mutex-nesting violation of the
project's own invariant and an input-swallow divergence from the reference.
All fixed before this build.

## v0.1.0 — first testable build

Detection, Rapport, and the co-save. **No gambit execution yet** — the
evaluator arrives at M5. This build exists to prove the foundations before
anything is built on them.

**What it does**
- Loads, resolves its forms, and grants the **Field Orders** power.
- Detects followers framework-agnostically: teammate status as the gate, plus
  a quirk table that revokes eligibility for custom followers who signal
  dismissal their own way (Inigo's `WaitingForPlayer == -1`, Vilja's and
  Tindra's factions). Summons excluded by default and never persisted.
- Accrues **Rapport** per follower from shared kills — combat state carries
  the archery case, a radius fallback carries the stealth case — with boss
  ×5 and dragon ×10, and ranks I–V driving both slot ladders.
- Round-trips all of it through the SKSE co-save, with `ResolveFormID` on
  every FormID and per-rule disable (never whole-list drop) for missing
  targets.

**How to observe it.** There is no UI until M7. Press **Field Orders** at any
time to dump a full state report to the log: config in force, the quirk
table, active followers with their eligibility flags, every stored record
including dismissed ones, and the two measurements this build exists to take
— teammate-filtered combat-event rate, and kills/hour.

**Log location.** `<MO2 instance>/overwrite/SKSE/Plugins/MFO.log`. MFO writes
game-root-relative so USVFS lands its log beside every other plugin's, rather
than in the wine prefix where `SKSE::log::log_directory()` would put it.

**Known and deliberate**
- Ships with seeded test gambits on a player-keyed record (`kP0SeedTestData`),
  so the co-save round-trip is provable without a UI. **Use a throwaway save.**
- MCM settings need a restart; there is no live re-read sink until M7.
- The combat-exit survival award is not implemented; `fRapportSurvival` is
  parsed but unused.
- `BALANCE.md`'s rank thresholds rest on an **unmeasured** ~45 rapport/hour
  estimate. Taking that measurement is the main purpose of this build.

**Engineering notes**
- Zero code hooks. Event sinks only (death, combat, spell-cast), so there is
  no Address Library exposure in the core loop.
- Passed a pre-CI Fable review that caught two save-corruption paths — a
  diagnostic that inserted records via `operator[]`, and an unguarded path
  that could persist runtime `0xFF` FormIDs — plus six behaviour defects,
  including a kill counter that counted every death in the world rather than
  party kills.
