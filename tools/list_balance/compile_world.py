#!/usr/bin/env python3
"""list_balance/compile_world.py -- resolve the raw world extract into what the IAUS sim reads (sim v2).

  ~/.cache/mfo-list-balance/<name>.world.json   (extract_world.py: raw winning records)
  ~/.cache/mfo-list-balance/<name>.json         (extract.py: the taught spell pool, potions)      [optional]
  ~/.cache/mfo-list-balance/gmst_defaults.json  (gmst_defaults.py: the executable's code defaults) [optional]
  ~/.cache/mfo-list-balance/<name>.castperks.json (extract_cast_perks.py: the mastery perk each spell names) [optional: without it the
                                                 file is the one of before slice SG-3 and the simulator refuses to play `--ship game` on it]
    -> ~/.cache/mfo-list-balance/<name>.sim.json  (never committed; TEST INPUT ONLY)

What is resolved here (every formula and its proof level is in Docs/research/2026-11/iaus-sim-v2.md):
  - GMST layering: code default < the list's winning records.
  - every hostile placed actor at 6 player-level buckets x 2 leveled-list draws: template chain per ACBS template flag,
    LVLN / LVLI picks by level, health / magicka / stamina and skills (the CK auto-calc formula, self-checked against the
    DNAM values the CK stored), best weapon, armor rating, resists and armor from abilities, spells, combat style.
  - encounters: the hostile actors placed together in one cell, with their encounter zone's level clamp.
  - follower tables: playable races, the three combat class weight rows, gear ladders, potions, perk multipliers.

usage: compile_world.py --name LoreRim
"""
import re, argparse, json, os, random, sys

AV_1H, AV_2H, AV_BOW, AV_BLOCK, AV_HEAVY, AV_LIGHT = 6, 7, 8, 9, 11, 12
SK = lambda av: av - 6          # skill actor value -> index into the 18-entry skill arrays
BUCKETS = [5, 12, 20, 28, 38, 50]
RESIST_AV = {39: 'armor', 40: 'poison', 41: 'fire', 42: 'shock', 43: 'frost', 44: 'magic'}
SCHOOL = {18: 'Alteration', 19: 'Conjuration', 20: 'Destruction', 21: 'Illusion', 22: 'Restoration'}
DELIVERY = ['Self', 'Touch', 'Aimed', 'TargetActor', 'TargetLocation']
CASTTYPE = ['ConstantEffect', 'FireAndForget', 'Concentration', 'Scroll']
# Skyrim.esm's 25 mastery perks, the engine's own names for a spell's school and tier (SPIT's perk; condition 713 asks for one): local FormID -> (school AV, tier)
MASTERY = {0xF2CA6 + i: (18 + i, 0) for i in range(5)}
MASTERY.update({0xC44B7 + 4 * i + j: (18 + i, 25 * (j + 1)) for i in range(5) for j in range(4)})


def effect_cost(e, conc):   # the engine's cost of one effect (id 26504 @0x41A990, Data.h EffectCost)
    return max(0.0, e['baseCost']) * ((1.0 if conc or e['dur'] < 1 else e['dur'] * 0.1) * max(1.0, e['mag'])) ** 1.1


def entry_applies(conds, fact):
    """A perk entry's conditions (extract_world.py ctda rows) for one caster and one spell: True, False, or None = something this file cannot tell.
    fact(function, parameter) = the function's value, or None. A row whose OR flag is set is joined with the next one of its
    tab (tab 0 = the caster's conditions, 1 = the spell's: two lists in the engine); the groups are ANDed."""
    ops = (lambda a, b: a == b, lambda a, b: a != b, lambda a, b: a > b, lambda a, b: a >= b, lambda a, b: a < b, lambda a, b: a <= b)
    out = True; group = []
    for i, c in enumerate(conds):
        v = fact(c[0], c[1]); group.append(None if v is None or c[3] > 5 else ops[c[3]](v, c[4]))
        if c[5] and i + 1 < len(conds) and conds[i + 1][6] == c[6]: continue
        got = True if True in group else None if None in group else False; group = []
        if got is False: return False
        if got is None: out = None
    return out


# ── GEAR (<name>.gear.json) ──
# Slot numbers are the gear judge's (native ArmorBuySlot's order for the worn mask, then ring, amulet): 0 head, 1 body, 2 hands, 3 feet,
# 4 ring, 5 amulet, 6 shield. The first row whose biped bits the piece holds names its slot; a piece with none is not gear here.
GEAR_SLOTS = ((0x4, 1), (0x1003, 0), (0x8, 2), (0x80, 3), (0x200, 6), (0x40, 4), (0x20, 5))
# Actor value -> effect kind (native JewelryScore's cases, EquipAuthority.cpp). Skills and schools are told apart in effect_fact.
AV_KIND = {24: 'Health', 25: 'Magicka', 26: 'Stamina', 27: 'HealRate', 28: 'MagickaRate', 29: 'StaminaRate', 32: 'CarryWeight', 39: 'ArmorRating',
           40: 'ResistPoison', 41: 'ResistFire', 42: 'ResistShock', 43: 'ResistFrost', 44: 'ResistMagic', 45: 'ResistDisease',
           155: 'HealRateMult', 156: 'MagickaRateMult', 157: 'StaminaRateMult'}
# the three actor values of each of the 18 skills (the value itself, its Modifier, its PowerModifier) -> (skill AV, which of the three)
SKILL_AV = {base + i: (6 + i, n) for n, base in enumerate((6, 96, 135)) for i in range(18)}
STAT_ARCH = (0, 5, 34)   # ValueModifier, DualValueModifier, PeakValueModifier
# The level a piece opens at is a MODEL, not a game fact: a de-levelled list hands everything out through level 1 entries, so
#   level = max(the leveled lists' level, base + span x the piece's highest rank)
# A rank (0 to 1) is the place of a number among the DISTINCT numbers of its group over ALL reached pieces, before pruning (ties share
# one; a group with a single number ranks 0, so the list level stands). The groups: gold value per slot and armor type; magnitude per
# slot and effect kind with its school or skill ('Other': per effect record). A magnitude of 0 or below (a drain) is not ranked.
# A rated piece worth no gold is ranked by its rating per slot and armor type instead of its price (for every piece that would empty the early slots).
GEAR_LEVEL = dict(base=1, span=49)
# A piece rated above `times` x the `share` percentile of its slot and armor type is not normal gear of the list (a joke or test record) and is left out.
# Read off the records, never a name. A group under `least` pieces has no normal to speak of and is left alone.
GEAR_OUTLIER = dict(share=0.95, times=2.0, least=20)
# WHO CARRIES A PERK THAT READS A SKILL'S MODIFIER OR POWER MODIFIER VALUE. Without one a Fortify Destruction ring does nothing. A MODEL: a follower counts as
# holding a perk when at least this share of the list's NPC records with a playable race holds it.
FOLLOWER_HOLDS = 0.5
GEAR_SCHEMA = 2   # 2 = av, readers, followerReads, worn, summonWorn (EQ-3)
READS_AV = set(range(96, 114)) | set(range(135, 153))   # the 18 skills' Modifier and PowerModifier values
WEAPON_KW = {'WeapTypeDagger': 6, 'WeapTypeSword': 6, 'WeapTypeWarAxe': 6, 'WeapTypeMace': 6, 'WeapTypeBattleaxe': 7, 'WeapTypeGreatsword': 7, 'WeapTypeWarhammer': 7, 'WeapTypeBow': 8}


