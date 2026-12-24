#!/usr/bin/env python3
"""MCM consistency gate -- run beside audit_esp.py; a FAIL stops the release.

Bug #55 ("a new toggle draws as an empty/unresponsive checkbox on an existing
save") was, at root, a MISSING DEFAULTS FILE: MCM Helper REGISTERS every
ModSetting from MCM/Config/<mod>/settings.ini at plugin-load, and MFO shipped
only the mutable user store MCM/Settings/MFO.ini (which MO2 shadows with a stale
overwrite). The fix ships the defaults file; THIS gate makes sure it -- and every
other checked place a toggle is wired -- can never drift out of sync again.

OPEN (2026-12-24): native/plugin.cpp (kInputLoaded) says MCM Helper registers from
the USER store at its own kDataLoaded, not from settings.ini at plugin load as said
above. Not settled; MFO does both fixes. To settle it, on a first load see which
binds: a key only in settings.ini, or only in the user store.

A MCM ModSetting is wired in SEVEN places. This gate checks the first five:
  C  out/MCM/Config/MFO/config.json   -- the control (id="key:Section", sourceType)
  D  out/MCM/Config/MFO/settings.ini  -- DEFAULTS (what MCM Helper registers from)
  U  out/MCM/Settings/MFO.ini         -- seed USER store (fresh-install values)
  H  native/Config.cpp kMcmDefaults[] -- the self-heal table
  P  native/Config.cpp ReadFile switch-- a_key=="key" + the setB/setI/setF setter
  R  native/Config.cpp ResetToDefaults-- the reset line (NOT checked here)
  A  native/Config.h                  -- the g_ atomic (the compiler checks it)

Exit non-zero with one line per violation. No args: audits the repo's out/ tree.
"""
import json, re, sys, struct  # noqa: F401
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CONFIG_JSON  = ROOT / "out/MCM/Config/MFO/config.json"
DEFAULTS_INI = ROOT / "out/MCM/Config/MFO/settings.ini"
USER_INI     = ROOT / "out/MCM/Settings/MFO.ini"
CONFIG_CPP   = ROOT / "native/Config.cpp"

# Keys that legitimately live in an ini store but are NOT MCM controls (seed- or
# dev-only). Orphan check exempts these. Add here when you intentionally add one.
# bHealAnimMigrated (animheal phase 2, 2026-09-30): the one-shot marker of the
# bHealAnimPackage 0 -> 1 store migration in Config.cpp EnsureMcmDefaults. Shipped
# = 1 in both stores so a fresh store is never migrated; nothing reads it.
# bHotkeyUnbindMigrated (2026-09-30): the one-shot marker of the iBoardKey / iHudKey
# 0 -> -1 store migration in the same function. Shipped = 1 in both stores; nothing reads it.
STORE_ALLOWLIST = {"bHealAnimMigrated", "bHotkeyUnbindMigrated"}

errors = []
def fail(msg): errors.append(msg)


def parse_ini(path):
    """{section: {key: raw_value_str}} -- tolerant of MCM Helper's UTF-8 BOM."""
    out, section = {}, None
    text = path.read_text(encoding="utf-8-sig")  # utf-8-sig strips the BOM
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith(";"):
            continue
        m = re.match(r"\[(.+)\]$", line)
        if m:
            section = m.group(1); out.setdefault(section, {}); continue
        if "=" in line and section is not None:
            k, v = line.split("=", 1)
            out[section][k.strip()] = v.strip()
    return out


def walk_controls(node, acc):
    """Every config.json item that is a ModSetting-bound control."""
    if isinstance(node, dict):
        vo = node.get("valueOptions")
        if node.get("id") and isinstance(vo, dict) and str(vo.get("sourceType", "")).startswith("ModSetting"):
            acc.append(node)
        for v in node.values():
            walk_controls(v, acc)
    elif isinstance(node, list):
        for v in node:
            walk_controls(v, acc)


def prefix_of(key):
    return key[0] if key and key[0] in "bifs" else "?"


# sourceType <-> Hungarian prefix <-> Config.cpp setter
SRC_BY_PREFIX = {"b": "ModSettingBool", "i": "ModSettingInt",
                 "f": "ModSettingFloat", "s": "ModSettingString"}
SETTER_BY_PREFIX = {"b": "setB", "i": "setI", "f": "setF", "s": "setS"}


def val_eq(prefix, a, b):
    """Type-aware equality between two raw strings (or a JSON scalar + string)."""
    try:
        if prefix == "b":
            return (int(float(str(a))) != 0) == (int(float(str(b))) != 0)
        if prefix == "i":
            return int(float(str(a))) == int(float(str(b)))
        if prefix == "f":
            return abs(float(a) - float(b)) < 1e-6
        return str(a) == str(b)
    except (ValueError, TypeError):
        return False


