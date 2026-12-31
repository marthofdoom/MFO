#!/usr/bin/env python3
"""iaus_sim/live/table.py -- THE LIVE TABLE: the record of the tuning values that ship, and the base every round's delta is applied onto.
Standard library only. Plan: Docs/research/2026-12/class-agnostic-rounds-plan.md 2.1 and 4.1 (slice CA-1).

WHAT IT IS, AND WHAT IT IS NOT (marth 2026-12-15: "every round is always against oracles unless that thing has no oracle ... comparing old
runs with different parameters nay not be valid"). The live table is the RECORD of what ships and the BASE a round starts from and applies
its delta onto. It is NEVER a gate and never a number a round is compared with: a round plays its own base arm (the live values, through the
driver's wrapper, tune_driver.py --live) in the same round, with the same binary, flags and seeds as its candidates, and gates on the oracle
where the area has one, pass / fail where it has none, and on its own base otherwise. A delta is applied only onto the base it was measured
on (apply() refuses another base).

usage: table.py --table <table.json> seed --from <MFO_Tuning dir> [--skip <file,...>] [--force]
       table.py --table <table.json> show
       table.py --table <table.json> drop --round <id> [--dest <dir>]
       table.py --table <table.json> remove [--file <name,...>] [--knob <knob,...>] --base <sha> --why <text> [--dest <dir>]
       table.py --table <table.json> write [--dest <dir>] [--headers <dir>]
  --table defaults to $MFO_LIVE_TABLE. --dest defaults to <table dir>/MFO_Tuning. apply / remove / drop rewrite that folder from the table
  under the same lock (apply when run_round gives it a dest); seed writes no game files, run `write` after it. The files are built and
  verified in a scratch folder BEFORE the table is saved; a failure after that is reported as "table applied, game files NOT written".

FILE (table.json): {"version", "utility": "team", "rows": [{"knob", "value", "file", "round", "date", "evidence"}], "history": [...]}
  knob    the text left of '=' in the simulator's syntax: <class>:<path> (a class row, the sim's --curve), worth.* / loot.* / t.* / w.* /
          aw.* / c.* / sw.* (the sim's --set). value: the text right of it, as written (never re-formatted).
  file    the game file the row lives in (native/iaus/TuningFile.cpp BuildFileList): <class> | shared | potions | looting. ONE reader:
          file_of(). TOWN IS NOT IN THE TABLE (review R1 of bb72865a): no round produces town.* values and main keeps editing town.txt, so a
          copy of its rows would silently revert main's later edits. seed skips town.txt (and says so), the table never holds a town.* row
          (load / apply refuse one), and write_files copies the shipped town.txt (the header source's) byte for byte.
  history one entry per applied round: {round, id, date, base, after, evidence, replaced: [{knob, old: <row or null>}]}.
sha(table) hashes the canonical rows only (knob, value), so a history entry never moves it.

ONE CLASSIFIER of a knob's side: side_of() -> combat | loot | town (is_loot_side() is side_of() == "loot"). loot.* and the loot-side
WorthTable rows (LOOT_WORTH) are read by no fight: they never go into the combat wrapper (combat_args), only onto the loot command sites
(loot_sets). town.* is classified but never held by the table.
"""
import argparse
import contextlib
import fcntl
import hashlib
import json
import os
import re
import shutil
import sys
import tempfile
import time

VERSION = 1
# The WorthTable rows only the loot side reads (tune_driver.py WORTH_NOT_SEARCHED says "no fight reads it" for each). CA-2 searches them.
LOOT_WORTH = ("worth.buffTypeWeightShare", "worth.buffRankFortifyHealth", "worth.buffRankResist", "worth.buffRankAttack", "worth.buffRankSkill",
              "worth.buffRankPool", "worth.buffRankRegen", "worth.buffRankInvisibility")
