#!/usr/bin/env python3
"""THE RESULT STORE of the tune driver (sim-plan-1130 S1a items 2, 3, 5). HOST-ONLY, standard library only.

One SQLite file per machine (WAL), shared by every round and by the trainer: every simulator result the driver has, keyed by exactly
the key the driver builds for it (tune_driver.key_of for a J row, "<kind>:<args>#<ident>" for a text run). Nothing is held in RAM
beyond a small LRU of key ids and texts, so a round of 1.2 M rows runs in a small memory.

    tools/iaus_sim/store.py import <out dir> [--store <path>]   a round's cache.jsonl (the driver before S1a) into the store, once
    tools/iaus_sim/store.py stats [--store <path>]              what the store holds
    tools/iaus_sim/store.py verify <out dir> [--store <path>]   every row and text of <out>/cache.jsonl is in the store, byte-equal

KEYS     a J row's key is tune_driver.key_of's, byte for byte; a text key is the driver's with its file paths made path-free (norm_text_key).
TABLES   keys(id, h = sha256 of the key text, k = the key text zlib)   rows(key_id, seed, v = the result tuple as JSON)
         texts(h = sha256 of the key text, kind, bytes, k zlib, t = the output zlib)   emits(out, label, state)   meta(k, v)
         bins(bin, path)        a simulator (or --sim-flags wrapper) by the sha16 the keys carry, and where it was run from
         bincells(bin, cell, level, n)   how many results of a SCOPE (cell@world/cfg, scope_of) a binary has (who can be a reuse source)
         behaviour(bin, cell, level, bid)   the behaviour id of a cell on a binary (tune_driver.behaviour_id)
         reuse(cur, src, cell, level, checked, state, why)   the verified-reuse ledger: rows re-run and compared, or POISONED
         carry(cls, bid, ctx, data, at)   the classes stage's liveness screen, carried as ORDER only (S1a item 5)
A value is the exact JSON of the driver's tuple: json.dumps / json.loads round-trips a float exactly, so the import of an old round
reproduces its numbers bit for bit (verify proves it)."""
import argparse
import collections
import hashlib
import json
import os
import re
import sqlite3
import sys
import threading
import time
import zlib

import ship_config as shipcfg

SCHEMA = 1
PAGE_CACHE_MB = 64   # the CT's budget (sim-plan S1c): SQLite's page cache per connection
KEY_LRU = 8192
TEXT_LRU = 32

# WHICH RESULTS MAY BE SERVED ACROSS BINARIES (S1a item 3; principle 12: one table, one reader). A kind of result -> the witness level
# whose behaviour id must be equal: "j" = the cell's J shape, "oracle" = that and one oracle gap fight. A kind not in the table is never
# reused across binaries (it is measured on the binary that asks). To make another kind reusable, add its row (and, for a text kind, say
# how its cell is read in cell_of_text).
REUSE_KINDS = {"j": "j", "card": "j", "metrics1": "j", "gap": "oracle", "gapi": "oracle"}
NOT_A_CELL = ("epi:", "logi:")   # a J row of the loot world or the logistics world: no class cell, never reused


# PATH-FREE TEXT KEYS. A text key is "<kind>:<the command's arguments>#<ident>", and the arguments name files by their path: the round's own
# potion-worth tables and use counts (<out>/potworth-*.txt, <out>/uses.txt) and the compiled lists (~/.cache/mfo-list-balance/*.json). The
# CONTENT of each of those files is already in the key (ident: worth:, sim:, mods:, loot: and key_of's uses: are their sha256), so the path
# only tied a result to one directory: a copy of a round, another round or another machine could never read it. Every text key is stored
# with those paths replaced by <out>/<name> and <lists>/<name> (the import of an old round applies the same rewrite), one rule, one reader.
KEY_PATHS = [(re.compile(r'"/[^"]*/((?:potworth-[^"/]*|uses)\.txt)"'), r'"<out>/\1"'),
             (re.compile(r'"/[^"]*/([^"/]*\.(?:sim|combatmods|loot)\.json)"'), r'"<lists>/\1"')]


def norm_text_key(key):
    for rx, to in KEY_PATHS:
        key = rx.sub(to, key)
    return key


