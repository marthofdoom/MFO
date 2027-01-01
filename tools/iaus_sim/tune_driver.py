#!/usr/bin/env python3
"""The whole per-class IAUS curve tuning, unattended and resumable (marth 11-12: "The sim should be used to find all the ideal edge
case numbers"; "If fable thinks it can save tokens by building a script that can tune, it should"). HOST-ONLY, standard library only.

    tools/iaus_sim/tune_driver.py --bin <sim binary> --out <dir> [--smoke] [--classes a,b] [--worlds builtin,LoreRim,Tuxborn,Vanilla]
                                  [--train-world builtin|<list>]
                                  [--stages prep,rejudge,classes,edge,follow,spells,worth,joint,gap,globals,consts,floor,rating,recalib,logistics,loot,summary] [--jobs 12]
                                  [--decisions auto|ask] [--replay <summary.json>]
                                  [--live <table.json> [--revalidate] [--oracle-gate]]   (CA-1: live/table.py, run by live/run_round.py --round <name>)

LIVE      (CA-1, marth 12-15) --live <table.json>: the LIVE TABLE is the record of what ships and the base a round's delta is applied onto, NEVER a
          gate. Its combat values are in the simulator wrapper, so every base arm (an empty table, no --set) of this round IS the live table,
          played in this round with this round's binary, U and seeds; its loot-side values (live/table.py is_loot_side) go on the loot command
          sites only. A summary of another live table is never carried over. --revalidate: the live table itself against the compiled one
          (no search stage). --oracle-gate: the joint also requires the class oracle's gap not to rise on any cell (oracle_gate_check).

Runbook, verdicts and the decisions this script may NOT take: Docs/research/2026-11/iaus-sim-v2.md section 33.
DECISIONS (marth 11-13, Docs/research/2026-11/tuner-auto-decisions.md): with `--decisions auto` (the default) a round needs no human decision.
          What used to be an open decision is decided by a rule (the two gates below) and written to summary.json `auto_decisions`
          with the rule and the numbers, or is a report-only note that never blocks. `--decisions ask` is the old behaviour (open
          decisions, no card / potion gate). `--replay summary.json` replays an old round's open decisions through the new rules offline.

RESUME    every simulator result is written to the RESULT STORE (store.py: one SQLite file per machine, --store, shared by every round) the
          moment it exists and every stage is a pure function of the store, so running the SAME command again continues where it died
          (finished work replays in seconds). A round directory of an older driver (<out>/cache.jsonl) is imported into the store once. <out>/progress.log
          has one line per finished step; <out>/summary.json and <out>/summary.md are rewritten after every stage.
WORLDS    built-in (no list data) and the lists of ~/.cache/mfo-list-balance (test input only). Every world prices a potion with ITS
          OWN potion-worth table (potion_worth.py; the built-in one is tools/iaus_sim/PotionWorth.h).
FOES      when this round's game draws how the foes behave (foeMix, FoeMix.h) main() puts one more stage last, `foeways`: the final table and its base against EACH way the foes can behave, in
          every world; a table worse than its base against one of them is refused (stage_foeways). It is described here and not under STAGES, because SUMMARY["rule"] is this text from its first
          "RULE" on and goes into every round's summary.
STAGES    prep      the world inputs exist, each list's potion-worth table is measured.
          rejudge   values an earlier round left open, re-judged under RULE (default: the Warrior stamina-drink midpoint 0.15).
          classes   per class: every knob the class table can move (curve parameters, Piece points, consideration weights, family
                    weights, edge scalars) -> liveness screen -> coordinate descent over the live ones, most sensitive first, an
                    accepted value carried into the next sweep -> holdout -> many-seed gates -> fresh-seed cross-world confirmatory
                    -> Knight guard floor. The T1 rows (melee, ranged, mage) are searched first and their accepted values are
                    every later class's baseline. One dashboard results file per finished sweep.
          follow    THE ORACLE GAP IS THE SCORE (marth 11-17: "The tuning then follows the Oracle as its guide"; iaus-sim-v4.md 6.3 and 14). Per class,
                    on its gap fights: a candidate is accepted when it closes the gap to the class oracle (the class's own abilities only),
                    holds on fresh gap fights and on held-out places and books, and passes the J gates as a FENCE. Its RULE is its docstring.
          spells    the shared spell-worth numbers (t.unmeasuredDamage, the cast families' weights, the damage / exploit / overkill / variety /
                    control_worth curves, the SpellWorth rows of SW_KNOBS) against the SPELL REGRET on field-size books, pooled over
                    the cells that cast. One oracle fight prices every candidate (--regret-alt). Its RULE is its docstring.
          worth     the shared worth-the-gold table (needs --sim-flags "--consumables on"), before joint: joint grades it too.
                    (worth and loot refuse AT START, before any work, without --sim-flags "--consumables on"; loot without --loot-places <set> and its <set>.loot.json)
          joint     the whole final table (class rows AND the shared spells / worth values) against the shipped one on every cell (128 seeds, three configs), and each T1 value
                    left out in turn. A failure is an open decision: no value is written.
          edge      marth "Widen to x4 / x0.25": only knobs whose accepted value sits at the edge of the range tried are searched
                    again past it, same RULE; a wider value that passes is an open decision (never shipped).
          globals   the shared Tuning winners of the earlier round, confirmed on fresh seeds on every world with the per-class gate
                    and the decision-switching rate next to J.
          consts    the compile-time constants never probed (const_probe.sh variants).
          floor     the Knight line's guard floor per world with the final table, and why the unguarded blows found no guard.
          posturecheck  the round is fought with a posture meter in every world (owner, 12-22) and most lists have none: the final table and the incumbent
                    play the same paired seeds once more with --ship-set posture=off; a cell worse beyond Holm at 0.05 and by 0.15 J has its values HELD and the
                    joint runs again; a world worse over all its cells holds the table; a list with a meter of its own is left out. Also the guard table of the summary (its breaks are a MODEL). Nothing under --ship legacy.
          rating    the rating battery per world with the final table, classes under their tier flagged.
          recalib   the built-in potion-worth table re-measured under the accepted values; each accepted value confirmed again with it.
          gap       the oracle gap per class and world on the shipped and the final table, the divergences classified (a) curve /
                    weight, (b) missing consideration or input, (c) missing behaviour, (d) modelling suspect; (a) drives a bounded
                    extra search; (b)-(d) are open decisions and <out>/gap-ledger.md rows. Its RULE is stage_gap's docstring.
          logistics the logistics world (Logistics.h): today's loot rules against the loot oracle per class (IAUS loot policy: post-T2).
          summary   summary.json + summary.md.

CELLS     15 by default (the Beta 1 cells: 12 tree-ON classes and the 3 tree-OFF base cells). Under --cells all, + those of the 23 T3 / T4 / T5
          classes the game lets a player pick (Classes::Choosable, read from the binary's --print-choosable: 27 cells today), and all 38 under
          --cells all --unfinished (sim batch T2 item C). "Every cell" below means the cells of the run; summary.json config records them
          (cells, unfinished, cell_list).

RULE (fixed before any result of this driver was read; a number is ACCEPTED only when every line holds):
  train        built-in world, the training configuration (ship_config.py ROLES: g3 = the lab's old default roads in legacy, `shipped` = the game as it ships under --ship game;
               the "stealth off and as shipped" gates below are then the one gate `target`), seeds 1..N: the best value of a sweep has paired d > 2.5 se and d >= 0.15 J.
  holdout      seeds 1001.., never used to pick: d > 1.5 se.
  gates        marth, Q-gate-rule "Gate on many seeds": judged on the train + holdout seeds, never on a six-seed set. With stealth
               off and as shipped, no class may get WORSE, and a drop counts only beyond noise: worse = d < -2 se and d < -0.05 J
               (when every cell is judged at once, -2.5 se); and never more than 0.5 J down (Thief, Mercenary 0.25) when
               that drop is itself outside one se. A class value moves its own class only: the companions play the base arm's table (BASE_ENDS). Under --ship
               legacy a T1 row (melee / ranged / mage) is also the companion in other classes' fights, so its value is gated on every cell there (moved_cells).
  cross-world  fresh seeds 4001.. on every world: the equal-weight mean of the worlds' d is > 2 se, no world is worse (d < -2 se),
               and as shipped the mean over the worlds is not worse and inside the band. A list's actors are test input: a value
               that is best on one list only is never accepted.
  joint        the whole final table against the shipped one on every cell, on the train + holdout seeds, at all three configs:
               no cell worse (the all-cells-at-once bar), no all-cell mean worse, and no T1 value whose removal makes the table better.
  knight       the Knight line's guard floor (>= 60% under two or more own-taunted foes, measured on 36 seeds) holds on every
               world, default and as shipped; where the shipped table is already under it, the value may not lower it by more than 0.5.
  card         CLASS IDENTITY (marth 11-13: "a class must play like that class"; sim batch T2, marth 12-15: "as long as teh overall shape
               of actions represents what that class is supposed to be"): the class's bands (Playstyles.h, parsed at run time, never copied)
               measured on the natural bracket of the built-in world are the CARD's description, reported per band (informational). The gate is
               ONE aggregate, the class's persona (the mean band credit, Playstyles.h Persona): it may not fall under the start table's by more
               than max(SHAPE_SCREEN_DROP, 2 se of the difference). The oracle gate adds the shape verdict (Playstyles.h kShapeGate).
  potions      marth 11-13: "potion spam is not allowed. Potions other than hsm are emergency options". Health / stamina / magicka restores
               are normal tools; every other potion (a.drink_buff) is EMERGENCY ONLY. Checked: HEALTH drinks per minute under DRINK_MIN_CAP
               (8; drinkH/f over the fight length, split into emergency and not by the MEAN drinkAt%: at or under EMERGENCY_HP_PCT the drinks
               count 0, above it all count), and DRINK_SHARE_CAP of the action time over all potions (a.drink_*, which is what covers
               magicka / stamina drinks: no per-minute count of those exists); each only when it ends over the cap and rose, unless the start
               table already was over (then it may not rise). Non-restore potions may not rise at all (BUFF_SHARE_CAP is not checked on its
               own). Sim counters drinkM/f, drinkS/f and buffDrinkAt% would make the per-minute cap exact for every potion.
               BY BUFF TYPE (marth 11-30: "above 3 of one type unlocks that type"): when the simulator splits his drink_buff time by whether
               the type was UNLOCKED when he drank it (btype.*, --utility team with --consumables on and the rule on), the non-restore check
               is split by BUFF_STOCK: drinks of a LOCKED type (his stock of it at the reserve or under, or not useful to his class) as above
               (emergency only, may not rise); drinks of an UNLOCKED type may rise up to BUFF_STOCK high_cap (then as a restore: refused only
               when it rose and ends over the cap). Under --followup the split is required.
  fixed        marth's School Circle (floor 0.35, shape 1.5, mastery bump 0.15, order, home schools) is never a knob. Pure 0 / 1
               gates and Step vetoes are rules, never knobs. A knob never moves outside its valid range (no negative offset, floor
               or level; a boost never under 1; a Piece point at 0 stays a veto and no other point may reach 0).
"""
import argparse
import concurrent.futures as cf
import hashlib
import json
import math
import os
import re
import shlex
import statistics
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import store as storemod  # noqa: E402  (tools/iaus_sim/store.py: the result store, S1a item 2)
import gear_round  # noqa: E402  (stage gear, EQ-4, and sets_args: the one road of a shared-value string into a command)
import ship_config as shipcfg  # noqa: E402  (which game the driver plays: --ship, the configurations' switches)
import importlib.util as _ilu  # noqa: E402
_spec = _ilu.spec_from_file_location("mfo_live_table", os.path.join(os.path.dirname(os.path.abspath(__file__)), "live", "table.py"))
livetab = _ilu.module_from_spec(_spec)   # tools/iaus_sim/live/table.py: THE LIVE TABLE (CA-1), loaded by path so live/ never shadows a module name
_spec.loader.exec_module(livetab)

INF = float("inf")
# G2 (review of 7e883a9a): gap runs before the stages that describe the final table, because its (a) search can move the table
DEFAULT_STAGES = "prep,rejudge,classes,edge,follow,spells,worth,joint,gap,globals,consts,floor,rating,recalib,logistics,loot,posturecheck,summary"
# THE FOLLOW-UP ROUND (iaus-sim-v4.md 25; marth 11-29): U in marth's order (sim --utility team), any-class kits (--kits any, needs --consumables on), protector
# fights. Every stage whose numbers are U or read the kits reruns; logistics is the loot world's own objective (not U, its kits are the bags) and is left out;
# rating reruns for free. --followup sets these stages and adds the sim switches below to --sim-flags (a binary without them fails its first run, loudly).
FOLLOWUP_STAGES = "prep,rejudge,classes,edge,follow,spells,worth,joint,gap,globals,consts,floor,rating,recalib,loot,posturecheck,summary"
FOLLOWUP_FLAGS = ["--utility", "team", "--kits", "any", "--protector-fights", "on", "--consumables", "on"]
# MIXED STOCK (review N4 of bdad70d2; marth 11-30 "Mixed stock"): the follow-up round's kits draw 1 to about 20 potions PER TYPE (Setup.h KitDraws countLo /
# countHi, drawn per kind), so the per-type rule's unlocked range (more than WorthTable::buffTypeReserve of a type) is really played. `--set <name>=<v>` pairs,
# matched by name (followup_args): a contrary --set of the same name is refused.
FOLLOWUP_SETS = ["kit.countLo=1", "kit.countHi=20"]
# THE PARTY GATE (marth 11-29: "the team winning the fight or keeping the player alive is the most important"; marth 11-30 on review F2 of cd978c55: "Only
# when nothing better"): per gated cell, a value that raises the player's deaths per fight beyond noise (2 se, 2.5 se over many cells) AND beyond its floor is
# ALWAYS refused (no floor: marth 11-30 "Noise only, no floor"). A value that raises the other followers' downs beyond noise and floor is refused ONLY when nothing better came of it: the team's win rate did
# not rise beyond noise AND the player's deaths did not fall beyond noise. Read from the sim's PARTY lines (--utility team); a run without them (an older
# binary, --utility v1) has no party rows, and under --followup that is FATAL (never a silently-off gate). A rule, not a knob.
# G1 (review of c7da0250; marth 11-30 verbatim: "Noise only, no floor"): the player's deaths have NO floor, any rise beyond noise is refused. The ally-downs floor stays.
PARTY_GATE = {"allyDn/f": (3, 0.02), "pdead/f": (4, 0.0)}   # metric -> (index in the cached tuple, floor per fight; 0 = noise only)
PARTY_WIN = ("teamWin/f", 5)                                  # the team's win rate per fight: (name, index in the cached tuple); it excuses an ally rise, never refuses
FOR_CLASS_STAGES = "prep,classes,edge,follow,joint,gap,floor,posturecheck,summary"
# THE TRAIN WORLD (train-world plan S1, Docs/research/2026-12/train-world-plan.md; card 1dfcuabd3kc). --train-world <list> makes a SPECIALIZED round: every
# site that proposes or trains a value plays that list (TW()), on the list's own places and potion table. Default builtin = the generalized round, byte for
# byte. marth's decisions of 2026-12-07 are the rows of SPEC_RULE (a change of mind is a one-line edit; a value nothing implements yet is refused at start).
SPEC_RULE = {
    "card_gate": "train",      # D1 = D: the class card and the potion limits GATE on the train world (the list) ...
    "card_report": "builtin",  # ... and are measured on the built-in world too, REPORTED in summary.json, never a refusal
    "accept": "list",          # D2 = A: train, holdout, gates, confirm, Knight floor all on the list alone (B / C = fence worlds: slice S3, not built)
    "places": "list",          # D4 = A: the list's train places, its hash-held-out places for the check; its 10 disjoint places are kept for the compare (S2)
}
# The default stages of a specialized round: logistics (the stops lab, sim.cpp refuses it with --list) and loot (the episodes' fighters are the built-in
# world's until slice S4) are left out, and refused if named.
SPEC_STAGES = ",".join(x for x in DEFAULT_STAGES.split(",") if x not in ("logistics", "loot"))
# The RULE of a specialized round, written from marth's D1, D2 and D4 before any specialized result existed. Stored as summary.json rule_specialized ONLY
# when specialized: the docstring's RULE block (summary.json rule) is never edited, so a generalized summary.json stays byte-identical.
SPEC_RULE_TEXT = """SPECIALIZED RULE (train world L; fixed before any specialized result was read). Every line of RULE holds with "built-in world" read as L:
  train, holdout, gates, joint, edge, worth, globals, consts and recalib are fought in L, on L's train places and field books, priced with
  L's own potion table. cross-world is the fresh-seed confirm on L alone (4001.., d > 2 se, as shipped not worse and inside the band); the
  sentence "a value that is best on one list only is never accepted" does not apply: this table is for L only and ships only to L.
  card and potions are measured on L's natural bracket; the built-in reading is reported, never a refusal. The table ships on L only if the
  compare stage says so (its RULE is its docstring). The fixed J sizes (0.15 J, the 0.5 / 0.25 J band, the party floors) were sized on the
  built-in world and are PLACEHOLDERS on L until a round measures L's own J spread.
  places (v4): L's train places (the hash split) for every search and gate, L's hash-held-out places and held-out books for the held-out
  checks; L's disjoint held-out places (<L>/heldout) are read by no stage of this round."""
CONFIGS = shipcfg.CONFIGS   # ship_config.py: the one place that states a configuration's switches and the ship mode


def TR():
    """The configuration a value is trained in (ship_config.py ROLES: g3 in legacy, shipped under --ship game)."""
    return shipcfg.train()


def arms_text(get):
    """One line of a pooled result: the training arm with its error, then each gate. get(config) -> (d, se)."""
    return "%s %+.2f (se %.2f)" % ((TR(),) + tuple(get(TR())[:2])) + "".join(" %s %+.2f" % (g, get(g)[0]) for g in shipcfg.gates())


def floor_names():
    """What the Knight floor's two columns are called: the training arm, the other one."""
    return ("Default", "As shipped") if TR() == "g3" else tuple("`%s`" % x for x in shipcfg.pair())


BETA1_TREE = "melee,ranged,mage,knight,warrior,mercenary,archer,thief,evoker,conjurer,healer,warlock".split(",")
BASE = ["melee-off", "ranged-off", "mage-off"]
CELLS = BETA1_TREE + BASE
# --cells all (marth 11-19): the 23 parked T3 / T4 / T5 classes the sim's class table models (--print-classes: 35 + 3 tree-OFF base cells = 38, all
# present). Every one has a Playstyles.h card row (dragonborn's row has NO bands: its identity is not gated). They are tuned under the sim's
# --parked switch (the T3+ playstyles take effect only with it), which --cells all adds to every run. The default (15) is unchanged.
# SIM BATCH T2 ITEM C (marth 2026-12-15: "we will grey out any unfinished class and not run it in the sim until its ready"): --cells all keeps
# only the names of this list the binary's --print-choosable prints (Classes::Choosable, order kept, choosable_cells()); --unfinished keeps all 23
# and passes the sim's --unfinished. TO CHANGE which classes run: Classes::Choosable in native/classes/Classes.h, never this list.
NEW_CELLS = ("great-knight,champion,blademaster,ranger,master-thief,wizard,necromancer,priest,spellsword,sorcerer,templar,nightblade,witchhunter,scout,"
             "arch-mage,living-legend,nightingale,listener,ebony-warrior,grand-battlemage,jaqspur,saint,dragonborn").split(",")
CELLS15 = list(CELLS)
POOLED = {}   # {"beta1": "<comma list>"} under --cells all: the sim's `beta1` pool is the 15 cells only, so the pooled runs name the cells of --cells all explicitly
T1 = {"melee", "ranged", "mage"}                 # also the companions in every other class's fights (on the base arm's table, but under --ship legacy: moved_cells)
KNIGHTS = ["knight", "great-knight", "ebony-warrior"]
TIGHT = {"thief", "mercenary", "master-thief", "nightingale", "nightblade", "listener"}   # marth 11-19: the thief line T3+ classes are held as strict as Thief ("Strict of course.")
CACHE_DIR = os.path.join(os.environ.get("MFO_LIST_CACHE") or os.path.expanduser("~/.cache/mfo-list-balance"), "")   # MFO_LIST_CACHE: another folder of compiled lists (a look at new extracts, a test)
HERE = os.path.dirname(os.path.abspath(__file__))

FULL = dict(probe_seeds=6, train=64, hold=64, confirm=96, max_knobs=250, passes=2, min_probe=0.0, global_seeds=96, list_global_seeds=48,
            const_seeds=48, floor_seeds=36, rating_seeds=6, calib_seeds=24, calib_fights=400, list_calib_seeds=12, force=False,
            gap_seeds=12, gap_max_seeds=48, gap_nat=4, gap_scen=1, gap_families=3, gap_knobs=12, logi_seeds=12, logi_eps=8, loot_eps=6, loot_gate_seeds=16, card_seeds=3, card_fights=48,
            follow_seeds=6, follow_knobs=12, follow_min_gap=0.5, spell_seeds=4, spell_rounds=4)
SMOKE = dict(probe_seeds=2, train=4, hold=4, confirm=4, max_knobs=4, passes=1, min_probe=0.0, global_seeds=4, list_global_seeds=2,
             const_seeds=2, floor_seeds=2, rating_seeds=1, calib_seeds=2, calib_fights=40, list_calib_seeds=1, force=True,
             gap_seeds=1, gap_max_seeds=2, gap_nat=1, gap_scen=1, gap_families=1, gap_knobs=1, logi_seeds=1, logi_eps=1, loot_eps=1, loot_gate_seeds=2, card_seeds=1, card_fights=8,
             follow_seeds=1, follow_knobs=1, follow_min_gap=0.0, spell_seeds=1, spell_rounds=1)

A = None            # parsed arguments
CFG = None          # FULL or SMOKE
POOL = None
EMIT = None        # the dashboard renders (Emitter, made in main; S1a item 1)
STORE = storemod.Store(":memory:")   # THE RESULT STORE (store.py; S1a item 2): main() opens the machine's file (--store). Nothing else holds results in RAM


class RowView:
    """CACHE[(key, seed)] -> (J, switches, minutes[, party...]): a view of the store's rows (no copy in RAM)."""

    def __contains__(self, ks):
        return ks[1] in STORE.rows(ks[0], [ks[1]])

    def __getitem__(self, ks):
        return STORE.rows(ks[0], [ks[1]])[ks[1]]

    def __setitem__(self, ks, v):
        STORE.put_rows(ks[0], {ks[1]: v})

    def pop(self, ks, *dflt):
        r = STORE.rows(ks[0], [ks[1]])
        if ks[1] not in r:
            if dflt:
                return dflt[0]
            raise KeyError(ks)
        STORE.del_row(ks[0], ks[1])
        return r[ks[1]]

    def __len__(self):
        return STORE.counts()["rows"]


class TextView:
    """TEXT[key] -> stdout of a cached text run: a view of the store's texts."""

    def __contains__(self, key):
        return STORE.text(key) is not None

    def __getitem__(self, key):
        t = STORE.text(key)
        if t is None:
            raise KeyError(key)
        return t

    def get(self, key, dflt=None):
        t = STORE.text(key)
        return dflt if t is None else t

    def __setitem__(self, key, t):
        STORE.put_text(key, t)

    def keys(self):
        return STORE.text_keys()

    def __iter__(self):
        return iter(self.keys())

    def __len__(self):
        return STORE.counts()["texts"]

    def clear(self):
        for k in self.keys():
            STORE.del_text(k)

    def update(self, d):
        for k, t in d.items():
            STORE.put_text(k, t)


CACHE = RowView()
STAGE = ["-"]       # the stage running now (cache_stats)
TEXT = TextView()
LOCK = threading.Lock()
SUMMARY = {"rule": __doc__[__doc__.index("RULE ("):].strip(), "open_decisions": [], "auto_decisions": [], "stages": {}}
WORTH_FINAL = {}    # list -> the potion-worth table it is priced with instead of <out>/potworth-<list>.txt (the specialized recalib swaps it in, then out)
# THE LIVE TABLE (CA-1, live/table.py; marth 12-15: the RECORD of what ships and the base a round's delta is applied onto, NEVER a gate).
# --live: the round's own copy (<out>/live-base.json, read once). Its COMBAT values are in the simulator wrapper, so every base arm ([] and
# no --set) IS the live table, played in this round with this round's binary, flags and seeds; its LOOT-SIDE values go on the loot command
# sites only (live_loot_args). None without --live: not one byte of a command, key or summary changes.
LIVE = None
LIVE_LOOT = None


def TW():
    """The TRAIN WORLD (--train-world, train-world plan S1): where every value is proposed, trained and gated. builtin = the generalized round."""
    return getattr(A, "train_world", None) or "builtin"


def worth_path(world):
    """THE ONE READER of a world's potion-worth table (ident, check_world and world_args call it). builtin: --builtin-worth (None = PotionWorth.h
    compiled in). A list: the table the specialized recalib swapped in (WORTH_FINAL), else the one prep measured, <out>/potworth-<list>.txt."""
    if world == "builtin":
        return A.builtin_worth
    return WORTH_FINAL.get(world) or os.path.join(A.out, "potworth-%s.txt" % world)


# ── plumbing ─────────────────────────────────────────────────────────────────────────────────────────────────────────────────
def log(msg):
    line = "%s  %s" % (time.strftime("%m-%d %H:%M:%S"), msg)
    print(line, flush=True)
    with open(os.path.join(A.out, "progress.log"), "a") as f:
        f.write(line + "\n")


_HASH = {}


def sha(path):
    """sha256 of a file (first 16 hex), re-read only when its size or mtime changed. A missing file is an error, never an empty hash."""
    st = os.stat(path)
    k = (path, st.st_size, st.st_mtime_ns)
    if k not in _HASH:
        h = hashlib.sha256()
        with open(path, "rb") as f:
            for blk in iter(lambda: f.read(1 << 20), b""):
                h.update(blk)
        _HASH[k] = h.hexdigest()[:16]
    return _HASH[k]


def ident(world, binary=None, loot=False, cfg=None):
    """EVERYTHING a result of this world depends on besides its arguments: the simulator binary (PotionWorth.h and every curve are
    compiled into it), the world's .sim.json, .combatmods.json, .gear.json and (under the foe rules that read it) .attacks.json, and its potion-worth table. Part of every cache key, so a result
    measured on another binary, another list extract or another potion table is never replayed as this one's. loot: a run of the loot
    world (`epi:` / `lootrep:`): with --loot-places it also depends on <set>.loot.json and, in every --world, on the library of places."""
    # The ship mode, the hash of the game's switches and the configuration's expanded switches (sim-matches-game-plan.md 3.7, trap T2): a key holds only the
    # configuration's NAME. No key from before the ship table has them, so none of its rows is served. Loot episodes hold fights too; logistics rows carry them for one rule.
    out = ["bin:" + sha(binary or A.bin), shipcfg.identity(), shipcfg.config_ident(cfg or TR())]
    places = (getattr(A, "loot_places", "") or "") if loot else ""
    if getattr(A, "world", "") == "v4" or places:   # the library of places is test input like a list: another library is another world
        out.append("env:" + env_ident())
    if world == "builtin":
        if A.builtin_worth:
            check_world(world)   # --followup: the round's own built-in table must exist (prep measures it) before anything is keyed on it
            out.append("worth:" + sha(A.builtin_worth))
    elif world is not None:
        check_world(world)
        out += ["sim:" + sha(CACHE_DIR + world + ".sim.json"), "mods:" + sha(CACHE_DIR + world + ".combatmods.json"), "worth:" + sha(worth_path(world))]
        out += gear_ident(world) + attacks_ident(world, cfg)
    if places:
        out.append("loot:" + sha(loot_table(places)))
    if posture_args():
        out.append("posture:" + sha(posture_args()[1]))
    if foe_mix_on():   # MFO-B1243: the shares and values the foes are drawn from. bin: covers them, but a row may be served across bin: (Reuser), and never across this
        out.append("foeways:" + foe_ways()["hash"])
    if mates_base():
        out.append("base:" + base_ident(binary or A.bin))
    return "|".join(out)


BASE_ENDS = "--base-ends"   # sim.cpp: what stands before it (--set, --curve, --rows) is the BASE ARM's table, played by every follower but the subject and by the player (Data.h g_matesBase, iaus-sim-v4.md 39.3)


def mates_base():
    """Does this run tell the base arm's table apart? Every ship mode but legacy, whose commands and keys stay byte for byte what they were."""
    return shipcfg.STATE["mode"] != "legacy"


def moved_cells(cls):
    """THE ONE ANSWER to "which cells can a class value move?": his own. In the lab's mode, where the mates play the run's table, a T1 row (melee, ranged, mage) moves every cell he is a companion of."""
    return cells() if cls == "beta1" or cls in T1 and not mates_base() else [cls]


def base_ident(binary):
    """The sha of the BASE ARM's table as the wrapper `binary` hands it to the simulator: read off the command itself, so the key and what is played cannot part. bin: covers it too, but a row may be
    served across bin: (Reuser), and never across base:, which swap_bin leaves alone. A binary with no wrapper, or a wrapper with no value before the marker, plays the compiled table."""
    st = os.stat(binary)
    k = ("base", binary, st.st_size, st.st_mtime_ns)
    if k not in _HASH:
        _HASH[k] = base_of(binary)
    return _HASH[k]


def base_of(binary):
    """base_ident without its memory."""
    with open(binary, "rb") as f:
        if f.read(2) != b"#!":
            return "compiled"
    line = [shlex.split(x) for x in open(binary, encoding="utf-8").read().splitlines() if x.startswith("exec ")][-1:]
    args = line[0] if line else []
    args = args[:len(args) - args[::-1].index(BASE_ENDS)] if BASE_ENDS in args else []
    table = [[a, args[i + 1]] for i, a in enumerate(args) if a in ("--set", "--curve", "--rows")]
    return hashlib.sha256(json.dumps(table).encode()).hexdigest()[:16] if table else "compiled"


def loot_table(places):
    """The compiled loot table of an extracted set. A missing file stops the run, it is never an empty hash."""
    p = CACHE_DIR + places + ".loot.json"
    if not os.path.exists(p):
        raise SystemExit("missing %s (tools/list_balance/extract_loot.py): --loot-places %s is never run without its loot table" % (p, places))
    return p


_SPAWNS = {}


def stale_spawns(path):
    """Bundle A: a compiled list with Summon effects (archetype 18) and no actor for any of them. Read as text (the file is 12 MB), once per file version."""
    k = (path, os.stat(path).st_mtime_ns)
    if k not in _SPAWNS:
        t = open(path, encoding="utf-8").read()
        _SPAWNS[k] = bool(re.search(r'"archetype":\s*18\b', t)) and not re.search(r'"summon":\s*\[\s*\d', t)
    return _SPAWNS[k]


_PLACED = {}


def stale_placed(path):
    """Placed spells L1: a compiled list whose spell rows do not carry what native's placement rule reads. Once per file version."""
    k = (path, os.stat(path).st_mtime_ns)
    if k not in _PLACED:
        t = open(path, encoding="utf-8").read()
        _PLACED[k] = '"archetype":' in t and '"placedSchema":2' not in t
    return _PLACED[k]


def stale_mods(path):
    """A combat mods file the simulator refuses under posture=all (Load.h LoadCombatMods)."""
    return json.load(open(path)).get("modsSchema", 0) < 2


def gear_file(world):
    """<list>.gear.json, which the simulator reads beside the .sim.json (Dress.h LoadGear). None under --ship legacy: nobody is dressed."""
    return None if shipcfg.STATE["mode"] == "legacy" else CACHE_DIR + world + ".gear.json"


def attacks_file(world):
    """<list>.attacks.json, which the simulator reads beside the .sim.json while a foe rule that strikes by it is on (Load.h AttackBook)."""
    return CACHE_DIR + world + ".attacks.json"


def attacks_ident(world, cfg=None):
    """Its key: a result measured on another attack file is another result. [] while no such rule plays, so no key of today moves."""
    if not shipcfg.reads_attacks(cfg):
        return []
    need_attacks(world, cfg)
    return ["attacks:" + sha(attacks_file(world))]


def need_attacks(world, cfg=None):
    need = shipcfg.attacks_schema(cfg)
    if stale_attacks(attacks_file(world), need):
        raise SystemExit("%s is missing or older than attacksSchema %d: which blows a foe of %s has, how long they take and how far they carry him, is not known. Run tools/list_balance/extract_attacks.py for this list" % (attacks_file(world), need, world))


_ATTACKS = {}


def stale_attacks(path, need=3):
    if not os.path.exists(path):
        return True
    k = (path, os.stat(path).st_mtime_ns)
    if k not in _ATTACKS:
        _ATTACKS[k] = json.load(open(path)).get("attacksSchema", 0)
    return _ATTACKS[k] < need


def gear_ident(world):
    return ["gear:" + sha(gear_file(world))] if gear_file(world) else []


_GEAR = {}


def stale_gear(path):
    """A gear file the simulator refuses under gear=on (Dress.h LoadGear), or none at all. Once per file version."""
    if not os.path.exists(path):
        return True
    k = (path, os.stat(path).st_mtime_ns)
    if k not in _GEAR:
        _GEAR[k] = json.load(open(path)).get("schema", 0) < 2
    return _GEAR[k]


def check_world(world, need_worth=True):
    """Review F8: EVERY stage that reads a list checks its companion files here (world_args and ident call it), not only stage_prep.
    The simulator reads <list>.combatmods.json BESIDE the .sim.json and takes "absent" for "no such mod", so a missing file would
    silently drop the list's combat mods; a missing potion-worth table would be refused by the simulator only later."""
    if world == "builtin":
        if need_worth and getattr(A, "followup", False) and not os.path.exists(A.builtin_worth):   # review F1 of cd978c55: never PotionWorth.h's v1 units under the round's U
            raise SystemExit("missing %s: --followup measures the built-in world's potion worth under the round's flags in the prep stage; run prep on this --out first" % A.builtin_worth)
        if need_worth and getattr(A, "followup", False) and not worth_stamp_names_bin(A.builtin_worth):   # G2 (review of c7da0250): measured by THIS binary + flags
            raise SystemExit("%s was measured by another binary or other round flags (its .inputs stamp does not name bin:%s, the round's wrapper): run the prep stage on this --out again "
                             "(it re-measures it), never price the round with a stale table" % (A.builtin_worth, sha(A.bin)))
        return
    for f in (CACHE_DIR + world + ".sim.json", CACHE_DIR + world + ".combatmods.json"):
        if not os.path.exists(f):
            raise SystemExit("missing %s (tools/list_balance/compile_world.py / extract_combat_mods.py): a list is never run without its companion files" % f)
    if shipcfg.STATE["mode"] != "legacy" and stale_mods(CACHE_DIR + world + ".combatmods.json"):
        raise SystemExit("%s was written before the posture slice (modsSchema 2): it does not say how long the list bars a new stagger. Run extract_combat_mods.py for %s again" % (CACHE_DIR + world + ".combatmods.json", world))
    gear = gear_file(world)
    if gear and stale_gear(gear):
        raise SystemExit("%s is missing or older than schema 2: what the fighters of %s wear is not known. Run compile_world.py for this list again" % (gear, world))
    if shipcfg.reads_attacks():
        need_attacks(world)
    if stale_spawns(CACHE_DIR + world + ".sim.json"):
        raise SystemExit("%s was compiled before sim bundle A: no Summon effect names its actor, every summon would silently be the generic creature. Run extract.py, extract_world.py and compile_world.py again" % (CACHE_DIR + world + ".sim.json"))
    if stale_placed(CACHE_DIR + world + ".sim.json"):
        raise SystemExit("%s was compiled before placed-spells L1 (no placedSchema): the lab's books would not be the game's. Run extract.py, extract_world.py and compile_world.py again" % (CACHE_DIR + world + ".sim.json"))
    if need_worth and not os.path.exists(worth_path(world)):
        raise SystemExit("missing %s: run the prep stage on this --out first (it measures each list's potion worth)" % worth_path(world))


def worth_stamp_names_bin(tab):
    """G2: the potion-worth table's stamp (measure_worth writes <tab>.inputs, a JSON list whose first item is "bin:" + sha(A.bin)) names THIS run's
    binary (A.bin = the wrapper: the simulator's sha256 and the round's flags). False when the stamp is missing, unreadable or names another."""
    try:
        st = json.loads(open(tab + ".inputs").read())
    except (OSError, ValueError):
        return False
    return isinstance(st, list) and bool(st) and st[0] == "bin:" + sha(A.bin)


def world_args(world):
    check_world(world)
    if world == "builtin":
        return (["--potion-worth", A.builtin_worth] if A.builtin_worth else []) + posture_args()
    return ["--list", CACHE_DIR + world + ".sim.json", "--potion-worth", worth_path(world)] + posture_args()


def posture_args():
    """The race and weapon tables a world without a posture meter of its own is given (Load.h ApplyPosture; a world that has one ignores them): LoreRim's file when it is there, else
    the simulator says `no race or weapon table` in its mode line. Nothing under --ship legacy."""
    f = CACHE_DIR + "LoreRim.combatmods.json"
    return ["--posture-default", f] if shipcfg.STATE["mode"] != "legacy" and os.path.exists(f) else []


# HOW THE FOES BEHAVE (FoeMix.h; iaus-sim-v4.md 43, MFO-B1240). Under the switch foeMix every fight draws it. A FORCED RUN is a configuration's name + FOE_ARM + a behaviour: every foe of it behaves so.
FOE_ARM = "@"
FOE_WAYS = {}   # binary -> foe_ways()


def foe_mix_on(rec=None):
    """Does the game draw how the foes behave? rec: a summary's record of the game (config.ship), default the one this process plays."""
    return ((shipcfg.STATE if rec is None else rec).get("values") or {}).get("foeMix") == "on"


def foe_ways():
    """THE ONE READER OF THE SIMULATOR'S TABLE of behaviours (FoeMix.h kFoeWays, --print-foe-ways): {"hash", "played": ["engine", every other behaviour that is drawn], "heldout": [...],
    "heldrows": [[axis, name, value] of each held-out one]}.
    An axis nobody names plays the engine's, so the first rows of the axes are one run, `engine`. A binary that cannot answer stops the round."""
    if A.bin not in FOE_WAYS:
        r = subprocess.run([A.bin, "--print-foe-ways"], capture_output=True, text=True)
        rows = [ln.split() for ln in r.stdout.splitlines()]
        h = [x[1] for x in rows if len(x) == 2 and x[0] == "FOEWAYS"]
        ways = [x[1:] for x in rows if len(x) == 6 and x[0] == "FOEWAY"]
        kind = lambda k: [w[1] for w in ways if w[4] == k]
        if r.returncode != 0 or len(h) != 1 or len(ways) != len(rows) - 1 or not kind("engine") or len(kind("engine") + kind("varied") + kind("heldout")) != len(ways):
            raise SystemExit("foeMix is on and `%s --print-foe-ways` does not say how the foes can behave (rc %d): %s" % (A.bin, r.returncode, (r.stderr or r.stdout).strip()[-300:]))
        FOE_WAYS[A.bin] = {"hash": h[0], "played": ["engine"] + kind("varied"), "heldout": kind("heldout"), "heldrows": [[w[0], w[1], w[3]] for w in ways if w[4] == "heldout"]}
    return FOE_WAYS[A.bin]


def foe_arm(cfg, way):
    return cfg + FOE_ARM + way


def arm_flags(cfg):
    """The switches of a configuration, or of a forced run of it."""
    cfg, _, way = cfg.partition(FOE_ARM)
    return CONFIGS[cfg] + (["--foe-way", way] if way else [])


def pooled(classes):
    """The classes argument the simulator is given: the driver's pool name `beta1` is the cells of --cells all under it (27 today, 38 with --unfinished; the sim's own beta1 is 15)."""
    return POOLED.get(classes, classes)


def key_of(world, classes, cfg, curves, sets, binary):
    classes = pooled(classes)
    cfg, _, way = cfg.partition(FOE_ARM)
    cfg = shipcfg.same_as(cfg)   # two names with the same switches are one run and one row (ship_config.py)
    extra = ["uses:" + sha(uses_path())] if classes.startswith("logi:") else []   # a loot run also depends on the combat world's use counts
    if classes.startswith("epi:"):
        extra = ["loot-places:" + (getattr(A, "loot_places", "") or "fixtures"), "eps:%d" % CFG["loot_eps"]]   # sim v4 batch L: an episode run depends on where it is played
    if classes.startswith(("epi:", "logi:")) and LIVE_LOOT:   # CA-1: the live loot-side values (not in the wrapper, so not in ident)
        extra.append("liveloot:" + hashlib.sha256(LIVE_LOOT.encode()).hexdigest()[:16])
    # a forced run (foe_arm) is keyed on its behaviour, as a list: store.py tags no such row, so another binary's is never served for it (its witness would be a battery per behaviour, world and cell)
    return json.dumps([world, classes, [cfg, "--foe-way", way] if way else cfg, sorted(curves), sets or "", ident(world, binary, loot=classes.startswith("epi:"), cfg=cfg)] + extra, separators=(",", ":"))


V4_TRAIN = ["--env-set", "all", "--env-hold", "train", "--books", "field"]   # the tune's world since sim v4 batch C: the library's train places, field-size books
HOLD_FLAGS = ["--env-hold", "heldout", "--books", "heldout"]                 # the check: places and spell records no search saw (the simulator takes the LAST of a repeated switch)
# THE ORACLE RACE'S COST CUTS (Oracle.h, the block above g_oraclePrune; iaus-sim-v4.md 15.7): dominance on the foe's own resists, pairwise
# indifference 0.10 U with twins retired, a first look at 4 streams. The ceiling, the rollouts, the decision points and the candidates are
# the full oracle's. `--oracle-cuts ""` runs the race without them (about 3 to 4 times the oracle stages' cost on a caster cell).
ORACLE_CUTS = "--oracle-prune target --oracle-pair 0.10 --oracle-nmin 4"
# S5-F (s5-plan.md 7.2 cut 4, iaus-sim-v4.md 30): on the movement road the ORDER race takes its own pair width, and only 0 (twins only, with
# --oracle-nmin 4) passes cut 4's replay table (0.3 = 90.1 percent the same pick). ONE reader, oracle_cut_args: every oracle run that plays
# the road gets these on top of the cuts. The road is played either by a strict `--position-road` or by a mode the simulator puts on the
# strict road ITSELF, with no `--position-road` on the line (sim.cpp's dispatch; ModeSet.h RunModeTest and ModeAccept.h RunModeAccept set
# g_road = Road::Strict): `--mode-test --mode-oracle` and `--mode-accept` without `--mode-iaus-only` (review r2 R1). A road-off command
# is unchanged (its cache key too). TO ADD a mode that plays the oracle on the road: a row in ORACLE_ROAD_MODES.
ORACLE_ORDER_CUTS = "--oracle-order-pair 0"
# sim.cpp main's dispatch, in its order: the first switch present decides what runs. (switch, does its oracle play the strict road?:
# a function of the command). A command with none of them plays its fights on its own `--position-road` (the simulator's default: off).
ORACLE_ROAD_MODES = (
    ("--mode-unit", lambda cmd: False),       # returns at parse time
    ("--env-list", lambda cmd: False),
    ("--env-test", lambda cmd: False),
    ("--spot-test", lambda cmd: False),       # each spot case sets its own road; no oracle
    ("--mode-cover", lambda cmd: False),
    ("--mode-test", lambda cmd: "--mode-oracle" in cmd),
    ("--mode-gen", lambda cmd: False),
    ("--mode-calib", lambda cmd: False),      # IAUS only (ModeGen.h RunModeCalib)
    ("--mode-accept", lambda cmd: "--mode-iaus-only" not in cmd),
)


def oracle_plays_road(cmd):
    """Does the oracle of this command play the strict road? The mode the simulator will run decides (ORACLE_ROAD_MODES, in sim.cpp's
    dispatch order; --mode-gen/--mode-calib/--mode-accept: the last of them wins, as the simulator's modeRun does); else the LAST
    `--position-road` not `off`."""
    gen_modes = ("--mode-gen", "--mode-calib", "--mode-accept")
    last_gen = next((x for x in reversed(cmd) if x in gen_modes), None)
    for sw, plays in ORACLE_ROAD_MODES:
        if sw in cmd and (sw not in gen_modes or sw == last_gen):
            return plays(cmd)
    road = [cmd[i + 1] for i in range(len(cmd) - 1) if cmd[i] == "--position-road"]
    return bool(road) and road[-1] != "off"


def oracle_cut_args(cmd, cuts=None):
    """THE cost-cut switches of one oracle run (ORACLE_CUTS, or --oracle-cuts) given the command built so far: when its oracle plays the
    strict road (oracle_plays_road: a road-on mode, or the LAST `--position-road` not `off`) the order race's ORACLE_ORDER_CUTS ride along,
    unless the cuts already name an order pair. Empty cuts (`--oracle-cuts ""`) = the race without any cut, the order race's included.
    cmd must hold the mode switches (a mode switch added after this call is not seen)."""
    cuts = (getattr(A, "oracle_cuts", ORACLE_CUTS) if cuts is None else cuts).split()
    if cuts and oracle_plays_road(cmd) and "--oracle-order-pair" not in cuts:
        cuts += ORACLE_ORDER_CUTS.split()
    return cuts


_ENV_IDENT = {}


def env_ident():
    """The library of places as test input: index.json AND every .mfoenv under it (choice review: the index alone does not see a place file
    rewritten in place). Read once per run (125 files, 21 MB today)."""
    root = os.path.dirname(env_index())
    if root not in _ENV_IDENT:
        h = hashlib.sha256(sha(env_index()).encode())
        for d, _, files in sorted(os.walk(root)):
            for f in sorted(files):
                if f.endswith(".mfoenv"):
                    h.update(("%s:%s\n" % (os.path.relpath(os.path.join(d, f), root), sha(os.path.join(d, f)))).encode())
        _ENV_IDENT[root] = h.hexdigest()[:16]
    return _ENV_IDENT[root]


def env_index():
    return os.path.join(os.environ.get("MFO_ENV_CACHE") or os.path.expanduser("~/.cache/mfo-env"), "index.json")


def world_flags(world, sim_flags, env_set="all"):
    """The simulator switches of every run: `--ship <mode>` (ship_config.py, always said), `--world <v2|v3|v4>`, then (v4) the library's TRAIN places and field-size books, then
    --sim-flags (so `--sim-flags "--books lab"` or "--env-hold all" still wins). --sim-flags may not name the world itself.
    env_set: the set of places (v4). "all" = V4_TRAIN (the generalized round); a specialized round (D4 = A) plays its list's own set."""
    flags = (sim_flags or "").split()
    if "--world" in flags:
        raise SystemExit("--sim-flags may not carry --world: use the driver's own --world v2|v3|v4")
    if "--ship" in flags or "--ship-set" in flags:
        raise SystemExit("--sim-flags may not carry --ship or --ship-set: use the driver's own, they are part of the round's identity")
    if "--foe-way" in flags:   # MFO-B1244: every fight of the round against one behaviour, the held-out one too, and nothing in its numbers would say so
        raise SystemExit("--sim-flags may not carry --foe-way: a round draws how its foes behave (foeMix), only its last check forces one; refused before any work")
    return shipcfg.ship_args() + ["--world", world] + ((["--env-set", env_set] + V4_TRAIN[2:]) if world == "v4" else []) + flags


def hold_bin(binary=None):
    """The same simulator on the HELD-OUT places and books (v4), else the same binary: a held-out check on v2 / v3 has only the held-out books."""
    return getattr(A, "bin_hold", None) or binary or A.bin


def uses_path():
    return os.path.join(A.out, "uses.txt")


def loot_world_args(heldout=False):
    """Where the loot world's episodes are played (sim v4 batch L): the hand-made loot fixtures (default), or with --loot-places <set> the
    extracted places of that set with the set's own loot tables (tools/list_balance/extract_loot.py). heldout: the set's held-out places."""
    s = getattr(A, "loot_places", "") or ""
    if not s:
        return []
    return ["--env-set", s + ("/heldout" if heldout else ""), "--loot-list", loot_table(s)]


def live_loot_args():
    """CA-1: the live table's loot-side values as their own --set, put BEFORE a command's own --set (the simulator concatenates --set in order and
    the last value of a knob stands, so a candidate given later overrides it). They are no part of the base arm's table (BASE_ENDS): no fight reads a loot-side knob, and the loot world has
    one table for everybody. [] without --live or with no loot-side row."""
    return ["--set", LIVE_LOOT] if LIVE_LOOT else []


def sim_cmd(world, classes, cfg, curves, sets, binary):
    if classes.startswith("epi:"):   # sim v4 batch L: the loot world (Loot.h): the mean episode value per seed (fights + potion worth + GoldJ x gold), mean over the classes
        cmd = [binary or A.bin, "--no-json", "--threads", "1", "--loot-report", str(CFG["loot_eps"]), "--loot-score", "--classes", classes[4:]] + loot_world_args()
        return cmd + live_loot_args() + gear_round.sets_args(sets)
    if classes.startswith("logi:"):   # tune 2.11.1: the logistics world's IAUS arm, J_log per seed (Logistics.h Run, --logi-score), mean over the classes
        cmd = [binary or A.bin, "--no-json", "--logistics", str(CFG["logi_eps"]), "--logi-policy", "iaus", "--logi-score", "--logi-consumables",
               "--logi-uses", uses_path(), "--classes", classes[5:]]
        return cmd + live_loot_args() + gear_round.sets_args(sets)
    cmd = [binary or A.bin, "--no-json", "--threads", "1", "--print-switch", "--classes", pooled(classes), "--fights", "48"] + world_args(world) + arm_flags(cfg)
    for c in curves:
        cmd += ["--curve", c]
    if sets:
        cmd += gear_round.sets_args(sets)
    return cmd


import queue

WORKERS = {}        # binary -> queue of idle `sim --serve` workers (tune 2.11.1)
WORKER_LOCK = threading.Lock()


def run_worker(cmd):
    """One job on a persistent `sim --serve` worker of cmd[0] (sim.cpp main: the lists are parsed once per worker, each job is a fork of
    it that runs exactly the normal command, stderr joined to stdout). Returns (exit code, output)."""
    with WORKER_LOCK:
        q = WORKERS.setdefault(cmd[0], queue.Queue())
    try:
        w = q.get_nowait()
    except queue.Empty:
        lists = [CACHE_DIR + x + ".sim.json" for x in A.worlds if x != "builtin"]
        w = subprocess.Popen([cmd[0], "--serve"] + lists, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
    if any("\t" in a or "\n" in a for a in cmd[1:]):
        raise RuntimeError("a job argument holds a TAB or a newline: %s" % cmd)
    w.stdin.write("\t".join(cmd[1:]) + "\n")
    w.stdin.flush()
    out = []
    while True:
        line = w.stdout.readline()
        if not line:
            raise RuntimeError("the simulator worker died: %s\n%s" % (" ".join(cmd), "".join(out)[-600:]))
        if line.startswith("@@END "):
            rc = int(line.split()[1])
            break
        out.append(line)
    q.put(w)
    return rc, "".join(out)


# A worker's job joins the simulator's stderr to its stdout (sim.cpp main, --serve). A direct run's text is stdout only, so a text run on a
# worker drops the lines the simulator writes to stderr in a normal run, and its text is the direct run's byte for byte (S1a item 6;
# proven on every text kind, s1a-driver log). One table: a new stderr line of a normal run is a row here, else it would be stored.
STDERR_LINES = (re.compile(r"^ENV SKIPPED \d+ anomalous place\(s\):.*\n", re.M),
                re.compile(r"^SHIP mode=\w+ hash=.*\n", re.M))   # Ship.h Line(): every run says which game it played


def worker_stdout(out):
    for rx in STDERR_LINES:
        out = rx.sub("", out)
    return out


def run_chunk(k, cmd, seeds):
    full = cmd + ["--seeds", ",".join(str(s) for s in seeds)]
    if A.no_worker:
        r = subprocess.run(full, capture_output=True, text=True)
        rc, out, err = r.returncode, r.stdout, r.stderr
    else:
        rc, out = run_worker(full)
        err = ""
    if rc != 0:
        raise RuntimeError("the simulator failed (exit %d): %s\n%s\n%s" % (rc, " ".join(cmd), out[-400:], err[-400:]))
    js = {int(m.group(1)): float(m.group(2)) for m in re.finditer(r"^SEED (\d+)  J=([-0-9.]+)", out, re.M)}
    sw = {int(m.group(1)): (float(m.group(2)), float(m.group(3))) for m in re.finditer(r"^SWITCH (\d+) (\d+) ([0-9.]+)", out, re.M)}
    pa = {int(m.group(1)): (float(m.group(2)), float(m.group(3)), float(m.group(4))) for m in re.finditer(r"^PARTY (\d+) ([0-9.]+) ([0-9.]+) ([0-9.]+) \d+", out, re.M)}   # --utility team: allyDn/f, pdead/f, teamWin/f
    gx = {int(m.group(1)): tuple(float(x) for x in m.group(2).split()) for m in re.finditer(r"^GEARX (\d+) \d+ (.*)$", out, re.M)}   # --gear-facts (gear_round.py): behind the six numbers
    if gx and set(gx) != set(pa):
        raise RuntimeError("the gear facts need the PARTY line of every seed (--utility team): %s" % " ".join(cmd))
    if set(js) != set(seeds) or set(sw) != set(seeds):
        raise RuntimeError("sim gave seeds %s for %s: %s\n%s" % (sorted(js), seeds, " ".join(cmd), out[-600:]))
    STORE.put_rows(k, {s: (js[s], sw.get(s, (0.0, 0.0))[0], sw.get(s, (0.0, 0.0))[1]) + (pa[s] if s in pa else ()) + gx.get(s, ()) for s in seeds}, storemod.tag_of_key(k))   # one transaction per finished job


def jmany(reqs):
    """reqs: list of (world, classes, cfg, curves, sets, binary, seeds). Runs what the cache lacks, all at once; returns per-request
    lists of (J, switches, minutes), in seed order."""
    futs, served = [], []
    asked = {}   # key -> {seed this batch looked for: (source, value) served from another binary, or None}. A key asked twice (two configurations, one command) runs once
    for world, classes, cfg, curves, sets, binary, seeds in reqs:
        k = key_of(world, classes, cfg, curves, sets, binary)
        done = asked.setdefault(k, {})
        have = STORE.rows(k, seeds)
        miss = [s for s in seeds if s not in have and s not in done]
        reused, checks = (REUSER.rows(k, miss, binary or A.bin) if miss and REUSER else ({}, []))   # S1a item 3: another binary's rows of the same behaviour
        if reused and getattr(REUSE_SEEN, "srcs", None) is not None:
            REUSE_SEEN.srcs.update(y for y, _ in reused.values())   # review-s1a F3: the liveness carry records what fed it
        run = [s for s in miss if s not in reused] + checks                                      # ... and the ones re-run to check them
        with LOCK:   # marth 11-13 "productive sims as fuel": how much of each stage was served from the cache (earlier runs of this --out)
            cs = SUMMARY.setdefault("cache_stats", {}).setdefault(STAGE[0], {"seed_runs": 0, "from_cache": 0})
            cs["seed_runs"] += len(seeds)
            cs["from_cache"] += len(seeds) - len(miss)
            if reused:
                cs["reused"] = cs.get("reused", 0) + len(reused) - len(checks)
                cs["reuse_checked"] = cs.get("reuse_checked", 0) + len(checks)
        cmd = sim_cmd(world, classes, cfg, curves, sets, binary)
        if run and getattr(A, "store_only", False):
            raise RuntimeError("--store-only: %d seed(s) of %s are not in the store" % (len(run), k[:300]))
        for i in range(0, len(run), 8):
            futs.append(POOL.submit(run_chunk, k, cmd, sorted(run[i:i + 8])))
        done.update({s: reused.get(s) for s in miss})
        served.append((k, seeds, done, checks, reused))
    for f in futs:
        f.result()
    out = []
    for k, seeds, done, checks, reused in served:
        got = STORE.rows(k, seeds)
        if checks:
            REUSER.confirm(k, {s: (reused[s][0], reused[s][1], got[s]) for s in checks})   # exact equality, or the pair is poisoned and the run STOPS
        out.append([got[s] if s in got else done[s][1] for s in seeds])
    return out


def req(world, classes, cfg, curves, seeds, sets=None, binary=None):
    return (world, classes, cfg, tuple(curves), sets, binary, list(seeds))


def row_of(rq, i):
    """(the store's key, the seed) of row i of a request's answer: what a message about a damaged row names."""
    return key_of(*rq[:6]), rq[6][i]


def text_run(key, cmd, world=None, check=None):
    """A cached text run. The key carries the identity of the binary and the world (ident). A run that fails is NEVER cached and
    never read as an empty result: it stops the driver with the command and the simulator's own message."""
    key = storemod.norm_text_key(key) + "#" + ident(world, cmd[0], loot=key.startswith("lootrep:"))   # cmd[0] is always the simulator binary that runs; the paths of the key are made path-free (their files' sha256 are in ident)
    got = STORE.text(key)
    if got is not None:
        return got
    alias = REUSER.text(key, cmd[0]) if REUSER else None   # S1a item 3: the same run on another binary of the same behaviour: (src, text, check it?)
    if alias and not alias[2]:
        STAGE_STAT("text_reused")
        return alias[1]
    if getattr(A, "store_only", False):
        raise RuntimeError("--store-only: the text run %s is not in the store" % key[:300])
    if getattr(A, "no_worker", True):
        r = subprocess.run(cmd, capture_output=True, text=True)
        rc, got, err = r.returncode, r.stdout, r.stderr
    else:   # S1a item 6: on a persistent `sim --serve` worker like the J chunks (the lists are parsed once per worker, not once per run)
        rc, got = run_worker(cmd)
        got, err = worker_stdout(got), ""
    if rc != 0:
        raise RuntimeError("the simulator failed (exit %d): %s\n%s\n%s" % (rc, " ".join(cmd), got[-400:], err[-400:]))
    if check:
        check(got)   # an output its reader rejects raises HERE, before it is cached: a bad output is never replayed
    STORE.put_text(key, got, storemod.tag_of_text(key))
    if alias:
        STAGE_STAT("text_reuse_checked")
        REUSER.confirm_text(key, alias[0], alias[1], got)
    return got


def STAGE_STAT(name, n=1):
    with LOCK:
        cs = SUMMARY.setdefault("cache_stats", {}).setdefault(STAGE[0], {"seed_runs": 0, "from_cache": 0})
        cs[name] = cs.get(name, 0) + n


# ── VERIFIED REUSE ACROSS BINARIES (sim-plan-1130 S1a item 3: "lean on cached results when they will not change much", made explicit) ──
# A result is stored under the binary (or --sim-flags wrapper) that measured it: the `bin:` of its key. A rebuild is a new key, and before
# S1a every rebuild emptied the cache. Now a result of binary Y may be SERVED to binary X for the same key when the cell's BEHAVIOUR ID is
# equal on both: the sha256 of a fixed witness battery's outputs for that cell (behaviour_id). It is never copied under X's key: it is read
# through the alias each time, so a source found wrong leaves nothing behind.
# VERIFIED: of the results served from Y to X for a (cell, level), the first REUSE["min_checked"] and then 1 in REUSE["sample_every"] (chosen
# by the sha256 of the key and seed, so the same ones on a resume) are run again on X and must be EXACTLY equal. One difference POISONS the
# pair (X, Y, cell, level) in the store, is logged loudly and STOPS the run: a value already served from Y may have fed a decision, so the
# round is resumed (the same command) and measures that cell on X itself. Never averaged, never retried, never masked.
# NEVER ACROSS DIFFERENT BEHAVIOUR IDS: no number of another behaviour is ever served (the order carry of item 5 reads ORDER only).
# A source binary's behaviour id is computed only while its file still hashes to its sha and, for a wrapper, the binary it runs still
# hashes to the sha stamped in it (a path rebuilt in place must not vouch for the old binary's rows).
REUSE = {"sample_every": 50,                 # 2% of the served results are re-run on the current binary ...
         "min_checked": 8,                   # ... and at least the first 8 of every (binary, source, cell, level) pair
         "witness_seeds": "1,2,3,4",          # the J witness: the cell's J shape on these seeds, the shipped table ...
         "witness_curve": "{c}:family.0=1.25",   # ... and one fixed perturbed table (the Attack family's weight, every class row has it)
         "witness_gap": ["--seed", "6001", "--fights", "1", "--rating", "0", "--class-oracle", "1", "--gap-scenarios", "0", "--gap-dump",
                         "--oracle-subject-only", "--spell-regret"]}   # the "oracle" level adds one natural gap fight with the oracle
REUSER = None   # main() makes it (on unless --no-reuse)


def bin_live(path, b):
    """True when `path` still is binary `b`: the file hashes to b and, for a tune_driver wrapper, the binary it execs hashes to its stamp."""
    try:
        if not os.path.exists(path) or sha(path) != b:
            return False
        t = open(path, errors="replace").read(4096)
    except OSError:
        return False
    m = re.search(r"^# tune_driver [^\n]*binary sha256 ([0-9a-f]{16})\nexec (\S+) ", t, re.M)
    if not m:
        return True
    try:
        return sha(m.group(2)) == m.group(1)
    except OSError:
        return False


def witness_cmds(path, scope, level):
    """The witness battery of a SCOPE (store.scope_of: cell@world/cfg, review-s1a F2) on a binary (REUSE): every command whose stdout makes
    its behaviour id, played in that world (world_args) and, for the J battery, under that config (CONFIGS). A bare class = builtin / the training configuration."""
    cell, world, cfg = storemod.parse_scope(scope)
    wa = world_args(world or "builtin")
    base = [path, "--no-json", "--threads", "1", "--print-switch", "--classes", cell, "--fights", "48", "--seeds", REUSE["witness_seeds"]] + wa + CONFIGS[cfg or TR()]
    cmds = [base, base + ["--curve", REUSE["witness_curve"].format(c=cell)]]
    if level == "oracle":
        cmds.append([path, "--no-json", "--threads", "1", "--classes", cell] + REUSE["witness_gap"] + oracle_cut_args(REUSE["witness_gap"] + wa, ORACLE_CUTS) + wa)
    return cmds


def behaviour_id(path, scope, level):
    """sha256 (16 hex) of the witness battery's stdout. A failed witness run is an error (never an id)."""
    hh = hashlib.sha256(level.encode())
    for cmd in witness_cmds(path, scope, level):
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0:
            raise RuntimeError("the behaviour witness failed (exit %d): %s\n%s" % (r.returncode, " ".join(cmd), (r.stdout + r.stderr)[-400:]))
        hh.update(b"\0" + storemod.norm_output(r.stdout).encode())   # the measured timings blanked (store.TIMING_COLUMNS)
    return hh.hexdigest()[:16]


def cell_members(scope):
    """The scopes of the class cells a J row's `classes` holds (in its world and config): one cell, a comma list, or the sim's `beta1`
    pool (its 15 cells). None: unknown pool."""
    cell, world, cfg = storemod.parse_scope(scope)
    one = (lambda c: storemod.scope_of(c, world, cfg)) if world else (lambda c: c)
    if cell == "beta1":
        return [one(c) for c in CELLS15]
    if "," in cell:
        return [one(c) for c in cell.split(",")]
    return None if cell in ("beta1-tree", "real", "legacy") else [scope]


class Reuser:
    def __init__(self, store, say=None, bid_fn=None):
        self.st, self.say = store, say or (lambda m: None)
        self.bid_fn = bid_fn or behaviour_id
        self.lock, self.locks = threading.Lock(), {}
        self.src = {}       # (cur, cell, level) -> [source bins of the same behaviour]
        self.planned = {}   # (cur, src, cell, level) -> checks planned in this process, not yet confirmed

    def bid(self, b, path, cell, level):
        """The behaviour id of a cell on binary b (stored, else measured while b is live; a pool's = the sha of its members'). None: unknown."""
        got = self.st.bid(b, cell, level)
        if got:
            return got
        members = cell_members(cell)
        if members is None:
            return None
        if len(members) > 1:
            ids = [self.bid(b, path, m, level) for m in members]
            if None in ids:
                return None
            got = hashlib.sha256("|".join(ids).encode()).hexdigest()[:16]
            self.st.put_bid(b, cell, level, got)
            return got
        with self.lock:
            lk = self.locks.setdefault((b, cell, level), threading.Lock())
        with lk:
            got = self.st.bid(b, cell, level)
            if got:
                return got
            path = path or self.st.bin_path(b)
            if not path or not bin_live(path, b):
                return None
            got = self.bid_fn(path, cell, level)
            self.st.put_bid(b, cell, level, got)
            self.say("REUSE: behaviour id of %s (%s) on bin:%s = %s" % (cell, level, b, got))
            return got

    def sources(self, cur, path, cell, level):
        k = (cur, cell, level)
        with self.lock:
            if k in self.src:
                return self.src[k]
        self.st.note_bin(cur, path)
        out = []
        cands = self.st.sources(cell, level, cur)
        mine = self.bid(cur, path, cell, level)   # ALWAYS, while this binary is live: a later binary can only reuse what this one recorded
        if cands:
            for y in cands:
                if mine and self.st.reuse_row(cur, y, cell, level)["state"] != "poisoned" and self.bid(y, None, cell, level) == mine:
                    out.append(y)
        with self.lock:
            self.src[k] = out
        if out:
            self.say("REUSE: %s (%s) on bin:%s may read the results of bin:%s (equal behaviour id, verified %d + 1 in %d)" % (cell, level, cur, ",".join(out), REUSE["min_checked"], REUSE["sample_every"]))
        return out

    def _plan(self, pair, items):
        """Which of the served items (key, seed) are re-run: the sample, and the first ones until the pair has min_checked."""
        with self.lock:
            done = self.st.reuse_row(*pair)["checked"] + self.planned.get(pair, 0)
            pick = [it for it in items if int(hashlib.sha256(("%s|%s" % it).encode()).hexdigest()[:8], 16) % REUSE["sample_every"] == 0]
            rest = [it for it in items if it not in pick]
            pick += rest[:max(0, REUSE["min_checked"] - done - len(pick))]
            self.planned[pair] = self.planned.get(pair, 0) + len(pick)
            return pick

    def rows(self, k, seeds, path):
        """-> ({seed: (src, v)} served from another binary, [seeds of them to re-run now])."""
        tag = storemod.tag_of_key(k)
        if not tag:
            return {}, []
        cur, cell, level = tag
        got, left = {}, list(seeds)
        for y in self.sources(cur, path, cell, level):
            ka = storemod.swap_bin(k, cur, y)
            if ka is None:
                continue
            for s, v in self.st.rows(ka, left).items():
                got[s] = (y, v)
            left = [s for s in left if s not in got]
            if not left:
                break
        checks = []
        for y in sorted({y for y, _ in got.values()}):
            checks += [s for _, s in self._plan((cur, y, cell, level), [(k, s) for s in sorted(got) if got[s][0] == y])]
        return got, checks

    def text(self, key, path):
        """-> (src, text, re-run it?) or None."""
        tag = storemod.tag_of_text(key)
        if not tag:
            return None
        cur, cell, level = tag
        for y in self.sources(cur, path, cell, level):
            ka = storemod.swap_bin(key, cur, y)
            t = self.st.text(ka) if ka else None
            if t is not None:
                return y, t, bool(self._plan((cur, y, cell, level), [(key, 0)]))
        return None

    def confirm(self, k, checks):
        """checks: {seed: (src, served value, value measured now)}. Exact equality, else poison + stop."""
        cur, cell, level = storemod.tag_of_key(k)
        by = {}
        for s, (y, a, b) in checks.items():
            if a != b:
                self.poison((cur, y, cell, level), "%s seed %d: served %s, measured now %s" % (k[:200], s, list(a), list(b)))
            by[y] = by.get(y, 0) + 1
        for y, n in by.items():
            self._count((cur, y, cell, level), n)

    def confirm_text(self, key, y, served, now):
        cur, cell, level = storemod.tag_of_text(key)
        if storemod.norm_output(served) != storemod.norm_output(now):   # exact, but for the measured timings (store.TIMING_COLUMNS)
            import difflib
            d = "".join(list(difflib.unified_diff(served.splitlines(True), now.splitlines(True), "served", "now", n=0))[:12])
            self.poison((cur, y, cell, level), "%s: the text differs\n%s" % (key[:200], d))
        self._count((cur, y, cell, level), 1)

    def _count(self, pair, n):
        with self.lock:
            r = self.st.reuse_row(*pair)
            self.planned[pair] = max(0, self.planned.get(pair, 0) - n)
            self.st.put_reuse(*pair, r["checked"] + n, "ok" if r["state"] != "poisoned" else "poisoned", r["why"])

    def poison(self, pair, why):
        cur, y, cell, level = pair
        r = self.st.reuse_row(*pair)
        self.st.put_reuse(cur, y, cell, level, r["checked"], "poisoned", why)
        dropped = 0   # review-s1a F3: the order carry of the classes of this cell under either binary's id may have been read from the source's rows
        for m in cell_members(cell) or []:
            cls = storemod.parse_scope(m)[0]
            for b in (cur, y):
                bid = self.st.bid(b, liveness_scope(cls), "j")
                if bid:
                    dropped += self.st.del_carry(cls, bid)
        if dropped:
            why += " (%d carried liveness screen(s) of the class deleted)" % dropped
        with self.lock:
            self.src = {k: [b for b in v if not (k[0] == cur and k[1] == cell and k[2] == level and b == y)] for k, v in self.src.items()}
        msg = ("REUSE POISONED: %s (%s) on bin:%s read results of bin:%s that its own run does NOT reproduce: %s. That source is closed for this cell "
               "in the store; this run STOPS (a served value may have fed a decision). Resume with the same command: the cell is measured on bin:%s itself."
               % (cell, level, cur, y, why, cur))
        self.say(msg)
        raise RuntimeError(msg)


def load_cache():
    """The round's results come from the store (main opens it). A round directory of the driver before S1a holds <out>/cache.jsonl: it is
    imported into the store once (store.py import; the file is never deleted), its keys as they are. Then this round's dashboard records."""
    n = STORE.import_jsonl(A.out, say=log)
    if n:
        log("STORE: imported %s/cache.jsonl into %s: %d rows, %d texts, %d dashboard records (%d cut-off lines skipped) in %.0f s"
            % (A.out, STORE.path, n["rows"], n["texts"], n["emits"], n["bad_lines"], n["seconds"]))
    EMIT_STATES.clear()
    EMIT_STATES.update(STORE.emit_states(A.out))


def paired(a, b):
    """(mean, se) of b - a over the J of two same-seed runs."""
    d = [y[0] - x[0] for x, y in zip(a, b)]
    n = len(d)
    m = sum(d) / n
    v = sum((x - m) ** 2 for x in d) / (n - 1) if n > 1 else 0.0
    return m, math.sqrt(v / n)


def sw_rate(a):
    mins = sum(x[2] for x in a)
    return sum(x[1] for x in a) / mins if mins > 0 else 0.0


# F7 (review of cd978c55; marth 11-30 verbatim: "Rescale to new range"): the driver's FIXED J thresholds (worse()'s floor, out_of_band's 31.11 bands) were set
# on the v1 J (UtilityV1, at most V1_U_MAX). Under --utility team (the sim's default; the follow-up round) J is U in marth's order, whose range is the sum of
# its living terms in Oracle.h UtilityWeights (140 at the defaults: removed 50 + winFlat 40 + winTime 15 + playerHp 15 + selfUp 6 + allyUp 4 + partyHp 5 +
# res 5), so every fixed threshold is multiplied by U_SCALE = that sum / V1_U_MAX, derived from the table (and any util.* in --sim-flags' --set), never
# hard-coded. Under --utility v1 U_SCALE is 1 (unchanged). se-based terms need no rescale (se is in J's own units). main() sets it.
V1_U_MAX = 100.0   # UtilityV1's living maximum (Oracle.h, verbatim): 50 removed + 15 time + 15 player health + 10 party downs + 5 party health + 5 resources
U_TERMS = ("removed", "winFlat", "winTime", "playerHp", "selfUp", "allyUp", "partyHp", "res")   # UtilityTeam's living terms (deadCap is the dead branch's)
U_SCALE = 1.0


def util_weights(sim_flags=""):
    """Oracle.h UtilityWeights as the round's sim runs it: the struct's defaults, then any `util.<name>=<v>` of a --set in sim_flags (the last one stands)."""
    txt = open(os.path.join(HERE, "Oracle.h")).read()
    m = re.search(r"struct UtilityWeights \{([^}]*)\}", txt)
    if not m:
        raise RuntimeError("tools/iaus_sim/Oracle.h: struct UtilityWeights not found (F7's U range is read from it)")
    w = {k: float(v) for k, v in re.findall(r"(\w+)\s*=\s*([-0-9.]+)", m.group(1))}
    toks = (sim_flags or "").split()
    for i, t in enumerate(toks):
        if t == "--set" and i + 1 < len(toks):
            for kv in toks[i + 1].split(","):
                k, _, v = kv.partition("=")
                if k.startswith("util.") and k[5:] in w:
                    w[k[5:]] = float(v)
    missing = [k for k in U_TERMS + ("deadCap",) if k not in w]
    if missing:
        raise RuntimeError("tools/iaus_sim/Oracle.h UtilityWeights has no %s (F7's U range)" % ", ".join(missing))
    return w


def u_scale(sim_flags=""):
    """F7: the factor the fixed J thresholds take. 1 under --utility v1 (the sim's switch in sim_flags); else (team, the sim's default) the team U's living
    range over v1's: sum(U_TERMS) / V1_U_MAX."""
    toks = (sim_flags or "").split()
    if "--utility" in toks and toks.index("--utility") + 1 < len(toks) and toks[toks.index("--utility") + 1] == "v1":
        return 1.0
    w = util_weights(sim_flags)
    return sum(w[k] for k in U_TERMS) / V1_U_MAX


ACCEPT_MIN_J = 0.15   # THE SEARCH'S ACCEPTANCE SCALE: a train sweep's best value is accepted only with d >= this (and d > 2.5 se). The oracle gate's
                      # per-cell minimum effect is this same number (ORACLE_GATE_MIN_EFFECT): a rise the search could never have accepted as a gain is not a loss.


def worse(d, se, many=False):
    """Q-gate-rule: a drop counts only beyond noise (and beyond 0.05 J of v1's scale, x U_SCALE under --utility team: F7)."""
    return d < -(2.5 if many else 2.0) * se and d < -0.05 * U_SCALE


def party_rows(a, b, many=False):
    """THE PARTY GATE (PARTY_GATE, PARTY_WIN): per metric, (rise, se, refused) of b over a, paired per seed. pdead/f: refused on a rise beyond noise,
    always (its floor is 0: marth 11-30 "Noise only, no floor"). allyDn/f: refused on a rise beyond noise and floor only when teamWin/f did not rise beyond noise AND pdead/f did not fall beyond noise
    (marth 11-30 "Only when nothing better"). teamWin/f never refuses. {} when either run has no PARTY values; under --followup that is FATAL."""
    need = max([i for i, _ in PARTY_GATE.values()] + [PARTY_WIN[1]])
    if not a or not b or any(len(x) <= need for x in a) or any(len(y) <= need for y in b):
        if getattr(A, "followup", False):
            raise SystemExit("--followup: a judged run has no PARTY values (allyDn/f, pdead/f, teamWin/f; the sim's PARTY line under --utility team): the party gate cannot be read, refused (never a silently-off gate)")
        return {}
    k = 2.5 if many else 2.0

    def rise(i):
        d = [y[i] - x[i] for x, y in zip(a, b)]
        n = len(d)
        m = sum(d) / n
        return m, (math.sqrt(sum((x - m) ** 2 for x in d) / (n - 1) / n) if n > 1 else 0.0)
    pm, pse = rise(PARTY_GATE["pdead/f"][0])
    wm, wse = rise(PARTY_WIN[1])
    am, ase = rise(PARTY_GATE["allyDn/f"][0])
    better = wm > k * wse and wm > 0 or pm < -k * pse and pm < 0   # something better came of it: the team wins more, or the player dies less, beyond noise
    return {"pdead/f": (pm, pse, pm > k * pse and pm > PARTY_GATE["pdead/f"][1]),
            "allyDn/f": (am, ase, am > k * ase and am > PARTY_GATE["allyDn/f"][1] and not better),
            PARTY_WIN[0]: (wm, wse, False)}


def band(cls):
    return (0.25 if cls in TIGHT else 0.5) * U_SCALE   # F7: the 31.11 bands are in v1's J; x U_SCALE under --utility team


def out_of_band(cls, d, se, k=1.0):
    """The hard band of 31.11 (0.5 J; Thief and Mercenary 0.25; x U_SCALE under --utility team, F7), held to Q-gate-rule too: the drop must itself be outside one se."""
    return d < -k * band(cls) and d < -se


# THE DASHBOARD RENDERS (sim-plan-1130 S1a item 1; the 1125 round's DONE waited 4.5 days on an unbounded queue of them). One render at a time
# on its own thread, at most EMIT_MAX waiting: a new sweep's render replaces the OLDEST waiting one (the dashboard wants the latest sweep,
# not every sweep). A sweep's emit record is written when its render FINISHES (exit 0), never at submit. At the end of the run the
# waiting renders are dropped and the running one is stopped: DONE never waits for a dashboard file. A resumed run renders a sweep again
# only when it has no record at all, or with --emit-redo when its render was dropped or failed.
EMIT_MAX = 4


class Emitter:
    """A bounded holder of dashboard renders. run(cmd) -> a Popen-like object with wait() and terminate() (tests pass a fake);
    mark(label, state) records "done" / "dropped" / "failed". Thread-safe."""

    def __init__(self, mark, cap=EMIT_MAX, run=None):
        self.mark, self.cap = mark, cap
        self.run = run or (lambda cmd: subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        self.pending, self.cv = [], threading.Condition()
        self.proc, self.label, self.closed, self.thread = None, None, False, None

    def submit(self, label, cmd):
        with self.cv:
            if self.closed:
                return
            if any(l == label for l, _ in self.pending) or label == self.label:
                return
            if len(self.pending) >= self.cap:
                old, _ = self.pending.pop(0)
                self.mark(old, "dropped")
            self.pending.append((label, cmd))
            if self.thread is None:
                self.thread = threading.Thread(target=self._loop, name="emit", daemon=True)
                self.thread.start()
            self.cv.notify()

    def _loop(self):
        while True:
            with self.cv:
                while not self.pending and not self.closed:
                    self.cv.wait()
                if self.closed:
                    return
                label, cmd = self.pending.pop(0)
                try:
                    proc = self.run(cmd)
                except OSError:
                    self.mark(label, "failed")
                    continue
                self.proc, self.label = proc, label
            rc = proc.wait()
            with self.cv:
                self.proc, self.label = None, None
                if not self.closed:
                    self.mark(label, "done" if rc == 0 else "failed")

    def close(self):
        """Drop every waiting render and stop the running one. Returns how many were dropped (the running one included). Never waits
        for a render: the running process is only signalled."""
        with self.cv:
            self.closed = True
            dropped = [l for l, _ in self.pending] + ([self.label] if self.label is not None else [])
            self.pending = []
            if self.proc is not None:
                try:
                    self.proc.terminate()
                except OSError:
                    pass
            for l in dropped:
                self.mark(l, "dropped")
            self.cv.notify_all()
        return len(dropped)


def emit_state(label):
    """The emit record of a sweep's label: None (never rendered or queued), "done", "dropped", "failed"."""
    return EMIT_STATES.get(label)


EMIT_STATES = {}


def emit_mark(label, state):
    with LOCK:
        EMIT_STATES[label] = state
    STORE.emit_mark(A.out, label, state)


def emit_run(classes, label, curves=(), sets=None):
    """ONE normal results file per finished sweep, so the dashboard shows the search moving (small on purpose). Bounded and droppable
    (Emitter): never in the search's way and never in DONE's."""
    if not A.emit_runs or EMIT is None:
        return
    if A.smoke:
        label = "SMOKE TEST, NOT A RESULT: " + label
    cmd = [A.bin, "--threads", "2", "--classes", pooled(classes), "--fights", "4", "--class-oracle", "2", "--gap-scenarios", "1", "--label", label]
    for c in curves:
        cmd += ["--curve", c]
    if sets:
        cmd += gear_round.sets_args(sets)
    was = emit_state(label)
    if was == "done" or (was is not None and not getattr(A, "emit_redo", False)):
        return   # a resumed run replays its sweeps from the cache: a sweep's dashboard file is written once, a dropped one again only with --emit-redo
    EMIT.submit(label, cmd)


def finish_emits():
    """The end of the run: the waiting renders are dropped, the running one is stopped, and DONE follows at once."""
    if EMIT is None:
        return 0
    n = EMIT.close()
    if n:
        log("stages done, draining %d dashboard run(s): dropped, not rendered (the files of the sweeps already rendered stay; --emit-redo renders them on a resume)" % n)
    return n


def save_summary():
    SUMMARY["sight_skipped"] = [] if ALLOW_SIGHT_KNOBS else sorted(set(SIGHT_SKIPPED))   # review F11: what the skip list kept out of this run's search
    if not shipcfg.is_on("taunt"):   # ONLY then (a round with every road keeps its summary's keys)
        SUMMARY["not_trained"] = {why: sorted(set(NOT_TRAINED.get(why, ())) | set(SUMMARY.get("not_trained", {}).get(why, []))) for why in sorted(set(NOT_TRAINED) | set(SUMMARY.get("not_trained", {})) | {"taunt off"})}
        SUMMARY["bands_not_measured"] = {"taunt off": sorted(taunt_bands())}
    json.dump(SUMMARY, open(os.path.join(A.out, "summary.json"), "w"), indent=1)
    open(os.path.join(A.out, "summary.md"), "w").write(render_md())


def scope():
    """The classes a run is scoped to (--classes), or None for all. classes, edge and gap act on these only and keep the rest."""
    return A.classes.split(",") if A.classes else None


def cells():
    """The cells of the run (the 15 Beta 1 cells, or those of --cells all: the Choosable ones, all 38 with --unfinished), plus every other class searched in this --out or named by --classes (a new class is gated with the rest)."""
    extra = [c for c in (scope() or []) + list(SUMMARY["stages"].get("classes", {})) if c not in CELLS]
    return CELLS + sorted(set(extra), key=extra.index)


# ── automatic decisions (tuner-auto-decisions.md) ────────────────────────────────────────────────────────────────────────────────
CARD_ALIAS = {}


def card_alias():
    """Playstyles.h kCardAlias, parsed at run time (the ONE table; the sim's SHAPE reads the same rows): {cell: card}. The tree-OFF base cells play their
    role's card (no row of their own). Fails loudly when the table cannot be read (two answers to "which card does ranged-off play" is review F3 of 709a7a4e)."""
    if not CARD_ALIAS:
        src = open(os.path.join(HERE, "Playstyles.h")).read()
        m = re.search(r"kCardAlias\[\]\s*=\s*\{(.*?)\};", src, re.S)
        rows = re.findall(r'\{\s*"([a-z0-9-]+)"\s*,\s*"([a-z0-9-]+)"\s*\}', m.group(1)) if m else []
        if not rows:
            raise RuntimeError("Playstyles.h: no `kCardAlias[] = { { \"<cell>\", \"<card>\" }, ... };` the driver can read")
        CARD_ALIAS.update(rows)
    return CARD_ALIAS


def card_in_force(cls):
    """True when the sim plays a card for `cls` (Playstyles.h CardOf): its alias's row exists and is in force (kBeta1Classes, or the run's --parked)."""
    card = card_alias().get(cls, cls)
    if card not in load_cards():
        return False
    if "--parked" in (getattr(A, "sim_flags", "") or "").split():
        return True
    m = re.search(r'kBeta1Classes\s*=\s*"([^"]*)"', open(os.path.join(HERE, "Playstyles.h")).read())
    if not m:
        raise RuntimeError("Playstyles.h: no `kBeta1Classes = \"...\"` the driver can read: which cards are in force is unknown")
    return card in m.group(1).split(",")
SCHEMA_RAW = {"melee_share_pct": "b.melee", "taunt_per_min": "taunt/min", "power_per_min": "pow/min", "overheal_pct": "overheal%", "overkill_pct": "overkill%",
              "double_heal_pct": "dblheal%", "heal_latency_s": "heal.s"}   # Results.h SchemaMetrics: the schema name of a band -> the --baseline name
CARD_SLACK = 0.05        # PLACEHOLDER (no marth number): the per-band INFO rows' tolerance only (sim batch T2): a band ending this much of the sim's credit scale (max(5, 0.5 bound), Playstyles.h BandCredit) further out is marked, never a failure
# THE CARD SCREEN (sim batch T2, iaus-sim-v4.md 29.2): the class's persona on the new table may not fall under the start table's by more than
# max(SHAPE_SCREEN_DROP, 2 se). PLACEHOLDER (marth 2026-12-15: "gate now, derive next"), in persona points (0..100). Derivation (plan
# Docs/research/2026-12/sim-batch-t2-plan.md 2.6): twice the largest seed-to-seed spread of persona on an unchanged table (the driver's own base arm,
# card_seeds). It is a cheap SCREEN during the search (no oracle), so it is loose on purpose: a move toward the oracle may leave a card number.
SHAPE_SCREEN_DROP = 10.0
DRINK_MIN_CAP = 8.0      # marth 11-13: "Per fight is too strict already, spam is drinking like 8 per minute, I'd say emergencies would override that limit anyway": HEALTH drinks per MINUTE (drinkH/f over dur.s; magicka / stamina drinks are covered only by DRINK_SHARE_CAP; the emergency split is by the MEAN drinkAt%, so a class whose mean is at or under EMERGENCY_HP_PCT is not capped; sim counters drinkM/f, drinkS/f, buffDrinkAt% would make it exact)
DRINK_SHARE_CAP = 8.0    # PLACEHOLDER: % of the follower's action time spent drinking, all potions (a.drink_*)
BUFF_SHARE_CAP = 1.0     # PLACEHOLDER: % of action time on a non-restore potion (a.drink_buff): emergency only, so rare by construction. The LOW-stock cap of BUFF_STOCK


def native_default(header, struct, member):
    """The shipped default of one float member of a native table (`float <member> = <v>f;` inside `struct <struct> {` of native/iaus/<header>): the ONE
    source of a number the game and the driver both use. Exactly one such line, else the driver stops (a renamed or moved member is never silently a stale copy)."""
    txt = open(os.path.join(HERE, "..", "..", "native", "iaus", header)).read()
    body = txt[txt.index("struct %s {" % struct):]
    body = body[:body.index("\n    };")]
    hits = re.findall(r"^\s*float\s+%s\s*=\s*([-0-9.]+)f\s*;" % re.escape(member), body, re.M)
    if len(hits) != 1:
        raise RuntimeError("native/iaus/%s %s::%s: expected exactly one `float %s = <v>f;`, found %d" % (header, struct, member, member, len(hits)))
    return float(hits[0])


# THE BUFF-POTION GATE BY TYPE (marth 11-30, verbatim: "above 3 of one type unlocks that type"). ONE table, ONE reader (buff_stock_shares). The IN-GAME
# rule is native (iaus/ConsumableWorth.h WorthTable "BUFF TYPES", Snapshot.h BuffTypeOpen; Generate.cpp BuffPotions): a type useful to his class that he
# holds MORE than buffTypeReserve potions of is unlocked (drunk whenever useful); at the reserve or under, today's emergency rule. The simulator classifies
# every buff drink with that same native function (Policy.h DrinkBuff -> btype.lo / btype.hi), so the split the gate grades by IS the game's, and the
# threshold has one source (the header row, read here for the labels only; it is marth's ruling, never searched: WORTH_NOT_SEARCHED). low_cap / high_cap
# are PLACEHOLDERS (no marth number; hand values are placeholders the sim derives later).
BUFF_STOCK = {
    "low_cap": BUFF_SHARE_CAP,   # LOCKED types: % of action time on their drinks; emergency only, the share may not rise (the gate before the ruling)
    "reserve": int(native_default("kernel/KWorth.h", "WorthTable", "buffTypeReserve")),   # the game's WorthTable::buffTypeReserve (3): MORE than this unlocks a type
    "high_cap": 8.0,             # PLACEHOLDER: UNLOCKED types: the share may rise up to this % of his action time (DRINK_SHARE_CAP's size, all potions)
}
EMERGENCY_HP_PCT = 50.0  # PLACEHOLDER: an emergency drink happens at or under this health %; read from buffDrinkAt% when the simulator reports it (it does not yet)
EDGE_ROUNDS = 3          # the edge stage: the first widening and at most two more past each newly accepted value
RULES = {   # kind -> the rule that replaces asking marth (the text is also in Docs/research/2026-11/tuner-auto-decisions.md)
    "class card": "an accepted value stays only if the class's persona (the mean credit of its Playstyles.h bands) does not fall under the start table's by more than max(SHAPE_SCREEN_DROP, 2 se) and the potion limits hold; else it is rejected (the bands themselves are informational)",
    "edge": "a widened value is accepted only through the normal judge and the card + potion gates; it replaces the accepted value; up to EDGE_ROUNDS widenings",
    "gap far": "a value past the range tried is accepted only through the normal judge and the card + potion gates",
    "weight at edge": "report-only: the edge stage widens exactly these weights under the same rule",
    "many values": "report-only: every value passed every gate; the count never blocks",
    "oracle": "report-only: a ledger row (b-d divergences are not tunable); never a blocker",
    "joint": "the final table must pass the joint gate and the card + potion gates against the shipped table; a failing table is withheld (summary.json ship)",
    "withheld": "a value that loses on re-measure is withheld from the table (summary.json ship.withheld)",
    "posture": "in the worlds without a posture meter of their own, a cell whose final table loses to the incumbent under the vanilla stagger rules (posture=off) beyond Holm at 0.05 and by at least ACCEPT_MIN_J has its values held; one with no value of its own keeps the incumbent it plays already and the loss is said; a world whose cells lose together (pooled, 2 se) holds the whole table",
    "behaviours": "under foeMix the final table and its base play forced runs against every behaviour of the foes, paired seed by seed; a table with a class that loses beyond Holm at 0.05 over all behaviours and classes and by at least ACCEPT_MIN_J, or whose classes lose together (2 se, 0.05 J, Holm over the behaviours), is refused; then the same against the held-out behaviour",
    "held-out set": "an accepted set (a class's follow values, the spells stage's values, the whole table at the joint gate) is played start against final on the held-out places and books, on seeds nothing else read; a set worse beyond HOLD_SET_SE se, or with one cell worse beyond the many-comparisons bar, is dropped whole",
    "loot gate": "a loot candidate is refused, and a kept loot table rejected whole, when it commits one more crime or guard-seen take than the shipped table, or when leftRR, goldLeftRR, roadLeft% or dibsNear is worse beyond noise, paired per seed (LOOT_ROW_SE); a kept table that loses value on the held-out places beyond HOLD_SET_SE se, paired per seed, is rejected whole; without held-out places (no --loot-places, or the stops lab) no table is kept",
    "note": "report-only: nothing is written from it; never a blocker",
}
CARDS = {}


def load_cards():
    """The class bands, parsed from Playstyles.h (the simulator's own table; never copied here). {class: {"line": n, "bands": [(metric, lo, hi, line)]}}."""
    if CARDS:
        return CARDS
    cur = None
    for n, line in enumerate(open(os.path.join(HERE, "Playstyles.h")), 1):
        m = re.match(r'\s*\{ "([a-z0-9-]+)", "', line)
        if m:
            cur = m.group(1)
            CARDS[cur] = {"line": n, "bands": []}
        elif re.match(r'\s*\};', line):
            cur = None   # the end of the card table: nothing after it is a band of the last class
        if cur:
            got = 0
            for b in re.finditer(r'at(Least|Most)\("([^"]+)", ([-0-9.]+)', line):
                v = float(b.group(3))
                CARDS[cur]["bands"].append((b.group(2), v if b.group(1) == "Least" else -INF, INF if b.group(1) == "Least" else v, n))
                got += 1
            for b in re.finditer(r'inRange\("([^"]+)", ([-0-9.]+), ([-0-9.]+)', line):   # a two-sided band (review F2 of 5749026a)
                CARDS[cur]["bands"].append((b.group(1), float(b.group(2)), float(b.group(3)), n))
                got += 1
            calls = len(re.findall(r'\b(?:atLeast|atMost|inRange)\(|\bBand\{', line))   # a raw Band{ ... } is a band too: it must be written with a helper
            if calls != got:   # a band this parser cannot read would silently leave the class's identity ungated
                CARDS.clear()
                raise RuntimeError("Playstyles.h:%d: %d band call(s), %d parsed (class %s): the card parser needs updating" % (n, calls, got, cur))
    return CARDS


_TAUNT_BANDS = []


def taunt_bands():
    """The bands only his own taunt can fill, parsed from Playstyles.h kTauntBands (the simulator's own list, never copied here)."""
    if not _TAUNT_BANDS:
        m = re.search(r"kTauntBands\[\] = \{([^}]*)\}", open(os.path.join(HERE, "Playstyles.h")).read())
        names = re.findall(r'"([^"]+)"', m.group(1)) if m else []
        if not names:
            raise RuntimeError("Playstyles.h kTauntBands: not found: the card parser needs updating")
        _TAUNT_BANDS.extend(names)
    return _TAUNT_BANDS


def band_measured(metric):
    """Playstyles.h BandMeasured: with the taunt off its bands are judged neither for nor against."""
    return shipcfg.is_on("taunt") or metric not in taunt_bands()


def band_viol(v, lo, hi):
    return lo - v if v < lo else v - hi if v > hi else 0.0


def band_scale(lo, hi):
    return max(5.0, 0.5 * abs(lo if lo > -INF else hi))   # BandCredit: the credit falls to 0 at half the bound (or 5)


def band_credit(v, lo, hi):
    """Playstyles.h BandCredit, exactly: 1 inside the band, falling to 0 at half the VIOLATED bound (or 5) outside. Returns (credit, scale); inside,
    the scale is the nearer finite bound's (persona's se reads it)."""
    viol = band_viol(v, lo, hi)
    if viol > 0.0:
        bound = lo if v < lo else hi
    else:
        bound = lo if hi >= INF else hi if lo <= -INF else (lo if abs(v - lo) <= abs(v - hi) else hi)
    scale = max(5.0, 0.5 * abs(bound))
    return (1.0 if viol <= 0.0 else max(0.0, 1.0 - viol / scale)), scale


def persona(cls, m):
    """Playstyles.h Persona of one play_metrics read, with its se: (persona 0..100, se) or None (no band sampled). Every band with a sample counts
    (pm_get: an a.<family> share that never fired is 0). se: the per-metric se propagated through the credit, (sqrt(sum((se_m / scale_m)^2)) * 100 / n)
    over the bands outside or within one scale of a bound (the others are flat at full credit). test_tune_driver checks it equals the sim's own
    `persona` metric on a fixture."""
    card = load_cards().get(card_alias().get(cls, cls))
    if card is None:
        raise RuntimeError("persona: class %s (%s) has no row in Playstyles.h" % (cls, card_alias().get(cls, cls)))
    tot, var, n = 0.0, 0.0, 0
    for metric, lo, hi, _ in card["bands"]:
        x = pm_get(m, SCHEMA_RAW.get(metric, metric)) if band_measured(metric) else None
        if x is None:
            continue
        c, scale = band_credit(x[0], lo, hi)
        tot += c
        n += 1
        if c < 1.0 or min(abs(x[0] - lo), abs(x[0] - hi)) <= scale:
            var += (x[1] / scale) ** 2
    return (100.0 * tot / n, 100.0 * math.sqrt(var) / n) if n else None


def play_metrics(cls, curves, sets=None, world="builtin"):
    """{metric: (mean, se)} of the class's natural bracket in `world` (the built-in one unless a specialized round's card world, card_world())
    over CFG card_seeds single-seed runs (-1 = no sample, skipped). The text key names the world only when it is not the built-in one (old keys stand)."""
    def one(sd):
        cmd = [A.bin, "--no-json", "--threads", "2", "--classes", cls, "--seed", str(sd), "--fights", str(CFG["card_fights"]), "--rating", "0", "--baseline", "/dev/stdout"] + world_args(world)
        for c in curves:
            cmd += ["--curve", c]
        if sets:
            cmd += gear_round.sets_args(sets)
        t = text_run("card%s:%s:%d:%d:%s%s" % ("" if world == "builtin" else "@" + world, cls, sd, CFG["card_fights"], " ".join(curves), "|set:" + sets if sets else ""), cmd, world)
        return {m.group(1): float(m.group(2)) for m in re.finditer(r"^%s\|natural\|([^=]+)=([-0-9.e+]+)" % re.escape(cls), t, re.M)}
    runs = list(POOL.map(one, range(1, CFG["card_seeds"] + 1)))
    for r in runs:
        r.update(buff_stock_shares(r))   # per seed, so the split shares get their own se
    out = {}
    for k in set().union(*runs):
        xs = [r[k] for r in runs if k in r and r[k] >= 0]
        if xs:
            mu = sum(xs) / len(xs)
            out[k] = (mu, math.sqrt(sum((x - mu) ** 2 for x in xs) / (len(xs) - 1) / len(xs)) if len(xs) > 1 else 0.0)
    return out


def buff_stock_shares(run):
    """THE ONE READER of the per-type buff split (BUFF_STOCK; marth 11-30 "above 3 of one type unlocks that type"): from one run's btype.act / .lo / .hi
    (the sim's action seconds per fight, and his drink_buff seconds per fight on a LOCKED type and on an UNLOCKED one, classified by the game's own
    Snapshot.h BuffTypeOpen when he drank), the % of his action time on locked-type drinks (buffLo%) and unlocked-type drinks (buffHi%). {} when the
    run has no split (--utility v1, --consumables off, the rule off, an older binary)."""
    act = run.get("btype.act")
    if act is None or "btype.lo" not in run or "btype.hi" not in run or act <= 0:
        return {}
    return {"buffLo%": 100.0 * run["btype.lo"] / act, "buffHi%": 100.0 * run["btype.hi"] / act}


def pm_get(m, raw):
    """(value, se) of a metric; an a.<family> share that never fired is 0 (Results.h RulingValue); None = no sample."""
    if raw in m:
        return m[raw]
    return (0.0, 0.0) if raw.startswith("a.") else None


def drink_rate(m, d=None, dur=None, at=None):
    """Health drinks per minute that count against DRINK_MIN_CAP: drinkH/f over the fight length (dur.s), the sim's own counters. The sim
    reports only the MEAN health % of a health drink (drinkAt%), so the emergency split is by that mean: a class whose drinks sit at or
    under EMERGENCY_HP_PCT on average takes them in emergencies and counts 0; above it, all count. buffDrinkAt% (filed sim counter, a
    per-drink health histogram) would make the split exact. Returns (rate, se) or None; the optional args feed --replay's changed-metric pairs."""
    d, dur, at = (d or pm_get(m, "drinkH/f")), (dur or pm_get(m, "dur.s")), (at or pm_get(m, "drinkAt%"))
    if d is None or dur is None or dur[0] <= 0:
        return None
    k = 60.0 / dur[0]
    if at is not None and at[0] <= EMERGENCY_HP_PCT:
        return (0.0, 0.0)
    return (d[0] * k, d[1] * k)


def card_world():
    """Where the class card and the potion limits GATE (SPEC_RULE card_gate, marth D1): the train world, the built-in one in a generalized round."""
    return TW() if SPEC_RULE["card_gate"] == "train" else "builtin"


def card_potion_gate(cls, anchor, new, new_sets=None):
    """The two gates every automatic acceptance passes: CLASS IDENTITY (sim batch T2: the class's persona, the mean credit of its bands measured
    on `new`, may not fall under `anchor`'s, the class's start table, by more than max(SHAPE_SCREEN_DROP, 2 se); the bands themselves are
    reported per band, informational) and POTIONS (no spam; non-restore potions emergency only). Returns {"ok", "fails", "card", "persona",
    "potion", "card_line"}; every number is kept for summary.json.
    Specialized (train-world plan S1, D1 = D): measured and gated on card_world() (the list), FAIL CLOSED when no band of the card had a sample
    there; the same read on the built-in world is added as "builtin_report" (SPEC_RULE card_report) and never refuses."""
    w = card_world()
    if w == "builtin":   # the generalized round's call, as it always was
        return card_potion_read(cls, play_metrics(cls, anchor), play_metrics(cls, new, new_sets))   # new_sets: the shared --set table `new` is played with (the joint gate: the whole shipped table)
    g = card_potion_read(cls, play_metrics(cls, anchor, world=w), play_metrics(cls, new, new_sets, world=w))
    if g["card"] and all(r.get("verdict") == "no sample" for r in g["card"]):
        raise RuntimeError("card gate on %s: no band of %s's card had a sample in its natural bracket (%d seed(s) of %d fights): a specialized card read that sampled nothing is an error, never a pass"
                           % (w, cls, CFG["card_seeds"], CFG["card_fights"]))
    g["world"] = w
    rw = SPEC_RULE["card_report"]
    if rw and rw != w:
        # REPORTED, never a refusal (marth D1 = D): its VERDICT never decides, the gate above does. Review F1 of d6a8cef2: the one failure caught
        # is "this world cannot be measured", check_world's SystemExit (a missing or stale built-in potion table under --followup), checked here
        # BEFORE the reads. Every failure of the reads themselves (REUSE POISONED, a --store-only miss, a simulator crash) propagates and stops the run.
        try:
            check_world(rw)
        except SystemExit as e:
            log("card report on %s for %s NOT MEASURED (report only, the gate on %s stands): %s" % (rw, cls, w, e))
            g[rw + "_report"] = {"world": rw, "error": str(e)}
            return g
        r = card_potion_read(cls, play_metrics(cls, anchor, world=rw), play_metrics(cls, new, new_sets, world=rw))
        g[rw + "_report"] = {"world": rw, "holds": r["ok"], "fails": r["fails"], "card": r["card"], "potion": r["potion"]}
    return g


def card_potion_read(cls, a, n):
    """card_potion_gate's verdict from the two play_metrics reads: `a` of the start table, `n` of the new one (in the same world)."""
    card = load_cards().get(card_alias().get(cls, cls))
    if card is None:   # a class with no card row would pass with nothing checked
        raise RuntimeError("card_potion_gate: class %s (%s) has no row in Playstyles.h: its identity cannot be gated" % (cls, card_alias().get(cls, cls)))
    fails, crow, prow = [], [], []
    for metric, lo, hi, ln in card["bands"]:   # THE PER-BAND ROWS: informational since sim batch T2 (the card's description; `ok` = within CARD_SLACK of the start)
        if not band_measured(metric):
            crow.append({"metric": metric, "line": ln, "verdict": "not measured: taunt off"})
            continue
        raw = SCHEMA_RAW.get(metric, metric)
        x, y = pm_get(a, raw), pm_get(n, raw)
        if x is None and y is None:
            crow.append({"metric": metric, "line": ln, "verdict": "no sample"})
            continue
        if y is None:   # the start had the metric and the new table has none: reported; the persona below no longer counts that band
            crow.append({"metric": metric, "line": ln, "start": round(x[0], 3), "new": None, "ok": False, "verdict": "info"})
            continue
        if x is None:   # no sample at the start, one now: graded against the bare bound (outside_start = 0)
            x, va = (float("nan"), 0.0), 0.0
        else:
            va = band_viol(x[0], lo, hi)
        vn = band_viol(y[0], lo, hi)
        tol = max(CARD_SLACK * band_scale(lo, hi), 2.0 * math.sqrt(x[1] ** 2 + y[1] ** 2))
        crow.append({"metric": metric, "line": ln, "band": [None if lo == -INF else lo, None if hi == INF else hi], "start": None if x[0] != x[0] else round(x[0], 3), "new": round(y[0], 3), "outside_start": round(va, 3), "outside_new": round(vn, 3), "tol": round(tol, 3), "ok": not vn > va + tol, "verdict": "info"})
    # THE CARD SCREEN (sim batch T2): ONE aggregate, the class's persona on the new table against the start table's
    pa, pn = persona(cls, a), persona(cls, n)
    agg = {"start": None if pa is None else [round(pa[0], 3), round(pa[1], 3)], "new": None if pn is None else [round(pn[0], 3), round(pn[1], 3)], "drop_max": SHAPE_SCREEN_DROP}
    if pa is not None and pn is None:   # the start showed some of the card and the new table none of it: a class that stopped doing every thing is not the class
        fails.append("card %s: persona %.1f -> no band sampled on the new table" % (card_alias().get(cls, cls), pa[0]))
    elif pa is not None:
        tol = max(SHAPE_SCREEN_DROP, 2.0 * math.sqrt(pa[1] ** 2 + pn[1] ** 2))
        agg["tol"] = round(tol, 3)
        if pn[0] < pa[0] - tol:
            fails.append("card %s: persona %.1f -> %.1f (fell %.1f, more than the screen's %.1f)" % (card_alias().get(cls, cls), pa[0], pn[0], pa[0] - pn[0], tol))
    agg["ok"] = not fails
    def drink_total(m):
        parts = [pm_get(m, k) for k in ("a.drink_health", "a.drink_stamina", "a.drink_magicka", "a.drink_buff")]
        return (sum(p[0] for p in parts), math.sqrt(sum(p[1] ** 2 for p in parts)))
    checks = [("non-emergency health drinks per minute", drink_rate(a), drink_rate(n), DRINK_MIN_CAP, False),
              ("all potions, % of action time", drink_total(a), drink_total(n), DRINK_SHARE_CAP, False),
              ("non-restore potions, % of action time (emergency only)", pm_get(a, "a.drink_buff"), pm_get(n, "a.drink_buff"), BUFF_SHARE_CAP, True)]
    if any(k in m for m in (a, n) for k in ("buffLo%", "buffHi%")):   # BY TYPE (BUFF_STOCK, marth 11-30): the non-restore row splits by locked / unlocked type
        rv = BUFF_STOCK["reserve"]
        checks[-1:] = [("non-restore potions of a locked type (%d or fewer of it, or not useful to his class), %% of action time (emergency only)" % rv, pm_get(a, "buffLo%"), pm_get(n, "buffLo%"), BUFF_STOCK["low_cap"], True),
                       ("non-restore potions of an unlocked type (more than %d of it), %% of action time (may rise to the cap)" % rv, pm_get(a, "buffHi%"), pm_get(n, "buffHi%"), BUFF_STOCK["high_cap"], False)]
        if getattr(A, "followup", False):   # review N4: the split must have SEEN an unlocked type, else the type gate passes vacuously (a silently-off gate)
            op = [pm_get(m, "btype.open%") for m in (a, n)]
            if any(o is None for o in op) or all(o[0] <= 0.0 for o in op):
                raise RuntimeError("--followup: no fight of the card runs of %s had an unlocked buff type at its start (btype.open%% %s): the type gate (BUFF_STOCK) would pass vacuously, refused (the round's kits are FOLLOWUP_SETS %s)" % (cls, ["-" if o is None else round(o[0], 2) for o in op], " ".join(FOLLOWUP_SETS)))
    elif getattr(A, "followup", False):
        raise RuntimeError("--followup: the card runs of %s have no per-type buff split (btype.*, --utility team with --consumables on and worth.buffTypeRule on): the type gate (BUFF_STOCK) cannot be read, refused (never a silently stricter or looser gate)" % cls)
    for name, x, y, cap, strict in checks:
        if x is None and y is None:
            prow.append({"metric": name, "verdict": "no sample"})
            continue
        if y is None:   # the start had a rate and the new table has none (no fight length): not gradable, so not accepted
            prow.append({"metric": name, "cap": cap, "start": round(x[0], 3), "new": None, "ok": False})
            fails.append("potions: %s %.2f -> no sample on the new table" % (name, x[0]))
            continue
        if x is None:   # no start sample: the new value is graded against the bare cap
            x = (0.0, 0.0)
        tol = max(0.05 * cap, 2.0 * math.sqrt(x[1] ** 2 + y[1] ** 2))
        raised = y[0] > x[0] + tol
        bad = raised and (strict or y[0] > cap)   # a rise beyond noise is refused for a non-restore potion always, for a restore only when it ends over the cap; a start already over the cap is not made worse
        prow.append({"metric": name, "cap": cap, "start": round(x[0], 3), "new": round(y[0], 3), "tol": round(tol, 3), "ok": not bad})
        if bad:
            fails.append("potions: %s %.2f -> %.2f (cap %g%s)" % (name, x[0], y[0], cap, ", may not rise" if strict else ""))
    if "buffDrinkAt%" in n:   # the emergency check proper, once the simulator reports it (needs-sim-metric, tuner-auto-decisions.md)
        h = n["buffDrinkAt%"][0]
        prow.append({"metric": "health % at a non-restore drink", "cap": EMERGENCY_HP_PCT, "new": round(h, 2), "ok": h <= EMERGENCY_HP_PCT})
        if h > EMERGENCY_HP_PCT:
            fails.append("potions: a non-restore potion drunk at %.0f%% health (emergency is <= %g%%)" % (h, EMERGENCY_HP_PCT))
    else:
        prow.append({"metric": "health % at a non-restore drink", "verdict": "needs sim metric buffDrinkAt% (not reported yet): the rise + share cap above stand in"})
    return {"ok": not fails, "fails": fails, "card": crow, "persona": agg, "potion": prow, "card_line": card["line"]}


def final_card_check(cls, anchor, fixed, kept):
    """The whole accepted set of a class against his start table. Values accepted one at a time were each gated against the table of their
    time, so interactions can only surface here: while the set fails, its LAST value is dropped. Returns (gate, dropped)."""
    dropped = []
    while True:
        g = card_potion_gate(cls, anchor, fixed + kept)
        if g["ok"] or not kept:
            return g, dropped
        dropped.append(kept.pop())


def auto_decision(kind, what, verdict, evidence, cls=None, **numbers):
    """A decision the driver took by rule (verdict: accepted / rejected / note). The rule and the numbers are in summary.json auto_decisions."""
    d = {"kind": kind, "what": what, "verdict": verdict, "rule": RULES[kind], "evidence": evidence, **({"cls": cls} if cls else {}), **({"numbers": numbers} if numbers else {})}
    SUMMARY.setdefault("auto_decisions", []).append(d)
    log("AUTO DECISION %s [%s]: %s | %s" % (verdict.upper(), kind, what, evidence))


def open_decision(what, evidence, cls=None, kind="note", verdict="note"):
    """cls: the class a decision belongs to, so a stage re-run for some classes (--classes) replaces only THEIR decisions.
    --decisions auto: a call that has no gate of its own becomes a report-only note (or, with verdict, a rejection) in auto_decisions."""
    if A.decisions == "auto":
        auto_decision(kind, what, verdict, evidence, cls=cls)
        return
    SUMMARY["open_decisions"].append({"what": what, "evidence": evidence, **({"cls": cls} if cls else {})})
    log("OPEN DECISION (the runner stops and reports this, it does not decide): %s | %s" % (what, evidence))


# ── knobs ────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
def uniq(vals, shared):
    out = []
    for v in vals:
        v = round(v, 5)
        if abs(v - shared) > 1e-6 and v not in out:
            out.append(v)
    return out


def logi_mid(b, mults, steps):
    """A Logi midpoint's candidates: scaled when |b| >= 0.2, else stepped; a midpoint never crosses 0 (review F7: a negative midpoint
    used to clamp to +0.02, which flipped its sign). b = 0 has no sign to keep and steps to the positive side, as before."""
    if abs(b) >= 0.2:
        return [b * k for k in mults]
    if b < 0.0:
        return [min(-0.02, b - s) for s in steps]   # mirrored: the same distances, on the negative side
    return [max(0.02, b + s) for s in steps]


# NOT TUNABLE UNTIL THE ENGINE-RAY PARITY PROBE (review F11 of 37a705e6, iaus-sim-v4.md 8.5 and 13). In the game the engine's rays are the authority
# for sight. In the lab sight is geometry (walls raised on navmesh edges, the mesh's own triangles as terrain), and its error against those rays is
# NOT MEASURED. A weight searched on that sight would be fitted to the lab's walls. So the knobs that read sight are a SKIP LIST the driver
# enforces, not a note: a consideration named here is never offered to a stage, and a scalar named here is never searched. `--sight-knobs` lifts it
# (for the day the dev-build dump has given the confusion matrix). To add one: its name here.
SIGHT_GATED_CONS = ("los",)
SIGHT_GATED_SCALARS = ("t.occHold", "t.occClaimRelease", "t.fireLineKeepSec")
ALLOW_SIGHT_KNOBS = False
SIGHT_SKIPPED = []


def sight_gated(name):
    """Is this knob (a scalar's name, or family.consideration[suffix]) on the skip list?"""
    if ALLOW_SIGHT_KNOBS:
        return False
    if name.split("=")[0] in SIGHT_GATED_SCALARS:
        return True
    parts = name.split(".")
    return len(parts) >= 2 and not name.startswith("t.") and parts[1] in SIGHT_GATED_CONS


NOT_TRAINED = {}   # why -> the knobs kept out of this run's searches (ship_config.py FROZEN); in the summary, so nobody reads their live values as tuned here


def not_searched(name):
    """The one filter of every search: the sight list, and the weights of a road this round's game does not have (frozen at the live value)."""
    if sight_gated(name):
        SIGHT_SKIPPED.append(name)
        return True
    why = shipcfg.frozen(name)
    if why:
        NOT_TRAINED.setdefault(why, set()).add(name)
    return bool(why)


def all_knobs():
    """Every knob a class row can carry, each with its candidate values INSIDE its valid range. From the simulator's --list-uses."""
    txt = text_run("list-uses", [A.bin, "--list-uses"])
    knobs, seen, gates, pieces = [], set(), 0, {}
    if txt.count("\nUSE ") < 50 or "\nFAMILY " not in txt:
        raise RuntimeError("--list-uses printed no catalogue (a simulator without the class-tuning surface?)")
    for line in txt.splitlines():
        p = line.split()
        if p and p[0] == "PIECE":
            pieces[(int(p[1]), int(p[2]))] = [(float(p[4 + 2 * i]), float(p[5 + 2 * i])) for i in range(int(p[3]))]
    for line in txt.splitlines():
        p = line.split()
        if len(p) == 10 and p[0] == "USE":
            f, fn, c, cn, kind, a, b, fl, w = int(p[1]), p[2], int(p[3]), p[4], p[5], float(p[6]), float(p[7]), float(p[8]), float(p[9])
            if (f, c) in seen:
                continue
            seen.add((f, c))
            name, pre = "%s.%s" % (fn, cn), "{c}:%d.%d." % (f, c)
            if not_searched(name):
                continue
            def add(suffix, param, shared, vals, meta):
                if uniq(vals, shared):
                    knobs.append((name + suffix, pre + param + "={v}", shared, uniq(vals, shared)))
                    KNOB_META[name + suffix] = meta
            if kind == "Bin":
                if {a, b} <= {0.0, 1.0}:
                    gates += 1   # a pure 0 / 1 gate is a rule
                else:
                    for suffix, param, v in ((".lo", "a", a), (".hi", "b", b)):
                        if v > 1.0:      # a boost: never under 1
                            add(suffix, param, v, [1.0, 1.0 + 0.5 * (v - 1.0), 1.0 + 1.5 * (v - 1.0), 1.0 + 2.5 * (v - 1.0)], ("add", 1.0, INF, False))
                        elif 0.0 < v < 1.0:   # a damped level: never 0 (a veto), never over 1
                            add(suffix, param, v, [max(0.02, v * 0.5), v * 0.75, min(1.0, v * 1.33), min(1.0, v * 1.67)], ("mul", 0.02, 1.0, False))
            elif kind == "Piece":
                pts = pieces.get((f, c), [])
                top = max([1.0] + [y for _, y in pts])
                for i, (x, y) in enumerate(pts):
                    if y > 0.0:          # a point at 0 is a veto and stays one; no other point may reach 0
                        add(".y%d" % i, "py%d" % i, y, [min(top, max(0.02, y + s)) for s in (-0.3, -0.15, 0.15, 0.3)], ("add", 0.02, top, False))
                    if 0 < i < len(pts) - 1:   # an interior point's x, a quarter of the way to either neighbour (the order is kept)
                        add(".x%d" % i, "px%d" % i, x, [x - 0.25 * (x - pts[i - 1][0]), x + 0.25 * (pts[i + 1][0] - x)], ("add", pts[i - 1][0], pts[i + 1][0], True))
            else:
                if kind == "Lin":
                    add(".a", "a", a, [a * k for k in (0.5, 0.75, 1.33, 2.0)], ("mul", -INF, INF, False))
                    add(".b", "b", b, [max(min(b, 0.0), b + s) for s in (-0.2, -0.1, 0.1, 0.2)], ("add", min(b, 0.0), INF, False))   # an offset is never pushed under 0
                elif kind == "Logi":
                    add(".a", "a", a, [a * k for k in (0.5, 0.75, 1.33, 2.0)], ("mul", -INF, INF, False))
                    add(".b", "b", b, logi_mid(b, (0.6, 0.8, 1.25, 1.6), (-0.1, -0.05, 0.05, 0.1, 0.2)), ("mul", -INF, INF, False) if abs(b) >= 0.2 else ("add", -INF, -0.02, False) if b < 0.0 else ("add", 0.02, INF, False))
                else:   # Pow / Inv: the exponent, always > 0
                    add(".a", "a", a, [a * k for k in (0.5, 0.75, 1.33, 2.0)], ("mul", -INF, INF, False))
                if fl > 0.0:
                    add(".floor", "floor", fl, [max(0.01, fl * 0.5), min(1.0, fl * 1.5)], ("mul", 0.01, 1.0, False))
            if kind != "Bin" and w > 0.0:
                add(".w", "w", w, [w * k for k in (0.5, 0.75, 1.5, 2.0)], ("mul", -INF, INF, False))   # the consideration's exponent for this class (inert on a gate or a boost: the liveness screen drops it)
            if (fn, cn) == ("equip", "melee_dist") and ("equip.ranged_dist.b") in KNOB_META and kind == "Logi":
                # BATCH 3 (iaus-sim-v2.md 35): the posture EDGE as ONE knob, both midpoints at once (sim alias equip.crossover; written as the
                # two SetCurveParam lines). A single midpoint moves the crossover only half way, so coordinate descent cannot reach a far edge.
                knobs.append(("equip.crossover", "{c}:equip.crossover={v}", b, [round(b * k, 5) for k in (0.25, 0.35, 0.5, 0.75, 1.33)]))
                KNOB_META["equip.crossover"] = ("mul", 0.02, 1.0, False)
        elif len(p) == 4 and p[0] == "FAMILY" and float(p[3]) > 0.0 and p[2] not in ("use_scroll", "equip") and not not_searched("family." + p[2]):
            knobs.append(("family." + p[2], "{c}:family.%s={v}" % p[1], 1.0, [0.75, 0.87, 1.15, 1.33]))   # the class's multiplier on a whole family: small on purpose (the class card)
            KNOB_META["family." + p[2]] = ("mul", -INF, INF, False)
    return knobs, gates


KNOB_META = {}   # name -> (mode "mul" | "add", lo, hi, strict): how all_knobs moved the knob and its valid range; the edge stage widens inside it


def class_knobs(cls, knobs):
    out = list(knobs)
    if cls in KNIGHTS:
        out.append(("scalar.drinkHealthLine", "{c}:scalar.drinkHealthLine={v}", 0.34, [0.20, 0.25, 0.30, 0.40, 0.50]))
        KNOB_META["scalar.drinkHealthLine"] = ("add", 0.02, 0.98, False)
    if getattr(A, "knobs", None):   # --knobs: a scoped search (batch 3: the posture edge); every gate of RULE is unchanged
        out = [k for k in out if re.search(A.knobs, k[0])]
    if LIVE is not None:   # CA-1 (review F6 of 49baf7d5): a live class row is the start, the compiled value is offered back (knob_candidates, as shared knobs)
        out = [(n, tmpl) + tuple(knob_candidates(tmpl.format(c=cls, v=0).split("=")[0], sh, vals)) for n, tmpl, sh, vals in out]
        out = [k for k in out if k[3]]
    return out


# ── the acceptance path (one place: sweeps, re-judgements and re-confirmations all go through it) ────────────────────────────
def knight_floor(world, cls, curves, sets=None, report=False):
    """His guard under two or more foes HE taunted. With the taunt off there is no such blow: {"measured": False, "why": ...}, never a number (and no run, unless
    report: then guardAll, the share of ALL the blows on him that meet his guard, per config). A round WITH the taunt and an empty tally still stops (trap T7)."""
    taunt = shipcfg.is_on("taunt")
    if not taunt and not report:
        return {"measured": False, "why": "taunt off"}
    out = {} if taunt else {"measured": False, "why": "taunt off", "guardAll": {}}
    for cfg in shipcfg.pair():
        num = den = 0.0
        why, all_rows = [0.0] * (6 if shipcfg.STATE["mode"] == "legacy" else 7), []   # the 7th: guardBreak, free but his stamina is empty
        def one(seed):
            cmd = [A.bin, "--no-json", "--threads", "1", "--classes", cls, "--seed", str(seed), "--fights", "8", "--rating", "0", "--guard-why", "--baseline", "/dev/stdout"] + world_args(world) + CONFIGS[cfg]
            for c in curves:
                cmd += ["--curve", c]
            if sets:
                cmd += gear_round.sets_args(sets)
            return text_run("floor:" + json.dumps(cmd[1:]), cmd, world)
        for txt in list(POOL.map(one, range(1, CFG["floor_seeds"] + 1))):   # all seeds at once; a failed run raises here
            rows = {}
            for m in re.finditer(r"^%s\|([^|]+)\|(guard2%%|inc2/f|guardAll%%|inc/f|ung2[a-z]+%%)=([-0-9.e]+)" % re.escape(cls), txt, re.M):
                rows.setdefault(m.group(1), {})[m.group(2)] = float(m.group(3))
            all_rows += rows.values()
            for r in rows.values():
                n = r.get("inc2/f", 0.0)
                num += r.get("guard2%", 0.0) * n
                den += n
                for i, nm in enumerate(("ung2stagger%", "ung2rest%", "ung2hurt%", "ung2drink%", "ung2busy%", "ung2free%", "ung2pay%")[:len(why)]):
                    why[i] += r.get(nm, 0.0) * n
        if not taunt:
            blows = sum(r.get("inc/f", 0.0) for r in all_rows)
            out["guardAll"][cfg] = round(sum(max(0.0, r.get("guardAll%", 0.0)) * r.get("inc/f", 0.0) for r in all_rows) / blows, 1) if blows > 0.0 else None
            continue
        if not den > 0.0:   # no blow under two or more own-taunted foes in any fight: the tally measured nothing, and "nothing" must never read as a floor that holds
            raise RuntimeError("Knight floor: %s on %s (%s) has no blow under 2+ own-taunted foes in %d seeds: the tally is empty (wrong class, a broken taunt road, or a changed output format)" % (cls, world, cfg, CFG["floor_seeds"]))
        out[cfg] = round(num / den, 1)
        out[cfg + "_why"] = dict(zip(("staggered", "rest_after_hold", "hurt_drinks_first", "drinking", "mid_action", "free", "cannot_pay"), [round(x / den, 1) for x in why]))
    return out


def floor_fails(o, n, row, key, say):
    """The floor rule on two knight_floor reads (start, new): fills row[key/config], returns the failures (say(config, start, new) = the text). Not measured: said, no verdict."""
    if n.get("measured") is False:
        row[key] = "not measured: " + n["why"]
        return []
    out = []
    for g in shipcfg.pair():
        row["%s/%s" % (key, g)] = [o[g], n[g]]
        if n[g] < 60.0 and (o[g] >= 60.0 or n[g] < o[g] - 0.5):
            out.append(say(g, o[g], n[g]))
    return out


def judge(cls, kept, spec, train_d=None, forced=False, fresh0=4001, sets=None, base_sets=None, replace=None, fence=False):
    """Holdout, many-seed gates, cross-world confirmatory, Knight floor for ONE candidate (a --curve spec, or a --set string in `sets`)
    on top of the kept specs. Returns the row; row["accepted"] is the verdict. forced (smoke runs, re-judgements): every step is
    run and reported even after one fails, and the verdict is still the rule's.
    fence=True (the follow and spells stages, whose SCORE is the oracle gap / the spell regret): J is a fence, not the objective. The two
    lines that ask J to IMPROVE (holdout confirmed, the cross-world mean beats noise) ask instead that it is NOT WORSE; every gate, the
    as-shipped line and the Knight floor are unchanged."""
    cur = [k for k in kept if k != replace] + ([spec] if spec else [])   # replace: the edge stage moves an accepted value, never stacks two specs on one parameter
    row = {"class": cls, "spec": spec or sets, "accepted": False, "why": "", "steps": {}}
    fails = []
    hold = range(1001, 1001 + CFG["hold"])
    b, v = jmany([req(TW(), cls, TR(), kept, hold, base_sets), req(TW(), cls, TR(), cur, hold, sets)])
    hd, hse = paired(b, v)
    row["steps"]["holdout"] = [round(hd, 3), round(hse, 3)]
    if (worse(hd, hse) if fence else not hd > 1.5 * hse):
        fails.append("holdout: worse" if fence else "holdout: not confirmed")
    if fails and not forced:
        row["why"] = fails[0]
        return row
    # gates, on the train + holdout seeds (Q-gate-rule: many seeds)
    seeds = list(range(1, CFG["train"] + 1)) + list(hold)
    gated = moved_cells(cls)
    cfgs = shipcfg.names() if len(gated) > 1 else shipcfg.gates()
    reqs = [req(TW(), c, g, kept if x == 0 else cur, seeds, base_sets if x == 0 else sets) for c in gated for g in cfgs for x in (0, 1)]
    res = jmany(reqs)
    gate, party = {}, {}
    for i, (c, g) in enumerate([(c, g) for c in gated for g in cfgs]):
        d, se = paired(res[2 * i], res[2 * i + 1])
        gate["%s/%s" % (c, g)] = [round(d, 3), round(se, 3)]
        if worse(d, se, len(gated) > 1) or out_of_band(c, d, se):
            fails.append("gate: %s gets worse at %s (%+.2f, se %.2f)" % (c, g, d, se))
        for name, (pd, pse, bad) in party_rows(res[2 * i], res[2 * i + 1], len(gated) > 1).items():   # the party gate: the other followers' downs, the player's deaths
            party.setdefault("%s/%s" % (c, g), {})[name] = [round(pd, 4), round(pse, 4)]
            if bad:
                fails.append("party gate: %s raises %s at %s (%+.3f, se %.3f)" % (c, name, g, pd, pse))
    row["steps"]["gates"] = gate
    if party:
        row["steps"]["party"] = party
    if fails and not forced:
        row["why"] = fails[0]
        return row
    # cross-world confirmatory, fresh seeds
    fresh = range(fresh0, fresh0 + CFG["confirm"])
    target = cls if cls != "beta1" else None
    conf = {}
    for g in shipcfg.pair():
        ds = []
        for w in A.worlds:
            if target:
                b, v = jmany([req(w, target, g, kept, fresh, base_sets), req(w, target, g, cur, fresh, sets)])
                d, se = paired(b, v)
            else:   # a global: the mean over the cells
                res = jmany([req(w, c, g, kept if x == 0 else cur, fresh, base_sets if x == 0 else sets) for c in CELLS for x in (0, 1)])
                per = [[y[0] - x[0] for x, y in zip(res[2 * i], res[2 * i + 1])] for i in range(len(CELLS))]
                dd = [sum(col) / len(col) for col in zip(*per)]
                d = sum(dd) / len(dd)
                se = math.sqrt(sum((x - d) ** 2 for x in dd) / (len(dd) - 1) / len(dd)) if len(dd) > 1 else 0.0
            conf["%s/%s" % (w, g)] = [round(d, 3), round(se, 3)]
            ds.append((d, se))
            if g == TR() and worse(d, se):
                fails.append("cross-world: worse on %s (%+.2f, se %.2f)" % (w, d, se))
        md = sum(x[0] for x in ds) / len(ds)
        mse = math.sqrt(sum(x[1] ** 2 for x in ds)) / len(ds)
        conf["mean/" + g] = [round(md, 3), round(mse, 3)]
        if g == TR() and (worse(md, mse) if fence else not md > 2.0 * mse):
            fails.append("cross-world: the mean over the worlds does not beat noise (%+.2f, se %.2f)" % (md, mse))
        if g != TR() and (worse(md, mse) or out_of_band(cls, md, mse)):
            fails.append("cross-world: worse %s (%+.2f, se %.2f)" % ("as shipped" if g == "shipped" else "at %s" % g, md, mse))
    row["steps"]["cross_world"] = conf
    if fails and not forced:
        row["why"] = fails[0]
        return row
    if cls in KNIGHTS or cls in ("beta1", "melee"):   # the Knight line's floor (a T1 melee row and a global can move the Knight's fights too)
        fl = {}
        for kc in ([cls] if cls in KNIGHTS else ["knight"]):
            for w in A.worlds:
                o, n = knight_floor(w, kc, kept, base_sets), knight_floor(w, kc, cur, sets)
                fails += floor_fails(o, n, fl, "%s/%s" % (kc, w), lambda g, a, b: "Knight guard floor: %s on %s %s %.1f -> %.1f" % (kc, w, g, a, b))
        row["steps"]["knight_floor"] = fl
    row["accepted"] = not fails
    row["why"] = ("FENCE HOLDS: holdout, many-seed gates, cross-world on fresh seeds" if fence else "ACCEPTED: holdout, many-seed gates, cross-world on fresh seeds") if not fails else "; ".join(fails)
    if train_d is not None:
        row["train"] = train_d
    return row


def measure_worth(tab, world, seeds, curves=()):
    """A potion-worth table, measured once and reused ONLY while everything it was measured from is the same (the binary, the world's
    .sim.json, .combatmods.json, .gear.json and (under the foe rules) .attacks.json, the posture default it was given, the seeds and fights, the curves): the stamp beside it says what that was."""
    src = None if world == "builtin" else CACHE_DIR + world + ".sim.json"
    stamp = json.dumps(["bin:" + sha(A.bin)] + ([] if src is None else ["sim:" + sha(src), "mods:" + sha(CACHE_DIR + world + ".combatmods.json")] + gear_ident(world) + attacks_ident(world)) + (["posture:" + sha(posture_args()[1])] if posture_args() else [])
                       + [seeds, CFG["calib_fights"], sorted(curves)])
    if os.path.exists(tab) and os.path.exists(tab + ".inputs") and open(tab + ".inputs").read() == stamp:
        return
    log("measuring the potion worth of %s%s" % (world, " (its inputs changed: the table on disk is not reused)" if os.path.exists(tab) else ""))
    cmd = [sys.executable, os.path.join(HERE, "potion_worth.py"), "--bin", A.bin, "--seeds", str(seeds), "--fights", str(CFG["calib_fights"]), "--jobs", str(A.jobs), "--out", tab + ".tmp"] + posture_args()
    if src:
        cmd += ["--list", src]
    if curves:
        cmd += ["--curves", " ".join(curves)]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError("potion_worth.py failed: %s\n%s" % (" ".join(cmd), (r.stdout + r.stderr)[-600:]))
    os.replace(tab + ".tmp", tab)
    open(tab + ".inputs", "w").write(stamp)


# ── stages ───────────────────────────────────────────────────────────────────────────────────────────────────────────────────
def stage_prep():
    st = {"worlds": {}}
    hdr = open(os.path.join(HERE, "PotionWorth.h")).read()
    if hdr.count('{ "') < 20 and not A.builtin_worth:
        raise SystemExit("tools/iaus_sim/PotionWorth.h is not calibrated: run `tools/iaus_sim/potion_worth.py --bin %s --out <file> --header`, rebuild the simulator, start again" % A.bin)
    for w in A.worlds:
        if w == "builtin":
            if getattr(A, "followup", False):   # review F1 of cd978c55 (24.7 item 3: "the potion-worth tables are measured with U"): PotionWorth.h is in the OLD U's
                # units, so the round measures the built-in table again with its own wrapper (A.bin: the binary's sha256 and the round's flags, which the stamp keys on)
                measure_worth(A.builtin_worth, "builtin", CFG["calib_seeds"])
            st["worlds"][w] = "PotionWorth.h" if not A.builtin_worth else A.builtin_worth
            continue
        check_world(w, need_worth=False)   # the table is measured just below
        tab = os.path.join(A.out, "potworth-%s.txt" % w)
        measure_worth(tab, w, CFG["calib_seeds"] if w == TW() else CFG["list_calib_seeds"])   # the train world's table prices everything: the built-in world's seed count
        st["worlds"][w] = tab
    if TW() != "builtin" and "builtin" not in A.worlds and getattr(A, "followup", False):
        # D1 = D: the card is also READ on the built-in world (card_potion_gate's builtin_report); under --followup that world has no table until it is measured
        measure_worth(A.builtin_worth, "builtin", CFG["calib_seeds"])
        st["builtin_report_worth"] = A.builtin_worth
    chk = text_run("print-classes", [A.bin, "--print-classes"])
    st["school_circle_and_armor"] = {"mercenary_light": bool(re.search(r"T2 mercenary .* light", chk)), "warrior_heavy": bool(re.search(r"T2 warrior .* heavy", chk)),
                                     "archer_light": bool(re.search(r"T2 archer .* light", chk)), "thief_light": bool(re.search(r"T2 thief .* light", chk))}
    if not all(st["school_circle_and_armor"].values()):
        raise SystemExit("the armor model is not the class cards': %s" % st["school_circle_and_armor"])
    st["identity"] = {w: ident(w) for w in A.worlds}   # what every cached result of this run is keyed on
    SUMMARY["stages"]["prep"] = st
    log("prep: done %s" % st["identity"])


def stage_rejudge():
    rows = []
    for spec in A.rejudge.split():
        cls = spec.split(":")[0]
        train = range(1, CFG["train"] + 1)
        b, v = jmany([req(TW(), cls, TR(), [], train), req(TW(), cls, TR(), [spec], train)])
        d, se = paired(b, v)
        row = judge(cls, [], spec, train_d=[round(d, 3), round(se, 3)], forced=True, fresh0=8001)
        if not (d > 2.5 * se and d >= ACCEPT_MIN_J):
            row["accepted"] = False
            row["why"] = "train: does not beat noise under RULE (%+.2f, se %.2f); " % (d, se) + row["why"]
        if row["accepted"] and A.decisions == "auto":
            g = card_potion_gate(cls, [], [spec])
            row["card_potion"] = g
            if not g["ok"]:
                row["accepted"], row["why"] = False, "card / potion gate: " + "; ".join(g["fails"])
                auto_decision("class card", "rejudge %s" % spec, "rejected", row["why"], cls=cls, gate=g)
        rows.append(row)
        log("rejudge %s: %s" % (spec, row["why"]))
    SUMMARY["stages"]["rejudge"] = rows


RACE_Z = 3.0   # the racing bound (tune 2.11.1, coordinator 11-13 "drop a candidate once it is clearly behind")


def race(base_req, cand_reqs, seeds):
    """RACING (tune 2.11.1). A sweep's candidates are measured on growing prefixes of the train seeds (16, 32, 48, then all) instead of all
    seeds at once. After each look, candidate c (paired d_c, se_c against the sweep's base on that prefix) is DROPPED when its upper bound
    d_c + RACE_Z se_c is under the train bar's 0.15 J, or under the lower bound d_l - RACE_Z se_l of the look's leader. With RACE_Z = 3 the
    normal-approximation chance that a dropped candidate's full-seed d would have reached either line is under 0.14% per look and candidate
    (three looks: under 0.41%). Survivors, and so every value that can pass the train bar or lead the sweep, are measured on ALL the seeds,
    and the bar itself (d > 2.5 se, d >= 0.15) is applied to the full-seed numbers only: racing decides which candidates are worth the full
    seeds, never whether one is accepted. --no-race measures every candidate on every seed (the old driver, the proof's reference).
    Returns (base result on all seeds, [(result on all seeds or None, n seeds it was dropped at or len(seeds))])."""
    seeds = list(seeds)
    looks = [n for n in (16, 32, 48) if n < len(seeds)] if not A.no_race else []
    alive = list(range(len(cand_reqs)))
    dropped = {}
    for n in looks:
        sub = lambda r: r[:6] + (seeds[:n],)
        res = jmany([sub(base_req)] + [sub(cand_reqs[i]) for i in alive])
        st = {i: paired(res[0], r) for i, r in zip(alive, res[1:])}
        lead = max(alive, key=lambda i: st[i][0])
        lcb = st[lead][0] - RACE_Z * st[lead][1]
        keep = [i for i in alive if st[i][0] + RACE_Z * st[i][1] >= ACCEPT_MIN_J and (i == lead or st[i][0] + RACE_Z * st[i][1] >= lcb)]
        for i in alive:
            if i not in keep:
                dropped[i] = n
        alive = keep
        if not alive:
            break
    res = jmany([base_req] + [cand_reqs[i] for i in alive])
    full = dict(zip(alive, res[1:]))
    return res[0], [(full.get(i), dropped.get(i, len(seeds))) for i in range(len(cand_reqs))]


def search_class(cls, knobs):
    probe = range(1, CFG["probe_seeds"] + 1)
    train = range(1, CFG["train"] + 1)
    kn = class_knobs(cls, knobs)
    # THE COMBINED TABLE: a T1 row (melee / ranged / mage) is the companion in every other class's fights, so the T1 rows are searched
    # FIRST and their accepted values are part of every later class's baseline (`base`): a later value is found, gated and confirmed in
    # the world the final table will make, not in the shipped one. The joint stage then gates the whole final table once more.
    done_cls = SUMMARY["stages"].get("classes", {})
    base = [k for t in sorted(T1) if t != cls and done_cls.get(t, {}).get("complete") for k in done_cls[t]["kept"]]
    # LIVENESS: the two outermost values of every knob on a few seeds; a knob that changes no seed's J is dead for this class
    live, dead, carried = liveness(cls, kn, base, probe)
    log("classes %s: %d knobs, %d live, %d dead%s" % (cls, len(kn), len(live), len(dead), carried))
    # a value the rejudge stage accepted for this class is the starting table, and its knob is not searched again
    kept, rows, done = [r["spec"] for r in SUMMARY["stages"].get("rejudge", []) if r.get("accepted") and r["class"] == cls], [], set()
    for ps in range(CFG["passes"]):
        accepted_this_pass = False
        for sens, name, tmpl, shared, vals in live[:CFG["max_knobs"]]:
            if name in done or any(k.split("=")[0] == tmpl.format(c=cls, v=0).split("=")[0] for k in kept):
                continue   # a knob that took a value is not searched twice
            b0, rr = race(req(TW(), cls, TR(), base + kept, train), [req(TW(), cls, TR(), base + kept + [tmpl.format(c=cls, v=v)], train) for v in vals], train)
            raced = [(v, n) for (r, n), v in zip(rr, vals) if r is None]
            cands = sorted([(paired(b0, r) + (v,)) for (r, n), v in zip(rr, vals) if r is not None], key=lambda x: -x[0]) or [(-INF, 0.0, vals[0])]
            d, se, v = cands[0]
            spec = tmpl.format(c=cls, v=v)
            row = {"class": cls, "knob": name, "shared": shared, "best": v, "probe": round(sens, 3), "pass": ps + 1, "train": [round(d, 3), round(se, 3)],
                   "sweep": [[c[2], round(c[0], 3), round(c[1], 3)] for c in sorted(cands, key=lambda x: x[2]) if c[0] > -INF], "raced_out": raced, "accepted": False, "spec": spec}
            passed = d > 2.5 * se and d >= ACCEPT_MIN_J
            if passed or (CFG["force"] and not rows):   # a smoke run pushes its first sweep through every later step
                j = judge(cls, base + kept, spec, forced=not passed)
                row["steps"], row["why"] = j["steps"], j["why"]
                row["accepted"] = passed and j["accepted"]
                if not passed:
                    row["why"] = "train: does not beat noise (later steps were run for the smoke test only); " + j["why"]
                smoke_probe = CFG["force"] and not row["accepted"] and not any("card_potion" in r2 for r2 in rows)   # a smoke run exercises the gate on its first forced value too
                if (row["accepted"] or smoke_probe) and A.decisions == "auto":   # CLASS IDENTITY + POTIONS: the value in the table it joins, against the class's start table
                    g = card_potion_gate(cls, base, base + kept + [spec])
                    row["card_potion"] = g
                    if smoke_probe:
                        auto_decision("class card", "SMOKE %s %s -> %g" % (cls, name, v), "note", "SMOKE ONLY: the gate run on a value the train step did not accept, to exercise it: gate %s%s" % ("holds" if g["ok"] else "REJECTS", "" if g["ok"] else " (" + "; ".join(g["fails"]) + ")"), cls=cls, gate=g)
                    elif not g["ok"]:
                        row["accepted"], row["why"] = False, "card / potion gate: " + "; ".join(g["fails"])
                        auto_decision("class card", "%s %s -> %g" % (cls, name, v), "rejected", row["why"], cls=cls, gate=g)
            else:
                row["why"] = ("train: does not beat noise" if not d > 2.5 * se else "train: beats noise but under %g J" % ACCEPT_MIN_J) if d > -INF else "train: every value raced out (under the %g J bar or behind the leader at %g sigma)" % (ACCEPT_MIN_J, RACE_Z)
            if row["accepted"]:
                kept.append(spec)
                done.add(name)
                accepted_this_pass = True
            rows.append(row)
            emit_run(cls, "tune %s %s %s -> %s (%s; train %+.2f J, se %.2f)" % (cls, name, shared, v, "ACCEPTED" if row["accepted"] else "rejected", d, se), base + kept)
            log("classes %s pass %d  %-34s %-8g -> %-8g train %+.2f (se %.2f)  %s" % (cls, ps + 1, name, shared, v, d, se, row["why"][:140]))
            SUMMARY["stages"].setdefault("classes", {})[cls] = {"kept": kept, "base": base, "rows": rows, "live": [[n, round(x, 3)] for x, n, _, _, _ in live], "dead": [n for _, n, _, _, _ in dead], "complete": False}
            save_summary()
        if not accepted_this_pass:
            break   # a second pass only looks again after something changed
    out = {"kept": kept, "base": base, "rows": rows, "live": [[n, round(x, 3)] for x, n, _, _, _ in live], "dead": [n for _, n, _, _, _ in dead], "complete": True,
           "not_searched": [n for _, n, _, _, _ in live[CFG["max_knobs"]:]]}
    if kept and A.decisions == "auto":   # the accepted set as a whole against his card (each value was gated one at a time)
        g, dropped = final_card_check(cls, base, base, kept)
        for sp in dropped:
            for r in rows:
                if r["spec"] == sp and r["accepted"]:
                    r["accepted"], r["why"] = False, "card / potion gate on the whole set: " + "; ".join(g["fails"])
        auto_decision("class card", "class card read for %s" % cls, "rejected" if dropped else "accepted",
                      "accepted %s%s: every band of his card and the potion limits hold against his start table" % (" ".join(kept) or "none", ("; DROPPED by the whole-set gate: " + " ".join(dropped)) if dropped else ""), cls=cls, gate=g, dropped=dropped)
    if kept:   # what the accepted values change in his play, for the class-card read (informational: the card gate above decides)
        # The simulator writes a --baseline file only in single-seed mode (a --seeds run prints SEED lines and nothing else), so this read
        # was ALWAYS empty before batch 3 (found 11-13: every play_changes_natural of every run was []). One seed, 48 fights per cell.
        cw = card_world()   # the card's world (D1): the built-in one in a generalized round
        tag = "metrics1:" if cw == "builtin" else "metrics1@%s:" % cw
        cmd = [A.bin, "--no-json", "--threads", "2", "--classes", cls, "--seed", "1", "--fights", "48", "--rating", "0", "--baseline", "/dev/stdout"] + world_args(cw)
        for c in base:
            cmd += ["--curve", c]
        b = text_run(tag + cls + ":" + " ".join(base), list(cmd), cw)
        for c in kept:
            cmd += ["--curve", c]
        n = text_run(tag + cls + ":" + " ".join(base + kept), cmd, cw)
        pick = lambda t: {m.group(1): float(m.group(2)) for m in re.finditer(r"^%s\|natural\|([^=]+)=([-0-9.e]+)" % re.escape(cls), t, re.M)}
        ob, nb = pick(b), pick(n)
        ch = sorted(((abs(nb[k] - ob[k]) / (abs(ob[k]) + 1.0), k, ob[k], nb[k]) for k in ob if k in nb and abs(nb[k] - ob[k]) > 1e-9 and not k.startswith(("bstk.", "btype."))), reverse=True)[:12]   # bstk.* / btype.*: the stock bins and the per-type split (BUFF_STOCK's input), not play metrics
        out["play_changes_natural"] = [[k, o, w] for _, k, o, w in ch]
        if A.decisions == "ask":
            open_decision("class card read for %s" % cls, "accepted %s; the largest changes in his play are in summary.json stages.classes.%s.play_changes_natural: confirm none leaves his class card before writing" % (" ".join(kept), cls), cls=cls)
    # runbook open decision 7: many accepted values for one class, or a consideration weight at the edge of what was tried, say the shared
    # catalogue (not the class) is off: reported before anything is written
    edge = [r["spec"] for r in rows if r["accepted"] and r["knob"].endswith(".w") and (r["best"] >= 2.0 * r["shared"] - 1e-6 or r["best"] <= 0.5 * r["shared"] + 1e-6)]
    if len(kept) > 10:
        open_decision("%s took %d accepted values (more than 10)" % (cls, len(kept)), "a sign the shared catalogue, not the class, is off: report before writing any of %s" % " ".join(kept), cls=cls, kind="many values")
    if edge:
        open_decision("%s: a consideration weight accepted at the edge of the range tried (x2 or x0.5)" % cls, "%s: the best weight may lie outside what was searched, and so far from the catalogue's that the shared curve is in question" % " ".join(edge), cls=cls, kind="weight at edge")
    SUMMARY["stages"].setdefault("classes", {})[cls] = out
    save_summary()
    return out


# THE CARRY OF ORDER (sim-plan-1130 S1a item 5, cut 9). The liveness screen of a class (which knobs move his J at all, and how much) is
# written to the store by (class, behaviour id, context). A later round reads it as ORDER only: every gate still measures on its own binary.
#   same behaviour id AND same context (the base table, the probe seeds, the world's identity less the binary): a knob dead there is not
#     probed again (the same inputs on the same behaviour give the same J); the live ones are probed as always (their order is measured).
#   otherwise (another behaviour id, another base, another knob definition, or a carry whose probes read ANY row served from another
#     binary (fed_by, review-s1a F3: such a carry is never trusted as "same")): CARRY["sample"] of the carried dead list (at least 1, chosen
#     by name) is probed with the live ones; if ANY of them is live, every carried dead knob is probed. A knob the carry has never seen is
#     always probed. A POISONED reuse pair deletes the carry of its classes under both binaries' ids (Reuser.poison).
CARRY = {"sample": 1.0}   # 1.0 = EVERY carried dead knob is probed when the behaviour id or the context differs (coordinator 12-01 on review-s1a
                          # F5: a combat change wakes the few knobs of its mechanic, and a 10% sample missed each with p ~ 0.9). Lower it only with
                          # a measured miss rate.
REUSE_SEEN = threading.local()   # .srcs: a set jmany adds the source binaries of every row it served by alias to (None = not watched)


def liveness_scope(cls):
    """The reuse scope whose behaviour id keys a class's liveness screen: the probes play the train world (TW, the built-in one in a generalized
    round), the training configuration. Keyed on TW so a list screen is never keyed in, nor served from, the built-in scope (train-world plan 3.1)."""
    return storemod.scope_of(cls, TW(), TR())


def liveness_ctx(cls, base, probe, kn=()):
    """What a liveness screen depends on besides the binary: the base table, the probe seeds, the min_probe bar, the train world's identity,
    and every knob's definition as probed (review-s1a F4: name, template, first and last value; --list-uses feeds them and is in no witness)."""
    wid = ident(TW()).split("|", 1)
    defs = sorted([k[0], k[1], k[3][0], k[3][-1]] for k in kn)
    ctx = [cls, sorted(base), list(probe), CFG["min_probe"], wid[1] if len(wid) > 1 else "", defs]
    if LIVE is not None:   # CA-1 (review F6): a dead list measured on another live table is another table's (the identity carries the mode too)
        ctx.append("live:" + live_identity())
    return hashlib.sha256(json.dumps(ctx).encode()).hexdigest()[:16]


def liveness(cls, kn, base, probe):
    """-> (live [(sensitivity, name, tmpl, shared, vals)] most sensitive first, dead [...], a note for the log)."""
    bid = REUSER.bid(sha(A.bin), A.bin, liveness_scope(cls), "j") if REUSER else None
    ctx = liveness_ctx(cls, base, probe, kn)
    names = {k[0] for k in kn}
    rec = STORE.carry(cls) if bid else []
    same = next((r for r in rec if r[0] == bid and r[1] == ctx and not r[2].get("fed_by")), None)
    prev = same or (rec[0] if rec else None)
    carried_dead = sorted(set(prev[2]["dead"]) & names) if prev else []
    if same:
        skip, note = set(carried_dead), "; %d dead knob(s) carried (same behaviour id and context), not probed" % len(carried_dead)
    elif prev:
        pick = {n for n in carried_dead if int(hashlib.sha256(n.encode()).hexdigest()[:8], 16) % max(1, int(round(1.0 / CARRY["sample"]))) == 0} or set(carried_dead[:1])
        skip, note = set(carried_dead) - pick, "; carried dead list of behaviour id %s: %d of %d probed again" % (prev[0], len(pick), len(carried_dead))
    else:
        skip, note = set(), ""

    def probe_knobs(sub):
        reqs = [req(TW(), cls, TR(), base, probe)]
        for name, tmpl, shared, vals in sub:
            for v in (vals[0], vals[-1]):
                reqs.append(req(TW(), cls, TR(), base + [tmpl.format(c=cls, v=v)], probe))
        res = jmany(reqs)
        out = []
        for i, (name, tmpl, shared, vals) in enumerate(sub):
            best = 0.0
            for r in (res[1 + 2 * i], res[2 + 2 * i]):
                d = [y[0] - x[0] for x, y in zip(res[0], r)]
                if any(abs(x) > 1e-9 for x in d):
                    best = max(best, abs(sum(d) / len(d)), 1e-6)
            out.append((best, name, tmpl, shared, vals))
        return out

    REUSE_SEEN.srcs = set()
    try:
        got = probe_knobs([k for k in kn if k[0] not in skip])
        woke = [n for b, n, *_ in got if n in set(carried_dead) - skip and b > CFG["min_probe"]]
        if woke and not same:
            got += probe_knobs([k for k in kn if k[0] in skip])
            note += "; %s came alive: every carried dead knob probed again" % ",".join(woke)
            skip = set()
        fed = sorted(REUSE_SEEN.srcs)
    finally:
        REUSE_SEEN.srcs = None
    by = {g[1]: g for g in got}
    live, dead = [], []
    for name, tmpl, shared, vals in kn:
        g = by.get(name, (0.0, name, tmpl, shared, vals))
        (live if g[0] > CFG["min_probe"] else dead).append(g)
    live.sort(key=lambda x: -x[0])
    if bid:
        STORE.put_carry(cls, bid, ctx, {"live": [[n, round(x, 6)] for x, n, *_ in live], "dead": [n for _, n, *_ in dead], "probed": len(by), "skipped": sorted(skip), "fed_by": fed})
    return live, dead, note


def stage_classes():
    knobs, gates = all_knobs()
    SUMMARY["stages"]["knobs"] = {"count": len(knobs), "pure_gates_never_touched": gates, "unrateable": ["scalar.touchSpentSec (the lab opens no touch window)"],
                                  "fixed": ["School Circle: schoolPeak / schoolFloor / schoolShape / schoolMasteredBump"]}
    order = A.classes.split(",") if A.classes else gap_order()
    order = [c for c in sorted(T1) if c in order] + [c for c in order if c not in T1]   # the T1 rows first: their values are every later class's baseline
    for cls in order:   # what this stage is about to decide again is forgotten first, so a resumed run meets the same baselines as the first one
        SUMMARY["stages"].get("classes", {}).pop(cls, None)
    missing = [t for t in sorted(T1) if t not in order and not SUMMARY["stages"].get("classes", {}).get(t, {}).get("complete")]
    if missing and not A.smoke and LIVE is None:   # with --live the table's T1 rows are already in every fight
        raise SystemExit("--classes without %s: the T1 rows are searched first (their accepted values are every other class's baseline). Run them in this --out first, or include them." % ", ".join(missing))
    for cls in order:
        search_class(cls, knobs)


def gap_order():
    """The classes furthest from the class oracle first (the per-class gap of a small report run), else the fixed order."""
    try:
        path = os.path.join(A.out, "gap-run.json")
        if not os.path.exists(path):
            subprocess.run([A.bin, "--threads", str(A.jobs), "--classes", pooled("beta1"), "--fights", "4", "--class-oracle", "4", "--gap-scenarios", "2", "--label", "tune_driver gap order", "--json", path], capture_output=True, text=True)
        gaps = {g["class"]: g["gap"] for g in json.load(open(path)).get("class_gaps", []) if g.get("class") in CELLS}
        order = sorted(CELLS, key=lambda c: -gaps.get(c, 0.0))
        SUMMARY["stages"]["gap_order"] = [[c, gaps.get(c)] for c in order]
        return order
    except Exception as e:   # the order is a priority, never a result: fall back, and say so
        log("gap order unavailable (%s): the fixed order is used" % e)
        return CELLS


def cpp_line(spec):
    """The ClassCurves.cpp statement of an accepted --curve spec (pasted into SeedSearchedValues, with its evidence as a comment)."""
    txt = text_run("print-classes", [A.bin, "--print-classes"])
    slugs = [m.group(1) for m in re.finditer(r"^\s+T\d (\S+)", txt, re.M)]   # table order: rows 0..34, then the base cells 35..37
    cls, rest = spec.split(":", 1)
    path, val = rest.split("=")
    row = "t[%d /* %s */]" % (slugs.index(cls), cls)
    v = ("%s" % float(val)) + "f"
    if path.startswith("scalar."):
        return 'SetScalar(%s, "%s", %s);' % (row, path[7:], v)
    if path.startswith("family."):
        return "SetFamilyWeight(%s, static_cast<Family>(%s), %s);" % (row, path[7:], v)
    if path == "equip.crossover":   # the posture edge: both distance curves' midpoint (Family::Posture 8, Cons 35 ranged_dist / 36 melee_dist)
        return "\n".join('SetCurveParam(%s, static_cast<Family>(8), static_cast<Cons>(%d), sh.curve[%d], "b", %s);' % (row, k, k, v) for k in (35, 36))
    f, c, param = path.split(".")
    if param == "w":
        return "SetWeight(%s, static_cast<Family>(%s), static_cast<Cons>(%s), %s);" % (row, f, c, v)
    return 'SetCurveParam(%s, static_cast<Family>(%s), static_cast<Cons>(%s), sh.curve[%s], "%s", %s);' % (row, f, c, c, param, v)


def final_curves(with_withheld=False):
    """THE ONE READER of the run's accepted class values (classes, rejudge, the gap stage's (a) search), in acceptance order. A value the
    recalib stage WITHHELD (summary.json withheld) is not part of the table: every stage that reads "the final table", the joint gate
    and ship.table see the table without it. with_withheld=True is the recalib stage's own view (it re-judges every accepted value).
    --revalidate (CA-1): the live table's class rows ARE the table under question (the wrapper then carries no live value, so the joint
    plays them against the compiled table in this round); no search stage runs with it (check_start)."""
    if revalidating():
        return livetab.combat_args(LIVE)[0]
    out = []
    for cls, r in SUMMARY["stages"].get("classes", {}).items():
        out += r.get("kept", [])
    # ONE VALUE PER KNOB. The rejudge stage and the classes stage can both accept a value for the same knob of one class (the default
    # rejudge spec warrior:6.32.b is also a classes knob). The classes stage searched the knob's whole range after it, so ITS value is the
    # table's and the rejudged one is dropped. The gap stage's search never takes a knob the table already holds (gap_search `taken`),
    # and a value it does hold for a taken knob (an older summary) is dropped the same way.
    have = {k.split("=")[0] for k in out}
    for r in SUMMARY["stages"].get("rejudge", []):
        if r.get("accepted") and r["spec"].split("=")[0] not in have:
            out.append(r["spec"])
            have.add(r["spec"].split("=")[0])
    for cls, v in SUMMARY["stages"].get("gap", {}).get("kept", {}).items():   # the gap stage's (a) search
        for k in v:
            if k.split("=")[0] not in have:
                out.append(k)
                have.add(k.split("=")[0])
    for cls, v in SUMMARY["stages"].get("follow", {}).get("kept", {}).items():   # the follow stage (the gap is the score)
        for k in v:
            if k.split("=")[0] not in have:
                out.append(k)
                have.add(k.split("=")[0])
    if not with_withheld:
        wh = set(SUMMARY.get("withheld", []))
        out = [k for k in out if k not in wh]
    return out


SHIP_MODE = "game"   # MFO-B1103: the one mode whose numbers may ship. live/run_round.py round_delta says the same of a finished round


def wrong_mode():
    """"" when this round's fights played every switch as the game ships it, else why nothing it found ships. The mode is the one its summary RECORDS: a finished round is read
    again in another process (live/gen_class_files.py), whose own mode says nothing of it. A summary that names its binary and no mode is from before the ship table: the lab's.
    A round that moved a switch (--ship-set) or went on although the tree had moved from its binary's game (--ship-accept) runs and reports, and ships nothing either."""
    cfg = SUMMARY.get("config")
    m = shipcfg.STATE["mode"] if cfg is None else (cfg.get("ship") or {}).get("mode") or ("legacy" if cfg.get("bin_sha") else SHIP_MODE)
    if m != SHIP_MODE:
        return "played under --ship %s: only a --ship %s round ships its values" % (m, SHIP_MODE)
    rec = shipcfg.STATE if cfg is None else cfg.get("ship") or {}
    if rec.get("set"):
        return "played with --ship-set %s: another game than the one that ships, so the round is a report" % rec["set"]
    if rec.get("accepted"):
        return "played with --ship-accept: the tree had moved from this simulator's game (%s), so the round is a report" % rec["accepted"][0]
    return ""


def ship_state():
    """summary.json ship: the table and the shared values (sets) ship only when the joint gate PASSED on exactly the final table (final_curves():
    the accepted values less the withheld ones) WITH exactly the accepted shared values (final_sets(): driver P4). Both or neither: the joint gate
    graded them together. A joint that did not run, failed, or graded another table (the gap search's whole-set drop; a value recalib
    withheld AFTER the joint graded the larger table) leaves ship.table empty and needs_joint_rerun says why. A passing joint on the
    reduced table clears it (backlog 2026-11-19: the flag stayed set because the withheld list alone kept it)."""
    j = SUMMARY["stages"].get("joint", {}).get("verdict", "")
    fin, wh, jt, fs = final_curves(), SUMMARY.get("withheld", []), SUMMARY["stages"].get("joint", {}), final_sets()
    whole = SUMMARY["stages"].get("posturecheck", {}).get("whole", [])
    need = "posture check: the cells of %s lose together under the vanilla stagger rules (posture=off)" % ", ".join(whole) if whole else \
        "" if j == "PASS" and jt.get("table") == fin and jt.get("sets") == fs else (
        "joint gate: %s" % (j or "not run") if j != "PASS" else
        "recalib withheld %d value(s) after the joint gate graded the larger table: re-run the joint stage on the table without them" % len(wh) if wh and set(jt.get("table", [])) == set(fin) | set(wh) else
        "the joint gate graded a different table than the final one (%d vs %d values): re-run the joint stage" % (len(jt.get("table", [])), len(fin)) if jt.get("table") != fin else
        "the joint gate graded other shared values (%s) than the accepted ones (%s): re-run the joint stage" % (jt.get("sets") or "none", fs or "none"))
    foes = foeways_need(fin, fs)
    need = wrong_mode() or need or foes
    gear = gear_sets()
    out = {"table": fin if not need else [], "withheld": wh, "joint": j or "not run", "needs_joint_rerun": need, "sets": fs.split(",") if fs and not need else [],
           "note": "ship.table and ship.sets (the shared spells / worth values) are non-empty only when the joint gate PASSED on exactly this table (the accepted values less the withheld ones) with exactly these shared values; otherwise both are empty and needs_joint_rerun says why"}
    if "gear" in SUMMARY["stages"]:   # EQ-4: the gear table is a result, never part of what goes into the live files
        out["gear"] = {"values": gear, "file": os.path.join(A.out, "gear.txt") if gear else None, "verdict": SUMMARY["stages"]["gear"].get("verdict"), "in_live_files": False, "why_not": gear_round.NOT_SHIPPED, "report_only": wrong_mode()}
    if LIVE is not None:   # CA-1: the base this round measured its delta on (live/table.py apply refuses any other)
        out["live_base"] = livetab.sha(LIVE)
    if revalidating():   # the joint graded the live table itself against the compiled one: a verdict, never a delta
        out["revalidate"] = {"verdict": j or "not run", "failing_cells": SUMMARY["stages"].get("joint", {}).get("failing_cells", [])}
        if j == "PASS" and foes:   # the live table loses to the compiled one against one behaviour of the foes
            fw = SUMMARY["stages"].get("foeways", {})   # MFO-B1252: a held-out behaviour never chooses rows, so only a played one names cells
            out["revalidate"] = {"verdict": foes, "failing_cells": sorted({c for y, c in fw.get("bad", []) if not fw["behaviours"][y]["held_out"]})}
            if not out["revalidate"]["failing_cells"] and (fw.get("bad") or fw.get("whole") or fw.get("lists")):
                out["revalidate"]["whole_table"] = True   # refused, and there is no row anybody may pick by it (live/run_round.py round_delta)
        out["table"], out["sets"] = [], []
        out["note"] = "--revalidate ships nothing: the joint graded the live table against the compiled one in this round (revalidate.verdict)"
    return out


def stage_joint():
    """THE WHOLE FINAL TABLE against the shipped one, once more, on every cell: the values were accepted one at a time, each in the
    table that existed when it was searched. On the 128 train + holdout seeds, at
    the default roads, with stealth off and as shipped: no cell may be worse (the all-cells-at-once bar), no pooled mean may be worse. And
    each T1 value is left out in turn, on the cells it can move (moved_cells): the table without it must not be better than the table with it.
    IN EVERY CHECK HERE THE MEASURED FOLLOWER ALONE PLAYS THE FINAL TABLE; his companions, the player among them, play the base arm's (BASE_ENDS). whole_party is the one report that
    gives the final table to all of them.
    EVERY GATE HERE PLAYS EXACTLY WHAT SHIPS (final_sets()). A gear table the round kept does not ship (gear_round.py NOT_SHIPPED), so it is in no gate: it could hide a potion value
    that fails without it, or refuse a good one by itself. The potions on followers dressed by it are played once more as a report (with_gear)."""
    curves, fsets = final_curves(), final_sets()   # THE WHOLE SHIPPED TABLE (choice review R2): the class rows AND the accepted shared values (spells, worth) are graded together
    st = {"table": curves, "sets": fsets, "cells": {}, "pooled": {}, "leave_one_out": [], "verdict": "no accepted value: nothing to gate"}
    if curves or fsets:
        seeds = list(range(1, CFG["train"] + 1)) + list(range(1001, 1001 + CFG["hold"]))
        fails = []

        def table_vs(a, b, a_sets=fsets, who=None):   # per cell and config, and pooled over the cells (who, default all): b - a. b is always played with the accepted shared values
            who = who or cells()
            res = jmany([req(TW(), c, g, x, seeds, sets=xs) for c in who for g in CONFIGS for x, xs in ((a, a_sets), (b, fsets))])
            per, pooled, i = {}, {}, 0
            for c in who:
                for g in CONFIGS:
                    per["%s/%s" % (c, g)] = paired(res[i], res[i + 1])
                    pooled.setdefault(g, []).append([y[0] - x[0] for x, y in zip(res[i], res[i + 1])])
                    i += 2
            out = {}
            for g in CONFIGS:
                dd = [sum(col) / len(col) for col in zip(*pooled[g])]
                d = sum(dd) / len(dd)
                out[g] = (d, math.sqrt(sum((x - d) ** 2 for x in dd) / (len(dd) - 1) / len(dd)) if len(dd) > 1 else 0.0)
            return per, out
        per, pooled = table_vs([], curves, None)   # the shipped table has no accepted shared value
        for k, (d, se) in per.items():
            st["cells"][k] = [round(d, 3), round(se, 3)]
            if worse(d, se, True) or out_of_band(k.split("/")[0], d, se):
                fails.append("%s worse (%+.2f, se %.2f)" % (k, d, se))
        for g, (d, se) in pooled.items():
            st["pooled"][g] = [round(d, 3), round(se, 3)]
            if worse(d, se):
                fails.append("the %d-cell mean is worse at %s (%+.2f, se %.2f)" % (len(cells()), g, d, se))
        for spec in [c for c in curves if c.split(":")[0] in T1]:
            who = [c for c in moved_cells(spec.split(":")[0]) if c in cells()]
            if not who:   # no cell of this run plays the class
                continue
            _, lo = table_vs([c for c in curves if c != spec], curves, who=who)
            st["leave_one_out"].append({"spec": spec, "cells": who, "contribution": {g: [round(d, 3), round(se, 3)] for g, (d, se) in lo.items()}})
            for g, (d, se) in lo.items():
                if worse(d, se):
                    fails.append("T1 value %s makes the final table worse at %s (%+.2f, se %.2f over the %d cells)" % (spec, g, d, se, len(who)))
        if A.decisions == "auto":   # CLASS IDENTITY + POTIONS of every cell in the final table, against the shipped one
            st["card_potion"] = {}
            for c in cells():
                g = card_potion_gate(c, [], curves, fsets)
                st["card_potion"][c] = g
                fails += ["%s: %s" % (c, f) for f in g["fails"]]
        ho = held_out_check([], curves, cells(), None, fsets)   # THE HONEST FINAL CHECK (choice review R3): start against final, places and books no search saw, seeds nothing read
        st["held_out"] = ho
        if not ho["ok"]:
            fails.append("held-out places and books, the whole table against the shipped one: " + ho["why"])
        if gear_sets() and fsets and not revalidating():   # EQ-4: a report, never a gate
            both = ",".join(spell_sets() + gear_sets() + worth_sets())
            st["with_gear"] = dict(held_out_check([], curves, cells(), None, both), sets=both, note="a REPORT, never a gate: the round's shared values on followers dressed by its gear table, which does not ship")
        if mates_base():   # MFO-B1156: every gate moves the measured follower alone; in the game every follower gets the values. A report, never a gate
            whole = ",".join(x for x in (fsets, "gearrun.mates=same") if x)
            st["whole_party"] = dict(held_out_check([], curves, cells(), None, whole), sets=whole, note="a REPORT, never a gate: the whole party on the final values")
        if getattr(A, "oracle_gate", False):   # CA-1, marth 12-15 "every round is always against oracles": the class oracle on the whole table
            og = oracle_gate_check([], curves, cells(), None, fsets)
            st["oracle"] = og
            if not og["ok"]:
                fails.append("oracle gate: " + og["why"])
        if revalidating():   # the cells a failing revalidation names (their rows are what table.py remove takes out of the seed)
            st["failing_cells"] = sorted({c for c in cells() if any(f.startswith(c + "/") or f.startswith(c + ":") or f.startswith(c + " ") for f in fails)}
                                         | set(st.get("oracle", {}).get("bad", [])) | set(st.get("oracle", {}).get("rising", [])) | {c for c, v in ho.get("cells", {}).items() if worse(v[0], v[1], True)})
        st["verdict"] = "PASS" if not fails else "FAIL: " + "; ".join(fails)
        log("joint: %d values, pooled %s  %s" % (len(curves), arms_text(pooled.get), st["verdict"]))
        if fails:
            open_decision("JOINT GATE FAILED: the final table as a whole", "write NO value from this run: %s" % "; ".join(fails), kind="joint", verdict="rejected")
    SUMMARY["stages"]["joint"] = st


EDGE_MUL = {"up": (3.0, 4.0), "down": (0.35, 0.25)}   # marth 11-12 "Widen to x4 / x0.25" (the classes stage tried x0.5 .. x2)
EDGE_ADD = (2.0, 4.0)                                 # an additive knob: 2 and 4 times its largest step in the edge's direction


def edge_of(name, shared, tried, best):
    """'up' / 'down' when the accepted value is the outermost value tried on that side of the shared one, else None."""
    mode = KNOB_META.get(name, ("add",))[0]
    pos = (lambda v: v / shared) if mode == "mul" and shared != 0.0 else (lambda v: v)
    xs = [pos(v) for v in tried] + [pos(shared)]
    if pos(best) >= max(xs) - 1e-9 and pos(best) > pos(shared):
        return "up"
    if pos(best) <= min(xs) + 1e-9 and pos(best) < pos(shared):
        return "down"
    return None


def widen(name, shared, tried, side):
    """The values past the edge, INSIDE the knob's valid range (KNOB_META). [] = the edge is the valid limit: nothing to widen."""
    mode, lo, hi, strict = KNOB_META.get(name, ("add", -INF, INF, False))
    if mode == "mul" and shared != 0.0:
        vals = [shared * k for k in EDGE_MUL[side]]
    else:
        step = max([abs(v - shared) for v in tried if (v > shared) == (side == "up")] or [0.0])
        vals = [shared + (k * step if side == "up" else -k * step) for k in EDGE_ADD]
    out = []
    for v in vals:
        v = round(min(hi, max(lo, v)), 5)
        if strict and not lo < v < hi:
            continue
        if strict and v in (lo, hi):
            continue
        if all(abs(v - t) > 1e-6 for t in list(tried) + [shared] + out):
            out.append(v)
    # Batch 3 (marth 11-13, "only if small"): a multiplicative knob whose tried values already reach x0.25 / x4 of the shared value got
    # nothing past its edge here ("EDGE IS THE VALID LIMIT" for equip.crossover 0.1125 while its limit is 0.02). Keep only the values PAST
    # the outermost tried on this side, and with none, step on from that outermost value (x0.7 / x0.5 down, x1.4 / x2 up), inside the range.
    if mode == "mul" and shared != 0.0:
        side_t = [t for t in tried if (t / shared > 1.0) == (side == "up")]
        if side_t:
            outer = max(side_t, key=lambda t: abs(math.log(abs(t / shared))) if t / shared > 0 else INF)
            past = (lambda v: v / shared > outer / shared + 1e-9) if side == "up" else (lambda v: v / shared < outer / shared - 1e-9)
            out = [v for v in out if past(v)]
            if not out:
                for k in ((1.4, 2.0) if side == "up" else (0.7, 0.5)):
                    v = round(min(hi, max(lo, outer * k)), 5)
                    if past(v) and all(abs(v - x) > 1e-6 for x in out):
                        out.append(v)
    return out


def stage_edge():
    """marth 11-12 ("Widen to x4 / x0.25"): ONLY the knobs whose ACCEPTED value sits at the edge of the range the classes stage
    tried are searched again, past that edge (multiplicative knobs to x4 / x0.25 of the shared value, additive ones to 2 and 4
    times the largest step tried), inside each knob's valid range, under the same RULE, with the accepted value as the baseline
    (the new value REPLACES it). The table is never changed here: the edge value stays written; a widened value that passes every
    line of the rule is far from the shared curve by construction and becomes an OPEN DECISION with its evidence (never shipped)."""
    knobs, _ = all_knobs()
    train = range(1, CFG["train"] + 1)
    rows = [e for e in SUMMARY["stages"].get("edge", []) if scope() and e["class"] not in scope()]   # a scoped run keeps the other classes' rows
    for cls, r in SUMMARY["stages"].get("classes", {}).items():
        if not r.get("complete") or (scope() and cls not in scope()):
            continue
        meta = {n: (t, sh) for n, t, sh, _ in class_knobs(cls, knobs)}
        for row in [x for x in r["rows"] if x.get("accepted")]:
            tried = [c[0] for c in row["sweep"]]
            side = edge_of(row["knob"], row["shared"], tried, row["best"])
            if not side:
                continue
            tmpl, shared = meta[row["knob"]]
            vals = widen(row["knob"], shared, tried, side)
            e = {"class": cls, "knob": row["knob"], "shared": shared, "accepted": row["best"], "side": side, "widened": vals, "sweep": [], "verdict": ""}
            if not vals:
                e["verdict"] = "EDGE IS THE VALID LIMIT: nothing to widen; the accepted value stands"
            else:
                e["rounds"] = []
                for rnd in range(EDGE_ROUNDS if A.decisions == "auto" else 1):   # auto: a widened value that is accepted is widened again (bounded)
                    if rnd:
                        vals = widen(row["knob"], shared, tried, side)
                        if not vals:
                            e["verdict"] += "; the range's valid limit is reached"
                            break
                    base = r["base"] + r["kept"]
                    res = jmany([req(TW(), cls, TR(), base, train)] + [req(TW(), cls, TR(), [k for k in base if k != row["spec"]] + [tmpl.format(c=cls, v=v)], train) for v in vals])
                    cands = sorted(((paired(res[0], x) + (v,)) for x, v in zip(res[1:], vals)), key=lambda c: -c[0])
                    e["sweep"] += [[c[2], round(c[0], 3), round(c[1], 3)] for c in sorted(cands, key=lambda c: c[2])]
                    d, se, v = cands[0]
                    e["train"] = [round(d, 3), round(se, 3)]
                    passed = d > 2.5 * se and d >= ACCEPT_MIN_J
                    if passed or (CFG["force"] and not any("steps" in x for x in rows) and not rnd):   # a smoke run pushes its first widened sweep through the judge
                        spec = tmpl.format(c=cls, v=v)
                        j = judge(cls, base, spec, forced=not passed, replace=row["spec"])
                        j["accepted"] = passed and j["accepted"]
                        e["steps"], e["best"] = j["steps"], v
                        if j["accepted"] and A.decisions == "auto":
                            g = card_potion_gate(cls, r["base"], [k for k in base if k != row["spec"]] + [spec])
                            e["card_potion"] = g
                            if not g["ok"]:
                                j["accepted"], j["why"] = False, "card / potion gate: " + "; ".join(g["fails"])
                                auto_decision("edge", "%s %s %g -> %g (past the edge)" % (cls, row["knob"], row["best"], v), "rejected", j["why"], cls=cls, gate=g, train=e["train"], holdout=j["steps"]["holdout"])
                        if j["accepted"] and A.decisions == "auto":   # the wider value replaces the accepted one in the class's table
                            r["kept"] = [spec if k == row["spec"] else k for k in r["kept"]]
                            auto_decision("edge", "%s %s %g -> %g (past the edge)" % (cls, row["knob"], row["best"], v), "accepted",
                                          "shared %g, edge (%s) %g, widened %g: train %+.2f (se %.2f) over the previous value, holdout %+.2f, cross-world mean %+.2f (se %.2f); card and potion gates hold" % (shared, side, row["best"], v, d, se, j["steps"]["holdout"][0], j["steps"]["cross_world"]["mean/" + TR()][0], j["steps"]["cross_world"]["mean/" + TR()][1]),
                                          cls=cls, gate=e["card_potion"], round=rnd + 1)
                            row["spec"], row["best"] = spec, v
                            e["accepted_now"], e["verdict"] = v, "WIDER VALUE ACCEPTED (round %d): judge + card + potion gates hold; it replaces the edge value" % (rnd + 1)
                            tried = list(tried) + list(vals)
                            e["rounds"].append({"widened": vals, "best": v, "accepted": True})
                            side = edge_of(row["knob"], shared, tried, v)
                            if not side:
                                break
                            continue
                        if j["accepted"]:   # ask mode: reported, never shipped
                            e["verdict"] = "WIDER VALUE PASSES THE RULE: reported, never shipped (far from the shared curve)"
                            open_decision("%s %s: a value past the edge passes the rule" % (cls, row["knob"]), "shared %g, accepted (edge, %s) %g, widened %g: train %+.2f (se %.2f) over the accepted value, holdout %+.2f, cross-world mean %+.2f (se %.2f). Far from the shared curve: marth or the coordinator decides; the accepted %g stays written until then (summary.json stages.edge)"
                                          % (shared, side, row["best"], v, d, se, j["steps"]["holdout"][0], j["steps"]["cross_world"]["mean/" + TR()][0], j["steps"]["cross_world"]["mean/" + TR()][1], row["best"]), cls=cls)
                        else:
                            e["verdict"] = "the accepted %sedge value holds (%s: %s)" % ("(widened) " if rnd else "", "a wider value beat it on train only" if passed else "SMOKE: judged without a train pass", j["why"])
                    else:
                        e["verdict"] = "the accepted %sedge value holds (no wider value beats it: train %+.2f, se %.2f)" % ("(widened) " if rnd else "", d, se)
                    e["rounds"].append({"widened": vals, "best": v, "accepted": False})
                    break
            rows.append(e)
            log("edge %s %s %g (accepted %g, %s) widened %s: %s" % (cls, row["knob"], shared, row["best"], side, vals, e["verdict"]))
            SUMMARY["stages"]["edge"] = rows
            save_summary()
    SUMMARY["stages"]["edge"] = rows
    if not rows:
        log("edge: no accepted value sits at the edge of its range")


GLOBALS = [("t.momentum", 1.25, [1.0, 1.05, 1.1, 1.15, 1.2]), ("t.powerCd", 10.0, [5.0, 7.0]), ("t.postureMomentum", 1.5, [1.75, 2.0]),
           # NOT searched here (review F3 of 5749026a): t.waivedRangeX and t.bowRange. The lab knows both (Tune.h), but the game's tuning file has no entry
           # for them (iaus/Catalogue.cpp SetTuningScalar), so a found value could not be shipped. They stay fixed placeholders until native adds the names.
           # fix/field-1117b-choice placeholders: the cast time a fire-and-forget spell's effect is divided by, the health under which his own heal gets the dying boost
           ("t.spellCastSec", 1.5, [1.0, 2.0, 2.5]), ("t.dyingSelfHp", 0.25, [0.2, 0.3, 0.35]),
           # heal timing (native 11-17g, mirrored by the sim's `burst` switch since sim v4 slice 1): the ally's dying line, how many of his largest recent
           # burst count as dying, the urgency divisor. The three sampling windows (t.grossWindowSec, t.maxHitWindowSec, t.burstWindowSec) are sized from
           # the game's lap cadence (Core.h, principle 9) and are NOT searched: the lab samples every 133 ms whatever the party size.
           ("t.dyingAllyHp", 0.25, [0.2, 0.3, 0.35]), ("t.dyingHitsToDown", 1.2, [1.0, 1.5, 2.0]), ("t.urgencyHitsDiv", 3.0, [2.0, 4.0, 5.0])]


# ── the gap stage ────────────────────────────────────────────────────────────────────────────────────────────────────────────
# What an extended action of the oracle (Oracle.h Ext) corresponds to in the catalogue (None = no family), what road the game has for
# it (iaus-sim-v2.md section 25), and where the oracle's version is known to be MORE FAVOURABLE than the game's (class d, with the
# evidence). Edited only with a source; a label missing here is classified by the generic rule and says so.
EXT_FAMILY = {"ext:block": "block", "ext:bash": "bash", "ext:hide": "disengage", "ext:flee": "disengage", "ext:scroll": "use_scroll", "ext:to_player": "regroup",
              "ext:to_healer": "regroup", "ext:step_back": "give_ground", "ext:sprint_back": "back_off", "ext:get_sight": None, "ext:clear_line": None}
EXT_ROAD = {"ext:step_back": "no road today (section 25: PROVEN LIMIT; needs a Harbinger combat area centred on a point, tier A); GiveGround is lab-only",
            "ext:sprint_back": "a disengage of a class with the disengage flag, at a moment of his choosing (marth 11-17); the BackOff family (batch I, H3 run) where its gate allows, otherwise no road (section 25)",
            "ext:to_player": "ROAD EXISTS (Harbinger ch.24 CombatApproach): the Regroup family is built and never generated (Snapshot::regroupRoad, section 25.1)",
            "ext:to_healer": "ROAD EXISTS (Harbinger ch.24): the Regroup family is built and never generated (section 25.1)",
            "ext:get_sight": "ROAD EXISTS for casts only (apmf/OffenseApproach.cpp, ch.24); no IAUS family",
            "ext:clear_line": "no IAUS family (iaus-sim-v3.md 4.1, design note N4: a side step to a clear line of fire); the game only HOLDS a cast through a friend",
            "ext:scroll": "card S3 (the lab's --scroll-road), planned", "ext:bash": "a timed bash has no road (section 25: PROVEN LIMIT); the Bash family needs the leaf promote",
            "ext:block": "Harbinger held guard (batch S, Q-melee-1): the oracle raised the class's own guard where the generator's gate (a coming swing, the guard line) did not offer it", "ext:hide": "card G3 hide run (Disengage family, its class gate); not offered by the oracle since 11-17", "ext:flee": "card G3 flee (Disengage family, its 30% line); not offered by the oracle since 11-17"}
# EMPTY since the fix round of 11-17 (marth: "Bash/block cooldowns bind"): the oracle's guard IS the class's Block row (its hold, its rest, its
# cooldown) and its bash runs under Tuning::bashCooldownSec, both through the catalogue's own cooldown slots. A (d) row comes back here, with
# its evidence, the day an extended action is again better than the game's.
FIDELITY = {}
GAP_SEEDS0 = 6001   # a fresh range (1.., 1001.., 3001.., 4001.., 5001.., 8001.., 9001.. are used by the other stages)


def table_slice(cls, curves):
    """COST CUTS 3 and 4 (iaus-sim-v4.md 6.2): the part of the table a gap fight of `cls` can read. A --curve spec belongs to ONE class row,
    and a gap fight holds the subject and his T1 companions, so the other classes' values are left out of the command (and of its cache
    key). After class C accepts a value only C's gap fights run again (every cell's, when C is a T1 row); a class that took nothing and
    whose T1 rows did not move has the shipped table's key, and its "final" measurement is the shipped one, replayed."""
    own = set(T1) | {cls}
    return [k for k in curves if k.split(":", 1)[0] in own]


def gap_cmd(world, cls, curves, seed, subject_only=True, arm="both", sets=None, alts=(), hold=False):
    """arm "iaus": the same fights played by IAUS only (GAPIAUS lines; milliseconds). sets: a shared --set table. alts: --set lists priced on
    the same oracle decisions (SPELLFIGHT's extra columns). hold: the held-out places and books. Every oracle run prints the spell regret."""
    cmd = [hold_bin() if hold else A.bin, "--no-json", "--threads", "1", "--seed", str(seed), "--classes", cls, "--fights", "1", "--rating", "0",
           "--class-oracle", str(CFG["gap_nat"]), "--gap-scenarios", str(CFG["gap_scen"]), "--gap-dump"] + (["--oracle-subject-only"] if subject_only else []) + world_args(world)
    cmd += ["--gap-arm", "iaus"] if arm == "iaus" else ["--spell-regret"]
    if arm != "iaus":
        cmd += oracle_cut_args(cmd)   # only where the oracle runs: the IAUS arm's command and cache key do not move with them
    for c in table_slice(cls, curves):
        cmd += ["--curve", c]
    if sets:
        cmd += gear_round.sets_args(sets)
    for a in alts:
        cmd += ["--regret-alt", a]
    return cmd


def gapi_parse(txt, cls, seed):
    """The IAUS arm alone: {(seed, job): U}. A run with too few lines is an error, never a gap of 0."""
    out = {(seed, int(m.group(2))): float(m.group(3)) for m in re.finditer(r"^GAPIAUS %s (\S+) (\d+) ([-0-9.]+)$" % re.escape(cls), txt, re.M)}
    if len(out) < CFG["gap_nat"]:
        raise RuntimeError("IAUS-arm run of %s seed %d printed %d fights (%d natural expected):\n%s" % (cls, seed, len(out), CFG["gap_nat"], txt[-600:]))
    return out


def gapi_runs(tasks):
    """tasks: (world, cls, curves, seed, sets, hold) -> one {(seed, job): U} per task. Cached text runs, like gap_runs."""
    def one(t):
        w, cls, curves, seed, sets, hold = t
        cmd = gap_cmd(w, cls, curves, seed, True, "iaus", sets, (), hold)
        return gapi_parse(text_run("gapi:" + json.dumps(cmd[1:]), cmd, w, check=lambda x: gapi_parse(x, cls, seed)), cls, seed)
    return list(POOL.map(one, tasks))


def regret_parse(txt, cls, seed, nalt=0):
    """One oracle run's spell regret: per fight (seed, job) -> (cast decisions, regret U, [the alternates' regret U]); the cluster rows
    (iaus family, oracle family, cause) -> [n, n with a regret, regret U, n with a world number, epsW, epsX, epm]; the decision counts."""
    fights = {}
    for m in re.finditer(r"^SPELLFIGHT %s (\S+) (\d+) (\d+) ([-0-9.]+)((?: [-0-9.]+)*)$" % re.escape(cls), txt, re.M):
        alt = [float(x) for x in m.group(5).split()]
        if len(alt) != nalt:
            raise RuntimeError("regret run of %s seed %d: %d alternate column(s), %d expected" % (cls, seed, len(alt), nalt))
        fights[(seed, int(m.group(2)))] = (int(m.group(3)), float(m.group(4)), alt)
    if len(fights) < CFG["gap_nat"]:
        raise RuntimeError("regret run of %s seed %d printed %d SPELLFIGHT lines (%d natural expected): a simulator without --spell-regret?\n%s" % (cls, seed, len(fights), CFG["gap_nat"], txt[-600:]))
    rows = {}
    for m in re.finditer(r"^SPELLREG %s (\S+) (\S+) (\S+) (\d+) (\d+) ([-0-9.]+) (\d+) ([-0-9.]+) ([-0-9.]+) ([-0-9.]+)$" % re.escape(cls), txt, re.M):
        rows["|".join(m.group(1, 2, 3))] = [int(m.group(4)), int(m.group(5)), float(m.group(6)), int(m.group(7)), float(m.group(8)), float(m.group(9)), float(m.group(10))]
    dec = re.search(r"^SPELLDEC %s (\d+) (\d+) (\d+)$" % re.escape(cls), txt, re.M)
    return {"fights": fights, "rows": rows, "dec": [int(x) for x in dec.groups()] if dec else [0, 0, 0]}


def regret_runs(tasks):
    """tasks: (world, cls, curves, seed, sets, alts, hold) -> regret_parse per task. The run with no alternate and no --set is the gap
    stage's and the follow stage's own oracle run (one cache entry, three readers)."""
    def one(t):
        w, cls, curves, seed, sets, alts, hold = t
        cmd = gap_cmd(w, cls, curves, seed, True, "both", sets, alts, hold)
        return regret_parse(text_run("gap:" + json.dumps(cmd[1:]), cmd, w, check=lambda x: regret_parse(x, cls, seed, len(alts))), cls, seed, len(alts))
    return list(POOL.map(one, tasks))


def regret_table(parts):
    """The regret report of some runs of one class, merged: U per fight, the share of cast decisions with a regret, within / cross
    family, the cause split (share of the regret), and the world's own effect per cast second / per magicka shortfalls."""
    nf = sum(len(p["fights"]) for p in parts)
    rows, cast = {}, sum(p["dec"][1] for p in parts)
    for p in parts:
        for k, v in p["rows"].items():
            r = rows.setdefault(k, [0, 0, 0.0, 0, 0.0, 0.0, 0.0])
            for i in range(7):
                r[i] += v[i]
    tot = sum(r[2] for r in rows.values())
    cause = {c: 0.0 for c in ("fact", "weight", "gate", "hand", "sight")}
    within = cross = 0.0
    for k, r in rows.items():
        fi, fo, ca = k.split("|")
        if ca in cause:
            cause[ca] += r[2]
        if fi.rstrip("!") == fo:
            within += r[2]
        else:
            cross += r[2]
    ne = max(1, sum(r[3] for r in rows.values()))
    f = max(1, nf)
    return {"fights": nf, "cast_per_fight": round(cast / f, 2), "regret_u": round(tot / f, 4), "any_pct": round(100.0 * sum(r[1] for r in rows.values()) / max(1, cast), 1),
            "within": round(within / f, 4), "cross": round(cross / f, 4), "cause_pct": {c: round(100.0 * v / tot, 1) if tot > 0 else 0.0 for c, v in cause.items()},
            "eps_within_pct": round(100.0 * sum(r[4] for r in rows.values()) / ne, 1), "eps_cross_pct": round(100.0 * sum(r[5] for r in rows.values()) / ne, 1),
            "epm_pct": round(100.0 * sum(r[6] for r in rows.values()) / ne, 1),
            "top": [[k, r[0], round(r[2] / f, 4)] for k, r in sorted(rows.items(), key=lambda kv: -kv[1][2])[:6] if r[2] > 0]}


def gap_parse(txt, cls, seed):
    """One gap run's dump. A run that printed no GAPFIGHT line for its class is an ERROR (never read as a gap of 0)."""
    fights = [(m.group(1), int(m.group(2)), float(m.group(3)), float(m.group(4))) for m in re.finditer(r"^GAPFIGHT %s (\S+) (\d+) ([-0-9.]+) ([-0-9.]+)$" % re.escape(cls), txt, re.M)]
    if len(fights) < CFG["gap_nat"]:
        raise RuntimeError("gap run of %s seed %d printed %d fights (%d natural expected): a changed dump format or a failed pass:\n%s" % (cls, seed, len(fights), CFG["gap_nat"], txt[-600:]))
    sit = {m.group(1): (int(m.group(2)), float(m.group(3))) for m in re.finditer(r"^GAPSIT %s (\S+) (\d+) ([-0-9.]+)$" % re.escape(cls), txt, re.M)}
    # the divergences of the ORDER (strict road, iaus-sim-v4.md 23): "iaus order|oracle order|ranked or unpaired|situation", the same four fields
    orders = {m.group(1): (int(m.group(2)), float(m.group(3))) for m in re.finditer(r"^GAPORD %s (\S+) (\d+) ([-0-9.]+)$" % re.escape(cls), txt, re.M)}
    if set(orders) & set(sit):
        raise RuntimeError("gap run of %s seed %d: an order divergence has an action's key: %s" % (cls, seed, sorted(set(orders) & set(sit))[0]))
    sit.update(orders)
    gen = {m.group(1): int(m.group(2)) for m in re.finditer(r"^GAPGEN %s (\S+) (\d+)$" % re.escape(cls), txt, re.M)}
    dec = re.search(r"^GAPDEC %s (\d+)$" % re.escape(cls), txt, re.M)
    sh = re.search(r"^SHAPE %s pers\.O ([-0-9.]+) pers\.I ([-0-9.]+) shape\.I ([-0-9.]+) => (\S+)$" % re.escape(cls), txt, re.M)   # sim batch T2; None: a text without it (a binary before it)
    return {"fights": [(seed, j, k, ui, uo) for k, j, ui, uo in fights], "sit": sit, "gen": gen, "dec": int(dec.group(1)) if dec else 0,
            "shape": (float(sh.group(1)), float(sh.group(2)), float(sh.group(3)), sh.group(4)) if sh else None,
            "shape_bands": [(m.group(1), m.group(2), float(m.group(3)), float(m.group(4))) for m in re.finditer(r"^SHAPEBAND %s (\S+) card (\S+) iaus ([-0-9.]+) oracle ([-0-9.]+) credit [-0-9.]+$" % re.escape(cls), txt, re.M)]}


def gap_runs(tasks):
    """tasks: (world, cls, curves, seed, subject_only[, hold[, sets]]). All at once on the pool; each run is a cached text run (resumable)."""
    def one(t):
        w, cls, curves, seed, so = t[:5]
        cmd = gap_cmd(w, cls, curves, seed, so, hold=len(t) > 5 and t[5], sets=t[6] if len(t) > 6 else None)
        return gap_parse(text_run("gap:" + json.dumps(cmd[1:]), cmd, w, check=lambda t: gap_parse(t, cls, seed)), cls, seed)
    return list(POOL.map(one, tasks))


def mse(xs):
    n = len(xs)
    m = sum(xs) / n if n else 0.0
    return m, (math.sqrt(sum((x - m) ** 2 for x in xs) / (n - 1) / n) if n > 1 else 0.0)


def gap_merge(parts):
    out = {"fights": [], "sit": {}, "gen": {}, "dec": 0}
    for p in parts:
        out["fights"] += p["fights"]
        out["dec"] += p["dec"]
        for k, (n, du) in p["sit"].items():
            a = out["sit"].get(k, (0, 0.0))
            out["sit"][k] = (a[0] + n, a[1] + du)
        for k, n in p["gen"].items():
            out["gen"][k] = out["gen"].get(k, 0) + n
    return out


def classify(label_i, label_o, kind, gen):
    """(a) curve / weight, (b) missing consideration or input (a gate, a veto, a broken ruling), (c) missing behaviour (the oracle's
    action has no candidate IAUS ever generates for this class), (d) a modelling suspect (the oracle's version of the action is known
    to be more favourable than the game's: FIDELITY). Returns (class, why, families the (a) search may move)."""
    fi = label_i.rstrip("!")
    if label_o.startswith("order:"):   # a divergence of the order (GAPORD). No family of actions carries its weight: the families list is empty, gap_search never moves an action's knob for it
        if label_i.endswith(":refused"):
            return "b", "the pass ordered %s, which the caps, his class or trust forbid at that moment (a missing gate in the pass)" % label_i, []
        if kind == "unpaired":
            return "c", "no action of his was ever paired with that place (%s): the generator's pairing lacks it" % label_o, []
        return "a", "the pass ranked the oracle's order lower (%s / %s): a spot or hold weight" % (label_i, label_o), []
    if label_o in FIDELITY:
        return "d", FIDELITY[label_o], []
    if label_i.endswith("!"):
        return "b", "IAUS picked %s, which the class's rulings forbid at that moment (a missing gate in IAUS)" % fi, []
    if kind == "ext":
        fam = EXT_FAMILY.get(label_o, "?")
        road = EXT_ROAD.get(label_o, "not in the road table: classified by the generic rule")
        if fam and gen.get(fam, 0) > 0:
            return "b", "the %s family exists and was offered %d times in these fights, but its gate did not offer it here; road: %s" % (fam, gen[fam], road), []
        return "c", "IAUS never generates %s for this class (%s); road: %s" % (label_o, "no family" if not fam else "family %s offered 0 times" % fam, road), []
    if kind == "unranked":
        return "b", "IAUS generated %s and scored it under the floor or vetoed it (a veto, a gate or a missing consideration)" % label_o, []
    fams = sorted({f for f in (fi, label_o) if f not in ("idle",) and not f.startswith("ext:")})
    return "a", "%s: IAUS ranked the oracle's pick lower (%s)" % (kind, " / ".join(fams) or "the act floor"), fams


def class_gap(gap, rows):
    """The gap (a mean, U a fight) split over the classes by their share of the divergence cost, so the classes sum to it. No divergence
    (or a cost that sums to 0): all of it is `unseen`."""
    tot = sum(du for _, du in rows)
    if tot <= 0.0:
        return {"a": 0.0, "b": 0.0, "c": 0.0, "d": 0.0, "unseen": round(gap, 3)}
    out = {k: round(gap * sum(du for c, du in rows if c == k) / tot, 3) for k in "abcd"}
    top = max(out, key=lambda k: abs(out[k]))
    out[top] = round(out[top] + round(gap, 3) - sum(out.values()), 3)   # the rounding's crumb
    out["unseen"] = 0.0
    return out


# THE GAP SAMPLE RULE (sim-plan-1130 S1a item 4, cut 1; marth 11-30 on Q2, verbatim: "Yes, cap. But if its looking bad get a map seed refresh").
# The old rule grew a cell while se > max(0.5 U, |gap| / 4), a precision the gap fights never reach (1125: final se 1.2 to 2.0 U at 48 seeds,
# 49 of the gap stage's 62 hours spent growing cells to the cap). Now a cell's SAMPLE of fights grows only while a DECISION read from it is
# unsettled; the oracle inside each fight is untouched (unlimited tries, class-bound). One table, every number named:
GAP_SAMPLE = {
    "tune_reader": True,      # reader (i), the paired tuning change (final - shipped): marth 12-01 "Keep it precise" (review-s1a F7): ON, so the gap
                              # table's change column (summary tuning_change) is as precise as main's. It is a REPORT (no gate or search reads it),
                              # and measured on 1125's own gap runs it grows the stage to 114% (|d| <= 1 U) or 134% (|d| + 2 se <= 1 U) of main's
                              # seeds; False = decisions only ((ii), (iii)): 64% or less
    "tune_z": 2.0,            # reader (i) settled: clearly non-zero, |d| > 2 se ...
    "tune_zero_u": 1.0,       # ... or |d| <= 1 U
    "min_fights": 2,          # reader (iii): fewer fights than this have no se
    "bad_sd_u": 31.0,         # PLACEHOLDER: LOOKING BAD = high variance: the per-fight sd of the cell's gap over 31 U (about the 90th percentile of
                              # 1125's 60 cells at 12 seeds: p50 24, p90 31, max 40); or a reader is still unsettled AT THE CAP. (A top-10%-of-fights
                              # share of the variance was tried first: the gap is heavy-tailed everywhere and it flagged 56 of the 60 cells.)
    "refreshes": 1,           # PLACEHOLDER: map seed refreshes per cell. marth 12-01 "Add fresh maps on top" (review-s1a F1): a refresh ADDS a fresh
                              # block of first-look size to the seeds already run (a cell at the 48-seed cap ends with up to 48 + 12 = 60); the
                              # sample is never replaced, every reader reads ALL the seeds run, and the look after a refresh is compared with the
                              # look before it (all seeds), so the fresh block can never settle a cell on its own
    "refresh0": 6501,         # the fresh blocks: 6501.., 6601.., ... (6001.. is the first block; 7001.. the follow stage's fresh fights)
    "refresh_step": 100,
}


def gap_settled(fights_now, fights_prev, tune=None):
    """The gap sample rule's READERS for one sample. fights_now / fights_prev: gap_merge results of this look and of the look before
    (at the first look, of its first half). tune: (d, se) of the paired tuning change, or None when the two tables are one. -> [the
    readers still unsettled], empty = settled."""
    g = GAP_SAMPLE
    why = []
    if len(fights_now["fights"]) < g["min_fights"]:
        why.append("(iii) under %d fights" % g["min_fights"])
    if tune is not None and GAP_SAMPLE["tune_reader"]:
        d, se = tune
        if not (abs(d) > g["tune_z"] * se or abs(d) <= g["tune_zero_u"]):
            why.append("(i) tuning change %+.2f (se %.2f) neither beyond %g se nor inside +-%g U" % (d, se, g["tune_z"], g["tune_zero_u"]))
    if fights_prev is not None:
        fa, fb = a_families(fights_now)[0], a_families(fights_prev)[0]
        if set(fa) != set(fb):
            why.append("(ii) top (a) families moved: %s -> %s" % (",".join(fb) or "-", ",".join(fa) or "-"))
    return why


def gap_looks_bad(fights_now, unsettled, at_cap):
    """LOOKING BAD (marth's "map seed refresh"): a reader is unsettled AND (the sample is at the cap, or a few fights carry most of its
    variance). -> the reason, or None."""
    if not unsettled:
        return None
    if at_cap:
        return "still unsettled at the cap"
    d = [uo - ui for *_, ui, uo in fights_now["fights"]]
    if len(d) < 2:
        return None
    sd = mse(d)[1] * math.sqrt(len(d))
    if sd > GAP_SAMPLE["bad_sd_u"]:
        return "high variance: per-fight sd %.1f U over %g" % (sd, GAP_SAMPLE["bad_sd_u"])
    return None


def first_half(parts):
    return gap_merge(parts[:max(1, len(parts) // 2)])


def refresh_block(i):
    """The first seed of the i-th map seed refresh block (GAP_SAMPLE refresh0 + i x refresh_step)."""
    return GAP_SAMPLE["refresh0"] + GAP_SAMPLE["refresh_step"] * i


def sample_seeds(n, refreshed, step, first=GAP_SEEDS0):
    """ALL the seeds of a gap sample (marth 12-01 "Add fresh maps on top"): the first block grown to n, then every refresh block added on
    top (`step` seeds each). The one reader of a sample's seeds: gap_sample, follow_class, gap_search's re-measure."""
    return list(range(first, first + n)) + [sd for r in refreshed for sd in range(r["block"], r["block"] + r.get("seeds", step))]


def gap_sample(cells_, measure, tune_of, families_of=None):
    """THE SAMPLE LOOP of the gap rule, for every (world, class) cell at once. measure(tasks) -> {(cell, seed): {"final": run, "shipped": run}}
    for tasks [(cell, seed)]; tune_of(cell, seeds, data) -> (d, se) or None; families_of(cls, cells, seeds, data): class-pooled (now, prev)
    for reader (ii) (None: per cell). Returns ({cell: {"seeds": [..], "block": start, "looks": [...], "refreshed": [...], "settled": bool}}, data)."""
    g, step, cap = GAP_SAMPLE, CFG["gap_seeds"], CFG["gap_max_seeds"]
    st = {c: {"n": step, "looks": [], "refreshed": [], "prev": None, "done": False} for c in cells_}
    data = {}
    while True:
        tasks = [(c, s) for c, v in st.items() if not v["done"] for s in sample_seeds(v["n"], v["refreshed"], step) if (c, s) not in data]
        if tasks:
            data.update(measure(tasks))
        live = [c for c, v in st.items() if not v["done"]]
        if not live:
            break
        fam = families_of(live, st, data) if families_of else {}
        grow, fresh = [], []
        for c in live:
            v = st[c]
            seeds = sample_seeds(v["n"], v["refreshed"], step)
            parts = [data[(c, s)]["final"] for s in seeds]
            now = gap_merge(parts)
            prev = v["prev"] if v["prev"] is not None else first_half(parts)
            if c in fam:
                now_f, prev_f = fam[c]
            else:
                now_f, prev_f = now, prev
            why = gap_settled(now, None, tune_of(c, seeds, data))
            why += [w for w in gap_settled(now_f, prev_f) if w.startswith("(ii)")]
            bad = gap_looks_bad(now, why, len(seeds) >= cap)
            v["looks"].append({"block": GAP_SEEDS0, "seeds": len(seeds), "unsettled": why, "looks_bad": bad})
            v["prev"] = now
            if not why:
                v["done"], v["settled"] = True, True
            elif bad and len(v["refreshed"]) < g["refreshes"]:
                fresh.append((c, bad))
            elif len(seeds) < cap:
                grow.append((c, why))
            else:
                v["done"], v["settled"] = True, False
        for c, bad in fresh:   # a fresh seed block is ADDED on top of the seeds run (fresh places and fights), at the first look's size
            v = st[c]
            v["refreshed"].append({"block": refresh_block(len(v["refreshed"])), "seeds": step, "after": len(sample_seeds(v["n"], v["refreshed"], step)), "why": bad})
        for c, _ in grow:
            v = st[c]
            v["n"] += min(step, cap - len(sample_seeds(v["n"], v["refreshed"], step)))
        if grow:
            log("gap: %d cell(s) get more seeds (a reader is unsettled): %s" % (len(grow), "; ".join("%s->%d (%s)" % ("/".join(c), len(sample_seeds(st[c]["n"], st[c]["refreshed"], step)), " | ".join(w[:60] for w in why)) for c, why in grow)))
        if fresh:
            log("gap: %d cell(s) LOOK BAD: a map seed refresh ADDED on top (seeds %s): %s" % (len(fresh), ", ".join("%d.." % st[c]["refreshed"][-1]["block"] for c, _ in fresh), "; ".join("%s (%s)" % ("/".join(c), b) for c, b in fresh)))
    out = {}
    for c, v in st.items():
        out[c] = {"seeds": sample_seeds(v["n"], v["refreshed"], step), "block": GAP_SEEDS0, "looks": v["looks"], "refreshed": v["refreshed"], "settled": v.get("settled", False)}
        if not v.get("settled"):
            log("gap %s: UNSETTLED after the cap%s: %s" % ("/".join(c), " and %d map seed refresh(es)" % len(v["refreshed"]) if v["refreshed"] else "", " | ".join(v["looks"][-1]["unsettled"])))
    return out, data


def stage_gap():
    """THE FINAL ORACLE GAP (marth 11-12: "getting close to oracle should be a goal"; re-scope: the driver itself iterates through what
    needs it). Per class and world, on the shipped table and on the final table, the SAME fights (seeds 6001..) played by IAUS and by
    the class oracle planning for the subject only (--oracle-subject-only: his companions play IAUS in both arms, so the gap is his own).
    RULE of this stage (written before any of its results was read):
      size     12 seeds x (4 natural + 1 of each of his own named scenarios); a cell gets 12 more seeds, up to 48, only while a READER of it
               is unsettled (GAP_SAMPLE, S1a item 4): (ii) his top (a) families (what the (a) search reads), (iii) under 2 fights, and
               (i) the paired tuning change (GAP_SAMPLE tune_reader, on: marth 12-01 "Keep it precise"). A cell
               that LOOKS BAD (gap_looks_bad, or still unsettled at the cap) gets a map seed refresh: a fresh 12-seed block ADDED on top of
               the seeds run (marth 12-01; up to 60), read with them, at most GAP_SAMPLE refreshes.
               The shipped table is measured on the same seeds, so the tuning's effect is a PAIRED difference.
      classes  every divergence cluster of the subject (Oracle.h SitRec) is classified by `classify` (a / b / c / d) with its cost
               (the oracle's dU summed per fight: an ordering, not an additive share of the gap).
      (a)      the families of the (a) clusters that carry the most dU (up to 3 per class) drive a BOUNDED extra search: the class's live
               knobs of those families that took no value (up to 12, most sensitive first), at the MIDPOINTS between the shared value
               and each value already tried (inside the range: accepted under RULE like any sweep) and past the outermost ones
               (widen: a pass is an open decision, never shipped). An accepted value re-runs the joint gate and re-measures that gap.
      (b)-(d)  open decisions with their evidence; the ledger rows go to <out>/gap-ledger.md for the coordinator to paste."""
    old = SUMMARY["stages"].pop("gap", {})   # this stage's own earlier values are decided again (for the classes in scope; the others are kept)
    order = scope() or cells()
    keep = lambda part: {k: v for k, v in old.get(part, {}).items() if k.split("/")[0] not in order}
    if scope():
        SUMMARY["stages"]["gap"] = {"kept": keep("kept")}   # the other classes' accepted values stay in final_curves
    shipped, final, fsets = [], final_curves(), final_sets()   # the final arm is the table that ships: class rows and the accepted shared values (choice review R2)
    tables = {"shipped": shipped, "final": final}
    moved = bool(final or fsets)
    st = {"rule": stage_gap.__doc__[stage_gap.__doc__.index("RULE"):], "tables": {"final": final, "final_sets": fsets}, "cells": keep("cells"), "clusters": keep("clusters"), "kept": keep("kept"), "search": keep("search")}
    def measure(tasks):   # both tables on the same seeds (the tuning change is PAIRED); the shipped arm only when the tables differ
        tt = [(w, c, tables[t], sd, True, False, fsets if t == "final" else None) for (w, c), sd in tasks for t in ("shipped", "final") if t == "final" or moved]
        res = gap_runs(tt)
        out = {}
        for t, r in zip(tt, res):
            out.setdefault((t[0], t[1]), {}).setdefault(t[3], {})["final" if t[2] is final else "shipped"] = r   # identity, not equality: with no class value both tables are [] and the two arms differ by fsets alone
        return {(c, sd): v for c, per in out.items() for sd, v in per.items()}

    def tune_of(cell, seeds, dat):
        if not moved:
            return None
        df = {(sd, j): uo - ui for sd, j, _, ui, uo in gap_merge([dat[(cell, sd)]["final"] for sd in seeds])["fights"]}
        ds = {(sd, j): uo - ui for sd, j, _, ui, uo in gap_merge([dat[(cell, sd)]["shipped"] for sd in seeds])["fights"]}
        return mse([df[k] - ds[k] for k in df if k in ds]) if df else None

    def families_of(live, sts, dat):   # reader (ii) is the CLASS's top (a) families pooled over its worlds (what gap_search reads)
        out = {}
        for c in {cc for _, cc in live}:
            mine = [cell for cell in sts if cell[1] == c]
            sd_of = lambda cell: sample_seeds(sts[cell]["n"], sts[cell]["refreshed"], CFG["gap_seeds"])
            now = gap_merge([dat[(cell, sd)]["final"] for cell in mine for sd in sd_of(cell)])
            prev = gap_merge([sts[cell]["prev"] if sts[cell]["prev"] is not None else first_half([dat[(cell, sd)]["final"] for sd in sd_of(cell)]) for cell in mine])
            for cell in mine:
                out[cell] = (now, prev)
        return out

    sample, data0 = gap_sample([(w, c) for w in A.worlds for c in order], measure, tune_of, families_of)
    data = {(cell[0], cell[1], arm, sd): r for (cell, sd), v in data0.items() for arm, r in v.items()}
    nseeds = {cell: len(v["seeds"]) for cell, v in sample.items()}
    allf = gap_runs([("builtin", c, final, s, False, False, fsets) for c in order for s in range(GAP_SEEDS0, GAP_SEEDS0 + CFG["gap_seeds"])]) if "builtin" in A.worlds else []
    for c in order:
        pooled = []
        for w in A.worlds:
            n, sd = nseeds[(w, c)], sample[(w, c)]["seeds"]
            fin = gap_merge([data[(w, c, "final", s)] for s in sd])
            shp = gap_merge([data[(w, c, "shipped" if moved else "final", s)] for s in sd])
            df = {(s, j): uo - ui for s, j, _, ui, uo in fin["fights"]}
            ds = {(s, j): uo - ui for s, j, _, ui, uo in shp["fights"]}
            g, se = mse(list(df.values()))
            g0, se0 = mse(list(ds.values()))
            ch, chse = mse([df[k] - ds[k] for k in df if k in ds])
            nat = mse([uo - ui for _, _, k, ui, uo in fin["fights"] if k == "nat"])
            cell = {"gap": round(g, 3), "se": round(se, 3), "fights": len(df), "seeds": n, "nat_gap": round(nat[0], 3), "shipped_gap": round(g0, 3), "shipped_se": round(se0, 3),
                    "tuning_change": [round(ch, 3), round(chse, 3)], "iaus_u": round(mse([ui for *_, ui, _ in fin["fights"]])[0], 2), "oracle_u": round(mse([uo for *_, uo in fin["fights"]])[0], 2),
                    "decisions": fin["dec"], "seed_block": sample[(w, c)]["block"], "seed_list": sd, "settled": sample[(w, c)]["settled"],
                    "looks": [[lk["seeds"], lk["block"], lk["unsettled"], lk["looks_bad"]] for lk in sample[(w, c)]["looks"]], "refreshed": sample[(w, c)]["refreshed"]}
            if w == "builtin" and allf:
                af = gap_merge([r for r, cc in zip(allf, [c2 for c2 in order for _ in range(CFG["gap_seeds"])]) if cc == c])
                cell["all_followers_gap"] = [round(x, 3) for x in mse([uo - ui for *_, ui, uo in af["fights"]])]
            st["cells"]["%s/%s" % (c, w)] = cell
            pooled.append(fin)
            log("gap %s on %s: %+.2f (se %.2f, %d fights) shipped %+.2f, tuning %+.2f (se %.2f)" % (c, w, g, se, len(df), g0, ch, chse))
        # the divergences of the final table, pooled over the worlds, one row per (iaus pick, oracle pick, kind)
        allp = gap_merge(pooled)
        nf = max(1, len(allp["fights"]))
        rows = {}
        for key, (n, du) in allp["sit"].items():
            li, lo, kind, sit = key.split("|")
            r = rows.setdefault((li, lo, kind), {"iaus": li, "oracle": lo, "kind": kind, "n": 0, "dU_per_fight": 0.0, "situations": {}})
            r["n"] += n
            r["dU_per_fight"] += du / nf
            r["situations"][sit] = r["situations"].get(sit, 0.0) + du / nf
        tot = sum(r["dU_per_fight"] for r in rows.values()) or 1.0
        out = []
        raw = []   # (class, unrounded cost)
        for r in sorted(rows.values(), key=lambda r: -r["dU_per_fight"]):
            cl, why, fams = classify(r["iaus"], r["oracle"], r["kind"], allp["gen"])
            raw.append((cl, r["dU_per_fight"]))
            r.update({"class": cl, "why": why, "families": fams, "share": round(r["dU_per_fight"] / tot, 3), "dU_per_fight": round(r["dU_per_fight"], 3),
                      "situations": [[k, round(v, 3)] for k, v in sorted(r["situations"].items(), key=lambda kv: -kv[1])[:3]]})
            out.append(r)
        st["clusters"][c] = {"fights": nf, "decisions": allp["dec"], "dU_per_fight": round(tot, 3), "by_class": {k: round(sum(r["dU_per_fight"] for r in out if r["class"] == k), 3) for k in "abcd"},
                             "gap_by_class": class_gap(mse([uo - ui for *_, ui, uo in allp["fights"]])[0], raw),
                             "rows": out, "generated": allp["gen"]}
        SUMMARY["stages"]["gap"] = st
        save_summary()
    st["search_changed"] = gap_search(st, order)
    gap_ledger(st, order)
    SUMMARY["stages"]["gap"] = st


# ── the follow stage (iaus-sim-v4.md 6.3, 14): the oracle gap is the score ───────────────────────────────────────────────────────────
FOLLOW_FRESH0 = 7001   # fresh gap fights (6001.. are the gap stage's and this stage's search fights)


def a_families(merged):
    """The families the (a) clusters of some gap fights name, most costly first, and the (a) share of the divergence cost."""
    nf = max(1, len(merged["fights"]))
    fam_du, tot, a = {}, 0.0, 0.0
    for key, (n, du) in merged["sit"].items():
        li, lo, kind, _ = key.split("|")
        cl, _, fams = classify(li, lo, kind, merged["gen"])
        tot += du / nf
        if cl == "a":
            a += du / nf
            for f in fams:
                fam_du[f] = fam_du.get(f, 0.0) + du / nf
    return [f for f, _ in sorted(fam_du.items(), key=lambda kv: -kv[1])[:CFG["gap_families"]]], (a / tot if tot > 0 else 0.0)


def follow_candidates(cls, knobs, taken, fams):
    """(i) every value of the classes stage's sweeps that beat noise on train (not only each sweep's winner), then (ii) the class's live
    knobs of the families its (a) clusters name, at every value the classes stage tries (up to follow_knobs knobs, most sensitive first).
    A knob the table already holds a value for is never offered. -> [(knob, value, spec, source)]"""
    meta = {n: (t, sh, vals) for n, t, sh, vals in class_knobs(cls, knobs)}
    out, seen = [], set()

    def add(name, v, src):
        if name in meta:
            spec = meta[name][0].format(c=cls, v=v)
            if spec.split("=")[0] not in taken and spec not in seen:
                seen.add(spec)
                out.append((name, v, spec, src))
    cs = SUMMARY["stages"].get("classes", {}).get(cls, {})
    for r in cs.get("rows", []):
        for v, d, se in r.get("sweep", []):
            if d > 0 and d > 2.5 * se:
                add(r["knob"], v, "sweep")
    n = 0
    for name, _ in cs.get("live", []):
        if name in meta and any(name == "family." + f or name.startswith(f + ".") for f in fams):
            if n >= CFG["follow_knobs"]:
                break
            n += 1
            for v in meta[name][2]:
                add(name, v, "cluster")
    return out


def follow_oracle(cls, table, seeds, hold=False):
    """Both arms of the class's gap fights on every world: {world: merged gap dump}. Paid once per (class, table slice, seed), cached."""
    res = gap_runs([(w, cls, table, s, True, hold) for w in A.worlds for s in seeds])
    n = len(seeds)
    return {w: gap_merge(res[i * n:(i + 1) * n]) for i, w in enumerate(A.worlds)}


def follow_iaus(cls, table, seeds, hold=False):
    """The IAUS arm alone of the same fights: {world: {(seed, job): U}}. Milliseconds a fight."""
    res = gapi_runs([(w, cls, table, s, None, hold) for w in A.worlds for s in seeds])
    n, out = len(seeds), {}
    for i, w in enumerate(A.worlds):
        out[w] = {}
        for r in res[i * n:(i + 1) * n]:
            out[w].update(r)
    return out


HOLD_FINAL0 = 7601   # the set checks' own seeds: nothing searched, confirmed or fenced reads them (7001.. + gap_max_seeds ends under it)
HOLD_SET_SE = 1.5    # PLACEHOLDER (the review's number): a set is worse held out when its pooled IAUS U is lower by more than this many se


def held_out_check(a, b, who, a_sets=None, b_sets=None):
    """THE HONEST FINAL CHECK (choice review R3). Table b against table a (each: class rows + a shared --set table) on the HELD-OUT places and
    books, on seeds no acceptance read, IAUS arm only (milliseconds a fight), the cells of `who`, every world of the run. Paired per fight,
    the worlds of a cell pooled, the cells weighted equally. WORSE = the pooled mean is lower by more than HOLD_SET_SE se, or one cell is
    lower beyond the many-comparisons bar (`worse(.., many=True)`). It FAILS CLOSED: a cell and world with no paired fight, or a fight only one of
    the two tables played, or nothing to check at all, is not a pass. Returns {"ok", "why", "pooled": [d, se], "cells": {cell: [d, se]}, "seeds"}."""
    seeds = list(range(HOLD_FINAL0, HOLD_FINAL0 + max(CFG["follow_seeds"], CFG["spell_seeds"])))
    res = gapi_runs([(w, c, t, s, ts, True) for c in who for w in A.worlds for t, ts in ((a, a_sets), (b, b_sets)) for s in seeds])
    n, per, i, holes = len(seeds), {}, 0, []
    for c in who:
        per[c] = []
        for w in A.worlds:
            ua, ub = {}, {}
            for r in res[i:i + n]:
                ua.update(r)
            for r in res[i + n:i + 2 * n]:
                ub.update(r)
            both = [k for k in ua if k in ub]
            if not both or len(both) != len(ua) or len(both) != len(ub):
                holes.append("%s/%s (%d of %d and %d fights pair)" % (c, w, len(both), len(ua), len(ub)))
            per[c] += [ub[k] - ua[k] for k in both]
            i += 2 * n
    d, se = cells_mean(per)
    cellv = {c: mse(v) for c, v in per.items() if v}
    bad = sorted(c for c, (cd, cse) in cellv.items() if worse(cd, cse, True))
    why = []
    if holes or not cellv:
        why.append("no complete pairing: " + (", ".join(holes) or "no cell or no world to check"))
    if d < -HOLD_SET_SE * se and d < 0:
        why.append("the %d-cell mean is %+.2f U (se %.2f)" % (len(cellv), d, se))
    if bad:
        why.append("worse beyond noise: " + ", ".join("%s %+.2f (se %.2f)" % (c, cellv[c][0], cellv[c][1]) for c in bad))
    return {"ok": not why, "why": "; ".join(why), "pooled": [round(d, 3), round(se, 3)], "cells": {c: [round(x, 3) for x in v] for c, v in cellv.items()}, "seeds": [seeds[0], seeds[-1]]}


ORACLE_GATE0 = 7801   # the oracle gate's own seeds: nothing searched, confirmed, fenced or set-checked reads them (HOLD_FINAL0 + its few seeds ends under it)
# THE ORACLE GATE'S RULE (marth 12-15, review F5 of 49baf7d5, option 1: "if you actually think the end result will be the human like target").
ORACLE_GATE_MIN_EFFECT = ACCEPT_MIN_J   # a cell fails only on a rise of at least the search's own acceptance scale (one constant, ACCEPT_MIN_J)
ORACLE_GATE_ALPHA = 0.05                # family-wise error of the per-cell tests: HOLM's step-down over the cells tested (one-sided, normal)
ORACLE_GATE_POOLED_Z = 2.0              # the pooled gap fails on any rise beyond noise (d > 2 se), no floor


def holm(pvals, alpha):
    """HOLM's step-down: {name: p} -> the set rejected at family-wise error alpha (sorted ascending, the i-th smallest against alpha / (m - i),
    stop at the first that holds)."""
    m, out = len(pvals), set()
    for i, (name, p) in enumerate(sorted(pvals.items(), key=lambda x: (x[1], x[0]))):
        if p > alpha / (m - i):
            break
        out.add(name)
    return out


def p_rise(d, se):
    """One-sided p of a rise d with standard error se (normal). se 0: 0 for a rise, 1 otherwise (a smoke run's single seed)."""
    if se <= 0.0:
        return 0.0 if d > 0 else 1.0
    return 0.5 * math.erfc(d / se / math.sqrt(2.0))


SHAPE_GATE = {}


def shape_gate():
    """Playstyles.h kShapeGate (oracleMin, iausMin), parsed at run time: the ONE source of the shape thresholds (never copied here)."""
    if not SHAPE_GATE:
        m = re.search(r"kShapeGate\{\s*([-0-9.]+)\s*,\s*([-0-9.]+)\s*,\s*([-0-9.]+)\s*\}", open(os.path.join(HERE, "Playstyles.h")).read())
        if not m:
            raise RuntimeError("Playstyles.h: no `kShapeGate{ <oracleMin>, <iausMin>, <dropSe> }` the driver can read: the shape gate cannot be graded")
        SHAPE_GATE.update(oracle_min=float(m.group(1)), iaus_min=float(m.group(2)), drop_se=float(m.group(3)))
    return SHAPE_GATE


def shape_verdict(pers_o, shape_i):
    """Playstyles.h ShapeVerdict, exactly (NO-CARD is the sim's own, per class, and never reaches here)."""
    g = shape_gate()
    if pers_o is None or shape_i is None or pers_o < 0 or shape_i < 0:
        return "NO-SAMPLE"
    if pers_o < g["oracle_min"]:
        return "ORACLE-OUT"
    return "IAUS-OUT" if shape_i < g["iaus_min"] else "OK"


def shape_of(runs):
    """The shape of a cell on one table over its gap runs (every seed and world): the means of pers.O and shape.I over the runs that sampled them,
    and the verdict of those means. NO-CARD when the sim says the class has no card in force; NO-SAMPLE when a run printed no SHAPE line.
    shape_i_se: the se of that mean from the per-run spread (the gate's noise, review F2). pers.O / shape.I are nonlinear in the fights, so a mean of
    per-run values is not the value of the pooled fights: fine for a screen, and the se is of the same per-run values."""
    sh = [r.get("shape") for r in runs]
    if any(x is None for x in sh):
        return {"verdict": "NO-SAMPLE", "why": "a gap run printed no SHAPE line (a text of a binary before sim batch T2?)"}
    if sh and all(x[3] == "NO-CARD" for x in sh):
        return {"verdict": "NO-CARD"}
    po = [x[0] for x in sh if x[0] >= 0]
    si = [x[2] for x in sh if x[2] >= 0]
    mo, mi = (sum(po) / len(po) if po else -1.0), (sum(si) / len(si) if si else -1.0)
    sheet = {}   # THE PER-BAND SHEET marth reads (the SHAPEBAND lines): per band, the means of IAUS and the oracle over the runs that sampled them
    for r in runs:
        for metric, card, vi, vo in r.get("shape_bands") or []:
            e = sheet.setdefault(metric, {"card": card, "iaus": [], "oracle": []})
            if vi >= 0:
                e["iaus"].append(vi)
            if vo >= 0:
                e["oracle"].append(vo)
    sheet = {k: {"card": e["card"], "iaus": round(sum(e["iaus"]) / len(e["iaus"]), 2) if e["iaus"] else None, "oracle": round(sum(e["oracle"]) / len(e["oracle"]), 2) if e["oracle"] else None} for k, e in sheet.items()}
    # po_runs / si_runs: the per-run values IN RUN ORDER (None = the run did not sample it), so shape_fail can pair table b's runs with base a's by index
    return {"verdict": shape_verdict(mo, mi), "pers_o": round(mo, 2), "shape_i": round(mi, 2), "shape_i_se": round(mse(si)[1], 3) if si else None,
            "pers_o_se": round(mse(po)[1], 3) if po else None, "runs": len(sh), "sheet": sheet,
            "po_runs": [x[0] if x[0] >= 0 else None for x in sh], "si_runs": [x[2] if x[2] >= 0 else None for x in sh]}


def paired_drop(xa, xb):
    """(mean of a - b, the se of that mean) over the per-run PAIRS, runs aligned by index (a and b share seed + world per index, oracle_gate_check;
    review F-B of 086fc039: the se of the paired differences, never of two independent means). None when the runs cannot be paired (a missing list,
    a count mismatch, or no pair where both sampled): the caller fails closed."""
    if xa is None or xb is None or len(xa) != len(xb):
        return None
    d = [a - b for a, b in zip(xa, xb) if a is not None and b is not None]
    return mse(d) if d else None


def oracle_dragged(sa, sb):
    """Review F-A of 086fc039: ORACLE-OUT on the table and not on its base fails only when pers.O DROPPED beyond noise (a - b > dropSe x the se of the
    paired per-run differences); a cell near oracleMin that flips on noise is treated as ORACLE-OUT on both (an open decision, shape.I still gated).
    Runs that cannot be paired fail closed. Returns why it fails, or None (also None when the rule does not apply)."""
    g = shape_gate()
    if sb["verdict"] != "ORACLE-OUT" or sa["verdict"] == "ORACLE-OUT":
        return None
    pd = paired_drop(sa.get("po_runs"), sb.get("po_runs"))
    if pd is None:
        return "ORACLE-OUT on the table (pers.O %s) and %s on its base (pers.O %s), and the runs cannot be paired (fails closed)" % (sb.get("pers_o"), sa["verdict"], sa.get("pers_o"))
    tol = g["drop_se"] * pd[1]
    if pd[0] > tol:
        return "ORACLE-OUT on the table (pers.O %s) and %s on its base (pers.O %s), a drop of %.1f beyond %.1f x se = %.2f: the table dragged the class oracle out of character" % (sb.get("pers_o"), sa["verdict"], sa.get("pers_o"), pd[0], g["drop_se"], tol)
    return None


def shape_fail(c, sa, sb):
    """THE SHAPE RULE of one cell (oracle_gate_check; review F1 / F2 / F3 of 709a7a4e). sa / sb: shape_of on the base / the table. Returns why it FAILS, or None.
      NO-SAMPLE on the table: fails closed.
      NO-CARD on either side when the cell has a card in force (card_in_force, Playstyles.h kCardAlias): fails closed (a lost card is not a pass).
      ORACLE-OUT on the table and not on its base: the class oracle is a rollout over IAUS, so the TABLE moved the teacher out of character. Fails only when
      pers.O DROPPED beyond noise (oracle_dragged: dropSe x the se of the paired per-run differences); a noisy flip is treated as ORACLE-OUT on both.
      Otherwise (IAUS-OUT, or ORACLE-OUT): fails when shape.I on the table is under kShapeGate.iausMin AND under the base's by more than
      kShapeGate.dropSe x the se of the PAIRED per-run differences (runs that cannot be paired fail closed) (a cell already out on its base is gated on its drop, never exempt). No base shape.I: fails closed."""
    g = shape_gate()
    va, vb = sa["verdict"], sb["verdict"]
    if vb == "NO-SAMPLE":
        return "NO-SAMPLE on the table" + (" (%s)" % sb["why"] if sb.get("why") else "")
    if "NO-CARD" in (va, vb):
        if card_in_force(c):
            return "NO-CARD (base %s, table %s) but the cell plays card %s" % (va, vb, card_alias().get(c, c))
        return None if va == vb else "NO-CARD on one table only (base %s, table %s)" % (va, vb)
    why_o = oracle_dragged(sa, sb)
    if why_o:
        return why_o
    if vb in ("IAUS-OUT", "ORACLE-OUT") and sb["shape_i"] < g["iaus_min"]:
        if sa.get("shape_i") is None or sa["shape_i"] < 0:
            return "%s with shape.I %.1f and no base shape.I to compare (fails closed)" % (vb, sb["shape_i"])
        pd = paired_drop(sa.get("si_runs"), sb.get("si_runs"))
        if pd is None:
            return "%s with shape.I %.1f and the base and table runs cannot be paired (fails closed)" % (vb, sb["shape_i"])
        tol = g["drop_se"] * pd[1]
        if pd[0] > tol:
            return "%s: shape.I %.1f under %.0f and %.1f under its base's %.1f (%s), beyond %.1f x paired se = %.2f" % (vb, sb["shape_i"], g["iaus_min"], pd[0], sa["shape_i"], va, g["drop_se"], tol)
    return None


def oracle_gate_check(a, b, who, a_sets=None, b_sets=None):
    """THE ORACLE GATE OF A ROUND (CA-1, marth 12-15: "every round is always against oracles unless that thing has no oracle"; --oracle-gate,
    the combat rounds' manifests set it). Table b against table a, both played in THIS round on the class oracle's gap fights (the gap stage's
    fights: natural + scenarios, the oracle held to the class's own abilities, planning for the subject only), seeds ORACLE_GATE0.., every
    cell of `who`, every world of the run, the oracle run on EACH table. The score is the oracle gap per fight, G = oracle U - IAUS U, paired
    per fight; d = G(b) - G(a), the worlds of a cell pooled, the cells weighted equally.
    RULE (review F5, marth 12-15 option 1): FAILS when
      a CELL's gap rose by at least ORACLE_GATE_MIN_EFFECT (= ACCEPT_MIN_J, the search's acceptance scale) AND Holm's step-down over the cells
        tested rejects "no rise" for it at family-wise ORACLE_GATE_ALPHA (one-sided p of d / se, normal), or
      the POOLED gap rose beyond noise (d > ORACLE_GATE_POOLED_Z se and d > 0; no floor), or
      a fight only one table played (fails closed), or nothing to check, or
      THE SHAPE (sim batch T2, Playstyles.h kShapeGate, the SHAPE lines of the same runs, shape_of): a CELL that shape_fail fails (NO-SAMPLE on b;
        NO-CARD on a cell with a card in force; ORACLE-OUT on b and not on a, the table dragged the rollout oracle out of character; shape.I on b
        under iausMin AND under a's by more than dropSe se). An ORACLE-OUT shared by a and b is also an open decision for marth (the card or the
        oracle's constraint set), with the per-band sheet (the sim's SHAPEBAND lines) to read.
    THE RATCHET (a record, never a gate against an old run): "level" is the oracle gap itself on each table, pooled and per cell, so the round's
    history entry shows where the table stands against the oracle (live/run_round.py round_record). The oracle's own U shift is reported
    beside it (a "closed gap" that is the oracle getting worse is visible). Returns {"ok", "why", "pooled", "cells", "bad", "rising", "p", "rule",
    "level", "oracle_u_shift", "shape", "shape_bad", "seeds"}."""
    seeds = list(range(ORACLE_GATE0, ORACLE_GATE0 + CFG["follow_seeds"]))
    res = gap_runs([(w, c, t, s, True, False, ts) for c in who for w in A.worlds for t, ts in ((a, a_sets), (b, b_sets)) for s in seeds])
    n, per, shift, i, holes = len(seeds), {}, [], 0, []
    lev_a, lev_b, runs_a, runs_b = {}, {}, {}, {}
    for c in who:
        per[c], lev_a[c], lev_b[c], runs_a[c], runs_b[c] = [], [], [], [], []
        for w in A.worlds:
            runs_a[c] += res[i:i + n]
            runs_b[c] += res[i + n:i + 2 * n]
            fa = {(f[0], f[1]): f for r in res[i:i + n] for f in r["fights"]}
            fb = {(f[0], f[1]): f for r in res[i + n:i + 2 * n] for f in r["fights"]}
            both = [k for k in fa if k in fb]
            if not both or len(both) != len(fa) or len(both) != len(fb):
                holes.append("%s/%s (%d of %d and %d fights pair)" % (c, w, len(both), len(fa), len(fb)))
            per[c] += [(fb[k][4] - fb[k][3]) - (fa[k][4] - fa[k][3]) for k in both]
            lev_a[c] += [fa[k][4] - fa[k][3] for k in both]
            lev_b[c] += [fb[k][4] - fb[k][3] for k in both]
            shift += [fb[k][4] - fa[k][4] for k in both]
            i += 2 * n
    d, se = cells_mean(per)
    cellv = {c: mse(v) for c, v in per.items() if v}
    pv = {c: p_rise(cd, cse) for c, (cd, cse) in cellv.items()}
    sig = holm(pv, ORACLE_GATE_ALPHA)
    bad = sorted(c for c in sig if cellv[c][0] >= ORACLE_GATE_MIN_EFFECT)
    why = []
    if holes or not cellv:
        why.append("no complete pairing: " + (", ".join(holes) or "no cell or no world to check"))
    rising = []   # a pooled-only failure names no cell by Holm: the cells whose gap rose at all are the candidates (review R3 of bb72865a)
    if d > ORACLE_GATE_POOLED_Z * se and d > 0:
        rising = sorted(c for c, (cd, _) in cellv.items() if cd > 0)
        why.append("the %d-cell oracle gap ROSE %+.3f U (se %.3f); cells with a rise: %s" % (len(cellv), d, se, ", ".join("%s %+.3f" % (c, cellv[c][0]) for c in rising) or "none"))
    if bad:
        why.append("the oracle gap ROSE by >= %.2f U and beyond Holm's bar (%d cells, family-wise %.2f) on: %s" % (ORACLE_GATE_MIN_EFFECT, len(cellv), ORACLE_GATE_ALPHA,
                   ", ".join("%s %+.3f (se %.3f, p %.2g)" % (c, cellv[c][0], cellv[c][1], pv[c]) for c in bad)))
    shape = {c: {"base": shape_of(runs_a[c]), "table": shape_of(runs_b[c])} for c in who}
    shape_why = {c: shape_fail(c, v["base"], v["table"]) for c, v in shape.items()}
    shape_bad = sorted(c for c, w in shape_why.items() if w)
    if shape_bad:
        why.append("the SHAPE (Playstyles.h kShapeGate, shape_fail) fails on: %s" % "; ".join("%s %s" % (c, shape_why[c]) for c in shape_bad))
    for c in sorted(c for c, v in shape.items() if v["table"]["verdict"] == "ORACLE-OUT" and not oracle_dragged(v["base"], v["table"])):
        open_decision("the class oracle is out of character for %s" % c, "pers.O %.1f under kShapeGate.oracleMin %.0f on the table (base: %s): the card or the oracle's constraint set, for marth (out on both tables: IAUS is still gated on its shape.I drop, shape_fail). "
                      "The per-band sheet (card band, IAUS, oracle; the sim's SHAPEBAND lines, the means over the gate's runs): %s"
                      % (shape[c]["table"]["pers_o"], shape_gate()["oracle_min"], shape[c]["base"]["verdict"], "; ".join("%s %s iaus %s oracle %s" % (k, e["card"], e["iaus"], e["oracle"]) for k, e in sorted(shape[c]["table"]["sheet"].items()))), cls=c)
    sm, sse = mse(shift) if shift else (0.0, 0.0)
    rnd = lambda v: [round(x, 3) for x in v]
    level = {"table": {"pooled": rnd(cells_mean(lev_b)), "cells": {c: rnd(mse(v)) for c, v in lev_b.items() if v}},
             "base": {"pooled": rnd(cells_mean(lev_a)), "cells": {c: rnd(mse(v)) for c, v in lev_a.items() if v}}}
    return {"ok": not why, "why": "; ".join(why), "pooled": [round(d, 3), round(se, 3)], "cells": {c: rnd(v) for c, v in cellv.items()},
            "bad": bad, "rising": rising, "p": {c: float("%.3g" % p) for c, p in pv.items()},
            "rule": {"min_effect": ORACLE_GATE_MIN_EFFECT, "alpha": ORACLE_GATE_ALPHA, "method": "holm, one-sided normal", "pooled_z": ORACLE_GATE_POOLED_Z},
            "level": level, "oracle_u_shift": [round(sm, 3), round(sse, 3)], "shape": shape, "shape_bad": shape_bad, "shape_gate": dict(shape_gate()), "seeds": [seeds[0], seeds[-1]]}


def u_of(orc, which):
    """{world: {(seed, job): U}} of one arm of follow_oracle's result (which: 3 = IAUS, 4 = oracle)."""
    return {w: {(f[0], f[1]): f[which] for f in m["fights"]} for w, m in orc.items()}


def world_delta(a, b):
    """b - a per fight, per world (mean, se), and the equal-weight mean over the worlds (mean, se)."""
    per = {w: mse([b[w][k] - a[w][k] for k in a[w] if k in b[w]]) for w in a}
    n = max(1, len(per))
    return per, sum(x[0] for x in per.values()) / n, math.sqrt(sum(x[1] ** 2 for x in per.values())) / n


def stage_follow():
    """THE ORACLE GAP AS THE SCORE (marth 11-17: "The tuning then follows the Oracle as its guide", "a classes tune will be the actual
    best possible class behavior"; iaus-sim-v4.md 6.3). The classes stage accepts on IAUS's own J. Here J is the fence and the gap decides.
    RULE of this stage (written before any of its results was read):
      score    G(C) = the mean over the class's gap fights of (oracle U - IAUS U), paired per fight: the gap stage's fights (seeds 6001..,
               4 natural + his own scenarios, the oracle held to the class's own abilities and rulings, planning for the subject only),
               on EVERY world of the run, the worlds weighted equally. The oracle's arm is paid ONCE per class, table and seed.
      size     follow_seeds seeds, grown by as many while a READER of the sample is unsettled, up to gap_max_seeds (GAP_SAMPLE, S1a
               item 4: (i) whether the gap is clearly above or under the search bar, (ii) his top (a) families, (iii) under 2 fights;
               a sequential test on the measurement, never on the oracle). LOOKING BAD (gap_looks_bad, or unsettled at the cap) = a map
               seed refresh: a fresh block ADDED on top of the seeds run (marth 12-01; up to gap_max_seeds + follow_seeds). A class whose gap is not above max(follow_min_gap, 2 se) is not searched.
      order    the T1 rows first (their values are every later class's companions), then the cells of the run.
      search   candidates = every value of his classes-stage sweeps that beat noise on train, and his live knobs of the families his (a)
               divergence clusters name, at the values the classes stage tries. Each costs the IAUS arm only (the same fights, the same
               seeds, milliseconds): d = IAUS U with the value - IAUS U without, against the oracle already paid for.
      accept   best first, a value is accepted when ALL hold: d > 2 se pooled and no world worse (d < -2 se); on FRESH gap fights
               (7001..) d > 1.5 se; on the HELD-OUT places and books (never searched) it is not worse; the J rule as a FENCE (judge
               fence=True: holdout not worse, every many-seed gate, cross-world not worse, as shipped, the Knight floor); the class card
               and potion gates; and, with the oracle run AGAIN on the new table, the gap did not rise beyond noise. The oracle's own U
               shift is reported beside it, so a "gain" that is the oracle getting worse is visible.
      then     the other candidates are measured again on the new table. At most follow_knobs values per class.
      closable the gap times the (a) share of his divergence cost is reported as an ESTIMATE of what a tune can close ((b) to (d) need
               code); it is a report, not a bound.
    Sight-driven knobs stay skipped (all_knobs). The joint gate after this stage judges the whole table as before.
    SET CHECK (added with sim bundle A): what was accepted is then played as one set on held-out places and books (held_out_check), and dropped whole when worse."""
    old = SUMMARY["stages"].pop("follow", {})
    order0 = scope() or cells()
    order = [c for c in sorted(T1) if c in order0] + [c for c in order0 if c not in T1]
    keep = lambda part: {k: v for k, v in old.get(part, {}).items() if k not in order}
    st = {"rule": stage_follow.__doc__[stage_follow.__doc__.index("RULE"):], "cells": keep("cells"), "kept": keep("kept"), "rows": keep("rows"), "changed": [], "complete": False}
    SUMMARY["stages"]["follow"] = st
    knobs, _ = all_knobs()
    for c in order:
        follow_class(c, knobs, st)
        save_summary()
    st["complete"] = True


def follow_class(cls, knobs, st):
    base = base0 = final_curves()
    gs, step, cap = GAP_SAMPLE, CFG["follow_seeds"], CFG["gap_max_seeds"]
    n0, prev, looks, refreshed, settled = step, None, [], [], False
    while True:   # THE GAP SAMPLE RULE (S1a item 4): grow while a decision read from the sample is unsettled; LOOKING BAD -> a map seed refresh ADDED on top (marth 12-01)
        seeds = sample_seeds(n0, refreshed, step)
        n = len(seeds)
        orc = follow_oracle(cls, base, seeds)
        _, g, se = world_delta(u_of(orc, 3), u_of(orc, 4))
        now = gap_merge(list(orc.values()))
        if prev is None:   # the first look's "look before" is its first half (cached runs: no new fight)
            prev = gap_merge(list(follow_oracle(cls, base, seeds[:max(1, len(seeds) // 2)]).values()))
        why = [w for w in gap_settled(now, prev) if not w.startswith("(i)")]
        bar = CFG["follow_min_gap"]
        if not (g - gs["tune_z"] * se > bar or g + gs["tune_z"] * se < bar):   # reader (i) here: is the class searched (gap clearly above the bar) or not
            why.append("(i) gap %+.2f (se %.2f) not clearly above or under the search bar %g" % (g, se, bar))
        bad = gap_looks_bad(now, why, n >= cap)
        looks.append([n, GAP_SEEDS0, why, bad])
        prev = now   # the next look (after a growth OR a refresh) is compared with this one: all seeds, never the fresh block alone
        if not why:
            settled = True
            break
        if bad and len(refreshed) < gs["refreshes"]:
            refreshed.append({"block": refresh_block(len(refreshed)), "seeds": step, "after": n, "why": bad, "gap": [round(g, 3), round(se, 3)]})
            log("follow %s LOOKS BAD (%s): a map seed refresh ADDED on top, seeds %d.. (%d seeds then)" % (cls, bad, refreshed[-1]["block"], n + step))
            continue
        if n >= cap:
            log("follow %s: UNSETTLED after the cap: %s" % (cls, " | ".join(why)))
            break
        n0 += min(step, cap - n)
    fams, share = a_families(now)
    cell = {"gap": round(g, 3), "se": round(se, 3), "seeds": n, "seed_block": GAP_SEEDS0, "seed_list": seeds, "settled": settled, "looks": looks, "refreshed": refreshed,
            "a_share": round(share, 3), "closable_estimate": round(g * share, 3), "families": fams,
            "worlds": {w: [round(x, 3) for x in mse([f[4] - f[3] for f in m["fights"]])] for w, m in orc.items()}}
    st["cells"][cls], st["rows"][cls] = cell, []
    log("follow %s: gap %+.2f (se %.2f, %d seeds), (a) share %.0f%%, families %s" % (cls, g, se, n, 100 * share, ",".join(fams) or "-"))
    if not CFG["force"] and not g > max(CFG["follow_min_gap"], 2.0 * se):
        cell["verdict"] = "no gap beyond noise: not searched"
        return
    taken = {k.split("=")[0] for k in base}
    cands = follow_candidates(cls, knobs, taken, fams)
    if CFG["force"]:
        cands = cands[:2]
    if not cands:
        cell["verdict"] = "no candidate (no sweep value beat noise and no live knob of the cluster families%s)" % ("" if SUMMARY["stages"].get("classes", {}).get(cls) else "; the classes stage has not run for this class in this --out")
        return
    fresh = list(range(FOLLOW_FRESH0, FOLLOW_FRESH0 + n))
    start = SUMMARY["stages"].get("classes", {}).get(cls, {}).get("base", [])
    kept = st["kept"].setdefault(cls, [])
    while cands and len(kept) < CFG["follow_knobs"]:
        base_u = u_of(orc, 3)
        us = [follow_iaus(cls, base + [spec], seeds) for _, _, spec, _ in cands]
        scored = sorted(((world_delta(base_u, u) + (i,)) for i, u in enumerate(us)), key=lambda x: -x[1])
        took = None
        for per, d, dse, i in scored:
            name, v, spec, src = cands[i]
            row = {"knob": name, "value": v, "spec": spec, "source": src, "train": [round(d, 3), round(dse, 3)], "worlds": {w: [round(x, 3) for x in p] for w, p in per.items()}, "accepted": False}
            bad = [w for w, (wd, wse) in per.items() if wd < -2.0 * wse and wd < 0]
            if not (d > 2.0 * dse and d > 0) or bad:
                row["why"] = "worse on %s" % ", ".join(bad) if bad and d > 2.0 * dse else "does not close the gap beyond noise"
                if not CFG["force"] or st["rows"][cls]:
                    st["rows"][cls].append(row)
                    continue
            fails = []
            _, fd, fse = world_delta(follow_iaus(cls, base, fresh), follow_iaus(cls, base + [spec], fresh))   # the IAUS arm alone on both sides (choice review R5): the same number as the oracle run's IAUS column (run.sh "the IAUS arm alone is the gap fight's own IAUS fight"), without paying an oracle set to read it
            row["fresh"] = [round(fd, 3), round(fse, 3)]
            if not fd > 1.5 * fse:
                fails.append("fresh gap fights: not confirmed")
            _, hd, hse = world_delta(follow_iaus(cls, base, seeds, True), follow_iaus(cls, base + [spec], seeds, True))
            row["held_out"] = [round(hd, 3), round(hse, 3)]
            if hd < -2.0 * hse and hd < 0:
                fails.append("held-out places and books: worse")
            if not fails or CFG["force"]:
                j = judge(cls, base, spec, forced=CFG["force"], fence=True)
                row["fence"] = j["steps"]
                if not j["accepted"]:
                    fails.append("J fence: " + j["why"])
            if not fails and A.decisions == "auto":
                gate = card_potion_gate(cls, start, base + [spec])
                row["card_potion"] = gate
                if not gate["ok"]:
                    fails.append("card / potion gate: " + "; ".join(gate["fails"]))
            orc2 = None
            if not fails:   # the oracle again, for the accepted value only: is the gap really smaller, or did the oracle move?
                orc2 = follow_oracle(cls, base + [spec], seeds)
                _, g2, se2 = world_delta(u_of(orc2, 3), u_of(orc2, 4))
                _, shift, sse = world_delta(u_of(orc, 4), u_of(orc2, 4))
                dg = world_delta({w: {(f[0], f[1]): f[4] - f[3] for f in m["fights"]} for w, m in orc.items()}, {w: {(f[0], f[1]): f[4] - f[3] for f in m["fights"]} for w, m in orc2.items()})
                row["gap_after"], row["oracle_u_shift"], row["gap_change"] = [round(g2, 3), round(se2, 3)], [round(shift, 3), round(sse, 3)], [round(dg[1], 3), round(dg[2], 3)]
                if dg[1] > 2.0 * dg[2] and dg[1] > 0:
                    fails.append("with the oracle run again the gap ROSE (%+.2f, se %.2f): the IAUS gain was not a gap gain" % (dg[1], dg[2]))
            row["why"] = "; ".join(fails) if fails else "ACCEPTED: closes the gap on the search fights, on fresh fights, not worse held out, the J fence and the card hold"
            st["rows"][cls].append(row)
            log("follow %s %-30s -> %-8g d %+.2f (se %.2f) %s" % (cls, name, v, d, dse, row["why"][:140]))
            if not fails:
                row["accepted"] = True
                kept.append(spec)
                st["changed"] = sorted(set(st["changed"]) | {cls})
                base, orc, took = base + [spec], orc2, spec.split("=")[0]
                cell["gap_after"] = row["gap_after"]
                break
        if not took:
            break
        cands = [x for x in cands if x[2].split("=")[0] != took]
        save_summary()
    cell["verdict"] = "%d value(s) accepted" % len(kept)
    if kept:   # THE SET, start against final, held out (choice review R3): each value only had to be "not worse" there, and up to follow_knobs of them add up
        ho = held_out_check(base0, base, moved_cells(cls))
        cell["held_out_set"] = ho
        log("follow %s: the accepted set held out, start against final: %+.2f (se %.2f) %s" % (cls, ho["pooled"][0], ho["pooled"][1], "holds" if ho["ok"] else "WORSE: the set is dropped"))
        if not ho["ok"]:
            auto_decision("held-out set", "%s: the follow set %s" % (cls, " ".join(kept)), "rejected", "worse on held-out places and books as a set: " + ho["why"], cls=cls)
            for row in st["rows"][cls]:
                if row.get("accepted"):
                    row["accepted"], row["why"] = False, "DROPPED with the class's set: worse held out as a set (%s)" % ho["why"]
            del kept[:]
            cell.pop("gap_after", None)
            cell["verdict"] = "0 value(s) accepted: the set was worse on held-out places and books (%s)" % ho["why"]


# ── the spells stage (iaus-sim-v4.md 7.5, 14): the shared spell-worth numbers against the spell regret ────────────────────────────────
SPELL_FAMILIES = ("cast_offense", "cast_control", "cast_heal", "cast_buff", "cast_summon", "cast_ward")
SPELL_CONS = ("damage", "exploit", "overkill", "variety", "control_worth")
SPELL_SCALARS = [("t.unmeasuredDamage", 0.5, [0.0, 0.1, 0.25, 0.35, 0.65, 0.8])]   # fix/spell-worth C2's placeholder (iaus/Core.h Tuning::unmeasuredDamage)
# native iaus/SpellWorthTable.h `struct SpellWorth` (S11b): a row per searched field, as ("sw.<field>", shipped, [values]); every other field is listed in
# SW_NOT_SEARCHED with its reason. test_tune_driver.py checks that the two lists cover the struct.
SW_KNOBS = [("sw.live", 0.0, [0.25, 0.5, 1.0])]   # the switch: how far the reader replaces today's estimate
_SW_WHY = "read only while sw.live > 0 and it ships 0: one value at a time, the lab would price it as no change. Searchable once a live value is accepted"
_SW_DEAD = "its term has no Generate.cpp caller or no reader yet (a control's rate, buff, ward, summon, redundant, a row's failed starts): the lab cannot move it"
SW_NOT_SEARCHED = {"sw." + f: _SW_WHY for f in ("landSecBase", "landSecOffense", "landSecHeal", "recoverSec", "channelUptime", "channelMinSec", "areaFoesIntoDamage",
                                                 "areaFriendPenalty", "dotLifeShare", "foeLifeFloorSec", "killConfirmBonus", "magickaHorizonSec", "magickaDryPenalty")}
SW_NOT_SEARCHED.update({"sw." + f: _SW_DEAD for f in ("landSecControl", "landSecBuff", "landSecSummon", "landSecWard", "armorPctPerPoint", "armorMitigationCap", "controlDpsScale", "buffDpsScale",
                                                       "wardDpsScale", "summonDpsScale", "summonLifeSec", "redundantEffectScale", "failedStartSec")})


def spell_knobs():
    """The SHARED numbers the spells stage may move, from the simulator's own catalogue (--list-uses), each with values inside its valid
    range: t.unmeasuredDamage, the SpellWorth rows (SW_KNOBS), each cast family's action weight, and for the considerations that rank one
    spell against another (SPELL_CONS) the shared curve and each cast family's weight on it. Names are the simulator's --set names."""
    txt = text_run("list-uses", [A.bin, "--list-uses"])
    out, seen = list(SPELL_SCALARS) + list(SW_KNOBS), set()
    for line in txt.splitlines():
        p = line.split()
        if len(p) == 4 and p[0] == "FAMILY" and p[2] in SPELL_FAMILIES and float(p[3]) > 0.0:
            out.append(("aw.%s" % p[1], float(p[3]), [round(float(p[3]) * k, 5) for k in (0.5, 0.75, 1.33, 2.0)]))
        if len(p) == 10 and p[0] == "USE" and p[2] in SPELL_FAMILIES and p[4] in SPELL_CONS:
            f, c, kind, a, b, w = int(p[1]), int(p[3]), p[5], float(p[6]), float(p[7]), float(p[9])
            if kind not in ("Bin", "Piece") and c not in seen:   # the consideration's one shared curve
                seen.add(c)
                if a != 0.0:
                    out.append(("c.%d.a" % c, a, [round(a * k, 5) for k in (0.5, 0.75, 1.33, 2.0)]))
                if kind == "Lin":
                    vals = uniq([max(min(b, 0.0), b + x) for x in (-0.2, -0.1, 0.1, 0.2)], b)
                    if vals:
                        out.append(("c.%d.b" % c, b, vals))
            if kind != "Bin" and w > 0.0:
                out.append(("w.%d.%d" % (f, c), w, [round(w * k, 5) for k in (0.5, 0.75, 1.5, 2.0)]))
    return out


def spell_sets():
    """The spells stage's accepted shared values, as --set entries."""
    return list(SUMMARY["stages"].get("spells", {}).get("kept", []))


def gear_sets():
    """The table the gear stage kept (gear_round.py), as --set entries. It ships nowhere (final_sets): only the joint's with_gear report plays it."""
    return list(SUMMARY["stages"].get("gear", {}).get("kept", []))


def worth_sets():
    """The worth stage's accepted potion values, as --set entries."""
    return list(SUMMARY["stages"].get("worth", {}).get("kept", []))


def stage_gear():
    """WHAT GEAR IS WORTH (EQ-4): gear_round.py's docstring."""
    gear_round.stage(sys.modules[__name__])


def cells_mean(per):
    """per: {cell: [values]} -> the equal-weight mean over the cells of each cell's mean, and its se."""
    ms = [mse(v) for v in per.values() if v]
    n = max(1, len(ms))
    return sum(x[0] for x in ms) / n, math.sqrt(sum(x[1] ** 2 for x in ms)) / n


def stage_spells():
    """THE SPELL CHOICE PASS (marth 11-23: "the spells being chosen were still pretty ineffective"; iaus-sim-v4.md 7). Shared numbers only:
    a class's own rows are the follow stage's.
    RULE of this stage (written before any of its results was read):
      score    the SPELL REGRET (Oracle.h RegretLog): per fight, the sum over the subject's cast decisions of the oracle's paired lead of
               its best castable spell over IAUS's pick, on the gap stage's fights with FIELD-SIZE books (the driver's v4 world), on the
               list worlds (the built-in fixtures hold no field-size pool; with no list in the run, the built-in world), pooled over the
               cells that cast (a cell with no cast decision on the base table is left out), each (cell, world) weighted equally.
      screen   one oracle run per (cell, world, seed) prices EVERY candidate value as an alternate table on the same oracle decisions
               (--regret-alt): d = base regret - the alternate's, paired per fight.
      accept   the best screened value, when d > 2 se, is measured AS THE TABLE on fresh fights (7001..): its regret is lower by more
               than 1.5 se; on the held-out places and books (priced there as an alternate) it is not higher beyond 2 se; and the J rule holds as a FENCE over every
               cell (judge "beta1", fence=True: no class worse, cross-world, as shipped, the Knight floor). Then the screen runs again on
               the new table. One value per round, at most spell_rounds rounds.
      report   per cell and world, on the base table (and on the final one when a value was accepted): regret U per fight, the share of
               cast decisions with a regret, within / cross family, the cause split (fact, weight, gate, hand, sight) and the world's
               effect per cast second / per magicka shortfalls. A report row is never a gate.
    SET CHECK (added with sim bundle A): what was accepted is then played as one set on held-out places and books (held_out_check), and dropped whole when worse."""
    worlds = [w for w in A.worlds if w != "builtin"] or ["builtin"]
    seeds = list(range(GAP_SEEDS0, GAP_SEEDS0 + CFG["spell_seeds"]))
    fresh = list(range(FOLLOW_FRESH0, FOLLOW_FRESH0 + CFG["spell_seeds"]))
    curves, order = final_curves(), scope() or cells()
    knobs = spell_knobs()[:2] if CFG["force"] else spell_knobs()
    st = {"rule": stage_spells.__doc__[stage_spells.__doc__.index("RULE"):], "knobs": [n for n, _, _ in knobs], "kept": [], "rows": [], "report": {}, "casters": [], "complete": False,
          "not_searched": SW_NOT_SEARCHED, "worlds": worlds}
    SUMMARY["stages"]["spells"] = st

    def measure(sets, alts, sd, hold=False, who=None):
        who = order if who is None else who
        res = regret_runs([(w, c, curves, s, sets, tuple(alts), hold) for c in who for w in worlds for s in sd])
        n = len(sd)
        return {(c, w): res[(i * len(worlds) + j) * n:(i * len(worlds) + j + 1) * n] for i, c in enumerate(who) for j, w in enumerate(worlds)}

    base = measure(None, (), seeds)
    for (c, w), parts in base.items():
        st["report"]["%s/%s" % (c, w)] = regret_table(parts)
    casters = [c for c in order if sum(p["dec"][1] for w in worlds for p in base[(c, w)]) > 0]
    st["casters"] = casters
    log("spells: %d knob(s), %d casting cell(s) of %d: %s" % (len(knobs), len(casters), len(order), ",".join(casters)))
    save_summary()
    regs = lambda m: {k: [f[1] for p in parts for f in p["fights"].values()] for k, parts in m.items()}
    paired_cells = lambda a, b: cells_mean({k: [a[k][i] - b[k][i] for i in range(min(len(a[k]), len(b[k])))] for k in a})
    kept, done = [], set()
    for rnd in range(CFG["spell_rounds"] if casters else 0):
        alts = [(n, v) for n, _, vals in knobs if n not in done for v in vals]
        if not alts:
            break
        specs = ["%s=%s" % a for a in alts]
        sets = ",".join(kept) or None
        scr = measure(sets, specs, seeds, who=casters)
        diff = [{k: [f[1] - f[2][i] for p in parts for f in p["fights"].values()] for k, parts in scr.items()} for i in range(len(specs))]
        scored = sorted(((cells_mean(d) + (i,)) for i, d in enumerate(diff)), key=lambda x: -x[0])
        took = False
        for d, se, i in scored:
            row = {"knob": alts[i][0], "shipped": dict((k[0], k[1]) for k in knobs)[alts[i][0]], "value": alts[i][1], "spec": specs[i], "round": rnd + 1, "screen": [round(d, 4), round(se, 4)], "accepted": False}
            if not (d > 2.0 * se and d > 0) and not (CFG["force"] and not st["rows"]):
                row["why"] = "screen: does not lower the regret beyond noise (the best of %d values this round)" % len(specs)
                st["rows"].append(row)
                break
            new, fails = ",".join(kept + [specs[i]]), []
            fd, fse = paired_cells(regs(measure(sets, (), fresh, who=casters)), regs(measure(new, (), fresh, who=casters)))
            row["fresh"] = [round(fd, 4), round(fse, 4)]
            if not fd > 1.5 * fse:
                fails.append("as the table on fresh fights: not confirmed")
            hd, hse = cells_mean({k: [f[1] - f[2][0] for p in parts for f in p["fights"].values()] for k, parts in measure(sets, [specs[i]], seeds, True, casters).items()})   # priced as an alternate on the held-out oracle run: one measurement, not two
            row["held_out"] = [round(hd, 4), round(hse, 4)]
            if hd < -2.0 * hse and hd < 0:
                fails.append("held-out places and books: the regret is higher")
            if not fails or CFG["force"]:
                j = judge("beta1", curves, None, forced=CFG["force"], sets=new, base_sets=sets, fence=True)
                row["fence"] = j["steps"]
                if not j["accepted"]:
                    fails.append("J fence: " + j["why"])
            row["why"] = "; ".join(fails) if fails else "ACCEPTED: lowers the spell regret on the screen and as the table on fresh fights, not worse held out, the J fence holds"
            st["rows"].append(row)
            log("spells round %d  %-22s %-8g -> %-8g screen %+.3f (se %.3f) %s" % (rnd + 1, row["knob"], row["shipped"], row["value"], d, se, row["why"][:140]))
            if not fails:
                row["accepted"] = took = True
                kept.append(specs[i])
                done.add(alts[i][0])
                st["kept"] = kept
            break   # one value per round: the next screen is on the new table
        save_summary()
        if not took:
            break
    if kept:   # THE SET, held out, by IAUS's own U on every cell (choice review R3, R4): the regret prices cast decisions only, and a held-out price was only ever an alternate
        ho = held_out_check(curves, curves, order, None, ",".join(kept))
        st["held_out_set"] = ho
        log("spells: the accepted set held out, start against final: %+.2f (se %.2f) %s" % (ho["pooled"][0], ho["pooled"][1], "holds" if ho["ok"] else "WORSE: the set is dropped"))
        if not ho["ok"]:
            auto_decision("held-out set", "the spells set %s" % " ".join(kept), "rejected", "worse on held-out places and books as a set: " + ho["why"])
            for row in st["rows"]:
                if row.get("accepted"):
                    row["accepted"], row["why"] = False, "DROPPED with the set: IAUS U worse held out (%s)" % ho["why"]
            kept = []
            st["kept"] = kept
    if kept:
        fin = measure(",".join(kept), (), seeds, who=casters)
        st["report_final"] = {"%s/%s" % k: regret_table(parts) for k, parts in fin.items()}
    st["complete"] = True


def gap_search(st, order):
    """(a): the bounded extra search of the knobs that drive the class's (a) divergences (RULE in stage_gap)."""
    knobs, _ = all_knobs()
    train = range(1, CFG["train"] + 1)
    changed = []
    for c in order:
        cl = st["clusters"][c]
        fam_du = {}
        for r in cl["rows"]:
            if r["class"] == "a":
                for f in r["families"]:
                    fam_du[f] = fam_du.get(f, 0.0) + r["dU_per_fight"]
        fams = [f for f, _ in sorted(fam_du.items(), key=lambda kv: -kv[1])[:CFG["gap_families"]]]
        live = SUMMARY["stages"].get("classes", {}).get(c, {}).get("live")
        meta = {n: (t, sh, vals) for n, t, sh, vals in class_knobs(c, knobs)}
        taken = {k.split("=")[0] for k in final_curves()}
        if live is None:   # the class was not searched in this --out: its knobs' order is the liveness screen of the classes stage, which never ran
            st["search"][c] = {"families": fams, "verdict": "NOT SEARCHED: the classes stage has not run for %s in this --out (no liveness list)" % c, "rows": []}
            log("gap search %s: %s" % (c, st["search"][c]["verdict"]))
            continue
        cand = [n for n, _ in live if n in meta and any(n == "family." + f or n.startswith(f + ".") for f in fams) and meta[n][0].format(c=c, v=0).split("=")[0] not in taken][:CFG["gap_knobs"]]
        srch = {"families": fams, "knobs": cand, "rows": []}
        for name in cand:
            tmpl, shared, tried = meta[name]
            mids = [round(shared + (v - shared) / 2.0, 5) for v in tried]
            wide = widen(name, shared, tried, "up") + widen(name, shared, tried, "down")
            vals = [v for v in mids + wide if all(abs(v - t) > 1e-6 for t in tried + [shared])]
            if not vals:
                continue
            base = final_curves()
            res = jmany([req(TW(), c, TR(), base, train)] + [req(TW(), c, TR(), base + [tmpl.format(c=c, v=v)], train) for v in vals])
            cands = sorted(((paired(res[0], x) + (v,)) for x, v in zip(res[1:], vals)), key=lambda x: -x[0])
            sweep = [[x[2], round(x[0], 3), round(x[1], 3)] for x in sorted(cands, key=lambda x: x[2])]
            # G1 (review of 7e883a9a): the best IN-RANGE value and the best WIDENED value are judged separately, so a far value that wins
            # on train never hides an in-range one that would pass (the in-range one may be written; the far one is only ever reported).
            for far in (False, True):
                grp = [x for x in cands if (x[2] in wide) == far]
                if not grp:
                    continue
                d, se, v = grp[0]
                row = {"knob": name, "shared": shared, "best": v, "far": far, "train": [round(d, 3), round(se, 3)], "sweep": sweep, "accepted": False}
                passed = d > 2.5 * se and d >= ACCEPT_MIN_J
                if passed or (CFG["force"] and not far and not srch["rows"]):
                    spec = tmpl.format(c=c, v=v)
                    j = judge(c, base, spec, forced=not passed)
                    row["steps"], row["why"] = j["steps"], j["why"]
                    ok = passed and j["accepted"]
                    if ok and A.decisions == "auto":   # in range or far: the same two gates (class identity, potions) against the class's start table
                        g = card_potion_gate(c, SUMMARY["stages"].get("classes", {}).get(c, {}).get("base", []), base + [spec])
                        row["card_potion"] = g
                        if not g["ok"]:
                            ok, row["why"] = False, "card / potion gate: " + "; ".join(g["fails"])
                            auto_decision("gap far" if far else "class card", "gap search %s %s %g -> %g" % (c, name, shared, v), "rejected", row["why"], cls=c, gate=g)
                        elif far:
                            auto_decision("gap far", "gap search %s %s %g -> %g (past the range tried)" % (c, name, shared, v), "accepted",
                                          "train %+.2f (se %.2f), holdout %+.2f, cross-world mean %+.2f; card and potion gates hold" % (d, se, j["steps"]["holdout"][0], j["steps"]["cross_world"]["mean/" + TR()][0]), cls=c, gate=g)
                    if ok and far and A.decisions == "ask":
                        row["why"] = "PASSES THE RULE PAST THE RANGE TRIED: reported, never shipped"
                        open_decision("gap search %s %s %g -> %g (past the range tried)" % (c, name, shared, v), "train %+.2f (se %.2f), holdout %+.2f, cross-world mean %+.2f: far from the shared curve, marth or the coordinator decides (summary.json stages.gap.search.%s)" % (d, se, j["steps"]["holdout"][0], j["steps"]["cross_world"]["mean/" + TR()][0], c), cls=c)
                    elif ok:
                        row["accepted"] = True
                        if far:
                            row["why"] = "ACCEPTED PAST THE RANGE TRIED: judge + card + potion gates hold"
                        st["kept"].setdefault(c, []).append(spec)
                        changed.append(c)
                else:
                    row["why"] = "train: does not beat noise" if not d > 2.5 * se else "train: beats noise but under %g J" % ACCEPT_MIN_J
                srch["rows"].append(row)
                log("gap search %s %-30s %g -> %g%s train %+.2f (se %.2f) %s" % (c, name, shared, v, " (far)" if far else "", d, se, row["why"][:120]))
            st["search"][c] = srch
            SUMMARY["stages"]["gap"] = st
            save_summary()
        st["search"][c] = srch
    if changed:   # the table moved: the whole-set card check first (it can drop a value), THEN the joint gate on the table that remains, then the gap of each class that took a value measured once more
        SUMMARY["stages"]["gap"] = st
        final = final_curves()
        for c in sorted(set(changed)):
            if A.decisions == "auto":   # the set the gap search added, with the table as it now is, against his start table
                g, dropped = final_card_check(c, SUMMARY["stages"].get("classes", {}).get(c, {}).get("base", []), [k for k in final if k not in st["kept"][c]], st["kept"][c])
                auto_decision("class card", "class card read for %s (gap search)" % c, "rejected" if dropped else "accepted",
                              "accepted %s in the gap stage's (a) search%s: card and potion gates against his start table" % (" ".join(st["kept"][c]) or "none", ("; DROPPED by the whole-set gate: " + " ".join(dropped)) if dropped else ""), cls=c, gate=g, dropped=dropped)
                final = final_curves()
            else:
                open_decision("class card read for %s (gap search)" % c, "accepted %s in the gap stage's (a) search: confirm none leaves his class card before writing" % " ".join(st["kept"][c]), cls=c)
        stage_joint()
        st["joint_after_search"] = SUMMARY["stages"]["joint"]["verdict"]
        final = final_curves()
        for c in sorted(set(changed)):
            for w in A.worlds:
                cl = st["cells"]["%s/%s" % (c, w)]
                n, b0 = cl["seeds"], cl.get("seed_block", GAP_SEEDS0)
                fin = gap_merge(gap_runs([(w, c, final, s, True) for s in cl.get("seed_list") or range(b0, b0 + n)]))   # every seed of the sample (with its refresh blocks)
                g, se = mse([uo - ui for *_, ui, uo in fin["fights"]])
                st["cells"]["%s/%s" % (c, w)]["after_search"] = [round(g, 3), round(se, 3)]
                log("gap %s on %s after the (a) search: %+.2f (se %.2f)" % (c, w, g, se))
    return sorted(set(changed))


def gap_ledger(st, order):
    """(b)-(d) as open decisions (the largest per class, with the evidence) and as ledger rows for iaus-classes.md section 3."""
    L = ["# Oracle-gap ledger rows (tune_driver.py stage gap, %s)" % time.strftime("%Y-%m-%d %H:%M"), "",
         "Paste into Docs/research/2026-11/iaus-classes.md section 3. dU/f = the oracle's per-decision advantage summed per fight (an ordering, not an additive share of the gap).", "",
         "| Id | Classes | What is missing | Road |", "|---|---|---|---|"]
    for c in st["clusters"]:   # every class the stage holds (a scoped run kept the others'); decisions only for the classes in scope
        cl = st["clusters"][c]
        gaps = ", ".join("%s %+.2f (se %.2f)" % (w, st["cells"]["%s/%s" % (c, w)]["gap"], st["cells"]["%s/%s" % (c, w)]["se"]) for w in A.worlds)
        rows = [r for r in cl["rows"] if r["class"] in "bcd" and (r["share"] >= 0.05 or r is cl["rows"][0])][:5]
        for i, r in enumerate(rows):
            L.append("| O-%s-%d | %s | (%s) IAUS %s, oracle %s (%s): dU/f %.2f, %.0f%% of his divergence cost; most in %s. Gap %s | %s |" % (
                c, i + 1, c, r["class"], r["iaus"], r["oracle"], r["kind"], r["dU_per_fight"], 100 * r["share"], r["situations"][0][0] if r["situations"] else "-", gaps, r["why"]))
        if rows and c in order:
            open_decision("oracle gap %s: %d divergence(s) of class b/c/d" % (c, len(rows)), "; ".join("(%s) %s -> %s dU/f %.2f: %s" % (r["class"], r["iaus"], r["oracle"], r["dU_per_fight"], r["why"]) for r in rows) + " (summary.json stages.gap.clusters.%s, <out>/gap-ledger.md)" % c, cls=c, kind="oracle")
    open(os.path.join(A.out, "gap-ledger.md"), "w").write("\n".join(L) + "\n")


LOGI_NO_ROW = {"gold", "gem", "jewelry", "ingredient", "junk"}   # Logistics.h: no default logistics row takes these (Followers.cpp:48-51)
LOGI_GEAR = {"weapon_1h", "weapon_2h", "bow", "armor_body", "armor_head"}   # loot_equipment takes strict upgrades only (LootEquipment.cpp)


def logi_class(kind, base, orc):
    """(c) the oracle does what today's rules have no behaviour for: a sell run, a take of a category no row names, a take of gear the
    upgrade-only rule leaves (gathering to sell); (a) the rest: a row's or an INI value (potion floor, ammo keep target, row params)."""
    if kind == "sell_run":
        return "c", "today's rules never make a sell run mid-dungeon"
    if orc == "orc:take" and kind in LOGI_NO_ROW:
        return "c", "no default row takes %s (Followers.cpp:48-51): a category or a scorer that judges it is missing" % kind
    if orc == "orc:take" and kind in LOGI_GEAR:
        return "c", "loot_equipment takes strict upgrades only: gathering %s to sell is not a behaviour today" % kind
    return "a", "a row's or an INI value decides this %s (potion floor, keep target, row param)" % kind


def stage_logistics():
    """THE LOGISTICS WORLD (Logistics.h; marth 11-12 "Loot sim"): today's loot rules (the baseline) against the loot oracle, per class,
    on the built-in fixture (seeds 7001.., 8 episodes each). Runs only where the simulator has the world (a probe); a list world is
    refused by the simulator with the fields its extract lacks, and that refusal is an open decision. The IAUS loot policy is the
    post-T2 batch: until it exists the stage reports baseline vs oracle. Divergences: (c) the oracle takes what no row takes or makes a
    sell run (a behaviour today's rules do not have), (a) the rest (a row's or an INI value: the potion floor, the keep targets)."""
    st = {"policy": "baseline (today's rules); IAUS loot scorer not built", "cells": {}, "clusters": {}, "lists": {}}
    probe = subprocess.run([A.bin, "--logistics", "1", "--seeds", "1", "--classes", "melee"], capture_output=True, text=True)
    if "LOGI-CHECKS" not in probe.stdout:
        st["verdict"] = "SKIPPED: this simulator has no logistics world (no LOGI-CHECKS line from --logistics)"
        log("logistics: " + st["verdict"])
        SUMMARY["stages"]["logistics"] = st
        return
    order = scope() or CELLS
    seeds = ",".join(str(x) for x in range(7001, 7001 + CFG["logi_seeds"]))
    def one(c):
        cmd = [A.bin, "--logistics", str(CFG["logi_eps"]), "--seeds", seeds, "--classes", c]
        def chk(t):
            if "LOGI-CHECKS" not in t or "=> PASS" not in t.split("LOGI-CHECKS:")[-1] or not re.search(r"^LOGIGAP %s " % re.escape(c), t, re.M):
                raise RuntimeError("logistics run of %s: the model's checks did not pass or no LOGIGAP line:\n%s" % (c, t[-600:]))
        return c, text_run("logi:" + json.dumps(cmd[1:]), cmd, "builtin", check=chk)
    for c, txt in POOL.map(one, order):
        m = re.search(r"^LOGIGAP %s ([-0-9.]+) ([-0-9.]+) (\d+) goldJ=([0-9.]+) potionJ_gap=([-0-9.]+) gold_equivalent_gap=([-0-9.]+) baseline_takes=(\d+) oracle_takes=(\d+) sell_runs=(\d+)" % re.escape(c), txt, re.M)
        cell = dict(zip(("gap", "se", "episodes", "goldJ", "potionJ_gap", "gold_equivalent_gap", "baseline_takes", "oracle_takes", "sell_runs"), [float(x) for x in m.groups()]))
        st["cells"][c] = cell
        rows = []
        for k, n, du in re.findall(r"^LOGIDIS %s (\S+) (\d+) ([-0-9.]+)$" % re.escape(c), txt, re.M):
            kind, b, o = k.split("|")
            cl, why = logi_class(kind, b, o)
            rows.append({"cluster": k, "class": cl, "n": int(n), "dU_per_episode": round(float(du) / cell["episodes"], 3), "why": why})
        rows.sort(key=lambda r: -r["dU_per_episode"])
        st["clusters"][c] = rows
        log("logistics %s: gap %+.2f (se %.2f, %d episodes), potions %+.2f J, gold-equivalent %+.0f g" % (c, cell["gap"], cell["se"], cell["episodes"], cell["potionJ_gap"], cell["gold_equivalent_gap"]))
    for w in [w for w in A.worlds if w != "builtin"]:
        r = subprocess.run([A.bin, "--logistics", "1", "--list", CACHE_DIR + w + ".sim.json"], capture_output=True, text=True)
        st["lists"][w] = (r.stderr.strip() or r.stdout[-200:])[:400]
    if st["lists"]:
        open_decision("logistics on the lists", "the simulator refuses a list logistics world: %s. The list extractor (tools/list_balance) would need containers, gold / MISC / gems / ingredients, vendor chests and gold, armor and potion weights" % next(iter(st["lists"].values())))
    open_decision("logistics VALUE function", "J_log = the potion worth of the bag (combat world, PotionWorth) + kGoldJ x gold-equivalent, kGoldJ = J per gold where gold buys the most J (the first potion); gold is valued LINEARLY, so the gap is mostly gold (%s). Whether gold beyond the potion quota is worth J, and what a gear upgrade is worth in J (a combat-world measurement), is a value choice: marth or the coordinator decides (Q-potion-value analogue)"
                  % ", ".join("%s %+.0f g" % (c, v["gold_equivalent_gap"]) for c, v in list(st["cells"].items())[:3]))
    SUMMARY["stages"]["logistics"] = st


# ── tune 2.11.1: the worth-the-gold table and the IAUS loot table ─────────────────────────────────────────────────────────────────
# One knob = one native member (Tune.h kWorthKnobs / kLootKnobs*): worth.<f> = iaus/ConsumableWorth.h WorthTable::<f>, loot.<f> =
# iaus/LootNeed.h LootTuning::<f>. Values: x0.5 / x0.75 / x1.33 / x2 of the placeholder inside the member's valid range (a 0..1 share stays
# inside 0..1, a count stays >= its smallest meaningful value). Both tables are SHARED (one per game), so every value is judged like a
# global on the pooled cells (`beta1`) with the T1 gates.
WORTH_KNOBS = [("worth.ratioCap", 2.0, [1.0, 1.5, 3.0, 4.0]), ("worth.pressureFull", 1.0, [0.5, 0.75, 1.33, 2.0]),
               ("worth.dangerSpan", 0.34, [0.17, 0.255, 0.45, 0.68]), ("worth.hurtWeight", 1.0, [0.5, 0.75, 1.33, 2.0]),
               ("worth.magickaWinLine", 0.15, [0.075, 0.1125, 0.2, 0.3]), ("worth.staminaWinLine", 0.10, [0.05, 0.075, 0.133, 0.2]),
               ("worth.winNeed", 1.0, [0.5, 0.75]), ("worth.ttlFloorSec", 4.0, [2.0, 3.0, 5.33, 8.0]), ("worth.ttlSpanSec", 6.0, [3.0, 4.5, 8.0, 12.0]),
               ("worth.wealthFrac", 0.25, [0.125, 0.1875, 0.333, 0.5]), ("worth.wealthFloor", 100.0, [50.0, 75.0, 133.0, 200.0]),
               ("worth.costWeight", 1.0, [0.5, 0.75, 1.33, 2.0]), ("worth.scarcityRate", 0.5, [0.25, 0.375, 0.667, 1.0]),
               ("worth.restoreCostScale", 0.25, [0.125, 0.1875, 0.333, 0.5]), ("worth.restoreUseWeight", 0.5, [0.25, 0.375, 0.667, 1.0]),
               ("worth.floor", 0.2, [0.1, 0.15, 0.267, 0.4]), ("worth.foodMinGain", 0.05, [0.025, 0.0375, 0.0667, 0.1])]
# WorthTable members the search leaves alone, and why (test_tune_driver.py: WORTH_KNOBS + WORTH_NOT_SEARCHED = every WorthTable member).
WORTH_NOT_SEARCHED = {"worth.buffTypeReserve": "marth's ruling 11-30 (\"above 3 of one type unlocks that type\"): a number he gave, never a knob",
                      "worth.buffTypeBuyBelow": "marth's ruling 11-30 (\"only buy them if under 10\"): a number he gave, never a knob",
                      "worth.buffTypeAim": "marth's ruling 11-30 (\"Aiming for 10-20 loosely\"): a number he gave, never a knob",
                      "worth.buffTypeRule": "the per-type rule's on / off switch (0 = today's behaviour, --utility v1), not a tuning value",
                      "worth.buffTypeWeightShare": "the loot side's buff-potion weight cap (marth 11-30 \"a reasonable percentage of carry weight\"): no fight reads it, so the fight search cannot move it (a loot-stage knob when the loot search takes WorthTable rows)",
                      "worth.buffRankFortifyHealth": "the ranked buff-potion keep's rank row (marth 11-30 \"Rank + sell displaced\"; iaus/LootNeed.h BuffRankRow): loot side, no fight reads it. PLACEHOLDER",
                      "worth.buffRankResist": "the ranked buff-potion keep's rank row (marth 11-30 \"Rank + sell displaced\"; iaus/LootNeed.h BuffRankRow): loot side, no fight reads it. PLACEHOLDER",
                      "worth.buffRankAttack": "the ranked buff-potion keep's rank row (marth 11-30 \"Rank + sell displaced\"; iaus/LootNeed.h BuffRankRow): loot side, no fight reads it. PLACEHOLDER",
                      "worth.buffRankSkill": "the ranked buff-potion keep's rank row (marth 11-30 \"Rank + sell displaced\"; iaus/LootNeed.h BuffRankRow): loot side, no fight reads it. PLACEHOLDER",
                      "worth.buffRankPool": "the ranked buff-potion keep's rank row (marth 11-30 \"Rank + sell displaced\"; iaus/LootNeed.h BuffRankRow): loot side, no fight reads it. PLACEHOLDER",
                      "worth.buffRankRegen": "the ranked buff-potion keep's rank row (marth 11-30 \"Rank + sell displaced\"; iaus/LootNeed.h BuffRankRow): loot side, no fight reads it. PLACEHOLDER",
                      "worth.buffRankInvisibility": "the ranked buff-potion keep's rank row (marth 11-30 \"Rank + sell displaced\"; iaus/LootNeed.h BuffRankRow): loot side, no fight reads it. PLACEHOLDER"}
LOOT_KNOBS = [("loot.takeThreshold", 0.5, [0.25, 0.375, 0.667, 0.8]), ("loot.needBase", 0.55, [0.275, 0.41, 0.73, 0.9]),
              ("loot.needSlope", 0.45, [0.225, 0.34, 0.6, 0.9]), ("loot.roomKnee", 0.25, [0.125, 0.1875, 0.333, 0.5]),
              ("loot.gold", 1.0, [0.5, 0.75]), ("loot.equipment", 0.8, [0.4, 0.6, 1.0]), ("loot.valuables", 0.75, [0.375, 0.56, 1.0]),
              ("loot.jewelry", 0.75, [0.375, 0.56, 1.0]), ("loot.buffScale", 0.95, [0.475, 0.71, 1.0]), ("loot.foodScale", 0.9, [0.45, 0.675, 1.0]),
              ("loot.healthTarget", 6, [3, 4, 8, 12]), ("loot.staminaTarget", 4, [2, 3, 5, 8]), ("loot.staminaTargetNoWeapon", 2, [0, 1, 3, 4]),
              ("loot.magickaTarget", 5, [2, 3, 7, 10]), ("loot.resistTarget", 2, [1, 3, 4]), ("loot.fortifyTarget", 1, [2, 3])]
# NOT searched, each an open decision with its reason: the lab prices their items at 0 because MFO has no road that uses them, so any
# value found would only say "carry less weight" (soul gems: no recharge road, ClickUp 1dfcuabd356; poisons: no apply road; invisibility,
# regen and lockpicks: not in the fixture; the sale scale: inert while consumableSellRoad is false, no ALCH sell road).
# sim v4 batch L: the rule rows the loot world reads (Loot.h) and the stops lab could not see. After the review of 9689734b ONE of them is searched: the
# batch hold. The others stay out, each for its reason (LOOT_NOT_SEARCHED): a guard timer is a safety rule and not a value trade, gateReadmitSec is marth's
# "no timer" ruling, and the gate rows wait until the lab blocks as often as the field does. Searched on EPISODES only.
LOOT_EPISODE_KNOBS = [("loot.batchHoldMinSec", 3.0, [0.0, 1.5, 6.0])]
_GUARD_WHY = "a guard rule's timer: a safety rule, not a value trade. A value search would only ever shorten the caution (review S2). The loot world reads it (scenarios guard-bar-1117, pending-1117c); marth sets it"
_GATE_WHY = "read by the loot world, NOT searched: the lab's block rate is not the field's (0.20 to 0.68 blocks per follower-minute in the field builds of 11-17 and 11-18 against the lab's 0.19 under those builds' rules, 1 to 3.5 times; no field log exists yet under the events-and-pass rule of 2026-11-24), and the gate knobs are inert or within noise on every set of places, so a value found here says nothing about the game (reviews S6, R7). Searchable once the lab's block rate matches a field log"
_PASS_WHY = "marth's ruling 2026-11-24 (a gate lifts on real events or the player moving through), a rule and not a value trade: gatePassU is the geometric tolerance of \"through the block point\" and gatePassRunU the physical bound that tells a walk from a teleport. Neither is a number a loot value can price"
LOOT_NOT_SEARCHED = {"loot.stealNeedMin": "the theft road exists in the loot world (scenario `thief`), but an ordinary episode holds no owned loose item a Thief needs: no signal to search on. PLACEHOLDER",
                     "loot.stealRiskWeight": "as stealNeedMin: PLACEHOLDER", "loot.stealBountyPerGold": "as stealNeedMin: PLACEHOLDER",
                     "loot.stealBountyRef": "as stealNeedMin: PLACEHOLDER",
                     "loot.gemChargeTrigger": "no weapon-recharge road (ClickUp 1dfcuabd356): a carried gem is worth 0 in the lab",
                     "loot.soulGemTarget": "no weapon-recharge road: a carried gem is worth 0 in the lab",
                     "loot.poisonTarget": "no poison-apply road: a carried poison is worth 0 in the lab",
                     "loot.poisonPowerRef": "no poison-apply road", "loot.poisonWeakScale": "no poison-apply road",
                     "loot.invisTarget": "an invisibility potion is worth 0 in the lab (a sneak road the value does not model)",
                     "loot.regenTarget": "a regen potion is worth 0 in the lab", "loot.lockpickTarget": "no lock-picking road in the lab: a carried pick is worth 0",
                     "loot.saleGoldPerWeight": "inert while LootTuning::consumableSellRoad is false (no ALCH sell road)",
                     "loot.saleWeight": "inert while LootTuning::consumableSellRoad is false (no ALCH sell road)",
                     "loot.guardFreshSec": _GUARD_WHY, "loot.guardUnreadMaxSec": _GUARD_WHY, "loot.guardRepostSec": _GUARD_WHY, "loot.guardBarFloorSec": _GUARD_WHY,
                     "loot.gateReadmitSec": "marth 2026-09-24: 'no timer'. A ruling, not a knob: ships 0 and is never searched",
                     "loot.gateConeDeg": _GATE_WHY, "loot.gateBeyondU": _GATE_WHY, "loot.gateReadmitMoveU": _GATE_WHY, "loot.gateRepeatU": _GATE_WHY, "loot.gateShortU": _GATE_WHY, "loot.gateNearU": _GATE_WHY, "loot.gatePassU": _PASS_WHY, "loot.gatePassRunU": _PASS_WHY,
                     "loot.offClassDwellSec": "an equip notice's dwell (EquipAuthority.cpp OffClassTick): no loot rule reads it, in the game or in the lab"}


def revalidating():
    return bool(getattr(A, "revalidate", False)) and LIVE is not None


def final_sets():
    """The accepted SHARED values THAT SHIP (the spells stage, then the worth stage), as one --set string, or None: what every stage after them plays and every gate grades. The gear
    stage's table is not in it, because no shipped game reads it (gear_round.py NOT_SHIPPED); only the joint's with_gear report plays it.
    TO SHIP THE GEAR TABLE (EQ-6): add gear_sets() here and in stage_worth's base_sets, then search the potions again. --revalidate: the live table's combat shared values (the worth.* a fight reads, t.* w.* aw.* c.* sw.*)."""
    if revalidating():
        return livetab.combat_args(LIVE)[1]
    kept = spell_sets() + worth_sets()
    return ",".join(kept) or None


def live_value(knob):
    """The live table's value of a knob (a float), or None: no --live, or no row of it."""
    for r in (LIVE or {}).get("rows", []):
        if r["knob"] == knob:
            return float(r["value"])
    return None


def knob_candidates(name, compiled, vals):
    """THE ONE PLACE a shared knob's candidates are made (CA-1; shared_search and stage_worth's edge test read it). -> (current, candidates).
    current = the live table's value, else the compiled default (the tuple's). With a live value the candidates are the tuple's values plus the
    compiled default, less any equal to the current one (a candidate equal to the base is never raced; the compiled value is always offered
    back). Without a live row: (compiled, vals) unchanged, so a round without --live searches exactly what it did before."""
    cur = live_value(name)
    if cur is None:
        return compiled, list(vals)
    out = []
    for v in list(vals) + [compiled]:
        if abs(v - cur) > 1e-9 * max(1.0, abs(cur)) and v not in out:
            out.append(v)
    return cur, out


def shared_search(stage, knobs, pooled, train, judge_one, base_sets=None):
    """Coordinate descent over SHARED knobs (one table per game): liveness on the probe seeds, then most sensitive first, each sweep raced
    (race) on the pooled cells, the best value through judge_one (holdout, gates, confirmatory), an accepted value carried into the next
    sweep; a second pass only after something changed. Rows like the classes stage's. A row's "shipped" is the value the search started
    from: the live table's under --live (knob_candidates), else the compiled default."""
    curves = final_curves() if stage == "worth" else []
    cfg = TR()
    probe = range(train[0], train[0] + CFG["probe_seeds"])
    kn = knobs[:1] if CFG["force"] else knobs
    kn = [k for k in ((n,) + tuple(knob_candidates(n, sh, vals)) for n, sh, vals in kn) if k[2]]
    join = lambda xs: ",".join(([base_sets] if base_sets else []) + xs) or None
    w = "builtin" if pooled.startswith(("epi:", "logi:")) else TW()   # the loot world's runs keep the built-in label until slice S4 (their fight has no --list: sim_cmd)
    res = jmany([req(w, pooled, cfg, curves, probe, join([]))] + [req(w, pooled, cfg, curves, probe, join(["%s=%s" % (n, v)])) for n, _, vals in kn for v in (vals[0], vals[-1])])
    live, dead = [], []
    for i, (n, sh, vals) in enumerate(kn):
        best = 0.0
        for r in (res[1 + 2 * i], res[2 + 2 * i]):
            d = [y[0] - x[0] for x, y in zip(res[0], r)]
            if any(abs(x) > 1e-9 for x in d):
                best = max(best, abs(sum(d) / len(d)), 1e-6)
        (live if best > 0.0 else dead).append((best, n, sh, vals))
    live.sort(key=lambda x: -x[0])
    log("%s: %d knobs, %d live, %d dead (%s)" % (stage, len(kn), len(live), len(dead), " ".join(n for _, n, _, _ in dead)))
    kept, rows, done = [], [], set()
    for ps in range(CFG["passes"]):
        moved = False
        for sens, n, sh, vals in live:
            if n in done:
                continue
            b0, rr = race(req(w, pooled, cfg, curves, train, join(kept)), [req(w, pooled, cfg, curves, train, join(kept + ["%s=%s" % (n, v)])) for v in vals], train)
            cands = sorted([(paired(b0, r) + (v,)) for (r, _), v in zip(rr, vals) if r is not None], key=lambda x: -x[0]) or [(-INF, 0.0, vals[0])]
            d, se, v = cands[0]
            spec = "%s=%s" % (n, v)
            row = {"knob": n, "shipped": sh, "best": v, "probe": round(sens, 3), "pass": ps + 1, "train": [round(d, 3), round(se, 3)] if d > -INF else None,
                   "sweep": [[c[2], round(c[0], 3), round(c[1], 3)] for c in sorted(cands, key=lambda x: x[2]) if c[0] > -INF],
                   "raced_out": [(vv, nn) for (r, nn), vv in zip(rr, vals) if r is None], "accepted": False, "spec": spec}
            passed = d > 2.5 * se and d >= ACCEPT_MIN_J
            if passed or (CFG["force"] and not rows):
                j = judge_one(join(kept), join(kept + [spec]), not passed)
                row["steps"], row["why"] = j["steps"], j["why"]
                row["accepted"] = passed and j["accepted"]
            else:
                row["why"] = ("train: does not beat noise" if not d > 2.5 * se else "train: beats noise but under %g J" % ACCEPT_MIN_J) if d > -INF else "train: every value raced out"
            if row["accepted"]:
                kept.append(spec)
                done.add(n)
                moved = True
            rows.append(row)
            log("%s pass %d  %-26s %-8g -> %-8g train %s  %s" % (stage, ps + 1, n, sh, v, row["train"], row["why"]))   # the whole reason: a refused value says why
            SUMMARY["stages"][stage] = {"kept": kept, "rows": rows, "live": [[n2, round(x, 3)] for x, n2, _, _ in live], "dead": [n2 for _, n2, _, _ in dead], "complete": False}
            save_summary()
        if not moved:
            break
    SUMMARY["stages"][stage] = {"kept": kept, "rows": rows, "live": [[n2, round(x, 3)] for x, n2, _, _ in live], "dead": [n2 for _, n2, _, _ in dead], "complete": True}
    save_summary()
    return kept, rows


def stage_worth():
    """THE WORTH-THE-GOLD TABLE (iaus/ConsumableWorth.h WorthTable, feat/consumables). Needs the consumables world (--sim-flags with
    "--consumables on": gold, item values, buff potions and food in the kits, Setup.h FillConsumables), else the cost side is inert and
    the stage refuses. Every value is shared, so it is judged as a global by judge("beta1"): holdout on the pooled cells, many-seed
    gates on every cell at all three configs, fresh-seed cross-world over every world, the Knight floor."""
    if "--consumables on" not in (A.sim_flags or ""):
        raise SystemExit("the worth stage needs --sim-flags \"--consumables on\" (without the consumables kit the worth rule's cost side is inert)")
    curves = final_curves()
    def judge_one(bs, ns, forced):
        return judge("beta1", curves, None, forced=forced, sets=ns, base_sets=bs)
    kept, rows = shared_search("worth", WORTH_KNOBS, "beta1", range(1, CFG["train"] + 1), judge_one, base_sets=",".join(spell_sets()) or None)   # no gear_sets(): the search plays what ships, like every gate after it (review-eq4-2 R1)
    tried = {n: knob_candidates(n, sh, vals)[1] for n, sh, vals in WORTH_KNOBS}   # the same list the search raced (CA-1)
    for r in rows:
        if r["accepted"] and (r["best"] in (min(tried[r["knob"]]), max(tried[r["knob"]]))):
            open_decision("worth %s accepted at the edge of the range tried (%s)" % (r["knob"], r["best"]), "the best value may lie past it (runbook 7); written only after a look")


LOOT_PREFIX = "logi:"   # stage_loot sets it: "epi:" = the loot world's episodes (sim v4 batch L, the default), "logi:" = the stops lab (--loot-world stops)


def loot_judge(bs, ns, forced):
    """The loot table's RULE (the combat RULE carried over, 33.3, with what the logistics world can and cannot measure): holdout on seeds
    8001.. (d > 1.5 se, pooled cells); gates on the 128 train + holdout seeds per cell (no cell worse at the all-cells-at-once bar, none out of
    band); confirmatory on FRESH seeds 9001.. pooled (d > 2 se): the cross-WORLD step cannot run, the simulator refuses a list logistics
    world (34.6: the extracts hold no containers); no Knight floor (a loot value does not change a fight in the lab). In the loot world (episodes) THE GATE ROWS of the candidate's whole table
    against the shipped one on the train places (loot_gate_check, driver P2): a step that commits more crimes or leaves more of what is wanted
    beyond noise is refused here, so the search goes on from a table the final check can keep."""
    row = {"steps": {}, "accepted": False}
    fails = []
    pooled = LOOT_PREFIX + ",".join(CELLS)
    hold = range(8001, 8001 + CFG["hold"])
    b, v = jmany([req("builtin", pooled, TR(), [], hold, bs), req("builtin", pooled, TR(), [], hold, ns)])
    hd, hse = paired(b, v)
    row["steps"]["holdout"] = [round(hd, 3), round(hse, 3)]
    if not hd > 1.5 * hse:
        fails.append("holdout: not confirmed")
    if LOOT_PREFIX == "epi:" and (not fails or forced):
        why, rows = loot_gate_check("train", loot_report(None, False), loot_report(ns, False), note=False)
        row["steps"]["gate_rows"] = {k: v for k, v in rows.items() if v[4] != "ok"}
        if why:
            fails.append("loot gate: " + why)
    if not fails or forced:
        seeds = list(range(7001, 7001 + CFG["train"])) + list(hold)
        res = jmany([req("builtin", LOOT_PREFIX + c, TR(), [], seeds, x) for c in CELLS for x in (bs, ns)])
        gate = {}
        for i, c in enumerate(CELLS):
            d, se = paired(res[2 * i], res[2 * i + 1])
            gate[c] = [round(d, 3), round(se, 3)]
            if worse(d, se, True) or out_of_band(c, d, se):
                fails.append("gate: %s gets worse (%+.2f, se %.2f)" % (c, d, se))
        row["steps"]["gates"] = gate
    if not fails or forced:
        fresh = range(9001, 9001 + CFG["confirm"])
        b, v = jmany([req("builtin", pooled, TR(), [], fresh, bs), req("builtin", pooled, TR(), [], fresh, ns)])
        fd, fse = paired(b, v)
        row["steps"]["fresh"] = [round(fd, 3), round(fse, 3)]
        if not fd > 2.0 * fse:
            fails.append("fresh seeds: not confirmed (%+.2f, se %.2f)" % (fd, fse))
    row["accepted"] = not fails
    row["why"] = "ACCEPTED: holdout, %sper-cell gates, fresh seeds (no list world exists for logistics)" % ("gate rows on the train places, " if LOOT_PREFIX == "epi:" else "") if not fails else "; ".join(fails)
    return row


def stage_loot():
    """THE IAUS LOOT TABLE (iaus/LootNeed.h LootTuning) in the logistics world's IAUS arm (Logistics.h, the native scorer compiled in),
    with the stops' buff potions, food, poisons, soul gems and bolts (--logi-consumables). What a carried buff potion or food is worth
    there comes from the COMBAT world: its uses per fight per class (--consumables on --print-consume, with the final table and the
    accepted worth values), written to <out>/uses.txt first."""
    global LOOT_PREFIX
    if getattr(A, "loot_world", "episodes") == "episodes":
        return stage_loot_episodes()
    LOOT_PREFIX = "logi:"
    curves = final_curves()
    def one(c):
        cmd = [A.bin, "--no-json", "--threads", "1", "--classes", c, "--fights", "48", "--print-consume", "--seeds", ",".join(str(x) for x in range(1, 1 + max(2, CFG["calib_seeds"])))] + world_args("builtin")
        for cv in curves:
            cmd += ["--curve", cv]
        if final_sets():
            cmd += gear_round.sets_args(final_sets())
        def chk(t):
            if "CONSUSE" not in t:
                raise RuntimeError("no CONSUSE line for %s (is --consumables on in --sim-flags?):\n%s" % (c, t[-400:]))
        t = text_run("uses:" + json.dumps(cmd[1:]), cmd, "builtin", check=chk)
        f, u = 0, None
        for m in re.finditer(r"^CONSUSE \d+ (\d+)((?: \d+)+)$", t, re.M):
            f += int(m.group(1))
            xs = [int(x) for x in m.group(2).split()]
            u = xs if u is None else [a + b for a, b in zip(u, xs)]
        return c, [x / max(1, f) for x in u]
    lines = ["%s %s" % (c, " ".join("%.6f" % x for x in u)) for c, u in POOL.map(one, CELLS)]
    open(uses_path(), "w").write("\n".join(lines) + "\n")
    st = {"uses": lines}
    SUMMARY["stages"]["loot_uses"] = st
    kept, rows = shared_search("loot", LOOT_KNOBS, "logi:" + ",".join(CELLS), range(7001, 7001 + CFG["train"]), loot_judge)
    loot_pending()
    if kept:   # driver P3: no held-out check exists in this lab, so nothing it finds is kept
        loot_reject("the stops lab (--loot-world stops) has no held-out places: a table it finds is not checked anywhere. Run the episodes with --loot-places <set>")
    SUMMARY["stages"]["loot"]["complete"] = True
    SUMMARY["stages"]["loot"].pop("final_check", None)
    for n, why in list(LOOT_NOT_SEARCHED.items()) + [(n, "read only by the loot world's episodes (run without --loot-world stops)") for n, _, _ in LOOT_EPISODE_KNOBS]:
        open_decision("loot %s not searched" % n, why + "; the placeholder stays")


def loot_report(sets, heldout):
    """One --loot-report run of every cell on the loot world's places (or the set's held-out places): the value per episode and the gate rows that fail."""
    cmd = [A.bin, "--no-json", "--threads", str(max(1, min(8, os.cpu_count() or 1))), "--loot-report", str(CFG["loot_eps"]), "--classes", ",".join(CELLS),
           "--seeds", ",".join(str(x) for x in range(9501, 9501 + CFG["loot_gate_seeds"]))] + loot_world_args(heldout) + live_loot_args() + gear_round.sets_args(sets)
    asked = list(range(9501, 9501 + CFG["loot_gate_seeds"]))
    return loot_report_parse(text_run("lootrep:" + json.dumps(cmd[1:]), cmd, "builtin", check=lambda t: loot_report_parse(t, asked)), asked)


def loot_report_parse(t, asked):
    """The text of a --loot-report run over the seeds `asked`. FAILS CLOSED: a missing report line, a missing hard or reject row, or a gate row without
    one LOOTSEED value for every seed asked is an error (the paired test would read it as "no difference")."""
    m = re.search(r"value/ep with gold ([-0-9.]+), without ([-0-9.]+) .*gate rows failing: ALL (\d+)", t)
    if "LOOT-REPORT" not in t or not m:
        raise RuntimeError("no LOOT-REPORT line:\n%s" % t[-400:])
    rows = {r.group(1): [float(r.group(2)), r.group(3) == "FAIL"] for r in re.finditer(r"^LOOTGATE ALL\s+(.+?)\s+([-0-9.]+)\s+<=\s+[-0-9.]+\s+(ok|FAIL)$", t, re.M)}
    seeds = {}   # row -> {seed: value}: the paired test's input (LootCli.h LOOTSEED)
    for r in re.finditer(r"^LOOTSEED (\d+) ([-0-9.]+) (.+)$", t, re.M):
        seeds.setdefault(r.group(3), {})[int(r.group(1))] = float(r.group(2))
    missing = [k for k in LOOT_HARD_ROWS + LOOT_REJECT_ROWS if k not in rows]
    if missing:
        raise RuntimeError("the loot report has no gate row %s:\n%s" % (", ".join(missing), t[-400:]))
    for k in rows:
        if sorted(seeds.get(k, {})) != sorted(asked):
            raise RuntimeError("the loot report's row %s has LOOTSEED lines for %d of %d seeds: the paired test cannot read it" % (k, len(set(seeds.get(k, {})) & set(asked)), len(asked)))
    return {"value": float(m.group(1)), "value_no_gold": float(m.group(2)), "gate": rows, "gate_failing": sorted(k for k, v in rows.items() if v[1]), "seeds": seeds}


def loot_values(sets, heldout, which="value"):
    """The mean episode value with gold of every cell, PER SEED ({seed: value}; one --loot-report run a seed, the same seeds and places as loot_report,
    whose value is their mean). Crimes and guard-seen takes are not in it: loot_gate_check judges those. which="value_no_gold": the same runs'
    value WITHOUT the gold term (the gold fence, marth 12-15; read from the same report text, so no new run and no new key)."""
    def one(s):
        cmd = [A.bin, "--no-json", "--threads", "1", "--loot-report", str(CFG["loot_eps"]), "--classes", ",".join(CELLS), "--seeds", str(s)] + loot_world_args(heldout) + live_loot_args() + gear_round.sets_args(sets)
        return s, loot_report_parse(text_run("lootrep:" + json.dumps(cmd[1:]), cmd, "builtin", check=lambda t: loot_report_parse(t, [s])), [s])[which]
    return dict(POOL.map(one, range(9501, 9501 + CFG["loot_gate_seeds"])))


def loot_value_check(shipped, kept):
    """The kept table's value on the held-out places against the shipped table's, PAIRED PER SEED. (reason or None, [d, se])."""
    if not shipped or sorted(shipped) != sorted(kept):
        raise RuntimeError("held-out loot values do not pair: seeds %s against %s" % (sorted(shipped), sorted(kept)))
    d, se = mse([kept[s] - shipped[s] for s in sorted(shipped)])
    lost = d < -HOLD_SET_SE * se and d < -1e-9
    return ("heldout places: value per episode %+.3f (per seed, se %.3f, %d seeds)" % (d, se, len(shipped)) if lost else None), [round(d, 4), round(se, 4)]


def loot_pending():
    """The search is over but the final checks (the gate rows, the held-out places) are not: summary.json must not say `complete` or list a kept table
    until they have run (review E5 of 2d6948a4: a run killed there left kept + complete=True for a table nobody had checked, and the loot rows are
    exempt from the ship flag). The searched values wait in `searched`; stage_loot_episodes puts them back as `kept` only when the checks pass."""
    L = SUMMARY["stages"]["loot"]
    L["searched"], L["kept"], L["complete"], L["final_check"] = list(L["kept"]), [], False, "pending"
    save_summary()


def loot_reject(why):
    """Drop the loot stage's whole kept table, loudly, value by value."""
    L = SUMMARY["stages"]["loot"]
    L["kept_before_reject"], L["kept"], L["rejected"] = list(L.get("searched", L["kept"])), [], why
    for r in L.get("rows", []):
        if r.get("accepted"):
            r["accepted"], r["why"] = False, "DROPPED with the table: " + why
            log("loot %s=%s dropped with the table: %s" % (r["knob"], r["best"], why))
    open_decision("loot table REJECTED (%s)" % " ".join(L["kept_before_reject"]), why, kind="loot gate", verdict="rejected")


LOOT_HARD_ROWS = ("crimes", "guardSeenTakes")   # more of either rejects the table outright (followers never commit detected crimes)


LOOT_REJECT_ROWS = ("leftRR/ep", "goldLeftRR/ep", "roadLeft%", "dibsNear/ep")   # worse beyond noise rejects it too: what "takes less" looks like (loot review R1, R2)
LOOT_ROW_SE = 2.0   # PLACEHOLDER: a row is worse when the kept table's paired per-seed difference is above this many se


def loot_gate_check(name, shipped, kept_rep, note=True):
    """EVERY gate row is a number that must not get worse (every row of kLootBounds is 'at most'). The test is PAIRED PER SEED (loot review R2: one take in 480
    episodes used to flip a row, so every searched table was flagged and the flag meant nothing): d = kept - shipped per seed, worse = mean d > LOOT_ROW_SE se
    and > 0. A REJECT row worse beyond noise rejects the table, and so does ONE more crime or guard-seen take in total (no noise band: a crime is not a
    trade). Any other row worse beyond noise is a note (note=False: a candidate's check, not filed).
    A row or a seed that only one of the two reports has is an error. Returns (reason or None, {row: [shipped, kept, d, se, verdict]})."""
    out, rej, notes = {}, [], []
    if set(shipped["gate"]) != set(kept_rep["gate"]):
        raise RuntimeError("loot gate (%s places): the two reports have other rows: %s" % (name, sorted(set(shipped["gate"]) ^ set(kept_rep["gate"]))))
    for k, v in sorted(kept_rep["gate"].items()):
        a, b = shipped["seeds"].get(k, {}), kept_rep["seeds"].get(k, {})
        if not a or sorted(a) != sorted(b):
            raise RuntimeError("loot gate row %s (%s places): LOOTSEED lines for %d and %d seeds do not pair" % (k, name, len(a), len(b)))
        d, se = mse([b[s] - a[s] for s in sorted(a)])
        verdict = "ok"
        if k in LOOT_HARD_ROWS:
            if v[0] > shipped["gate"][k][0] + 1e-9:
                verdict = "REJECT"
        elif d > LOOT_ROW_SE * se and d > 1e-9:
            verdict = "REJECT" if k in LOOT_REJECT_ROWS else "worse"
        out[k] = [shipped["gate"][k][0], v[0], round(d, 4), round(se, 4), verdict]
        if verdict != "ok":
            (rej if verdict == "REJECT" else notes).append("%s %.3f -> %.3f (per seed %+.3f, se %.3f)" % (k, shipped["gate"][k][0], v[0], d, se))
    if notes and note:
        open_decision("loot table makes gate rows worse than the shipped table beyond noise (%s places)" % name, "; ".join(notes))
    return ("%s places: %s" % (name, "; ".join(rej))) if rej else None, out


def stage_loot_episodes():
    """THE IAUS LOOT TABLE in the loot world (sim v4 batch L, Loot.h: looting in the fight's own place, on the fight's own clock). The 16 score rows
    of LOOT_KNOBS and the batch hold (LOOT_EPISODE_KNOBS) are searched on the mean episode value (LootLab.h Score: fights + potion worth + GoldJ x
    gold + the museum term, less 1000 per crime or guard-seen take BEYOND what the shipped table commits in the same episode, LootLab.h ScoreOver: no
    step can buy value with one, and none is paid for taking less), each candidate through the gate rows on the train places (loot_judge). Then the kept table is CHECKED on the gate (LootLab.h kLootBounds) and, with
    --loot-places, on that set's HELD-OUT places, paired per seed against the shipped table (loot_gate_check): one more crime or guard-seen take, or
    leftRR / goldLeftRR / roadLeft% / dibsNear worse beyond noise, REJECTS the table (kept is emptied, the reason recorded); another row worse beyond
    noise is a note. A table that loses VALUE on the held-out places (loot_value_check: paired per seed, d < -HOLD_SET_SE se) is REJECTED too (under
    --decisions ask: an open decision). Without --loot-places there are no held-out places and NO table is kept.
    What is "wanted" in those rows is the shipped table's verdict on the starting bag, and roadLeft% counts what any road could take: a table that takes
    less cannot read better.
    KNOWN TIE (review): loot.gold and loot.valuables are not independent. native's Valuables road takes coin too (LootTake.cpp), so with valuables in
    the plan the gold row decides only the order."""
    global LOOT_PREFIX
    LOOT_PREFIX = "epi:"
    kept, rows = shared_search("loot", LOOT_KNOBS + LOOT_EPISODE_KNOBS, "epi:" + ",".join(CELLS), range(7001, 7001 + CFG["train"]), loot_judge)
    loot_pending()
    for n, why in LOOT_NOT_SEARCHED.items():
        open_decision("loot %s not searched" % n, why + "; the placeholder stays")
    st = {"places": getattr(A, "loot_places", "") or "fixtures", "kept": kept}
    for name, held in (("train", False),) + ((("heldout", True),) if getattr(A, "loot_places", "") else ()):
        b, k = loot_report(None, held), loot_report(",".join(kept) or None, held)
        st[name] = {"shipped": b, "kept": k}
        why, st[name]["rows"] = loot_gate_check(name, b, k)
        if why:
            st["rejected"] = "; ".join(x for x in (st.get("rejected"), why) if x)
        if held and kept:
            lost, st["heldout_value"] = loot_value_check(loot_values(None, True), loot_values(",".join(kept), True))
            log("loot: the kept table on the held-out places, value %+.3f (se %.3f): %s" % (st["heldout_value"][0], st["heldout_value"][1], "LOSES" if lost else "not worse beyond noise"))
            if lost and A.decisions == "auto":
                st["rejected"] = "; ".join(x for x in (st.get("rejected"), lost) if x)
            elif lost:
                open_decision("loot table loses value on the held-out places", lost + ": the kept values are not confirmed off the places they were searched on")
            # THE GOLD FENCE (marth 12-15, "Gold: today's rate + fence"): gold counts at today's rate in the value above, and a winner must not
            # lose with gold left out either (linear gold rewards carrying everything sellable). Same runs, the report's value without gold.
            lost_ng, st["heldout_value_no_gold"] = loot_value_check(loot_values(None, True, "value_no_gold"), loot_values(",".join(kept), True, "value_no_gold"))
            log("loot: gold fence, the kept table on the held-out places WITHOUT gold, value %+.3f (se %.3f): %s" % (st["heldout_value_no_gold"][0], st["heldout_value_no_gold"][1], "LOSES" if lost_ng else "not worse beyond noise"))
            if lost_ng and A.decisions == "auto":
                st["rejected"] = "; ".join(x for x in (st.get("rejected"), "gold fence (gold left out): " + lost_ng) if x)
            elif lost_ng:
                open_decision("loot table loses value with gold left out", lost_ng + ": the gold fence (marth 12-15) is not met")
    if not getattr(A, "loot_places", ""):
        open_decision("loot table not checked on held-out places", "the episodes had no held-out places; run with --loot-places <set> (needs ~/.cache/mfo-env and <set>.loot.json)")
        if kept:
            st["rejected"] = "; ".join(x for x in (st.get("rejected"), "no --loot-places: no held-out check, so no table is kept") if x)
    if st.get("rejected"):
        loot_reject(st["rejected"])
    else:
        SUMMARY["stages"]["loot"]["kept"] = kept
    SUMMARY["stages"]["loot"]["complete"] = True
    SUMMARY["stages"]["loot"].pop("final_check", None)
    open_decision("loot.gold is tied with loot.valuables", "native's Valuables road takes coin too, so the two rows are not independent: read a kept loot.gold with that in mind")
    SUMMARY["stages"]["loot_world"] = st


def stage_globals():
    curves = final_curves()
    seeds = range(5001, 5001 + CFG["global_seeds"])
    rows = []
    for name, shipped, vals in (GLOBALS[:1] if CFG["force"] else GLOBALS):
        if not_searched(name):
            continue
        for v in (vals[:1] if CFG["force"] else vals):
            st = "%s=%s" % (name, v)
            res = jmany([req(TW(), c, g, curves, seeds, s) for c in CELLS for g in CONFIGS for s in (None, st)])
            row = {"set": st, "shipped": shipped, "per_class": {}, "switch_per_min": {}, "verdict": ""}
            fails, i, pooled = [], 0, {}
            for c in CELLS:
                for g in CONFIGS:
                    b, n = res[i], res[i + 1]
                    i += 2
                    d, se = paired(b, n)
                    row["per_class"]["%s/%s" % (c, g)] = [round(d, 3), round(se, 3)]
                    pooled.setdefault(g, []).append([y[0] - x[0] for x, y in zip(b, n)])
                    if worse(d, se, True) or out_of_band(c, d, se):
                        fails.append("%s worse at %s (%+.2f, se %.2f)" % (c, g, d, se))
                    if g == TR():
                        row["switch_per_min"][c] = [round(sw_rate(b), 1), round(sw_rate(n), 1)]
            for g in CONFIGS:
                dd = [sum(col) / len(col) for col in zip(*pooled[g])]
                d = sum(dd) / len(dd)
                se = math.sqrt(sum((x - d) ** 2 for x in dd) / (len(dd) - 1) / len(dd)) if len(dd) > 1 else 0.0
                row["pooled_" + g] = [round(d, 3), round(se, 3)]
            d, se = row["pooled_" + TR()]
            rise = max((n / o - 1.0) if o > 0 else 0.0 for o, n in row["switch_per_min"].values())
            row["max_switch_rise_pct"] = round(100.0 * rise, 1)
            if not (d > 2.5 * se and d >= ACCEPT_MIN_J):
                row["verdict"] = "KEPT: does not beat noise on fresh seeds"
            elif fails:
                row["verdict"] = "REJECTED: " + "; ".join(fails[:4])
            else:
                lists = {}
                for w in [w for w in A.worlds if w != TW()]:   # the other worlds (a generalized round: the lists; a specialized one: none, D2 = A)
                    ls = range(5001, 5001 + CFG["list_global_seeds"])
                    r2 = jmany([req(w, c, TR(), curves, ls, s) for c in CELLS for s in (None, st)])
                    per = [[y[0] - x[0] for x, y in zip(r2[2 * k], r2[2 * k + 1])] for k in range(len(CELLS))]
                    dd = [sum(col) / len(col) for col in zip(*per)]
                    ld = sum(dd) / len(dd)
                    lse = math.sqrt(sum((x - ld) ** 2 for x in dd) / (len(dd) - 1) / len(dd)) if len(dd) > 1 else 0.0
                    lists[w] = [round(ld, 3), round(lse, 3)]
                    if worse(ld, lse):
                        fails.append("worse on %s (%+.2f, se %.2f)" % (w, ld, lse))
                row["lists_" + TR()] = lists
                kf = {}
                for w in A.worlds:   # a shared value moves the Knight's fights too: his guard floor must hold with it
                    o, n = knight_floor(w, "knight", curves), knight_floor(w, "knight", curves, st)
                    fails += floor_fails(o, n, kf, w, lambda g, a, b: "Knight guard floor on %s %s %.1f -> %.1f" % (w, g, a, b))
                row["knight_floor"] = kf
                if fails:
                    row["verdict"] = "REJECTED: " + "; ".join(fails)
                elif rise > 0.10:
                    row["verdict"] = "BEATS NOISE, NOT APPLIED: decision switching rises by %.0f%% for some class and J does not price switching" % (100.0 * rise)
                else:
                    row["verdict"] = "PASSES RULE"
            rows.append(row)
            emit_run("beta1", "tune global %s (%s; pooled %+.2f J, se %.2f)" % (st, row["verdict"][:40], d, se), curves, st)
            log("globals %s: pooled %s  max switching rise %.0f%%  %s" % (st, arms_text(lambda x: row["pooled_" + x]), 100.0 * rise, row["verdict"]))
            SUMMARY["stages"]["globals"] = rows
            save_summary()
    for r in rows:
        if r["verdict"].startswith("PASSES") or r["verdict"].startswith("BEATS"):
            open_decision("global %s" % r["set"], "%s; pooled %s %+.2f (se %.2f), switching rise %.0f%%. A shared default is a design value: marth or the coordinator decides (t.powerCd is also a ruling: 10 s rows; t.momentum is the anti-thrash term)" % (r["verdict"], TR(), r["pooled_" + TR()][0], r["pooled_" + TR()][1], r["max_switch_rise_pct"]))
    SUMMARY["stages"]["globals"] = rows


CONSTS = [("kCloseSlack", 1.15, [1.0, 1.3]), ("kMinimumFrac", 0.4, [0.3, 0.5]), ("kRangeVeto", 1.15, [1.0, 1.3]), ("kPostureDist", 1200.0, [900.0, 1500.0])]


def stage_consts():
    curves = final_curves()
    seeds = range(5001, 5001 + CFG["const_seeds"])
    rows = []
    for name, shipped, vals in (CONSTS[:1] if CFG["force"] else CONSTS):
        for v in (vals[:1] if CFG["force"] else vals):
            # tune 2.11.1: a RUNTIME knob of the run.sh build (--set const.<name>, run.sh RUNTIME CONSTANTS), no rebuild; proven equal to the
            # const_probe.sh variant binaries (iaus-sim-v2.md 36). const_probe.sh stays for a constant run.sh does not expose.
            res = jmany([req(TW(), c, g, curves, seeds, st) for c in CELLS for g in CONFIGS for st in (None, "const.%s=%s" % (name, v))])
            row, i, pooled, same = {"const": name, "was": shipped, "value": v}, 0, {}, True
            for c in CELLS:
                for g in CONFIGS:
                    pooled.setdefault(g, []).append([y[0] - x[0] for x, y in zip(res[i], res[i + 1])])
                    same = same and all(abs(x) < 1e-9 for x in pooled[g][-1])
                    i += 2
            for g in CONFIGS:
                dd = [sum(col) / len(col) for col in zip(*pooled[g])]
                d = sum(dd) / len(dd)
                se = math.sqrt(sum((x - d) ** 2 for x in dd) / (len(dd) - 1) / len(dd)) if len(dd) > 1 else 0.0
                row[g] = [round(d, 3), round(se, 3)]
            d, se = row[TR()]
            row["verdict"] = "NO EFFECT IN THE LAB: every fight is identical (nothing reads it here, or the probe did not reach it)" if same else "BEATS NOISE" if d > 2.5 * se and d >= ACCEPT_MIN_J and all(row[x][0] > -2 * row[x][1] for x in shipcfg.gates()) else "the shipped value holds"
            if row["verdict"] == "BEATS NOISE":
                open_decision("constant %s %s -> %s" % (name, shipped, v), "pooled %s %+.2f (se %.2f): a constexpr in native/iaus, changed only by its own reviewed edit (kRangeVeto also exists as literals in three Catalogue.cpp curves)" % (TR(), d, se))
            rows.append(row)
            log("consts %s=%s: %s  %s" % (name, v, arms_text(row.get), row["verdict"]))
            SUMMARY["stages"]["consts"] = rows
            save_summary()
    SUMMARY["stages"]["consts"] = rows


def stage_floor():
    curves = final_curves()
    out = {}
    for w in A.worlds:
        for cls in (KNIGHTS[:1] if CFG["force"] else KNIGHTS):
            out["%s/%s" % (cls, w)] = fl = knight_floor(w, cls, curves, final_sets(), report=True)
            if fl.get("measured") is False:   # no taunted foe in this round's game: his whole guard is reported, no floor is claimed
                log("floor %s on %s: not measured: %s; guard over every blow: %s" % (cls, w, fl["why"], fl["guardAll"]))
                continue
            a, b = shipcfg.pair()
            na, nb = (x.lower() for x in floor_names())
            log("floor %s on %s: %s %.1f, %s %.1f  (why, %s: %s)" % (cls, w, na, fl[a], nb, fl[b], nb, fl[b + "_why"]))
            if min(fl[a], fl[b]) < 60.0:
                open_decision("Knight guard floor under 60%%: %s on %s" % (cls, w), "%s %.1f, %s %.1f; unguarded blows by cause (%% of all blows under 2+ own-taunted foes), %s: %s. marth's floor is a hard requirement (Q-S-5): the fix is a mechanism change (the hold / renewal / rest of the guard, or a taunt-count term), not a table value" % (na, fl[a], nb, fl[b], nb, fl[b + "_why"]))
    SUMMARY["stages"]["floor"] = out


GUARD_ROWS = ("inc/f", "guardAll%", "blk/f", "blkSp%", "blkCost", "guardBrk/f", "guardBrkAll/f", "blkAll/f", "blkNoSp/f")   # sim.cpp Metrics, the price of a blocked hit


def guard_report(world, curves, sets):
    """What the guard cost the followers of the final table in this world: means over the cells' natural brackets, per blow or per blocked hit where the row is one. The guard breaks are a
    MODEL (ship_rows.py guardBreak), so their share is printed in every round summary."""
    cmd = [A.bin, "--no-json", "--threads", str(A.jobs), "--classes", pooled("beta1"), "--seed", "1", "--fights", "8", "--rating", "0", "--baseline", "/dev/stdout"] + world_args(world) + CONFIGS[TR()]
    for c in curves:
        cmd += ["--curve", c]
    if sets:
        cmd += gear_round.sets_args(sets)
    rows = {}
    for m in re.finditer(r"^([^|\n]+)\|natural\|([^=\n]+)=([-0-9.e+]+)$", text_run("guard:" + json.dumps(cmd[1:]), cmd, world), re.M):
        if m.group(2) in GUARD_ROWS:
            rows.setdefault(m.group(1), {})[m.group(2)] = float(m.group(3))
    s = {k: sum(r.get(k, 0.0) for r in rows.values()) for k in GUARD_ROWS}
    if not rows or not s["inc/f"] > 0.0:
        raise RuntimeError("guard report on %s: no blow landed on any follower, or the simulator printed no guard rows" % world)
    by = lambda k, n: round(sum(max(0.0, r.get(k, 0.0)) * r.get(n, 0.0) for r in rows.values()) / s[n], 1) if s[n] > 0.0 else None
    return {"guarded%": by("guardAll%", "inc/f"), "blocked_hits/f": round(s["blk/f"] / len(rows), 2), "stamina_at_hit%": by("blkSp%", "blk/f"), "stamina_paid": by("blkCost", "blk/f"),
            "breaks/f": round(s["guardBrk/f"] / len(rows), 3), "breaks%": round(100.0 * s["guardBrk/f"] / s["blk/f"], 1) if s["blk/f"] > 0.0 else None,
            "breaks_all/f": round(s["guardBrkAll/f"] / len(rows), 3), "refused/f": round(s["blkNoSp/f"] / len(rows), 3), "cells": len(rows)}


POSTURE0 = 11001   # stage_posturecheck's own seeds: nothing else reads them (1.. to 9501.. are the other stages', see GAP_SEEDS0)
POSTURE_ALPHA, POSTURE_POOLED_Z = 0.05, 2.0   # Holm over every (world, cell) tested; the pooled mean of one world, no floor


def own_meter(world):
    """The list has a posture meter of its own in the game (its combatmods.json): posture=off is a rule nobody there plays, so it holds nothing."""
    return world != "builtin" and bool(json.load(open(CACHE_DIR + world + ".combatmods.json")).get("poise", {}).get("present"))


def posture_judge(cell_of, own, pooled_of):
    """The verdict of stage_posturecheck. cell_of: {(world, cell): (final - incumbent J, se)}. own: the cells with a value of their own. pooled_of: {world: the same over its cells}.
    -> (failing [(world, cell, d, se)], the cells whose values are held, the failing cells with nothing of their own to hold, the worlds that lose as a whole).
    A CELL fails like the oracle gate's: HOLM at POSTURE_ALPHA over every cell tested AND a loss of at least ACCEPT_MIN_J (2 se without either flagged a truly equal table in three rounds of four)."""
    low = holm({k: p_rise(-d, se) for k, (d, se) in cell_of.items()}, POSTURE_ALPHA)
    bad = [(w, c, d, se) for (w, c), (d, se) in cell_of.items() if (w, c) in low and d <= -ACCEPT_MIN_J]
    names = sorted({c for _, c, _, _ in bad})
    return bad, [c for c in names if c in own], [c for c in names if c not in own], sorted(w for w, (d, se) in pooled_of.items() if d < -POSTURE_POOLED_Z * se)


def stage_posturecheck():
    """THE FINAL CHECK UNDER THE GAME'S OWN STAGGER RULES (posture-and-chaos-plan.md 1.4): the round is fought with a posture meter in every world, and most lists have none. Every final
    table and the incumbent play the same paired seeds with --ship-set posture=off. A cell that fails posture_judge: its values are HELD (withheld from the table, said in the
    summary), and the joint gate then grades the table without them. A failing cell without a value of its own has nothing to hold: it keeps the incumbent rows it plays already, the rest of the table
    ships and the loss is an open decision (the shared or the companions' values do it). Only a world whose cells lose together holds the whole table. A list with a meter of its own is
    left out: nobody there plays without it. Not under --ship legacy: no meter was given to anyone."""
    st = {"cells": {}, "pooled": {}, "held": [], "withheld": [], "incumbent": [], "whole": [], "skipped": [], "guard": {}, "verdict": ""}
    if shipcfg.STATE["mode"] == "legacy":
        st["verdict"] = "not run: --ship legacy plays no posture default"
        SUMMARY["stages"]["posturecheck"] = st
        return
    curves, fsets = final_curves(), final_sets()
    for w in A.worlds:
        st["guard"][w] = g = guard_report(w, curves, fsets)
        log("guard on %s: %s" % (w, " ".join("%s=%s" % kv for kv in g.items())))
    if not (curves or fsets):
        st["verdict"] = "no accepted value: nothing to check"
        SUMMARY["stages"]["posturecheck"] = st
        return
    arm = shipcfg.with_set(TR(), "posture=off")
    st["skipped"] = [w for w in A.worlds if own_meter(w)]
    worlds = [w for w in A.worlds if w not in st["skipped"]]
    if not worlds:
        st["verdict"] = "nothing to check: every list has a posture meter of its own"
        SUMMARY["stages"]["posturecheck"] = st
        return
    seeds = list(range(POSTURE0, POSTURE0 + CFG["train"] + CFG["hold"]))
    keys = [(w, c) for w in worlds for c in cells()]
    res = jmany([r for w, c in keys for r in (req(w, c, arm, [], seeds), req(w, c, arm, curves, seeds, sets=fsets))])
    got = {k: paired(res[2 * i], res[2 * i + 1]) for i, k in enumerate(keys)}
    own = {c.split(":")[0] for c in curves}
    each = {k: [y[0] - x[0] for x, y in zip(res[2 * i], res[2 * i + 1])] for i, k in enumerate(keys)}
    pooled_of = {w: mse([sum(v) / len(v) for v in zip(*(each[(w, c)] for c in cells()))]) for w in worlds}   # one number a seed: the mean over the world's cells
    bad, held, none, whole = posture_judge(got, own, pooled_of)
    st["cells"] = {"%s/%s" % (c, w): [round(d, 3), round(se, 3)] for (w, c), (d, se) in got.items()}
    st["pooled"] = {w: [round(d, 3), round(se, 3)] for w, (d, se) in pooled_of.items()}
    st["held"], st["incumbent"], st["whole"], st["withheld"] = held, none, whole, [c for c in curves if c.split(":")[0] in held]
    SUMMARY["withheld"] = SUMMARY.get("withheld", []) + [c for c in st["withheld"] if c not in SUMMARY.get("withheld", [])]
    st["verdict"] = "PASS" if not (bad or whole) else "FAIL: " + "; ".join(["%s on %s %+.2f (se %.2f)" % (c, w, d, se) for w, c, d, se in bad] + ["every cell of %s together %+.2f (se %.2f)" % ((w,) + tuple(pooled_of[w])) for w in whole])
    log("posturecheck (%s): %s" % (arm, st["verdict"]))
    if bad or whole:
        open_decision("POSTURE CHECK FAILED: %s" % ", ".join(held + none + whole), "worse than the incumbent under the vanilla stagger rules (posture=off): %s. Held: %s%s%s" % (
            st["verdict"][6:], " ".join(st["withheld"]) or "no value", "; %s no value of its own, it keeps the incumbent rows it plays already and the rest ships: the shared or the companions' values lose there" % (
                ", ".join(none) + (" has" if len(none) == 1 else " have")) if none else "", "; the whole table is held for %s" % ", ".join(whole) if whole else ""), kind="posture", verdict="rejected")
    SUMMARY["stages"]["posturecheck"] = st


FOE0 = 12001   # stage_foeways' own seeds, as many as the posture check's; every behaviour and both tables play the same ones
FOE_LOOK = "foelook:"   # the result store's text rows of the looks at the held-out behaviours (foe_look); no result, never served or reused


def foe_judge(cell_of, pooled_of, list_of):
    """The verdict of stage_foeways, the posture check's rule (posture_judge) with one more dimension. cell_of: {(way, cell): (final - base J, se)}; pooled_of: {way: the same over its cells};
    list_of: {(way, world): the same over the cells in ONE world} (MFO-B1251: a cell pools its worlds, so a loss on one list alone counts a fraction there).
    -> ([(way, cell)] that lose, [way] whose cells lose together, [(way, world)] where they lose together). SEVERAL COMPARISONS AT ONCE: Holm at POSTURE_ALPHA over all (way, cell), and a loss
    of at least ACCEPT_MIN_J; for the pooled means worse() (2 se and its 0.05 J) and Holm over the ways, because a truly equal table meets six of them; the same over all (way, world)."""
    low = holm({k: p_rise(-d, se) for k, (d, se) in cell_of.items()}, POSTURE_ALPHA)
    together = lambda of: sorted(k for k in holm({k: p_rise(-d, se) for k, (d, se) in of.items()}, POSTURE_ALPHA) if worse(*of[k]))
    return sorted(k for k in low if cell_of[k][0] <= -ACCEPT_MIN_J), together(pooled_of), together(list_of)


def foe_blind(ses, tests, floor):
    """The loss that a comparison with the middle one of these standard errors flags in half the rounds: Holm's first step over so many tests, in J (never under the rule's own floor)."""
    return round(max(floor, statistics.NormalDist().inv_cdf(1.0 - POSTURE_ALPHA / tests) * sorted(ses)[len(ses) // 2]), 2) if ses else None


def foe_sees(blind, lists):
    """What a PASS of stage_foeways is worth: the loss each of its three comparisons flags in half the rounds (foe_blind). The one wording of the log, the decision and the report."""
    return ("not flagged does not mean no loss: in half the rounds the check sees a loss against one behaviour of about %.2f J of all classes and lists together, of about %.2f J of one class (averaged over the %d list(s)) and of about %.2f J "
            "of all classes on one list, at the middle noise of its kind; a smaller one more seldom, and on the noisiest class or list a larger one can go unseen" % (blind["together"], blind["class"], lists, blind["list"]))


def foe_look(table, ways, verdict):
    """A LOOK AT THE HELD-OUT BEHAVIOURS, kept (MFO-B1252). The result store is shared by every round of the machine, so a new --out does not forget it (a round with another --store does not see it).
    ways: foe_ways(). Earlier looks are those at the same HELD-OUT rows (names and values), whatever the played ones were, counted once per (table, live base, --out): a finished round started again is
    no new look (MFO-B1258). A record from before that names neither rows nor base: it counts when its hash of all behaviours is this one's, and its base matches any.
    -> the record, with how many such looks the store held before it, and how many of them at another table or base."""
    seen = [json.loads(STORE.text(k)) for k in STORE.text_keys() if k.startswith(FOE_LOOK)]
    real = lambda p: os.path.realpath(p) if p else ""   # MFO-B1273: one folder however it was typed; a record without one stays without
    seen = [x for x in seen if (x["heldout"] == ways["heldrows"] if "heldout" in x else x.get("behaviours") == ways["hash"])]
    rec = {"date": time.strftime("%Y-%m-%d %H:%M:%S"), "table": table, "base": livetab.sha(LIVE) if LIVE is not None else "", "behaviours": ways["hash"], "heldout": ways["heldrows"], "verdict": verdict,
           "out": real(getattr(A, "out", ""))}
    now = (rec["table"], rec["base"], rec["out"])
    looks = {(x.get("table"), x.get("base", rec["base"]), real(x.get("out", ""))) for x in seen} - {now}
    STORE.put_text("%s%s:%d" % (FOE_LOOK, ways["hash"], time.time_ns()), json.dumps(rec))
    return dict(rec, store=STORE.path, earlier=len(looks), other_tables=sum(x[:2] != now[:2] for x in looks))


def foe_play(ways, who, curves, fsets):
    """Base and final table against each of `ways`, every world, the cells `who`: {way: {"base", "final" (mean J), "diff": [d, se], "cells": {cell: [d, se]}, "worlds": {world: [d, se]}}}.
    d, se: paired seed by seed. A cell pools its worlds, a behaviour's mean is one number a seed and world: the mean over its cells."""
    seeds = list(range(FOE0, FOE0 + CFG["train"] + CFG["hold"]))
    keys = [(y, w, c) for y in ways for w in A.worlds for c in who]
    res = jmany([r for y, w, c in keys for r in (req(w, c, foe_arm(TR(), y), [], seeds), req(w, c, foe_arm(TR(), y), curves, seeds, sets=fsets))])
    got = {k: (res[2 * i], res[2 * i + 1]) for i, k in enumerate(keys)}
    each = {k: [y[0] - x[0] for x, y in zip(*v)] for k, v in got.items()}
    mean = lambda y, arm: sum(r[0] for w in A.worlds for c in who for r in got[(y, w, c)][arm]) / (len(A.worlds) * len(who) * len(seeds))
    world = lambda y, w: [sum(v) / len(v) for v in zip(*(each[(y, w, c)] for c in who))]
    return {y: {"base": mean(y, 0), "final": mean(y, 1), "diff": mse([d for w in A.worlds for d in world(y, w)]), "cells": {c: mse([d for w in A.worlds for d in each[(y, w, c)]]) for c in who},
                "worlds": {w: mse(world(y, w)) for w in A.worlds}} for y in ways}


def stage_foeways():
    """THE TABLE AGAINST EACH WAY THE FOES CAN BEHAVE (MFO-B1240). The search and every mean of the round meet the drawn mix, so a table that wins there may still lose against one behaviour.
    Before anything is kept the final table and its base play forced runs against every behaviour that can be drawn (FoeMix.h kFoeWays), in every world of the run, under the training
    configuration, on seeds nothing else reads, and foe_judge asks of each, per class, over all classes and lists, and over all classes on each list: not worse. Only the cells the table can move play (moved_cells; all of them when it holds a shared value): on the
    others both arms are one command. A table that passes meets the HELD-OUT behaviours once more under the same rule. They are played here and nowhere else, and this stage chooses nothing: it
    refuses the whole table or lets it through (ship_state). Every such look is recorded (foe_look)."""
    if not foe_mix_on():
        SUMMARY["stages"]["foeways"] = {"verdict": "not run: this round's game does not draw how the foes behave (foeMix)"}
        return
    curves, fsets, ways = final_curves(), final_sets(), foe_ways()
    st = SUMMARY["stages"]["foeways"] = {"ways": ways["hash"], "table": curves, "sets": fsets, "arm": TR(), "seeds": [FOE0, FOE0 + CFG["train"] + CFG["hold"] - 1], "worlds": list(A.worlds),
                                         "behaviours": {}, "bad": [], "whole": [], "lists": [], "weakest": None, "verdict": "interrupted"}
    joint = SUMMARY["stages"].get("joint", {}).get("verdict", "not run")
    if not (curves or fsets):
        st["verdict"] = "no accepted value: nothing to check"
        return
    if joint != "PASS":
        st["verdict"] = "not run: the joint gate has refused the table already"
        return
    who = cells() if fsets else [c for c in cells() if any(c in moved_cells(k.split(":")[0]) for k in curves)]
    if not who:
        st["verdict"] = "FAIL: no cell of this run plays the table"
        return
    st["cells"] = who
    for held, names in ((False, ways["played"]), (True, ways["heldout"])):
        if not names or st["bad"] or st["whole"] or st["lists"]:   # a refused table never meets the held-out ones
            break
        got = foe_play(names, who, curves, fsets)
        cell_of = {(y, c): v for y, g in got.items() for c, v in g["cells"].items()}
        list_of = {(y, w): v for y, g in got.items() for w, v in g["worlds"].items()}
        bad, whole, lists = foe_judge(cell_of, {y: g["diff"] for y, g in got.items()}, list_of)
        st["bad"] += [list(k) for k in bad]
        st["whole"] += whole
        st["lists"] += [list(k) for k in lists]
        rnd = lambda v: [round(x, 3) for x in v]
        for y, g in got.items():
            st["behaviours"][y] = {"held_out": held, "base": round(g["base"], 2), "final": round(g["final"], 2), "diff": rnd(g["diff"]), "cells": {c: rnd(v) for c, v in g["cells"].items()}, "worlds": {w: rnd(v) for w, v in g["worlds"].items()}}
            log("foeways %s%s: base %.2f, final %.2f, %+.2f (se %.2f)" % (y, " (held out)" if held else "", g["base"], g["final"], g["diff"][0], g["diff"][1]))
        if not held:
            st["blind"] = {"together": foe_blind([g["diff"][1] for g in got.values()], len(got), 0.05 * U_SCALE), "class": foe_blind([v[1] for v in cell_of.values()], len(cell_of), ACCEPT_MIN_J),
                           "list": foe_blind([v[1] for v in list_of.values()], len(list_of), 0.05 * U_SCALE)}
    st["weakest"] = min(st["behaviours"], key=lambda y: st["behaviours"][y]["diff"][0])
    why = ["%s against %s %+.2f (se %.2f)" % ((c, y) + tuple(st["behaviours"][y]["cells"][c])) for y, c in st["bad"]] + ["every class together against %s %+.2f (se %.2f)" % ((y,) + tuple(st["behaviours"][y]["diff"])) for y in st["whole"]] + [
        "every class together against %s on %s %+.2f (se %.2f)" % ((y, w) + tuple(st["behaviours"][y]["worlds"][w])) for y, w in st["lists"]]
    st["verdict"] = "PASS" if not why else "FAIL: " + "; ".join(why)
    wk = st["behaviours"][st["weakest"]]
    sees = foe_sees(st["blind"], len(A.worlds))
    log("foeways: %s; weakest: %s, base %.2f, final %.2f, %+.2f (se %.2f); %s" % (st["verdict"], st["weakest"], wk["base"], wk["final"], wk["diff"][0], wk["diff"][1], sees))
    if any(b["held_out"] for b in st["behaviours"].values()):
        st["look"] = lk = foe_look(hashlib.sha256(json.dumps([sorted(curves), fsets or ""]).encode()).hexdigest()[:16], ways, st["verdict"])
        log("foeways: held-out look recorded (table %s, base %s, behaviours %s); earlier looks at these held-out behaviours in %s: %d, %d of them at another table or base" % (lk["table"], lk["base"] or "none", lk["behaviours"], lk["store"], lk["earlier"], lk["other_tables"]))
    if why:
        on = {y: [w for x, w in st["lists"] if x == y] for y in [y for y, _ in st["bad"]] + st["whole"] + [y for y, _ in st["lists"]]}
        names = [y + (" (on %s)" % ", ".join(on[y]) if on[y] else "") for y in sorted(on)]
        open_decision("BEHAVIOUR CHECK FAILED: %s" % ", ".join(names), "write NO value from this run: the final table loses to its base against foes who behave so: %s; %s" % ("; ".join(why), sees), kind="behaviours", verdict="rejected")
    else:
        auto_decision("behaviours", "the final table against every behaviour of the foes", "accepted", "no comparison flags a loss against any of %d; weakest: %s %+.2f (se %.2f); %s" % (len(st["behaviours"]), st["weakest"], wk["diff"][0], wk["diff"][1], sees))


def foeways_need(fin, fs):
    """Why the behaviour check does not vouch for the table `fin` with the shared values `fs` ('' = it does, or this round's game draws no behaviours). It binds what it graded, as the joint gate does."""
    cfg = SUMMARY.get("config")
    if not foe_mix_on(None if cfg is None else cfg.get("ship") or {}):
        return ""
    st = SUMMARY["stages"].get("foeways", {})
    if st.get("verdict") != "PASS":
        return "behaviour check: %s" % st.get("verdict", "not run")
    if (st.get("table"), st.get("sets")) != (fin, fs):
        return "the behaviour check graded another table than the final one: run it again (the stage foeways)"
    return "" if cfg is None or st.get("ways") == cfg.get("foe_ways") else "the behaviour check met other foes (%s) than this round's (%s): run it again (the stage foeways)" % (st.get("ways"), cfg.get("foe_ways"))


def foeways_md(st):
    """The summary's section of stage_foeways."""
    L = ["## The table against each way the foes can behave", "", "Verdict: **%s**" % st["verdict"], ""]
    if st.get("blind"):
        s = foe_sees(st["blind"], len(st["worlds"]))
        L += [s[0].upper() + s[1:] + ".", ""]
    if st.get("look"):
        lk = st["look"]
        L += ["Held-out look recorded in the result store (%s): %s, table %s, base %s, behaviours %s. Earlier looks at these held-out behaviours there: %d, %d of them at another table or base." % (lk["store"], lk["date"], lk["table"], lk.get("base") or "none", lk["behaviours"], lk["earlier"], lk["other_tables"]), ""]
    if st.get("behaviours"):
        worlds = st["worlds"]
        L += ["Forced runs, seeds %d to %d, the classes the table moves (%s), final against base paired seed by seed. The base is the table this round started from." % (st["seeds"][0], st["seeds"][1], ", ".join(st["cells"])), "",
              "| Behaviour | Base J | Final J | Difference (se) | %s | Worst class |" % " | ".join(worlds), "|---|---|---|---|" + "---|" * (len(worlds) + 1)]
        for y, b in sorted(st["behaviours"].items(), key=lambda x: x[1]["diff"][0]):
            c = min(b["cells"], key=lambda k: b["cells"][k][0])
            L.append("| %s%s%s | %.2f | %.2f | %+.2f (%.2f) | %s | %s %+.2f (%.2f) |" % (("`%s`" % y, ", held out" if b["held_out"] else "", " **(weakest)**" if y == st["weakest"] else "", b["base"], b["final"]) + tuple(b["diff"])
                     + (" | ".join("%+.2f (%.2f)" % tuple(b["worlds"][w]) for w in worlds), c) + tuple(b["cells"][c])))
        L.append("")
    return L


def guard_md(pc):
    """The summary's table of stage_posturecheck."""
    L = ["## The guard, and the table under the vanilla stagger rules", "", "Means over the cells with the final table. The guard breaks are a MODEL (the owner's rule; no engine source): read their share before a blocking value is believed.", "",
          "| World | Blows met by the guard | Blocked hits a fight | Stamina when one lands | Stamina it takes | Guard breaks a fight | of the blocked hits | everybody's a fight | Guards refused, no stamina |", "|---|---|---|---|---|---|---|---|---|"]
    pct = lambda v: "-" if v is None else "%.1f%%" % v
    L += ["| %s | %s | %.2f | %s | %s | %.3f | %s | %.3f | %.3f |" % (w, pct(g["guarded%"]), g["blocked_hits/f"], pct(g["stamina_at_hit%"]), g["stamina_paid"], g["breaks/f"], pct(g["breaks%"]), g["breaks_all/f"], g["refused/f"]) for w, g in pc["guard"].items()]
    L += ["", "Played with `posture=off` against the incumbent: **%s**%s" % (pc["verdict"], ". Held: " + ", ".join("`%s`" % x for x in pc["withheld"]) if pc["withheld"] else ""), ""]
    if pc.get("incumbent"):
        L += ["Worse with no value of its own, so it keeps the incumbent rows it plays already: %s. The shared or the companions' values do it." % ", ".join(pc["incumbent"]), ""]
    if pc.get("skipped"):
        L += ["Not checked, because the list has a posture meter of its own in the game: %s." % ", ".join(pc["skipped"]), ""]
    return L


def stage_rating():
    curves = final_curves()
    out = {}
    for w in A.worlds:
        cmd = [A.bin, "--no-json", "--threads", str(A.jobs), "--rating-only", "--rating", "3" if not CFG["force"] else "1", "--classes", pooled("beta1"), "--seeds", ",".join(str(s) for s in range(1, CFG["rating_seeds"] + 1))] + world_args(w)
        for c in curves:
            cmd += ["--curve", c]
        if final_sets():
            cmd += gear_round.sets_args(final_sets())
        txt = text_run("rating:" + json.dumps(cmd[1:]), cmd, w)
        rows = []
        for m in re.finditer(r"^(\S+)\s+T(\d)\s+([-0-9.]+)\s+([-0-9.]+)\s+(\d+)/(\d+)\s+([-+0-9.]+)\s*(BELOW)?", txt, re.M):
            rows.append({"class": m.group(1), "tier": int(m.group(2)), "rating": float(m.group(3)), "se": float(m.group(4)), "rank": "%s/%s" % (m.group(5), m.group(6)), "vs_tier": float(m.group(7)), "below": bool(m.group(8))})
        if len(rows) != len(CELLS):
            raise RuntimeError("rating on %s: %d class rows parsed, %d expected (a failed run or a changed table format):\n%s" % (w, len(rows), len(CELLS), txt[-600:]))
        out[w] = rows
        below = [r["class"] for r in rows if r["below"]]
        log("rating %s: %d classes, below their tier: %s" % (w, len(rows), ", ".join(below) or "none"))
        if below:
            open_decision("rating: classes under their tier on %s" % w, "%s (summary.json stages.rating.%s; the ranged line was already under in 32.5, a possible lab artefact of the bow model)" % (", ".join(below), w))
    SUMMARY["stages"]["rating"] = out


def stage_recalib():
    """The potion-worth table was measured under the shipped drink curves. Measure it again under the accepted values and confirm every
    accepted value once more with the new table (fresh seeds 9001..). A value that fails is an open decision, never silently kept."""
    SUMMARY["withheld"] = []   # this stage judges EVERY accepted value again: an earlier pass's withheld list (or a seeded summary's) never carries over
    curves = final_curves(with_withheld=True)
    st = {"accepted": curves, "rows": []}
    def confirm(world):
        seeds = range(9001, 9001 + CFG["confirm"])
        for spec in curves:
            cls = spec.split(":")[0]
            rest = [c for c in curves if c != spec]
            b, v = jmany([req(world, cls, TR(), rest, seeds, sets=final_sets()), req(world, cls, TR(), curves, seeds, sets=final_sets())])   # both arms in the table that ships (choice review R2)
            d, se = paired(b, v)
            ok = not worse(d, se)
            st["rows"].append({"spec": spec, "d": round(d, 3), "se": round(se, 3), "holds": ok})
            log("recalib %s: %+.2f (se %.2f) with the re-measured potion worth: %s" % (spec, d, se, "holds" if ok else "DOES NOT HOLD"))
            if not ok:
                SUMMARY.setdefault("withheld", []).append(spec)
                open_decision("accepted value %s loses with the re-measured potion worth" % spec, "%+.2f (se %.2f) on fresh seeds: do not write it; report" % (d, se), kind="withheld", verdict="rejected")
    if curves and TW() == "builtin":
        tab = os.path.join(A.out, "potworth-builtin-final.txt")
        measure_worth(tab, "builtin", CFG["calib_seeds"], curves)
        old = A.builtin_worth
        A.builtin_worth = tab
        confirm("builtin")
        A.builtin_worth = old
        st["table"] = tab
    elif curves:   # specialized (train-world plan 3.3): the TRAIN world's table re-measured under the accepted values, the confirm runs priced with it
        tw = TW()
        tab = os.path.join(A.out, "potworth-%s-final.txt" % tw)
        measure_worth(tab, tw, CFG["calib_seeds"], curves)
        WORTH_FINAL[tw] = tab   # worth_path(tw) -> the new table: world_args and ident (the confirm runs' keys) follow it
        try:
            confirm(tw)
        finally:   # never leave the swapped table live past this stage (a resumed or a later stage prices with prep's table again)
            WORTH_FINAL.pop(tw, None)
        st["table"] = tab
    SUMMARY["stages"]["recalib"] = st


def render_md():
    s = SUMMARY["stages"]
    L = ["# IAUS per-class tuning: summary (%s%s)" % (time.strftime("%Y-%m-%d %H:%M"), ", SMOKE RUN: no number here is a result" if CFG["force"] else ""), "",
         "Worlds: %s. Rule: tune_driver.py docstring (RULE) and iaus-sim-v2.md section 33." % ", ".join(A.worlds), ""]
    if TW() != "builtin":   # only a specialized round names it: a generalized summary.md is what it was
        L[-1:-1] = ["", "SPECIALIZED for %s (--train-world %s): every value is trained and gated on %s, on its own places and potion table. Rule: summary.json rule_specialized "
                        "(SPEC_RULE_TEXT, train-world plan S1). Not specialized yet: logistics and loot (slice S4). The table ships on %s only after the compare (slice S2)." % (TW(), TW(), TW(), TW())]
    L += shipcfg.summary_lines(SUMMARY.get("config", {}).get("ship"))
    if "rejudge" in s:
        L += ["## Re-judged values", "", "| Spec | Train | Verdict |", "|---|---|---|"]
        L += ["| `%s` | %+.2f (se %.2f) | %s |" % (r["spec"], r.get("train", [0, 0])[0], r.get("train", [0, 0])[1], r["why"]) for r in s["rejudge"]] + [""]
        L += ["Accepted re-judged value, line for ClassCurves.cpp: `%s`" % cpp_line(r["spec"]) for r in s["rejudge"] if r["accepted"]] + [""]
    if "classes" in s:
        L += ["## Per class", "", "| Class | Knobs live / dead | Sweeps | Accepted (write these) |", "|---|---|---|---|"]
        for c, r in s["classes"].items():
            L.append("| %s%s | %d / %d | %d | %s |" % (c, "" if r.get("complete") else " (running)", len(r["live"]), len(r["dead"]), len(r["rows"]), " ".join("`%s`" % k for k in r["kept"]) or "none"))
        L += ["", "### Accepted values, with their evidence", "", "| Class | Knob | Shared -> new | Train | Holdout | Cross-world mean (%s) | %s |" % (TR(), floor_names()[1]), "|---|---|---|---|---|---|---|"]
        for c, r in s["classes"].items():
            for row in r["rows"]:
                if row["accepted"]:
                    st = row["steps"]
                    L.append("| %s | %s | %g -> %g | %+.2f (se %.2f) | %+.2f (se %.2f) | %+.2f (se %.2f) | %+.2f (se %.2f) |" % (c, row["knob"], row["shared"], row["best"], row["train"][0], row["train"][1],
                             st["holdout"][0], st["holdout"][1], st["cross_world"]["mean/" + TR()][0], st["cross_world"]["mean/" + TR()][1], st["cross_world"]["mean/" + shipcfg.pair()[1]][0], st["cross_world"]["mean/" + shipcfg.pair()[1]][1]))
        L += ["", "### Lines for ClassCurves.cpp (SeedSearchedValues), one per accepted value", "", "```cpp"]
        for c, r in s["classes"].items():
            for row in r["rows"]:
                if row["accepted"]:
                    st = row["steps"]
                    L.append("// %s %s %g -> %g: J %+.2f (se %.2f) on %d train seeds, holdout %+.2f (se %.2f), fresh-seed mean over %s %+.2f (se %.2f), %s %+.2f" % (c, row["knob"], row["shared"], row["best"],
                             row["train"][0], row["train"][1], CFG["train"], st["holdout"][0], st["holdout"][1], "/".join(A.worlds), st["cross_world"]["mean/" + TR()][0], st["cross_world"]["mean/" + TR()][1], floor_names()[1].lower(), st["cross_world"]["mean/" + shipcfg.pair()[1]][0]))
                    L.append(cpp_line(row["spec"]))
        L += ["```"]
        L += ["", "### Closest rejected (train passed, a later step failed)", ""]
        for c, r in s["classes"].items():
            for row in r["rows"]:
                if not row["accepted"] and "steps" in row and row["train"][0] > 2.5 * row["train"][1]:
                    L.append("- %s `%s`: train %+.2f (se %.2f); %s" % (c, row["spec"], row["train"][0], row["train"][1], row["why"]))
        L += ["", "### Dead knobs per class (changed no seed's J in the liveness screen)", ""]
        for c, r in s["classes"].items():
            L.append("- %s: %d dead (full list in summary.json); live and not searched (over the cap): %s" % (c, len(r["dead"]), ", ".join(r.get("not_searched", [])) or "none"))
        L.append("")
    for stg, hdr, native in (("worth", "The worth-the-gold table (iaus/kernel/KWorth.h WorthTable)", "kernel/KWorth.h"), ("loot", "The IAUS loot table (iaus/LootNeed.h LootTuning)", "LootNeed.h")):
        if stg not in s:
            continue
        r = s[stg]
        L += ["## " + hdr + ("" if r.get("complete") else " (running)"), "", "Live %d, dead %d (%s). Accepted: %s" % (len(r["live"]), len(r["dead"]), ", ".join(r["dead"]) or "none", " ".join("`%s`" % k for k in r["kept"]) or "none"), "",
              "| Knob | Placeholder | Best | Train d (se) | Raced out | Verdict |", "|---|---|---|---|---|---|"]
        for row in r["rows"]:
            tr = row["train"]
            L.append("| %s | %g | %g | %s | %s | %s |" % (row["knob"], row["shipped"], row["best"], "%+.3f (%.3f)" % tuple(tr) if tr else "n/a", " ".join("%g@%d" % (v, n) for v, n in row.get("raced_out", [])) or "", row["why"][:160]))
        L += ["", "Lines for native/iaus/%s (one per accepted value, the evidence beside it):" % native, "", "```cpp"]
        for row in r["rows"]:
            if row["accepted"]:
                st = row["steps"]
                ev = "holdout %+.3f (se %.3f)" % tuple(st["holdout"])
                if "cross_world" in st:
                    ev += ", fresh-seed mean over %s %+.3f (se %.3f), %s %+.3f" % ("/".join(A.worlds), st["cross_world"]["mean/" + TR()][0], st["cross_world"]["mean/" + TR()][1], floor_names()[1].lower(), st["cross_world"]["mean/" + shipcfg.pair()[1]][0])
                if "fresh" in st:
                    ev += ", fresh seeds %+.3f (se %.3f)" % tuple(st["fresh"])
                L.append("%s = %s;   // SEARCHED (tune 2.11.1): placeholder %g; train d %+.3f (se %.3f), %s" % (row["knob"].split(".", 1)[1], row["best"], row["shipped"], row["train"][0], row["train"][1], ev))
        L += ["```", ""]
    if "gear" in s:
        L += gear_round.md(s["gear"])
    if "joint" in s:
        j = s["joint"]
        L += ["## The whole final table against the shipped one (joint gate)", "", "Verdict: **%s**" % j["verdict"], ""]
        if j["pooled"]:
            L += ["Mean over the %d cells: " % len({k.split("/")[0] for k in j.get("cells", {})}) + ", ".join("%s %+.2f (se %.2f)" % (g, v[0], v[1]) for g, v in j["pooled"].items()), ""]
            L += ["- without `%s`: the table with it is %s" % (r["spec"], ", ".join("%s %+.2f (se %.2f)" % (g, v[0], v[1]) for g, v in r["contribution"].items())) for r in j["leave_one_out"]] + [""]
        if j.get("whole_party"):
            wp = j["whole_party"]
            L += ["Every gate above moved one follower. A report, never a gate: the whole party, player included, on the same values, held out: %+.2f (se %.2f)%s." % (wp["pooled"][0], wp["pooled"][1], "" if wp["ok"] else ", " + wp["why"]), ""]
        if j.get("with_gear"):
            wg = j["with_gear"]
            L += ["Every gate above played what ships. A report, never a gate: the same values on followers dressed by the round's gear table, held out: %+.2f (se %.2f)%s." % (wg["pooled"][0], wg["pooled"][1], "" if wg["ok"] else ", " + wg["why"]), ""]
    if "edge" in s:
        L += ["## Accepted values at the edge of their range, searched past it (x4 / x0.25)", "", "| Class | Knob | Shared | Accepted (side) | Widened | Train (best widened vs accepted) | Verdict |", "|---|---|---|---|---|---|---|"]
        L += ["| %s | %s | %g | %g (%s) | %s | %s | %s |" % (e["class"], e["knob"], e["shared"], e["accepted"], e["side"], " ".join("%g" % v for v in e["widened"]) or "-",
                                                    "%+.2f (se %.2f)" % tuple(e["train"]) if "train" in e else "-", e["verdict"]) for e in s["edge"]] + ([] if s["edge"] else ["| none | | | | | | |"]) + [""]
    if "globals" in s:
        L += ["## Shared Tuning scalars (fresh seeds 5001..)", "", "| Set | Pooled %s | Max switching rise | Verdict |" % " | ".join(shipcfg.names()), "|---|" + "---|" * len(shipcfg.names()) + "---|---|"]
        L += ["| `%s` | %+.2f (se %.2f)%s | %.0f%% | %s |" % (r["set"], r["pooled_" + TR()][0], r["pooled_" + TR()][1], "".join(" | %+.2f" % r["pooled_" + g][0] for g in shipcfg.gates()), r["max_switch_rise_pct"], r["verdict"]) for r in s["globals"]] + [""]
    if "consts" in s:
        L += ["## Compile-time constants", "", "| Constant | Shipped -> probed | %s | Verdict |" % " | ".join(shipcfg.names()), "|---|---|" + "---|" * len(shipcfg.names()) + "---|"]
        L += ["| %s | %s -> %s | %+.2f (se %.2f)%s | %s |" % (r["const"], r.get("was"), r["value"], r[TR()][0], r[TR()][1], "".join(" | %+.2f" % r[g][0] for g in shipcfg.gates()), r["verdict"]) if TR() in r else "| %s | %s |%s %s |" % (r["const"], r["value"], " |" * len(shipcfg.names()), r["verdict"]) for r in s["consts"]] + [""]
    unmeasured = {k: v for k, v in s.get("floor", {}).items() if v.get("measured") is False}
    if unmeasured:
        L += ["## Knight line guard floor: not measured (%s)" % ", ".join(sorted({v["why"] for v in unmeasured.values()})), "", "The floor is his guard under two or more foes he taunted himself. Reported instead: the share of ALL the blows on him that meet his guard (guardAll%).", "",
              "| Class / world | %s | %s |" % floor_names(), "|---|---|---|"]
        L += ["| %s | %s | %s |" % (k, v["guardAll"].get(shipcfg.pair()[0]), v["guardAll"].get(shipcfg.pair()[1])) for k, v in unmeasured.items()] + [""]
    elif "floor" in s:
        L += ["## Knight line guard floor (>= 60%)", "", "| Class / world | %s | %s | Unguarded %s, by cause |" % (floor_names() + (floor_names()[1].lower(),)), "|---|---|---|---|"]
        L += ["| %s | %.1f | %.1f | %s |" % (k, v[shipcfg.pair()[0]], v[shipcfg.pair()[1]], ", ".join("%s %.1f" % kv for kv in v[shipcfg.pair()[1] + "_why"].items())) for k, v in s["floor"].items()] + [""]
    if "posturecheck" in s and s["posturecheck"].get("guard"):
        L += guard_md(s["posturecheck"])
    if "foeways" in s:
        L += foeways_md(s["foeways"])
    if "rating" in s:
        L += ["## Rating (Tx) per world", ""]
        for w, rows in s["rating"].items():
            L += ["### %s" % w, "", "| Class | Tier | Rating | se | Rank | vs tier | |", "|---|---|---|---|---|---|---|"]
            L += ["| %s | T%d | %.2f | %.2f | %s | %+.2f | %s |" % (r["class"], r["tier"], r["rating"], r["se"], r["rank"], r["vs_tier"], "BELOW" if r["below"] else "") for r in rows] + [""]
    if "recalib" in s:
        L += ["## Accepted values under the re-measured potion worth", ""] + ["- `%s`: %+.2f (se %.2f) %s" % (r["spec"], r["d"], r["se"], "holds" if r["holds"] else "DOES NOT HOLD") for r in s["recalib"]["rows"]] + [""]
    if "gap" in s and s["gap"].get("cells"):
        g = s["gap"]
        L += ["## Oracle gap per class (subject-only class oracle, seeds %d.., gap = oracle U - IAUS U)" % GAP_SEEDS0, "",
              "| Class | World | Gap final (se) | fights | Shipped | Tuning change (se) | All followers (built-in) | After (a) search | a / b / c / d dU/f |", "|---|---|---|---|---|---|---|---|---|"]
        for k, v in g["cells"].items():
            c = k.split("/")[0]
            bc = g["clusters"].get(c, {}).get("by_class", {})
            L.append("| %s | %s | %+.2f (%.2f) | %d | %+.2f | %+.2f (%.2f) | %s | %s | %s |" % (c, k.split("/")[1], v["gap"], v["se"], v["fights"], v["shipped_gap"], v["tuning_change"][0], v["tuning_change"][1],
                     "%+.2f (%.2f)" % tuple(v["all_followers_gap"]) if "all_followers_gap" in v else "", "%+.2f (%.2f)" % tuple(v["after_search"]) if "after_search" in v else "",
                     " / ".join("%.2f" % bc.get(x, 0.0) for x in "abcd")))
        L += ["", "### Largest divergences per class (final table, all worlds pooled)", ""]
        for c, cl in g["clusters"].items():
            L.append("- **%s** (%d fights, %d decisions): " % (c, cl["fights"], cl["decisions"]) + "; ".join("(%s) %s -> %s [%s] %.2f/f" % (r["class"], r["iaus"], r["oracle"], r["kind"], r["dU_per_fight"]) for r in cl["rows"][:5]))
        if g.get("kept"):
            L += ["", "Accepted by the (a) search (in final_curves; joint gate re-run: %s): %s" % (g.get("joint_after_search", "?"), " ".join("`%s`" % k for v in g["kept"].values() for k in v))]
            L += ["", "```cpp"] + [cpp_line(k) for v in g["kept"].values() for k in v] + ["```"]
        L += ["", "Ledger rows: `gap-ledger.md` in the run directory.", ""]
    if "logistics" in s:
        g = s["logistics"]
        L += ["## Logistics world (built-in fixture): today's loot rules against the loot oracle", "", g.get("verdict", "Policy: " + g["policy"]), ""]
        if g["cells"]:
            L += ["| Class | Gap J_log (se) | episodes | potions J | gold-equivalent | takes base / oracle | sell runs | largest divergences |", "|---|---|---|---|---|---|---|---|"]
            L += ["| %s | %+.2f (%.2f) | %d | %+.2f | %+.0f g | %d / %d | %d | %s |" % (c, v["gap"], v["se"], v["episodes"], v["potionJ_gap"], v["gold_equivalent_gap"], v["baseline_takes"], v["oracle_takes"], v["sell_runs"],
                  "; ".join("(%s) %s %.2f" % (r["class"], r["cluster"], r["dU_per_episode"]) for r in g["clusters"][c][:3])) for c, v in g["cells"].items()] + [""]
    ad = SUMMARY.get("auto_decisions", [])
    if "follow" in s:
        fo = s["follow"]
        L += ["## Follow: the oracle gap as the score", "", "| Class | Gap (se) | Seeds | (a) share | Closable (estimate) | After | Accepted | Verdict |", "|---|---|---|---|---|---|---|---|"]
        for c, cell in fo.get("cells", {}).items():
            L.append("| %s | %+.2f (%.2f) | %d | %.0f%% | %+.2f | %s | %s | %s |" % (c, cell["gap"], cell["se"], cell["seeds"], 100 * cell["a_share"], cell["closable_estimate"],
                     "%+.2f (%.2f)" % tuple(cell["gap_after"]) if cell.get("gap_after") else "-", " ".join("`%s`" % k for k in fo.get("kept", {}).get(c, [])) or "none", cell.get("verdict", "running")))
        L.append("")
    if "spells" in s:
        sp = s["spells"]
        L += ["## Spells: the regret report (%s)" % ", ".join(sp.get("worlds", [])), "",
              "Regret = the oracle's lead of its best castable spell over IAUS's pick, U per fight. Cause = share of the regret. eps / epm = how far his pick is under the best castable spell per cast second (within his family, across families) and per magicka, from the lab's world.", "",
              "| Cell / world | Table | Fights | Casts/f | Regret U/f | Any % | Within | Cross | fact | weight | gate | hand | sight | epsW % | epsX % | epm % |", "|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|"]
        for tab, key in (("base", "report"), ("final", "report_final")):
            for k, r in sp.get(key, {}).items():
                if r["cast_per_fight"] > 0:
                    cp = r["cause_pct"]
                    L.append("| %s | %s | %d | %.1f | %.3f | %.1f | %.3f | %.3f | %.0f | %.0f | %.0f | %.0f | %.0f | %.1f | %.1f | %.1f |" % (k, tab, r["fights"], r["cast_per_fight"], r["regret_u"], r["any_pct"], r["within"], r["cross"],
                             cp["fact"], cp["weight"], cp["gate"], cp["hand"], cp["sight"], r["eps_within_pct"], r["eps_cross_pct"], r["epm_pct"]))
        L += ["", "Accepted shared values: %s" % (" ".join("`%s`" % k for k in sp.get("kept", [])) or "none"), "", "| Round | Knob | Shipped -> value | Screen (se) | Fresh | Held out | Verdict |", "|---|---|---|---|---|---|---|"]
        for r in sp.get("rows", []):
            L.append("| %d | `%s` | %g -> %g | %+.3f (%.3f) | %s | %s | %s |" % (r["round"], r["knob"], r["shipped"], r["value"], r["screen"][0], r["screen"][1], "%+.3f (%.3f)" % tuple(r["fresh"]) if "fresh" in r else "-",
                     "%+.3f (%.3f)" % tuple(r["held_out"]) if "held_out" in r else "-", r["why"]))
        L += ["", "Not searched (SpellWorth, see SW_NOT_SEARCHED): %s" % ", ".join(sorted(sp.get("not_searched", {}))), ""]
    for why, names in sorted(SUMMARY.get("not_trained", {}).items()):
        L += ["## Not trained this round: %s" % why, "", "Weights only that road reads. They were in no search and ship at the value of the table this round started from, which is NOT a value this round tuned: " + (", ".join("`%s`" % n for n in names) or "(no search ran)"), "",
              "Bands of the class cards not measured: %s (they count neither for nor against a class)." % ", ".join("`%s`" % b for b in SUMMARY.get("bands_not_measured", {}).get(why, [])), ""]
    if SUMMARY.get("sight_skipped"):
        L += ["## Not searched: knobs that read sight", "", "The lab's sight is geometry whose error against the engine's rays is not measured (no parity probe yet), so these were kept out of every stage (`--sight-knobs` lifts it): " + ", ".join("`%s`" % k for k in SUMMARY["sight_skipped"]), ""]
    L += ["## AUTOMATIC DECISIONS (--decisions %s; the rule and the numbers are in summary.json auto_decisions)" % A.decisions, "", "| Kind | Verdict | What | Evidence |", "|---|---|---|---|"]
    L += ["| %s | %s | %s | %s |" % (d["kind"], d["verdict"], d["what"], d["evidence"].replace("|", "/")[:400]) for d in ad if d["verdict"] != "note"] or ["| - | - | none | |"]
    L += ["", "Report-only notes (never blockers): %d" % sum(1 for d in ad if d["verdict"] == "note"), ""]
    L += ["## OPEN DECISIONS (the runner reports these and does not decide)", ""] + (["- **%s**: %s" % (d["what"], d["evidence"]) for d in SUMMARY["open_decisions"]] or ["- none"]) + [""]
    return "\n".join(L)


def replay(path):
    """--replay: the open_decisions of an earlier summary.json through the automatic rules, OFFLINE. Only what the summary holds is used:
    a class-card read has the 12 largest changes of his play (stages.classes.<c>.play_changes_natural: metric, start, new), so only band /
    potion metrics among them are judged (the rest moved less than those 12); a decision that needs a measurement the summary lacks is
    `needs-metric`. Prints the table; returns 0."""
    S = json.load(open(path))
    cards, tally, detail = load_cards(), {}, []
    def tl(kind, v):
        tally.setdefault(kind, {"count": 0, "accepted": 0, "rejected": 0, "note": 0, "needs-metric": 0})
        tally[kind]["count"] += 1
        tally[kind][v] += 1
    for d in S.get("open_decisions", []):
        w, cls = d["what"], d.get("cls")
        m = re.match(r"class card read for ([a-z0-9-]+)$", w)
        if m:
            c = m.group(1)
            ch = {k: (o, nw) for k, o, nw in S["stages"].get("classes", {}).get(c, {}).get("play_changes_natural", [])}
            fails, seen = [], 0
            bands = cards.get(card_alias().get(c, c), {}).get("bands", [])
            dsum = 0.0   # sim batch T2: the same aggregate as card_potion_read, the persona drop. The bands not in play_changes_natural moved less than
            for metric, lo, hi, ln in bands:   # those 12, so they count as unchanged: the drop is the credit change of the visible bands over every band
                raw = SCHEMA_RAW.get(metric, metric)
                if raw in ch:
                    seen += 1
                    dsum += band_credit(ch[raw][0], lo, hi)[0] - band_credit(ch[raw][1], lo, hi)[0]
            if bands and 100.0 * dsum / len(bands) > SHAPE_SCREEN_DROP:
                fails.append("persona fell %.1f (band lines %s)" % (100.0 * dsum / len(bands), ", ".join(str(b[3]) for b in bands if SCHEMA_RAW.get(b[0], b[0]) in ch)))
            if "a.drink_buff" in ch:
                seen += 1
                o, nw = ch["a.drink_buff"]
                if nw > o + 0.05 * BUFF_SHARE_CAP:
                    fails.append("potion a.drink_buff %.2f -> %.2f" % (o, nw))
            if "drinkH/f" in ch:   # per-minute rate needs the fight length and the mean drink health beside it; an unchanged metric is not in play_changes_natural
                seen += 1
                o, nw = ch["drinkH/f"]
                durs = ch.get("dur.s", (None, None)); ats = ch.get("drinkAt%", (None, None))
                ro = drink_rate({}, (o, 0.0), (durs[0], 0.0) if durs[0] else None, (ats[0], 0.0) if ats[0] is not None else None)
                rn = drink_rate({}, (nw, 0.0), (durs[1], 0.0) if durs[1] else None, (ats[1], 0.0) if ats[1] is not None else None)
                if ro is None or rn is None:
                    detail.append("class card read %-10s drinks/min needs dur.s in play_changes_natural (unchanged or absent): not graded" % c)
                elif rn[0] > ro[0] + 0.05 * DRINK_MIN_CAP and rn[0] > DRINK_MIN_CAP:
                    fails.append("potion drinks/min %.2f -> %.2f" % (ro[0], rn[0]))
            v = "rejected" if fails else "accepted" if seen else "needs-metric"
            tl("class card read", v)
            detail.append("class card read %-10s %-12s visible band/potion metrics %d  %s" % (c, v, seen, "; ".join(fails)))
        elif "(gap search)" in w:
            tl("class card read", "needs-metric")
            detail.append("%s: needs the gap search's own play metrics (not in summary.json)" % w)
        elif "consideration weight accepted at the edge" in w:
            tl("weight at edge", "note")
        elif "more than 10" in w:
            tl("many values", "note")
        elif "a value past the edge passes the rule" in w:
            tl("edge past the edge", "needs-metric")
            detail.append("%s: needs card + potion metrics of the widened value%s" % (w, " (a lower family.drink_buff weight can only lower non-restore drinks)" if "drink_buff" in w else ""))
        elif w.startswith("gap search"):
            tl("gap far", "needs-metric")
        elif w.startswith("oracle gap"):
            tl("oracle", "note")
        else:
            tl("other (worth / floor / rating ...)", "note")
    print("%-38s %5s %9s %9s %5s %13s" % ("kind", "count", "accepted", "rejected", "note", "needs-metric"))
    for k, t in tally.items():
        print("%-38s %5d %9d %9d %5d %13d" % (k, t["count"], t["accepted"], t["rejected"], t["note"], t["needs-metric"]))
    print("%-38s %5d" % ("TOTAL", sum(t["count"] for t in tally.values())))
    print("\n".join(detail))
    return 0


def rerun_after(name, done, rest):
    """The stages that must run AGAIN after stage `name` finished, given the stages `done` so far and those still to come (`rest`).
    -> (stages, why).
      recalib withheld a value after the joint gate graded the larger table: joint, on the table without it, in this same run, so the
        round ends with a verdict on exactly the table it would ship and the caller never changes its arguments (backlog 2026-11-19).
      posturecheck held a cell's values: joint on the table without them, then the check again on that table.
      spells or worth left other shared values than the joint gate graded (driver P4): joint.
      the gap search moved the table (G2, review of 7e883a9a): a stage that reads the final table and already ran describes the table
        from before it, joint first (the default order runs joint BEFORE gap, so without it ship.table stays empty at the end of an unattended run)."""
    if name == "recalib" and SUMMARY.get("withheld") and "joint" in done and "joint" not in rest:
        return ["joint"], "recalib withheld %d value(s), the table changed" % len(SUMMARY["withheld"])
    if name == "posturecheck" and SUMMARY["stages"].get("posturecheck", {}).get("withheld") and "joint" in done and "joint" not in rest:   # ends: each pass holds at least one value more
        return ["joint", "posturecheck"], "the posture check held %d value(s), the table changed" % len(SUMMARY["stages"]["posturecheck"]["withheld"])
    if name == "follow" and SUMMARY["stages"].get("follow", {}).get("changed") and "joint" in done and "joint" not in rest:
        return ["joint"], "the follow stage moved the table after the joint gate graded it"
    if name in ("spells", "gear", "worth") and "joint" in done and "joint" not in rest and SUMMARY["stages"].get("joint", {}).get("sets") != final_sets():
        return ["joint"], "the %s stage moved the shared values after the joint gate graded them" % name
    if name == "gap" and SUMMARY["stages"].get("gap", {}).get("search_changed"):
        again = [x for x in ("joint", "floor", "rating", "recalib") if x in done and x not in rest]   # joint FIRST: the gap search moved the table it graded (the default order runs it before gap)
        return again, "gap search moved the table"
    return [], ""


def same_behaviour(old):
    """S1a item 3 (the trap of carry_over): is the binary that made an old summary the same BEHAVIOUR as this one on every cell of that
    summary? Its --sim-flags wrapper (config.bin, in --out) names it; its behaviour ids must be IN THE STORE (recorded while it was live:
    a path rebuilt since is never measured again for it), and equal to this binary's, at the j level on every cell and, when the summary
    holds an oracle stage (gap, follow, spells), at the oracle level too. -> (True | False, why)."""
    if not REUSER:
        return False, "--no-reuse"
    ow = old.get("config", {}).get("bin")
    if not ow or not os.path.exists(ow):
        return False, "its wrapper %s is gone" % ow
    ob, nb = sha(ow), sha(A.bin)
    levels = ["j"] + (["oracle"] if set(old.get("stages", {})) & {"gap", "follow", "spells"} else [])
    differ = []
    worlds = old.get("config", {}).get("worlds") or ["builtin"]
    for c in old.get("config", {}).get("cell_list") or list(CELLS):
        for lv in levels:   # review-s1a F2: per SCOPE: every world of the old run (the training configuration), and every other scope the old binary measured the cell in
            for sc in sorted({storemod.scope_of(c, w, TR()) for w in worlds} | set(STORE.scopes_of(ob, c, lv))):
                was = STORE.bid(ob, sc, lv)
                try:
                    now = REUSER.bid(nb, A.bin, sc, lv) if was else None
                except SystemExit as e:   # a world this run cannot play (its list files are gone): not proven equal
                    now, was = None, was and "unplayable: %s" % e
                if was is None or was != now:
                    differ.append("%s/%s %s" % (sc, lv, "not recorded for the old binary" if was is None else "differs"))
    return (not differ), ("; ".join(differ[:6]) + (" ..." if len(differ) > 6 else "")) if differ else "behaviour ids equal on every cell (%s)" % "+".join(levels)


def live_identity():
    """What a summary's numbers were measured on, besides the binary: the live table's sha and the mode (CA-1: --revalidate, --oracle-gate;
    review F7: a joint graded without the oracle gate is never carried into a run with it, or the other way round). None without --live."""
    if LIVE is None:
        return None
    return livetab.sha(LIVE) + (":revalidate" if revalidating() else "") + (":oracle-gate" if getattr(A, "oracle_gate", False) else "")


def carry_over(old, cells_now, bin_sha_now=None, behaviour=None, live_now=None):
    """What a resumed or one-stage run takes from the summary.json already in --out: every stage's result, the decisions, the withheld
    list. NOTHING when that summary was made by ANOTHER SIMULATOR BINARY (config.bin_sha, recorded since sim v4 slice 1): every number in
    it is another world's, and the cache (keyed by the binary's hash) replays none of it, so the round starts clean and says so; UNLESS
    `behaviour` (same_behaviour, S1a item 3) proves the old binary's behaviour id equal to this one's on every cell, when it is carried. A
    summary with no recorded hash (an older driver) is carried with a warning. EXCEPT also when that summary is of a run with ANOTHER CELL SET (--cells 15 against all; a summary from before the driver recorded
    its cells counts as 15): its joint and recalib stages graded a table of other classes, so both are dropped with the withheld list,
    and this run decides them again. (Round 2 of 11-19: a summary seeded from a 15-cell round carried recalib rows of 15 classes into a
    38-cell round.) Returns the lines to log.
    NOTHING either when that summary was made on ANOTHER LIVE TABLE, or with --revalidate and this run without it, or the other way round
    (CA-1, summary.json "live"): its numbers were measured on another base, and a round is one question (marth 12-15: "comparing old runs with
    different parameters nay not be valid")."""
    if live_now != (old.get("live") or {}).get("identity"):
        return ["RESUME: the summary in --out was made on another live table or mode (%s, now %s): NOTHING is carried over, every stage of this run decides again"
                % ((old.get("live") or {}).get("identity") or "no --live", live_now or "no --live")]
    lines = []
    was_bin = old.get("config", {}).get("bin_sha")
    if bin_sha_now and was_bin and was_bin != bin_sha_now:
        same, why = behaviour(old) if behaviour else (False, "no behaviour check")
        if not same:
            return ["RESUME: the summary in --out was made by another simulator binary (sha256 %s, now %s) whose behaviour is not proven equal (%s): NOTHING is carried over, every stage of this run decides again" % (was_bin[:12], bin_sha_now[:12], why)]
        lines.append("RESUME: the summary in --out was made by another simulator binary (sha256 %s, now %s), but %s: carried over (its results are served through verified reuse)" % (was_bin[:12], bin_sha_now[:12], why))
    if bin_sha_now and not was_bin:
        lines.append("RESUME: the summary in --out records no simulator hash (an older driver): carried over, UNCHECKED against this binary")
    SUMMARY["stages"], SUMMARY["open_decisions"] = old.get("stages", {}), [d for d in old.get("open_decisions", []) if d.get("stage")]
    SUMMARY["auto_decisions"], SUMMARY["withheld"] = [d for d in old.get("auto_decisions", []) if d.get("stage")], old.get("withheld", [])
    was = old.get("config", {}).get("cells", "15") + ("+unfinished" if old.get("config", {}).get("unfinished") else "")   # item C: --unfinished widens the cells of --cells all
    if was == cells_now:
        return lines
    SUMMARY["stages"].pop("foeways", None)   # the joint's table was its table
    dropped = [k for k in ("joint", "recalib") if SUMMARY["stages"].pop(k, None) is not None]
    wh, SUMMARY["withheld"] = SUMMARY["withheld"], []
    for key in ("open_decisions", "auto_decisions"):
        SUMMARY[key] = [d for d in SUMMARY[key] if d.get("stage") not in ("joint", "recalib", "foeways")]
    return lines + ["RESUME: the summary in --out is of a --cells %s run and this is --cells %s: its %s stage result(s) and %d withheld value(s) describe another table and are DROPPED; run joint and recalib again in this round"
            % (was, cells_now, " and ".join(dropped) or "no joint / recalib", len(wh))]


def place_counts(set_name):
    """(train places, hash-held-out places) of an extracted set in the library (index.json `envs`), split by the simulator's own hash (Env.h
    EnvHeldOut: FNV-1a 32 of the place id, (h >> 5) % 4 == 0 is held out). None when the set is not in the library."""
    try:
        sets = json.load(open(env_index())).get("sets", {})
    except (OSError, ValueError) as e:
        raise SystemExit("--train-world: the library index %s cannot be read: %s" % (env_index(), e))
    if set_name not in sets:
        return None
    held = 0
    envs = sets[set_name].get("envs", [])
    for e in envs:
        h = 2166136261
        for ch in e["id"].encode():
            h = ((h ^ ch) * 16777619) & 0xFFFFFFFF
        held += (h >> 5) % 4 == 0
    return len(envs) - held, held


def check_train_world(a):
    """The refusals of a specialized round (train-world plan 3.5), all BEFORE any work. a.worlds is the parsed list. Generalized (builtin): only
    the resume check (an --out trained on a list is never resumed as a generalized round either)."""
    tw = getattr(a, "train_world", None) or "builtin"
    prev = os.path.join(a.out, "summary.json")
    if os.path.exists(prev):
        try:
            was = json.load(open(prev)).get("config", {}).get("train_world") or "builtin"
        except ValueError:
            was = None   # cut off by a kill: nothing of it is carried
        if was is not None and was != tw:
            raise SystemExit("--train-world %s on an --out whose summary.json was trained on %s: a value trained in one world is never carried into a round of "
                             "another; use a new --out" % (tw, was))
    if tw == "builtin":
        return
    if SPEC_RULE["accept"] != "list" or SPEC_RULE["places"] != "list":
        raise SystemExit("SPEC_RULE asks for accept=%s places=%s: only list / list is built (fence worlds are slice S3, other places slice S5)" % (SPEC_RULE["accept"], SPEC_RULE["places"]))
    if tw not in a.worlds:
        raise SystemExit("--train-world %s is not in --worlds %s; refused before any work" % (tw, ",".join(a.worlds)))
    if a.worlds != [tw]:
        raise SystemExit("--train-world %s with other worlds (%s): a specialized round plays its list alone (marth D2 = A); fence worlds are slice S3, not built. Use --worlds %s"
                         % (tw, ",".join(w for w in a.worlds if w != tw), tw))
    bad = [x for x in ("logistics", "loot") if x in a.stages.split(",")]
    if bad:
        raise SystemExit("--train-world %s with --stages %s: those stages are not specialized (the stops lab refuses --list; the loot episodes fight as the built-in world) "
                         "until slice S4; refused before any work. Leave --stages out (the specialized default is %s)" % (tw, ",".join(bad), SPEC_STAGES))
    if getattr(a, "loot_world", "episodes") == "stops":
        raise SystemExit("--train-world %s with --loot-world stops: the stops lab refuses a list world (sim.cpp); refused before any work" % tw)
    if a.world == "v4":
        n = place_counts(tw)
        if n is None:
            raise SystemExit("--train-world %s: the set %s is not in the library of places (%s); a specialized v4 round plays the list's own places (D4 = A)" % (tw, tw, env_index()))
        if n[0] == 0 or n[1] == 0:
            raise SystemExit("--train-world %s: the set has %d train place(s) and %d hash-held-out place(s); a specialized round needs both (tools/envextract)" % (tw, n[0], n[1]))


REVALIDATE_REFUSES = ("rejudge", "classes", "edge", "follow", "spells", "gear", "worth", "gap", "globals", "consts", "recalib", "logistics", "loot")   # every stage that searches or re-judges values


def load_live(a):
    """--live: the round's copy of the live table, <out>/live-base.json, made at the round's FIRST start and the only one read afterwards (a
    round is one question: a table shipped by another round meanwhile does not move a RUNNING one; live/table.py apply then refuses its
    delta, which was measured on the old base). A START (or resume) whose copy is no longer the table is refused before any work
    (live/table.py check_copy, review F2): use a new --out. Every row is checked as a spec before any of it reaches a shell script."""
    global LIVE, LIVE_LOOT
    copy = os.path.join(a.out, "live-base.json")
    try:
        livetab.check_copy(a.live, copy)   # review F2: a --out whose copy is not the table any more can only re-measure an old base
        if not os.path.exists(copy):
            t = livetab.load(a.live)
            livetab._write(copy, t)
        LIVE = livetab.load(copy)
        for r in LIVE["rows"]:
            livetab.check_spec("%s=%s" % (r["knob"], r["value"]))
    except livetab.Refused as e:
        raise SystemExit("--live: %s" % e)
    LIVE_LOOT = None if getattr(a, "revalidate", False) else livetab.loot_sets(LIVE)
    try:
        now = livetab.sha(livetab.load(a.live))
    except livetab.Refused:
        now = None
    return now


def live_wrapper_args():
    """The live table's COMBAT values as simulator switches for the wrapper ([] without --live, with --revalidate, or with no combat row)."""
    if LIVE is None or revalidating():
        return []
    curves, sets = livetab.combat_args(LIVE)
    out = []
    for c in curves:
        out += ["--curve", c]
    if sets:
        out += ["--set", sets]
    return out


def wrapper_texts(binary, flags, world):
    """The two wrapper scripts' text (the sim's --sim-flags wrapper and the held-out one). Their sha is ident()'s "bin:", so EVERY combat key moves
    with them. CA-1: the live combat values come AFTER the round's switches and BEFORE every command's own (the last value of a knob stands:
    checked on the real binary for --curve and --set). THE ONE PLACE THE BASE ARM'S TABLE ENTERS: BASE_ENDS closes the wrapper's own switches (mates_base), so what a command adds after them is the candidate."""
    flags = list(flags) + live_wrapper_args()
    cfgs = shipcfg.configs_hash()   # a configuration edited in Python is another wrapper, so its behaviour ids are measured again
    end = [BASE_ENDS] if mates_base() else []
    body = "#!/bin/sh\n# tune_driver --sim-flags wrapper: configs %s, binary sha256 %s\nexec %s %s \"$@\"\n" % (cfgs, sha(binary), binary, " ".join(flags + end))
    hbody = "#!/bin/sh\n# tune_driver held-out wrapper: configs %s, binary sha256 %s\nexec %s %s \"$@\"\n" % (cfgs, sha(binary), binary, " ".join(flags + (HOLD_FLAGS if world == "v4" else HOLD_FLAGS[2:]) + end))
    return body, hbody


def check_start(a):
    """What the stages to run need, said BEFORE any work (review E2 of 2d6948a4: worth and loot met these only at their own stage, after the long
    ones, and adding the flag then changes every cache key, so the whole run was lost): --sim-flags "--consumables on" for worth and loot (both read
    the consumables kit), and for the loot episodes --loot-places <set> with its compiled <set>.loot.json (no held-out places = no table is kept)."""
    stages = a.stages.split(",")
    if getattr(a, "live", None) and a.ship != SHIP_MODE:   # MFO-B1103: said now, not after the hours it takes
        raise SystemExit("--live is a round whose values go onto the live table: it needs --ship %s (this one is --ship %s), else nothing it finds could ship; refused before any work" % (SHIP_MODE, a.ship))
    if getattr(a, "revalidate", False):   # CA-1: the live table itself against the compiled one; a search would grade a table nobody asked about
        if not getattr(a, "live", None):
            raise SystemExit("--revalidate grades the live table: it needs --live <table.json>; refused before any work")
        searched = [s for s in stages if s in REVALIDATE_REFUSES]
        if searched:
            raise SystemExit("--revalidate runs no search stage (it grades the live table as it is): remove %s from --stages; refused before any work" % ",".join(searched))
    if "gear" in stages:
        gear_round.check(a)
    for st in ("worth", "loot"):
        if st in stages and "--consumables on" not in (a.sim_flags or ""):
            raise SystemExit("--stages has %s, which needs --sim-flags \"--consumables on\" (the consumables kit is what its values are worth against); refused before any work" % st)
    if "loot" in stages and getattr(a, "loot_world", "episodes") == "episodes":
        if not getattr(a, "loot_places", ""):
            raise SystemExit("--stages has loot (the episodes): it needs --loot-places <Vanilla|LoreRim|Tuxborn>, else there are no held-out places and no table could be kept; refused before any work")
        loot_table(a.loot_places)   # a missing <set>.loot.json stops here, not hours in


def followup_args(a, default_stages):
    """--followup: the follow-up round's stages (unless --stages was given) and its sim switches in --sim-flags (one of each; a contrary one is refused)."""
    flags = a.sim_flags.split()
    for k in range(0, len(FOLLOWUP_FLAGS), 2):
        sw, v = FOLLOWUP_FLAGS[k], FOLLOWUP_FLAGS[k + 1]
        if sw in flags:
            i = flags.index(sw)
            if i + 1 >= len(flags) or flags[i + 1] != v:
                raise SystemExit("--followup: --sim-flags names %s %s, the follow-up round is %s %s" % (sw, flags[i + 1] if i + 1 < len(flags) else "", sw, v))
        else:
            flags += [sw, v]
    for kv in FOLLOWUP_SETS:   # review N4: the mixed-stock kits, matched by the knob's name
        name = kv.split("=", 1)[0]
        given = [flags[i + 1] for i in range(len(flags) - 1) if flags[i] == "--set" and flags[i + 1].split("=", 1)[0] == name]
        if any(g != kv for g in given):
            raise SystemExit("--followup: --sim-flags names --set %s, the follow-up round is --set %s" % (" ".join(given), kv))
        if not given:
            flags += ["--set", kv]
    a.sim_flags = " ".join(flags)
    if a.stages == default_stages:
        a.stages = FOLLOWUP_STAGES
    # review F1 of cd978c55: the built-in world's potion worth is the round's OWN table, measured by prep under the round's flags (PotionWorth.h is in
    # the old U's units). A table named by hand could be in any units, so it is refused; the file below is reused only while its stamp matches.
    if getattr(a, "builtin_worth", None):
        raise SystemExit("--followup measures the built-in world's potion worth itself (prep, <out>/potworth-builtin.txt, under the round's flags): --builtin-worth is refused")
    a.builtin_worth = os.path.abspath(os.path.join(a.out, "potworth-builtin.txt"))


def with_foeways(stages):
    """The round's stages with the behaviour check behind all others, when its game draws behaviours and it has a joint gate (a round without one ships no table). Else as they are."""
    order = stages.split(",")
    if not foe_mix_on() or not {"joint", "foeways"} & set(order):
        return stages
    return ",".join([x for x in order if x not in ("foeways", "summary")] + ["foeways"] + (["summary"] if "summary" in order else []))


def ship_same_folder(a, ship):
    """A folder's decisions belong to one game: a resume under another --ship / --ship-set (or, outside legacy, another state of the game) is refused."""
    p = os.path.join(a.out, "summary.json")
    try:
        old = json.load(open(p)).get("config") if os.path.exists(p) else None
    except ValueError:
        return   # cut off by a kill: nothing of it is carried over
    why = shipcfg.same_game(old.get("ship"), ship) if old else ""
    if why:
        raise SystemExit("--out %s: %s: give this round its own --out; refused before any work" % (a.out, why))


def choosable_cells(binary):
    """Item C: the names of NEW_CELLS (order kept) the binary's --print-choosable lists (Classes::Choosable). A binary that cannot answer stops
    the driver: never a silent fallback to all 23."""
    try:
        r = subprocess.run([binary, "--print-choosable"], capture_output=True, text=True)
    except OSError as e:
        raise SystemExit("--cells all reads the finished classes from `%s --print-choosable` and it cannot run: %s" % (binary, e))
    lines = [l for l in r.stdout.splitlines() if l.strip()]
    if r.returncode != 0 or not lines:
        raise SystemExit("--cells all reads the finished classes from `%s --print-choosable` and it failed (rc %d): %s" % (binary, r.returncode, (r.stderr or r.stdout).strip()[-300:]))
    ok = set(lines[-1].strip().split(","))
    return [c for c in NEW_CELLS if c in ok]


def apply_cells(a):
    """--cells / --unfinished: sets CELLS and POOLED and adds the sim's --parked (and --unfinished) to a.sim_flags. a.bin must be the binary itself."""
    global CELLS
    if a.unfinished and a.cells != "all":
        raise SystemExit("--unfinished widens --cells all: give --cells all with it")
    if a.cells != "all":
        return
    CELLS = CELLS15 + (list(NEW_CELLS) if a.unfinished else choosable_cells(a.bin))
    POOLED["beta1"] = ",".join(CELLS)
    for flag, on in (("--parked", True), ("--unfinished", a.unfinished)):
        if on and flag not in a.sim_flags.split():
            a.sim_flags = (a.sim_flags + " " + flag).strip()


def main():
    global A, CFG, POOL
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bin", required=True, help="the built simulator (SIM_OUT of tools/iaus_sim/run.sh)")
    ap.add_argument("--out", required=True, help="the run's directory: progress.log, summary.json, summary.md (the results are in the store, --store)")
    ap.add_argument("--sight-knobs", action="store_true", help="search the knobs that read sight too (SIGHT_GATED_*). OFF: the lab's sight is geometry whose error against the engine's rays is not measured")
    ap.add_argument("--smoke", action="store_true", help="a few seeds and knobs, every stage exercised; its numbers are NOT results")
    ap.add_argument("--for-class", help="THE NEW-CLASS WORKFLOW (iaus-sim-v2.md 34.4): one class (a new or changed row), on an --out that holds the earlier run: sets --classes to it and --stages to prep,classes,joint,edge,gap,floor,summary")
    ap.add_argument("--cells", choices=("15", "all"), default="15", help="15 (default): the Beta 1 cells. all: + the parked T3 / T4 / T5 classes the game lets a player pick (the binary's --print-choosable; adds the sim's --parked to every run; the pooled stages, rating and logistics cover them)")
    ap.add_argument("--unfinished", action="store_true", help="with --cells all: every one of the 23 (38 cells), the classes that are not Classes::Choosable too; adds the sim's --unfinished to every run")
    ap.add_argument("--classes", help="comma list; default every cell of the run (--cells), the furthest from the oracle first")
    ap.add_argument("--worlds", default="builtin,LoreRim,Tuxborn,Vanilla")
    ap.add_argument("--train-world", default="builtin", help="where every value is proposed, trained and gated (train-world plan S1). builtin (default): the generalized round. "
                    "<list>: a SPECIALIZED round for that list, with --worlds <list> alone (marth D2 = A), on the list's own places (v4) and potion table; the stages "
                    "default to %s (logistics and loot refused until slice S4); summary.json records config.train_world and rule_specialized" % SPEC_STAGES)
    ap.add_argument("--stages", default=DEFAULT_STAGES)
    ap.add_argument("--followup", action="store_true", help="THE FOLLOW-UP ROUND (iaus-sim-v4.md 25): --stages %s (unless given) and the sim switches %s added to --sim-flags; refuses --utility v1 / --kits v1 / --consumables off in --sim-flags" % (FOLLOWUP_STAGES, " ".join(FOLLOWUP_FLAGS)))
    ap.add_argument("--rejudge", default="warrior:6.32.b=0.15", help="space-separated --curve specs to re-judge under RULE")
    ap.add_argument("--builtin-worth", help="a potion-worth table for the built-in world instead of PotionWorth.h")
    ap.add_argument("--no-worker", action="store_true", help="one simulator process per chunk instead of the persistent `sim --serve` workers")
    ap.add_argument("--no-race", action="store_true", help="measure every candidate of a sweep on every train seed (the pre-2.11.1 driver; the racing proof's reference)")
    ap.add_argument("--loot-world", choices=("episodes", "stops"), default="episodes", help="the loot stage's world: episodes = looting in the fight world (sim v4 batch L, Loot.h); stops = the older 8-stop lab (Logistics.h)")
    ap.add_argument("--loot-places", default="", help="the extracted set the loot episodes are played in (Vanilla, LoreRim, Tuxborn: ~/.cache/mfo-env/<set> and ~/.cache/mfo-list-balance/<set>.loot.json); default: the hand-made loot fixtures. The kept table is then checked on <set>/heldout")
    ap.add_argument("--sim-flags", default="", help="simulator switches for EVERY run of this driver (batch 3 models, e.g. '--ranged-perks --point-blank'); they go into a wrapper in --out whose text names the binary's sha256, so they are part of every cache key")
    ap.add_argument("--world", choices=("v2", "v3", "v4"), default="v4", help="v4 (the default since sim v4 batch C, iaus-sim-v4.md 15): the environment world on the library's TRAIN places (MFO_ENV_CACHE, default ~/.cache/mfo-env) with field-size books; the follow and spells stages check on the held-out places and books. Older text: the simulator's world for EVERY run of this driver (iaus-sim-v3.md): v3 (the default since the sim mirror batch of 11-17, marth 11-16 'v3 default after data': the field cast delay and the chase-waiver fix are in), the positional world; v2 = the lab every tuning up to 2.11.5 was searched in, kept working. Passed to the simulator as --world, through the same wrapper as --sim-flags")
    ap.add_argument("--oracle-cuts", default=ORACLE_CUTS, help="simulator switches of the oracle race's cost cuts, on every oracle run of the gap, follow and spells stages (default: %(default)s; iaus-sim-v4.md 15.7). '' = the race without them")
    ap.add_argument("--knobs", help="a regular expression: the classes / edge / gap stages search only the knobs whose name matches (e.g. '^equip\\.' for the posture curves); the gates are unchanged")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 16)
    ap.add_argument("--decisions", choices=("auto", "ask"), default="auto", help="auto (default): every former open decision is decided by a rule (class card + potion gates, tuner-auto-decisions.md) or is a report-only note, all in summary.json auto_decisions; ask: the old open decisions, no card / potion gate")
    ap.add_argument("--replay", help="replay the open_decisions of an earlier summary.json through the automatic rules, offline (no simulator), and print the table")
    ap.add_argument("--store", help="the result store (store.py, SQLite): default $MFO_TUNE_STORE, else <parent of --out>/store/results.sqlite, shared by every round of this machine")
    ap.add_argument("--no-reuse", dest="reuse", action="store_false", help="never serve a result of another binary, even of an equal behaviour id (S1a item 3)")
    ap.add_argument("--store-only", action="store_true", help="read the store only (a replay proof or an audit): any result it lacks stops the run instead of running the simulator")
    ap.add_argument("--no-emit-runs", dest="emit_runs", action="store_false", help="do not write one dashboard results file per finished sweep")
    ap.add_argument("--live", help="CA-1: the LIVE TABLE (live/table.py), the record of what ships. Its combat values go into the simulator wrapper, so every base arm of this round "
                    "is the live table played in this round; its loot-side values go on the loot command sites. Copied to <out>/live-base.json at the first start and read only there. "
                    "It is the base a delta is applied onto, never a gate (marth 12-15)")
    ap.add_argument("--revalidate", action="store_true", help="CA-1: grade the live table itself (its class rows and combat shared values) against the compiled table in this round: "
                    "the wrapper carries no live value and final_curves() / final_sets() are the live table's. Needs --live; refused with any search stage. Ships nothing")
    ap.add_argument("--oracle-gate", action="store_true", help="CA-1: the joint gate also plays the whole table and its base on the class oracle's gap fights (oracle_gate_check) and fails when the "
                    "oracle gap rises beyond noise (marth 12-15: every round is against the oracle where there is one). The combat rounds' manifests set it")
    ap.add_argument("--emit-redo", action="store_true", help="render again the dashboard files of sweeps whose render was dropped or failed (or, from a driver before S1a, only submitted)")
    ap.add_argument("--ship", choices=shipcfg.MODES, default="legacy", help="which game the fights play (ship_config.py, shipped/ship_rows.py): legacy (default until slice SG-5) = the lab's own switches; "
                    "game = every bound switch as the game ships it; target = the game's plus the roads that wait for a field test. Part of every store key; a folder keeps the mode it began with")
    ap.add_argument("--ship-set", default="", help="one or more of the simulator's switches on top of --ship, e.g. fillSwing=off")
    ap.add_argument("--estimate", action="store_true", help="a round with the gear stage: print what it costs (hours on 12 and on 7 cores) and end before the first fight")
    ap.add_argument("--ship-accept", metavar="HASH", help="go on with a binary whose game (its hash) is not this tree's any more: a round that began before the tree moved. Recorded in the summary")
    A = ap.parse_args()
    global ALLOW_SIGHT_KNOBS
    ALLOW_SIGHT_KNOBS = bool(A.sight_knobs)
    if A.replay:
        return replay(A.replay)
    if A.for_class:
        if A.classes or A.stages != ap.get_default("stages"):
            raise SystemExit("--for-class sets --classes and --stages itself: give neither")
        A.classes, A.stages = A.for_class, FOR_CLASS_STAGES
    spec_default = TW() != "builtin" and A.stages == ap.get_default("stages")
    if spec_default:   # a specialized round leaves out the stages that are not specialized yet (SPEC_STAGES = the default less logistics and loot; --followup's too)
        A.stages = SPEC_STAGES
    if A.followup:
        followup_args(A, ap.get_default("stages"))
    global U_SCALE
    U_SCALE = u_scale(A.sim_flags)   # F7: the fixed J thresholds in the round's U units (1 under --utility v1)
    check_start(A)
    A.worlds = A.worlds.split(",")
    check_train_world(A)   # the specialized round's refusals (train-world plan 3.5), before any work
    A.bin = os.path.abspath(A.bin)
    ship = shipcfg.start(A.bin, A.ship, A.ship_set, A.ship_accept)   # the binary plays the game this tree ships, or nothing runs
    ship_same_folder(A, ship)
    A.stages = with_foeways(A.stages)
    apply_cells(A)
    if A.world == "v4" and not os.path.exists(env_index()):
        raise SystemExit("--world v4 needs the library of places: %s is missing (tools/envextract builds it; MFO_ENV_CACHE points elsewhere). --world v3 is the plane." % env_index())
    bin_sha = sha(A.bin)   # of the simulator itself, before any --sim-flags wrapper
    CFG = SMOKE if A.smoke else FULL
    os.makedirs(A.out, exist_ok=True)
    live_given_sha = load_live(A) if A.live else None
    sim_flags = world_flags(A.world, A.sim_flags, "all" if TW() == "builtin" else TW())   # sim v3: the world is ALWAYS said (the binary's own default is v3); D4 = A: a specialized round plays its list's places
    if sim_flags:   # batch 3: one wrapper per (binary, flags); its text carries the binary's sha256, so ident() (sha of A.bin) keys on both
        flags = sim_flags
        if any(f in ("--list", "--potion-worth", "--classes", "--seed", "--seeds", "--curve") for f in flags):
            raise SystemExit("--sim-flags takes model switches only, never a world, a class, a seed or a curve")
        body, hbody = wrapper_texts(A.bin, flags, A.world)
        for which, text in (("bin", body), ("bin_hold", hbody)):   # the held-out wrapper: the same switches, then the held-out places and books (the LAST of a repeated switch stands)
            wrap = os.path.join(A.out, "sim-%s.sh" % hashlib.sha256(text.encode()).hexdigest()[:12])
            if not os.path.exists(wrap) or open(wrap).read() != text:
                with open(wrap, "w") as f:
                    f.write(text)
                os.chmod(wrap, 0o755)
            setattr(A, which, wrap)
    if A.ship != "legacy":   # the game's switches are asked again of the command every fight runs: the check above saw the binary without --sim-flags and --world
        real = shipcfg.ship_table.ask(A.bin, ())["values"]
        moved = ["%s %s -> %s" % (k, ship["values"].get(k), v) for k, v in sorted(real.items()) if ship["values"].get(k) != v]
        if moved:
            raise SystemExit("--sim-flags / --world move the game's switches (%s): use --ship-set; refused before any work" % ", ".join(moved))
    POOL = cf.ThreadPoolExecutor(max_workers=A.jobs)
    global EMIT, STORE
    A.store = os.path.abspath(A.store or storemod.default_path(A.out))
    STORE = storemod.Store(A.store)
    global REUSER
    REUSER = Reuser(STORE, log) if A.reuse else None
    EMIT = Emitter(emit_mark)
    load_cache()
    prev = os.path.join(A.out, "summary.json")
    if os.path.exists(prev):   # a resumed or one-stage run sees what the earlier stages decided (the accepted values feed the later stages)
        try:
            old = json.load(open(prev))
            if old.get("config", {}).get("smoke") == A.smoke:
                for line in carry_over(old, A.cells + ("+unfinished" if A.unfinished else ""), bin_sha, same_behaviour, live_identity()):
                    log(line)
        except ValueError:
            pass   # cut off by a kill: every stage it held replays from the cache
    SUMMARY["config"] = dict(CFG, smoke=A.smoke, worlds=A.worlds, bin=A.bin, sim_flags=A.sim_flags, world=A.world, knobs=A.knobs, cells=A.cells, unfinished=A.unfinished, cell_list=list(CELLS), bin_sha=bin_sha, classes=A.classes, stages=A.stages, store=A.store, ship=ship)
    if foe_mix_on():   # ONLY then: which foes this round met
        SUMMARY["config"]["foe_ways"] = foe_ways()["hash"]
    if TW() != "builtin":   # ONLY when specialized: a generalized summary.json keeps its keys byte for byte
        SUMMARY["config"]["train_world"] = TW()
        SUMMARY["config"]["spec_rule"] = dict(SPEC_RULE)
        SUMMARY["rule_specialized"] = SPEC_RULE_TEXT
    if LIVE is not None:   # CA-1: ONLY with --live (a summary without it keeps its keys byte for byte)
        SUMMARY["live"] = {"identity": live_identity(), "sha": livetab.sha(LIVE), "rows": len(LIVE["rows"]), "copy": os.path.join(A.out, "live-base.json"),
                           "given": os.path.abspath(A.live), "revalidate": bool(A.revalidate), "oracle_gate": bool(A.oracle_gate),
                           "newest_round": LIVE["history"][-1]["id"] if LIVE["history"] else None}
    c = STORE.counts()
    log("START%s stages=%s worlds=%s store=%s (%d rows, %d texts)" % (" (SMOKE)" if A.smoke else "", A.stages, ",".join(A.worlds), A.store, c["rows"], c["texts"]))
    log("SHIP %s: %s; %d switch(es) of the game the simulator does not model (summary.md)" % (shipcfg.identity(), " ".join("%s=%s" % kv for kv in sorted(ship["values"].items())), len(ship["unmodelled"])))
    if LIVE is not None:
        log("LIVE table %s (%d rows, newest round %s)%s: %s" % (livetab.sha(LIVE), len(LIVE["rows"]), SUMMARY["live"]["newest_round"],
            " -- REVALIDATE: the live table against the compiled one, nothing ships" if A.revalidate else "", "every base arm of this round is it (the wrapper)" if not A.revalidate else "the wrapper carries no live value"))
        if live_given_sha != livetab.sha(LIVE):   # cannot happen after check_copy unless the table moved between the two reads
            raise SystemExit("--live: %s moved while this round started (now %s, the copy %s): run it in a new --out" % (A.live, live_given_sha, livetab.sha(LIVE)))
    if "gear" in A.stages.split(","):
        for line in gear_round.estimate_lines(sys.modules[__name__], A.stages.split(",")):
            log(line)
        if A.estimate:
            return 0
    if TW() != "builtin":
        log("SPECIALIZED round: --train-world %s (SPEC_RULE %s); %s; logistics and loot are not specialized until slice S4"
            % (TW(), json.dumps(SPEC_RULE, sort_keys=True), "the stages are the specialized default %s" % SPEC_STAGES if spec_default else "the stages as given"))
    stages = {"prep": stage_prep, "rejudge": stage_rejudge, "classes": stage_classes, "joint": stage_joint, "edge": stage_edge, "gear": stage_gear, "globals": stage_globals, "consts": stage_consts, "floor": stage_floor, "posturecheck": stage_posturecheck, "foeways": stage_foeways, "rating": stage_rating, "recalib": stage_recalib, "gap": stage_gap, "follow": stage_follow, "spells": stage_spells, "logistics": stage_logistics, "worth": stage_worth, "loot": stage_loot}
    order = A.stages.split(",")
    done = []
    i = 0
    while i < len(order):
        name = order[i]
        i += 1
        if name == "summary":
            continue
        SUMMARY["open_decisions"] = [d for d in SUMMARY["open_decisions"] if d.get("stage") != name or (scope() and d.get("cls") and d["cls"] not in scope())]   # a scoped re-run keeps the other classes' decisions
        SUMMARY["auto_decisions"] = [d for d in SUMMARY["auto_decisions"] if d.get("stage") != name or (scope() and d.get("cls") and d["cls"] not in scope())]
        n0, a0 = len(SUMMARY["open_decisions"]), len(SUMMARY["auto_decisions"])
        STAGE[0] = name
        SUMMARY.setdefault("cache_stats", {})[name] = {"seed_runs": 0, "from_cache": 0}   # this invocation's numbers (a resumed run replaces them)
        t0 = time.time()
        stages[name]()
        for d in SUMMARY["open_decisions"][n0:] + SUMMARY["auto_decisions"][a0:]:
            d["stage"] = name
        cs = SUMMARY["cache_stats"][name]
        cs["wall_s"] = round(time.time() - t0, 1)
        save_summary()
        log("STAGE %s done (%.0f s; seed runs %d, %d of them served from the cache = %.1f%%)" % (name, cs["wall_s"], cs["seed_runs"], cs["from_cache"], 100.0 * cs["from_cache"] / max(1, cs["seed_runs"])))
        done.append(name)
        again, why = rerun_after(name, done, order[i:])
        if again:
            log("%s: %s run again after it" % (why, ",".join(again)))
            order[i:i] = again
    SUMMARY["ship"] = ship_state()
    save_summary()
    finish_emits()
    log("DONE: %s/summary.md, %d open decision(s), %d automatic decision(s)" % (A.out, len(SUMMARY["open_decisions"]), len(SUMMARY["auto_decisions"])))
    return 0


if __name__ == "__main__":
    sys.exit(main())