def fortifies(e):
    """One enchantment effect -> (kind, {school: AV} or {skill: AV}) or None. The primary actor value speaks first; where it names
    nothing, a DualValueModifier's second value can still name a school, and, only on an effect with no primary actor value (-1), a
    school keyword. The record's school field is NOT read: on some records a plain health or resist effect carries one, so it says
    nothing about what is raised. Native EffectBoostSchool is a separate reader (logistics/Cast.cpp) and reads it only where the effect has no primary actor value (README)."""
    if e['av'] in SKILL_AV:
        av, part = SKILL_AV[e['av']]
        if av not in SCHOOL or part == 0: return 'SkillFortify', dict(skill=av)
        return ('SchoolCost', 'SchoolPower')[part - 1], dict(school=av)
    if e['av'] in AV_KIND: return AV_KIND[e['av']], {}
    s = SKILL_AV.get(e['av2']) if e['archetype'] == 5 else None
    if s and s[0] in SCHOOL: return ('SchoolPower' if s[1] == 2 else 'SchoolCost'), dict(school=s[0])
    for av, nm in SCHOOL.items() if e['av'] == -1 else ():   # an effect with a value of its own (learns a skill faster) is not a cost cut
        if any(nm.lower() in k.lower() for k in e['kw']): return 'SchoolCost', dict(school=av)
    return None


def effect_fact(e):
    """One enchantment effect (extract_world.py ench_fx) -> a gear EffectFact. A detrimental effect keeps its kind with a minus sign.
    'Other' = nothing here can say what it is worth: not a stat change, a hostile one, or an actor value with no kind."""
    detr = bool(e['flags'] & 4); f = dict(kind='Other', mag=round(-e['mag'] if detr else e['mag'], 4), id=e['id'])
    if e['conds']: f['cond'] = e['conds']
    got = fortifies(e) if e['archetype'] in STAT_ARCH and (detr or not e['flags'] & 1) else None
    if got: f['kind'] = got[0]; f.update(got[1])
    return f


def gear_beats(a, b):
    """True if piece a beats or equals piece b on every field, opens no later and takes no body part b leaves free."""
    if a['level'] > b['level'] or a['type'] != b['type'] or a['slots'] & ~b['slots']: return False
    if a['rating'] < b['rating'] or a['weight'] > b['weight'] or a['value'] < b['value'] or a['gemHost'] < b['gemHost']: return False
    x, y = a['_v'], b['_v']
    for k in x.keys() | y.keys():
        p, q = x.get(k, 0.0), y.get(k, 0.0)
        if (p != q) if k[0] == '?' else (p < q): return False   # '?' = the direction of "better" is unknown: only an equal value will do
    return True


def ranks(numbers):
    """-> {number: its rank 0..1 among the distinct ones}; a lone number ranks 0 (GEAR_LEVEL)."""
    s = sorted(set(numbers))
    return {x: i / (len(s) - 1) if len(s) > 1 else 0.0 for i, x in enumerate(s)}


def set_levels(slots):
    """[7 slot lists] of rows holding listLevel: give each its `level` by the MODEL at GEAR_LEVEL."""
    def numbers(n, r):   # (group, number) for everything of a piece that is ranked
        yield (n, 'value', r['type']), r['value']
        for f in r['fx']:
            if f['mag'] > 0: yield (n, f['kind'], f['id'] if f['kind'] == 'Other' else f.get('school', f.get('skill', -1))), f['mag']
    groups = {}
    for n, rows in enumerate(slots):
        for r in rows:
            for k, x in numbers(n, r): groups.setdefault(k, []).append(x)
            if r['rating'] > 0: groups.setdefault((n, 'rating', r['type']), []).append(r['rating'])
    groups = {k: ranks(v) for k, v in groups.items()}
    for n, rows in enumerate(slots):
        for r in rows:
            top = max(groups[k][x] for k, x in numbers(n, r))
            if r['value'] <= 0 and r['rating'] > 0: top = max(top, groups[(n, 'rating', r['type'])][r['rating']])   # no price says nothing: its rating speaks instead
            r['level'] = max(r['listLevel'], round(GEAR_LEVEL['base'] + GEAR_LEVEL['span'] * top))


def gear_slot(g): return next((n for mask, n in GEAR_SLOTS if g['slots'] & mask), None)


def outliers(gear):
    """extract_world.py's gear rows -> the ids GEAR_OUTLIER leaves out."""
    groups = {}
    for g in gear:
        if g['ar'] > 0: groups.setdefault((gear_slot(g), g['type']), []).append(g)
    out = set()
    for rows in groups.values():
        r = sorted(g['ar'] for g in rows)
        if len(r) >= GEAR_OUTLIER['least']: out |= {g['id'] for g in rows if g['ar'] > GEAR_OUTLIER['times'] * r[int(GEAR_OUTLIER['share'] * (len(r) - 1))]}
    return out


def reader_rows(perk):
    """One perk (extract_world.py) -> what it makes of a skill's Modifier / PowerModifier value: rows of av, ep (the entry point), on (the skill or school it
    holds for, None = any), and either per (the entry multiplies by 1 + value x per) or times (a plain multiplier while the value is in lo <= value < hi).
    partial = the entry asks for more than this function reads: the simulator must not play it. A condition that only leaves out spells of one keyword is not
    counted as partial (the simulator does not know those keywords)."""
    out = []
    for e in perk['entries'] if perk else ():
        if e['type'] != 2 or e.get('fn') not in (3, 14) or 'v' not in e: continue
        av = int(e['v']) if e['fn'] == 14 else next((c[1] for c in e['conds'] if c[0] == 14 and c[1] in READS_AV), -1)
        if av not in READS_AV: continue
        r = dict(av=av, ep=e.get('ep'), on=None, **(dict(per=e['v2']) if e['fn'] == 14 else dict(times=e['v']))); on = set(); partial = bool(perk['conds'])
        for c in e['conds']:
            if c[0] == 14 and c[1] == av and c[3] in (3, 4): r['lo' if c[3] == 3 else 'hi'] = c[4]
            elif c[0] == 696 and c[3] == 0 and c[4] == 1.0: on.add(c[1])
            elif c[0] == 109 and c[3] == 0 and c[4] == 1.0: on.add(c[1])
            elif c[0] == 560 and c[1] in WEAPON_KW and c[3] == 0 and c[4] == 1.0: on.add(WEAPON_KW[c[1]])
            elif c[0] in (560, 596, 693) and c[3] == 0 and c[4] == 0.0: pass
            else: partial = True
        if len(on) == 1: r['on'] = on.pop()
        elif on: partial = True
        if partial: r['partial'] = True
        out.append(r)
    return out


