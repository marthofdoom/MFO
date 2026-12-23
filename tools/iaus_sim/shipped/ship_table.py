#!/usr/bin/env python3
"""tools/iaus_sim/shipped/ship_table.py -- the simulator plays the game AS IT SHIPS: the generator and the check of tools/iaus_sim/ShippedGame.h.
HOST-ONLY, standard library only, no engine and no build. Plan: Docs/research/2026-12/sim-matches-game-plan.md section 2.

  ship_table.py --write                       write ShippedGame.h from the game's files and ship_rows.py (then rebuild the simulator)
  ship_table.py --check [--bin <simulator>]   exit 1 and one line per failure, each with the key's name and both values; --bin adds the binary's checks
  ship_table.py --print                       every fight switch with its game and target value, and the unmodelled list
  --root <tree>                               another tree than the one this file is in (the tests' temporary copies)

THE GAME'S VALUE of a key: ResetToDefaults' literal (native/Config.cpp), then the shipped INI layers in the order the game reads them, last wins
(native/Config.h's head): out/SKSE/Plugins/MFO.ini, out/MCM/Settings/MFO.ini, out/MCM/Config/*/settings.ini. Clamped as the key chain clamps it.

THE CHECKS (plan 2.2; the numbers are in the messages):
  1 a key of Config.cpp's chain (or of a shipped INI) has no row     5 a fight row's switch is not the binary's, or the binary has one with no row
  2 a row names a key the game no longer has                         6 the binary's values under --ship game are not the table's, or its hash is another
  3 the layers disagree on a fight key (the compiled default is a    7 a `requires` pair is broken
    layer too, and so is Config.cpp's kMcmDefaults: a value moved    8 an unmodelled row has no note or no date, or the game left the value the lab plays (lab=)
    in one place only)
  4 ShippedGame.h is not what the generator writes now               9 the simulator has no switch position for the game's values (JOINT)
                                                                    10 a constant of native/ the simulator copies has moved (CONSTS)
A chain line this parser cannot read is a failure with its line number, never a skip. A key Apply names and does not read as a key, and a second
write of a fight or lab= variable in Config.cpp, are failures too: the value read here would not be the one the game plays.
"""
import argparse
import glob
import hashlib
import importlib.util
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
HEADER = os.path.join("tools", "iaus_sim", "ShippedGame.h")
ROWS_PY = os.path.join("tools", "iaus_sim", "shipped", "ship_rows.py")
CONFIG = os.path.join("native", "Config.cpp")
CONFIG_H = os.path.join("native", "Config.h")
SPECIAL = {"fHmsSkewMax", "iTravelGait", "iErrandGait", "sEngageOnSightSkip", "sDevClassEquip"}   # chain keys with a body of their own (no setX call): never a fight row
INI_ONLY_GUARD = {"bLegacyCastHybrid", "bForceCastOnMiss"}                                       # named a second time by the seed-INI-only guard above the chain
UNPLAYABLE = "unplayable"


class ShipError(Exception):
    """The game's files or the table cannot be read at all."""


def _read(root, rel):
    try:
        return open(os.path.join(root, rel), encoding="utf-8-sig").read()
    except OSError as e:
        raise ShipError("cannot read %s: %s" % (rel, e.strerror or e))


def _uncomment(text):
    """// comments blanked (never inside a string literal), line numbers kept."""
    return re.sub(r'"(?:\\.|[^"\\\n])*"|//[^\n]*', lambda m: m.group(0) if m.group(0)[0] == '"' else "", text)


def _span(text, start, end, what):
    a = text.find(start)
    b = text.find(end, a + 1)
    if a < 0 or b < 0:
        raise ShipError("%s: %s not found (from `%s` to `%s`): the parser must be updated" % (CONFIG, what, start, end))
    return a, b


