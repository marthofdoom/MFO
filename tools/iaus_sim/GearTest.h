#pragma once
// iaus_sim/GearTest.h -- THE CLOTHES (EQ-3, Dress.h), its rows: `--gear-test` prints one line per row and "GEAR-TEST <n> rows, failed <k>" (exit 1 on a failed row). HOST-ONLY.
// The gear here is made up (no game data in git): a small <list>.gear.json written into the temp folder for the built-in world's foes and read back by the real LoadGear.
//   file     what LoadGear refuses, what it lists as unmodelled and dead, what a foe's worn effects do to his record and to nobody else's
//   round    what EQ-4 asks for: several slots held, an exact offer, the columns, the level band, the flip count
//   build    the offer, the judge's two tables, each effect on the body and on the prices, --gear-swap, the attribute split
//   fight    no draw moves: the same fights with gear on or off; the recovery multiplier reaches World.h Regen
// TO ADD AN EFFECT THE LAB PLAYS: a piece of it below and a row that sees its number move.
#include "iaus_sim/Digest.h"
#include "iaus_sim/GearReport.h"

#include <chrono>
#include <filesystem>
#include <unistd.h>

namespace Sim {

    inline int RunGearTest(const Data& D0, const std::vector<SimClass>& classes) {
        int n = 0, bad = 0; const auto row = [&](const char* what, bool ok) { ++n; if (!ok) ++bad; std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what); };
        const auto near = [](double a, double b, double e) { return std::fabs(a - b) <= e; };
        const auto dig = [](const ActorSpec& a) { Digest::HashV h; Digest::Walk(h, a); return h.s; };
        const auto keep = std::make_tuple(g_gear, g_gearJudge, g_gearK, g_gearFitted, g_gearFittedGiven, g_gearSwaps, g_hmsSplit); const auto keep2 = std::make_tuple(g_costCurve, g_costParity, g_v3, g_v4);
        g_gear = true; g_gearJudge = 0; g_gearK = 4; g_gearFitted = GJ::GearTuning{}; g_gearFittedGiven = false; g_gearSwaps.clear(); g_hmsSplit = false; g_costCurve = 1; g_costParity = false; g_v4.env = false;
        const std::vector<SimClass> t1(classes.begin(), classes.begin() + 3);
        const auto cls = [&](const char* name) -> const SimClass& { for (const SimClass& c : classes) if (c.name == name) return c; std::printf("FAIL  no class %s in the table\n", name); std::exit(1); };
        Data D = D0; D.gear = nullptr; const auto power = [](const Data& d, const ActorSpec& a) { return PowerOf(d, a, nullptr); };
        const std::string dir = (std::filesystem::temp_directory_path() / ("gear-test-" + std::to_string(static_cast<unsigned long long>(std::chrono::steady_clock::now().time_since_epoch().count())))).string(); std::filesystem::create_directories(dir);
        const std::string path = dir + "/t.gear.json";
        // a caster among the foes, another who knows the same spell, and one who wears nothing
        std::size_t cast = D.specs.size(), other = cast; for (std::size_t i = 0; i < D.specs.size() && other == D.specs.size(); ++i) for (std::size_t j = 0; j < D.specs.size(); ++j)
            if (i != j && !D.specs[i].spells.empty() && !D.specs[j].spells.empty() && D.specs[i].spells[0] == D.specs[j].spells[0] && D.specs[i].name != D.specs[j].name) { cast = i; other = j; break; }
        if (other == D.specs.size()) { D.specs.push_back(D.specs[0]); D.specs.push_back(D.specs[0]); cast = D.specs.size() - 2; other = cast + 1; D.specs[cast].name = "CasterA"; D.specs[other].name = "CasterB"; SimSpell z = D.foeSpells[0]; z.school = kAvDestruction; z.cost0 = z.e.cost = 100; z.dmg = 10; D.foeSpells.push_back(z);
            for (std::size_t i : { cast, other }) D.specs[i].spells = { static_cast<int>(D.foeSpells.size()) - 1 }; }
        const int school = D.foeSpells[static_cast<std::size_t>(D.specs[cast].spells[0])].EngSchool();
        struct Doc { int schema = kGearSchema; std::size_t specs = 0; std::string worn, slots[GJ::kSlots], follower = "0,1,2,3"; };
        const auto text = [&](const Doc& d) {
            // effects: hp health 24, mp magicka 25, mr magicka rate mult 156, ff fire 41, ds destruction 20, dc its cost modifier 110, dp its power modifier 149, ow one-handed modifier 96, cw conditioned, zz not a plain value change
            std::string s = "{\"schema\":" + std::to_string(d.schema) + ",\"specs\":" + std::to_string(d.specs) + ",\"av\":{\"hp\":[0,24,-1],\"mp\":[0,25,-1],\"mr\":[0,156,-1],\"ff\":[0,41,-1],\"ds\":[0,20,-1],\"dc\":[0,110,-1],\"dp\":[0,149,-1],\"ow\":[0,96,-1],\"ar\":[0,39,-1],\"zz\":[1,-1,-1],\"fc\":[0," + std::to_string(90 + school) + ",-1],\"bl\":[0,99,-1]}"
                ",\"readers\":[{\"av\":110,\"ep\":38,\"on\":20,\"per\":-0.01,\"hi\":80},{\"av\":110,\"ep\":38,\"on\":20,\"times\":0.2,\"lo\":80},{\"av\":149,\"ep\":29,\"on\":20,\"per\":0.01},{\"av\":96,\"ep\":35,\"on\":6,\"per\":0.01},{\"av\":" + std::to_string(90 + school) + ",\"ep\":38,\"on\":" + std::to_string(school) + ",\"per\":-0.01}],\"followerReads\":[" + d.follower + "],\"slots\":[";
            for (int i = 0; i < GJ::kSlots; ++i) s += (i ? ",[" : "[") + d.slots[i] + "]";
            return s + "],\"worn\":[" + d.worn + "],\"summonWorn\":[]}"; };
        const auto load = [&](const Doc& d, Data& to) { { std::ofstream f(path); f << text(d); } return LoadGear(to, dir + "/t.sim.json", "", power); };
        const auto quiet = [&](auto f) { std::fflush(stderr); const int fd = dup(2); if (FILE* nul = std::fopen("/dev/null", "w")) { dup2(fileno(nul), 2); std::fclose(nul); } const bool r = f(); std::fflush(stderr); dup2(fd, 2); close(fd); return r; };
        const auto piece = [](const char* id, int level, int type, float rating, int value, const char* slots, const char* fx) { char b[512]; std::snprintf(b, sizeof b, "{\"id\":\"%s\",\"level\":%d,\"listLevel\":1,\"type\":%d,\"rating\":%g,\"value\":%d,\"weight\":1,\"slots\":%s,\"fx\":[%s]}", id, level, type, static_cast<double>(rating), value, slots, fx); return std::string(b); };
        const auto wornRow = [&](std::size_t i, const std::string& name, const char* fx, const char* reads) { return "{\"spec\":" + std::to_string(i) + ",\"name\":\"" + name + "\",\"level\":" + std::to_string(D.specs[i].level) + ",\"fx\":[" + fx + "],\"reads\":[" + reads + "]}"; };
        Doc base; base.specs = D.specs.size();