def worn_of(pieces):
    """The pieces of an inventory an actor wears: of two on one body part the better rated."""
    seen = {}
    for p in pieces:
        key = p['slots'] & 0x3BF or p['slots']
        if key in seen and seen[key]['ar'] >= p['ar']: continue
        seen[key] = p
    return list(seen.values())


def gear_table(gear):
    """extract_world.py's gear rows -> [7 slot lists] of PieceFacts rows, without the pieces another of their slot makes pointless."""
    slots = [[] for _ in range(7)]; odd = outliers(gear)
    for g in gear:
        slot = gear_slot(g)
        if slot is None or g['id'] in odd: continue
        r = dict(id=g['id'], listLevel=g['level'], rating=round(g['ar'], 2), type=g['type'], weight=round(g['weight'], 3), value=g['value'],
                 slots=g['slots'], gemHost=bool(g['socketable']), fx=[effect_fact(e) for e in g['fx']])
        v = r['_v'] = {}
        for f, e in zip(r['fx'], g['fx']):
            if e['archetype'] == 5: v[('?', 'second', f['id'])] = f['mag']   # a DualValueModifier's second value is in no fact
            unknown = f['kind'] == 'Other' or 'cond' in f   # a conditioned effect may be dead, so it only stands for itself
            k = ('?', f['id'], f.get('cond', 0)) if unknown else (f['kind'], f.get('school', f.get('skill', -1)))
            v[k] = v.get(k, 0.0) + f['mag'] + (1.0 if unknown and not f['mag'] else 0.0)   # a magnitude-less effect is still there
        slots[slot].append(r)
    set_levels(slots)
    out = []
    for rows in slots:
        rows.sort(key=lambda r: (r['level'], -r['value'], -r['rating'], r['weight'], r['id']))
        # of two pieces that beat each other (equal on every field) the first in this order stays
        out.append([{k: v for k, v in r.items() if k != '_v'} for i, r in enumerate(rows)
                    if not any(j != i and gear_beats(q, r) and (j < i or not gear_beats(r, q)) for j, q in enumerate(rows))])
    return out


