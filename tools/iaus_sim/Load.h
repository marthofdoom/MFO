#pragma once
// iaus_sim/Load.h -- reading <list>.sim.json, the built-in fixture set, and building a follower. HOST-ONLY.
#include "iaus_sim/Data.h"
#include "iaus_sim/FoeAi.h"

#include <cstdio>
#include <set>
#include <tuple>

namespace Sim {

    inline Thr ReadThr(const J& a) { Thr t; for (const J& p : a.a) t.emplace_back(static_cast<float>(p[0].num()), static_cast<float>(p[1].num())); return t; }

    // The posture meter of one combatmods.json ("poise").
    inline void ReadPoise(const J& po, PoiseRules& q) {
        if (!po["present"].yes()) return;
        q.on = true; auto g = [&](const char* k, float d) { return static_cast<float>(po[k].num(d)); };
        q.staggerMode = static_cast<int>(po["staggerMode"].num(1)); q.baseMult = g("baseMult", q.baseMult); q.armorMult = g("armorMult", q.armorMult); q.regen = g("regenRate", q.regen);
        q.bash = g("bash", q.bash); q.bow = g("bow", q.bow); q.creature = g("creature", q.creature); q.melee = g("melee", q.melee); q.unarmed = g("unarmed", q.unarmed);
        q.toPC = g("toPC", q.toPC); q.toNPC = g("toNPC", q.toNPC); q.weight = g("weight", q.weight); q.magicHealth = g("magicHealth", 0);
        for (const auto& kv : po["races"].o) q.races[kv.first] = static_cast<float>(kv.second.num(1));
        static const std::pair<const char*, int> kTypes[] = { {"Sword", 1}, {"Dagger", 2}, {"WarAxe", 3}, {"Mace", 4}, {"Greatsword", 5}, {"Battleaxe", 6}, {"Bow", 7}, {"Crossbow", 9} };
        for (const auto& t : kTypes) if (po["weapons"][t.first].has()) { q.weap[t.second] = static_cast<float>(po["weapons"][t.first].num()); q.hasWeap[t.second] = true; }
        if (po["weapons"]["Shield"].has()) { q.shield = static_cast<float>(po["weapons"]["Shield"].num()); q.hasShield = true; }
        q.immuneNpc = g("immuneNpcSec", 0); q.immunePc = g("immunePcSec", 0);
    }
    // <list>.combatmods.json beside the .sim.json (extract_combat_mods.py). Absent file = no such mod.
    inline void LoadCombatMods(Data& b, const char* simPath) {
        std::string p = simPath; const std::string tail = ".sim.json";
        if (p.size() < tail.size() || p.compare(p.size() - tail.size(), tail.size(), tail) != 0) return;
        p.replace(p.size() - tail.size(), tail.size(), ".combatmods.json");
        std::ifstream f(p); if (!f) { b.poise.stale = p + " is missing: whether the list has a posture meter of its own is not known"; return; }
        std::stringstream ss; ss << f.rdbuf(); const std::string txt = ss.str(); JP jp{ txt }; const J root = jp.val();
        ReadPoise(root["poise"], b.poise);
        if (root["modsSchema"].num(0) < 2) b.poise.stale = p + " was written before the posture slice (modsSchema 2): it does not say how long the list bars a new stagger";
        const J& fs = root["followerScaling"];
        if (fs["present"].yes()) { b.dfs.on = true; b.dfs.mode = static_cast<int>(fs["mode"].num(1)); b.dfs.reduction = static_cast<float>(fs["reduction"].num()) / 100.0f; }
    }
    // <list>.attacks.json beside the .sim.json (extract_attacks.py): which attacks an actor has with what it holds: his own table where he has one, else his race's. Read only while a rule that draws from it plays; then a list without one is refused.
    // attacksSchema 3 is enough for the foe rules; the hit rule reads the clips' movement and asks for 4.
    struct AttackBook {
        J root; Data* d = nullptr; std::map<std::string, const std::vector<AttackRow>*> made;
        bool Open(Data& b, const char* simPath) {
            if (!g_foeAttack && !g_foeAttackPick && !g_foeBash && !g_hitRule) return true;
            std::string p = simPath; const std::string tail = ".sim.json"; if (p.size() > tail.size() && p.compare(p.size() - tail.size(), tail.size(), tail) == 0) p.replace(p.size() - tail.size(), tail.size(), ".attacks.json");
            std::ifstream f(p); if (f) { std::stringstream ss; ss << f.rdbuf(); const std::string txt = ss.str(); JP jp{ txt }; root = jp.val(); }
            const int need = g_hitRule ? 4 : 3;
            if (root["attacksSchema"].num(0) < need) { std::fprintf(stderr, "%s is missing or older than attacksSchema %d: which blows a foe has on this list, how long they take%s, is not known (%s). Run extract_attacks.py for this list, or play --ship legacy\n", p.c_str(), need, g_hitRule ? " and how far they carry him" : "", FoeLine().empty() ? "hitRule:engine" : FoeLine().c_str()); return false; }
            d = &b; return true; }
        // His right hand (0 empty, 1 sword, 2 dagger, 3 war axe, 4 mace, 5 greatsword, 6 battle axe or hammer: Weapon::anim) and his left (as the right for two hands, 10 a shield, 0 nothing).
        const std::vector<AttackRow>* For(const ActorSpec& a) {
            if (!d || !root["races"][a.race.c_str()].has()) return nullptr;   // a race the file does not know at all: kAttackDefault. One it knows, without an attack for what he holds: an empty table, he strikes no blow, as in the game
            const int right = a.melee.Has() ? a.melee.anim : 0, left = a.melee.TwoH() ? right : a.shield ? 10 : 0; const J& race = root["races"][a.race.c_str()]; const J& own = root["actors"][a.name.c_str()];
            const bool mine = own.has() && own["race"].s == a.race;   // a leveled placement built on another race than the file's first actor: that race's table (MODEL)
            const int table = mine ? static_cast<int>(own["table"].num(-1)) : -1; const J& sets = table >= 0 ? root["tables"][static_cast<std::size_t>(table)] : race["sets"];
            const bool wantLeft = !a.melee.Has() && race["leftFists"].yes();   // 0x8A25B0 (49167): the list is the left hand's when the slot of what he strikes with is the left hand; bare hands have the slot of RACE UNES
            const std::string key = a.race + "|" + std::to_string(table) + "|" + std::to_string(right) + "|" + std::to_string(left);
            if (const auto it = made.find(key); it != made.end()) return it->second;
            auto v = std::make_shared<std::vector<AttackRow>>(); std::set<std::string> seen; const auto in = [](const J& r, int k) { return k >= static_cast<int>(r[0].num()) && k <= static_cast<int>(r[1].num()); };
            for (const J& s : sets.a) if (in(s["right"], right) && in(s["left"], left)) for (const J& r : s["at"].a) {
                const int fl = static_cast<int>(r[1].num()); if (((fl & 8) != 0) != (wantLeft && !(fl & 2)) || !seen.insert(r[0].s).second) continue;   // 8 = the left hand's: a list of its own, 0x8A3960 (49176). A bash is never his left hand's
                AttackRow q; q.bash = fl & 2; q.power = fl & 4; const auto n = [&](std::size_t i) { return static_cast<float>(r[i].num()); };
                q.chance = n(2); q.stagger = n(4); q.strike = n(5); q.cooldown = n(6); q.stamina = n(7); q.hit = n(8); q.end = n(9); q.angle = n(10); q.shut = n(11); q.stop = n(12); q.forward = n(13); q.right = n(14); if (q.end > 0.0f) v->push_back(q); }
            d->attackSets.push_back(v); return made[key] = v.get(); }
    };
    // Which posture meter this world plays (Data.h g_posture), once, after its data is read. defaults: LoreRim.combatmods.json for a world that has none of its own ("" = its numbers
    // without the race and weapon tables: a race then counts its mass, a weapon its weight). false: it cannot be played as asked, said on stderr.
    inline bool ApplyPosture(Data& d, const std::string& defaults) {
        PoiseRules& q = d.poise;
        if (g_posture == 0) { q = PoiseRules{}; return true; }
        if (g_posture == 1) { q.immuneNpc = q.immunePc = 0; return true; }
        if (!q.stale.empty()) { std::fprintf(stderr, "%s. Run extract_combat_mods.py for this list again, or play --ship legacy\n", q.stale.c_str()); return false; }
        if (q.on) return true;
        for (const PostureNum& n : kPostureDefault) q.*n.at = n.v;
        q.on = q.byDefault = true; if (defaults.empty()) return true;
        std::ifstream f(defaults); if (!f) { std::fprintf(stderr, "--posture-default: cannot open %s\n", defaults.c_str()); return false; }
        std::stringstream ss; ss << f.rdbuf(); const std::string txt = ss.str(); JP jp{ txt }; const J root = jp.val(); PoiseRules own; ReadPoise(root["poise"], own);
        if (root["list"].s != "LoreRim" || !own.on || root["modsSchema"].num(0) < 2) { std::fprintf(stderr, "--posture-default %s: not LoreRim's combatmods.json of modsSchema 2. Run extract_combat_mods.py for LoreRim again\n", defaults.c_str()); return false; }
        for (const PostureNum& n : kPostureDefault) if (own.*n.at != n.v) { std::fprintf(stderr, "--posture-default %s: %s is %g, the copy in Data.h kPostureDefault says %g: change it there\n", defaults.c_str(), n.key, static_cast<double>(own.*n.at), static_cast<double>(n.v)); return false; }
        own.byDefault = own.defaultRaces = true; q = std::move(own); return true;
    }
    // For the mode line and the run's label: "" when the world plays what it has.
    [[nodiscard]] inline std::string PostureLabel(const Data& d) { return !d.poise.byDefault ? "" : d.poise.defaultRaces ? "posture=default(LoreRim)" : "posture=default(LoreRim, no race or weapon table)"; }
    inline std::map<std::string, J>& PreloadedJson() { static std::map<std::string, J> m; return m; }
    inline void PreloadJson(const char* path) { std::ifstream f(path); if (!f) { std::fprintf(stderr, "cannot open %s\n", path); std::exit(2); }
        std::stringstream ss; ss << f.rdbuf(); const std::string txt = ss.str(); JP p{ txt }; PreloadedJson()[path] = p.val(); }
    inline Data LoadData(const char* path) {
        Data b;
        // sim --serve (tune 2.11.1): a list the worker parsed once is its JSON TREE only; everything derived from it below runs again with
        // this job's switches, exactly as in a fresh process.
        J parsed; const auto pre = PreloadedJson().find(path);
        if (pre == PreloadedJson().end()) { std::ifstream f(path); if (!f) { std::fprintf(stderr, "cannot open %s\n", path); std::exit(2); }
            std::stringstream ss; ss << f.rdbuf(); const std::string txt = ss.str(); JP p{ txt }; parsed = p.val(); }
        const J& root = pre != PreloadedJson().end() ? pre->second : parsed;
        b.name = root["list"].s;
        if (!root["spells"].a.empty() && root["placedSchema"].num(0) < 2) { std::fprintf(stderr, "%s was compiled before placed-spells L1 (placedSchema 2): no spell row says what native's book reads (impact hazard, projectile, explosion), so the lab's books would not be the game's. Run extract.py, extract_world.py and compile_world.py again\n", path); std::exit(2); }
        if ((!LabCosts() || g_novicePerk) && root["costSchema"].num(0) < 2) { std::fprintf(stderr, "%s holds no cost perks (costSchema 2): under costCurve engine / costParity / novicePerk its fighters would pay prices the game does not charge. Run extract_cast_perks.py and compile_world.py again, or play --ship legacy\n", path); std::exit(2); }
        for (const auto& kv : root["gmst"].o) b.gmst[kv.first] = kv.second.num();
        if (g_blockStamina) for (const char* k : { "fStaminaBlockBase", "fStaminaBlockDmgMult", "fStaminaBlockStaggerMult", "fStaminaBashBase" }) if (!b.gmst.count(k)) { std::fprintf(stderr, "%s does not hold %s: what a blocked hit costs on this list is not known. Run gmst_defaults.py, extract_world.py and compile_world.py again, or play --ship legacy\n", path, k); std::exit(2); }
        if (g_ownGuard) for (const char* k : { "fCombatBlockChanceMin", "fCombatBlockChanceMax", "fCombatBlockChanceWeaponMult", "fCombatBlockTimeMin", "fCombatBlockTimeMid", "fCombatBlockTimeMax", "fCombatBlockStopDistanceMin", "fCombatBlockStopDistanceMax" })
            if (!b.gmst.count(k)) { std::fprintf(stderr, "%s does not hold %s: how a fighter guards himself on this list is not known. Run gmst_defaults.py, extract_world.py and compile_world.py again, or play --ship legacy\n", path, k); std::exit(2); }
        if (const std::string k = FoeMissing([&](const std::string& n) { return b.gmst.count(n) != 0; }); !k.empty()) { std::fprintf(stderr, "%s does not hold %s: how a foe decides on this list is not known (%s). Run gmst_defaults.py, extract_world.py and compile_world.py again, or play --ship legacy\n", path, k.c_str(), FoeLine().c_str()); std::exit(2); }
        AttackBook attacks; if (!attacks.Open(b, path)) std::exit(2);
        ApplyRules(b);
        for (const J& s : root["foeSpells"].a) { SimSpell x; Classify(s, x); b.foeSpells.push_back(std::move(x)); }
        auto readSpec = [&](const J& s) {   // ONE builder: the foes and what a spell summons
            ActorSpec a; a.name = s["name"].s; a.race = s["race"].s; a.level = static_cast<int>(s["level"].num(1));
            a.hp = static_cast<float>(s["hp"].num(50)); a.mp = static_cast<float>(s["mp"].num()); a.sp = static_cast<float>(s["sp"].num());
            a.hpR = static_cast<float>(s["hpR"].num()); a.mpR = static_cast<float>(s["mpR"].num()); a.spR = static_cast<float>(s["spR"].num());
            for (std::size_t i = 0; i < 18; ++i) a.skill[i] = static_cast<float>(s["skills"][i].num(15));
            a.melee = ReadWeapon(s["melee"]); a.ranged = ReadWeapon(s["ranged"]); a.staff = s["staff"].yes(); a.shield = s["shield"].yes();
            a.ammoDmg = static_cast<float>(s["ammoDmg"].num()); a.unarmed = static_cast<float>(s["unarmed"].num(4)); a.unarmedReach = static_cast<float>(s["unarmedReach"].num(96));
            a.atkDmgMult = static_cast<float>(s["atkDmgMult"].num(1)); if (a.atkDmgMult <= 0) a.atkDmgMult = 1;
            a.ar = static_cast<float>(s["ar"].num()); a.pieces = static_cast<int>(s["pieces"].num());
            const J& r = s["resist"]; a.rFire = static_cast<float>(r["fire"].num()); a.rFrost = static_cast<float>(r["frost"].num()); a.rShock = static_cast<float>(r["shock"].num());
            a.rMagic = static_cast<float>(r["magic"].num()); a.rPoison = static_cast<float>(r["poison"].num());
            const auto& cp = s["costPerk"].a; if (!cp.empty() && cp.size() != s["spells"].a.size()) { std::fprintf(stderr, "%s: costPerk and spells of %s are not the same length\n", path, a.name.c_str()); std::exit(2); }
            for (const J& si : s["spells"].a) { const int i = static_cast<int>(si.num(-1)); if (i >= 0 && i < static_cast<int>(b.foeSpells.size()) && b.foeSpells[static_cast<std::size_t>(i)].foeDrop == Prune::Drop::Keep) { a.spells.push_back(i); if (!cp.empty()) a.spellPerk.push_back(static_cast<float>(cp[static_cast<std::size_t>(&si - s["spells"].a.data())].num(1))); } }
            const J& st = s["style"];
            if (st.has()) { a.hasStyle = true; Style& y = a.st; const J& g = st["general"]; const J& m = st["melee"]; const J& c = st["close"];
                auto fv = [](const J& arr, std::size_t i, float d) { return i < arr.a.size() ? static_cast<float>(arr.a[i].num(d)) : d; };
                y.off = fv(g, 0, 1); y.def = fv(g, 1, 1); y.groupOff = fv(g, 2, 1); y.wMelee = fv(g, 3, 1); y.wMagic = fv(g, 4, 1); y.wRanged = fv(g, 5, 1); y.wShout = fv(g, 6, 1);
                y.wUnarmed = fv(g, 7, 1); y.wStaff = fv(g, 8, 1); y.avoidThreat = fv(g, 9, 0.2f);
                y.atkStaggered = fv(m, 0, 1); y.powStaggered = fv(m, 1, 1); y.powBlocking = fv(m, 2, 1); y.bash = fv(m, 3, 1); y.bashRecoil = fv(m, 4, 1); y.bashAtk = fv(m, 5, 1);
                y.bashPow = fv(m, 6, 1); y.special = fv(m, 7, 1); y.circle = fv(c, 0, 0.2f); y.fallback = fv(c, 1, 0.2f); y.flankDist = fv(c, 2, 0.2f); y.stalk = fv(c, 3, 0.2f);
                y.strafe = fv(st["longRange"], 0, 0.2f); const int fl = static_cast<int>(st["flags"].num()); y.dueling = fl & 1; y.flanking = fl & 2; y.dualWield = fl & 4; }
            a.conf = static_cast<int>(s["conf"].num(2)); a.aggr = static_cast<int>(s["aggr"].num(1)); a.run = static_cast<float>(s["run"].num(370)); if (a.run < 40) a.run = 370;
            a.mass = static_cast<float>(s["mass"].num(1)); if (a.mass <= 0) a.mass = 1;
            a.undead = s["undead"].yes(); a.dragon = s["dragon"].yes(); a.daedra = s["daedra"].yes(); a.animal = s["animal"].yes(); a.creature = s["creature"].yes(); a.immunePar = s["immunePar"].yes();
            a.atkMult = static_cast<float>(s["atkMult"].num(1)); a.powMult = static_cast<float>(s["powMult"].num(1)); a.attacks = attacks.For(a);
            return a;
        };
        for (const J& s : root["specs"].a) b.specs.push_back(readSpec(s));
        for (const J& s : root["summonSpecs"].a) b.summonSpecs.push_back(readSpec(s));   // absent in a file compiled before sim bundle A: the generic creature
        for (const auto& kv : root["named"].o) for (const auto& lv : kv.second.o) b.named[kv.first].push_back({ std::atoi(lv.first.c_str()), static_cast<int>(lv.second.num(-1)) });
        for (const J& bk : root["buckets"].a) b.buckets.push_back(static_cast<int>(bk.num()));
        for (const J& e : root["encounters"].a) {
            Encounter en; en.cell = e["cell"].s; en.interior = e["interior"].yes();
            for (const J& row : e["v"].a) { std::vector<EncMember> g; if (!row.a.empty()) for (const J& m : row.a[0].a) g.push_back({ static_cast<int>(m[0].num()), static_cast<float>(m[1].num()), static_cast<float>(m[2].num()) }); en.byBucket.push_back(std::move(g)); }
            b.encounters.push_back(std::move(en));
        }
        const J& fo = root["follower"];
        for (const J& r : fo["races"].a) { FRace x; x.edid = r["edid"].s; x.hp = static_cast<float>(r["hp"].num(100)); x.mp = static_cast<float>(r["mp"].num(100)); x.sp = static_cast<float>(r["sp"].num(100));
            x.hpR = static_cast<float>(r["hpR"].num()); x.mpR = static_cast<float>(r["mpR"].num()); x.spR = static_cast<float>(r["spR"].num()); x.unarmed = static_cast<float>(r["unarmed"].num(4));
            x.run = static_cast<float>(r["run"].num(370)); x.mass = static_cast<float>(r["mass"].num(1)); for (const J& bo : r["boosts"].a) x.boosts.emplace_back(static_cast<int>(bo[0].num()), static_cast<int>(bo[1].num()));
            b.races.push_back(std::move(x)); }
        if (g_hitRule) {   // the blows of a follower: his race and his hands are drawn later, so every pair of hands of every race he may be of
            std::set<std::string> of; for (const FRace& x : b.races) of.insert(x.edid); for (const auto& kv : b.named) for (const auto& [lv, si] : kv.second) if (si >= 0) of.insert(b.specs[static_cast<std::size_t>(si)].race);
            for (const std::string& e : of) for (int k = 0; k < 14; ++k) { ActorSpec a; a.race = e; a.melee.anim = k / 2; a.melee.dmg = k / 2 ? 1.0f : 0.0f; a.melee.name = k / 2 ? "hand" : ""; a.shield = k % 2; b.partyRows[e][static_cast<std::size_t>(k)] = attacks.For(a); } }
        const char* cn[3] = { "melee", "ranged", "mage" };
        for (int i = 0; i < 3; ++i) { const J& c = fo["classes"][cn[i]]; FClass& k = b.cls[i];
            if (c.has()) { k.edid = c["edid"].s; for (std::size_t j = 0; j < 18; ++j) k.skillW[j] = static_cast<float>(c["skillW"][j].num()); k.hW = static_cast<float>(c["hW"].num(1)); k.mW = static_cast<float>(c["mW"].num(1)); k.sW = static_cast<float>(c["sW"].num(1)); } }
        auto wl = [&](const char* k, std::vector<Weapon>& out) { for (const J& w : fo["weapons"][k].a) out.push_back(ReadWeapon(w)); };
        wl("oneHand", b.wOneHand); wl("dagger", b.wDagger); wl("twoHand", b.wTwoHand); wl("bow", b.wBow); wl("crossbow", b.wCrossbow);
        for (const auto& kv : fo["armor"].o) { auto& v = b.armor[kv.first]; for (const J& x : kv.second.a) v.push_back(static_cast<float>(x.num())); }
        for (const J& x : fo["arrows"].a) b.arrows.push_back(static_cast<float>(x.num()));
        for (const J& x : fo["bolts"].a) b.bolts.push_back(static_cast<float>(x.num()));
        const char* pk[3] = { "24", "25", "26" };
        for (int i = 0; i < 3; ++i) for (const J& x : fo["potions"][pk[i]].a) b.pots[i].emplace_back(static_cast<float>(x[0].num()), static_cast<float>(x[1].num()));
        const J& pt = fo["perks"];
        for (const auto& kv : pt["attack"].o) b.pAttack[kv.first] = ReadThr(kv.second);
        for (const auto& kv : pt["power"].o) b.pPower[kv.first] = ReadThr(kv.second);
        for (const auto& kv : pt["spellMag"].o) b.pSpellMag[kv.first] = ReadThr(kv.second);
        for (const auto& kv : pt["spellCost"].o) b.pSpellCost[kv.first] = ReadThr(kv.second);
        for (const auto& kv : pt["spellCostNovice"].o) b.pSpellCostNovice[kv.first] = static_cast<float>(kv.second.num(1));
        for (const J& r : pt["summonLimit"]["Conjuration"].a) b.summonLimitRows.push_back({ static_cast<float>(r[0].num()), static_cast<float>(r[1].num()), static_cast<float>(r[2].num(2)) });
        for (const auto& kv : pt["armor"].o) b.pArmor[kv.first] = ReadThr(kv.second);
        { const J& st = pt["stealth"];   // absent in a sim.json compiled before the class lab: the stealth perks are then none
          auto rd = [](const J& a) { std::vector<StealthRow> v; for (const J& p : a.a) { StealthRow r; r.av = static_cast<int>(p[0].num(15)); r.thr = static_cast<float>(p[1].num()); r.v = static_cast<float>(p[2].num(1)); r.chain = p[3].s; v.push_back(std::move(r)); } return v; };
          for (const auto& kv : st["sneakAttack"].o) b.sneakAtk[kv.first] = rd(kv.second);
          b.sneakSkillRows = rd(st["sneakSkill"]); b.sneakNoiseRows = rd(st["sneakNoise"]); }
        bool anyTaught = false; for (const J& s : root["spells"].a) if (s["taught"].yes()) { anyTaught = true; break; }
        for (const J& s : root["spells"].a) { ++b.rawSpells; if (anyTaught && !s["taught"].yes()) continue; ++b.taughtSpells; SimSpell x; Classify(s, x);
            if (g_bookCensus) std::printf("CENSUS\t%s\t%s\t%d\t%s\n", s["key"].s.c_str(), s["edid"].s.c_str(), static_cast<int>(x.e.nature), Prune::DropName(x.e.drop));
            AddPoolSpell(b, std::move(x)); }
        for (const J& s : root["scrolls"].a) { SimSpell x; Classify(s, x); if (x.e.drop == Prune::Drop::Keep && (x.dmg + x.dot + x.heal > 0 || x.ctrl || x.armor > 0)) { x.e.source = SpellSource::Scroll; x.e.cost = 0; x.cost0 = 0; b.scrolls.push_back(std::move(x)); } }
        TagRoles(b);
        LoadCombatMods(b, path);
        return b;
    }