def _num(s):
    m = re.fullmatch(r"([-+]?(?:0[xX][0-9a-fA-F]+|\d+\.?\d*(?:[eE][-+]?\d+)?|\.\d+))[fFuU]?", s.strip())
    if not m:
        return None
    return float(int(m.group(1), 16)) if "x" in m.group(1).lower() else float(m.group(1))


def _canon(kind, raw, lo=None, hi=None):
    """A value as the game's parser stores it ("on" / "off", or %g after the clamp); None when the game could not parse it."""
    raw = raw.strip()
    if kind == "B":
        if raw in ("true", "false"):
            return "on" if raw == "true" else "off"
        return None if not re.fullmatch(r"[-+]?\d+", raw) else ("on" if int(raw) != 0 else "off")
    if kind in ("F", "I"):
        v = _num(raw)
        if v is None or (kind == "I" and not re.fullmatch(r"[-+]?\d+", raw)):
            return None
        return "%g" % (min(max(v, lo), hi) if lo is not None else v)
    return raw


def parse_chain(root):
    """(key -> (kind B|F|I|U|S, variable, lo, hi, line), [failures]) of Config.cpp's Apply. EVERY `a_key ==` is accounted for."""
    src = _uncomment(_read(root, CONFIG))
    a, b = _span(src, "void Apply(", "void ReadFile(", "the key chain (Apply)")
    out, bad = {}, []
    line = lambda p: src.count("\n", 0, p) + 1
    text = lambda p: src[src.rfind("\n", 0, p) + 1:src.find("\n", p)].strip()
    for m in re.finditer(r"\ba_key\s*(==|!=|\.|\[)|==\s*a_key\b", src[a:b]):
        p = a + m.start()
        q = re.match(r'a_key == "(\w+)"', src[p:b])
        if not q:
            bad.append("check 1: %s:%d: a key comparison this parser cannot read: %s" % (CONFIG, line(p), text(p)))
            continue
        key, rest = q.group(1), src[p + q.end():b]
        if key in INI_ONLY_GUARD and re.match(r"\s*(\|\||\)\s*&&)", rest):
            continue
        s = re.match(r"\s*\)\s*(?:\{\s*)?set([BFIU])\(\s*g_(\w+)\s*(?:,\s*([^,()]+?)\s*,\s*([^,()]+?)\s*)?\)\s*;", rest)
        if s:
            kind, var, lo, hi = s.groups()
            lo, hi = (None if x is None else _num(x) for x in (lo, hi))
            if (kind in "FI") != (lo is not None and hi is not None):
                bad.append("check 1: %s:%d: %s: limits this parser cannot read: %s" % (CONFIG, line(p), key, text(p)))
                continue
            row = (kind, var, lo, hi, line(p))
        elif key in SPECIAL:
            row = ("S", None, None, None, line(p))
        else:
            bad.append("check 1: %s:%d: %s: a chain line this parser cannot read: %s" % (CONFIG, line(p), key, text(p)))
            continue
        if key in out:
            bad.append("check 1: %s:%d: %s is set twice (first at line %d)" % (CONFIG, line(p), key, out[key][4]))
        out[key] = row
    for k in sorted(set(re.findall(r'"([bfixs][A-Z]\w+)"', src[a:b])) - set(out)):   # a key read through a helper is no `a_key ==` line
        bad.append("check 1: %s is named in Apply and not read as a key" % k)
    if len(out) < 100:
        raise ShipError("%s: only %d keys read from the chain: the parser must be updated" % (CONFIG, len(out)))
    return out, bad