        // ── file ──
        {   Doc old = base; old.schema = 1; Doc other1 = base; other1.specs = 1; Doc wrong = base; wrong.worn = wornRow(cast, "nobody of that name", "{\"id\":\"mr\",\"mag\":50}", ""); Data X = D; bool r[6];
            r[0] = quiet([&] { return load(old, X); }); r[1] = quiet([&] { return load(other1, X); }); r[2] = quiet([&] { return load(wrong, X); }); r[3] = quiet([&] { return LoadGear(X, dir + "/none.sim.json", "", power); });
            row("refused: a file of an older schema", !r[0]); row("... of another world file, by its number of foes and by a foe's name", !r[1] && !r[2]); row("... and a missing one", !r[3]);
            g_gearJudge = 1; r[4] = quiet([&] { return load(base, X); }); g_gearJudge = 0; row("refused: the fitted judge without a table", !r[4]);
            g_gearSwaps = { { GJ::kRing, "no-such-piece" } }; r[5] = quiet([&] { return load(base, X); }); g_gearSwaps.clear(); row("refused: a swap to a piece the file does not hold", !r[5]); }
        {   Doc d = base; const std::string fc = "{\"id\":\"hp\",\"mag\":40},{\"id\":\"mr\",\"mag\":50},{\"id\":\"ff\",\"mag\":30},{\"id\":\"fc\",\"mag\":25},{\"id\":\"zz\",\"mag\":1}"; d.worn = wornRow(cast, D.specs[cast].name, fc.c_str(), "4"); Data X = D; const bool ok = load(d, X); const ActorSpec& a = X.specs[cast]; const ActorSpec& b = D.specs[cast];
            row("a foe's worn effects show in his record: magicka recovery x1.5, fire resistance +30, health +40", ok && a.hp == b.hp + 40.0f && near(a.rateMult[1], 1.5, 1e-6) && near(a.rFire, b.rFire + 30.0f, 1e-4));
            row("... his spells cost him a quarter less, by the perk he holds", ok && a.spellPerk.size() == a.spells.size() && near(a.spellPerk[0], (b.spellPerk.empty() ? 1.0f : b.spellPerk[0]) * 0.75f, 1e-6) && near(X.foeSpells[static_cast<std::size_t>(a.spells[0])].e.cost, 0.75f * D.foeSpells[static_cast<std::size_t>(b.spells[0])].e.cost, 1e-3));
            bool same = true; for (std::size_t i = 0; i < D.specs.size(); ++i) if (i != cast) same = same && dig(X.specs[i]) == dig(D.specs[i]); for (std::size_t i = 0; i < D.foeSpells.size(); ++i) same = same && X.foeSpells[i].e.cost == D.foeSpells[i].e.cost;
            row("... and nobody else's record or spell moves", ok && same && X.gear->foes == 1);
            row("what the lab cannot play is in the unmodelled list", ok && X.gear->unmodelled.count("value -1 archetype 1 (worn by foes)") == 1);
            const Power p0 = PowerOf(D, b, nullptr), p1 = PowerOf(X, a, nullptr); row("the strength bands read him bare", p0.hpEff == p1.hpEff && p0.dps == p1.dps);
            Doc e = d; e.worn = wornRow(cast, D.specs[cast].name, "{\"id\":\"fc\",\"mag\":25}", ""); Data Y = D; const bool ok2 = load(e, Y); row("without the perk that reads it the same effect is dead, listed, and changes nothing", ok2 && Y.gear->foes == 0 && dig(Y.specs[cast]) == dig(b) && Y.gear->dead.size() == 1); }