def walk_all_controls(node, acc):
    """Every config.json item with a valueOptions block (any sourceType).
    Unlike ModSetting controls, GlobalValue controls carry no 'id' (they bind
    via sourceForm), so keying on 'id' would miss them."""
    if isinstance(node, dict):
        if isinstance(node.get("valueOptions"), dict):
            acc.append(node)
        for v in node.values():
            walk_all_controls(v, acc)
    elif isinstance(node, list):
        for v in node:
            walk_all_controls(v, acc)


def audit_addon_config(path):
    """Standalone gate for an ADDON's self-contained config (its own ESL +
    config + its OWN settings.ini, read live by the DLL — NO Config.cpp wiring).
    The economy sliders are ModSetting-bound (perk-bug fix 2026-08-17: a
    GlobalValue is save-persisted and corrupts the economy). Checks: MCM Helper
    schema well-formed (modName/displayName/minMcmVersion); every ModSetting
    slider has an 'id' of the form 'key:Section' with a valid Hungarian prefix +
    sane min/max/step + in-range default; and EACH id-key exists in the addon's
    OWN settings.ini (config.json <-> settings.ini agreement — the pair the DLL
    relies on)."""
    errs = []
    p = Path(path)
    if not p.exists():
        print(f"FAIL: missing {path}", file=sys.stderr)
        return 1
    try:
        cfg = json.loads(p.read_text(encoding="utf-8-sig"))
    except json.JSONDecodeError as e:
        print(f"FAIL: {path} is not valid JSON ({e})", file=sys.stderr)
        return 1

    for k in ("modName", "displayName"):
        if not cfg.get(k):
            errs.append(f"top-level '{k}' missing or empty")
    mmv = cfg.get("minMcmVersion")
    if not isinstance(mmv, int) or mmv <= 0:
        errs.append(f"minMcmVersion must be a positive int (got {mmv!r}) -- "
                    "MCM Helper silently drops a config without it")

    ini = parse_ini(p.parent / "settings.ini")   # the addon's OWN store

    controls = []
    walk_all_controls(cfg, controls)
    ms = [c for c in controls
          if str(c.get("valueOptions", {}).get("sourceType", "")).startswith("ModSetting")]
    if not ms:
        errs.append("no ModSetting controls found -- is this the right config?")

    for c in ms:
        cid = c.get("id")
        vo = c["valueOptions"]
        st = vo.get("sourceType", "")
        if not (isinstance(cid, str) and ":" in cid):
            errs.append(f"{cid!r} | ModSetting id must be 'key:Section'")
            continue
        key, _, section = cid.partition(":")
        pfx = prefix_of(key)
        if SRC_BY_PREFIX.get(pfx) != st:
            errs.append(f"{cid} | prefix '{pfx}' does not match sourceType {st!r}")
        if key not in ini.get(section, {}):
            errs.append(f"{cid} | key '{key}' missing from settings.ini "
                        f"[{section}] -- MFO.dll reads the INI, not the GLOB")
        if c.get("type") == "slider":
            mn, mx, step, dv = vo.get("min"), vo.get("max"), vo.get("step"), vo.get("defaultValue")
            nums = {"min": mn, "max": mx, "step": step, "defaultValue": dv}
            for name, val in nums.items():
                if not isinstance(val, (int, float)):
                    errs.append(f"{cid} | slider '{name}' must be numeric (got {val!r})")
            if all(isinstance(v, (int, float)) for v in nums.values()):
                if mn >= mx:
                    errs.append(f"{cid} | slider min {mn} >= max {mx}")
                if step <= 0:
                    errs.append(f"{cid} | slider step {step} must be > 0")
                if not (mn <= dv <= mx):
                    errs.append(f"{cid} | slider defaultValue {dv} out of range [{mn},{mx}]")

    print(f"MFO MCM audit (addon ModSetting) -- {path}")
    print(f"  modName {cfg.get('modName')!r}, {len(ms)} ModSetting control(s), minMcmVersion {mmv}")
    if errs:
        print(f"\nFAIL ({len(errs)}):", file=sys.stderr)
        for e in sorted(errs):
            print("  " + e, file=sys.stderr)
        return 1
    print("\nPASS")
    return 0