SHARED_PREFIXES = ("t.", "w.", "aw.", "c.", "sw.")   # shared.txt (TuningFile.cpp ApplySharedEntry + SetTuningScalar)
# The game's NON-CLASS files and their kind (TuningFile.cpp BuildFileList; test_tune_driver LiveTable pins this against it). Every other
# <slug>.txt of the folder is a class file (Kind::Class). shared.txt takes comma lists (RebuildShared); the others one entry per line.
FIXED_FILES = {"shared": "Shared", "potions": "Potions", "looting": "Looting", "town": "Town"}
SHARED_FILES = tuple(FIXED_FILES)   # every non-class file (the name predates town.txt)
COMMA_FILES = ("shared",)
SPEC_RE = re.compile(r"^[A-Za-z0-9_.:\-]+=[-0-9.eE]+$")   # what may be written into a shell script (tune_driver's wrapper) or a game file
NOT_HELD = ("town",)   # game files the table never holds: no round produces their values, so write_files copies the shipped file verbatim (R1)
SLUG_RE = re.compile(r"^[a-z0-9][a-z0-9-]*$")
# A class file's header when the header source has no file of that class (the same text as the shipped header-only class files).
CLASS_HEADER = """# MFO IAUS tuning file. It OVERRIDES the compiled values; delete a line (or the file) and that value goes back to the shipped one.
# Checked every ~2 seconds while the game runs: save a change and it is live a few seconds later, no restart. Not editable in game.
# One entry per line. '#' starts a comment. Blank lines are ignored. A bad line is skipped with a [tuning] warning in MFO.log (file, line, why);
# the rest of the file still applies. The syntax is the simulator's (tools/iaus_sim), so a tuning run's lines paste in unchanged.
#
# THIS FILE: the '{c}' class row only. The "{c}:" prefix on a line is optional; a line naming a different class is rejected.
"""


class Refused(Exception):
    pass


class FilesNotWritten(Exception):
    """The table was saved (it holds the round) but the game files could NOT be written to dest after (review R2 of bb72865a). Not a Refused:
    the table moved. Run `table.py write` to rewrite the folder."""


def file_of(knob):
    """THE ONE READER of which game file a knob lives in. Raises Refused for a knob no game file takes (a simulator-only knob: util.*, kit.*, st.*, pk.* ...)."""
    if ":" in knob:
        slug = knob.split(":", 1)[0]
        if not SLUG_RE.match(slug):
            raise Refused("%r: not a class slug" % knob)
        return slug
    if knob.startswith("worth."):
        return "potions"
    if knob.startswith("loot."):
        return "looting"
    if knob.startswith("town."):
        return "town"
    if knob.startswith(SHARED_PREFIXES):
        return "shared"
    if knob.startswith("gear."):   # EQ-4: found by the gear round, in <round>/gear.txt. EQ-5 brings the loader, EQ-6 the judge: until then a live gear.txt would change nothing and look as if it did
        raise Refused("%r: the game does not read gear.txt yet (EQ-5, EQ-6), so it is no live value; the round's own folder holds it" % knob)
    raise Refused("%r: no game tuning file takes it (a simulator-only knob is never a live value)" % knob)


def side_of(knob):
    """THE ONE CLASSIFIER of who reads a knob: "combat" (a fight: the simulator wrapper), "loot" (no fight, the loot command sites only), or
    "town" (TownTuning: no simulator site at all, the record and town.txt only). combat_args, loot_sets and the driver's loot sites use it."""
    f = file_of(knob)
    if f == "town":
        return "town"
    if f == "looting" or knob in LOOT_WORTH:
        return "loot"
    return "combat"


def is_loot_side(knob):
    """A knob no fight reads and the loot sites do (side_of(knob) == "loot")."""
    return side_of(knob) == "loot"


def check_spec(spec):
    """(knob, value) of one '<knob>=<value>' spec, or Refused. The value must be a number the simulator and the game parse."""
    if not SPEC_RE.match(spec):
        raise Refused("%r is not a <knob>=<number> spec (letters, digits, _ . : - left of '=', a number right of it)" % spec)
    knob, value = spec.split("=", 1)
    try:
        float(value)
    except ValueError:
        raise Refused("%r: %r is not a number" % (spec, value))
    file_of(knob)
    return knob, value


def empty():
    return {"version": VERSION, "utility": "team", "rows": [], "history": []}


def load(path):
    try:
        t = json.load(open(path))
    except OSError as e:
        raise Refused("no live table at %s (%s): seed one first (table.py seed --from <MFO_Tuning dir>)" % (path, e))
    except ValueError as e:
        raise Refused("%s is not JSON (%s)" % (path, e))
    if t.get("version") != VERSION or not isinstance(t.get("rows"), list):
        raise Refused("%s: not a live table of version %d" % (path, VERSION))
    town = sorted(r.get("knob", "?") for r in t["rows"] if r.get("file") == "town")
    if town:
        raise Refused("%s holds town rows (%s ...): town is no part of the live table (review R1 of bb72865a); seed it again with --force" % (path, town[0]))
    return t


