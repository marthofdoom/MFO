"""The Skyrim profile: MFO's followers and classes, where its rounds and live table are, and the command of a round."""
import json
import os
import re
import subprocess
import sys
import time

from .. import runreader

WORLDS = ["builtin", "LoreRim", "Tuxborn", "Vanilla"]   # "practise against": the standard set, or one list
WORLD_NAMES = {"": "The standard set of worlds", "builtin": "Only the plain practice world", "LoreRim": "My LoreRim list", "Tuxborn": "My Tuxborn list",
               "Vanilla": "Plain Skyrim"}


class Follower:
    """One line of the list. id = the game file its values live in (the live table's "file"). kind: basic | class | extra."""

    def __init__(self, id, name, group, note="", manifest="", why_not=""):
        self.id, self.name, self.group, self.note, self.manifest, self.why_not = id, name, group, note, manifest, why_not


class Skyrim:
    key = "skyrim"
    name = "Skyrim"
    ready = True
    worlds = WORLDS
    world_names = WORLD_NAMES

    # WHICH ROUNDS MAY BE STARTED, one setting for each kind of round (held()). The gear value round is opened after a trial run by setting
    # gear_ready True; nothing else has to change.
    gear_ready = True
    gear_not_ready = "Not ready yet: one short trial run of this round has to go well first."
    loot_ready = False
    loot_not_ready = "Not ready yet: looting in the practice worlds is still being matched to the game."
    fights_ready = False
    fights_not_ready = "Not ready yet: followers must first see real walls and rocks in the practice fights."

    def held(self, ids):
        """Why a round for these lines is held back, or ''. (Town visits are never offered: their line says why.)"""
        if ids == [self.card_id]:
            return "" if self.gear_ready else self.gear_not_ready
        if ids == ["looting"]:
            return "" if self.loot_ready else self.loot_not_ready
        return "" if self.fights_ready else self.fights_not_ready

    groups = [("basic", "Basic followers", "the first round"), ("class", "Classes", ""), ("extra", "Everything else", "")]
    first_round = ["shared", "ranged-off", "melee-off", "mage-off"]

    # THE ONE SETTING for Default (the values every follower shares): a later slice builds the driver's stage and sets this True.
    shared_ready = False
    shared_not_ready = "The values every follower shares cannot be tuned on their own yet: the simulator can try them, but nothing it finds can be kept."
    class_round_base = ["melee", "ranged", "mage"]   # the driver searches these three before any other row (tune_driver.py stage_classes)

    @property
    def basics(self):
        return [Follower("shared", "Default", "basic", "used when nothing else fits", why_not="" if self.shared_ready else self.shared_not_ready),
                Follower("ranged-off", "Ranged", "basic"),
                Follower("melee-off", "Melee", "basic"),
                Follower("mage-off", "Mage", "basic")]

    def first_ids(self):
        """The lines of the first round that can be tuned today."""
        why = {f.id for f in self.basics if f.why_not}
        return [i for i in self.first_round if i not in why]

    def first_names(self):
        by = {f.id: f.name for f in self.basics}
        return ", ".join(by[i] for i in self.first_ids())

    extras = [
        Follower("looting", "Looting", "extra", "what to pick up and keep", manifest="loot"),
        Follower("town", "Town visits", "extra", why_not="Town visits cannot be practised yet, so there is nothing to tune."),
        Follower("potions", "Gear value", "extra", "what potions and gear are worth. Gear numbers wait for the next game version", manifest="worth"),
    ]

    # ---- paths ------------------------------------------------------------------------------------------------------------------------------

    def rounds_dir(self, s):
        return os.path.join(s["runs_root"], "rounds")

    def live_table(self, s):
        return os.path.join(s["runs_root"], "live", "table.json")

    def live_dir(self, s):
        return os.path.join(s["repo"], "tools", "iaus_sim", "live")

    def manifest_path(self, s, name):
        return os.path.join(s["repo"], "tools", "iaus_sim", "rounds", name + ".json")

    # what decides how followers fight: a change to these files after a round means its values need a retune (board.RulesClock)
    rule_paths = ["native/iaus", "native/classes/ClassTable.cpp", "native/classes/Classes.h"]
    # the computer-wide hand pause of the run-idler, when it is installed (read only; live/playpause.py reads the same file)
    pause_all_file = "/mnt/gaming/modlists/Projects/_tools/game-pause/PAUSE"

    # ---- the list --------------------------------------------------------------------------------------------------------------------------

    def classes(self, s):
        """The classes of the class table (native/classes/ClassTable.cpp), tiers 1 to 3 (the game lets a player pick no higher). A class whose
        default rows still hold a Todo is not finished: the game greys it out, so it is Not ready here."""
        try:
            with open(os.path.join(s["repo"], "native", "classes", "ClassTable.cpp"), encoding="utf-8") as f:
                text = f.read()
        except OSError:
            return []
        todo = {m.group(1) for m in re.finditer(r"constexpr DefaultGambit (k\w+G)\[\] = \{(.*?)\};", text, re.S) if re.search(r"\bTodo\(", m.group(2))}
        out = []
        for m in re.finditer(r'Mk\(Id::\w+,\s*"([a-z-]+)",\s*"([^"]+)",\s*(\d),.*?\b(k\w+G),\s*"passive\.', text):
            slug, name, tier, rows = m.group(1), m.group(2), int(m.group(3)), m.group(4)
            if tier > 3:
                continue
            why = "%s is not finished: one of its abilities is still being made. It can be tuned once that is done." % name if rows in todo else ""
            out.append(Follower(slug, name + " class" if tier == 1 else name, "class", "one ability is still being made" if why else "", why_not=why))
        return out

    def followers(self, s):
        return self.basics + self.classes(s) + self.extras

    def tier3(self, s, slug):
        try:
            with open(os.path.join(s["repo"], "native", "classes", "ClassTable.cpp"), encoding="utf-8") as f:
                return bool(re.search(r'Mk\(Id::\w+,\s*"%s",\s*"[^"]+",\s*3,' % re.escape(slug), f.read()))
        except OSError:
            return False

    # ---- the command of a round ------------------------------------------------------------------------------------------------------------

    def manifest(self, s, ids, world="", quick=False):
        """-> the round manifest (live/run_round.py --round <file>) that tunes these lines, or raises ValueError with a plain reason. The round
        is run with --no-generate, so nothing reaches the live table until "Use this version"."""
        fs = {f.id: f for f in self.followers(s)}
        picked = [fs[i] for i in ids]
        named = [f.manifest for f in picked if f.manifest]
        if named:
            with open(self.manifest_path(s, named[0])) as fh:
                m = json.load(fh)
            m.pop("blocked", None)
            return m
        shared = "shared" in ids
        if shared and not self.shared_ready:
            raise ValueError(self.shared_not_ready)
        slugs = [i for i in ids if i != "shared"]
        if not slugs:
            raise ValueError("Default is tuned as part of the first round.")
        # a class round searches the three T1 class rows first (they are its companions); the classless followers need only the live table's
        searched = slugs
        if any(f.group == "class" for f in picked):
            searched = self.class_round_base + [x for x in slugs if x not in self.class_round_base]
        stages = "prep,classes,edge,follow,%sjoint,recalib,summary" % ("globals," if shared else "")
        args = ["--followup", "--cells", "all" if any(self.tier3(s, x) for x in slugs) else "15", "--oracle-gate", "--classes", ",".join(searched),
                "--stages", stages]
        args += ["--ship", "game"]   # only fights played as the game ships them may go into the game (the driver refuses otherwise)
        if world and world != "builtin":
            args += ["--worlds", world, "--train-world", world]
        else:
            args += ["--worlds", world or ",".join(WORLDS)]
        return {"name": "app-" + "-".join(slugs)[:40], "driver_args": args, "needs": [], "ships": searched + (["shared"] if shared else []), "gate": "the joint gate and the oracle gate"}

    # ---- plain words ------------------------------------------------------------------------------------------------------------------------

    steps = {"prep": "Getting the practice worlds ready", "classes": "Trying small changes, keeping the ones that win more",
             "edge": "Looking further where a change was still gaining", "follow": "Comparing with the best possible play",
             "joint": "Checking the winners together, in fights they have never seen", "recalib": "Checking potion use again",
             "summary": "Writing up what changed", "worth": "Weighing what potions and gear are worth", "loot": "Practising looting",
             "globals": "Trying the shared values", "gap": "Looking for what is still missed", "gear": "Measuring what gear is worth"}

    acts = {"attack": "attacks", "power_attack": "uses a power attack", "taunt": "taunts", "sneak": "sneaks", "flee": "runs away",
            "drink_health": "drinks a health potion", "drink_stamina": "drinks a stamina potion", "drink_magicka": "drinks a magicka potion",
            "equip": "swaps weapons", "cast_offense": "casts an attack spell", "cast_control": "casts a spell that holds a foe back",
            "cast_heal": "heals", "cast_buff": "casts a strengthening spell", "cast_summon": "summons", "cast_ward": "raises a ward",
            "use_scroll": "uses a scroll", "exploit": "goes after a weak point", "regroup": "goes back to the group", "give_ground": "gives ground",
            "block": "blocks", "bash": "bashes", "disengage": "breaks off a fight", "back_off": "backs away", "step": "steps aside",
            "drink_buff": "drinks a strengthening potion", "decast": "stops a spell early",
            "sidestep": "steps out of a foe's way and keeps shooting"}
    reasons = {"range": "how far away the foe is", "los": "whether he can see the foe", "threat": "how dangerous the foe is",
               "on_me": "whether he is being attacked", "on_player_retired": "an old setting that looks at nobody", "on_companion": "whether a companion is being attacked",
               "companion_target": "who a companion is fighting", "current_target": "who he is already fighting", "finish": "a foe he can finish off",
               "affordable": "whether he has enough magicka or stamina", "mp_reserve": "keeping magicka in reserve", "cooldown": "how recently he did it",
               "variety": "not repeating himself", "self_hp": "his own health", "stamina": "his stamina", "stock": "how many potions he has left",
               "foe_count": "how many foes there are", "foes": "how many foes there are", "recipient_hp": "the health of the one to heal",
               "in_melee": "being in close combat", "ranged_dist": "distance, with a bow", "melee_dist": "distance, with a blade",
               "ammo": "arrows left", "need": "how much it is needed", "danger": "how much danger he is in", "damage": "the damage it does",
               "mortal_danger": "a risk of dying", "outnumbered": "being outnumbered", "foe_stronger": "a stronger foe",
               "foe_blocking": "a foe that is blocking", "player_dying": "you being near death",
               "sidestep_strike": "how soon the foe's blade can hit him", "sidestep_room": "how much room there is beside him", "sidestep_hp": "his own health",
               "sidestep_shot": "how many shots the foe still needs", "sidestep_swing": "how soon a blow already on its way hits him", "sidestep_foes": "how many foes are about to hurt him",
               "sidestep_friend": "a friend near the foe", "sidestep_missed": "whether his last side step helped",
               "sidestep_aim": "how soon an arrow or a spell hits him", "sidestep_follow": "how far the foe's blow can follow him"}

    # one line for each potion rule a round searches (native/iaus/kernel/KWorth.h WorthTable; the driver's WORTH_KNOBS); results.sentence reads it
    potion_rules = {"ratioCap": "How much stronger than him a foe must be to count in full", "pressureFull": "How much opposition makes a hard fight",
                    "dangerSpan": "How far from empty he starts to think of a potion", "hurtWeight": "How much being a little hurt counts in a fight",
                    "magickaWinLine": "How low a caster's magicka is before he must drink to fight on",
                    "staminaWinLine": "How low a melee fighter's stamina is before he must drink to fight on",
                    "winNeed": "How urgent a potion is when he cannot win without it", "ttlFloorSec": "How close to death makes a health potion a must",
                    "ttlSpanSec": "How early, before death is near, he starts to want a health potion",
                    "wealthFrac": "How much of his gold one potion may cost before it feels dear", "wealthFloor": "The price a poor follower finds dear",
                    "costWeight": "How much a potion's price holds him back", "scarcityRate": "How freely he uses a potion he has many of",
                    "restoreCostScale": "How much the price holds him back from a potion that restores",
                    "restoreUseWeight": "How much running low alone makes him want to restore",
                    "floor": "How worthwhile a potion must be before he uses it", "foodMinGain": "How much a food must restore for him to eat it for that"}

    # ---- the Gear value card ------------------------------------------------------------------------------------------------------------------
    # The one line with a page of its own (ui/home.py): its parts, its time and its result, all in plain words. The numbers are read from what
    # tools/iaus_sim/gear_round.py writes; a field that is not there (an older round) is left out, never guessed.

    card_id = "potions"
    card_about = ("Thousands of practice fights find out how much each kind of bonus on gear counts when a follower "
                  "picks what to wear, and what potions are worth. One table serves all your followers.")
    card_pause = ("A round you start pauses while a game is running and goes on by itself about a minute after you close the game. You can "
                  "switch that off while it runs.")
    card_parts = (("gear", "Gear numbers", ("gear",), "how much each kind of bonus on a piece of gear counts"),
                  ("potions", "Potions", ("worth", "joint", "recalib"), "what a potion is worth, checked in fights"),
                  ("summary", "Summary", ("summary",), "the result, written up for you"))
    card_doing = {"prep": "Getting the practice worlds ready", "gear": "Fighting with one piece of gear changed at a time",
                  "worth": "Trying other potion rules", "joint": "Checking the winners in fights they have never seen",
                  "recalib": "Checking potion use again", "summary": "Writing it up"}
    # the gear table's rows (native/iaus/kernel/KGear.h GearTuning) as a player knows them
    gear_rows = {"unitHealth": "Extra health", "unitStamina": "Extra stamina", "unitMagicka": "Extra magicka",
                 "unitHealRate": "Health that comes back each second", "unitStaminaRate": "Stamina that comes back each second",
                 "unitMagickaRate": "Magicka that comes back each second", "unitHealRateMult": "Faster health recovery",
                 "unitStaminaRateMult": "Faster stamina recovery", "unitMagickaRateMult": "Faster magicka recovery",
                 "unitSchoolCost": "Cheaper spells", "unitSchoolPower": "Stronger spells", "unitSkill": "Better fighting and magic skills",
                 "unitResistElement": "Resisting fire, frost and shock", "unitResistMagic": "Resisting magic", "unitResistPoison": "Resisting poison",
                 "unitArmorRating": "Armor added by an enchantment", "armorWeight": "The armor of the piece itself"}
    gear_unmeasured = ("Not measured, because no practice fight can show it: carrying weight, skills outside fighting, resisting disease, and "
                       "how much more a caster's own bonuses count.")
    gear_passed = "Waits for the next game version"   # the part's state when its numbers passed
    gear_waits = "Your game does not read gear numbers yet. They wait for the next game version."

    def estimate(self, s):
        """The driver's own cost estimate of the round (gear_round.estimate_lines, what --estimate prints), before any simulator is built.
        -> runreader.estimates(), or None when the driver cannot be asked."""
        sim = os.path.join(s["repo"], "tools", "iaus_sim")
        try:
            files = [self.manifest_path(s, "worth")] + [os.path.join(sim, n) for n in ("tune_driver.py", "gear_round.py", "ship_config.py")]
            key = tuple((f, os.path.getmtime(f)) for f in files)
            if key not in _ESTIMATES:
                with open(files[0]) as f:
                    args = json.load(f)["driver_args"]
                p = subprocess.run([sys.executable, "-c", _ESTIMATE, sim, json.dumps(args)], capture_output=True, text=True, timeout=60,
                                   env=dict(os.environ, PYTHONDONTWRITEBYTECODE="1"))
                got = runreader.estimates(p.stdout.splitlines())
                _ESTIMATES[key] = got if p.returncode == 0 and got["hours75"] is not None else None
            return _ESTIMATES[key]
        except (OSError, ValueError, KeyError, subprocess.SubprocessError):
            return None

    def card_progress(self, entries, summary, cores, paused=(), now=None, ran_secs=0):
        """The running (or cut off) round: {"parts": [{key, name, about, state, detail}], "fraction", "left" (seconds or None), "why"}. The gear
        part's time is the stage's own; the rest is the driver's CPU hours over the cores the round may use, less what the part has already run,
        in this attempt and the ones before. why, when no time is left to show: "redo" (a continued round is still going over finished work),
        "over" (the estimate is used up) or "". ran_secs: what the runner counted over all attempts (round-status.json run_seconds)."""
        now = now or time.time()
        start = runreader.last_start(entries)
        since = start["t"] if start else 0
        paused = runreader.live_pauses(paused, since)
        ends = {e["stage"]: e["t"] for e in entries if e["t"] >= since and e["kind"] == "stage" and "secs" in e}
        stages = [x for x in ["prep"] + [y for p in self.card_parts for y in p[2]] if x != "summary"]
        current = next((x for x in stages if x not in ends), "summary")
        cpu = runreader.estimates([e["msg"] for e in entries if e["t"] >= since])["cpu"]
        nothing_kept = _stage(summary, "worth").get("kept") == [] and "worth" in ends
        if nothing_kept:
            cpu = dict(cpu, joint=0.0, recalib=0.0)
        bar = runreader.gear_progress(entries, since)
        secs = lambda names: sum(cpu.get(x, 0.0) for x in names) * 3600.0 / max(1, cores)
        spent = lambda a, b: max(0.0, b - a - runreader.paused_within(paused, a, b))
        ran = lambda a: spent(a, now)
        runs, other, had = runreader.attempts(entries), 0.0, 0.0   # the earlier attempts' seconds before the potion part, and in it
        for run in runs[:-1]:
            at = next((e["t"] for e in run if e["kind"] == "stage" and e.get("stage") == "gear" and "secs" in e), None)
            other += spent(run[0]["t"], at or run[-1]["t"])
            had += spent(at, run[-1]["t"]) if at else 0.0
        redo, over = runreader.redoing(entries), False
        parts, left, done, total = [], 0.0, 0.0, secs(stages)
        for key, name, mine, about in self.card_parts:
            all_of = [x for x in mine if x != "summary"]
            working = current in mine or (key == "gear" and current == "prep")
            if key != "summary" and all(x in ends for x in mine):
                state, detail = "Done", ""
                done += secs(mine) + (secs(["prep"]) if key == "gear" else 0)
            elif not working:
                state, detail = "Waiting", ""
                left = None if left is None or (all_of and not secs(all_of)) else left + secs(all_of)
            else:
                state, detail, own = "Working", self.card_doing.get(current, "Working"), None
                if current == "gear" and bar:
                    own = bar["left"]
                    detail = "%s. %d%% of this part." % (detail, bar["percent"])
                    done += secs(["prep"]) + secs(["gear"]) * bar["percent"] / 100.0
                elif current in ("prep", "gear"):
                    want, used = secs(["prep", "gear"]), ran(since)
                    own, over = (want - used, False) if want > used else (None, True)
                    detail += "."
                    done += min(used, 0.9 * want)
                elif key == "potions":
                    want, used = secs(mine), had + ran(ends.get("gear", since))
                    if len(runs) > 1 and ran_secs:    # the hours an attempt ran without logging (the last checks) are only in the runner's count
                        used = max(used, ran_secs - other - spent(since, ends.get("gear", since)))
                    own = 0.0 if nothing_kept else want - used if want > used else None
                    over = own is None
                    detail += "."
                    done += min(used, 0.9 * want)
                else:
                    own, detail = 0.0, detail + "."
                if redo and key != "summary":
                    own, over, detail = None, False, "Going over finished work, then on where it was."
                left = None if left is None or own is None else left + own
            parts.append({"key": key, "name": name, "about": about, "state": state, "detail": detail,
                          "left": own if working and key == "gear" else None})
        if all(p["state"] != "Working" for p in parts):
            left = None
        why = "redo" if redo and left is None else "over" if over and left is None else ""
        return {"parts": parts, "fraction": min(1.0, done / total) if total else 0.0, "left": left, "why": why}

    def card_report(self, summary, value):
        """A finished round's summary.json in plain words. value(spec, old) -> one sentence about a changed potion value.
        -> {"parts", "notes", "gear", "rows": [(name, before, after, why)], "mage": [...], "potions", "values": [...]}"""
        g, w = _stage(summary, "gear"), _stage(summary, "worth")
        cfg, ship = summary.get("config") or {}, summary.get("ship") or {}
        notes = []   # why this round's numbers do not count
        if cfg.get("smoke"):
            notes.append("This was a quick trial. Its numbers are not results.")
        if (ship.get("gear") or {}).get("report_only"):
            notes.append("This round played a changed game, so it is only a report. Nothing from it can be used.")
        rows, gear, gear_state = self._gear_report(g)
        # "before and after" reads as a gain, so only for numbers that count
        said = ("%s: %.1f%% of a fight before, %.1f%% after." if gear_state == self.gear_passed and not notes else
                "%s: %.1f%% of a fight with today's gear choice, %.1f%% with the numbers that were tried. Those are not used.")
        mage = [said % (WORLD_NAMES.get(k, k), v["shipped"], v["fitted"])
                for k, v in sorted((g.get("mage_dry") or {}).items()) if "shipped" in v and "fitted" in v]
        kept = [x for x in w.get("kept") or [] if x.startswith("worth.")]
        passed = [x for x in ship.get("sets") or [] if x.startswith("worth.")]
        old = {"worth." + str(r.get("knob", "")).replace("worth.", ""): r.get("shipped") for r in w.get("rows") or []}
        if not w:
            potions, state = "Potions were not part of this round.", "Not in this round"
        elif not kept:
            potions, state = "No other potion rule did better than today's.", "Nothing better found"
        elif not passed:
            potions, state = "Some potion rules looked better, but they did not pass the final checks. None of them can be used.", "Did not pass the checks"
        else:
            potions, state = "These passed the checks and can go into your game.", "Passed"
        states = {"gear": gear_state, "potions": state, "summary": "Written"}
        if notes:    # a trial or a report: nothing below may read as a result that counts
            states.update(gear="Trial only", potions="Trial only")
            gear = "These are trial numbers, to show that the round runs from start to end."
            potions = "Trial only. No potion rule from this round can be used."
        return {"parts": [{"key": k, "name": n, "about": a, "state": states[k], "detail": ""} for k, n, _, a in self.card_parts],
                "notes": notes, "gear": gear, "rows": rows, "mage": mage, "potions": potions,
                "values": [value(x, old.get(x.split("=", 1)[0])) for x in (passed or kept)]}

    def _gear_report(self, g):
        """stages.gear -> (rows, one sentence, the part's state)."""
        if not g:
            return [], "Gear was not part of this round.", "Not in this round"
        if not g.get("complete"):
            return [], "The gear numbers were not finished.", "Not finished"
        fitted = g.get("goes_on") == "fitted"
        gate = g.get("gate") if isinstance(g.get("gate"), dict) else {}
        alone = "alone has a signal" in str(g.get("why_default", ""))
        rows = []
        for key, row in (g.get("rows") or {}).items():
            before, verdict, why = _number(row.get("default")), row.get("verdict"), str(row.get("why", ""))
            if verdict == "held":
                after, note = "held at %s" % before, next((t for n, t in _HELD if n in why), "Held by a rule of the round.")
            elif verdict != "signal" and "cannot be told apart" in why:
                after, note = "not separated", ("Two kinds of bonus could not be separated: on the gear tried, this one only ever came together "
                                                "with another.")
            elif verdict != "signal":
                after, note = "no clear effect", "No gear tried here has it." if why == "no measured piece moves it" else ""
            elif fitted:
                after, note = _number(row.get("fitted")), ""
            else:
                after = "stays %s" % before
                note = ("Only this one showed an effect, so there is nothing to weigh it against." if alone
                        else "It showed an effect, but the new numbers did not win more than the old ones.")
            rows.append((self.gear_rows.get(key, "Another kind of bonus"), before, after, note))
        if "signal" in g and not g["signal"] and str(g.get("verdict", "")).startswith("NOTHING"):
            return rows, "No kind of bonus made a clear difference in these fights.", "No clear effect found"
        if gate.get("ok") is False:
            return rows, "The gear numbers did not pass their final checks, so they will not be used.", "Did not pass the checks"
        if gate.get("ok") is not True or g.get("goes_on") not in ("fitted", "default weights"):
            return rows, "The checks of the gear numbers were not recorded, so they do not count as passed.", "Not recorded"
        said = ("The new gear numbers passed their checks. " if fitted else
                "The fights did not show better numbers than the starting ones, so the starting ones stand. ")
        return rows, said + self.gear_waits, self.gear_passed


def _stage(summary, name):
    got = (summary.get("stages") or {}).get(name)
    return got if isinstance(got, dict) else {}


def _number(v):
    return "%.3g" % v if isinstance(v, (int, float)) else "not recorded"


# why a row is held (gear_round.py verdicts, blocking_holds, make_table) -> what that means
_HELD = (("measured as harmful", "It seemed to make him worse, which points to a fault more than a fact."),
         ("helps one follower and harms another", "It helped one kind of follower and hurt another, and there is only one table."),
         ("depends on the blocking model", "The answer changes with how blocking is practised, so it cannot be trusted."),
         ("its ratio to", "What was measured is lower than the lowest number the game allows."))

_ESTIMATES = {}
# run in its own process: the driver's module keeps its state in globals
_ESTIMATE = """
import argparse, json, sys
sys.path.insert(0, sys.argv[1])
import tune_driver as T
a = json.loads(sys.argv[2])
arg = lambda n: a[a.index(n) + 1]
T.A = argparse.Namespace(smoke=False, worlds=arg("--worlds").split(","), classes=None, for_class=None)
print("\\n".join(T.gear_round.estimate_lines(T, arg("--stages").split(","))))
"""


PROFILE = Skyrim()
