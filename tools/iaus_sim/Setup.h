#pragma once
// iaus_sim/Setup.h -- who is in a fight: the class cells, the party, the foes from the list's real encounters
// (or the fixture groups), and the relative-strength brackets. HOST-ONLY.
#include "iaus_sim/Table.h"
#include "iaus_sim/GearFacts.h"
#include "iaus/ClassCurves.h"

namespace Sim {

    // ── a class cell: the gate the generator reads, the kit the class may carry, its I8 profile ──────────
    struct SimClass {
        std::string name;
        std::string line = "Melee";   // the class table's line: Melee / Ranged / Mage / Hybrid
        Cls   fam = Cls::Melee;
        ClassGate gate;
        KitChoice kit;
        Profile profile;
        int   tier = 1;
        bool  planned = false;
        bool  choosable = true;   // sim batch T2 item C: Classes::Choosable (tier cap + Finished). Not choosable = not a cell of any run without --unfinished (sim.cpp RunsAsCell)
        bool shortLeash = false;   // Flag::kShortLeash (the wall classes)
        std::vector<GRow> rows;  // the class's default gambit rows (table mode); applied = false for T1 rows kept as data
        std::string package = "current", defaults = "current";   // ids of the package / default rows in use (results file)
        std::string playstyle;   // the human expert playstyle the oracle and the personality metric are measured against
        // class traits the world applies (RealClasses.cpp: the table's flags, plus the passives the class cards rule on stealth)
        bool  sneakAlways = false, flank = false, cloak = false, nearPlayer = false, pureMage = false;
        int   entryOdds = 0, goIn = 0, partyPct = 0;   // the free stealth entry is 1 fight in entryOdds (card C13)
        float sneakAtkClass = 1.0f, noiseClass = 1.0f;
        unsigned forbid = 0;                 // Playstyles.h: the class's oracle constraint bits
        std::vector<std::string> ensure;     // the spells its own default rows name (Load.h SpellIs tokens): a Conjurer knows a summon
        // T2 batch S (RealClasses.cpp fills them from the game's class table; section 31)
        float shareMax = -1.0f, shareMin = -1.0f;   // ClassDef::powerShareMax / powerShareMin (ch.18), -1 = not declared
        bool  leashScaled = false;                  // Flag::kShortLeash | kNearPlayer on a tier 2+ class: Classes::PackageLeashScale = fClassLeashMult (0.5)
        float avoidThreat = -1.0f;                  // MFO_GenerateESP.py CLS_AVOID_THREAT (Q-S-3, marth 11-12: Mercenary line 0.35 / 0.50 / 0.55, Thief 0.25, Master Thief 0.30, Knight line 0, else the vanilla 0.20; -1 = a fixture class, untouched): SETS every stance's Avoid Threat, the ranged stance +0.10
        float aversion = 0.0f;                      // apmf/AversionClaims.cpp: fAversionConjurer / fAversionHealer 0.25 for the EQUIPPED class (Q93, Q94; Dragonborn gives none: Q107)
        int   aimBudget = -1;                       // apmf/AimClaims.cpp: the ch.29 miss budget of a ranged class (Archer 5)
        int   csDisengage = -1;                     // the class STYLE's kDisengage offset (class_csty_params): -1 = as gate.disengage (a table class: the flag is both), 0 = none (a tree-OFF base cell: the gate opens Retreat, but there is no class and so no class style)
    };
    // THE ONE READER of a class whose job is protecting others (marth 11-29: "for certain classes the goal is to protect others and win"): the class table's
    // Flag::kShortLeash (the wall classes: Knight, Great Knight, Ebony Warrior) or Flag::kNearPlayer (the healers), as RealClasses.cpp copies them. To add a class,
    // give it one of those flags in native/classes/ClassTable.cpp. Nothing here names a class. Read by ModeGen.h (the acceptance's roles) and RandomFight below.
    [[nodiscard]] inline bool GenProtects(const SimClass& c) { return c.shortLeash || c.nearPlayer; }
    // --protector-fights on|off (the tune's follow-up round, iaus-sim-v4.md 25; default on, --utility v1 turns it off unless named): a protector's NATURAL fight
    // (RandomFight) always has someone to protect whom the foes go for: one other follower at least (a T1 mate, drawn from a stream of its own when the party draw
    // gave none), and every second foe opens on an ally (the other followers first, then the player) for 8 s. marth: "running knight or a support class in a
    // solo sim gives false results". off = main's natural fights, draw for draw.
    inline bool g_protectorFights = true;

    // --teach <token>: card "Teach Spells" (Board_Classes.cpp, batch I item 7). MODEL of its effect only: the subject of a casting class
    // also knows one spell of that token, drawn from the pool IAUS would weigh (an unweighable spell is never in the pool, so it cannot be taught).
    inline std::vector<std::string> g_teach;
    inline constexpr float kLeashBase = 2256.0f;   // the lab's leash (g_leashModel 0): Confidence::LeashRadius at mid confidence between 512 and 4000, for the whole fight. The game's own: World.h LeashOf

    inline ClassGate MkGate(bool treeOn, bool spells, bool power, bool taunt, bool dis, bool melee, bool bow, bool xbow, bool staff) {
        ClassGate g; g.resolved = true; g.treeOn = treeOn; g.strict = false; g.spellsOnClass = spells; g.scrollUser = spells; g.powerAttack = power;
        g.powerCooldownSec = 0.0f; g.taunt = taunt; g.disengage = dis; g.weaponMelee = melee; g.weaponBow = bow; g.weaponCrossbow = xbow; g.weaponStaff = staff; return g; }

    // The eight hand-written cells of sim v1 (kept so v1 baselines stay comparable): T1 tree ON, tree OFF (Q63 emulated), Knight, Evoker.
    inline std::vector<SimClass> LegacyClasses() {
        auto kit = [](bool oneH, bool dagger, bool bow, bool staff, bool shield, bool heavy, bool light) { KitChoice k; k.oneHand = oneH; k.dagger = dagger; k.bow = bow; k.staff = staff; k.shield = shield; k.heavy = heavy; k.light = light; return k; };
        std::vector<SimClass> v;
        auto add = [&](const char* n, Cls f, ClassGate g, KitChoice k, int tier) { SimClass c; c.name = n; c.fam = f; c.line = f == Cls::Melee ? "Melee" : f == Cls::Ranged ? "Ranged" : "Mage"; c.gate = g; c.kit = k; c.tier = tier; v.push_back(std::move(c)); };
        const KitChoice km = kit(true, false, false, false, false, true, false), kr = kit(false, true, true, false, false, false, true), kg = kit(false, true, false, true, false, false, false);
        add("melee", Cls::Melee, MkGate(true, false, false, false, false, true, true, true, true), km, 1);
        add("ranged", Cls::Ranged, MkGate(true, false, false, false, false, true, true, true, true), kr, 1);
        add("mage", Cls::Mage, MkGate(true, true, false, false, false, true, true, true, true), kg, 1);
        add("melee-off", Cls::Melee, MkGate(false, true, true, true, true, true, true, true, true), km, 1);
        add("ranged-off", Cls::Ranged, MkGate(false, true, true, true, true, true, true, true, true), kr, 1);
        add("mage-off", Cls::Mage, MkGate(false, true, true, true, true, true, true, true, true), kg, 1);
        add("knight-T2", Cls::Melee, MkGate(true, false, true, true, false, true, false, false, false), kit(true, false, false, false, true, true, false), 2);
        add("evoker-T2", Cls::Mage, MkGate(true, true, false, false, true, true, false, false, true), kg, 2);
        return v;
    }

    // The game's own 35 class rows (RealClasses.cpp, built from native/classes/ClassTable.cpp), then the 3 tree-OFF base cells
    // (melee-off / ranged-off / mage-off, line "Base", tier 1; indexes 35..37). mechProfiles: the I8 mechanical profile.
    std::vector<SimClass> RealClasses(bool mechProfiles);
    // Per-class curves (ruling Q-class-curves): the sim's OWN copy of iaus/ClassCurves.h's table, which RealClasses reads for every class's
    // Profile and edge constants. --curve edits it (ApplyCurveSpecs); untouched it is the shipped table, so scores are unchanged.
    inline MFO::Iaus::ClassCurves::Table g_curveTable = MFO::Iaus::ClassCurves::Defaults();
    inline std::vector<std::size_t> g_curveConsEdited;   // the Cons indexes a --curve spec overrode (sim.cpp refuses --opt c.N on one of them: the override is a COPY of the shared curve, the search would not move it)
    // The curve row of a tree-OFF base cell (melee-off / ranged-off / mage-off = ClassCurves::kBaseOffFirst + root), -1 for any other name.
    inline int BaseOffRow(const std::string& a_name) {
        static const char* const kOff[] = { "melee-off", "ranged-off", "mage-off" };
        for (std::size_t i = 0; i < 3; ++i) if (a_name == kOff[i]) return static_cast<int>(MFO::Iaus::ClassCurves::kBaseOffFirst + i);
        return -1;
    }
    // "<class slug>:<family>.<cons>.<a|b|floor|zeroAbove|zeroBelow>=<v>" or "<class slug>:scalar.<drinkHealthLine|touchSpentSec>=<v>".
    // <family> / <cons> are an index or a Name() (an index when several considerations share a display name). a_shared = the curve an
    // override starts from. False with a_err set on any bad token.
    // The potion-worth table (Oracle.h Utility): class cell -> worth rows. Built once before any fight (sim.cpp: PotionWorth.h for the
    // built-in world, or --potion-worth <file> for a list), read-only afterwards. g_forcePot: --potion-calib sets the subject's stock of one kind.
    inline std::map<std::string, PotWorth> g_potWorth;
    inline int g_forcePot[3] = { -1, -1, -1 };
    [[nodiscard]] inline const PotWorth* PotWorthFor(const std::string& cls) { const auto i = g_potWorth.find(cls); return i == g_potWorth.end() ? nullptr : &i->second; }
    bool ApplyCurveSpecs(const std::vector<std::string>& a_specs, const Tuning& a_shared, std::string& a_err);
    void PrintClassTable(const std::vector<SimClass>& v);

