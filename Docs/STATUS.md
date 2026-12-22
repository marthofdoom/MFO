# MFO — Current Status & Handoff

> **LIVING DOC — KEEP THIS CURRENT.** This is the first thing to read to continue
> MFO from a clean slate. Update it *in the same change* whenever you: ship a
> release, open/resolve an issue, get a field-test result back from marth, or
> change the workflow. A stale status doc is worse than none — if you touch the
> project and don't touch this, you've left the next session a trap.
>
> **Last updated:** 2026-11-17 UTC (delta block only; the body below is 2026-09-07).

- **2026-12-22 `fix/deck-1222` (the Deck self-test run of 12-22; Sonnet author; NOT merged, NOT field run; NO co-save, ABI, address-id, hook-seat, INI or ESP change):** (A, D4) `Papyrus.cpp` packed `RemoveItem`'s item and destination under concrete classes, so the VM refused it: the storage chest never moved a piece (since v2.11.1) and the off-screen smith tempered without taking materials (since v2.7.0). Fixed; payment is confirmed by count before the temper. (B, D6) a hand yielded to a cast withdraws the declared left weapon; why the bound-bow caster never charged is NOT decided, one log line added. (C) strict / run / carrier / substrate test fixes; general-use marks for strict.keep / stand_melee. (D) a busy refusal no longer starts the bash cooldown. (E) new tests strict.deny_staff, strict.bow_quiver. (F) run.*_order tests; MFO-B1070 fixed (changes the plain road too: a claim that ends while he hides now ends the run). (G) no change: ammo cannot reach the two count-1 equips (their items come only from weapon / armor picks and from what the hands held).
- **2026-12-22 `feat/move-m2-run-orders` (M2 = S5b of the move-order plan; Opus author from Fable's plan; NOT merged, NOT field run; NO co-save, ABI, hook-seat or ESP change; one new INI key):** a run (flee, hide, back-off, hidden step) can go as a strict move order through the one sender, take over an order that stands and give it back; the strict order is a row of the ch.24 table; the rank rule of decision 4 is in `apmf/MoveOrderRules.h`; the hide hold files no movement block while an order stands (trap T7). **OFF by default** (`[Debug] bIausRunOrderRoad`, one constant `Config::kRunOrderRoadDefault`): flip it after `strict.run_under_order` has passed on the Deck, then run the `run.*` rows on the new road. MFO-B1063 closed. **Fix round (Opus review F1 to F9, nothing above SEV-3):** a back-off with a melee weapon in hand and no order standing stays on the plain claim (he keeps swinging); a run's order row is per kind (`RunKind`: a flee and a hide end at the 2nd counted block, a back-off and a step at the 1st; a back-off is a Kite); the order is sent the lap the run begins; no movement block of the hide hold or the taunt over an order that holds his body. MFO-B1070 filed. Field observable with it OFF: the `[disengage]` lines of a fight read as before.
- **2026-12-22 `fix/iaus-real-spell-cost-r2` (review fixes on the line below; NOT merged, NOT field run):** gates and the IAUS book cap the charged cost at the follower's full magicka (a spell over his whole pool is cast only when full, not never); `GateCost` posts a throttled main-thread re-measure so a stale ratio cannot keep refusing; dev carrier tests size lends from the charged cost.
- **2026-12-22 `fix/iaus-real-spell-cost` (Opus author; NOT merged, NOT field run; NO co-save, ABI, hook-seat, INI or ESP change):** a follower picked spells by the engine's NPC cost and was charged the player-curve cost. The IAUS book and the other main-thread picks now use `CostParity::Price` (what he is charged; a stream per second); the affordability gates use `CostParity::GateCost` (any thread: the engine cost x the ratio last measured on main; a never-measured pair is still gated on the engine cost). `bFollowerSpellCostParity=0` reads as before. The board still shows the engine cost; `tools/iaus_sim` still picks and charges the NPC curve. MFO-B612 narrowed. Field observable: `[spellbook]` followers stop choosing casts they cannot pay for.
- **2026-12-22 `feat/move-claim-m1` (M1 = S5a of the move-order plan; Opus author from Fable's plan; NOT merged, NOT field run; NO behaviour change, NO co-save, ABI, hook-seat, INI or ESP change):** one table now decides who may hold a follower's ch.24 claim (`apmf/MoveClaim.h` + `.cpp`): the held heal, disengage, offense approach, give ground and range close ask it, and so does the IAUS lap, instead of naming each other. Today's rules are its rows and today's oddities its named pins. Every log text is unchanged. Next: M2 (S5b) adds the strict-order row. Field observable: the `[heal-approach]`, `[offense-approach]`, `[range]`, `[ground]` and `[disengage]` lines of a fight read as before.
- **2026-12-20 MFO v2.11.10 SHIPPED (Skyrim 1.6.1179.0, the GOG build; needs Harbinger v0.20.6 there; tier A, Opus review `_agentlogs/mfo/review-gog-1179.md`, nothing above SEV-4; NOT run on a GOG install; NO co-save, ABI, hook-seat, INI or ESP change).** The release was cut from `release/2.11.10` = 2.11.9 plus this and nothing else. Main has the port through `int/gog-main`, on CommonLib registry port 3.7.0#25 (fork main `90bc1c4d`), and carries 2.11.10 as its version number. Everything else on main is still unreleased. `Runtime::Known()` opens on exactly 1.6.1179.0 with its own 66-row self-check table. Proven by comparing the two executables (`tools/verified_addresses/prove_1179.py`, `Docs/VERIFIED-ADDRESSES.md` "1.6.1179 (GOG) proof"). The tables for 1.6.1170, 1.5.97 and 1.7.104 are byte-identical. Field observable on GOG: `[runtime] 1.6.1179.0 supported ... (exact 1.6.1179)` and `[selfcheck] ... 66/66 verified`. Also closes MFO-B993 (Decide's Hold path with an empty pool), its own commit.
- **2026-11-30 `feat/steal-loot-targets` (marth 11-30 rulings; Opus author; NOT merged, NOT field run; tier B: NO co-save, ABI, address-id, hook-seat, INI or ESP change):** (1) STEAL FOLLOWS LOOT (marth: "stealing has the same rules as looting"; "stealing will acquire any items set as looting targets"): a sneaking Thief-line follower steals an OWNED loose item exactly when looting would take an unowned copy, for EVERY loot kind (restore and buff potions, food and poisons the judge wants, lockpicks, soul gems, arrows / bolts by the swap-up rule, equipment upgrades by the keep logic, ingredients, and coin / valuables / jewellery, which are IAUS loot targets too). FIX ROUND (marth 11-30: "Only t3 and up thieving classes will steal valuables and coin", jewellery too; classes OFF: "Whatever the gambit says to steal, the follower will try"): coin, valuables and jewellery are stolen only by a T3+ thieving class (Master Thief, Nightingale, Listener; a T2 Thief steals the rest), on every steal road (the IAUS steal scan, the act.steal row, owned chests); with the class system off a steal row steals whatever it targets (one table, `iaus/LootNeed.h kStealMinTier`). The old need-minus-risk rule and `stealNeedMin` are retired. The witness pre-check, the source bars and the main-thread re-check at the write are unchanged. Pickpocketing is not part of this. (2) STEAL BEFORE BUY: NOT built (STOP: the buy planner has no record of a known, undetectable steal candidate to prefer; shape in the branch report). (3) THE RANKED KEEP (his pick "Rank + sell displaced"): buff potions rank by type usefulness (`potions.txt worth.buffRank*`, placeholders: fortify health, resists, attack, a fight skill, stamina / magicka, regen, invisibility) then strength; under the 15% weight cap the best are kept, a better type is taken at the cap and the lowest become obsolete and are SOLD at the next vendor (`[sell] ... SELL (obsolete buff potion ...)`); restore potions, each useful type's small carry target, quest items, museum / player-given relics and gems are never sold. FIELD CHECK: a Thief-line follower sneaking past an owned arrow stack / an upgrade / a coin purse he would loot: `[loot] ... thief-need take ... steals as it would loot (<kind>)`, zero `[crime-probe] BOUNTY UP`; a follower with his potion weight at the cap who finds a fortify health potion takes it (`(the type's loot aim)`), and at the next vendor `SELL (obsolete buff potion ...)` rows for his lowest-ranked potions.
- **2026-11-30 `fix/town-theft-bounty` (ClickUp 1dfcuabczbg SEV-1, Opus author; NOT merged, NOT field run; NO co-save, ABI, hook seat, MFO address row, INI or ESP change):** re-diagnosis on main from code + disassembly (`Docs/research/2026-11/theft-and-crime-alarm-re.md` section 8): the follower's `ActivateRef` of a loose item / coin purse is the only MFO take that reaches the engine's StealAlarm, and its main-thread write re-checked nothing after the worker's arrival verdict. New `TheftGate::PickupCrime` re-asks the engine's own tests (`IsAnOwner(ref, follower)` = PickUpObject's, `IsAnOwner(ref, player)`, `IsCrimeToActivate`) plus the any-owner / owned-cell policy on main right before the activation, every leg but act.steal (which keeps `Steal::CheckNow`); refused = `[acquire] ... take REFUSED at the write` + `[theft-gate] via=write`. DEV self-test `t2.theft_gate` step f stages an owned lockpick. Field check: Whiterun with looting + town errands on and `bCrimeGoldProbe = 1`: zero `[crime-probe] BOUNTY UP`.
- **2026-11-30 `feat/buff-stock` (marth 11-30: the buff-potion rule IN GAME before the follow-up round, PER BUFF TYPE after his fix-round rulings, and his rulings on review G1 / F7; Opus author; NOT merged, NOT field run, the follow-up round NOT started; native tier B: NO co-save, ABI, address-id, hook-seat, INI or ESP change):** IAUS reads his stock PER BUFF TYPE (marth: "above 3 of one type unlocks that type, useful types are looted and bought"; a type = a buff kind, Fortify Skill per skill line; potions only): a type useful to his class that he holds 4+ of is UNLOCKED, drunk whenever it is useful (its worth gate opens at any price); at 3 or fewer it is today's emergency rule, so the last 3 of each type are his reserve. Useful to his class (his pick "Fight buffs useful to his class"): the crafting / barter skills, pickpocket and lockpicking never count, Sneak only for a class that sneaks, a kind his class cannot use (Fortify Magicka on a non-caster) is skipped. ONE table (`WorthTable` "BUFF TYPES": `buffTypeReserve` 3, `buffTypeBuyBelow` 10, `buffTypeAim` 20, all marth's rulings, never searched; `buffTypeRule` the switch; `potions.txt worth.buffType*`), ONE count (`PotionBuff.h BuffTypeStock`, `Kit::buffTypes` / `LootInv::types`), ONE usefulness judgement (`PotionBuff.h BuffUseful`, roles from `ClassGate` in IAUS and from the loot side's role read), ONE unlock (`Snapshot.h BuffTypeOpen`). LOOT (marth: "Aiming for 10-20 loosely, they'll always loot them if available"): a useful buff potion type is taken whenever one is there while he holds fewer than 20 of it (`LootNeed.h BuffCarryNeed`; carry room and crime pre-checks stay). BUY ("only buy them if under 10"): NO buy road for buff potions exists, so nothing buys them yet (separate brief). Logs: `[spellbook]` `skillN=`, `[iaus] buff-potion ... (N potions of that type)`, loot `need resist_fire 12/20 (the type's loot aim)`. Harness rows + DEV self-test `buffpotion.type_unlocks`. The sim runs the same code (on under `--utility team`, off under v1: v1 byte-identical with main); the tune's gate splits buff drinks by locked / unlocked type (`btype.*`). NOTE: the sim's default kits draw 1-2 potions per kind (`KitDraws` countLo/countHi), so no type unlocks in a default sim run; `--followup` now sets `kit.countHi=20` itself (fix round 2). Driver: player deaths "Noise only, no floor" (G1); the fixed J thresholds x the team U's range, 1.4 (F7, "Rescale to new range"); the built-in worth stamp must name the round's binary (G2). Record: `iaus-sim-v4.md` 25.8. FIX ROUND 2 (review 2 of bdad70d2, `iaus-sim-v4.md` 25.8.2): ONE roles reader for "what his class uses" (his class with classes on, his loadout with classes off) feeds both the unlock and the loot aim; Fortify Skill is offered per skill line (20 Fortify One-Handed are no longer hidden behind 1 stronger Fortify Smithing); a thief steals a useful buff type exactly when he would loot it (marth 11-30: "stealing has the same rules as looting"; the crime pre-checks are unchanged); the loot aim stops once his buff potions weigh 15% of his carry weight (`worth.buffTypeWeightShare`, placeholder; marth 11-30: "Cap potion weight to a reasonable percentage of carry weight ... the most useful potions have priority"), nothing he holds is dropped or sold (no potion sell road); the sim's loot arm now sees the aim, and the follow-up round draws 1-20 potions per type and refuses a run with no unlocked type. The rule switch (`worth.buffTypeRule=0`) turns off the unlock, the aim and the cap (the usefulness filter on the loot's own small targets stays). FIELD CHECK: a follower with 4+ of a useful buff type drinks it in an easy fight (`[iaus] buff-potion ... (N potions of that type)`, N 4 or more); with 3 or fewer of it he does not. A Knight-class follower with 20 Fortify One-Handed and a Fortify Smithing drinks the one-handed one. Looting stops taking buff potions near 15% of his carry weight (`[iaus-loot] ... (the type's loot aim)` lines stop; the restore and small-target lines go on). A Thief-line follower sneaking past an owned useful buff potion he holds under 20 of: `[loot] ... thief-need take ... steals as it would loot`, and no crime is ever reported.
- **2026-11-30 `fix/tune-followup` (the review of `feat/tune-followup` cd978c55, merged at 80355ac0: F1-F4 and F9 fixed, F5-F8 to `Docs/REVIEW-BACKLOG.md`; Opus author; NOT merged, the follow-up round NOT started; host tools only: NO native, co-save, ABI, address-id, hook-seat, INI or ESP change):** `--followup` measures the built-in world's potion worth in prep under the round's flags (F1); the party gate in marth's order, 11-30 "Only when nothing better": a rise in player deaths is always refused, a rise in the other followers' downs only when the team's win rate did not rise and the player's deaths did not fall (F2); the buff-potion gate by stock, 11-30 "Depends on number in stock. A high volume loosens to a cap." (`tune_driver.py BUFF_STOCK`, placeholders, the sim's `bstk.*` bins under team only) (F3); a dead player under every living outcome (F4); `--opt` refuses `util.*` / `kit.*` (F9). Missing PARTY values or stock bins under `--followup` stop the driver. Record: `iaus-sim-v4.md` 25.7. Open for the coordinator: the in-game buff drink does not read the total stock (25.7).
- **2026-11-30 `feat/tune-followup` (the tune's follow-up round's SIM changes, design `iaus-sim-v4.md` 24.7, as built 25; Opus author; NOT merged, the round NOT started; host tools only: NO native, co-save, ABI, address-id, hook-seat, INI or ESP change):** U in marth's order (`Oracle.h UtilityTeam`, one table `util.*`, the order checked at compile time, at load and by rows; `--utility v1` = the old J byte for byte), one win predicate `World.h TeamWon` (GenWon, generator g2.3), protector natural fights with an ally the foes go for + the driver's per-cell party gate (ally downs, player deaths), any-class kits (`Setup.h KitDraws`, `--kits`), Regenerate / Invisibility / per-line fortify-skill effects, a found sim bug (a Regenerate or Invisibility potion was eaten as a food: `kFoodAct`), `tune_driver.py --followup` (stages + switches) and a measured cost estimate (25.4). Open for marth: 25.6.
- **2026-11-25 `feat/s5-d` (the verdict-independent part of S5-D of s5-plan.md on top of feat/s5-c; Opus author; NOT merged; host tools only: NO native, co-save, ABI, address-id, hook-seat, INI or ESP change):** scenario generator v2 (`ModeGen.h`, 23 axes, 23 new hand-made fixtures, 60 stratified extracted places), per-scenario difficulty calibration in IAUS-only arms, `--mode-accept` with re-estimated mode leads, the judge `mode_accept.py` (rows and mutants), the melee kite's strike-window recorder. Tune caps `strict` (Stand incl. chokes / funnels, Free); kite (ranged and melee) is a later delta and no unserved mode is required. Proof on `d719b792` (main `0bd3fee1` merged): road-off baselines identical with main, calib / accept deterministic 1 = 8 threads, judge rows 55 + 44 mutants, C++ 17 rows + 7 mutants, harness, spots, CLI green. Fought: 960 generated + 480 extracted pairs (24.4); extracted base win 65 to 78 percent at the cheap calibration (under the 80 line). FIX ROUND 11-29 (marth's ruling 11-29): ONE-MODE open to every class (proof 2 at 20 resolved against-rows, Wilson upper bound under 10 percent; proof 3 in full), knight / healer (the class table's protectors) judged in a party only; every class's win is the team's with the player alive, his own survival and the allies' downs are weighted score terms (marth 11-29, GenScore), calibration tables name binary / tuning / world and a stale one is refused (generator g2.2: every older table must be remade). The tune's follow-up round (U in the same order, any-class kits) is designed in 24.7. The oracle pilot and the held-out acceptance wait for the S5-C verdict. Record: `iaus-sim-v4.md` 24.
- **2026-11-25 `feat/placed-m4` (placed-spells plan package M4, self blasts; tier B; Sonnet author; NOT merged, NOT field run; NO co-save, ABI, address-id, hook-seat, INI or ESP change; `tools/iaus_sim` NOT edited, the lab still drops every self blast):** the sentient AI picks Self, fire-and-forget, hostile area spells (Frost Nova, Fire Storm, Harmony, Mass Paralysis): guarded by the M2 census centred on him (allies and the player within the widest radius + a body + 384, bystanders + 128, score it 0; a standing claim is released the lap its census closes, a charge in flight is never cut), the foe must stand inside the hostile effect's own radius, a blast Harbinger cannot serve is not offered, cast on the animated buff claim road (target 0, fire-once) or held, never unanimated; gambit rules unchanged. The hazard arm (Blizzard, circles) stays out (MFO-B872 2). Never watched firing: if F1's look shows `NEVER FIRED`, Harbinger C6 is next (MFO-B872 1). MAP "AREA GUARD" M4, test list "Self blasts M4". The release hold (MFO-B872 11): while the IAUS blast claim stands the follower's ch.25 guard also asks Harbinger `feat/self-blast-party`'s `kCastGuard_SelfBlastParty` (`Summons` with `bAreaSummonsBlock`), detected by CanServe; `APMF_API.h` mirrored byte for byte from that branch (v48 and the two bits); older Harbinger as before.
- **2026-11-25 `fix/strict-mfo` (MFO side of the deck-strict-1125 findings, fixes 3 and 5 of `_agentlogs/harbinger/diag-strict-1125.md`; tier B; Sonnet author; NOT merged, NOT field run; NO co-save, address-id, hook-seat, INI or ESP change; `native/APMF_API.h` mirrored at ABI 48 from `feat/anim-test`, byte for byte):** `act.power_attack` and `act.bash` return a TRANSPARENT refusal while `APMFBridge::StrictOrderMoving` (ABI >= 48, `GetMoveOrderState` Travelling or Returning) says a strict order of ours walks him (`cast/Fire.cpp`); a power attack Harbinger refused or failed is held back `kPowerBackoff` (5 s, `apmf/CombatMove.cpp`, one line per 5 s) instead of re-asked at once; the REFUSED line names the strict blocker handle (`kCombatMoveWhy_OffenseDenied`). Fire-once: `NoteFireOnceEnd` (`apmf/Bridge.cpp`) reads `GetClaimEndReason` before ANY release or supersede of a fire-once claim and latches a Fired end; `BuffClaim` takes it (`APMFBridge::TakeFireOnceSpent`) and counts the fire instead of casting again. Review round: the latch is keyed by the claim target, 6.5 s fresh, and `native/APMF_API.h` = Harbinger e2fcfe0 (sha256 9cb628d9). NO archer lane code here: production has no strict client yet (hook for M-1: the `SpotFireLine` consideration, `iaus/Spots.cpp`); the dev client carries the rule (feat/anim-test).
- **2026-11-25 `feat/s5-c` (package S5-C of s5-plan.md on top of feat/s5-ab; Opus author; NOT merged, NOT field run; native change: one line of the pass with no DLL caller (R2-1), shipped candidates and decisions pinned; NO co-save, ABI, address-id, hook-seat, INI or ESP change):** a hold never takes over a committed place. The lab's oracle holds a claim on the road and races mode x place with his ranked actions at the pass's own windows. Record: `iaus-sim-v4.md` 23.
- **2026-11-25 `feat/s5-ab` (packages S5-A and S5-B of s5-plan.md; Opus author; NOT merged, NOT field run; native change only in pure files with no DLL caller plus ten appended `Cons` and `Profile::hold` / `spot.hold.<cons>`; shipped candidates and decisions pinned to main; NO co-save, ABI, address-id, hook-seat, INI or ESP change):** a hold on his own place is a scored spot kind (`SpotKind::Hold`, ten considerations, hysteresis), `StayMode` and its four `t.order*` lines are gone, `OrderOf` obeys the caps, golden v6. The strict executor: `--move-caps` defaults to strict,kite, ten new residue rows (strafe, walk back, re-file, bridge lag, height, shots, told, falls, fear), every other number named, forced arms obey the caps. Record: `iaus-sim-v4.md` 22.
- **2026-11-24 `feat/sim-strict` (package S-M of tight-movement-plan.md; Opus author; NOT merged, NOT field run; native change only in pure files: new `iaus/MoveOrder.h`, orders and caps of the pass (no DLL caller), and the move-only export (no DLL caller); shipped decisions pinned to main; NO co-save, ABI, address-id, hook-seat, INI or ESP change):** the pass emits orders (Free, Stand, GoTo, Kite, Disengage), the lab carries them out strictly (`--position-road strict`) under a residue table of placeholders, a mode scenario set of 12,600 cells with measured coverage, HEAL-MOVE F1 F2 F3 F5. The `spots` tune still waits for H-M1, M-1 and the measured residue rows. Record: iaus-sim-v4.md 21.
- **2026-11-24 `feat/heal-move` (the MOVE-S2 heal finding and the S4 leftovers R2-1, R2-3, Nightblade; Opus author; NOT merged, NOT field run; native change in pure files, one class flag and one `SpellBook.cpp` gate bit; shipped candidates and decisions pinned to main; NO co-save, ABI, address-id, hook-seat, INI or ESP change):** a heal whose patient starts out of reach or round a corner reaches the movement pass as a move-only action (no DLL caller until G2), the healer scenarios run unscripted, `spot.heal_reach` can be tuned in the lab, the Nightblade is never lit. Record: iaus-sim-v4.md 20.
- **2026-11-24 `fix/summon-claim` (field diagnosis 11-24c, Fix 2 + 5 + 6; tier B; Sonnet author; NOT merged, NOT field run; NO co-save, ABI, address-id, hook-seat, INI or ESP change):** a SUMMON that takes the animated claim road now counts as a cast channel (`Actuation::SummonHoldsCastChannel`, `Prune::SummonHoldsCastChannel`; the combat scan's `isCast` and `IausSource.cpp IsCastFamily` + `AmendScan`), so its claim, spell and lock are no longer released the same millisecond every lap; the one-shot road stays out. `BuffRefreshGate` ends a standing claim whose combat controller is gone (road DirectNoCombat) through `EndBuffClaim` (was: stood 15 s "SATISFIED IN FLIGHT"). The `[buff] ... DIRECT road, unanimated` text is now `no claim road (...)`. Harness: `summon cast channel` rows. Backlog MFO-B870.
- **2026-11-24 `feat/move-s4` (S4 of movement-plan.md and the S3 review's findings; Opus author; NOT merged; native change: new pure `iaus/Light.h`, `iaus/Generate` / `Decide` / `Catalogue` / `Core` / `Snapshot` (shipped code, candidates and decisions pinned to main), the caller-less movement files, a count in one log line; NO co-save, ABI, address-id, hook-seat, INI or ESP change):** light and darkness, pure and sim half. A light goes to the player first, then to members he sees, never to anybody who wants the dark, never above a heal or a ward. Hide, cover, flank and their walks prefer known dark, and unknown is not dark. A light of ours on a stealth-class member, or on anybody (the player too) who sneaks, is ended (no road in the game before G6, so nothing is generated). Nothing in the DLL fills a light fact yet. The lab's stealth baseline moves (`self_light`). As built: `iaus-sim-v4.md` section 19.
- **2026-11-24 `feat/placed-m3` (placed-spells plan package M3 + the M2 review leftovers; tier B; Sonnet author; NOT merged, NOT field run; NO co-save, ABI, address-id, hook-seat or ESP change; ONE new INI / MCM key `bAreaSummonsBlock`; `tools/iaus_sim` NOT edited):** walls (Wall of Flames, Frost, Storms and the no-script impact-hazard rows) are IAUS candidates on the offense claim road, guarded round the hazard's footprint and along the stream's line by the area census. M2 leftovers: a crime-faction actor who is not fighting the party stays a bystander (F1); MCM "Summons and horses block area spells", default OFF = party summons and the player's horse are not bystanders (F2, marth); actors past 6000 units from every asker are not listed (F3); harness rows for the surviving mutations (F6). The wall's value is the existing unmeasured placeholder (hazard dwell value: MFO-B871). Tests: in-game-test-list "Walls M3". The lab's books gain the walls at the next sim run (placed-plan section 7: walls stay out of a tune until the field look).
- **2026-11-24 `feat/placed-m2` (placed-spells plan package M2; tier A threading: a new main-built table; Opus author; NOT merged, NOT field run; NO co-save, ABI, address-id, hook-seat, INI or ESP change; `tools/iaus_sim` NOT edited):** IAUS never picks a hostile area spell that would hit a bystander (townsfolk, guards, other mods' followers, summons, mounts). One reader `Estimate::AreaCensus`, table `iaus/AreaActors.*`, an unreadable picture closes the gate. The interim self-blast block stayed until M4. MAP section 11 "AREA GUARD", tests in in-game-test-list, open items MFO-B869.
- **2026-11-24 `feat/move-s3` (S3 of movement-plan.md and the S2 review's findings; Opus author; NOT merged; native change only in caller-less pure files: new `iaus/EnvTrust`, `iaus/Spots`, `iaus/MovePass`, `iaus/PartyPicture.h`, an empty-by-default `PathQuery::avoid`, two appended `Cons`; NO co-save, ABI, address-id, hook-seat, INI or ESP change):** trust (which mesh may be planned on), lived in the lab by the claim's own legs, with four injected-defect scenarios and the single-blocked-leg negative, each with its mechanism-off arm. The pass costs 2.3x fixture CPU instead of 4.7x, byte identical. A blocked leg remembers its spot. As built: `iaus-sim-v4.md` section 18.
- **2026-11-24 `feat/move-s2` (S2 of movement-plan.md; Opus author; NOT merged; native change only in the caller-less pure files `iaus/Spots`, `iaus/MovePass`, `iaus/PartyPicture.h` and one `t.spotPortalStandU` default; NO co-save, ABI, address-id, hook-seat, INI or ESP change):** the movement pass runs in the sim's world behind `--position-road point|pinned` (off by default, the v2, v3 and v4 baselines compare with 0 changes). The seven scenarios of 8.5 are asserted with a fault variant each (`sim --spot-test`). What it found in S1's rules is fixed there (golden regenerated once). As built, numbers and open items: `iaus-sim-v4.md` section 17.
- **2026-11-24 `feat/anim-a1a2` (anim-residue plan packages A1 + A2; tier B; Sonnet author; NOT merged, NOT field run; NO co-save, address-id, hook-seat, INI or ESP change; ABI: `native/APMF_API.h` mirrored byte for byte from Harbinger main (ABI 47, sha256 a42c768e...), used behind `abiVersion >= 47`):** A1 holds every non-heal (Buff-kind) cast while the party fights and the follower has no combat controller of his own (a cloak, Circle, Candlelight, a summon, an AUTO buff): one reader `OwnControllerOnlyGap` (`cast/PartyGap.cpp`), transparent, re-asked every lap, one rate-limited `[cast-hold]` line; heals in that gap KEEP the instant road (marth's default D1, still logged as UNANIMATED). A2 adopts `kCastFlag_FireOnce` for ambiguous-row buffs (Mystic Wind = Script + Restore): `BuffFireOnce` (`cast/BuffRoad.cpp`) is the one decision, gated on `abiVersion >= 47 && castSeats & kCastSeat_FireOnce` AND every candidate row's own seat bit; RequestCast only; the claim is polled with `GetClaimEndReason == kClaimEnd_Fired`, then released; if the gate fails the old refusal stands; existing claims are filed byte for byte as before. Self-test: `t2.harbinger_seats` names `ch.8b-fire-once(A2)`. Harness: `FireOnceAndPartyGapRules`. Field steps: `Docs/research/2026-11/in-game-test-list.md` "Animation residue A1 + A2". Backlog MFO-B866..B868. MAP: `cast/PartyGap.cpp`, `cast/BuffRoad.cpp` FIRE-ONCE.
- **2026-11-24 `feat/placed-l1m1` (placed-spells plan packages L1 + M1 + ruling D2; tier B; Opus author; NOT merged, NOT field run; NO co-save, ABI, address-id, hook-seat, INI or ESP change):** one placement rule `Prune::IsPlacement` for the game and the lab; Target Location SUMMONS are IAUS candidates (claim road unchanged, never watched firing: F1 in `in-game-test-list.md`); the sentient AI picks no Self fire-and-forget hostile area spell until M2 + M4 (marth "Block them for now"; gambits unchanged; the Teach Spells page says why). The lab's books equal the game's on Vanilla / Tuxborn / LoreRim (0 of 2417 taught spells differ, 33 of 33 deck-log drops match). Rune perform call (H2): approved by marth, not built. List caches need the new extract (`backup-pre-placed`).
- **2026-11-24 `feat/move-s1` (S1 of movement-plan.md; Opus author; NOT merged; NO caller in the DLL, NO co-save, ABI, address-id, hook-seat, INI or ESP change; `tools/iaus_sim` NOT edited):** the pure decision core of the movement pass (`native/iaus/PartyPicture.h`, `Spots`, `MovePass`, `MoveDump.h`): party picture, spot kinds, considerations, the sliced pass, the order-independent assignment, a ray budget of 32 facts a window over at most 24 spots, golden vectors (21 cases, `MoveDump` v2). Review round (Opus, F1 to F7 fixed, rows "F1".."F7" in `move_rows.cpp`): a kind is offered per (member, action), a kept shot lost to a runner frees him, unanswered exposure counts 0.75, events are an inbox, 2048 gathered triangles with the cut counted, a swapped view drops the window, late answers land. The same 21 cases and every row were replayed on MSVC (local toolchain, `cl /O2`, run under Wine): 0 failures. Pin kinds (cover, chokepoint hold, flank) exist and ship off (`t.spotPinKinds = 0`). Every number is a PLACEHOLDER for S5. Next: S2 (the pass in the sim's world).
- **2026-11-24 `fix/impact-hazard-shape` (tier B, NOT merged; MFO-B865 item 2):** `cast/Archetype.cpp` makes shape Wall only for a concentration, non-Self spell whose impact hazard drops to the ground (flag 16), one rule `Prune::IsWallShape`. Vanilla Firebolt, Flames, Fireball, Frostbite, Ice Spike, Ice Storm, Incinerate stop being dropped as Placement. Barrier walls stay Wall (still dropped). Rune and Target Location unchanged (B865.1 open). Harness rows added.
- **2026-11-24 `feat/sim-v4-pretune` (sim bundle A; `tools/iaus_sim`, `tools/list_balance`, docs; NO native change; NOT merged):** the last sim work before the T1/T2 tune: native's gate rules of `efd097dc` in the loot lab (24 scenarios), summons as real bodies under the engine's limit, hazards, the tuner's set checks. `baseline_v4_builtin.txt` rewritten once. Found, not fixed: IAUS never gets a Target Location conjuration, and Vanilla's Firebolt, Flames, Fireball and Ice Spike classify as a Wall and are dropped (MFO-B865). Record: iaus-sim-v4.md section 16.
- **2026-11-24 `feat/n0-probes` (N0 of iaus-sim-v4.md 10.2; tier B; NOT merged, NOT field run; NO co-save, ABI, address-id, hook-seat or ESP change; log only):** passive field probes for the movement AI in `native/probes/`: `[probe-trav]` traversal graph events with heights and what MFO had in flight, `[probe-drop]` a height loss with no graph event, `[probe-ray]` the cost of the rays Sightline already casts, `[probe-trust]` the lived trust signs, `[probe-point]` the ch.24 point claims watched as a mover. INI `[Probes]`, default ON in the dev DLL only. Light level NOT probed (no verified reader). `tools/field/calib_traversal.py` reads the log. Test steps in `Docs/research/2026-11/in-game-test-list.md`.
- **2026-11-24 `feat/sim-v4-loot` (sim v4 batch L + its review round; Fable author; `tools/iaus_sim`, `tools/list_balance/extract_loot.py` and docs, NO native change; NOT merged).** Looting in the fight world, the loot gate, 15 field-case scenarios, the loot oracle (a lower bound), the driver's loot stage on episodes. The lab's default rules carry marth's two rulings of 11-24 that native does not have yet (coin dibs "Near is enough", gates lift on real events only). Record: `Docs/research/2026-11/iaus-sim-v4.md` 14. Native findings N1 to N6 wait for their own briefs (`Docs/REVIEW-BACKLOG.md` "feat/sim-v4-loot").
- **2026-11-24 `feat/sim-v4-world` (sim v4 batch W + its review round; Fable author; `tools/iaus_sim`, the pure `native/iaus/EnvQuery.h/.cpp` + `PathSearch.cpp` (NO caller in the DLL) and docs; NOT merged; NO co-save, ABI, address-id, hook-seat, INI or ESP change):** the lab's environment world (`--world v4`: real navmesh places, routes, doors, bodies, sight by geometry, cast starts). `--world v3` stays the default and it and `--world v2` compare with 0 metrics changed. Review round of `37a705e6` fixed (F1 to F13): walks end at their goal's height (solo walk on the library copy: 2 of 10615 trips wrong, none over or under the goal), blasts stop at walls and floors, the backpedal is a pathed move, held-off spells cost the turn, seats are today's (Harbinger ABI 46, native `cast/SeatRows.h` included by the lab, keyed will-work and the two-zero-fires hold mirrored), the stuck window counts wanted seconds with hold time and repeats as their own gated numbers, the oracle gate reads the same fights, sight-driven knobs are kept out of the tuner until the engine-ray parity probe. Re-check round of `91946263` fixed too (R1: the casters' 12 reversals a minute were the lab's dither at corners, now native's 1.5 s sight dwell on both edges and a back-off with hysteresis. R2: a door he cannot open is a backoff then a block that lapses, and only for a follower walking in for sight). Gate on the library copy: 24 failing cells of 210 before, 5 after. Fixtures: 3 of 105 before, 0 after. NOT A TUNE GATE YET: the bounds are placeholders until the oracle pass. Record: `Docs/research/2026-11/iaus-sim-v4.md` section 13. Open: `Docs/REVIEW-BACKLOG.md` "feat/sim-v4-world".
- **2026-11-24 `fix/spell-worth` (field 11-23 Jesper "the spells being chosen were still pretty ineffective"; tier B; NOT merged, NOT field run; NO co-save, ABI, address-id, INI or ESP change; `tools/iaus_sim` NOT edited):** IAUS had no damage number for about 62 of his 74 offense spells, so they tied and the cheapest or first won. Now: a bolt with a rider (Tuxborn gives nearly every Destruction spell one) is measured by its direct damage (Wall of Flames, no direct damage, stays unmeasured); magic resist is read once (it was counted twice, three times with exploit); an unmeasured spell scores a labelled placeholder share (`t.unmeasuredDamage` 0.5) below his best measured option instead of a free pass; a level-capped control spell (Turn, Calm, Frenzy and the like) on a foe above its cap is no candidate for that foe. New passive log pieces: per-spell `[iaus-fill] spell` line, `vetoBy[...]` and `bestDmg[...]` on the `[iaus]` line, `[iaus-gen] fight weights` once per fight. Action weights, curves and school weights untouched. Field: read the `[iaus-fill] spell` lines for the measured set, then watch the Destruction caster's order. Details: MAP "SPELL WORTH"; open items REVIEW-BACKLOG "fix/spell-worth".
- **2026-11-23 `feat/adopt-seats` (Harbinger ABI v46, branch `feat/seats-and-point` ch.8b; tier B; NOT merged, NOT field run; NO co-save, address-id, INI or ESP change; `native/APMF_API.h` byte-shared, mirrored from Harbinger `feat/seats-and-point` head 74a0e8b, md5 811ca57b8901d13defd225f50cdd238b; Opus review round 1 fixed):** (1) `HarbingerSeatsRow` is live: a Stagger / Disarm / TargetEffect / Paralyze row counts as seated when `APMF_ServeInfo::castSeats` has its `kCastSeat_*` bit AND `kCastSeat_TypeEquip` (`APMFBridge::CastSeatCoverage`, one CanServe dry run with `kIntent_None`, kept for the session, a 0 answer re-asked after 5 s, read only when `abiVersion >= 46`); below 46 (Harbinger 0.20.5) the static `kUnseatedRows` fallback is today's behaviour. Seated rows get the seated never-started window. No veto: every spell stays a candidate. (2) MFO owns "does it work on this target" for those four rows: `WillWork` judges the KEYED effect (`SpellArchetype::keyedEffect`) plus every level-capped effect, Disarm needs a droppable right-hand weapon on a non-essential target, Command needs a summoned target (Banish: conditions only). The keyed check answers No ONLY when no other unblocked hostile damage effect exists, never on an approximate row, and a random condition reads as pass; the level-cap rule stays above it. NO reach cap: the engine's `fCombatMagic*Distance` settings are margins added to other distances, not spell ranges (review F1), so the spell keeps its own reach. (3) `cast/NoEffect.cpp`: a cast of such a spell is read once, 2 to 6 s after its OBSERVED fire (`ComposedCast::ObservedAgeMs`); the keyed lasting effect absent (duration longer than age + 1 s, not concentration, no other hostile instant effect) or Disarm's right-hand weapon still in hand counts one ZERO reading; two zero readings from two distinct fires in a row hold the (spell, target) for the fight (a landed reading resets, an inconclusive one leaves the count), one `[noeffect]` WARN per zero reading. The pure rules are `SeatRows::Judge` / `Tally` (harness `SeatRowRules`). Not covered (listed): Stagger / Paralyze immunity the engine keeps in code (no readable bit), instant Stagger / Banish zero-effect (nothing readable afterwards), Banish's level cap (magnitude as level is not verified in the binary). Sim mirror items (tools/iaus_sim NOT edited): the keyed-effect and need gates in will_work with the "other working hostile damage effect" exemption; the two-zeros fight hold per (spell, target) with the reading window; seated vs unseated never-started windows by Harbinger ABI. (No reach cap to mirror.)
- **2026-11-19 `fix/unservable-claims` (field 11-19 Jesper "casts never get going"; tier B; NOT merged, NOT field run; NO co-save, ABI, address-id, INI or ESP change):** MFO claimed spells Harbinger seats no caster for (Turn Lesser Undead keys TargetEffect; Harbinger STATUS.md:669), so the claim was never asked CheckStartCast and its spell-gambit lock starved every other rule. (1) The one reader `HarbingerSeatsSpell` (`cast/Archetype.cpp`, table `kUnseatedRows`) exists but has NO caller: marth ruled against a veto and for a row proxy, which is BLOCKED (the row keys on the effect's own archetype / AV / hostile bit, which a proxy carrying the same effects keeps; Harbinger seat 0 never forces self on a HOSTILE effect, CastClassify.cpp:~778; needs a Harbinger brief). (2) CastOn's never-fired bound now covers every offense claim (was pure Script / NoRow), bounded by row (unseated / Script / NoRow: 4 s, held off every target for the fight; seated: 6.5 s, two consecutive failures per (spell, target)): the safety net. (3) `WillWork` judges a level-capped effect on its own (Turn Lesser Undead vs a level-30 foe = No). NEEDS FIELD.
- **2026-11-17 `fix/heal-timing` (field 11-17: "healing comes too late"; Opus diagnosis diag-heal-timing; tier B; NOT merged, NOT field run; NO co-save, ABI, address-id, INI or ESP change; `tools/iaus_sim` NOT edited):** the part of the late heal that is NOT class-specific (the Evoker's pick point is the school weight, left as designed). (1) BURST-AWARE: `Estimate::HitsToDown` (recipient health / the largest burst (one lap's gross damage) he took in the last 8 s, `Combatant::maxHit`) feeds `Facts::recipientHitsToDown`; `Cons::BoostRecipientDying` also fires at hits-to-down <= `t.dyingHitsToDown` (1.2) and for an ALLY under `t.dyingAllyHp` (0.25; the own-HP fallback was self only); `Cons::HealUrgency` is min(ttl / 10, hitsToDown / `t.urgencyHitsDiv` 3.0). (2) GROSS incoming: `Combatant::grossPerSec` (hits over the last 4 s / 4, heals NOT subtracted) joins `Estimate::IncomingOn`, so a heal stream no longer cancels the time-to-live; `lossPerSec` stays NET for its other readers. Source: the Fills hit sink now also records the hits a party member or the PLAYER took from anyone but the party and the player (gated by `bIausFillLoss`), `Fills.cpp` Pass::Unit turns them into per-lap gross samples (a lap with hit events counts for at least the attackers' own estimate of those hits). All windows and tunables are PLACEHOLDERS. Harness rows added (block 3b).
- **2026-11-17 `fix/style-before-entry` (Deck run 11-17: Adelinda never drew her bow; Cicero fought alone; tier B; NOT merged, NOT field run; NO co-save, ABI, address-id, INI or ESP change):** (1) the class ch.33 combat-style claim is filed BEFORE the ch.21 entry is requested (`APMFBridge::FileStyleBeforeEntry`, `apmf/StyleClaims.cpp`, called in `EngageOnSight.cpp` ServiceImpl just before `RequestCombatEntry`), so the controller the entry builds reads it; before, CombatScan's Want filed it ~4.7 s later and the controller kept DefaultCombatstyle for the whole fight (the class refused melee, the bow never came out). "Which style" = new `CombatStyle::ClassRestingStyle` (the resting stance, the #65 pick / his class's root T1, through the one class reader `ClassStyleFor` that `Want` now shares). A heavy-armor read still outstanding defers the entry one lap. (2) Others join via the fighter (marth 11-17): the in-fight join road admits a foe the joiner cannot sense (or that is past his reaction distance) when a TEAMMATE whose combat target it is senses it, inside the leash from the player; his reach is then the leash; the join line says `JOINS THROUGH TEAMMATE`. Engage-on-sight's own START rule is unchanged. Log: `[wstyle] ... FILED BEFORE his ch.21 entry`, `[engage-on-sight] ... JOINS THROUGH TEAMMATE`.
- **2026-11-17 `fix/field-1117-cast` (Deck run 11-17 Opus findings A2 / A6 / A7 / A9 / Cicero silver / Arch-Mage; tier B; NOT merged, NOT field run; NO co-save, ABI, address-id, INI or ESP change):** (A2) a heal claim on a recipient at FULL health with a cast "in flight" released only when the next fire is observed since the full mark (`HealHand::fullSince`, `HandFireSince`), as a TERMINAL full release, never keepSpell (`cast/HealRoad.cpp` `RecipientLost`): the standing claim no longer re-charges and re-fires ~1/s on a full recipient; D8 finish-first covers only the charge in flight at the mark. (A6) a Buff-kind self cast in the combat table with NO combat controller (ChooseBuffRoad = DirectNoCombat) is DEFERRED (transparent, logged `[buff] ... DEFERRED`) until his own combat starts, never the unanimated `self-stream` (`cast/CastOn.cpp` self fork). (A7 MFO half) a (spell, target) pair that closed UNFIRED is not re-filed for 30 s after 2 CONSECUTIVE unfired closes, heals exempt (`SubstrateTuning::kUnfiredBackoffMs` / `kUnfiredRun`, LABELLED PLACEHOLDERS; `APMFBridge::SubstrateUnfiredWithin`, `apmf/Substrate.cpp`) and an OOC substrate open toward an OCCLUDED recipient (own ray) is skipped (`cast/SubstrateRoad.cpp`). (A9) `NoteLifeState` ignores UNNAMED life states (the fork names 0-8; 9 is unnamed): no `DOWN (?(9))` line (`cast/CanAct.cpp`). (Cicero) the silver flip's likely path: a posture answer judged for ANOTHER foe (his current target not among the listed foes, `Generated::postureNoCurrentTarget`, `iaus/Generate.cpp`) is now UNKNOWN for the silver truth (`scheduler/IausSource.h` `UnholySilverEvaluated`), plus a `[silver] ... diag` line at each switch / switch-back (`cast/EquipSilver.cpp` `SilverDiag`). (Disengage) a heal that would go direct with no controller is deferred while a disengage runs (`cast/CastOn.cpp`). (Arch-Mage) `[cfc] ... OTHER FIRED` info line once per (follower, claimed, fired) pair in `ComposedCast::NoteObservedCast`. NOT DONE (REVIEW-BACKLOG "fix/field-1117-cast"): the animated claim road for a self-delivered AoE OFFENSE spell (Frost Nova), and the retreat self-heal substrate.
- **2026-11-16 `feat/conc-hand-cost` (ClickUp 1dfcuabd22x, post-T2; field 11-12 Auri; tier B; NOT merged, NOT field run; NO co-save, ABI, address or INI change):** a NEW IAUS consideration `hand_lost` (`Cons::HandLost`, appended). A CONCENTRATION buff or ward holds the left hand for the whole channel, so a bow, crossbow or two-hander is put away; the consideration prices that as the share of the kept foes' health his weapon would have dealt in the channel (mean 11.5 s) plus the redraw (0.65 s), a shape (never a veto: buff-then-bow stays possible, marth 11-12). Not applicable (bit-identical) for a fire-and-forget spell, a mage with no weapon, unmeasured damage and every other family. New snapshot field `Combatant::weaponLeftShare` (filled with the hit estimate). Every value a PLACEHOLDER for the sim (curve `c.hand_lost.py0..py2`, `t.concChannelSec`, `t.handRedrawSec`); `tools/iaus_sim` not edited. Field: watch a bow follower with a channelled buff; the `[iaus-why]` line shows `hand_lost`. MAP.md "HAND LOST".
- **2026-11-16 `fix/main-thread-id` (Deck field 11-16, Opus diagnosis agentlogs/diag-deck-load.md "thread 1364"; tier A threading; NOT merged, NOT field run; NO co-save, ABI, address-id, hook-seat, INI or ESP change; 1.5.97 / 1.6.1170 / 1.7.104 each verified on its own executable):** MFO recorded "the main thread" as the thread kDataLoaded arrived on. SKSE sends kDataLoaded from the engine's InitTESThread (disassembly of both SKSE builds, ENGINE_NOTES 0.55), so until the first player Update corrected it, the whole first kPostLoadGame of every session was judged off-main: a false `INVARIANTS #84 VIOLATED at ConcProxyLoadRepair` ERROR (7040 counted), `[loadout] reconcile is not on the main thread` (the spell deselect posted, the shield give-back skipped for a save taken mid-cast), LOTD's post-load supply read answered "not readable" and published zero counts until its next refresh, and any alias release posted instead of run in place. Nothing was written to a save by it. NOW: `MainThread::Install` reads the engine's own record (`RE::Main::threadID`, `Main +0x28`, stored by `Main`'s constructor on the WinMain thread that runs the frame loop), checks it against the owner thread of the engine's window, and refuses loudly otherwise (the id stays unknown, nothing guessed). The player-Update thunk no longer overwrites the id every frame: it checks it, says `first player Update on thread N: it is the recorded main thread` once, and a different thread is the ERROR `MAIN THREAD MISMATCH` (then adopted). `MainThread::NoteMainThread` and its SKSEPluginLoad call are gone. **Field check:** `[mainthread] main thread N (the engine's own record ...). This call (kDataLoaded) is on thread M: SKSE sends kDataLoaded from the engine's InitTESThread`, then on the first load NO `#84 VIOLATED at ... ConcProxyLoadRepair`, NO `[loadout] reconcile is not on the main thread`, then `[mainthread] first player Update on thread N`. REVIEW-BACKLOG MFO-B861: `fix/thread-seed-followups` removed the two private kDataLoaded-thread ids (the legacy CheckCast friendly-fire walk is now explicitly CLOSED, `kFriendlyFireWalkOpen = false`, behaviour unchanged, opening it is a separate decision; the fill probe uses `MainThread::IsMainThread()`; `[overlap]` counts main-thread-record mismatches). Harbinger (report only): `papyruscaller` has the same seed until the first load, `hook::OnMainThread` is unknown until the first frame.
- **2026-11-16 `fix/chase-waiver-veto` (ClickUp 1dfcuabd8fw, sim N6; tier B; NOT merged, NOT field run; NO co-save, ABI, address-id, INI or ESP change):** a chase-waived (held) foe past the cap is no longer vetoed by act.attack's range cap, so a circling dragon the player fights is no longer dropped (the pin lapsed when the decision went idle). `Iaus::ChaseWaived` (`iaus/Snapshot.h`) is the one reader of the rule (Candidates and the gambit PickFoe both use it); the range input scores a waived foe at the cap's edge: x = 1.0 on `RangeChase` (melee), `Tuning::waivedRangeX` 0.85 (PLACEHOLDER, 0.5 on the curve) on `RangeSpell` for a drawn bow / staff. Harness rows N6. Field: a held dragon past ~3000 u keeps an `[iaus]` act.attack decision on it. Open: REVIEW-BACKLOG (sim mirror, archers idle past 0.85 of the cap).
- **2026-11-16 `fix/main-thread-id` (Deck field 11-16, Opus diagnosis agentlogs/diag-deck-load.md "thread 1364"; tier A threading; NOT merged, NOT field run; NO co-save, ABI, address-id, hook-seat, INI or ESP change; 1.5.97 / 1.6.1170 / 1.7.104 each verified on its own executable):** MFO recorded "the main thread" as the thread kDataLoaded arrived on. SKSE sends kDataLoaded from the engine's InitTESThread (disassembly of both SKSE builds, ENGINE_NOTES 0.55), so until the first player Update corrected it, the whole first kPostLoadGame of every session was judged off-main: a false `INVARIANTS #84 VIOLATED at ConcProxyLoadRepair` ERROR (7040 counted), `[loadout] reconcile is not on the main thread` (the spell deselect posted, the shield give-back skipped for a save taken mid-cast), LOTD's post-load supply read answered "not readable" and published zero counts until its next refresh, and any alias release posted instead of run in place. Nothing was written to a save by it. NOW: `MainThread::Install` reads the engine's own record (`RE::Main::threadID`, `Main +0x28`, stored by `Main`'s constructor on the WinMain thread that runs the frame loop), checks it against the owner thread of the engine's window, and refuses loudly otherwise (the id stays unknown, nothing guessed). The player-Update thunk no longer overwrites the id every frame: it checks it, says `first player Update on thread N: it is the recorded main thread` once, and a different thread is the ERROR `MAIN THREAD MISMATCH` (then adopted). `MainThread::NoteMainThread` and its SKSEPluginLoad call are gone. **Field check:** `[mainthread] main thread N (the engine's own record ...). This call (kDataLoaded) is on thread M: SKSE sends kDataLoaded from the engine's InitTESThread`, then on the first load NO `#84 VIOLATED at ... ConcProxyLoadRepair`, NO `[loadout] reconcile is not on the main thread`, then `[mainthread] first player Update on thread N`. OPEN (REVIEW-BACKLOG MFO-B861, left alone on purpose): `CasterConsent.cpp` and `iaus/Fills.cpp` keep their own kDataLoaded-thread "main" ids (the legacy CheckCast friendly-fire walk never runs; the fill probe's at-event health is never read). Harbinger (report only): `papyruscaller` has the same seed until the first load, `hook::OnMainThread` is unknown until the first frame.
- **2026-11-16 `feat/perk-effects` (ClickUp 1dfcuabd2pk, post-T2 item 1; marth 11-12: "Perks are just one more thing that needs a weight" ... "it needs to read perks like potions and see how they affect the world"; tier A (a new main-built worker table + six new entry-point shapes on the verified HandleEntryPoint row); NOT merged, NOT field run; NO co-save, ABI, address-id, hook-seat, INI or ESP change; 1.5 / 1.6 / 1.7 one path, shapes decoded on all three):** the PERK-EFFECT READER. A perk is never read by name: the engine is asked what the follower's perks do to a real item (`HandleEntryPoint`, follower as owner): weapon damage per weapon kind (EP35), armor rating per type (EP85), spell cost and magnitude per school (EP38 / EP29), dual cast per school (EP75), block (EP39), plus a census of his perk entries and the actor values his perk abilities change. Built on the main thread, one follower per snapshot pass, read anywhere (`iaus/PerkEffects.*`, INVARIANTS #85). Wired: posture's existing perk share is now fed in game (curve still flat), NEW `spell_perks` boost on spell casts (PLACEHOLDER x1.15 at most), armor pick and weapon pick multiply the engine's answer in (`t.perkArmor` / `t.perkWeapon`, PLACEHOLDER 1.0). Log `[perk-fx]`, one table line per follower per change. DEV self-test `perk.effects_table`, harness batch "spell perks". The simulator is not edited and scores unchanged (`--compare` 0 changes); what its mirror needs is in `Docs/research/2026-11/perk-effects.md` section 9. Field: read the `[perk-fx]` lines for each follower against his perk list, then watch an armor / weapon pick and a caster's spell order. Open items: REVIEW-BACKLOG MFO-B860.
- **2026-11-16 `fix/alias-ops-main` (MFO-B859; marth: "absolute confidence in safety and stability"; tier A threading; NOT merged, NOT field run; NO co-save, ABI, address-id, hook-seat, INI or ESP change):** the quest alias fills and evictions no longer run on the AddTask worker. INVARIANTS #83 rule 9. (1) **What the engine does** (read on 1.6.1170, 1.5.97 and 1.7.104, ENGINE_NOTES 0.30 amendment 2026-11-16c): `TESQuest::ForceRefTo` holds the quest's alias lock, but under it it sets the reference's change flag, edits its extra list, adds and removes alias factions and spells, ends the actor's interrupt package and resets AI-process package state, and promotes / demotes the reference in the persistence manager. (2) **The alias op** (`Packages.cpp`): one closure per fill or eviction, with FormIDs, handles and the Packages generation, run on the main thread in a fixed order: the cast package's inputs, the fill(s) with the second fill's roll-back, `EvaluatePackage` in place (never resetAI), the concentration interrupt, the detach read-back. From the tick it is posted and lands on the next frame. The cast holder waits in Requested for a later tick's read-back (the old `kFillTimeout` bounds it, and a fill that failed on main releases at once). Loot travel and the retreat (their alias roads, used only when Harbinger is absent) return "posted". (3) **`ReleaseAll`** at kPreLoadGame, post-load and revert is unchanged: synchronous, on the main thread, same order. (4) **`LootTravelEvictIf` / `RetreatEvictIf`** test who holds the alias INSIDE the op (a worker-side test could miss a fill posted the same tick and leave him latched). (5) **Save and load:** the kSaveGame drain runs every queued alias op before the engine writes a record. A load bumps the Packages generation and clears the queue, so an op from the old world never runs. (6) **Run-time package references** (the Harbinger loot-travel / retreat packages, the errand work packages) stay on the caller's thread as one aligned 32-bit handle store, the type field is never changed off the main thread, and the cast package's inputs are written inside the op. **Field checks:** `[pkg] ... alias N filled NATIVELY on the main thread`, `[pkg] ... released (...) -- evicted (marker)`, no `[thread] INVARIANTS #83 VIOLATED at 'Packages::ForceRefTo'`, the `[overlap]` engine-write count 0. **Open:** MFO-B859 (a failed posted loot / retreat fill is not fed back to the worker, SEV-4. `Packages.cpp` is about 2900 lines).
- **2026-11-16 `fix/worker-writes-main` (stability audit agentlogs/stability-audit.md rows M2, M3, M5 and the MFO-B858 residue; marth: "absolute confidence in safety and stability"; tier A threading; NOT merged, NOT field run; NO co-save, ABI, address-id, hook-seat, INI or ESP change):** the AddTask worker no longer WRITES engine actor, inventory, caster, package or graph state. INVARIANTS #83 is extended (the rule, the hop's contract, the complete list of what still runs on the worker). (1) **`native/EngineOps.*`, the one road:** `Equip` / `Unequip` / `EquipSpell` / `DeselectSpell` / `DrawHands` / `EvaluatePackage` / `InterruptCast` / `Drink`. On the main thread (or with no pump: VR) each is the call it replaces. From the tick each is posted with FormIDs, re-resolved and re-checked on the main thread, in the order asked, one frame later. Every weapon, ammo and spell-hand equip (`cast/Equip.cpp`, `cast/EquipSilver.cpp`, `Loadout.cpp`), every `EvaluatePackage` in `Packages.cpp`, both potion drinks, the bDriveCaster probe and the power attack's graph event go through it or through `MainThread::RunOrPost`. Weapon equips moved too: the disassembly shows an unequip frees inventory list nodes on the calling thread for every form type (ENGINE_NOTES 0.30, amendment 2026-11-16b, all three executables). (2) **Items:** container takes are queued like corpse takes (`TheftGate::Take` / `QueueCopy`, any source); the carried-tome teach and the board's spellbook teach (the PLAYER's pack) run on the main thread, re-checked there. (3) **The board hotkey and the Field Orders power** no longer run their own AddTask closure: they record a request the next tick serves inside its body. (4) **M5:** the main-thread pump catches each closure's exception and keeps draining; each worker tick stage is guarded, and a stage that throws is said and stopped until the game restarts. (5) **Self-checks in `[overlap]`:** `engine writes off the main thread` and `worker-side writes reading their own live list` must both be 0; `EngineOps in place / posted / posted-but-not-run`; `closures that threw in the main pump`; `worker tick stages stopped by an exception`. BEHAVIOUR: the same, with every engine write one frame later than the decision. Differences that can be seen: a container take reads `queued to main` then `landed on main` and holds same-type takes for that frame, as a corpse take already did; a board teach assigns the spell to the row one drain (133 ms) after the click; the power attack's graph road (only where Harbinger does not serve the move) answers Fired before the graph has accepted the event, and a rejection is a WARN from the main thread; a posted equip of an item that left his pack in that frame is skipped and said (`[engine-op]`). Drinks, casts and equips animate as before (the same engine calls). NOT moved (Docs/REVIEW-BACKLOG.md MFO-B859): the quest alias fills and the package-form data writes in `Packages.cpp`. **FIELD CHECKS:** (a) `[overlap]`: both "must be 0" counts stay 0, `posted-but-not-run` stays small, no `[thread] INVARIANTS #83 VIOLATED` line. (b) no `[mainthread] a posted closure THREW` and no `[tick] ... THREW` line. (c) a fight: weapon swaps, off-hand holds, silver switch, spell hands, potion drinks (the drink animation and the `CONSUMED` confirm line), the stand-down after combat. (d) looting a chest: `[theft-gate]` lines read `queued to main` / `landed on main`, the item is in his pack, a looted upgrade is equipped. (e) a carried spell tome is learned (`[econ] ... learned spell`), a board teach consumes one book and the row shows the spell. (f) the board opens on the hotkey and on the Field Orders power. (g) `[engine-op]` lines: each one is a posted call that could not run; report any that repeats.
- **2026-11-16 `fix/worker-snapshots` (stability audit agentlogs/stability-audit.md rows P0, M1, M4, M6; marth: "absolute confidence in safety and stability"; tier A threading; NOT merged, NOT field run; NO co-save, ABI, address-id, INI or ESP change):** the AddTask worker no longer walks an engine inventory list or active-effect list. NEW INVARIANT #84. (1) **P0 probe, passive, always on:** the `[overlap]` log line, once per 60 s, says whether the worker tick ever ran while the main thread was inside the player's Update or an NPC was inside UpdateCombat (the question #74 left open), plus #84's two self-check counts. (2) **Inventory:** `logistics/InvSnapshot.*`. The main thread builds a value copy of each wanted inventory once per worker tick (the party and the player every tick, a container / corpse while a follower looks at it). About 120 readers read it through `InvSnap::Items(ref)`, which has the old map's shape. (3) **Effects:** `iaus/EffectMirror.*`, one mirror per actor (party, player, every high-process actor), SpellBook's foe mirror folded into it. (4) **The party's rule and the tick gate:** a tick runs only when the main thread has finished the build the previous tick posted, so it reads everything the last tick wrote or posted and no decision is ever made on an unread pack. The worker is paced by the main thread's frames. (5) **Self-checking:** every remaining live read names itself and is counted if it ever runs off the main thread. `[arrowprobe]` is removed. BEHAVIOUR: the same, with the inventory and effects read as of the start of the tick (at most one tick, 133 ms, plus a frame behind the engine). A container or corpse a follower looks at for the first time is judged one tick later. Closes the fix/loot-scan-perf SEV-4 and the fix/corpse-take-main F2 follow-up. OPEN: Docs/REVIEW-BACKLOG.md MFO-B858 (the worker-side WRITES, audit M2 / M3, are the next agent's). **FIELD CHECKS:** (a) the `[overlap]` line after a looting session and after a fight: `overlappedPlayerUpdate` and `overlappedNpcUpdateCombat` (0 = phased, anything else = they overlap), `live reads off the main thread` must be 0. (b) `[invsnap]` and `[fxmirror]` once per 60 s: `budgetDeferred` near 0, `worstAgeRead` at most 16 (a source), and `ticks skipped by the snapshot gate` in `[overlap]` a small share of `worker ticks` (each skip is a tick the main thread had not caught up with: one after every pause or load is normal). (c) no `[invsnap] the worker tick has been SKIPPED` line outside a real stall, and the `[overlap]` line's `snapshot build pass ... avg / worst` in microseconds (the main-thread cost of the design: report it if the average passes 1000). (d) no `[thread] INVARIANTS #84 VIOLATED` line. (e) looting, selling, potions, the equip declaration and AUTO casts behave as in 2.11.4.

- **2026-11-15 `fix/corpse-take-main` (the Deck looting freezes, freeze deep dive agentlogs/freeze-deepdive-report.md; tier A threading; NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change; 1.5 / 1.6 / 1.7 neutral):** every item transfer whose SOURCE is an actor (a corpse) now runs on the MAIN thread (`TheftGate::Take` queues it, INVARIANTS #83, ENGINE_NOTES 0.30 amendment): disassembly shows `RemoveItem` unequips a worn copy inside the call, on the calling thread (arrows and torches are detached from the corpse's biped right there, armor flags its 3D rebuild). The whole queue drains in one frame (no per-frame cap; an open inventory menu defers it a frame). The worker never waits: queued copies are not offered twice, their weight counts, and same-form-type decisions for that follower are held until the take lands (the guard-pending retry path, re-entered after 150 ms instead of the 1 s cadence), so a body with several kinds of loot takes a few extra short visits to strip. The equip of a looted piece runs right after its transfer lands. `[take]` lines: a queued take that could not run, a planned / moved difference, a worn-stack take, a take not landed after 5 s. FIELD: loot corpses that wear what the followers want (armor upgrades, an archer's arrows) with RaceMenu parallel morphing ON and watch for a freeze; read `[take]` WARN lines. The test-list mitigation (skee64.ini `bParallelMorphing=0`) is separate and still worth having.

- **2026-11-15 `fix/save-integrity-mfo` (dangling-state audit agentlogs/dangling-audit.md; tier A, a save-boundary engine write; NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change):** MFO's ConcProxy spells (0xFF, `cast/Direct.cpp`) no longer reach the engine's save. New `cast/ProxySave.cpp`: plugin.cpp's NEW `kSaveGame` case interrupts every caster channeling a proxy and keys every proxy effect to its source spell before the engine writes; the co-save callback checks (`[proxysave] co-save check ... CLEAN` or a WARN) and keys them back; `kPostLoadGame` (sync + first pump) clears a caster that points at a destroyed form (guarded, no dereference) and reports a destroyed effect spell. INVARIANTS #82. Field check: save during an ally concentration heal, expect `[proxysave] kSaveGame ... interrupted` + `keyed to its source` + `CLEAN`, and the heal continues after the save. Also found: the DEV-build QLastRiddenMount vptr write (11-12 16:21) is already fixed on main by the fork bump a63d5eb5 (fork 5f2a8197, member-call ABI), no MFO source change. Deferred: eviction marker save bloat MFO-B857 (needs a co-save id or an ESP ref).

- **2026-11-30 `fix/progression-auto-skill` (marth 11-30: "anyone with a class gets points", auto skill choice through IAUS, works with Sentient AI OFF; tier B; NOT merged, NOT field run; NO co-save (PRGN v8 unchanged), ABI, address-id or ESP change; replaces the 11-16 `feat/prog-class-weight` profile, `progression/ClassWeights.cpp` is retired):** Progression's auto skill points are scored by the pure IAUS header `native/iaus/SkillGrant.h` (host-tested in `tools/iaus_harness`). With the Classes add-on on for him, his EQUIPPED class is the base (its weapons, armor, cast rows per school, a casting or hybrid class's casting parents, sneak / steal / pick-locks skills); a class built from a hybrid parent (Jaqspur, Nightingale, Listener, Ebony Warrior) inherits its parents' schools at a fixed share. Mastered classes add a minor share and lean the base toward his true path. What he uses (weapons in hand or carried, armor worn, spells known) pushes a fitted skill. Everyone puts a minor crafting share into Smithing / Enchanting / Alchemy under base 50. Classes off = the Progression tab class's list plus crafting. **Picking a Classes add-on class now ENROLLS the follower in Progression** (the ordinary Enroll: unique base, eligible follower, skill baseline, native perk strip) and the next poll level-matches him once, as a first tab pick does. A follower who picked his class before this build enrolls on his next class equip. New Progression MCM toggle `bAutoPerks` (default OFF) spends perk points by the same weights, and spends craft points on the crafting trees even when every crafting skill is at 50. Every number is a labelled placeholder in `SkillGrant::GrantTuning`. Grant log line: `[prog] <id>: GRANT n auto level(s) = p point(s) by class "X", m mastered: Archery 34% ...`. Field: pick a class on a follower with no Progression class and look for `[prog] ... ENROLLED by his class pick`, then the level-match line and a GRANT line on the next poll.
- **2026-11-24 `fix/loot-native` F5 (marth: "Real events or the player moving through"; tier B; field-unproven):** the idle lift of a follower's own GATED records (`ClearGatesBy`, 4 idle ticks) is removed; a gate now also lifts when the player's step between two sweep samples crosses from the near side through the block point (`gatePassU` 150 / `gatePassRunU` 1000 placeholders, teleport / space change never lifts, pure `GatePassCrossed`).
- **2026-11-24 `fix/loot-native` (sim v4 loot findings N1-N4, N6; tier B; branch, not merged; field-unproven; NO co-save, ABI or address-id change):** coin dibs release on NEAR alone (6 s, no facing; `TierReleased`) with a rate-limited "still the player's" reason line; `gateReadmitMoveU` default 500 to 0 (a gate lifts on real events only); a real GATE is no stuck evidence and a repeat at a live gate gates the new target only; no ground closed on the SAME item is a stall strike, and an item deferred this tick is not re-dispatched this tick; every loot peek weighs carry weight like its take. N5 (guard answer) not touched.
- **2026-11-17 `fix/loot-gated` (deck run 11-17g: "basically all loot is ignored"; tier B; branch, not merged; field-unproven; NO co-save, ABI or address-id change):** GATED records no longer freeze loot. Review round 2: the gating follower's own position never lifts his record by `gateNearU`; `gateRepeatU` is the ONE stuck radius (`StuckAtOrigin.cpp`); a no-obstacle block is stuck evidence only when he closed no ground since his previous block (`NoteBlockGround`), and no ground across two blocks reorders the target like an actor block; the obstacle question is ONE reader (`FindGateObstacle`) shared by the probe and `Lockpick::DispatchGateDoor`. marth 11-17g scope correction: a 3 s Movement Blocked whose probe names no door or activator within 512 u of the block is a bump / repath, NOT a gate: `MarkGated` records nothing and the block is only stuck evidence. A block within `gateRepeatU` of the follower's previous block point is stuck-at-origin evidence, not a gate (`StuckAtOriginRepeatsBlock`; the stuck rescue now fires at 2 consecutive ends, `kStuckTargets`); a block more than `gateShortU` short of the target gates only that target (no cone); a record lifts on a FACT: the gating follower moved more than `gateReadmitMoveU` (500) from the block point, any party member or the player within `gateNearU` of the item (`GateReadmitSweep`), or the follower's idle reassess (`ClearGatesBy`). Guard answer prefetched at dispatch and retarget (peek), and a Pending answer at the arrival take with an ended CH19 leg drops to Holding so the same ref is re-pointed (he stays). All rows are `LootTuning` placeholders.
- **2026-11-17 `fix/loot-1117c` (deck run 11-17c findings F1-F5, plus the 11-17d off-class warning and the 11-17e museum deposit; tier B; branch, not merged; field-unproven; NO co-save, ABI or address-id change):** F1 a PENDING follower-level guard answer no longer drops candidates unseen: the service lap keeps the src=0 answer warm (`TheftGate::GuardKeepWarm`), an excursion scan that meets a Pending answer HOLDS the batch (`g_scanGuardPending`, bounded by `guardUnreadMaxSec`, loud when it ends it), the `[loot] cat=` line carries `guard=N`, and the three guard timers are `LootTuning` rows. Commitment: `batchHoldMinSec` (3 s placeholder) minimum dwell and ONE rescan before the release, no actor-blocked fallback (SortLootCandidates tier 2 already offers it; review). F2 the GATED cone (`gateConeDeg`, `gateBeyondU`) is tunable (45 / 1024, NOT widened), GATED logs the nearest door / activator / movable static within 512 u of the block, and a record is re-admitted by `gateReadmitSec` (0 = off) or `gateReadmitMoveU` (both default 0 = off, marth's "no timer"). F3 museum is free-tier (no player-dibs wait; only museum-needed items, crime checks unchanged). F4 `MarkTravelFailed` takes a REQUIRED reason and logs it (rate-limited per ref). F5 marth: loot excursions end and none start while the player or any party member is in combat (`LootPartyInCombat`, Scheduler::PartyCombat). Off-class weapon notice/penalty only when he carries no in-class weapon and has held the sword 3 s. Museum deposit: planner and transfer share `JudgeShip`, every skip and every zero-move names its item and reason. No team dispatch spread (not simple; see REVIEW-BACKLOG).
- **2026-11-17 `fix/field-1117-loot` (deck run 11-17 findings L1, L2; branch, not merged):** L1 a corpse of an actor that was HOSTILE to the player (read once at death by a TESDeathEvent sink in `TheftGate`, `WasHostileToPlayer`) no longer has its guard check barred in a town, the ownership / crime pre-checks stay (marth: "1, but still crime guard"); a corpse the guard still bars is barred PARTY-WIDE (`BarCorpse` / `CorpseBarred`, floor `LootTuning::guardBarFloorSec` 20 s, then while a guard still sees it, re-asked every 3 s), so three followers stop cycling to the same body. L2 a container's arrival is measured at its near face (`Lotd::WithinInteractionReach`, the LOTD crate's reader: `fActivatePickLength` + the base's smaller half-extent, same floor), and a 2nd consecutive no-progress "ARRIVED but drifted" is a stall strike (`g_farArrivals`). No co-save / ABI change. Field-unproven.
- **2026-11-14 release v2.11.2 prep (a REAL release, branch `release/2.11.2`, NOT merged, NOT tagged; docs and version stamp only, no native logic; needs Harbinger v0.20.2, ABI v45 unchanged; NO co-save, ABI, address-id or ESP change):** merged since v2.11.1: `fix/heal-claim-gates`, `fix/iaus-claim-thrash`, `feat/iaus-loot-paths` (thief need-steal `bIausThiefNeedSteal` default ON, museum drop-off first town errand, unowned corpse guard waiver outside towns, guard named in the log), `fix/loot-scan-perf`, `fix/sneak-release-hold` (opt-in `bStanceProbe`), `fix/caster-posture`, the final 2.11.1 tuning round and the tuner decision rules. Stamp (what `release.sh 2.11.2` phase 1 changes): `VERSION`, `native/CMakeLists.txt` project VERSION, `out/MCM/Config/MFO/config.json` "value" readout. The Classes add-on alpha v1.0.1 is unchanged and pairs with it.
- **2026-11-13 `fix/loot-scan-perf`:** one cell walk per follower per evaluation (was one per loot category), scanOne runs outside the cell lock; marth: "performance drops and stutters during looting". Field measure pending.

## ▶ DELTA SINCE THIS DOC WAS LAST REWRITTEN (2026-09-09)


- **2026-11-13 `fix/caster-posture` (field Deck 22:34-22:35, Opus diagnosis: Jesper the Evoker was handed a dagger by the posture layer mid-fight, ch.33 moved his combat style to Evoker_Melee, he closed 529->209 and went down; tier B; NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change; `Classes::Flag::kDamage` is compiled table data, never serialized):** (1) SPELLS STAY ON SPELLS: a casting class (`ClassGate::spellsOnClass`) with a kept offense / control spell he can afford gets NO melee or silver posture candidate that clears the class gate (`Generate.cpp` `Postures`, `CanCastOffense`; interim gate-the-source until the sim tunes a real "spells" posture candidate, which is NOT built); the dagger returns when the pool cannot pay or the book has none; a board equip gambit is a different road and still works; `kDagger` stays in `kMageSet`. Logged once per change (`[iaus] ... posture layer STAYS ON SPELLS`). (2) FIGHT END: `Actuation::StandDownCasterHands` (`cast/Equip.cpp`, called from `CombatScan.cpp` just before the stand-down `ReleaseForcedWeapon`, casting classes only, weighting road only) takes the held dagger out (queued, non-forced) and asks the hold's pre-fight weapon / shield back as a ch.17 placement (`ForcedHold::prevRight/prevLeft`, runtime only); the wstyle "held on the AI's own weapon" claim only exists under an equip order, which the gate above no longer issues for a caster. (3) CLOSE SPELLS (marth: "He shouldn't pick a close spell until he knows he can survive getting close"): `Reposition::CloseSpell` (touch, concentration, or range under `Estimate::StrikeDistance`) is refused for a casting class unless `Reposition::SurvivesClosing` (the TTL under every foe that targets him leaves `DeathWinFloor` at 0, the worth rule's own cannot-win line); `HandsRange` takes the range / back-off minimum from his ranged spells while a close one is refused. (4) DAMAGE CLASSES (Evoker, Warlock, Wizard, Arch-Mage = `Flag::kDamage`): `Decide` caps a buff's score at the best viable offense (not Occluded) on the board. The tuner constraint and the sim are NOT touched; the back-off minimum with concentration spells and the damage-class sim batch stay open.
- **2026-11-13 release Classes add-on v1.0.1 (ALPHA, GitHub PRERELEASE `classes-addon-v1.0.1`, marth 11-13 "If classes are tuned the alpha can get cut with that release"; own version line, stamp `CLS_VERSION_STAMP` 1.000 -> 1.001 in `MFO_GenerateESP.py`; NO DLL, co-save, ABI or MFO.esp change; not on Nexus):** needs MFO v2.11.1 + its tuning update files + Harbinger v0.20.1. Zip = `MFO_Classes.esl`, `SEQ/MFO_Classes.seq`, `MCM/Config/MFO_Classes/*`, `Scripts/MFOC_MCM.pex`. Archive: `releases/classes-addon-v1.0.1/` (MANIFEST + zip). T1 and T2 tuned, T3 and T4 untuned.
- **2026-11-13 `fix/heal-claim-gates` (field Deck 11-13, Opus diagnosis: Jesper's heal claims lived 3.5-9 s with no cast; tier B; NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change):** (A) the heal claim road's controller gate is now `ComposedCast::CombatAiLive` = `combatController && !combatController->inactive` (Harbinger ch.21 StartCombat builds the controller INACTIVE until the engine's detection activates it, so the behaviour tree built no caster); inactive takes the DirectNoCombat road and the `[heal]` road line prints `inactive=`. (B) a second-hand (right) heal recipient is QUEUED, not claimed, while the left hand holds a live heal claim (`HealRoadLap`, `[heal] ... QUEUED`). (D) `NeverFiredRelease` releases a heal held through an Occluded recipient after `kHealLosReleaseMs` (2 s of occluded time since the claim stamp, 8 x Harbinger's 250 ms LoS refresh) when no ch.24 approach stands and nothing charges (exit token `occluded`). Line-of-fire (C) is NOT done.
- **2026-11-13 `feat/iaus-loot-paths` fix batch (marth rulings 11-13; tier B; NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change; one new MCM/INI key `bIausThiefNeedSteal`, default ON):** thief need-steal is behind an MCM toggle (OFF = no need-steal at all; "Thief class always" when ON), arms only while sneaking, tests item kind before ownership, logs a skip once per ref. The LOTD museum drop-off is the first town event: no town errand is planned while a deposit is waiting. Outside a town, a corpse that carries no ownership is looted without the guard witness check (inside towns, and for any owned copy, every gate stays). The `[theft-gate]` guard line prints `guard=<ref>(<base>)`.
- **2026-11-13 `feat/iaus-loot-paths` (marth: looting replaced "sounds correct"; museum, crafting and town paths keep running; "A thief should consider stealing needed items depending on circumstances."; tier B; NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change; four new loot.* knobs):** PART 1 audit, no code needed: with Sentient AI looting on, `act.loot_museum`, `act.steal`, `act.pick_locks`, the always-on smithing-materials pass (`Category::SmithMats`, all three walks), the LOTD deposit (`PriorityDeposit`), the Errand smithing / museum trips and the sale holds (`Lotd::HoldFromSale`, `Errand::Smith::HoldFromSale`) all still run at their own positions (proof in MAP.md). PART 2: a Thief-line follower (his class ships an act.steal default) with IAUS looting on arms the existing steal road for an OWNED loose item he NEEDS (potions, lockpicks, soul gems; the same need score as an unowned item) when need minus a value-vs-bounty risk term clears `loot.stealNeedMin`; sneaking, `Steal::LooseBarred` and the witness pre-check (arrival and write) are unchanged and decide every real take. Knobs (PLACEHOLDERS): `stealNeedMin` 0.8, `stealRiskWeight` 0.3, `stealBountyPerGold` 1.0, `stealBountyRef` 500. Log: `[loot] ... thief-need plan / take / skip`.
- **2026-11-13 `fix/iaus-claim-thrash` (field: Jesper Evoker, Frost/Flame Cloak swapped the left hand 22 laps in 10 s with 0 fires, Frost Nova's self-stream held the left lock ~3 s; tier B; NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change):** `CanPreemptHand` fresh-incumbent guard widened from Offense-over-Offense to non-heal-over-non-heal (`cast/Hands.cpp`); `CastOn` self fork clears the hand lock after an instant self-stream apply (`cast/CastOn.cpp`). (3) marth's ruling "no spell that replaced an active buff is valid": a Buff / Ward is pruned on a target where, for any effect of it, the target has a live effect (any source, proxy casts included) with the same base MGEF, or the MGEF is flagged `kDispelWithKeywords` and shares a keyword with a live one (`SpellEntry::fx`, `iaus/SpellBook.cpp`, `iaus/Snapshot.h` `FxReplaces`), or the replaced buff's claim STANDS on a hand (`Actuation::CastClaimStandingOnHand`; `iaus/Candidates.cpp`, `[iaus] ... pruned on ... would replace`, `[spellbook] dispel-by-keyword` once per MGEF pair); back only when that one has run out. (4) marth 2026-11-13 "all effect spell detection": the same per-MGEF reader now covers FOES: a hostile spell with no instant effect (a pure debuff / control / damage-over-time, not a concentration stream) is dropped on a foe whose live effects (SpellBook's main-thread foe mirror, `WantFoeFx` / `FoeFx`, `Combatant::liveFx`) would all merely be replaced by it (`SpellEntry::lingerFx`, `FxAllReplaced`; `iaus/Generate.cpp` Offense / Control loop); stacking effects stay allowed. (5) A paced Refreshed lap of a live instant self-stream no longer preempts or locks. Self-stream Frost Nova is NOT rerouted to the claim road (separate round).

- **2026-11-13 `fix/loot-guard-gate` (field: corpse/container looting took nothing, Opus diagnosis; tier B; NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change):** the guard-gate verdict is read once per visit (`TheftGate` readAt), a Pending/Seen guard at corpse arrival is a WAIT (corpse kept, phase untouched, bounded by the excursion cap) and never "nothing to take" / DONE, the guard question is prefetched within 600 u, a ref another follower's slot is walking to is skipped (`busy=N` in the scan line), and the IAUS loot passes follow the no-dibs-first order like the rows.
- **2026-11-13 `feat/tuning-file` (marth: tuning results reach the game by replacing a text file; tier B; NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change):** `Data/SKSE/Plugins/MFO_Tuning/` holds one hot-swapped file per IAUS table (`<class>.txt` x38, `shared.txt`, `potions.txt`, `looting.txt`), the simulator's `--curve` / `--set` line syntax, checked every ~2 s on the worker at the top of `Scheduler::Tick`; no in-game surface. See MAP.md `iaus/TuningFile`.
- **2026-11-13 `feat/consumables` (IAUS uses food / drink and every effect; worth-the-gold gate; ClickUp 1dfcuabd2t0 + 1dfcuabd334; tier B; NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change):** marth: "For potions, it needs ot be calculated if using that potion is worth the gold cost of the potion, needed enough in that situation to win" and "Potions shoudl also read all effects, in fact food and drink as well". IAUS use reads every effect through the loot's shared `Logistics::ReadConsumable`; a restore food or drink is a candidate of `DrinkHealth/Stamina/Magicka` (named-form road), a food's buff effects join `DrinkBuff`; every drink candidate carries `Facts::consumableWorth` (need to win against gold value over his gold) for the appended `Cons::ConsumableWorth`, which replaces the fortify level gate. Low health still drinks the dearest potion. All numbers are `WorthTable` placeholders (iaus/ConsumableWorth.h). Out-of-combat food is NOT done (no OOC drink road takes food). Eating through EquipObject is unverified in the field (`[iaus] consumable ... eats`). Harness section 15. MAP.md "CONSUMABLES USE".
- **2026-11-13 `feat/iaus-loot` (IAUS-driven looting, ClickUp 1dfcuabd18f; tier B; NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change; new INI key `bIausLoot` default 1):** marth: "still find loot the same way we currently do, but then iaus what gets looted by current inventory". For a follower whose Sentient AI switch is on (under `bIausAvailable`), LootScan still finds the loot, his `act.loot_*` rows (except museum / steal) are SKIPPED in all three walks (Service rule walk, `RunExcursionScan`, `StripCorpse`) and `logistics/LootNeed.cpp` + the pure `iaus/LootNeed.h` pick the categories (best score first) and, for consumables, the items and counts: ammo need = class ranged kind + carried launcher (else sale gold), potions AND food from all effects (marth 2026-11-13 "Potions shoudl also read all effects, in fact food and drink as well"), poisons for weapon users (marth: "All our current lists allow it"), gear by the keep rules, valuables by gold vs weight. Theft gate / dibs / guard gate unchanged. All weights are labelled placeholders (sim later). `[iaus-loot]` log lines show each take / leave with reasons. Harness: `LootNeedScores`. Field test: switch a follower's Sentient AI on, clear a dungeon, read `[iaus-loot]`. REVIEW FIX ROUND (same day): food no longer makes a restore need and item / stock share one reader; no sale score without a sell road (Economy sells WEAP/ARMO/valuable MISC only), so a stocked follower leaves potions, unused ammo, ingredients; one inventory read per tick; the IAUS pass runs at the first skipped loot row; gem sell gambit and loose potions follow IAUS; soul gems carry a USE value while an enchanted weapon is below max charge.
- **2026-11-13 `feat/offclass-storage` (ClickUp 86e3t212u; tier A, a NEW co-save record `STOR` v1; NOT merged, NOT field run; no ABI or address-id change; ESP: MFO.esp gains the storage chest CONT `0x917`, persistent REFR `0x919` placed in an unchanged override of vanilla CELL `001052FD` (no new CELL)):** a weapon, shield or armor piece the sale path would sell that belongs to a class the follower MASTERED or one ahead of his class on his own tree line goes to the followers' OWN MFO chest instead when use-later beats sale-now by `iErrandMinSellGold` (placeholder), from anywhere (Papyrus RemoveItem moves, each confirmed by his own count, `Papyrus::DispatchMoveItem`), and comes back on a class change or when it beats what he carries. The chest (marth 2026-11-13, Q-S-13: "Give the followers thier own mfo storage they can access.") replaced the first build's player-home / interim-chest search and migration, which are removed. Review fix round: the scriptless chest receiver is bound before the VM dispatch (F1), retrieval uses the sale path's own keep gates (F2), load flags settle in a fresh 30 s window (F4), no confirm while an inventory menu is open and never a read of the shared chest (F5), cheap checks first (F7), a stored base is never replaced (F8). Known limit: two followers storing one base can swap instance data on retrieval. Classes off = no storing. INI `bOffClassStorage` (default 1). DEV self-tests `storage.*` (incl. `storage.chest_roundtrip`, a real dispatch both ways). Rulings marth 2026-11-12 / 2026-11-13 in `open-questions-for-marth.md`; design + evidence `Docs/research/2026-11/offclass-storage-design.md` section 0a; MAP.md "logistics/Storage.cpp".
- **2026-11-13 release v2.11.1 (a REAL release, not a prerelease: marth 11-13 "Go ahead and cut a release without classes. Considered a beta for iaus on the 3 main classes and auto. It's notes should also include the fixes since last release."; needs Harbinger v0.20.1, ABI v45 unchanged):** the first real release since v2.8.2, so its CHANGELOG block is cumulative over 2.9.0, 2.10.0, 2.11.0 and the 2.11.1 merges. Sentient AI (IAUS) is presented as a BETA for Melee, Ranged, Mage and Auto, credit to LandingCrew for the ideas. The Classes add-on (MFO_Classes.esl) is NOT part of this release and is not advertised: `release.sh` copies only MFO.esp and never the class ESL. The zip carries `SKSE/Plugins/MFO_Tuning` (hot-swapped tuning text files, `feat/tuning-file`), with tuned files for melee, ranged, mage and their `-off` tables and every other class file comments only. Also in: the Sentient AI switch working from the Logistics page, looting by need, consumables, off-class storage (co-save STOR v1, FLWR v6 and MCLS v2 unchanged), posture values. Not field run. Not posted to Nexus (the bbcode in `assets/nexus-description.bbcode` is refreshed for it).
- **2026-11-12 release v2.11.0 (Deck test PRERELEASE for the T2 field session, with Harbinger v0.20.0 ABI v45; NO new FLWR layout, MCLS v2 since 2.10.0, FLWR v6 one-way note carried over):** merged since v2.10.0: mage clothing, the mage buff loop fix, sight-wins buff release, the universal theft gate, act.steal and act.pick_locks, melee moves, G2 hide and G3 disengage, class aversion, the class add-on beta (packages, XP, Classes tab, MCM, defaults, dodge rates, school affinity, per class curves), the IAUS engine fills and pre-T2 tuning, and the fork RelocateVirtual fix. The classes add-on ships as its own archive (MFO-Classes-Addon-v1.0.0). Test list: `Docs/research/2026-11/in-game-test-list.md`. Not field run. Not posted to Nexus.

- **2026-11-12 `feat/school-affinity` (school affinity, tier B, NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change):** a spell's school (costliest effect's MGEF Magic Skill, `SpellEntry::school`) is weighted by a smooth wave over the school circle (`Core.h kSchoolCircle`, one array to reorder) from the equipped class's `ClassCurves` row (`schoolPeak`, `schoolFloor`, `schoolShape`), plus a bump from each MASTERED casting class at its own peak (`schoolMasteredBump`, clamped at 1.0); Arch-Mage is flat by rule. A multiplier in `Score.cpp`, never a veto. Shipped flat (floor 1.0, bump 0): every score bit-identical (harness `SchoolAffinityRows`, sim `--compare` 0 changes); the values come from the sim batch. See MAP.md "THE PER-CLASS CURVE TABLE".
- **2026-11-12 `feat/oracle-gap` (the tuning PIPELINE closes on the oracle, the logistics world, batch 3 and part C; Opus author; NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change). IN-GAME CHANGE (review F2): posture scoring moves for four classes, the values written in `iaus/ClassCurves.cpp SeedSearchedValues` (ranged / archer / evoker `equip.crossover`, evoker `trade.w` 2, healer `ranged_dist.w` 0.5); native also appends two Cons (`BoostBuffThreat`, `BoostPosturePerks`, both shipped flat 1.0 = bit-identical) and a Snapshot field (`PerkRead`, not filled in game), and `ClassCurves.cpp` gains one comparison (F7). Every other row scores bit-identically:** review F7 / F8 fixed; driver stages `edge` (x4 / x0.25 past an accepted edge value) and `gap` (per-class subject-only oracle gap on every world, divergences classified a/b/c/d, a bounded (a) search, ledger rows); `--for-class <slug>` is the one command for a new or changed class; the LOGISTICS world (`Logistics.h`, `--logistics`, driver stage `logistics`): today's loot rules against a loot oracle on a built-in fixture, ready for the post-T2 IAUS loot scorer (lists refused until the extractor carries containers and weights). Doc `iaus-sim-v2.md` section 34. Review round (7e883a9a): the logistics baseline mirrors native (no bow gate, per-source drain, the ammo sale), gap search judges in-range and widened values apart and runs before floor / rating / recalib. BATCH 3 (section 35): the archer posture edge and the buff foe term: sim switches `--ranged-perks` / `--point-blank` / `--draw-spoil` / `--buff-dur real`, `--posture-report`, native `Cons::BoostBuffThreat` shipped flat (bit-identical), driver `--sim-flags` / `--knobs`. Rulings applied (ab4ebe0f): ranged 0.1575 / archer 0.1125 / evoker 0.1125 crossovers, evoker trade.w 2, healer ranged_dist.w 0.5 written. PART C: `--ranged-perks` default ON (bug fix), `--foe-styles` (CSTY fallback), `--space R` (interior cells are rooms), `Snapshot::PerkRead` + `Cons::BoostPosturePerks` (flat), named sanity cells (`extract_world --named`, `--named-follower`). Section 35.7-35.9.
- **2026-11-12 `feat/class-tuning` (the per-class tuning's STRUCTURE; Fable author; sim, dash, docs and `iaus/ClassCurves.*`; NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change; NO tuned value yet):** (1) every curve is searchable per class: Piece points (`px<i>` / `py<i>`), per-class consideration weights and family weights (card I8's shape, `ClassCurves::Row::weights` / `families`), shipped rows unchanged and bit-identical; (2) a potion's worth is measured over a chain of fights per world (Q-potion-value: `PotionWorth.h`, `potion_worth.py`), replacing the fixed 2.5 / potions rate; (3) the gate rule is many-seed (Q-gate-rule); (4) `tools/iaus_sim/tune_driver.py` runs the whole tuning unattended and resumable, proven on a smoke run; the full run is NOT made (a cheaper agent runs it from the runbook, `iaus-sim-v2.md` 33.4, and stops on the listed open decisions); (5) finding: the Knight guard floor on LoreRim is 63.1% as shipped (48 seeds) once the list's combat mods are in the world, over marth's 60% (the 57.3% of the sim batch came from a list copy without its `combatmods.json`); the rest after a hold is the largest cause of unguarded blows on every world; (6) the sim-batch review's SEV-4 / SEV-5 findings in `edge_search.py`, `Results.h` and the dashboard Trend are fixed. Doc: `iaus-sim-v2.md` section 33.
- **2026-11-12 `feat/buff-potions` (ClickUp 1dfcuabd18f; marth: "use mfo_items.json to add all valid potions to the weighting"; NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change):** (1) PATCHER: `mfo_items.json` schema 2, an `fx` list on every non-food non-poison potion (resist fire/frost/shock/poison/magic, fortify health/stamina/magicka/skill/attack, regen, invisibility, water breathing, cures; kind, magnitude, duration read from the MGEF archetype and actor value); the DLL still reads schema 1 and falls back to the potion's own records for an uncatalogued form (`logistics/PotionFx.cpp`). (2) SNAPSHOT: `Kit::buff` per kind (count, best potion, live), `Combatant::incomingAv` (the element a foe's spell hits with). (3) IAUS: `Family::DrinkBuff` + `Cons::BuffThreat` / `BuffStealth`, drunk by IAUS-only `act.drink_buff_potion` through the restore potions' own EquipObject road; resist kinds against the incoming element, fortify as a fight opener, regen when low, invisibility on stealth intent; every number is a labelled PLACEHOLDER for the sim search (Q-potion-value). (4) `[iaus] buff-potion` log per pick, paced. DEV self-test `buffpotion.resist_scores`, harness batch 14. Open: cures and water breathing have no consideration; the foe element misses enchanted weapons, shouts and innate attacks. MAP.md section 11 "BUFF POTIONS".
- **2026-11-12 `feat/sim-batch` (the sim batch; Fable author; sim, dash, docs and ONE native value file; NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change):** (1) the three tree-OFF base cells are in the lab (`melee-off` / `ranged-off` / `mage-off`, line Base; `--classes beta1` = 15 cells, `beta1-tree` = the old 12). (2) Dash: Gap and Trend fill in every class report run (a per-class oracle gap pass; ledger groups mapped to slugs), column 3 is Rating (Tx) on a shared 40-cell battery; results schema 2 (main's dash reads it, its `--json-check` does not). (3) `--decline`: health-decline curves, the "too late to drink" share, the drink record. (4) `tools/iaus_sim/edge_search.py` (per-class / wide / global / gates / floor, one dash JSON per sweep) and `const_probe.sh`. (5) NATIVE: `iaus/ClassCurves.cpp` ships marth's FIXED School Circle shape (floor 0.35, sharpness 1.5, mastered bump 0.15) on the 14 home-school rows; `ClassCurves.h` comments only. (6) Lab corrections: armor by the class card (Mercenary line light, heavy cuirass never dodges), potions restore over time, the list potion ladder holds restore potions only. RESULT of the edge-number search (drink curves, touchSpentSec, Knight boost and line; 1236 values on three worlds): NO per-class value passed every gate, the shared curves ship. Closest: Warrior stamina-potion midpoint 0.15 (+0.29 J on 96 fresh seeds, fails the six-seed 31.11 gates). Measured and reported, not changed: `Tuning` momentum 1.0 / power cooldown 5 / posture momentum 2.0 beat noise; the Knight guard floor is 67.5% on the built-in world and 57.3% on LoreRim as shipped; the School Circle costs the Healer about 3.9 J as shipped in the lab. Gate rows now: 12 classes 79.33 / 76.94 / 76.98, 15 cells 78.54 / 76.35 / 76.43. Everything, with the HANDOFF for the per-class curve tuning: `Docs/research/2026-11/iaus-sim-v2.md` section 32.
- **2026-11-12 `fix/classes-need-harbinger` (marth Q-classes-need-harbinger "deny startup of classes"; tier B, NOT merged, NOT field run; no co-save, ABI or address change):** `Classes::Active()` now also needs Harbinger acquired at ABI >= 45 (`classes/Presence.cpp`, decided once at kDataLoaded; `APMFBridge::Acquire` moved before `Classes::OnDataLoaded`). Absent or older = one ERROR line, one in-game notification, class writers refuse, stored MCLS kept and written back unchanged.
- **2026-11-12 `feat/class-curves` (per-class curves, tier B, NOT merged, NOT field run; NO co-save, ABI, address-id or ESP change):** `iaus/ClassCurves.h/.cpp` = one table row per class (35, plus the 3 tree-OFF base classes as their own rows) holding curve overrides (`Profile::curves`, read by `Score.cpp`) and the class edge constants (`drinkHealthLine`, `touchSpentSec` on `ClassGate`). Shipped rows override nothing, so every score is bit-identical (harness + sim `--compare` 0 changes); the values come from a sim search (`tools/iaus_sim --curve <class>:<family>.<cons>.<param>=<v>`). Card I8's `BumpRow` is NOT wired (it changes scores). See MAP.md "THE PER-CLASS CURVE TABLE".
- **2026-11-12 `feat/iaus-pre-t2` (pre-T2-session IAUS changes, tier B, NOT merged, NOT field run; NO co-save, ABI or address-id change):** (1) the Step family weight 0.9 -> 1.197 (tuning round, all three 31.11 gates pass); (2) H4 range from the SHORTEST equipped spell of one delivery type over both hands, touch + distance = the distance range unless the touch spell is the better cast, then in and out (Q-I-2); (3) the Knight line (Knight, Great Knight, Ebony Warrior) guards under taunt: with two or more taunted foes on him the Block is generated without a seen swing, outranks his blows, and a standing guard renews without the row cooldown (Q-S-5; sim: 70% of blows landing under taunt meet the guard, gates hold); (4) aversion comes only from an EQUIPPED Conjurer / Healer, Dragonborn's mastered passives give none (Q107). Field steps: test list T2 3b and 6b, Part 3b 24f. Details: iaus-sim-v2.md 31.12, REVIEW-BACKLOG MFO-B845..B848.
- **2026-11-12 `feat/dodge-rates` (Q-S-3, tier B WITH a native change: `apmf/StyleClaims.cpp`, `classes/Package.cpp`, `classes/Classes.h`; Opus-reviewed, review fixes applied; NOT merged):** class CSTY Avoid Threat is SET per class in `MFO_GenerateESP.py` (`CLS_AVOID_THREAT`, `AVOID_THREAT_VANILLA`, `AVOID_THREAT_BOW_BOOST`), marth's final numbers: every class 0.20, Mercenary 0.35, Blademaster 0.50, Living Legend 0.55, Thief 0.25, Master Thief 0.30, Knight line 0, ranged stance +0.10. HEAVY ARMOR never dodges: zero-avoid twin CSTYs + `apmf/StyleClaims.cpp` claiming the twin while a follower wears a heavy cuirass (native change, tier B). Living Legend's "dodge only when his block does not" is card H8's requirement (unbuilt). `MFO_Classes.esl` regenerated (other plugins byte-identical), audit PASS (twin checks added); the sim mirrors the table (heavy armor not modelled), baseline re-baselined; test steps 24x and 24x2.
- **2026-11-12 `feat/iaus-sim-t2` (T2 batch S, the sim; Fable author; lab and docs only, NO native/ change; NOT merged):** every OPEN cell of the Sim column in `t2-manifest.md` is modelled in `tools/iaus_sim`, each behind its own switch, ON by default: the feet stop is gone (Q-SIM-5), class packages (ch.18 window, ch.23 leash, the engine's own power attacks), dodge, H2 aversion, the H5 miss budget, the held guard, H4 range, the Mercenary back-off, the hidden step, C13 as built, unweighted spells, G7 reanimate (table rows), the G13 / G14 witness pre-check (`--steal-lab`) and a disengage usefulness report with marth's D&D variant (`--disengage-report`, `--disengage-dnd`). `--t2 off` reproduces the lab of section 30 draw for draw (Beta 1: 78.11 at g3, 76.69 at `--stealth off`). New baseline: 79.52 and 77.44 (77.64 for the game as shipped). No curve was tuned: the handoff for the tuning round is `iaus-sim-v2.md` 31.11. Findings in 31.4 and 31.9, questions Q-S-1 to Q-S-12, backlog MFO-B833 to B835 (B783, B784, B785, B788, B827 closed).
- **2026-11-12, BATCH L (`feat/batch-l`; cards G13 act.steal, G14 act.pick_locks, G16 off-class weapon; tier B; NOT merged, NOT field run; NO co-save, ABI or address-id change):** new `logistics/Steal.cpp`, the one
  witness pre-check (follower sneaking, no guard, every non-teammate actor in the witness radius senses neither the follower nor the player (sound included), the owner out of sight; any hit or unreadable answer = the take does not
  happen, no refund; Pickpocket is cut). `act.steal` takes OWNED loose items; `act.pick_locks` opens nearby locked chests, and an OWNED chest too when the steal witness check passes (Q-L-6, follow-up branch `feat/owned-pick`, marth 2026-11-12: its loot-kind contents are then taken as a steal, each batch re-proved on main; doors never; normal looting still never takes an owned copy); the Thief line gets them (and Sneak) as
  logistics defaults on first equip. G16: with the tree on, a restricted class never wields an off-class weapon while it carries an in-set one (ch.17 per-item deny); with none it may, the player is told and damage is halved
  (new perk `MFOC_OffClassHalf` in the regenerated `MFO_Classes.esl`). Field steps: `in-game-test-list.md` "Batch L". Defaults: open questions Q-L-1..Q-L-6. Backlog MFO-B810..B813.
- **2026-11-12, T2 BATCH I (`feat/batch-i`; NOT merged, NOT field run; one commit per item).** Seven items, MFO only, no co-save / Vocabulary /
  ABI change. **(1) H4 spell range:** `iaus/Reposition.h` derives the distance from the spell in his hand (touch / cone x0.8, aimed or lock-on
  x0.9 of the furthest range, Self blast x0.8 of its area); `apmf/RangeApproach.cpp` closes with ch.24 (X = foe, R = that range, Hold) behind
  `[Debug] bIausSpellRange` (default ON); a mage inside 0.4 of an aimed spell's range gets a `BackOff` candidate (H3, below). **(3) Mercenary
  back-off:** two or more foes pressing him -> the same `BackOff` family (Knight and Warrior keep no way out). `Concealment.cpp` gained two
  kinds of short H3 run, `BackOff` (no deny, the scan keeps running) and `Step`; both ride `act.disengage` with the kind in the action
  parameter and follow `bIausHideRoad` (default OFF). **(2) C13 free stealth entry:** `classes/StealthEntry.cpp` counts fights in the
  EXISTING MCLS counters (`thiefFights` / `masterThiefFights`, no layout change); on the guaranteed fight (Thief 1 in 5, Master Thief 1 in 3)
  a foe the engine has no verdict on is read as unaware until a foe's own group record has him, his first blow, or the fight's end; every
  other fight is the engine's own detection, untouched. **(4) Block + power attack in IAUS (MFO-B800):** `Family::Block` is generated for a
  class whose table carries the Block row, behind the ch.31 road, with the held-guard gate (`Snapshot::guardHeld`); the power attack already
  rode `act.power_attack` with the shared cooldown. **(5) G18 hidden step:** hidden with no blow ready, `Family::Step` walks him quietly
  toward a foe that does not detect him (blade: into reach; bow: to a line of fire) and stops the moment any foe has him. **(6) Unweighted
  spells (Q91):** `Prune::Drop::Unweighted`, a spell whose every effect is Script / a scripted spawn / an unknown archetype is never an IAUS
  candidate (one `[spellbook]` line per spell). **(7) Teach Spells page** on the Classes tab for casting classes, filtered by
  `SpellBook::WouldWeigh`; consumes the tome through the existing teach edit. Test steps: `in-game-test-list.md` "T2 batch I". Questions
  Q-I-1..Q-I-8. Backlog MFO-B820..B826.

- **2026-11-11, THEFT GATE (`fix/theft-gate`, ClickUp 1dfcuabczbg, SEV-1: a v2.8.1 player got 5 g theft bounties in Whiterun from follower
  looting and the guards attacked; merged to main 2026-11-12 (9414150), NOT field run).** New `logistics/TheftGate.cpp`. (1) Bar all stolen (marth): a follower never takes
  an item copy owned by anyone but null / the player / PlayerFaction / his own side, from any source (per-copy ExtraOwnership, else the
  container's owner; the xList is passed to RemoveItem). (2) Interim, until the culprit is found (marth): no take of any kind while a guard can
  see the follower or the item (`TheftGate::GuardInterim`). (3) Door / furniture: a door that is a crime to activate (locked, or the engine off-limits test) is closed to errand and loot legs, off-limits smithing stations are skipped, the stuck-at-origin rescue never opens an off-limits door. Proof lines `[theft-gate]` plus a 3-action ring after every
  `[crime-probe] BOUNTY UP`. The culprit is still not pinned (RE note: vanilla trespass 5 g, probably a teammate opening a locked owned door or
  using owned furniture; marth suspects a crime-altering mod). Test step: `in-game-test-list.md` "Theft gate". Backlog MFO-B790...
- **2026-11-11, MELEE BATCH (T2 batch M; `feat/melee-moves` on top of `feat/g7-reanimate` + `feat/class-aversion`, Harbinger
  `feat/melee-moves`; merged to main 2026-11-12, NOT field run).** One paragraph per item.
  **Item 1, Block (Harbinger ABI 43).** New gambit action `Block` (`act.block`, APPENDED): the follower holds his guard up
  for `[Evaluator] fBlockHoldSeconds` (2.5 s). Harbinger's ch.31 `kCombatMove_Block` raises it by the engine's own block
  action and denies his own offense and the engine's own release for the window. `apmf/BlockClaims.cpp` (new), a handler
  in `cast/Fire.cpp`, the board row with a cooldown cell, and the Knight / Great Knight default row
  `Foe: Targeting me (melee) -> Block` with a 4 s cooldown. `APMF_API.h` mirrors Harbinger's v43 byte for byte.
  Sentient AI followers do not block yet (MFO-B800). Questions Q-melee-1 and Q-melee-2. Test steps:
  `in-game-test-list.md` Part 3d. Backlog MFO-B800..B802.
  **Item 2, Power attack (Harbinger ABI 44).** `act.power_attack` in reach now asks Harbinger for the engine's real power
  attack (ch.31 `kCombatMove_PowerAttack`: his own power entry, started by the engine's start-of-attack action, so the
  hit has power damage and the stamina cost). The road before (the animation event `attackPowerStartInPlace`) stays
  behind `[Debug] bPowerAttackEngineRoad = 0` and for a Harbinger older than ABI 44. Every swing logs
  `[power-attack] ... road=harbinger|graph`. The outcome is asynchronous (`[combat-move] ... power attack ...`).
  Question Q-melee-4. Test steps 24q, 24r. Backlog MFO-B803.
  **Item 3, power-attack floor: already built, no code.** The batch asked for a Harbinger ch.18 "Normal share max" so
  the Warrior gets a power-attack FLOOR. That is ch.18's `powerShareMin` (ABI 34), live in Harbinger since v0.18.0
  (`core/AttackSelect.cpp`: Normal is denied while his measured power share is below the minimum), and MFO already
  declares it: `classes/ClassTable.cpp` gives Warrior, Champion and Living Legend a floor of 0.40 and
  `apmf/AttackMix.cpp` files it. The manifest row (gap G-H2) was written from the 2026-11-08 draft, where the floor
  was observe-only. Nothing changed in either repo. Question Q-melee-5. Test step 24s.
  **Item 5, combat style through Harbinger (ABI 45).** Finding: `CombatController::combatStyle` is a cached copy the
  engine reads only to score equipment, so MFO's own write never applied a class style's movement and attack fields.
  Harbinger's new ch.33 `kIntent_CombatStyle` answers the engine's own read of the style instead. MFO files one claim
  per follower (`apmf/StyleClaims.cpp`, new; `CombatStyle::SnapshotStyleDesires`): the equipped class's own style
  ACTOR-WIDE (strict class style, tree ON), an MFO stance style for the equipment choice only (the old reach).
  `CombatStyle::ApplyTick` writes nothing when Harbinger serves ABI 45; its write stays as the degrade for an absent or
  older Harbinger. A class follower now really fights by his class's style: a behaviour change to look at in the field.
  Question Q-melee-6. Test steps 24t, 24u. Backlog MFO-B804, MFO-B805.
  **Item 4, dodge: no separate facet built; the road is the combat style facet.** The engine's own side step
  (CombatBehaviorDodgeThreat) rolls against the style's `avoidThreatChance`, read through `Actor::GetCombatStyle`
  (condition function AE 47801 -> accessor AE 50706 -> 38536), which Harbinger's ch.33 now answers for an actor-wide
  claim. Ultimate NPC Dodging scores from the same style fields. So a class style with an Avoid Threat chance is the
  list-agnostic dodge: the vanilla side step without a dodge mod, the framework's own dodge with one. NOT done: every
  melee class CSTY has `avoidThreatChance` 0 (`MFO_GenerateESP.py` `CLS_CSGD[1]`), so the Mercenary does not dodge
  until that value is set (MFO-B806, an ESL generator change outside this batch's files). No Harbinger ABI number was
  taken for a dodge. Notes: Harbinger `Docs/research/melee-moves-re.md` "DODGE". Question Q-melee-7.

- **2026-11-12, MELEE BATCH FIX ROUND (`feat/melee-moves`, after the Opus tier-3 review of Harbinger 6f8f156 / MFO 88777f7 and
  marth's 11-12 answers; NOT merged, NOT field run).** F1 (SEV-2): the same one-handed weapon in both hands no longer passes
  the block hands test (it made Left Attack a left swing), in MFO and Harbinger. F2: while his guard is up MFO skips his own
  attack, power attack, bash, taunt, cast and equip rows transparently; a guard is renewed at most once and is followed by
  1.5 s of rest; a Block row added on the board starts at 4 s (Q-melee-8). F3: MFO asks Harbinger once per load whether it
  serves the block and the power attack on this game; unserved = Block unavailable, power attack on the animation road
  (Q-melee-9). F6: no new raise is asked for mid-attack. marth: Ebony Warrior gets the Block row (Q-melee-2), a refused
  power attack gives its cooldown back (Q-melee-4, `Cooldowns::Forget`), the Mercenary's class style has Avoid Threat 0.3
  (Q-melee-7, later a per-class table by Q-S-3, see the top entry; `MFO_GenerateESP.py` `CLS_AVOID_THREAT`, `MFO_Classes.esl` regenerated, audit PASS). Harbinger side: the
  combat style slot table reads under a per-slot sequence (F5) and the engine refresh's threading argument is written
  down, with its one unproven part (F4). Test steps 24v to 24y. Backlog MFO-B807, MFO-B808; B802 and B803 closed.

- **2026-11-11, MOVEMENT BATCH (`feat/g3-disengage`, Harbinger `feat/h3-disengage`; NOT merged, NOT field run).**
  Card H3: `apmf/Disengage.cpp`, the disengage drive (Harbinger ch.24 on a point with the hold bit + a ch.7 Offense
  deny). Card G3: `Concealment.cpp`, a sneak class a foe has found runs to a point no foe can see (MFO's own rays,
  `Sightline::PointSeenNow`) and crouches there; IAUS family `Disengage`, `act.disengage` (IAUS-only), switch
  `[Debug] bIausHideRoad` (default OFF). No ABI change: ch.24 on a point (v39) was already on both mains. Harbinger
  side: the anchor leak Q92 is fixed at its source (a held holder's substrate group is never merged into a real
  fight) and a passive gait probe answers H3's open facing question. Seams to G2 Layer 1 and the limits are in
  `Docs/research/2026-11/g3-disengage.md`. Fix round (marth 2026-11-11): merged with G2 Layer 1; the hide run ends when the
  engine says no foe detects him and G2's hold / sneak attack follows (stance held, MB5); non-sneak classes FLEE and heal
  instead (any follower, class tree on or off; fix/classless-flee); the cooldown counts from the end; review fixes. Test steps: `in-game-test-list.md` "Movement batch".
  Re-review round (2026-11-11, marth "wouldn't it be non offense cast"): with Harbinger ABI 40 (`feat/ch7-hostile-offense`,
  Offense means hostile) the FLEE denies attacks and hostile casts only, so his heals land (below ABI 40 it files no ch.7
  deny and says so once); the hide run denies attacks and every cast (Offense | Cast); G2's hold releases its ch.7 deny while
  MFO's own cast claim is delivered; the hidden end reads his current foes each lap and needs two hidden laps in a row.
  Backlog MFO-B759..B762. NOT merged, NOT field run.


- **2026-11-11 `feat/g7-reanimate` (class card G7, corpse target / reanimate; on top of `feat/class-aversion`; tier A on the
  Harbinger side, `feat/ch8b-dead-target`, ABI v42; NOT merged, NOT field-run; NO co-save change, NO new INI key in MFO).**
  New gambit condition `cond.corpse_within` ("Corpse: Within", units): true when a dead, non-teammate humanoid lies in
  range. On a "Cast at target" row with a Reanimate spell that corpse is the cast's target. The pick (`cast/Corpse.cpp`,
  a main-thread mirror) skips a corpse the spell cannot raise (G10 `WillWork`) and takes the highest-level one left. The
  cast is the existing animated buff claim, and on Harbinger ABI 42 the claim NAMES the corpse (`kCastFlag_CorpseTarget`):
  the engine's own reanimate cast is aimed at it, and only if the engine's own test accepts it. RE result: ch.8b did not
  serve a dead target (the Reanimate caster was never seated and searched for the highest-level corpse itself), so
  Harbinger gained two seats on that caster. On an older Harbinger the claim keeps target 0 and the engine picks its
  own corpse, as before. Not converted: the Necromancer default row (stays a `todo.*` placeholder). Not modelled: the
  sim. Local MSVC build green on both repos, harness and sim CHECKS pass. Test steps: `in-game-test-list.md` Part 3c
  (24g-24l). Backlog MFO-B766..B771. Defaults taken: questions 102-104 in `open-questions-for-marth.md`.

- **2026-11-11 `feat/class-aversion` (class card H2, "less likely to be targeted"; on top of `feat/g3-disengage`; tier A on the Harbinger side, `feat/aversion`; NOT merged, NOT field-run; NO co-save or Forms change; `APMF_API.h` mirrored at Harbinger ABI v41):** a managed follower who carries the Conjurer or Healer class passive gets a Harbinger ch.32 aversion claim (`apmf/AversionClaims.cpp`, new): weight `fAversionConjurer` / `fAversionHealer` (default 0.25 since 2026-11-12, Q93), the EQUIPPED class only (a mastered, unequipped passive gives none, Q94; branch `fix/aversion-tune`), the larger of the two. Harbinger does the rest at the engine's target selector (when a foe's pick lands on him, the engine's next best valid target is answered instead in that share of 6 s windows; never when he is the only valid target). MFO touches no foe and no target. Released at weight zero (class unequipped, classes off), death, dismissal, add-on inactive, `bClassAversion=0`, load. Harbinger absent or older than ABI 41: one `[aversion]` line, no claim. Stronger tiers (Necromancer, Priest, Arch-Mage, Saint) are their own cards. Field steps: `in-game-test-list.md` T2 field session Part 3b (24a-24f), DEV DLL with `sDevClassEquip`. Open questions 93-96.
- **2026-11-11 `feat/class-xp-mcm` (class update cards C4 class XP + C11 class MCM, ClickUp 86e3dhbd3; tier B; NOT merged, NOT field-run; NO co-save, ABI or Forms change, MCLS stays v2):** class XP from fights won (kills, assists, observed heals, summon uptime) to the EQUIPPED class, curve sized 3 / 6 / 10 / 13 h per tier at ~10 fights an hour, `fClassXpRate` multiplier; the class add-on's own MCM (`MFO_Classes`: tree, strict, XP rate, class-info key, Priest sun / Saint heal / Saint undead per second). The Priest sun and Saint aura abilities do not exist in the ESL yet, so those three values are held and logged only. In-game checks: `Docs/research/2026-11/class-build-plan.md` cards C4 and C11.
- **2026-11-11 `feat/class-packages` (class update card C8, ClickUp 86e3dhbd3; tier B; NOT merged, NOT field-run; NO co-save, ABI or Forms.h change, no new Harbinger facet):** class combat packages. A follower with a tier 2+ class equipped fights on that class's own per-stance CSTY from `MFO_Classes.esl` (found through the ESL's lookup lists at runtime, `CombatStyle::Want` on the worker, `ApplyTick` writes it) instead of `MFO_*Style`; the class's ch.18 power share ceiling / floor (class table) goes to Harbinger as a `kIntent_AttackSelection` claim (new `apmf/AttackMix.cpp`, ABI >= 34, deny-only); a short-leash / near-player class scales the ch.23 leash by `fClassLeashMult`. Tier 1 and classes OFF are unchanged. New INI keys `bClassStyles`, `bClassAttackMix`, `fClassLeashMult`, `bAttackMixProbe`. In-game checks: `Docs/research/2026-11/class-build-plan.md` card C8.
- **2026-11-11 `feat/class-gui` (class update card C10, ClickUp 86e3dhaba; tier B; on top of `feat/mcls-v2`; NOT merged, NOT field-run; NO co-save, ABI or INI change):** the Board's Classes tab (`native/Board_Classes.cpp`): class tree with level, mastery, locked reasons, Equip / Switch, Classes off and Reset to class defaults; actions run on the g_followers worker through `EditKind::ClassAction`. The Gambits-tab `Class:` pick is disabled while a class is equipped (C5b). The combat-GUI class-info toggle is NOT built. In-game checks: `Docs/research/2026-11/class-build-plan.md` card C10.
- **2026-11-11 `feat/mcls-v2` (class update card C12 + MCLS v2, ClickUp 86e3dhbd3; Fable author; tier A, CO-SAVE CHANGE; NOT merged, NOT field-run):** the class co-save record `'MCLS'` goes v1 -> v2, append only. Appended to every follower entry: Dragonborn's picked T4 (marth Q60, stored only), one stored LOGISTICS gambit table per class (marth Q29) and the two tables he had with classes OFF. A v1 save loads with none of it and is written back as v2; a v1 DLL that meets v2 keeps it verbatim and freezes class state for that session (ONE-WAY, like every MCLS bump). New `native/classes/Defaults.cpp` (card C12): `Classes::EquipClass` stores the live tables under the class he leaves, equips, and hands back that class's remembered tables or, the first time, lays down its default combat rows (T2 = `ClassTable.cpp`, T1 = today's base kit, T3+ parked: table carried over), cut to the rank's combat slots (marth Q74; `OnRankUp` adds the next rows while the table is untouched). A default cast row names a spell ROLE: it arrives disabled, the follower's own spell is picked on the main thread and the row is enabled; no spell for the role = the row stays disabled, logged. Warrior and Conjurer default rows are now the simulator's kept sets and Warlock's are in its kept prefix order (`iaus-sim-v2.md` section 27, starting values). Nothing in a release build calls `EquipClass` yet (the board is card C10); the DEV build's `sDevClassEquip` does. Inert with the ESL absent or `bClassTree = 0`. Proof run on the host: `tools/mcls_byte_test/run.sh` (the real `State.cpp` and row codec; the v1 bytes come from the f21f6c7 DLL's own writer). In-game checks: `Docs/research/2026-11/class-build-plan.md` card C12.
- **2026-11-11 IAUS (Sentient AI) engine fills merged (feat/iaus-engine-fills 7684dc3, Fable author, Opus tier-3 review + re-check; NO co-save or ABI change):** new `native/iaus/Fills.h/.cpp` fills IAUS facts from the engine (armor, hit, loss, swing, casting, spells, mortal, learned swing reach). Probe `bIausFillProbe` plus 8 switches `bIausFillArmor/Hit/Loss/Swing/Casting/Spells/Mortal` and `bIausReachLearn`, ALL DEFAULT OFF and not field-run. With all off behaviour equals main. Rulings Q84-Q86 in Docs/research/2026-11/open-questions-for-marth.md, design + fix round in Docs/research/2026-11/iaus-engine-fills.md. Deployed to LoreRim + Deck 11-11 08:25 was main 1953a43 (phase 2 + combat move, without the fills). Backlog MFO-B690/B691.
- **2026-11-10 release v2.10.0 (Deck test PRERELEASE, with Harbinger v0.19.0 ABI v36; main at 7e8dc21 plus the stamp; NO new co-save layout, FLWR v6 one-way note carried over):** merged since v2.9.0: Progression perk-duplication fix, follower spell cost parity, MFO-B1a hand planner, retreat hold until Flee ends, HMS above-parity gate, engine row alias for ValueModifier spells (Oakflesh, wards), class add-on C5 mastery, C6 carriers, C7 ESL generator, H5 ranged miss budgets (ch.29), the spell-shape and hidden-perk censuses (log only). `MFO_Classes.esl` is NOT in the release zip (release.sh does not package it) and the class tree stays inert. The Deck gets the MFO-dll-DEV-SELFTEST DLL of the same CI run. Nothing posted to Nexus.
- **2026-11-09 `fix/mfo-b1a-hand-planner` (MFO-B1a, SEV-3, tier B; NOT merged; no co-save/ABI change):** `APMFBridge::WeaponHandActive` also tests the RIGHT-hand object (`TESObjectWEAP`), so heal LEFT + sword RIGHT no longer plans the right hand for an offense cast. Self-test `b1.heal_left_offense_right` counts heal-left + weapon-right samples. Needs a Deck check (heal left + sword right: the rule casts nothing over the sword, no right claim minted each lap).
- **2026-11-09 `fix/hms-above-parity` (ClickUp 86e3jw3b4, marth 2026-10-04 "Followers who join with a higher number get the same treatment as static followers"; tier A; NOT merged, NOT field-run; NO co-save or ABI change, PRGN stays v8):** a leveling follower's applied HMS award is also capped at the headroom `max(0, player total - held total)` (the fixed-stat grant's quantity, on the level-up player sample `g_playerHmsTotalLast`), the rest withheld into `hmsWithheld`. A follower who joins above the player is frozen until the player catches up, then tracks him. Lowers nothing (the adopted-total cap, default ON, is still the only road that lowers a total). New log `[hms-parity] <id> above player parity: ...`. MAP §HMS ABOVE-PARITY GATE.
- **2026-11-10 `feat/classes-h5-miss-budget` (card H5, Fable end-to-end pilot; NOT merged; NO co-save change; header mirrored to Harbinger ABI v36, needs Harbinger `feat/projectile-aim` / 0.19.0):** the ranged classes' MISS BUDGETS. `apmf/AimClaims.cpp` files one `kIntent_ProjectileAim` claim per managed follower of a ranged class with that class's budget over his last 10 shots (Archer 5, Scout 4, Witchhunter 4, Ranger 3, Jaqspur 1; INI `iAimBudget*`, `bAimBudget`, probe `bAimProbe`). Harbinger's new seat (Fire's one Launch call) re-aims a shot at the engine's own unscattered solution when the window is spent. RE result worth knowing: the engine's aim controller already LEADS moving targets and solves the arc; NPC misses are the aim variance plus the Archery cone in `TESObjectWEAP::Fire` (vanilla DOES scale spread by Archery, the 2026-08-31 memory note was wrong on that). Deck plan: APMF.ini `[ProjectileAim] bProbe=1`, MFO.ini `bAimProbe=1`, an Archer / Ranger / Jaqspur follower with a bow; read `[ch.29] ... SHOT #n CORRECTED ... delta` then `HIT (corrected)` in APMF.log and `[aim] ... shots .. corrected .. hits .. misses` in MFO.log.
- **2026-11-09 release v2.9.0 (Deck test PRERELEASE, marth: prereleases in batches of 10 additions, ONE-WAY SAVE UPGRADE, FLWR v6):** the 11 merged changes since v2.8.2: potion drug allow-list, MFO-B1 right-hand spell equips, class add-on C1-C3 (inert until its ESL), dev self-test gambit (dev builds only), G10 will-work skip, AUTO control spells hostile, G9 per-rule power-attack cooldown (FLWR v6), ABI v35 mirror and CanServe adoption. Needs Harbinger v0.18.0. Saves written by 2.9.0 cannot be loaded by an older MFO, and an older MFO that saves over them wipes the follower boards. The Deck gets the MFO-dll-DEV-SELFTEST DLL of the same CI run. Nothing posted to Nexus.
- **2026-11-09 `fix/progression-perk-dup` (ClickUp 1dfcuabcrqq, URGENT, tier A, hotfix candidate; merged after v2.9.0; NO co-save or ABI change, PRGN stays v8):** the Progression perk writes duplicated every entry-point perk a follower holds. `Actor::ApplyPerksFromBase` re-applies the WHOLE base perk list with no presence check and the engine never dedupes an entry-point entry (verified on 1.6.1170, 1.5.97 and 1.7.104; the engine itself always clears the arrays before calling it). MFO called it after every grant, after the post-load reapply (so every load gave each enrolled follower a second copy of every base entry-point perk), and after strip, restore, respec and roster removal. Now `SetLivePerkRank` (progression/PerkGate.cpp) settles only the changed perk, the engine's own rank change made presence-checked. Removals now take effect at once (a stripped or respecced perk's entries used to stay live until the follower's next 3D load). Loads start clean (Actor::Revert frees the arrays), so no save sweep is needed. New passive probe `bPerkEntryProbe` (INI-only, default OFF, `[perk-probe]` lines) and dev self-test `prog.perk_entries_unique`.
- **2026-11-09 `feat/mfo-dev-selftest` (ClickUp 1dfcuabcqr7, HIGH, tier A; NOT merged; DEV BUILDS ONLY, release DLL unchanged: no co-save, opcode or ABI change there):** the dev-build self-test gambit. CMake `MFO_DEV_SELFTEST` (default OFF), CI job `build-dev` -> artifact `MFO-dll-DEV-SELFTEST`. A combat rule "DEV: run self-tests" (`act.dev_selftest`, skipped by the Evaluator, a standing marker) runs each pending test once when its preconditions hold, logs `[selftest] PASS|FAIL <id> <evidence>` and the pending list (after load + each completion), adds missing test gear and removes only what it added (fixture ledger, main thread), persists results + ledger in the dev-only `'MFST'` v1 record (a release build skips it as unknown). Seeded: `b1.heal_left_offense_right`, `skooma.not_drunk_by_ai`, `bound_bow.fires`, `hms.cap_holds`. Reset: `Data/SKSE/Plugins/MFO_SelfTest.ini` `iResetGeneration`. Docs/SELFTEST.md, MAP.md section 10. Needs a Deck run of the dev DLL.
- **2026-11-10 `feat/classes-c6-carriers` (class update card C6, ClickUp 86e3dhbd3; tier B; NOT merged, NOT field-run; NO co-save or ABI change, MCLS stays v1, `MFO.esp` and `MFO_Progression.*` byte-identical to main, Forms.h untouched):** the class passives. `MFO_Classes.esl` gains 21 passive PERKs (one per class that has a perk effect, `MFOC_Passive_<Name>`, 243 entries), 3 ability MGEFs and 23 ability SPELs (Mercenary stamina +40 / regen +25% and its quarter; Scout speed +20% scaled per level 1..20 and its quarter) and the 3 marker carrier SPELs (Marked / Flanked / Guarded, MFO-B619). Every perk entry is gated on the follower's rank in `MFOC_P_<Name>` (0 off, 1..cap active at that level, 100 mastered and unequipped = 1/4 rounded). The scaled effects (T3 strong, T4 unique) are a LADDER of one entry per class level (cap + 1 entries); the T1/T2 passives and the T3 smaller effect are 2 entries (full, quarter). The DLL half is new `native/classes/Carriers.cpp`: `CarrierRanks` (equipped = its level; mastered = 100; a T4's T3 parents and every mastered class under Dragonborn at the cap = full), a main-thread reconcile (perk granted once per session through `TESNPC::AddPerk`, faction rank writes by diff, ability spell swap), re-run at load (`RefreshAllCarriers` from MCLS CoLoad) and on every successful class state write. **22 class facets have NO carrier yet and are logged once per session as `carrier MISSING`** (Thief quiet movement, the aggro-weight halves of Conjurer / Healer, Necromancer, Priest sun cloak, the controlled-foe effects of Wizard / Nightblade, Spellstrike hit damage, Sorcerer damage cut, Templar silver, Witchhunter immunity lift, the T4 uniques of Arch-Mage / Nightingale / Ebony Warrior / Grand Battlemage / Saint, Listener and Jaqspur NEEDS-RE, Blademaster's other stamina costs). `tools/audit_esp.py` audits the perk shapes (entry points, tab counts, a rank gate on every entry, no perk-level condition). **Field (the load test plus each carrier's effect) before merge.** MAP section 9.
- **2026-11-09 `feat/classes-c7-esl` (class update card C7, ClickUp 86e3dhbd3; tier B; NOT merged, NOT field-run; NO DLL change, NO co-save or ABI change):** `MFO_GenerateESP.py` gains `make_classes_esl()`, which writes a SEPARATE self-contained `out/MFO_Classes.esl` (ESL-flagged, masters only Skyrim.esm, own manifest keyword `MFOC_MFOClassesManifest`); `out/MFO.esp` and `out/MFO_Progression.esl` are byte-identical to main. Contents: 35 passive factions `MFOC_P_<Name>` (rank space: 1..class cap active at that level, 100 = mastered and unequipped), `MFOC_OffClassWeapon`, `MFOC_MarkPending`, 3 script-less marker MGEFs (Marked / Flanked / Guarded, each with a keyword), 95 class CSTYs (one per class and usable stance, derived from the table's root, allowed-weapon bits and hybrid line; a dual twin only for melee; found through a per-class FLST plus a mask GLOB), 40 GLOBs (version, XP rate, Priest sun /s, Saint heal /s, Saint undead /s, 35 style masks), 38 FLSTs (manifest, faction index, style index and one style FLST per class) and one inert reference PERK `MFOC_ReferencePerk` that fixes the new PERK byte shape (entry points, CTDA on faction rank / IsAttacking / HasKeyword / HasMagicEffectKeyword / GetRandomPercent), audited against Skyrim.esm. The class table is READ from `native/classes/ClassTable.cpp` and `Classes.h` by the generator (no hand copy; the generator asserts 35 rows, enum order and tier counts). `tools/audit_esp.py` audits the new plugin. The full passive set is card C6, packaging is card C16, the class MCM is card C11. MAP section 9.
- **2026-11-10 `feat/selftest-self-driving` (ClickUp 1dfcuabcqr7 follow-up, marth: "It needs to be able to test everything on its own"; tier B, large; NOT merged, NOT field-run; DEV BUILDS ONLY, NO release change, NO release co-save or ABI change):** the dev self-test gambit now drives itself. One rule "DEV: run self-tests" on one follower is the whole setup: every pending test inserts its own temporary gambit rows (never saved: the FLWR writer skips them), snapshots and restores the follower's class state exactly, adds missing fixtures, spawns ONE weak Skyrim.esm hostile (never in a town or near essential / friendly NPCs; refuses with RETRY), switches log-only probes on in memory, judges from observed state or dev counters, and tears everything down on every way a run can end. New tests: cost parity (fire-and-forget + concentration), B1a, the animated buff claim road, C6 carriers, Scout speed, the H5 miss budget, ally-buff strength (INFO), the HMS above-parity gate, both censuses; the human-only items are listed as MANUAL. Ends with `[selftest] ALL DONE: PASS n, FAIL n, MANUAL n (ids), INFO n`. `'MFST'` v2 (verdict info, spawn / hurt fixtures, class restore points). Docs/SELFTEST.md rewritten (one-step instructions), MAP.md section 10.
- **2026-11-10 `feat/classes-c2b-effective-pick` (class update card C2b, ClickUp 86e3dhbd3; tier B; NOT merged, NOT field-run; NO co-save or ABI change):** marth: "Auto is disabled per follower when classes are enabled on that follower." C5b only changed the HMS vote; every other reader still read the raw Gambit-tab pick. New `Logistics::EffectiveClassPick(fid, state)` (`logistics/ClassResolve.cpp`): classes ON (add-on Active() and a class equipped) -> that class's root T1, else the raw `combatClassOverride` (never written on class equip). All readers (Cast, Gear roles, loot context, equip authority, errands, keep set, buy, scheduler stance, `Followers::GetBaseClass`, the HMS mirror) route through it; the Board keeps the raw value. Rulings (marth 11-10): Q59 the equipped class beats an older explicit pick; Q60 a Dragonborn follower uses the root of his most-perked weapon line (tie or no perks keeps the raw pick). Inert until something equips a class (C10 or the dev-only `sDevClassEquip`); classes OFF or the add-on absent is unchanged.
- **2026-11-10 `feat/classes-c5c-dev-equip` (class update card C5c, ClickUp 86e3dhbd3; tier B; NOT merged, NOT field-run; NO co-save format or ABI change; DEV BUILD ONLY):** a way to put a follower into a class for field testing, since nothing can equip one before the board card C10. `[Debug] sDevClassEquip` (`<follower>:<class slug>:<level>[:mastered]`, comma separated; follower = `Plugin.esp|HEXLOCAL` or a full hex FormID) is read only by the `MFO-dll-DEV-SELFTEST` DLL (`selftest/Runner.cpp` `DevClassEquipTick`, behind `MFO_DEV_SELFTEST`); the release DLL contains none of it. Each entry applies once per load, force-unlocks the class and equips / levels it through the existing `State.cpp` writers, and logs `[classes] DEV equip <fid> (<name>) -> <slug> L<level>[ mastered] (dev build only)`. It writes MCLS like a real equip: dev saves only. Format and example in `Docs/INI-REFERENCE.md`, `Docs/SELFTEST.md` section 10 and the seeded `MFO.ini`.
- **2026-11-10 `feat/classes-c5b-no-auto` (class update card C5b, ClickUp 86e3dhbd3; tier B; NOT merged, NOT field-run; NO co-save or ABI change):** marth: "Auto is disabled per follower when classes are enabled on that follower." The C5 stat-based class picker (`AutoClassFor`, `PickAutoClass`, `ReadStats`, `kSkillMap`, `StatProfile`) is removed, so no class is ever auto-assigned. `Logistics::ResolveBaseClass` (`logistics/ClassResolve.cpp`) now skips the Gambit-tab Auto vote for a follower with a class equipped while the add-on is Active() and returns that class's root T1; a classes-OFF follower (equipped == kNoClass) or the add-on absent keeps today's Auto exactly. The board still shows the Auto option (card C10 hides it). MFO-B629 R3 withdrawn.
- **2026-11-10 `feat/classes-c5-mastery` (class update card C5, ClickUp 86e3dhbd3; NOT merged, NOT field-run; tier B, NO co-save change, MCLS stays v1):** new `native/classes/Mastery.cpp`: class levels 1..cap (caps by tier T1 10, T2 15, T3 20, T4 25; Dragonborn none), mastery at the cap, the unlock rules evaluated against the mastered set, a free instant `SwitchClass` for the card C10 GUI, a strict-adherence Auto picker from the follower's skills, and the pure `Scale01` (25% at level 1 to 100% at the cap) for card C6. XP accrual (C4) and the carriers (C6) are not here, and nothing calls the new functions yet, so the add-on is still behaviour-neutral.
- **2026-11-09 `feat/classes-c3-mcls` (class update card C3, ClickUp 86e3dhbd3; on top of `feat/classes-c1-c2`; NOT merged, NOT field-run; tier A, CO-SAVE CHANGE):** a NEW co-save record `'MCLS'` v1, the class add-on's own (seventh record; no existing layout changed). Per follower: the equipped class, XP (u32 points) and level (u8) for all 35 classes, the mastered and unlocked bitsets (u64), the Thief and Master Thief stealth-entry fight counters (u16), and one stored COMBAT gambit table per class (marth Q8, so a class's setup comes back when he switches back). Owner `native/classes/State.cpp` (layout table and rules in its header), API in `classes/Classes.h`. The stored rows use FLWR's own row encoding: the FLWR row writer and reader were moved verbatim into `GambitWire::WriteRow/ReadRow` (`Serialization.cpp`), which both records call (FLWR bytes unchanged). Class progress is KEPT when `MFO_Classes.esl` is absent or `bClassTree = 0` (marth Q9): the record is parsed anyway, held unchanged (every setter refuses) and written back, with one log line per session. A record this DLL cannot read (a newer version, row schema or class count) is kept verbatim and written back, and class state is frozen for that session. Nothing writes class state yet (C4 / C5 / C12 do), so a save today carries no MCLS. Debug INI `bClassCoSaveSelfTest` (default 0) runs an in-memory round trip plus 5 corrupt variants at every load. **Field (needs the save/load round trip in the C3 report) before merge. CLAUDE.md's "five things" co-save list is stale: it should list seven records, ERND v2 and MCLS v1 included.**
- **2026-11-02 v2.8.0 release prep (current version; cut by the coordinator from main at 0fac078 plus the stamp):** VERSION, native/CMakeLists.txt, the MCM Version text, README, CHANGELOG and the translation template (279 keys) stamped 2.8.0. Needs Harbinger v0.16.0 (ABI v32) for the bystander hold (kCastGuard_Bystanders), older Harbinger works without it. Contents: trade names by vendor or stall, town UI (full menu while away, gold, Player popout), perk gate, HMS cap, leveling with errands, join party fights, crime gold probe (off), town errand lock gate (closed shops, locked loot and LOTD walks, player owned doors exempt), Solitude fixes, substrate town gate (workaround), Config split. No co-save change. Progression Add-On not released (files unchanged since v1.1.6). Backlog drain follows the cut. Previously released: v2.7.5.
- **2026-11-09 `fix/retreat-hold-until-flee-ends` (ClickUp 1dfcuabcr0e, NOT merged):** marth Q20: a retreating follower who reaches the player at full health no longer drops the retreat hold while the engine's own Flee package (`kFlee`) is still his current package; the hold waits for it to end (bound 20 s unpaused, WARN if hit). Log: `fully healed ... Flee package is still current ... holding`, then `engine Flee ended after Ns of flee hold` or `STILL current ... releasing anyway`. Other retreat behaviour unchanged. Field check: needs a retreat that ends with a Flee package current.
- **2026-11-01 `feat/mfo-leveling-errand-in-party` (ClickUp 1dfcuabc4dq, "Follower leveling misses occasionally"; merged after v2.9.0; NO co-save or ABI change):** diagnosis from the 11-01 LoreRim logs: at the 14:02:47 player level-up (38 -> 39) Sven and Auri were off the roster on a town errand (dropped 14:01:05 / 14:01:10, back 14:03:07), so the poll took Shared Growth's BENCHED branch. Auri's banked remainder made her +1, Sven's level was banked silently. Fix (marth "Errand = in party"): `PollWork` counts a follower on an errand (`Errand::Active`) or in a transient roster drop (new `Followers::IsTransientDropFast` mirror) as active. Existing gaps (both followers carry at least 1 since 10-20) are NOT refunded: options reported to marth for a ruling.
- **2026-11-01 `feat/mfo-engage-fights` (ClickUp 1dfcuabc4du, NOT merged):** (A) followers JOIN a party fight: while party combat is ON and a follower is own-OOC (not on an errand, not retreating), `EngageOnSight::ServiceInFight` runs the engage probe restricted to foes that are fighting the party and files the ch.21 entry plus the ch.20 pin for the nearest sensed one. Sneak, town/inn and confidence gates do not apply. ToldToWait, the Wait rule, the retreat cooldown and commanded/restrained/IgnoreCombat still do. He must stay own-OOC 1.5 s first (flap guard). Log: `[engage-on-sight] <f> joins the party's fight: <foe> <dist>u from him ...`. (B) a standing entry/pin on a foe more than 500u farther than a nearer sensed party-fighting foe is released and re-pointed (`entry on ... is stale: ... is fighting the party -- released`), and `cast/Fire.cpp` no longer reports Attack "already on that target" (an opaque wall) while the follower is not in combat: `held off: pinned, but not in combat (not counted as engaged)`, transparent. Gated by its OWN switch `bJoinPartyFights` (default ON, marth 2026-11-01), NOT `bEngageOnSight`: the bridge sweep (`apmf/CombatEntry.cpp`) keys each entry on its origin (`CombatEntryClaim::inFight`), so with bEngageOnSight=0 an in-fight entry stands. The Fire.cpp "pinned, but not in combat" transparent NoOp applies only in party combat to a pinned foe that is NOT fighting the party, after 2 x his service period (floor 1 s). The in-fight road also needs the foe hostile (brawl partners excluded); settle / gap scale with roster size. Needs Harbinger ch.21. Field check: with a far foe and a near fight, no 12 s own=0 hold, a `joins the party's fight` line within ~2 s of the party fight reaching him.

- **2026-11-01 `feat/perk-gate-fix` (ClickUp 1dfcuabc4dt, "perk requirements flawed, e.g. Stunning Precision"; merged after v2.9.0; NO co-save or ABI change):** the follower perk gate evaluates conditions per item (one unusual item no longer sends the whole perk to the engine), supports all six comparison operators, tests HasPerk exclusions by ownership of the rank or any later rank, aliases an off-tree perk to its in-tree twin (same name and conditions, logged `[prog] twin:`), and filters inventory-gated ranks for followers. World-progress items run with the player as subject. Needs a field check of Stunning Precision and Lion's Arrow.

- **2026-11-01 `feat/mfo-hms-fix` (ClickUp 1dfcuabc4dv "HMS seems to strong, Auri is a solid case to investigate"; merged after v2.9.0; NO co-save or ABI change, PRGN stays v8; tier A):** three systemic HMS rules, marth 2026-11-01. (A) an ENROLLED follower's HMS keys on the enrolled class (`HmsProfileFor`), everyone else on the resolved combat class as before. (B) an attack with a spell or staff in the acting hand is Magicka use, and a battle is judged at its end by the pool fired most (tie to the class primary). (C) a follower's held H/M/S total is capped at the player's base total, swept on load and trimmed on each award, the cut added to withheld for a leveling follower; INI `bHmsCapToPlayerTotal` default 1. Round 2 (review SEV-3 + SEV-4, marth): the cut is a NEGATIVE `hmsCumulative`, `hmsBaseline` stays the pre-MFO base, so removal from MFO (the only `UndoHms` caller, `ForgetFollower`) restores vanilla, a plain dismissal touches no stats; the cap uses the player total sampled at each level-up (`g_playerHmsTotalLast`, persisted), never the live per-poll base. **An older MFO build loading such a save floors the stats back up to the baseline on its first hold** (it still floors the target at the baseline). Worked example Auri (483139C8, Mage enrolled, played as Ranged): H541 M127 S408 = 1076 -> H246 M127 S177 = 550 on load, next award all to Magicka. MAP §HMS ADOPTED-TOTAL CAP.

- **2026-11-08 release v2.8.2 (hotfix, marth 2026-11-08 "Hotfix 2.8.2 + Harbinger 0.17.0 now"; NO co-save change, PRGN stays v8):** fix/wndproc-callwindowproc (board WndProc chain dispatched through CallWindowProcA, the Community Shaders crash of the 2026-11-07 report), feat/dll-versioninfo (VERSIONINFO resource), fix/b250-base-skill (weapon class and school picks by BASE skill, MFO-B250), feat/apmf-api-batch (Harbinger ABI v33: per-item never-wield equip deny MFO-B308, per-entry ch.26 state MFO-B262, combat pick skips never-wield weapons), docs/backlog-triage. Needs Harbinger 0.17.0 for the never-wield deny only. Not field-tested.
- **2026-11-02 `fix/town-cast-unblock` (hotfix v2.8.1, marth 2026-11-02 "Unblock, hotfix 2.8.1"; NO co-save or ABI change):** the town hold on out-of-combat substrate casts (`bSubstrateBlockedInTowns`, `cast/SubstrateRoad.cpp`) now defaults OFF, because Harbinger 0.16.0 (ABI 32) refuses a held substrate holder at its Spectator gate, the real town panic fix. The hold stays automatic when the connected Harbinger is below ABI 32 and stays available as an opt-in (`bSubstrateBlockedInTowns = 1`). One `[substrate] town substrate casts: allowed / held (...)` line names the rule in force per session. Not field-tested.
- **2026-11-01 `fix/town-substrate-gate` (FLAGGED WORKAROUND, marth 2026-11-01 "Yes, gate in towns", ClickUp 1dfcuabc4dn town panic; merged after v2.9.0; NO co-save or ABI change):** while the player is in a town MFO does not request the out-of-combat cast substrate (Harbinger ch.27). The gate is at the source, `SubstrateRoadFor` (`cast/SubstrateRoad.cpp`), and uses the errands' own town test (`LocationTypes::TownAnchor` of the player's location). The cast then takes the direct road (instant, no hand animation), the same road as `bSubstrateCasts=0`. One rate-limited `[substrate] ... stays on today's direct road` line names the town gate. INI-only switch `bSubstrateBlockedInTowns` (default 1). TEMPORARY: remove the key and the gate when the Harbinger town panic fix lands. Backlog MFO-B537. NOT field-tested.

- **2026-11-01 `feat/mfo-town-ui` (ClickUp 1dfcuabc4dr, "keep followers in ui when in town mode"; merged after v2.9.0; NO co-save or ABI change):** ROOT CAUSE: an off-screen errand (`ErrandSim`) unloads the follower, so `Followers::Refresh` (`Followers.cpp:~660`) drops him from `g_activeIds` / `ActiveSnapshot` ("not in the high process list"; field log 15:59:27 for Sven and Auri). `PublishSnapshot`'s active loop (`Board.cpp:~1634`) then never builds his row, so the HUD strip and the Gambits tab (both `r.active` only) lost him, and the Followers tab showed him as a bare "retained". Fix: new `FollowerRow::away` set on the RETAINED row (`Board.cpp` retained loop) when `Errand::Describe` is non-empty only (a follower who merely waits or was dismissed stays a retained row). The HUD lists away rows (name + errand text, no bars), the Followers tab State column reads "On an errand" / "Away" (the detail line was already there), the Gambits tab lists them like an active follower (selectable, rules, class, helmet editable): `PublishSnapshot` builds an away row through the same loop as an active one (record, rule views, spell list via `VisitSpells`, allies) but with no vitals, gold, glyphs or distance, and reads no inventory or 3D. Rule edits are `ApplyEdits` on the `g_followers` record by fid, with no actor, so they are safe unloaded. Retained rows read no inventory or 3D (gold stays -1). Keys `Fk_StateErrand`, `Fk_StateAway`. Errand behaviour untouched.

- **2026-11-09 `feat/follower-spell-cost-parity` (ClickUp 1dfcuabcr0c; marth "if we know the real cost just charge that, then follower reductions"; merged 2026-11-10, after v2.9.0 (batch 2 item 2); NO co-save, ESP or ABI change; MFO.esp byte-identical to main):** a managed follower is charged what the PLAYER's skill cost curve would cost at his own skill in the spell's school, then through his own cost perks. MFO's direct casts charge it, an animated cast is topped up by the difference (concentration per second). INI `bFollowerSpellCostParity` (default 1). Startup logs both GMST curves and the NPC/player ratio at skill 0/25/50/75/100.
- **2026-11-01 `feat/mfo-gold-popout` part 2 (ClickUp 1dfcuabbudj, "Board: Player: gambit conditions get a secondary menu"; merged after v2.9.0; NO co-save or ABI change):** the WHEN picker collapses every `cond.player_*` condition into a "Player:" popout row (`IsPlayerCond`, `condTopIdx` -4, `##condplayer`) through the same `listPopup`/`groupPopup` path as Self:/Ally:, so pad and mouse behave identically. Presentation only: condTab, opcodes and indices are untouched. New string key `Gb_TitlePlayer`.

- **2026-11-01 `feat/mfo-gold-popout` part 1 (ClickUp 1dfcuabbua0, "Show follower gold on the follower menu while in town"; merged after v2.9.0; NO co-save or ABI change):** the Followers tab shows `N gold` under an ACTIVE follower's name while the player is in a town (`Config::g_townErrands` and the new `Logistics::Errand::PlayerInTown()`, the errands' own `PlayerTownId() != 0` test). The count is `Logistics::Errand::Rest::FollowerGold` (Gold001 only, the purse the errands spend, over `GetInventory`, never `GetGoldAmount`), read on the worker in `PublishSnapshot` into `FollowerRow::gold` (-1 = hidden), so the render thread reads an int. New string key `Fk_Gold`; plain text, no new focusable element.

- **2026-11-01 `fix/trade-names` (LoreRim field: "Trading with tanning rack etc, when the store name or NPC name should be used"; merged after v2.9.0; NO co-save or ABI change; names only, no trade behaviour change):** `ShopPlaceCellName` (`native/logistics/Errand_internal.h`) named a shop whose PLVD place is a near-reference by the reference's display name when its parent cell had no name (an exterior). That reference is the workstation (Whiterun's Tanning Rack), so every log, toast and stop label called the shop 'Tanning Rack'. The ref name is now used only when the ref is an Actor. Otherwise the name falls to the merchant chest's cell, then "<vendor>'s stall", then the faction name.
- **2026-11-01 `diag/mfo-crime-gold-probe` (NOT merged, PASSIVE, no behaviour, co-save or ABI change; ClickUp 1dfcuabc4dp "500 gold bounties appear in towns"):** new `[crime-probe]` log probe, default OFF, `bCrimeGoldProbe = 1` in MFO.ini arms it. Once a second on the main thread it reads the player's violent and non-violent crime gold per faction (PlayerCharacter vfuncs 0x12B/0x12C, disassembled on 1.6.1170) and on any increase logs the day and hour, cell, location, faction, old -> new, and each managed follower's distance, cell, errand, package and combat target. Needs a field run on LoreRim with the switch on. Grep `[crime-probe]`.
- **2026-10-29 v2.7.5 release prep (current version; cut by the coordinator from main):** VERSION, native/CMakeLists.txt, the MCM Version text, README and CHANGELOG stamped 2.7.5. Needs Harbinger v0.15.2. Highlight: followers use the vanilla Skyrim.esm Smithing tree on every list, their native Smithing perks are kept, and a load sweep restores stripped ones. No co-save or ABI change. Previously released: v2.7.4.
- **2026-10-28 `feat/vanilla-smithing` (marth: "use vanilla smithing for followers, the whole vanilla tree"; merged after v2.9.0; NO co-save or ABI change):** followers use the Skyrim.esm Smithing tree on every list (same perk forms, vanilla prerequisite edges and skill thresholds, the list's own conditions are not evaluated), so Requiem's book-only sentinel no longer locks them. Native Smithing perks are exempt from the strip, and a load-time sweep puts back vanilla Smithing perks an earlier build stripped. New file `progression/VanillaSmithing.cpp`.
- **2026-10-28 v2.7.4 release prep (released):** VERSION, native/CMakeLists.txt, the MCM Version text, README and CHANGELOG stamped 2.7.4. Needs Harbinger v0.15.2 (ABI v31). Highlights: Candlelight and Script spells adopt Harbinger's explained-zero lift (animated Candlelight, field confirmed on LoreRim 2026-10-28), mixed-row buffs take the claim road, new Foe / Self / Ally conditions, give up of unreachable targets, Progression Add-On v1.1.6. Previously released: v2.7.3. The entries below are the work that went into this release.
- **2026-10-28 `fix/addon-craft-verdicts` (NOT merged, add-on data only, no DLL, co-save or ABI change):** Progression Add-On 1.1.6 (stamp 1.106) flips entry points 8 ModBuyPrices, 60 ModSellPrices and 76 ModTemperingHealth from D to E in `PROG_ENTRYPOINT_VERDICTS`, because town pricing and the smith errand read them, so the Progression tab lists Smithing and Speech perks. Alchemy and Enchanting stay D. Layout unchanged (92 verdict GLOBs, same form ids, ESL same size).

- **2026-11-09 `fix/spell-row-alias-shape-census` C0 (NOT merged, LOG-ONLY, no co-save or ABI change):** new INI `bSpellShapeCensus` (default 1): once at kDataLoaded, `[shape-census]` lines count every castable spell per (shape, predicted row, two-handed) with 3 examples. Shape labels fixed in the log only: Wall = impact-data hazard, Script split into Script / ScriptRider, new SelfHazard, charge from `GetChargeTime()`. No road reads the new labels. NEEDS FIELD: one load on the Deck, grep `[shape-census]`; check whether any TLBurst exists.
- **2026-11-09 `fix/spell-row-alias-shape-census` C1 (NOT merged, no co-save or ABI change):** `cast/Archetype.cpp` `LookupAv` now files every ValueModifier row also under archetypes 4 / 5 / 32 / 34, as the engine's lookup map does (Harbinger `CastClassify.cpp:91-98`). Oakflesh / Stoneflesh / Dragonhide / wards (archetype 34, PeakValueModifier) predicted NoRow before, so `ChooseBuffRoad` saw a rowless buff; they now predict Armor / Ward and take the native-row claim road (animated) without needing the rowless seats. NEEDS FIELD: Oakflesh and Lesser Ward cast by a follower animated, `[buff] ... CLAIM` with row Armor / Ward.
- **2026-10-28 `fix/mfo-buff-mixed-row-bounded` (NOT merged, no co-save or ABI change):** a mixed-row buff (Requiem Candlelight: Script + Light + Light) went direct and unanimated because any rowApprox row was refused. `BuffAmbiguousRowWhy` now allows a mixed row only when every candidate row is in the allow-list Light, Script, Armor, Cloak, Ward, Invisibility, Summon, BoundItem (Harbinger bounds those on the spell). Anything else stays direct. New `SpellArchetype::rowMask`. NEEDS FIELD: Candlelight cast by a follower animated.

- **2026-10-28 `fix/mfo-candlelight-adopt-lift` (NOT merged, no co-save or ABI change, paired with Harbinger `feat/apmf-explained-zero-lift`):** removed the two 2026-10-27 interim gates. Candlelight at another recipient now takes the claim road (the flip proxy is TargetActor, which Harbinger's Light seat serves) and a pure Script row (Arcane Pull) files its claim again (`OffenseClaimHasNoRow` deleted). `BuffAimedLightWhy` refuses only kAimed and kTargetLocation Light. A pure-Script offense claim that never fires is now released after kHealClaimNeverObservedCapMs and held off for the fight, with a loud WARN (`CastOn.cpp`, the BuffRoad never-fired shape, `g_scriptOffenseNeverFired`), because Harbinger may refuse the lift and the claim would otherwise hold its hand. Needs the Harbinger branch deployed with it. NEEDS FIELD: Candlelight on the player animated, Arcane Pull builds.

- **2026-10-26 v2.7.3 release prep (released):** VERSION, native/CMakeLists.txt, the MCM Version text, README and CHANGELOG stamped 2.7.3. Needs Harbinger v0.15.1 (ABI v30, no ABI change since v0.15.0). Highlights: `bSubstrateCasts` now defaults ON, a failed cast no longer locks the spell out, town vendor and stock fixes, off screen trips timed in real seconds. Previously released: v2.7.2. The entries below are the work that went into this release.
- **2026-10-26 `fix/mfo-potion-cap-stock` (marth: "cap at half, and skip stores with no stock of whats needed, but consider stores for selling only"; merged after v2.9.0; NO co-save or APMF_API.h change):** (1) POTION CAP: all potion kinds together are bought with at most HALF of the trip purse left (one budget, as food and smithing materials); the smithing materials then take half of what remains. `[trade] ... potion cap` logs a clip. (2) STOCK-ONLY BUY STOPS: a shop is a buy stop for a supply need only with stock evidence (an apothecary-class list, or a last-seen stock of that kind; a chest last seen with none is out for the visit); a VEND keyword alone is no longer a claim, in the plan, the in-trip re-queue, the live need re-check and the carried need. A need no shop of the town stocks makes no buy trip and is carried to the next town. (3) SELL STOPS KEPT: a shop without stock evidence stays a full candidate for selling, and a sell stop already planned may try a buy for free; it is never added only for a buy. (4) `bSubstrateCasts` (out-of-combat animated casts) now defaults ON. Small log fixes: the econ price line uses the shop name; the MISSED BUY no-plan wording covers live need trips. Backlog MFO-B507..B514. NOT field-tested.
- **2026-10-26 `fix/mfo-273` (LoreRim v2.7.2 field run; merged after v2.9.0; NO co-save or APMF_API.h change):** (1) a vendor-faction member counts as the shop's vendor only if it would trade with the player now: of an OPEN shop only: JobMerchantFaction rank >= 0 (required only when some member of the shop holds it: base records are rank -1, the town dialogue quest alias grants 0 at runtime) and, when loaded, GetOffersServicesNow (condition function 255, main-thread evaluation through the verified TradePerks::ConditionTrue seat, cached 15 s); unloaded = hours only. Ahlam no longer stands in for a living Arcadia; a closed shop keeps its vendors for the reopen watch. (2) The off-screen walk estimate never measures a line across two spaces (the 27494 u / "30.5 game-min" Sven case): standing in the destination cell, or Harbinger's leg reading ARRIVED, is arrived; another space uses the entry door + the interior walk. (3) NEW `iErrandGait` (MCM "Economy: town errand walking speed", 0 Walk / 1 Jog / 2 Run, default Run = the loot default): the town-errand ch.19 walk gait, separate from `iTravelGait` (looting). FIELD CHECKS: `[errand] vendor XXXXXXXX: ... counts / does NOT count` lines (Ahlam must read "the shop's vendors hold JobMerchantFaction and this member does not"), no `est 30.5` for a cross-space start, `iErrandGait=0` makes an errand walk visibly slower than a loot walk. ALSO: INI-only `bProximityTrading` (default 0) gates the pre-town proximity trade (Service.cpp EconomyProbe call); `native/APMF_API.h` re-mirrored from Harbinger main (comment-only change); Lotd leg text "stuck".

- **2026-10-25 `feat/mfo-equip-off-sellable` (ClickUp 1dfcuabbh1e; merged after v2.9.0; NO co-save change; APMF_API.h mirrored to Harbinger ABI v29, branch `feat/apmf-facet-state-query`):** marth: "Weapon, or outfit equipping being disabled(0) in harbinger, also informs MFO so that better equipment that is looted is still green for selling." MFO asks Harbinger for its own EquipWeapon / EquipArmor priority (`GetClientFacetPriority`); at 0 the sell scan no longer keeps an unworn upgrade of that kind (a weapon only when he holds a different weapon of the same class; shields follow EquipWeapon). Worn gear, player picks, stock gear, gems, museum and excluded items are untouched. A Harbinger older than v29: behaves as before, logged once. The buy side follows the same switches: no weapon / shield buys with EquipWeapon at 0, no armor or mage apparel buys with EquipArmor at 0, no gear wish when nothing is left; ammo is untouched. NOT field-tested.
- **2026-10-25 `fix/mfo-272` (town errands, LoreRim field run of v2.7.1; merged after v2.9.0; NO co-save or APMF_API.h change):** shops are now modelled NPC-FIRST: who runs the shop (the living, enabled members of its vendor faction, from a vendor index built once per load), is it open (its hours), and where that NPC is now; the walk goes to the vendor (a cell leg into his interior then to him, or straight to him), and is re-aimed if he has moved. A shop whose vendors are all dead or disabled is not a candidate. This replaces next week's "walk on to find the vendor" task (ClickUp 1dfcuabb5ja). Fixed with it: a vendor in two vendor factions (Adrianne, Warmaidens forge) is found for both shops; a follower waiting at an unattended shop is held still instead of his framework sandbox taking over; a follower whose walk retries are spent is ALWAYS placed at the stop (shop or inn), only a failed placement skips it. Harbinger follow-up: a ch.19 cross-cells travel flag (MFO sets it once Harbinger ships it). NOT field-tested.
- **2026-10-21 `fix/mfo-271` (v2.7.1, run 6 fixes; NO co-save or ABI change):** town shops are no longer gated by fTravelRadius (the town test is the gate) and the faction-catalog shops are sorted nearest-first before the 24-candidate cap; potions and food now price (`TradeBridge` BaseValue falls back to `GetGoldValue` for a form with no TESValueForm, so PlanBuy no longer drops every potion and meal); a place is made inside the leg radius and a ref place-walk within 170 u on the same floor counts as arrived; a follower who loads in town after a settled stop with a later stop pending walks on to it instead of ending the trip; an inn faction must trade food (VendorItemFood / FoodRaw), so a spell vendor placed in an inn is not the innkeeper; unnamed or zero-value objects are not sell rows. NOT field-tested.
- **2026-10-21 `feat/mfo-college-vendors` (ClickUp 1dfcuabb3fu; merged after v2.9.0; NO co-save or ABI change):** a vendor faction with no place of its own (PLVD 'near self' or another non-place type) is placed by its merchant chest's cell (marth: the vendor moves about, the chest does not): in vanilla the College's Drevis, Colette, Faralda, Phinis, Tolfdir, Urag and Whiterun's Farengar join their town catalogs. An interior shop whose door is not in the follower's own cell is found over the loaded exterior grid, one or two cells deep (run 6: Belethor and Arcadia were never considered). College stops are mage-only (Mage class pick, caster, or spell-tome wish) and still need the player in the College. A chest-placed shop whose vendor is absent on arrival trades with the merchant chest (as off screen); a conditioned non-spouse vendor opens when its own conditions pass (LoreRim Faralda). NOT field-tested.

- **2026-10-21 `feat/mfo-missed-sells` (ClickUp 1dfcuabb1ww + marth: the College is its own town; merged after v2.9.0; NO co-save or ABI change):** MISSED SELLS: a reported trade whose offered rows the vendor's chest gold could not pay (`TradeOutcome::unsold`, from a native replay of Papyrus's sell loop that must reproduce the reported totals) files the shop in the Reopen watch (`logistics/ErrandReopen.cpp` `NoteUnsold`); the hourly Poll re-plans it when the chest's LAST-SEEN gold covers a row (a native chest read is forbidden, so a player's own sale there is not seen) or the vendor restock interval has passed. A sell candidate that appears mid-trip and is in no stop's order (`ErrandProbe::unplanned`) is a LATE SELL: at the inn stage / the trip-done mark the recorded open shops are evaluated again (on-screen only). COLLEGE OF WINTERHOLD (`WinterholdCollegeLocation` 00076F3A, parent WinterholdHold, not Winterhold) is a standalone `LocationTypes::TownAnchor` town; only Enthir (InCell) lands in its PLVD catalog, the tome vendors (PLVD kNearSelf) do not.
- **2026-10-20 `chore/mfo-prerelease-drain` (backlog drain before the release cut; NOT merged; no co-save or ABI change):** fixed MFO-B418/B419 (board tree header, take dialog, "none to spend", the PerkGate refusal text and the dev/auto-pick logs now account for the craft pool; new keys `Pg_TreePointsCraft`, `Pg_PointsAvailCraft`), B422-B424 (docs: `bLegacyCastHybrid` is INI-only, dead `bProfileRapport`/`g_cfcBackoffMs` removed), B425 (MAP citations), B426 (Interface page header "Debug" -> "Appearance"), B427/B429 (comment and caller counts), B428 (one-time warning when the loaded-ref walk skips the sky cell on an unknown build). Fixing SHA `0502c1a`.
- **2026-10-20 `feat/mfo-mcm-guide` (marth: "an mcm page that explains everything in depth"; docs/MCM only, NOT merged, no code, no new INI key):** new FIRST MCM page "Guide" in `out/MCM/Config/MFO/config.json`: 14 headers and 54 read-only `text` entries whose `help` explains each player-facing feature (board and gambits, casting, gear, looting, economy, town errands, smithing, progression, catch-up, gems, Harbinger, Debug). Written from STATUS, MAP, README and the existing MCM help. `tools/audit_mcm.py` PASS.
- **2026-10-20 `feat/mfo-runtime-paths-15-17` (ClickUp 1dfcuabb1q6; branched from `feat/mfo-town-run3`; merged after v2.9.0; NO co-save or ABI change, no new engine address or seat):** the reads that ran on 1.6.1170 only now also run on 1.5.97 and 1.7.104, each disassembly-proven on its own addresses (ENGINE_NOTES §0.52): the vendor factions' PLVD place (interior shops with no loaded vendor, the innkeeper factions, faction-only shop names), the locations' special refs (the inn / temple data resolve) and the torch updater's furnitureIdle (the seated check). The three builds turned out to share one layout, so the reads keep CommonLib's structs behind exact-build gates (`PlvdPlaceVerified`, `LcsrRefsVerified`, `FurnitureIdleVerified`) with static_asserts; any other build refuses and logs once. Summon skip-cap and LootScan's TES offsets re-confirmed (1.7.104's interiorCell / gridCells now proven too). NO 1.5.97 or 1.7.104 list is installed: disassembly proof only, no field result.
- **2026-10-21 `feat/mfo-town-run6` (town errands, field run 6; merged after v2.9.0; NO co-save or ABI change):** root cause of "Sven won't start": the away-from-shop DONE of a record restored from the save set a silent 120 s errand cooldown; a restored record that traded nothing now gets none. Every silent `TryStart` gate logs one rate-limited `not planning -- <reason>` line, the restore line prints the stop label, and the HUD lights [L] and [T] together while a follower is on a town errand.
- **2026-10-20 `feat/mfo-town-run5` (town errands, field run 5; merged after v2.9.0; NO co-save or APMF_API.h change):** a stuck walk is TELEPORTED (marth R1/R4): two blocked ends within 100 u and a step-out walk that ends Blocked or moves < 100 u (or retries spent at one spot, or any inn walk) declare Harbinger's kIntent_Place (ABI v28, `apmf/Place.cpp` restored, new `logistics/ErrandPlace.cpp`) beside the ref, or at the interior side of the cell stop's load door; a refused / failed placement is an ERROR, the stop is backed off (the inn is never dropped for the visit any more). An inn stop now needs an innkeeper faction that belongs to the door inn (location, parent or child), else the inn is resolved from the innkeeper faction's own place; a town with no innkeeper inn rests at its LAST SHOP (Inn-kind stop on the shop cell) and a trip counts only then. Container-loot excursions are suppressed in an errand town except LOTD museum loot (marth R2). Open: the sell-before-buy item is NOT done (MFO_Trade.psc already sells first; see the run 5 report).
- **2026-10-20 `feat/mfo-town-run4` (town errands, field run 4; merged after v2.9.0; NO co-save or ABI change):** routing no longer brittle: a blocked / failed walk (and an unattended shop) retries 3 times (5/15/30 s, a step-out toward the player when he has not moved) before the stop is skipped, skipped stops are retried from the inn stage (up to 3 more times); a trip marks the town visit done only once it reached the inn stage; catch-up treats a follower already in the player's cell as arrived even before his 3D loads and places a left-behind one 200 u in FRONT of the player; temple stops are off until batch D; an inn stop needs an innkeeper faction; `IsInn`/`IsTemple` no longer inherit from a multi-keyword district parent; only a LOCKED door skips a stop. NEEDS FIELD: Whiterun trip with the gate block, Old Temple not an inn.
- **2026-10-20 `feat/mfo-town-run3` (town errands, field run 3, evidence `_evidence/2026-10-20d-lorerim-town-run3/`; merged after v2.9.0; NO co-save or ABI change):** root cause of "no shop stop": a LOADED follower's first plan per (follower, shop) pair had no cached price quote, and `EconomyProbeImpl` silently dropped every such shop from the plan (no row at all), yet the trip committed anyway for the inn. Now the plan counts the deferrals (`ErrandProbe::deferred`) and `TryStart` waits ~1 s and re-plans (capped at 8, then a loud WARN and plans without them). Also: the shop watch records only closed shops that hold work; faction-only shops are named from their PLVD place instead of '?'; `IsInn`/`IsTemple` test the location's own keywords first (a Store under an Inn is a shop); `TownAnchor` returns the OUTERMOST City/Town/Settlement (Markarth, not Salvius Farm); new diagnostics (`[sell] ... CANDIDATE`, `[econ] plan needs`, one `[errand] shop ...` line per evaluated shop at the commit, `[econ] ... stock: PlanBuy ran/never called`). The owed temple blessing paid at next load (D2) is DEFERRED to its own round. NEEDS FIELD: Markarth trip with a shop stop, food stock line.
- **2026-10-20 `feat/mfo-follower-catchup` (marth: "stop followers getting left behind"; NOT merged; no co-save or ABI change):** new `FollowerCatchUp.cpp` (INI `bFollowerCatchUp`, default 1): about 3 s after a fast travel / load door / teleport, a follower who did not arrive with the player (other cell, other worldspace, or > 4096 u outdoors) is moved to the player with the same Papyrus MoveTo the town RECALL uses. Never moves one told to wait, dismissed, MFO-off, in combat or holding a town errand. Logged as `[catchup]`. Known limit: the 3 s settle is shorter than the engine's own carry (Sven was measured absent ~40 s), so a follower walking through the door himself may appear behind the player instead of at the door.
- **2026-10-20 `feat/mfo-mcm-cleanup` (marth ruling "Remove legacy, Debug the rest"; NOT merged; no co-save change):** the MCM no longer shows "Legacy cast (no APMF)" (`bLegacyCastHybrid`) or "Force the chosen spell" (`bForceCastOnMiss`); both keys are still read with their defaults (OFF / ON) and the legacy path still runs automatically with Harbinger absent. New last MCM page **Debug** holds Re-assert combat style (`bCstyReassert`), Unlock all gambit slots (`bDebugUnlockSlots`), AI cast grace (`fAiCastGrace`) and Cast cooldown (`fCastCooldown`), same keys and defaults. Removed the parse of the unread INI keys `iForcedCastTrigger`, `iCfcBackoffMs`, `bProfileRapport`.
- **2026-10-20 `fix/mfo-temple-door-crash` (LoreRim Markarth CTD, evidence `_evidence/2026-10-20c-lorerim-temple-crash/`; merged after v2.9.0; NO co-save, ABI or new engine id):** the F4 temple entry-door read crashed the game in `TESWorldSpace::GetSkyCell` (AE id 20543). Root cause is a CommonLib layout bug, not threading: the fork's `TES.h` hides the AE +8 shift before `TES::worldSpace` behind `SKYRIM_SUPPORT_AE`, which nothing defines, so `RE::TES::ForEachReference` / `ForEachReferenceInRange` read +0x140 where 1.6.1170 and 1.7.104 keep it at +0x148, and pass two floats to the engine as a worldspace. MFO now walks the loaded world with its own `Logistics::ForEachLoadedRef[InRange]` (`logistics/LootScan.cpp`, offsets proven per build, ENGINE_NOTES §0.30 corrected) in the temple door read, the smith station search and the stuck-at-origin door search. No MFO code calls the CommonLib TES walks any more. The fork's `TES.h` itself is still wrong and needs its own fork-stage fix.
- **2026-10-20 `feat/mfo-craft-perk-pool` (marth-approved; merged after v2.9.0; NO co-save change, PRGN untouched; ESP REGENERATED, deploy MFO_Progression.esl/esp + DLL together):** followers get a SEPARATE crafting perk stream (Smithing, Alchemy, Enchanting trees, by actor value): `floor(level / levelsPerCraftPerkPoint)` (new GLOB `MFOP_LevelsPerCraftPerkPoint` 0x80A, default 4, MCM key `iLevelsPerCraftPerkPoint`, value <= 0 disables). Crafting ranks consume the craft pool first and overflow into the general pool; other ranks use only the general pool. Both pools stay DERIVED (`PerkPoolsOf`, `ProgAllocator_internal.h`). Board shows `Craft perks: N`.
- **2026-10-20 `feat/mfo-town-run2` (town errands, field run 2; merged after v2.9.0; NO co-save or APMF_API.h change):** (1) the inn stay no longer ends when the follower is briefly missing from the active roster (that released the claim and the follow package walked him out): off the roster but still a follower = away, handed to the off-screen simulation with the claim kept. (2) Combat no longer finishes the visit: when combat in town ends, a FRESH plan from his current needs runs (inn last). (3) ONE TRIP AT A TIME: a shop that was closed for its hours when he planned is watched (once per game hour) while his trip is done or he stays at the inn; when it opens, the recorded needs are planned again and, if there is something to do there, he leaves for a new trip (the opened shops, the inn last), on screen or off. New file `logistics/ErrandReopen.cpp`. (4) A temple reached through the location data (Falkreath, Markarth) now has its real entry door read from the town's exterior cells and gets the inn's locked-door check; with no door found the temple is skipped with a log line instead of a BLOCKED walk. (5) Log wording: a stop with no shop order says so; the "hold did not take him there" warning names a player teleport / fast travel; a game-clock jump (teleport, wait) ends the errand like leaving town. NEEDS FIELD: the inn stay with the roster drop, combat then a fresh plan, a late-opening shop (`shop(s) OPEN now` / `a NEEDED SHOP OPENED`), Falkreath temple line (`entry door ... found` or `SKIPPED at planning`). Pairs with no Harbinger change.
- **2026-10-20 `fix/mfo-errand-hold` (town errands, pairs with Harbinger `feat/apmf-ch19-cell-hold` @bf7f065; merged after v2.9.0; NO co-save or APMF_API.h change):** fixes the Markarth field bug (followers sent to the inn went through the door and straight back out). The claim that holds a follower now stands for the whole errand event: it is no longer released when he unloads (the off-screen REST/TRADE simulations run with the claim standing and release it when the event ends: player leaves town, combat, trip done, dismissal, load), and MFO's work claim (inn stay, temple Activate, smith station) now replaces Harbinger's held walk offer instead of tying with it. An unloaded follower that Harbinger reports gone, and one seen loaded outside the cell he arrived in, now end the stop with a loud log line. A locked temple or inn door is skipped at planning (one log line naming the door and lock level), and a BLOCKED walk logs the destination's door locks. Needs Harbinger bf7f065. NEEDS FIELD: inn stay holds with the player outside; combat then return; temple door lock line.
- **2026-10-20 `feat/mfo-torch-ch17` (M1, pairs with Harbinger `feat/apmf-torch-seat` H1; NOT merged; no co-save or ABI change):** with Harbinger's equip authority supported, the torch rule no longer calls `EquipObject` (marth: engine actions belong in Harbinger). While the rule holds MFO declares the carried torch as a STANDING ch.17 entry with Light|Left owned, so Harbinger's equip pass keeps it in hand and its torch seat blocks every other source; with no torch rule Light is unowned and the engine manages light. The rule is read off his table at each declaration build (an excursion or a higher rule cannot starve it). Not declared in combat (the combat road ends a standing one), while seated, sleeping, interacting or in a furniture idle (the idle read on 1.6.1170 only), or while anything else has the left hand. Harbinger absent: the legacy direct equip is unchanged; Harbinger present but declining: MFO stays out (no fallback). Log: one `[equip-auth] <id>: torch declaration STARTED/STOPPED (reason)` line per transition. Field test: Sven out of combat in town with the torch rule, grep `torch declaration`.
- **2026-10-19 `fix/mfo-town-counter-drop` (town cleanup, ClickUp 86e3t1mx7; merged after v2.9.0; NO co-save change):** the learned vendor counter and the Harbinger placement of an off-screen follower are REMOVED (marth: low confidence, vendors move around in many lists): `logistics/ErrandCounter.cpp/.h` and `apmf/Place.cpp` deleted; the browse beat stays (the follower walks to wherever the vendor is, browses, trades); `APMF_API.h` stays v28. MFO-B343/B344/B370/B371 closed as obsolete. The temple's blessing reason is now the world state (an active effect whose MGEF carries KYWD MagicBlessing 000FB98C) instead of the session ledger; the once-a-day temple try stays as an anti-thrash only. A fully stocked, blessed follower plans no shop or temple stop but the INN-ONLY trip (marth: he walks to the inn and stays; R7's "the inn alone is never a trip" is overturned, `Rest::Augment` + `TryStart` empty-shop return); `TripDone` stays as the once-per-visit end. The R4b entry below is superseded.
- **2026-10-19 `feat/mfo-town-p2-r4b-place` (town phase 2 R4b, ClickUp 86e3t1mx7; NOT merged; needs Harbinger main de2cba9, ABI v28):** an off-screen errand follower is now FOUND AT THE COUNTER. At the OUT_SIM arrival (TRADE_SIM), when the learned counter is CONFIRMED and in an INTERIOR cell, MFO asks Harbinger's new Place facet (`kIntent_Place`, one engine move) to put him 70 u in front of the vendor, facing him, flags always OnlyIfUnloaded + RefuseIfPlayerPresent + SetYaw. The outcome is polled and logged once: `PLACED`, `placement REFUSED (why N)` or `placement FAILED`; a refusal or failure leaves him where the engine has him, MFO never moves him itself. Exterior counters are not placed (`exterior counter: not placed (APMF-B152)`). ABI < 28: one `[place]` warn, no placement. No co-save change. `APMF_API.h` mirrored at v28 (md5 96baad3dc286776fc862aa9b79a8213a). Field test: grep `placement` and `PLACED` in MFO.log, `[place]` in APMF.log.
- **2026-10-20 `feat/mfo-torch-ch17` (M1, pairs with Harbinger `feat/apmf-torch-seat` H1; merged 2026-10-20; no co-save or ABI change):** with Harbinger's equip authority supported, the torch rule no longer calls `EquipObject` (marth: engine actions belong in Harbinger). While the rule holds MFO declares the carried torch as a STANDING ch.17 entry with Light|Left owned, so Harbinger's equip pass keeps it in hand and its torch seat blocks every other source; with no torch rule Light is unowned and the engine manages light. The rule is read off his table at each declaration build (an excursion or a higher rule cannot starve it). Not declared in combat (the combat road ends a standing one), while seated, sleeping, interacting or in a furniture idle (the idle read on 1.6.1170 only), or while anything else has the left hand. Harbinger absent: the legacy direct equip is unchanged; Harbinger present but declining: MFO stays out (no fallback). Log: one `[equip-auth] <id>: torch declaration STARTED/STOPPED (reason)` line per transition. Field test: Sven out of combat in town with the torch rule, grep `torch declaration`.
- **2026-10-20 `feat/mfo-wear-helmets` (ClickUp 86e3phy41, marth ruling 2026-10-12; review round 1 fixes 2026-10-20; merged 2026-10-20; NO co-save LAYOUT change, value-space only):** "Wear helmets". New MCM toggle `bWearHelmets` (Logistics page, default ON) plus a per-follower **Helmets** button on the Gambits tab beside **Class** (Default / Wear / Never, same list picker as Class, so d-pad, [A] and [B] work). A helmet is an ARMO with keyword `ArmorHelmet` or `ClothingHead` (circlets, wigs and hair accessories are not). OFF for a follower (`Logistics::WearsHelmets`): no helmet is looted, bought (town errands too; a stored errand order keeps its plan-time answer, MFO-B396) or chosen to wear. With Harbinger's ch.17 authority a helmet is never declared, so the seat refuses its re-equip (Armor is always owned; `APMF_API.h` untouched). MFO does NOT unequip a worn helmet (marth 2026-10-20): it stays on until a Harbinger strip facet lands. Every carried helmet stays in the bag (keep set + no worn force-sell). Harbinger absent: MFO just never equips one. The override persists in bits 1-2 of the FLWR v5 `mfoEnabled` byte, written only while MFO is on for him (accepted by marth: a follower saved with MFO switched off for him loses his override). NEEDS LOCAL (Deck): toggle OFF on a follower carrying helmets, then a cell load (outfit re-apply refused), then a vendor visit (helmets not sold or bought).
- **2026-10-19 `fix/mfo-town-counter-drop` (town cleanup, ClickUp 86e3t1mx7; merged 2026-10-20; NO co-save change):** the learned vendor counter and the Harbinger placement of an off-screen follower are REMOVED (marth: low confidence, vendors move around in many lists): `logistics/ErrandCounter.cpp/.h` and `apmf/Place.cpp` deleted; the browse beat stays (the follower walks to wherever the vendor is, browses, trades); `APMF_API.h` stays v28. MFO-B343/B344/B370/B371 closed as obsolete. The temple's blessing reason is now the world state (an active effect whose MGEF carries KYWD MagicBlessing 000FB98C) instead of the session ledger; the once-a-day temple try stays as an anti-thrash only. A fully stocked, blessed follower plans no shop or temple stop but the INN-ONLY trip (marth: he walks to the inn and stays; R7's "the inn alone is never a trip" is overturned, `Rest::Augment` + `TryStart` empty-shop return); `TripDone` stays as the once-per-visit end. The R4b entry below is superseded.
- **2026-10-19 `feat/mfo-town-p2-r4b-place` (town phase 2 R4b, ClickUp 86e3t1mx7; merged 2026-10-20; needs Harbinger main de2cba9, ABI v28):** an off-screen errand follower is now FOUND AT THE COUNTER. At the OUT_SIM arrival (TRADE_SIM), when the learned counter is CONFIRMED and in an INTERIOR cell, MFO asks Harbinger's new Place facet (`kIntent_Place`, one engine move) to put him 70 u in front of the vendor, facing him, flags always OnlyIfUnloaded + RefuseIfPlayerPresent + SetYaw. The outcome is polled and logged once: `PLACED`, `placement REFUSED (why N)` or `placement FAILED`; a refusal or failure leaves him where the engine has him, MFO never moves him itself. Exterior counters are not placed (`exterior counter: not placed (APMF-B152)`). ABI < 28: one `[place]` warn, no placement. No co-save change. `APMF_API.h` mirrored at v28 (md5 96baad3dc286776fc862aa9b79a8213a). Field test: grep `placement` and `PLACED` in MFO.log, `[place]` in APMF.log.
- **2026-10-25 `feat/mfo-substrate-followup` (needs Harbinger `fix/apmf-ooc-substrate`; NOT merged; `bSubstrateCasts` default stays 0 until the field run):** the OOC substrate pair now (1) backstops at 27.5 s of UNPAUSED game time (10 s tree-start floor + 15 s cast TTL + 2.5 s), was 17 s wall-clock; (2) files its cast claim at `kCastMaxTtlMs` (15 s) instead of the 6 s heal TTL; (3) applies the cast-stance combat style (MFO_CastStyle, iCastControl > 0) to the follower while the pair stands and clears it when the pair ends, so spells no longer score 0 under the substrate. One `[substrate] ... WINDOW:` line per window names the style and the backstop budget. Review round on 43906e5: the pair holds the cast style through its OWN ownership bit, so a combat-table stance (stale, or a party-combat one) never lands on the substrate controller and the party-OOC teardown still clears the table's stance and its equip claim; a real fight during the window ends the pair's cast style and writes the engine's own style back on the controller the fight keeps (`[wstyle] ... RESTORED`). Backlog MFO-B471.
- **2026-10-19 `feat/mfo-substrate-s3` (substrate round R3 = slice S3, plan `_evidence/2026-10-18-designs/SUBSTRATE-TO-OOC-PLAN.md`; NOT merged; needs Harbinger main 867be86, ABI v27):** MFO becomes the out-of-combat client of Harbinger's combat substrate, behind ONE INI-only switch `bSubstrateCasts` (MFO.ini [Debug], default 0). ON: an out-of-combat heal, buff or summon (fire-and-forget only) files a ch.27 substrate plus a ch.8b cast claim, and the follower's own AI casts it with the real animation (AUTO becomes one recipient per cast, the neediest first). Never while the player sneaks. Concentration (S5) and hostile OOC casts (R4) are unchanged. A refused or unopened substrate is logged as an ERROR and the cast is skipped, never sent down the direct road. OFF or Harbinger absent: unchanged. Harbinger present but the substrate unavailable: one ERROR per session, today's road. `APMF_API.h` mirrored at v27 (md5 bfdcb9f95e72814b935257b55ce7d4bf). Grep `road=substrate-claim` in MFO.log. Field test: plan F2 / P4 (switch ON for the run). Review round on 733c20cc: no cast rule runs while a pair stands, and the concentration claim branches are combat-table only (an out-of-combat concentration non-heal now always takes the direct stream, also with the switch OFF); a real fight is also read from InCombat; AUTO tries recipients in need order; a never-fired open retries at the short floor. MFO puts nothing in hand (marth: the equip is Harbinger's, a separate APMF round); `[substrate] ... OPEN: spell in left hand = yes/no` shows it. Backlog MFO-B332..B336.
- **2026-10-19 `feat/mfo-town-p2-r7-inn` (ClickUp 86e3t1mx7, TOWN PHASE 2 round R7: inn + temple; NOT merged; needs R6 merged first; ESP REGENERATED, deploy DLL + MFO.esp together):** one complete trip per town visit, ending at the inn. The inn is the LAST stop of every trip: the follower buys a small food stock from the innkeeper (food judged from its own effects like a potion), eats a meal, and STAYS at the inn (Eat then Sandbox, Sleep at night with an unowned/player-owned bed) until the player leaves town or combat starts; entering the inn does not make him rejoin (marth 2026-10-19); the Board reads "Resting at <inn>" for the stay, on and off screen. Before the inn he visits the temple when diseased or not blessed today (once per game day): kneel idle, then the ch.9 Activate package on the shrine so the shrine's own script blesses/cures him; off screen the blessing is OWED (logged). After a trip ends no new errand is planned for him until the player leaves town. Sixteen new work PACKs (`0x906-0x915`, Activate/Sandbox/Eat/Sleep x 4 slots) offered through Harbinger ch.9 with a run-time target/location write; `kMaxShopStops` 4 -> 5 so one trip covers every need; ERND v2 stop kinds `"temple"`/`"inn"` are new STRING VALUES (no layout/version change). INI-only `bErrandInn`, `iInnMeals`, `iInnFoodStock`, `iTempleGameMin`. NEEDS FIELD: P-PKG-LOC (the Location write has never run in the field), P-INN-2 (bed use), P-TEMPLE-1 (OnActivate with him). Not built: eating at combat start. See MAP.md "Town phase 2 R7".
- **2026-10-19 `fix/mfo-riften-1019b` (LoreRim Riften field run 14:12-14:28; NOT merged):** (1) a teammate in combat whose ONLY target is Harbinger's substrate anchor (Sven, after the Swiftly Order Squad teleport) is a Harbinger LEAK, not a fight: not party combat, no combat table, no combat style, one ERROR line per episode (`[sched] <id> is in combat with ONLY Harbinger's substrate anchor`). (2) An NPC using a DOOR no longer re-admits gated loot; only the player's act, the record's own gate ref, or a lever-like activator does (the `[loot] GATED ... re-admitted` line names the reason). (3) New `logistics/StuckAtOrigin.cpp`: 3+ different loot targets blocked within 300 u of one point = the follower is stuck himself; the excursion ends, the ch.19 road is released and he returns to follow, with loot suppressed for him until he has moved more than 300 u (position-based, no timer; the line logs swimming + cell). marth: Sven was stuck underwater under stairs (`[loot] <id> is stuck himself at (x,y,z) ...`). (4) The `TELEPORTED to the player` line says the source is INFERRED (within 50 u = MoveTo(player), ~450 u behind = AFT NG, else unknown). (5) The errand PLAN line adds his OWN distance to the shop; ARRIVED adds the straight-line distance covered. The stuck follower is also run through a strict 'really stuck' check that starts at detection (20 s of follow, moved < 150 u, player > 300 u away and not closing, no combat / dialogue / mount / errand / world transition) and, only then, activates the nearest unlocked LOAD door within 1500 u as him (main thread; the engine fades and teleports an NPC through it; `RESCUED via door ...` or a loud `rescue did NOT move him` 3 s later; `NEAR-MISS` lines log the values). The anchor-leak test is applied only at the party-combat count, the Scheduler's combat-table skip and the combat style (everywhere else a leaked teammate still reads as in combat). New verified-address row `StuckAtOrigin.TESObjectREFR.ActivateRef`. No co-save, ABI or APMF change.
- **2026-10-19 `feat/mfo-town-toasts` (marth 2026-10-19: "I concede to town toasts, off by default on for me"; NOT merged):** new `bTownToasts` (MCM toggle beside the town errands one, default OFF) posts one informational HUD line when a follower begins trading at a shop (arrival, or the off-screen simulation reaching the shop): "Auri is trading with Niranye." No amounts, no failure notices. No smithing errand kind exists yet. Supersedes the earlier "no HUD messages for town errands" ruling. No co-save or ESP change. See MAP.md "logistics/Errand.cpp".
- **2026-10-19 `feat/mfo-town-p2-r3-board` (ClickUp 86e3tambj, TOWN PHASE 2 round R3; NOT merged):** the Followers tab shows where every follower is ("with you", or his cell / location name, active or retained) and, on an errand, a second line with what it is doing ("Walking to X", "Trading with X", "Off-screen: trading at X", "Heading back"). New `Errand::Describe` (physical and simulated, thread-safe copy). Toast strings for the next errand kinds (working, resting, praying, visiting a fence) are written but nothing calls them yet. No co-save change, display only. NEEDS FIELD: rows on and off screen, a retained follower keeps his cell.
- **2026-10-19 `feat/mfo-town-p2-r2-prices` (ClickUp 86e3tambj, TOWN PHASE 2 round R2; NOT merged):** the follower's own Speech and perks drive his prices (marth Q6). New `logistics/Pricing.{h,cpp}`: buy/sell multipliers from the real GMSTs plus the kModBuyPrices / kModSellPrices entry points (evaluated on the main thread while he is loaded, cached per follower x vendor, 60 s window), Economy's sell rows priced per vendor, `PlanBuy` budgets with the buy multiplier, NEW 11th Papyrus native `GetBuyPrice(token, form)` (appended), `MFO_Trade.psc` pays it, `MFO_Trade.pex` recompiled and force-added. MFO-B323 closed. Log: one `[econ] ... price @ vendor` line per trade, `price refreshed on main` per refresh, `no cached perk-adjusted price` when only Speech is known. DEPLOY: DLL + `MFO_Trade.pex` TOGETHER; the `marth-mods` MFO copies list now includes `out/Scripts/MFO_Trade.pex` (coordinator, 2026-10-19), and the `.gitignore` line for it is gone (the file is tracked like `MFO_MCM.pex`). One quote per trade: the vendor is deferred one scan while the first perk-adjusted value is computed. NEEDS FIELD: Speech 15 vs 80 prices, a Haggling-perk follower, gold delta == logged GetBuyPrice x qty.
- **2026-10-19 `feat/mfo-town-p2-s-rows` (ClickUp 86e3tambj, TOWN PHASE 2 round S; NOT merged):** three self-check rows (`HandleEntryPoint` 23526 / 23073, `TESCondition::IsTrue` 29888 / 29074, `TESQuest::CreateRefHandleByAliasID` 25066 / 24537; verified on 1.6.1170, 1.5.97 and 1.7.104, 63 rows each) and the thin guarded wrappers `logistics/TradePerks.cpp` (`EntryPointValue`, `ConditionTrue`, `AliasRefHandle`; refused -> no answer, never a fallback). No phase-2 behaviour yet. The one change to existing behaviour: every `Packages.cpp` alias read now goes through the verified reader. On the three supported builds nothing changes; a refused reader logs `[selfcheck] seat TradePerks.TESQuest.CreateRefHandleByAliasID REFUSED` and each sweep names the alias it skipped (VR has no table, so its alias reads are now refused). Field observable: `[selfcheck] ... 63/63 verified`.
- **2026-10-19 `fix/mfo-claim-through-load` (ClickUp 86e3qmmef + the LoreRim 2026-10-18 load-gap finding; NOT merged):** marth: "Keep the claim through loads". At every load screen the roster sweep dropped a follower (Sven loads 5-40 s after Auri) and `ReleaseHeldState` handed back his ch.17 equip claim; in that gap the engine stripped worn gear (Sven's declared ring, 3 of Auri's 4 armor pieces) until the re-claim re-declared. Now `Followers::Refresh` treats a drop within 60 s of a world transition (LoadingMenu, worker gap, interior/worldspace change, position jump) of a STILL-ELIGIBLE teammate as TRANSIENT: the holds that steer him (loot/cast/retreat packages, target latch, ch.21-24 and cast claims) are released at once, the ch.17 claim + declaration + gear ledger + force-hold stand, the rest released later only if he stays absent 60 s or stops being eligible. Sven's `-`/`+` pairs in the 10-14 and 10-18 logs ALL follow main-thread stalls (load screens), so they are the same cause. Every drop line now names its reason. Field observable: `[follower] - <id> (transient, ...KEPT...)` then `back after Ns -- his equip claim and declaration stood`, and NO `[equip-auth] <id>: release` / `claim ... (service, new claim)` at a load.

The "YOU ARE HERE" block below still reads 2026-09-07 and has NOT been rewritten.
Read it as history and this block as current.

- **2026-10-19 `fix/mfo-errand-field-1019` (LoreRim field fixes; NOT merged):** a walk that ends in failure now backs that (follower, shop) off 120 s, doubling per repeat to 15 min, so the planner picks the next candidate instead of re-walking the same top vendor (a DONE at that shop forgives it; session-scoped, not saved; the simulation's own DONE does not reset it). A walk Harbinger cancelled for combat while MFO sees none logs a WARN. A trade now stores the chest's gold AFTER the trade (sold gold out, spent gold in; a probe keeps the read), so the planner no longer counts gold the vendor already paid out. The errand finish line names the shop faction for a place walk. A talk idle Harbinger reports Unconfirmable because dialogue idles raise no event (why=3) holds the beat for its normal dwell and skips the fallback idle. No co-save change.
- **2026-10-19 `fix/mfo-substrate-not-combat` (ClickUp 86e3pu939; NOT merged; pairs with APMF `fix/apmf-substrate-fixes`, ABI v26):** a Harbinger combat SUBSTRATE is not combat for MFO (marth 2026-10-13: "Certainly not. It only exists to facilitate actions"). With Harbinger ABI >= 26, a follower held in a substrate is not party combat, shows no HUD combat glyph, gets no combat style or target redirect, runs no combat table and interrupts no loot / lockpick / LotD work; real combat during the window counts at once. Errands, LotD trips and lockpicks are not aborted by a substrate. Older Harbinger: unchanged. Retest: the substrate dry run with both DLLs.
- **2026-10-19 `feat/mfo-town-p2-r8-smith` (ClickUp 86e3t1mx7, TOWN PHASE 2 round R8; NOT merged; built on R7):** smithing and tempering errands. A follower's worn weapons and armor are tempered up to what HIS Smithing and tempering perks allow (the engine's own formula, `HandleEntryPoint` 76 with the item, read at plan time), using the engine's own improve recipe for the materials. The materials are bought on the town trip and picked up in the field regardless of gambits (only what is on his current want list), then he works at the town's sharpening wheel (weapons) or armor table (armor): the station animation is a Harbinger ch.9 offer of R7's Activate work package, the new health is written with `WornObject.SetItemHealthPercent`, read back, and only then are the materials consumed. Off screen only armor is tempered and weapons wait. New INI-only keys `bErrandSmith`, `iSmithWorkGameMin`, `bErrandSmithFurniture`. Co-save: only the new string opcode `smith` in the ERND stop kind (no layout change). Field probes still needed: P-SMITH-1, P-SMITH-T, P-SMITH-W. See MAP.md "R8".
- **2026-10-19 `feat/mfo-town-p2-r6-fences` (ClickUp 86e3t1mx7, TOWN PHASE 2 round R6; NOT merged):** fences and spouse stores. A follower visits a fence (a vendor that buys only stolen goods) only when he owns the fence perk (`iFencePerkID`, default 00058F79) AND the fence is unlocked for the player by its own vendor conditions (Tonilia = the Thieves Guild stage; evaluated on the main thread and cached). When the player is married, the spouse's store (a conditioned `ServicesSpouse*` faction the spouse belongs to) is offered as an ordinary errand stop. Stolen goods sell ONLY to a fence (a fence takes nothing else); a base carried partly stolen sells nowhere. A fence stop toasts "X is visiting Y." No co-save change. Not done: a type-12 fence whose vendor is not loaded (Niranye). See MAP.md "R6".
- **2026-10-19 `feat/mfo-town-r1b` (ClickUp 86e3t1mx7, TOWN UPDATE round R1b; NOT merged):** the off-screen half. A follower who leaves the loaded area mid-errand is SIMULATED against the real merchant chest and gold on the game clock (walk estimate + `iErrandTradeGameMin`), picks up physically if the player walks in, is placed back at the shop door (or behind the player) when done, and is recalled when the player leaves the town; the shop list now includes interior shops read from the vendor factions' PLVD place (layout verified by disassembly on 1.6.1170 only). Passive `[errand-pos]` drift lines every 5 s; the hold package is not built. R2 (`ERND` co-save) is next. See MAP.md "R1b".
- **2026-10-19 `fix/mfo-ranged-approach` (LoreRim 2026-10-18 Auri vs a flying dragon; NOT merged):** (1) the ch.24 OFFENSE approach (`apmf/OffenseApproach.cpp`) no longer reacts to one LoS sample: a claim needs the all-occluded verdict to have held `kSightDwellMs` 1.5 s, and a claim releases only after sight has held 1.5 s (`NoteOffenseSight`, called by `Evaluator.cpp` `PickFoe` on a sighted pick; the old 4 s refile gap after a sight release is no longer used there, the dwell debounces instead). The walk goes straight along the line to the 1024 standoff and stops when sight is stable (no sideways firing-position offset yet, that would need a Harbinger point-goal facet). Logs: `CLAIMED ... occluded for N ms`, `released (sight returned: ... in view for N ms)`. (2) `Loadout.cpp` Tick: the bow/left-weapon give-back after a heal claim waits `kHealQuietS` 2 s after the last tick that saw a heal claim on the left hand (log `two-hander give-back DEFERRED: a heal claim held the left hand within the last 2 s`), so back-to-back heal gambits no longer draw/put away the bow every 1-2 s. (3) `PickFoe`'s confidence chase cap is waived for a foe Harbinger holds the engagement on (ch.20 pin / ch.21 entry) that also targets the follower (marth: "Keep it if the foe is also engaged with the follower"); log `[sense] ... chase cap waived: engaged both ways`. Also: an Unknown LoS verdict is neutral for the offense dwell. Field check: no `CLAIMED` followed by a release within ~3 s on a flickering line; `[loadout] restored` no more often than once per heal burst.
- **2026-10-19 `feat/mfo-town-r2` (ClickUp 86e3t1mx7, TOWN UPDATE round R2; NOT merged):** a sixth co-save record, `ERND` v1 (new record, no existing layout touched), saves every errand in progress, physical or simulated: identities as FormIDs, the stage as a string opcode, the trade flags and the game-day clock. The trade order itself is never saved. On load the entries wait until the player is in the world, then: a gone, dead or dismissed follower (or errands switched off) drops the errand. A follower who loads at the shop with the player picks up and trades on screen (the trade is planned again from his live inventory). A follower still unloaded 3 s after the load drops a trade that had not run (marth's ruling: a save before the off-screen trade ran drops it) and walks back on the game clock. Leaving town still recalls him. A trade in flight at the save is never replayed. A save with no errand writes no `ERND`, an older save loads with nothing to restore, and an older DLL skips the record. See MAP.md "R2" and the co-save section.
- **2026-10-19 `feat/mfo-town-r1b` (ClickUp 86e3t1mx7, TOWN UPDATE round R1b; NOT merged):** the off-screen half. A follower who leaves the loaded area mid-errand is SIMULATED against the real merchant chest and gold on the game clock (walk estimate + `iErrandTradeGameMin`), picks up physically if the player walks in, is placed back at the shop door (or behind the player) when done, and is recalled when the player leaves the town; the shop list now includes interior shops read from the vendor factions' PLVD place (layout verified by disassembly on 1.6.1170 only). Passive `[errand-pos]` drift lines every 5 s; the hold package is not built. R2 (`ERND` co-save) followed, see the entry above. See MAP.md "R1b".
- **2026-10-19 `feat/mfo-town-r1a` (ClickUp 86e3t1mx7, TOWN UPDATE round R1a; NOT merged):** with Harbinger ABI >= 24 and `bTownErrands` ON (default) the instant proximity trade is RETIRED: a follower sells, restocks and buys only on a physical town errand (ch.19 walk to a loaded shop vendor, ch.1 hold + ch.12 talk / give / take idles, the unchanged TradeBridge trade). **Consequence, intended per marth's rulings: outside City / Town / Settlement locations nobody trades, and a sell errand needs the vendor-accepted rows worth >= `iErrandMinSellGold` (100 g) or carry weight > 80 %, so junk and off-role gear accumulate between towns.** Harbinger absent or older, or `bTownErrands` OFF = the old trade, unchanged. An errand that ends while the follower is unloaded and the player is elsewhere recalls him with a Papyrus MoveTo behind the player (R1b replaces this with the off-screen simulation). R1b (simulation) and R2 (`ERND` co-save) are later rounds. See MAP.md "logistics/Errand.cpp".
- **2026-10-18 `fix/mfo-potions-roles` (ClickUp 86e3t1gfq / 86e3t1gfu / 86e3t1gfv; NOT merged):** (1) a potion with ANY Hostile or Detrimental effect is never a restorative (`PotionRestores`, `logistics/Upkeep.cpp`; drink AND loot; Requiem Skooma was read as a 1,000,000-point Health potion) and `DrinkBest` ranks by `PotionMagnitude`. (2) `ComputeWeaponRoles` (`logistics/Gear.cpp`): weapon roles come from gambits, `ResolveBaseClass` and owned bow/crossbow perk ranks, NOT from what is carried (carried signal only until the perk-vote mirror is first stamped, `StyleVotesReady`); a bow outside the ranged role/ammo family no longer buys a bow upgrade and is no longer protected from the sell list (`Economy.cpp` `offRoleLauncher`). Roles: explicit class sets the base role, equip-melee/equip-ranged gambits OVERRIDE (add that role for any class), Auto uses perks then the class vote. `ShedOffRoleWeapon` no longer drops or hands anything back (marth: selling only; inter-follower trading/bartering is a possible FUTURE road, not built). Off-role MELEE keep (`SwapUp.cpp` `ComputeKeepSet` buckets 1/2) is NOT changed yet, so an off-role melee weapon is protected from the sale as the best of its bucket (next round). (3) the post-load gem reconcile waits for the vote mirror (`Service.cpp`). (4) loot scan line gains `offlimits=`.
- **2026-10-18 `fix/mfo-keepset-roles` (follows fix/mfo-potions-roles; NOT merged):** `ComputeKeepSet` (`logistics/SwapUp.cpp`) gates the 1H/2H keep buckets on the melee role (`keepMeleeTargetClass`, once the roles are final: perk mirror stamped or VR), so an off-role melee weapon is no longer kept and the sale path sells it (mage backup, silver slot, dual-wield runner-up unaffected; stock/relic/quest/excluded/gemmed protections run in the sell loop). Shield keep is role-based (one-hand melee role, not dual wield), so a Melee-class spellsword with a heal gambit keeps his shield. The loot-side superseded-gear DROP is gone too (`PlanRoomForSwapUp` / `CommitSwapUpDrops` deleted; an upgrade that does not fit is skipped, logged `no room -- kept for sale at the next vendor`) and so is the ammo swap-up's drop-obsolete-back-into-the-body (obsolete stacks wait for the sell list). Hand-backs to the player are gone except QUEST items: `KeepHeadClear` (`Gear.cpp`) only takes a foreign playable non-rendering armor piece OFF (non-playable creature armor is still deleted), and `ArmorWontRender` keeps it out of every wear pick (`EquipAuthority.cpp`) and the keep set (`SwapUp.cpp`) so it sells; `HealExcludedWeapon` (`Upkeep.cpp`) hands only a quest-bound excluded weapon to the player; another excluded playable weapon is kept and unequipped ONCE per (follower, item) per session (no per-item equip-deny road exists: the ch.17 scope is per category and Harbinger has no item-deny, an APMF tier-A item). Keep buckets: an equip-melee gambit overrides any class in keep, loot and buy EXCEPT a base Mage keeps the dagger-sidearm contract (bMageDaggersOnly; cast/Equip.cpp daggerMelee); the off-role melee gate yields to a one-weapon never-disarm floor only for a follower WITH a weapon role who carries none of it. The GemRules put-it-back roads stay (marth: "Keep putting it back"). `ShedOffRoleWeapon` lost its drop/hand-back code (Lotd deposit bookkeeping + fists log remain); inter-follower trading stays a possible future road, not built.
- **2026-10-13: Taunt ships DISABLED via `[Taunt] bTaunt = 0` (INI-only, default 0) pending the 2026-10-13 field defect (ClickUp 86e3pyjk2; marth: "Shelve its fix for next week and disable it in the release we are working on"). A Taunt gambit is skipped transparently (`Taunt::Fire`); release cleanup still runs.**
- **2026-10-13 `fix/mfo-equip-self-violations` (ClickUp 86e3pyhxv, merged to main 2026-10-13; pairs with APMF fix/apmf-equip-enforce-all): MFO never makes an equip its own declaration forbids** (marth: Harbinger ch.17 enforces every declared category by default and "a claim binds its owner", so Harbinger will refuse MFO's own violating equips). (1) `Loadout.cpp`: `EquipBack` returns bool and SKIPS a give-back of a shield when `EquipAuthorityDenies(id, Shield)` (log `give-back ... SKIPPED`); `Prepare` books NO `displacedLeft` debt for such a shield (log `no give-back debt booked`); the combat-end shield backstop keys on `Scheduler::PartyCombat()` (new accessor on `g_partyCombat`, worker-only) not the follower's own `IsInCombat()` (the 11:45:23 mid-fight shield restore). (2) Direct-equip audit, see the table in the branch report: `cast/Equip.cpp` `EquipShieldOnMain` refuses a denied shield; `logistics/Gear.cpp` weapon equip-in-place is skipped when the declaration OWNS that hand. All other sites are covered (hand/category unowned, legacy authority-absent road, or claim already released). (3) `logistics/EquipAuthority.cpp` `RefreshEquipDeclaration` DEFERS the declaration while `ProgAllocator::ReapplyPending(id)` (mutex-guarded value mirror published from the main thread by `PublishReapplyPending`, `progression/Allocator.cpp`; republished on reapply, poll, enroll/forget, post-load, ClearAll). Field observables: `[equip-auth] <id>: declaration DEFERRED` once, then `declare n=` with the real `denied`; no `[loadout] ... restored 1 displaced item(s)` shield equip mid-fight; `give-back ... SKIPPED` on a no-shield follower. REVIEW-NEEDED threading: the pending mirror is the one new cross-thread read.
- **2026-10-13 `fix/mfo-drop-uncarried-holds, merged to main 2026-10-13):** `RefreshEquipDeclaration` (`logistics/EquipAuthority.cpp`) drops a right/left hold or one-shot placement whose item the follower no longer carries (inventory count 0, same worker call as the builder's own `GetInventory`), logs `[equip-auth] ... not declared -- no longer carried` once per (follower, item), so the hand is unowned and the AI arms it. Armor and ammo (already chosen from the inventory) unchanged.
- **2026-10-13: v2.6.2 RELEASED (Latest) with Harbinger 0.13.1 (ABI 24).** Taunt gambit (idle confirmed via GetIdleState), held engagements + engage-range drop (no waits), animated in-combat casts (self-flip heals, wards/buffs at allies, AUTO one foe at a time; UNANIMATED log), Foe targeted: Unholy, focus filter, downed-ally heals, weapon weighting OFF (bWeighWeapons=0, batch D), FWPN load lock check. Deployed to LoreRim + Tuxborn (main c4ced81 / APMF 16585ee). Mostly UNTESTED in play: checklist ClickUp 86e3pu3m2. Harbinger combat substrate S2a ships ON but has no client yet; dry-run field test: anchor invisible, followers keep moving, BUT battle music starts (after a real fight) and MFO treats it as combat -- marth: 'Certainly not. It only exists to facilitate actions.' Next week: ClickUp 86e3pu939, then MFO client S3.
- **2026-10-05 F2b: Skyrim 1.7.104.0 support on branch `feat/mfo-1.7.104` (NOT merged, needs the tier-A review).**
  MFO adopts the MIT CommonLib fork main `71021ae0` (registry baseline `d568e7f7`, port 3.7.0#17: upstream sync
  2024-09 + F2a). `Runtime::Known()` now includes exact 1.7.104, opened per seat on disassembly proof only (no
  1.7.104 install exists). Proof tables: `Docs/ENGINE_NOTES.md` §0.49 and `Docs/VERIFIED-ADDRESSES.md` (1.7.104
  column 56/56, cross-checked against the fork's id table revision 3). Fork `57be9d67` (registry #20) builds that
  table INTO the DLL: players install nothing extra. Tier-A review of 250f247: FIX FIRST on one SEV-2 in the fork
  (SkyrimVM +0x10 on 1.7.104), fixed in the fork and adopted; two engine classes MFO depends on change layout on
  1.7.104 (SkyrimVM, PlayerCharacter), both through fork accessors. The old "1.7.104 stays
  DEFERRED" notes below are superseded. Field observable: `[runtime] 1.7.104.0 supported ... (exact 1.7.104)`,
  `[selfcheck] ... 56/56 verified`.

- **2026-10-12 v2.6.0 "Roster removal, gem choice and attack on sight" (released as Latest).** Stamp `77a5bfa`, CI run 38303538469, DLL sha256 `0a1b68179e2e`, https://github.com/marthofdoom/MFO/releases/tag/v2.6.0. Merges d4f09c4 (M2 roster remove), e4f7d6d (F3 gem relevance, needs MEO 1.0.20 and bMeoAwareGems), 57d387c (M1a equip and gem fixes), cc1d73c (M1b spell picker sort), 3ee638b (engage on sight territorial creatures, sEngageOnSightSkip). Needs Harbinger 0.12.0+ (ABI 21). No stamp, tag or hashes yet. Not yet tested in game. Backlog: MFO-B247, B248, B249, B250, B251.
- **2026-10-12 RELEASED v2.5.0 "Silver ammo and perks followers can use".** Merges 9313905 (silver ammo for ranged followers, loot restock follows bEconomy + bEconomyBuyGear, EquipAuthority ammo seam) and 6785897 (perk owner remap P1: part player-only marginal, fighting-alone family dead with refund, owner-view perk text). Needs Harbinger 0.12.0+ (ABI 21 unchanged). No INI key changed. No stamp, tag or hashes yet. Not yet tested in game. Backlog: MFO-B245, MFO-B246. Stamp `f9bf497`, CI run 38274547161, DLL sha256 `07c0cd8a1ab1`, published as Latest at https://github.com/marthofdoom/MFO/releases/tag/v2.5.0.
- **2026-10-12 RELEASED v2.4.0 "Silver weapons and cast fixes" (current version).** Stamp commit `21c272e`, CI run 38266888800, DLL sha256 `44e63d25d737`, published as Latest at https://github.com/marthofdoom/MFO/releases/tag/v2.4.0 (with Harbinger v0.13.0). Silver gambit (act.equip_silver, Foe: Unholy), bucket 3 (entry-less perks, right-first hand gate for Auto hybrid, AUTO concentration fan billing). Needs Harbinger 0.12.0+ (ABI 21 unchanged), deploy with Harbinger v0.13.0. Docs refreshed: README, Docs/GAMBIT-GUIDE.md, CHANGELOG. CI run, tag and hashes: releases/v2.4.0/MANIFEST.txt. FIELD-TEST PENDING.

- **2026-10-12 RELEASED v2.3.0 "Gems, heal reach and Harbinger client mode" (PUBLISHED, current version).** Cut from main `2576701` plus the release
  Stamp commit `7c08c30`, CI run 38216009063, tag `v2.3.0`, DLL sha256 `1dbdf79f...`.
  commit. Heal reach (LoreRim Requiem 30u), decision rulings, MEO gem rules (`[gems]` status line), engage on sight without retreat, double cursor
  fix, loot reachability, offense approach (1024 standoff, touch 128, 15 s regular movement), Harbinger client mode (cast guard ch.25, no MFO hooks
  on Harbinger seats). Requires Harbinger v0.12.0 (ABI 21). Docs refreshed at the cut: README (status, retreat default, requirements, what is
  new), new `Docs/INI-REFERENCE.md`, CHANGELOG. **Standing rule (marth 2026-10-12): every GitHub release updates the README and all relevant
  docs.** The zip still excludes `MCM/Settings/MFO.ini`. Deploy as a pair with Harbinger v0.12.0. FIELD-TEST PENDING.
- **2026-10-07 CUT v2.2.2 "Retreat needs a sustained low, and is off by default" (DRAFT release, current version).** Stamp commit `de3dcf6`, CI run
  37561372378, DLL sha256 `e7b24335...`, tag `v2.2.2`. Zip `releases/v2.2.2/MFO-v2.2.2.zip`. DRAFT, marth publishes; Nexus text in the session
  scratchpad `release-2.2.2-nexus.txt`. Retreat trigger needs ~1.5 s below the floor, one hit capped, magicka out of Vitality, never out of combat;
  bAutoRetreat defaults OFF (existing settings kept; engage on sight idles while it is off). Zip still excludes `MCM/Settings/MFO.ini`.
  Requires Harbinger v0.11.2. **FIELD-TEST PENDING.** v2.2.1 draft is superseded.
- **2026-10-07 CUT v2.2.1 "Heals that finish, and fixes from the field" (DRAFT release, current version).** Stamp commit `15ff497`, CI run
  37549235165, DLL sha256 `c316c502...`, tag `v2.2.1`. Zip `releases/v2.2.1/MFO-v2.2.1.zip` (sha256 `faac6836...`). GitHub release is a DRAFT,
  marth publishes it after the Deck test; Nexus text in the session scratchpad `release-2.2.1-nexus.txt`. Heal holds until full, lost-LoS
  approach, out-of-magicka exit, offense frees while a held heal is blind, combat casts wait for the controller, self buff never at an
  enemy, no own-rule offense preempt, cloaks back in the picker. **The zip no longer ships `MCM/Settings/MFO.ini`** (2.2.0 did and reset
  every updater's MCM settings; `release.sh` now asserts it stays out). Requires Harbinger v0.11.1. **FIELD-TEST PENDING.**
- **2026-10-06 SHIPPED v2.2.0 "Animated casts in combat" (superseded by v2.2.1; its zip wrongly shipped MCM/Settings/MFO.ini).** Stamp commit `3272a56`, CI run 37536760580, DLL sha256
  `bbba8896...`, tag `v2.2.0`. Zip `releases/v2.2.0/MFO-v2.2.0.zip` (sha256 `fec989a7...`, NOT uploaded to Nexus yet, marth uploads;
  paste text in the session scratchpad `release-2.2.0-nexus.txt`). Batch A (animated in-combat buff, held-heal, proxy and approach casts),
  heal hold until fire, spells-only idle-hand floor, spell picker hide + MGEF tooltips, Enemy/Self targets, AUTO nature-undeclared guard.
  Requires Harbinger v0.11.0 (ABI v20) for the full set. Progression add-on unchanged, not re-shipped. **FIELD-TEST PENDING**, deploy as
  a pair with Harbinger v0.11.0.
- **2026-10-05 SHIPPED v2.1.0 "Skyrim 1.7.104 support" (superseded by v2.2.0).** Stamp commit `2e8bb7b`, CI run 37379635412, DLL sha256
  `670222a5...`, tag `v2.1.0`. Zip `releases/v2.1.0/MFO-v2.1.0.zip` (NOT uploaded to Nexus yet, marth uploads). Includes everything
  merged since v2.0.16 (1.7.104, skill drift hold, mage clothing, HMS core, translations, lockpick sounds, heal starve fix, the
  Logistics MCM blank row fix). The i18n translator-kind import merge was reverted and is NOT in. Nexus kit (description +
  changelog bbcode) is in `releases/v2.1.0/`. Deployed to LoreRim on this machine with Harbinger v0.10.0. **FIELD-TEST PENDING**
  on 1.7.104: nobody has run MFO there yet.

- **2026-10-01 SHIPPED v2.0.16 "Heals are animated in combat again" (superseded by v2.1.0).** Commit `4624e91`, CI run
  36880174711, DLL sha256 `bd4e54f5...`, tag `v2.0.16` pushed. Zip `releases/v2.0.16/MFO-v2.0.16.zip` (NOT uploaded to
  Nexus yet, marth uploads). Deployed to the Deck (Tuxbornrc1) 2026-10-01: MFO.dll, MCM config.json and MFO_Trade.pex.
  marth's own INIs were left untouched. Backups: `*.bak-1001` next to each file, plus
  `Projects/_research/deck-backups/2026-10-01-pre-release/`. **FIELD-TEST PENDING** (use the animheal-p2 field plan below).
  NOT included: unmerged branches `feat/mfo-ux-0930` (hotkeys default -1 + migration, followers-tab cell, lockpick
  sounds) and `feat/mfo-lockpick-sndr` (positional lockpick SNDRs, values pending), the cloud agent is finishing both.
  Batch A (ClickUp tag `batch-a-animated-casts`) still open: freeze root cause, remaining cast kinds, second heal on
  the right hand, held-heal move-to, pickup sounds hook (Monday), Jesper's armor source (Monday).

- **2026-09-30 branch `feat/mfo-animheal-p2` (off `main` `d896d74`; NOT merged, NOT deployed; tier A). ANIMATED
  HEALS PHASE 2: combat heals take the ch.8b claim road again (MAP.md §2 cast/ "ANIMATED HEAL CLAIM ROAD";
  CAST-DELIVERY "COMPOSED FORCED CAST").** marth's release gate: no release until every in-combat cast is animated.
  With Harbinger present (needs Harbinger `main` `85a8f2f` or newer: the instant-caster fix `d41ed43` and the self-claim
  handle `12c456e`) and a combat controller, a Heal-kind gambit (cast_self, cast_target / ally / player, AUTO) is cast
  by the follower's own AI: `ComposedCast::ChooseHealRoad` -> `CastOn`'s composed branch (Try + Prepare + LEFT lock).
  AUTO is a series (lowest first, a cast in flight finishes first). No controller -> the direct road, labelled (D1).
  `bHealAnimPackage` default ON, the kill switch. 1.5.97 takes the claim road too (Harbinger's heal seats install on
  every non-VR runtime). **NOT covered, still unanimated in combat:** wards and other non-heal Restoration-school
  buffs (they stay on the direct road; the release gate still needs them), and summons (the one-shot direct cast).
  **UPGRADE (marth 2026-09-30, review F5):** a one-shot migration flips an existing store's old `bHealAnimPackage = 0`
  to 1 at the first launch (marker key `bHealAnimMigrated`; later OFF choices are kept). Check MFO.log for
  `[config] MCM migration: bHealAnimPackage 0 -> 1` (or `... nothing to flip`) once, then never again.
  **DECIDED (marth 2026-09-30, review F4):** a heal re-aims at a lower ally only when the hand is idle between casts
  ("Otherwise there'd be constant switching"). Not a defect (MFO-B171).
  **DECIDED (marth 2026-09-30, review F1 policy):** a heal claim that has not fired is REPAIRED (the heal is
  re-equipped into the left hand under the same claim), never swapped for an instant cast and never released
  beyond the existing state conditions ("Once equipped it's never failed"). Field read: `[heal] ... REPAIR:
  equipped in the left hand but not fired ...` is a WARN and should not appear; the cooldown wait between
  casts is debug-level only.
  **FIELD PLAN (next Deck session; deploy the MFO + Harbinger `85a8f2f`+ pair together, Harbinger's
  `[Probe] bRestoreCensus=1` and `bCasterTypeCensus=1` left at their field defaults):** marth heals himself and an ally
  in combat (Jesper with Fast Healing self + Heal Other / Fast Healing ally rules, and one Auto heal rule), with an
  offense spell rule below the heals. What the logs must show:
  1. **Harbinger `[census]` windows ENGAGE fast, self and ally.** `grep '\[census\].*CLOSE' APMF.log`: every heal
     window reads `ENGAGED (the claimed hand took the driven form)` with `first hand engage` in the low seconds, for
     BOTH `target=self` and `target=ally`. A self window reading `ZERO` or `RESTORE DELIBERATED, the hand never
     took the driven form` is the failure (RC-3 not closed).
  2. **`[ctcensus]` Restore FIRED ANIMATED.** `grep '\[ctcensus\].*CLOSE.*VERDICT' APMF.log`: heal windows read
     `VERDICT: FIRED via Restore (the hand charged: ANIMATED; ...)`. `BUILT ... NOT FIRED` or `NOT BUILT` on a heal
     window is the failure (`NOT BUILT: NO CONTROLLER` means MFO claimed without a controller: a bug here).
  3. **MFO `[heal-obs] ... road=claim ... landed=effect|hp|effect+hp`.** `grep 'heal-obs.*road=claim' MFO.log`: one
     line ~1 s after each claimed heal FIRES, `landed` not `NO`. `*** HEAL NOT LANDING: the claimed cast FIRED ***`
     is the failure. Also `grep 'CFC-fired' MFO.log` (the fire itself, `*** THE ANIMATED PATH ***`).
  4. **No freeze.** The follower keeps moving and attacking while a heal claim stands: `grep 'IDLE-HAND FLOOR'
     MFO.log` shows the floor only while a heal drives, and `grep '\[cfc\].*NO observed cast' MFO.log` stays rare
     (a claim live 3.5 s with no fire). No `[heal] ... combat controller gone` while the follower is visibly fighting.
  5. **Heals not starved by offense.** With a heal rule ranked above the offense rule: `grep 'PREEMPTED the left
     hand' MFO.log` shows the heal taking the hand, `grep 'cast gambit locked' MFO.log` never shows the HEAL rule
     locked out for more than one cast by a LOWER offense rule, and offense keeps firing on the right hand
     (`SATISFIED IN FLIGHT` lines for the heal while offense `CFC-fired` lines continue).
  6. **One road per actor.** In combat NO `FORCE-CAST ... Fast Healing|Heal Other|Healing Hands` direct lines and no
     `[heal] ... no combat controller` lines for a follower who is fighting; out of combat those heals print the
     `[heal] ... no combat controller -- DIRECT road` line (15 s dedup) and land as before.
  6b. **Repair, not freeze (review F1/F2, round 2).** `grep '\[heal\].*REPAIR' MFO.log`: every repair line now
     ends with Prepare's REAL verdict. After a fire, `REPAIR: the heal is no longer in the left hand ... the heal was
     put back in the left hand (Prepare: equipped)` (a dual-wielder's own left sword still owed is fine: `heal
     re-equipped into the EMPTY left hand ... open gear debt is kept`). `the heal was NOT put back (Prepare:
     debounced): already owe this follower gear` must NOT appear (that was round 2's R2-1 freeze). On the SECOND lap
     of a fresh ally claim with a Self-delivery spell (Fast Healing at an ally, proxied) there must be NO repair
     line (SHADOW R2-1). An in-hand repair line says `no Prepare: the heal or its proxy is in the left hand`
     and must never be followed by the original spell replacing the proxy (round 3, R3-1). `REPAIR: equipped in
     the left hand but never fired ...` (WARN) is the unsolved "claim that never fires" case (F1 policy) and appears
     only for a heal not observed firing since THIS claim was stamped (per claim, round 4); between two casts of a
     claim that has fired it is DEBUG (R3-2). If the AI's own spell sits in the left hand with no proxy learned,
     the WARN line is followed by `Prepare: equipped` (round 4).
     The follower's own off-hand weapon or torch comes back at combat end, not at the fire (R3-3). A channelled self heal keeps channelling past its first beat, and past its
     stream cap it re-claims with the spell still in hand (no `taken back` on `reached its stream cap`).
  6c. **Gambit order on the left hand (marth's ruling, round 2).** Sword-and-board healer being hit mid-cast:
     `[loadout] ... shield restore DEFERRED` during the charge, then `shield restored (the hit was deferred ...)`
     right after the heal's `CFC-fired`; no shield<->spell swap per hit. 2H follower with no equip rule: `two-hander
     give-back DEFERRED` until the fire. With an equip-melee/ranged rule BELOW the heal: `hold yielded (an animated
     heal claim ranked above the hold ...)`, `[equip] ... HELD OFF` for a two-hander / bow while the heal is pending,
     then the weapon back after the fire. With the equip rule ABOVE the heal: `[heal] ... NOT claimed -- equip rule N
     holds the left hand and ranks above it`, and no heal claim at all (the board order decides; no rescue).
  7. **Series + release lines.** `grep '\[heal\].*RELEASED' MFO.log`: a claim released when its recipient is
     full / out of reach / nobody needs the AUTO heal; `auto heal (lowest first) at <id>` outcome reasons name the
     lowest ally; a concentration heal past 8-15 s prints `reached its stream cap` and re-claims.
  Report any field surprise straight to an Opus 5.5 diagnosis with an evidence file (CLAUDE.md FIELD DIAGNOSIS 4);
  do not argue from loot/travel arrival lines. MFO-B7/B8 (`kHealHoldNeverObservedMs` 4000 ms) is measured by the
  `[census] ... first hand engage` / `CFC-fired` timings in this run.
- **2026-09-29 branch `feat/mfo-animheal-p0` (off `main` `815c833`; NOT merged, NOT deployed; tier B + threading
  carve-out). [heal-obs] passive heal observation + the apply READ-BACK + MFO's ConcProxy forms on the ch.8 allow-list
  (MAP.md §2 cast/ "[heal-obs] + APPLY READ-BACK").** A direct heal/buff apply reports landed only when an effect of the
  form cast is on the recipient after `CastSpellImmediate`, decided on the apply tick only for a kSelf / kTargetActor
  delivery; a beneficial apply that did not land logs `NOT LANDED ... no magicka spent` (rate limited, one per
  (caster, spell) per 5 s with a `+N held` count). FIELD PLAN: (1) every direct heal prints one `[heal-obs]` line ~1 s
  after the apply (HP before/after, effect at apply/now, channel, stream); `*** HEAL NOT LANDING ***` is the failure.
  (2) An aimed buff (Courage / Rally at an ally) prints NO `NOT LANDED` and is charged. (3) **FALSIFIER of the
  UNPROVEN concentration premise** (the second `SustainConcentrationEffect` finds the new effect on the apply tick):
  a `conc effect NOT ATTACHED` (or a self/target `NOT LANDED` on a concentration spell) followed ~1 s later by
  `[heal-obs] ... effect at apply=ABSENT now=present` with `channel=running` means the effect arrives AFTER the call,
  the premise is false, and that stream's first beat went unbilled; report it, do not paper over it. (4) The first
  proxy stream after a load may show `channel=stopped stream=live` once (MFO-B155, a form minted between publishes);
  an `AUTO` line reading `stream=released` is expected (MFO-B158).
- **2026-09-27 branch `fix/mfo-relic-given-cosave` (off `main` `35adef5`; NOT merged, NOT deployed; tier A: CO-SAVE).
  ClickUp 86e3faccn, marth's ruling: "What you drop on the ground is fair game. As well as regular items given to
  followers. Relics however should be recorded."** (1) Drops: the 86e3f9pkg session player-drop record
  (`g_playerDropped`, `NotePlayerDropped`, `PlayerDroppedRef`, the `ContainerSink` drop branch) and its
  `LooseRefBarred` row are removed. (2) Gifts: `PlayerGiven` records GIVEN / EQUIPPED only for a museum relic
  (`Lotd::MayBeRelic`: any base the LOTD slot table accepts, at the time of the gift; fail closed before the first
  snapshot). Every consumer is a relic path, so nothing blocks a non-relic gift. (3) NEW co-save record `'PGIV'` v1
  (fifth record; FLWR / MSTK / PRGN / FWPN untouched): per follower the base FormIDs + player bits (GIVEN 0x1,
  EQUIPPED 0x2) of the relics the player gave. ResolveFormID on load, unresolvable dropped, a save without it loads
  empty. Cleared by `PlayerGiven::ClearRecord` in `ResetAllState` after `ProgAllocator::ClearAll` (was in
  `Logistics::ClearTransientState`). (4) A player-given relic is never swapped out of his hand (`relicWithAlternative`
  guard); the AI-equip positive proof is unchanged and still session-only. FIELD CHECKS: drop an item near a follower
  with a matching loose loot gambit: he may pick it up (no `player dropped` line exists any more). Give a follower a
  needed relic: `[player-given] ... museum relic given by the player -- never shipped`; save, reload:
  `[cosave] saved N player-given relic(s)` then `[cosave] loaded N player-given relic(s)`, and the relic is not
  shipped at the next crate. Give an ordinary item: no `[player-given]` line.
- **2026-09-27 branch `feat/mfo-loose-loot` (off `main` `c7aab6e`; NOT merged, NOT deployed; tier A: crime safety).
  Batch L, ClickUp 86e3f9pkg (+ the field finding "followers still skipping bags on coins", diag-field0926 F4).**
  (0) Loose arrows / bolts now run THE SWAP-UP RULE (`LooseAmmoQualifies`, the take side extracted verbatim from
  `SwapUpAmmoFrom` into `SwapUpAmmoTakeSet`): a loose stack strictly worse than his worst held ammo is passed over.
  (1) The route-2b loose whitelist in `LootNearby` gains `Category::Museum` (`LooseMuseumQualifies`, `Lotd.cpp`: the
  same uncovered-need want `LootMuseum` takes from a container). Every other category already had a loose branch.
  (2) THE LOOSE-ITEM SOURCE BAR (`LooseRefBarred`, `LootTake.cpp`), unconditional, applied to every loose candidate
  of every category: a LOTD museum DISPLAY ref (the snapshot's display-ref set, `Lotd::IsDisplayRef`), player storage /
  homes / the museum halls (`RefInPlayerStorage`; every LOTD display cell is LocTypePlayerHouse + PlayerFaction-owned in
  the installed ESM), a ref the PLAYER dropped this session (container-change sink, epoch-scoped), a quest item, owned /
  off-limits, and a civilised place (`LocationTypes::Classify`) whose cell has an owner. Logged once per ref.
  (3) COIN: `IsCoinLoot` also matches COIN's `DES_DefaultCoinsList` (C.O.I.N.esp local 0xBE7, ESL; Gold001 + 13
  regional coins), so regional coins in containers are gold loot; the Gold / Valuables loose branches admit an
  un-harvested coin-purse FLORA ref whose produce resolves to coin (`IsCoinPurseFlora`), harvested by the same arrival
  `ActivateRef` on MAIN. VendorNoSale (000FF9FB), the coins' only keyword, is deliberately NOT a coin signal.
  FIELD CHECKS: `[loot] COIN coin rule: 14 coin items ...` once at the first loot scan; `[loot] coin purse flora
  XXXXXXXX 'Coin Purse' -> gold loot`; then the PROOF pair `[acquire] ...: HARVEST (native/main-thread) coin purse ...
  his coin before = N` and `[acquire] ...: HARVESTED coin purse ... harvested=1 coin N -> M (+k)`. A WARN `coin purse
  ... NOT credited` means an NPC harvest does not credit the follower (principle 5: report it, do not paper over it).
  Loose museum relic: `[acquire] ... ACTIVATE` then `TOOK`, with a `Loot museum items` rule on and LOTD awareness on.
  Bar: `[loot] ... loose ref ... SKIPPED -- <reason>` once per ref (walk through the museum, a home, Whiterun's market:
  every skip must name a reason, and no display / home item / shop stock may ever be taken). (SUPERSEDED by
  `fix/mfo-relic-given-cosave`, 86e3faccn: player drops are fair game; the drop record and its bar are removed.)
  CLOSING ROUND (after the tier-A review of `ea518ef`, clean on theft safety): the bar now refuses a loose ref in ANY
  owned cell (not only civilised ones; GetOwner already falls back to the cell for items, per AE disassembly); the
  SAME bar re-runs at ARRIVAL before the ActivateRef (`[acquire] ... skipped at ARRIVAL -- <why>`), plus "already
  harvested" for a purse; the FIRST `harvested=1` purse with no coin gained logs an `[error]` and LATCHES the
  coin-purse road off for the process; COIN's coin set is rebuilt per load (script-added list entries are save
  state); the loose-ammo scan reads HeldAmmo once per scan. The engine's `ExtraDroppedItemList` does NOT record the
  player's own drops (RE in MAP / agent log), so the session-scoped drop record stays: a drop made before a reload
  is not remembered after it. Backlog MFO-B129 (loose museum over-take within one needs window).
- **2026-09-27 branch `fix/mfo-batchL-field` (off `main` `c7aab6e`; NOT merged, NOT deployed; tier B). Batch L field
  fixes 1-3 from the 2026-09-26 Tuxborn diagnosis.** (1) Engage-on-sight no longer charges wildlife: `IsEnemy` skips an
  actor whose Aggression actor value is 0 unless it is already fighting the party (marth: "If I attack a deer it's
  marked"); the skips and the target's aggression are in the `[engage-on-sight]` armed / ENGAGE lines. The in-combat
  pickers (`Evaluator.cpp`) are untouched (marth's call, pending). (2) A LOTD museum relic is never the combat pick
  while another weapon of its category is carried (`cast/Equip.cpp` `IsMuseumRelic`; field: Cicero fought with a relic
  two-hander for six hours); a held relic no longer satisfies the equip rule then, and the off-hand pick skips relics.
  MFO-B126 closed: a WORN off-role relic the shed kept for the deposit now ships (`Lotd::NoteKeptForDeposit`,
  `Shippable`), unless an MFO hold names it. REVIEW ROUND (93613c4: SEV-2 no weapon player-pick signal, 2 SEV-3):
  new `logistics/PlayerGiven.cpp` records player -> follower transfers (via the logistics ContainerSink) and equips made
  while the ContainerMenu / GiftMenu is open (TESEquipEvent), mutex-guarded, dropped when the item leaves him,
  cleared on revert, NOT saved (a load forgets it). A player-given item is never shipped; a worn relic ships only
  when not given and an in-role weapon is still carried at ship time; a player-equipped relic stays in his hand;
  the transfer unequips a worn instance before removing it. Backlog MFO-B127 / MFO-B128.
  ROUND 3 (0742e20: SEV-2 a reload loses the record): a worn relic ships, and a held relic is swapped, only with
  POSITIVE proof his own AI put it on (`PlayerGiven::IsAiEquipped`: a non-menu equip of a kept relic MFO had seen
  unworn in his pack) or, for the swap, an MFO hold naming it. After a load both fail closed. The transfer unequips
  per hand with a nullptr extraList; an in-menu equip MFO's own hold names is not recorded as the player's; the
  potion category separates restore from fortify (MGEF kRecover). Backlog MFO-B130 / MFO-B131. The co-save record
  for gifts is pending marth's decision (not built). (3) Arrows vs bolts: `AmmoIsBolt`'s uncatalogued fallback reads the
  kNonBolt flag through `GetRuntimeData()` instead of `TESAmmo::IsBolt()` (field: bow users bought and looted bolts,
  no patcher catalog on Tuxborn); the `[arrowprobe]` diagnostic too. FIELD CHECKS: no `ENGAGE` on elk / deer /
  rabbit / fox (the armed line reads "N unaggressive ... skipped"); hitting a deer first still ENGAGEs with
  "(unaggressive, but fighting the party: counts)"; Cicero's melee gambit picks a sword over a looted relic; no
  bolts bought or looted by a bow user; giving a follower an item logs `[player-given] ... given by the player` and
  a relic you gave or put on him is never deposited.
  Plus (separate commit, marth's queued item): the ch.8 potion allow-list keeps the BEST potion of EACH category
  within the 32-form cap when he carries more (`apmf/SpellAllowList.cpp` `SelectPotions`; no limit raise). Field
  check: Serana's `[cast-select] ... allow-list` line reads `K of N potion(s), trimmed to the best of each
  category by the cap` instead of `the gate is NOT claimed`.
- **OPEN (fork, needs its own brief): fork `TESAmmo::IsBolt` / `IgnoresNormalWeaponResistance` read the wrong
  layout: a fork fix brief is needed.** `_commonlib/mit-3.7-fork` `src/RE/T/TESAmmo.cpp` reads the direct `data`
  member; with SE+AE+VR all enabled the header's `#else` branch places it at 0xB0 (inside TESWeightForm) instead of
  0x110, so both return a flag bit of the weight float. The fix is to read `GetRuntimeData().data.flags`. MFO no
  longer calls either (batch L); do not add a call until the fork is fixed. The fork was NOT edited.

- **2026-09-26 branch `feat/mfo-confidence-v2` (off `main` `92e8932`; NOT merged, NOT deployed; tier B+, a shared
  primitive). Batch L, ClickUp 86e3erv94 (the Confidence half of the assessment's "STILL OPEN").** `Confidence::Of` v2 =
  vitality x HP-loss TREND x, in combat, a fight multiplier on the WEIGHTED foe load (`CombatSense::FoeLoad`: each foe
  weighted 0.5..2.0 by level and health against the follower). Count alone no longer retreats a full-health follower
  (5 mudcrabs 0.22 -> 0.55, 5 even foes 0.22 -> 0.40); a losing duel retreats before his HP collapses (dragon lost at
  4%/s at ~59% HP, 2%/s at ~38%; v1 ~21% always). Full before/after table: MAP.md section 3 (CombatSense.h /
  Confidence.h). No co-save, no ABI, no new files. `Scheduler.cpp` samples health once per own service; the ring
  clears on revert. The foes=0 [sense] samples (~275 of ~300 read confidence=1.00) were followers with NO combat group
  of their own while the PARTY fought (first lap after party combat ON, or a follower who never engaged): a true zero,
  not a Confidence input bug; the [sense] line now prints `own=` so they read as such.
  FIELD CHECKS: `[sense] ... own=1 foes=N load=L hpLoss=X%/s trend=T confidence=C`; a mudcrab/skeever pack reads
  load ~0.5 per foe and no `[retreat] ... falling back` at full health; a hard duel shows hpLoss rising and trend
  falling BEFORE HP is low, then `falling back -- confidence<0.25`; a follower holding his own reads trend=1.00.
  Engage-on-sight has its OWN bar since the review round: `kEngageConfidence` = retreat floor + 0.15 = 0.40, so at full
  health it starts fights against at most ~5 even joiners (v1: 4; v2 at the bare floor would have been ~10). Review round
  (tier B, SEV-4): the trend rate divides by max(span, 5 s), so a lone burst or a fresh ring reads as spread over 5 s.
  Backlog MFO-B117 (ring not erased on dismissal), MFO-B118 (`OfFacing` ignores foe weight). Field check: engage-on-sight's
  stand-down line now reads "under the engage bar ... bar 0.40".
- **2026-09-26 branch `feat/mfo-lotd` (off `main` `53d61c0`, main `707d3a7` merged in; NOT merged to main, NOT
  deployed; tier A, round 2 after the Opus 5.5 review of `7452ccb`). Batch L, ClickUp 86e3edghj (rounds L1-L3).** LOTD
  awareness: `logistics/Lotd.cpp` + `Lotd.h`, `apmf/Deposit.cpp`; MCM `bLootLOTD` (hidden unless LOTD is detected, GLOB
  `MFO_LOTDDetected` 0x903); the APPENDED gambit `act.loot_museum` ("Loot museum items") loots what the museum still
  needs and, automatically, deposits it: Harbinger ch.19 walk to the nearest enabled Museum Shipments crate, ch.1 hold,
  ch.12 v2 IdleGive at the crate, the transfer on the main thread only after the idle is SEEN live and the crate script
  reads Ready. A needed relic is never sold or dropped (Economy, SwapUp drops, the ammo ladder, the off-role shed). Inert
  without Harbinger ABI v17; the deposit latches off for the session on a synchronous ch.12 v2 refusal.
  Round 2 (review of 7452ccb): idle-live gate, crate state read via the VM (no re-activation of a Ready /
  WaitingtoShip crate), in-transit ledger as a floor until arrival in DropoffCrate, the player's and the museum
  containers' counts taken on MAIN only, owner-independent `Lotd::SweepTrip` in the pump, IsPlayerPick excluded,
  intro once. Backlog MFO-B117..B119.
  FIELD CHECKS: `[lotd] detected Legacy of the Dragonborn v6.9.0`; `[lotd] snapshot #1 (post-load): N sections ... M
  OPEN`; `[lotd] needs (snapshot #1)`; toggle on -> `[lotd] shipping intro (awareness turned on): activated crate` and
  LOTD's message ONCE; a deposit: `DEPOSIT trip -> crate`, `crate ... was 'firstactivation' -- activated` (or `is
  'ready' -- not re-activated`), APMF `[ch.12] ... ANIMATION CONFIRMED` for IdleGive, `DEPOSITED N item(s)`, later `in
  transit: ... ARRIVED in DropoffCrate`. Principle 5: the VM reads, the crate activation and IdleGive must be SEEN.

- **2026-09-25 branch `feat/mfo-reentry-leash` (off `main` `53d61c0`; NOT merged, NOT deployed; tier A, awaiting its
  Opus 5.5 review). Batch L, ClickUp 86e3ex5v9 / 86e3ex5ve (the MFO halves) + 86e3erv94.** MFO adopts Harbinger ch.22
  `kIntent_CombatReentryDeny` in the retreat and ch.23 `kIntent_PursuitLeash` as the in-combat leash. `native/APMF_API.h`
  re-mirrored byte-identical from Harbinger `c0f0e43` (ABI v17); MFO still REQUESTS 10 and gates ch.22 on >= 15, ch.23 on
  >= 16. New files `native/apmf/ReentryDeny.cpp`, `native/apmf/PursuitLeash.cpp`.
  RETREAT (ch.22): `RetreatFill` claims the deny (window 35 s = TRAVEL's 30 s timeout + 5 s service lag) instead of its
  immediate StopCombat; the bridge sweep posts the SINGLE StopCombat when the claim first reads LIVE; a pending that never
  goes live (15 unpaused sweeps) is WARNed and the StopCombat posted without it. While LIVE the TRAVEL per-re-entry
  StopCombat is not posted (a re-entry is WARNed: a ch.21 entry or a Harbinger DENY MISSED); with no deny or an ENDED one
  it is posted as before. RELEASED AT ARRIVAL (TRAVEL -> STAY), not at STAY end: a deny in STAY would bench him ("engaged
  at your side" needs the engine's combat entry; the 7580bea SEV-2), and on every retreat end, dismissal, MFO-off, load.
  IN-COMBAT LEASH (ch.23): anchor the player, radius `Confidence::LeashRadius` (the tenet's distance from the PLAYER;
  `ChaseRadius` is follower-centred), filed on the first non-retreat combat-table service, Repointed only when the radius
  moves by max(256 u, 20 %), released on retreat, the party-OOC teardown, dismissal, load.
  Harbinger absent / older / seat refused = the shipped behaviour exactly. Assessment questions closed (scratchpad
  `agentlogs/assess-confidence-leash.md` "Fix plan status"): the retreat's re-entry StopCombat churn (ch.22) and the
  unbounded in-combat pursuit with no player-relative bound (ch.23).
  FIELD CHECKS (needs the Harbinger build with ch.22 + ch.23): `[retreat] ... ch.22 re-entry deny CLAIMED ... PENDING`,
  then `ch.22 re-entry deny LIVE -- posting the single StopCombat` and `StopCombat (engage (ch.22 deny live)) landed on
  main`; APMF `[ch.22] seat OBSERVED` and `FIRST DENY`, and NO `DENY MISSED`; `re-entered combat mid-retreat ... UNDER A
  LIVE ch.22 deny` should not appear; `ch.22 re-entry deny released (arrived: STAY ...)` at arrival, then an `engaged at
  your side` release is still possible. `[leash] ... ch.23 pursuit leash CLAIMED (... radius N)` once per fight per
  follower, a few `radius A -> B (Repoint` lines at most, `released (combat ended)`; APMF `[ch.23] pursuit LEASH set` and
  `pursuit H` heartbeats with `update-anomaly=0`. Scheduler.cpp is 1680 lines (past the ~1500 plan-a-split mark:
  propose a split brief); Packages.cpp stayed 2466.
  CLOSING ROUND (tier-A review of 497b6cd clean, nothing above SEV-4): a deny still PENDING at arrival gets the retreat's
  own StopCombat posted once as it is released (a fast arrival was never disengaged); a deny that never goes live is a
  named DEGRADE ("ch.22 deny never went live (Harbinger apply failure): degraded to per-re-entry StopCombat for this
  retreat"), **marth's policy call on that degrade is pending**; the deny claim also releases any standing ch.21 entry
  (FIFO-cancel) so it cannot punch through. Extra field check: `arrived with the ch.22 deny still PENDING` should be rare.

- **2026-09-26 branch `feat/mfo-lockpick-doors` (off `main` `92e8932`; NOT merged, NOT deployed). LP-M2: locked DOORS on a loot route, batch L, tier A. ClickUp 86e3edgha.**
  At M1's GATED verdict (no actor in front) a locked door within 256 u of the block becomes the next leg; the same
  judge / simulation / IdleLockPick / Unlock picks it; the Unlock's lock-changed event re-admits the gate (GateSink).
  Load doors into owned / player-home / lived-in / untagged places are refused (the location-type table is shared
  with engage-on-sight, `native/LocationTypes.h`). The door leg walks to a POINT 96 u in front of the door (Harbinger
  ch.19 ABI >= 11 only; on MFO's own travel package the door leg is refused and logged), never at the door itself.
  FIELD CHECKS: a locked unowned dungeon door between the follower and an item: `[loot] ... GATED` then
  `[lockpick] ... GATED by LOCKED DOOR ... door leg dispatched to a point 96 u in front of it`,
  `[loot-road] ... RETARGET road=CH19 dest=POINT(...)`, the pick lines (`seeded outcome: OPENS`, `PICKED`),
  `[loot] GATED <item> re-admitted -- door UNLOCKED near it`, and he walks through to the item. A plain portcullis:
  `GATED ... with no locked door within 256 u` (M1 unchanged). An owned locked door: one `REFUSED (owned)`, no pick.
  **F-L3: NO `[lockpick] ... F-L3: door unlocked without a pick` WARN** (it means the door opened with no MFO pick or
  key: possibly the engine's NPC door activate) and no bounty. The engage-on-sight startup line is now
  `[location-types] N of 22 Skyrim.esm location keywords resolved`.
- **2026-09-26 branch `feat/mfo-lockpick` (off `main` `53d61c0`; NOT merged, NOT deployed). Follower lockpicking of CHESTS, LP-R0 + LP-M1, batch L, tier A. ClickUp 86e3edgha.**
  NEW `logistics/Lockpick.cpp` (MAP section 4 LOCKPICK entry). Needs Harbinger ABI v17 (ch.12 Idle v2, unreleased at
  c0f0e43); below it locked chests are skipped (no loot through a lock on any road). A seeded outcome that would fail is
  never started (zero picks spent). The IdleLockPick clip (5.6 s, `kIdleClipSec`) replays on a clip-length cadence for
  the whole pick window.
  FIELD CHECKS (Tuxborn): one `[lockpick] ... seeded outcome: OPENS ...` line per chest (level / skill / sweet / partial /
  life / EP59/63/65 / breaks / seconds), then `PICKED ... broke N pick(s) ... (R replay(s))` and the loot line; the
  follower's pick count drops by N; the player can open the chest with no pick; APMF `[ch.12] ... ANIMATION CONFIRMED`
  for IdleLockPick, **NO `REFUSED` on any replay** (a replay is a Repoint of the same idle), and the Release line's
  `IdleStop N ms after the call` (correct `kIdleClipSec` from it); refusals once each with their reason (owned, noPicks,
  requiresKey, creature, simFail with "needs B break(s)"); no bounty.
- **2026-09-25 branch `fix/mfo-teleport-leash` (off `main` `7b6f405`; NOT merged, NOT deployed). Teleport-mod leash compatibility, batch L, tier B. ClickUp 86e3ec824.**
  FINDING: the loot leash WAS already enforced mid-trip (`logistics/Service.cpp` `outOfLeash`: follower->player > LeashRadius x1.15 ends the excursion, ~1 s cadence); the target is only leash-checked at selection. NEW `logistics/TeleportCompat.{h,cpp}`: detects Automatic Follower Teleporter NG (loaded DLL + its INI `[Teleport]` fDrawDistance / fDrawnDistance / fBehindOffset / bNoTeleportOnHorse / bOnlyAllowTeleportOnCombatStart), logs Simple Follower Framework as checked-no-teleport. While the player's weapon is drawn the loot leash is capped at D-350 (select) / D-150 (release), D = min(fDraw, fDrawn); a Walking leg whose TARGET lies past the release while clamped re-plans; GENERIC (every install, not AFT-gated): a one-tick jump to the player's side (>= 800 u, >= 700 u/s, lands <= 1000 u from him after closing >= 600 u; mounted follower excluded) ends the leg cleanly (no stall / strike / blocklist) and re-plans. Clamped mid-trip release is best-effort; recognition is the backstop.
  FIELD CHECKS (LoreRim): one `[teleport-compat] Automatic Follower Teleporter NG IS LOADED ...` line; `[teleport-compat] player weapon DRAWN ... capped at 1150 select / 1322 release` on draw; `[loot] ... r=... leash=1150` scan lines while drawn; no AFT yank during a drawn-weapon loot trip; a draw with a follower past 2000 u gives `[loot] ... TELEPORTED to the player mid-leg ...` and he carries on with a near item.
- **2026-09-25 branch `fix/mfo-loot-m2` (off `main` `94ce807`; NOT merged, NOT deployed). Loot round M2, batch L, tier A (consumes Harbinger ABI v12 `GetTravelLegState`). ClickUp 86e3dh44v, 86e3dpn66.**
  CH19 loot legs read Harbinger's leg state (APMF ABI >= 12; MFO still requests 10): ARRIVED = loot now, DESTINATION GONE =
  next item the same tick, BLOCKED = M1's reaction (Harbinger's blocker actor -> reorder, none -> GATED at the stall point).
  MFO's own Movement Blocked timer now runs only on road 1, the legacy road, and CH19 on APMF < v12. A same-ref re-dispatch
  re-points an ENDED leg (it used to be a no-op, so the leg never restarted). Gait: `iTravelGait` goes to ch.19 as
  `kTravel_SpeedSet` + speed bits (ABI >= 12 only). **Road 1 gait NOT done:** the FIELD 1 legacy gait proof (Harbinger
  off, Walk, ~89 u/s) is not on record, so `Gait::Apply` is unchanged. (Update 2026-09-29, `fix/mfo-field-0929`: the MCM
  "(not working yet)" label is gone; the options are now Walk / Jog / Run mapped to engine bytes by `GaitEngineFromSetting`.
  CAVEAT: the road 1 legacy gait proof, Harbinger absent, is still not on record.) 86e3dpn66 (CH19 label, 3 s engage window) was already fixed
  by M1 on main; M2 adds the per-leg end-reason line.
  FIELD CHECKS: `[loot-road] DISPATCH road=CH19 ... gait=0` with `iTravelGait=0` and a visibly walking follower (APMF
  `[travel-gait]` shows the running copy); one `[loot] ... CH19 leg ended ARRIVED ...` per leg then `arrived -- looted`
  the same second; at a lever portcullis `CH19 leg ended BLOCKED ... blocker none (static block)` then `GATED` and
  `next item` in the same line family, no MFO `Movement Blocked` verdict and no `NOT ENGAGED` / `STOLEN` on that leg; two
  followers jammed: `blocker a teammate` then `ACTOR-BLOCKED ... REORDER`, and the deferred item walked again later
  (`RETARGET ... same ref, its last leg had ended` when it is the same ref). A `Movement Blocked held ... Harbinger still
  reads leg state` warn is a Harbinger-side miss: report it.

- **2026-09-26 branch `feat/mfo-engage-range` (off `main` `53d61c0`; NOT merged, NOT deployed; tier B).** MCM slider +
  INI key `fEngageOnSightRange` (default 2000, 500-4000, step 100): an engage-on-sight candidate must also be within
  min(leash, range) of the FOLLOWER (the reaction distance); the leash-from-player test is unchanged. The ENGAGE line
  logs `range`.
- **2026-09-25 branch `feat/mfo-ooc-engage` (off `main` `94ce807`; NOT merged, NOT deployed; tier A, awaiting its
  Opus 5.5 review). ClickUp 86e3errnu, batch L.** The hidden out-of-combat gambit "nearest visible enemy", MFO's
  adoption of Harbinger ch.21 `kIntent_CombatEntry` (ABI v14, Harbinger 0.9.9). MCM `bEngageOnSight` (default OFF)
  and `bEngageOnSightSneaking` (default OFF). While the party is out of combat (logistics included) a follower who
  SEES an enemy (Sightline VISIBLE, measured on the main thread) inside the leash from the player enters combat
  against the nearest one through ch.21 and pins the same target (ch.20, via Targeting). No MFO direct road:
  Harbinger absent / < v14 / seat refused = inert. Stands down while bAutoRetreat is OFF, the player sneaks (unless
  the second toggle), the follower's retreat cooldown runs, or his confidence is under the retreat floor. An entry
  Harbinger ends gives its target up until a later probe no longer lists it (no re-request loop). The engage ends
  his loot trip. New files `native/EngageOnSight.{h,cpp}`, `native/apmf/CombatEntry.cpp`. **Open question for
  marth: engage while the player sneaks?** (default no; its own toggle). The MCM cannot grey the toggle out at
  runtime without a Papyrus property, so "unavailable" is the help text plus the `[engage-on-sight] ... inert` log.
  REVIEW ROUND 1 (on 1c50696): enemy test filters crime-faction actors not already fighting the party, player/teammate-
  commanded actors, restrained / bleeding-out / IgnoreCombat actors (ghost check backlogged MFO-B111); given-up targets
  are released only when GONE (dead / unloaded / not hostile / past fLeashMax); one global probe sequence (no stale
  engage after re-hire); gate on the in-combat confidence estimate; the kill switch releases its pin; `[los]` from the
  probe logs on change only. DESIGN DEFAULTS pending marth: (i) a follower told to wait (WaitingForPlayer or a sandbox
  package) does not engage; (ii) an actor hostile only to the follower still counts. ADDED (marth): no engage in towns /
  inns (player's location or the enemy's, 20 Skyrim.esm LocType keywords, a Clearable/Dungeon tag nearer in wins) unless the
  player is fighting. ROUND 2 (marth rulings + re-review of 72a7964): a Wait rule that holds in his out-of-combat gambit
  list stops engage-on-sight (the table's own result, recorded in logistics/Service.cpp); told-to-wait = WaitingForPlayer
  only; hostile-to-follower-only CONFIRMED; the confidence gate counts only enemies within 1500u of the chosen target and
  in sight of him or it; a crime-faction commander's summon/thrall is filtered. Backlog MFO-B112/B113.
  FIELD CHECKS: `[engage-on-sight] <name> (<id>) ENGAGE ...` once per engage; APMF `[ch.21] ... ENTERED` with
  `Target is a combat-group target: yes`, then `[ch.20] ... FIRST SOURCE DENY`; after a fight `entry on ... is over
  -- target given up`, and no second ENGAGE on that target while it stays in view.
- **2026-09-25 branch `fix/mfo-retreat` (off `main` `97ac782`; NOT merged, NOT deployed). ClickUp 86e3erv94 (batch L), tier A.**
  Auto-retreat fixes (assessment: scratchpad `agentlogs/assess-confidence-leash.md`): (1) every retreat StopCombat is now
  POSTED to the main thread (Rapport::QuashAllyPair road), once at engage and again only on a re-entry into combat, with a
  main-thread re-validation (resolves, 3D-loaded, alive, same retreat generation); (2) the party-OOC teardown no longer
  cancels a retreat its own StopCombat caused; a retreat ends only on no live foes near him (hostile, alive, loaded, within
  fChaseMax), the 30 s travel timeout, or the end of STAY; (3) per-follower holds on the APMF road (legacy alias road still
  single-holder), one-per-fight replaced by a cooldown (3 own services AND 10 s) and a STAY phase after arrival (review
  round 1: STAY ends on any combat re-entry with no StopCombat; closing round, marth: else after about 10 s of unpaused time
  or full health, whichever comes first; the
  no-foes walk moved to a main-thread probe, 3 probes AND 3 s without an engaged hostile); (6) `[retreat] falling back` logs the pre-StopCombat
  confidence, `[sense]` gains `dPlayer=`. Confidence formula untouched (v2 is its own round).
  FIELD CHECKS: `[retreat] ... StopCombat (engage) landed on main`; no `released (combat ended)` lines; `reached player ...
  STAY` then `stay over after ... fully healed` / `stay over after ... (unpaused)` / `engaged at your side`; two followers holding at once on APMF; `re-entered combat mid-retreat` appears only
  on real re-entries, never per lap.
- **2026-09-25 branch `feat/mfo-target-pin` (off `main` `97ac782`; NOT merged, NOT deployed; tier A,
  awaiting its Opus 5.5 review). ClickUp 86e3eu6fd, batch L.** MFO becomes the client of Harbinger's
  ch.20 `kIntent_TargetPin` (APMF main `588cd5e`, ABI v13; `native/APMF_API.h` re-mirrored byte-identical).
  With APMF present at ABI >= 13, `Targeting::Command/Clear/ClearAll/Current` route to the bridge's pin
  table (`apmf/Excursion.cpp`) and MFO's UpdateCombat hook writes NO target for any actor (it still drives
  CombatStyle). The latch is the degrade for APMF absent / ABI < 13 / the ch.20 seat not installed (first
  pin refused synchronously). A pin Harbinger ends is re-pinned onto the same foe only if it had gone
  live and the gambit re-chooses the foe (the selector now also skips 3D-unloaded foes); a never-live
  ended pin waits for the choice to move. Review round 1 (on 9f845d4): Acquire now requests ABI 10
  (requesting 13 blanked every facet on Harbinger 0.9.8), the never-live judgement counts unpaused
  sweeps and always Releases, Clear/ClearAll release pins on either route. Backlog MFO-B98/B99.
  Needs a Harbinger build with ch.20 on the deck.
  FIELD CHECKS: MFO `[target] ... target pin offered` at load; `[target-pin] ... PIN` per chosen foe;
  the targeting status line reads `route PIN (n ch.20 pin(s))`; APMF `[ch.20] FIRST SOURCE DENY` and
  no `SOURCE SEAT MISSED` / `OVERWRITTEN`; on a foe dying, APMF `pin ended` then MFO
  `[target-pin] ... ENDED` and a fresh `PIN` on the next foe. On Harbinger 0.9.8 (ABI v12): every
  other facet still works and targeting runs on the latch.

- **2026-09-25 branch `feat/mfo-swapup-ammo` (off `main` `7b6f405`; NOT merged, NOT deployed; tier B,
  awaiting its Opus 5.5 review). ClickUp 86e3ebfu3 + 86e394xqp, batch L.** THE SWAP-UP RULE in the new
  `native/logistics/SwapUp.cpp`, shared by loot and shop, ammo included (MAP.md "THE SWAP-UP RULE"):
  keep set moved verbatim out of EconomyProbe; loot drops superseded gear into the body only to make room
  for an upgrade; ammo ranked by damage in the follower's kind, keep target = max(50, the "arrows/bolts
  below N" N), stacks strictly below the cutoff tier obsolete, lowest first: shed into the body on a loot,
  offered at a vendor (1g unit floor), the upgrade bought by `PlanBuy`'s new AMMO SWAP-UP pass (appended
  `BuyThresholds` fields); the ch.17 ammo declaration picks the best stack. Out-of-boundary touches:
  `native/CMakeLists.txt` (new source), `native/TradeBridge.h/.cpp` (the buy pass). MFO-B36 was already
  fixed on main by loot M1.
  ROUND 1 (tier-B review of `4f23c30`, nothing above SEV-3; coordinator decisions 1-7): ammo player picks +
  special (explosion/enchanted) ammo pinned, value breaks a damage tie, a kind judged only when used, loot drop
  gated on bEconomy / never enchanted / value <= the upgrade / committed after the acquire, ammo buy after gear at
  a quarter purse, declaration needs >= 20 rounds to swap (B44), mage backup kept. Backlog MFO-B111..B113; B36 closed.
  FIELD CHECKS: `[swapup] ... RESTOCK|UPGRADE arrows took N ... dropped obsolete [...]`; `[sell] ... SELL
  (obsolete ammo)` and the `[econ] ... offered [...]` rows naming the old arrows; `bought plan` naming a
  better arrow; `[swapup] ... dropped superseded [...] to carry '<item>'` only when overweight.
- **2026-09-29 v2.0.15 RELEASED (GitHub, tag `v2.0.15`, stamp `e66c0fe`, CI 36610699564, DLL sha256 `d4088076…`). NOT on Nexus yet: marth uploads.**
  Contents: batch L plus the fixes from the 09-28 sessions: museum deposit as top priority (reach/grown/same-floor arrival), worn relics ship with proof, shield deny for non-shield users, off-kind ammo selling (the ammo keyword fix), no empty trades, the mage per-slot apparel set, relic coverage stable across roster churn, the lockpick ready gate, Foe: Ranged widened plus the new Foe: Mechanical, melee-only followers skip unreachable flyers, followers who cannot act do not cast, the gambit label rewording. Pairs with Harbinger v0.9.10 (NEWEST HARBINGER REQUIRED). Cut with `release.sh --run 36610699564`. Most post-8e0213d fixes are not field-played yet. Animated-cast work is NOT in this release (release gate).
- **2026-09-25 v2.0.14 RELEASED (GitHub, tag `v2.0.14`, stamp `325e6a9`, CI 36209693967, DLL sha256 `80a5b73e…`). NOT on Nexus yet: marth tests first.**
  Contents: wave-1 + wave-2 subsystem-folder splits (proven identical); foe gambits target through Harbinger ch.20 (MFO requests ABI 10, pin route at >= 13; own target write retired when the pin is available); auto-retreat fix (main-thread StopCombat, no self-cancel, per-follower holds, main-thread foe probe, STAY 10 s unpaused or fully healed). Pairs with Harbinger v0.9.9.
- **2026-09-24 v2.0.13 RELEASED (GitHub, tag `v2.0.13`, manifest `e6401d4`, stamp `dc0ae75`, CI 36085950743, DLL sha256 `ddf5526c…`). NOT on Nexus yet: marth tests first.**
  Contents: CommonLib now our MIT fork `mit-3.7` (F1: exact id match, startup self-check, 55 verified rows, fails closed on unknown builds), summons stay up (one cast per spell, respects the list's summon cap incl. perk bonus + skip-cap flag, never dismissed by MFO; Deck-confirmed), loot M1 (emptied-target move-on, Movement Blocked 3 s -> actor block reorders / static block gates until an open/close/activate/cell-attach event), LOTD shipping crates never looted (base 0x1772A7), CJK font in the menus, locked form lookup. Pairs with Harbinger v0.9.8 (ABI v12, tag `v0.9.8`, DLL `8dfb63da…`, esl `78a3e6a4…` unchanged). MEO v1.0.18 (Japanese gem pouch names) cut alongside.
  NEXT: wave-1 subsystem-folder split (round-2 review running), then batch L remainder (M2 leg state, leash, ammo swap-up, lockpicking, LOTD), batch L play session.
- **2026-09-23 v2.0.12 RELEASED (GitHub, tag `v2.0.12`, main `0d2ee02`, DLL sha256 `c18bd232…`). NOT on Nexus yet: marth field-tests first.**
  Contents: loot travel on APMF ch.19 by default (`bLootTravelViaApmfTravel = 1`, the old road-2 confound FIXED: `IsTravelPackage` knows APMF.esl 0x800-0x807; destination dies DURING travel ends the leg, corpses fine), [L] lit for the whole walk, magicka charge-for-time on the direct road, gait MCM option labelled not working, HMS player-rate parity with PRGN v8 (W / C / hmsHeld, retro-pending flag 0x40, one-time retro correction on v<8 load). Pairs with APMF v0.9.7 (sha `8f3f8c36…`, `APMF.esl` `78a3e6a4…`); with Harbinger 0.9.4 or older MFO runs Harbinger-absent.
  DEPLOYED: ullr LoreRim (MFO + APMF 0.9.7) and Deck Tuxbornrc1 Testing (MFO + APMF 0.9.7 + esl enabled), local INIs kept, both `bLootTravelViaApmfTravel = 1`.
  FIELD CHECKS for marth: `[loot-road]` lines show road 2 engaging; [L] lit during the walk; HMS retro line once per leveling follower on the first old-save load; held heals drain magicka at the right rate.
  NEXT after marth confirms: the summon fix (ClickUp 86e39pz55), batch 1 with the CommonLib migration. ClickUp now holds the whole plan in weekly batches (tags `batch-N-*`).

- **2026-09-22 TEST branch `test/mfo-loot-travel-via-ch19` (NOT for merge):** A/B loot travel.
  INI `bLootTravelViaApmfTravel` 0 (default) = MFO's own packages via ch.9 (control), 1 = APMF
  ch.19 `kIntent_Travel`. Grep `[loot-road]`. Header re-mirrored to APMF ABI v10, so this DLL needs
  APMF 0.9.5+. KNOWN CONFOUND: `Forms::IsTravelPackage` does not know APMF.esl's packages, so road-2
  legs longer than ~10 s are abandoned by MFO's theft guard (see MAP.md loot road 2).
- **2026-09-22 branch `fix/mfo-declaration-hygiene-b63` (off `main` `e522f61` = v2.0.10 released;
  NOT merged, NOT deployed). Drains TWO of the three parts of backlog `MFO-B63`, the "follower gets
  naked" bug marth confirmed still live on v2.0.10.** No Fable review on this round by marth's
  token order (LOW TOKEN WEEK): coordinator diff read plus green CI only. The diagnosis was NOT
  re-derived — it is Fable's, in memory `field-diag-2026-09-22` (F1). Both changes are in
  `Logistics_Economy.cpp` `RefreshEquipDeclaration` and nothing else:
  (1) a declared ARMO that is **not worn** at the next service is now a CHANGE and the set is
  re-sent, under enforcement only, throttled to 3 s (`kDeclDriftHold` / `g_lastDeclSentAt`) —
  `MFO-B41`'s weapon-ledger detector generalised to armor. This is the part that actually closes
  the bare body: the set still held the robes, APMF correctly denied the engine's outfit piece, and
  SEND-ONLY-ON-CHANGE then swallowed seven correct re-picks.
  (2) **nothing is declared while `!Is3DLoaded()`** and both caches are dropped, which IS the dirty
  mark, so the first loaded tick re-sends. APMF records a set for an unloaded actor, skips the pass
  and says so, and by contract has no re-assert tick.
  **CUT BY MARTH, deliberately still open:** best-per-slot instead of `pick + everything else
  worn`. It fixes a different window (the outfit piece being adopted into the set because it is
  worn, which reads as "wearing the wrong thing") and is a restructure of the judge's output. It
  was written and then backed out; the ready-to-dispatch notes are in ClickUp `86e3d6ay6` and
  summarised in `Docs/REVIEW-BACKLOG.md` `MFO-B63`. Also still open and untouched: the
  `TESContainerChangedEvent` probe for the shield and hood helmet vanishing from `GetInventory()`
  after the same `OutfitApply`.

- **2026-09-23 Deck run (v2.0.9 line deployed) -- Fable field diagnosis + branch
  `fix/mfo-cast-latch-gambit-set` (off `main` `10a28b2`; NOT merged, NOT deployed; NO full Fable
  review on the round by marth's token order, coordinator diff read + green CI only).**
  Evidence: memory note `cast-latch-is-actor-wide-hand-blind`, Fable agentlog
  `field-diag-20260923.md`, evidence file `scratchpad/field-20260923/EVIDENCE.md` (session
  `a935cdde`, not in the repo).
  **THE HEADLINE:** the v2.0.9 allow-list made EQUIP multi-spell while cast-time consent stayed
  SINGLE-spell. `CasterConsent`'s latch (`g_want`) is keyed by follower FormID only and both
  LATCHED denies refused every spell that was not THE latched one -- including a second GAMBIT
  spell. Field symptom: Lightning Bolt `0002DD29`, second form on the 23-entry allow-list,
  configured and equipped, NEVER charged once in the session. Refused by MFO's own consent at
  20:15:44 (latched for Fast Healing) and 20:17:12 (latched for Firebolt), and `DenyLog`'s dedupe
  hid every repeat after that. The deny dated from `8bdc231` (2026-08-05), when it was correct
  because MFO itself put ONE spell in the hand.
  What the branch does: (1) both latched denies consult the gambit SET through the new
  `CtrlHasSpell` helper, exactly as `CtrlUnlatchedDeny` already did on the unlatched path -- a
  gambit-set spell is never denied for not being the latched one, only non-gambit spells are
  (marth: "ONLY non-gambited spells get denied. Any spell allowed to be equipped is allowed to
  cast."). The latch is KEPT and still drives the cast stance and the equip-order gate. The
  per-hand rules are untouched by design ("there are two hands"), and `ConcUnboundedDeny` stays
  AHEAD of the set test so bounded concentration keeps its invariant. (2) The v1.0.32 cast-time
  pacing deny is DELETED (`permitAfter`, `NoteCooldown`, `g_lastPacedWindow`, and
  `Loadout::StartCooldown`'s mirror into consent). It was pacing an already-charged spell for
  3.7 s of a 5.3 s hold in every window where no client cast claim was live, which is exactly the
  case `cast-cooldown-inert-is-correct` assumed could not happen. `Loadout`'s own `g_coolUntil`
  re-EQUIP debounce STAYS.
  Still open from the same diagnosis, NOT in this branch: claiming an occluded target as the cast
  target, the unguarded `Loadout::Prepare` on the owned path (`Actuation.cpp:1101`), two late
  windows with nothing of MFO's denying, and a 10 s main-thread stall at 20:17:54-20:18:04.
  CLOSED by Fable, do not re-investigate: the ch.6 target pin cannot freeze movement.

- **2026-09-22 Deck run (`47dbd6e` deployed) — Fable field diagnosis + branch
  `fix/mfo-spell-authority-0922` (off `main` `21fb9c1`, v2.0.9 line; NOT merged, NOT deployed, NO
  full Fable review on the round by marth's token order).**
  Evidence: memory notes `field-diag-2026-09-22` and `spell-score-steer-is-activate-only` (READ THE
  CORRECTED SECTION), Fable agentlog `field-diag-20260922.md` steps 1-9, evidence file
  `scratchpad/field-20260922/EVIDENCE.md` (session `a935cdde`, not in the repo).
  **THE HEADLINE, and it reframes what MFO controls:** MFO governs CASTING, but it governed
  EQUIP/SCORE only on a hand carrying a LIVE cast claim. The "spell score steer" only ever ADDS
  +1000 to the claimed spell on the claimed hand — it never lowers anything, and a zero would not
  have worked either, because a zero-scored item stays selectable and only `CheckShouldEquip` 0x0F
  REMOVES a candidate. So the AI armed an UNGAMBITED spell (Vampiric Bolt `841B8A15`) in BOTH hands
  and stood there charging it while MFO's consent denied every cast: **~133 s of 221 s of party
  combat visibly inactive (60%), 100% of fight 1.** Deny-complete, nothing activated — principle 2's
  exact failure. What the branch does:
  (1) **CANDIDATE REFUSAL, via an allow-list APMF has shipped since ABI v4 and MFO had never
  called.** A GATE-ONLY `kIntent_SelectSpell` claim (`param.form == 0`) plus
  `SetSpellAllowList`, published from `CasterConsent::NoteGambits` — the single writer of the
  `g_ctrl` set the continuous deny reads, so the deny and the allow-list cannot disagree. APMF
  consults it at BOTH seats, actor-wide, independent of per-hand claims and of the idle-hand
  floor. The list carries the gambit spells, APMF's live delivery-flip proxies, and every form
  MFO's own deny DELIBERATELY EXEMPTS (carried staves + their enchantments, scrolls,
  powers/lesser-powers/voice-powers) — because `CtrlUnlatchedDeny` is normal-spells-only and
  APMF's side is a pure FormID-set test. Over 32 forms the gate is NOT claimed at all (a
  truncated list would DENY the excess and disarm the follower) with a loud error. Lifts
  completely at fight end. Kill switch `bApmfSpellAllowList` (INI-only, default ON).
  **Observables:** `[cast-select] <id>: allow-list CLAIMED n=N (...) [forms]` per follower per
  fight, `... updated` on a change, `... RELEASED` at fight end, and APMF's own
  `[t2a]`/`[t2c] ... ch.8 select DENY` lines for anything refused. Open: `MFO-B65`.
  (2) **`kIdleFloorUnobservedMs` re-sized 4000 -> 8000 ms, DE-ALIASED, and armed on CHARGE.**
  This log is the measurement `MFO-B47` asked for: an offense claim reaches an observed
  SpellFire in **5.8 s** with an equip cycle in front, so the 4000 ms cap fired early on EVERY
  offense claim — and the floor lifted **60 ms AFTER** the engine began charging the claimed
  Firebolt, with the AI charging its own spell in the freed hand 0.78 s later. `silentPastGate`
  now also refuses to call a claim silent while `Actuation::CastInFlightOnHand` reports the
  engine charging it. `MFO-B47` DRAINED; `MFO-B7`/`MFO-B8` stay open for
  `kHealHoldNeverObservedMs`, untouched.
  (3) **`kSilentWarnAfter` 2000 -> 3500 ms, same in-flight exemption.** At 2000 ms the
  `[cfc] ... NO observed cast` warning was FALSE on every claim all session (claim -> charge is
  2.3-2.5 s). A warning now means 3.5 s with the engine not even charging it.
  (4) **Cicero's shield sells.** The sell gate order is `... keepArmor -> forceSell | worn ->
  gemHold -> excluded -> SELL`, so **`worn` was the blocker and `gemHold` never was** (it only
  ever sees an unworn item). A worn item whose APMF equip CATEGORY MFO's OWN declaration DENIES
  now routes through the existing force-sell branch, whose `RemoveItem` unequips it on sale.
  Narrow: Shield only (the one category MFO ever denies), only for the follower it is denied for.
  **Observable:** `[sell] <id> '<name>' -> force-sell (worn, category DENIED by our own
  declaration)`.
  (5) **Stand down = SHEATHE, not unequip** (marth: "no one ever sees an unarmed follower, they
  sheathe weapons. Not unequip."). `ReleaseForcedWeapon(a_follower, a_standDown)`. The
  force-unequip stays — it is the only way to clear the prevent-removal lock — but on the
  party-OOC teardown (the ONE site that passes `true`) the same weapon goes back on NON-FORCED
  and the follower sheathes, so "weapons vanishing and returning" stops being visible. Every
  other unequip site was audited per-site and left alone on purpose (swaps, the left-hand yield,
  death/disable, the co-save lock clear, dismissal). **Observable:** `[equip] <id>: stand-down
  re-arm -- N weapon(s) put back NON-forced and sheathed`. Open: `MFO-B64`.
  **DEFERRED, NOT FIXED: Jesper's outfit (item 5 of the batch) — `MFO-B63`, SEV-2.** Three
  independent changes to `RefreshEquipDeclaration` in a round with no full review, and the
  engine-side trigger (the shield and hood VANISHING from `GetInventory` after `OutfitApply`
  while APMF still listed the shield) is itself unresolved pending a `TESContainerChangedEvent`
  probe.
  **VERIFICATION LEDGER for this branch (there was NO full Fable review on this round, by marth's
  token order, so the author's verification is the record).** Every symbol claim below was checked
  against the PINNED CommonLibSSE-NG 3.7.0 @ `c4ab853d` only, and every APMF claim against the APMF
  working tree (read-only; MFO's mirrored `native/APMF_API.h` was NOT re-mirrored):
  - `APMF_API_v4::SetSpellAllowList(Handle, const RE::FormID*, std::uint32_t)` — MFO's own
    `native/APMF_API.h:842`, `kMaxSpellAllowList = 32` at `:102`, ABI floor 4.
    `APMF_API_v6::IsClaimLive` at `:909`.
  - APMF's allowance semantics — `native/core/Allowance.cpp:60-79`: no claim → ALLOW;
    `claim.form == 0 && allowCount == 0` → ALLOW; `subjectForm == claim.form` → ALLOW; in the
    allow-set → ALLOW; else DENY. So a gate-only claim IS `RequestEx(form = 0)` + an allow-set.
  - Both consult sites — `core/EquipGate.cpp:609` (t2a, after the engine's own YES and after the
    ch.8b spell/proxy exemptions) and `core/CastGate.cpp:160` (t2c). Both actor-wide.
  - t2a's scope — `core/EquipGate.cpp:676-708`: 15 `CombatInventoryItemMagic` + 15
    `CombatInventoryItemStaff` templates. Weapons/fists are NOT hooked (APMF's own documented hole).
    `subjectForm = a_this->item->GetFormID()` (`:284`), and `CombatInventoryItemStaff :
    CombatInventoryItemMagic` with `item` a `TESBoundObject*` (pinned
    `include/RE/C/CombatInventoryItemStaff.h`, `include/RE/C/CombatInventoryItem.h`) — so for a staff
    template `item` IS THE STAFF WEAP and `GetMagic()` (0x16) is the spell. That is WHY the
    enumeration puts BOTH the staff form and its `formEnchanting` on the list.
  - The exemption being mirrored — `CasterConsent.cpp` `CtrlUnlatchedDeny`: `Is(FormType::Spell)` +
    `GetSpellType() == kSpell`, i.e. scrolls/staves/shouts/powers/abilities are deliberately NOT
    denied by MFO.
  - Enumeration symbols — `TESObjectWEAP::IsStaff()` (`include/RE/T/TESObjectWEAP.h:253`),
    `TESObjectWEAP : TESEnchantableForm` → `formEnchanting` (`:67` / `TESEnchantableForm.h:26`),
    `ScrollItem` registered in `include/RE/F/FormTraits.h:175` so `As<ScrollItem>()` is a valid
    form-type switch, `TESNPC::GetSpellList()` (`include/RE/T/TESNPC.h:249`) →
    `TESSpellList::SpellData { SpellItem** spells; std::uint32_t numSpells; }`
    (`include/RE/T/TESSpellList.h:44,52`), `ACTOR_RUNTIME_DATA::addedSpells`
    (`include/RE/A/Actor.h:666`, a `BSTSmallArray` with `begin`/`end`),
    `MagicSystem::SpellType` `kPower = 2` / `kLesserPower = 3` / `kVoicePower = 11`
    (`include/RE/M/MagicSystem.h:63,64,77`).
  - Why MFO's own `ConcProxy` pool needs no entry — `MagicCaster::CastSpellImmediate` is vtable slot
    01 and `CheckCast` is slot 0A (pinned `include/RE/M/MagicCaster.h:46,55`), and the pool's forms
    are `IFormFactory`-created 0xFF spells never added to any actor's spell list.
  - The in-flight predicate — `Actuation::CastInFlightOnHand` (`Actuation_Hands.cpp:251`), a plain
    read of `ACTOR_RUNTIME_DATA::magicCasters[slot]->currentSpell/state`, already called from this
    same AddTask job worker; `APMFBridge::Tick` runs inside that same worker body
    (`Diagnostics.cpp:934`).
  - The sheathe call — `Actor::DrawWeaponMagicHands(bool)` is vfunc `0A6`
    (`include/RE/A/Actor.h:360`); `ActorEquipManager::EquipObject`/`UnequipObject` full signatures at
    `include/RE/A/ActorEquipManager.h:19,22` (`a_forceEquip` is the 7th parameter).
  - `denied` is only ever `kEquipCat_Shield` — `Logistics_Economy.cpp:723`, iff
    `roles.offHand == 2 && bWeaponStyleControl`.
  **WHAT COULD NOT BE VERIFIED, stated rather than assumed:** (a) that
  `DrawWeaponMagicHands(false)` is HONOURED on an NPC in the field (the symbol is real and MFO
  already calls it, but no field capture proves the `false` direction, and
  `Docs/GAMBIT_FLAIR.md:299` records a rejection of contending with the AI's own sheathe — the
  re-arm, not this line, is what delivers the fix); (b) that two `MainThread::Post` hops are always
  enough for the queued force-unequip to have drained before the re-equip, and that the engine does
  not coalesce an unequip+equip of the same object (if not, the re-equip is swallowed and behaviour
  is today's, not worse); (c) that `forceEquip = false` leaves NO prevent-removal lock — reasoned
  from the force-unequip's own comment, not from disassembly; (d) whether
  `CombatInventory::Rebuild` can build a Magic-template item for something outside the enumerated
  classes (`MFO-B65`). Item (e) of this list — whether a player-GIFTED shield should be sold — is
  **no longer open: DECIDED BY MARTH, 2026-09-22, "Let them sell."** It is recorded here because the
  mechanism is not obvious: `IsPlayerPick` cannot protect a shield, since the pass that RECORDS player
  picks (rule 4b, `Logistics_Economy.cpp:~885`) skips shields outright, so no shield is ever in
  `g_playerPicks`. The behaviour stands as shipped; `IsStockGear`, `gemHold` and `Catalog::IsExcluded`
  still protect one. No backlog entry was opened for it.
  **CLOSING ROUND 2026-09-22 (Fable spot check answered all four remaining questions; nothing blocked
  the merge).** What changed as a result:
  - **Q3 SETTLED, and MFO's comment was WRONG for months.** The lock is `ExtraCannotWear` (extra type
    `0x3D`) on the WORN ITEM's `ExtraDataList`, written in exactly one place (AE `0x22C1B2` inside
    `0x22B970`, via `SetCannotWear(bool)` at `0x15AF60` fed the forceEquip byte); the QUEUED path copies
    the flag verbatim and re-issues with `queue = false`, so neither road can set it behind our back; and
    `UnequipObject`'s dispatcher (`0x6CB550` @ `0x6CB5DA`) clears it **unconditionally** before it reads
    the force byte. So `forceEquip = false` leaves no lock and actively REMOVES a stale one, and "a plain
    unequip is REFUSED against a forced item" — the reason `Actuation.cpp`, `Actuation.h` and `MAP.md` all
    gave — is **false**. Corrected in all three, with the real reason (the flag is kept because it is
    harmless and keeps one call shape, NOT because it prevents a freeze). Full facts now in
    `Docs/ENGINE_NOTES.md` **§0.48**, so this stops being re-derived.
  - **Q2 CONFIRMED.** No cancel-coalescing exists (the queue dedupes on KIND byte + object + extraList +
    slot, and equip vs unequip differ in kind, so both are kept in FIFO order). If the unequip is still
    undrained the `!GetEquippedObject()` check skips the equip and the unequip then drains — today's
    behaviour, not worse.
  - **Q1 HONOURED, not inert.** vfunc `0xA6` -> AE `0x662F10`; the `a_draw = false` branch fires the
    engine's own sheathe graph event and notifies the AIProcess. **Unsettled and left as field observable
    (a)** — the post-combat search/alert window where `IsInCombat()` is false but the AI still wants the
    weapon out. Cosmetic; the one line is deletable on its own if it contends.
  - **Q4 mostly bounded, and its ONE named hole is now GUARDED IN CODE.** Covered by the spot check: mod
    scroll variants, staff enchantments, shout words; non-staff weapon enchantments cannot surface (applied
    on hit); the `kAbility` exclusion is safe in the direction that matters. The hole: it is NOT statically
    determinable whether the AI's combat potion use routes an `AlchemyItem` through `CheckCast`. **MFO's own
    `Docs/ENGINE_NOTES.md:1759-1762` says this own-goal already SHIPPED once** ("the deny was suppressing
    combat potions"; fixed in v1.0.32 only by restricting the deny to `formType == Spell`), so it is not
    hypothetical. Every carried `AlchemyItem` that is not food and not poison is now enumerated onto the
    allow-list. The cost, stated: it spends the 32-form budget, so a large alchemy hoard can push a
    follower's list past `kMaxSpellAllowList` and lose him the gate entirely — fail-open, loudly logged,
    never a mute, and a deliberate trade against a denied healing potion.
  **THE TWO FIELD OBSERVABLES THE NEXT DECK RUN SHOULD SETTLE CHEAPLY:**
  (a) after an `[equip] <id>: stand-down re-arm ...` line **out of combat**, does the follower visibly
  RE-DRAW within ~1 s? (yes = the sheathe contends with the AI in the search/alert window, drop that one
  line);
  (b) any **`[t2c] ... ch.8 select DENY` naming an ALCH form** while a follower is low on health and
  carrying potions (that is the Q4 hole and it should now be impossible — the
  `[cast-select] ... allow-list CLAIMED n=N (... + N potion + ...)` line prints the potion count, so a
  missing class is identifiable by subtraction). **Kill switch for the whole gate:
  `bApmfSpellAllowList=0`** (INI, default 1); the cast-time deny then carries the load as before.
- **2026-09-21 21:50 PDT Deck run (`aca7d43` deployed) — Fable field diagnosis + branch
  `fix/mfo-field-batch-0921` (off `main` `db8fb7b`, v2.0.9 line; NOT merged, NOT deployed).**
  Evidence: memory note `field-diag-2026-09-21-evening` (the summary + pointers) and the Fable
  agentlog `field-diag-20260921-evening.md` (session `a935cdde`; the evidence file it reads is
  session-scratchpad-only and not on disk in the repo). What the run showed, corrected against the code:
  (1) **Jesper's combat table RAN; every condition was false** (his own combat group was
  empty all fight — `[sense] foes=0`), and an empty skip-chain prints NO `[eval]` line, so the
  "[eval] scan lines" observable promised below for an own-OOC follower was WRONG. The
  branch's item E prints `[eval] <name> (<id>) combat table: N rules, none matched` once per
  follower per fight so a running table is visible. Separately, Jesper never FOLLOWED: he
  stood still from 21:54:58 on an active vanilla `PlayerFollowerPackage` (`0005C84B`) — the
  same form for Follow and Wait, branched on `WaitingForPlayer` — and APMF over-deny was
  REFUTED at the 0x49 seat (one claimed consult all session, Adelinda's retreat). Item D
  prints `[follower] <id> '<name>' pkg= waitingForPlayer= dPlayer= moved= aiEnabled=
  inCombat=` on the roster line and every 30 s; the next log decides Follow vs Wait.
  (2) **Cicero's two mid-fight weapon vanishes (21:57:34.226, 21:57:44.075) were the T#76
  MeleeClampDwell path — `MFO-B55` — not the party debounce**: `currentCombatTarget` null
  on a LoS loss / retarget while his group still had foes, read as known-false, the dwell
  (2-4 s) timed out. **The dwell path, not the party debounce, is the operative foe-keyed
  release.** Item F fixes it (`EquipRangeUndecidable`: null target + foes remaining = UNKNOWN,
  hold kept; empty group / real OOC still releases). B55 is DRAINED.
  (3) **Two `party combat OFF` edges in one fight are legitimate**: the 21:57:34.884/35.029
  flap (145 ms) was a real engine combat-controller restart (both fighting followers'
  `[wstyle] OWNED` lines re-printed) that the gate mirrored. The N=2 hold debounce held, but
  the REST of the party-OOC teardown (consent latch, cast lock, stance, ready beat) ran on
  the first OFF tick — SEV-4, `MFO-B60`. Item G puts the whole teardown behind the same
  2-service count. "Exactly one `party combat OFF` after the last foe dies" below is
  therefore not an invariant; one OFF edge per controller restart is.
  (4) **The death at ~21:57:58 (window 57.93–59.45) left no CrashLogger file and lost its
  last second of MFO.log** (1 s background flush). Item A rotates `MFO.log` → `MFO.log.1` at
  startup (the freeze session was lost to a relaunch); item B adds a passive `[fatal]`
  vectored handler + terminate handler (flush + one line, `EXCEPTION_CONTINUE_SEARCH`,
  CrashLogger keeps the report) and switches to `flush_on(info)`; item C prints
  `[hb] worker ticks= main drains= mainAge= lastWorkerStage=` every 5 s from the sleeper
  thread so a freeze names the stopped thread (`bHeartbeat`, INI `[Debug]`, default ON).
  (5) **The tier-A candidate — the party gate reading every follower's raw
  `combatController->combatGroup->lock` every 133 ms in and out of combat — is now gated on
  a same-lap `IsInCombat()`** (item H), after disassembling both unpacked runtimes:
  `Actor::StopCombat` (vtable slot 0xE5) frees the controller INLINE, with no refcount and
  no lock, and its `UpdateCombat` path runs as BSJobs worker-thread jobs from the "Combat and
  magic" frame job; the `CombatGroup` outlives the controller and is freed by the
  CombatManager on main. No engine guard exists for a worker reader; the gate restores the
  pre-build shape. Full evidence `Docs/ENGINE_NOTES.md` §0.47. NOT proven: that the frame
  job graph barriers "Combat and magic" against "Post process" (where MFO's worker runs).
  (6) **The Testing profile is MCO-style behaviour + SCAR.dll. BFCO is INERT: `BFCO.dll=n`
  and zero `BFCO_*` events all session** — every "BFCO + SCAR" claim below is corrected in
  place. Cicero's both-hands swings are structural: `ER Dual Wield Sword (MCO)` DAR 2200004
  clips swing both blades in every attack; the pick cannot change it. A graph sink sees
  only graph-RAISED events, never `NotifyAnimationGraph` INPUTS (attackStart=0 while
  bowDrawStart=32). Item D also attaches the `[atk-obs]` sink whenever a follower is managed
  + 3D-loaded, in or out of combat (counters stay fight-scoped), so a non-fighting
  follower's parkour / stuck tags surface through the `new-tag` line.
  **Field observables for the next deck run:** `[startup] rotated the previous MFO.log`;
  `[fatal] passive hook installed` at load; `[hb]` every 5 s with `ticks` and `drains` both
  climbing; `[follower] ... pkg=0005C84B waitingForPlayer=1` on a standing Jesper (=Wait)
  or `=0` with `moved=` near 0 (stuck: pathing / anim); `[eval] Jesper ... combat table: N
  rules, none matched` once per fight; NO `ReleaseForcedWeapon` on Cicero while any
  `[sense]` line of his still reads `foes>0` — instead `[sched] ...: equip range rule has no
  usable combat target while own group has foes -- hold kept`; a `party combat OFF`
  followed by `ON` within one service tears nothing down (no `[cast] consent cleared` /
  `[wstyle]` release between them). On a death: the `[fatal]` line is the LAST line, or
  the `[hb]` counters show which thread stopped. **Not in this branch (scope conflicts
  reported):** a last-main-LABEL in the heartbeat needs a labelled `MainThread::Post`
  (`MainThread.cpp/.h`); the combat-thread hooks carry no terminate handler.
  **Fable tier-A on `3315848`: CLEARED (no SEV-2/3), item H verified on both images; closing
  round `3c733c9` (STACK_OVERFLOW returns at once from the `[fatal]` handler; the game-image
  label written once before the handler exists) + backlog `MFO-B61`/`MFO-B62`.**
  **MFO-next (tier A brief ON RECORD, not dispatched): FoeCount/inCombat MIRROR from the
  `UpdateCombat` seat + a `StopCombat` seat (slot 0xE5: SE `0x625920` / AE `0x6b70a0`), the
  worker reads atomics only.** Item H's same-lap `IsInCombat()` gate is a strict reduction,
  not a fix (`ENGINE_NOTES.md` §0.47 "Fable's judgement"): a `StopCombat` on a worker thread
  between the flag read and the group read still frees the controller under the reader, the
  Evaluator / `[sense]` / `EquipRangeUndecidable` reads remain, and a bare controller epoch
  cannot close it because validate-after-read derefs `cc->combatGroup->lock` first. The
  mirror retires every worker-side `combatController` deref in one move.

- **2026-09-21 23:06 PDT — HOTFIX v2.0.8 SHIPPED (GitHub release, tag `v2.0.8`, branch `hotfix/v2.0.8` off tag `v2.0.5`).**
  Exactly v2.0.5 + the DropObject ABI fix (`7bc1f30`'s Logistics.cpp hunk, md5-identical `efe65afc…`); nothing
  from v2.0.6/v2.0.7 or the unreleased line. CI 35692062355 on `8863e34`, DLL sha256 `1fd046a7…`, zip
  `releases/v2.0.8/MFO-v2.0.8.zip`. Nexus serves v2.0.5 → upload this. main's unreleased line is re-stamped
  **v2.0.9** (CHANGELOG block renamed). A `v1.1.5` GitHub release (same fix on the 1.1 line) also exists, not-latest.

- **Branch `feat/mfo-attack-observe` (off `origin/main` `9539f09`) — `[atk-obs]` PASSIVE ATTACK-EVENT
  PROBE, the instrument for the dual-wield "same move repeatedly" complaint (Fable diagnosis
  2026-09-21: vanilla NPC attack selection = DefaultRace ATKD, no left/dual entries; the design
  pass then found the deck profile runs ~~BFCO + SCAR~~ **[CORRECTED 2026-09-21 evening: MCO-style
  behaviour + SCAR.dll; `BFCO.dll=n`, zero `BFCO_*` events — BFCO is inert on this profile]** and
  that Cicero's sword+sword pool is the
  `ER Dual Wield Sword (MCO)` DAR set, which carries NO `SCAR_ActionData` / `SCAR_ComboStart`
  annotations, so SCAR never chains and every attack restarts at the pool's first clip
  (~~`BFCO_Attack1` / `BFCO_PowerAttack1`~~ — the clip files carry BFCO annotations but the loaded
  behaviour never raises them; the `MCO_*` tags from the same clips do fire); the ready-dummy pool makes ONLY power attacks eligible at 125-145u). The
  probe attaches a `BSAnimationGraphEvent` sink to each managed follower's own animation graphs
  at every fight start and prints, per follower per fight, `[atk-obs] <fid> '<name>' fight#n
  <dur>s R='<weapon>' L='<weapon>' | <every non-zero attack tag count> | idle-in-reach>1500ms xK
  longest=<ms> | other: <top-8 unknown tags>`. Plus once at load `[atk-obs] frameworks SCAR.dll=
  BFCO.dll= PayloadInterpreter.dll= FollowerParkour.dll= DualWieldParryingNG.dll=`, once per
  session `[atk-obs] sink thread=<id> main=<id> first-tag=` (which thread the graph dispatches
  on), and `[atk-obs] new-tag '<tag>' on <fid>` on first sight of any tag outside the counted
  list. Sends nothing, holds nothing, no hook. `bAttackObserve` (INI `[Debug]`, no MCM
  face). **Compiled default OFF** like every sibling probe flag; the shipped INI
  says `bAttackObserve = 0` and the Deck test INI sets 1. `Diagnostics::DumpAttackHistogram(fid)`
  is exported and idempotent but has NO caller: DECIDED after the Fable round on `2ac4163` that it
  is NOT wired into the Scheduler's 2-tick OOC debounce (~266 ms, would split one fight into two
  lines on an `IsInCombat` flap); the probe closes a fight itself 1.5 s after `IsInCombat` drops.
  Fable round fixes on the branch: idle-in-reach compare made strict (`>=` printed x0 for "attacks
  once then stands there"), attach re-posted every 2 s while a fight is open (a mid-combat graph
  rebuild no longer masks as "(no attack events)"). Backlog MFO-B50..B54.
  **PROBE PLAN — what the next deck log must show.** If the ER-DW-Sword override theory holds,
  Cicero's lines read `SCAR_ComboStart=0`, `BFCO_NextIsAttackN=0` for every N, `MCO_WinOpen`
  roughly equal to the number of attack starts (`attackStart` + `attackPowerStart*`), and the
  power-attack count at or above the normal-attack count (the 125-145u band is power-only). A
  non-zero `SCAR_ComboStart` or `BFCO_NextIsAttack2+` means SCAR IS chaining and the theory is
  wrong. **[RESULT 2026-09-21 21:50 run: `SCAR_ComboStart=0`, every `BFCO_*`=0, `MCO_PowerWinOpen=18`,
  `weaponSwing=weaponLeftSwing=25`, `attackStart*=0` (a graph sink never sees NotifyAnimationGraph
  INPUTS — count `MCO_WinOpen` / the first swing instead). Theory held; the both-hands swing is the
  DAR pool's own clips, not the pick.]** `idle-in-reach>1500ms xK` with a large K and `attackStart` low is the "standing there"
  symptom in numbers; K near 0 with a high attack count says the moveset is the whole complaint.
  The `sink thread=` line decides whether the sink is on the main thread (then the probe could
  grow into a reader of graph variables) or a havok worker (then it stays counters-only). The
  `frameworks` line is the first thing to check: `SCAR.dll=n` on the deck invalidates the whole
  BFCO/SCAR reading and points back at the vanilla ATKD finding. **[RESULT: `SCAR.dll=y BFCO.dll=n`
  — the profile is MCO-style behaviour + SCAR, not BFCO.]**

- **Branch `fix/mfo-party-combat-gate` (off `origin/main` `9539f09`, the merged v9 authority) —
  PARTY COMBAT is the substrate the Scheduler's two combat gates key on.** Deck 2026-09-21
  (Fable, `agentlogs/fable-v9-enforced-run.md` items 2(a) and 5): Jesper's own `IsInCombat()`
  read false most of a dragon fight while Cicero and Adelinda fought, so he sat on the OOC
  table and only the logistics heal could act ("frozen except heals"); the same flap ran Cicero
  through the 2-tick OOC debounce three times mid-fight (08:09:45, 08:10:07, 08:10:31), each a
  `ReleaseForcedWeapon` (weapons vanishing and returning). Fix, `native/Scheduler.cpp` only:
  `g_partyCombat` = player in combat OR any managed active follower in combat OR any managed
  follower's `CombatSense::FoeCount` (the `[sense] foes=` read) > 0, computed once per tick on
  the worker from the `g_active` walk (#4), logged `[sched] party combat ON|OFF (player=
  followers= foes=)` on the edge. Gate 1: the combat table runs while party combat is true
  (an own-OOC follower's foe-keyed rules fall through transparently, logged once per fight
  `[sched] <id>: party combat, own combat=0 -- combat table live`). Gate 2: the
  `ReleaseForcedWeapon` debounce counts party-OOC services (N=2 kept). `NoteInCombat` stamps
  on every party-combat service (the shed dwell cannot mature inside a party fight).
  `ReleaseTravelOnCombat` stays on the follower's own flag. A party-combat/own-OOC follower
  runs the combat table first and `ServiceFollower` only at the no-action exits (empty rules,
  ready beat, scan without a Fired/opaque hold), so one action per tick per follower holds.
  **Field observables:** during a fight Jesper's log shows `party combat, own combat=0 --
  combat table live` and ~~`[eval]` scan lines on his combat rules~~ **[WRONG — an all-false table
  prints no chain line; since `fix/mfo-field-batch-0921` item E it prints `combat table: N rules,
  none matched` once per fight]** instead of only `[logistics]`
  heals; no `ReleaseForcedWeapon` / `owned=Armor` scope flip on Cicero off a flag flap
  shorter than the `MeleeClampDwell` (2-4 s) between `party combat ON` and `party combat
  OFF` (an own-OOC stretch LONGER than the dwell still releases a foe-keyed hold through
  the T#76 path — ~~backlog `MFO-B55`, not closed~~ **[this WAS the live release on the 21:50 run,
  both of Cicero's vanishes; FIXED by item F, B55 drained]**); ~~exactly one `party combat OFF` after the
  last foe dies~~ **[one OFF edge per engine controller restart is legitimate; the whole teardown is
  debounced since item G]** (the hold release follows it within 2 services). Tier B, one Fable pass.
  Docs: MAP.md Scheduler entry rewritten around the two gates, CHANGELOG v2.0.8 bullet.
  **Merged with `fix/mfo-combat-restoration-direct` (2026-09-21, `708fe7a`):** the gate
  review's SEV-2 (an own-OOC heal reaching `ComposedCast::Try` with no controller → opaque
  hold, logistics heal starved) is CLOSED BY CONSTRUCTION on the merged tree — Heal ⊂
  Restoration (`ClassifySpell` Heal ⇒ `SpellHealsHealth` ⇒ `IsRestorationSpell`), and every
  `Try` site is skipped for restoration: `cast_target Fast Healing` → `CastOn` → conc fork
  `:859`/restoration fork `:874` → `CastTargetDirect`, whose `Try` at `Actuation_Direct.cpp:1302`
  is `combatController && !IsRestorationSpell` (false on both) → the direct stream `:1372`;
  self-heal with `bCastSelf` ON → `CastSelfDirect` `:933` skips `Try` → `g_selfCast` `:1000`.
  No controller gate added. The cross-branch SEV-3 (combat direct stream vs OOC cast dispatch
  trading one `g_targetCast` slot per lap; OOC `DeclareAtExit` blind to the direct LEFT lock)
  is fixed in `Scheduler.cpp`: `serviceOwnOoc(castSeen)` — a lap on which a combat cast rule's
  condition held keeps the cast facet, logistics waits (see MAP's Scheduler entry).
- **Branch `fix/mfo-combat-restoration-direct` (off `origin/main` `9539f09`) — RESTORATION
  CASTS GO DIRECT IN COMBAT; release-gating field fix, NOT merged, NOT deployed.** Deck
  2026-09-21 (Jesper 750012C6, Fable diagnosis item 2(b)): combat rule 0 `cast_self` / rule 1
  `cast_target` Fast Healing went the ch.8b AI-fired heal claim; the claim held the LEFT hand
  while the engine kept re-selecting Healing Hands and was DENIED against it, the idle-hand
  floor closed the RIGHT hand under that claim, so no dagger and no heal — frozen. The OOC
  logistics heal on the direct road delivered 22/22 the same session. Fix: (1)
  `Actuation::IsRestorationSpell` (not Offense AND a beneficial Health effect or any
  Restoration-school effect) routes the COMBAT table's restoration casts to `CastSelfDirect` /
  `CastTargetDirect` (`CastOn` → new `RestorationCastDirect`); offense keeps the AI-fired road.
  `ComposedCast::Try` is heal-only, so the CFC heal claim and `bHealAnimPackage` are dormant
  now (kept compiled). (2) The idle-hand floor is released while its driving claim has stood
  `kIdleFloorUnobservedMs` (**SUPERSEDED 2026-09-22 — now 8000 ms and de-aliased, and the gate also
  refuses to fire while the engine is CHARGING the claim; see the 09-22 delta at the top and
  `MFO-B47` DRAINED.** As shipped in this entry it was 4000 ms = `kHealHoldNeverObservedMs`, sized
  from the 0906 heal's 2.95 s claim → observed, which the 0908 heal exceeded at 4.5-6.1 s — backlog
  `MFO-B7`/`MFO-B8`: measure, do not resize from n=2; the offense-claim-plus-equip-cycle latency this
  gate consumes was UNMEASURED and the 09-22 Deck log measured it at 5.8 s) with no observed cast — `[apmf] <id> IDLE-HAND FLOOR released -- driving claim has no
  observed cast`. (3) `APMFBridge::Tick`'s expiry sweep clears the swept claim's `[cfc]` watch
  (`ComposedCast::ClearWatchHand`), and the OOC concentration label reads the direct road's own
  registry (`Actuation::TargetStreamLive`) instead of `IsHealCastActive`. `Scheduler.cpp` untouched
  (a concurrent branch owns it). `Actuation.cpp` is 2903 lines (over cap, reported, not split —
  MFO-B37). **Field observable:** in a fight a hurt follower/ally is healed by Fast Healing with
  `[eval] ... restoration (direct force)` / `self-cast channel (direct trigger)` lines and NO
  `[cfc] claim live ... NO observed cast` for a heal; the dagger arms while healing; a silent
  offense claim past 4 s prints the floor-released line and the other hand opens. **Field-retest
  caution:** a `IDLE-HAND FLOOR released -- driving claim has no observed cast` line followed by the
  AI arming the right hand LOOKS like success even when the driving claim was a real cast still
  charging (the gate fired early, not the floor doing its job). Read the `[cfc]` / castobs fire
  timestamps for that claim alongside the release line before calling it either way — that pairing
  is also the measurement `MFO-B7` is waiting on.
- **Branch `feat/mfo-equip-authority-v9` (off `origin/main` `cb97052`) — SCOPED AUTHORITY, ABI v9:
  F6 RESOLVED.** MFO's copy of `native/APMF_API.h` is APMF's v9 header verbatim (branch
  `main` `9226f77`, the merged v9, md5 `2b941cd753d2e5520a0cdf558adf66f8`; the first cut was
  `feat/equip-authority-v9` `3d5cab8`, md5 `6494513d598d4a3bb768579a3e46dc51`). The whole-facet v8
  authority froze a follower with NO equip gambit out of his own melee<->ranged switch (the first
  deck run: 117 `CombatNode` would-denies, every one against a declaration built from "the weapon
  currently in the hand", none against a hold). v9 lets the claim say which equip CATEGORIES it
  OWNS and which it DENIES (`APMF_EquipScope`, `SetEquipScope`); MFO now DECLARES WHAT IT OWNS AND
  ACTS DIRECTLY IN WHAT IT DOES NOT. `RefreshEquipDeclaration` computes the scope from the
  ForcedHold ledger and the perk roles: `owned = Armor | Right (right hold) | Left (left hold) |
  Right+Left+Ammo (a held bow/crossbow) | Right+Left (a held two-hander)`; `denied = Shield` iff
  `roles.offHand==2` under `bWeaponStyleControl`. Light is never owned, Shield never owned, a hand
  is owned ONLY while a hold stands in it. The hands are declared from the ledger ONLY (the "else
  the weapon currently in that hand" fallback and the torch read are GONE, they WERE the freeze),
  bound weapons only into an owned hand, ammo only under a bow/crossbow hold, the shield is no
  longer declared at all (offHand==1 is back on Actuation's direct `EquipShieldOnMain` in both the
  gambit equip and the 5 s top-up; offHand==2 is the deny bit, the original field fix, now without
  owning a hand). Change detector keyed on `(sorted entries, owned, denied)`; the bridge sends
  `SetEquipScope` then `SetEquipSetEx` in one call (same Drain, one Publish). Bridge floor is now
  `abiVersion >= 9`: a v9 MFO on a v8 APMF degrades to NO authority (logged once: a v9 declaration
  omits the hands it does not hold and a v8 APMF would own them by default and freeze them), never
  to a blanket lock. New `APMFBridge::DeclareEquipScope` + `EquipAuthorityOwns(id, cats)` (the
  last SENT scope per claim); `Logistics::EquipTorch` skips while Left is owned (a torch competes
  for Light+Left). THE HOLD WINS OVER RANGE (F1/F6 precedent): a dual-wield hold under an enemy at
  range is not released for it. Log: `[equip-auth] <id>: declare n=N [...] owned=Armor+Right+Left
  denied=Shield (why)`. **Field observables = APMF INTEGRATION.md criteria 8-11** (after a
  `SET-EQUIP-SCOPE` every `cat=` outside owned/denied reads `owned=0 black=0 verdict=allow`; the
  deny mask fires `black=1` on the shield of a dual-wielder; the category map agrees with the
  engine; the pass prints `owned=0x.. denied=0x..` and skips unowned entries) **plus MFO's
  `declare ... owned=` line**: with no hold `owned=Armor`, a follower switches to his bow in
  combat and shoots; under a dual-wield hold `owned=Armor+Right+Left denied=Shield`. Tier B, one
  Fable pass. Boundary touches reported in the hand-back, none outside the brief's list.
  **Fable tier-B on `7857446`: nothing above SEV-3.** F1 (SEV-3) FIXED: the OOC service road
  passed holds 0/0, so a one-tick `IsInCombat` flap (the T#76 debounce guards only
  `ReleaseForcedWeapon`) demoted a STANDING hold to `owned=Armor` for the rest of the fight; now
  every road passes the ledger (`Actuation::ForcedHoldFor(id)` → `{right, left}`, the one public
  ledger read, under `g_forcedMx`). F4 (stale `Logistics_internal.h` comment) fixed. F2/F3/F5
  recorded as REVIEW-BACKLOG MFO-B44/B45/B46 (Ammo ownership pins one ammo stack — marth's call;
  scope/set two enqueues — comments softened; the `< 9` warn is unreachable).
- **Branch `fix/mfo-equip-authority-bound` (off `origin/main` `7687fca`, the merged equip
  authority) — ROUND 4: BOUND WEAPONS under the authority, found by the probe sweep.** The
  observe-only probe run PASSED 6/7 (criterion 3's last unnamed dispatcher id is named on the
  APMF side). The MFO gap it found, closed here BEFORE enforcement is flipped: a Bound
  Sword/Bow/Battleaxe is put in the hand by the engine's `BoundItemEffect` through
  `ActorEquipManager::EquipObject` (seat path `BoundItem`) — a WEAP the follower never owned, so
  an off-set equip that enforcement would REFUSE and a mage who casts Bound Sword would hold
  nothing. Now `Logistics::LiveBoundWeapons` (`Logistics_Economy.cpp`) reads the caster's live
  ActiveEffects whose base MGEF archetype is `kBoundWeapon` and takes the weapon from the
  effect's `associatedForm` (`RE/E/EffectSetting.h:71`, archetype `:88`; the same active-effect
  road `CasterHasLiveSummon` walks), and rule 1b of the declaration carries each one while the
  effect is live: the hand it is actually held in (the `BoundItemEffect` equips into the CASTING
  hand — MFO's gambit spells are cast LEFT, the AI's from either), else Right for a one-hander
  unless the ledger's left names it, Default for a bound bow/two-hander; a held bound weapon
  replaces the ledger's entry for that hand. `[equip-auth] <id>: declare bound '<name>'
  (right|left|default)` once per new bound form. TRIGGER in combat (neither MFO's cast nor the
  AI's passes `EquipWeapon`): `Actuation::ReconcileForcedWeapon` — the one per-lap seat Actuation
  owns, run every in-combat lap hold or no hold — compares the live bound set lap to lap
  (`g_boundSeen`) and re-declares on a change (cast and expiry each = one send); OOC the ~1 s
  service rebuild sees it. MFO-B41 ALSO FIXED here (small): `DeclareFromLedger` keeps the ledger
  it last declared (`g_lastLedgerDeclared`); an unchanged ledger whose weapon is in NEITHER hand
  drops only the change detector (`Logistics::ResendEquipDeclaration`, player picks kept) so the
  same set goes out again — APMF's "give it back" — throttled to APMF's own 3 s per-item hold
  (`kB41Hold`), logged `ledger weapon in neither hand -- re-declaring (MFO-B41)`. Tier B.
- **Branch `feat/mfo-equip-authority` — MERGED to `main` (`7687fca`) after four Fable rounds;
  the bullet below is its history.** (off `origin/main` `0182234`, v2.0.8 stamped) — PORT #1:
  MFO's worn-set hold moves into APMF's EQUIP AUTHORITY (ch.17, ABI v7→v8). CI GREEN on
  the code commit `c66dc80` (run 35027862896), NOT deployed, field-tested observe-only (6/7).** Field context (Fable 2026-09-15,
  `agentlogs/fable-dualwield-shield.md`): the dual-wield left-hand equip works, then the
  follower's own combat AI re-equips the shield within <1 s and the engine's forced
  displacement strips MFO's hold; a worn shield on a dual-wielder is neither kept nor sold.
  Now MFO DECLARES each managed follower's worn set (`Logistics_Economy.cpp`
  `RefreshEquipDeclaration`, sent only on change; `APMFBridge::ClaimEquipAuthority` /
  `DeclareEquipSet`; `Actuation::DeclareFromLedger` on the combat equip laps) and APMF equips it
  and refuses every other engine equip on that actor. The declared set for a dual-wielder is
  {right weapon, left weapon, ammo if ranged, the armor pick, everything else worn} and NO
  shield, so the AI's shield equip is refused. MCM/INI `bApmfEquipAuthority` (default ON,
  General tab; `tools/audit_mcm.py` PASS). Requires the APMF build that carries ch.17 (APMF
  `main` `44ad0ad`, `APMF_API.h` md5 `172eb7fd…`; MFO's header is that file byte-for-byte —
  `kABIVersion` 7, so a v6 APMF nulls the whole bridge: deploy the PAIR).
  **ROUND 3 (APMF v8, APMF `main` `03f04d5`):** `APMF_API.h` re-mirrored (md5
  `aade60882647106ad3c928ada46ee2f2`, `cmp` silent against `git show main:native/APMF_API.h` —
  the APMF working copy is checked out on `feat/equip-authority` at `44ad0ad`, still v7, so the
  copy was taken from the `main` blob). `EquipAuthoritySupported()` requires ABI ≥ 8. HANDS: the
  declaration is `SetEquipSetEx` entries — ledger `.right` → `kEquipSlot_Right`, `.left` →
  `kEquipSlot_Left`, a held one-hander with no hold → its actual hand, everything else Default;
  APMF places the hands itself, so `PostHandEquipsDeferred` and `EquipLeftHeld`'s deferred mode
  are RETIRED (the ledger stays the source of truth; `RecordLeftHold` writes it under the
  authority; the two-hop `LogLeftHandReadback` is posted after a left declaration as a
  CORROBORATING read only -- criterion 7 is APMF's own `[apmf][equip-auth] ... hand=left` line
  plus the follower VISIBLY dual-wielding, Fable F-C). PLAYER AGENCY: MFO does NOT set
  `kEquipAuth_DenyPlayerMenu`; UNDER ENFORCEMENT ONLY (Fable F-A: in observe mode APMF's
  non-forced pick equip and the engine's take-back are indistinguishable from a dress, so
  nothing is recorded there and a `player put on` line CANNOT occur in an observe-mode log) a
  worn piece the player put on (not in the last declaration, not MFO's pick, on a tick where
  MFO's pick is absent or already worn) is recorded, logged
  `[equip-auth] <id>: player put on '<name>' -- kept`, left in place until the judge finds a
  STRICTLY better-scored owned piece (the mage judge's FormID tie-break no longer displaces it),
  and then KEPT by the economy (`playerPick`), never sold. The claim line prints
  `mode=observe-only|ENFORCE` from APMF's `IsEquipAuthorityEnforced`. Round-1 gaps (a) potions,
  (b) PlayerMenu, (c) no hand: all closed by v8.
  **THE PROBE-RUN PLAN (observe-only first, APMF ships `[EquipAuthority] bEquipObserveOnly=1`):**
  (1) deploy the pair (MFO tip + APMF `main` `03f04d5` or later); (2) play a session with a
  dual-wield-by-perks follower AND a shield follower, loot armor, buy at a vendor, drink a potion
  in combat, dress a follower by hand once through the trade menu, fight at range and in melee;
  (3) grep the deck APMF log for `[apmf][equip-obs]` / `[apmf][equip-auth]` and read it against
  APMF `Docs/INTEGRATION.md`'s SEVEN probe criteria — 1 every off-set engine re-equip is a named
  `would-deny` (a `PlayerMenu` off-set equip logs `allow (player agency)`, a potion logs no
  per-event line); 2 ZERO `would-deny` with `tls>0`; 3 ZERO `path=Unknown(<id>)` on a
  deny/would-deny; 4 every `[apmf][equip-auth] -> equip` followed by its `tls=1 verdict=allow`;
  5 at least one named engine path; 6 `path=PlayerMenu` only during trade/gift menu use; 7 at
  least one `[apmf][equip-auth] ... hand=left` line followed by the follower VISIBLY dual-wielding
  (or holding the declared shield/torch left) — plus MFO's own lines: `[equip-auth] <id>: claim
  ... mode=observe-only` once per follower, `declare n=` on changes only (a `declare` every second
  is the churn the design forbids — find the flapping item), `[equip] ... declared` where the
  direct hop used to be, `[hold] <id>: left readback = <weapon>` after each left declaration
  (corroborating only -- it is not the criterion-7 proof), and NO `player put on` line at all in
  an observe-mode session (under enforce, one means a trade-menu dress); (4) only when all seven
  hold, flip
  `bEquipObserveOnly=0` in APMF.ini and re-run the same session. **Known observe-mode limitation
  (F3, by design):** a declared item the engine takes back off is NOT re-issued (send-on-change);
  APMF's observe mode is exactly where that shows, and enforcement is what stops it.
  **DIRECT EQUIP SITES LEFT UNDER THE AUTHORITY ("to migrate" — each shows as
  `External(MFO.dll)` in the probe; off-set ones as `would-deny`):**
  `EquipWeapon`'s `bWeaponStyleControl=0` plain `EquipObject` (kill-switch branch);
  `Logistics_Loot.cpp` `AcquireEquip` WEAPON equip-in-place (a just-looted same-role upgrade;
  armor is declared, weapons wait for the next combat equip gambit); `Logistics.cpp`
  `EquipTorch` (the torch gambit; the declaration carries a torch only once worn),
  `HealExcludedWeapon`'s best-weapon re-equip (`DrinkPotion` is no longer a site: v8 governs only
  ARMO/WEAP/AMMO/LIGH); `Loadout.cpp`
  `EquipBack` (cast-debt repay; in-set when it repays a declared item, off-set when it repays
  the AI's own shield on a dual-wielder — which is then correctly refused). **Known behaviour
  changes under enforcement to watch:** after MFO's combat-end force-unequip the AI's re-arm is
  allowed only for ≤1 s (the released weapons stay declared until the next OOC service
  re-declares from the hands) — a follower may stand unarmed until his next equip gambit; a
  follower with NO equip gambit keeps whatever he holds (declared as "the current weapon").
  **FABLE ROUND 2 on `c66dc80` (two SEV-2, five SEV-3; fixed on the branch, second code commit):**
  F1/F5 — a REFUSED claim is NOT fail-closed: APMF (being changed concurrently) refuses a ch.17
  claim exactly when its equip seat is not installed, so MFO keeps its own equips on refusal (the
  bridge's docs and `[equip-auth] ... refused` line now say so; MAP corrected). **Until that APMF
  change lands: disable the feature via MFO's `bApmfEquipAuthority`, NEVER via APMF's
  `[EquipAuthority] bEquipAuthority` — with the seat off and the claim still granted, MFO would
  declare into a channel nothing enforces and skip its own armor equips.** F2 — the standing handle
  is re-validated with v6 `IsClaimLive` (once ≥ 2 s old) and re-minted when APMF forgot it; a fresh
  handle forces the next declaration; `plugin.cpp` kNewGame now also clears the bridge's claims
  (`[equip-auth] ... re-minting` is the log shape). F3 — no forced re-declaration from the 5 s
  top-up (a re-send made APMF's slot-less pass evict the sword first); send-on-change only. F7 —
  `Followers::ReleaseHeldState` releases the authority FIRST and defers `Loadout::Restore` past
  APMF's Drain (two main-thread hops, then back to the AddTask worker under `PumpTickGate`), so a
  dismissed follower does not leave in MFO's gear under enforcement. F9 — the combat road no longer
  computes the armor pick (worn armor declared as is). F10 — the pick is computed once per tick
  (`EquipBestOwnedGear` hands it to the exit guard). F11/F12/F13 → `Docs/REVIEW-BACKLOG.md`
  MFO-B38/B39/B40. Two touches outside the brief's file list, both required by the findings:
  `native/plugin.cpp` (kNewGame `APMFBridge::ClearTransientState`) and `native/Followers.cpp`
  (F7 ordering + deferred restore).
  **F6 — RESOLVED by v9 scope (branch `feat/mfo-equip-authority-v9`, 2026-09-16; the text below is
  the original finding, kept as history).** Hands are owned only with a hold; the shield is denied
  by category for offHand==2; the hold wins over range (F1/F6 precedent). This was way out (1),
  the category-scoped authority, shipped as APMF ABI v9 `SetEquipScope` (see the top of this delta
  block). ORIGINAL FINDING: with `count>0` EVERY
  off-set engine equip on the actor is denied, and MFO declares the hands as "what is worn now"
  (the ledger hold, else the held weapon; never an alternate weapon, because the set must be
  simultaneously wearable). Under enforcement that freezes the hands to the moment of declaration:
  (a) the AI's own ranged↔melee switch (the bow in the pack while a sword is held, or the reverse)
  is refused unless an MFO equip gambit fires for it; (b) the AI's torch equip at night / in an
  interior is refused (the declaration carries a torch only once worn, and `EquipTorch`'s direct
  equip is off-set); (c) after `ReleaseForcedWeapon`'s combat-end force-unequip the AI's re-arm is
  allowed only within the ≤1 s window before the next OOC service re-declares from the (now empty)
  hands — after that the follower stands unarmed until his next equip gambit; (d) a follower with
  NO equip gambit is frozen to the weapon worn at declaration for good, and the loot-time weapon
  upgrade (`AcquireEquip` equip-in-place) is refused. Observe-only shows all four as
  `path=AiCommand|CombatNode|RemoveItemReequip|External(MFO.dll) verdict=would-deny`. The two ways
  out weighed at the time: (1) an ABI change — a hands pass-through bit or a category-scoped
  authority (TAKEN: v9); (2) MFO carries an explicit hand opinion for every alternate weapon
  (rejected: it turns every follower into a gambit-driven one whether or not the player set one).
  **Line counts (after round 3):** `Actuation.cpp` 2784 (was 2678 — over the 2500 cap BEFORE this branch;
  reported, not split, per the scope rule), `Logistics_Loot.cpp` 2443, `Logistics.cpp` 2227,
  `APMFBridge.cpp` 1992, `Logistics_Economy.cpp` 1595, `Followers.cpp` 520. Boundary touch reported:
  `native/Logistics_internal.h` (+20, the builder's declarations — Actuation.cpp already
  includes it, Logistics.h is public API).
- **Branch `feat/mfo-1.5.97-pass` (off `main` `5e1c41b`, `origin/main` `2300f7b` merged in,
  no version bump) — pushed, CI on its own tip, NOT merged, NOT deployed, Fable round 2
  applied (tier-3 on `87cabc1`: SEV-2/3/4/5, all fixed). THE SKYRIM 1.5.97 PASS, placement
  half.** Every value comes from `Docs/ADDRESS-TABLE-2026-09-15.md` (the 2026-09-15
  cell-by-cell re-derivation of the address-table scan: 80 rows x 3 runtimes, 0 numeric
  errors, 4 label errors, 2 omitted rows supplied) — nothing was derived in this branch.
  (1) MERGED the two held green branches: `feat/mfo-1.5.97-forcerefto` (`ab39541`,
  `TESQuest::ForceRefTo` `RelocationID(24523, 25052)` at the six `Packages.cpp` gates —
  table row: SE `0x375050` by the Papyrus callback tail-jump on raw objdump) and
  `feat/mfo-1.5.97-equipslot` (`04da1d4`, `Loadout::LeftHandSlot()` = `LookupByID<
  BGSEquipSlot>(0x00013F43)`; `main` had made the function PUBLIC meanwhile, resolved to ONE
  public implementation with the FormID body, no `RightHandSlot` twin).
  **THE EQUIPSLOT MERGE CHANGES THE PROVEN 1.6.1170 PATH — SAY SO (Fable SEV-2, measured):**
  on AE CommonLib 3.7.0's `GetObject<BGSEquipSlot>(kLeftHandEquip)` derefs `+0xB80` as
  `bool*`, and on the 366-entry AE DOBJ table `+0xB80` is `objects[364]` = DOBJ `HMAE` =
  Update.esm FLST `0x01003275`, record flags `0x0` → byte 3 = 0 → **`LeftHandSlot()` has
  ALWAYS returned `nullptr` on 1.6.1170 in the field.** So every cast ran `EquipSpell(actor,
  spell, nullptr)` (the engine's helper AE `0x6CAB20` picks the hand itself for an
  EitherHand spell), and `EquipLeftHeld` (`Actuation.cpp:1748`, `if (!slot) return false`)
  was DEAD on AE — the dual-wield off-hand force never fired, nor its five `UnequipObject(...,
  LeftHandSlot())` companions. **This branch makes both LIVE on 1.6.1170 for the first time.
  Coordinator decision: KEEP (it is the design intent — left-hand casts, dual wield by
  perks) and tell the truth**; every "1.6 untouched / unchanged" claim (incl. `ab39541`'s
  wording) is withdrawn. **AE field observables, new in this build:** the spell hand on a
  gambit cast is LEFT (was engine-chosen); `[equip] ... GAMBIT equip off-hand '...' (dual
  wield by perks)` lines appear for the first time; a left-hand weapon MFO displaced for a
  cast comes back to the LEFT at combat end (`RestoreOne`'s `displacedLeft` debt now
  carries the slot); the per-hand cast claims (`kApmfHandLeft`), `CastInFlightOnHand(left)`
  and the displaced-left debts are exercised for real. Watch for: a follower whose right
  hand is emptied by a left equip, a shield displaced by a left-hand weapon, a spell that
  lands LEFT where the AI expected RIGHT. **The Deck 2026-09-14 log already showed the
  masked failure this fixes:** `[equip] 0009BCB0: GAMBIT equip melee 'Grossmesser' ... +
  off-hand 'Ebony Dagger' (dual wield by perks)` five times with ZERO `[hold]` lines — the
  hold had returned false every time on the null slot and the line claimed an equip that
  never happened. Now (principle 7) `EquipLeftHeld` logs `[hold] <id>: EquipLeftHeld REFUSED
  -- <follower|equip manager|left slot form|weapon> null` (error, once per follower per
  reason), the `GAMBIT equip` line says `+ off-hand` ONLY on a hold that happened and
  `off-hand '<w>' NOT held (<what> null)` otherwise, and the top-up prints its own `NOT held`
  line; the ledger `.left` is written only on success (`g_offHandRetryAt` is a cadence floor,
  stamped before the attempt by design).
  (2) LIFTED the five cast-control gates — `Actuation::CastOn`, `CastSelfDirect`,
  `CastTargetDirect`, `CastAuto`, `ComposedCast::Enabled` — from `IsAE()` to
  **`Runtime::CastPathsVerified()` = `IsAE() || IsVerified1_5_97()`** (new header
  `native/Runtime.h`, Fable SEV-3: pinned CommonLib's `IsSE()` is the DEFAULT bucket — every
  1.5.x and anything not 1.6/1.4 — and the 1.5 values were confirmed on 1.5.97 ONLY; Board.cpp
  already gated on the exact `isSE597`). VR and every other 1.5.x refused. The AE side stays
  the pre-existing `IsAE()` bucket (outside this brief; noted in MAP). They were the T#67 SE
  crash gate; the fault was the `GetObject` read the equipslot merge removed, and every other
  1.5.97 value on those paths is CONFIRMED (ForceRefTo, `CombatController` < 0x68, the 14 seat
  vtables, the 30 `CombatInventoryItemMagicT` combos incl. the two Armor rows the
  confirmation added, the `GetMagicTarget` sret shape; `combatGroup @0x00` is CommonLib's
  SE-origin declaration, not a table row). Each gate's comment names its rows.
  `ForceRefToNativeAvailable()` evaluates the same predicate. (3) ONE startup line,
  `plugin.cpp` kDataLoaded after `Forms::Resolve`: `[runtime] <version> [<build>]: cast
  gates <open|gated (reason)>, ForceRefTo <native|fallback>, equip-slot <formid>` — build =
  `1.6.1170` / `1.5.97` / `AE (not 1.6.1170)` / the gate reason; a non-97 1.5.x prints
  `gated (unverified 1.5.x)`; error line if the EQUP form is missing.
  **Not touched:** the Board input trampoline (v2.0.6, already per-runtime), VR, anything
  1.7.104. **1.7.104 stays DEFERRED:** no `versionlib`/`version-1.7.104.0.bin` exists on this
  machine or in the wild for that exe, so every `RelocationID`/`VTABLE_*` resolves null there
  and pinned CommonLib's `IDDatabase::load` fails fatally at plugin load; the confirmation
  pass DID resolve the 1.7 values (ForceRefTo `0x3D4FA0`, DOBJ `objects[372]`, all vtables,
  the 72 behavior leaves) but shipping them needs a `REL::Offset`-literal path that neither
  codebase has a convention for — marth's call, not a placement. **Field observable on
  1.5.97:** the `[runtime]` line reads `1.5.97.0 [1.5.97]: cast gates open, ForceRefTo
  native, equip-slot 00013F43`; followers cast heals/offense/buffs through the same paths
  as on 1.6.1170; loot travel and the retreat probe engage.
  **Known degrade to watch on 1.5.97 (Fable SEV-4 corrected the earlier wording):** with
  APMF present and `bHealAnimPackage` ON, a heal goes through `ComposedCast::Try` → APMF's
  `EnqueueCast`, which has NO runtime gate — the claim is **ACCEPTED, not `ApmfRefused`**.
  APMF's `!IsAE()` gates only skip seat-0 classify (`CastClassify.cpp:246`) and Group C
  (`AiCastSeats.cpp:1218`), so on today's APMF the seats never fire the cast: the observable
  is a `Held` claim with no cast — `[cfc] <id> kIntent_Cast claim live N ms with NO observed
  cast` (`ComposedCast.cpp:190`) plus APMF's `[ch.8b seat 0] non-AE runtime` install warn —
  and the heal never lands while the toggle is ON (by design: never a decline-fallback).
  After the APMF 1.5.97 branch (the table's "Group C" + "CastClassify" rows, all CONFIRMED on
  SE) merges, that degrade disappears and the claimed heal fires as on 1.6. Deploy the pair
  together. `Actuation.cpp` is 2678 lines (over the 2500 cap; reported, not split — rule 1;
  REVIEW-BACKLOG **MFO-B37** holds the split brief).
- **Branch `fix/mfo-deck-0914-helmet-offhand-verdict-meo` (off `main` `72485e7`, no
  version bump) — pushed, CI on its own tip, NOT merged, NOT deployed, awaiting its
  Fable review.** FIELD (Deck log 2026-09-14 on the armor + dual-wield deploy, Fable):
  four findings, four fixes in one branch.
  **(1) HEAD SLOT — ROOT CAUSE CONFIRMED.** Vanilla helmets (Imperial Light Helmet,
  Elven Helmet, Leather/Iron Helmet, Shrouded Cowl) carry BOD2 31 Hair + 42 Circlet with
  NO bit 30 Head; only IA/Dwemer-style helmets carry 30. MFO's `ArmorBuySlot` tested
  kHead only, so every vanilla helmet was never bought, contributed 0 to the head
  baseline, was never kept and sold as junk; `ArmorIsBetter` had no Hair/Circlet bit so
  none was ever looted/worn; and the inverse read a worn Cowl as a BARE head and scored a
  DOWNGRADE (`OWNED armor 'Dwemer Helmet' [Heavy] 20 <- worn 'Shrouded Cowl' [Light]
  32.5`); the `[armor]` line printed `head (bare)` for a worn Cowl. FIX: one predicate
  `IsHeadSlotMask` (Head|Hair|Circlet, the bits `MageClothingSlot`/`WornInLogicalSlot(0)`
  already use) drives `ArmorBuySlot`, the keep lambda, `ArmorIsBetter` (head judged once
  vs `WornInLogicalSlot(0)`) and the `[armor]` head row. Observable: a vanilla helmet
  shows in the head baseline, gets bought/kept/looted, and no `OWNED armor` line ever
  swaps a lower-scored helmet over a worn one.
  **(2) SECOND ONE-HANDER for dual wielders — CONFIRMED gap.** Keep kept ONE 1H form (the
  left-hand weapon reads unworn OOC after `ReleaseForcedWeapon`), buy bought one melee,
  loot fetched one. Now `wantOffHand` (`offHand == 2`, melee class 1H) + `offHandBaseScore`
  (second-best owned 1H, a stack >= 2 counts twice) run through keep (top-2 kept), buy
  (`BuyThresholds` APPENDED `wantOffHand`/`offHandBaseScore`; `PlanBuy` buys one more
  1H; the `[econ] bought plan` names it) and both loot sites (STOCKED, never into the
  right hand; Actuation pairs it). `usesShield`/`shieldUseless` exclude a dual wielder.
  `[equip] LOOT-*` prints `offHand=`/`offHandBase=`. Observable: a dual wielder ends a
  vendor visit still owning two one-handers and draws both next fight.
  **(3) STYLE-FACT PERKS NEVER MARGINAL — belt-and-braces.** THE ROOT CAUSE of "zero
  style votes" was a STALE deployed `MFO_Progression.esl` with 0 verdicts (every rank
  `no-verdict` → marginal → the allocator never spent on an equipment-deciding perk);
  the ESL is being redeployed separately. The DLL now promotes any rank whose
  conditions carry a style fact to effective at the catalog build (`stylePromotedRanks`
  in the `[prog] census` line: nonzero = stale/absent verdicts). Verdict table and
  generator untouched.
  **(4) MEO MASKED FAILURE.** `SocketGem`'s bool only means "queued"; MFO dropped it and
  logged `reconcile socket` before anything happened, and the deck log showed the same
  request re-issued 192× at ~1.2 s. Now every `SocketGem`/`UnsocketGem`/`MoveGems`
  return is logged (REFUSED warn on false) and `ReconcileLooseGems` has a per-actor
  stall detector: the same request 3 passes running with the empty count unchanged logs
  `[meo] reconcile STUCK ... -- see MEO.log [api] SocketGem` ONCE and backs off until
  the follower's inventory changes or 60 s (principle 9), then retries loudly. NOT a
  mask. `MEO_API.h` untouched. The wrong "no-op if no gems" comment at `AcquireEquip`
  corrected (uid != 0 = tracked, not gemmed).
  **Fable review of `b3ac577`:** ONE SEV-2 (the stocked second one-hander captured the
  right-hand primary's MEO gems via `AcquireEquip`'s same-role capture and Actuation's
  left-hand equip would have fired the move) — FIXED: no gem capture when `a_forceStock`;
  two SEV-4 (a backed-off socket reserved its gem and starved later worn items; the
  swap-out `UnsocketGem` had no stall gate) — FIXED (one shared `stallGate`, no reserve
  on back-off); one SEV-5 (STUCK is declared on the 3rd pass BEFORE issuing = 2 accepted
  issues, ~2.4 s; comment/warn/MAP text fixed to match the code). Three SEV-5 deferred
  to `Docs/REVIEW-BACKLOG.md` MFO-B24/B25/B26.
  **Fable round 2 on `5f814d5`:** SEV-2 — the no-reserve back-off let the tier-2
  swap-up unsocket a worn gem to make room for the refused one, and our own unsocket
  lifted the back-off (a self-driven ~5 s unsocket/re-socket loop) — FIXED: a stuck pick
  is `excluded` for that item and the slot re-picks; the swap-up skips excluded /
  backed-off gems; backed-off keys survive untouched passes. SEV-3 — `bestOffHand`
  always aliases `bestWeap`, so a dual wielder's PRIMARY upgrade was stocked (and, with
  the SEV-2 guard, its gems not carried) — FIXED: `forceStock` only for a TRUE second
  (`best == bestOffHand && best != bestWeap`). Two SEV-5 deferred: MFO-B27 (per-item
  progress signal delays detection), MFO-B28 (bought weapons never reach `AcquireEquip`,
  pre-existing).
- **Branch `fix/mfo-meo-no-loose-gems` (off `main` `e53230f`, no version bump) — pushed,
  CI green on its own tip, NOT merged, NOT deployed, awaiting its Fable review.**
  THE INVARIANT (marth 2026-09-14): "there should never be unequipped gems when there
  are free spaces on equipped items." Audit of `ReconcileLooseGems` (`native/MEOBridge.cpp`)
  against MEO's own socket rules, four fixes: **(a) the worn set** is now exactly what
  MEO's menu sockets (`IsSocketableArmorBase`/`IsSocketableWeaponBase`, MEO `plugin.cpp:2270-2326`:
  kHead/kHair/kBody/kHands/kAmulet/kRing/kCirclet/kFeet/kShield + the two hands, minus
  base-enchanted / unplayable / `MagicDisallowEnchanting` / unarmed / bound / tool
  weapons; kForearms/kCalves dropped) and skips a worn instance carrying a FOREIGN
  enchant — MEO's `SocketCapacity` returns 1 for ANY armor or weapon, so an ineligible
  piece reported an empty socket and either went STUCK or was stamped where MEO's menu
  cannot see it. **(b) the domain rule** honours MEO: a support gem fits only a
  DUAL-socket item holding no other support gem (a Focus picked for a single-socket ring
  was accepted, failed in MEO.log and went STUCK 60 s at a time); a socketed Conduit
  admits off-domain gems. **(e) capacity:** the pass-local stock is decremented only on
  a queued request; the false-return branch is a tripwire (today's MEO returns false only
  for a null actor, so the predicate mirror + `GemFits` are the only defence against a
  refused request and STUCK the only detector). **(f) the LEFTOVER line:** at the end of
  a pass every loose gem still in stock while a worn item still has an empty socket logs
  ONE `[meo] reconcile LEFTOVER <actor> <gem> x<n> -- <why>` (off-domain / stuck /
  capacity / support-limit / refused / duplicate-copy / minting / unclassified),
  rate-limited like STUCK; nothing is logged when no socket is open. (c) tier-1
  conservation and (d) the per-item stuck exclusion were verified correct on `64512aa`
  (trace in the branch report); tier-2 gem ORDERING, the gem CAPTURE rule, the stall
  detector's contract, threading and `MEO_API.h` unchanged. **Fable tier-3 on `1efa3e3`:**
  SEV-2 (tier 2 only) — a swap-up candidate admitted THROUGH the item's Conduit
  out-scored the Conduit, evicted it, and the pair cycled every ~2.4 s invisibly to the
  stall detector — FIXED: the candidate is judged against the item WITHOUT the evictee;
  SEV-4 — an identical dual-wield pair was deduped by BASE, so the second dagger's
  sockets were either deferred forever as "duplicate-copy" or invisible with no LEFTOVER
  line — FIXED: worn items are (base, hand xList) instances, the dup guard counts only
  unworn copies, one uid-0 request per base per pass. SEV-5s fixed: dead refused path
  documented as a tripwire, `support-limit` why, swap-pending gems not walked, `considered`
  set past the dup deferral. **Fable round 2 on `9dacc0e`: nothing above SEV-3, cycle
  ended.** Fixed anyway (same lines): the swap-up judges `hasConduit` from LANDED state
  only (a refused queued Conduit would have licensed an eviction for nothing), the
  `minting` text covers the twin instance, `swapPending` counts copies so the rest of a
  stack still gets its LEFTOVER line. Deferred: MFO-B33 (WARN vs INFO for off-domain /
  duplicate-copy / support-limit, marth's call), MFO-B34 (Conduit-eviction policy),
  MFO-B35 (the duplicate-copy deferral is redundant against MEO's in-place mint and
  starves a worn item while a spare is carried — SEV-4, plausible, pre-existing),
  MFO-B36 (swap-up does not reserve its candidate). MAP.md §7 MEOBridge carries the
  worn set with MEO's evidence.
- **Branch `fix/mfo-armor-class-score` (off `main` `69c5b3c`, no version bump) — pushed,
  CI status in the branch's own run, NOT merged, NOT deployed, awaiting its Fable review.**
  FIELD FINDING (Deck log on `69c5b3c`, Fable): "after respec the followers still wont
  stop wearing the wrong armor. One even equipped more heavy armor." Skills after respec
  were right (Adelinda Heavy 15 / Light 69, Cicero Heavy 20 / Light 77). ROOT CAUSE: MFO
  never un-wears anything and the engine's auto-equip (highest rating per slot,
  skill-blind) is the wearer; every MFO rated-armor compare was rating-vs-worn-rating
  with no class term (`ArmorIsBetter`, the `EquipBestOwnedGear` rated branch, the keep
  buckets, the redundant-inferior force-sell, the whole buy path — Cicero bought the
  heavy Falkreath Helmet 18 over light 13s because his head baseline was 0);
  `ArmorClassSuits` was the only skill read and a loot-side filter. `Docs/ENGINE_NOTES.md`
  §0.46. THE FIX: ONE judge `ArmorScore` (`native/Logistics_Loot.cpp`, declared
  `Logistics_internal.h`) = rating × `kArmorClassBias` (2.0, on the class of the higher
  BASE armor skill, exact tie → armor perk votes, else light) × `kArmorPerkBias` (1.25,
  on the class the perk votes lead — via the `g_styleMx` mirror); a BIAS, never a filter.
  Every rated-armor compare runs on it at once: `ArmorIsBetter`, `CarriesSlotArmorAtLeast`,
  `LootEquipment` / `LooseEquipmentQualifies` (via `EquipmentContext::armorPref`),
  `EquipBestOwnedGear` (now THE wear decision — highest-scored owned piece that beats the
  worn score → existing `AcquireEquip` `MainThread::Post`, #62), the keep buckets,
  the redundant-inferior force-sell (off-class worn piece is what sells), and buy
  (`TradeBridge::BuyThresholds` APPENDED `armorHeavyBias`/`armorLightBias`/
  `armorBaseScore[5]`; `PlanBuy` ranks by the shared `TradeBridge::ArmorScoreOf`).
  `MFO_Trade.psc` + the 10 natives untouched. New log lines: `[armor]` (per follower per
  {class, worn-set} change), `[equip] OWNED armor` (what over what, both scores),
  `[econ]` names offered/bought items, `[style]` prints `armor h/l/s`, passive
  `[armor-obs]` in `BeastHeadSink` for every rated-ARMO equip/unequip on a tracked
  follower (`Followers::IsTrackedFast`, zero new hooks). Default case: a follower whose
  skills and inventory are all one class orders identically to before (a uniform ×2
  on every compare). The field observable: Adelinda/Cicero swap into owned light pieces
  within a tick of idle, the `[armor]` line shows `class LIGHT`, and no `[econ] bought
  plan` names a heavy piece for them.
- **Branch `feat/mfo-dualwield-combat-pick` (rebased onto `main` `0b71616` 2026-09-14,
  no version bump) — pushed, CI on its own tip, NOT merged, NOT deployed. Fable tier-3
  on `f771399` came back with nothing above SEV-3; F1–F5 (SEV-3 carve-outs + SEV-4
  carve-out (b)) are FIXED in `1ac3c6b`, F6 is DECIDED by marth (below), F7–F9 are
  deferred to `Docs/REVIEW-BACKLOG.md` MFO-B19/B20/B21; round 2 on `1ac3c6b`: F-A/F-C/F-D
  FIXED in `4536ee0`, F-E/F-F deferred as MFO-B22/B23.** marth 2026-09-13: "both gaps
  are clear to fix right away" —
  the two consumers the perk-style branch reported but did not build. **GAP 1, the
  combat pick:** `Actuation.cpp EquipWeapon` now picks by `Logistics::WeaponScore(roles,
  w)` with `roles = ComputeWeaponRoles(actor, g_followers[id])` — the SAME decision the
  loot judge, keep buckets and buy planner share — so a follower fights with what they
  are perked for (`Actuation.cpp` gained its first non-Logistics include,
  `Logistics_internal.h`; `WeaponScore` is not in `Logistics.h`). Default case is
  byte-identical: no votes → the same `>=` last-equal-wins loop on integer damage. The
  melee class is not a filter (the pick spans 1H+2H as it always did). **GAP 2, dual
  wield by perks:** `WeaponRoles::offHand == 2` → the best second one-hander (same
  score; the right hand's only copy excluded, two copies of one form allowed) is
  FORCE-HELD in the LEFT hand (`EquipLeftHeld`, `Loadout::LeftHandSlot()` made
  public); `== 1` → the best shield, plain-equipped; `== 0` → nothing. A satisfied-lap
  TOP-UP (right already holds a one-hander, left empty, 5 s cadence) refills the left
  once a cast that took it lapses. The ledger value is now `ForcedHold{right,left}`;
  **FWPN co-save layout UNCHANGED v1** (a dual hold writes two pairs, the loader always
  released by object). A live cast claim/lock on the left WINS: `CastOn`'s
  commitPreempt and `ReconcileForcedWeapon` call `YieldForcedLeftHand`, which drops
  only the left hold. `MFO_MeleeStyle` CSTY DATA = `1|4` (`kAllowDualWielding`);
  `out/MFO.esp` regenerated, exactly ONE byte changed (offset 6743, `0x01→0x05`),
  `tools/audit_esp.py` PASS. All left-hand writes gated on `bWeaponStyleControl`.
  Strong bias, not exclusion; no overhaul assumed. **Shed interaction traced
  2026-09-14, no fight** (the OOC release of both hands precedes `ServiceFollower`
  and the shed's 3 s post-battle dwell; MAP.md §2 "COMBAT PICK + DUAL WIELD BY
  PERKS"). **The Fable fixes (`1ac3c6b`):** F1 — the left-hand yield moved out of
  `CastOn`'s commitPreempt (it ran ahead of transparent refusals and erased the
  top-up's rate limit, so a refused cast flickered the left hand weapon↔spell per
  lap) INTO `Loadout::Prepare`, immediately before its `EquipSpell`, via a
  `LeftHandYield` function-pointer parameter, and the yield now re-stamps the 5 s
  top-up FLOOR instead of erasing it. F2 — `Prepare` books no gear debt for MFO's
  own hold (the yield's `true` return nulls `willDisplaceLeft`) and `RestoreOne`
  repays a displaced left-hand WEAPON into the LEFT slot. F3 — both shield equips
  posted to the main thread (`EquipShieldOnMain`, #62). F4 — every left-hand
  unequip names `LeftHandSlot()` (CoLoad picks it from the live hands) and a
  next-frame `[hold] <id>: left readback = <form|none>` line follows every yield/
  release. F5 — the satisfied-lap top-up is transparent again (no suppression
  window, no `lastFired`, no `NoteCombatFire`). **Round 2 (`4536ee0`, Fable on
  `1ac3c6b`):** F-A — no left WEAPON hold is placed while a LEFT gear debt is open
  (new `Loadout::OwesLeft`, gating the top-up and the pick path; a hold over an
  unpaid debt could never be settled by the AI and `Prepare`'s debt gate would
  Debounce every later cast, heals dead until combat end); with that, F-B's
  repay-under-lock at combat end / dismissal has no remaining writer. F-C — the
  `[hold]` readback is double-posted (one full frame after the follower's update
  drains the queued unequip), so "weapon" in that line means the lock survived,
  not a stale read. F-D — two stale comments corrected. F-E/F-F deferred to
  REVIEW-BACKLOG MFO-B22/B23. **DECIDED (marth 2026-09-14, F6),
  verbatim: "for F6 the weapon should always yield to a spell on left hand."** A
  force-held left weapon ALWAYS yields to any spell that needs the left hand, heals
  included; the weapon↔spell churn at cast cadence on a dual-wielder (heals are
  left-only, `WeaponHandExposure` steers casts left while a hold exists) is accepted
  by design. No right-hand cast preference and no "dual-wielder does not cast" rule
  may be added for it. **NOT field-verified — the first dual-wield field run must
  read the `[hold]` readback lines:** (1) whether a slot-named force-unequip clears
  the left prevent-removal lock (no precedent in the codebase for unequipping a
  left-hand WEAPON; if the engine resolves an either-hand weapon to the right, the
  left lock survives every release and the hand can never take a spell); (2) a
  same-form count≥2 dual hold writes two identical FWPN pairs and which INSTANCE each
  unequip clears is unverified; (3) whether the AI actually attacks with the left
  weapon. **KNOWN GAP (open, other agent's files):** the economy keep buckets keep
  ONE 1H form, so a DIFFERENT second one-hander SELLS at the next vendor, and loot
  never FETCHES a second one-hander — the left hand only pairs what the pack already
  holds. **CSTY `kAllowDualWielding` EXPOSURE: CLOSED (marth 2026-10-27, "perk/class gated", branch `fix/mfo-dualwield-gate`, awaiting field):** `MFO_MeleeStyle` (`0x833`) is applied only to a follower whose perks vote dual wield (`offHand == 2`); every other forced-melee follower gets `MFO_MeleeSingleStyle` (`0x916`, DATA 1). Look for `[wstyle] ... single-weapon` vs `dual-wield allowed (perks)` in the OWNED/HANDOFF lines.
- **Branch `feat/mfo-shed-fists-rule` (off `feat/mfo-progression-strict-points-perk-style`
  `4a62688`, no version bump) — pushed, CI status in the branch's own run, NOT merged,
  NOT deployed, awaiting its tier-3 Fable review.** The LoreRim 2026-09-12 shed bug:
  `ShedOffRoleWeapon`'s `inRole` returned `true` for the engine's Unarmed record
  (`0x1F4`, `WepClass::Other`), so fists alone satisfied the never-disarm guard and the
  shed dropped a follower's ONLY real weapon (Cosnach, two-handed by skill, sole
  weapon an Iron Mace). marth's rule: fists are never valid for fighting unless the
  Progression add-on is installed AND unarmed perks were selected via progression.
  Now `inRole` returns `fistsValid = Progression::Get().built && votes.unarmed > 0`
  for `Other`; the vote is the new `StyleVotes::unarmed`, counted off MFO's OWN
  allocation record (`ProgAllocator::g_prog`, enrolled records, main thread — a
  commented, deliberate component-1→2 include in `Progression.cpp`), from the new
  `PerkStyleFacts::unarmed` (`ReadStyleFacts`: a `GetEquippedItemType` test on either
  hand admitting code 0 only, no hand requiring a weapon, no weapon keyword on the same
  list, OR an ability effect whose primary AV is `kUnarmedDamage` — vanilla Fists of
  Steel, measured off Skyrim.esm `MGEF 0x10C4E6` primaryAV 35; Skyrim.esm has NO
  hand-to-hand KYWD — checked). Flows through the existing
  `g_styleMirror` untouched. `[shed] <id>: fists <valid|not valid> (progression=<y/n>,
  unarmed perks=<n>)` once per change per follower. Default case: the only changed
  outcome is "one off-role weapon and nothing else" — DROPPED before, KEPT now.
- **Branch `feat/mfo-progression-strict-points-perk-style` (off v2.0.6 `941ddb1`,
  no version bump) — pushed, CI status in the branch's own run, NOT merged, NOT
  deployed, awaiting its tier-3 Fable review.** Two marth asks (2026-09-13):
  (A, tightened by marth to A′/A″) **every skill point is permanent once placed** —
  `SkillAlloc::autoPoints` (PRGN **v7**) + `manualPoints` are accumulators with two
  writers each (the placing step / `Respec`; invariant #81); `RecomputeSkills` grants
  only PENDING levels by the weights of that moment and never re-splits; Respec
  returns ALL points (perks + every auto/manual skill point, the level ledger to
  zero) — re-spent by the class under auto or pooled for the player under manual;
  sibling dominance reads BASE SKILLS ONLY. v6 saves migrate with today's applied
  values frozen, and every v6-born follower carries ONE free respec (`freeRespec`,
  v7; the Board's respec cost text + confirm popup read it from the snapshot row
  and show "free (one time)", 2026-09-14). (B′) **native
  catalog perks are stripped at enrollment** and on the
  first active poll of an unstripped follower, recorded in the v7 co-save
  (`strippedPerks`; the strip is per-session — re-run on every load), NEVER restored while enrolled (marth: "a clean
  restore when it's uninstalled" — public `ProgAllocator::RestoreNativePerks`, no
  caller yet), never refunded, each strip logged — the strip set is exactly the
  catalog the Board draws (all 18 trees, not per class); also fixes "engine gives
  rank 1, rank 2 inaccessible" (`GateNextRank` native-freeze). (UNENROLL) the T#78
  per-follower toggle now gates progression too: unchecked = no actor writes, state
  kept and saved, levels still accrue; re-checked = re-strip + reapply + the
  accumulator grants the back debt (skill + perk points only, rapport untouched);
  (B) **weapon/armor style by perks** — the existing classifier
  (`Progression::WalkPerkEntries` + the frozen catalog) gained mechanical STYLE
  FACTS off each entry's own conditions (weapon/armor vocabulary keywords by
  editor-id, `GetEquippedItemType(LEFT)` dual-wield / shield signatures; no overhaul
  assumed), `TallyStyleVotes` (main thread) counts owned ranks per kind, and
  `Logistics::ComputeWeaponRoles` turns the leading kind(s) inside the skill-chosen
  melee class into `WeaponRoles::preferKinds` → one shared `WeaponScore` (damage ×
  1.5 for a preferred kind) used by the loot judge, the economy keep buckets and
  the buy planner; `ArmorClassSuits` breaks an exact heavy/light skill tie by perk
  votes. Worker reads go through a `MainThread::Post`-refreshed mirror
  (`g_styleMirror`, 10 s). **Not consumers yet (reported, not built):** the combat
  equip in `Actuation.cpp EquipWeapon` (outside the boundary — still raw max damage
  across both melee classes), bow vs crossbow (no perk record distinguishes them),
  and actual dual wielding (needs a dual-wield-allowing CSTY + a left-hand equip;
  `WeaponRoles::offHand` is detected and logged only). Inert without the
  progression addon (no catalog → no votes → today's behaviour). Details: MAP.md §4
  "WEAPON / ARMOR STYLE BY PERKS" + §5 "STRICT POINTS".
- **Branch `feat/mfo-1.5.97-input-path` (v2.0.6) — pushed, CI-green, NOT merged, NOT
  deployed, NOT Fable-reviewed (reviews DEFERRED at marth's weekly token limit).**
  First task of the Skyrim 1.5.97 support pass. `Board::InstallInputHook` now has a
  SECOND gated branch for 1.5.97 alongside 1.6.1170, so the Field Kit overlay
  CONSUMES input on SE instead of only observing it (the sink + `ControlMap` path
  cannot stop what the control flags do not cover, which is why Favorites opened on
  d-pad up). Derived and verified against the SteamStub-unpacked 1.5.97 exe and
  `version-1-5-97-0.bin`: id `67315` -> RVA `0xC150B0` =
  `BSInputDeviceManager::PollInputDevices`, whose body is instruction-for-instruction
  the AE body, whose four calls sit at the same `+0x53/+0x5B/+0x7B/+0x87`, whose
  first two land on `0x140C11600` / `0x140C10860` — the exact addresses pinned
  CommonLib's own source comment names for the ControlMap mapping pass and
  `Rumble::Update` — and whose `+0x7B` is a whole 5-byte `E8 rel32` entered with
  `rcx` = the manager and `rdx` = a caller STACK SLOT. The 1.6.1170 path is
  behaviourally untouched. 1.7.x and VR are unchanged (sink path / refused).
  Full derivation in the `InstallInputHook` comment and `MAP.md`.
- **Branch `fix/mfo-heal-recognition` (v2.0.5) — pushed, CI-green, NOT merged, NOT
  deployed, NOT Fable-reviewed.** Two heal defects from the 2026-09-09 deck logs:
  (1) a heal the engine was actively CASTING was re-pointed by another heal rule
  17 ms into the cast, so APMF then denied the spell it had been steering — fixed
  by the F12 in-flight hold in `ComposedCast::Try` (reuses
  `Actuation::CastInFlightOnHand`, bounded by `APMFBridge::kHealCastTtlMs`);
  (2) out of combat the APMF claim path cannot deliver at all (every cast seat is a
  vfunc on `CombatMagicCaster`/`CombatController`, which does not exist OOC), so the
  claim stood for 2+ minutes with zero seat traffic and the heal never landed —
  fixed by gating `CastTargetDirect`'s claim on
  `GetActorRuntimeData().combatController`, restoring marth's "OOC concentration
  always uses the known working force" ruling. **In combat nothing changed.**
  Its deferred review, and the three uncertainties the author flagged, are recorded
  in `Docs/REVIEW-BACKLOG.md` under PENDING FABLE REVIEW.

### TODO (marth 2026-09-14): ranged kind by perks + AMMO — bow vs crossbow vs modded ranged (guns)
marth: "bow vs crossbow vs any added ranged option, keeping ammo in mind for ranged, if out of
bolts a bow is better than nothing, etc. But certain lists may have guns too so it needs to be a
capable addition of code." Not started; after the armor + dual-wield field cycle. Shape: the ranged
pick gets the same perk-style bias as `preferKinds` PLUS an ammo term (a ranged weapon with no
compatible ammo in the pack scores below any that has ammo, and below nothing only if none has
ammo); ranged kinds and ammo matching are DATA-DRIVEN from the WEAP record (animation type,
`WeapType*` keywords, bound ammo), never a bow/crossbow enum, so modded guns and ammo work;
loot/buy fetch the ammo the CHOSEN weapon needs. Sites: `ComputeWeaponRoles`/`WeaponScore`,
the Actuation ranged branch, `ReadStyleFacts`, the arrows/bolts loot rules.

## ▶ YOU ARE HERE (2026-09-07)

**Shipped:** `main` is **v2.0.1** plus the 2026-09-07 fix wave and the doc-coherence
pass (check `git log --oneline -1 main` for the exact head rather than trusting a sha
written here — this line has already gone stale twice).
v2.0.1 is a beta prerelease and **requires Harbinger (APMF) v0.9.1**; the next cut will
need a newer APMF (see "What is still unmerged" below). Everything under the "HISTORY"
line further down is an append-only ledger, kept for the reasoning trail; it is NOT
current.

**Landed on `main` 2026-09-07, after the field session and NOT yet field-tested:**
`refactor/board-split` (Board.cpp 2577 → 1346, the Field Kit panel moved to
`native/Board_FieldKit.cpp`; the 2500-line cap holds again),
`fix/mfo-loot-travel-client` (the QUIET HOLD bypass is now observation-gated on
`legEngaged`, plus the `TRAVEL PKG ENGAGED/NOT ENGAGED/DISPLACED` and
`DEADLINE EXPIRED` diagnostics), `fix/mfo-heal-slot-and-proxy` (F1 heal-slot lock →
`ComposedCast::TryResult::Held`; F4 live proxy re-read), the `APMF_API.h` mirror, and
`fix/mfo-no-decline-fallback` (`TryResult` widened to four states; an APMF REFUSAL now
FAILS CLOSED instead of falling through to the legacy hybrid). **All of it is
code-complete and CI-green; none of it has been in the game yet.**

**Deployed pair that produced the 2026-09-06 field logs** (tag `deployed/mfo-2026-09-06`):
MFO.dll `843490ac` (MFO `aae6df64`) + APMF.dll `84872e0d` (APMF `69c57bde`). Shared
`APMF_API.h` md5 `f3840a29361ed8f94f8c837cf61d89d0`, verified identical in both repos.
Field-test instance: **Tuxbornrc1** on the deck
(`/home/deck/Games/Tuxbornrc1/overwrite/SKSE/Plugins/MFO.log`, plus `APMF.log` beside it).

### The 2026-09-06 field session, in two lines each

- **HEALS — `Docs/DIAG-2026-09-06-deny-heal-failures.md` (RC1-RC7 + a 14-row cast-facet
  deny audit P1-P14).** Headline: the gates hold, but the actor is HALF-CLAIMED and
  periodically UNCLAIMED. **1 heal landed in ~15 attempts** (RC1: two heal rules thrash
  MFO's single heal slot every 1-3 s, each swap releasing the claim before the engine's
  ~2.5 s equip+charge finishes). A claim covers ONE HAND, so the other hand stays the
  AI's (RC3), and every claim hard-expires at 6 s unrenewed, leaving a 0.3-1.2 s
  unclaimed gap every 6 s (RC2). Offense casting through APMF **WORKS** (17 animated
  fires). Most `[cfc]` offense warnings are FALSE ALARMS (RC7: a 2 s grace against a
  2.5 s real latency, and it reports watch age not claim age).
- **LOOT TRAVEL — `Docs/DIAG-2026-09-06-loot-travel.md`.** **0 of 6 dispatches engaged
  the travel package.** RC#1: both dispatch-time nudges run BEFORE the claim is
  published, so APMF's 0x49 hook is never consulted in the window that matters. Its §2
  also settles the 0x49 question properly: the hook redirects **only when nudged with a
  published claim**; the engine's own cadence contributed ZERO of the 16 wins. Its §6
  carries the CORRECTED pass criterion — the old `[ch.9-redirect]`-within-one-frame test
  is WRONG (it dedups on transition) and must not be used.

### 2026-10-14 -- `fix/mfo-jewelry-all` (NOT merged): every follower now picks a ring and an amulet
The declaration (`logistics/EquipAuthority.cpp` `ChooseJewelry`) names the most useful carried ring/amulet instance for ANY follower, not just mages (marth: "Followers don't seem to consider jewelry slots"). With MEO an empty ring/amulet is worn as a gem host. The sell keep set protects the chosen pieces. Since 2026-10-18 (APMF ABI v25, header mirrored) the ring and amulet entries name the CHOSEN copy by its ExtraUniqueID when the connected Harbinger is v25+ and the copy has a uid, so a gemmed or empty-socketable copy is worn rather than another copy of the same base (an older Harbinger: base form, as before). Hand entries never carry a uid. The legacy APMF-absent path is unchanged. NEEDS LOCAL (Deck): a non-mage with an enchanted ring in his pack after a cell load; an MEO follower with an empty ring.

### What is merged but UNRELEASED

| repo | branch | what it fixes | state |
|---|---|---|---|
| APMF | `fix/apmf-offerpackage-nudge-ordering` (head `8daa27f`, a `docs(status)` commit; the nudge fix itself is `3b9b29c`/`e27e22a`) | Publish/drain BEFORE the 0x49 nudge (loot DIAG RC#1's other half) | **merged to APMF `main`**, in NO release tag |
| APMF | `fix/apmf-claim-renew-denyhand-spellsteer` (`ed637fe`, 10:08 PDT) | F2 TTL renew, F3 deny-hand, F5 spell steer, F6 log throttle | **merged to APMF `main`**, in NO release tag |

**v2.0.2 will require a NEWER APMF RELEASE than v0.9.1.** Both APMF branches are on
APMF `main`, but **neither is in a tagged release** — `git tag --contains ed637fe` is
empty and the newest tag `v0.9.2` (2026-09-06) predates both. MFO ships against a
release, not against APMF `main`.
**F2 is still NOT done end to end:** APMF's `ApplyRepoint` renews on APMF `main`, but
**MFO never Repoints a `kIntent_Cast` claim** (`APMFBridge.h:670` — ⚠ only THAT clause is still true; `:672-673` right below it is STALE and needs its own comment-only fix; the unchanged fast
path `APMFBridge.cpp:346-397` performs no renew), so nothing asks it to. The 6 s claim
still hard-expires (`ENGINE_NOTES` §0.45). **Do not describe F2 as done.** F1 and F4
ARE done.

**2026-11-09, `feat/inherit-perks-census` (NOT merged, ClickUp 86e3eevgz C0+C1):** hidden player-only perk
census, LOG-ONLY (`[inherit-census]`, INI `bInheritPerkCensus`, default 1). Discovers the perks the player
holds that are in no actor-value perk tree and classifies them; copies nothing to any follower. C0 commits
`tools/entrypoint_census/` and the player-only entry-point table (ENGINE_NOTES 0.54). In-game test T1 pending.

**2026-11-11, `feat/g2-hide-layer1` (NOT merged, NOT field-run, card G2 Layer 1):** hide-when-unseen with NO engine seat. The foe's own combat-group record of the follower is READ (`iaus/Hide.cpp`) into the IAUS gather; a Sneak-family hold row and a blow-from-stealth boost use it; passive `[stealth-probe]` lines (INI `[Debug] bStealthProbe`, default 0) log the follower's detection inputs (P1), each foe's view of him (P2) and every sneak hit with the Q87 per-weapon aggregate (P3). `bSneakInCombat` stays default OFF, so none of it acts in combat until the P1 field check flips it. In-game steps: `Docs/research/2026-11/class-build-plan.md` card G2.

### 2026-11-17 -- `fix/cast-stutter` (NOT merged, NOT field-run): Jesper's "spell stuttering", code half

Diagnosis: `agentlogs/diag-stutter-1117f.md`. Four bounds, each a row in the one IAUS tuning table (placeholders, game only until the sim mirror): an offense claim on a foe unseen
past `t.occClaimRelease` (4 s) is released loudly and the pair held off (a ~75 s double-hand lock in the field); a heal on an unseen recipient likewise (`HealOccludedBound`, the
two 14 s Charged heals behind a STAT); an approach ended ENGINE DROPPED is retried after `t.offApproachBackoff` (6 s) instead of blocked for the fight; heal claims keep their
recipient to the shared radius + `t.sharedRadiusMargin` (300), one shared reader for picker and maintainer; no preempt within `t.preemptSettle` (0.25 s) of a fire, and no
boundary preempt of a non-heal incumbent by a non-heal asker. Harbinger asks (not done here): self Frost Cloak never charges (ClickUp 1dfcuabdb2u?), OOC substrate Candlelight
15/16 closed-unfired. Sim mirror items (tools/iaus_sim untouched): the four new scalars, the occluded-claim release in the sim's claim model. Buff churn tuning knobs left alone: `t.momentum`, `t.preempt`, `t.softCd`.

### Next actions

1. Cut the APMF release that carries `ed637fe` + `8daa27f` (both are already on APMF
   `main`; neither is tagged), and add the MFO-side cast-claim heartbeat that F2 needs
   to mean anything.
2. Deploy the pair together (one deck cycle — see memory `stack-tests-reduce-reboot-churn`).
   The whole 2026-09-07 MFO wave is untested in game, so this is its first field cycle too.
3. Test against the pass criteria in loot DIAG §6 and heal DIAG §2 (F1..F7 order).
4. Grep the deck logs for: `[ch.9-nudge] ... curPkg now 0x<pkg>` equal to the claim form;
   `TRAVEL PKG ENGAGED` on a dispatch with no `TRAVEL PKG NOT ENGAGED`;
   `[cfc]` warnings only where a claim genuinely produced no cast; and
   `[apmf] … APMF REFUSED the … claim` — a refusal is now a fail-closed bug to fix in
   APMF, never a silent degrade.

### Still UNKNOWN after 2026-09-06 (do not close these by assumption)

- Heal DIAG RC1: why one concentration start ended within a second is UNKNOWN.
- Loot DIAG §5 items 1-3 remain open.
- The 6 s cast-claim TTL is still not renewed end to end (F2): APMF `main` renews, but
  it is in no release AND MFO never Repoints, so the recurring 0.3-1.2 s unclaimed gap
  is open. `ENGINE_NOTES` §0.45.
- ~~`Board.cpp` breaches the 2500-line HARD RULE~~ — **RESOLVED 2026-09-07** by
  `refactor/board-split` (2577 → 1346 + `Board_FieldKit.cpp` 1135). Not field-tested.
- ~~The cast path's decline-fallback on a REFUSED `ClaimOffenseCast`~~ — **RESOLVED
  2026-09-07** by `fix/mfo-no-decline-fallback`: a refusal now returns
  `{FailedSkill, "APMF refused the … claim", transparent}` and logs
  `[apmf] … APMF REFUSED …`; nothing routes around APMF into the legacy hybrid. The
  APMF-ABSENT degrade is untouched. Not field-tested.

---

## HISTORY — append-only ledger below this line (NOT current)

*Everything from here to the v2.0.1 section is dated history, kept for the reasoning
trail. Several `▶ IN FLIGHT` blocks below describe branches that have since SHIPPED or
been retired: `feat/forced-cast` (its CFC/CastBounds work shipped inside v2.0.1),
`feat/apmf-cast` (shipped as v2.0.0), `perf/loot-stall-econ-pass` (shipped as v1.1.4).
Read them as "how we got here", never as "what is in flight".*

> **▶ IN FLIGHT (2026-09-04, branch `feat/forced-cast`, NOT merged, NOT pushed —
> CI status UNVERIFIED, built locally only): the Composed Forced Cast (CFC)
> rework.** New executor `ComposedCast::Try` (`native/ComposedCast.{h,cpp}`)
> replaces the deleted `Packages::HealAnimFill` package-substitution heal route at
> both `Actuation_Direct.cpp` call sites (`CastSelfDirect`/`CastTargetDirect`). It
> composes an APMF cast-execution claim (`kIntent_Cast`, APMF ABI bumped 4→5,
> `APMFBridge::ClaimCast`/`ReleaseCast`/`IsCastClaimActive`), a new `CastBounds`
> registration, the one trigger seam `DriveObservedCast`, and a restore/degrade
> path. **THE HARD-ABORT FIX (§2, ENGINE_NOTES §0.40, INVARIANTS #76):**
> `CasterConsent::ConcUnboundedDeny` was hard-aborting an MFO-executed
> concentration cast at `iCastControl` Exact whenever it did not come through the
> one legacy alias-package stream (`Packages::StreamLive`) — the deck HARD-ABORT
> of `0002F3B8`/`FF001BA4`. New file `native/CastBounds.{h,cpp}` (lock-free 8-slot
> registry, `Arm`/`Disarm`/`Live`/`Reset`) generalizes that one-slot contract; three
> `CasterConsent.cpp` sites now early-pass a `CastBounds`-registered cast
> (`ConcUnboundedDeny`, the `CheckStartCast` thunk, `CheckCastThunk`/0x0A). **THE
> TRIGGER IS NOT BUILT.** `DriveObservedCast` (`ComposedCast.cpp`) is a stub that
> always returns `kNotImplemented`, so `ComposedCast::Try` always degrades to the
> existing `kInstant` heal — the whole executor is runtime-inert today, even with
> the (repurposed) `bHealAnimPackage` toggle ON. The spec's original guessed
> trigger (`RE::TESActionData::Process` + `ActionRightAttack`/`Release` + four
> `BGSAction` FormIDs) was explicitly NOT built (steering call, marth-approved) —
> the trigger is OBSERVE-AND-REPLICATE instead: a parallel APMF passive observer at
> the 0xAD seat will capture the engine's real NPC full-animation cast sequence
> from a deck cycle, and `DriveObservedCast` will replicate it. **DELETIONS DONE:**
> `Packages::HealAnimFill`/`HealAnimHolds`/`HealAnimEvictIf`/`g_healAnimMap` +
> the two UseMagic PACKs (`Forms.h` `0x83B`/`0x83C`, now `_RETIRED`, reserved
> forever per #41) + `make_apmf_heal_packages()` in `MFO_GenerateESP.py`.
> **`feat/heal-anim-proxy` is SHELVED** (tag `archive/heal-anim-proxy-2026-09-04`),
> not merged. **`CastBounds::Arm` has exactly ONE caller today, `ComposedCast::Try`
> — this is BY DESIGN, not a gap.** `ConcProxy`'s plain `kInstant`
> `CastSpellImmediate` direct force skips the `MagicCaster` state machine entirely
> (ENGINE_NOTES §0.13) and so never reaches the hooked `CheckStartCast`/`CheckCast`
> thunks at all — it has SHIPPED and heals correctly at `iCastControl` Exact with
> no HARD-ABORT. The deck HARD-ABORT (`0002F3B8`/`FF001BA4`) was specific to the
> AI-DELIBERATED heal-anim PACKAGE build (the shelved `feat/heal-anim-proxy`),
> never the plain kInstant path. `ComposedCast`'s future hand cast is the one
> MFO-driven cast that WILL deliberate through the real state machine, so it is
> correctly the only path that needs the bound. **NEXT: field-test at Exact to
> confirm the HARD-ABORT is gone for the ComposedCast/legacy-package paths, then
> resume the CFC trigger once the APMF observer's captured sequence lands.** See
> `Docs/CAST-DELIVERY.md` "COMPOSED FORCED CAST (CFC)", `Docs/ENGINE_NOTES.md`
> §0.40, `Docs/INVARIANTS.md` #76, `MAP.md`'s `CastBounds.cpp`/`ComposedCast.cpp`
> entries.
>
> **✅ v1.1.4 SHIPPED (GitHub):** https://github.com/marthofdoom/MFO/releases/tag/v1.1.4 — `MFO-v1.1.4.zip` (main file only; progression add-on UNCHANGED from v1.1.3, no ESP/ESL touched). Commit `4d7ec03`, DLL `286e2452`, ESP `a3a003a7` (unchanged since v1.1.2), CI `33574059247`. Contents = the loot perf + stall pass ([[loot-multiminute-stall-navmesh-sticky]]): off-navmesh false-positives no longer 5-min-sticky-poison reachable loot; a path-failed BODY grows its in-place grab radius to 600u and is hoovered from range; failed targets sort LAST (not abandoned); sticky 5min→60s; drain-all-in-reach per tick (StripCorpse); kArrivalDist 160→200; batchLinger 4→1.5s; econ cooldowns 6/20/20s→2/8/12s. **FIELD-TESTED on Tuxborn before the cut** (native tree of DLL `3e060894`, identical to the release): off-navmesh refs resolved in <1min, ZERO `STICKY-unreachable` all session, loots succeeding, no new errors. **DEFERRED to next release:** excursion-slot bump (ESP-alias-bound, kept 4) + the range-grab-on-external-hold one-liner (Cicero package-lock loot; untested; `Logistics.cpp:957` add `NotePathFail`). **▶ NEXUS = marth's manual step** (v1.1.4 zip + CHANGELOG v1.1.4 block). **NEW WORK (both in design, see memories):** APMF — "AI Package Management Framework", a SEPARATE repo (`Projects/ai-package-management-framework/`, deep-hook AI-control broker via `Actor::Update` 0xAD; its `design.md` is authoritative; marth wants the GH repo public + README next) + the loot-selection expansion (potion/misc submenus + "valuables" value/weight loot-to-sell).
>
> **v1.1.3 SHIPPED (GitHub):** https://github.com/marthofdoom/MFO/releases/tag/v1.1.3 — tag pushed, `MFO-v1.1.3.zip` + `MFO-Progression-Addon-v1.1.3.zip` (updated 12597b ESL w/ the verdicts sub-FLST) attached. Commit `fc05931`, DLL `3bf46209`, CI `33471410623`. Contents (the post-v1.1.2 batch): (1) per-follower MFO enable/disable toggle (Followers-tab first-column checkbox, co-save FLWR v4→v5, releases held state on OFF); (2) residual #5 — perk-effectiveness verdicts became add-on ESL DATA (`g_verdicts` from manifest, -1 default, DLL holds zero verdicts; `WalkPerkEntries` = the general primitive); (3) #7 loot travel-pkg back-off; (4) LoS — inert OOC cast wall-gate seeded (`Want()`) + MFO's own raycast for cloth tents + height/stairs sampling. **FIELD-TESTED CLEAN on Tuxborn (`Tuxbornrc1`, the CURRENT test list — [[current-test-list-is-tuxborn-on-deck]]):** ~2hr session on the batch DLL, no CTD/error, all four features observed working (#7 strike back-off, `[los]` gate + fail-open fallback, `[hms-diag]` progression classify off the new ESL). **▶ NEXUS = marth's manual step:** upload the two v1.1.3 zips + paste the CHANGELOG v1.1.3 block; description bbcode still pending live-page text ([[bbcode-from-current-nexus-text]]). **3 CommonLibSSE-NG PRs OPEN** (#107 StartCombat, #108 ExtraDataList ctor, #109 SendInventoryUpdateMessage) against CharmedBaryon/CommonLibSSE-NG ([[commonlib-upstream-prs-coverage]]) — stay on CharmedBaryon, po3/dev is a NO-GO (per-runtime build-time model, breaks our single-binary NG design). **🔴 DEFERRED (marth "we defer this work"): 1.7.104 multi-version crash support** ([[multiversion-crash-root-causes]]) — the ecosystem is mid-churn (Steam label "1.7.99" = exe 1.7.104; Address Library/CommonLib catching up). Root causes found: overlay call-site trampolines (hardcoded offsets, 1.6.1170-only — the live 1.5.x/1.7.x crash) + `GetObject<T>` AE-offset poison (`Loadout.cpp:64`, gated off SE). Overlay VTABLE-rewrite (offset-free, the durable fix) is FULLY IMPLEMENTED but shelved on branch `worktree-agent-aae40b089815622ee` (not merged). Both game binaries saved under `binaries/` (gitignored) for a future diff. Resume plan in the memory. **Next threads (marth's pick): cut a version from the unreleased batch after field test / town update / assassin / resume 1.7.104 once upstream settles.**
>
> **Latest public:** v1.0.67 (https://github.com/marthofdoom/MFO/releases/tag/v1.0.67). **v1.0.68 = DEV BUILD ONLY, NOT RELEASED** — cut to `releases/v1.0.68/` (DLL `050b1c0c`, from green CI `32918264688`, commit ~`816521a` on main), local tag `v1.0.68` **NOT pushed, NOT published** (marth: "not a release"). Deployed to Tuxborn + custom-modlist (`050b1c0c`) for continued ECONOMY field-testing. Its economy is solid + tested (buy/sell autonomy, mage wardrobe by base value, role-aware shields on loot/buy/keep, gem conservation reconcile + "MEO Aware Followers" toggle, faster shopping, SOURCE-based signature-gear detection, Circlet-of-Light apparel blacklist, sell-worn-redundant convergence, `[sell]` diagnostic kept).
>
> **🚧 RELEASE BLOCKER = HMS.** HMS only REDISTRIBUTES the engine's per-level award, so it works for LEVELING/autocalc followers (Auri Ranged → all into Stamina, CONFIRMED) but does NOTHING for FIXED-STAT NPCs (Jesper) and reads the class from the PROGRESSION add-on, not the base Gambit tab. marth: **no public release until HMS is fixed.** See [[hms-v2-base-feature-and-fixed-stat-grant]].
>
> **▶ CURRENT DIRECTION (marth 2026-08-26): do v1.1 (the add-on-architecture blocker) FIRST**, HMS folded in. Full plan: `Docs/V1.1-ADDON-ARCHITECTURE-PLAN.md` (10 chunks, each CI-green + separately reviewable + low-token, one at a time, documented as we go; progression stays functional throughout). Three required outcomes: full removal of progression from the DLL, Vortex fix (self-contained manifest, NO MFO.esp master), progression add-on as the reference example. See [[addon-architecture-general-api-self-declarative]]. **PHASE 0 DONE (2026-08-26) — `Docs/ADDON-API-DESIGN.md` written, awaiting marth's approval.** Audit headline: the strangler is ALREADY ~70% done — discovery + class defs + the whole economy are already manifest-declared by editor-id suffix (no fixed IDs). Residual C++-baked design = 4 values (HMS ratios, `kEntryPoints[92]`, skill-name list, board tab + view contract). **Both open calls resolved with evidence in the doc:** manifest = ESL records (already is); Vortex fix = swap discovery off the MFO.esp `g_addonSentinel 0x803` reference to an editor-id suffix match (one place) → no MFO.esp master. Order = thin-API-slice (`GetBaseClass`/`Get/SetHMS`/`MeasureEngineVitalAward`) → **HMS base-feature + class-read fix (unblocks the blocker)** → fixed-stat grant → then bulk generalization. HMS crux confirmed: it reads add-on `clsId` (0/wrong when ESL didn't resolve), must re-root on base `combatClassOverride` (State.h:82). **Phase 0 APPROVED (no-host-default governing rule + host-provided board-tab creation). Phase 1a MERGED** (run 32932287929, sha f8df9494): seeded the general follower API in `MFO::Followers::` (`Get/SetBaseClass`, `Get/SetFollowerHMS`, `MeasureEngineVitalAward`), all sites byte-identical. **Phase 2 (unblock B) MERGED (2026-08-26, CI-green run 32938446204, sha fdec7008): ROOT CAUSE = GLOB editor-ids are discarded at runtime, so `ClassDef::stance` (matched by `_Stance` editor-id suffix) always parses 0 → HMS skipped + `SetClass` wrote `combatClassOverride=0` (Auto) → melee. Fix: HMS stance now from `Followers::GetBaseClass` (base Gambit class); `SetClass` stops clobbering the base class (Gambit tab = stance authority); + `[hms-diag]` line. Same bug kills economy GLOB knobs (why INI seeds were needed) — deferred (A). NOT deployed.** ⛔ **NO field testing until the ENTIRE v1.1 pass is done (marth 2026-08-26) — one test pass at the end, not per-phase.** **Phase 3 (fixed-stat HMS grant, RELEASE BLOCKER #2) MERGED (2026-08-26, CI-green run 32990827231, sha da3ffed8, main `91e871f`):** fixed-stat NPCs (0 engine award) get a per-level HMS grant once the player's total HMS catches up, reshaped by base-class ratio via the converging allocation, fractional-remainder carry, robust 2-level detection. Co-save PRGN **v5→v6**: dropped the derived `hmsTarget` (recompute on load), added `g_playerHmsTotalLast` global + `fixedStat` flags-bit 0x20 + per-follower `hmsZeroAwardStreak`/`hmsGrantRemainder`/`hmsAwardAccum`; v5 reader kept (v1.0.68 dev saves load). **Adversarial save-safety review: v6 format SAFE; 3 findings fixed** (SEV-2 serialize hmsAwardAccum else save/load double-dips leveling followers; SEV-3 range-clamp remainder; SEV-3 clear fixedStat on poisoned payload). **BOTH RELEASE BLOCKERS (Phase 2 + 3) now resolved in code.** **Phase 4 MERGED (CI-green run 32995756042, main after `71b84ca`): generic manifest model + reader + VORTEX FIX complete** — discovery self-declares via the add-on's OWN keyword (`MFOP_MFOAddonManifest`, edid-suffix; keyword edids survive runtime, GLOB/FLST don't), progression ESL masters ONLY Skyrim.esm (MFO.esp master DROPPED, own-prefix 0x02→0x01), 0x803 sentinel retired; hmsWeights lifted as add-on data. **EFFICIENT WORKFLOW (marth, low weekly budget until Sun): ONE persistent builder agent carries context across Phases 4-9; light diff checks; heavy save-safety review only at Phase 8.** **Phase 3 BACKFILL fix MERGED (2026-08-26, CI-green 32998471194, main `0a3a191`): retroactive = backfill** — fixed-stat grant now targets the shortfall to `max(0, playerTotal−npcTotal)`, so an existing fixed-stat follower jumps to match the player's total in one shot at activation then tracks per-level (no co-save change). **DEPLOYED to Tuxborn (marth "push to tux", 2026-08-26): FULL v1.1 main — DLL `d39ae1d1` + regen MFO.esp `864a9534` + MFO_Progression.esl `55ec90e6` + SEQ `e0b8cc57`, ALL deck shas verified.** First in-game v1.1 run — WATCH: progression still detected (`[prog] addon manifest … registered`, the discovery-swap risk), existing class/perks survive the ESL FormID shift, `[hms-diag]` baseClass=3 for a Gambit-Mage, fixed-stat `backfill budget` jump. custom-modlist still on v1.0.68 dev `050b1c0c`. **NEXT (Sunday reset / marth's word): Phase 5 (host MCM/Config from manifest — light) → 6 → 7 → 8 (heavy co-save review) → 9 (acceptance test + cut). Efficient shared-context-builder workflow.** END-OF-PASS test for Jesper still pending (set Mage on GAMBIT tab → `[hms-diag]` baseClass=3 + fixed-stat grant once player catches up). **v1.1 PHASES 0-9 COMPLETE (2026-08-30). Phase 9 acceptance-test audit DONE (`Docs/V1.1-ACCEPTANCE-AUDIT.md`): VERDICT = PASS-with-noted-residuals.** DLL is a general add-on host; delete the manifest → zero LIVE progression behavior (discovery off + one log line, catalog skipped, every alloc verb refuses "addon absent", zero hosted board tabs, co-save writes header+count=0, no crash). 4 residual verdicts: (1) `AddonVerb`→backend dispatch = KEEP (general host plumbing); (2) board tab body/view payload = KEEP (general widgets fed by data, zero progression content; soft residual = widget composition still hardcoded not manifest-declared); (3) `kEntryPoints[92]` perk-verdict table = the ONE compiled-in progression JUDGMENT, recommend SPLIT (keep the walk as engine fact, lift verdicts to manifest `entryPointVerdicts[]`) — FIX post-v1.1 LOW, INERT when add-on absent (gated on `g_detected`), NOT moved now (big generator change held for marth); (4) sweep = clean except the `MFO_Progression.esl/.esp` save-compat literals (KEEP, #12 frozen reader) + cosmetic chrome captions. Docs-only, no native change → no CI. **✅ QUICK TEST PASSED + v1.1.0 SHIPPED on GitHub (2026-08-31):** https://github.com/marthofdoom/MFO/releases/tag/v1.1.0 — tag pushed, DLL `8f45ac6c`, `MFO-v1.1.0.zip` + self-contained `MFO-Progression-Addon-v1.1.0.zip` (attach the addon so the new keyword-discovery DLL finds it). Field-validated on Tuxborn (progression detected via `MFOP_MFOAddonManifest` keyword, baseClass correct, fixed-stat detected, no crash, 505 clean log lines). A 4-CHUNK pre-cut review (co-save / HMS / discovery-manifest / board-API-config) all returned SHIP, zero blockers. v1.1.0 folds the v1.0.68 Town Update Alpha economy. **NEXUS deferred to v1.1.1 = the SUMMON FIX** (that's the public Nexus release; finalize the Nexus bbcode v1.0.67→v1.1.1 then). **▶ IN FLIGHT: the summon duration-tracking fix** ([[summon-duration-tracking-bug]], → v1.1.1) — per-spell active tracking keyed on the summon's LIVE commanded actor (summons spam because a summon isn't a caster-side effect; candlelight is fine). THEN the Fable split pass ([[modularize-giant-files-split-pass]]) → town → assassin. Post-v1.1 LOW residual: `kEntryPoints[92]` perk-verdict table → split (walk = exposed general API, verdicts → ESL data). (Candlelight recast-gap on Jesper 2026-08-31 was a FALSE alarm — 270s recast is by design, it was dark, it re-fired correctly.) **✅ FABLE SPLIT PASS COMPLETE (2026-08-31, main `d26995e`): the top-four giants modularized, ≤2500-line HARD CAP now holds codebase-wide** ([[modularize-giant-files-split-pass]] + CLAUDE.md rule). Logistics 5557→core 1611+Loot 2142+Economy 1034+Cast 268; Board 3478→2190+Progression 1234; Actuation 2605→core 1244+Direct 1309; ProgAllocator 3268→core 2333 (co-save stays whole, VERIFIED byte-identical)+Hms 384+Manifest 485. All pure moves, CI-green, shared state in `*_internal.h` as `inline` (the LNK2005 ODR gotcha). Packages 1657/CasterConsent 1066 deferred (already under cap). **▶ IN FLIGHT: the summon duration-tracking fix** ([[summon-duration-tracking-bug]], → v1.1.1 = Nexus release) on the now-lean Logistics — per-spell active tracking keyed on the summon's live commanded actor. THEN → town update → assassin. **✅ v1.1.1 CUT + GH RELEASE LIVE (2026-08-31): https://github.com/marthofdoom/MFO/releases/tag/v1.1.1** — DLL `045cf0db` (field-tested source `18aaf103`, same tree `58b73db`; sha differs only as non-reproducible-build noise), both zips attached (main + self-contained progression addon). Summon spam guard covers OOC (Logistics ServiceFollower) AND combat (Actuation::Fire transparent NoOp), `Actuation::CasterHasLiveSummon` per-spell + live-actor-keyed, non-summon casts byte-identical. Field-confirmed OOC (marth: "looks good"); combat untested in-game but same helper. **v1.1.1 = THE NEXUS RELEASE** — folds v1.0.68 alpha + v1.1.0 (HMS blockers, Vortex fix, add-on architecture) + this summon fix. **▶ NEXUS UPLOAD = marth's manual step:** upload `MFO-v1.1.1.zip` as main file + `MFO-Progression-Addon-v1.1.1.zip` as optional; paste the CHANGELOG v1.1.1 block into the Changelog tab. DESCRIPTION bbcode: rebuild from the LIVE Nexus page text ([[bbcode-from-current-nexus-text]]) — a LOT changed since the last Nexus version (economy, HMS/class growth, add-on architecture, Vortex fix, summon fix), so the description warrants an update; needs marth to paste the current live text. **NEXT after Nexus: town update → assassin.** **✅ v1.1.2 CUT + GH RELEASE (2026-08-31): https://github.com/marthofdoom/MFO/releases/tag/v1.1.2** — DLL `5d5d87dd`, fixed ESP `a3a003a7` + ESL `1308bbaa`, both zips attached. FIX: the ESP/ESL generator emitted QUST/MESG subrecords OUT OF ORDER (game-lenient, so it played fine, but xEdit/Vortex/Synthesis reject it — a user hit an xEdit crash on v1.1.1). Corrected to Skyrim.esm's real order (QUST: `EDID VMAD FULL`; MESG: `EDID DESC FULL INAM DNAM`) in both plugins; recorded as [[modularize-giant-files-split-pass]]-adjacent **INVARIANT #75** (Docs/INVARIANTS.md + TOOLING.md). Engine-invisible change → gameplay byte-identical to field-tested v1.1.1; VERSION-stamp-only DLL diff. Deployed to Tuxborn (all shas verified) for a belt-and-braces load-confirm. **v1.1.2 SUPERSEDES v1.1.1 as THE Nexus release** — marth uploads v1.1.2 zips + the v1.1.2 changelog block; description bbcode still pending live-page text.
>
> **▶ IN FLIGHT (2026-09-02, branch `feat/apmf-cast`, NOT merged — field-test first): APMF Phase 3, the OWNED CAST MODEL — MFO+APMF own the whole hostile cast gambit (target+spell+trigger), and this is how MFO FINALLY gets the FULL CAST ANIMATION.** First field test (Jesper 0x750012C6) proved cast-SELECTION works: the AI fired the gambit's Lightning Bolt **animated** ("THE ANIMATED PATH") — but it CONTENDED with MFO's AI-first-wait + force-on-miss package hybrid (log thrash "held off waiting" / "FORCED grace elapsed" / "cast package busy" = inaction), and cast-select owned the SPELL not the TARGET. **marth's decision:** own the gambit fully; the animated AI path is PRIMARY, unanimated `CastSpellImmediate` force is a rare last-resort; keep the old hybrid behind a legacy MCM toggle. **APMF side (commits `ba958e2` ABI v2 + `03032b3` combat-target HOLD, both CI-green on `main`):** ABI **v2** = `RequestEx(actor,intent,basis,const APMF_Param{form,fval,ival}*)` (prefix-extension `APMF_API_v2`, `kABIVersion=2`); cast-select uses `param.form` (spell); **combat-target now HOLDs** the client's `param.form` target — `Tick` re-asserts `StartCombat` only on `currentCombatTarget` drift (known-incomplete #2 PIN-gap fill, near-zero when holding). **MFO side:** `native/APMF_API.h` byte-identical (frozen contract, CLAUDE.md #5); `APMFBridge` (`native/APMFBridge.{h,cpp}`, atomic iface ptr, Win32 hand-declared) queries APMF at kDataLoaded, **null-degrades** to the legacy hybrid. `Actuation::CastOn` FF-non-self **hostile** branch (`ClassifySpell==Offense`, foe target) now runs the **owned model**: `APMFBridge::OwnHostileCast(follower,spell,target)` engages cast-select + combat-target HOLD, consent lets the AI fire it **ANIMATED** (primary, opaque "owned cast: AI casting"), and ONLY if the AI misses the grace window does it fire ONE bounded `CastTargetDirect` (unanimated, logged `owned FALLBACK`) — **no package/grace churn, no inaction.** **This RESOLVES the long-deferred cast-animation gap ([[cast-animations-deferred-to-post-town-polish]])** — casts animate because the AI fires them. Concentration stays MFO-bounded-direct (exact-bounding invariant — an AI channel can't be bounded). Lifecycle = refresh-per-tick + per-pump expiry (`APMFBridge::Tick`, 500ms) + `ClearTransientState` at kPreLoadGame. **NEW MCM key `bLegacyCastHybrid`** (default 0 = owned model; ON or APMF-absent = original hybrid; frozen-key #37; wired Config.h/cpp + EnsureMcmDefaults + out/MCM config.json + Settings ini). Also gated by `bApmfCast` (INI, default ON). **NO save/co-save change; frozen contracts + exact-bounding intact.** CI: MFO branch green (run below). **This establishes the "own the gambit" pattern (target+spell+trigger via APMF) — extends to other gambits (attack/flee/town-nav) later.** **FIELD-TEST on Tuxborn BEFORE merge** (deck needs APMF.dll = APMF `main` `03032b3`): a "cast X at nearest enemy" gambit → follower plays the FULL cast animation, casts X at the nearest enemy, no inaction, `owned FALLBACK` rare/never; `[ch.6] … HOLD` + `[ch.8] … selection` in APMF log. Flip MCM `bLegacyCastHybrid` ON → reverts to the old (unanimated) hybrid. Do NOT merge/cut until field-proven. **▶ LIFECYCLE REWORK (2026-09-02, marth's correction + review fixes — APMF `3353313` ABI v3 + `c33464e`, MFO branch updated):** releasing the combat-target mid-battle was the wrong operation — a rule/directive transition (cast→melee, new nearest foe) is a TARGET CHANGE, not a release. Now the two claims are DECOUPLED: **cast-SELECT = per-cast** (crisp release on `!castSeen` via `ReleaseCastSpell`), **combat-TARGET = per-COMBAT** (created by the cast directive, RE-POINTED in place via new APMF **`Repoint`** ABI v3 — same handle, no release/re-request — when the foe changes; the ATTACK directive re-points it too (create=false, never creates for pure-melee); kept alive every in-combat tick by `RefreshCombatTarget` ← Scheduler; released ONLY at combat end via expiry). APMF `CombatTarget::Release` now RELINQUISHES (no `StopCombat` — INVARIANT #5a: a steer channel relinquishes, does not undo a live engine decision). Net: mid-battle = re-point; release ≈ combat-end only. **Field-verify:** a cast→melee transition mid-fight emits a combat-target RE-POINT (`[ctl] … REPOINT`) or no change, NOT a Release. Also fixed: negative-basis owner-seed in ApplyRequest. Deck needs APMF `main` `3353313` (ABI v3). **▶ MODERATOR REDESIGN — the CTD reframe + the definitive model (2026-09-02; APMF `main` `8fa8a69`, MFO branch updated; CI-green both).** A field CTD (AV inside engine `StartCombat`, from APMF ch.6's executor) exposed a CATEGORY ERROR: APMF was EXECUTING behavior (StartCombat, cast injection) when it must only MODERATE. marth's binding model: **MFO makes proper behavior; APMF makes it WIN / reach the actor; APMF NEVER generates behavior.** APMF now DENY/ARBITRATE-only — **ch.6 combat-target + ch.8 casting are arbitration-only** (record the owner; zero engine calls — no StartCombat, no `selectedSpells`, no `currentCombatTarget`; the StartCombat crash class is now structurally impossible). MFO EXECUTES the REAL animated cast ITSELF with its OWN proven mechanisms — the cast MFO could always do (equip + `CasterConsent::Want` + a Cast-biased combat style → the follower's own AI DECIDES to cast, full animation, ENGINE_NOTES §0.15a/§0.27/§0.28) — now MINUS its old movement cost: the animation never needed the rooting UseMagic package (that was only the legacy force route), so the owned path DROPS the package and the follower keeps kiting while it casts. `Actuation::CastOn` owned branch: `APMFBridge::ClaimCasting` + `ClaimCombatTarget` (arbitration) → `SelectCasterSpell` (MFO's own `selectedSpells` write) + `Targeting::Command` (MFO's own `currentCombatTarget`) + consent + Cast-style → `{NoOp,"owned cast: AI deciding (animated, mobile)"}`. **NO `CastSpellImmediate` on the primary path** (force + the rooting package survive ONLY behind `bLegacyCastHybrid`). **GRANULAR: the owned path claims ONLY cast + combat-target — never movement**, so kiting continues. **DOCS made authoritative to deny-only in the same change:** APMF design.md §1a (binding contract), INVARIANTS #0 (no behavior-generating calls, cites the CTD), CHANNEL-MAP (PROMOTE→"client drives it"), ARCHITECTURE/MAP/README/STATUS; MFO MAP/CAST-DELIVERY/STATUS. **AI-DECIDES confidence:** the decision driver is the Cast combat-style (raises magic score) + `CasterConsent::Want` (permit wanted, deny competing) — MFO's existing, field-observed animated-cast machinery; if a melee-biased style still won't decide, the clean fix is more magic-score bias (the inverse of a deny), never force — surfaced, not papered over. **FIELD-TEST:** mage follower casts the RIGHT spell at the RIGHT foe, FULL animation, AI-decided, WHILE STILL MOVING (no freeze); no StartCombat CTD; APMF log shows `[ch.6]/[ch.8] … CLAIMED` (arbitration), no APMF combat/cast call. Deck needs APMF `main` `8fa8a69`.
>
> **▶ IN FLIGHT (2026-09-03, branch `feat/apmf-cast`, NOT merged — marth reviews before deploy, then field-test): APMF PASS B — loot-travel routes through APMF ch.9/ch.7 (the Cicero fix).** APMF's Pass A (branch `feat/allowance-channels-t1-t3`, CI-green) graduated two probe-proven channels into real API channels: `kIntent_OfferPackage` (ch.9, T3 0x49 — CLAIM the package-offer facet, `param.form` = the TESPackage FormID to hand the actor DIRECTLY via `Actor::CheckForCurrentAliasPackage`) and `kIntent_CombatAction` (ch.7, T1 — DENY combat behavior-tree leaf CATEGORIES, `param.ival` = a `CombatActionCategory` bitmask). MFO mirrors `APMF_API.h` byte-identical (append-only: the two new intents + the enum) and adds `APMFBridge::OfferPackage`/`ReleaseOfferPackage` + `ClaimCombatActionDeny`/`ReleaseCombatActionDeny` on the SAME claim-map machinery the owned cast uses (`EnsureClaimLocked`, now also an ival twin `EnsureIvalClaimLocked`; both claim functions return `bool` = is the claim now LIVE). **THE HEADLINE: `Packages::LootTravelFill/Retarget/Clear/EvictIf` now ROUTE THROUGH `OfferPackage`** — 4 new `MFO_APMFLootTravelPackage0-3` records (`Forms.h` `0x836-0x839`, `MFO_GenerateESP.py make_apmf_loot_travel_package()`, `out/MFO.esp` regenerated + `audit_esp.py` PASS) authored PLDT type 0 ("Near Reference") instead of an alias, because APMF's 0x49 hook delivers with NO alias fill — `Packages::SetAPMFLootTravelTarget` writes a runtime `ObjectRefHandle` into `PackageLocation::data.refHandle` (the Location twin of the existing `ReadTarget`/`SetInputs` PTDA mechanism, generalised via the SAME `kPointerOffFromIPackageData` offset model — **UNVERIFIED IN THE FIELD for a Location input specifically**, guarded identically: any layout mismatch declines loudly, never a blind write). This is the fix for a follower package-locked by an outranking custom AI framework (Cicero) that MFO's own `MFO_LootQuest` alias/static-priority-60 race could lose (the exact case the PACKAGE-THEFT guard, `Logistics.cpp:917`, reactively limps around today). **APMF SHOWPIECE PRINCIPLE (marth's binding correction, 2026-09-03): with APMF present, MFO is COMMITTED to the APMF path — never a decline-fallback to a legacy/pre-APMF route.** A failure on an APMF-committed path (unresolved package record, a layout-guard decline, or APMF itself refusing the claim — e.g. a lost arbitration to a higher-basis client) is logged LOUDLY and FAILS CLOSED (no travel dispatched this tick; the caller's existing arm's-reach fallback is the only degrade) rather than silently reverting to the alias route and masking an APMF-path bug behind a false "it worked". The legacy alias route runs ONLY when APMF is entirely ABSENT (or the `bApmfLootTravel` INI kill switch, default ON, is off) — the sole reason it still exists. Documented as a standing principle in `Docs/CAST-DELIVERY.md` (governs every APMF-client path in MFO, not just casting) and `MAP.md`. `Packages::Pump()` now refreshes any live APMF loot-travel claim UNCONDITIONALLY, first, every tick (~133ms) — well under APMFBridge's 500ms expiry backstop, since Fill/Retarget only touch the claim at excursion-start/leg-boundary, not every tick mid-walk (the same starvation lesson the owned-cast dedupe-latch revert taught, applied up front here). `ClaimCombatActionDeny` is built but NOT wired into the loot-travel dispatch (marth: "keep it scoped") — MFO's PACKAGE-THEFT guard already concedes loot-travel to a live combat package on purpose, so a blanket offense-deny would fight that existing design. **Both repos CI-green.** **▶ FIRST CICERO FIELD TEST (2026-09-03, deck Tuxborn) — BUG FOUND + ROOT-CAUSED + FIXED from the raw MFO.log (pulled directly via SSH, not paraphrased):** every dispatch logged `[warning] [loot] <id>: APMF loot-travel package write failed (slot N) -- falling back to the alias route` (still the pre-refinement wording; this run predates the commit-don't-fallback push), which fell back to the alias route and LOST to Cicero's framework package exactly as designed to avoid (`curPkg=0009BE51 onTravelPkg=false`, distance frozen ~2800 — never walked). **ROOT CAUSE, proven by `FindInput`'s own one-shot both-maps-miss dump right above the warning:** `kInputLocation` was authored as `"Location"` — the ANAM TYPE-STRING, not the template's BNAM-declared HUMAN PARAMETER NAME `FindInput` actually searches for. The dump read the vanilla Travel template's (`00016FAA`) real 3 parameter names verbatim: **`"Place to Travel"`** (uid 0, the Location input), `"Ride Horse if possible?"` (uid 2), `"Prefer Preferred Path?"` (uid 4) — an exhaustive 3-of-3 miss on `"Location"`, so the runtime write NEVER RAN (declined loudly before ever touching memory, per the guard discipline — not a crash, not silent). **FIXED:** `kInputLocation = "Place to Travel"sv` (`Packages.cpp`, one string constant; no ESP/generator change — the ANAM authoring was already correct). The `PackageLocation::data.refHandle` write itself (the offset-model risk) is THEREFORE STILL UNVERIFIED — this only clears the parameter-name miss standing in front of it. **Per marth's explicit ordering: the routing-commit refinement is now ALSO live (the earlier push), so the NEXT Cicero test exercises BOTH the fixed write AND the no-fallback commit in one pass** — watch for the runtime write to succeed (no more "package write failed") and Cicero to actually walk to and loot an item via the APMF-delivered package. **Both repos CI-green; MFO commit pending marth's review, then redeploy for the retest.**
>
> **▶ IN FLIGHT (2026-09-01, branch `perf/loot-stall-econ-pass`, NOT merged): the loot perf/stall pass** — marth's "followers do nothing for minutes" stall root-caused (off-navmesh pre-gate stall-strikes 5-min-stickied reachable loot). Fix = UNIFIED LOOT-FAILURE MODEL (see MAP §4 bullet): failed-targets-sort-LAST (never removed), per-ref GROWN grab radius 200+100/fail cap 600u (bodies only, dibs/bubble/leash still gate), off-navmesh pre-gate transient-only, sticky 5min→60s. Plus Balanced cadence: in-reach DRAIN-ALL per tick (StripCorpse from LootNearby, multi-source), kArrivalDist 160→200, fBatchLinger 4→1.5s (ms-precision linger), econ cooldowns scan 6→2s / trade 20→8s / pair 20→12s. kMaxLootSlots stays 4 (6 needs ESP alias pairs + travel PACKs — deferred). Awaits marth's Tuxborn field test before merge.

> - **⚠️ CAST TESTING IN PROGRESS (2026-08-19 eve) — DEPLOYED-FOR-TEST, NOT MERGED.** The long-cap build `b531305`/`344044b7` field-FAILED (candlelight fan starved mid-party via magicka over-drain from long caps; heal wouldn't stop; a HARD FREEZE mid-loot-scan). Fable review OVERTURNED the first diagnosis (it is NOT the g_active concurrency race — pump is serial). Root causes found: (1) heal gambit "HP AT OR BELOW X%" at X=100 is ALWAYS true -> never stops (marth's find); (2) long caps over-drain magicka -> starve the FF fan. THREE FIXES on branch `worktree-agent-a622d046b08b6aefc` HEAD `2302ead` (GREEN CI `32324225391`): (a) `Vocab::kHealFull`=0.9995 clamps the heal threshold top so 100% means <100% (Evaluator PickAlly/ConditionTrue + CastAuto + the stream heal-full mark, unified); (b) magicka-out held-stop in both reconciles (channel ends when caster can't afford the next beat -> makes long caps safe, un-starves the fan); (c) long randomized caps KEPT. **DLL `0504d276`** deployed to local mod for test (NOT merged; field test gates merge) — RE-VERIFY deck sha==`0504d276`. FREEZE: audit found NO unbounded per-beat accumulation -> likely SEPARATE; watch for recurrence. FIELD-WATCH: heal stops at ~full & no re-fire; held cast ends when dry; candlelight fan lights WHOLE party; freeze gone-or-not.
> - **⚠️ CAST TEST v2 (2026-08-19 night) — DEPLOYED-FOR-TEST `45b0ed1e` (from `6578035`, GREEN CI `32326353689`), NOT merged.** ROOT CAUSE FINALLY FOUND (marth's slot insight): the `kTargetActor` proxy cast creates a REAL ENGINE-SUSTAINED concentration channel on the follower that drains per-second on its own; MFO only dispelled the TARGET AE, never stopped the CASTER channel -> 2nd heal re-entered the 1st's still-live channel (runaway, un-stoppable by AE-dispel; 'works once fails twice'); the per-second drain had no FORCE-CAST line (it was the engine channel); and `Configure` overwriting a form whose channel was still live = the FREEZE. FIX (`6578035`): ConcProxy owner-keyed slots (Slot{form,source,owner}, Configure ONLY when free, Acquire reuse-owner/claim-free/else-nullptr-skip); `InterruptCast(false)` the follower's kInstant caster on EVERY stream release (TargetCastEndActor+SelfCastEndActor); every release a true END (dispel+interrupt+free); AUTO does not proxy conc-Self (no slot leak); + RELEASE/slot breadcrumbs. Kept long caps, 99.95% boundary, magicka-out. RE-VERIFY deck sha==`45b0ed1e`. FIELD-WATCH: `stream RELEASE (heal-full|magicka-out|cap|stale|gone)` every end; balanced `proxy slot ACQUIRE/FREE` (never 2 ACQUIRE w/o FREE); magicka STOPS bleeding after RELEASE; candlelight whole party; no freeze. RESIDUAL (field-only): if magicka still bleeds after RELEASE, InterruptCast didn't stop the engine channel -> next lever = caster-dispel / null-spell cast (scoped).
> - **✅✅ CAST-DELIVERY SAGA RESOLVED + MERGED + FIELD-CONFIRMED (2026-08-19 night, main `9733722`, DLL `45b0ed1e`).** Deck log confirmed: 3 sequential heals each `ACQUIRE -> 2 beats -> RELEASE (heal-full) -> FREE` (stops EVERY time, not just the 1st); magicka regens between heals (no runaway drain -> InterruptCast genuinely stops the engine channel); Candlelight fans 3/3 targets 0 skipped (whole party, no starvation); NO freeze. Final model = baseline `CastSpellImmediate` delivery + ConcProxy (concentration-Self-off-self ONLY, owner-keyed slot-for-duration, InterruptCast on every release) + long randomized caps + 99.95% heal boundary + magicka-out. FF/light/self-cast = baseline. Docs: CAST-DELIVERY.md authoritative. **REMAINING TO CUT v1.0.65:** (1) bundle the clean power-attack fix (`0d487e8`) + deck-test the power-attack behavior (never field-tested); (2) rewrite the stale CHANGELOG v1.0.65 entry + Nexus bbcode (1.0.62->65); (3) `./release.sh` Phase 2 (package + tag) — HELD for marth's explicit go.
> - **▶ CAST + POWER-ATTACK + ALLY-HEAL BUNDLED — main `2299569`, DLL `6e222dda` (GREEN CI `32328512145`) deployed-for-test.** Cast core FIELD-CONFIRMED already; this adds: (1) power-attack gambit (close-to-melee + swing only at the blocking foe, `0d487e8`); (2) AUTO ally-heal restored — serves ALL hurt allies sequentially (most-hurt first, one channel per caster, hysteresis `kHealSwitchMargin` 15% anti-oscillation) so Stenvar/teammates get healed, not just the player (`c3dfe1b`). RE-VERIFY deck sha==`6e222dda`. FIELD-WATCH: ally-heal streams cycle across BOTH player+Stenvar (`ACQUIRE->RELEASE(heal-full) tgt <each>`, no rapid flip); power-attack closes to melee then swings at the blocker; core cast still clean (every heal stops, no drain, candlelight whole-party, no freeze). If all pass -> CUT: changelog v1.0.65 rewrite + Nexus bbcode + `./release.sh` Phase 2 (HELD for marth's go).
> - **🎉 v1.0.65 CUT (2026-08-20) — packaged + local-tagged, NOT yet pushed/published.** `releases/v1.0.65/MFO-v1.0.65.zip` built from commit `ab0d045` / green CI `32383641531` (DLL `795e7fc3…`). Local tag `v1.0.65` created; **`git push origin v1.0.65` + Nexus upload = marth's manual step.** Contents: the concentration-heal overhaul (reliable party/ally/self heals, stop-at-full, magicka-out, no runaway/freeze — field-confirmed over a clean 1hr deck session), AUTO ally-heal (sequential most-hurt + hysteresis), power-attack gambit (close-to-melee, no longer experimental), self-cast, the 6 RC fixes, loot/economy fixes, the comprehensive review pass. NO save-format change. Progression ESL (MFO_Progression.esl) is GENERATED + audited but the progression addon is NEXT UPDATE (not the shipped zip's active feature). REMAINING: (1) rebuild Nexus BBCODE from the LIVE page (standing rule) — draft in the changelog agent's report; (2) marth pushes tag + uploads; (3) NEXT: the progression ESL addon (incl. the revert-engine-awards redesign + compat toggle, see [[next-update-follower-progression-esl]]) + its own BBCODE explaining the addon + addon API.
> - **▶ PROGRESSION ADDON — REVERT-ENGINE-AWARDS skill model BUILT (2026-08-20, worktree branch `worktree-agent-a13682140499e12fa`, NOT merged/no VERSION bump).** `ReconcileSkill` (ProgAllocator.cpp:298) now has TWO skill models behind the live MCM toggle `g_econ.cancelEngineAwards` (default ON, addon INI `bCancelEngineAwards` via `ApplyEconomyOverride` — mirrors the economy sliders, NO GLOB/NO PRGN/NO save-format change). **ON (new default):** `natural = enrollmentBaseline` — MFO reverts the engine's per-level/autocalc skill growth and applies ONLY its own award; the ~2s drift-watch clobbers engine gains each cycle (pure MFO, no inflation, base is permanent if MFO removed). **OFF:** byte-identical to the shipped adopt path (engine leveling + MFO stack). 7th control on the "MFO — Follower Progression" MCM tab (toggle, ModSettingBool); `tools/audit_mcm.py` PASSES (7 controls). Docs: FOLLOWER-PROGRESSION-ESL-DESIGN.md §4.2 + §18.6, MAP.md §5. FIELD-WATCH with toggle ON: `[prog] … skill X: base 28.0 -> 25.0 (natural 20.0 + alloc 5 …)` — base dropping BELOW `cur` proves the engine level-up gain was cancelled.
> - **🚀 v1.0.66 SHIPPED (2026-08-20) — GitHub Release live, both artifacts.** https://github.com/marthofdoom/MFO/releases/tag/v1.0.66 (tag pushed, `MFO-v1.0.66.zip` + `MFO-Progression-Addon-v1.0.66.zip` attached). v1.0.66 = the full follower overhaul (cast/heal rebuild + AUTO ally-heal + power-attack + revert-engine-awards + all v1.0.65 content) PLUS **follower economy default ON** and the 'count summon kills' toggle hidden. First public release (v1.0.65 was cut but never published). The **progression ESL add-on** ships as the separate `MFO-Progression-Addon` zip (MFO_Progression.esl + SEQ + MCM tab incl. cancelEngineAwards toggle). NEXUS: marth uploads the mod zip as the main file, the addon zip as an optional file, pastes `assets/nexus-description.bbcode` (newcomer intro, in-voice) as the description and the CHANGELOG v1.0.66 block into the Changelog tab. De-inflation is a one-time thing on marth's own save only (new users count clean from install). NEXT: (1) draft the 2 CommonLibSSE-NG PRs (CombatController AE-layout header fix [doc-ready, removes MFO's biggest fragility class + fixes an upstream bug] + Actor::StartCombat binding); (2) sandbox the new Skyrim exe (dropped 2026-08-20) for offset probing without breaking the install; (3) support the new runtime + 1170 (verify the 4 CombatController offsets + re-measure the 3 Board call-site VariantOffsets once Address Library publishes). See [[next-support-new-skyrim-version]].
> - **📦 PROGRESSION ADD-ON v1.0.1 PACKAGED (2026-08-20) — add-on-only, DLL unchanged (stays v1.0.66).** The add-on now carries its OWN version line (was shipped inside v1.0.66; this is the first independent bump). Change: default skill points per level **2 -> 5** for BOTH pools (`iSkillPointsPerLevel` + `iManualSkillPointsPerLevel`; GLOBs `MFOP_SkillPointsPerLevel` 0x803 + `MFOP_ManualSkillPointsPerLevel` 0x809 both 5.0). Safe now that **Cancel engine skill leveling** (default ON, revert-engine-awards) stops the full award from inflating. Also FIXED a source-of-truth gap: the `bCancelEngineAwards` toggle had been hand-added to `out/` bypassing the generator (working tree had even lost it) — it's now emitted from `MFO_GenerateESP.py` `PROG_MCM_TOGGLES`, so regen reproduces the exact 7-control config.json. `audit_mcm.py` + `audit_esp.py` PASS. Artifact: `releases/progression-addon-v1.0.1/MFO-Progression-Addon-v1.0.1.zip` (+ MANIFEST). NOT committed/pushed/uploaded (marth's manual step); NOT yet deck-deployed. NOTE: mod `VERSION` file stays `1.0.66`.
> - **🏗️ ECONOMY BUY + MAGE DRESS-UP — BUILT on branch `worktree-agent-a2f981e4c0ca69637` (2026-08-21), NOT merged, CI green (part-1 run `32499156185`; full build `32501980176` in flight).** The "two easiest parts of the town update" (marth). Extends the sell-only economy with BUYING on the existing TradeBridge/RunTrade path (NO new natives / NO .psc·.pex / NO ESP / NO save-format change): weapon+armor buy (best affordable vs owned baseline), spell-tome buy for casters (top-2 schools, unknown, ≤50% purse) + worker-side `LearnCarriedTomes` auto-learn, and a per-slot mage CLOTHING+JEWELRY dress-up (loot AND buy) via the unified MEO-aware `MageApparelBuyKey` (value-primary when MEO present + strict-off, else school-enchant primary; villain-robe blacklist w/ `IsNecromancerFollower` kReanimate exception). Bought/owned upgrades get worn by `EquipBestOwnedGear` (idle branch, worker, dolls-gated, idempotent) through the reused #62-safe `AcquireEquip` (MainThread::Post→EquipObject, NO DoReset3D) → buy-path `QueueGemMove` fires. Jewelry ACQUISITION stays on the stricter Valuables/dibs tier (dibs preserved); mages still WEAR best owned ring/amulet. **4 new MCM toggles** (Economy page, `audit_mcm` PASS): `bEconomyBuyGear`/`bEconomyBuyTomes`/`bMageWearRobes` (default ON), `bMageApparelStrictSchool` (default OFF). `combatClassOverride` unchanged (weapon selection only). Reviewed the shipped loot/equip diff = safety-clean. **PLUS College-of-Winterhold tome unlock** (`UnlockCollegeTomes`, 3rd commit `5cdb39e`): a 30s-rate-limited worker roster pass sets the vanilla `PC{School}{tier}` gate globals (`000F2584`..`2592`) to 0 when max party BASE skill meets Adept 50 / Expert 75 / Master 100 — one-way, batched via MainThread::Post, gated `bEconomy && bEconomyBuyTomes`, natural restock (no chest mutation). See [[college-tome-gate-globals]]. **DEPLOYED to `custom-modlist/mods/MFO` for Deck field test: DLL sha `2d9cb639…` (2003968 bytes) + config.json (4 toggles); INIs untouched (configs preserved).** Branch `worktree-agent-a2f981e4c0ca69637` has 3 commits (`b93cf46` buy layer / `60e28f2` equip+loot dress-up / `5cdb39e` College), full CI green (`32506112718`), NOT merged — pending marth's field verdict, then merge to main. Open follow-ups if field-approved: jewelry-looting-for-mages nuance (currently WEAR-owned only, acquisition stays on Valuables/dibs tier); toggles landed on MCM **General** page (cosmetic).
> - **🏗️ ECONOMY BATCH 2 DEPLOYED (2026-08-21) — DLL sha `92852b6a` (2014208 bytes) + INI SEEDS.** Branch `worktree-agent-a2f981e4c0ca69637` commit `2797576` (full CI `32512569343` green), NOT merged. Adds: **keepArmor logical-slot fix** (was bucketing by raw GetSlotMask so a mage kept every varied-mask robe and sold none — now keeps worn+best-per-LOGICAL-slot, sells extras); **coin-purse gold** (scan the item's own keyword editorIDs OCF_MiscTreasure_Coinpurse/_Coin instead of the reverse LookupByEditorID that returns null when KID mints the kw — TGCoinpurse*/modded bags loot now); **Merchant/Salesman perk bypass** (`g_merchantPerkID` default 0x00058F7A, OwnsExactPerk dual check base->GetPerkIndex||HasPerk → follower sells ANY item to ANY vendor; base VendorTrades whitelist was CORRECT); **Speech sell pricing** (vanilla curve fBarterMax 3.3→fBarterMin 2.0, receipt 30%@Speech0→50%@100; BUY untouched); **board spell-picker tooltip** (per-follower CalculateMagickaCost + synth effect desc) + **Followers-tab H/M/S** (snapshot-precomputed). INI-only config `bSpeechPricing`/`bMerchantPerkBypass`/`xMerchantPerkID`. **DEPLOYED the INI seeds** (MCM/Settings/MFO.ini + SKSE/Plugins/MFO.ini + config.json + MCM/Config/MFO/settings.ini) — marth confirmed "the ini seeds are needed" to LINK the 4 earlier toggles (bEconomyBuyGear/Tomes/bMageWearRobes/bMageApparelStrictSchool) to their active state. **DEFERRED to the NEXT build (marth: bundle it):** the Haggling/Investor **kModSellPrices perk PRICE boost** — read each owned perk's sell multiplier via the progression addon's CI-PROVEN perk-entry-data idiom (`Progression.cpp:218-231`: `entry->data.functionData.function.get()` / `.params[0]`; entry-point table enumerates ModSellPrices at `:126`), NO Synthesis. The agent deferred it only because IT couldn't verify EPFD layout offline — the proven read already exists in-repo.
> - **▶ RESUMED (2026-08-24) — batch 3 DEPLOYED, DLL sha `ba245ae0`.** Branch `worktree-agent-a2f981e4c0ca69637` HEAD `a9074b8`, full CI `32685574812` GREEN. This build adds: (1) the `[sell]` per-item sell-exclusion DIAGNOSTIC (rate-limited; logs the reason each weap/armo is dropped + whether the vendor VEND has VendorItemClothing) to finally pin why Lucien's extra clothing shows `sell n=0`; (2) ARTIFACT keep-but-equip (Catalog::IsExcluded — never looted/sold/shed/handed-off, but auto-equip made permissive); (3) `LookupAddonForm` `.esl`↔`.esp` sibling resolution (read-side, no PRGN format change). **NEXT: marth restarts Skyrim + trades Lucien near a clothing-buying vendor → I pull the `[sell]` log to pin the block, then fix.** VORTEX `.esp` addon PACKAGED + verified drop-in: `releases/progression-addon-v1.0.1/MFO-Progression-Addon-v1.0.1-vortex-esp.zip` (sha `8789c529`) — regular ESP (flags 0x0, masters Skyrim.esm+MFO.esp, no load-order cycle), works with current v1.0.66 for FRESH installs; generator now emits both `.esl`+`.esp` (uncommitted on main, ready). **STILL QUEUED:**
>   1. **Lucien clothing STILL not selling** (deck 92852b6a, `sell n=0`) — keepArmor fix is correct, so the block is stock/worn/socketed/excluded/vendor-VEND and the `[econ]` line doesn't itemize. NEXT: add rate-limited `[sell]` per-item exclusion diagnostics (header + per-dropped-item reason: stock/keepWeap/keepArmor/worn/socketed/excluded/vendor-filter incl. whether the vendor's VEND has VendorItemClothing 0x0008F95B), deploy, read the log to pin it. NOTE: Lucien was seen only at College vendors (Urag=books, Phinis/Drevis/Colette=spells); Drevis/Colette's VendorItemsSpells FLST DOES include VendorItemClothing (investigation-confirmed) so clothing SHOULD sell there — verify with the diagnostic which vendor + which reason.
>   2. **Haggling/Investor kModSellPrices perk PRICE boost** (deferred; marth: bundle next) — read each owned perk's sell multiplier via the CI-PROVEN progression idiom `Progression.cpp:218-231` (`entry->data.functionData.function.get()` / `.params`), entry-point table enumerates ModSellPrices at `:126`. NO Synthesis.
>   3. **NEW (marth 2026-08-23) — Taunt gambit:** a combat gambit that DETECTS JaySerpa's Taunt mod (provoke-enemies power/shout) when present and USES it; no-op when the mod is absent (detect the taunt form by editorID/keyword like the other optional-mod detections).
>   4. **NEW — Artifact handling:** artifacts must NOT be looted (already done), but a follower CAN equip them, and they must never be dropped or handed off to the player (stock-like protection that still allows equip). Identify artifacts by keyword (VendorItemDaedricArtifact / artifact keywords).
>   5. **NEW — Vortex + ESL reciprocal-dependency bug:** MFO_Progression.esl masters Skyrim.esm + MFO.esp; in Vortex a reciprocal dependency prevents actual usage. Investigate the ESL master declaration in `MFO_GenerateESP.py` (does the addon strictly NEED MFO.esp as a master? the AddonManifest FLST references an MFO.esp sentinel keyword — see if that can be self-contained / the master dropped) and/or provide Vortex load-rule guidance.
> - **📋 FIELD-SESSION QUEUE (2026-08-24, Jesper on Tuxborn) — authoritative open list on branch `worktree-agent-a2f981e4c0ca69637`:**
>   1. **IN FLIGHT — socketed-sell fix (DONE, uncommitted) + double rapport growth (agent building).** `[sell]` diagnostic proved the sell-block was a bare-`ExtraUniqueID` over-fire (Tuxborn tags nearly every item; items keep the uid after MEO moves gems out) → follower sold nothing. REMOVED the bare-uid block (worn/best-per-slot gems still protected by worn+keepWeapons/keepArmor). Rapport growth default DOUBLED. → commit both → CI → deploy to Tuxborn → re-test Jesper selling AT A CLOTHING-BUYING VENDOR (the log showed Ahlam/Carlotta have `buysClothing=false` — not all vendors buy clothing; clothes need a clothier/general vendor or the Salesman perk).
>   2. **HMS on level-up (marth: use the ENGINE'S existing framework, don't hand-roll).** Progression allocates ONLY skills+perks, never the H/M/S pools — so a "Mage"-set follower gains NO Magicka (his Magicka growth follows his VANILLA class weights; Jesper=Guard=no Magicka). FIX: map each progression class to a vanilla TESClass (Mage→a mage class) and set the follower's `npcClass` on enroll so the engine's class-weighted HMS distribution gives Magicka. Verify: SetClass save-safety + it triggers the HMS recompute + it doesn't wreck combat AI.
>   3. **GEM PROTECTION + MANAGEMENT (marth adding MEO API — `HasGems` etc. in CI; will update Tuxborn MEO on green). Three MFO layers, need the updated MEO_API.h to build (2)/(3):**
>      - **(GATES v1.0.67) accurate socketed-skip:** re-add the sell-block using MEO `HasGems(actor, itemBase, uid)` — block ONLY genuinely-gemmed items (not bare uids). Closes the Iron Dagger gem-loss the bare-uid removal opened (log 2026-08-24: Jesper's gemmed Iron Dagger sold at Ysolda, only the ring's gem moved, dagger's gem lost). DECIDED: equip-check-before-sale REJECTED as dangerous (temp-equip fires TESEquipEvents → triggers MFO's own QueueGemMove + #62 reattach; main-thread async per item; visible flicker). v1.0.67 waits for this so it doesn't ship the regression.
>      - **DEFAULT (on): fill empty sockets with class-appropriate gems** (mage→magicka/school gems, etc.) from the follower's loose gems.
>      - **MCM "MEO Aware Followers" (default OFF, seeded off): full gem-loadout management** — swap up to better/more-effective gems found, gem-XP/level aware. Needs MEO API: empty-socket query, socket-specific-gem, enumerate loose/available gems, gem effectiveness + XP/level exposure.
>      - (Feature A "extract-gem-then-sell + re-socket own slots" folds in as a later nicety once the management APIs exist.)
>   4. **Feature B — invisible dibs for enchanted/artifact/socketed loot.** These (currently loot-excluded) CAN be looted by followers (gambit-gated by loot gambits) but only after a STRONGER dibs — very clear the player was going to leave them.
>   5. **Feature C — loot batching.** All loot TYPES batched together, nearest-first, ONE pickup animation covers all nearby items tagged for looting (vs today's per-category passes).
>   6. **Taunt gambit** — detect + use JaySerpa's Taunt (provoke power) when present; no-op if absent.
>   7. **Haggling/Investor perk PRICE boost** — read each owned perk's kModSellPrices multiplier from `BGSEntryPointPerkEntry::entryData.functionData` (NOT the condition-FUNCTION_DATA idiom — that was the wrong type; needs a CI-verified `BGSEntryPointFunctionData` read). NO Synthesis.
> - **✅ v1.0.67 SHIPPED (2026-08-25) — GitHub Release live.** https://github.com/marthofdoom/MFO/releases/tag/v1.0.67 · tag pushed, `MFO-v1.0.67.zip` attached · commit `4e7acc71` · DLL `b5a210bc` · CI `32863275708` green · zip `releases/v1.0.67/MFO-v1.0.67.zip`. Nexus upload = marth's manual step (changelog block + zip). **Field-confirmed on Tuxborn (Jesper) before cut.** This ships the whole economy round: follower BUY (weapons/armor/gear + spell tomes, matched to skill, auto-learn), mage dress-up (school-matched robes/clothing/jewelry, `bMageWearRobes` on), College tome unlock by skill, board spell-picker magicka-cost tooltip + Followers-tab H/M/S, coin-purse gold, rapport doubled, merchant-perk bypass, speech sell pricing, artifact keep-but-equip, keepArmor logical-slot fix, and **ungem-then-sell** gem handling (MEO ABI v3 — extract gem to follower inventory, sell ungemmed next scan; v2 protects, cold-cache protects, <v2 none). **CLOSES field-session-queue item 1** (socketed-sell over-block was a bare-`ExtraUniqueID` over-fire; removed + rapport doubled) **and item 3's first bullet** (accurate socketed-skip → became ungem-then-sell v3). Merge `cf89e8e` (branch `worktree-agent-a2f981e4c0ca69637` retired).
> - **▶ NEXT BUILD = GEM AUTONOMY (field-session-queue item 3, remainder) + mage-clothing-oscillation fix BUNDLED (marth 2026-08-25).** Two tiers; the MCM toggle gates ONLY effect-awareness, not conservation. **(a) OFF / default — gem CONSERVATION, always on:** a follower who unsockets a gem (the shipped ungem-then-sell) must not leave it loose — if a piece he keeps/wears has an empty socket, fill it, reusing the loot-time socket-fill mechanism. TIMING CAVEAT (marth): buy/sell is looser than loot (v3 UnsocketGem queues to main, item sells a scan+ later after cache refresh, gem is loose for a window), so the re-socket must be a DECOUPLED RECONCILE PASS (each scan: match any loose previously-socketed gem against any worn/kept piece with an empty socket, fill it, independent of when the unsocket fired) — reuse loot's socket-fill CALL but drive it from the reconcile step, not the unsocket event. **(b) ON — "MEO Aware Followers" (default OFF):** effect-aware — knows gem effects, picks the best gem per slot, optimizes the loadout (effectiveness/XP/level aware), swaps up. Needs MEO v3 GetEmptySocketCount/GetLooseGems/GetGemDetails/SocketGem. **BUNDLED mage-clothing-oscillation fix:** Jesper (mage-set, robes on) won't sell a LOWER-value clothing item (Nord Tribal Cloth White) though his Khajiit outfit is worth far more — the engine periodically re-equips the Nord (default-outfit/auto-best-gear), and the sell loop never sells WORN gear (Logistics.cpp:3744) + keepArmor pins worn per-slot (:3646), so whatever is worn at scan is protected → never sells. FIX: make mage dress-up AUTHORITATIVE — force the single best per logical slot and force-UNEQUIP + sell the losers, so an engine-re-equipped lesser piece is corrected not protected (#62-adjacent equip surface — careful pass). Build worktree-isolated off shipped v1.0.67 main.
> - **▶ THEN HMS class-redistribution (v1.0.68) — DESIGN PASS DONE (2026-08-25), 4 decisions need marth before build.** Core: HMS is a SIBLING of the existing SKILL revert subsystem, not new machinery — build `RecomputeHMS`/`ReconcileHMS` beside `RecomputeSkills`/`ReconcileSkill` (ProgAllocator.cpp:429/:298), driven by the SAME main-thread poll + drift-watch (`PollWork` :1021/:1070/:1082) and the SAME enrollment-baseline pattern (`Enroll` :1719). **Fork resolved by sidestep:** don't measure the engine's HMS award — REVERT engine HMS to the enrollment baseline (like the skill path) then GRANT MFO's own class-% budget on top; autocalc + fixed-stat followers then behave identically. Class from `ClassDef::stance` (3=Mage 15/80/5, 2=Ranged 40/5/55, 1=Melee 60/5/35; no enum renumber). **Co-save: bump PRGN v4→v5** (Serialization.h:46), APPEND a 3-pool block (baseline/lastWritten/skew, fixed H,M,S order) at the END of each per-follower record, `if(version>=5)` guard, all v1–v4 readers untouched, byte-identical for old saves (single highest-risk edit). Skew = one-directional pull FROM class-primary TOWARD the off-class pool the gambit exercises; "a mage can't skew mage more" falls out because a mage gambit's pool == primary → shift=0. **DECISIONS LOCKED (marth 2026-08-25):** (1)+(4) budget is NOT fixed — **COUNT the total HMS points the engine actually awards that level (= what a vanilla follower gets) and redistribute THAT total by class %**; revert-and-grant APPROVED but must measure/count the engine's per-level award and use it as the budget (net: follower's TOTAL HMS gain == vanilla's, reshaped to 15/80/5 etc.). **Budget is a PER-MODLIST LIVE CHECK — NEVER a hardcoded constant (no "10/level"):** different modlists/leveling mods award different HMS-per-level, so the counted actual award is the only correct source; read it live every level. CONSEQUENCE: only produces HMS when the engine awards some (autocalc / player-level-scaled followers); a truly fixed-stat follower's counted total is 0 → 0 redistribution (== vanilla). Jesper gains Magicka because he's a leveling follower (engine awards H/S by guard weights, reshaped to give M). (2) skew scales with usage volume up to **20%** of the budget toward the off-class pool, with a FLOOR: any real usage grants **≥1 point** (a few spells → ≥1 Magicka). (3) usage metric = **% of battles SINCE LAST LEVEL-UP in which the off-class gambit fired** (a real per-follower counter reset each level-up — NOT a recency stamp; needs battle-enter counting + off-class-gambit-fired-this-battle flag, both SERIALIZED in the v5 block so they survive saves between level-ups). **DESIGN AMENDMENT vs the agent plan:** the HMS drift-watch does NOT blindly clobber like skills — it MEASURES positive engine drift (the award) at the level-up/drift edge, redistributes it, then holds target; capture the engine delta BEFORE re-asserting or it's erased. Between level-ups base==target (autocalc HMS only moves on level-up). MAP.md §1/§5 co-save table needs the v5 update (now also the battle counters) as part of the build. **REFINEMENTS (marth 2026-08-25, post-review) — fold into a follow-up RecomputeHMS pass AFTER the F2/F3/F4 review fixes land, re-review before CI (touches core math):** (i) **class % is a LONG-TERM cumulative target, not a per-level split** — each level allocate the budget to CONVERGE the follower's running-total HMS toward the class ratio (correcting past deviation incl. the pre-enrollment vanilla baseline that's off-ratio), so levels DIFFER and small corrections accumulate over ~10 levels; can't push a pool below its baseline, so it nudges/settles rather than snapping. (ii) **skew is SEMI-PERMANENT, gated on the off-class gambit being EQUIPPED + ENABLED** — persists while the gambit stays slotted and not disabled (magnitude from usage volume, capped 20%); unequip/disable it and the skew is no longer maintained and the long-term correction (i) pulls the ratio back toward pure class %. So the F3 gambit-fired mirror feeds skew MAGNITUDE; add the equipped+enabled state as the persistence gate.
> - **OPEN ISSUE (post-v1.0.66, non-blocking) — loot travel-pkg re-assert churn.** Deck log (release build 5b5c6943, 2026-08-20): `[loot] <id> travel pkg stolen mid-walk (curPkg=FF00XXXX) -- re-asserting claim, grace 10s` repeats constantly for BOTH followers (Lucien 3000591F + Stenvar 000B998C), every few seconds. INFO-level, NO crash / NO save impact / 0 errors, so NOT release-blocking. Mechanism: MFO's walk-to-loot AI package (static prio 60, [[check-engine-notes-measured-results]]) gets displaced mid-walk by another package (curPkg = a dynamic FF pkg) and MFO re-asserts its claim, looping instead of completing the walk. LIKELY FIX (claim-lifecycle, NOT a runtime priority flip per the standing rule): after N repeated displacements of the same claim, BACK OFF (abandon/defer that loot-travel) rather than re-assert forever; and/or suppress re-assert while the follower is in combat. DIAGNOSE FIRST: identify what `curPkg=FF00…` is (combat package / sandbox / another mod) — that picks the lever. Queued AFTER the 2 CommonLibSSE-NG PRs + the new-runtime support work.
> - **🚧 v1.1 BLOCKER (2026-08-20) — TRUE ADD-ON ARCHITECTURE, deferred TBD.** marth's ruling: the DLL must expose a WIDE GENERAL follower API and act as a general add-on HOST that reads an add-on's SELF-DECLARATION ("I am a progression tab for MFO, here are my features and design"; "I am a roster tab", etc.) — the add-on is not recognized by name/FormID, it declares itself. NO new Papyrus, and NO add-on-specific C++ in the DLL: delete the progression add-on and MFO.dll must lose ZERO lines. Today the progression LOGIC (ProgAllocator.cpp / Progression.cpp / progression tab in Board.cpp / progression MCM+Config globals) lives in the DLL, which violates this — v1.0.66's progression "add-on" is a config shell over DLL-resident logic, not an independent add-on. Because this was not understood/implemented for v1.0.66, marth made it a **v1.1 blocker, deferred until TBD.** Crux to design: is progression's logic (class weights, per-level allocation, scarcity pool, revert-engine-awards, perk-tree walking) expressible as DATA + event-rules over the general API? Where not, widen the API with a GENERAL primitive any add-on could call — never smuggle progression math back in. See [[addon-architecture-general-api-self-declarative]]. Re-run the classified DLL audit (GENERAL-API / ADDON-HOST / PROGRESSION-SPECIFIC) when 1.1 work begins.
>
> **▶▶ RESUME HERE (2026-08-19 late) — v1.0.65 STAGED (`f1110f2`, NO TAG); minimal cast rebuild MERGED + DEPLOYED for field test. Cut HELD.**
> - **✅ CAST REBUILD WORKS — FIELD-CONFIRMED, then stream-bounding added. main `a800b60`, DLL `344044b7` deployed.**
>   The concentration proxy CHANNELS the heal on the recipient (deck log 2026-08-19: `conc effect ATTACHED on
>   <recipient> … self->target proxy`, follower pays magicka, HP climbs) — the core unknown is SOLVED. Follow-up
>   (this build): concentration streams now bound by RANDOMIZED human-timed caps — **heal/utility 8–15s, offense
>   2–6s** (`DrawConcCap`, worker-serial mt19937, per-stream, not serialized) + healing stops at ~full recipient
>   HP (`kHealFullPct` 0.995). This RESOLVES the kHealFullPct decision (marth: yes stop-at-full, time-capped) and
>   the "won't stop when condition met" issue. **`Docs/CAST-DELIVERY.md` fully REWRITTEN** as the single
>   authoritative reference (model + delivery table + rejected approaches + scope-creep lesson); MAP.md cast
>   entries updated. `Actuation.h`/`Logistics.cpp` STILL byte-identical to baseline. DLL `344044b7` (green CI
>   `32320451089`, merged native tree == b531305) in local mod — **RE-VERIFY deck sha == `344044b7`**. FIELD-WATCH:
>   streams end within their band (varying durations), heal stops at full, no endless casting; Candlelight/flesh
>   all modes unchanged. Power-attack fix (`0d487e8`) still NOT bundled — deploy next round.
> - **(history) main previously shipped BROKEN cast delivery** (`2ad0c414`, wave-3 AddTarget — doesn't channel
>   concentration, Lucien healed nobody). REPLACED by the rebuild above.
> - **THE SAGA, RESOLVED TO A MINIMAL FIX (2026-08-19).** A ~1-day cast rework (AddTarget → target-self-cast →
>   force-sustain → 2-slot SPEL proxy) OVERREACHED: to fix ONE bug it rewrote the delivery of already-working
>   spells and chased its own regressions (player-mana drain, no-stop-at-full, FF-fan-lands-on-caster, SEV-1
>   light-respam CTD). A **read-only AUDIT** (agent, 2026-08-19) pinned it:
>   - **BASELINE = `00c6fce`** (last shipped-working build, `c875048`; before any rewrite). Delivers via plain
>     `CastSpellImmediate(sp, target, follower)`; has AUTO light-crash suppression; NO rewrite machinery.
>   - **The ONE genuinely-broken thing:** a **CONCENTRATION + Self-delivery** spell (Mysticism Fast Healing =
>     Conc+Self) aimed at a NON-SELF target lands its AE on the FOLLOWER (Self-delivery collapse) → player/ally
>     concentration heals silently fail. NOT a package-lock issue (fixed pre-baseline by `36231d7`); hits normal
>     AND locked followers equally. Everything else (Candlelight/flesh fanning, self-casts, normal heals) WORKED
>     at baseline — marth confirms Candlelight worked in all modes (individual/player/self/AUTO-all-in-dark).
> - **✅ DEFINITIVE FIX BUILT + REVIEW-CLEAN — branch `worktree-agent-a622d046b08b6aefc` HEAD `665be2c`, GREEN CI `32318675820`.**
>   Diff vs baseline is ONE FILE: `native/Actuation.cpp` +120/−12 (the `ConcProxy`/`DeliverySpell` proxy + 2
>   concentration-branch wire-ins + `TargetCastEndActor` proxy dispel + `ConcProxy::Reset()`). **`Actuation.h` +
>   `Logistics.cpp` byte-identical to baseline.** Not merged, VERSION untouched. Independent Fable review (read
>   the WORKTREE) found ONE merge-blocker — a cross-load dangling-pointer/double-free (ConcProxy's 0xFF form
>   ptrs survived a save-load reset while the dynamic forms didn't) — **FIXED** via `ConcProxy::Reset()` in
>   `ClearSelfCasts()` at kPreLoadGame (nulls g_form/g_src/g_next + clears borrowed effects before teardown).
>   KEY FINDING: baseline delivers FF Self via plain `CastSpellImmediate(sp,target,follower)` and for
>   FIRE-AND-FORGET the effect lands on the TARGET regardless of Self delivery — only CONCENTRATION Self
>   collapses onto the caster. So the "Self always lands on caster" premise that drove the whole rewrite was
>   FALSE for FF; the FF scope creep fixed a non-bug.
>   - **REMAINING GATES:** (1) DECK FIELD TEST — does the flipped concentration copy actually CHANNEL the heal
>     on the recipient? (the one real unknown; never deployed). (2) marth's GO to merge+deploy. Bundle with the
>     clean power-attack fix (`0d487e8`) in ONE deploy; it REPLACES main's broken `2ad0c414`.
>   - **DECISION PENDING (marth):** re-add the explicit `kHealFullPct` stop-at-full terminator (~6 lines), or
>     rely on baseline stop (gambit "HP below X" + 6s cap)? Review did NOT flag baseline stop as broken →
>     genuine preference. (marth earlier wanted stop-at-full, but that was on the broken build where the heal
>     hit the wrong actor.)
> - **(design, now BUILT) DEFINITIVE FIX spec:**
>   rebuild cast delivery = **baseline `00c6fce` + ONE mechanism**: a delivery-flipped copy (copy data+effects,
>   set `data.delivery=kTargetActor`, KEEP castingType — targeting-only, NOT an FF conversion) gated strictly to
>   `kSelf && kConcentration && target!=follower`, wired into `ApplyTargetEffect`'s concentration branch (covers
>   OOC + combat). **DELETE** all `NeedsCasterAttributedDelivery`/`ApplyEffectsFromCaster`/`AddTarget`. FF
>   (Candlelight/flesh/self-cast) = baseline byte-for-byte, untouched. **marth's SPEL insight (simplifies it):**
>   the fabricated SPEL form is only needed MOMENTARILY to fire the cast — once the AE is applied it's
>   self-sufficient → 2 slots, fill→cast→REUSE-FREELY, NO idle timers / lifetime guards (that machinery solved a
>   non-problem; the SEV-3 lifetime findings are moot). Diff vs baseline should be ~just the proxy.
> - **STILL-OPEN QUESTIONS (field-test after the rebuild builds + CI-green + Fable-review):** (1) does the
>   delivery-flipped concentration copy actually CHANNEL the heal on the recipient? (the real unknown — never
>   deployed). (2) confirm the baseline FF-Self-on-others mechanism (marth disputes recipients self-cast; agent
>   to report how baseline delivers Candlelight-on-others so we preserve it). Memories: [[self-delivery-fallback-two-reserved-spels]],
>   [[cast-fanning-known-good-behavior]].
> - **POWER-ATTACK GAMBIT FIX — CLEAN, PARKED, ready to merge.** Branch `worktree-agent-ade5a6ffc963fa615`
>   (`0d487e8`, GREEN CI `32300153193`). Fixes "foe blocking → power attack" swinging at any range: now resolves
>   the specific blocking foe, latches it so the engine CLOSES to melee (`fMeleeReach` 200u, INI-tunable), and
>   swings only in reach. Passed Fable review (0 findings). Bundle with the cast rebuild in ONE deploy.
> - **PROCESS GATE (marth):** Fable review BOTH the cast rebuild AND power-attack BEFORE pushing/merging. When
>   reviewing a worktree branch, agents MUST read the branch's WORKTREE (`cd <worktree>`), NOT the main repo (a
>   first review read `main` by mistake and falsely refuted everything). Don't merge the churn branches
>   (`e32cf14` etc.) — the rebuild supersedes them.
> - **LOCAL FABLE REVIEW: DONE + CLEAN (2026-08-19).** 6-dimension multi-agent review of the 67-commit diff
>   (`v1.0.64`..main), each finding adversarially verified. **Zero SEV-1/SEV-2.** Two SEV-3s, both NON-blocking
>   follow-ups: (a) `Logistics.cpp:4438` OOC hostile cast's LoS wall-gate is inert (Check without a Want seed →
>   Unknown passes); (b) `ProgAllocator.cpp:171` NodeIndex first-wins makes FindNode order-dependent on a
>   duplicate FormID (only bites a malformed/overlapping catalog — PLAUSIBLE, pathological). Cloud ultrareview
>   stays ABANDONED (no access). **Phase 2 (`./release.sh` package + `git tag`) + tag-push stay HELD** until the
>   field test passes AND marth says go. Then: rewrite the STALE CHANGELOG v1.0.65 entry (predates the cast
>   overhaul + RC fixes — 69 commits) + Nexus bbcode (1.0.62→65). Full cast saga: `Docs/CAST-DELIVERY.md`.
> - **(prior) v1.0.65 RC field-fix batch MERGED + CI-GREEN (`b63beb9`); cast-delivery rewrite field-pending.**
> - **CAST DELIVERY = UNIVERSAL DIRECT FORCE (`b63beb9`, sha `b0c65aae`, deployed). READ `Docs/CAST-DELIVERY.md` (canonical) BEFORE touching ANY cast path.** The concentration-unification `5f8e873` (below) REGRESSED heals: it routed OOC concentration through the AI PACKAGE (`ConcentrationCast`→`Packages::CastAt`), which §4.6-declines every tick for PACKAGE-LOCKED custom followers (Lucien 2F00591F, his quest owns the alias at prio 80 > MFO 60) — so his player/ally heals stopped. marth: heals worked in the public build, "avoid that [package] route for anything, always use the known working force." Fable OWNED the fix end-to-end (`fable-cast-solve`) after ~10 high-effort turns of my incremental mis-steps + a Fable review. FINAL: every concentration cast + forced effect delivers via DIRECT `CastSpellImmediate` onto the target (package-lock-proof), self+target, combat+OOC unified via `CastTargetDirect`/`CastSelfDirect`. Package removed from concentration delivery; 2 FF paths keep it WITH direct fallback (no dead cell for locked followers). Gaps closed: **1s heal re-apply cadence** (`kConcApplyPeriod`; was silently 4s=¼ throughput), **all `CastSpellImmediate` MainThread::Post'd** (fixed 2 off-worker calls incl. `CastOn` combat FF = the 1.5.x `act.cast_target` AV frame), **combat consent-coherence proven** (AI stays denied, direct channel always delivers, can't deadlock), ward-release + magicka-clamp. Bounds unchanged (self heal 6s/ward 15s; foe 1-4s; heal-until-topped). **FIELD-WATCH:** `FORCE-CAST … magicka X→Y` ~1/s while wounded + HP climbing, `concentration (direct force)` in combat, ZERO concentration `[pkg] DECLINED`. Residual risk (Fable-flagged): if a log shows `[consent] HARD-ABORTED … (concentration unbounded)` naming the GAMBIT spell mid-stream, add a `StreamLive`-style registry-keyed CheckCast exemption (per doc), NOT a package return.
> - **(superseded) CONCENTRATION FULLY UNIFIED (`5f8e873`, sha `5118941`, deployed).** marth pushed hard here — "don't
>   miss previous solutions, make all cases work." MFO ALREADY had the channel (`ConcentrationCast`,
>   bounded package stream, v1.0.58) AND the self solution (`CastSelfDirect`, #67 REVOKED — self-conc is
>   NOT barred). The only gap was the OOC logistics path never ROUTING to them. Fixed: new public wrapper
>   `Actuation::CastConcentrationAt` over `ConcentrationCast`; OOC concentration (player/ally/foe) routes
>   through it; self-conc → `CastSelfDirect`. BOUNDS (single source `ConcentrationHold` + caps): foe
>   offense 1-4s (LoF-gated), heal 6s/until-topped, utility 4s; **self heal 6s cap, self ward/utility 15s
>   cap** (`kConcSelfUtilityCap`, marth's call — NOT 4s: CastSelfDirect is non-rooting so a shorter cap
>   only flickers the ward). FF self-buffs keep authored duration. The ff0cb48 instant-apply heal-stream
>   stopgap is GONE; a latent OOC foe-offense UNBOUNDED-freeze risk was found+fixed. Full spell×target×
>   context matrix in the feat/unify-concentration-routing agent report — every cell WORKS, none barred.
>   LESSON (see [[self-concentration-gambits-barred]] memory, now flipped to RESOLVED): read
>   `ConcentrationCast`/`CastOn`/`CastSelfDirect` + concentration docs BEFORE designing cast behavior.
> - **⛔ STILL HOLDING the cut.** The 6 RC field issues + 3 follow-up field reports (logistics ally/player
>   heal, off-role shed-drop, concentration unification) are ALL FIXED, merged, CI-GREEN, and DEPLOYED to
>   the deck (`5f8e873`, sha `5118941`). Re-cut ONLY after marth
>   field-re-probes AND says go. **Two follow-ups on top of the 6 (`1fad7e5`):**
>   (A) **`8a369d5` — logistics "Ally HP below" now heals the PLAYER.** The ally SELECTOR (`PickAlly`)
>   already included the player, but the OOC cast dispatch routed a beneficial `cast_target` onto a
>   resolved ally through `Packages::CastAt` (the FOE-aimed alias-0 package), so it never landed. Fix:
>   `immediate = !selfPkg && !castAtFoe` where `castAtFoe = cast_target && hostile spell && foe target`;
>   beneficial/ally casts now DIRECT-apply (CastSpellImmediate) like combat `CastOn`/`CastAuto`. Combat
>   had no hole. (`Logistics.cpp`.)
>   (B) **`6831959` — off-role weapons: no combat shedding, DROPPED on the floor after battle (no player
>   handoff).** `ShedOffRoleWeapon` was firing during `IsInCombat` flaps mid-fight and HANDING the player
>   the weapon. Now: a 3s post-battle dwell (`g_lastCombatSeen`, stamped by `Logistics::NoteInCombat` from
>   Scheduler's in-combat branch — resets on any real combat frame so a lull can't mature it) gates it;
>   ALL off-role weapons `DropObject` on the floor via `MainThread::Post` (FormID-capture, VR skips+logs);
>   the RemoveItem-to-player handoff + "hands you a X" toast are GONE; no INI knob. Guards kept (never
>   disarm, skip stock/creature/socketed/excluded). marth: MFO never looted the mace (weapon loot is
>   upgrade-only in the dominant class) — vanilla follower AI grabbed it; MFO now just disposes of it. **The 6 fixes** (3 worktree agents, disjoint files):
>   (1) **prog prereq `==`→`>=`** — `OwnsPerkForm` walks `nextPerk` forward so owning a HIGHER perk rank
>   satisfies a lower-rank prereq (`ProgAllocator.cpp`); (2) **AUTO heal fanned to full-HP members** —
>   effect-driven `SpellHealsHealth`/`IsHealEffect` gate so ANY health-restoring spell is filtered by
>   per-target need (player runs the same `consider` gate); `Choice` now carries the firing rule's HP
>   threshold (`Actuation.cpp`/`Evaluator.*`); (3) **robotic recast** — `g_beneficialRecast` per-(caster,
>   spell) suppression = authored duration × `fBeneficialRecastFrac`(0.85) × ±`fBeneficialRecastJitter`(0.20)
>   jitter (new INI knobs); (5) **concentration caught by DoT filter** — concentration spells bypass the
>   already-active/DoT gate entirely; (6) **Magelight "when dark" spam** — robust active detection
>   (HasMagicEffect OR active-effect-list scan by spell) + the #3 suppression; (4) **looting broken**
>   (Fable) — scene-package THEFT mid-walk no longer stickies loose piles (theft guard pauses stall clocks,
>   re-asserts claim, transient-blocklist only), sibling-follower fail-map churn age-gated (≥10s), single-cell
>   scan → 3 actor-anchored attached cells (crash4-safe) so a table loots OUT (`Logistics.cpp`).
>   `kNoProgress` 7s→5s. See scratchpad `RC-issues.md` for the deck evidence.
> - **VENDOR FEATURE REVERTED OFF MAIN (marth's call).** The town-update vendor spell-tome feature had been
>   auto-merged to main+origin (errant 12:30 cron, gated dark) and re-bumped VERSION to 1.0.65. Reverted:
>   main force-reset to the clean pre-vendor base + the 3 RC fixes, VERSION back to `1.0.64`. Vendor work
>   PRESERVED on branch `feature/vendor-spell-tomes` (origin) for the TOWN UPDATE — do NOT re-merge to a
>   mage-patch release. Design-calls still open: #75 equip-gate policy, §16 manual-points undo.
> - **#2 caveat (for marth):** the per-target heal gate covers the AUTO *fan* path (`Self/Always/world-gate
>   → Cast (Auto)`). An `Ally: Health < X% → Heal (Auto)` still routes to SINGLE-target (heals the one
>   wounded ally), so it never over-fanned. If marth wants "Ally < X%" to fan as an AoE heal, that's a small
>   `autoPick`-gate routing change — NOT yet done. **#3 caveat:** a non-concentration duration HoT heal is
>   now under the recast suppression like any buff (instant + concentration heals exempt).
> - **What v1.0.65 is:** the UNIVERSAL forced self-cast (`Actuation::CastSelfDirect`, direct effect+magicka,
>   NO equip/channel — see MAP §2 & `SPEC-self-cast-forced.md`) + **AUTO cast-target inference**
>   (`Actuation::CastAuto`: hostile → nearby foes, beneficial → whole party who needs it) + the full
>   **comprehensive review-fix batch** (`Docs/REVIEW-2026-08-18-comprehensive.md`, 6 Fable reviewers).
> - **All 6 waves MERGED to main** (`ec0e04f` = Wave 2 head; Waves 3/5 in `cb0d9ab`/`69fe287`; Wave 6 this):
>   - **Wave 1** — threading accessors: `Followers::IsTrackedFast(FormID)` + `ActiveSnapshot()` (any-thread
>     mirror, closes the combat-thread `IsTracked` UAF); `Diagnostics::PausePump/ResumePump` +
>     `PumpTickGate` (resumable worker-quiesce for `SaveCallback`, Dekker TOCTOU close).
>   - **Waves 2–5** — combat F3 tri-state (Refreshed→transparent NoOp), combat dispel-beat window, ally-
>     selector friendly-fire refusal, progression snapshot reads, economy stock-gear/StripCorpse dibs,
>     worker-equip race, magicka clamp, DoT recast (`fDotRecastBurstRatio`), + more.
>   - **Wave 6 (this)** — (1) logistics `cast_target` MANUAL pick now fires via the shared public
>     `Actuation::ResolveCastTarget` (was silently dropped); (2) `Board::PublishSnapshot` roster reads
>     moved to `ActiveSnapshot`/`IsTrackedFast`; (3) item-2b `Followers::BoardEditScope` tripwire —
>     documents+asserts that a main-thread board Prog edit never INSERTS into g_followers (rehash);
>     (4) new **INVARIANT #74** (BSJobs-vs-main distinct threads, mutual exclusion UNPROVEN → off-worker
>     reads use the Wave-1 mirror); (5) docs refresh (CLAUDE/MAP co-save 4 records/PRGN v4/FWPN v1,
>     Wave-1 API, cast semantics, Refresh-on-worker, Packages line drift).
> - **STILL PENDING before the v1.0.65 cut:** (a) **deck field re-probe** of `1fad7e5` — confirm the 6 RC
>   fixes hold (no Magelight spam, humanlike light recast, heal only the wounded, concentration heals steady,
>   prereq ranks unlock, looting completes a room fast); (b) **cut + tag** v1.0.65 + Nexus bbcode (still owed
>   1.0.62→65) + changelog. Vendor feature is NO LONGER pending here — reverted to `feature/vendor-spell-tomes`
>   for the town update. Saves are VERIFIED SAFE — no co-save regression in the batch.
> - **DESIGN DECISIONS AWAITING MARTH (do not decide unilaterally):**
>   - **#75 equip-gate policy** — how aggressively the CheckShouldEquip gate should clamp the AI's own
>     re-arm vs. letting it drink/scroll/shout; current 30-vtable list excludes weapon/potion/scroll/shout.
>   - **§16 manual skill points** — retroactive repricing on level-up + NO undo of an allocated point
>     (a spent manual point can't be refunded). Flagged as a deliberate design choice to confirm, not a bug.
>
> **▶ (superseded) RESUME (2026-08-17 PM) — v1.0.64 SHIPPED; crash queue next.**
> - **v1.0.64 RELEASED & TAGGED — DLL `3832128e`, deployed custom-modlist (Tuxborn PENDING deck wake).**
>   Field-verified good by marth (Lucien: dagger-only, clean cast↔melee handoffs). Tag `v1.0.64` pushed;
>   `releases/v1.0.64/` archived. Main files only (release.sh excludes the addon). Last PUBLIC Nexus =
>   v1.0.61; **Nexus bbcode still owed, spans 1.0.62→1.0.64** (exact-cast, equip-override, this batch).
>   This release folds in, all Fable-reviewed (two passes, SHIP):
>   - **addon Fable fixes** (`6a1405e`): PRGN v4 plugin-qualified class identity, OR-tail prereq,
>     PerkKnownToCatalog, board economy strings from snapshot.
>   - **equip-override = FFXII TRUE-OVERRIDE** (`1560bea`/`66716da`): a #65 CAST class override no
>     longer defeats an active equip gambit's stance clamp (Lucien dagger↔spell thrash). Arms the
>     CheckShouldEquip gate; higher cast gambit still left-hand casts (gate exempts WantedSpell);
>     reverts on POSITIONAL known-false (equip rule above the scan stop w/ equipHeld==0).
>   - **base-class mage sidearm** (`c97035f`): melee-loot contract keys on combatClassOverride, not the
>     gambit — base Mage (Cast==3) = daggers-only for BOTH loot AND the combat gambit; spellsword
>     (Melee/Ranged class) = full role. Gated bMageDaggersOnly.
>   - **loose health potions** (`cb214a8`): join the route-2b acquire whitelist (walk + ActivateRef);
>     ownership gate still skips owned inn/shop/home stock.
>   - **hysteresis** (`fa90004`+`7a5956f`): melee-clamp release gated on a per-follower Temperament
>     dwell (3.0s±1.0s) of SUSTAINED known-false — reads human; Fable SEV-3 fixes (dwell refreshes on
>     unknown-held ticks too; erase debounced 2-tick; stale comment).
> - **NEXT (two tracks, ALONGSIDE):** (A) **CRASH QUEUE** ([[crash-reports-cast-target-1.5.x]]): 3
>   pastebins — MFO AV in `act.cast_target` (poisoned ptr +0x13) on SE 1.5.97 + a tbbmalloc/EngineFixes
>   heap crash. Diagnose via [bc] + CI PDB. (B) **FORCED SELF-CAST** — spec at
>   `Docs/SPEC-self-cast-forced.md`. **BUILT, GATED, awaiting deck probe** (branch
>   `worktree-agent-a9afe7fd5fe8c8e26`): dedicated **no-QNAM t6 self package** `MFO_CastPackageSelf`
>   (Forms `0x835`) on command-quest **alias 2**; `Packages::Begin`/`ConcentrationCast` self routes wired,
>   bounded via CastHold; ReleaseAll sweeps alias 2. Whole route is behind **`bCastSelf` (INI, default
>   OFF)** — it MUST NOT ship active until the isolation probe passes. §0.22 already field-proved probe
>   6's t6+no-QNAM ward casts clean (REVOKED #67) — the record shape is not the open risk; the untested
>   part is the PRODUCTION path (arbitrary self spell, in combat, alias fill/evict). **DECK PROBE (do
>   before trusting):** (1) load a save with the new ESP + `bCastSelf=0` → game loads = record shape is
>   load-safe. (2) `bCastSelf=1`, author ONE `cast_self` ward/self-heal gambit on ONE follower, trigger
>   in combat. CLEAN = `[pkg] … requested cast … on self (alias 2)` → `[cast] … CONCENTRATION … on self …
>   stream` and the ward raises, NO CTD. CTD at the cast = the production path still hits the cell → fall
>   back to a direct `ActorMagicCaster` channel + timed interrupt (spec §Risks). Still owed after a clean
>   probe: the deck LATENCY number (force-dispatch→ward-up ms by weapon class). Robust authoring pattern:
>   proactive "ward WHILE threatened" held as a stream, not reactive race.
> - Also owed: Nexus bbcode 1.0.62→64; Progression Add-On release + kit; MAP.md full refresh.
> - **CONCENTRATION (FINAL — DIRECT FORCE everywhere; see `Docs/CAST-DELIVERY.md`, canonical):** delivery is
>   the **known-working DIRECT FORCE** (`Actuation::CastTargetDirect` = `CastSpellImmediate` onto the target
>   + magicka deduct, NO package) in **BOTH contexts — OOC AND combat** (`ConcentrationCast`'s v1.0.58-65
>   package stream is REMOVED, marth's ruling), so a **package-locked custom follower (Lucien 2F00591F)
>   heals the player/ally and damages the foe everywhere** — the package `§4.6`-DECLINED every tick (OOC:
>   the c539257 regression, deck build 5f8e873; COMBAT: same decline + the consent hooks denying his own AI
>   = total lockout). The direct apply bypasses `CheckStartCast`/`CheckCast` (they sit on the AI pipeline
>   `CastSpellImmediate` skips, ENGINE_NOTES §0.13 — deck-proven: SELF-CAST applies land while the same
>   actor's AI casts are HARD-ABORTED), so deny-the-AI + deliver-directly is coherent. **CADENCE:
>   concentration re-applies every ~1s (`kConcApplyPeriod` — per-second authored magnitude/cost; the 4s
>   fCastCooldown pacing quartered heal throughput, "heals feel broken"); FF keeps fCastCooldown.**
>   **REAL-EFFECT CONTRACT (marth's ruling, FINAL — supersedes the interim RestoreActorValue recreation
>   AND the magnitude-zeroed sustain): a bare one-shot CastSpellImmediate applies ~0 of a per-second
>   concentration magnitude (b63beb9 A/B: magicka drained, HP flat on self AND player — rate × ~one
>   frame), so `SustainConcentrationEffect` attaches the REAL effect once per stream and sustains it:
>   each ~1s beat pins a real duration (stream window) + re-arms elapsedSeconds on that ONE ActiveEffect,
>   never touching the ENGINE-COMPUTED per-caster magnitude — the engine channels the number itself
>   (skill/perks/resists correct, EVERY archetype: waterbreathing/invisibility/ward just last). MFO owns
>   delivery + per-second cost deduct + bounds only; zero manual magnitude math remains. ONE sustained
>   HUD entry + continuous shader (effect VFX in scope; only caster POSE deferred); momentary sustained
>   effect dispels at end-of-stream only (it genuinely channels — cut it, never let it run unpaid).
>   Wired into self, target, AND AUTO applies. Field check: "conc effect ATTACHED" ONCE per stream (if it
>   repeats per beat the engine refused the sustain → fallback = engine-computed ae->magnitude per
>   second, never base values), ONE continuous HUD entry + visible shader, HP climbing at the caster's
>   own rate.**
>   Bounded/released by `TargetCastReconcile` (registry `g_targetCast`): hostile 1-4s LoS+LoF-gated on
>   every apply / heal 6s cap but re-applies while wounded / utility 4s; **dispel-on-release is
>   STICKY(ward)-ONLY so a heal flows uninterrupted** — release + re-stream, never a stop. Threading: every
>   `CastSpellImmediate` is `MainThread::Post`ed (the Logistics OOC FF inline call was the last off-main
>   one — fixed; prime suspect for the queued 1.5.x cast_target AVs). OOC FF-hostile-at-foe keeps the
>   animated package but now direct-force falls back on a `§4.6` decline (no dead cell for locked
>   followers). The old OOC `healStream` stopgap (ff0cb48) and the c539257 `CastConcentrationAt` package
>   wrapper are both REMOVED. **Self-concentration NOT barred** (#67 REVOKED): self → `CastSelfDirect`
>   (same 1s concentration beat), capped in `SelfCastReconcile` — HEAL `kConcHealCap` 6s / WARD
>   `kConcSelfUtilityCap` 15s (marth), dispel STICKY-only, FF self buffs keep authored duration. AUTO
>   (`CastAuto`) keeps its instant-apply broadcast for concentration (one package stream can't fan to N —
>   see report). Old "not working" report predates 1.0.53.
> - **THEN roadmap:** town update (#31), then the Roster addon (2nd ESL).
> - Deferred/known: MAP.md now TRACKED but STALE (PRGN v2 era) — full refresh owed (PRGN v4, #76
>   equip-override/hysteresis, base-class sidearm); PRGN v3-save wipe fully closed only for v4+ saves.
>
> **▶ §18 ADDON-API REFACTOR — DONE (Stages 1-4 shipped; addon fixes pending FF above).**
> Rebuilt fresh on current main (NOT the stale `esl-api-wip` branch, which predates the
> 2026-08-15/16 perk-gate fixes) using that branch only as reference. Contract = §18.6.
> - **STAGE 1 DONE (registration seam)** — DLL `1e3b…`→ **`804bd21`** (CI 31987673446): MFO.esp
>   ships `MFO_AddonManifest` sentinel KYWD (0x803); an addon = ONE FLST manifest whose
>   entry[0] is that sentinel; `Progression::Init` enumerates manifests (N addons) instead
>   of `LookupLoadedLightModByName`. MFO_Progression.esl now masters MFO.esp (own prefix
>   0x02 = OWN_PROG) + carries the manifest FLST. audit_esp.py derives own-prefix from master
>   count. NO save-format change. Deployed local custom-modlist; **deck field-verify PENDING
>   deck wake** (asleep during deploy) — confirm log `[prog] addon manifest … registered` +
>   board still opens before building Stage 2 on it.
> - **STAGE 2 DONE (save-critical, deployed) — DLL `38357016` (CI 31989899988), ESL `b1b3ef3f`.**
>   N-class model: `ClassDef{id,name,stance,skills,perkPriority}`, `Classes()`/`FindClassDef()`,
>   `SetClass(FormID)`; `ProgState.cls`→`clsId`. Built at Init by parsing each manifest's
>   classes-list FLST (entry[1]) → class-def FLSTs (MESG name + AVIF skills + PERK + `_Stance`
>   GLOB). Board prompt dynamic-N. **PRGN v2→v3**: class = 4-byte FormID (ResolveFormID) at the
>   old ordinal's field slot; v<3 load reads the 1-byte ordinal and maps 1/2/3→`g_classes[ord-1].id`
>   (reviewed vs INVARIANT #12 — field order preserved, v1/v2 readers intact). Generator emits
>   MESG 0x830-2 / `_Stance` GLOB 0x840-2 / class-def FLST 0x850-2 / classes-list FLST 0x85F.
>   Today's gate fixes (base-aware ownership, OR-group eval, condPrereq edges) preserved.
>   **FIELD-VERIFY:** existing followers keep their class across load (migration), class pick +
>   auto-scale still work, board opens, log `[prog] … class … declared`.
> - **STAGE 3 DONE (economy addon-declared, deployed) — DLL `ce8ac5a1` (CI 31992158112).** Every
>   economy value now read from the manifest's GLOB entries matched by editor-id SUFFIX
>   (`AssignEconomyGlob`/`EdidEndsWith`): `_LevelsPerPerkPoint` default 2, `_SkillPointsPerLevel` **2**,
>   `_ManualSkillPointsPerLevel` **2**, `_SharedGrowthDivisor` 2, `_RespecRapportCost` 500, `_SkillCap` 100,
>   `_DevCmd` live. DLL supplies defaults when absent. Manifest FLST now 9 entries (sentinel + classes-list
>   + 7 econ GLOBs). **ALL transitional coupling removed** — `kAddonPlugin`/`kAddonVersionGlob`/`AddonVersion`
>   /fixed `kGlob*` gone (grep-clean). Class model + gate fixes + PRGN v3 untouched. Econ record shape frozen
>   in DESIGN §18.6 for the API doc. **FIELD-VERIFY:** log `[prog] economy: _SkillPointsPerLevel = 2 (from …)`,
>   perks 1/2 levels, followers get ~2 skill pts/level.
> - **STAGE 3 REMAINDER — BOTH DONE.** (a) **Skill-menu position memory** shipped, DLL `c9742c4d`
>   (Board.cpp, keyboard-focus restore on apply-popup close). (b) **Addon MCM tab, entirely in the ESL**
>   — DLL `d30b7a22` (CI 31995641610): the ESL ships `MFOP_MCMQuest` (VMAD→`MFOP_MCM.pex`), its own
>   `Config/MCM/Config/MFO_Progression/config.json` (6 GlobalValue sliders bound to the economy globals) +
>   `SEQ/MFO_Progression.seq`; the DLL re-reads the manifest economy on menu close (`ReloadEconomy`/
>   `OnMenuClose`, MainThread-posted) — GENERICALLY, never naming the addon. **MFO.esp byte-unchanged;
>   zero `MFO_Progression` code refs.** Deployed local custom-modlist (`d30b7a22` + `MFOP_MCM.pex` + MCM
>   config + SEQ); **deck field-verify PENDING deck wake + Tuxborn scp retry**. FIELD-TEST (in-game only, no
>   CI): the "MFO — Follower Progression" MCM tab shows 6 sliders; moving one + closing the menu changes the
>   economy (log `[prog] economy reloaded on menu close`). Papyrus compile pipeline proven (`tools/compile.sh`).
> - **BOARD-EXTENSION API — SCOPED (not built):** `Docs/BOARD-EXTENSION-API-DESIGN.md` — two tiers
>   (Tier 1 declarative ESL/JSON panels via the manifest + GlobalValue/Papyrus; Tier 2 native companion-DLL
>   tabs via a `MEO_API.h`-style versioned interface + stable C draw shim). Recommends Tier 1 first. Frozen
>   into ADDON-API.md when built. marth wants it documented + available for third parties.
> - **Tooling now documented:** `Docs/TOOLING.md` (Papyrus compile, MCM-Helper pattern, ESP/ESL generator,
>   audits, two-deck deploy) — the pipeline the next session no longer reconstructs from MEO.
> - **STAGE 4 DONE — `Docs/ADDON-API.md` written (the frozen third-party contract).** Sentinel KYWD +
>   manifest FLST layout (entry[0]=sentinel, one classes-list FLST of class-def FLSTs {MESG name + AVIF
>   skills + PERK priority + `_Stance` GLOB}, economy GLOBs by suffix + defaults, master reqs, PRGN
>   discipline) + MFO_Progression.esl as the worked example; linked in Docs/INDEX.md. **The §18 addon-API
>   detachment is COMPLETE — the runtime "reproducible by a third party with only an ESL" bar is met.**
>   Remaining before the addon's Nexus release: the MCM-tab injection + skill-menu memory (Stage 3
>   remainder) and packaging/kit.
> - Also pending (independent files, [[field-notes-queue-2026-08-17]]): slot-empty looting (#1), mage sidearm
>   loot (#2), coin-purse gold (#3), ally-gambit-includes-player (#4).
> - **STAGE 4:** `Docs/ADDON-API.md` (frozen third-party contract) + MFO_Progression.esl as
>   the worked example. This is the Nexus-release gate for the addon.
> - **Known-good fallback:** tag `esl-fieldverified-2026-08-13`. After the addon: **Roster
>   addon** (separate ESL), then town update (#31).

> **#74 COMPONENT 2 BUILT (2026-08-11) — the ALLOCATOR backend + MFO_Progression.esl +
> dev harness — awaiting marth review + CI.** New `native/ProgAllocator.cpp/.h` (design
> §4/§5/§6/§8/§15; consumes component 1's frozen catalog, ProgProbe untouched). The
> LOCKED model: AUTO skills / MANUAL perks; class gate (no skills until a concrete
> Melee/Ranged/Mage pick — mirrors into #65 combatClassOverride, same ordinals); perk
> earn = 1/player-level × scarcity (catalog effectiveRanks÷totalRanks); Shared Growth
> ON = benched at ESL-divisor half rate (active earns at the player's RATE, never an
> instant catch-up — bench-lag is the price); first class-set = level-match + one-shot
> veteran grant (level-matched, scarcity-scaled, no skill bonus); respec = perks
> refunded + −500 rapport via new `Rapport::Spend` (not rate-scaled); v1 unique-base
> only + never builds on natively-owned perks. §5 gate enforced in the backend
> (prereq via parentPerkIDs any-parent-owned + rank order + `perkConditions.IsTrue
> (follower,follower)` at apply; named `[prog] allocate REJECTED` lines). Engine writes
> are the three probe-proven paths only (P1 TESNPC::AddPerk+ApplyPerksFromBase with
> rank-K-replaces-K−1; P2 §4.2 reconcile with adopt-natural + never-below-natural
> clamp; P3 GetPerkIndex-guarded reapply, lazy via the poll until the actor resolves).
> Level poll = MainThread::Post self-chain (~2s), generation-guarded, started at
> kPostLoadGame. Co-save: NEW independent record `'PRGN'` v1 (header lastPlayerLevel;
> per follower flags/class/level/remainder/unspentPerk f32/perkAlloc/skillAlloc/
> baseline; ResolveFormID-or-drop, off-catalog perk allocs drop+REFUND; saved even
> when the ESL is absent so disabling the addon never eats the data). The ESL is now
> EMITTED by MFO_GenerateESP.py (out/MFO_Progression.esl, ESL-flagged, Skyrim.esm
> master, no SEQ): GLOBs 0x800 MFOP_Version=1 / 0x802-0x807 economy knobs (perk/lvl,
> skill/lvl, shared divisor, respec rapport 500, veteran mult, skill cap) / 0x808
> MFOP_DevCmd; FLSTs 0x810-0x812 MFOP_ClassSkills_* (ordered AVIF priority, dumped
> vanilla ids incl. Illusion=AVMysticism 0x45B; DLL maps via live ActorValueList,
> triangular weights + dominant-sibling pruning → Melee lands 40/30/20/10) and
> 0x818-0x81A MFOP_ClassPerks_* shipped EMPTY (xEdit extension point; DLL falls back
> name-agnostic); KYWD 0x820 MFOP_Enrolled reserved (not stamped in v1). DLL reads
> GLOB record DEFAULTS at kDataLoaded (§10). audit_esp.py now has per-plugin profiles
> and audits BOTH files (no args); package_test.sh ships the ESL in the test zip.
> DEV HARNESS (`bProgHarness=0` default, INI-only + `iProgHarnessKey=40` apostrophe):
> one hotkey on the first unique teammate, verb from console `set MFOP_DevCmd to N` —
> 0=status 1=enroll 2=cycle-class 3=skills 4=alloc-next-eligible-perk 5=respec
> 6=economy dump; all `[prog]`-logged. New RE:: symbol for CI: `RE::BGSListForm`
> (everything else already in-tree). Shared-growth player toggle = `bSharedGrowth`
> (Config, MCM wiring later). NO version bump, NOT pushed.
> **Adversarial review round 1 FIXED (same day):** SEV-1 — ReconcileSkill stored the
> REQUESTED points, so a cap-saturated write under-recovered natural and a later shrink
> (class change / drift-watch dominance re-pick) wrote the base BELOW true natural into
> the save. Fixed both ways: `points` now stores the APPLIED delta (desired−natural,
> exact recovery), AND the serialized enrollment baseline is a hard floor on natural
> and on every write — SetBaseActorValue has exactly ONE call site (ReconcileSkill), so
> no path (class change, drift-watch, respec, reload) can leave a base below the
> captured natural; a pre-fix-corrupted save self-heals on first post-load reconcile.
> L1: reapply sibling-clear could RemovePerk a natively-appeared rank — now DEFERS
> (touches nothing, named line) and GateNextRank freezes upgrades whose own rank form
> is no longer on the base. L2: co-save `av` ordinals validated against the 18-skill
> set on load (droppedAv counter), not just counts. L3: PerkPointsPerLevel /
> SkillPointsPerLevel / SharedGrowthDivisor / VeteranCatchupMult GLOBs now FNAM 'f'
> (float-typed, fractional-authorable in xEdit; DLL unchanged) + audit lockstep check.

> **#74 ROUND 5b (2026-08-12) — vertical-axis DATA-TRACE fix: constellation position
> = GRID + FLOAT OFFSET.** marth (One-Handed field test): Penetrating Strikes drew
> BELOW Weapon Mastery — inverted vs the game. Offline trace of the installed
> winning One-Handed AVIF (Requiem.esp) settled the convention with data: NEITHER
> float sign works alone (vpos-up: PS −0.10 < WM 0.00 → PS below, the exact bug;
> vpos-down: capstone Stunning Charge +2.2 lands at the bottom). The engine's real
> position is the COMPOSITE of the integer grid slot and the float fine-offset —
> x = gridX + hpos, y_up = gridY + vpos — which reproduces the game exactly: WM
> (2,0)+0.187/0.0 → y 0.0 bottom; PS (2,1)+0.187/−0.1 → y 0.9 STRAIGHT ABOVE WM
> (same x column); Stunning Charge (3,4)+2.2 → y 6.2 top. Cross-checked on
> Destruction: Novice 0.0 → Apprentice 0.9 → Adept 2.1 → Expert 3.0 → Master 4.6,
> every chain monotone upward. Board.cpp maps compX/compY with one screen-y flip
> (root at canvas bottom); median-NN normalization, fit clamp, Béziers, nav,
> culling, zoom, filter all unchanged. BONUS guard the trace exposed: real records
> carry UNINITIALIZED grid fields on the root section (~4.5e8) — perk-node
> outliers are now excluded from the bbox and clamped to its edge (rendered,
> selectable, never layout-fatal). NOT field-tested (round 5b).

> **#74 ROUND 5 (2026-08-12) — AUTHORED DOME LAYOUT replaces the tiers.** marth:
> combat trees tiered fine, MAGIC trees were terrible under round-4 Kahn tiering —
> and layout must be universal (Vokriinator-scale merges he can't test). The tree
> now renders from the catalog's authored hpos/vpos (the game's own constellation
> coordinates, shipped by every perk mod by construction). LAYOUT only — §5 gating
> untouched. Normalization: kept-set bbox → origin, vpos flipped (root at bottom),
> scaled by the tree's MEDIAN nearest-neighbour distance (one unit ≈ one typical
> node gap at any authored scale; a lone close pair can't inflate it; coincident
> nodes get a tiny deterministic nudge, never amplified). Per-frame fit-to-canvas
> clamped to a 110–300px typical gap ×zoom: dense trees scroll at readable density,
> tiny trees don't stretch. Presentation: vertically-eased cubic edges (soft wide
> underlay + thin core = tapered constellation look; lateral edges ease straight),
> soft glow on available nodes. Explicit nav (geometry-agnostic — scoring runs on
> the normalized units), culling, zoom, filter, 90%-window, economies, save-safety
> all unchanged. Kahn/condPrereq layout edges removed from the board (IsTrue still
> gates; catalog field stays for the census). NOT field-tested (round 5).

> **#74 ROUND 4b (2026-08-12) — Pyromancer acceptance TRACE + manual-skills =
> REPLACE.** (1) **The falsifiable trace (design doc §17 has the full data):**
> offline parse of marth's INSTALLED winning records (custom-modlist/Requiem
> profile; winning Destruction AVIF = Requiem.esp, 18 nodes) with the round-4
> classify/bridge/gate pipeline ported over the real data. Verified: Novice
> Destruction (root child) classifies EFFECTIVE/kept — the entry gate is intact;
> Pyromancy's bridged prereq set = exactly {Novice Destruction} (nothing bridged
> past, rootLine false); its perkConditions independently carry HasPerk(Novice)==1
> + Destruction>=25; three-state gate: nothing owned → unavailable, everything-but-
> Novice → unavailable, Novice owned → available. Gate keys on OWNERSHIP of the
> nearest kept parent, never structural reachability. **ONE real gap exposed +
> fixed:** Requiem's entry-less script-driven perks (Cremation/Deep Freeze/
> Electrostatic Discharge/Impact) were classified DEAD → their children's
> HasPerk conditions (Fire/Frost/Lightning Mastery) could never pass — the whole
> Mastery tier was permanently locked. Entry-less perks are now kMARGINAL:
> takeable for a point (as the player pays), dimmed-passthrough-visible when an
> effective descendant needs them — the player-identical chain restored. Field
> sighting likely explained by "Requiem - SPID Apprentice and Novice Perks for
> All Followers" granting Novice natively (legitimate availability, subtle native
> rendering); re-check on the deck. Trace tool: session scratchpad pyro_trace.py.
> (2) **Manual skill points now REPLACE auto growth (marth reverses "additive" —
> stacking was overpowered):** while ON, auto per-level growth is FROZEN at the
> stint baseline (RecomputeSkills effAutoLvl); OFF→ON re-latches the baseline
> (fresh stint, pool from 0); ON→OFF banks the stint's levels into NEW PRGN-v2
> field `manualExcludedLevels` so resumed auto never back-fills manual levels —
> no double-dip in either toggle direction, all fields change only on toggle
> transitions (replay-safe). Class enrollment baseline stays. Tooltip/hints now
> say REPLACES unambiguously. v2 layout extended (still never shipped — no
> migration).

> **#74 ROUND 4 POLISH (2026-08-12) — marth: round 3 "much better"; this pass fixes
> prereq ordering + menu feel.** **Prereq root cause (the real one): catalog pass 2
> recorded FILTERED direct parents (Requiem/Ordinator entry-less marker perks,
> classified dead) as the prereq truth — unallocatable through MFO, so whole
> subtrees were permanently locked AND their children drew as root-row orphans
> (tier 0, no edge): "order of unlocked perks doesn't respect prereqs" exactly.
> FIX: pass 2 now BRIDGES each prereq line through filtered nodes to the nearest
> KEPT ancestors (drawable edge + §5 truth, vanilla ANY-line rule; a line reaching
> the root through only-filtered nodes = root-reachable). perkConditions.IsTrue on
> the follower stays the final authority on top (an overhaul's HasPerk conditions
> still bind).** Also: rank-1 `HasPerk X==1` conditions extracted into the catalog
> (`condPrereqPerkIDs`) and added as TIER edges so visual order matches the
> conditions authority; tiering itself is now Kahn longest-path (strict topological,
> cycle-defensive) replacing the bounded relaxation. **Feel sweep (each a real
> state-machine bug, reasoned frame-by-frame):** (1) the A press that OPENED the
> tree window instantly opened the seeded root's take popup (same-frame edge) —
> release-guard added (r1Ready pattern); (2) scroll-home and follow-scroll fought
> in the same frame (SetScroll lands next frame; the clamp read stale scroll) —
> home mutes the clamp that frame; (3) continuous follow-scroll made the mouse
> wheel unusable (yanked back every frame) — follow now runs on INTENT only (pad
> move/zoom/filter reflow); (4) a parked deck cursor over the canvas stole the
> pad's selection every frame — hover steers only while the mouse MOVES; (5) ImGui
> key-repeat (20/s) overshot nodes — moves throttled to ~8 hops/s; (6) zoom
> shifted the layout under the selection — LB/RB now recentre ON the selection;
> (7) the marginal toggle reseeded to root, losing your place — selection restored
> by node id + pulled into view; (8) an all-filtered tree drew a blank canvas AND
> its gated input block ate [Y]/[View]/zoom (stuck) — message drawn, window
> controls moved outside the empty gate. Census dump updated (bridged parents +
> condPrereq counts; the old off-board delta underflowed). Design doc §17 round-4
> addendum. Economies untouched (perk floor(level/3)−native−spent; manual flat
> 5/level; ReconcileSkill single-site + floors intact). NOT field-tested (round 4).

> **#74 DECK ROUND 3 (2026-08-12) — field test 2 rebuild: explicit nav, tiered tree,
> filtered perks, derived perk economy.** Commit on top of 6080d1c (which IS CI-green,
> run 31614543597). **P1 root cause of two dead rounds: ImGui spatial auto-nav can
> only move to SUBMITTED items — virtualization culls them and nothing seeded focus;
> deck has no mouse. ABANDONED.** The tree window now runs EXPLICIT selection nav:
> everything in it is NoNav (PushItemFlag); a selected-node index seeds to the root
> row's middle node on open, d-pad/arrows (+LStick keys; the hook folds the stick
> into d-pad anyway) move it by deterministic nearest-in-direction over the LAYOUT
> (forward projection + 2.5x lateral penalty) — pure geometry, so culled nodes are
> reachable and the canvas follow-scrolls to the selection every frame; A/Enter/E
> opens the detail popup (its Take Selectable keeps ImGui nav — listPopup pattern);
> mouse hover/click steer the SAME selection. Pad controls: LB/RB zoom, [Y] next
> tree, [View] show-marginal, [B] close (popup-native). **P2 (skills invisible):
> branch order bug — `!eligible` was checked BEFORE `enrolled`, and eligibility
> (teammate/dismissal quirks) can flap at runtime, blanking an enrolled follower's
> whole UI. Now enrolled-first; eligibility only gates enrollment. Belt+braces: the
> skill list renders from the allocator's 18-line snapshot (compile-time names,
> engine-read levels — can never be blank), catalog joined per-row by AV, failed
> join degrades to a visible "no tree".** **P3:** NPC-dead perks never reach the
> catalog (comp 1); MARGINAL now hidden by default, kept as dimmed passthroughs when
> an effective descendant needs the prereq (needed-fixpoint keeps every parent of a
> kept node → edges never dangle); "Show marginal" checkbox + [View]. **P4 (marth
> SIMPLIFIED mid-round, supersedes rate×scarcity): perk points are DERIVED, never
> stored — max(0, floor(level/3) − nativeTreePerksAtEnroll − ranksAllocated).**
> Native tree ranks counted ONCE at enroll (serialized, PRGN v2); refunds automatic
> (respec/dropped allocs remove the debit); curve L10→3, L25→8, L50→16 minus
> pre-trained. 0x802/0x806 GLOBs now unread (kept in the ESL for id stability); v1
> co-save's stored pool read-and-discarded. **Manual skill points (also
> simplified): flat 5/level, hardcoded** — pool = (level − baseline)×5 − applied;
> 0x803 stays auto-scale-only. **P5:** dome coords replaced by a TIERED layout —
> tier = prereq depth, roots bottom row, siblings hpos-ordered (stable L-R only),
> centered rows; cached per (skill, marginal-toggle); culling + zoom kept; explicit
> nav works on any layout. Design doc §17 written (+§16 rate corrected). NOT yet
> field-tested (round 3).

> **#74 §16 MANUAL SKILL POINTS (2026-08-12) — per-follower toggle, built on the new
> design lens.** New design-doc §16 engrains the lens (marth): every auto-behavior is
> a DEFAULT, never a cage — manual override always exists (mage + multiclass builds
> are the motivating cases). The toggle ("Manual skill points", OFF by default, a
> nav-focusable Checkbox under the perk-point headline) banks a VISIBLE pool per
> progression level at the existing `MFOP_SkillPointsPerLevel` GLOB rate (0x803
> reused — no new record, no generator change), ADDITIVE on top of class
> auto-scaling. Spend: selecting a skill row with manual ON opens an action popup —
> "Apply 1 skill point (N -> N+1)" (DontClosePopups, pump-able; backend re-validates
> the pool per press so a stale double-A refuses, never over-applies) or "Open perk
> tree"; manual OFF keeps the old row-opens-tree behavior; tree-less rows become
> selectable under manual so points can go anywhere. **Save-safety (SEV-1 lesson
> baked in): NO incremental accumulator** — pool = floor((level − manualBaselineLevel)
> × rate) − manualPointsApplied, a pure function of two serialized baselines;
> baseline latches ONCE at first enable (off/on cycling can't farm or forfeit);
> apply routes through the ONE SetBaseActorValue site (RecomputeSkills →
> ReconcileSkill, target = auto share + per-skill manualPoints, baseline floor,
> applied-delta recovery); refuses at skillCap instead of absorbing into the clamp;
> manual-carrying skill entries survive class changes (override outranks default).
> Co-save PRGN **v2**: flags bit 0x10, manualBaselineLevel/manualPointsApplied u16,
> per-skill manualPoints f32 — version-guarded, value-validated, ON-without-baseline
> loads as OFF. Board seam: BoardFollowerView.manualSkills/manualAvail,
> BoardSkillLine.manual, snap skillPtsPerLevel/skillCap; EditKinds ProgSetManual /
> ProgApplySkillPoint (param carries the AV ordinal, the SetClassOverride shape).
> Respec still perk-only (does not touch manual skill points). NOT yet field-tested.

> **#74 COMPONENT 3 DECK FIELD FIXES (2026-08-12) — three field-test failures fixed,
> tab flow redesigned.** (1) *Perks un-selectable on deck* — ROOT CAUSE: the tree lived
> in a plain BeginChild and ImGui directional nav does NOT cross into a non-flattened
> child window (ScrollY tables work because their inner window IS nav-flattened — why
> Gambits never hit this); on the deck there is no mouse fallback, so the pad could
> never focus a node and A had nothing to press. Not the edit wiring, not the §5 gate.
> The canvas child now carries `ImGuiChildFlags_NavFlattened`, and the perk-point count
> is a HEADLINE (head font, always visible on the tab, in the tree window header, and
> inside the take dialog) with a self-explaining zero line (earn rate x scarcity, live
> numbers; enrolling at player level 1 legitimately starts at 0 — SetClass's veteran
> catch-up is (playerLevel−1)×rate×scarcity). Every locked node states WHY (tooltip +
> detail popup — whyNot from the §5 gate); no silent no-ops. Bonus deck-visible bug:
> several UI strings used a Unicode em-dash the baked fonts' default (Basic Latin)
> glyph ranges can't draw — all UI literals are ASCII `--` now (allocator whyNot/
> blocker strings included). (2) *Tree far too small* — the tree now opens in a
> DEDICATED full-screen popup (the listPopup pattern scaled up: B/Esc-close, focus and
> the board cascade all native), sized every frame to 90% of the LIVE
> `io.DisplaySize` (rewritten per frame from the real backbuffer — deck 1280x800 and
> docked 1080p+ both land; nothing hardcoded), canvas + culling + zoom inside.
> (3) *Skill selection unclear* — the Y-only cycler is replaced by an explicit SKILL
> PICKER table (Gambits' proven ScrollY pattern): one row per catalog skill — name,
> level (+alloc accent; auto-scaled by class, never manually assigned), perks owned/
> total, and an accent "N to spend" indicator; A/click on a row opens that tree's
> window; Y still cycles trees from INSIDE the window. Flow now: tab → L1/R1 follower
> → [class prompt] → skill list w/ visible points → skill → full-screen tree → A to
> allocate → B back. NOT yet re-field-tested on the deck.

> **#74 COMPONENT 3 BUILT (2026-08-11) — the Field Orders "Progression" TAB.**
> Third board tab, emitted ONLY when MFO_Progression.esl is
> detected (`kTabCount` is runtime now; the View-cycle follows). Flow per §15: selecting
> an eligible UNENROLLED follower auto-pops the class prompt once per selection (Melee/
> Ranged/Mage via `ProgAllocator::ClassName`, nothing hardcoded, nothing assigned until
> the pick) → one `ProgSetClass` edit enrolls + sets class + auto-scales skills. Then:
> 18-skill strip (base + accent `(+alloc)`), per-skill tree canvas, node detail popup
> (desc/ranks/skill-reqs; available → "Take rank N (1 point)", locked → the unmet
> requirement, never a confirm — §5's UI leg), respec button + danger confirm popup
> (−500 rapport, default focus on Cancel). **Threading (the load-bearing bit):** the tab
> reads TWO immutable sources on the render thread — the frozen catalog (its designed
> lock-free contract) and a NEW value-only `BoardProgSnap` published by the allocator on
> the MAIN thread (g_prog's thread) behind a small mutex as `shared_ptr<const>`; the
> snapshot/render copies only bump a refcount. Publish cadence: PollTick per-frame check
> — open-edge, focus-change (L1/R1), or ~500ms; seeded at OnPostLoad so the tab exists on
> first open; cleared in ClearAll (stale-save views can't cross a load). Mutations queue
> new EditKinds (`ProgSetClass`/`ProgAllocPerk`/`ProgRespec`) that ApplyEdits re-posts to
> `MainThread::Post` (the harness-hotkey shape — NEVER the AddTask drain), where the
> allocator's §5 backend gate re-validates; each verb republishes for an immediate echo.
> **Tree render (Vokriinator-scale):** dome-coord layout (hpos/vpos normalized, root at
> bottom, land-on-root scroll), zoom 0.5–2.0, VIRTUALIZED — nodes outside the child rect
> +1.5 cells submit nothing (edges AABB-culled), so cost tracks the viewport, not tree
> size. Each visible node is an InvisibleButton → ImGui's OWN spatial gamepad nav walks
> the tree (d-pad), A activates, auto-scroll follows focus, and the B-cascade sees a
> child window — zero new input paths; L1/R1 party-switch + r1Ready guard copied from
> Gambits; Y = next tree. DELIBERATE deviations: §7's "X = respec/auto-spend" NOT bound
> (FaceLeft is ImGui's nav-windowing key — a real collision; respec is a nav-reachable
> button instead) and auto-spend has no UI yet (the allocator's `autoSpend` flag stays
> reserved; its poll doesn't consume it either — a comp-3.5 follow-up with the MCM work).
> Allocator API added (the comp-2/3 seam): `BoardNodeView/BoardSkillLine/
> BoardFollowerView/BoardProgSnap`, `SetBoardFocus` (render-side atomic),
> `PublishBoardViews` (main thread; full §5 gate walk only for the FOCUSED follower —
> one tree per publish), `CopyBoardViews`, + read-only `EnrollBlocker` mirror of
> Enroll's refusals for the "why not eligible" line. `<memory>` added to the PCH
> (shared_ptr — the v1.0.8 missing-header class). No ESP/ESL changes (classes/economy
> already in the ESL). NO version bump; pushed for CI.

> **#74 COMPONENT 1 BUILT (2026-08-11) — the PRODUCTION catalog reader — awaiting marth
> review + CI.** New `native/Progression.cpp/.h` (design §1/§2/§3; component 1 of 4:
> catalog → allocator → board tab → ESL). One read-only pass at kDataLoaded (main thread)
> over the fully-merged AVIF trees of ALL 18 skills (18, not 12: the §15 scarcity ratio
> needs the full player pool as denominator) → an IMMUTABLE frozen catalog of value-only
> `PerkNodeView`s (FormID/name/desc/grid/dome coords/parent edges/rank chain with display
> skill-req strings extracted from perkConditions kGetBaseActorValue-on-kSelf->=). The §3
> dead-perk filter is in: kQuest dead; kAbility effective unless every effect is behind a
> narrow player-pin (GetIsID/GetIsReference == player, AND, ==1); kEntryPoint via a
> 92-row static_assert-complete verdict table (combat/defense effective; lockpick/craft/
> commerce/UI dead; marginal set flagged, unknowns FLAG-never-kill). Zero-effective-rank
> perks are excluded but recorded with a per-perk reason; `parentPerkIDs` keeps filtered
> prereqs in the graph truth. Detection helper per §1 (`LookupLoadedLightModByName
> ("MFO_Progression.esl")` + MFOP_Version GLOB 0x800 record-default read) — absent = one
> named line, off. Since the ESL doesn't exist yet: `bProgCatalogDump = 1` (INI-only,
> default OFF, bProgProbe precedent) forces the build + a `[prog]` census dump (per-skill
> kept/marginal/filtered + rank pools, every filtered perk + reason, 3 spot-check nodes
> per tree, global scarcity ratio) for on-deck verification. Mutates nothing. Wired:
> plugin.cpp kDataLoaded (after Catalog::Load), Config, CMakeLists. NO version bump,
> NOT pushed. ProgProbe untouched (stays gated off; removed later).

> **#59 CONTINUOUS CAST-CONTROL FILTER (2026-08-12) — BUILT, awaiting marth redeploy +
> field test.** Deck evidence (Serana, EXACT): forced Sunfire fires and concentration is
> bounded, but BETWEEN forced casts her AI slips Ice Spike (000C969C) / conjuration —
> `[cast] … (their own spell, not ours)`. ROOT CAUSE: the whole slider filter (deny +
> CastExempt kind-filter) lived on the transient `g_want` latch — armed only while a
> cast rule wins the scan, dropped by `Clear` on any IsInCombat flap — and BOTH deny
> hooks fast-out un-latched (`ShouldDeny` line ~582 "not latched → never our deny").
> FIX (CasterConsent.cpp/.h + Scheduler.cpp): persistent per-follower `g_ctrl` map
> (follower → configured combat cast-gambit spells; own `g_ctrlCount` fast-out mirror,
> same `g_mx` leaf lock), repopulated EVERY combat service tick by the Scheduler (before
> the ready-beat/suppression early-outs; empty = control off / log mode / no cast
> gambits → erase), swept by Clear/ClearAll (combat end, dismissal, revert/load). New
> `CtrlUnlatchedDeny` runs the SAME slider policy latch-free in both hooks
> (CheckStartCast advisory + CheckCast pre-charge hard gate, the latter behind an
> explicit `actor->IsInCombat()`): gambit spells always pass (forced/animated path
> untouched); **exact (≥4) denies every other spell — fire-and-forget, summons, all
> schools**; **partial (1–3) applies the CastExempt kind-filter continuously (marth:
> "the partial filter will also need to be active constant")** — self-heal/heal/buff
> exemptions per level preserved. Normal kSpell only (potions/scrolls/shouts/powers
> untouched); concentration exact-bound, pacing, FFHold decay, miss detector all
> unchanged. Out of combat: completely hands-off (population is combat-branch-only,
> hard gate checks IsInCombat, world casters never enter the map). FIELD SIGNATURE:
> an exact-mode follower in combat logs NO `(their own spell, not ours)` — leaks now
> log `[consent] … DENIED own spell … continuous cast control (unlatched; gambit …)`
> or `HARD-ABORTED … (continuous cast control)`. No version bump, NOT deployed.

> **v1.0.62 — #75 WEAPON-EQUIP THRASH FIX + progression probe.** #75 (Fable-built,
> adversarially reviewed CLEAN + CI green): (1) both-hand idempotency in EquipWeapon
> (right-hand-only guard was the thrash trigger — a caster's off-hand weapon was
> invisible); (2) equip-order ownership — `CombatStyle::Want` gains an equip-order
> flag set ONLY by the Scheduler wantStance branch (explicit equip gambit), and a
> `write_vfunc` gate on `CombatInventoryItem::CheckShouldEquip` (0x0F) across the 30
> concrete spell/staff item vtables denies the AI re-arming a spell/staff while an
> equip order owns the stance (latched gambit spell exempt; fast-out atomic; leaf
> locks; VR-guarded; off-switch bWeaponStyleControl). **marth's SCOPING CALL: gate
> covers the equip GAMBIT ONLY — NOT the magicka-dry fallback or #65 class override.
> A mage backing off to spells when low on magicka is correct base behavior; don't
> override it. The bug was thrash, not commitment.** Bundled: the dev-only progression
> PROBE (bProgProbe=0 default, CI green) — the P1/P2/P3 sinker validation for #74; run
> it on Tuxborn (throwaway save) as the on-ramp to the real progression build. Field-
> test both: Serana keeps her ordered blade (`[wstyle] ... DENIED`); no thrash.

> **#74 PROBE BUILD WRITTEN (2026-08-11) — awaiting marth review + CI + field run.** New
> `native/ProgProbe.cpp/.h` (LOG-ONLY, throwaway): the three §13 sinker probes behind
> `bProgProbe = 0` (INI-only, Data/SKSE/Plugins/MFO.ini) + trigger key `iProgProbeKey = 39`
> (semicolon). Press once → picks first unique-base teammate, dumps the 12 combat-skill
> AVIF trees ([prog] census lines), P1 adds the first unowned ABILITY-entry perk via
> TESNPC::AddPerk+ApplyPerksFromBase (observable: HasPerk + the ability's MGEF in active
> effects, immediate + ~2s settle re-check), P2 writes OneHanded base +10 with §4.2
> reconcile logging. Later presses = status re-read (press after a level-up → P2 verdict).
> Save+reload → P3 GetPerkIndex-guarded reapply at kPostLoadGame logs baseCount/effectCount
> doubling verdict. Wired: Board.cpp hotkey (MainThread::Post, never AddTask), plugin.cpp
> kPostLoadGame, CMakeLists, Config, seed INI. NO version bump, NOT pushed. Watch `[prog]`
> in MFO.log; use a throwaway save (perk + skill writes are real).

> **#74 DESIGN PASS DONE (2026-08-11) — feasibility GREEN.** Full doc: `Docs/FOLLOWER-PROGRESSION-ESL-DESIGN.md`. AVIF perk-tree graph + PERK introspection verified in CommonLibSSE-NG → render + gate the real merged trees player-identically, NO Synthesis. Engine surprise: `Actor::AddPerk` is a NPC no-op → `TESNPC::AddPerk`+`ApplyPerksFromBase()` (SPID pattern, already live in LoreRim). ESL = 2 GLOB records, co-save `PRGN`, board 3rd tab, no storage. First build = a PROBE dev build (P1 entry-point-on-NPC / P2 base-AV-vs-autocalc / P3 reapply-idempotency — log-only) before UI. AWAITING marth's calls on: XP rate, veteran catch-up, Shared-Growth default, respec free/paid, MCM-detect mechanism, v1 unique-base-only, + 5 proposed additions.

> **v1.0.61 — creature weapons DELETED, not handed to player** (marth: a creature
> weapon is non-playable, useless clutter on the player too). `HealExcludedWeapon`
> (Logistics.cpp ~3304) now splits eviction like the v1.0.46 ARMOR fix: `IsCreatureWeapon`
> → `RemoveItem(kRemove)` DELETE; `Catalog::IsExcluded`-only (playable quest/unique)
> → `kStoreInContainer` hand-back as before. Also fixed the now-stale "Requires the
> regenerated catalog" comment (IsCreatureWeapon works off the DLL alone). CI-compiled.

> **v1.0.60 — #73 CREATURE-WEAPON LOOT FIX** (Fable-built, dotnet-selftested). User
> report: a follower looted a Giant's Club. ROOT: CrGiantClub (skyrim.esm 0x0461DA)
> + variants are creature weapons Bethesda left UN-flagged (record flags 0), 60 dmg
> vanilla / 200 under Requiem, byte-indistinguishable from a greatsword (kTwoHandSword/
> EitherHand/normal kwds) — MFO's flag-based IsCreatureWeapon + patcher both missed it.
> THREE parts: (1) DLL `IsKnownCreatureWeapon` — magic-static curated set (7 vanilla
> formkeys: 3 giant clubs, 2 sphere crossbows, DLC1FrostGiantClub, DLC2BenthicLurker)
> via LookupForm, OR'd into IsCreatureWeapon. (2) Patcher (Catalog.cs) general rule:
> creature-only-wielded AND creature-convention (Cr[UPPER] EDID or actors\ mesh), hard
> guard refusing Draugr*/AncientNord*, assertion, containers=humanoid evidence, Traits-
> shells skipped — marth's draugr-loot concern PROVABLY handled (dotnet-built + selftest
> vs 123-plugin Requiem: 0 false positives). (3) Fallback mfo_items.json (7 excludes)
> shipped at out/SKSE/Plugins/MFO/ — catalog SUPPLEMENTS heuristics (Loaded() unused).
> Corrections: vanilla flags NO weapon NonPlayable (old DLL comment was wrong, fixed);
> under Requiem the club EDID→REQ_Creature_Giant_Club so the curated list is load-bearing.
> DLL is CI-compiled (green pending); patcher local-built OK. Field-test/public pending.

> **v1.0.59 — CONTROLLER board back/close fix** (Fable-built). Field bug (Deck):
> the Field Orders board broke on controller after a keyboard↔gamepad input-mode
> flip — B stopped backing out/closing, nav went erratic, only Esc closed. ROOT:
> B's ONLY source was ImGui's Win32 backend XInput poll (`ImGui_ImplWin32_NewFrame`),
> which goes deaf on a Steam Input mode flip AND rewrites `HasGamepad` every frame
> (so a deaf poll killed ALL hook-fed gamepad nav, not just B) — confirmed against
> imgui 1.92.8 source; route (b) "disable the poll from outside" is impossible there.
> FIX (route a): VENDOR `imgui_impl_win32.cpp/.h` (byte-exact upstream v1.92.8) into
> native/, drop vcpkg's `win32-binding` feature, compile the vendored TU with
> `IMGUI_IMPL_WIN32_DISABLE_GAMEPAD` (XInput poll compiled OUT). B now forwarded from
> the input hook as `GamepadFaceRight` (Skyrim ButtonEvent stream, survives flips) —
> single gamepad source, original double-B race structurally gone. Plus a stuck-key
> sweep (`io.ClearInputKeys()` on board open) so a close-press's swallowed release
> can't eat the next session's first B. **CI proves compile/LINK (watch for
> duplicate ImGui_ImplWin32_* symbols = stale imgui restored); controller behavior
> is FIELD-TEST ONLY.** Deck checklist handed to marth. See [[imgui-backend-polls-xinput-itself]].

> **v1.0.58 — CONCENTRATION FREEZE FIX + bounded concentration casting** (jumped
> 53→58 per marth). ROOT (deck-diagnosed live: all threads parked, log dead, no
> crash): Lucien force-cast concentration Flames (00012FCD) as a permanent held
> stream → sprayed teammate Xelzaz → friendly-fire ally combat → the #63 quash
> called StopCombat re-entrantly from the TESCombatEvent dispatch AND from the
> job-worker → lock-inversion deadlock. TWO fixes (Fable-built, adversarially
> reviewed, all findings repaired): (A) `Rapport::QuashAllyPair` — both quash
> sites now route StopCombat through the main-thread pump (SKSE AddTask on VR) with
> a per-pair 2s cooldown + best-effort combat-target drop; never inline in the
> dispatch, never worker-side. (B) concentration spells no longer force-streamed:
> `Actuation::ConcentrationCast` package-drives a BOUNDED hold (hostile 1-4s via
> Temperament / heal until ≥95% HP cap 6s / utility 4s cap) + explicit release
> (marker-evict + InterruptCast all sources), gated by `Sightline::TeammateInFireLine`
> (no ally in the beam, pre-cast AND mid-stream). `CasterConsent::ConcUnboundedDeny`
> closes the AI channel so nothing streams unbounded — **EXACT-ONLY (marth's call):
> fires only at cast-control 4; levels 1-3 leave a follower's own AI concentration
> alone (vanilla-safe/self-bounded).** Principle recorded: [[exact-bounding-covers-all-spells]].
> kRunTimeout(12s) backstops every exit; no new co-save fields. VR re-entrancy also
> closed (M1). Field-test pending marth.
> **FOLLOW-UP #72 DEFERRED (marth, only-if-needed):** framework followers (Lucien/
> Xelzaz) are §4.6-declined for the package-driven bound (quest owns them at 80/99 vs
> MFO 60, #64), so v1.0.58's cap + FF gate don't reach them — they cast concentration
> via their own AI, unmanaged-but-safe (deadlock fix + AI self-bounds). Fable scoped a
> monitor-and-interrupt fix via the hook layer (bound the AI's own stream, never touch
> their package; ~150-250 lines + a Deck interrupt-cleanliness probe; also memoize the
> §4.6 verdict to kill [pkg] DECLINED log spam). Build ONLY if a framework mage's
> unmanaged concentration causes an observable field problem.

> **v1.0.53 — DEPLOYED to Tuxborn** (DLL `75bb3c00`, ESP `a05c1b1d`, both deck-verified; tag `v1.0.53` pushed). Field-test PENDING marth: melee/ranged followers should hold ground / keep bowman spacing instead of back-pedalling like casters. CSTY combat-pathfinding fix. MFO's three combat-style records
> (MFO_MeleeStyle/RangedStyle/CastStyle) were copying their close-range positioning
> block (CSCR: circleMult/fallbackMult/flankDistance/stalkTime) byte-verbatim from a
> vanilla MAGE style (csHumanMagic 0x3BE1C — circle 0.30 / fallback 0.50), so a
> follower forced to melee or ranged *moved* like a kiting caster (low circle, high
> fallback) even though its scoring (CSGD) was right — that's why battle pathing felt
> worse than vanilla. Fix: each MFO style now carries its MATCHING vanilla CSCR —
> Melee = csHumanMeleeLvl1 0x3BE1B (circle 0.73 / fallback 0.42), Ranged =
> csHumanMissile 0x3BE1D (circle 0.45 / fallback 0.65), Cast unchanged. ESP-only
> change (generator: `_csty_record` takes a per-style `cscr`); DLL rebuild is
> functionally identical (version stamp only). Regenerated + audit PASS. Deploying.

> **v1.0.50:** #65 = per-follower Combat Class dropdown on the board (Auto/Melee/
> Ranged/Mage), Auto=no-override (custom-follower-safe #64), forces the CSTY stance
> in Scheduler, co-save FLWR v3→v4. `cond.dark` = interior-OR-night condition (for
> "when dark → Magelight"). LOOSE-LOOT FIX: field log showed a follower cycling
> REACHABLE loose gold forever, stalling ~221u short of the 160u corpse arm's-reach
> and never triggering the Activate. Now loose items acquire from `fLooseAcquireDist`
> (default 300, INI-tunable) since Activate is distance-independent; unreachable/
> unacquirable piles go STICKY instead of looping. All three Fable-PASS. v1.0.49
> Tuxborn field-test (Feris bow / hybrid / Magelight) + v1.0.50 all pending marth.
> Public GitHub release of v1.0.49/50 HELD until field-confirmed. Next: TOWN UPDATE (#31).

> **v1.0.49 (#68 + #69), marth's combined drop.** #69 = stock-loadout snapshot
> (co-save `MSTK` record, snapshot at first management, never shed/displace stock
> gear; shared stable `ComputeWeaponRoles` for loot+shed; mage kept out of the
> weapon-upgrade path). Fixes Feris's Gauldurbow give-away + the 1h/bow thrash.
> #68 = cast-target ladder (selector → specific-follower → subject → PLAYER
> fallback; Subject::Self(0) = AUTO on cast-at-target rows), player-by-name +
> nearby-follower Target picker on the board, FLWR schema v2→v3 (subjectActorForm),
> spell-range transparent skip. Both agent-built + reviewed (mage-loot regression
> caught & fixed; Fable PASS; `<limits>` + lock-across-GetInventory advisories
> applied). FIELD TEST on Tuxborn: Feris keeps her bow; a hybrid keeps 1h+bow; a
> "when dark → Magelight" gambit lights up around the player. **#70(A)** (config/
> mod-authored gambit tables) SHELVED for a later update. After this: back to the
> **town update (#31)**.

> **PRIORITY LIST STATUS (#62-67):** #62 ✅ shipped+confirmed (v1.0.46). #63 ✅
> coded (v1.0.42+, in v1.0.46), field-test pending. #64 ✅ audit-clean — Packages
> is additive-by-design, CombatStyle overrides only the per-combat controller (base
> style untouched); nothing to fix. #65 = per-follower combat-type DROPDOWN, the one
> remaining real feature build. #66 ✅ v1.0.48 — REAL bug was LOTD drop-off boxes
> in TOWNS/INNS (public cells, ref-unowned, no keyword): matched by container BASE
> form (IsLOTDDropOff, LegacyoftheDragonborn.esm locals 07EEFD/1772A6/166349/
> 0BE533/11CC99), skipped unconditionally. Plus museum halls + player homes via
> LocTypePlayerHouse 000FC1A3 / player-owned cell (gated by bLootInPlayerHomes).
> #67 ✅ v1.0.48 (cast-control gated AE-only in Actuation::CastOn; SE 1.5.97 crash
> was Scheduler->Fire->CastOn on the job worker, pinned via CI PDB + llvm-symbolizer).
> **#68** (cast targeting: default-to-player as the LAST rung, player-by-name +
> nearby-follower picker, spell-range skip — marth-confirmed) and **#69** (hybrid
> 1h/bow loot: loot whitelist vs wielded-selection reconcile) queued after v1.0.48.

> **#62 invisible head — ROOT-CAUSED & FIXED (v1.0.46), record-verified. The whole
> v1.0.39-45 line was WRONG** ([[off-main-equip-invisible-head]]). It is NOT a 3D
> rebuild / beast-race problem. **MFO looted a NON-PLAYABLE creature item (a draugr
> helmet, DraugrHelmet01 0x1FD77) off a corpse and equipped it** — it renders on no
> playable race → invisible head. The ARMOR twin of the creature-WEAPON bug
> (IsCreatureWeapon). Proven headless: Inigo is STOCK KhajiitRace (not custom), has
> no outfit; the "Ancient Nord Helmet" was a worn draugr helmet (count 2). Vanilla
> never loots creature gear onto a follower → that's why it never happens without
> MFO. **Fix:** `KeepHeadClear` rewritten (Logistics.cpp ~380) — one pass over worn
> armor: renders-on-race → keep; own-plugin non-rendering → keep (#64); foreign
> NON-PLAYABLE → DELETE; foreign playable non-rendering HEAD item → hand back to
> player. Runs on load (all teammates) + equip-event (catches trades). Prevention
> (IsCreatureArmor loot skip) already shipped v1.0.41. `IsBeastRace`/DoReset3D/
> Update3DModel all removed. Fable-reviewed PASS. Watch `[evict]` in MFO.log.
>
> **v1.0.46 DEPLOYED to Tuxborn** (DLL `5bd89e17`, deck-verified). **FIELD TEST:**
> load a broken Inigo (6E008AE9) → the on-load sweep should DELETE the worn draugr
> helmet and his head returns; then TRADE gear (the case that broke) → must hold.
> Watch `[evict] … DELETED NON-PLAYABLE creature armor` in MFO.log (deck path per
> [[deploy-workflow]]). Deploy overwrote MFO.ini so `bBeastHeadFix` is back to 1.
> This is race-agnostic — any Khajiit/Argonian/human follower with stuck creature
> gear is fixed the same way. **#63 quash** (inter-follower hostility, `[peace]`,
> `bQuashAllyCombat`) rides in v1.0.42+ — still field-untested.

---


## ✅ SHIPPED 2026-09-05 -- v2.0.1 (beta prerelease). FOLLOWERS CAST HEALS FOR REAL.

**FIELD-PROVEN on the deck** (marth: "fully functional, real animated casting with proper
animation style on myself and another follower"). Release:
https://github.com/marthofdoom/MFO/releases/tag/v2.0.1 -- **requires Harbinger v0.9.1**
(https://github.com/marthofdoom/APMF/releases/tag/v0.9.1). main = the field-proven tree.

**What changed:** MFO's heal path is fully ported off the retired `kIntent_SelectSpell` +ACT
drive onto APMF's `kIntent_Cast`/`RequestCast` (declarative: spell + target + LEFT hand +
stop-percent). MFO makes NO engine cast call on this path -- APMF answers the engine's own
cast-decision seats and the follower's OWN combat AI equips, charges, aims, fires and channels
the spell. Also shipped: heals run to the gambit's own threshold instead of stopping early, the
round-robin-aware facet expiry fix (which also cured followers standing around unarmed), gold +
loose gems folded into "loot valuables", and the MCM `bLegacyCastHybrid` default that was never
registering (#55, caught by release.sh's audit).
*(Accurate for what v2.0.1 shipped. The "refused claim degrades" contract described in this
block was SUPERSEDED 2026-09-07 by `fix/mfo-no-decline-fallback`: a refusal now fails closed.)*

**Degrade paths intact:** APMF absent, claim refused, or an APMF older than ABI v5 -> the legacy
kInstant apply, byte-identical to before. `bHealAnimPackage` (MCM) gates the whole path.

**NEXT: transition OFFENSE casts** from gate-only `kIntent_SelectSpell` (ch.8, where APMF only
narrows/denies and the AI still picks its own spell) onto the same proven ch.8b seats. That is
what finally makes a gambit's NAMED spell the one that fires. Then narrow the both-hands equip
deny to one hand (the equip slot is per-SET, disasm-confirmed), then the intelligent hand policy
(dual-cast with both hands free, left hand when a weapon is held).

## Continue in one screen *(SNAPSHOT — opens at v1.0.41, 2026-08-10. Superseded by
"YOU ARE HERE" at the top of this file; kept as history.)*

- **v1.0.41 — DEPLOYED TO TUXBORN + TAG PUSHED (`v1.0.41`), field-test PENDING; NO
  GitHub/Nexus release yet.** DLL `746b491a`, CI run 31401481609 green,
  `releases/v1.0.41/`, deck-verified on Tuxborn. **⚠️ marth field-tests in
  `Tuxbornrc1`, NOT custom-modlist, and Tuxborn is NOT syncthing-linked — deploy
  DIRECTLY over SSH** ([[deploy-workflow]]); Tuxborn log
  `/home/deck/Games/Tuxbornrc1/overwrite/SKSE/Plugins/MFO.log`. **#62 fix is now in
  FOUR layers** ([[off-main-equip-invisible-head]]): v1.0.38 main-thread equip →
  v1.0.39 beast `DoReset3D` (loot CONFIRMED) → v1.0.40 equip-event sink
  (covers TRADE/AI, field-test pending) → v1.0.41 ON-LOAD sweep (heads fix
  themselves on load, no trigger needed) **+ creature-skin armor filter**
  (`IsCreatureArmor` = NonPlayable flag; stops looting MNC "BearBrownSoft").
  **Field test (Tuxborn):** load a save with a headless beast follower → head
  fixed on load (`[beasthead] … 3D reset on load`); trade a weapon to a beast
  follower → holds (`… on equip event`); confirm no `BearBrownSoft`-type creature
  armor looted. If clean, publishable (`gh release create v1.0.41` — main agent).
  Known gap: IN-COMBAT equips not reset (flicker-avoidance). Off-main siblings
  still un-reset: EquipBack (Loadout.cpp:91), HealExcludedWeapon, torch.
- **NOW IN PROGRESS — #63 follower-vs-follower hostility.** First finding: `PickFoe`
  (Evaluator.cpp:223) already skips any non-`IsHostileToActor(self)` target, so MFO
  never SELECTS a friendly teammate as a foe → the bug is upstream: a follower
  genuinely BECOMES hostile to another, prime suspect FRIENDLY FIRE from forced
  casts/attacks hitting a teammate (ties to the parked friendly-fire-hold, gated
  off because the cast hook runs off-main). Investigate the forced-cast/attack
  target + AoE path next.
- **#62 history (superseded by v1.0.40 above; full detail in
  [[off-main-equip-invisible-head]] + CHANGELOG):** v1.0.38 = loot equip moved to
  the main thread (`MainThread::Post`); v1.0.39 = beast `DoReset3D` after MFO's
  equip (field-confirmed for loot, but trade still broke → v1.0.40's equip-event
  sink). `bBeastHeadFix` INI kill-switch. **Load-time caveat still open:** if a
  beast head is broken the instant a save loads (before MFO acts), add a load-time
  beast-head sweep (DoReset3D on beast teammates at load, furniture-sweep shape).
  Same off-main class NOT yet given the reset (do NOT DoReset3D mid-combat —
  flicker): EquipBack shield restore (Loadout.cpp:91), HealExcludedWeapon + torch,
  combat equip gambit (Actuation ~500).
- **Latest shipped & deployed: v1.0.37** ("mage follow-up") — deck-verified (DLL
  b0602fa2…), GitHub Release = Latest. Bundles the field-fixes over the v1.0.34
  mage update: (1) cast control that STICKS — deny the wrong spell PRE-charge via
  the MagicCaster::CheckCast hook (0x0A, ActorMagicCaster vtable[0]; the v1.0.35
  SpellCast/0x09 release-abort was reverted — it animated + wedged the caster) +
  Loadout::Prepare keeps the GAMBIT spell in hand (spell→spell swap); (2) effect-
  based spell classification (any hostile effect → Offense, fixes Absorb Health);
  (3) cast-in-logistics FIXED — self-casts via CastSpellImmediate (package bars
  self-delivery, Decline::SelfRoute), foe-casts via CastAt; per-(follower,spell)
  pace; (4) NEW `act.cast_player` (logistics-only). Fable-reviewed (3 MAJORs fixed:
  per-spell pace key, skip empty cast_target, cast_player-not-in-combat). Field:
  candlelight OOC confirmed working; the CheckCast hook fires NON-main (so the
  friendly-fire hold is inert -> the v1.0.37-below LoS review). **v1.0.35/1.0.36
  were TEST-DEPLOYS only (never public) — superseded by v1.0.37.**
- **Latest shipped & deployed:** **v1.0.34 — "the mage update"** — deck-verified
  (DLL 6f8f64ef…), GitHub Release = Latest (CI run 31130000975; auto-trigger kept
  flaking so runs were `gh workflow run`-dispatched, and GitHub concurrency
  cancelled several — the release poll now re-dispatches on a cancel). SEVEN
  pieces in one cut:
  1. **Cast-control slider** (`iCastControl`, MCM, default 2 "ignore heals"):
     off → ignore buffs+heals → ignore heals → ignore self-heals → exact. The
     consent hook classifies the AI's own spell by the deliberating caster's
     vtable (Offense/Buff/Heal, heal split self/other by Delivery) and denies
     only the non-exempt categories. `CasterConsent::CastExempt`.
  2. **`MFO_CastStyle` cast stance** (reuses CSTY 0x832): a cast-latched follower
     is swapped to pure-mage; magicka-dry → pure MELEE, back on regen. Driven by
     the scheduler on the CombatStyle/UpdateCombat rails (v1.0.33's).
  3. **Cast in logistics** — `act.cast_*` runs in the logistics table too
     (out-of-combat self-buffs/candlelight/heals) via `Actuation::Fire`; a still-
     active self-buff is skipped (HasMagicEffect).
  4. **Teach spells from spellbooks** — the picker lists player-carried teachable
     spells "Name (spellbook)"; a 2nd click (DESTROYS-book warning) AddSpells +
     consumes the book (`EditKind::TeachSpell`, main-task ApplyEdits).
  5. **#56** combat-HUD X/Y margin sliders (clamped on-screen).
  6. **#61** fashionrim `bDollsMode` (armor acquisition+fitting off; sell stays).
  7. **#55 MCM fix** — ships `MCM/Config/MFO/settings.ini` (the defaults file MCM
     Helper registers from) + `audit_mcm.py` 5-touchpoint release gate.
  Fable-reviewed pre-release (caught a compile blocker + 4 picker MAJORs, all
  fixed). A4 (act.attack casts the set magic attack) SKIPPED per marth. **Field
  test pending** — watch items below.
- Field-test watch (v1.0.34): the cast slider at each stop (does a mage keep
  healing at "ignore heals" but cast the gambit for offense?); `[wstyle] … cast`
  + the dry→melee swap; a cast gambit in the LOGISTICS table firing out of
  combat; teaching a spell from a book (book consumed, spell set); fashionrim
  stops armor loot/robes but weapons still work; HUD sliders move the overlay.
- **v1.0.33** ("weapon-stance ownership") — Auri melee fix, deck-verified + FIELD-
  VALIDATED (combatStyle swap holds, 0 re-derives). **v1.0.32** ("mage fixes") —
  casting "drastically improved" per marth.
- **Compile is CI-only.** No local MSVC. The DLL only ever comes from a GREEN
  GitHub Actions `native` run whose `native/` tree matches HEAD. Never trust
  "it built" without `gh run list --workflow=native --status=success` + a
  headSha/tree match. (INVARIANTS #44; verify-ci-green memory.)
- **ESP is generated** by `python3 MFO_GenerateESP.py out` (Linux, no Creation
  Kit). ESP changes = edit the generator + regen. (ARCHITECTURE §8.)
- **Release** = two-phase `release.sh` (see its header / `--help`). Phase 1 stamps+pushes→CI;
  phase 2 (`./release.sh --run <run-id>`, after green) verifies that run (green, same
  `native/` tree as HEAD, `MFO-dll` present), regens ESP, runs `audit_esp.py`, pulls that
  run's DLL, packages `releases/vX/`. A bare `./release.sh` lists the green runs to pick from;
  `--dry-run` stops after the checks.
- **Deploy** = unzip the package over `/mnt/gaming/modlists/custom-modlist/mods/MFO/`
  only (keep `meta.ini`), force a syncthing rescan, then poll the deck until its
  DLL sha256 matches the packaged one. (deploy-workflow memory has the exact
  commands + the syncthing key handling.)
- **Publish hygiene:** subagents do code→CI→deploy→tag; the **main agent** (in
  direct conversation with marth) runs `gh release create`. Keeps the public
  publish anchored to marth's authorization. (release-scope memory.)
- **Repo hygiene:** only `main` exists locally and on origin (feature/worktree
  branches were cleaned 2026-08-05). GitHub Releases exist for every tag
  v0.7.0→v1.0.31 (the v0.8.24–v0.8.48 gap and all v1.0.x were backfilled).

## Shipped this cycle *(SNAPSHOT — ends at v1.0.33, August 2026. See CHANGELOG.md for
everything since.)* (all deployed to deck + GitHub Release)

| Ver | What | Field-test status |
|---|---|---|
| v1.0.25/26 | Furniture-ejection fix: evict follower to an XMarker (never the player) + load-sweep un-latches old saves | marth reported furniture works; treat resolved |
| v1.0.27 | Hybrid forced-cast (force the gambit spell on AI miss) + line-of-sight gating (worker posts, raycast on main thread, cached verdict) | **pending** — watch `[los]`; does `HasLineOfSight` discriminate NPC→NPC on this runtime? (fail-open by design) |
| v1.0.28 | Exclusive cast control — while a cast gambit owns him, DENY every spell but the gambit's (was casting his own too) | **pending** — watch `[consent] … DENIED own spell` |
| v1.0.29 | Magic-user loadout — school robes + backup dagger + 2 MCM toggles (bMagicLoadout, bMageDaggersOnly) | superseded in part by v1.0.31; MCM toggles BROKEN (see #55) |
| v1.0.30 | Cast latch persistence — suppression holds through the cast cooldown, not just the fire (closes the between-casts leak) | **pending** — watch `[consent] … holding exclusive control through the cast cooldown`; no `(their own spell, not ours)` while a cast rule wins |
| v1.0.31 | Pure casters: mages loot NO rated armor (heavy or light), robes/clothing only; broadened school-robe detection; per-candidate apparel diagnostics; no junk picks | **pending** — watch `[loot] apparel …` diag lines; is Marcurio switching to his valid robe / out of heavy armor? |
| v1.0.33 | **Weapon-stance ownership** — equip gambits own the follower's live per-combat `combatStyle` (melee/ranged CSTY 0x833/0x834), applied on the combat thread from the UpdateCombat hook; reverts at battle end, hands off melee↔ranged. Stance follows the winning gambit, not the class (mage-melee / mage-ranged work). Default ON, `bWeaponStyleControl` INI kill-switch. | **pending** — watch `[wstyle] … OWNED/HANDOFF`; does Auri now hold the mace and stop plinking? Does she stop the bow↔mace flicker? |
| v1.0.32 | **Mage fixes** — forced casts actually fire (FindInput template-map fallback + static uids; CastAt only, cast_self stays barred: QNAM+t6 zero-precedent cell); cooldown-consulted permit (`permitAfter` on the latch — no more 4-casts-in-2.2s bursts); potion-exempt deny (only formType Spell is ever denied); flicker-proof latch (deny holds for the combat's duration; releases only on combat end/dismissal/revert); + INI-gated P1 combat-style probe (`bProbeCastStyle`, default OFF, new CSTY 0x832 `MFO_CastStyle`) | **pending** — watch `[cast] … FORCED … at …` (real animated force, no more `template input 'Spell'` errors), `[consent] … pacing` once per window, no suppressed combat drinking, `DENIED own spell` continuity across flickers; probe (only if armed): `[probe cstyle]` |

## Open field threads *(SNAPSHOT — 2026-08-06. The live field threads are the two
2026-09-06 DIAGs; see "YOU ARE HERE".)* (awaiting marth's deck — pull the log, then diagnose)

The deck runs the game; MFO.log is at
`deck@marthdeck:~/Games/Tuxbornrc1/overwrite/SKSE/Plugins/MFO.log`
(APMF.log sits beside it). *(Corrected 2026-09-07 -- this said `custom-modlist`,
which contradicted this same file 100 lines above. Tuxbornrc1 is the field-test
instance; see memory `deploy-workflow`.)*
**CAVEAT: MFO.log is TRUNCATED every game launch** (one file, no backup) — the
session with a bug is gone after a relaunch. To catch something, marth must
reproduce it in the CURRENT session, then pull the log before the next launch.
(Offered but undecided: add an `MFO.log.prev` backup-on-load so sessions aren't
lost — small, safe; do it if marth confirms.) Deck may be ASLEEP → SSH timeout,
just retry ([[deck-sleeps-ssh-timeout]]).

1. **Auri melee switch — FIXED + FIELD-VALIDATED (v1.0.33, 2026-08-06).** Deck
   log: clean `OWNED -> ranged`, `HANDOFF -> melee`, `HANDOFF -> ranged` — she
   holds the stance, no more 6×/fight bow↔mace thrash. **`RE-DERIVED: 0`** — the
   live `combatStyle` swap HOLDS on 1.6.1170, engine never stomps it. That
   field-proves the CSTY-swap rails for Stage 2 (caster style swap) and makes the
   P1 probe fully unnecessary. History below:
   The deck log showed it was NOT the STATUS hypotheses: she carries a Glass Mace
   (dmg 84), `rule 1 act.equip_melee` fires, and she DID equip melee 6× — but
   the equips were *real* re-equips (a bow↔mace tug-of-war with her own ranged-
   weighted AI), so she flickered and never attacked. Fixed by weapon-stance
   ownership (v1.0.33): the melee gambit now swaps her live combat style so the
   AI stops re-drawing the bow. Confirm on deck: `[wstyle]` shows OWNED melee,
   she holds the mace, no flicker.
2. **P1 combat-style probe — largely OBVIATED by v1.0.33.** The probe's core
   MECHANICAL question ("does writing `combatStyle` on the live per-combat
   controller HOLD, or does the engine re-derive it?") is now answered for free
   by the v1.0.33 weapon-stance feature, which does exactly that swap on the
   RELIABLE UpdateCombat hook (all combatants) and logs re-derives explicitly
   (`[wstyle] … engine RE-DERIVED …`). So `bProbeCastStyle` need not be run
   separately for that. The probe's OTHER question (does a caster-forward style
   make him cast MORE / mobile) is cast-specific and folds into Stage 2 below.
3. **v1.0.31/1.0.32 field confirms** — see the shipped table's watch items
   (Marcurio switching to robes; forced casts firing animated, paced, potions
   flowing, no mid-flicker leak).

## Active priority list *(SNAPSHOT — 2026-08-09; tasks `T#62`-`T#67`, all since
resolved or superseded. Not the current priority list.)*

1. **#62 P1 HIGHEST — follower HEAD DISAPPEARS on armor equip. DIAGNOSED + FIXED
   (2026-08-10, in CI as of run 31350989371; field test pending).** ROOT CAUSE is
   NOT form data — it's the EQUIP MECHANISM running OFF the main thread. The loot
   tick runs on the SKSE AddTask worker (Scheduler::Tick <- Diagnostics sleeper
   AddTask, BSJobs::JobThread), and it called `EquipObject` directly there;
   EquipObject rebuilds the biped 3D (head/neck partition, even for a plain CHEST
   piece), so off-main it races the render thread and the head node is torn down
   but not rebuilt. Proven by marth: reproduces with a GOOD item (chainmail), so
   it's the equip, not the meshes. A Fable pass empirically killed the first
   (form-data) approach: it would over-block ~760 legit vanilla armors, and a
   blank female mesh is NOT invisible (engine falls back to male model).
   FIX (Logistics.cpp ~1068): capture FormIDs, re-resolve on the frame, EquipObject
   via `MainThread::Post`; VR falls back to direct via new `MainThread::IsInstalled()`.
   MEO gem transfer unaffected (QueueGemMove already deferred). See
   [[off-main-equip-invisible-head]]. FIELD TEST: watch `[equip] … LOOT armor …
   -> equip queued to main thread`; hand a follower chainmail / let them loot a
   chest piece — head must stay. FOLLOW-UPS (same off-main class, likely also part
   of the crash hunt): EquipBack shield restore (Loadout.cpp:91), HealExcludedWeapon
   + torch (Logistics 2822/2863), combat equip gambit (Actuation ~500).
2. **#63 — followers turning hostile toward OTHER followers.** Check PickFoe /
   Targeting never latches a teammate/another follower as a foe.
3. **#64 — don't break custom follower packages (Lucien/Inigo/Kaidan).** "Good so
   far" — regression-watch that alias claims/evictions/cast+style changes don't
   clobber their bespoke packages. Ties to #58.
4. **#65 — per-follower combat-type override: a DROPDOWN on the board** right of
   the combat/logistics selector. Promote the P1 combat-style swap (#59, CSTY @
   combatController 0x38) to a user-facing, per-follower, persisted setting.
5. **#66 — LOTD: followers loot the museum drop-off crates.** Exclude LOTD museum
   containers from the loot scan (by keyword/quest/faction, not hardcoded FormID).
6. **#67 P6 LOWEST — spell casting CTD on SE 1.5.97.** Gate the cast path's
   AE-only/vtable bits so SE degrades gracefully (like the VR guard).

## Open issues (ranked) *(SNAPSHOT — August 2026; item 0 is marked SHIPPED in v1.0.34.
Live open items are under "YOU ARE HERE" and in the two 2026-09-06 DIAGs.)*

0. **✅ SHIPPED in v1.0.34 (the mage update) — casting overhaul + full cast
   control.** Stage 2 landed as the graduated `iCastControl` SLIDER (not the
   single `bFullCastControl` toggle first sketched) + the `MFO_CastStyle` stance
   with magicka-dry→melee. Field test pending (watch items in "Continue"). Only
   the act.attack-casts-set-magic half was cut (marth). Historical detail below.
   HEADLINE — casting overhaul (next Nexus = "mage fixes"). Research (task #59)
   found the v1.0.27 forced cast had **never fired on deck** — it errored
   `template input 'Spell' is not declared on FE090820` and silently fell to the
   invisible `CastSpellImmediate`. **v1.0.32 SHIPPED (task #60), deck-verified:** fixed the
   dead forced cast (Packages.cpp `FindInput` — template nameMap on a MISS not
   just null; static uid fallback Spell=3/Target=4; scoped to CastAt — CastSelf
   stays barred via `Decline::SelfRoute`, the CTD-class t6+QNAM cell), cooldown-
   consulted permit (`permitAfter` on the latch), potion-exempt deny (only
   formType==Spell), flicker-proof latch (combat-duration hold), + the INI-gated
   **P1 combat-style probe** (`bProbeCastStyle`, default OFF; CSTY 0x832) to
   de-risk Stage 2. Field test pending (watch items in the table above).
   **Stage 2 (#59, the headline toggle `bFullCastControl`, default OFF) — NEXT,
   IN PROGRESS.** marth green-lit it 2026-08-06 ("just in case people want very
   tight control of casters"), to build right after v1.0.33 deploys. Own every
   decision the AI's cast machinery consults (deny-all + spell-scoring 0x0C +
   CalcCastMagicChance 0x08 + swap combatStyle 0x38 to an MFO caster CSTY) →
   100% vanilla-animated+mobile, MFO owns what/when/whom. **The combatStyle-swap
   leg now rides the PROVEN v1.0.33 rails:** extend the unified CombatStyle
   ownership with an `MFO_CastStyle` stance driven by CAST gambits on the
   UpdateCombat hook, instead of the fragile CheckStartCast-driven probe. Still
   gated on 5 open design questions for marth (force the exact gambit spell vs
   bias-to-cast; caster-CSTY aggressiveness; override target selection too; etc.
   — see task #59).
   **Also folded into this mage update (marth, 2026-08-06):** **#61 fashionrim**
   (armor-only dolls toggle — disables armor looting, the mage school-robe
   loadout, armor auto-equip, MEO gem transfer, armor buy/sell; weapons
   untouched). #61 is specified as an MCM toggle and **depends on #55** (broken
   MCM registration) or it's a dead checkbox — so the mage cut must either fix
   #55 first or ship #61 INI-gated like `bWeaponStyleControl`/`bFullCastControl`.

1. **✅ FIXED in v1.0.34 — #55 MCM new toggles = empty checkboxes on existing
   saves.** Root cause: MFO never shipped `MCM/Config/MFO/settings.ini` (the
   author defaults file MCM Helper REGISTERS from); it shipped only the mutable
   user store, which MO2 shadowed with a stale copy. Now ships the defaults file
   + `audit_mcm.py` release gate (every control wired in all 5 places or the
   build fails). Verified against SkyUI/Precision/TDM/TrueHUD (which ship it).
   Historical detail below.
   #55 — MCM new toggles = empty, unresponsive checkboxes on existing saves.**
   RECURRING ("as per usual"). All file touch points verified correct (atomic,
   parse, ResetToDefaults, kMcmDefaults heal table, config.json control, Settings
   ini, seed ini); live deck store has the keys = 1 under `[General]`; no MCM
   parse error. So it's MCM Helper NOT REGISTERING the new ModSettings for an
   existing save (control draws, nothing bound). `EnsureMcmDefaults` (append to
   store ini at kInputLoaded) is insufficient. FIX: diagnose empirically (diff a
   working installed mod that adds toggles across updates — the "read the data"
   rule) + add a `tools/audit_mcm.py` **release gate** checking every toggle's
   touch-points are consistent, so broken MCM can't ship. marth: "please never
   release broken mcm options."
2. **#48 — retreat didn't relocate; StopCombat fix (v1.0.24) needs validation.**
   Watch `[retreat] moved=` in the next outmatched fight; escalate to a Flee
   package if `moved≈0`.
3. **#24 — retreat threshold tuning** (fire sooner, chase-leash) — pending values
   with marth.
4. **#31 — autonomous town errands** (walk-to-merchant / door nav) — the headline
   NEXT FEATURE; generalises the loot-travel `Packages.*`/`Logistics.*` machinery.
5. **#29 — MEO v1.0.8** finalize (strip `[wdiag]`, bump, release) — *different mod*
   (marth's Equipment Overhaul), same dev flow.

## v1.0.35 — BUILT + DECK-DEPLOYED FOR FIELD TEST, PUBLIC RELEASE HELD

**Deployed to deck 2026-08-06 (DLL d09e1a72, CI run 31137713645). NOT tag-pushed
/ NOT gh-release'd** — this is a high-risk cast-abort hook; the GitHub release
waits on marth's freeze/CTD field-test. To publish once he confirms:
`git push origin v1.0.35` + `gh release create v1.0.35 …` (main agent). Fable-
reviewed twice (2 blockers + majors fixed). **Field-test watch:** no follower
freeze/CTD; `[consent] SpellCast fires on the MAIN/NON-main thread` (one-shot —
tells if friendly-fire is active); `HARD-ABORTED … (exclusive)` in "exact";
`HARD-ABORTED … (friendly fire)` instead of Fireballs-in-the-back; Absorb Health
now obeys "ignore buffs & heals". Design detail below.

1. **HARD cast suppression ("the hard way", marth).** CheckStartCast (0x06) is
   advisory — a denied non-gambit spell still fires (deck: Marcurio cast Icy
   Shard/Turn Undead/Mage Armor while latched in "exact"). FIX: also hook
   `MagicCaster::SpellCast` (VTABLE_ActorMagicCaster[0..2] idx 0x09) — the real
   cast-execution — and ABORT (don't call original) when a latched follower's
   spell is denied. Shared decision with CheckStartCast.
2. **Effect-based spell classification** (replaces the caster-vtable category).
   Classify by the spell's effects: any hostile/detrimental effect → Offense
   (fixes marth's Absorb Health complaint — it was tagged Heal by the Restore
   caster); else beneficial Health effect → Heal (self via Delivery); else Buff.
   `EffectSetting::IsHostile()/IsDetrimental()`, `data.primaryAV==kHealth`.
3. **Friendly-fire hold.** The engine's HasLineOfSight passes THROUGH allies, so
   MFO fired Fireballs into Auri's back in a hallway. FIX: in the SpellCast hook,
   for an OFFENSIVE spell, abort if a teammate (`IsPlayerTeammate`) is within the
   spell's AoE (`GetLargestArea()`) of the target OR on the caster→target line
   (point-near-segment). INI kill-switch `bFriendlyFireHold` default ON.
   (Drop the earlier wrong idea of "ignore allies in the LoS raycast".)

## ⚠️ TOP PRIORITY NEXT — CRASH INVESTIGATION (marth: strong suspicion MFO causes the memory/graphics CTDs, 2026-08-06)

Crashes trump features. Start here. MFO's plausible crash surfaces, ranked:
1. **The ImGui/Field-Kit overlay (Board.cpp) — #1 GRAPHICS suspect.** Three RENDER-
   thread hooks (D3DInit, DXGIPresent, InputDispatch) + an every-frame overlay +
   baked fonts. (The Win32 backend's XInput poll ([[imgui-backend-polls-xinput-
   itself]]) is GONE as of the v1.0.59 fix: imgui_impl_win32.cpp is vendored and
   compiled with IMGUI_IMPL_WIN32_DISABLE_GAMEPAD; the input hook is the single
   gamepad source, B included.) Graphics/device-lost/present crashes usually
   live here.
2. **Off-main engine MUTATIONS added v1.0.35-37 (memory-corruption/UAF suspects).**
   The CheckCast hook (ActorMagicCaster vtable[0] idx 0x0A) fires on a NON-main
   thread (confirmed in the deck log) and calls GetCasterAsActor + ShouldDeny on
   EVERY cast; `CombatStyle::ApplyTick` writes cc->combatStyle on the UpdateCombat
   thread; cast-in-logistics calls CastSpellImmediate + RestoreActorValue + a
   PLAYER `HasMagicEffect` walk from the job-WORKER tick (§0.30). Any off-main
   engine write/list-walk racing the main thread = corruption.
3. **The vtable hooks written at load** — UpdateCombat 0xE4, CheckStartCast 0x06,
   CheckCast 0x0A. A layout/index mismatch would corrupt (Fable already caught the
   VTABLE_ActorMagicCaster[1]/[2] clobber; verify none like it remain).

METHOD (don't guess — [[getgoldamount-ctds-count-gold-from-getinventory]] has the
CI-PDB + `[bc]` breadcrumb crash-pinning recipe): (a) have marth install/keep a
crash logger (Crash Logger SSE / .NET SF) and grab the crash .txt; symbolicate the
top frames against the CI-shipped MFO.pdb. (b) BISECT via INI kill-switches to
localise the subsystem before reading code: `bShowHud=0` (overlay off), `bCasterHook
=0` (CheckStartCast+CheckCast off), `bWeaponStyleControl=0` + `iCastControl=0`
(combatStyle swaps off), `bLogistics=0` (OOC casts/loot off). If a kill-switch
combo stops the CTD, that subsystem is it. (c) THEN read the pinned frames' code.

## v1.0.38 — LINE-OF-SIGHT review (after the crash hunt) (marth flagged 2026-08-06)

Two separate LoS problems, NOT fixed by v1.0.36 (which only fixes which spell is
cast, not aim/LoS):
1. **Shooting walls/floors.** Sightline uses the engine's `Actor::HasLineOfSight`
   (Sightline.cpp:65), which fails-open on "unknown" and only holds on a confirmed
   "occluded" (Actuation.cpp:56-63). An unreliable/unknown verdict lets a forced
   cast fire into terrain. FIX: a real geometry raycast (caster eyes -> target),
   not the engine boolean — treat a solid hit before the target as occluded.
2. **Hitting teammates on occasion.** The friendly-fire hold (v1.0.35, in the
   cast hook) is gated OFF because CheckCast/SpellCast fire on a NON-main thread
   ("[consent] ... fires on a NON-main thread"), so the highActorHandles walk is
   skipped (UAF-safe fail-open). FIX: snapshot teammate positions on the main
   thread (the MainThread pump / evaluator tick) into a lock-free structure the
   off-main hook reads; do the AoE/line check against the snapshot.
Both want a focused review + Fable pass (touches the raycast + threading).

- **~~BUG: cast-in-logistics OOC~~ — DIAGNOSED + FIXED (2026-08-06, pending field-test).**
  Root cause: the package route DECLINES cast_self with reason=8 (Decline::SelfRoute
  -- the QNAM+t6 CTD cell it was barred from), so Candlelight was refused every
  tick (deck diag: `OOC cast DECLINED by package reason=8, self`). FIX: route
  cast_self through CastSpellImmediate (Actuation's proven self-delivery path) --
  effect applies, no charge animation; affordability-gated + cost deducted by hand.
  cast_target keeps the package (CastAt) route. Deployed as a test DLL.
- **ENH: add cond.is_dark (ambient light level), better than is_night** (marth):
  a dark dungeon by day needs light; a lit town at night does not. A light-level
  read (interior ambient / GetLightingRun-style) beats the clock. Pairs with the
  cast-in-logistics fix above (the motivating use: auto candlelight/magelight).

## Backlog (captured, not scheduled)

- **TOWN UPDATE (next after the mage cut) — headline #31 autonomous town errands
  + economy gear BUY.** marth 2026-08-06: the mage update is the current cut; the
  next is the Town Update (walk-to-merchant/door nav, #31) and gear-buying at
  vendors folds in naturally (buying IS a town errand).
  - **Economy armor/weapon BUY:** the economy currently BUYS only consumables
    (Logistics `addNeed`: kPotHealth/Stamina/Magicka, kArrows, kBolts); selling
    already covers weapons+armor. Buying is NATIVE-ONLY (Papyrus hands all stock
    to `PlanBuy`) but must buy UPGRADES only, "same restrictions/features as
    looting" (marth) — so factor the loot-upgrade predicates out of the
    monolithic `LootNearby` loop (weapon-class match; `ArmorIsBetter`; the mage
    school-robe path via `MageApparelIsBetter`+school), add NeedCat kWeapon/kArmor
    + `ClassifyBuy` cases, gate armor buy behind #61 `bDollsMode`, and generate
    gear buy-needs from the loot_equipment gambit. Own Fable review + CI (touches
    shared loot code).

- **~~Economy selling socketed items~~ — NON-ISSUE (resolved 2026-08-06).** It was
  marth using a `resurrect` console command, not the economy selling. No bug; the
  log correctly showed zero `[econ]`/sell events. (Kept as a note so it isn't
  re-investigated.)
- **#56 — Combat overlay X/Y position adjuster** (now folded into the mage cut) —
  MCM sliders (or live drag) into the overlay's ImGui window pos (Board.cpp);
  controller nudge per the family rule.
- **#57 — Matching armor sets (MCM toggle, default OFF).** NOT per-piece: a
  set-COLLECTION state machine — the follower collects a better set's pieces
  (holds them, doesn't wear piecemeal, and the economy must NOT sell in-progress
  set pieces) until the set is COMPLETE, then equips it all at once; with a
  piecemeal OVERRIDE when a single piece is a big enough upgrade to wear now.
  Stateful + save-persisted + economy sell-exemption → focused later build.
- **#61 — "fashionrim" / my-followers-are-dolls debug toggle** (rolls into the mage
  update). Default-OFF Debug MCM toggle. **ARMOR ONLY for now:** disables armor
  looting, the mage school-robe loadout, armor auto-equip, MEO gem transfer on
  armor swaps, and armor buy/sell (partial). WEAPONS unaffected — weapon
  switching, weapon looting, ammo, weapon trade all still work. Warnings cover the
  armor breakage. Depends on #55 (MCM registration fix) or it's a dead checkbox.
- **#58 — Recognize framework followers (Kaidan, Inigo, Lucien).** Custom-framework
  voiced followers with bespoke quest/AI systems, not the vanilla follower faction
  path MFO detects. Reverse-engineer each one's active-follower signal from its
  installed ESP + Papyrus scripts (read the source — they expose no API), assess
  gambit/AI interop, document the mechanism in ENGINE_NOTES. Verify which are in
  marth's modlist first (primary sources).

## Where knowledge goes

See INDEX.md's routing table. Durable facts about *this session's* mechanisms are
already in the memory store (furniture latch, cast spell-choice, LoS worker-safe
pattern, MCM schema, release scope/publish hygiene). Engine findings → ENGINE_NOTES
§0; incident-born rules → INVARIANTS; symptom→cause→fix → DEBUGGING.

- 2026-11-17 `fix/field-1117-engage` (NOT merged, NOT field run): field Deck findings A1 (occluded approach standoff / tightening / block scope / hide-run abort), A3 (bow foes past the chase cap kept, no-approach), A5 (retreat clock was wall time; stall give-up), prefer a reachable foe for a blade. Details: Docs/REVIEW-BACKLOG.md.

- **feat/anim-reach (2026-11-17, Sonnet 5.5 author, tier B; NOT merged, NOT field run; NO co-save, ABI or ESP change).** marth: "Yes on,
  it will need to read each animation too" and "it will be the sequence thats tracked". The learned melee reach is keyed per (follower,
  weapon, attack SEQUENCE: the combo chain of swings counted from the graph's `weaponSwing` events, `iaus/SwingSeq`), fallback
  sequence -> weapon -> fMeleeReach (`iaus/ReachBook.h`), ON by default (`bIausReachLearn` = kill switch), learned to the foe's EDGE
  (marth: "Edge reach + split uses") and read through one reader with two uses: one blow, no lunge, for the height line and
  `StrikeReady`; the sequence value for the approach, the swing gate and the executors. Review round 1 fixes: no light / power key
  (nothing proves a tag), chains end on attack state kNone, a per-follower hit latch, the executors use the same limit. Ruling Q70
  superseded for reachability. The single clip is not observable (no reach field in `BGSAttackData`, no clip tag): the chain is the unit.
  Field check: `[iaus-fill] swing` lines with bIausFillProbe = 1 name the chain's swing count, the weapon and sequence values.
- 2026-11-17 `fix/field-1117b-choice` (NOT merged, NOT field run; tier B; NO co-save, ABI, address-id or ESP change): field Deck 11-17b, Jesper (Evoker) kept choosing the weakest spell of a family and died with a concentration heal in his hands, Adelinda (archer) did not close on a foe behind a wall. Root cause: `bIausFillSpells` / `Loss` / `Armor` shipped OFF, so no spell was measured and every spell of a family tied on the CHEAPEST cost (a stream's per-second cost). Now ON by default (INI keys stay kill switches); ties break by effect per second; a new `heal_rate` consideration; the ch.25 line of fire is read in the pick; heal safety, the heal lock gives way when the healer is hit; his own dying boost; the occluded approach keyed on the pinned foe; a hide that never crouches is aborted at the point. Details: MAP section 11 `fix/field-1117b-choice`, Docs/REVIEW-BACKLOG.md.