# TIMINGS IN A RUN'S TEXT. The simulator's stdout is a pure function of its arguments EXCEPT these measured wall-clock columns (sim.cpp
# DECISIONS table: dec.us, the mean microseconds a decision took). A comparison of two outputs (verified reuse) and a behaviour id read the
# text with them blanked; the stored text keeps them. A table: section header -> the column names that are timings.
TIMING_COLUMNS = {"DECISIONS": ("dec.us",)}


def norm_output(text):
    """The text with every TIMING_COLUMNS column blanked to '-' (only for comparing and hashing; never stored)."""
    out, cols, sec = [], None, None
    for line in text.split("\n"):
        st = line.strip()
        if st in TIMING_COLUMNS:
            sec, cols = st, None
        elif sec and cols is None and st:
            hdr = line.split()
            cols = [hdr.index(c) for c in TIMING_COLUMNS[sec] if c in hdr]
        elif sec and not st:
            sec, cols = None, None
        elif sec and cols:
            tok = line.split()
            for i in cols:
                if i < len(tok):
                    tok[i] = "-"
            line = " ".join(tok)
        out.append(line)
    return "\n".join(out)


def h(key):
    return hashlib.sha256(key.encode()).digest()


def bin_of_ident(ident):
    """The 'bin:<sha16>' of a driver ident string ('bin:x|env:y|...'), or None."""
    m = re.match(r"bin:([0-9a-f]{16})(?:\||$)", ident)
    return m.group(1) if m else None


# THE REUSE SCOPE (review-s1a F2). A behaviour id, a reuse pair's check count and a poison are per SCOPE, not per class: the class cell,
# the WORLD it is played in and the J CONFIG (CONFIGS in tune_driver), written "<cell>@<world>/<cfg>". A change that only shows on a list
# world (its spells, combat mods, potion worth) or only under the "off" / "shipped" config then gets its own witness (run with that world's
# and config's arguments) and its own first min_checked checks. Text runs play the training config (default_cfg: "g3" in legacy); card and metrics1 runs play
# the built-in world. One writer (scope_of), one reader (parse_scope).
SCOPE_VERSION = "2"   # meta 'tagver': the bincells counts of a store tagged before scopes are counted again on open


def scope_of(cell, world, cfg="g3"):
    return "%s@%s/%s" % (cell, world, cfg)


def parse_scope(scope):
    """-> (cell, world, cfg); a bare class name (a store tagged before scopes) reads as (cell, None, None)."""
    cell, at, rest = scope.rpartition("@")
    if not at:
        return scope, None, None
    world, _, cfg = rest.partition("/")
    return cell, world, cfg or "g3"


def tag_of_key(key):
    """(bin, scope, level) of a J row key (tune_driver.key_of: a JSON list [world, classes, cfg, curves, sets, ident, ...]), or None when
    the row is of no reusable kind."""
    try:
        k = json.loads(key)
    except ValueError:
        return None
    if not isinstance(k, list) or len(k) < 6 or not all(isinstance(k[i], str) for i in (0, 1, 2, 5)):
        return None
    b = bin_of_ident(k[5])
    if b is None or k[1].startswith(NOT_A_CELL):
        return None
    return b, scope_of(k[1], k[0], k[2]), REUSE_KINDS["j"]


def world_of_args(args):
    """The world a text run's arguments play: the list named by --list (<lists>/<world>.sim.json), else the built-in world."""
    if "--list" in args and args.index("--list") + 1 < len(args):
        name = os.path.basename(args[args.index("--list") + 1])
        return name[:-len(".sim.json")] if name.endswith(".sim.json") else name
    return "builtin"


def cell_of_text(kind, body):
    """(class cell, world) of a text run of `kind`: gap / gapi keys are the JSON of the command (its --classes and --list), card and
    metrics1 keys are '<cls>:...' (always the built-in world). None = not a reusable kind."""
    if kind in ("gap", "gapi"):
        try:
            args = json.loads(body)
        except ValueError:
            return None
        if not isinstance(args, list) or "--classes" not in args or args.index("--classes") + 1 >= len(args):
            return None
        return args[args.index("--classes") + 1], world_of_args(args)
    if kind in ("card", "metrics1"):
        c = body.split(":", 1)[0]
        return (c, "builtin") if c else None
    return None