    struct Bracket { const char* name; float lo, hi; bool boss; };
    // natural = the list's encounters as placed, no filter. The others are strength-ratio bands (StrengthRatio below).
    inline constexpr Bracket kBrackets[] = { { "natural", 0.0f, 1e9f, false }, { "balanced", 0.6f, 1.25f, false }, { "weak", 0.0f, 0.6f, false }, { "strong1", 1.25f, 2.0f, false },
                                             { "strong2", 2.0f, 3.5f, false }, { "mixed-boss", 0.7f, 2.6f, true } };
    inline constexpr int kNB = 6;

    // ── strength estimate (for the brackets only): effective health and damage per second of one actor ──
    // The costs in here are the LAB's under every `costCurve`: which fights a band draws must not move with a cost fix.
    // The one exception is a foe's blow: under foeAttack=engine it takes what it takes in the fight (FoeAi.h FoeBlowSec), so that a band is not rated by blows he does not strike.
    struct Power { float hpEff = 1, dps = 1; };
    inline Power PowerOf(const Data& D, const ActorSpec& a, const std::vector<SimSpell>* own = nullptr) {
        Power p; const Rules& r = D.rules;
        p.hpEff = a.hp / std::max(0.15f, 1.0f - ArmorMitigation(r, a.ar, a.pieces));
        const float sw = g_foeAttack && a.attacks ? FoeBlowSec(r, a) : (!a.melee.Has() ? TM::swingCreature : a.melee.TwoH() ? TM::swing2H : TM::swing1H) / std::max(0.3f, a.melee.Has() ? a.melee.speed : 1.0f) + 0.5f;
        float dps = sw > 0.0f ? WeaponDamage(r, a, a.melee, false) / sw : 0.0f;
        if (a.ranged.Has()) dps = std::max(dps, WeaponDamage(r, a, a.ranged, false) / 2.6f);
        auto sp = [&](const SimSpell& s, float cost) { if (s.e.nature == Prune::Nature::Offense && cost <= a.mp) dps = std::max(dps, (s.dmg + s.dot * s.dotDur) / (s.castSec + TM::castRecover + 0.5f + s.recovery)); };
        for (int si : a.spells) sp(D.foeSpells[static_cast<std::size_t>(si)], D.foeSpells[static_cast<std::size_t>(si)].e.cost);
        if (own) for (const SimSpell& s : *own) sp(s, s.e.cost);
        p.dps = std::max(0.5f, dps);
        p.hpEff = static_cast<float>(static_cast<double>(p.hpEff) * a.strHp); p.dps = static_cast<float>(static_cast<double>(p.dps) * a.strDps);   // nor must they move with his clothes or his attribute split (Dress.h)
        return p;
    }
    // The last step of a build: his attribute split and his clothes (Dress.h). who: his place in the fight (0 the player, 1 the subject, 2 .. the others), a constant key of
    // its own beside the fight's seed, so no draw of the fight moves and every arm is offered the same pieces. named: his body is a record's.
    inline void DressBuild(const Data& D, FollowerBuild& fb, Cls fam, const KitChoice& kc, bool casts, std::uint64_t seed, int who, bool named = false, Dressed* out = nullptr) {
        const bool mate = who > 0 || g_playerFollower, split = g_hmsSplit && mate && !named, gear = g_gear && D.gear; if (!split && !gear) return;
        const std::vector<SimSpell>* own = casts && mate ? &fb.spells : nullptr; const Power p0 = PowerOf(D, fb.spec, own);
        if (split) { float pool[3] = { fb.spec.hp, fb.spec.mp, fb.spec.sp }; SplitHms(D, fb, fam, pool); fb.spec.hp = pool[0]; fb.spec.mp = pool[1]; fb.spec.sp = pool[2]; }
        if (gear) { Dressed own1; const bool note = g_gearFacts && who == 1; if (note && !out) out = &own1; Dress(D, fb, fam, kc, casts, GearMix(seed ^ GearMix(0x6EA2ULL + static_cast<std::uint64_t>(who))), who, named, out); if (note) NoteOutfit(D, *out, kc.heavy); }
        const Power p1 = PowerOf(D, fb.spec, own); fb.spec.strHp = static_cast<double>(p0.hpEff) / static_cast<double>(p1.hpEff); fb.spec.strDps = static_cast<double>(p0.dps) / static_cast<double>(p1.dps);
    }

    struct FightSpec {           // everything a fight is built from (the scenarios fill it by hand)
        const SimClass* cls = nullptr;
        int   level = 20, rank = 3;
        std::vector<const SimClass*> others;     // further IAUS followers
        Cls   playerFam = Cls::Melee;
        std::vector<std::pair<int, std::pair<float, float>>> foes;   // spec index, offset
        std::vector<std::shared_ptr<const ActorSpec>> customFoes;    // scenario-made specs (appended after foes)
        std::vector<std::string> foeTags;        // optional, parallel to foes then customFoes
        bool  interior = false;
        float foeDist = 1500, worn = 0;          // worn > 0: the party starts hurt (hp x U(1 - worn, 1), magicka likewise)
        bool  foesOnPlayer = false;              // scenario: every foe starts on the player
        std::uint64_t seed = 1;
        int   occluders = -1;                    // -1 = by interior
        std::vector<std::pair<double, std::shared_ptr<const ActorSpec>>> late;   // (seconds, spec): foes that join later
        std::vector<std::string> lateTags;
        float playerHp = 1, subjectHp = 1, subjectMp = 1;   // scenario start fractions
        static constexpr int kPlayerPotions = 4;            // the scripted player's bag
        int   playerPotions = kPlayerPotions; int subjectPotionsH = -1;  // -1 = the random kit
        // The rating battery (Rating.h): everything a fight draws that must NOT depend on the rated class.
        int   subjectPotionsM = -1, subjectPotionsS = -1, subjectArrows = -1;   // -1 = the random kit
        const SimClass* refCls = nullptr;                   // targetRatio is met against a REFERENCE party whose subject is this class (same level, same seed), so the foes' scale never reads the rated class
        std::uint64_t geoSeed = 0;                          // != 0: the second follower's build, the foes' places, the cover and the fight's opening random state come from this seed alone (0 = the fight's own stream, as always)
        float foeSpread = 250;
        std::vector<std::string> ensure, ensureOthers;      // spells the subject / the other followers must know (Load.h SpellIs)
        bool  onSubject = false;                            // every foe starts on the subject
        float targetRatio = 0;                              // > 0: the foes' health and damage are scaled so StrengthRatio lands here (a scenario must be winnable by good play on every list)
        float light = -1;                                   // stealth: the light on the party, 0 dark .. 1 daylight; < 0 = drawn (interior 0.15..0.6, outside day 0.9 / night 0.2)
        int   freeEntry = -1;                               // stealth: 1 = the subject's free stealth entry is this fight, 0 = it is not, -1 = rolled 1 in entryOdds
        // Scenario geometry: solid cover placed by hand, in the fight's own frame (u = units from the player toward the foes' centre,
        // v = units to the left of that line). Added to the random occluders (`occluders`).
        struct Cover { float u, v, r; }; std::vector<Cover> cover;
        // SIM V3 scenario geometry. ring > 0: the custom foes stand evenly on a circle of that radius AROUND THE SUBJECT (they come from every side).
        // perch >= 0: that custom foe stands on a ledge perchZ units up (height switch; not airborne, so the game's OutOfMeleeReach is false for it).
        float ring = 0; int perch = -1; float perchZ = 350;
        bool  engageOnSight = false;   // the fight models Harbinger's ch.21 entry (Fight::entryRoad): his first engine target is his Standing entry foe
        bool  onAllies = false;    // every second foe (the 2nd, 4th, ...) starts on an ally of the subject, the other followers first, then the player, for 8 s (g_protectorFights)
        int   onSubjectN = 0;      // the first N foes start on the subject and stay on him 8 s (the others follow foesOnPlayer): a fight on two fronts
        bool  perchPath = false;   // the ledge has a way up (a tower's stair): a blade that files the 128 approach on it paths there (World.h Brain, the climb MODEL)
        // SIM V4 (V4::env): the place. null = drawn from the run's pool by the fight's seed. envExact = the party stands at the place's first entry and the
        // foes at its first actor spawn point, whatever foeDist says (the hand-made scenario fixtures). envFoesAt >= 0: that spawn point instead.
        const SimEnv* env = nullptr; bool envExact = false; int envFoesAt = -1;
    };