    // ── the built-in fixture set (no list): Skyrim.esm's settings (Rules' defaults) and a hand-written roster ──
    inline SimSpell Fx(const char* n, Prune::Nature na, int school, int resistAv, float cost, float dmg, float heal, float areaFt, float cast = 0.5f, int tier = 0) {
        SimSpell s; s.e.name = n; s.e.nature = na; s.e.resistAv = resistAv; s.e.role = Prune::RoleOf(na, resistAv); s.e.cost = cost; s.cost0 = cost; s.school = school; s.skillReq = tier;
        s.e.selfDelivery = na == Prune::Nature::Buff || na == Prune::Nature::Summon; s.e.reach = s.e.selfDelivery ? 0.0f : 4096.0f; s.dmg = dmg; s.heal = heal; s.castSec = cast;
        s.e.areaUnits = Prune::BlastUnits(areaFt, 0.0f, false); s.element = resistAv == kAvResistFire ? "fire" : resistAv == kAvResistFrost ? "frost" : resistAv == kAvResistShock ? "shock" : "";
        s.summon = na == Prune::Nature::Summon; s.ctrl = na == Prune::Nature::Control;
        s.row = na == Prune::Nature::Control ? kRowNone : kRowSeated;   // SIM V4: the built-in spells' engine rows (Data.h SimRow). A fear keys no row; Paralyze is set where it is made
        return s;
    }