def parse_defaults(root):
    """variable -> the literal ResetToDefaults gives it (a k... constant of Config.h followed once); Config.h's initialiser when the reset does not name it."""
    src, hdr = _uncomment(_read(root, CONFIG)), _uncomment(_read(root, CONFIG_H))
    a, b = _span(src, "void ResetToDefaults()", "\n        }\n", "ResetToDefaults")
    out = {v: x.strip() for v, x in re.findall(r"\bg_(\w+)\s*\{\s*([^{};]*?)\s*\}\s*;", hdr)}
    out.update({v: x.strip() for v, x in re.findall(r"\bg_(\w+)\s*=\s*([^;]+);", src[a:b])})
    for v, x in out.items():
        if re.fullmatch(r"k\w+", x):
            hits = re.findall(r"\bconstexpr\s+[\w:]+\s+%s\s*=\s*([^;]+);" % x, hdr)
            out[v] = hits[0].strip() if len(hits) == 1 else x   # two definitions (an #ifdef) stay the name: unreadable, said where a row needs it
    return out


def parse_mcm_defaults(root):
    """key -> raw value of Config.cpp's kMcmDefaults: what EnsureMcmDefaults appends to a save's existing MCM store (compared, never the last layer)."""
    m = re.search(r"\bkMcmDefaults\[\]\s*=\s*\{(.*?)\}\s*;", _uncomment(_read(root, CONFIG)), re.S)
    out = dict(re.findall(r'\{\s*"(\w+)"\s*,\s*"([^"]*)"\s*\}', m.group(1) if m else ""))
    if not out:
        raise ShipError("%s: kMcmDefaults not found: the parser must be updated" % CONFIG)
    return out


def ini_layers(root):
    """[(relative path, {key: raw value})] in the game's reading order; read as Config.cpp ReadFile reads them."""
    out = []
    found = {os.path.relpath(p, root) for p in glob.glob(os.path.join(glob.escape(root), "out", "MCM", "Config", "*", "settings.ini"))}
    found.add(os.path.join("out", "MCM", "Config", "MFO", "settings.ini"))   # the mod's own, by name: missing is a failure, the add-ons' files never stand for it
    for rel in [os.path.join("out", "SKSE", "Plugins", "MFO.ini"), os.path.join("out", "MCM", "Settings", "MFO.ini")] + sorted(found):
        kv = {}
        for l in _read(root, rel).split("\n"):
            l = l.strip()
            if l and l[0] not in ";#[" and "=" in l:
                k, v = l.split("=", 1)
                kv[k.strip()] = re.split(r"[;#]", v, maxsplit=1)[0].strip()
        out.append((rel, kv))
    return out


def load_rows(root):
    p = os.path.join(root, ROWS_PY)
    if not os.path.exists(p):
        raise ShipError("cannot read %s" % ROWS_PY)
    m = importlib.util.module_from_spec(importlib.util.spec_from_loader("ship_rows_of_tree", loader=None))
    exec(compile(open(p, encoding="utf-8").read(), p, "exec"), m.__dict__)   # no __pycache__ is written into the tree
    return m