    // TODAY'S PACKAGE: MFO's own three stance styles (MFO_GenerateESP.py make_csty, CSGD verbatim; CSCR from the vanilla style it
    // mirrors) with the class offsets of class_csty_params (kShortLeash: circle -0.10, fallback -0.15; kDisengage: fallback +0.15,
    // and, with the C8 road off, avoidThreat +0.20 outside the melee stance). No attack mix, no leash (card C8 adds them).
    inline void MfoPackage(const SimClass& sc, Ctl& c) {
        const float csgd[3][10] = { { 1.0f, 0.5f, 1.0f, 10.0f, 0.1f, 0.1f, 1.0f, 0.1f, 0.1f, 0.0f }, { 1.0f, 0.5f, 1.0f, 0.1f, 0.1f, 10.0f, 1.0f, 0.1f, 0.1f, 0.5f }, { 1.0f, 0.5f, 1.0f, 0.1f, 10.0f, 0.2f, 1.0f, 0.1f, 1.0f, 0.2f } };
        const float cscr[3][2] = { { 0.73f, 0.42f }, { 0.45f, 0.65f }, { 0.30f, 0.50f } };
        for (int s = 0; s < 3; ++s) { Style& y = c.pkg[s]; y = Style{}; y.off = csgd[s][0]; y.def = csgd[s][1]; y.groupOff = csgd[s][2]; y.wMelee = csgd[s][3]; y.wMagic = csgd[s][4]; y.wRanged = csgd[s][5]; y.wShout = csgd[s][6];
            y.wUnarmed = csgd[s][7]; y.wStaff = csgd[s][8]; y.avoidThreat = csgd[s][9]; y.circle = cscr[s][0]; y.fallback = cscr[s][1]; y.dueling = true;
            if (sc.shortLeash) { y.circle = std::max(0.0f, y.circle - 0.10f); y.fallback = std::max(0.0f, y.fallback - 0.15f); }
            if (sc.csDisengage >= 0 ? sc.csDisengage != 0 : sc.gate.disengage) { y.fallback = std::min(1.0f, y.fallback + 0.15f); if (s != 0 && !(g_t2.c8 && sc.avoidThreat >= 0.0f)) y.avoidThreat = std::min(1.0f, y.avoidThreat + 0.20f); }
            if (g_t2.c8 && sc.avoidThreat >= 0.0f) y.avoidThreat = sc.avoidThreat > 0.0f && s == 1 ? sc.avoidThreat + 0.10f : sc.avoidThreat;   // class_csty_params: SET per class (Q-S-3), no longer a floor
            // HEAVY BODY ARMOR = NO DODGE (apmf/StyleClaims.cpp, merged fcbfec5: while his cuirass is heavy the class style's ZERO-AVOID TWIN is
            // claimed, whatever his class; marth 11-12: for a follower with no class style the list's own dodge rules already stop a heavy
            // dodger, so 0 there too). The kit's `heavy` is his cuirass (MODEL: RealClasses.cpp dresses a class by its card).
            if (g_t2.c8 && sc.avoidThreat >= 0.0f && sc.kit.heavy) y.avoidThreat = 0.0f; }
        c.powerShare = 1.0f; c.leash = c.leashScale = 0.0f;
        if (g_t2.c8) {   // card C8: the ch.18 rule and the ch.23 leash (every managed follower is leashed to the player; a wall or near-player class at half the radius, never under fLeashMin)
            c.shareMax = sc.shareMax; c.shareMin = sc.shareMin;
            const float scale = sc.leashScaled ? g_classLeash : 1.0f; c.leash = std::max(g_leashMin, kLeashBase * scale); if (g_leashModel) c.leashScale = scale;
        }
        c.pkgClass = sc.tier >= 2;   // Classes::PackageClass: tier 1 has no package ("t1 behaves vanilla")
        c.aversion = sc.aversion; c.aimBudget = sc.aimBudget;
    }
    inline void (*&PackageHook())(Ctl&) { static void (*h)(Ctl&) = nullptr; return h; }