def main():
    ap = argparse.ArgumentParser(); ap.add_argument('--name', required=True); ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--cache', help='the directory holding <name>.world.json / <name>.json / gmst_defaults.json and receiving <name>.sim.json (default ~/.cache/mfo-list-balance/)')
    a = ap.parse_args(); cache = os.path.join(a.cache, '') if a.cache else os.path.expanduser('~/.cache/mfo-list-balance/')
    W = json.load(open(cache + a.name + '.world.json'))
    L = json.load(open(cache + a.name + '.json')) if os.path.exists(cache + a.name + '.json') else {}
    D = json.load(open(cache + 'gmst_defaults.json'))['gmst'] if os.path.exists(cache + 'gmst_defaults.json') else {}
    gm = dict(D); gm.update(W['gmst'])
    G = lambda k, d: gm.get(k, d)
    races, classes, cstyles, weapons, armors, ammo, lvli, lvln, npcs, spells, perks = (W[k] for k in ('races', 'classes', 'cstyles', 'weapons', 'armors', 'ammo', 'lvli', 'lvln', 'npcs', 'spells', 'perks'))
    rng = random.Random(a.seed)
    stats = dict(perkEntries=0, perkEntriesSkippedConds=0, selfcheck=[])
    CP = json.load(open(cache + a.name + '.castperks.json')) if os.path.exists(cache + a.name + '.castperks.json') else None
    if CP: stats.update(costPerkSpecs=0, costPerkApplied=0, costPerkUnknown={}, costPerkMerged=0)

    # ── leveled lists ──
    def pick(entries, flags, level):
        ok = [e for e in entries if e[0] <= level]
        if not ok: ok = [min(entries, key=lambda e: e[0])] if entries else []
        if not ok: return None
        if not flags & 1:   # not "calculate from all levels <= PC": only the highest eligible level
            top = max(e[0] for e in ok); ok = [e for e in ok if e[0] == top]
        return rng.choice(ok)

    def pick_actor(ref, level, depth=0):   # -> npc index or None
        if ref is None or depth > 10: return None
        if ref[0] == 'n': return ref[1]
        l = lvln[ref[1]]
        if not l: return None
        e = pick(l['e'], l['flags'], level)
        return pick_actor([e[1], e[2]], level, depth + 1) if e else None

    def items_of(refs, level, out, depth=0):   # refs: [[kind, idx, count?]...] -> flat [(kind, idx)]
        for r in refs:
            if r[0] in ('w', 'a', 'm'): out.append((r[0], r[1]))
            elif r[0] == 'l' and depth < 8 and lvli[r[1]]:
                l = lvli[r[1]]
                if l['flags'] & 4: items_of([[e[1], e[2]] for e in l['e'] if e[0] <= level], level, out, depth + 1)
                else:
                    e = pick(l['e'], l['flags'], level)
                    if e and rng.random() * 100 >= l['none']: items_of([[e[1], e[2]]], level, out, depth + 1)

    # ── template chain: which record supplies each group ──
    GROUPS = ((0x1, ('race',)), (0x2, ('level', 'cmin', 'cmax', 'pcMult', 'autocalc', 'hpOff', 'mpOff', 'spOff', 'speed', 'skills', 'skillOff', 'hpD', 'mpD', 'spD', 'clas')),
              (0x8, ('spells', 'perks')), (0x10, ('aggr', 'conf', 'csty')), (0x80, ('flags',)), (0x100, ('items', 'outfit')), (0x1000, ('kw',)))

    def effective(i, level, depth=0):
        n = npcs[i]
        if n is None: return None
        eff = dict(n)
        if n['tpl'] and n['tflags'] and depth < 12:
            ti = pick_actor(n['tpl'], level)
            t = effective(ti, level, depth + 1) if ti is not None and ti != i else None
            if t:
                for bit, keys in GROUPS:
                    if n['tflags'] & bit:
                        for k in keys: eff[k] = t[k]
        return eff

    # ── spells ──
    # what a spell's effects spawn (extract_world.py): a hazard row with its spell compiled by this same function. The summoned actors are built at the end (summon_specs)
    def hazard_of(e):
        h = e.get('hazard')
        return dict(h, spell=spell_row(h['spell'])) if h and h.get('spell') else None

    def spell_row(s):   # the list.json spell schema (one C++ classifier reads both sources)
        return dict(edid=s['edid'], cost=s['cost'], castType=CASTTYPE[min(s['castType'], 3)], delivery=DELIVERY[min(s['delivery'], 4)], chargeTime=s['chargeTime'],
                    castDuration=s['castDuration'], range=s['range'], autoCalc=not (s['flags'] & 1), taught=False, recovery=s.get('recovery', 0.0), shout=bool(s.get('shout')), placed=s['placed'],
                    effects=[dict(mag=e['mag'], area=e['area'], dur=e['dur'], hostile=e['hostile'], detrimental=e['detrimental'], skill=SCHOOL.get(e['school'], 'None'), resist=e['resist'],
                                  minSkill=e['minSkill'], archetype=e['archetype'], av=e['av'], delivery=0, baseCost=e['baseCost'], conds=e['conds'], kw=e['kw'],
                                  **({'summon': e['summon']} if 'summon' in e else {}), **({'hazard': hazard_of(e)} if hazard_of(e) else {})) for e in s['effects']])

    def passive(spell_ids, acc):   # constant abilities: resists / armor (ValueModifier 0 / PeakValueModifier 34 on a resist AV, unconditioned)
        for si in spell_ids:
            s = spells[si] if 0 <= si < len(spells) else None
            if not s or s['type'] != 4: continue
            for e in s['effects']:
                if e['archetype'] in (0, 34) and e['av'] in RESIST_AV and not e['conds']:
                    acc[RESIST_AV[e['av']]] = acc.get(RESIST_AV[e['av']], 0.0) + e['mag'] * (-1.0 if e['detrimental'] else 1.0)

    # ── perks: unconditioned multiply entries an NPC carries ──
    def npc_perk_mults(pids):
        atk = pw = 1.0
        for pi in pids:
            p = perks[pi] if 0 <= pi < len(perks) else None
            if not p: continue
            for e in p['entries']:
                if e['type'] != 2 or e.get('fn') != 3 or 'v' not in e: continue
                if e.get('ep') in (35, 28):
                    stats['perkEntries'] += 1
                    if e['conds'] or p['conds']: stats['perkEntriesSkippedConds'] += 1; continue
                    if e['ep'] == 35: atk *= e['v']
                    else: pw *= e['v']
        return atk, pw

    # WHAT HIS OWN PERKS DO TO THE COST OF EACH OF HIS SPELLS (entry point 38, multiply), SG-3. Asked at the start of a fight: no school cost gear or potion (the
    # <School>Modifier values 108 to 112 are 0), no effect on him, not dual casting. An entry
    # that asks for anything else (his stamina of the moment, a global) is left out and counted.
    def npc_cost_perks(pids, npc, race, arm, cast_ix):
        out = []; have = set(pids)
        for si in cast_ix:
            s = spells[si]; top = max(s['effects'], key=lambda e: effect_cost(e, s['castType'] == 2)); kws = {k for e in s['effects'] for k in e['kw']}
            mine = CP['edid'].get(s['edid'], -1); m = 1.0

            def fact(fn, p):
                if fn == 713: return None if mine < 0 else float(p == mine)
                if fn == 696: return float(p == top['school'])
                if fn in (560, 596, 693): return float(p in kws)
                if fn == 448: return float(p in have)
                if fn == 432: return float(p == (100 if s.get('shout') else 15))   # GetIsObjectType, the CK's menu: 15 = a spell, 100 = a shout (ASSUMPTION: read off the entries every list writes for "any spell")
                if fn == 69: return float(p == race)
                if fn == 72: return float(p in (s['edid'], npc))
                if fn == 682 and p in ('ArmorHeavy', 'ArmorLight'): return float(any(x['type'] == (p == 'ArmorHeavy') for x in arm))
                if fn == 14 and p in (61, 108, 109, 110, 111, 112): return 0.0   # 61 = Infamy: nothing gives an actor any
                if fn in (214, 627): return 0.0
                return None
            for pi in pids:
                p = perks[pi] if 0 <= pi < len(perks) else None
                for e in p['entries'] if p else ():
                    if e['type'] != 2 or e.get('ep') != 38 or 'v' not in e or e.get('fn') == 14: continue   # 14 = 1 + a school modifier x v2, and those are 0
                    ok = entry_applies(e['conds'], fact) if e.get('fn') == 3 else None
                    if ok is None and entry_applies(e['conds'], fact) is not False: stats['costPerkUnknown'][p['edid']] = stats['costPerkUnknown'].get(p['edid'], 0) + 1
                    if ok: m *= max(0.0, e['v']); stats['costPerkApplied'] += 1
            out.append(round(m, 5))
        return out

    def hms(race, clas, level, off, which):
        w = (clas['hW'], clas['mW'], clas['sW']) if clas else (1, 1, 1); tot = max(1, sum(w))
        base = (race['hp'], race['mp'], race['sp'])[which]
        return base + off + (level - 1) * ((G('fNPCHealthLevelBonus', 5.0) if which == 0 else 0.0) + G('iAVDhmsLevelUp', 10) * w[which] / tot)

    def skills_of(e, race, clas, level):
        if e['skills'] and not e['pcMult'] and not e['autocalc']:
            return [min(100, e['skills'][i] + (e['skillOff'][i] if e['skillOff'] else 0)) for i in range(18)]
        w = clas['skillW'] if clas else [1] * 18; tot = max(1, sum(w)); boost = {b[0]: b[1] for b in race.get('boosts', [])}
        return [min(G('iAVDAutoCalcSkillMax', 100), G('iAVDSkillStart', 15) + boost.get(i + 6, 0) + (level - 1) * G('iAVDSkillsLevelUp', 8) * w[i] / tot + (e['skillOff'][i] if e['skillOff'] else 0)) for i in range(18)]

    def weapon_row(w):
        return dict(name=w['edid'], weight=w['weight'], dmg=w['dmg'], speed=w['speed'], reach=w['reach'], stagger=w['stagger'], anim=w['anim'], skill=w['skill'], crit=w['crit'], silver=w['silver'], value=w['value'])

    def armor_rating(pieces, sk):   # displayed rating: each piece x lerp(fArmorRatingBase, fArmorRatingMax, its skill / 100)
        lo, hi = G('fArmorRatingBase', 1.0), G('fArmorRatingMax', 2.5); ar = 0.0; n = 0; shield = False
        for p in worn_of(pieces):
            if p['ar'] <= 0: continue
            s = sk[SK(AV_HEAVY)] if p['type'] == 1 else sk[SK(AV_LIGHT)] if p['type'] == 0 else 0
            ar += p['ar'] * (lo + (hi - lo) * s / 100.0); n += 1; shield |= p['shield']
        return ar, n, shield

    spec_ix = {}; cost_seen = {}; specs = []; fspell_ix = {}; fspells = []

    # ── the perks that read a skill's Modifier / PowerModifier value, and what a foe wears (the side file; README) ──
    readers = []; perk_reads = {}
    for i, p in enumerate(perks):
        for r in reader_rows(p): perk_reads.setdefault(i, []).append(len(readers)); readers.append(r)
    foe_worn = {}; fx_av = {}; wstats = dict(specs=0, effects=0, merged=0)   # spec index -> its row

    def note_worn(ix, e, arm, new):
        fx = []
        for p in worn_of(arm):
            for x in p.get('enchFx', []): fx.append(effect_fact(x)); fx_av[x['id']] = [x['archetype'], x['av'], x['av2']]
        row = dict(fx=fx, reads=sorted({r for pi in e['perks'] for r in perk_reads.get(pi, ())}))
        if new:   # two actors alike in every number of the world file keep the first one's (counted), as with costPerk
            foe_worn[ix] = row; wstats['specs'] += bool(fx); wstats['effects'] += len(fx)
        else: wstats['merged'] += foe_worn[ix] != row

    def spell_ref(si):
        if si not in fspell_ix: fspell_ix[si] = len(fspells); fspells.append(spell_row(spells[si]))
        return fspell_ix[si]

    def build_spec(i, zone_level):
        e = effective(i, zone_level)
        if e is None or e['race'] < 0 or races[e['race']] is None: return -1
        race = races[e['race']]; clas = classes[e['clas']] if e['clas'] >= 0 else None
        level = e['level']
        if e['pcMult']:
            level = max(1, round(zone_level * e['level'] / 1000.0)); level = max(level, e['cmin'])
            if e['cmax']: level = min(level, e['cmax'])
        if e['autocalc'] or e['pcMult'] or not e['hpD']:
            hp, mp, sp = (hms(race, clas, level, e[k], j) for j, k in enumerate(('hpOff', 'mpOff', 'spOff')))
        else: hp, mp, sp = e['hpD'] + e['hpOff'], e['mpD'] + e['mpOff'], e['spD'] + e['spOff']
        sk = skills_of(e, race, clas, level)
        inv = []; items_of(e['items'], level, inv); items_of(e['outfit'], level, inv)
        ws = [weapons[j] for k, j in inv if k == 'w' and weapons[j]]; arm = [armors[j] for k, j in inv if k == 'a' and armors[j]]; am = [ammo[j] for k, j in inv if k == 'm' and ammo[j]]
        melee = max((w for w in ws if w['anim'] in (1, 2, 3, 4, 5, 6)), key=lambda w: w['dmg'], default=None)
        rngd = max((w for w in ws if w['anim'] in (7, 9)), key=lambda w: w['dmg'], default=None)
        staff = next((w for w in ws if w['anim'] == 8), None)
        ar, pieces, shield = armor_rating(arm, sk)
        res = {}; passive(race.get('spells', []), res); passive(e['spells'], res)
        for pi in e['perks']:
            p = perks[pi] if 0 <= pi < len(perks) else None
            if p: passive([en['spell'] for en in p['entries'] if en['type'] == 1 and en.get('spell', -1) >= 0], res)
        atk, pw = npc_perk_mults(e['perks'])
        cast_ix = [si for si in e['spells'] if 0 <= si < len(spells) and spells[si] and (spells[si]['type'] == 0 or spells[si].get('shout')) and spells[si]['effects']]
        cast = [spell_ref(si) for si in cast_ix]
        natk = [x for x in race.get('attacks', []) if not (x[2] & 0x4) and x[1] > 0] or race.get('attacks', [])
        cs = cstyles[e['csty']] if e['csty'] >= 0 and cstyles[e['csty']] else None
        kws = set(race.get('kw', [])) | set(e.get('kw', []))
        spec = dict(name=e['edid'], level=level, hp=round(max(1.0, hp), 1), mp=round(max(0.0, mp), 1), sp=round(max(0.0, sp), 1),
                    hpR=race['hpRegen'], mpR=race['mpRegen'], spR=race['spRegen'], skills=[round(x, 1) for x in sk],
                    melee=weapon_row(melee) if melee else None, ranged=weapon_row(rngd) if rngd else None, staff=bool(staff),
                    ammoDmg=max((x['dmg'] for x in am), default=0.0) if rngd else 0.0, shield=shield,
                    unarmed=race['unarmedDmg'], unarmedReach=race['unarmedReach'], atkDmgMult=round(sum(x[0] for x in natk) / len(natk), 3) if natk else 1.0,
                    ar=round(ar + race.get('skinAR', 0.0) + res.get('armor', 0.0), 1), pieces=pieces + (1 if shield else 0),
                    resist={k: round(v, 1) for k, v in res.items() if k != 'armor' and v}, spells=cast[:8],
                    style=dict(general=cs['general'], melee=cs['melee'], close=cs['close'], longRange=cs['longRange'], flags=cs['flags']) if cs else None,
                    conf=e['conf'], aggr=e['aggr'], run=round(race['run'] * (e['speed'] or 100) / 100.0, 1), mass=race['mass'],
                    undead='ActorTypeUndead' in kws, dragon='ActorTypeDragon' in kws, daedra='ActorTypeDaedra' in kws, animal='ActorTypeAnimal' in kws,
                    creature='ActorTypeNPC' not in kws, immunePar='ImmuneParalysis' in kws, race=race['edid'], atkMult=round(atk, 3), powMult=round(pw, 3))
        key = json.dumps(spec, sort_keys=True)
        new = key not in spec_ix
        if new: spec_ix[key] = len(specs); specs.append(spec)
        note_worn(spec_ix[key], e, arm, new)   # never part of the key: the world file does not know of it
        if CP:   # never part of the key: which specs there are, and their numbers, are those of before SG-3. Two actors alike in all but this keep the first one's (counted)
            cp = npc_cost_perks(e['perks'], e['edid'], race['edid'], arm, cast_ix[:8]); have = specs[spec_ix[key]]
            if key in cost_seen: stats['costPerkMerged'] += cost_seen[key] != cp
            else:
                cost_seen[key] = cp
                if any(x != 1.0 for x in cp): have['costPerk'] = cp; stats['costPerkSpecs'] += 1
        return spec_ix[key]

    # self-check of the auto-calc formula against the values the CK stored (static, auto-calc actors with DNAM health)
    chk = 0; bad = 0
    for i, n in enumerate(npcs):
        if not n or n['tpl'] or not n['autocalc'] or n['pcMult'] or not n['hpD'] or n['race'] < 0 or n['clas'] < 0 or not races[n['race']] or not classes[n['clas']]: continue
        want = n['hpD']; got = hms(races[n['race']], classes[n['clas']], n['level'], n['hpOff'], 0); chk += 1
        if abs(got - want) > 1.5: bad += 1
        if chk >= 4000: break
    stats['selfcheck'].append(dict(what='auto-calc health formula vs CK-stored DNAM health (static auto-calc actors)', checked=chk, off_by_more_than_1=bad))

    # the same check for skills
    chk = 0; bad = 0
    for i, n in enumerate(npcs):
        if not n or n['tpl'] or not n['autocalc'] or n['pcMult'] or not n['skills'] or n['race'] < 0 or n['clas'] < 0 or not races[n['race']] or not classes[n['clas']]: continue
        got = skills_of(n, races[n['race']], classes[n['clas']], n['level']); chk += 1
        if any(abs(got[j] - n['skills'][j]) > 1.01 for j in range(18)): bad += 1
        if chk >= 4000: break
    stats['selfcheck'].append(dict(what='auto-calc skill formula vs CK-stored DNAM skills (static auto-calc actors)', checked=chk, off_by_more_than_1=bad))

    encounters = []
    allenc = W['encounters']
    if len(allenc) > 1200: allenc = random.Random(a.seed + 7).sample(allenc, 1200)
    for enc in allenc:
        mem = enc['m']
        if len(mem) > 8:
            mem = sorted(mem, key=lambda m: m[2] ** 2 + m[3] ** 2)[:8]
        z = enc['zone']; variants = []
        for b in BUCKETS:
            zl = b
            if z:
                zmin, zmax, zfl = z
                if zl < zmin and not (zfl & 0x2): zl = zmin
                if zmax and zl > zmax: zl = zmax
            row = []
            for v in range(1):
                grp = []
                for m in mem:
                    ni = pick_actor([m[0], m[1]], zl)
                    si = build_spec(ni, zl) if ni is not None else -1
                    if si >= 0: grp.append([si, m[2], m[3]])
                row.append(grp)
            variants.append(row)
        if any(g for row in variants for g in row):
            encounters.append(dict(cell=enc['cell'], interior=enc['interior'], zone=z, v=variants))

    # ── follower tables ──
    def by_edid(tab, names):
        for nm in names:
            for r in tab:
                if r and r['edid'] == nm: return r
        return None
    fclass = dict(melee=by_edid(classes, ['CombatWarrior1H', 'CombatWarrior2H', 'EncClassBanditMelee']),
                  ranged=by_edid(classes, ['CombatRanger', 'CombatArcher', 'EncClassBanditMissile']),
                  mage=by_edid(classes, ['CombatMageDestruction', 'CombatSorcerer', 'CombatMageElemental', 'EncClassBanditWizard']))

    def ladder(rows, keyf, n=14):
        rows = sorted(rows, key=keyf)
        if len(rows) <= n: return rows
        return [rows[round(i * (len(rows) - 1) / (n - 1))] for i in range(n)]
    usable = [w for w in weapons if w and w['playable'] and not w['ench'] and w['dmg'] > 0 and w['value'] > 0 and w['speed'] > 0]
    wl = {nm: [weapon_row(w) for w in ladder([w for w in usable if w['anim'] in an], lambda w: (w['value'], w['dmg']))]
          for nm, an in (('oneHand', (1, 3, 4)), ('dagger', (2,)), ('twoHand', (5, 6)), ('bow', (7,)), ('crossbow', (9,)))}
    ua = [x for x in armors if x and x['playable'] and not x['ench'] and x['ar'] > 0 and x['value'] > 0]
    al = {}
    for tn, t in (('heavy', 1), ('light', 0)):
        for sn, mask in (('body', 0x4), ('head', 0x3), ('hands', 0x8), ('feet', 0x80), ('shield', 0x200)):
            al[tn + '_' + sn] = [round(x['ar'], 1) for x in ladder([x for x in ua if x['type'] == t and x['slots'] & mask and (sn == 'shield') == x['shield']], lambda x: (x['value'], x['ar']))]
    arrows = [round(x['dmg'], 1) for x in ladder([x for x in ammo if x and not x['bolt'] and x['dmg'] > 0], lambda x: x['dmg'])]
    bolts = [round(x['dmg'], 1) for x in ladder([x for x in ammo if x and x['bolt'] and x['dmg'] > 0], lambda x: x['dmg'])]

    # perk multipliers by skill threshold (MODEL: the follower holds every playable perk of his weapon / magic tree his skill qualifies
    # for; a ranked chain is "the best entry whose skill requirement he meets")
    ptab = dict(attack={}, power={}, spellMag={}, spellCost={}, armor={}, summonLimit={})
    for p in perks:
        if not p or not p['playable']: continue
        req = [(c[1], c[4]) for c in p['conds'] if c[0] == 277 and isinstance(c[1], int) and 6 <= c[1] <= 23 and c[3] in (2, 3)]
        if not req: continue
        av, thr = max(req, key=lambda r: r[1])
        for e in p['entries']:
            if e['type'] != 2 or 'v' not in e or (e.get('fn') != 3 and e.get('ep') != 68): continue
            ep = e.get('ep'); v = e['v']
            kws = [c[1] for c in e['conds'] if c[0] in (693, 560, 596) and isinstance(c[1], str) and c[4] == 1.0 and c[3] == 0]
            if ep == 35 and av in (6, 7, 8) and v > 1: ptab['attack'].setdefault(str(av), []).append([thr, v])
            elif ep == 28 and av in (6, 7) and v > 1: ptab['power'].setdefault(str(av), []).append([thr, v])
            elif ep == 29 and 18 <= av <= 22 and v > 1:
                el = next((k for k in kws if k.startswith('MagicDamage')), 'all')
                ptab['spellMag'].setdefault(SCHOOL[av] + ':' + el, []).append([thr, v])
            elif ep == 38 and 18 <= av <= 22 and 0 < v < 1: ptab['spellCost'].setdefault(SCHOOL[av], []).append([thr, v])
            elif ep == 68 and av == 19: ptab['summonLimit'].setdefault('Conjuration', []).append([thr, v, e.get('fn')])   # ModCommandedActorLimit (0x44)
            elif ep == 85 and av in (11, 12) and v > 1: ptab['armor'].setdefault(str(av), []).append([thr, v])
    for t in ptab.values():
        for k in t: t[k] = sorted(t[k])
    # NOVICE COST PERKS (SG-3): the table above skips a perk with no skill requirement, so no novice spell ever found its perk. Its own table, school -> multiplier, read
    # by the simulator's switch novicePerk alone. The tree's novice perk is told from quest rewards and gear (a playable flag says nothing) by its entry: it asks for the
    # school's NOVICE mastery perk on the spell and for nothing else but, on some lists, the school.
    if CP:
        nov = ptab['spellCostNovice'] = {}
        for p in perks:
            if not p or not p['playable'] or any(c[0] == 277 for c in p['conds']): continue
            for e in p['entries']:
                if e['type'] != 2 or e.get('ep') != 38 or e.get('fn') != 3 or not 0 < e.get('v', 0) < 1: continue
                asks = [c for c in e['conds'] if c[0] == 713]; av, tier = MASTERY.get(asks[0][1], (0, -1)) if len(asks) == 1 else (0, -1)
                if tier == 0 and all(c is asks[0] or c[:2] == [696, av] for c in e['conds']) and all(c[3] == 0 and c[4] == 1.0 for c in e['conds']): nov[SCHOOL[av]] = min(nov.get(SCHOOL[av], 1.0), e['v'])
    # STEALTH perk tables (the class playstyle lab, iaus-classes.md "Stealth model"). Rows are [skill AV, threshold, value, chain]:
    # a chain is one ranked perk line (the EditorID without its trailing digits); the sim takes the best row of a chain the
    # follower's skill qualifies for and combines chains (sneak attack: multiply; sneak skill: add; noise: multiply).
    #   sneakAttack[kind]: EP 18 ModSneakAttackMult, fn 3 (multiply), by weapon kind (dagger / oneHand / twoHand / bow / all)
    #   sneakSkill:        EP 57 ModDetectionSneakSkill, fn 2 (add)
    #   sneakNoise:        EP 48 ModDetectionMovement, fn 3 (multiply, < 1)
    # A perk with no skill requirement counts (threshold 0) only when its chain has a ranked sibling that does have one, so an
    # item-granted perk (the Shrouded gloves' DBBackstab) is not read as a perk the follower owns.
    KW_KIND = {'WeapTypeDagger': ('dagger',), 'WeapTypeSword': ('oneHand',), 'WeapTypeWarAxe': ('oneHand',), 'WeapTypeMace': ('oneHand',), 'WeapTypeBow': ('bow',),
               'WeapTypeBattleaxe': ('twoHand',), 'WeapTypeWarhammer': ('twoHand',), 'WeapTypeGreatsword': ('twoHand',)}
    SKILL_KIND = {6: ('oneHand', 'dagger'), 7: ('twoHand',), 8: ('bow',)}
    def chain_of(edid): return re.sub(r'[0-9]+$', '', edid)
    ranked = set()
    for p in perks:
        if p and p['playable'] and any(c[0] == 277 and isinstance(c[1], int) and 6 <= c[1] <= 23 and c[3] in (2, 3) for c in p['conds']): ranked.add(chain_of(p['edid']))
    stab = dict(sneakAttack={}, sneakSkill=[], sneakNoise=[])
    for p in perks:
        if not p or not p['playable']: continue
        req = [(c[1], c[4]) for c in p['conds'] if c[0] == 277 and isinstance(c[1], int) and 6 <= c[1] <= 23 and c[3] in (2, 3)]
        ch = chain_of(p['edid'])
        if req: av, thr = max(req, key=lambda r: r[1])
        elif ch in ranked: av, thr = 15, 0.0
        else: continue
        for e in p['entries']:
            if e['type'] != 2 or 'v' not in e: continue
            ep = e.get('ep'); fn = e.get('fn'); v = e['v']
            # only entries whose every condition is understood: a weapon keyword / weapon skill type, "does not hold the next rank"
            # (HasPerk == 0) or "not in heavy armor" (WornHasKeyword ArmorHeavy == 0). Anything else (a target state, a spell, a
            # quest) is a situation the lab does not model, so the entry is left out rather than counted as always on.
            if not all((c[0] == 560 and isinstance(c[1], str) and c[1] in KW_KIND) or (c[0] == 109 and c[1] in SKILL_KIND) or (c[0] == 448 and c[4] == 0.0)
                       or (c[0] == 682 and c[1] == 'ArmorHeavy' and c[4] == 0.0) for c in e['conds']): continue
            if ep == 18 and fn == 3 and v > 1:
                kinds = set()
                for c in e['conds']:
                    if c[0] == 560 and isinstance(c[1], str) and c[4] == 1.0 and c[3] == 0: kinds.update(KW_KIND.get(c[1], ()))
                    if c[0] == 109 and isinstance(c[1], int) and c[4] == 1.0 and c[3] == 0: kinds.update(SKILL_KIND.get(c[1], ()))
                for k in (kinds or {'all'}): stab['sneakAttack'].setdefault(k, []).append([av, thr, v, ch])
            elif ep == 57 and fn == 2 and 0 < v <= 100: stab['sneakSkill'].append([av, thr, v, ch])
            elif ep == 48 and fn == 3 and 0 < v < 1: stab['sneakNoise'].append([av, thr, v, ch])
    for k in stab['sneakAttack']: stab['sneakAttack'][k].sort(key=lambda r: (r[3], r[1]))
    stab['sneakSkill'].sort(key=lambda r: (r[3], r[1])); stab['sneakNoise'].sort(key=lambda r: (r[3], r[1]))
    ptab['stealth'] = stab

    pots = {}
    for p in W.get('potions', []):
        fx = p['effects']
        # A RESTORE potion only: archetype 0 (ValueModifier: mag at once, or mag per second for dur seconds). Archetype 34 (PeakValueModifier)
        # is a FORTIFY potion (maximum +mag for dur): it used to sit in this ladder and the sim read its magnitude as a heal (sim batch 2026-11-12).
        if len(fx) == 1 and fx[0]['av'] in (24, 25, 26) and fx[0]['archetype'] == 0 and not fx[0]['hostile'] and not fx[0]['detrimental'] and 0 < fx[0]['mag'] <= 2000 and fx[0]['mag'] * max(1, fx[0]['dur']) >= 20:   # MODEL: under 20 points in total is food (an ALCH record too), not a potion a follower is handed
            pots.setdefault(str(fx[0]['av']), []).append([round(fx[0]['mag'], 1), fx[0]['dur']])
    for k in pots: pots[k] = ladder(pots[k], lambda x: x[0] * max(1, x[1]), 10)

    frace = [dict(edid=r['edid'], hp=r['hp'], mp=r['mp'], sp=r['sp'], hpR=r['hpRegen'], mpR=r['mpRegen'], spR=r['spRegen'], unarmed=r['unarmedDmg'], run=r['run'], mass=r['mass'],
                  boosts=r.get('boosts', [])) for r in races if r and r['playable'] and r['hp'] > 0 and 'Child' not in r['edid'] and 'Vampire' not in r['edid']]
    # batch 3 sanity cells (extract_world.py --named): each named follower's spec at four levels (a pcMult record scales with the player);
    # TEST INPUT ONLY, read by the sim's --named-follower, never logic. Absent when the extract named nobody (the file is unchanged then).
    named = {}
    for lab, ref in (W.get('named') or {}).items():
        if ref and ref[0] == 'n': named[lab] = {str(L): build_spec(ref[1], L) for L in (10, 20, 30, 40)}
    out = dict(list=W['list'], gmst={k: v for k, v in sorted(gm.items()) if isinstance(v, (int, float))}, specs=specs, encounters=encounters, buckets=BUCKETS,
               follower=dict(races=frace, classes=fclass, weapons=wl, armor=al, arrows=arrows, bolts=bolts, perks=ptab, potions=pots),
               spells=[s for s in L.get('spells', [])], scrolls=[s for s in L.get('scrolls', [])], foeSpells=fspells, potionsRaw=len(W.get('potions', [])), stats=stats)
    if named: out['named'] = named
    # WHAT A SUMMON SPELL SUMMONS: effect 'summon' = one index into summonSpecs per bucket (the caster's level picks the bucket, a PC level mult actor levels with the CASTER). Their own table, so the
    # foes' role picks read the specs they always did. Built last: no earlier draw moves. A taught spell's spawn comes from the world extract by the spell's key.
    pool = out['spells']; fx = W.get('spellFx') or {}; nfx = 0
    for s in pool:
        for i, r in fx.get(s.get('key', ''), {}).items():
            if int(i) >= len(s['effects']): continue
            e = s['effects'][int(i)]; nfx += 1
            if 'summon' in r: e['summon'] = r['summon']
            if r.get('hazard') and hazard_of(r): e['hazard'] = hazard_of(r)
    pb = W.get('spellPlaced')
    if not pb: sys.exit('%s.world.json holds no spellPlaced: it was extracted before placed-spells L1, run extract_world.py again' % a.name)
    for s in pool + out['scrolls']: s['placed'] = pb[s['key']]   # a taught spell and a scroll: by the record's key (every one has an EFID, or extract.py left it out)
    out['placedSchema'] = 2   # 2 = hostImpact / hostPayload (review F4)
    if CP:
        out['costSchema'] = 2   # SG-3. 1 = specs' costPerk (what an actor's own perks make of each of his spells' cost); 2 = and follower.perks.spellCostNovice, spells' novicePerk
        for s in pool:   # a taught spell that names a school's novice mastery perk: that school's AV
            if MASTERY.get(CP['key'].get(s['key'], 0), (0, -1))[1] == 0: s['novicePerk'] = MASTERY[CP['key'][s['key']]][0]
        stats['novicePerkSpells'] = sum(1 for s in pool if 'novicePerk' in s)
    ss_ix = {}; sspecs = []; memo = {}; summon_worn = []

    def summon_specs(ref):
        k = tuple(ref)
        if k not in memo:
            memo[k] = []
            row = []
            for b in BUCKETS:
                ni = pick_actor(ref, b); si = build_spec(ni, b) if ni is not None else -1
                if si < 0: row = None; break
                key = json.dumps({k: v for k, v in specs[si].items() if k != 'costPerk'}, sort_keys=True)
                if key not in ss_ix: ss_ix[key] = len(sspecs); sspecs.append(specs[si]); summon_worn.append(foe_worn[si])
                row.append(ss_ix[key])
            memo[k] = row
        return memo[k]
    nspec = len(specs); nsum = nsumok = 0; done = 0
    def resolve(rows_):
        nonlocal nsum, nsumok
        for s in rows_:
            for e in s['effects']:
                if 'summon' in e: nsum += 1; e['summon'] = summon_specs(e['summon']); nsumok += bool(e['summon'])
    resolve(pool)
    while done < len(fspells):   # a summoned caster's own spells join fspells meanwhile
        batch = fspells[done:]; done += len(batch); resolve(batch)
    del specs[nspec:]
    out['summonSpecs'] = sspecs
    print('   summon effects %d, with a resolved actor %d, summonSpecs %d, taught effects that spawn something %d' % (nsum, nsumok, len(sspecs), nfx))
    path = cache + a.name + '.sim.json'
    with open(path, 'w') as f: json.dump(out, f, separators=(',', ':'))
    print(path, 'specs', len(specs), 'encounters', len(encounters), 'spells', len(out['spells']), 'MB %.1f' % (os.path.getsize(path) / 1e6))
    print('  ', stats)
    print('   follower classes:', {k: (v['edid'] if v else None) for k, v in fclass.items()}, 'weapon ladders:', {k: len(v) for k, v in wl.items()},
          'perk tables:', {k: {kk: vv if isinstance(vv, float) else len(vv) for kk, vv in v.items()} for k, v in ptab.items()})
    print('   stealth perks:', json.dumps(stab)[:900])
    if 'gear' not in W:
        print('   no gear file: %s.world.json was extracted before the gear rows, run extract_world.py again' % a.name); return
    slots = gear_table(W['gear']); path = cache + a.name + '.gear.json'; odd = outliers(W['gear'])
    for g in W['gear']:
        for x in g['fx']: fx_av[x['id']] = [x['archetype'], x['av'], x['av2']]
    people = [n for n in npcs if n and n['race'] >= 0 and races[n['race']] and races[n['race']]['playable']]; held = {}
    for n in people:
        for pi in set(n['perks']): held[pi] = held.get(pi, 0) + 1
    follower_reads = [r for pi, rs in sorted(perk_reads.items()) if held.get(pi, 0) >= FOLLOWER_HOLDS * max(1, len(people)) for r in rs]
    # a row names its spec, so a reader can tell a file that belongs to another world file
    worn = lambda table, rows: [dict(spec=i, name=table[i]['name'], level=table[i]['level'], **r) for i, r in rows if r['fx']]
    out_worn = worn(specs, sorted((i, r) for i, r in foe_worn.items() if i < nspec)); out_summon = worn(sspecs, enumerate(summon_worn))
    used = {f['id'] for rows in slots for r in rows for f in r['fx']} | {f['id'] for r in out_worn + out_summon for f in r['fx']}
    with open(path, 'w') as f:
        json.dump(dict(list=W['list'], schema=GEAR_SCHEMA, slots=slots, av={k: v for k, v in fx_av.items() if k in used}, readers=readers, followerReads=follower_reads,
                       specs=nspec, worn=out_worn, summonWorn=out_summon), f, separators=(',', ':'), sort_keys=True)
    fx = [f for rows in slots for r in rows for f in r['fx']]
    print(path, 'rows per slot', [len(s) for s in slots], 'of', len(W['gear']), 'reached; effects %d, Other %d, conditioned %d, most on one piece %d; MB %.2f'
          % (len(fx), sum(f['kind'] == 'Other' for f in fx), sum('cond' in f for f in fx), max([len(r['fx']) for s in slots for r in s] or [0]), os.path.getsize(path) / 1e6))
    print('   left out as outliers:', sorted((gear_slot(g), g['ar']) for g in W['gear'] if g['id'] in odd), ' reader rows', len(readers), ' a follower holds', len(follower_reads), 'of them')
    print('   foes with worn enchantments: %d of %d specs, %d effects (%d merged actors wear something else), summoned %d of %d' % (len(out_worn), nspec, sum(len(r['fx']) for r in out_worn), wstats['merged'], len(out_summon), len(sspecs)))


if __name__ == '__main__':
    main()