class Table:
    """The game's fight switches of one tree. values: key -> the game's value. game / target: sim switch -> the value the simulator takes
    (UNPLAYABLE when JOINT has no entry for the keys' values). fails: checks 1 to 3 and 7 to 9 (the tree alone)."""

    def __init__(self, root=ROOT):
        self.root, self.fails = root, []
        self.rows_py = r = load_rows(root)
        chain, bad = parse_chain(root)
        self.fails += bad
        defaults, layers = parse_defaults(root), ini_layers(root)
        mcm, code = parse_mcm_defaults(root), _uncomment(_read(root, CONFIG))
        rows = {}
        for x in r.ROWS:
            if x.key in rows:
                self.fails.append("check 1: %s has two rows in ship_rows.py" % x.key)
            rows[x.key] = x
        for k in sorted(set(rows) & set(r.OTHER)):
            self.fails.append("check 1: %s has a row and is in OTHER too" % k)
        for k, row in chain.items():
            if k not in rows and k not in r.OTHER:
                self.fails.append("check 1: %s (%s:%d) has no row in ship_rows.py: is it a fight switch? (to add one: ship_rows.py's head)" % (k, CONFIG, row[4]))
        for k in list(rows) + list(r.OTHER):
            if k not in chain:
                self.fails.append("check 2: ship_rows.py names %s, which %s does not read any more" % (k, CONFIG))
        for rel, kv in layers:
            for k in kv:
                if k not in chain and k not in r.OTHER_READERS:
                    self.fails.append("check 1: %s of %s is read by no reader the table knows (ship_rows.py OTHER_READERS)" % (k, rel))
        # the values
        self.values = {}
        for k, row in chain.items():
            kind, var, lo, hi, _ = row
            seen = [] if var is None else [(CONFIG + " ResetToDefaults", _canon(kind, defaults.get(var, "?"), lo, hi), defaults.get(var, "nothing"))]
            seen += [(rel, _canon(kind, kv[k], lo, hi), kv[k]) for rel, kv in layers if k in kv]
            x = rows.get(k)
            if x is not None and (x.kind == "fight" or x.lab is not None):
                kept = [(CONFIG + " kMcmDefaults", _canon(kind, mcm[k], lo, hi), mcm[k])] if k in mcm else []
                if var is not None:
                    n = len(re.findall(r"\bg_%s\b\s*(?:=(?!=)|\.store)" % var, code))
                    if n != 1:
                        self.fails.append("check 3: %s: %s writes g_%s in %d places, not only in ResetToDefaults: the value read here may not be the game's" % (k, CONFIG, var, n))
                for where, v, raw in seen + kept:
                    if v is None or kind == "S":
                        self.fails.append("check 3: %s: %s gives `%s`, which cannot be read as the game's value" % (k, where, raw))
                if x.kind == "fight" and len({v for _, v, _ in seen + kept}) > 1:
                    self.fails.append("check 3: the layers disagree on %s: %s" % (k, ", ".join("%s = %s" % (w, v) for w, v, _ in seen + kept)))
                if x.kind == "unmodelled" and kept and kept[0][1] != x.lab:
                    self.fails.append("check 8: %s: %s gives %s and the simulator plays %s (%s)" % (k, kept[0][0], kept[0][1], x.lab, x.note))
            good = [v for _, v, _ in seen if v is not None]
            self.values[k] = good[-1] if good else None
        self.unmodelled = [x for x in r.ROWS if x.kind == "unmodelled"]
        for x in r.ROWS:
            if x.kind not in ("fight", "unmodelled"):
                self.fails.append("check 1: %s has the unknown kind %r" % (x.key, x.kind))
            if x.kind == "unmodelled" and not (x.note and re.fullmatch(r"\d{4}-\d\d-\d\d", x.since or "")):
                self.fails.append("check 8: the unmodelled row %s needs a note and a date (note=, since=\"YYYY-MM-DD\")" % x.key)
            if x.kind == "unmodelled" and x.lab is not None and x.key in chain and self.values.get(x.key) != x.lab:
                self.fails.append("check 8: %s: the game ships %s and the simulator plays %s (%s)" % (x.key, self.values.get(x.key), x.lab, x.note))
            if x.kind == "fight" and not x.sim:
                self.fails.append("check 5: the fight row %s names no switch of the simulator (sim=)" % x.key)
        self.fight = [x for x in r.ROWS if x.kind == "fight" and x.sim and x.key in chain]
        goal = dict(self.values, **{x.key: x.target for x in self.fight if x.target is not None})
        for x in r.ROWS:
            for need in x.requires:
                for name, vals in (("the game ships", self.values), ("the target has", goal)):
                    if vals.get(x.key) == "on" and vals.get(need) != "on":
                        self.fails.append("check 7: %s needs %s: %s %s = on, %s = %s" % (x.key, need, name, x.key, need, vals.get(need)))
        self.keys = {}
        for x in self.fight:
            self.keys.setdefault(x.sim, []).append(x.key)
        for s in list(r.JOINT) + list(r.MAP):
            if s not in self.keys:
                self.fails.append("check 5: ship_rows.py JOINT / MAP names the switch %s, which no fight row has" % s)
        self.game, self.target = {}, {}
        for s, ks in self.keys.items():
            if len(ks) > 1 and s not in r.JOINT:
                self.fails.append("check 5: %s share the switch %s without a JOINT entry" % (", ".join(ks), s))
                continue
            for out, vals in ((self.game, self.values), (self.target, goal)):
                v = tuple(vals[k] for k in ks)
                out[s] = r.JOINT[s].get(v, UNPLAYABLE) if s in r.JOINT else r.MAP.get(s, {}).get(v[0], v[0])
            if self.game[s] == UNPLAYABLE:
                self.fails.append("check 9: the simulator's switch %s has no position for the game's %s" % (s, self.of(s)))
        for s, (word, _, why) in r.MODEL.items():
            if s in self.keys:
                self.fails.append("check 5: ship_rows.py MODEL names the switch %s, which a fight row has" % s)
            self.game[s] = self.target[s] = word
        for rel, pat, lab, where in r.CONSTS:
            m = re.findall(pat, _uncomment(_read(root, rel)))
            if len(m) != 1:
                self.fails.append("check 10: %s: %d places read `%s`: the constant the simulator copied (%g, %s) cannot be checked" % (rel, len(m), pat, lab, where))
            elif abs(float(m[0]) - lab) > 1e-9:
                self.fails.append("check 10: %s has %s where the simulator copied %g (`%s`): change %s, then ship_rows.py CONSTS" % (rel, m[0], lab, pat, where))
        self.goal = goal
        self.hash = hashlib.sha256("\n".join(sorted("%s=%s|%s|%s" % (x.key, self.values[x.key], x.sim, x.target or "") for x in self.fight) + ["|%s|%s|%g" % (s, m[0], m[1]) for s, m in sorted(r.MODEL.items())]).encode()).hexdigest()[:16]

    def of(self, sim, goal=False):
        if sim in self.rows_py.MODEL:
            return "no INI key (%s)" % self.game[sim]
        return " ".join("%s=%s" % (k, (self.goal if goal else self.values)[k]) for k in self.keys.get(sim, []))

    def header(self):
        model = {s: "%g" % m[1] for s, m in self.rows_py.MODEL.items()}   # by switch: two switches may use one word for two numbers
        num = lambda s, v: model[s] if s in model else "kUnplayable" if v == UNPLAYABLE else {"on": "1", "off": "0"}.get(v, v)
        L = ["#pragma once",
             "// GENERATED by tools/iaus_sim/shipped/ship_table.py --write. NEVER edit: a value comes from native/Config.cpp and out/**.ini, a row from",
             "// tools/iaus_sim/shipped/ship_rows.py. The reader is Ship.h (Ship::Apply). `ship_table.py --check` fails while this file is not the generator's.",
             "namespace Sim::Shipped {",
             "    inline constexpr char   kShipHash[] = \"%s\";   // of every fight row: key, the game's value, switch, target" % self.hash,
             "    inline constexpr double kUnplayable = -1e30;                // the simulator has no position for the keys' values",
             "    struct Row { const char* sim; double game, target; const char* gameKeys; const char* targetKeys; };",
             "    inline constexpr Row kRows[] = {"]
        for s in sorted(self.game):
            L.append("        { \"%s\", %s, %s, \"%s\", \"%s\" }," % (s, num(s, self.game[s]), num(s, self.target[s]), self.of(s), self.of(s, True)))
        return "\n".join(L + ["    };", "}", ""])

    def header_fails(self):
        p = os.path.join(self.root, HEADER)
        have = open(p, encoding="utf-8").read() if os.path.exists(p) else ""
        want = self.header()
        if have == want:
            return []
        rows = lambda t: dict(re.findall(r'^        \{ "(\w+)", (.*) \},$', t, re.M))
        a, b = rows(have), rows(want)
        moved = ["%s: the header has {%s}, the game's files give {%s}" % (s, a.get(s, "no row"), b.get(s, "no row")) for s in sorted(set(a) | set(b)) if a.get(s) != b.get(s)]
        return ["check 4: %s is stale (run ship_table.py --write and rebuild the simulator): %s" % (HEADER, x) for x in moved or ["the text differs"]]

    def bin_fails(self, binary):
        """Checks 5 and 6 on a built simulator."""
        try:
            got = ask(binary)
        except ShipError as e:
            return ["check 6: %s" % e]
        out = []
        for s in sorted(set(self.game) - set(got["values"])):
            out.append("check 5: the switch %s (%s) is not one of the simulator's (Ship.h kSwitches)" % (s, self.of(s)))
        for s in sorted(set(got["values"]) - set(self.game)):
            out.append("check 5: the simulator has a switch %s with no fight row in ship_rows.py" % s)
        for s in sorted(set(self.game) & set(got["values"])):
            if got["values"][s] != self.game[s]:
                out.append("check 6: %s: the simulator plays %s under --ship game, the game ships %s (%s)" % (s, got["values"][s], self.game[s], self.of(s)))
        if got["hash"] != self.hash:
            out.append("check 6: the simulator was built from another state of the game's switches (its hash %s, this tree's %s): rebuild it" % (got["hash"], self.hash))
        return out