def canonical(t):
    return sorted([r["knob"], r["value"]] for r in t["rows"])


def sha(t):
    """sha256 (16 hex) of the canonical rows only: the identity of the VALUES, whatever the history says."""
    return hashlib.sha256(json.dumps(canonical(t), separators=(",", ":")).encode()).hexdigest()[:16]


def specs(t, pred=lambda r: True):
    return ["%s=%s" % (r["knob"], r["value"]) for r in sorted(t["rows"], key=lambda r: r["knob"]) if pred(r)]


def combat_args(t):
    """(curves, sets) of the live table's COMBAT values: a --curve spec per class row, ONE --set string (or None) of every shared row a fight
    reads. Sorted by knob: one value per knob, so the order carries no meaning and the wrapper text is deterministic."""
    curves = specs(t, lambda r: ":" in r["knob"])
    sets = specs(t, lambda r: ":" not in r["knob"] and side_of(r["knob"]) == "combat")
    return curves, (",".join(sets) or None)


def loot_sets(t):
    """The --set string (or None) of the live table's LOOT-SIDE rows: only the loot command sites take it."""
    return ",".join(specs(t, lambda r: is_loot_side(r["knob"]))) or None


def _write(path, t):
    tmp = path + ".tmp"
    with open(tmp, "w") as f:
        json.dump(t, f, indent=1, sort_keys=True)
        f.write("\n")
        f.flush()
        os.fsync(f.fileno())        # a power cut right after the rename must not leave an empty table
    if os.path.exists(path):
        shutil.copyfile(path, path + ".prev")
    os.replace(tmp, path)


def _commit(path, t, dest, headers):
    """Save the table AND write the game files, in the order that cannot ship half (review R2 of bb72865a): the files are built and verified in a
    scratch folder first (a Refused / read-back failure there leaves the table unmoved); then the table is saved; then dest is written. A failure
    of that last step is FilesNotWritten (the table already holds the round). The caller holds the lock."""
    if dest:
        with tempfile.TemporaryDirectory(dir=os.path.dirname(os.path.abspath(path)), prefix=".stage-") as stage:
            write_files(t, stage, headers)
    _write(path, t)
    if dest:
        try:
            write_files(t, dest, headers)
        except Exception as e:
            raise FilesNotWritten("table applied (now %s), game files NOT written to %s: %s: %s; run table.py write to rewrite them" % (sha(t), dest, type(e).__name__, e)) from e


@contextlib.contextmanager
def locked(path):
    """flock on <table dir>/table.lock: one writer at a time (two rounds may run side by side; only one ships first)."""
    d = os.path.dirname(os.path.abspath(path))
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, "table.lock"), "a+") as f:
        fcntl.flock(f, fcntl.LOCK_EX)
        try:
            yield
        finally:
            fcntl.flock(f, fcntl.LOCK_UN)


def _line_entries(stem, raw):
    """The entries of one line of <stem>.txt as the game reads it (TuningFile.cpp Walk): '#' starts a comment anywhere, a leading --set / --curve
    (and quotes around the rest) is dropped, shared.txt splits a comma list (RebuildShared), a class file's '<class>:' prefix is optional.
    -> [entry text] (empty for a comment or blank line)."""
    line = raw.split("#", 1)[0].strip()
    if not line:
        return []
    for tok in ("--set", "--curve"):
        if line.startswith(tok) and len(line) > len(tok) and line[len(tok)].isspace():
            line = line[len(tok):].strip()
            if len(line) >= 2 and line[0] in "\"'" and line[-1] == line[0]:
                line = line[1:-1].strip()
            break
    out = []
    for ent in (line.split(",") if stem in COMMA_FILES else [line]):
        ent = re.sub(r"\s*([=:])\s*", r"\1", ent.strip())
        if stem not in FIXED_FILES and ":" not in ent.split("=", 1)[0]:
            ent = stem + ":" + ent
        out.append(ent)
    return out