def default_cfg(ident):
    """The configuration a text run (no config named) played: the training arm of the mode its key's ident says (a key from before the ship table: legacy)."""
    m = re.search(r"(?:^|\|)ship:[^:|]*:(\w+)", ident)
    return shipcfg.ROLES.get(m.group(1) if m else "legacy", shipcfg.ROLES["legacy"])[0]


def tag_of_text(key):
    """(bin, scope, level) of a text key '<kind>:<body>#<ident>', or None."""
    kind, _, rest = key.partition(":")
    if kind not in REUSE_KINDS or "#" not in rest:
        return None
    body, _, ident = rest.rpartition("#")
    b = bin_of_ident(ident)
    cw = cell_of_text(kind, body)
    return (b, scope_of(cw[0], cw[1], default_cfg(ident)), REUSE_KINDS[kind]) if b and cw else None


def swap_bin(key, cur, src):
    """The same key on another binary: 'bin:<cur>' replaced by 'bin:<src>' exactly once (the ident holds it once; None if not)."""
    tok = "bin:" + cur
    return key.replace(tok, "bin:" + src, 1) if key.count(tok) == 1 else None


def default_path(out=None):
    """$MFO_TUNE_STORE, else <parent of --out>/store/results.sqlite (for a round in _tuning/<name> that is _tuning/store/results.sqlite)."""
    if os.environ.get("MFO_TUNE_STORE"):
        return os.environ["MFO_TUNE_STORE"]
    if out:
        return os.path.join(os.path.dirname(os.path.abspath(out)), "store", "results.sqlite")
    raise SystemExit("store.py: no --store and no $MFO_TUNE_STORE")