    // SIM V3 fixtures (hand-written, the SHAPE of Skyrim.esm's Flame Cloak and Circle of Protection, and of the concentration self buff of the
    // field report in ClickUp 1dfcuabd22x; the numbers are fixtures, not read from the game). They enter a book only by name (ensure "cloak" /
    // "circle" / "stream") and only when the loaded world has no spell of that shape: no book's random draw sees them.
    inline const std::vector<SimSpell>& AreaFixtures() {
        static const std::vector<SimSpell> v = [] { using N = Prune::Nature;
            SimSpell cloak = Fx("FixFlameCloak", N::Buff, kAvDestruction, kAvResistFire, 289, 0, 0, 10, 0.5f, 50); cloak.areaKind = 1; cloak.areaDps = 8; cloak.areaDur = 60; cloak.e.meleeBuff = true; cloak.e.resistAv = -1; cloak.e.role = Prune::RoleOf(N::Buff, -1);
            SimSpell circle = Fx("FixCircleOfProtection", N::Buff, kAvRestoration, -1, 171, 0, 0, 20, 0.5f, 50); circle.areaKind = 2; circle.areaArmor = 60; circle.areaDur = 60;
            SimSpell stride = Fx("FixChannelledStride", N::Buff, kAvAlteration, -1, 30, 0, 0, 0, 2.0f, 25); stride.e.concentration = true; stride.buffDur = 15;
            // the field case of 11-17b (Jesper): a WEAK channelled heal at an ally (the shape of Skyrim.esm's Healing Hands: 10 health a second; the lab's stream
            // convention is 2 s lumps, as "Healing" above). By name only (ensure "healStream").
            SimSpell hands = Fx("FixHealingHands", N::Heal, kAvRestoration, -1, 26, 0, 20, 0, 2.0f); hands.e.concentration = true; hands.healOther = true;
            return std::vector<SimSpell>{ cloak, circle, stride, hands }; }();
        return v;
    }
    inline Data BuiltinData() {
        Data b;   // rules = Skyrim.esm values (the struct's defaults)
        b.buckets = { 5, 12, 20, 28, 38, 50 };
        b.races.push_back({ "FixtureHuman", 100, 100, 100, 0.7f, 3, 5, 4, 370, 1, {} });
        const float w1[18] = { 3, 0, 0, 2, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, w2[18] = { 0, 0, 3, 0, 0, 0, 3, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0 }, w3[18] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 1, 3, 1, 2, 0 };
        for (int j = 0; j < 18; ++j) { b.cls[0].skillW[static_cast<std::size_t>(j)] = w1[j]; b.cls[1].skillW[static_cast<std::size_t>(j)] = w2[j]; b.cls[2].skillW[static_cast<std::size_t>(j)] = w3[j]; }
        b.cls[0].hW = 3; b.cls[0].mW = 0; b.cls[0].sW = 2; b.cls[1].hW = 2; b.cls[1].mW = 0; b.cls[1].sW = 3; b.cls[2].hW = 1; b.cls[2].mW = 3; b.cls[2].sW = 0;
        auto wp = [](const char* n, float dmg, float speed, int anim, int skill, float stagger, float weight) { Weapon w; w.name = n; w.dmg = dmg; w.speed = speed; w.anim = anim; w.skill = skill; w.stagger = stagger; w.weight = weight; return w; };
        for (int i = 0; i < 8; ++i) {   // iron .. daedric-like steps
            const float t = static_cast<float>(i);
            b.wOneHand.push_back(wp("FixSword", 7 + t, 1.0f, 1, kAvOneHanded, 0.75f, 9 + t)); b.wDagger.push_back(wp("FixDagger", 4 + t, 1.3f, 2, kAvOneHanded, 0, 2 + 0.5f * t));
            b.wTwoHand.push_back(wp("FixGreatsword", 15 + 1.3f * t, 0.7f, 5, kAvTwoHanded, 1.1f, 16 + 1.5f * t)); b.wBow.push_back(wp("FixBow", 6 + 1.6f * t, 0.9f, 7, kAvMarksman, 0, 5 + t));
            b.arrows.push_back(8 + 2 * t);
            b.armor["heavy_body"].push_back(25 + 3.4f * t); b.armor["heavy_head"].push_back(15 + 1.1f * t); b.armor["heavy_hands"].push_back(10 + 1.1f * t); b.armor["heavy_feet"].push_back(10 + 1.1f * t);
            b.armor["heavy_shield"].push_back(20 + 2 * t); b.armor["light_body"].push_back(20 + 2.6f * t); b.armor["light_head"].push_back(10 + 0.9f * t); b.armor["light_hands"].push_back(5 + 0.9f * t);
            b.armor["light_feet"].push_back(5 + 0.9f * t); b.armor["light_shield"].push_back(15 + 1.5f * t);
        }
        for (float m : { 25.0f, 50.0f, 75.0f, 100.0f, 150.0f }) for (auto& pt : b.pots) pt.emplace_back(m, 0.0f);
        b.pAttack["6"] = { {0, 1.2f}, {20, 1.4f}, {40, 1.6f}, {60, 1.8f}, {80, 2.0f} }; b.pAttack["7"] = b.pAttack["6"]; b.pAttack["8"] = b.pAttack["6"];
        for (const char* sc : { "Destruction", "Restoration", "Alteration", "Illusion", "Conjuration" }) b.pSpellCost[sc] = { {0, 0.5f}, {25, 0.5f}, {50, 0.5f}, {75, 0.5f}, {100, 0.5f} };
        using N = Prune::Nature;
        SimSpell flames = Fx("Flames", N::Offense, kAvDestruction, kAvResistFire, 28, 16, 0, 0, 2.0f); flames.e.concentration = true; flames.e.reach = 500;
        SimSpell fb = Fx("Firebolt", N::Offense, kAvDestruction, kAvResistFire, 41, 25, 0, 0, 0.5f, 25); fb.dot = 2.5f; fb.dotDur = 4;
        SimSpell is = Fx("IceSpike", N::Offense, kAvDestruction, kAvResistFrost, 48, 25, 0, 0, 0.5f, 25); is.spDmg = 25;
        SimSpell lb = Fx("LightningBolt", N::Offense, kAvDestruction, kAvResistShock, 51, 25, 0, 0, 0.5f, 25); lb.mpDmg = 12;
        SimSpell fball = Fx("Fireball", N::Offense, kAvDestruction, kAvResistFire, 133, 40, 0, 15, 0.5f, 50); fball.dot = 4; fball.dotDur = 4;
        SimSpell heal = Fx("Healing", N::Heal, kAvRestoration, -1, 24, 0, 20, 0, 2.0f); heal.e.concentration = true; heal.e.selfDelivery = true; heal.e.reach = 0;
        SimSpell fheal = Fx("FastHealing", N::Heal, kAvRestoration, -1, 73, 0, 50, 0, 0.5f, 25); fheal.e.selfDelivery = true; fheal.e.reach = 0;
        SimSpell hh = Fx("HealOther", N::Heal, kAvRestoration, -1, 80, 0, 75, 0, 0.5f, 50); hh.healOther = true;
        SimSpell oak = Fx("Oakflesh", N::Buff, kAvAlteration, -1, 103, 0, 0, 0); oak.armor = 40; oak.buffDur = 60; oak.e.meleeBuff = true;
        SimSpell fear = Fx("Fear", N::Control, kAvIllusion, -1, 156, 0, 0, 0, 0.5f, 25); fear.ctrlFlee = true; fear.ctrlDur = 30; fear.ctrlMaxLevel = 9;
        SimSpell para = Fx("Paralyze", N::Control, kAvAlteration, -1, 450, 0, 0, 0, 0.5f, 75); para.ctrlPar = true; para.row = kRowParalyze; para.ctrlDur = 10;
        SimSpell atro = Fx("ConjureFlameAtronach", N::Summon, kAvConjuration, -1, 150, 0, 0, 0, 0.5f, 25);
        for (SimSpell* s : { &flames, &fb, &is, &lb, &fball, &heal, &fheal, &hh, &oak, &fear, &para, &atro }) { ++b.rawSpells; ++b.taughtSpells; AddPoolSpell(b, SimSpell(*s)); }
        // card G7 fixtures (hand-written, the SHAPE of Skyrim.esm's Raise Zombie .. Dead Thrall ladder: a level cap that grows with the tier, 60 s; the numbers are fixtures, not read from the game)
        if (g_t2.reanimate) for (const auto& rz : { std::tuple<const char*, float, float, int>{ "FixRaiseZombie", 103.0f, 6.0f, 0 }, { "FixReanimateCorpse", 144.0f, 13.0f, 25 }, { "FixRevenant", 235.0f, 21.0f, 50 }, { "FixDreadZombie", 314.0f, 30.0f, 75 }, { "FixDeadThrall", 1000.0f, 40.0f, 100 } }) {
            SimSpell z = Fx(std::get<0>(rz), N::Unknown, kAvConjuration, -1, std::get<1>(rz), 0, 0, 0, 0.5f, std::get<3>(rz)); z.reanimate = true; z.ctrlMaxLevel = std::get<2>(rz); z.summonDur = 60; z.e.drop = Prune::Drop::UnknownNature;
            ++b.rawSpells; ++b.taughtSpells; AddPoolSpell(b, std::move(z)); }
        b.foeSpells = { fb, is, lb, hh, flames, fball }; for (auto& s : b.foeSpells) s.e.cost = s.cost0;
        for (const SimSpell* s : { &fball, &fheal, &para, &lb }) { SimSpell sc = *s; sc.e.source = SpellSource::Scroll; sc.e.cost = 0; sc.cost0 = 0; sc.e.name = "Scroll" + s->e.name; b.scrolls.push_back(sc); }
        SimSpell breath = Fx("FireBreath", N::Offense, -1, kAvResistFire, 0, 60, 0, 12, 0.8f); breath.recovery = 8; breath.dot = 6; breath.dotDur = 5; b.foeSpells.push_back(breath);
        SimSpell ice = Fx("IceStorm", N::Offense, kAvDestruction, kAvResistFrost, 0, 20, 0, 0, 0.6f); ice.recovery = 4; ice.spDmg = 20; b.foeSpells.push_back(ice);
        // the roster: {name, race, level, hp, mp, sp, weapon dmg/speed/anim, skill, AR, flags}
        auto mk = [&](const char* nm, const char* race, int lvl, float hp, float mp, float sp, Weapon m, Weapon r, float skill, float ar, int pieces) {
            ActorSpec a; a.name = nm; a.race = race; a.level = lvl; a.hp = hp; a.mp = mp; a.sp = sp; a.melee = std::move(m); a.ranged = std::move(r); a.skill.fill(skill); a.ar = ar; a.pieces = pieces;
            a.hpR = 0; a.ammoDmg = a.ranged.Has() ? 8.0f : 0.0f; a.hasStyle = true; a.conf = 3; return a; };
        const Weapon none;
        for (int t = 0; t < 6; ++t) {   // one tier per level bucket
            const int L = b.buckets[static_cast<std::size_t>(t)]; const float l = static_cast<float>(L);
            const float sk = std::min(100.0f, 20 + 1.5f * l);
            ActorSpec bandit = mk("FixBandit", "NordRace", L, 35 + 18 * l, 25, 70 + 5 * l, wp("sword", 7 + 0.2f * l, 1, 1, kAvOneHanded, 0.75f, 10), none, sk, 20 + 4 * l, 3); bandit.name = "Bandit";
            ActorSpec archer = mk("BanditMissile", "NordRace", L, 35 + 14 * l, 25, 70 + 5 * l, wp("dagger", 4 + 0.1f * l, 1.3f, 2, kAvOneHanded, 0, 2), wp("bow", 7 + 0.25f * l, 1, 7, kAvMarksman, 0, 6), sk, 15 + 3 * l, 3); archer.st.wRanged = 2;
            ActorSpec mage = mk("BanditMage", "NordRace", L, 35 + 10 * l, 60 + 12 * l, 50, wp("dagger", 4, 1.3f, 2, kAvOneHanded, 0, 2), none, sk, 0, 0); mage.spells = { 0, 1 }; mage.st.wMagic = 3;
            ActorSpec healer = mk("FixHealer", "NordRace", L, 35 + 10 * l, 80 + 12 * l, 50, wp("dagger", 4, 1.3f, 2, kAvOneHanded, 0, 2), none, sk, 0, 0); healer.spells = { 3, 2 }; healer.st.wMagic = 3;
            ActorSpec draugr = mk("FixDraugr", "DraugrRace", L, 50 + 20 * l, 0, 150, wp("ancient sword", 8 + 0.3f * l, 1, 1, kAvOneHanded, 0.75f, 12), none, sk, 10 + 3 * l, 0); draugr.undead = true; draugr.creature = true; draugr.conf = 4; draugr.rFrost = 50; draugr.rPoison = 100; draugr.run = 345;
            ActorSpec wolf = mk("FixWolf", "WolfRace", L, 12 + 10 * l, 0, 100, none, none, sk, 0, 0); wolf.unarmed = 5 + 0.8f * l; wolf.animal = wolf.creature = true; wolf.run = 556;
            ActorSpec troll = mk("FixTroll", "TrollRace", L, 250 + 10 * l, 0, 250, none, none, sk, 30, 0); troll.unarmed = 20 + 1.5f * l; troll.creature = true; troll.rFire = -50; troll.hpR = 2; troll.mass = 2.5f; troll.run = 400;
            ActorSpec fatro = mk("FixFrostAtronach", "AtronachFrostRace", L, 150 + 10 * l, 100, 200, none, none, sk, 60, 0); fatro.unarmed = 20 + 1.5f * l; fatro.creature = fatro.daedra = true; fatro.rFrost = 100; fatro.rFire = -33; fatro.immunePar = true; fatro.mass = 3; fatro.run = 325;
            ActorSpec dragon = mk("FixDragon", "DragonRace", L, 800 + 60 * l, 150, 200, none, none, sk, 100, 0); dragon.unarmed = 40 + 2 * l; dragon.creature = dragon.dragon = true; dragon.rFire = 50; dragon.rFrost = -25; dragon.immunePar = true; dragon.mass = 8; dragon.spells = { 6 }; dragon.st.wShout = 2; dragon.run = 384;
            ActorSpec boss = mk("BanditChief", "NordRace", L + 8, 150 + 30 * l, 50, 150 + 6 * l, wp("battleaxe", 18 + 0.5f * l, 0.7f, 6, kAvTwoHanded, 1.15f, 22), none, std::min(100.0f, sk + 15), 60 + 6 * l, 4); boss.conf = 4;
            ActorSpec* all[] = { &bandit, &archer, &mage, &healer, &draugr, &wolf, &troll, &fatro, &dragon, &boss };
            for (ActorSpec* a : all) b.specs.push_back(*a);
        }
        // encounters: a few fixture groups per bucket (indices into the tier's 10 specs)
        const std::vector<std::vector<int>> groups = { {0, 0, 1}, {0, 2}, {4, 4, 4}, {5, 5, 5, 5}, {6}, {0, 1, 2, 3}, {4, 4, 0}, {9, 0, 1}, {7}, {0, 0}, {0}, {1, 1, 0}, {5, 5}, {2, 3, 0} };
        for (const auto& g : groups) { Encounter en; en.cell = "fixture"; for (int t = 0; t < 6; ++t) { std::vector<EncMember> row; int k = 0; for (int gi : g) { row.push_back({ t * 10 + gi, static_cast<float>(-150 + 150 * (k % 3)), static_cast<float>(-200 + 200 * (k / 3)) }); ++k; } en.byBucket.push_back(row); } b.encounters.push_back(en); }
        TagRoles(b);
        return b;
    }