    // Ruling Q74 (marth 2026-11-11): a follower holds the TOP rows of his class's default set, as many as his rapport rank
    // has combat slots (native/State.h kCombatSlotsByRank: 3 / 5 / 7 / 9 / 12), and the rest join in the same order as slots
    // unlock. g_rowPrefix > 0 forces the prefix length for every follower (the prefix search), g_forceRank the subject's rank.
    inline int g_rowPrefix = 0, g_forceRank = 0;
    [[nodiscard]] inline int CombatSlotsForRank(int rank) { static constexpr int k[6] = { 0, 3, 5, 7, 9, 12 }; return k[std::clamp(rank, 1, 5)]; }
    // ONE MEMBER OF THE PARTY: his body into the fight, his controller back. Every follower is built here, and so is the player under g_playerFollower (player = true: he is F.b[0],
    // never the subject). S: the draws after his build (how worn he is, his seed, his window). TO CHANGE WHAT A FOLLOWER IS: here, and the player changes with him.
    [[nodiscard]] inline const SimClass& MateCell(const SimClass& sc);   // below
    [[nodiscard]] inline Ctl MakeFollower(Fight& F, const Data& D, const SimClass& given, int level, int rank, float x, float y, Rng& R, Rng& S, float worn, const std::vector<std::string>* ensure = nullptr, bool player = false) {
        const bool subject = F.ctl.empty() && !player; const SimClass& sc = subject ? given : MateCell(given); const int who = player ? 0 : static_cast<int>(F.ctl.size()) + 1;
        std::vector<std::string> taught;   // --teach: the subject only, a casting class only
        if (subject && !g_teach.empty() && sc.gate.spellsOnClass) { if (ensure) taught = *ensure; for (const std::string& t : g_teach) taught.push_back(t); ensure = &taught; }
        auto fb = std::make_shared<FollowerBuild>(BuildFollower(D, sc.fam, sc.kit, sc.gate, level, R, true, ensure, player));
        if (subject && !g_namedFollower.empty()) {   // batch 3 sanity cell: the subject from a named record (the spec compiled nearest his level)
            const auto it = D.named.find(g_namedFollower);
            if (it == D.named.end() || it->second.empty()) { std::fprintf(stderr, "--named-follower %s: not in this world's sim.json (compile_world.py with extract_world.py --named)\n", g_namedFollower.c_str()); std::exit(2); }
            int best = -1, bd = 1 << 30; for (const auto& [lv, si] : it->second) if (si >= 0 && std::abs(lv - level) < bd) { bd = std::abs(lv - level); best = si; }
            const auto undressed = D.gear ? D.gear->bare.find(best) : std::map<int, ActorSpec>::const_iterator{};
            const ActorSpec& ns = D.gear && undressed != D.gear->bare.end() ? undressed->second : D.specs[static_cast<std::size_t>(best)]; ActorSpec& a = fb->spec; Kit& k = fb->book.kit;
            a.race = ns.race; a.hp = ns.hp; a.mp = ns.mp; a.sp = ns.sp; a.hpR = ns.hpR; a.mpR = ns.mpR; a.spR = ns.spR; a.skill = ns.skill; a.run = ns.run; a.mass = ns.mass;
            if (ns.melee.Has()) { a.melee = ns.melee; k.melee = true; }
            if (ns.ranged.Has()) { a.ranged = ns.ranged; if (ns.ammoDmg > 0.0f) a.ammoDmg = ns.ammoDmg; k.bow = ns.ranged.anim != 9; k.crossbow = ns.ranged.anim == 9; if (k.arrows + k.bolts <= 0) k.arrows = R.I(20, 80); }
            if (ns.ar > 0.0f) { a.ar = ns.ar; a.pieces = ns.pieces; }
            a.shield = a.shield && a.melee.Has() && !a.melee.TwoH();
            // his perks: the follower perk model (row 11) at HIS skills, per weapon (the record's own PRKR entries are condition-gated: row 10)
            a.atkMult = a.melee.Has() ? PerkBest(D.pAttack, std::to_string(a.melee.skill), a.Skill(a.melee.skill)) : 1.0f;
            a.powMult = a.melee.Has() ? PerkBest(D.pPower, std::to_string(a.melee.skill), a.Skill(a.melee.skill)) : 1.0f;
            a.rangedAtkMult = a.ranged.Has() ? PerkBest(D.pAttack, std::to_string(a.ranged.skill), a.Skill(a.ranged.skill)) : -1.0f;
        }
        DressBuild(D, *fb, sc.fam, sc.kit, sc.gate.spellsOnClass, F.avSeed, who, subject && !g_namedFollower.empty());
        auto spec = std::make_shared<ActorSpec>(fb->spec); spec->name = player ? "Player" : subject ? "Follower" : "Follower" + std::to_string(F.ctl.size() + 1);
        Body& b = F.Add(player ? Role::Player : Role::Follower, spec, x, y); b.ctl = static_cast<int>(F.ctl.size()); b.arrows = fb->book.kit.arrows + fb->book.kit.bolts;
        if (worn > 0) { b.c.hp *= S.U(1.0f - worn, 1.0f); b.c.mp *= S.U(1.0f - worn, 1.0f); }
        Ctl c; c.body = static_cast<int>(F.b.size()) - 1; c.fam = sc.fam; c.gate = sc.gate; c.profile = sc.profile; if (const auto weigh = subject || !g_matesBase ? (player ? nullptr : ProfileHook()) : MateProfileHook()) weigh(c.profile);
        c.forbid = sc.forbid; c.sneakClass = sc.sneakAlways; c.flank = sc.flank; c.cloak = sc.cloak; c.nearPlayer = sc.nearPlayer; c.entryOdds = sc.entryOdds; c.goIn = sc.goIn; c.partyPct = sc.partyPct; c.sneakAtkClass = sc.sneakAtkClass; c.noiseClass = sc.noiseClass;
        if (StealthModel() && sc.sneakAlways) { b.stealthy = true; b.sneaking = g_sneakInCombat; b.rec.sp = F.dg.spMax; }   // G1: the sneak classes hold the stance for the whole fight
        c.armorWeight = static_cast<float>(fb->spec.pieces) * (sc.kit.heavy ? 9.0f : 3.0f);   // MODEL (Detect.h In::weight)
        { bool anyApplied = false; for (const GRow& r : sc.rows) anyApplied |= r.applied; for (const GRow& r : sc.rows) if (r.applied || !anyApplied) c.rows.push_back(r); }   /* T1: its data-only rows stand in for the kit of today */
        { const std::size_t cap = static_cast<std::size_t>(g_rowPrefix > 0 ? g_rowPrefix : CombatSlotsForRank(rank)); if (c.rows.size() > cap) c.rows.resize(cap); }   /* ruling Q74 */
        if (g_learnReach) {   // the reach book (iaus/ReachBook.h): starts at the seed edge; warm = what this session's earlier swings taught him
            const float truth = F.Reach(b) * (g_hitRule ? 1.0f : 1.2f);
            Rng W; W.g.seed(977u + static_cast<unsigned>(truth * 16.0f));   // its own stream: the fight's draws stay the same in every --reach mode
            c.reach.Ensure(b.c.id, kReachWeapon, kReachSeedEdge);
            if (g_learnReach >= 2) for (int i = 0; i < 20; ++i) { const float d = W.U(0.5f, 1.1f) * truth; const bool hit = d + 0.04f * truth * (W.U(-1.0f, 1.0f) + W.U(-1.0f, 1.0f)) <= truth;
                c.reach.Observe(b.c.id, kReachWeapon, kReachSeedEdge, 1u, std::max(0.0f, d - MFO::Iaus::ReachBook::kRefRadius), hit); }
        }
        MfoPackage(sc, c);
        if (PackageHook() && subject) PackageHook()(c);   // the package under search (the subject only)
        if (player) c.leash = c.leashScale = 0.0f;        // nobody leads him: the leash is measured from him
        c.build = fb; c.book = fb->book; Fight::RepriceBook(c, b);
        c.active.resize(fb->spells.size()); c.summonUntil.assign(fb->spells.size(), 0.0); c.rank = static_cast<std::uint8_t>(rank); c.seed = S.g();
        c.window = static_cast<double>(g_suppressWindow) * (0.88 + 0.24 * S.U(0.0f, 1.0f));   // g_suppressWindow x (0.88 + 0.24 Temperament), Engine::MakeTick
        c.drawn = sc.fam == Cls::Ranged && fb->spec.ranged.Has() ? PostureKind::Bow : sc.fam == Cls::Mage ? PostureKind::None : fb->spec.melee.Has() ? PostureKind::Melee : PostureKind::None;
        c.potH = fb->potH; c.potM = fb->potM; c.potS = fb->potS; for (int i = 0; i < 3; ++i) c.potDur[i] = fb->potDur[i];
        c.worth = PotWorthFor(sc.name);
        return c;
    }
    inline void AddFollower(Fight& F, const Data& D, const SimClass& sc, int level, int rank, float x, float y, Rng& R, float worn, const std::vector<std::string>* ensure = nullptr) {
        Ctl c = MakeFollower(F, D, sc, level, rank, x, y, R, R, worn, ensure); F.ctl.push_back(std::move(c));
    }
    // THE PLAYER'S THREE CELLS (melee, ranged, mage): the class table's first three as the game ships them, whatever row --curve or --rows searches (sim.cpp fills it). Empty = the run's own.
    inline std::vector<SimClass> g_playerCells;
    // THE BASE ARM'S CLASS TABLE (g_matesBase): every row, with the base's curves and T1 rows (sim.cpp fills it). A mate and the player are built from the row of their name here, whoever names them (a random
    // fight, a scenario, the rating). Empty, or no such row (a test's own class) = the row they were given.
    inline std::vector<SimClass> g_baseCells;
    inline const SimClass& MateCell(const SimClass& sc) { if (g_matesBase) for (const SimClass& c : g_baseCells) if (c.name == sc.name) return c; return sc; }

    inline void TagFoe(const Data& D, Body& f) {
        bool healer = false, caster = false;
        for (int si : f.spec->spells) { const SimSpell& s = D.foeSpells[static_cast<std::size_t>(si)]; healer |= s.healOther; caster |= s.e.nature == Prune::Nature::Offense; }
        f.tag = healer ? "healer" : caster ? "caster" : (f.spec->ranged.Has() && (!f.spec->melee.Has() || f.spec->st.wRanged > f.spec->st.wMelee)) ? "archer" : "grunt";
    }

    inline float StrengthRatio(const Data& D, const Fight& F);

