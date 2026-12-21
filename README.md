# marth's Follower Overhaul (MFO)

Programmable follower behaviour for Skyrim SE. Every follower carries ordered
lists of **Gambits** — `[Condition] -> [Action]` rules, first match wins —
authored live, in game, per follower. Final Fantasy XII's gambit system
rebuilt on the engine's own actor primitives.

**Status: v2.11.2 (Sentient AI beta)** (see [`VERSION`](VERSION) and the
[GitHub releases](https://github.com/marthofdoom/MFO/releases); the exact point
release is in `VERSION`). As of 2.0.0 MFO runs on **[Harbinger (APMF)](https://github.com/marthofdoom/APMF)**,
a required control-layer framework of mine that lets several mods drive the same
follower without clobbering each other. MFO routes a follower's casting, combat
target, packages, and gear through it, so a follower another mod keeps parked
still loots, casts, and retreats cleanly. Without Harbinger MFO falls back to its
older paths and reminds you it is missing. Gambits execute in both tables and the
mod is playable end to end. Follower detection, Rapport, the in-game board, and combat and
logistics actuation are built and field-tested. Followers cast (their own AI,
animated, at chosen targets), attack, drink, restock, loot, and *walk* to loot,
up to **four followers sweeping a battlefield at once**, and fall back to your
side on their own when badly outmatched (auto-retreat is off by default while it is reworked). They run their own **economy**, selling
their junk and buying, wearing, and managing their own gear out of their own
gold. A follower's **class shapes its Health, Magicka and Stamina growth** on
level up (a mage gains Magicka, an archer gains Stamina), fixed-stat unique
followers included. The **progression system is a self-contained add-on** over a
general follower API, so MFO is also the worked example for building your own
follower add-on. Build order and what's deferred are in
[`ROADMAP.md`](Docs/ROADMAP.md); the per-version history is in
[`CHANGELOG.md`](CHANGELOG.md).

---

## Two tables, not one

A follower carries **two independent rule lists** with separate slots. They
never interleave: combat runs in combat, logistics runs out of it.

### The combat table

```
1.  Ally: HP below 40%      ->  Cast Fast Healing
2.  Foe: Weak to fire       ->  Cast Flames
3.  Self: Magicka below 20% ->  Drink magicka potion
4.  Foe: Lowest HP          ->  Attack
```

Top-down, first match wins, **one action per tick**. A follower cannot heal
and attack in the same cycle — the cost of a heal is the attack not made.

### The logistics table

Upkeep, so a follower who runs dry of arrows or is still wearing their
recruitment armour isn't something you have to micromanage.

```
1.  Health potions < 3      ->  Loot health potions
2.  Out of arrows           ->  Loot arrows
3.  Always                  ->  Loot better equipment
4.  Always                  ->  Loot gold
```

The vocabulary: drink and loot health/stamina/magicka potions (or **any**
potion — low-power restore potions below your load order's own weakest useful
tier are ignored, strongest looted first), loot arrows and bolts (separate
gambits), loot gold, and **loot better equipment**. Equipment generalises by **category and metric, never by
item** — a weapon upgrade is judged within the follower's dominant weapon-skill
class (a two-hander takes the greatsword over a dagger, an archer won't swap to
a mace), armour by rating on the slot **within the class they can use** — a
light-armour follower won't pick up plate they have no skill in. Modded gear
works with no patch, and a caster won't hoover up a random sword.

**Magic users dress like mages.** A follower with cast gambits loots
**school-appropriate apparel**: enchanted robes, hoods, gloves and boots that
boost his most-cast school (weighted across his cast gambits' spells, read from
the enchantment itself at loot time) beat raw armour rating on those slots — a
destruction mage upgrades into Destruction robes; among matches the finer piece
wins. He also stocks **one melee backup** (daggers by default, any one-hander
via MCM) so the vanilla AI has something to draw when his magicka runs dry.
Both behaviours are MCM toggles under Logistics, on by default.

**Followers loot like people, not vacuums:**

- **They walk to it.** A follower paths to the loot and picks it up — they
  don't teleport-grab from across the room. How far they'll range is the
  *confidence leash* below.
- **They can pick locks they're skilled enough for** — a Novice lock at any
  Lockpicking skill, an Expert lock only near mastery; Master and key-locked
  are out of reach.
- **First dibs are yours.** Arrows and potions a follower restocks at once, but
  it leaves gear and gold on a fresh corpse for a few seconds first — your pick.
  It never takes owned goods, and holds off entirely while **you're sneaking**
  so they don't blow your stealth. Once *you've* taken from a source the wait
  collapses; you've had your look.
- **Not in your house.** Followers never loot inside a player home (any cell the
  game flags as one) unless you opt in.

**Followers trade at merchants.** Stand a follower next to a vendor and they
**sell** their unworn junk — highest value first, capped by the vendor's own
gold — and **buy** the supplies they've run short on, chosen from what that
vendor *actually stocks*: the best they can afford, up to the number they need,
from their own purse. Off by default; enable **Follower economy** in the MCM.
The merchant reads and the transaction run through Papyrus (the path the barter
menu itself uses), so it is crash-safe where a raw engine read is not, and it is
hardened against a mid-trade save.

---

## How it behaves

**Gambits layer on top of vanilla AI; they never replace it.** A follower with
no matching rule behaves byte-identically to one without MFO installed — no
no-op package, no neutral command, no engine call at all.

**Confidence, on an invisible string.** How far a follower operates *from you*
isn't a fixed follow distance — it's a live readout of how confident they are
to survive on their own right now. Healthy in an easy zone, they push ahead and
range out to loot; hurt, or in a hard fight, they pull back and fight at your
side. You never see a number. You just feel a companion get bold clearing a
bandit camp and wary in a dragon's lair. Taken to its conclusion, a follower
who has stayed badly outmatched and far from you **auto-retreats** to your side
(**off by default** since 2.2.2 while retreat is reworked: turn on *Auto-retreat*
in the MCM. It needs about a second and a half of sustained low confidence, a single
hard hit does not trigger it, magicka is ignored and it never fires while you are
out of combat). It tunes on the **Behaviour
Layer** config page, and it's the model for how MFO adds realism: hidden
variables you read through behaviour, not sliders.

**Reactions are human, not robotic.** A gambit decision is a *choice*
reaction, which in people runs 300–600 ms, so responses are drawn from a
right-skewed distribution rather than firing on a metronome. Followers
occasionally miss a beat. A companion that reacts at reflex speed to a
tactical situation reads as a machine.

**Competence is not permission.** Teaching a follower a spell doesn't mean
they can cast it — if they lack the magicka or the skill, the rule simply
fails and the next one is tried. The board tells you *why*, so a list that
doesn't work is legible rather than mysterious.

**The list is yours.** MFO executes it as written: no reordering, no
deduplication, no coordination between followers, no penalty for filling every
slot. Two followers both healing the same ally is your authoring, and the fix
is yours to make.

---

## Progression

Rule **slots** are earned through **Rapport**, built by fighting alongside that
specific follower. It's never pooled or transferable, and it survives dismissal
— leave someone in Breezehome for two hundred hours and they're exactly as you
left them. (Gating the *vocabulary* by rank — not just slot count — is designed
but deferred; see the roadmap.)

| Rank | Combat slots | Logistics slots | Reactions |
|---|---|---|---|
| I | 3 | 4 | visibly hesitant |
| III | 7 | 6 | ↓ |
| V | 12 | 8 | anticipates |

What a follower *can* be told to do depends on their own skills and spellbook —
a battlemage opens cast actions a pure warrior never will, and the board shows
each follower only what they could actually perform.

---

## The board — Field Orders

Rules are authored **in game**, per follower, on the **Field Orders** power —
because reading a log after the fact is a hopeless way to develop a behaviour
mod.

- A **passive HUD** that takes no input, so it stays readable while fighting:
  per-follower rank, rapport, live health/magicka/stamina, distance.
- The **Field Orders board**: a Followers roster and the Gambits editor —
  cycle each rule's condition, action, and value, with a full-width plain-
  language summary of every rule so a whole gambit is legible even on a Steam
  Deck. Styled after MEO, in four skins.

Full controller parity throughout — gamepad navigation is a standing
requirement across these mods, not an afterthought. Settings live in an
**MCM** (MCM Helper), including the Behaviour Layer page for the confidence
leash and walk-to-loot.

---

## Classes add-on v1.0.1 (alpha)

The Classes add-on is its own download, published as a GitHub prerelease with MFO v2.11.1 and pairs with MFO v2.11.2. It needs MFO v2.11.1 or newer, the matching tuning update files and Harbinger v0.20.1 or newer. It adds 35 classes in four tiers. Tiers 1 and 2 are tuned by the simulator, tiers 3 and 4 are not. Enable `MFO_Classes.esl` to install it and disable it to remove it. Saves keep the class data.

## What is new in 2.11.2 (Sentient AI beta)

Fixes on top of 2.11.1 from field runs. **Needs Harbinger v0.20.2 (ABI v45, unchanged).** No new co-save record. The Classes add-on alpha v1.0.1 pairs with it.

- **Heals fixed.** They no longer stall while the combat AI is still inactive, a second hand never stacks a heal beside a live one, and a heal on a target he can't see is released and picked again.
- **Cloak thrash fixed.** A cast he just picked holds its hand, and Frost Nova frees it.
- **A buff or debuff that would only replace one already on the target is not picked** until it runs out (the game's own replace rules, for spells, scrolls, staves and proxies). Damage over time is never blocked.
- **Casters stay on spells.** A Mage line follower no longer draws a dagger and charges in. Close spells only when he would survive closing, and damage casters rank attacks above buffs.
- **Thieves steal by need** (`bIausThiefNeedSteal`, default on), **museum drop-off is the first town errand**, and the **guard check is skipped for unowned corpse loot** outside towns.
- **Less looting stutter** (one area scan per follower), and a **stuck crouch after a sneak release** is fixed.
- **Tuning files** carry the final 2.11.1 round (all 15 class cells and potions).

## What is new in 2.11.1 (Sentient AI beta)

The first real release since 2.8.2. It carries everything from the 2.9.0, 2.10.0 and 2.11.0 test builds below. The Classes add-on is a separate download and is not part of it.

- **Needs Harbinger v0.20.1 (ABI v45)**, which also fixes mixed spells such as Holy Spirit.
- **Sentient AI is a beta** for Melee, Ranged, Mage and Auto. It is a utility AI that scores everything a follower could do and picks the best. It is tuned in a simulator against the game's real enemies and has had little field time. Switch it on per follower (the Gambit tab or the Logistics page). Off means his gambits run as before. The ideas come from LandingCrew's Auto mode and all-NPC utility AI mod.
- **Tuning files.** Every Sentient AI number is in a text file in `Data/SKSE/Plugins/MFO_Tuning` (one per class, plus `shared.txt`, `potions.txt` and `looting.txt`). Edit and save, and it is live a few seconds later. A missing file means the built-in values. The Melee, Ranged and Mage files ship tuned, the rest ship as comments only.
- **Looting by need.** Ammo by class and launcher, potions, food, drink and poisons by all effects, soul gems only when a weapon is below 50% charge (max 3). Setting `bIausLoot`.
- **Consumables with sense.** Food and drink in fights, buff potions only when needed, scarce ones kept.
- **Off-class storage** in each follower's own chest, **proxied spell versions** and **posture values** for ranged, archer, evoker and healer.
- **Save note.** FLWR v6 (one way, from 2.9.0), MCLS v2 and the new STOR v1. An older MFO cannot read a save this version wrote. Keep a backup of your saves.

## What is new in 2.11.0 (Deck test prerelease)

- **Needs Harbinger v0.20.0 (ABI v45).** Without it the classes add-on does not start.
- **New co-save version.** MCLS v2 (class add-on data). An older MFO cannot read a save written with class data. FLWR is still v6. Keep a backup of your saves.
- **Mages wear clothing** and a self buff no longer loops (per spell lock, per follower pacing, fire and forget buffs live out their life).
- **A universal theft gate**, plus the new `act.steal` and `act.pick_locks` gambits and an owned chest pick.
- **Melee moves, hiding and disengaging, corpse raising and class aversion** through Harbinger.
- **Class add-on beta (tiers 1 and 2):** packages, XP, Classes tab, MCM, default gambits, dodge rates and school affinity. It ships as its own archive.
- **Sentient AI fills its facts from the engine** and was tuned with the simulator.

## What is new in 2.10.0 (Deck test prerelease)

- **Needs Harbinger v0.19.0 (ABI v36)** for the ranged miss budgets. With an older Harbinger everything else works.
- **Progression no longer duplicates entry-point perks** on load, grant, strip or respec.
- **Follower spell cost follows your cost curve** at his skill, then his own cost perks (`bFollowerSpellCostParity`).
- **Hand planner, retreat and HMS fixes:** a sword in the right hand is seen while the left holds a spell, a full health retreat waits for the game's Flee to end, and a follower who joins above your HMS total gains nothing until you catch up.
- **Oakflesh, wards, frost and shock spells are animated** (engine row alias).
- **Ranged miss budgets per class** through Harbinger ch.29 (needs the class add-on).
- **Class add-on groundwork continues** (ESL generator, mastery caps, passive carriers), inert until its ESL ships. Two log-only censuses were added.
- The one-way save note from 2.9.0 (FLWR v6) still applies.

## What is new in 2.9.0 (Deck test prerelease)

- **Needs Harbinger v0.18.0 (ABI v35)** for the attack mixes and CanServe. With an older Harbinger everything else works.
- **One-way save upgrade.** Saves made with 2.9.0 (FLWR v6) cannot be loaded by an older MFO, and an older MFO that saves over them wipes the follower boards. Keep a backup of your saves.
- **Power attack rules have a cooldown** (a Cooldown cell on the board).
- **A targeted spell rule is skipped when it can't work** (level cap or effect conditions), and AUTO treats control spells as hostile.
- **Followers no longer drink Skooma** in a fight, and right-hand spell equips no longer displace a weapon.
- **MFO uses Harbinger's CanServe dry run** before it displaces a spell that is being cast.
- **Class add-on groundwork** (35 classes, MCLS save record), inert until its ESL ships. A DEV build with a self-test gambit exists for testing.

## What is new in 2.8.2

- **Needs Harbinger v0.17.0 (ABI v33) for the never-wield deny.** With an older Harbinger everything else works.
- **Fixed a crash with Community Shaders** (and any mod that subclasses the game window with the Unicode API). The board's window hook now dispatches through `CallWindowProcA`.
- **The DLL carries version info,** after a Kaspersky false positive on Harbinger.
- **Weapon class and magic school picks judge by base skill,** with owned perks breaking ties.
- **Never-wield artifacts are refused** by Harbinger's per item equip deny, and MFO's own combat pick skips them. Equip preference state is read per entry.

## What is new in 2.8.0

- **Needs Harbinger v0.16.0 (ABI v32) for the bystander hold.** Followers hold a weapon attack or an area spell that would hit a bystander. With an older Harbinger everything else works and the bit is not sent.
- **Town errands respect locked doors.** A shop behind a locked door is closed for the visit with no retry or teleport past it, and loot and museum walks in a town refuse locked interiors. Doors you own are exempt. Solitude walk times and the inn stop across a reload are fixed, and a shop near a workstation is named by its vendor or stall.
- **Followers stay on the board while away in town mode,** with the full menu, and the follower menu shows each follower's gold in a town. A follower on an errand keeps leveling with you.
- **Followers join a fight the party is in** and drop a far pin for a nearer foe (`bJoinPartyFights`, on by default).
- **Perk checks are truer,** inventory gated perks are not offered to followers, and Health, Magicka and Stamina follow the enrolled class, capped at your own total.
- **Player conditions open as a popout** in the gambit list.
- **Debug and safety switches.** `bCrimeGoldProbe` (off) logs bounty rises. `bSubstrateBlockedInTowns` (off) holds animated out of combat casts back in towns. It is automatic with a Harbinger older than v0.16.0.

## What is new in 2.7.5

- **Followers use the vanilla Smithing tree on every list,** so book locked Smithing perks (Requiem, LoreRim) can be picked for followers. Their own starting Smithing perks are no longer stripped, and a save that lost them gets them back on load.

## What is new in 2.7.4

- **Needs Harbinger v0.15.2 (ABI v31).** Animated Candlelight and the give up of unreachable targets need it. Everything else works with an older Harbinger.
- **Candlelight and the other Light spells cast animated,** on you or on an ally, in lit towns and outside combat, including Requiem's Candlelight. A buff with a mix of Script and Light effects takes the animated road too.
- **New conditions.** Foe: Dragon flying and landed, Foe: Daedra and Summoned, Self: Underwater and Poisoned, Player: Sneaking, and Ally: Downed, Paralysed, Poisoned and Underwater. Self: and Ally: open as their own lists in the When menu.
- **A follower gives up a target that cannot be reached** and the other rules keep working. Engage on sight never starts a fight with giants or mammoths.
- **Progression Add-On v1.1.6.** Smithing and Speech perks can be picked on the Progression tab. Install the new add-on file beside MFO.

## What is new in 2.7.3

- **Needs Harbinger v0.15.1.** The out of combat animated casts need it. Town errands work with an older Harbinger.
- **Out of combat animated casts are ON by default** (`bSubstrateCasts=1`). A failed cast no longer locks the spell out and the missed target goes first.
- **Town errands find their stock.** A shop counts only if its vendor would trade now. Potions need stock evidence and are capped at half the trip purse. Shops without stock are still used for selling. Blacksmiths and archery shops sell ammo. An unmet need is queued again in the trip, checked again live and carried to the next town.
- **Off screen trips run in real seconds** (`fErrandTradeRealSec`, `fTempleRealSec`, `fSmithWorkRealSec`), the town walk has a gait (`iErrandGait`), and the old proximity trade is INI only and OFF (`bProximityTrading`).

## What is new in 2.7.2

- **Needs Harbinger v0.15.0 (ABI v30) for the cross cell walks.** MFO works with an older Harbinger, without them.
- **Town errands walk to the vendor.** Shops are planned from the person who runs them, whether they are open and where they are now. A vendor in several factions is found, a stuck walk is always placed, and the follower is held while he waits for a vendor.
- **Gear Harbinger will not let a follower equip is sold, not bought.** Set EquipWeapon or EquipArmor to 0 for MFO on the Harbinger page.
- **Substrate casts stay OFF by default** (`bSubstrateCasts=0`) until the field test.
- **Progression Add-On v1.1.5** goes with this release. It carries the crafting perk pool setting.

## What is new in 2.7.0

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
- **Release defaults.** Town errands are ON. Out of combat substrate casting is ON (`bSubstrateCasts=1`, needs Harbinger v0.15.1). Town toasts are OFF. Harbinger v0.15.2 is recommended.

## What is new in 2.6.2

- **Needs Harbinger 0.13.1 or newer (ABI 24).** Install the two together.
- **Taunt gambit.** A new Taunt action and a new condition, Foe: Targeting an ally. The follower plays a taunt animation and, once it has really played, nearby foes roll to be pulled onto him.
- **Animated combat casts.** More combat casts now go through the follower's own casting, so they play the hand animation. Heals at the follower himself are real casts too. The combat substrate Harbinger uses for this ships on.
- **Held engagements.** A fight MFO starts is held by Harbinger until the target is dead or MFO lets go. Engage on sight drops a target that is too far away.
- **Weapon weighting is an off by default experiment** (`bWeighWeapons`).
- Followers keep their weapon after loading a save made mid-fight, and the focus key no longer points followers at another follower.

## What is new in 2.6.1

- Archers dual-cast their heals, and with too little magicka they heal one-handed with the other hand empty. They never swap to a melee weapon.
- Heals that really fired are no longer cut short.

## What is new in 2.6.0

- **Remove a follower from the roster.** The Follower tab has a remove button with a confirm that works
  on a gamepad. It is refused while the follower is following you or is still a teammate. It takes
  back the perks, skills and health, magicka and stamina values MFO wrote, restores the native perks
  MFO stripped, releases every claim and erases MFO's data for that follower, relic record included.
  Values something else changed since are left alone. Spells learned from tomes, looted or bought
  items, gem sockets and the stats of followers who level on their own cannot be undone. The log lists
  them. Not yet tested in game.
- **Gem choice follows perks.** Needs MEO 1.0.20 and `bMeoAwareGems` on. Skill gems follow the perk
  direction, crafting and social gems sit one tier lower, and every follower gets one Health gem first.
  Followers never use Conduit gems. Not yet tested in game.
- **Better weapon and perk handling.** Out of combat a follower moves to their best owned weapon of the
  right class, never over a weapon you gave or a silver, gambit, bound or museum weapon. Style-only
  perks count as marginal.
- **Spell pickers are sorted by school, then effect, with school headers.**
- **Attack on sight finds territorial creatures** such as skeevers, wolves and bears, and never engages
  first against cowards, crime factions or the `sEngageOnSightSkip` list. The log says why each actor
  was skipped. Not yet tested in game.

## What is new in 2.5.0

- **Silver ammo for bows and crossbows.** Switch to silver weapon equips the best matching silver
  arrows or bolts for an archer and puts the old ammo back afterwards. A follower with none restocks
  20 from loot or buys a stack. Silver ammo is never sold or dropped. Restocking silver from loot
  needs `bEconomy` and `bEconomyBuyGear`. On LoreRim and Requiem the bonus comes from the Unholy
  creature's trait perks. With only the vanilla silver perk, silver arrows may add no damage.
  Not yet tested in game.
- **Perks a follower can use.** Perks that only work for the player show as marginal ("part
  player-only"). The fighting alone perks (Lone Wolf, Solo, Maverick, One Man Legion) are dead, and a
  follower who has one gets the points back. Perk text on the board is written from the follower's
  point of view with an "Affects:" line (English only, other languages get the "Affects:" line).
  Perk point income is unchanged. Not yet tested in game.

## What is new in 2.4.0

- **Switch to silver weapon.** A new gambit action with a new condition, **Foe targeted: Unholy**. While
  the follower's target is Unholy (hurt more by the silver in your load order, or undead, werewolf
  or vampire as a fallback), the best silver weapon they carry goes in the main hand. The main
  weapon returns 2 seconds after. A follower keeps a silver weapon and restocks one by loot or buying.
  Not yet tested in game.
- **Perks with no listed effect count** when a perk condition a follower can meet refers to them.
- **Right hand first** covers an Auto spell with weapon style control off.
- **Concentration spells on Auto** are billed per second channeled.

## What is new in 2.3.0

- **MFO is a Harbinger client on the cast and equip seats.** The friendly-fire hold, the
  concentration limit and weapon order are Harbinger requests now (cast guard, ch.25). That
  removes about sixty seat conflicts per play session on a large list.
- **Heal reach.** A heal ignores a nonsense spell range under 300 units (Requiem Magic Redone's
  Heal Other is 30) and uses the projectile range, so allies far away are healed again.
- **Decision rulings.** A blind heal at the approach floor is released after 5 seconds, a left
  weapon a heal displaced is given back, AUTO refuses a spell only when every effect is
  undeclared, and an AUTO buff series keeps the spell in hand between casts.
- **Gem rules (needs MEO and the MEO-aware gems setting, `bMeoAwareGems`).** A follower never sells, drops, donates or removes a socketed item
  through MFO. Gems come out first. Socketed loot that is not an upgrade is taken for its gems
  and the gear is kept only if it passes the loot-to-sell value and weight rule. Loose gemmed gear
  is recognised by MEO's exact title and fetched for its gems. `MFO.log` prints a `[gems]` line
  at load and after an MCM change saying whether the rules are active.
- **Engage on sight works without auto-retreat.**
- **One mouse cursor.** The double cursor and the misclicks it caused are fixed.
- **Loot reachability.** Followers skip loot on a navmesh island they cannot reach. An unknown
  answer means go. The false NOT ENGAGED warning is gone.
- **Offense approach.** When every foe of an offensive rule is out of sight the follower walks
  toward the foe (standoff 1024 units, touch spells close to 128). Inside the standoff and still
  blind it lets go for 15 seconds of regular movement instead of blocking the foe.

Every INI key is listed in [`Docs/INI-REFERENCE.md`](Docs/INI-REFERENCE.md).
The zip no longer ships `MCM/Settings/MFO.ini`, so updating keeps your MCM settings.

---

## Requirements

- **Skyrim 1.6.1170 (Anniversary Edition), 1.6.1179 (GOG), 1.5.97 (Special Edition)
  or 1.7.104 (Steam).** VR is not supported. All four versions get the full feature set:
  walking to loot, *Flee to player*, *Auto-retreat* and cast control have worked
  on 1.5.97 since v2.0.9. At startup MFO checks every game address it uses
  against a table made by hand for these versions. On any other version its hooks
  stay off and the log says so. Support for 1.7.104 was checked against the game
  files by hand, not yet in play, so please report anything odd there.
  Support for 1.6.1179 (GOG) was proven by comparing the GOG executable with the
  1.6.1170 one, and it has not been run on a GOG install yet. It needs MFO 2.11.10
  and Harbinger 0.20.6 or newer.
  On 1.7.104 there is no Address Library. MFO carries its own table of game
  addresses for that version inside the DLL, so you install nothing extra.
- **[Harbinger (APMF)](https://github.com/marthofdoom/APMF)** — the control-layer
  framework MFO drives followers through. Install it for the full feature set.
  This version wants **Harbinger 0.13.1 or newer** (ABI 24), and **Harbinger 0.16.0** (ABI 32) for the bystander hold: the cast guard, the
  animated casts, the equip claims, lockpicking and the fight leash all go through
  it. Install the two together. With an older Harbinger MFO still runs, keeps one
  small guard hook of its own and says so in the log. Without Harbinger MFO
  degrades to its older paths and says so in the log. With Harbinger present MFO
  installs **no hooks of its own** on the cast and equip seats.
- **SKSE64** (on GOG, the GOG build of SKSE 2.2.6)
- **Address Library for SKSE Plugins** (1.6.1170, 1.6.1179 and 1.5.97, not needed on 1.7.104).
  Get the file for your own game version (`versionlib-1-6-1179-0.bin` on GOG)
- **SkyUI** and **MCM Helper** (version 9 or newer) — the settings menu
- **powerofthree's Papyrus Extender** (`po3_papyrusextender.dll`) — required
  only for the optional follower economy (selling/buying); everything else runs
  without it. If it is absent, the economy stays off and MFO logs one line
  saying so.
- **Synthesis** — MFO reads an item catalog (`mfo_items.json`) that its
  Synthesis patcher (added from this repo — see
  [`installer/README.md`](installer/README.md)) generates from *your* load
  order so gambit categories (potions, ammo, gear classes) cover modded items
  with no per-mod patch. MFO runs without it, falling back to a shipped
  catalog; run the patcher for full modded-item coverage.

## Installation

1. Install the requirements above with your mod manager (Mod Organizer 2 or
   Vortex), each per its own instructions.
2. Install MFO's archive as a normal mod and enable `MFO.esp`.
3. Run the MFO Synthesis patcher as part of your Synthesis build (optional but
   recommended — see above).
4. Launch through SKSE. Open the MCM (**Mod Configuration → marth's Follower
   Overhaul**) to configure; every behaviour ships off or conservative by
   default.

Load order is not sensitive — MFO drives followers through runtime AI, not
record edits, so it does not conflict with follower mods, AI overhauls, or
combat mods. **Updating mid-playthrough is safe:** all state lives in the
co-save and reverts cleanly on load. (Saves that ran versions ≤ 1.0.24 are
additionally swept clean of a furniture-breaking alias latch on their first
load under ≥ 1.0.26 — automatic, one load, nothing to do.)

---

## Docs

- [`Docs/INI-REFERENCE.md`](Docs/INI-REFERENCE.md) — every `MFO.ini` key and its default.
- [`CHANGELOG.md`](CHANGELOG.md) — what changed in each release.

Start at [`CLAUDE.md`](CLAUDE.md), then [`MAP.md`](MAP.md).
[`Docs/INDEX.md`](Docs/INDEX.md) sets the full read order and marks which
documents are current and which are historical.

- [`CLAUDE.md`](CLAUDE.md) — the working rules and the engineering principles
- [`MAP.md`](MAP.md) — the architecture and change-impact map, by `file:line`
- [`INVARIANTS.md`](Docs/INVARIANTS.md) — read before any code change
- [`STATUS.md`](Docs/STATUS.md) — the living handoff
- [`CAST-DELIVERY.md`](Docs/CAST-DELIVERY.md) — before touching any cast path
- [`ENGINE_NOTES.md`](Docs/ENGINE_NOTES.md) — what is proven vs merely researched
- [`ANTI_PATTERNS.md`](Docs/ANTI_PATTERNS.md) — the portable "never again" list
- [`GAMBIT-GUIDE.md`](Docs/GAMBIT-GUIDE.md) — the condition→action vocabulary
- [`BALANCE.md`](Docs/BALANCE.md) — the Rapport ladder and its content budget
- [`CHANGELOG.md`](CHANGELOG.md) — per-version history

Historical, kept for the reasoning trail and banner-marked as such:
[`DESIGN.md`](Docs/DESIGN.md) (the July 2026 spec),
[`ARCHITECTURE.md`](Docs/ARCHITECTURE.md) (superseded by `MAP.md`),
[`ROADMAP.md`](Docs/ROADMAP.md), and the three `GAMBIT_*` design docs.

## Building

C++ lives in `native/`. The DLL is built by GitHub Actions on
`windows-latest` — CommonLibSSE-NG needs the MSVC linker and there is no Linux
cross-build, so **CI is the only compiler that ever sees this code.** `git
push` is the build button.

Releases are cut with `./release.sh`: `./release.sh X.Y.Z` stamps and pushes,
then `./release.sh --run <run-id>` packages the DLL from exactly that green
`native` CI run (a bare `./release.sh` lists the recent green runs with branch
and sha; `--dry-run` runs the checks only). It refuses a dirty tree, refuses a
run that is not green or whose `native/` tree differs from HEAD's, and records
commit, run id and artifact hashes in a manifest. vcpkg registry baselines are **pinned
deliberately** — bump them on purpose, never float them.

## Licence

MFO's own code is MIT — see [`LICENSE`](LICENSE). All of it lives in `native/`;
no third-party source is vendored here. The shipped DLL statically links
CommonLibSSE-NG (MIT, © 2018 Ryan-rsm-McKenzie), Dear ImGui, nlohmann/json,
spdlog and fmt (all MIT); their notices are in
[`THIRD-PARTY-NOTICES.md`](THIRD-PARTY-NOTICES.md). The three board fonts —
**Cinzel**, **EB Garamond** and the **Noto Sans JP** fallback — are licensed
under the SIL Open Font License 1.1, reproduced in [`OFL.txt`](OFL.txt). Both files ship with every release.