    // ── a follower of one class at one level ────────────────────────────────────────────────────────────
    enum class Cls { Melee = 0, Ranged = 1, Mage = 2 };

    struct KitChoice {         // what the class row lets him carry (from the real class table: SimClass)
        bool oneHand = true, twoHand = false, dagger = false, bow = false, crossbow = false, staff = false, shield = false, heavy = true, light = false;
        float mageBlend = 0;   // hybrids: this share of his class weights is the mage row's (MODEL)
    };

    // ── FIELD-SIZE BOOKS (sim v4 batch C, iaus-sim-v4.md 7.1 and 14) ─────────────────────────────────────────────────────────────────
    // The lab's own draw (`--books lab`, the default) gives a caster 2 to 8 spells he can pay for. A fielded follower holds a hundred: Jesper
    // (750012C6, _evidence/deck-run-1119-jesper, `[spellbook]` at 16:42:01) holds 74 offense, 4 control, 13 heal, 8 buff and 3 ward spells. So the
    // field's choice is "which of 74" and the lab's was "which of 3". `--books field` draws books of that size and mix from the world's own taught
    // spell records: per nature, kFieldBook's count times a size factor drawn per follower (kFieldBookSize, percent), without replacement, from the
    // spells of that nature his skill allows (the record's tier within 10 points of his skill in its school: the lab's own reach rule). Class enters
    // through his skills and his gate, level through his skills and magicka. A spell he cannot PAY for stays in the book, as in the field (the
    // generator drops it). Costs, magnitudes and perk multipliers are the list's (the loop below). Seeded by the fight's own stream.
    // `--books heldout`: the same rule over the OTHER half of the spell records (a record's half is a hash of its editor id: BookHalf), so a
    // tuning can be checked on spells it never saw. A world whose pool is smaller than the mix (the built-in fixtures) gives what it has.
    // To change the mix or the size: this table. A real follower's dump becomes a book through tools/list_balance (not built here, iaus-sim-v4.md 15.3).
    struct BookMix { Prune::Nature nature; int n; };
    inline constexpr BookMix kFieldBook[] = { { Prune::Nature::Offense, 74 }, { Prune::Nature::Control, 4 }, { Prune::Nature::Heal, 13 }, { Prune::Nature::Buff, 8 }, { Prune::Nature::Ward, 3 },
                                              { Prune::Nature::Summon, 6 } };   // the first five are Jesper's counts; Summon is an ASSUMPTION (his line holds none; a Conjurer's book needs them)
    inline constexpr int kFieldBookSize[2] = { 60, 120 };       // percent of the mix, drawn per follower (ASSUMPTION: one field book is one sample)
    inline constexpr float kFieldBookHybrid = 0.35f;            // a casting class off the Mage line holds this share of it (ASSUMPTION)
    inline int g_books = 0;                                     // 0 lab | 1 field (the train half of the records) | 2 heldout (the other half)
    [[nodiscard]] inline int BookHalf(const std::string& edid) { std::uint32_t h = 2166136261u; for (unsigned char ch : edid) { h ^= ch; h *= 16777619u; } return static_cast<int>((h >> 7) & 1u); }   // FNV-1a

