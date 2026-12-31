// tools/iaus_harness/sidestep_rows.cpp -- the sidestep's rule text (native/iaus/kernel/KSidestep.h, slice K1, movement-plan.md 3.2): who is offered one, from which foe,
// what the scorer reads, and that a fact nobody read can do nothing. Host only. No number of its curves is judged here: they are placeholders.
//
// Alone: g++ -std=c++23 -O2 -DMFO_K_STD=1 -DSIDESTEP_STANDALONE -I native native/iaus/{Curves,Catalogue,ClassCurves,Score,Decide,Generate,SpellWorth}.cpp
//            tools/iaus_harness/sidestep_rows.cpp -o sidestep_rows && ./sidestep_rows
#include "iaus/Core.h"
#include "iaus/Generate.h"
#include "iaus/Iaus_internal.h"
#include "iaus/kernel/KGenerate.h"
#include "iaus/kernel/KSidestep.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace {
    using namespace MFO::Iaus;
    int g_bad = 0;
    void Row(bool a_ok, const std::string& a_what) { std::printf("  %s %s\n", a_ok ? "ok  " : "FAIL", a_what.c_str()); if (!a_ok) ++g_bad; }
    constexpr std::uint32_t kHe = 0x14F01, kFoe = 0x3B610, kSpell = 0x12FCD;

    Combatant Body(std::uint32_t id, float x, float hp = 100.0f) { Combatant c; c.id = id; c.x = x; c.dist = std::fabs(x); c.hp = hp; c.hpMax = 100.0f; return c; }
    // A bow in his hand, one blade on him 300 units off, the road and the point open, NO other fact read.
    Snapshot Bare() {
        Snapshot s; s.self = Body(kHe, 0.0f); s.playerId = 0x14; s.hasBook = true; s.combatSec = 3.0f; s.drawn = PostureKind::Bow; s.meleeReach = 200.0f;
        s.foes = { Body(kFoe, 300.0f) }; s.foes[0].targetId = kHe; s.sidestepRoad = s.sidestepPoint = true; return s;
    }
    // ... and every fact read: a blade 0.75 s from reaching him.
    Snapshot Read() {
        Snapshot s = Bare(); s.self.hit = 40.0f; s.sidestepRoom = 120.0f; Combatant& f = s.foes[0];
        f.closeSpeed = 200.0f; f.handReach = 150.0f; f.faceX = -1.0f; f.faceY = 0.0f; f.sidestepMissed = Tri::Yes; f.sight = f.sightEngine = Sight::Visible; f.shotHitSec = -1.0f; f.blowHitSec = -1.0f; f.followDeg = 60.0f; return s;
    }
    // ... a long one that reaches him where he stands, its blow in the air and half a second from landing.
    Snapshot Struck() { Snapshot s = Read(); s.foes[0].handReach = 310.0f; s.foes[0].swinging = true; s.foes[0].blowHitSec = 0.5f; return s; }
    // ... an archer whose arrow hits him in half a second.
    Snapshot Shot() { Snapshot s = Read(); Combatant& f = s.foes[0]; f.rangedWeapon = true; f.closeSpeed = 0.0f; f.x = f.dist = 1500.0f; f.shotHitSec = 0.5f; return s; }
    SpellEntry Spell(float reach) { SpellEntry e; e.form = kSpell; e.nature = Prune::Nature::Offense; e.reach = reach; e.name = "Spell"; return e; }

    int Count(const Snapshot& s, const ClassGate& g = {}) { return Generate(s, g, ShippedTuning()).perFamily[static_cast<std::size_t>(Family::Sidestep)]; }
    bool Get(const Snapshot& s, Candidate& out, const Tuning& t = ShippedTuning(), const ClassGate& g = {}) {
        for (const Candidate& c : Generate(s, g, t).actions) if (c.family == Family::Sidestep) { out = c; out.targetName = out.formName = {}; return true; }
        return false;
    }
    float Score(const Candidate& c, const Tuning& t, const Profile& p = {}) { const Mind m; return ScoreOne(c, m, p, t, 3, 0.0f, nullptr); }
    float ScoreFor(const Snapshot& s, const Tuning& t, const Profile& p = {}) { Candidate c; return Get(s, c, t) ? Score(c, t, p) : -1.0f; }

    void Offered() {
        Row(Count(Bare()) == 1, "a bow, a foe on him, the road and a point: a step is offered, to a man with NO CLASS too");
        ClassGate knight; knight.resolved = knight.treeOn = knight.strict = true; knight.weaponBow = knight.spellsOnClass = false;
        Row(Count(Bare(), knight) == 1, "... and whatever his class is: his hands decide");
        Snapshot s = Bare(); s.sidestepRoad = false; Row(Count(s) == 0, "the road is shut: none"); s = Bare(); s.sidestepPoint = false; Row(Count(s) == 0, "no point: none");
        s = Bare(); s.drawn = PostureKind::Staff; Row(Count(s) == 1, "a staff shoots"); s.drawn = PostureKind::Melee; Row(Count(s) == 0, "a blade does not"); s.drawn = PostureKind::Silver; Row(Count(s) == 0, "... nor a silver one");
        s.drawn = PostureKind::None; Row(Count(s) == 0, "empty hands do not");
        s.book.entries = { Spell(2000.0f) }; s.equippedSpell = kSpell; Row(Count(s) == 1, "a spell cast from afar does"); s.equippedSpell = 0; s.equippedSpellOther = kSpell; Row(Count(s) == 1, "... in his other hand too");
        s.book.entries[0].touch = true; Row(Count(s) == 0, "a touch spell does not"); s.book.entries[0].touch = false; s.book.entries[0].concentration = true; s.book.entries[0].reach = 300.0f; Row(Count(s) == 0, "a stream inside melee does not");
        s.book.entries[0].reach = 900.0f; Row(Count(s) == 1, "a stream past melee does"); s.book.entries[0].nature = Prune::Nature::Heal; Row(Count(s) == 0, "a heal is no shot");
        Candidate c; Row(Get(Bare(), c) && c.form == Sidestep::kForm && c.target == kFoe && c.f.hardCooldownSec == ShippedTuning().sidestepCooldownSec, "it says its kind, its foe and its cooldown");
        Tuning t = ShippedTuning(); t.sidestepCooldownSec = 7.0f; Row(Get(Bare(), c, t) && c.f.hardCooldownSec == 7.0f, "... the cooldown is t.sidestepCd");
        c.f.hardCooldownLeft = 1.0f; Row(Score(c, t) == 0.0f, "... which vetoes while it runs");
    }

    void Kept() {   // what keeps him where he is
        Snapshot s = Bare(); s.guardHeld = true; Row(Count(s) == 0, "a held guard stands: none"); s = Bare(); s.self.hideRun = true; Row(Count(s) == 0, "a hide run stands: none"); s = Bare(); s.fleeRun = true; Row(Count(s) == 0, "a flee stands: none");
        ClassGate plain; plain.disengage = true; s = Bare(); s.self.hp = 20.0f; s.concealRoad = s.concealPoint = true; Row(Count(s, plain) == 0, "a flee is wanted and can start: none"); s.concealPoint = false; Row(Count(s, plain) == 1, "... wanted with nowhere to flee to: a step");
        s.concealPoint = true; s.concealReady = false; Row(Count(s, plain) == 1 && Generate(s, plain, ShippedTuning()).perFamily[static_cast<std::size_t>(Family::Disengage)] == 1, "... wanted, and it cools: a step, and the flee is offered as before"); s.concealReady = true;
        s.concealPoint = true; s.self.hp = 90.0f; Row(Count(s, plain) == 1, "... not wanted: a step");
        ClassGate thief; thief.disengage = thief.sneakClass = true; s = Bare(); s.concealRoad = s.concealPoint = true; s.foes[0].detectsMe = Tri::Yes; Row(Count(s, thief) == 0, "a hide run is wanted: none");
        s.concealReady = false; Row(Count(s, thief) == 1, "... it cools: a step"); s.concealReady = true; s.self.hideRun = true; s.concealReady = false; Row(Count(s, thief) == 0, "... it stands: none, whatever cools"); s.self.hideRun = false; s.concealReady = true;
        s.foes[0].detectsMe = Tri::No; Row(Count(s, thief) == 1, "... nobody has found him: a step");
        {   // everything Guards can make, on one lap: the bound that counts it (kernel/KGenerate.h GenTermsOf)
            Snapshot f; f.hasBook = true; f.self = Body(kHe, 0.0f, 20.0f); f.self.sp = f.self.spMax = 100.0f; f.drawn = PostureKind::Melee; f.combatSec = 5.0f; f.groundRoad = f.concealRoad = f.concealPoint = f.backOffRoad = f.backOffPoint = f.blockRoad = f.bashRoad = f.sidestepRoad = f.sidestepPoint = true; f.concealReady = false;
            f.book.entries = { Spell(2000.0f) }; f.equippedSpellOther = kSpell; for (std::uint32_t i = 0; i < 7; ++i) { f.foes.push_back(Body(0x90 + i, 100.0f)); f.foes.back().targetId = kHe; f.foes.back().swinging = true; }
            ClassGate g; g.disengage = g.block = g.backOffPressed = true; const Generated out = Generate(f, g, ShippedTuning()); int n = 0; for (const Family k : { Family::GiveGround, Family::Disengage, Family::BackOff, Family::Sidestep, Family::Block, Family::Bash }) n += out.perFamily[static_cast<std::size_t>(k)];
            Kernel::GenShape b; b.foes = 7; Row(n == static_cast<int>(Prune::kTopFoes) + 5 && Kernel::GenTermsOf(b).guards == n, "a run that cools beside a step, and all the rest of the guards: the capacity counts them all"); }
    }

    void WhichFoe() {
        const auto one = [](const std::function<void(Combatant&)>& f) { Snapshot s = Bare(); f(s.foes[0]); return Count(s); };
        Row(one([](Combatant& f) { f.targetId = 0; }) == 0 && one([](Combatant& f) { f.targetId = 0x14; }) == 0, "a foe that is not on him is no reason"); Row(one([](Combatant& f) { f.paralysed = true; }) == 0, "... nor a paralysed one");
        Row(one([](Combatant& f) { f.fleeing = true; }) == 0, "... nor a fleeing one"); Row(one([](Combatant& f) { f.downed = true; }) == 0, "... nor one that is down"); Row(one([](Combatant& f) { f.hpMax = 0.0f; }) == 0 && one([](Combatant& f) { f.dist = kInf; }) == 0, "... nor one nobody can read");
        Snapshot s = Bare(); s.foes.push_back(Body(0x91, 200.0f)); s.foes[1].targetId = kHe; Candidate c; Row(Get(s, c) && c.target == 0x91 && c.f.sidestepFoes == 2, "two blades in striking distance, no time read: the nearer one, and both are counted");
        s.foes[1].rangedWeapon = true; Row(Get(s, c) && c.target == kFoe, "... the nearer one holds a bow and does nothing: not that one"); std::swap(s.foes[0], s.foes[1]); Row(Get(s, c) && c.target == kFoe, "... in any order of the list");
        s.foes[0].rangedWeapon = false; s.foes[0].targetId = 0x14; Row(Get(s, c) && c.target == kFoe && c.f.sidestepFoes == 1, "... the nearer one is on somebody else: not that one, and one is counted");
        s = Bare(); s.foes[0].x = s.foes[0].dist = 900.0f; Row(Count(s) == 0, "a blade 900 off, and nobody read when it can strike: no reason"); s.foes[0].handReach = 150.0f; s.foes[0].closeSpeed = 600.0f; Row(Get(s, c) && std::fabs(c.f.sidestepStrikeSec - 1.25f) < 0.001f, "... read, it is one");
    }

    // THE SHOOTER (MFO-B1284): he steps from an arrow or a spell that is coming, never from a foe that could shoot and does not.
    void Shooter() {
        const auto one = [](const std::function<void(Combatant&)>& f) { Snapshot s = Shot(); f(s.foes[0]); return Count(s); }; Candidate c; const Tuning& t = ShippedTuning();
        for (const float d : { 500.0f, 1500.0f, 3000.0f, 4000.0f }) {
            const std::string at = " " + std::to_string(static_cast<int>(d)); Row(one([&](Combatant& f) { f.x = f.dist = d; f.shotHitSec = -1.0f; }) == 0, "an archer on him that aims at nobody," + at + " off: no step");
            Row(one([&](Combatant& f) { f.x = f.dist = d; f.shotHitSec = kInf; }) == 0 && one([&](Combatant& f) { f.x = f.dist = d; f.shotHitSec = std::nanf(""); }) == 0, "... whether it aims was not read," + at + " off: no step either"); }
        Row(Get(Shot(), c) && c.target == kFoe && c.f.sidestepShotHitSec == 0.5f && c.f.sidestepStrikeSec == -1.0f, "it aims at him: a step, and the scorer reads its shot and no strike"); Row(one([](Combatant& f) { f.rangedWeapon = false; f.caster = true; }) == 1, "... a mage the same");
        Row(one([](Combatant& f) { f.sight = Sight::Occluded; }) == 0, "... a wall between them: none"); Row(one([](Combatant& f) { f.sight = Sight::Unknown; }) == 1 && one([](Combatant& f) { f.sight = Sight::None; }) == 1, "... the line not read: a step"); Row(one([](Combatant& f) { f.sightEngine = Sight::Occluded; }) == 1, "... his own ray decides, as for his shots");
        Row(one([](Combatant& f) { f.shotHitSec = kInf; f.casting = true; }) == 1, "its shot not read, and it casts: a step"); { Snapshot b = Shot(); b.foes[0].shotHitSec = kInf; b.foes[0].casting = true; Row(Get(b, c) && c.f.sidestepShotHitSec == -1.0f && c.f.sidestepStrikeSec == -1.0f && c.f.sidestepFoes == 1, "... at a time nobody knows, never a measured now"); } Row(one([](Combatant& f) { f.shotHitSec = -1.0f; f.casting = true; }) == 0, "... it casts, and the aim was read as none (a heal, a ward): none"); Row(one([](Combatant& f) { f.shotHitSec = kInf; f.casting = true; f.sight = Sight::Occluded; }) == 0, "... it casts behind a wall: none");
        float now_ = 0.0f, air_ = 0.0f; Snapshot s = Shot(); s.foes[0].shotHitSec = 60.0f; Row(Get(s, c) && c.f.sidestepShotHitSec == Sidestep::kStrikeFarSec && ScoreFor(s, t) == 0.0f, "a shot far off in time: capped, and worth nothing now"); s.foes[0].shotHitSec = 0.0f; const float late = ScoreFor(s, t); s.foes[0].shotHitSec = 0.7f; const float right = ScoreFor(s, t); s.foes[0].shotHitSec = 3.0f; const float early = ScoreFor(s, t);
        Row(late > 0.0f && late < right && early > 0.0f && early < right, "a shot has a too late as well as a too early, and neither is a veto near its end (MFO-B1294)");
        s.foes[0].shotHitSec = 0.0f; { Tuning x = t; x.curve[static_cast<std::size_t>(Cons::SidestepAim)].py[0] = 1.0f; Row(ScoreFor(s, x) > late, "... the search can move the late end, for its first point is no zero"); }
        for (const float d : { 150.0f, 3600.0f }) { s.foes[0].x = s.foes[0].dist = d; s.foes[0].shotHitSec = d / 3600.0f; (d < 1000.0f ? now_ : air_) = ScoreFor(s, t); } Row(now_ < air_, "... an arrow in the air 150 units off is worth less than one with a second to go"); s = Shot(); s.foes[0].shotHitSec = 0.0f;
        const auto flat = [&](Cons k, const Snapshot& b) { Tuning x = t; Curve q; q.a = 0.0f; q.b = 0.2f; x.curve[static_cast<std::size_t>(k)] = q; return ScoreFor(b, x) != ScoreFor(b, t); };
        Row(flat(Cons::SidestepAim, Shot()) && !flat(Cons::SidestepStrike, Shot()) && flat(Cons::SidestepStrike, Read()) && !flat(Cons::SidestepAim, Read()), "the shot and the blade have a curve each: the search can weigh one without the other");
        // who hurts him soonest (MFO-B1287)
        s = Shot(); s.foes.push_back(Body(0x91, 2500.0f)); { Combatant& b = s.foes[1]; b.targetId = kHe; b.handReach = 140.0f; b.closeSpeed = 250.0f; } Row(Get(s, c) && c.target == kFoe && ScoreFor(s, t) > 0.0f, "a mage or archer about to shoot, a blade 9 s off: the shot"); std::swap(s.foes[0], s.foes[1]); Row(Get(s, c) && c.target == kFoe, "... in any order of the list"); std::swap(s.foes[0], s.foes[1]);
        s.foes[1].x = s.foes[1].dist = 190.0f; Row(Get(s, c) && c.target == kFoe, "... the blade can strike in 0.2 s, the shot hits in 0.5: the shot, for a blow not begun lands a blow's time later (MFO-B1311)");
        s.foes[0].shotHitSec = 1.6f; Row(Get(s, c) && c.target == 0x91 && c.f.sidestepShotHitSec == -1.0f && std::fabs(c.f.sidestepStrikeSec - 0.2f) < 0.001f, "... the shot in 1.6: the blade, and its fact stays the time until it can strike"); s.foes[1].x = s.foes[1].dist = 340.0f; Row(Get(s, c) && c.target == kFoe, "... the blade 0.8 s off: the shot");
        s.foes[1].x = s.foes[1].dist = 265.0f; s.foes[0].shotHitSec = 1.75f; Row(Get(s, c) && c.target == 0x91, "... both land in 1.75 s: the nearer one"); s.foes[0].shotHitSec = 1.6f; s.foes[1].handReach = -1.0f; s.foes[1].x = s.foes[1].dist = 300.0f; Row(Get(s, c) && c.target == kFoe, "... a blade in striking distance with no time read: after a shot that comes in 1.6 s");
        {   // past stepping from (MFO-B1294): such a shot hides nothing he can still step from, and it is no veto
            Snapshot b = s; b.foes[1].handReach = 140.0f; b.foes[1].closeSpeed = 250.0f; b.foes[0].shotHitSec = 0.1f; Row(Get(b, c) && c.target == 0x91 && std::fabs(c.f.sidestepStrikeSec - 0.64f) < 0.001f, "an arrow 0.1 s from him, a blade 0.6 s off: the blade"); std::swap(b.foes[0], b.foes[1]); Row(Get(b, c) && c.target == 0x91, "... in any order of the list"); std::swap(b.foes[0], b.foes[1]);
            b.foes[1].closeSpeed = 0.0f; Row(Get(b, c) && c.target == kFoe && c.f.sidestepShotHitSec == 0.1f, "... the blade stands there and does not come: the arrow"); b.foes.pop_back(); Row(Get(b, c) && c.target == kFoe && ScoreFor(b, t) > 0.0f, "... alone: the arrow, with a score");
            b = s; b.foes[1].handReach = 140.0f; b.foes[1].closeSpeed = 250.0f; b.foes[0].shotHitSec = 0.3f; Tuning x = t; const bool was = Get(b, c) && c.target == kFoe; x.sidestepLateSec = 0.4f; Row(was && Get(b, c, x) && c.target == 0x91, "... how late is too late is t.sidestepLateSec"); } s.foes[0].shotHitSec = 3.0f; Row(Get(s, c) && c.target == 0x91 && c.f.sidestepStrikeSec == -1.0f, "... before one that takes three seconds, and its own time stays not known");
        s.foes[0].shotHitSec = 1.2f; Row(Get(s, c) && c.target == kFoe, "... after one that takes 1.2"); s.foes[1].swinging = true; s.foes[1].faceX = -1.0f; Row(Get(s, c) && c.target == 0x91, "... and before that one, when its swing at him is in the air"); s.foes[0].shotHitSec = 0.5f; Row(Get(s, c) && c.target == kFoe, "... but nobody read when it lands, so a shot in half a second goes first");
        {   // an idle blade in reach is no arrow that hits now (MFO-B1311)
            const auto beside = [&](float shot) { Snapshot b = Read(); b.foes[0].handReach = 310.0f; b.foes.push_back(Shot().foes[0]); b.foes[1].id = 0x91; b.foes[1].shotHitSec = shot; const bool a = Get(b, c); const std::uint32_t was = c.target; std::swap(b.foes[0], b.foes[1]); return a && Get(b, c) && c.target == was ? was : 0u; };
            Row(beside(0.6f) == 0x91 && beside(0.3f) == 0x91 && c.f.sidestepFoes == 2, "a blade that reaches him and only stands there, an arrow 0.6 s off: the arrow, and both are counted"); Row(beside(1.4f) == kFoe && beside(0.1f) == kFoe, "... an arrow 1.4 s off, or one past stepping from: the blade"); }
        Row(one([](Combatant& f) { f.hpMax = 0.0f; }) == 0 && one([](Combatant& f) { f.dist = std::nanf(""); }) == 0 && one([](Combatant& f) { f.dist = kInf; }) == 0, "a foe with no health to read, or at no distance, is nobody to step from");
        s = Shot(); s.foes.push_back(Body(0x91, 100.0f)); s.foes[1].targetId = kHe; s.foes[1].hpMax = 0.0f; Row(Get(s, c) && c.target == kFoe && c.f.sidestepFoes == 1, "... nor one that is counted, however near");
        // a spellsword: both hands of it
        const auto both = [&](const std::function<void(Combatant&)>& f) { Snapshot b = Read(); b.foes[0].caster = true; b.foes[0].hit = 20.0f; f(b.foes[0]); return b; }; Row(Get(both([](Combatant&) {}), c) && std::fabs(c.f.sidestepStrikeSec - 0.75f) < 0.001f && c.f.sidestepShotHitSec == -1.0f, "a caster with a blade beside its spell: its blade counts");
        Row(Get(both([](Combatant& f) { f.shotHitSec = 2.2f; }), c) && std::fabs(c.f.sidestepStrikeSec - 0.75f) < 0.001f && c.f.sidestepShotHitSec == -1.0f && Get(both([](Combatant& f) { f.handReach = 310.0f; f.shotHitSec = 0.0f; }), c) && c.f.sidestepStrikeSec == 0.0f && c.f.sidestepShotHitSec == -1.0f, "... its blade comes first, or both at once: the blade");
        Row(Get(both([](Combatant& f) { f.shotHitSec = 0.3f; }), c) && c.f.sidestepShotHitSec == 0.3f && c.f.sidestepStrikeSec == -1.0f && c.f.sidestepFollow == -1.0f, "... its spell comes first: the spell, and what its blow can follow is no matter"); Row(Get(both([](Combatant& f) { f.shotHitSec = 0.1f; }), c) && c.f.sidestepShotHitSec == -1.0f && std::fabs(c.f.sidestepStrikeSec - 0.75f) < 0.001f, "... its spell is past stepping from: its blade");
        Row(Get(both([](Combatant& f) { f.shotHitSec = 2.0f; }), c) && c.f.sidestepStrikeSec == 0.75f && c.f.sidestepShotHitSec == -1.0f, "... both in the same moment: the blade");
        Row(Get(both([](Combatant& f) { f.shotHitSec = kInf; f.casting = true; }), c) && c.f.sidestepStrikeSec == -1.0f && c.f.sidestepShotHitSec == -1.0f, "... it casts and nobody read what (a ward, a heal, a bolt): the cast, for its blade 0.75 s off has not begun a blow (MFO-B1301)"); Row(Get(both([](Combatant& f) { f.handReach = 310.0f; f.blowHitSec = 0.8f; f.shotHitSec = kInf; f.casting = true; }), c) && c.f.sidestepBlowSec == 0.8f, "... its blow lands in 0.8 s: the blow"); Row(Count(both([](Combatant& f) { f.hitIsMagic = true; })) == 0 && Count(both([](Combatant& f) { f.hit = 0.0f; })) == 0, "... it strikes with the spell, or nobody read a blade: its reach is no reason"); Row(Count(both([](Combatant& f) { f.hit = 0.0f; f.swinging = true; f.blowHitSec = kInf; })) == 1, "... its swing says that it has one");
    }

    // THE BLOW IN THE AIR (MFO-B1303): when it lands, and only one that can land where he stands.
    void Blow() {
        const Tuning& t = ShippedTuning(); Candidate c; const auto of = [](const std::function<void(Combatant&)>& f) { Snapshot s = Struck(); f(s.foes[0]); return s; };
        Row(Get(Struck(), c) && c.f.sidestepBlowSec == 0.5f && c.f.sidestepStrikeSec == 0.0f && c.f.sidestepShotHitSec == -1.0f, "a blow that lands in half a second: the scorer reads when, and that he is in its reach"); Row(Get(of([](Combatant& f) { f.blowHitSec = 60.0f; }), c) && c.f.sidestepBlowSec == Sidestep::kStrikeFarSec && c.f.sidestepFoes == 1, "... far off in time: capped, and the foe that reaches him is counted as before");
        const auto none = [&](float v) { return Get(of([&](Combatant& f) { f.blowHitSec = v; }), c) && c.f.sidestepBlowSec == -1.0f && c.f.sidestepStrikeSec == 0.0f; }; Row(none(kInf) && none(std::nanf("")) && none(-1.0f), "... not read, no number, or read as none: not known, and the foe that reaches him stays a reason");
        Row(Get(of([](Combatant& f) { f.swinging = false; }), c) && c.f.sidestepBlowSec == 0.5f, "... the time once read goes before `swinging`, as a shot's goes before `casting`"); Row(Get(of([](Combatant& f) { f.handReach = 140.0f; }), c) && c.f.sidestepBlowSec == 0.5f && c.f.sidestepStrikeSec == -1.0f, "... from just past its reach (a lunge): its time, and no strike time");
        Row(Get(of([](Combatant& f) { f.caster = true; f.hit = 0.0f; f.swinging = false; }), c) && c.f.sidestepBlowSec == 0.5f, "... a caster's: it has a blade, then"); Row(Get(of([](Combatant& f) { f.rangedWeapon = true; f.shotHitSec = 1.0f; }), c) && c.f.sidestepBlowSec == -1.0f && Get(of([](Combatant& f) { f.hitIsMagic = true; f.shotHitSec = 1.0f; }), c) && c.f.sidestepBlowSec == -1.0f, "... no blow counts of one that shoots or strikes with a spell");
        {   // beside a blade 0.64 s off: who hurts him soonest, and nobody whose blow cannot land
            const auto two = [&](const std::function<void(Combatant&)>& f, const Tuning& x = ShippedTuning()) { Snapshot s = of(f); s.foes.push_back(Body(0x91, -300.0f)); Combatant& b = s.foes[1]; b.targetId = kHe; b.handReach = 140.0f; b.closeSpeed = 250.0f; b.faceX = 1.0f; const bool a = Get(s, c, x); const std::uint32_t was = c.target; std::swap(s.foes[0], s.foes[1]); return a && Get(s, c, x) && c.target == was ? was : 0u; };
            Row(two([](Combatant&) {}) == kFoe && c.f.sidestepFoes == 2, "a blow that lands in 0.5 s, a blade 0.64 s off: the blow, in any order of the list"); Row(two([](Combatant& f) { f.handReach = 140.0f; f.blowHitSec = 0.8f; }) == kFoe && two([](Combatant& f) { f.blowHitSec = 0.8f; }) == kFoe, "... in 0.8 s, from in its reach or from past it: the blow, for the blade has not begun one (MFO-B1311)"); Row(two([](Combatant& f) { f.handReach = 140.0f; f.blowHitSec = 2.0f; }) == 0x91 && two([](Combatant& f) { f.blowHitSec = 2.0f; }) == 0x91, "... in 2 s, the same two: the blade");
            Row(two([](Combatant& f) { f.blowHitSec = 0.05f; }) == 0x91 && c.f.sidestepBlowSec == -1.0f && c.f.sidestepFoes == 2, "... the blow is about to land: the blade he can still step from, and both are counted"); { Tuning x = t; x.sidestepLateSec = 0.02f; Row(two([](Combatant& f) { f.blowHitSec = 0.05f; }, x) == kFoe, "... how late is too late is t.sidestepLateSec"); }
            Row(two([](Combatant& f) { f.handReach = 140.0f; f.blowHitSec = 0.3f; }) == kFoe, "... a lunge from past its reach that lands in 0.3: the lunge");
            Row(two([](Combatant& f) { f.handReach = 140.0f; f.blowHitSec = 0.3f; f.x = f.dist = 3000.0f; }) == 0x91 && c.f.sidestepFoes == 1 && two([](Combatant& f) { f.handReach = 140.0f; f.blowHitSec = 0.3f; f.x = f.dist = 410.0f; f.closeSpeed = 0.0f; }) == 0x91 && c.f.sidestepFoes == 1, "... a swing at the air from far off hides nobody and is not counted, however soon it lands");
            Row(two([](Combatant& f) { f.handReach = 140.0f; f.blowHitSec = 0.3f; f.faceX = 1.0f; f.closeSpeed = 0.0f; }) == 0x91 && c.f.sidestepFoes == 1, "... nor one with its back to him"); Row(two([](Combatant& f) { f.handReach = 140.0f; f.blowHitSec = 0.3f; f.closeSpeed = -100.0f; }) == 0x91 && c.f.sidestepFoes == 1, "... nor one that is going away");
            const auto crowd = [&](float first, float second, float d, const Tuning& x = ShippedTuning()) { Snapshot s = Struck(); s.foes[0].blowHitSec = first; s.foes.push_back(Struck().foes[0]); Combatant& b = s.foes[1]; b.id = 0x91; b.x = b.dist = d; b.blowHitSec = second; b.swinging = second >= 0.0f; const bool a = Get(s, c, x); const std::uint32_t was = c.target; std::swap(s.foes[0], s.foes[1]); return a && Get(s, c, x) && c.target == was ? was : 0u; };
            Row(crowd(0.6f, -1.0f, 100.0f) == kFoe && crowd(0.6f, -1.0f, 305.0f) == kFoe, "two that reach him where he stands, one strikes and one, nearer or not, only stands there: the one that strikes"); Row(crowd(0.3f, -1.0f, 100.0f) == kFoe && crowd(0.95f, -1.0f, 100.0f) == kFoe && crowd(1.19f, -1.0f, 100.0f) == kFoe, "... the longest blow just begun, or a short one: the one that strikes, the other nearer");
            Row(crowd(kInf, -1.0f, 100.0f) == kFoe, "... nobody read when it lands: the one that strikes, the other nearer (MFO-B1312)"); { Tuning x = t; x.sidestepBlowSec = 0.5f; Row(crowd(1.3f, -1.0f, 100.0f) == 0x91 && crowd(0.6f, -1.0f, 100.0f, x) == 0x91, "... the nearer one could land a blow of its own sooner: that one; how long a blow takes is t.sidestepBlowSec"); }
            Row(crowd(0.6f, 0.3f, 305.0f) == 0x91 && crowd(0.3f, 0.6f, 100.0f) == kFoe && crowd(0.5f, 0.5f, 100.0f) == 0x91, "... both strike: the blow that lands sooner, at the same moment the nearer one"); Row(crowd(0.05f, -1.0f, 305.0f) == 0x91, "... its blow is past stepping from: the other");
            Row(Get(of([](Combatant& f) { f.blowHitSec = 0.0f; }), c) && c.target == kFoe && Score(c, t) > 0.0f, "about to land and nothing else coming: that one, with a score"); }
        {   // its reach not read: a swing at him is now, unless its blow was read as none
            const auto beside = [&](float v) { Snapshot s = of([&](Combatant& f) { f.handReach = -1.0f; f.blowHitSec = v; }); s.foes.push_back(Shot().foes[0]); s.foes[1].id = 0x91; s.foes[1].shotHitSec = 1.2f; return Get(s, c) ? c.target : 0u; };
            Row(beside(kInf) == kFoe && beside(-1.0f) == 0x91 && beside(0.3f) == kFoe && beside(1.4f) == 0x91, "its reach not read, a shot 1.2 s off beside it: its swing goes first, or its blow's time decides; read as none it is a blade like any other");
            Snapshot s = of([](Combatant& f) { f.handReach = 140.0f; f.blowHitSec = kInf; }); s.foes.push_back(Shot().foes[0]); s.foes[1].id = 0x91; Row(Get(s, c) && c.target == 0x91, "... its reach read, and it swings from past it at a time nobody knows: that is no \"now\", the shot goes first"); s.foes[1].shotHitSec = 1.2f; Row(Get(s, c) && c.target == kFoe, "... a shot in 1.2 s: the swing"); }
        {   // one foe with both: the bolt of a spellsword whose blade is past stepping from
            const auto both = [&](float blow, float bolt) { return Get(of([&](Combatant& f) { f.caster = true; f.hit = 20.0f; f.handReach = 140.0f; f.blowHitSec = blow; f.shotHitSec = bolt; }), c); }; Row(both(0.5f, 0.3f) && c.f.sidestepShotHitSec == 0.3f && c.f.sidestepBlowSec == -1.0f && c.f.sidestepStrikeSec == -1.0f, "a spellsword's bolt lands before its lunge: the bolt alone is read"); Row(both(0.5f, 0.5f) && c.f.sidestepBlowSec == 0.5f && c.f.sidestepShotHitSec == -1.0f, "... in the same moment: the blow");
            Row(both(0.1f, 1.0f) && c.f.sidestepShotHitSec == 1.0f && c.f.sidestepBlowSec == -1.0f, "... its blow is past stepping from: the bolt"); }
        const auto is = [&](float v, const Tuning& x = ShippedTuning()) { return ScoreFor(of([&](Combatant& f) { f.blowHitSec = v; }), x); }; Row(is(0.0f) > 0.0f && is(0.0f) < is(0.2f) && is(0.2f) < is(0.5f) && is(0.5f) < is(0.9f), "the less time is left, the less a step is worth, and never a veto");
        bool below = true; const Curve& k = t.curve[static_cast<std::size_t>(Cons::SidestepSwing)]; below = k.kind == CurveKind::Piece && k.np == 3; for (int i = 0; i < k.np; ++i) { Tuning x = t; x.curve[static_cast<std::size_t>(Cons::SidestepSwing)].py[i] = 0.02f; below = below && k.py[i] > 0.0f && is(k.px[i], x) < is(-1.0f); } Row(below, "... every point of its curve can be searched below 1: a blow in the air may turn out to be the worse moment (MFO-B1304)");
    }

    // DOES HE NOTICE IT IN TIME (MFO-B1319): what he does not notice is no harm to him.
    void Notices() {
        const Tuning& t = ShippedTuning(); Candidate c; bool none = true, same = true; for (const Snapshot& b : { Read(), Struck(), Shot() }) { Snapshot s = b; const float was = ScoreFor(s, t); s.foes[0].noticed = Tri::No; none = none && Count(s) == 0; s.foes[0].noticed = Tri::Yes; same = same && was > 0.0f && ScoreFor(s, t) == was; }
        Row(none, "the only foe comes, strikes or shoots, and he does not notice it: no step"); Row(same, "... he does, or nobody read whether he does: the same step, worth the same");
        const auto beside = [&](Tri n) { Snapshot s = Struck(); s.foes.push_back(Shot().foes[0]); s.foes[1].id = 0x91; s.foes[1].shotHitSec = 0.9f; s.foes[0].noticed = n; const bool a = Get(s, c); const std::uint32_t was = c.target; std::swap(s.foes[0], s.foes[1]); return a && Get(s, c) && c.target == was ? was : 0u; };
        Row(beside(Tri::Unknown) == kFoe && c.f.sidestepFoes == 2 && beside(Tri::Yes) == kFoe && c.f.sidestepFoes == 2, "a blow in 0.5 s from the nearer foe, an arrow in 0.9 from the other: the blow, and both are counted"); Row(beside(Tri::No) == 0x91 && c.f.sidestepFoes == 1 && c.f.sidestepShotHitSec == 0.9f, "... he does not notice the blow: the arrow, and one is counted");
    }

    void TheFacts() {
        const auto at = [](const std::function<void(Snapshot&)>& f, const Tuning& t = ShippedTuning()) { Snapshot s = Read(); f(s); Candidate c; if (!Get(s, c, t)) { Row(false, "a step to read"); } return c.f; };
        const auto near = [](float a, float b) { return std::fabs(a - b) < 0.001f; };
        Row(near(at([](Snapshot&) {}).sidestepStrikeSec, 0.75f), "the strike: (300 - 150) / 200 s"); Row(at([](Snapshot& s) { s.foes[0].handReach = 300.0f; }).sidestepStrikeSec == 0.0f, "... in its reach: now");
        Row(at([](Snapshot& s) { s.foes[0].handReach = 310.0f; s.foes[0].closeSpeed = kInf; }).sidestepStrikeSec == 0.0f, "... in its reach its pace does not matter"); Row(at([](Snapshot& s) { s.foes[0].closeSpeed = -50.0f; }).sidestepStrikeSec == Sidestep::kStrikeFarSec, "... going away: far");
        Row(at([](Snapshot& s) { s.foes[0].closeSpeed = 0.0f; }).sidestepStrikeSec == Sidestep::kStrikeFarSec, "... standing there: far"); Row(at([](Snapshot& s) { s.foes[0].closeSpeed = 0.01f; }).sidestepStrikeSec == Sidestep::kStrikeFarSec, "... creeping: far, never more");
        {   // a swing in the air from just past its reach: the blow carries it, not its pace (MFO-B1295)
            const auto lunge = [&](float d, float pace, float face = -1.0f) { return at([&](Snapshot& s) { Combatant& f = s.foes[0]; f.swinging = true; f.blowHitSec = kInf; f.x = f.dist = d; f.closeSpeed = pace; f.faceX = face; }); };
            bool same = true; const float unread = [] { Snapshot s = Read(); s.foes[0].swinging = true; s.foes[0].blowHitSec = kInf; s.foes[0].closeSpeed = kInf; return ScoreFor(s, ShippedTuning()); }(); for (const float d : { 151.0f, 200.0f, 300.0f, 400.0f }) for (const float v : { 0.0f, 2.0f, 250.0f }) { Snapshot s = Read(); s.foes[0].swinging = true; s.foes[0].blowHitSec = kInf; s.foes[0].x = s.foes[0].dist = d; s.foes[0].closeSpeed = v; same = same && lunge(d, v).sidestepStrikeSec == -1.0f && ScoreFor(s, ShippedTuning()) == unread; }
            Row(same && unread > 0.0f, "it swings at him from past its reach: when it lands is not known, whatever its pace toward him, and the read pace costs nothing"); Row(lunge(150.0f, 0.0f).sidestepStrikeSec == 0.0f, "... in its reach: now"); Row(lunge(300.0f, 0.0f, 1.0f).sidestepStrikeSec == Sidestep::kStrikeFarSec, "... its back to him: by its pace"); Row(lunge(300.0f, 0.0f, 0.0f).sidestepStrikeSec == -1.0f, "... its facing not read: not known");
            Row(near(lunge(401.0f, 200.0f).sidestepStrikeSec, 1.255f), "... from out of the strike distance: by its pace"); Row(lunge(300.0f, 0.0f).sidestepBlowSec == -1.0f, "... and nobody read when it lands: not known");
            Row(lunge(300.0f, -100.0f).sidestepStrikeSec == Sidestep::kStrikeFarSec && lunge(300.0f, -100.0f).sidestepFoes == 0, "... going away while it swings from past its reach: that blow does not reach him, by its pace, and it is not counted (MFO-B1308)"); Row(lunge(150.0f, -100.0f).sidestepStrikeSec == 0.0f, "... going away with him still in its reach: now");
            // a foe whose own reach is near or over HIS strike distance (400): the band is the larger one (MFO-B1305)
            const auto big = [&](float reach, float d, bool swings, float pace) { Snapshot s = Read(); Combatant& f = s.foes[0]; f.handReach = reach; f.x = f.dist = d; f.swinging = swings; f.blowHitSec = kInf; f.closeSpeed = pace; Candidate c; return Get(s, c) ? c.f.sidestepStrikeSec : -2.0f; };
            Row(big(390.0f, 450.0f, true, 0.0f) == -1.0f && big(430.0f, 431.0f, true, 0.0f) == -1.0f && big(512.0f, 1000.0f, true, 0.0f) == -1.0f, "a giant swings at him from past its reach, its feet planted: not known, as with a small foe"); Row(big(512.0f, 1025.0f, true, 0.0f) == Sidestep::kStrikeFarSec, "... from past its own band: by its pace");
            Row(big(512.0f, 1000.0f, false, kInf) == -1.0f && big(512.0f, 1025.0f, false, kInf) == -2.0f, "... it does not swing and its pace was not read: a reason inside the same band, none past it"); Row(big(30.0f, 390.0f, true, 0.0f) == -1.0f && big(30.0f, 401.0f, true, 0.0f) == Sidestep::kStrikeFarSec, "... a short reach leaves his own strike distance"); }
        {   // how far its blow can follow him (MFO-B1297)
            const auto turn = [&](float deg, float reach = 150.0f, float d = 300.0f) { return at([&](Snapshot& s) { Combatant& f = s.foes[0]; f.followDeg = deg; f.handReach = reach; f.x = f.dist = d; }).sidestepFollow; };
            Row(near(turn(45.0f), 1.0f) && near(turn(22.5f), 0.5f), "its blow can follow him 45 degrees, and a step of 150 at a reach of 150 is as much: 1"); Row(turn(0.0f) == 0.0f, "... not at all: 0, a measured one"); Row(turn(1000.0f) == Sidestep::kFollowMany && turn(180.0f, 260.0f) == Sidestep::kFollowMany, "... all round: capped");
            Row(turn(45.0f, 260.0f) > 1.4f, "... a longer reach: the same step takes him less far round it"); Row(near(turn(45.0f, 150.0f, 900.0f), 1.0f), "... from farther off no less: the blow falls from its reach"); Row(near(turn(45.0f, 400.0f, 150.0f), 1.0f), "... he stands inside its reach: from there"); Row(near(turn(45.0f, -1.0f, 150.0f), 1.0f), "... its reach not read: from where it stands");
            Row(turn(-1.0f) == -1.0f && turn(kInf) == -1.0f && turn(std::nanf("")) == -1.0f, "... not read, or no number: not known"); Tuning two = ShippedTuning(); two.sidestepStep = 0.0f; Row(at([](Snapshot&) {}, two).sidestepFollow == Sidestep::kFollowMany, "... a step of nothing takes him nowhere"); }
        Row(at([](Snapshot& s) { s.foes[0].rangedWeapon = true; s.foes[0].shotHitSec = 0.0f; }).sidestepStrikeSec < 0.0f, "... an archer's hand says nothing about its arrow: not known");
        Tuning wide = ShippedTuning(); wide.sidestepStep = 240.0f; Row(near(at([](Snapshot&) {}).sidestepRoom, 0.8f) && near(at([](Snapshot&) {}, wide).sidestepRoom, 0.5f), "the room is a share of t.sidestepStep"); Row(at([](Snapshot& s) { s.sidestepRoom = 900.0f; }).sidestepRoom == 1.0f, "... never over 1");
        Row(at([](Snapshot& s) { s.sidestepRoom = 0.0f; }).sidestepRoom == 0.0f && ScoreFor([] { Snapshot s = Read(); s.sidestepRoom = 0.0f; return s; }(), ShippedTuning()) == 0.0f, "... none at all is a veto (a measured 0 is not an unread one)");
        Row(near(at([](Snapshot&) {}).sidestepShots, 2.5f), "his shots: 100 health / 40"); Row(near(at([](Snapshot& s) { s.foes[0].armor = 0.5f; }).sidestepShots, 5.0f), "... its armor halves them"); Row(near(at([](Snapshot& s) { s.foes[0].armor = 0.5f; s.self.hitIsMagic = true; }).sidestepShots, 2.5f), "... not a spell's");
        Row(at([](Snapshot& s) { s.self.hit = 0.001f; }).sidestepShots == Sidestep::kShotsMany, "... many, never more");
        const auto hit = [&](const std::function<void(Combatant&)>& f) { Snapshot s = Struck(); s.foes[0].blowHitSec = kInf; f(s.foes[0]); return Sidestep::BlowAtHim(s, s.foes[0]); };
        Row(hit([](Combatant&) {}), "a swing in the air, he in its reach and in front of it"); Row(!hit([](Combatant& f) { f.swinging = false; }), "... none"); Row(!hit([](Combatant& f) { f.faceX = 1.0f; }), "... its back to him: not at him");
        Row(hit([](Combatant& f) { f.handReach = 140.0f; f.x = f.dist = 390.0f; }) && !hit([](Combatant& f) { f.handReach = 140.0f; f.x = f.dist = 401.0f; }), "... from past its own reach: it can carry the foe to him from inside the strike distance, from farther off it swings at the air"); Row(hit([](Combatant& f) { f.handReach = 460.0f; f.x = f.dist = 910.0f; }) && !hit([](Combatant& f) { f.handReach = 460.0f; f.x = f.dist = 930.0f; }), "... a dragon's or giant's reach is its own, not his");
        Row(!hit([](Combatant& f) { f.handReach = 140.0f; f.closeSpeed = -1.0f; }) && hit([](Combatant& f) { f.closeSpeed = -100.0f; }) && hit([](Combatant& f) { f.handReach = -1.0f; f.closeSpeed = -100.0f; }) && hit([](Combatant& f) { f.handReach = 140.0f; f.closeSpeed = kInf; }), "... going away it does not, unless he is in its reach already, or its reach or its pace was not read"); Row(hit([](Combatant& f) { f.handReach = -1.0f; }) && !hit([](Combatant& f) { f.handReach = -1.0f; f.x = f.dist = 401.0f; f.shotHitSec = 0.0f; }), "... its reach not read: the strike distance"); Row(hit([](Combatant& f) { f.faceX = 0.0f; }), "... a facing nobody read rules nothing out");
        const auto pal = [&](const std::function<void(Combatant&)>& f) { return at([&](Snapshot& s) { s.allies = { Body(0x14, 500.0f) }; f(s.allies[0]); }).sidestepFriend; };
        Row(pal([](Combatant&) {}), "a friend with a blade 200 from the foe can take it"); Row(pal([](Combatant& a) { a.isPlayer = true; }) && pal([](Combatant& a) { a.id = 0x55; a.isPlayer = false; }), "... the player as well as anybody (MFO-B1302)"); Row(!pal([](Combatant& a) { a.x = 900.0f; }), "... not from 600"); Row(!pal([](Combatant& a) { a.downed = true; }) && !pal([](Combatant& a) { a.paralysed = true; }), "... not lying down or paralysed");
        Row(!pal([](Combatant& a) { a.rangedWeapon = true; }), "... not with a bow"); Row(!pal([](Combatant& a) { a.hpMax = 0.0f; }), "... not one nobody can read"); Row(!at([](Snapshot&) {}).sidestepFriend, "... alone: nobody");
        Row(at([](Snapshot&) {}).sidestepMissed == Tri::Yes, "what the last step did is passed on");
        Row(at([](Snapshot&) {}).dist == 300.0f, "how far it is"); Row(at([](Snapshot& s) { s.foes[0].hp = 0.0f; }).sidestepShots == -1.0f, "a foe with no health left needs no shot: not known");
        const auto beside = [&](float y) { return at([&](Snapshot& s) { s = Struck(); Combatant& f = s.foes[0]; f.x = 0.0f; f.y = f.dist = 200.0f; f.faceX = 0.0f; f.faceY = y; }).sidestepBlowSec == 0.5f; }; Row(beside(-1.0f) && !beside(1.0f), "the swing is judged across too, not only along");
    }

    // A FACT NOBODY READ IS NEUTRAL. For each consideration: with its fact unread no curve and no weight of it can change the score (so it gives no bonus and no veto), and the
    // same change does move the score once the fact is read (so the row can fail).
    void Unread() {
        struct Case { Cons cons; const char* fact; std::function<void(Snapshot&)> unread; Snapshot (*read)() = &Read; };
        const Case cases[] = {
            { Cons::SidestepStrike, "its closing speed", [](Snapshot& s) { s.foes[0].closeSpeed = kInf; } }, { Cons::SidestepStrike, "its reach", [](Snapshot& s) { s.foes[0].handReach = -1.0f; } },
            { Cons::SidestepRoom, "the room", [](Snapshot& s) { s.sidestepRoom = -1.0f; } }, { Cons::SidestepShot, "his own hit", [](Snapshot& s) { s.self.hit = 0.0f; } },
            { Cons::SidestepSwing, "when its blow lands", [](Snapshot& s) { s.foes[0].blowHitSec = kInf; }, &Struck }, { Cons::SidestepSwing, "its blow, for there is none,", [](Snapshot& s) { s.foes[0].blowHitSec = -1.0f; }, &Struck }, { Cons::SidestepFollow, "how far its blow can follow him", [](Snapshot& s) { s.foes[0].followDeg = -1.0f; } }, { Cons::SidestepAim, "when its shot hits", [](Snapshot& s) { s.foes[0].shotHitSec = kInf; s.foes[0].casting = true; }, &Shot }, { Cons::SidestepMissed, "the last step", [](Snapshot& s) { s.foes[0].sidestepMissed = Tri::Unknown; } },
        };
        const Tuning& t = ShippedTuning();
        for (const Case& k : cases) {
            Snapshot off = k.read(); k.unread(off); const float was = ScoreFor(off, t), full = ScoreFor(k.read(), t); bool still = was > 0.0f, moves = false;
            for (const float y : { 0.0f, 0.3f, 1.0f, 3.0f }) { Tuning x = t; Curve flat; flat.a = 0.0f; flat.b = y; x.curve[static_cast<std::size_t>(k.cons)] = flat; still = still && ScoreFor(off, x) == was; moves = moves || ScoreFor(k.read(), x) != full; }
            Row(still, std::string("not read, ") + k.fact + ": no curve of " + std::string(Name(k.cons)) + " changes the score"); Row(moves, "... read, it does");
            Candidate c; std::vector<Term> terms; if (Get(off, c)) { const Mind m; (void)ScoreOne(c, m, Profile{}, t, 3, 0.0f, &terms); } bool named = false; for (const Term& q : terms) named = named || q.cons == k.cons;
            Row(!terms.empty() && !named, "... and it is not among the terms");
        }
        Row(ScoreFor(Bare(), t) > 0.0f, "a blade in striking distance and nothing read but that: a step still has a score");
        Snapshot nan = Read(); nan.foes[0].closeSpeed = std::nanf(""); nan.foes[0].handReach = std::nanf(""); nan.sidestepRoom = std::nanf(""); Candidate c; Row(Get(nan, c) && c.f.sidestepStrikeSec == -1.0f && c.f.sidestepRoom == -1.0f, "a NaN is not read either");
    }

    void Scores() {
        const Tuning& t = ShippedTuning(); Profile no; no.family[static_cast<std::size_t>(Family::Sidestep)] = 0.0f; Row(ScoreFor(Read(), t, no) == 0.0f, "a class refuses it with a family weight of 0");
        const auto with = [&](const std::function<void(Snapshot&)>& f) { Snapshot s = Read(); f(s); return ScoreFor(s, t); }; const float is = with([](Snapshot&) {});
        Row(with([](Snapshot& s) { s.foes[0].closeSpeed = 100.0f; }) < is && with([](Snapshot& s) { s.foes[0].closeSpeed = 10.0f; }) == 0.0f, "less, the later it can strike, and nothing when that is far off"); Row(with([](Snapshot& s) { s.sidestepRoom = 60.0f; }) < is, "less, the narrower the way");
        Row(with([](Snapshot& s) { s.self.hp = 50.0f; }) > is, "more, the more he is hurt"); Row(with([](Snapshot& s) { s.self.hit = 200.0f; }) < is, "less, when his next shot ends it"); Row(with([](Snapshot& s) { s = Struck(); }) > with([](Snapshot& s) { s = Struck(); s.foes[0].swinging = false; s.foes[0].blowHitSec = -1.0f; }), "more with its blow in the air and time to step from it");
        Row(with([](Snapshot& s) { s.foes[0].sidestepMissed = Tri::No; }) < with([](Snapshot& s) { s.foes[0].sidestepMissed = Tri::Unknown; }), "less, when the last one did not help"); Row(with([](Snapshot& s) { s.allies = { Body(0x14, 500.0f) }; }) > is, "more with a friend beside the foe");
        const auto more = [&](std::uint32_t n) { return with([&](Snapshot& s) { for (std::uint32_t i = 0; i < n; ++i) { s.foes.push_back(Body(0x91 + i, 700.0f)); Combatant& f = s.foes.back(); f.targetId = kHe; f.handReach = 100.0f; f.closeSpeed = 300.0f; } }); }; Row(more(1) < is && more(2) < more(1) && more(2) > 0.0f, "less with a second foe on him, and less again with a third: a step from one is a step into another");
        {   // who counts as one (MFO-B1296): a foe with a harm on its way, not everybody who has him as his target
            Snapshot s = Read(); for (std::uint32_t i = 0; i < 4; ++i) { s.foes.push_back(Body(0x91 + i, 3000.0f)); Combatant& f = s.foes.back(); f.targetId = kHe; f.sight = Sight::Occluded; f.rangedWeapon = i < 2; f.handReach = 100.0f; f.closeSpeed = 0.0f; f.shotHitSec = -1.0f; } Candidate c; Row(Get(s, c) && c.f.sidestepFoes == 1 && Score(c, t) == is, "two idle archers and two blades that do not come, all with him as their target: he counts one, and the step is worth what it was");
            s.foes[1].sight = Sight::Visible; s.foes[1].shotHitSec = 1.2f; Row(Get(s, c) && c.f.sidestepFoes == 2, "... one of the archers shoots: two"); s.foes[1].shotHitSec = 60.0f; Row(Get(s, c) && c.f.sidestepFoes == 1, "... a shot far off is none"); }
        const auto turn = [&](float deg) { return with([&](Snapshot& s) { s.foes[0].followDeg = deg; }); }; Row(turn(20.0f) > turn(45.0f) && turn(45.0f) > turn(80.0f) && turn(80.0f) > turn(120.0f) && turn(120.0f) > turn(134.0f) && turn(180.0f) > 0.0f, "less, the farther its blow can follow him (a giant's club, a dagger that tracks him), with nothing flat up to three times his step (MFO-B1309), and never a veto");
        Row(turn(20.0f) >= turn(-1.0f), "... one that cannot is worth no less than one nobody read");
        Tuning x = t; std::string why; Row(SetTuningScalar(x, "t.sidestepCd", 4.0f, &why) && x.sidestepCooldownSec == 4.0f && SetTuningScalar(x, "t.sidestepStep", 90.0f, &why) && x.sidestepStep == 90.0f && SetTuningScalar(x, "t.sidestepMaxSec", 1.0f, &why) && x.sidestepMaxSec == 1.0f, "three t.sidestep* rows are set by name");
        Row(SetTuningScalar(x, "t.sidestepLateSec", 0.5f, &why) && x.sidestepLateSec == 0.5f && SetTuningScalar(x, "t.sidestepBlowSec", 0.9f, &why) && x.sidestepBlowSec == 0.9f, "... and the fourth and the fifth");
        Row(static_cast<int>(Family::Sidestep) == static_cast<int>(Family::Decast) + 1 && static_cast<int>(Cons::SidestepStrike) == static_cast<int>(Cons::HoldKept) + 1 && static_cast<int>(Cons::SidestepFollow) == static_cast<int>(Cons::SidestepAim) + 1 && static_cast<std::size_t>(Cons::SidestepFollow) + 1 == kCons && Name(Family::Sidestep) == "sidestep", "the family and its considerations are APPENDED");
        for (std::size_t i = static_cast<std::size_t>(Cons::SidestepStrike); i < kCons; ++i) for (std::size_t f = 0; f < kFamilies; ++f) for (const auto& u : detail::SetFor(static_cast<Family>(f), static_cast<Family>(f))) if (u.cons == static_cast<Cons>(i) && f != static_cast<std::size_t>(Family::Sidestep)) Row(false, "a sidestep row in another family's set");
    }

    // THE ROAD SHUT (MFO-B1292): the hosts fill the new facts before anybody opens the road. No candidate and no score may move.
    void Shut() {
        const auto said = [](const Snapshot& s, const ClassGate& g) { std::string r; const Generated gen = Generate(s, g, ShippedTuning()); const Mind m; for (const auto* l : { &gen.actions, &gen.postures, &gen.moveOnly }) for (const Candidate& c : *l) { char b[96]; std::snprintf(b, sizeof b, "%d/%x/%x/%a ", static_cast<int>(c.family), c.form, c.target, static_cast<double>(ScoreOne(c, m, Profile{}, ShippedTuning(), 3, 0.0f, nullptr))); r += b; } return r; };
        bool same = true, some = false; for (int board = 0; board < 6; ++board) for (int hand = 0; hand < 3; ++hand) {
            Snapshot a = Struck(); a.sidestepRoad = (board & 1) != 0; a.sidestepPoint = !a.sidestepRoad; a.sidestepRoom = -1.0f; a.drawn = hand == 0 ? PostureKind::Bow : hand == 1 ? PostureKind::Melee : PostureKind::None; a.book.entries = { Spell(2000.0f) }; a.self.hp = board < 3 ? 20.0f : 90.0f; a.self.sp = a.self.spMax = a.self.mp = a.self.mpMax = 100.0f;
            a.concealRoad = a.concealPoint = a.groundRoad = a.bashRoad = a.blockRoad = true; Combatant& f = a.foes[0]; f.hit = 20.0f; f.hitsPerSec = 1.0f; f.rangedWeapon = board % 3 == 2; a.allies = { Body(0x14, 500.0f, 30.0f) }; f.closeSpeed = kInf; f.handReach = -1.0f; f.faceX = f.faceY = 0.0f; f.sidestepMissed = Tri::Unknown; f.shotHitSec = f.blowHitSec = kInf; f.followDeg = -1.0f;
            Snapshot b = a; b.sidestepRoom = 10.0f; b.concealReady = false; for (Combatant* q : { &b.foes[0], &b.allies[0], &b.self }) { q->closeSpeed = 400.0f; q->handReach = 90.0f; q->faceX = 1.0f; q->sidestepMissed = Tri::No; q->shotHitSec = q->blowHitSec = 0.0f; q->followDeg = 0.0f; q->noticed = Tri::No; }
            ClassGate g; g.disengage = g.block = true; const std::string x = said(a, g); same = same && x == said(b, g); some = some || !x.empty(); }
        Row(same && some, "the road shut: the new facts, filled or not, change no candidate and no score");
    }
}

int SidestepRows() {
    std::printf("\n== the sidestep (kernel/KSidestep.h) ==\n");
    Offered(); Kept(); WhichFoe(); Shooter(); Blow(); Notices(); TheFacts(); Unread(); Scores(); Shut(); return g_bad;
}

#if defined(SIDESTEP_STANDALONE)
int main() { const int bad = SidestepRows(); std::printf("\n%d sidestep check(s) failed\n", bad); return bad; }
#endif