    // --consumables (tune 2.11.1): the worth-the-gold rule's inputs (iaus/ConsumableWorth.h) in his kit. Drawn from a stream of its own (the
    // fight's seed and his slot), so a fight is the same fight with the switch on or off, draw for draw; off = main's kit.
    //   gold        MODEL: 50..1500 carried.
    //   values      the engine's ALCH auto-calc price: sum over effects of baseCost x mag^1.1 x (dur / 10)^1.1 (dur 0: x1); baseCost and the
    //               fortify magnitudes / durations are the Vanilla extract's (FortifyHealth01..03 0.35 / 20..60 / 60 s, FortifyMagicka 0.3 / 60 s,
    //               FortifyStamina 0.3 / 300 s, RestoreHealth 0.5, RestoreMagicka / Stamina 0.6; the formula gives RestoreHealth01 its 17 g).
    //               MODEL: the resist and fortify-skill potions (not in the extract): 20..40 % for 60 s at baseCost 0.5.
    //   buff stock  MODEL: each kind he can use with p 0.6, 1..2 potions; one resist element at random; fortify skill of his weapon line.
    //   food        MODEL: a health food (FoodCheeseWheel01A: 15 health, extract) and a stamina food (FoodVenisonStew: 15 stamina, extract),
    //               each with p 0.5, 1..3, value 10 / 8 g (no extract has food values).
    inline float AutoCalcValue(float bc, float mag, float dur) {
        return std::round(bc * std::pow(std::max(mag, 1.0f), 1.1f) * (dur > 0.0f ? std::pow(dur / 10.0f, 1.1f) : 1.0f));
    }
    inline void FillConsumablesV1(Ctl& c, std::uint64_t seed) {   // --kits v1: main's draw, VERBATIM
        using MFO::Iaus::BuffKind; Rng C; C.g.seed(seed * 0x9E3779B97F4A7C15ULL + 0x5C0A5ULL + static_cast<std::uint64_t>(c.body) * 7919ULL);
        Kit& k = c.book.kit; k.gold = static_cast<float>(C.I(50, 1500)); k.buffTypes = {}; k.skillBuff = {};
        const float bc[3] = { 0.5f, 0.6f, 0.6f }, mag[3] = { c.potH, c.potS, c.potM };   // families: 0 health, 1 stamina, 2 magicka
        for (int f = 0; f < 3; ++f) { k.restoreBestMag[static_cast<std::size_t>(f)] = mag[f]; k.restoreValue[static_cast<std::size_t>(f)] = AutoCalcValue(bc[f], mag[f], c.potDur[f == 0 ? 0 : f == 1 ? 2 : 1]); }
        const bool weapon = c.fam != Cls::Mage, caster = c.fam == Cls::Mage || c.gate.spellsOnClass;
        auto give = [&](BuffKind kind, float m, float dur, float bcost, int av) {
            const auto i = static_cast<std::size_t>(kind); const bool has = C.P(0.6f); const int n = C.I(1, 2); if (!has) return;
            MFO::Iaus::PotionBuff& p = k.buff[i]; p.form = 0xFB000000u + static_cast<std::uint32_t>(i); p.count = n; p.magnitude = m; p.duration = dur; p.av = av;
            p.value = AutoCalcValue(bcost, m, dur); p.kindMask = 1u << i; p.restoreMask = 0; p.name = std::string(MFO::Iaus::BuffName(kind));
            k.buffTypes.Note(std::array{ MFO::Iaus::PotionFx{ kind, m, dur, av } }, n);   // his stock per buff type (Snapshot.h Kit::buffTypes): one kind per lab potion
            if (kind == BuffKind::FortifySkill && MFO::Iaus::SkillLineOf(av) >= 0) k.skillBuff[static_cast<std::size_t>(MFO::Iaus::SkillLineOf(av))] = p;   // review N2: the per-line record (one line per lab kit)
            c.buffMag[i] = m; c.buffDur[i] = dur; };
        const float tier[3] = { 20.0f, 40.0f, 60.0f };
        give(BuffKind::FortifyHealth, tier[C.I(0, 2)], 60.0f, 0.35f, 24);
        if (weapon) give(BuffKind::FortifyStamina, tier[C.I(0, 2)], 300.0f, 0.3f, 26);
        if (caster) give(BuffKind::FortifyMagicka, tier[C.I(0, 2)], 60.0f, 0.3f, 25);
        if (weapon) give(BuffKind::FortifySkill, 20.0f + 10.0f * float(C.I(0, 2)), 60.0f, 0.5f, c.fam == Cls::Ranged ? 8 : 6);
        { const BuffKind el[3] = { BuffKind::ResistFire, BuffKind::ResistFrost, BuffKind::ResistShock }; const BuffKind e = el[C.I(0, 2)];
          give(e, 20.0f + 10.0f * float(C.I(0, 2)), 60.0f, 0.5f, MFO::Iaus::ResistAvOf(e)); }
        auto food = [&](int f, std::uint32_t form, float m, float value, const char* name) {
            const bool has = C.P(0.5f); const int n = C.I(1, 3); if (!has) return;
            MFO::Iaus::PotionBuff& p = k.restoreFood[static_cast<std::size_t>(f)]; p.form = form; p.count = n; p.magnitude = m; p.value = value; p.restoreMask = static_cast<std::uint8_t>(1u << f); p.kindMask = 0; p.name = name; };
        food(0, 0xFC000001u, 15.0f, 10.0f, "FoodCheeseWheel01A");
        food(1, 0xFC000002u, 15.0f, 8.0f, "FoodVenisonStew");
    }
    // --kits any (the tune's follow-up round, iaus-sim-v4.md 25; marth 11-29: "I wanted to make sure every class knows it can use any potion and the options
    // are weighed"): ANY class may carry ANY buff kind IAUS reads (Generate.cpp DrinkBuff); IAUS's own `useful` filter (weapon, casts, drawn posture, school,
    // sneaking) decides, which is the point: a Knight with a magicka potion must learn to leave it. Not drawn: WaterBreathing and the cures (catalogued only,
    // no family reads them). ONE table: to change what a kit holds, edit a row or a knob here (--set kit.<knob>=<v>).
    //   values      the engine's ALCH auto-calc price (AutoCalcValue) from each row's baseCost, magnitude and duration.
    //   rows        FortifyHealth / Magicka / Stamina and the resists keep the v1 kit's numbers (sourced above). MODEL (no extract has them): FortifyAttack 20..40 %
    //               60 s at baseCost 0.5 (as a skill potion); Regenerate Health / Magicka / Stamina 20 / 30 / 50 % faster for 300 s at baseCost 0.1 (the alchemy
    //               effects' base cost and duration; the magnitudes are a crafted potion's); Invisibility 10 / 15 / 20 s at baseCost 100 (the alchemy effect's).
    //   skill line  FortifySkill names ONE skill a fight can use, drawn evenly from kKitSkills: one- / two-handed, archery, the five schools, sneak.
    //   resists     `resists` of the five resist kinds, drawn without repeat (the v1 kit had one of fire / frost / shock).
    struct KitRow { MFO::Iaus::BuffKind kind; float mag[3]; float dur; float baseCost; };
    inline constexpr int kKitSkills[] = { 6, 7, 8, 18, 19, 20, 21, 22, 15 };
    struct KitDraws {
        float share = 0.6f;          // the chance a kit holds a row's kind (v1: 0.6)
        int   countLo = 1, countHi = 2;   // potions of a held kind
        int   resists = 2;           // resist kinds a kit may hold, of the five
        KitRow rows[14] = {
            { MFO::Iaus::BuffKind::ResistFire,     { 20, 30, 40 }, 60, 0.5f }, { MFO::Iaus::BuffKind::ResistFrost,  { 20, 30, 40 }, 60, 0.5f },
            { MFO::Iaus::BuffKind::ResistShock,    { 20, 30, 40 }, 60, 0.5f }, { MFO::Iaus::BuffKind::ResistPoison, { 20, 30, 40 }, 60, 0.5f },
            { MFO::Iaus::BuffKind::ResistMagic,    { 20, 30, 40 }, 60, 0.5f },
            { MFO::Iaus::BuffKind::FortifyHealth,  { 20, 40, 60 }, 60, 0.35f }, { MFO::Iaus::BuffKind::FortifyStamina, { 20, 40, 60 }, 300, 0.3f },
            { MFO::Iaus::BuffKind::FortifyMagicka, { 20, 40, 60 }, 60, 0.3f }, { MFO::Iaus::BuffKind::FortifySkill,   { 20, 30, 40 }, 60, 0.5f },
            { MFO::Iaus::BuffKind::FortifyAttack,  { 20, 30, 40 }, 60, 0.5f },
            { MFO::Iaus::BuffKind::RegenHealth,    { 20, 30, 50 }, 300, 0.1f }, { MFO::Iaus::BuffKind::RegenMagicka, { 20, 30, 50 }, 300, 0.1f },
            { MFO::Iaus::BuffKind::RegenStamina,   { 20, 30, 50 }, 300, 0.1f },
            { MFO::Iaus::BuffKind::Invisibility,   { 10, 15, 20 }, 0, 100.0f },   // mag[] = its DURATION in seconds (the effect has no magnitude)
        };
    };
    inline KitDraws g_kitDraws;
    struct KitKnob { const char* name; float KitDraws::* f; int KitDraws::* i; };
    inline constexpr KitKnob kKitKnobs[] = { { "kit.share", &KitDraws::share, nullptr }, { "kit.countLo", nullptr, &KitDraws::countLo }, { "kit.countHi", nullptr, &KitDraws::countHi }, { "kit.resists", nullptr, &KitDraws::resists } };
    [[nodiscard]] inline bool KitDrawsOk(const KitDraws& k) { return k.share >= 0.0f && k.share <= 1.0f && k.countLo >= 1 && k.countHi >= k.countLo && k.resists >= 0 && k.resists <= 5; }
    // Which kinds the any-class kit may hold: every BuffKind but WaterBreathing and the cures. ONE reader (the unit rows check it against IAUS's own list).
    [[nodiscard]] inline bool KitDrawn(MFO::Iaus::BuffKind k) { return k != MFO::Iaus::BuffKind::WaterBreathing && k != MFO::Iaus::BuffKind::CurePoison && k != MFO::Iaus::BuffKind::CureDisease && k != MFO::Iaus::BuffKind::kCount; }
    inline void FillConsumables(Ctl& c, std::uint64_t seed) {
        if (!g_kitsAny) { FillConsumablesV1(c, seed); return; }
        using MFO::Iaus::BuffKind; const KitDraws& K = g_kitDraws; Rng C; C.g.seed(seed * 0x9E3779B97F4A7C15ULL + 0x5C0A5ULL + static_cast<std::uint64_t>(c.body) * 7919ULL);
        Kit& k = c.book.kit; k.gold = static_cast<float>(C.I(50, 1500)); k.buffTypes = {}; k.skillBuff = {};
        const float bc[3] = { 0.5f, 0.6f, 0.6f }, mag[3] = { c.potH, c.potS, c.potM };   // families: 0 health, 1 stamina, 2 magicka
        for (int f = 0; f < 3; ++f) { k.restoreBestMag[static_cast<std::size_t>(f)] = mag[f]; k.restoreValue[static_cast<std::size_t>(f)] = AutoCalcValue(bc[f], mag[f], c.potDur[f == 0 ? 0 : f == 1 ? 2 : 1]); }
        bool resist[5] = {}; { int order[5] = { 0, 1, 2, 3, 4 }; for (int i = 4; i > 0; --i) std::swap(order[i], order[C.I(0, i)]); for (int i = 0; i < std::min(5, K.resists); ++i) resist[order[i]] = true; }
        for (const KitRow& r : K.rows) {
            if (!KitDrawn(r.kind)) continue;
            const bool isRes = MFO::Iaus::IsResist(r.kind); const int ri = isRes ? static_cast<int>(r.kind) - static_cast<int>(BuffKind::ResistFire) : -1;
            const bool has = C.P(K.share); const int n = C.I(K.countLo, K.countHi); const float m = r.mag[C.I(0, 2)];
            const int av = r.kind == BuffKind::FortifySkill ? kKitSkills[C.I(0, static_cast<int>(std::size(kKitSkills)) - 1)] : -1;
            if (!has || (isRes && !resist[ri])) continue;
            const auto i = static_cast<std::size_t>(r.kind); const bool invis = r.kind == BuffKind::Invisibility; const float dur = invis ? m : r.dur, mg = invis ? 0.0f : m;
            MFO::Iaus::PotionBuff& p = k.buff[i]; p.form = 0xFB000000u + static_cast<std::uint32_t>(i); p.count = n; p.magnitude = mg; p.duration = dur; p.av = av;
            p.value = AutoCalcValue(r.baseCost, mg, dur); p.kindMask = 1u << i; p.restoreMask = 0; p.name = std::string(MFO::Iaus::BuffName(r.kind));
            k.buffTypes.Note(std::array{ MFO::Iaus::PotionFx{ r.kind, mg, dur, av } }, n);   // his stock per buff type (Snapshot.h Kit::buffTypes), the counts KitDraws drew
            if (r.kind == BuffKind::FortifySkill && MFO::Iaus::SkillLineOf(av) >= 0) k.skillBuff[static_cast<std::size_t>(MFO::Iaus::SkillLineOf(av))] = p;   // review N2: the per-line record (one line per lab kit)
            c.buffMag[i] = mg; c.buffDur[i] = dur; }
        auto food = [&](int f, std::uint32_t form, float m, float value, const char* name) {
            const bool has = C.P(0.5f); const int n = C.I(1, 3); if (!has) return;
            MFO::Iaus::PotionBuff& p = k.restoreFood[static_cast<std::size_t>(f)]; p.form = form; p.count = n; p.magnitude = m; p.value = value; p.restoreMask = static_cast<std::uint8_t>(1u << f); p.kindMask = 0; p.name = name; };
        food(0, 0xFC000001u, 15.0f, 10.0f, "FoodCheeseWheel01A");
        food(1, 0xFC000002u, 15.0f, 8.0f, "FoodVenisonStew");
    }
    // A SCENARIO THAT OPENS WITH THE FOES ON THE PLAYER, under the game's own selector (g_foeTarget): "he starts on him" holds only until his first ask, so what the scenario says is laid out instead.
    // The foe stands at the player, on the side away from the measured one, and the rule itself keeps him there (the nearest, and his current target). MODEL: 90 units off, 50 degrees from the next.
    // One on a ledge stays where he is. No draw: the fight of a seed is the same one but for these places.
    [[nodiscard]] inline bool OpensOnPlayer(const FightSpec& fs, const Body& x) { return g_foeTarget != 0 && fs.foesOnPlayer && x.role == Role::Foe && x.c.targetId == 2 && !x.perch; }
    inline void PlaceAtPlayer(Fight& F, const FightSpec& fs) {
        const Body& p = F.b[0]; const Body& s0 = F.b[static_cast<std::size_t>(F.ctl[0].body)]; const float away = std::atan2(p.c.y - s0.c.y, p.c.x - s0.c.x); int k = 0;
        for (Body& x : F.b) if (OpensOnPlayer(fs, x)) { const float a = away + static_cast<float>((k + 1) / 2 * (k % 2 ? 1 : -1)) * 0.8727f; x.c.x = p.c.x + 90.0f * std::cos(a); x.c.y = p.c.y + 90.0f * std::sin(a); Fight::Face(x, p.c.x, p.c.y); ++k; } }
    // SIM V4: put a fight that was laid out on the plane into a place (iaus-sim-v4.md 1.4). The party stands at an entry (a load door) of the
    // largest walk component, else at a drawn triangle of it. The foes' centre is an actor spawn point at about foeDist of PATH from there when
    // the place has one, else a triangle at that path distance (the farthest when the place is smaller). BOTH SIDES ARE IN ONE WALK COMPONENT.
    // Each body keeps its offset from its group's centre, turned so the plane's party-to-foes line lies along the place's, and walks that
    // offset from the centre in a straight line that stops at a wall (so nobody starts in the next room). Every draw is a hash of the
    // fight's seed: the fight's own random stream is not touched, and its builds and foes are the plane's for the same seed.
    inline void EnvPlace(Fight& F, const FightSpec& fs, float cx, float cy, float ang) {
        const SimEnv* E = fs.env; if (!E) { const std::vector<const SimEnv*>& pool = tl_envDraw ? *tl_envDraw : g_envPool.draw; if (pool.empty()) return; E = pool[SimEnv::Mix(fs.seed ^ 0x7F4A7C15D1B54A32ULL) % pool.size()]; }
        std::uint64_t hs = fs.seed * 0xC2B2AE3D27D4EB4FULL + 0x165667B19E3779F9ULL; auto next = [&]() { hs = SimEnv::Mix(hs); return hs; };
        F.env = E; F.doors = E->doors0; F.doorStamp = 0; F.occ.clear(); F.interior = E->interior;
        const EQ::View v = E->View(F.doors, 0); const std::size_t nt = E->tris.size();
        EnvPoint anchor; { std::vector<const EnvPoint*> c; for (const EnvPoint& p : E->entries) if (E->walk[static_cast<std::size_t>(p.tri)] == 0) c.push_back(&p);
            if (!c.empty()) anchor = fs.envExact ? *c[0] : *c[next() % c.size()];
            else { std::size_t i = next() % nt; while (E->walk[i] != 0) i = (i + 1) % nt; anchor.tri = static_cast<std::int32_t>(i); anchor.p = EQ::Centroid(v, anchor.tri); } }
        const auto field = E->Field(anchor.tri); const std::vector<float>& fd = *field;
        EnvPoint foe; bool have = false; const float D0 = std::max(300.0f, fs.foeDist);
        if (fs.envFoesAt >= 0 && static_cast<std::size_t>(fs.envFoesAt) < E->spawns.size()) { foe = E->spawns[static_cast<std::size_t>(fs.envFoesAt)]; have = true; }
        else if (fs.envExact && !E->spawns.empty()) { foe = E->spawns[0]; have = true; }
        if (!have) { std::vector<const EnvPoint*> c; for (const EnvPoint& p : E->spawns) { const float d = fd[static_cast<std::size_t>(p.tri)]; if (d >= 0.6f * D0 && d <= 1.4f * D0) c.push_back(&p); }
            if (!c.empty()) { foe = *c[next() % c.size()]; have = true; } }
        if (!have) { std::size_t cnt = 0; for (std::size_t i = 0; i < nt; ++i) if (fd[i] >= 0.9f * D0 && fd[i] <= 1.1f * D0) ++cnt;
            if (cnt) { std::size_t k = next() % cnt; for (std::size_t i = 0; i < nt; ++i) if (fd[i] >= 0.9f * D0 && fd[i] <= 1.1f * D0 && k-- == 0) { foe.tri = static_cast<std::int32_t>(i); foe.p = EQ::Centroid(v, foe.tri); have = true; break; } } }
        if (!have) { float best = -1.0f; for (std::size_t i = 0; i < nt; ++i) if (fd[i] < 1e29f && fd[i] > best && fd[i] <= 1.1f * D0) { best = fd[i]; foe.tri = static_cast<std::int32_t>(i); } if (foe.tri < 0) foe = anchor; else foe.p = EQ::Centroid(v, foe.tri); }
        float ux = foe.p.x - anchor.p.x, uy = foe.p.y - anchor.p.y; const float ul = std::hypot(ux, uy); if (ul > 1.0f) { ux /= ul; uy /= ul; } else { ux = 1.0f; uy = 0.0f; }
        const float th = std::atan2(uy, ux) - ang, ct = std::cos(th), st = std::sin(th); const EQ::Walker anyone;
        auto put = [&](float px, float py, bool withFoes, EQ::Vec3& out) { const EnvPoint& base = withFoes ? foe : anchor; const float ox = withFoes ? px - cx : px, oy = withFoes ? py - cy : py;
            const EQ::Walk w = EQ::WalkLine(v, base.tri, base.p, { base.p.x + ox * ct - oy * st, base.p.y + ox * st + oy * ct, base.p.z }, anyone); out = w.end; return w.tri; };
        for (Body& x : F.b) { EQ::Vec3 p; const std::int32_t t = put(x.c.x, x.c.y, x.role == Role::Foe && !(fs.ring > 0.0f) && !OpensOnPlayer(fs, x), p); x.c.x = p.x; x.c.y = p.y; x.c.z = p.z; x.nav = Nav{}; x.nav.tri = t; x.perch = false; x.rec.lx = p.x; x.rec.ly = p.y; }
        for (Body& x : F.b) if (x.role == Role::Foe) { const Body* ft = F.Find(x.c.targetId); Fight::Face(x, ft ? ft->c.x : F.b[0].c.x, ft ? ft->c.y : F.b[0].c.y); }
        for (Spawn& s : F.late) { EQ::Vec3 p; put(s.x, s.y, true, p); s.x = p.x; s.y = p.y; }
    }