def parse_file(path, stem):
    """[(knob, value, line number)] of one tuning file. A line in the wrong file or a bad spec is Refused (the game would reject it)."""
    out = []
    for n, raw in enumerate(open(path, encoding="utf-8"), 1):
        for ent in _line_entries(stem, raw):
            try:
                knob, value = check_spec(ent)
            except Refused as e:
                raise Refused("%s.txt line %d: %s" % (stem, n, e))
            if file_of(knob) != stem:
                raise Refused("%s.txt line %d: %s belongs in %s.txt" % (stem, n, knob, file_of(knob)))
            out.append((knob, value, n))
    return out


def parse_dir(src, skip=()):
    """The value lines of an MFO_Tuning folder as {knob: value}: <class>.txt (the '<class>:' prefix optional), shared.txt (comma lists allowed),
    potions.txt, looting.txt. town.txt is NOT read (NOT_HELD: the shipped file is copied by write_files). A line in the wrong file, a prefix naming another class, a knob twice, or a bad spec is Refused (the
    game would reject or override it: the seed is the record, so it must say exactly what the game applies)."""
    rows, where = {}, {}
    names = sorted(f for f in os.listdir(src) if f.endswith(".txt"))
    if not names:
        raise Refused("%s holds no .txt tuning file" % src)
    for fn in names:
        stem = fn[:-4]
        if stem in skip or stem in NOT_HELD:
            continue
        if stem not in FIXED_FILES and not SLUG_RE.match(stem):
            raise Refused("%s: not a tuning file name" % fn)
        for knob, value, n in parse_file(os.path.join(src, fn), stem):
            if knob in rows:
                raise Refused("%s line %d: %s is set twice (also %s)" % (fn, n, knob, where[knob]))
            rows[knob], where[knob] = value, "%s line %d" % (fn, n)
    return rows


def seed(path, src, skip=(), force=False, dest=None, headers=None):
    """A new live table from an MFO_Tuning folder. Refused when the table exists (unless force: the old one is kept as <table>.replaced-<time>).
    dest: the game files are written from the new table under the same lock."""
    rows = parse_dir(src, skip)
    with locked(path):
        if os.path.exists(path):
            if not force:
                raise Refused("%s exists: a seed replaces the record of what ships; pass --force to mean it" % path)
            os.replace(path, "%s.replaced-%s" % (path, time.strftime("%Y%m%d-%H%M%S")))
        t, now = empty(), time.strftime("%Y-%m-%d %H:%M:%S")
        ev = {"from": os.path.abspath(src), "skipped": sorted(skip), "not_held": list(NOT_HELD)}
        t["rows"] = [{"knob": k, "value": v, "file": file_of(k), "round": "seed", "date": now, "evidence": ev} for k, v in sorted(rows.items())]
        t["history"] = [{"round": "seed", "id": "seed", "date": now, "base": None, "after": sha(t), "evidence": ev, "replaced": []}]
        _commit(path, t, dest, headers)
    return t


def check_copy(path, copy):
    """A ROUND DIRECTORY IS ONE QUESTION ON ONE BASE (review F2 of 49baf7d5). <out>/live-base.json is the round's copy of the table, made at its
    first start; when the live table has moved since (another round shipped, rows were removed, a round was dropped, or this round shipped
    already), that --out can only re-measure the old base and its delta would be refused: Refused here, before any work. One rule for
    run_round and the driver."""
    if not os.path.exists(copy):
        return
    c, t = sha(load(copy)), sha(load(path))
    if c != t:
        raise Refused("%s holds the live table %s, the live table %s is %s now (another round shipped, rows were removed, a round was dropped, or "
                      "this round shipped already): this --out can only re-measure the old base and its delta would be refused. Run the round in a "
                      "NEW --out (what the two share is served from the store)" % (copy, c, path, t))


def ran_rounds(t):
    """THE ONE READER of which rounds a manifest's `needs` may count as run: every history entry's round, but not one recorded with a failed
    joint (MFO-B1271: a table from before round_delta refused it may hold such an entry)."""
    return {h.get("round") for h in t.get("history", []) if not str((h.get("evidence") or {}).get("verdict") or "").startswith("joint: FAIL")}


