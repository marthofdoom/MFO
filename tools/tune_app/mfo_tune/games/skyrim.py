"""The Skyrim profile: MFO's followers and classes, where its rounds and live table are, and the command of a round."""
import json
import os
import re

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

    # THE ONE SETTING for every Start of a round: the new method is being built. A later slice sets this True.
    sim_ready = False
    sim_not_ready = "Not ready yet: the simulator is still being matched to the game."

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
        Follower("potions", "Gear value", "extra", "what potions and gear are worth", manifest="worth"),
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
             "globals": "Trying the shared values", "gap": "Looking for what is still missed"}

    acts = {"attack": "attacks", "power_attack": "uses a power attack", "taunt": "taunts", "sneak": "sneaks", "flee": "runs away",
            "drink_health": "drinks a health potion", "drink_stamina": "drinks a stamina potion", "drink_magicka": "drinks a magicka potion",
            "equip": "swaps weapons", "cast_offense": "casts an attack spell", "cast_control": "casts a spell that holds a foe back",
            "cast_heal": "heals", "cast_buff": "casts a strengthening spell", "cast_summon": "summons", "cast_ward": "raises a ward",
            "use_scroll": "uses a scroll", "exploit": "goes after a weak point", "regroup": "goes back to the group", "give_ground": "gives ground",
            "block": "blocks", "bash": "bashes", "disengage": "breaks off a fight", "back_off": "backs away", "step": "steps aside",
            "drink_buff": "drinks a strengthening potion", "decast": "stops a spell early"}
    reasons = {"range": "how far away the foe is", "los": "whether he can see the foe", "threat": "how dangerous the foe is",
               "on_me": "whether he is being attacked", "on_player": "whether you are being attacked", "on_ally": "whether a friend is being attacked",
               "player_target": "who you are fighting", "current_target": "who he is already fighting", "finish": "a foe he can finish off",
               "affordable": "whether he has enough magicka or stamina", "mp_reserve": "keeping magicka in reserve", "cooldown": "how recently he did it",
               "variety": "not repeating himself", "self_hp": "his own health", "stamina": "his stamina", "stock": "how many potions he has left",
               "foe_count": "how many foes there are", "foes": "how many foes there are", "recipient_hp": "the health of the one to heal",
               "in_melee": "being in close combat", "ranged_dist": "distance, with a bow", "melee_dist": "distance, with a blade",
               "ammo": "arrows left", "need": "how much it is needed", "danger": "how much danger he is in", "damage": "the damage it does",
               "mortal_danger": "a risk of dying", "outnumbered": "being outnumbered", "foe_stronger": "a stronger foe",
               "foe_blocking": "a foe that is blocking", "player_dying": "you being near death"}


PROFILE = Skyrim()