    // foeMix: how the foes of the fight with this seed behave (FoeMix.h), the same in both arms of a comparison.
    [[nodiscard]] inline FoeWay FoeWayOfFight(std::uint64_t avSeed) { return DrawFoeWay([&](int axis) { return static_cast<float>(Fight::Mix64(avSeed ^ Fight::Mix64(static_cast<std::uint64_t>(axis) << 32 | kDrawWay)) >> 40) * (1.0f / 16777216.0f); }); }

    inline Fight BuildFight(const Data& D, const FightSpec& fs, const std::vector<SimClass>& t1) {
        Fight F; F.D = &D; F.dg = Detect::Load(D); F.R.g.seed(fs.seed); F.V.g.seed(fs.seed * 0xA24BAED4963EE407ULL + 0x9FB21C651E98DF25ULL); Rng& R = F.R; F.avSeed = fs.seed * 0xD6E8FEB86659FD93ULL + 0x2545F4914F6CDD1DULL; F.raceSeed = Fight::Mix64(fs.seed ^ 0x94D049BB133111EBULL);
        F.foeWay = FoeWayOfFight(F.avSeed);
        // THE PLAYER, b[0]. g_playerFollower: a classless follower mate on a mate's table (Data.h lists what stays his). His controller joins F.ctl LAST, after the followers' (Fight::Followers),
        // so ctl[0] is the subject in every fight. His draws after the build come from a stream of their own: the followers and the foes of a seed are the same with the switch on or off.
        // Off: the script of before, a T1 kit of his own run by the engine-AI model (no IAUS).
        const SimClass& pc = t1[static_cast<std::size_t>(fs.playerFam)]; std::vector<Ctl> led;
        if (g_playerFollower) { Rng S; S.g.seed(fs.seed * 0x94D049BB133111EBULL + 0x9E3779B97F4A7C15ULL); led.push_back(MakeFollower(F, D, g_playerCells.size() == 3 ? g_playerCells[static_cast<std::size_t>(fs.playerFam)] : pc, fs.level, 3, 0, 0, R, S, fs.worn, nullptr, true)); if (fs.worn > 0) (void)R.U(0.0f, 1.0f); }
        else { auto pb = BuildFollower(D, pc.fam, pc.kit, pc.gate, fs.level, R); DressBuild(D, pb, pc.fam, pc.kit, pc.gate.spellsOnClass, F.avSeed, 0); auto ps = std::make_shared<ActorSpec>(pb.spec); ps->name = "Player"; ps->spells.clear();
          Body& p = F.Add(Role::Player, ps, 0, 0); p.arrows = 80; p.potions = 4; if (fs.worn > 0) p.c.hp *= R.U(1.0f - fs.worn * 0.5f, 1.0f); }
        auto place = [&](Cls f) { return std::pair<float, float>{ f == Cls::Melee ? 220.0f : f == Cls::Ranged ? -300.0f : -250.0f, R.U(-220, 220) }; };
        { auto [x, y] = place(fs.cls->fam); AddFollower(F, D, *fs.cls, fs.level, fs.rank, x, y, R, fs.worn, fs.ensure.empty() ? nullptr : &fs.ensure); }
        Rng Gs; if (fs.geoSeed) Gs.g.seed(fs.geoSeed); Rng& G = fs.geoSeed ? Gs : R;   // the rating battery: a stream the subject's build never draws from
        for (const SimClass* o : fs.others) { auto [x, y] = place(o->fam); AddFollower(F, D, *o, fs.level, 3, x, y, G, fs.worn, fs.ensureOthers.empty() ? nullptr : &fs.ensureOthers); }
        for (Ctl& c : led) { F.b[0].ctl = static_cast<int>(F.ctl.size()); F.ctl.push_back(std::move(c)); }
        const float ang = G.U(-0.4f, 0.4f), cx = fs.foeDist * std::cos(ang), cy = fs.foeDist * std::sin(ang);
        std::size_t ti = 0;
        auto addFoe = [&](std::shared_ptr<const ActorSpec> sp, float dx, float dy) {
            Body& f = F.Add(Role::Foe, std::move(sp), cx + std::clamp(dx, -700.0f, 700.0f), cy + std::clamp(dy, -700.0f, 700.0f));
            TagFoe(D, f); if (ti < fs.foeTags.size() && !fs.foeTags[ti].empty()) f.tag = fs.foeTags[ti]; ++ti;
            if (fs.foesOnPlayer) { f.c.targetId = 2; f.retargetAt = 6.0; }
            if (ti <= static_cast<std::size_t>(fs.onSubjectN)) { f.c.targetId = F.b[static_cast<std::size_t>(F.ctl[0].body)].c.id; f.retargetAt = 8.0; }   // ti was advanced above: foe number ti (1-based)
            if (fs.onAllies && ti % 2 == 0) { std::vector<std::uint32_t> al; for (const Body& o : F.b) if (o.role == Role::Follower && o.ctl > 0) al.push_back(o.c.id); al.push_back(F.b[0].c.id);
                f.c.targetId = al[(ti / 2 - 1) % al.size()]; f.retargetAt = 8.0; }   // ti was advanced above: foe number ti (1-based), so 2, 4, ... go for an ally
            if (fs.onSubject) { Body& s0 = F.b[static_cast<std::size_t>(F.ctl[0].body)]; f.c.targetId = s0.c.id; f.retargetAt = 8.0;
                if (s0.stealthy) { s0.rec.level = 100; s0.rec.sp = 0.0f; s0.rec.known = true; s0.rec.lost = false; s0.rec.lastKnown = 0.0; s0.rec.lx = s0.c.x; s0.rec.ly = s0.c.y; } }   // "they are on him": their group has found him
            Body& nf = F.b.back(); const Body* ft = F.Find(nf.c.targetId); Fight::Face(nf, ft ? ft->c.x : 0.0f, ft ? ft->c.y : 0.0f);   // a foe starts facing its target, else the party
        };
        for (const auto& m : fs.foes) addFoe(std::shared_ptr<const ActorSpec>(std::shared_ptr<const ActorSpec>{}, &D.specs[static_cast<std::size_t>(m.first)]), m.second.first, m.second.second);
        for (std::size_t ci = 0; ci < fs.customFoes.size(); ++ci) { const auto& s = fs.customFoes[ci]; const float dy = G.U(-fs.foeSpread, fs.foeSpread), dx = G.U(-fs.foeSpread, fs.foeSpread); addFoe(s, dx, dy);
            Body& nf = F.b.back();
            if (fs.ring > 0.0f) { const Body& s0 = F.b[static_cast<std::size_t>(F.ctl[0].body)]; const float a = ang + 6.2831853f * static_cast<float>(ci) / static_cast<float>(fs.customFoes.size());
                nf.c.x = s0.c.x + fs.ring * std::cos(a); nf.c.y = s0.c.y + fs.ring * std::sin(a); const Body* ft = F.Find(nf.c.targetId); Fight::Face(nf, ft ? ft->c.x : s0.c.x, ft ? ft->c.y : s0.c.y); }
            if (static_cast<int>(ci) == fs.perch && g_v3.height) { nf.perch = true; nf.perchPath = fs.perchPath; nf.c.z = fs.perchZ; } }   // dy FIRST: the order the old call's arguments were drawn in (g++ evaluates them right to left), now fixed in the source so every compiler builds the same fights
        PlaceAtPlayer(F, fs);
        for (std::size_t i = 0; i < fs.late.size(); ++i) { const float lx = G.U(-200, 200), ly = G.U(-200, 200); F.late.push_back({ fs.late[i].first, fs.late[i].second, cx + lx, cy + ly, i < fs.lateTags.size() ? fs.lateTags[i] : std::string() }); }
        if (fs.targetRatio > 0) {   // late foes count toward the strength as if present
            float ratio = 0.0f;
            if (fs.refCls && fs.refCls != fs.cls) { FightSpec rs = fs; rs.cls = fs.refCls; rs.refCls = nullptr; rs.targetRatio = 0; rs.ensure.clear(); Fight T = BuildFight(D, rs, t1); for (const Spawn& s : T.late) T.Add(Role::Foe, s.spec, s.x, s.y); ratio = StrengthRatio(D, T); }   // the reference party's fight: same seed, same foes
            else { Fight T = F; for (const Spawn& s : T.late) T.Add(Role::Foe, s.spec, s.x, s.y); ratio = StrengthRatio(D, T); }
            const float k = std::clamp(fs.targetRatio / std::max(0.01f, ratio), 0.05f, 20.0f);
            for (Body& x : F.b) if (x.role == Role::Foe) { auto sp = std::make_shared<ActorSpec>(*x.spec); sp->hp *= k; x.spec = sp; x.c.hpMax *= k; x.c.hp *= k; x.dmgScale = k; }
            for (Spawn& s : F.late) { auto sp = std::make_shared<ActorSpec>(*s.spec); sp->hp *= k; s.spec = sp; s.dmgScale = k; }
        }
        for (const Body& x : F.b) if (x.role == Role::Foe) { F.foeHpTotal += x.c.hpMax; ++F.t.foesFaced; }
        F.t.foesFaced += static_cast<long>(F.late.size());
        for (const Spawn& s : F.late) F.foeHpTotal += s.spec->hp;
        F.b[0].c.hp *= fs.playerHp; if (!F.PlayerLed()) F.b[0].potions = fs.playerPotions; else if (fs.playerPotions != FightSpec::kPlayerPotions) F.ctl.back().book.kit.potionsHealth = fs.playerPotions;   // a scenario that names his bag means his health potions; else it is the mate's kit
        { Body& s0 = F.b[static_cast<std::size_t>(F.ctl[0].body)]; s0.c.hp *= fs.subjectHp; s0.c.mp *= fs.subjectMp; if (fs.subjectPotionsH >= 0) F.ctl[0].book.kit.potionsHealth = fs.subjectPotionsH;
          if (fs.subjectPotionsM >= 0) F.ctl[0].book.kit.potionsMagicka = fs.subjectPotionsM; if (fs.subjectPotionsS >= 0) F.ctl[0].book.kit.potionsStamina = fs.subjectPotionsS; if (fs.subjectArrows >= 0 && s0.arrows > 0) s0.arrows = fs.subjectArrows; }
        { Kit& k0 = F.ctl[0].book.kit; if (g_forcePot[0] >= 0) k0.potionsHealth = g_forcePot[0]; if (g_forcePot[1] >= 0) k0.potionsMagicka = g_forcePot[1]; if (g_forcePot[2] >= 0) k0.potionsStamina = g_forcePot[2]; }   // --potion-calib
        if (g_consumables) for (Ctl& c : F.ctl) FillConsumables(c, fs.seed);
        if (g_consumables) { int n = 0; for (const auto& p : F.ctl[0].book.kit.buff) n += std::max(0, p.count); F.t.buffStock0 = n;   // review F3: the subject's buff stock at the start (read only by sim.cpp Agg)
            // review N4: did he hold an UNLOCKED type at the start (Snapshot.h BuffTypeOpen over every kind and FortifySkill line he carries)? sim.cpp Agg btype.open%:
            // the follow-up round refuses a run where no fight had one (tune_driver.py), so the per-type gate is never graded vacuously.
            const Ctl& s0 = F.ctl[0]; const Kit& k0 = s0.book.kit; const MFO::Iaus::BuffRoles r0 = SimBuffRoles(s0); bool open0 = false;
            for (std::size_t i = 0; i < k0.buff.size() && !open0; ++i) { if (k0.buff[i].count <= 0) continue; const auto kind = static_cast<MFO::Iaus::BuffKind>(i);
                if (kind != MFO::Iaus::BuffKind::FortifySkill) { open0 = MFO::Iaus::BuffTypeOpen(k0, kind, k0.buff[i].av, r0, ActiveTuning()->worth); continue; }
                for (const PotionBuff& ln : k0.skillBuff) if (ln.count > 0 && MFO::Iaus::BuffTypeOpen(k0, kind, ln.av, r0, ActiveTuning()->worth)) { open0 = true; break; } }
            F.t.typeOpen0 = open0; }
        for (Ctl& c : F.ctl) { c.potions0 = c.book.kit.potionsHealth + c.book.kit.potionsMagicka + c.book.kit.potionsStamina; c.pot0[0] = c.book.kit.potionsHealth; c.pot0[1] = c.book.kit.potionsMagicka; c.pot0[2] = c.book.kit.potionsStamina; }
        F.interior = fs.interior; F.entryRoad = fs.engageOnSight || g_engageOnSight;
        if (StealthModel()) {   // drawn from a stream of their own, so a fight is the same fight in every stealth mode (and mode 0 is main's, draw for draw)
            Rng S; S.g.seed(fs.seed * 0x9E3779B97F4A7C15ULL + 77u);
            F.light = fs.light >= 0 ? fs.light : fs.interior ? S.U(0.15f, 0.6f) : S.P(0.35f) ? 0.2f : 0.9f;
            for (std::size_t i = 0; i < F.ctl.size(); ++i) { const Ctl& c = F.ctl[i]; Body& x = F.b[static_cast<std::size_t>(c.body)]; if (!x.stealthy || c.entryOdds <= 0 || !SneakExtras()) continue;
                const bool free = i == 0 && fs.freeEntry >= 0 ? fs.freeEntry == 1 : S.P(1.0f / static_cast<float>(c.entryOdds));
                // Card C13 AS BUILT (classes/StealthEntry.cpp, Q112): the engine has no lever, so the counted fight changes only how MFO reads a foe
                // with no combat group yet. The lab has no such foe (one group, a record from the first pass), so as built the entry does
                // NOTHING here; the draw above still happens so the stream is the same. --c13 lever = the H10 guarantee, which is not built.
                if (free && !g_t2.c13built) x.cloakUntil = 1e9; }   // the lever: he opens undetected whatever the foes could sense; his first blow ends it
        }
        const int no = fs.occluders >= 0 ? fs.occluders : fs.interior ? G.I(1, 3) : G.I(0, 1);
        for (int i = 0; i < no; ++i) { const float tt = G.U(0.3f, 0.75f); const float ox = G.U(-350, 350), oy = G.U(-350, 350), orad = G.U(60, 140); F.occ.push_back({ cx * tt + ox, cy * tt + oy, orad }); }
        { const float ca = std::cos(ang), sa = std::sin(ang); for (const FightSpec::Cover& k : fs.cover) F.occ.push_back({ k.u * ca - k.v * sa, k.u * sa + k.v * ca, k.r }); }
        if (g_v4.env) EnvPlace(F, fs, cx, cy, ang);   // SIM V4: the same fight, in a place
        if (fs.geoSeed) F.R.g.seed(fs.geoSeed * 0x9E3779B97F4A7C15ULL + 0x5851F42D4C957F2DULL);   // the fight opens on the same random state whatever the subject's build drew
        return F;
    }