class Store:
    def __init__(self, path):
        self.path = path
        if path != ":memory:":
            os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
        self.db = sqlite3.connect(path, check_same_thread=False, isolation_level=None, timeout=120)
        self.lock = threading.RLock()
        self.kid = collections.OrderedDict()
        self.tlru = collections.OrderedDict()
        with self.lock:
            c = self.db
            if path != ":memory:":
                c.execute("PRAGMA journal_mode=WAL")
            c.execute("PRAGMA synchronous=NORMAL")
            c.execute("PRAGMA cache_size=%d" % (-1024 * PAGE_CACHE_MB))
            c.execute("PRAGMA busy_timeout=120000")
            c.executescript("""
                CREATE TABLE IF NOT EXISTS meta(k TEXT PRIMARY KEY, v TEXT);
                CREATE TABLE IF NOT EXISTS keys(id INTEGER PRIMARY KEY, h BLOB UNIQUE NOT NULL, k BLOB NOT NULL);
                CREATE TABLE IF NOT EXISTS rows(key_id INTEGER NOT NULL, seed INTEGER NOT NULL, v TEXT NOT NULL, PRIMARY KEY(key_id, seed)) WITHOUT ROWID;
                CREATE TABLE IF NOT EXISTS texts(h BLOB PRIMARY KEY, kind TEXT, bytes INTEGER, k BLOB NOT NULL, t BLOB NOT NULL) WITHOUT ROWID;
                CREATE TABLE IF NOT EXISTS emits(out TEXT, label TEXT, state TEXT, PRIMARY KEY(out, label)) WITHOUT ROWID;
                CREATE TABLE IF NOT EXISTS bins(bin TEXT PRIMARY KEY, path TEXT, seen TEXT) WITHOUT ROWID;
                CREATE TABLE IF NOT EXISTS bincells(bin TEXT, cell TEXT, level TEXT, n INTEGER, PRIMARY KEY(bin, cell, level)) WITHOUT ROWID;
                CREATE TABLE IF NOT EXISTS behaviour(bin TEXT, cell TEXT, level TEXT, bid TEXT, at TEXT, PRIMARY KEY(bin, cell, level)) WITHOUT ROWID;
                CREATE TABLE IF NOT EXISTS reuse(cur TEXT, src TEXT, cell TEXT, level TEXT, checked INTEGER, state TEXT, why TEXT, PRIMARY KEY(cur, src, cell, level)) WITHOUT ROWID;
                CREATE TABLE IF NOT EXISTS carry(cls TEXT, bid TEXT, ctx TEXT, data TEXT, at TEXT, PRIMARY KEY(cls, bid, ctx)) WITHOUT ROWID;
            """)
            v = c.execute("SELECT v FROM meta WHERE k='schema'").fetchone()
            if v is None:
                c.execute("INSERT INTO meta VALUES('schema', ?)", (str(SCHEMA),))
            elif int(v[0]) != SCHEMA:
                raise SystemExit("store %s has schema %s, this store.py reads %d" % (path, v[0], SCHEMA))
        if self.meta("tagver") != SCOPE_VERSION:   # review-s1a F2: the source counts are per scope now (the old rows of behaviour / reuse
            if self.db.execute("SELECT 1 FROM keys LIMIT 1").fetchone() or self.db.execute("SELECT 1 FROM texts LIMIT 1").fetchone():
                self._recount()                    # / carry name bare classes: never read again, harmless)
            self.meta("tagver", SCOPE_VERSION)

    # ── keys ──
    def _kid(self, key, create):
        if key in self.kid:
            self.kid.move_to_end(key)
            return self.kid[key]
        hk = h(key)
        r = self.db.execute("SELECT id, k FROM keys WHERE h=?", (hk,)).fetchone()
        if r is None:
            if not create:
                return None
            self.db.execute("INSERT OR IGNORE INTO keys(h, k) VALUES(?, ?)", (hk, zlib.compress(key.encode(), 6)))
            r = self.db.execute("SELECT id, k FROM keys WHERE h=?", (hk,)).fetchone()
        if zlib.decompress(r[1]).decode() != key:
            raise RuntimeError("store %s: two keys share a sha256 (or the key table is damaged): %s" % (self.path, key[:200]))
        self.kid[key] = r[0]
        if len(self.kid) > KEY_LRU:
            self.kid.popitem(last=False)
        return r[0]

    # ── J rows ──
    def rows(self, key, seeds=None):
        """{seed: tuple} of a key (only `seeds` when given)."""
        with self.lock:
            i = self._kid(key, False)
            if i is None:
                return {}
            out = {s: tuple(json.loads(v)) for s, v in self.db.execute("SELECT seed, v FROM rows WHERE key_id=?", (i,))}
        return out if seeds is None else {s: out[s] for s in seeds if s in out}

    def put_rows(self, key, rows, tag=None):
        """One transaction per finished job. tag = (bin, cell, level) counts the rows for the reuse source list."""
        with self.lock:
            self.db.execute("BEGIN IMMEDIATE")
            try:
                i = self._kid(key, True)
                self.db.executemany("INSERT OR REPLACE INTO rows(key_id, seed, v) VALUES(?, ?, ?)", [(i, s, json.dumps(list(v))) for s, v in rows.items()])
                if tag:
                    self._count(tag, len(rows))
                self.db.execute("COMMIT")
            except BaseException:
                self.db.execute("ROLLBACK")
                self.kid.pop(key, None)
                raise

    def _count(self, tag, n):
        self.db.execute("INSERT INTO bincells(bin, cell, level, n) VALUES(?, ?, ?, ?) ON CONFLICT(bin, cell, level) DO UPDATE SET n = n + excluded.n", tag + (n,))

    # ── text runs ──
    def text(self, key):
        with self.lock:
            if key in self.tlru:
                self.tlru.move_to_end(key)
                return self.tlru[key]
            r = self.db.execute("SELECT k, t FROM texts WHERE h=?", (h(key),)).fetchone()
            if r is None:
                return None
            if zlib.decompress(r[0]).decode() != key:
                raise RuntimeError("store %s: two text keys share a sha256: %s" % (self.path, key[:200]))
            t = zlib.decompress(r[1]).decode()
            self._tput(key, t)
            return t

    def _tput(self, key, t):
        self.tlru[key] = t
        if len(self.tlru) > TEXT_LRU:
            self.tlru.popitem(last=False)

    def put_text(self, key, text, tag=None):
        kind = key.split(":", 1)[0] if ":" in key else ""
        with self.lock:
            self.db.execute("BEGIN IMMEDIATE")
            try:
                self.db.execute("INSERT OR REPLACE INTO texts(h, kind, bytes, k, t) VALUES(?, ?, ?, ?, ?)",
                                (h(key), kind, len(text), zlib.compress(key.encode(), 6), zlib.compress(text.encode(), 6)))
                if tag:
                    self._count(tag, 1)
                self.db.execute("COMMIT")
            except BaseException:
                self.db.execute("ROLLBACK")
                raise
            self._tput(key, text)

    def del_row(self, key, seed):
        with self.lock:
            i = self._kid(key, False)
            if i is not None:
                self.db.execute("DELETE FROM rows WHERE key_id=? AND seed=?", (i, seed))

    def del_text(self, key):
        with self.lock:
            self.db.execute("DELETE FROM texts WHERE h=?", (h(key),))
            self.tlru.pop(key, None)

    def text_keys(self):
        with self.lock:
            return [zlib.decompress(k).decode() for (k,) in self.db.execute("SELECT k FROM texts")]

    def counts(self):
        with self.lock:
            return {t: self.db.execute("SELECT COUNT(*) FROM %s" % t).fetchone()[0] for t in ("keys", "rows", "texts", "emits", "bins", "behaviour", "reuse", "carry")}

    # ── dashboard renders (tune_driver Emitter): per round directory ──
    def emit_states(self, out):
        with self.lock:
            return dict(self.db.execute("SELECT label, state FROM emits WHERE out=?", (os.path.realpath(out),)))

    def emit_mark(self, out, label, state):
        with self.lock:
            self.db.execute("INSERT OR REPLACE INTO emits(out, label, state) VALUES(?, ?, ?)", (os.path.realpath(out), label, state))

    # ── binaries, behaviour ids, the reuse ledger, the carried order ──
    def note_bin(self, b, path):
        with self.lock:
            self.db.execute("INSERT OR REPLACE INTO bins(bin, path, seen) VALUES(?, ?, ?)", (b, os.path.abspath(path), time.strftime("%Y-%m-%d %H:%M:%S")))

    def bin_path(self, b):
        with self.lock:
            r = self.db.execute("SELECT path FROM bins WHERE bin=?", (b,)).fetchone()
        return r[0] if r else None

    def sources(self, cell, level, cur):
        """Binaries other than cur that hold results of (cell, level), most results first."""
        with self.lock:
            return [b for b, in self.db.execute("SELECT bin FROM bincells WHERE cell=? AND level=? AND bin<>? AND n>0 ORDER BY n DESC, bin", (cell, level, cur))]

    def bid(self, b, cell, level):
        with self.lock:
            r = self.db.execute("SELECT bid FROM behaviour WHERE bin=? AND cell=? AND level=?", (b, cell, level)).fetchone()
        return r[0] if r else None

    def put_bid(self, b, cell, level, bid):
        with self.lock:
            self.db.execute("INSERT OR REPLACE INTO behaviour(bin, cell, level, bid, at) VALUES(?, ?, ?, ?, ?)", (b, cell, level, bid, time.strftime("%Y-%m-%d %H:%M:%S")))

    def reuse_row(self, cur, src, cell, level):
        with self.lock:
            r = self.db.execute("SELECT checked, state, why FROM reuse WHERE cur=? AND src=? AND cell=? AND level=?", (cur, src, cell, level)).fetchone()
        return {"checked": r[0], "state": r[1], "why": r[2]} if r else {"checked": 0, "state": "open", "why": ""}

    def put_reuse(self, cur, src, cell, level, checked, state, why=""):
        with self.lock:
            self.db.execute("INSERT OR REPLACE INTO reuse(cur, src, cell, level, checked, state, why) VALUES(?, ?, ?, ?, ?, ?, ?)", (cur, src, cell, level, checked, state, why))

    def carry(self, cls, bid=None):
        """The carried liveness screens of a class: [(bid, ctx, data, at)], newest first (only `bid` when given)."""
        with self.lock:
            q = "SELECT bid, ctx, data, at FROM carry WHERE cls=?" + (" AND bid=?" if bid else "") + " ORDER BY at DESC"
            return [(b, c, json.loads(d), a) for b, c, d, a in self.db.execute(q, (cls, bid) if bid else (cls,))]

    def del_carry(self, cls, bid):
        """Every carried liveness screen of a class under a behaviour id (review-s1a F3: a poisoned pair's)."""
        with self.lock:
            return self.db.execute("DELETE FROM carry WHERE cls=? AND bid=?", (cls, bid)).rowcount

    def scopes_of(self, b, cell, level):
        """The scopes of `cell` binary b has a behaviour id for."""
        with self.lock:
            return [s for s, in self.db.execute("SELECT cell FROM behaviour WHERE bin=? AND level=? AND cell LIKE ?", (b, level, cell.replace("%", "") + "@%"))
                    if parse_scope(s)[0] == cell]

    def put_carry(self, cls, bid, ctx, data):
        with self.lock:
            self.db.execute("INSERT OR REPLACE INTO carry(cls, bid, ctx, data, at) VALUES(?, ?, ?, ?, ?)", (cls, bid, ctx, json.dumps(data), time.strftime("%Y-%m-%d %H:%M:%S")))

    def meta(self, k, v=None):
        with self.lock:
            if v is None:
                r = self.db.execute("SELECT v FROM meta WHERE k=?", (k,)).fetchone()
                return r[0] if r else None
            self.db.execute("INSERT OR REPLACE INTO meta(k, v) VALUES(?, ?)", (k, v))

    # ── the import of a round's cache.jsonl (the driver before S1a) ──
    def import_jsonl(self, out, say=print, force=False):
        """Every line of <out>/cache.jsonl into the store, the later line winning as load_cache did. The keys are taken AS THEY ARE (the
        driver's keys are the store's keys). Done once per file version (meta 'imported:<realpath>' = size:mtime); never deletes the file.
        Returns the counts."""
        p = os.path.join(out, "cache.jsonl")
        if not os.path.exists(p):
            return None
        st = os.stat(p)
        stamp, mk = "%d:%d" % (st.st_size, st.st_mtime_ns), "imported:" + os.path.realpath(p)
        if not force and self.meta(mk) == stamp:
            return None
        n = {"rows": 0, "texts": 0, "emits": 0, "bad_lines": 0}
        t0 = time.time()
        batch, texts, emits = {}, {}, []
        ns = os.path.realpath(out)

        def flush():
            with self.lock:
                self.db.execute("BEGIN IMMEDIATE")
                try:
                    for key, rows in batch.items():
                        i = self._kid(key, True)
                        self.db.executemany("INSERT OR REPLACE INTO rows(key_id, seed, v) VALUES(?, ?, ?)", [(i, s, v) for s, v in rows.items()])
                    for key, t in texts.items():
                        self.db.execute("INSERT OR REPLACE INTO texts(h, kind, bytes, k, t) VALUES(?, ?, ?, ?, ?)",
                                        (h(key), key.split(":", 1)[0], len(t), zlib.compress(key.encode(), 6), zlib.compress(t.encode(), 6)))
                    self.db.executemany("INSERT OR REPLACE INTO emits(out, label, state) VALUES(?, ?, ?)", [(ns, l, s) for l, s in emits])
                    self.db.execute("COMMIT")
                except BaseException:
                    self.db.execute("ROLLBACK")
                    raise
            batch.clear(); texts.clear(); del emits[:]

        pending = size = 0
        with open(p, encoding="utf-8") as f:
            for line in f:
                try:
                    r = json.loads(line)
                except ValueError:
                    n["bad_lines"] += 1
                    continue   # a line cut off by a kill: load_cache skipped it too
                if "k" in r:
                    batch.setdefault(r["k"], {})[r["s"]] = json.dumps(r["v"])
                    n["rows"] += 1
                elif "t" in r:
                    if r["t"].startswith("emit:"):   # the old driver wrote it at SUBMIT: rendered or not is unknown
                        emits.append((r["t"][5:], "submitted"))
                        n["emits"] += 1
                    else:
                        texts[norm_text_key(r["t"])] = r["v"]
                        n["texts"] += 1
                elif "e" in r:
                    emits.append((r["e"], r["v"]))
                    n["emits"] += 1
                pending += 1
                size += len(line)
                if pending >= 20000 or size >= 64 << 20:   # bounded memory: the 1125 cache's text lines are up to megabytes each
                    flush()
                    pending = size = 0
                    say("  import %s: %d rows, %d texts so far (%.0f s)" % (p, n["rows"], n["texts"], time.time() - t0))
        flush()
        self._recount()
        for w in sorted(os.listdir(out)):   # the round's --sim-flags wrappers: the binaries its keys name
            if re.match(r"sim-[0-9a-f]{12}\.sh$", w):
                self.note_bin(sha16(os.path.join(out, w)), os.path.join(out, w))
        self.meta(mk, stamp)
        n["seconds"] = round(time.time() - t0, 1)
        return n

    def _recount(self):
        """bincells from scratch (after an import): one pass over the keys and the text keys."""
        cnt = {}
        with self.lock:
            for i, k in self.db.execute("SELECT id, k FROM keys").fetchall():
                tag = tag_of_key(zlib.decompress(k).decode())
                if tag:
                    n = self.db.execute("SELECT COUNT(*) FROM rows WHERE key_id=?", (i,)).fetchone()[0]
                    cnt[tag] = cnt.get(tag, 0) + n
            for (k,) in self.db.execute("SELECT k FROM texts").fetchall():
                tag = tag_of_text(zlib.decompress(k).decode())
                if tag:
                    cnt[tag] = cnt.get(tag, 0) + 1
            self.db.execute("BEGIN IMMEDIATE")
            self.db.execute("DELETE FROM bincells")
            self.db.executemany("INSERT INTO bincells(bin, cell, level, n) VALUES(?, ?, ?, ?)", [t + (n,) for t, n in cnt.items()])
            self.db.execute("COMMIT")

    def verify_jsonl(self, out):
        """Every row and text of <out>/cache.jsonl as load_cache would hold it (the later line wins) is in the store, equal. -> (checked, [mismatches])."""
        last_rows, last_texts = {}, {}
        for line in open(os.path.join(out, "cache.jsonl"), encoding="utf-8"):
            try:
                r = json.loads(line)
            except ValueError:
                continue
            if "k" in r:
                last_rows[(r["k"], r["s"])] = tuple(r["v"])
            elif "t" in r and not r["t"].startswith("emit:"):
                last_texts[norm_text_key(r["t"])] = r["v"]
        bad, by_key = [], {}
        for (k, s), v in last_rows.items():
            by_key.setdefault(k, {})[s] = v
        for k, want in by_key.items():
            got = self.rows(k)
            for s, v in want.items():
                if got.get(s) != v:
                    bad.append(("row", k[:120], s))
        for k, v in last_texts.items():
            if self.text(k) != v:
                bad.append(("text", k[:120], None))
        return len(last_rows) + len(last_texts), bad