def apply(path, round_name, round_id, delta, base_sha, evidence, oracle_gap=None, dest=None, headers=None):
    """Apply a round's DELTA (a list of '<knob>=<value>' specs) onto the live table, under the lock. REFUSED, with nothing written, when:
    the table's sha is not base_sha (another round shipped meanwhile: the delta was gated on a base that no longer exists; re-gate it), the
    round id is already in the history, a spec is bad, or one knob is given twice. An EMPTY delta is recorded too (a round that ships
    nothing, e.g. revalidate, still says it ran on this base). oracle_gap: the round's oracle-gap record (the RATCHET, run_round
    round_record), kept in the history entry: a record of the trend toward the oracle, never a gate against an old round. dest: the game
    files are written from the table after, under the same lock. Returns the table after."""
    parsed = [check_spec(s) for s in delta]
    knobs = [k for k, _ in parsed]
    held = [k for k in knobs if file_of(k) in NOT_HELD]
    if held:
        raise Refused("%s: town values are not held by the live table (the shipped town.txt is copied verbatim)" % " ".join(held))
    dup = sorted({k for k in knobs if knobs.count(k) > 1})
    if dup:
        raise Refused("the delta sets %s twice" % ", ".join(dup))
    with locked(path):
        t = load(path)
        if sha(t) != base_sha:
            raise Refused("the live table is %s, the round was gated on %s: another round shipped meanwhile. Its values were measured on a base "
                          "that no longer exists; run the round again in a NEW --out on the current table (most of it is served from the store)" % (sha(t), base_sha))
        if any(h.get("id") == round_id for h in t["history"]):
            raise Refused("round %s is already in the live table's history" % round_id)
        now, by = time.strftime("%Y-%m-%d %H:%M:%S"), {r["knob"]: r for r in t["rows"]}
        replaced = []
        for k, v in parsed:
            old = by.get(k)
            replaced.append({"knob": k, "old": dict(old) if old else None})
            by[k] = {"knob": k, "value": v, "file": file_of(k), "round": round_name, "date": now, "evidence": evidence}
        t["rows"] = [by[k] for k in sorted(by)]
        h = {"round": round_name, "id": round_id, "date": now, "base": base_sha, "after": sha(t), "evidence": evidence, "replaced": replaced}
        if oracle_gap is not None:
            h["oracle_gap"] = oracle_gap
        t["history"].append(h)
        _commit(path, t, dest, headers)
    return t


def remove(path, files, base_sha, why, dest=None, headers=None, knobs=()):
    """Take every row of the named files, and the single rows named in knobs (each must be there), out of the live table (trap 4 of the plan: a seed's rows that fail revalidation). Recorded as a history
    entry like a round (id remove-<n>), so drop() can undo it. Refused on a stale base, like apply. dest: the game files rewritten, same lock."""
    with locked(path):
        t = load(path)
        if sha(t) != base_sha:
            raise Refused("the live table is %s, not %s: look at it again (table.py show) before removing rows" % (sha(t), base_sha))
        absent = sorted(set(knobs) - {r["knob"] for r in t["rows"]})
        if absent:
            raise Refused("no row %s in the live table" % ", ".join(absent))
        gone = [r for r in t["rows"] if r["file"] in files or r["knob"] in knobs]
        if not gone:
            raise Refused("no row of %s in the live table" % ", ".join(files))
        t["rows"] = [r for r in t["rows"] if r not in gone]
        rid = "remove-%d" % (1 + sum(1 for h in t["history"] if h["round"] == "remove"))
        t["history"].append({"round": "remove", "id": rid, "date": time.strftime("%Y-%m-%d %H:%M:%S"), "base": base_sha, "after": sha(t),
                             "evidence": {"why": why, "files": sorted(files), "knobs": sorted(knobs)}, "replaced": [{"knob": r["knob"], "old": r} for r in gone]})
        _commit(path, t, dest, headers)
    return t


def drop(path, round_id, dest=None, headers=None):
    """Undo the NEWEST history entry (its id must be round_id): its replaced rows come back, its new rows go. Only the newest: an older round
    is under the later rounds' gates (they were measured on a base that holds it). The seed is never dropped. dest: the game files rewritten
    from the table after, under the same lock (review F10: a drop that leaves the folder as it was ships the dropped round)."""
    with locked(path):
        t = load(path)
        if not t["history"] or t["history"][-1].get("id") != round_id:
            raise Refused("only the newest round can be dropped (newest: %s)" % (t["history"][-1].get("id") if t["history"] else "none"))
        h = t["history"][-1]
        if h["round"] == "seed":
            raise Refused("the seed is not a round: seed again with --force")
        by = {r["knob"]: r for r in t["rows"]}
        for rep in reversed(h["replaced"]):
            if rep["old"] is None:
                by.pop(rep["knob"], None)
            else:
                by[rep["knob"]] = rep["old"]
        t["rows"] = [by[k] for k in sorted(by)]
        t["history"].pop()
        if sha(t) != h["base"]:
            raise Refused("internal: dropping %s gives %s, its base was %s (the table was edited by hand?)" % (round_id, sha(t), h["base"]))
        _commit(path, t, dest, headers)
    return t