    struct FollowerBuild {
        ActorSpec spec;
        Book book;
        std::vector<SimSpell> spells;   // parallel to book.entries
        float potH = 100, potM = 100, potS = 100;
        float potDur[3] = { 0, 0, 0 };   // health / magicka / stamina: 0 = the potion restores at once, else pot* per second for this many seconds (the record's duration)
        int   staffIdx = -1;
        bool  player = false;           // his spells cost what they cost the player (Data.h SpellPrices)
        float base[3] = {}, perLevel[3] = {};   // his pools by his record: at level 1, and what a level adds (Dress.h SplitHms)
    };

    template <class T> const T& LadderAt(const std::vector<T>& v, int level, float top = 0.75f) {
        const float q = std::clamp(static_cast<float>(level - 1) / 45.0f, 0.0f, 1.0f) * top;
        return v[static_cast<std::size_t>(std::lround(q * static_cast<float>(v.size() - 1)))];
    }

    // Does a pool spell answer a scenario's "he must know one of these" token?
    inline bool SpellIs(const SimSpell& s, const std::string& tok) {
        const bool off = s.e.nature == Prune::Nature::Offense;
        if (tok == "area") return off && s.e.areaUnits > 0 && !s.e.selfDelivery; if (tok == "paralyze") return s.ctrlPar; if (tok == "fear") return s.ctrlFlee && !s.turnUndead;
        if (tok == "heal") return s.e.nature == Prune::Nature::Heal && s.e.selfDelivery; if (tok == "healOther") return s.healOther;
        if (tok == "healStream") return s.healOther && s.e.concentration; if (tok == "healShot") return s.healOther && !s.e.concentration;   // the field scenarios: a channelled heal at an ally / a fire-and-forget one
        if (tok == "fire" || tok == "frost" || tok == "shock") return off && s.element == tok && s.e.areaUnits <= 0 && !s.e.touch && !s.e.selfDelivery;
        if (tok == "armor") return s.armor > 0; if (tok == "summon") return s.summon; if (tok == "reanimate") return s.reanimate;
        if (tok == "cloak") return s.areaKind == 1; if (tok == "circle") return s.areaKind == 2; if (tok == "stream") return s.e.concentration && s.e.selfDelivery && s.e.nature == Prune::Nature::Buff && s.areaKind == 0;
        return false;
    }