    // Strength of the foes relative to the party: sqrt(sum hpEff x sum dps), foes over party.
    inline float StrengthRatio(const Data& D, const Fight& F) {
        float fh = 0, fd = 0, ph = 0, pd = 0;
        for (const Body& b : F.b) { const std::vector<SimSpell>* own = b.ctl >= 0 && F.ctl[static_cast<std::size_t>(b.ctl)].gate.spellsOnClass ? &F.ctl[static_cast<std::size_t>(b.ctl)].build->spells : nullptr;
            const Power p = PowerOf(D, *b.spec, own); if (b.role == Role::Foe) { fh += p.hpEff; fd += p.dps; } else { ph += p.hpEff; pd += p.dps; } }
        return std::sqrt((fh * fd) / std::max(1.0f, ph * pd));
    }

    // A random fight of one bracket: real encounters of the list at the party's level bucket, re-drawn until the
    // strength ratio lands in the bracket (the closest draw is used when none does: counted in `forced`).
    // --class-kit: the subject knows the spells his class's own default rows name. OFF by default: main's fights draw his book at
    // random, and the headline J must stay comparable with main. The class playstyle report runs with it ON.
    inline bool g_classKit = false;
    inline Fight RandomFight(const Data& D, const SimClass& cls, int rank, const Bracket& br, Rng& R, const std::vector<SimClass>& t1, bool* forced = nullptr) {
        FightSpec fs; fs.cls = &cls; fs.rank = rank; fs.level = R.I(g_levelLo, g_levelHi); fs.seed = R.g();
        if (g_classKit) fs.ensure = cls.ensure;
        fs.playerFam = static_cast<Cls>(R.I(0, 2));
        for (int i = R.I(0, 2); i > 0; --i) fs.others.push_back(&t1[static_cast<std::size_t>(R.I(0, 2))]);
        if (g_protectorFights && GenProtects(cls)) { fs.onAllies = true;   // a stream of its own (the fight's seed), so every draw of R below is main's
            if (fs.others.empty()) { Rng P; P.g.seed(fs.seed * 0xBF58476D1CE4E5B9ULL + 0x94D049BB133111EBULL); fs.others.push_back(&t1[static_cast<std::size_t>(P.I(0, 2))]); } }
        fs.worn = R.I(0, 3) == 0 ? 0.45f : 0.0f; fs.foeDist = R.U(900, 2200);
        int bk = 0; for (std::size_t i = 0; i < D.buckets.size(); ++i) if (std::abs(D.buckets[i] - fs.level) < std::abs(D.buckets[static_cast<std::size_t>(bk)] - fs.level)) bk = static_cast<int>(i);
        Fight best; float bestErr = 1e9f; bool ok = false;
        for (int tries = 0; tries < 80 && !ok; ++tries) {
            const Encounter& e = D.encounters[static_cast<std::size_t>(R.I(0, static_cast<int>(D.encounters.size()) - 1))];
            if (static_cast<std::size_t>(bk) >= e.byBucket.size() || e.byBucket[static_cast<std::size_t>(bk)].empty()) continue;
            const auto& g = e.byBucket[static_cast<std::size_t>(bk)];
            FightSpec f2 = fs; f2.interior = e.interior; f2.foes.clear();
            for (const EncMember& m : g) f2.foes.push_back({ m.spec, { m.dx, m.dy } });
            Fight F = BuildFight(D, f2, t1);
            const float ratio = StrengthRatio(D, F);
            bool boss = false; if (br.boss) { float tot = 0, mx = 0; int n = 0; for (const Body& b : F.b) if (b.role == Role::Foe) { tot += b.c.hpMax; mx = std::max(mx, b.c.hpMax); ++n; } boss = n >= 3 && mx >= 0.5f * tot; }
            const float err = ratio < br.lo ? br.lo - ratio : ratio > br.hi ? ratio - br.hi : 0.0f;
            if (err == 0.0f && (!br.boss || boss)) { best = std::move(F); ok = true; }
            else if (err + (br.boss && !boss ? 0.5f : 0.0f) < bestErr) { bestErr = err + (br.boss && !boss ? 0.5f : 0.0f); best = std::move(F); }
        }
        if (forced) *forced = !ok;
        return best;
    }

}