        // ── build ──
        const SimClass& mage = cls("mage-off"); const SimClass& war = cls("melee-off"); const std::uint64_t kSeed = 11;
        {   Data X = D; const bool ok = load(base, X); bool same = ok; for (const SimClass* c : { &mage, &war }) for (std::uint64_t s = 1; s <= 20; ++s) { const Sample q = SampleOf(X, *c, 12 + static_cast<int>(s), s); same = same && dig(q.bare.spec) == dig(q.worn.spec) && q.bare.spells.size() == q.worn.spells.size(); for (std::size_t i = 0; same && i < q.bare.spells.size(); ++i) same = q.bare.spells[i].price == q.worn.spells[i].price; }
            row("a file with no pieces dresses nobody: the build of before, to the bit", same); }
        Doc d = base;
        d.slots[GJ::kRing] = piece("r-cost", 1, 2, 0, 10, "64", "{\"id\":\"dc\",\"kind\":\"SchoolCost\",\"school\":20,\"mag\":20}") + "," + piece("r-gold", 1, 2, 0, 5000, "64", "") + "," + piece("r-late", 60, 2, 0, 90000, "64", "{\"id\":\"mp\",\"kind\":\"Magicka\",\"mag\":500}") + "," + piece("r-bad", 1, 2, 0, 1, "64", "{\"id\":\"mp\",\"kind\":\"NoSuchKind\",\"mag\":5}");
        d.slots[GJ::kBody] = piece("b-robe", 1, 2, 0, 20, "4", "{\"id\":\"mr\",\"kind\":\"MagickaRateMult\",\"mag\":75},{\"id\":\"mp\",\"kind\":\"Magicka\",\"mag\":60}") + "," + piece("b-silk", 1, 2, 0, 900, "4", "") + "," + piece("b-plate", 1, 1, 80, 900, "4", "{\"id\":\"hp\",\"kind\":\"Health\",\"mag\":40}") + "," + piece("b-hide", 1, 0, 300, 900, "4", "") + "," + piece("b-hood", 1, 2, 0, 5, "6", "{\"id\":\"mp\",\"kind\":\"Magicka\",\"mag\":10}");
        d.slots[GJ::kHead] = piece("h-dear", 1, 2, 0, 500, "2", ""); d.slots[GJ::kHands] = piece("g-one", 1, 1, 40, 10, "8", "{\"id\":\"ow\",\"kind\":\"Other\",\"mag\":50},{\"id\":\"bl\",\"kind\":\"Other\",\"mag\":10}");
        Data X = D; const bool ok = load(d, X); row("the made-up list loads", ok); if (!ok) return 1;
        const auto sample = [&](const SimClass& c, int lv = 30) { return SampleOf(X, c, lv, kSeed); };
        {   const Sample s = sample(mage); row("the shipped judge gives a mage the dearest cloth, whatever the robe would do for him (a ring goes by its effects first)", s.d.worn[GJ::kBody] == "b-silk" && s.d.worn[GJ::kRing] == "r-cost");
            row("a piece above his level is not offered, a piece whose effect nobody knows is refused and said", std::find(s.d.offers[GJ::kRing].begin(), s.d.offers[GJ::kRing].end(), "r-late") == s.d.offers[GJ::kRing].end() && s.d.refused == 1 && s.d.why == GJ::Refusal::BadEffect); }
        g_gearJudge = 1; g_gearFittedGiven = false; const bool set = SetGearTable("clothingByValue=0,goldTie=1,ratedEffects=1,fromWearer=1,wholeOutfit=1,swapMargin=0.05"); row("--gear-set reads the table; a row it does not know is an error", set && !quiet([&] { return SetGearTable("nope=1"); }) && g_gearFitted.swapMargin == 0.05f);
        const Sample f = sample(mage);
        row("a table that asks for the most useful gives him the robe and the ring that spares his magicka", f.d.worn[GJ::kBody] == "b-robe" && f.d.worn[GJ::kRing] == "r-cost");
        row("... they act on him: magicka +60, its recovery x1.75", near(f.worn.spec.mp, f.bare.spec.mp + 60.0f, 1e-3) && near(f.worn.spec.rateMult[1], 1.75, 1e-6));
        {   bool cost = false, rest = true; for (std::size_t i = 0; i < f.bare.spells.size(); ++i) { const SimSpell& a = f.bare.spells[i]; const SimSpell& b = f.worn.spells[i]; if (a.e.source != SpellSource::Spell) continue; if (a.EngSchool() == 20 && a.price > 0.0f) { cost = near(b.price, 0.8 * static_cast<double>(a.price), 0.02 * static_cast<double>(a.price)) && b.price < a.price && f.worn.book.entries[i].cost == b.e.cost; if (!cost) break; } else rest = rest && a.price == b.price; }
            row("... his destruction spells cost a fifth less, every other school the same", cost && rest); }
        row("what he knows of himself is read off his bare build", f.d.w.magicka == f.bare.spec.mp && f.d.w.health == f.bare.spec.hp && near(f.d.w.magickaBack, f.bare.spec.mp * f.bare.spec.mpR / 100.0f * X.rules.combatMp, 1e-4) && f.d.w.costPerks == 4 && f.d.w.powerPerks == 4);
        {   const auto facts = [](const GJ::WearerFacts& w) { return w.health >= 0 && w.stamina >= 0 && w.magicka >= 0 && w.healthBack >= 0 && w.staminaBack >= 0 && w.magickaBack >= 0 && w.healthFight >= 0 && w.staminaFight >= 0 && w.magickaFight >= 0 && w.spellPrice >= 0 && w.armorPct >= 0 && w.armorRoom >= 0; }; row("no fact is left as not known", facts(f.d.w) && facts(sample(war).d.w)); }
        {   bool in = true; for (std::uint64_t sd = 1; sd <= 20; ++sd) { const auto at = [&](int k) { g_gearK = k; const Sample s = SampleOf(X, mage, 30, sd); g_gearK = 4; return s; }; const Sample k1 = at(1), k2 = at(2), k3 = at(3); in = in && k1.d.offers[GJ::kBody].size() == 1 && k2.d.offers[GJ::kBody].size() == 2;
            for (int s = 0; s < GJ::kSlots; ++s) { for (const auto& [a, b] : { std::pair{ &k1, &k2 }, std::pair{ &k2, &k3 } }) for (const std::string& id : a->d.offers[s]) in = in && std::find(b->d.offers[s].begin(), b->d.offers[s].end(), id) != b->d.offers[s].end(); } }
            row("a smaller offer is part of a larger one, for any follower", in); }
        g_gearJudge = 0; { const Sample s = sample(mage); bool same = true; for (int q = 0; q < GJ::kSlots; ++q) same = same && s.d.offers[q] == f.d.offers[q]; row("both judges are offered the same pieces", same); } g_gearJudge = 1;
        {   const Sample w = sample(war); row("a fighter in heavy armor takes the plate and is offered neither the robe nor the hide", w.d.worn[GJ::kBody] == "b-plate" && w.d.offers[GJ::kBody] == std::vector<std::string>{ "b-plate" }); const float up = w.worn.spec.ar / std::max(1.0f, w.bare.spec.ar);
            row("... his armor and health rise, his plain helmet and boots stay on", w.worn.spec.hp == w.bare.spec.hp + 40.0f && up > 1.2f && w.worn.spec.pieces == w.bare.spec.pieces && (w.d.worn[GJ::kFeet] == "kit" || X.armor.find("heavy_feet") == X.armor.end()));
            row("... a fifty percent one-handed effect on his gloves is half more damage with his one-handed weapon", w.d.worn[GJ::kHands] == "g-one" && w.bare.spec.melee.skill == 6 && near(w.worn.spec.melee.dmg, w.bare.spec.melee.dmg * 1.5f, 1e-3)); row("... and the effect on his block no lab blow reads is listed, not dropped", X.gear->unmodelled.count("block modifier") + X.gear->dead.count("block modifier") == 1); }
        {   g_gearSwaps = { { GJ::kBody, "b-hood" } }; const Sample s = sample(mage); g_gearSwaps = { { GJ::kRing, "" } }; const Sample e = sample(mage); Rng R; R.g.seed(kSeed); FollowerBuild o = BuildFollower(X, mage.fam, mage.kit, mage.gate, 30, R); Dressed od; g_gearSwaps = { { GJ::kBody, "b-hood" } }; DressBuild(X, o, mage.fam, mage.kit, true, GearMix(kSeed), 2, false, &od); g_gearSwaps.clear();
            row("--gear-swap: the subject wears the named piece, and loses what it covers", s.d.worn[GJ::kBody] == "b-hood" && s.d.worn[GJ::kHead].empty() && s.d.worn[GJ::kRing] == "r-cost" && near(s.worn.spec.mp, s.bare.spec.mp + 10.0f, 1e-3));
            row("... or nothing there, the rest as before", e.d.worn[GJ::kRing].empty() && e.d.worn[GJ::kBody] == "b-robe" && e.worn.spec.mp == f.worn.spec.mp); row("... and nobody but the subject", od.worn[GJ::kBody] != "b-hood"); }
        {   const auto as = [&](int judge, int who) { g_gearJudge = judge; Rng R; R.g.seed(kSeed); FollowerBuild o = BuildFollower(X, mage.fam, mage.kit, mage.gate, 30, R); Dressed od; DressBuild(X, o, mage.fam, mage.kit, true, GearMix(kSeed), who, false, &od); g_gearJudge = 1; return od.worn[GJ::kBody]; };
            bool others = true, him = false; int followers = 0;   // every body of the same fights but the subject's, the player's and the foes' among them
            const auto fight = [&](int judge, std::uint64_t sd) { g_gearJudge = judge; Rng R; R.g.seed(sd); Fight F = RandomFight(X, mage, 3, kBrackets[0], R, t1); g_gearJudge = 1; return F; };
            for (std::uint64_t sd = 1; sd <= 20; ++sd) { const Fight a = fight(0, sd), b = fight(1, sd); followers += static_cast<int>(a.ctl.size()) - 1; others = others && a.b.size() == b.b.size();
                for (std::size_t i = 0; others && i < a.b.size(); ++i) { const bool same = dig(*a.b[i].spec) == dig(*b.b[i].spec); if (static_cast<int>(i) == a.ctl[0].body) him = him || !same; else others = same; } }
            row("changing the subject's table changes nobody else's outfit: the player's and the followers' stay the shipped table's", as(1, 1) == "b-robe" && as(1, 0) == "b-silk" && as(1, 2) == "b-silk" && as(0, 0) == "b-silk" && as(0, 2) == "b-silk" && others && him && followers > 5);
            g_gearParty = true; row("--gear-party same: the whole party by the subject's table, the player like any other", as(1, 0) == "b-robe" && as(1, 2) == "b-robe" && as(0, 0) == "b-silk"); g_gearParty = false; }
        {   const auto dressed = [&](bool him) { g_gearJudge = 0; Rng R; R.g.seed(kSeed); FollowerBuild o = BuildFollower(X, mage.fam, mage.kit, mage.gate, 30, R, true, nullptr, him); DressBuild(X, o, mage.fam, mage.kit, true, GearMix(kSeed), him ? 0 : 2); g_gearJudge = 1; return o; }; const FollowerBuild p = dressed(true), m = dressed(false); bool due = true, apart = false; int k = 0;
            for (std::size_t i = 0; i < p.spells.size(); ++i) { const SimSpell& u = p.spells[i]; if (u.e.source != SpellSource::Spell || u.EngSchool() != 20 || !(u.price > 0.0f)) continue; ++k; const float c = PlayerCost(X.rules, u, p.spec.Skill(20), u.perkCost * 0.8f); due = due && near(u.price, c, 1e-3 * c) && u.costEngine == u.price; apart = apart || !near(m.spells[i].costEngine, u.costEngine, 1e-3 * c); }
            row("dressed in a piece that spares magicka the player still pays the player's price, less the piece; a mate's engine price is another", k > 0 && p.spells.size() == m.spells.size() && due && apart); }
        // ── what the gear round reads and asks for (EQ-4, GearFacts.h) ──
        {   g_gearSwaps = { { GJ::kBody, "b-robe" }, { GJ::kRing, "" } }; const Sample a = sample(mage); g_gearSwaps = { { GJ::kBody, "b-hood" }, { GJ::kHead, "h-dear" } }; Data Y = D; const bool clash = !quiet([&] { return load(d, Y); }); g_gearSwaps.clear();
            row("--gear-swap holds several slots; two pieces on one body part are refused", a.d.worn[GJ::kBody] == "b-robe" && a.d.worn[GJ::kRing].empty() && clash); }
        {   g_gearOffer.on = true; g_gearOffer.ids[GJ::kBody] = { "b-silk", "b-plate" }; g_gearOffer.ids[GJ::kRing] = { "r-gold", "r-late" }; const Sample a = sample(mage); Rng R; R.g.seed(kSeed); FollowerBuild o = BuildFollower(X, mage.fam, mage.kit, mage.gate, 30, R); Dressed od; DressBuild(X, o, mage.fam, mage.kit, true, GearMix(kSeed), 2, false, &od); g_gearOffer = GearOffer{};
            row("--gear-offer: the subject chooses from exactly these, at or below his level and of his kind, no other slot, and nobody else does", a.d.offers[GJ::kBody] == std::vector<std::string>{ "b-silk" } && a.d.offers[GJ::kRing] == std::vector<std::string>{ "r-gold" } && a.d.offers[GJ::kHead].empty() && a.d.worn[GJ::kHead].empty() && od.offers[GJ::kHead].size() == 1);
            const bool ok3 = SetGearOffer("ring=r-gold|r-cost,body=b-silk") && g_gearOffer.ids[GJ::kRing].size() == 2 && g_gearOffer.ids[GJ::kBody].size() == 1; const bool bad3 = !quiet([&] { return SetGearOffer("ring=r-gold"); }) && !quiet([&] { return SetGearOffer("tail=x"); }); g_gearOffer = GearOffer{}; row("... its words: slot=id|id, a slot once", ok3 && bad3); }
        {   // the columns ARE the table: his outfit's worth by the judge is the sum of unit x column, for a mage and for a fighter under his ceiling
            const auto col = [](const char* n) { for (std::size_t i = 0; i < std::size(kGearColumns); ++i) if (!std::strcmp(kGearColumns[i].name, n)) return i; return std::size(kGearColumns); };
            const auto sum = [&](const SimClass& c, bool heavy, double& worth) { GJ::GearTuning t = ComputedSwitches(); t.unitHealth = 0.7f; t.unitMagicka = 1.3f; t.unitMagickaRateMult = 2.1f; t.unitSchoolCost = 0.9f; t.armorWeight = 1.7f; const GJ::GearTuning keep3 = g_gearFitted; g_gearFitted = t; const Sample a = SampleOf(X, c, 30, kSeed); g_gearFitted = keep3;
                g_gearFacts = true; NoteOutfit(X, a.d, heavy); g_gearFacts = false; double v = 0, armor = 0, rest = 0; for (std::size_t i = 0; i < std::size(kGearColumns); ++i) v += static_cast<double>(t.*(kGearColumns[i].at)) * g_gearFactLast.x[i];
                for (int q = 0; q < GJ::kSlots; ++q) { if (const GearPiece* p = X.gear->Find(a.d.worn[q], q)) { const GJ::WorthHalves h = GJ::HalvesOf(p->f, a.d.w, t); armor += static_cast<double>(h.armor); rest += static_cast<double>(h.rest); } else if (a.d.plain[q] > 0) armor += static_cast<double>(GJ::ArmorScore(a.d.plain[q], GJ::ArmorType::Heavy, a.d.w.heavyBias, a.d.w.lightBias) * GJ::ArmorUnit(a.d.w, t)); }
                worth = std::min(armor, static_cast<double>(a.d.w.armorRoom) * static_cast<double>(GJ::ArmorUnit(a.d.w, t))) + rest; return v; };
            double wm = 0, wf = 0; const double vm = sum(mage, false, wm); const GearFactRow mg = g_gearFactLast; const double vf = sum(war, true, wf); const GearFactRow fg = g_gearFactLast;
            row("--gear-facts: unit x column adds up to the judge's worth of the outfit", wm > 10.0 && near(vm, wm, 1e-3 * wm) && wf > 10.0 && near(vf, wf, 1e-3 * wf));
            row("... a mage's robe is in the magicka columns, a fighter's plate in the armor's and the health's, and an effect the lab does not play is in none", mg.x[col("unitMagicka")] > 0 && mg.x[col("unitMagickaRateMult")] > 0 && mg.x[col("unitSchoolCost")] > 0 && mg.x[col("armorWeight")] == 0.0 && fg.x[col("armorWeight")] > 0 && fg.x[col("unitHealth")] == 40.0 && fg.x[col("unitMagicka")] == 0.0 && fg.x[col("unitSkill")] == 0.0); }
        {   const int lo = g_levelLo, hi = g_levelHi; bool in = SetLevels("23:25"); for (std::uint64_t sd = 1; sd <= 12; ++sd) { Rng R; R.g.seed(sd); const Fight F = RandomFight(X, mage, 3, kBrackets[0], R, t1); for (std::size_t i = 0; i < F.ctl.size(); ++i) { const int lv = F.b[static_cast<std::size_t>(F.ctl[i].body)].spec->level; in = in && lv >= 23 && lv <= 25; } }
            const bool bad3 = !quiet([&] { return SetLevels("30:20"); }) && !quiet([&] { return SetLevels("20"); }) && !quiet([&] { return SetLevels("0:5"); }); g_levelLo = lo; g_levelHi = hi; row("--levels keeps the natural fights in its band, a band upside down is refused", in && bad3 && lo == 12 && hi == 45); }
        {   Doc e = base; e.slots[GJ::kRing] = piece("r-a", 1, 2, 0, 10, "64", "{\"id\":\"mp\",\"kind\":\"Magicka\",\"mag\":60}") + "," + piece("r-b", 1, 2, 0, 10, "64", "{\"id\":\"dc\",\"kind\":\"SchoolCost\",\"school\":20,\"mag\":20}"); Data Y = D; const bool ok3 = load(e, Y); GJ::GearTuning t = ComputedSwitches(); const Sample a = SampleOf(Y, mage, 30, kSeed);
            const GearPiece* p[2] = { Y.gear ? Y.gear->Find("r-a", GJ::kRing) : nullptr, Y.gear ? Y.gear->Find("r-b", GJ::kRing) : nullptr }; int tight = 0, wide = 0;
            if (ok3 && p[0] && p[1]) { const float x = GJ::PieceWorth(p[0]->f, a.d.w, t).worth, y = GJ::PieceWorth(p[1]->f, a.d.w, t).worth; t.unitSchoolCost *= x / std::max(1e-6f, y); tight = CountFlips(Y, mage, t, 0.0001f, kSeed); wide = CountFlips(Y, mage, t, 0.3f, kSeed); }
            row("--gear-flip: two rings of nearly the same worth change places for ever without a margin, and not with a wide one", tight > 0 && wide == 0); }
        g_gearJudge = 0;