def ask(binary, args=("--ship", "game")):
    """{mode, hash, values {switch: value}} as `<binary> <args> --print-shipped` prints them. A binary that cannot answer is an error, never an empty answer."""
    try:
        r = subprocess.run([binary] + list(args) + ["--print-shipped"], capture_output=True, text=True, timeout=120)
    except (OSError, subprocess.TimeoutExpired) as e:
        raise ShipError("%s does not run: %s" % (binary, e))
    m = re.match(r"SHIP mode=(\w+) hash=([0-9a-f]{16})", r.stdout)
    if r.returncode != 0 or not m:
        raise ShipError("%s does not answer --print-shipped (exit %d; a simulator built before the ship table?): %s" % (binary, r.returncode, (r.stderr or r.stdout).strip()[-300:]))
    return {"mode": m.group(1), "hash": m.group(2), "values": dict(re.findall(r"^(\w+)=(\S+)$", r.stdout, re.M))}


def check(root=ROOT, binary=None):
    """Every failure of the tree (and of the binary), as text lines. [] = the simulator can play the game as it ships."""
    try:
        t = Table(root)
        return t.fails + t.header_fails() + (t.bin_fails(binary) if binary else [])
    except ShipError as e:
        return ["check 1: %s" % e]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", default=ROOT)
    ap.add_argument("--bin")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--print", dest="show", action="store_true")
    a = ap.parse_args()
    if not (a.check or a.write or a.show):
        ap.error("one of --check, --write, --print")
    if a.write or a.show:
        try:
            t = Table(a.root)
        except ShipError as e:
            sys.exit("ship_table: %s" % e)
        if a.write:
            if t.fails:
                sys.exit("ship_table: NOT written, the table does not fit the game:\n  " + "\n  ".join(t.fails))
            open(os.path.join(a.root, HEADER), "w", encoding="utf-8").write(t.header())
            print("wrote %s (%s)" % (HEADER, t.hash))
        if a.show:
            print("hash %s" % t.hash)
            for s in sorted(t.game):
                print("fight       %-14s game %-6s target %-11s %s" % (s, t.game[s], t.target[s], t.of(s)))
            for x in t.unmodelled:
                print("unmodelled  %-26s game %-6s since %s  %s" % (x.key, t.values.get(x.key), x.since, x.note))
    if a.check:
        f = check(a.root, a.bin)
        for x in f:
            print("SHIP CHECK FAILED: %s" % x)
        if f:
            return 1
        print("SHIP CHECK pass (%s%s)" % (Table(a.root).hash, ", and the binary's" if a.bin else ", the tree only"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