def rewrite(path, dest, headers=None):
    """The game files from the table as it is NOW, under the lock (a fresh load: never a table another writer has moved since)."""
    with locked(path):
        t = load(path)
        return t, write_files(t, dest, headers)


def default_dest(path):
    """<table dir>/MFO_Tuning: the folder every command that changes the table rewrites by default (run_round --round's default --dest too)."""
    return os.path.join(os.path.dirname(os.path.abspath(path)), "MFO_Tuning")


def header_of(src_dir, name):
    """The leading comment block of <src_dir>/<name>.txt, less its '# values:' line (this writer says its own), or None."""
    p = os.path.join(src_dir, name + ".txt") if src_dir else None
    if not p or not os.path.exists(p):
        return None
    out = []
    for line in open(p, encoding="utf-8"):
        if not line.startswith("#"):
            break
        if not line.startswith("# values:"):
            out.append(line if line.endswith("\n") else line + "\n")
    return "".join(out)


def default_headers():
    """The shipped MFO_Tuning folder of this repo (out/SKSE/Plugins/MFO_Tuning): the headers the game's files carry."""
    return os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "out", "SKSE", "Plugins", "MFO_Tuning"))


def write_files(t, dest, headers=None):
    """Every game file of the live table into dest: shared.txt, potions.txt, looting.txt always; a <class>.txt for every class with a
    row AND every class the header source has a file of (header only when it has no row). One value per line. town.txt is NOT built from the
    table (R1): the header source's town.txt is copied byte for byte at write time (none there: no town.txt is written). A file this writer wrote into dest before (the earlier MANIFEST.json) and does not write
    now (a class this table and the header source no longer know) is DELETED, so an older file never survives in dest (review F10); any other
    file is left and named (not_written_but_present). MANIFEST.json says what was written, what was removed and
    from which table. Every file is read back with the game's own reading (parse_file) and compared. The caller holds the table's lock
    (apply / remove / drop / rewrite). Returns the manifest."""
    headers = default_headers() if headers is None else headers
    os.makedirs(dest, exist_ok=True)
    try:
        prev = json.load(open(os.path.join(dest, "MANIFEST.json")))
        before = set(prev.get("files", {})) if "live_sha" in prev else set()   # only this writer's manifest (gen_class_files writes another shape)
    except (OSError, ValueError, AttributeError):
        before = set()
    by_file = {}
    for r in sorted(t["rows"], key=lambda r: r["knob"]):
        by_file.setdefault(r["file"], []).append((r["knob"], r["value"]))
    classes = set(f for f in by_file if f not in FIXED_FILES)
    if headers and os.path.isdir(headers):
        classes |= {f[:-4] for f in os.listdir(headers) if f.endswith(".txt") and f[:-4] not in FIXED_FILES and SLUG_RE.match(f[:-4])}
    s, last = sha(t), (t["history"][-1]["id"] if t["history"] else "none")
    written = {}
    for name in list(FIXED_FILES) + sorted(classes):
        vals = by_file.get(name, [])
        src = os.path.join(headers, name + ".txt") if headers else None
        if name in NOT_HELD:
            if not (src and os.path.exists(src)):
                continue
            body = open(src, "rb").read()
        else:
            head = header_of(headers, name) or (CLASS_HEADER.format(c=name) if name not in FIXED_FILES else "# MFO IAUS tuning file: %s.txt\n" % name)
            body = head + "# values: %d, from the live table %s (newest round: %s), written by tools/iaus_sim/live/table.py\n" % (len(vals), s, last)
            body += "".join("%s=%s\n" % kv for kv in vals)
            body = body.encode("utf-8")
        tmp = os.path.join(dest, name + ".txt.tmp")
        with open(tmp, "wb") as f:
            f.write(body)
        os.replace(tmp, os.path.join(dest, name + ".txt"))   # the game reads a file once its stamp is stable; a rename is one step
        written[name] = ["%s=%s" % kv for kv in vals]
    for name, vals in written.items():   # read back, the game's way
        if name in NOT_HELD:
            if open(os.path.join(dest, name + ".txt"), "rb").read() != open(os.path.join(headers, name + ".txt"), "rb").read():
                raise RuntimeError("read-back of %s.txt differs from the shipped file" % name)
            continue
        got = parse_file(os.path.join(dest, name + ".txt"), name)
        if sorted("%s=%s" % (k, v) for k, v, _ in got) != sorted(vals):
            raise RuntimeError("read-back of %s.txt differs: %s vs %s" % (name, [g[:2] for g in got], vals))
    removed, others = [], []
    for f in sorted(os.listdir(dest)):
        if not f.endswith(".txt") or f[:-4] in written:
            continue
        if f[:-4] in before and f[:-4] not in FIXED_FILES:
            os.remove(os.path.join(dest, f))
            removed.append(f)
        else:
            others.append(f)
    man = {"live_sha": s, "rows": len(t["rows"]), "newest_round": last, "rounds": [h["id"] for h in t["history"]], "files": written,
           "headers_from": headers, "removed": removed, "not_written_but_present": others, "written": time.strftime("%Y-%m-%d %H:%M:%S")}
    with open(os.path.join(dest, "MANIFEST.json"), "w") as f:
        json.dump(man, f, indent=1)
    return man


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--table", default=os.environ.get("MFO_LIVE_TABLE"))
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("seed")
    p.add_argument("--from", dest="src", required=True)
    p.add_argument("--skip", default="")
    p.add_argument("--force", action="store_true")
    sub.add_parser("show")
    p = sub.add_parser("drop")
    p.add_argument("--round", required=True)
    p.add_argument("--dest")
    p = sub.add_parser("remove")
    p.add_argument("--file", default="")
    p.add_argument("--knob", default="")
    p.add_argument("--base", required=True)
    p.add_argument("--why", required=True)
    p.add_argument("--dest")
    p = sub.add_parser("write")
    p.add_argument("--dest")
    p.add_argument("--headers")
    a = ap.parse_args(argv)
    if not a.table:
        ap.error("--table (or $MFO_LIVE_TABLE) is required")
    dest = getattr(a, "dest", None) or default_dest(a.table)
    try:
        if a.cmd == "seed":
            t = seed(a.table, a.src, tuple(x for x in a.skip.split(",") if x), a.force)
            print("table.py: seed skipped %s.txt (never held: the shipped file is copied verbatim by write); no game files written, run `write`" % ", ".join(NOT_HELD))
        elif a.cmd == "drop":
            t = drop(a.table, a.round, dest)
            print("table.py: game files rewritten -> %s" % dest)
        elif a.cmd == "remove":
            t = remove(a.table, [x for x in a.file.split(",") if x], a.base, a.why, dest, knobs=[x for x in a.knob.split(",") if x])
            print("table.py: game files rewritten -> %s" % dest)
        elif a.cmd == "write":
            t, man = rewrite(a.table, dest, a.headers)
            print("table.py: %d value(s) in %d file(s) -> %s (live %s)" % (man["rows"], len(man["files"]), dest, man["live_sha"]))
            if man["removed"]:
                print("table.py: removed from %s (no file of this table): %s" % (dest, " ".join(man["removed"])))
            if man["not_written_but_present"]:
                print("table.py: NOTE: %s hold(s) files this table did not write: %s" % (dest, " ".join(man["not_written_but_present"])))
            return 0
        else:
            t = load(a.table)
    except FilesNotWritten as e:
        print("table.py: %s" % e, file=sys.stderr)
        return 3
    except Refused as e:
        print("table.py: REFUSED, nothing written: %s" % e, file=sys.stderr)
        return 2
    c, s = combat_args(t)
    print("live table %s: %d row(s), rounds %s" % (sha(t), len(t["rows"]), " ".join(h["id"] for h in t["history"])))
    for r in sorted(t["rows"], key=lambda r: (r["file"], r["knob"])):
        print("  %-10s %s=%s  (%s)" % (r["file"], r["knob"], r["value"], r["round"]))
    print("combat: %d curve(s), set %s; loot side: %s" % (len(c), s or "-", loot_sets(t) or "-"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