        // ── the attribute split ──
        {   g_hmsSplit = true; g_gear = false; const auto pools = [&](int lv, bool split) { g_hmsSplit = split; Rng R; R.g.seed(kSeed); FollowerBuild b = BuildFollower(D, mage.fam, mage.kit, mage.gate, lv, R); DressBuild(D, b, mage.fam, mage.kit, true, 1, 1); return std::array<float, 3>{ b.spec.hp, b.spec.mp, b.spec.sp }; };
            const auto a = pools(g_joinLevel, true), r = pools(g_joinLevel, false), b = pools(g_joinLevel + 1, true), c = pools(45, true); const float per = D.rules.hmsPerLevel;
            row("the split starts at the level he joined: that level is his record's", a == r); const float w[3] = { 0.15f, 0.80f, 0.05f }; float tot = per, sum = 0, s[3]; for (float x : a) tot += x; for (int p = 0; p < 3; ++p) { s[p] = std::max(0.0f, w[p] * tot - a[static_cast<std::size_t>(p)]); sum += s[p]; }
            bool one = true; for (std::size_t p = 0; p < 3; ++p) one = one && near(b[p] - a[p], per * s[p] / sum, 1e-3); row("the next level's points go to the pools below 15 / 80 / 5, by how far", one);
            row("no level gives more than the player's rate, and a mage's go to magicka", near(c[0] + c[1] + c[2] - a[0] - a[1] - a[2], per * static_cast<float>(45 - g_joinLevel), 0.05) && c[1] - a[1] > 0.7f * per * static_cast<float>(45 - g_joinLevel) && c[0] >= a[0] && c[2] >= a[2]);
            g_gear = true; g_hmsSplit = false; }