def main():
    # A config.json path argument runs the addon-config gate (its own settings.ini,
    # no Config.cpp); no argument runs the MFO 5-way ModSetting audit (default gate).
    if len(sys.argv) > 1:
        return audit_addon_config(sys.argv[1])
    for p in (CONFIG_JSON, DEFAULTS_INI, USER_INI, CONFIG_CPP):
        if not p.exists():
            print(f"FAIL: missing {p.relative_to(ROOT)}", file=sys.stderr)
            return 1

    cfg = json.loads(CONFIG_JSON.read_text(encoding="utf-8-sig"))
    controls = []
    walk_controls(cfg, controls)

    D = parse_ini(DEFAULTS_INI)
    U = parse_ini(USER_INI)
    cpp = CONFIG_CPP.read_text(encoding="utf-8")

    # H: kMcmDefaults[] pairs { "key", "val" }
    hm = re.search(r"kMcmDefaults\[\]\s*=\s*\{(.+?)\};", cpp, re.S)
    H = dict(re.findall(r'\{\s*"([^"]+)"\s*,\s*"([^"]*)"\s*\}', hm.group(1))) if hm else {}
    if not hm:
        fail("kMcmDefaults[] table not found in native/Config.cpp")

    # P: parse switch keys + their setter (the line usually reads
    #    else if (a_key == "key")  setX(g_...);)
    P = {}
    for km, setter in re.findall(r'a_key\s*==\s*"([^"]+)"\s*\)\s*(setB|setI|setF|setS)?', cpp):
        P[km] = setter or P.get(km)

    d_flat = {k for sec in D.values() for k in sec}
    u_flat = {k for sec in U.values() for k in sec}
    seen_keys = set()

    for c in controls:
        cid = c["id"]
        if cid.count(":") != 1:
            fail(f"{cid} | id must be exactly 'key:Section'"); continue
        key, section = cid.split(":")
        seen_keys.add(key)
        pfx = prefix_of(key)
        vo = c["valueOptions"]
        src = vo.get("sourceType", "")
        dv = vo.get("defaultValue")

        # (1) THE #55 INVARIANT: control must exist in the DEFAULTS file, same section.
        if section not in D or key not in D[section]:
            fail(f"{key} | NOT in defaults file [{section}] (settings.ini) -> will not REGISTER (#55)")
        # (2) seed user store, same section
        if section not in U or key not in U[section]:
            fail(f"{key} | NOT in seed user store [{section}] (Settings/MFO.ini)")
        # (3) heal table
        if key not in H:
            fail(f"{key} | NOT in kMcmDefaults[] heal table (Config.cpp)")
        # (4) parse switch
        if key not in P:
            fail(f"{key} | no a_key==\"{key}\" branch in Config.cpp ReadFile -> control is never read")
        # (6) sourceType <-> prefix, and setter <-> prefix
        if pfx in SRC_BY_PREFIX and src != SRC_BY_PREFIX[pfx]:
            fail(f"{key} | sourceType {src} != {SRC_BY_PREFIX[pfx]} expected for '{pfx}' prefix")
        if key in P and P[key] and P[key] != SETTER_BY_PREFIX.get(pfx):
            fail(f"{key} | parse setter {P[key]} != {SETTER_BY_PREFIX.get(pfx)} expected for '{pfx}' prefix")
        # (7) section must be a real header in the stores
        if section not in D and section not in U:
            fail(f"{key} | section [{section}] not present in either store")
        # (5) default-value agreement across C/D/U/H (type-aware)
        for label, store in (("settings.ini", D.get(section, {})),
                             ("Settings/MFO.ini", U.get(section, {})),
                             ("kMcmDefaults", H)):
            if key in store and dv is not None and not val_eq(pfx, dv, store[key]):
                fail(f"{key} | default {dv!r} (config.json) != {store[key]!r} ({label})")
        # (9) enum bounds
        if c.get("type") == "enum":
            opts = vo.get("options") or []
            try:
                if not (0 <= int(dv) < len(opts)):
                    fail(f"{key} | enum defaultValue {dv} out of range 0..{len(opts)-1}")
            except (ValueError, TypeError):
                fail(f"{key} | enum defaultValue {dv!r} not an index")

    # (8) orphans: a key seeded in a store but bound to no control (dead rot)
    for k in (d_flat | u_flat) - seen_keys - STORE_ALLOWLIST:
        fail(f"{k} | in a store file but NO config.json control (orphan) -- remove it or allowlist")

    print(f"MFO MCM audit -- {len(controls)} control(s), "
          f"{len(d_flat)} default key(s), {len(H)} heal key(s)")
    if errors:
        print(f"\nFAIL ({len(errors)}):", file=sys.stderr)
        for e in sorted(errors):
            print("  " + e, file=sys.stderr)
        return 1
    print("\nPASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