    // --potion-over S (EXPERIMENT): every at-once restore potion of the loaded world is delivered over S seconds instead (the same total).
    // The built-in potions are at once and LoreRim's are 100 over 10 s: this separates "the potion's delivery" from "the list's foes"
    // when a drink line behaves differently on two worlds. 0 = the world's own potions.
    inline float g_potionOver = 0.0f;
    inline FollowerBuild BuildFollower(const Data& D, Cls fam, const KitChoice& kc, const ClassGate& gate, int level, Rng& R, bool withKit = true, const std::vector<std::string>* ensure = nullptr, bool player = false) {
        FollowerBuild fb; fb.player = player; ActorSpec& a = fb.spec; const Rules& r = D.rules;
        const FRace& rc = D.races[static_cast<std::size_t>(R.I(0, static_cast<int>(D.races.size()) - 1))]; FClass c = D.cls[static_cast<int>(fam)];
        if (kc.mageBlend > 0) { const FClass& m = D.cls[2]; auto norm = [](const FClass& k) { float s = 0; for (float w : k.skillW) s += w; return std::max(1.0f, s); };
            const float ns = norm(c), nm = norm(m), th = std::max(1.0f, c.hW + c.mW + c.sW), tm = std::max(1.0f, m.hW + m.mW + m.sW), q = kc.mageBlend;
            for (std::size_t i = 0; i < 18; ++i) c.skillW[i] = (1 - q) * c.skillW[i] / ns + q * m.skillW[i] / nm;
            c.hW = (1 - q) * c.hW / th + q * m.hW / tm; c.mW = (1 - q) * c.mW / th + q * m.mW / tm; c.sW = (1 - q) * c.sW / th + q * m.sW / tm; }
        a.name = "Follower"; a.race = rc.edid; a.level = level; const float L1 = static_cast<float>(level - 1), tot = std::max(1.0f, c.hW + c.mW + c.sW);
        a.hp = rc.hp + L1 * (r.hpPerLevel + r.hmsPerLevel * c.hW / tot); a.mp = rc.mp + L1 * r.hmsPerLevel * c.mW / tot; a.sp = rc.sp + L1 * r.hmsPerLevel * c.sW / tot;
        fb.base[0] = rc.hp; fb.base[1] = rc.mp; fb.base[2] = rc.sp; fb.perLevel[0] = r.hpPerLevel + r.hmsPerLevel * c.hW / tot; fb.perLevel[1] = r.hmsPerLevel * c.mW / tot; fb.perLevel[2] = r.hmsPerLevel * c.sW / tot;
        a.hpR = rc.hpR; a.mpR = rc.mpR; a.spR = rc.spR; a.unarmed = rc.unarmed; a.run = rc.run > 40 ? rc.run : 370; a.mass = rc.mass > 0 ? rc.mass : 1;
        float wsum = 0; for (float w : c.skillW) wsum += w; wsum = std::max(1.0f, wsum);
        for (std::size_t i = 0; i < 18; ++i) { float boost = 0; for (const auto& bo : rc.boosts) if (bo.first == static_cast<int>(i) + 6) boost = static_cast<float>(bo.second);
            a.skill[i] = std::min(100.0f, r.skillStart + boost + L1 * r.skillPerLevel * c.skillW[i] / wsum); }
        Kit& k = fb.book.kit;
        if (withKit) {
            if (kc.twoHand && !kc.oneHand && !D.wTwoHand.empty()) { a.melee = LadderAt(D.wTwoHand, level); k.melee = true; }
            else if (kc.oneHand && !D.wOneHand.empty()) { a.melee = LadderAt(D.wOneHand, level); k.melee = true; }
            else if (kc.dagger && !D.wDagger.empty()) { a.melee = LadderAt(D.wDagger, level); k.melee = true; }
            if (kc.bow && !D.wBow.empty()) { a.ranged = LadderAt(D.wBow, level); k.bow = true; k.arrows = R.I(20, 80); if (!D.arrows.empty()) a.ammoDmg = LadderAt(D.arrows, level); }
            else if (kc.crossbow && !D.wCrossbow.empty()) { a.ranged = LadderAt(D.wCrossbow, level); k.crossbow = true; k.bolts = R.I(20, 60); if (!D.bolts.empty()) a.ammoDmg = LadderAt(D.bolts, level); }
            a.shield = kc.shield && !a.melee.TwoH() && a.melee.Has();
            if (kc.heavy || kc.light) {
                const char* t = kc.heavy ? "heavy" : "light"; const int av = kc.heavy ? kAvHeavy : kAvLight; float base = 0; int n = 0;
                for (const char* s : { "_body", "_head", "_hands", "_feet" }) { auto i = D.armor.find(std::string(t) + s); if (i != D.armor.end() && !i->second.empty()) { base += LadderAt(i->second, level); ++n; } }
                if (a.shield) { auto i = D.armor.find(std::string(t) + "_shield"); if (i != D.armor.end() && !i->second.empty()) { base += LadderAt(i->second, level); ++n; } }
                a.ar = base * (r.armorSkillLo + (r.armorSkillHi - r.armorSkillLo) * a.Skill(av) / 100.0f) * PerkBest(D.pArmor, std::to_string(av), a.Skill(av)); a.pieces = n;
            }
        }
        if (a.melee.Has()) { a.atkMult = PerkBest(D.pAttack, std::to_string(a.melee.skill), a.Skill(a.melee.skill)); a.powMult = PerkBest(D.pPower, std::to_string(a.melee.skill), a.Skill(a.melee.skill)); }
        if (a.ranged.Has()) a.rangedAtkMult = PerkBest(D.pAttack, std::to_string(a.ranged.skill), a.Skill(a.ranged.skill));   // read only under --ranged-perks
        a.hasStyle = true; a.st.wMagic = fam == Cls::Mage ? 3.0f : 0.5f; a.st.wRanged = fam == Cls::Ranged ? 3.0f : 1.0f; a.conf = 3;   // the player model's style; a follower's is his class package (Setup.h MfoPackage)
        k.potionsHealth = R.I(0, 4); k.potionsStamina = R.I(0, 2); k.potionsMagicka = R.I(0, 3);
        for (int i = 0; i < 3; ++i) if (!D.pots[i].empty()) { const auto& pt = LadderAt(D.pots[i], level, 0.9f); (i == 0 ? fb.potH : i == 1 ? fb.potM : fb.potS) = pt.first; fb.potDur[i] = pt.second;
            if (g_potionOver > 0.0f && !(fb.potDur[i] > 0.0f)) { (i == 0 ? fb.potH : i == 1 ? fb.potM : fb.potS) = pt.first / g_potionOver; fb.potDur[i] = g_potionOver; } }   // (magnitude, duration): a restore-over-time potion is magnitude PER SECOND for its duration (sim batch: the duration was dropped, so a list's 5-per-second potion healed 5)
        // spells: what he could plausibly have learnt (tier within reach of his skill, affordable), as sim v1 chose them. costOf is the LAB's cost under every
        // `costCurve`: the book is a model of what he knows, and a cost fix must not change which spells that is (trap T4). What he PAYS is SpellPrices, below.
        // SG-3: the novice perk of the school the spell names (it asks for no skill, so he holds it). 1 = none, or the switch is off.
        auto noviceOf = [&](const SimSpell& s) { static const char* sn[5] = { "Alteration", "Conjuration", "Destruction", "Illusion", "Restoration" };
            if (!g_novicePerk || s.novicePerk < 18 || s.novicePerk > 22) return 1.0f;
            const auto i = D.pSpellCostNovice.find(sn[s.novicePerk - 18]); return i != D.pSpellCostNovice.end() ? i->second : 1.0f; };
        auto costOf = [&](const SimSpell& s) { if (const float nv = noviceOf(s); nv != 1.0f) return s.cost0 * SkillCostMult(r, a.Skill(s.school)) * nv;
            const float sk = s.school >= 0 ? a.Skill(s.school) : 15.0f;
            float m = SkillCostMult(r, sk);
            if (s.school >= 18 && s.school <= 22) { static const char* sn[5] = { "Alteration", "Conjuration", "Destruction", "Illusion", "Restoration" };
                auto i = D.pSpellCost.find(sn[s.school - 18]); if (i != D.pSpellCost.end()) for (const auto& p : i->second) if (p.first <= sk && std::fabs(p.first - static_cast<float>(s.skillReq)) < 1.0f) { m *= p.second; break; } }
            return s.cost0 * m; };
        // SIM V3 (perk-effects.md 9): the ModSpellCost share of costOf alone (the perk row of his school at this spell's tier), for Snapshot::perks.spellCost
        auto perkCostOf = [&](const SimSpell& s) { if (const float nv = noviceOf(s); nv != 1.0f) return nv;
            const float sk = s.school >= 0 ? a.Skill(s.school) : 15.0f;
            if (s.school >= 18 && s.school <= 22) { static const char* sn[5] = { "Alteration", "Conjuration", "Destruction", "Illusion", "Restoration" };
                auto i = D.pSpellCost.find(sn[s.school - 18]); if (i != D.pSpellCost.end()) for (const auto& p : i->second) if (p.first <= sk && std::fabs(p.first - static_cast<float>(s.skillReq)) < 1.0f) return p.second; }
            return 1.0f; };
        const bool casts = gate.spellsOnClass;
        std::vector<const SimSpell*> afford;
        for (const SimSpell& s : D.spells) if (static_cast<float>(s.skillReq) <= (s.school >= 0 ? a.Skill(s.school) : 15.0f) + 10 && costOf(s) <= a.mp * 0.7f) afford.push_back(&s);
        if (afford.empty()) for (const SimSpell& s : D.spells) afford.push_back(&s);
        if (g_books != 0 && casts) {   // a book of the field's size and mix (kFieldBook)
            const float size = static_cast<float>(R.I(kFieldBookSize[0], kFieldBookSize[1])) / 100.0f * (fam == Cls::Mage ? 1.0f : kFieldBookHybrid);
            for (const BookMix& m : kFieldBook) {
                std::vector<const SimSpell*> cnd;
                for (const SimSpell& s : D.spells) if (s.e.nature == m.nature && s.e.drop == Prune::Drop::Keep && static_cast<float>(s.skillReq) <= (s.school >= 0 ? a.Skill(s.school) : 15.0f) + 10
                                                       && BookHalf(s.e.name) == (g_books == 2 ? 1 : 0)) cnd.push_back(&s);
                int want = std::max(1, static_cast<int>(std::lround(static_cast<float>(m.n) * size)));
                for (std::size_t i = 0; want > 0 && i < cnd.size(); ++i, --want) { std::swap(cnd[i], cnd[static_cast<std::size_t>(R.I(static_cast<int>(i), static_cast<int>(cnd.size()) - 1))]); fb.spells.push_back(*cnd[i]); }
            }
            bool heal = false; for (const SimSpell& s : fb.spells) heal |= s.e.nature == Prune::Nature::Heal && costOf(s) <= a.mp;   // as the lab's draw: one heal he can pay for, when the list has one
            if (!heal) { std::vector<const SimSpell*> cnd; const int half = g_books == 2 ? 1 : 0;   // from the book's OWN half of the records (choice review: the fallback leaked one heal across train / held out). A half with no heal he can pay for gives none
                for (auto* s : afford) if (s->e.nature == Prune::Nature::Heal && BookHalf(s->e.name) == half) cnd.push_back(s); if (!cnd.empty()) fb.spells.push_back(*cnd[static_cast<std::size_t>(R.I(0, static_cast<int>(cnd.size()) - 1))]); }
        } else if (fam == Cls::Mage && casts) {
            for (auto nat : { Prune::Nature::Offense, Prune::Nature::Heal, Prune::Nature::Buff, Prune::Nature::Control, Prune::Nature::Ward }) {   // a ward too when the list has one (card I6)
                std::vector<const SimSpell*> cnd; for (auto* s : afford) if (s->e.nature == nat) cnd.push_back(s);
                if (!cnd.empty()) fb.spells.push_back(*cnd[static_cast<std::size_t>(R.I(0, static_cast<int>(cnd.size()) - 1))]);
            }
            for (int i = R.I(2, 8); i > 0 && !afford.empty(); --i) fb.spells.push_back(*afford[static_cast<std::size_t>(R.I(0, static_cast<int>(afford.size()) - 1))]);
        } else if (casts && !afford.empty()) {
            for (int i = R.I(2, 5); i > 0; --i) fb.spells.push_back(*afford[static_cast<std::size_t>(R.I(0, static_cast<int>(afford.size()) - 1))]);
        } else if (!D.spells.empty() && R.I(0, 2) == 0) {   // a non-caster sometimes knows a heal spell the gate must drop
            for (const SimSpell& s : D.spells) if (s.e.nature == Prune::Nature::Heal) { fb.spells.push_back(s); break; }
        }
        if (ensure) for (const std::string& tok : *ensure) {   // a scenario needs him to know one: the dearest he can afford twice, else the cheapest
            bool have = false; for (const SimSpell& s : fb.spells) have |= SpellIs(s, tok); if (have) continue;
            const SimSpell* pick = nullptr; const SimSpell* cheap = nullptr;
            const bool v3tok = tok == "cloak" || tok == "circle" || tok == "stream" || tok == "healStream"; bool inList = false;   // SIM V3: the list's own spell of that shape first, else the fixture
            if (v3tok) for (const SimSpell& s : D.spells) inList |= SpellIs(s, tok);
            for (const SimSpell& s : (tok == "reanimate" ? D.reanimSpells : (v3tok && !inList) ? AreaFixtures() : D.spells)) { if (!SpellIs(s, tok)) continue; const float c0 = costOf(s); if (!cheap || c0 < costOf(*cheap)) cheap = &s; if (c0 <= a.mp * 0.45f && (!pick || c0 > costOf(*pick))) pick = &s; }
            if (!pick) pick = cheap; if (pick) fb.spells.push_back(*pick);
        }
        if (kc.staff && withKit && R.I(0, 1) == 0) {   // a staff: an entry with no magicka cost and charges
            SimSpell st; st.e.nature = Prune::Nature::Offense; st.e.role = RoleTag::Fire; st.e.resistAv = kAvResistFire; st.e.source = SpellSource::Staff; st.e.reach = 4096; st.element = "fire";
            st.dmg = 15.0f + static_cast<float>(level); st.castSec = 0.6f; st.e.name = "Staff"; st.e.charge = static_cast<float>(R.I(4, 14)); st.e.charged = true; st.e.count = 1; st.school = -1;
            fb.staffIdx = static_cast<int>(fb.spells.size()); fb.spells.push_back(st); k.staff = true; k.staffCharged = true; a.staff = true;
        }
        const std::size_t firstScroll = fb.spells.size();
        if (withKit && gate.scrollUser && !D.scrolls.empty()) for (int i = R.I(0, 2); i > 0; --i) { SimSpell sc = D.scrolls[static_cast<std::size_t>(R.I(0, static_cast<int>(D.scrolls.size()) - 1))]; sc.e.count = R.I(1, 2); fb.spells.push_back(sc); }   // ruling Q36: a casting class reads scrolls
        for (std::size_t i = 0; i < fb.spells.size(); ++i) {
            SimSpell& s = fb.spells[i]; s.e.form = 0x1000u + static_cast<std::uint32_t>(i); s.e.onClass = gate.spellsOnClass;
            // School affinity (iaus/SpellBook.cpp: SpellEntry::school = the costliest effect's magic skill as a School identity, -1 = none).
            // SimSpell::school is that skill's actor value (18 Alteration .. 22 Restoration); a staff entry has none. Generate.cpp ignores it for a scroll.
            { static constexpr std::int8_t kId[5] = { MFO::Iaus::kAlteration, MFO::Iaus::kConjuration, MFO::Iaus::kDestruction, MFO::Iaus::kIllusion, MFO::Iaus::kRestoration };
              s.e.school = s.school >= 18 && s.school <= 22 ? kId[s.school - 18] : static_cast<std::int8_t>(-1); }
            if (static_cast<int>(i) != fb.staffIdx && i < firstScroll) {
                s.e.cost = costOf(s); s.perkCost = perkCostOf(s);
                { const Prices p = SpellPrices(r, s, a.Skill(g_costCurve == 1 ? s.EngSchool() : s.school), s.perkCost, s.e.cost, player); s.costEngine = p.engine; s.price = p.charge; }
                static const char* sn[5] = { "Alteration", "Conjuration", "Destruction", "Illusion", "Restoration" };
                if (s.school >= 18 && s.school <= 22) {   // ModSpellMagnitude perks of his school (and element)
                    const float sk = a.Skill(s.school); const std::string sc = sn[s.school - 18];
                    const std::string el = s.element == "fire" ? "MagicDamageFire" : s.element == "frost" ? "MagicDamageFrost" : s.element == "shock" ? "MagicDamageShock" : "";
                    const float m = PerkBest(D.pSpellMag, sc + ":all", sk) * (el.empty() ? 1.0f : PerkBest(D.pSpellMag, sc + ":" + el, sk));
                    s.dmg *= m; s.dot *= m; s.heal *= m; s.hot *= m; s.perkMag = m;
                }
            }
            fb.book.entries.push_back(s.e);
        }
        return fb;
    }

}