        // ── fight ──
        {   bool same = true, bands = true; int moved = 0; for (int br = 0; br < kNB; ++br) for (std::uint64_t s = 1; s <= 6; ++s) for (const SimClass* c : { &mage, &war }) {
                const auto play = [&](bool on) { g_gear = g_hmsSplit = on; Rng R; R.g.seed(s); Fight F = RandomFight(on ? X : D, *c, 3, kBrackets[br], R, t1); g_gear = true; g_hmsSplit = false; return F; }; const Fight a = play(false), b = play(true);
                same = same && a.b.size() == b.b.size() && a.ctl.size() == b.ctl.size(); for (std::size_t i = 0; same && i < a.b.size(); ++i) same = a.b[i].spec->name == b.b[i].spec->name && a.b[i].c.x == b.b[i].c.x && a.b[i].c.y == b.b[i].c.y && a.b[i].c.level == b.b[i].c.level;
                bands = bands && near(StrengthRatio(D, a), StrengthRatio(X, b), 1e-4 * static_cast<double>(StrengthRatio(D, a))); moved += a.b[static_cast<std::size_t>(a.ctl[0].body)].spec->hp != b.b[static_cast<std::size_t>(b.ctl[0].body)].spec->hp; }
            row("the same seed is the same fight with clothes and split or without: the same foes in the same places, in every bracket", same); row("... of the same strength ratio, though he is not the same man", bands && moved > 0); }
        {   Rng R; R.g.seed(3); Fight F = RandomFight(D, mage, 3, kBrackets[0], R, t1); Body& x = F.b[static_cast<std::size_t>(F.ctl[0].body)]; const auto gain = [&](float m) { auto s = std::make_shared<ActorSpec>(*x.spec); s->rateMult = { 1, m, 1 }; x.spec = s; x.c.mp = 0; x.regenAt[1] = 0; F.now = 1; F.Regen(x); return static_cast<double>(x.c.mp); };
            const double one = gain(1), two = gain(2); row("a magicka recovery multiplier of two brings back twice as much a step", one > 0 && near(two, 2 * one, 1e-5)); }

        std::filesystem::remove_all(dir);
        std::tie(g_gear, g_gearJudge, g_gearK, g_gearFitted, g_gearFittedGiven, g_gearSwaps, g_hmsSplit) = keep; std::tie(g_costCurve, g_costParity, g_v3, g_v4) = keep2;
        std::printf("GEAR-TEST %d rows, failed %d\n", n, bad); return bad ? 1 : 0;
    }

}