def sha16(path):
    hh = hashlib.sha256()
    with open(path, "rb") as f:
        for blk in iter(lambda: f.read(1 << 20), b""):
            hh.update(blk)
    return hh.hexdigest()[:16]


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=("import", "stats", "verify"))
    ap.add_argument("out", nargs="?")
    ap.add_argument("--store")
    ap.add_argument("--force", action="store_true", help="import again even if this file version was imported")
    a = ap.parse_args(argv)
    s = Store(a.store or default_path(a.out))
    if a.cmd == "import":
        if not a.out:
            raise SystemExit("store.py import <out dir>")
        n = s.import_jsonl(a.out, force=a.force)
        print("already imported (same size and mtime)" if n is None else "imported %s into %s: %s" % (a.out, s.path, json.dumps(n)))
    elif a.cmd == "verify":
        checked, bad = s.verify_jsonl(a.out)
        print("verify %s: %d results checked, %d differ%s" % (a.out, checked, len(bad), "".join("\n  %s %s seed %s" % b for b in bad[:20])))
        return 1 if bad else 0
    print("store %s: %s, %.1f MB" % (s.path, json.dumps(s.counts()), os.path.getsize(s.path) / 1e6 if os.path.exists(s.path) else 0.0))
    return 0


if __name__ == "__main__":
    sys.exit(main())
