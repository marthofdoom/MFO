# Per-gambit summon count: plan

ClickUp 86e3e89w7 (class card G18). Fable plan, 2026-12-08, against origin/main `108b8068` (MFO) and
`f629ae8` (Harbinger, ABI v50). **Plan only. No code in this branch.** An Opus agent codes each slice, another
Opus reviews it.

marth 2026-09-24: "we will need to add a setting to set a summon limit for summon spells to MFO when valid.
The user may want two matrons, or two separate summons." Decided already on the card: the count is asked on
the board, in the gambit row, in a child popup when a summon spell is picked, only when it is a valid
question, with controller navigation. Storage was left open ("a co-save layout change only if nothing
existing fits").

Line numbers below are from origin/main `108b8068`. Re-verify before editing (they drift).

## 0. Summary

- "Two separate summons" already works when the list's limit is 2 or more: liveness is per spell and the
  limit gate counts every commanded actor. The missing part is **the same spell twice**.
- Three things stop a second Matron today. MFO's own per-spell liveness test. The **engine's summon caster**,
  which never starts a spell that already has an active effect on the caster (disassembled, section 1.3).
  And **Harbinger**, which composes that same engine bound on its Summon seat. So the animated road needs a
  small Harbinger ABI append. MFO alone can only make a second Matron on the unanimated one-shot road, and
  that is not an acceptable shipped road (animations are required for all actions).
- Storage: **bits 2 to 4 of the gambit row's existing flags byte**. No FLWR bump, no MCLS bump, no new record.
  Every shipped reader masks that byte (`& 1` since the first co-save, `& 3` since 2026-10-06), so the bits
  have always been written 0 and ignored. A count of 1 writes the same bytes as today.
- The mechanism caches **facts** (how many of this spell are live, appearing, listed, the limit) and judges
  them with one pure function against the asking row's count. No cache key changes.
- Five slices: S1 MFO mechanism + self-test on the one-shot road (tier A, threading carve-out), S2 Harbinger apply-count (tier A),
  S3 MFO claim road adoption (tier B), S4a row codec (tier A, small), S4b board UI (tier B), S5 full self-test
  and docs (tier B/C).

## 1. What stops a second Matron today

### 1.1 MFO's summon gate (`native/cast/Summon.cpp`, 483 lines)

| What | Where | Rule |
|---|---|---|
| Per-spell liveness | `CasterHasLiveSummon` `:35` | true if any effect in the caster's `EffectMirror` has `spell == a_spell`, is a summon or reanimate, and `commandedLive`. An unread mirror answers true (cast nothing). |
| The three questions | `SummonGate` `:202` (main thread only) | 1. Live: `CasterHasLiveSummon` `:216`. 2. Landing: an own `SummonCreatureEffect` still appearing, or no own effect and our own cast inside `fMagicSummonMaxAppearTime + 1 s` `:238-241`. 3. Limit: `commandedActors.size()` (raw, dead entries included, as the engine counts) + other spells still appearing `>=` `SummonLimit` `:255-275`. |
| The list's limit | `SummonLimit` `:121` | `(float)iMaxSummonedCreatures`, then `HandleEntryPoint(kModCommandedActorLimit, caster, spell, &limit)`, round half up. Exactly the engine's add-commanded-actor arithmetic (1.6.1170 `0x717800` id 40056, 1.5.97 `0x683D70` id 38993). Read at runtime, no list data. |
| Engine skip-cap flag | `SummonCapSkipped` `:141` | global id 516851/403330 `+0x340` bit 1, read only when both self-check rows verify. |
| Verdict ledger | `g_summonMx` / `g_summon` `:68-69`, `SummonState` `Actuation_internal.h:1006` | per `RecastKey(follower, spell)`: last verdict, when, last cast. Fresh for 1 s (`kSummonVerdictFreshSec` `:86`). |
| One-shot cast | `CastSummonOnce` `:398` (worker) posts `SummonOnMain` `:284` (main) | `CastSpellImmediate`, unanimated. |

So with one Matron alive, question 1 answers Live and nothing is cast, whatever the limit says.

### 1.2 The three roads that ask the gate

- **Animated claim road** (combat, Harbinger present, a combat controller): `cast/Fire.cpp:373-407` picks
  `SummonRoadFor`, `Claim` goes to `CastOn` and from there `cast/BuffRoad.cpp`. The claim road's "is it up"
  is `BuffUp` `BuffRoad.cpp:143`, a main-thread read latched per `SK(recipient, spell)` for 2 s
  (`kUpRefresh`), which calls `SummonGate` `:167` and maps Clear to No, Limit to Blocked, Live or Landing
  to Yes. Readers of that latch: `TickBuffLanded` `:284-304`, `BuffUpTransparent` `:517,529`,
  `BuffClaim` `:720,734-744`, `BuffRefreshGate` `:956-962`.
- **One-shot** (`CastSummonOnce`): gambit rules when the claim road declines, and the logistics table
  (`logistics/Service.cpp:1851`). An IAUS pick never takes it (`Fire.cpp:381-402`).
- **Out-of-combat substrate** (`bSubstrateCasts`): `SummonOnMain` `:345-357` files a Harbinger substrate
  cast. The follower's own AI casts it through the same Harbinger seats as the claim road.

Other readers of "live summon": `iaus/SpellBook.cpp:416` (IAUS drops a summon candidate while live),
`logistics/Service.cpp:1859` and `Fire.cpp:408` (non-summon placement spells), `scheduler/CombatScan.cpp:321`
and `scheduler/IausSource.cpp:619` (`SummonHoldsCastChannel`, `BuffRoad.cpp:532`).

`fix/mfo-summon-oneshot` (the engine limit gate) landed long ago (v2.0.13, MAP.md "Summon = one-shot
conjure"). `fix/summon-claim` merged at `33ce987b`.

### 1.3 The engine's own bound (disassembled here, 1.6.1170 unpacked binary)

`CombatMagicCasterSummon::CheckStartCast` (vfunc 0x06, 1.6.1170 `0x8203B0`, 1.5.97 `0x784080`, 1.7.104
`0x8358A0` per `Docs/VERIFIED-ADDRESSES.md` row `CasterConsent.CombatMagicCasterSummon.CheckStartCast`):

```
0x8204a6  call 0x81e500          ; (caster, controller)        must be true
0x8204b6  call 0x81e400          ; (actor, [caster+0x18] item) must be FALSE
0x8204c6  call 0x81e290          ; (controller, actor, ...)    must be true
```

`0x81E400(actor, item)`: a null actor answers false. A concentration item (`item->vfunc[0x2A8/8]() == 2`)
answers false. Otherwise it walks `[actor+0xA0]` (the MagicTarget) with a visitor (vtable `0x18D53E8`,
Accept `0x838A30`) whose whole body is `result = (ae->spell[+0x40] == item)`. So: **the engine's summon
caster never starts a non-concentration spell that already has an active effect from that spell on the
caster.** It does not look at the summon limit at all.

Harbinger mirrors this on purpose. `native/core/CastSeats.cpp` (origin/main `f629ae8`): the Summon row is
`{ VTABLE_CombatMagicCasterSummon[0], "Summon", Bound::kCaster, kCastSeat_Summon }` (`:201`), and the 0x06
thunk answers `NO (engine bound): its effect is already active on the caster` when `AlreadyApplied(caster,
spell)` (`:407-417`, used `:657-672`). The claim stands but never fires.

Consequence: on the claim road and on the substrate road a second cast of the same summon spell is refused
below MFO, and MFO would then run into its never-fired bound and hold the rule off for the fight. **The
count cannot be an MFO-only change.**

### 1.4 Engine facts still to OBSERVE (principle 5)

- F2. A second `SummonCreatureEffect` from the same spell and caster does not dispel the first, when the
  limit has room. Known from vanilla Twin Souls play, not yet observed in our logs. S1's self-test observes
  it on the one-shot road before anything else is built on it. If the first Matron dies when the second
  lands, STOP and report.
- F3. Whether the summon combat ITEM also holds an already-applied or commanded-actor test
  (`CombatInventoryItemMagicT<..., CombatMagicCasterSummon>` 0x0C and 0x0F `CheckShouldEquip`, 1.6.1170
  `0x819AA0` / `0x8318F0`). Harbinger's claim already forces the equip for a first summon. S2 reads these
  two functions and their 1.5.97 and 1.7.104 twins before it designs its change.
- F4. The 1.5.97 and 1.7.104 twins of `0x81E400` (expected identical logic, MagicTarget at `+0x98` on
  1.5.97). S2 verifies, since Harbinger's `AlreadyApplied` is plain C++ and needs no offset.

## 2. Data model

### 2.1 Where the count lives: the row's flags byte (recommended)

`Gambit` (`native/State.h:28`) gains `std::uint8_t summonCount = 1`. Values 1 to 7, and `kSummonCountMax = 8`
meaning "as many as the list allows" (question Q2).

Wire: the row's flags byte (`Serialization.cpp` `WriteRowT` `:125`, `ReadRowT` `:171`, layout comment
`Serialization.h:400-407`).

```
bit 0     enabled                                   (first co-save, 9f1fe6cf)
bit 1     enabled, appended subject                 (2026-10-06, d8b0aa3c)
bits 2-4  summonCount - 1   (0 = one, 7 = "max")    NEW
bits 5-7  reserved, written 0, masked off on read
```

Why this is safe, checked in git history:

- Every shipped reader masks. `g.enabled = (flags & 1u) != 0` from `9f1fe6cf` (2026-07-21) until
  `d8b0aa3c` (2026-10-06), `(flags & 3u) != 0` since. No shipped reader ever tested `flags != 0`.
- Every shipped writer wrote 0, 1 or 2. So every existing row decodes to count 1, and a row whose count is 1
  is written byte for byte as today.
- A disabled row with a count writes bits 0 and 1 clear. Older DLLs read it disabled, as they should.
- **No version bump**: `kSchemaVersion` stays 6, `GambitWire::kRowSchema` stays 6, `kClassesVersion` stays 2.
- **MCLS follows for free.** It stores rows through `GambitWire::WriteRow` / `ReadRow`
  (`classes/State.cpp:154,184,284,303`). `WriteRowAt(v5)` writes the same flags byte, and a v5 DLL masks it.
- **Downgrade cost, stated**: an older DLL ignores the bits (the follower keeps one per spell, the behaviour
  before this feature) and its next save writes them 0. The count comes back as 1. Safe in direction. This
  is the same cost the helmet override and the IAUS toggle documented for the FLWR enabled byte. Compare
  FLWR v6, where a downgrade destroys every board.

It is still a co-save codec edit, so it is reviewed as tier A (CLAUDE.md carve-out), but it is about 15
lines of codec.

Proof pattern to copy: `native/FlwrEnabledByte.h` + `tools/flwr_byte_test`. New `native/GambitRowFlags.h`
(standard headers only): `Encode(enabled, appendedSubject, summonCount)`, `Decode(byte)`, and
`static_assert`s over all 256 byte values that (a) the two older readers (`& 1`, `& 3`) see the same enabled
state the new writer meant, (b) count 1 encodes to exactly 0, 1 or 2 as today, (c) decode of every byte
gives a count in 1 to 8. `tools/flwr_byte_test` (or a sibling) runs the same header on the host.
`WriteRowT` / `ReadRowT` call it. Reserved bits 5 to 7 set in a read byte: mask, log once at warn (a newer
DLL wrote it), never fail the row.

### 2.2 Alternatives, and why not

| Option | Cost | Verdict |
|---|---|---|
| FLWR v7, row appends a u8 | bumps `kSchemaVersion` and `kRowSchema` to 7, a `version >= 7` reader, `WriteRowAt` range, MCLS reads rowSchema 1 to 7, MCLS self-test variants, and a downgrade destroys every board (the v6 note in `Serialization.h:311-313`) | Only if the flags bits are rejected in review. Clean but expensive for 3 bits. |
| New record keyed (follower, spell) | a ninth record, bounds, ResolveFormID, orphan sweep | Changes the meaning to "per spell", not "per row". The board would show a count on a row that another row can override. Rejected (see 3.2). |
| Reuse `cooldownTenths` | none | Rejected. `CombatScan.cpp:161,389` paces any row with a non-zero cooldown. |
| INI / MCM | none | Rejected by marth on the card (not an MCM setting, and not save scoped). |

### 2.3 Every site that names a row field

Rule for the coder: **grep `cooldownTenths`. Every site that names it needs a decision for `summonCount`.**
Today that is `State.h:47`, `Board.h:46`, `Board.cpp:1235,1551,1594,1613`, `Board_FieldKit.cpp:1196-1206`,
`scheduler/CombatScan.cpp:161-194,389`, `classes/Defaults.cpp:76,87`, `classes/State.cpp` (`SameRow` `:374`
and the self-test rows `:507,524`), `Serialization.cpp`, `tools/mcls_byte_test/test.cpp`. Plus
`Evaluator.cpp:1013` (the Choice fill) and `selftest/SelfTest_internal.h:51` (`TempRow`).

- `classes/Defaults.cpp:87` ("is this row still the default") must compare `summonCount` too.
- `DefaultGambit` gains `summonCount = 1`. No class default sets it in this card (the add-ons own their
  code, CLAUDE memory 11-19. G18's Necromancer interplay is the limit read, which already goes through
  `kModCommandedActorLimit`).

## 3. Mechanism

### 3.1 Facts, and one pure judge

New small header `native/cast/SummonRule.h` (standard headers only, so `tools/iaus_harness` can test it):

```
struct SummonFacts {
    int  ownLive;        // this spell's summon effects whose commanded actor is alive. -1 = not read yet
    int  ownAppearing;   // this spell's effects still appearing, plus 1 while our own cast has no effect yet
    int  listed;         // commandedActors.size(), raw (the engine's own count)
    int  otherPending;   // other summon spells of his still appearing
    int  limit;          // SummonLimit(caster, spell)
    bool noCap;          // the engine's skip-cap flag
    float youngestOwnAgeSec;   // age of the youngest own summon effect, large when none
};
enum class SummonVerdict { Clear, Live, Landing, Limit };
SummonVerdict Judge(const SummonFacts&, int want);   // want: 1..7, or kSummonCountMax
```

`Judge`, in this order (the order of today's gate, so want 1 gives today's answer in every case):

1. `ownLive < 0` gives Live (unread: cast nothing).
2. `wantEff = (want == kSummonCountMax) ? limit : clamp(want, 1, 7)`. `ownLive >= wantEff` gives Live.
3. `ownAppearing > 0` gives Landing. One cast of a spell in flight at a time, always.
4. `!noCap && listed + otherPending >= limit` gives Limit (today's test, `Summon.cpp:274`).
5. Clear.

**Effective cap = min(row count, the list's limit)** falls out of steps 2 and 4. "Max" resolves to the limit
itself, so it stays finite even when the engine's skip-cap flag is set.

`SummonGate` splits into `SummonFactsOf(caster, spell)` (main thread, the engine reads of today's
`:202-275`, plus counting instead of the first hit) and `Judge`. `CasterHasLiveSummon` stays as it is for
its other readers.

The "our own cast has no effect yet" floor (`:240`) is `!ownEffect && lastCast young` today. With a first
Matron up, `ownEffect` is already true, so the floor would not cover the gap after cast two and a third cast
could slip in. New rule: `SummonState` records `ownEffectsAtCast` when it stamps `lastCast`, and the floor
counts while `lastCast` is young and the own-effect count has not risen above it.

### 3.2 Each row keeps its own count

The asking row's count is the `want`. Two rows can cast the same spell with different counts (row 2 "three
or more foes: Matron x2", row 6 "always: Matron x1"), and each tops up to its own number while its condition
holds. This is why the caches hold **facts and not verdicts**: a verdict computed for one row's count is
wrong for another row, and whichever row asks first each lap would starve the other.

- `g_summon` (`SummonState`) stores the facts beside the verdict. `CastSummonOnce`'s cached-verdict switch
  (`:420-431`) keeps Cast, Landing and Limit as they are and re-judges a cached Live with its own want.
- The claim road's `UpLatch` (`BuffRoad.cpp:134`) stores `SummonFacts` for a placement spell. `BuffUp` takes
  `want` and judges on read. The posted closure captures no want. Keys stay `SK(recipient, spell)`.

Different summon spells share the list's limit, first come. A summon already out keeps its slot until it
dies (today's rule, `Summon.cpp:255-264`). MFO never casts into a full list, because the engine would evict
the oldest live summon.

### 3.3 How the want reaches the gate

- `Eval::Choice` (`native/Evaluator.h:15`) gains `std::uint8_t summonWant = 1`, filled from the row at
  `Evaluator.cpp:1013`. An IAUS choice leaves it 1 (question Q4).
- `cast/Fire.cpp` sets a worker-serial ambient `g_firingSummonWant` beside `g_firingRule` (`Fire.cpp:221`,
  declared `Actuation_internal.h:243`), reset by the same `FiringScope`. Same reasoning as the comment
  there: every claim road reader is reached only from `Fire()`.
- Explicit parameter where the caller is outside `Fire()`: `CastSummonOnce(..., want)` (called from
  `Fire.cpp:407`, `Service.cpp:1852`, `Auto.cpp:894`), `SummonHoldsCastChannel(f, sp, want)`
  (`CombatScan.cpp:321`, `IausSource.cpp:619`), and `FireRelease` (`BuffRoad.cpp:218`) gains `want` so
  `TickBuffLanded` judges with the count the claim was filed for.
- `SummonOnMain` captures the want by value in its posted closure.

### 3.4 "Landed" must not depend on the want (the trap)

Today a fired claim counts as landed when the up-read says Yes (Live or Landing). Take a row with want 2
and no Matron out. Cast one fires and the Matron appears. Once it is alive the judge says Clear (1 live
against want 2), which the claim road reads as No. Landing would have read as Yes, but the appearing phase
can fall entirely between two 2 s reads. So `TickBuffLanded` (`:284-304`), `BuffClaim` (`:734-738`) and
`BuffRefreshGate` (`:956-962`) never see a Yes for a cast that landed perfectly, call it FIRED but NEVER
LANDED after `kHoldLastSeenCapMs`, and hold the rule off for the fight. The second Matron never comes.

One helper, used by all three: `SummonLanded(facts, sinceClaimFiled)` = an own summon effect was born after
the claim was filed (`latchReadAt - youngestOwnAgeSec >= filedAt - 0.5 s`). The existing test (Yes or
Blocked) stays as it is and this is one more "landed" input, so want 1 behaves exactly as today.

The coder audits every per-spell set in `BuffRoad.cpp` for "this spell was just cast, so do not cast it
again": `g_fired`, `g_neverFired`, `g_fireSeen`, `g_fireReleased`, `SelfBuffRecastLocked`, the LEFT hand
lock, and `APMFBridge::TakeFireOnceSpent`. Each gets one line in the report: keeps, or changed and why.

### 3.5 Harbinger: claim-declared apply count (S2, tier A)

A claim says how many applications of its spell may be active on the caster before the Summon row's bound
says no. Outline for the Harbinger plan (its own Fable plan document, short):

- `APMF_API.h` append, ABI v51: a small packed field in `CastRequest::flags` in the style of
  `kCastFlag_StopPctShift` / `Mask` (`:1598-1599`), for example `kCastFlag_ApplyCountShift = 19`, 3 bits,
  value n = "up to n + 1 applications", 0 = today. A coverage bit `kCastSeat_ApplyCount` in `castSeats` so a
  client can ask. An older Harbinger ignores the bits and keeps today's bound (fail closed for the count).
- `CastSeats.cpp`: `AlreadyApplied` becomes a count of active effects with `ae->spell == item` on the
  caster, compared with the claim's count, **on the Summon row only** (`Bound::kCaster` and the Summon
  vtable). Every other row and a claim with 0 in the field are byte for byte as before.
- Refused with: a concentration claim, `kCastFlag_DenyHandOnly`, `kCastFlag_CorpseTarget`, RequestEx, and a
  spell that is not a Summon Creature spell.
- The count is part of the claim identity on the MFO side (like `CastClaim::fireOnce`,
  `apmf/APMFBridge_internal.h:108`): a change is release and re-file.
- F3 and F4 (section 1.4) are read first. If the item's `CheckShouldEquip` holds its own bound, the same
  count is composed there.
- Harbinger's own dev probe line shows the YES at 0x06 with "applications 1 of 2".
- MFO mirrors `native/APMF_API.h` exactly (sha256 equal, as today).

### 3.6 When the second summon cannot be animated

Rulings already given, applied, not asked again:

- Harbinger absent: the legacy one-shot serves every summon as today, the second one too.
- Harbinger present but without `kCastSeat_ApplyCount` (ABI < 51) and the row wants a second one of a live
  spell: **held**, transparent, one `[summon]` info line per (follower, spell) per 15 s naming the missing
  Harbinger version. Never the unanimated one-shot as a decline fallback. No retry watchdog.
- An IAUS pick is never one-shot (unchanged).

## 4. Board UI

Placement was decided on the card. Shape:

- **Child popup on picking a summon spell.** In the SPELL cell's popup (`Board_FieldKit.cpp:1235-1305`),
  picking a known spell whose snapshot entry says `summon && summonLimit > 1` queues `SetSpell` as today and
  arms `##summoncount`, which opens the next frame through the existing `listPopup` helper (`:802`), the
  same helper the cooldown cell uses (`:1196-1215`). Entries: `1`, `2`, ... up to `min(limit, 7)`, then
  "As many as allowed (now N)" (Q2). The current value has default focus.
- **Changing it later**: open the SPELL cell, the current spell has default focus, press [A] on it, the
  count popup opens. Two presses, no new column, no new nav target.
- **The cell shows it**: `Conjure Matron x2`, or `Conjure Matron (max)`. When the stored count is above the
  limit right now, the tooltip says "The list allows N right now". Nothing is rewritten.
- **Only when valid**: not a summon, or limit 1, means no popup and no suffix. A stored count is kept, not
  cleared, when the limit dips (a perk can come back).
- **Gamepad**: `listPopup` is already d-pad / [A] / [B] (the cooldown list is the precedent, pad first, no
  slider, no typing). [B] closes and keeps the count. No hotkey.
- **Edits** (`Board_internal.h:36`): new `EditKind::SetSummonCount`, applied in `Board.cpp` beside
  `SetCooldown` (`:1611-1615`), refused unless the row's action is a cast and its spell is a summon (a stale
  snapshot), clamped 1 to 8. `SetSpell` to a DIFFERENT spell, `TeachSpell`, and `SetAct` / `CycleAct` off a
  cast action reset the count to 1 (one helper, like `CooldownAfterActionChange`). `SetSpell` to the same
  spell keeps it.
- **Snapshot** (main thread, where the board already builds spell entries): each known spell entry gains
  `summon` and `summonLimit`, from a new public main-thread `Actuation::SummonLimitNow(actor, spell)` that
  wraps `SummonLimit`. `RowView` (`Board.h:44`) gains `summonCount`, `summonValid`, `summonLimit`.
- Strings through `Str::K` keys (title, the max entry, the cell suffix, the tooltip), in `Strings_keys.h`
  and the translator template.
- `Board_FieldKit.cpp` is 1561 lines, past the plan-a-split mark. This slice adds about 40. **Do not split
  inside this task.** The report says so and the split stays its own round.

## 5. DEV self-tests (marth only boots and loads)

Built on `native/selftest/` self-driving runs (`Setup.cpp`, `Fixtures.cpp`). Nothing list specific: the
spell is vanilla **Conjure Familiar** (Skyrim.esm local `0x000640B6`, the coder verifies it in the master
the way `SpawnSpec::baseLocal` was), the foe is the stock `SpawnSpec` mudcrab.

New pieces the tests need:

- `TempRow` (`SelfTest_internal.h:51`) gains `summonCount = 1`. Run rows are never written to FLWR
  (`Serialization.cpp:610` skips `IsRunRow`), so a test count can not reach the save.
- **Mana fixture** (kind `"mana"`, modelled on `"hurt"`): a temporary Magicka top-up so any follower can pay
  two casts plus the reserve, in the ledger, removed at cleanup and by the load-orphan sweep. `'MFST'` kinds
  are strings, so this is no layout change. An older dev DLL drops the unknown kind (dev builds only).
- **Limit lift**: when `SummonLimitNow(follower, spell) < 2`, the run raises GMST `iMaxSummonedCreatures` by
  the missing amount **in memory**, recorded in `RunSetup` and put back at teardown and in `ClearAll`. GMSTs
  are not in the save. Logged at info both ways. A restore that did not take logs at ERROR.
- **Teardown dispels the lent spell's summons** in the same main-thread closure that removes the lent
  spell, so no test familiar outlives the run or rides a save for longer than the game's own 60 s.
- A dev counter of summon casts per (follower, spell) (one-shot casts in `SummonOnMain`, claim fires from
  the existing fire observation) so a test can assert "exactly 2 casts".

| Test id | Slice | Setup | PASS | FAIL |
|---|---|---|---|---|
| `summon.count_one_holds` | S1 | LOGISTICS row "always: cast Familiar", count 1, limit lifted to 2 | exactly 1 live familiar for 15 s, 1 cast | 2 live, or a second cast (the 23 Matrons regression) |
| `summon.count_two_oneshot` | S1 | same row, count 2, limit 2 | 2 commanded actors alive at once from this spell for 3 s, exactly 2 casts. **Observes F2.** | first familiar gone when the second lands, a third cast, or timeout 60 s |
| `summon.count_capped` | S1 | count 2, limit forced to 1 (no lift, skipped with INFO when the list's own limit is 2 or more) | 1 live, verdict Limit seen, 1 cast, the first familiar never replaced | 2 casts |
| `summon.count_two_claim` | S5 | COMBAT row "foe: any, cast Familiar" count 2 + spawned mudcrab (respawns 6), Harbinger with `kCastSeat_ApplyCount` (else pending with the reason) | 2 alive at once, both casts are claim fires (no `road=direct` line, no unanimated note), no FIRED but NEVER LANDED warn | a one-shot cast, a never-landed hold-off, or 1 live at timeout 90 s |
| `summon.count_roundtrip` | S4a | none (in memory, like `bClassCoSaveSelfTest`) | rows with count 1, 2, 7, max, enabled and disabled, appended subject, written and read through FLWR and MCLS buffers come back equal, and count 1 bytes equal the pre-change bytes | any mismatch |

Evidence lines name the follower, the two commanded FormIDs, the cast count and the facts. Reads in `step()`
are pure (`SelfStatus` commanded mirror, `EffectMirror`, the dev counter).

## 6. Slices

| # | Repo | What | Tier | Author / review | Depends |
|---|---|---|---|---|---|
| S1 | MFO | `SummonRule.h` (facts + Judge), `SummonFactsOf`, the cast-floor fix, `Choice::summonWant`, the ambient + parameters, facts in `g_summon`. `TempRow.summonCount`, mana fixture, limit lift, teardown dispel, tests 1 to 3. No board, no co-save, want is 1 everywhere outside the tests. | A by the threading carve-out (the worker / main summon ledger under `g_summonMx` changes shape) | Opus codes, Opus tier 3 | none |
| S2 | Harbinger | ABI v51 apply count on the Summon row, coverage bit, F3 / F4 reads, docs, API history | A | short Fable plan, Opus codes, Opus tier 3 | none (parallel with S1) |
| S3 | MFO | claim + substrate carry the count (`APMF_API.h` mirror, `CastClaim` identity, `BuffClaim`, `FileSubstrateCast`), `UpLatch` facts, `SummonLanded`, the 3.4 audit, the 3.6 hold | B, with the byte-shared header mirror checked by sha256 | Opus codes, Opus one pass | S1, S2 |
| S4a | MFO | `GambitRowFlags.h`, `WriteRowT` / `ReadRowT`, `Serialization.h` layout notes, MCLS `SameRow` + self-test rows, host byte tests, `summon.count_roundtrip`, `Defaults.cpp` | A (co-save codec), small | Opus codes, Opus tier 3 | S1 |
| S4b | MFO | board: snapshot fields, popup, cell text, `SetSummonCount`, reset helper, strings | B | Sonnet codes, Opus one pass | S4a |
| S5 | MFO | `summon.count_two_claim`, `Docs/SELFTEST.md`, MAP.md (summon entries, "to change the count rule edit `SummonRule.h Judge`", "to add a row flag edit `GambitRowFlags.h`"), `Docs/INVARIANTS.md` note on the flags byte, STATUS, the in-game test list rows 24j / 433, README line, ClickUp | B test + C docs | Sonnet, Opus one pass on the test | S3, S4b |

Order with two agent slots: S1 and S2 together, then S3 and S4a together, then S4b, then S5. One deploy
carries MFO.dll and APMF.dll together.

## 7. Traps

1. **Want 1 must be today's behaviour, exactly.** Every existing row is count 1. The review walks `Judge`
   with want 1 against today's `SummonGate` case by case, and the three S1 tests run before any UI exists.
2. **The engine and Harbinger bound (1.3).** Do not "fix" a refused second cast by sending it down the
   one-shot. That is a decline fallback and an unanimated action.
3. **Landed versus want (3.4).** The false never-landed hold-off looks like "the second summon sometimes
   never comes" in the field.
4. **The cast floor (3.1).** Without `ownEffectsAtCast`, a third cast can leave between cast two and its
   effect appearing. The engine would then evict a live summon.
5. **Never count only live entries for the limit.** The engine counts dead-but-listed entries. Unchanged
   from today, do not tidy it.
6. **Threading.** `SummonFactsOf` and every engine read stay on the main thread (INVARIANTS #83, #84). The
   worker sees facts only through `g_summon` / `g_up` under their leaf locks. No engine call under either.
   `g_firingSummonWant` is worker serial like `g_firingRule` and is reset by `FiringScope`.
7. **Flags byte.** Bits 5 to 7 stay 0. Never test the byte with `!= 0`. `enabled` stays `(flags & 3) != 0`.
   A disabled row keeps its count.
8. **Carrier copies (ABI v50).** A cast through `kCastFlag_CarrierRow` leaves `ae->spell` = the pool copy.
   If a summon can ever take the carrier row, both MFO's per-spell count and Harbinger's apply count read 0
   for it. S3 checks whether a summon claim can set that flag and refuses the pair if so.
9. **Max under the skip-cap flag** resolves to the computed limit, never to "no bound".
10. **The self-test's GMST lift is process wide.** Restore it in teardown and in `ClearAll`, log both, and
    never write it to an INI.
11. **Reanimate is not in scope.** `IsSummonSpell` (`cast/Auto.cpp:345`) is Summon Creature only. Thralls
    keep one per spell (in-game test 24j stays true).
12. **No list data.** No Matron FormID anywhere, the test uses the vanilla familiar.
13. **File size.** `Board_FieldKit.cpp` 1561, `Board.cpp` 2155: report, never split inside a slice.

## 8. Opus coder brief outline (per slice)

- Branch from origin/main in its own worktree under `/mnt/gaming/modlists/Projects/_tuning/`, disk log under
  `/mnt/gaming/modlists/Projects/_agentlogs/mfo/`, WIP pushes at checkpoints, HANDOFF at the end.
- Read first: this plan, MAP.md entries "native/cast/" (summons, BuffRoad, SUMMON CAST CHANNEL), section 10
  (self-test), CLAUDE.md "five things", `Docs/INVARIANTS.md` #4, #9 to #12, #83, #84.
- The file boundary of the slice (section 6 row, files named in sections 2 to 5). Anything else is reported,
  not touched.
- Verify every symbol in `_commonlib/mit-3.7-fork` (`SummonCreatureEffect`, `ActiveEffect::elapsedSeconds`,
  `commandedActors`, a dispel call for the teardown, the GMST setter). Nothing from `live-alandtse-ng`.
- Local MSVC build green on the final SHA, both DLL flavours for self-test slices, host tools
  (`tools/flwr_byte_test`, `tools/mcls_byte_test`, `tools/iaus_harness` for `Judge`) run and pasted.
- No merge, no tag, no force push, no split. Name 1 to 5 uncertain spots for the reviewer.

## 9. Review focus

- S1: `Judge` at want 1 equals today's gate in all cases. The floor fix. Lock discipline on `g_summon`. The
  cached-Live re-judge can not double cast (the main closure re-checks facts before it casts). Test teardown
  restores the GMST, the magicka and the lent spell on every exit path, and after a mid-run load.
- S2: every row except Summon and every claim with a zero field is byte for byte unchanged. The count is the
  engine's own walk (all listed effects with that spell). Combat thread rules of `CastSeats.cpp` hold (no
  lock, no FormID lookup). ABI append only, static_asserts, history doc.
- S3: claim identity includes the count. No road sends a refused second summon to the one-shot. The three
  landed judges use the one helper. The sha256 of `native/APMF_API.h` equals Harbinger's.
- S4a: the 256-value static_asserts against both older readers. Count 1 bytes identical (the roundtrip test
  compares against bytes written by the old writer logic). MCLS v1 and v2 readers untouched. No version
  constant changed.
- S4b: stale-snapshot refusal, the reset helper covers every edit that changes the spell or action, pad path
  end to end, no hover-only information.

## 10. Questions for marth

Only the ones that change the build. Each has a recommendation, and the plan above assumes it.

1. **Two rows cast the same summon with different counts.** (a) Each row keeps its own count, so "3+ foes:
   Matron x2" above "always: Matron x1" tops up to two only in big fights. **Recommended**, and it is what
   the row shows. (b) The largest count wins for that spell on that follower. Simpler inside, but a row
   showing x1 could keep two up.
2. **A "max" entry in the popup** ("as many as the list allows", follows the limit when a perk changes it).
   **Recommended: yes.** It costs one wire value. Without it the entries are just 1 to the current limit.
3. **Default when a summon spell is picked.** **Recommended: 1** (every existing row stays as it is, and the
   popup is one press away). The other option is the list's limit, which makes every new summon row a
   double summon on a Twin Souls list without the user choosing it.
4. **Followers running on IAUS have no rows.** **Recommended: they stay at one per spell in this card**, and
   a follow-up card lets IAUS score a second summon with numbers from the sim (the sim already models
   summons as bodies with the engine's limit). The other option is a per-follower count on the board that
   IAUS reads, which is a second place for the same setting.
5. **Reanimate rows (two thralls).** **Recommended: not in this card.** Reanimate has corpse targeting and
   its own Harbinger seat. A follow-up can reuse the same flags bits and `Judge`.

## 11. Co-save impact in one paragraph

No record version changes. One byte that every row already has (the flags byte) gains a 3-bit field in bits
that every shipped DLL writes as 0 and masks on read. FLWR stays v6, the row schema stays 6, MCLS stays v2
and picks the field up through the shared codec. Old saves read as count 1. A newer save on an older DLL
plays as count 1 and loses the count on that DLL's next save. Dev builds: `'MFST'` gains a fixture kind
string, no layout change. Harbinger: ABI v50 to v51, append only.

## marth's decisions (2026-12-08)

- Q1 two rows, same summon, different counts: **each row keeps its own count** (recommended).
- Q2 a "max" entry in the popup: **yes** (recommended).
- Q3 default when a summon spell is picked: **1** (recommended).
- Q4/Q5 scope: marth verbatim: "I guess summons will need to be tested in thier own runs, and likely have thier own sentient AI. Summoning the appropriatte summon is also of high importance, elemental abilities of the summon, as well as avoiding overkill, and tracking abilities that affect summon strength".
  => THIS card = gambit-row counts only (S1-S5 as planned). IAUS followers stay one per spell here. Reanimate stays out.
  => NEW follow-up card (filed same day): Summon Sentient AI: summons get their own sim runs and their own IAUS scoring: pick the appropriate summon (the summon's elemental abilities vs the foes, avoid overkill, track abilities/perks that change summon strength), and how many to keep up; reanimate thralls under the same rule.
