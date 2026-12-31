// tools/iaus_harness/sidestep_rows.cpp -- the sidestep's rule text (native/iaus/kernel/KSidestep.h, slice K1, movement-plan.md 3.2): who is offered one, from which foe,
// what the scorer reads, and that a fact nobody read can do nothing. Host only. No number of its curves is judged here: they are placeholders.
//
// Alone: g++ -std=c++23 -O2 -DMFO_K_STD=1 -DSIDESTEP_STANDALONE -I native native/iaus/{Curves,Catalogue,ClassCurves,Score,Decide,Generate,SpellWorth}.cpp
//            tools/iaus_harness/sidestep_rows.cpp -o sidestep_rows && ./sidestep_rows
#include "iaus/Core.h"
#include "iaus/Generate.h"
#include "iaus/Iaus_internal.h"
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
    // ... and every fact read.
    Snapshot Read() {
        Snapshot s = Bare(); s.self.hit = 40.0f; s.sidestepRoom = 120.0f; Combatant& f = s.foes[0];
        f.closeSpeed = 200.0f; f.handReach = 150.0f; f.faceX = -1.0f; f.faceY = 0.0f; f.sidestepMissed = Tri::Yes; f.swinging = true; return s;
    }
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
        s.concealPoint = true; s.self.hp = 90.0f; Row(Count(s, plain) == 1, "... not wanted: a step");
        ClassGate thief; thief.disengage = thief.sneakClass = true; s = Bare(); s.concealRoad = s.concealPoint = true; s.foes[0].detectsMe = Tri::Yes; Row(Count(s, thief) == 0, "a hide run is wanted: none");
        s.foes[0].detectsMe = Tri::No; Row(Count(s, thief) == 1, "... nobody has found him: a step");
    }

    void WhichFoe() {
        const auto one = [](const std::function<void(Combatant&)>& f) { Snapshot s = Bare(); f(s.foes[0]); return Count(s); };
        Row(one([](Combatant& f) { f.targetId = 0; }) == 0 && one([](Combatant& f) { f.targetId = 0x14; }) == 0, "a foe that is not on him is no reason"); Row(one([](Combatant& f) { f.paralysed = true; }) == 0, "... nor a paralysed one");
        Row(one([](Combatant& f) { f.fleeing = true; }) == 0, "... nor a fleeing one"); Row(one([](Combatant& f) { f.downed = true; }) == 0, "... nor one that is down"); Row(one([](Combatant& f) { f.hpMax = 0.0f; }) == 0 && one([](Combatant& f) { f.dist = kInf; }) == 0, "... nor one nobody can read");
        Row(one([](Combatant& f) { f.rangedWeapon = true; }) == 1, "an archer on him is");
        Snapshot s = Bare(); s.foes.push_back(Body(0x91, 200.0f)); s.foes[1].targetId = kHe; Candidate c; Row(Get(s, c) && c.target == 0x91 && c.f.sidestepFoes == 2, "two on him: the nearer one, and both are counted");
        s.foes[1].rangedWeapon = true; Row(Get(s, c) && c.target == kFoe, "... the nearer one shoots: the one that has to come is stepped away from"); std::swap(s.foes[0], s.foes[1]); Row(Get(s, c) && c.target == kFoe, "... in any order of the list");
        s.foes[0].rangedWeapon = false; s.foes[0].targetId = 0x14; Row(Get(s, c) && c.target == kFoe && c.f.sidestepFoes == 1, "... the nearer one is on somebody else: not that one, and one is counted");
    }

    void TheFacts() {
        const auto at = [](const std::function<void(Snapshot&)>& f, const Tuning& t = ShippedTuning()) { Snapshot s = Read(); f(s); Candidate c; if (!Get(s, c, t)) { Row(false, "a step to read"); } return c.f; };
        const auto near = [](float a, float b) { return std::fabs(a - b) < 0.001f; };
        Row(near(at([](Snapshot&) {}).sidestepStrikeSec, 0.75f), "the strike: (300 - 150) / 200 s"); Row(at([](Snapshot& s) { s.foes[0].handReach = 300.0f; }).sidestepStrikeSec == 0.0f, "... in its reach: now");
        Row(at([](Snapshot& s) { s.foes[0].handReach = 310.0f; s.foes[0].closeSpeed = kInf; }).sidestepStrikeSec == 0.0f, "... in its reach its pace does not matter"); Row(at([](Snapshot& s) { s.foes[0].closeSpeed = -50.0f; }).sidestepStrikeSec == Sidestep::kStrikeFarSec, "... going away: far");
        Row(at([](Snapshot& s) { s.foes[0].closeSpeed = 0.0f; }).sidestepStrikeSec == Sidestep::kStrikeFarSec, "... standing there: far"); Row(at([](Snapshot& s) { s.foes[0].closeSpeed = 0.01f; }).sidestepStrikeSec == Sidestep::kStrikeFarSec, "... creeping: far, never more");
        Row(at([](Snapshot& s) { s.foes[0].rangedWeapon = true; }).sidestepStrikeSec < 0.0f, "... an archer's hand says nothing about its arrow: not known");
        Tuning wide = ShippedTuning(); wide.sidestepStep = 240.0f; Row(near(at([](Snapshot&) {}).sidestepRoom, 0.8f) && near(at([](Snapshot&) {}, wide).sidestepRoom, 0.5f), "the room is a share of t.sidestepStep"); Row(at([](Snapshot& s) { s.sidestepRoom = 900.0f; }).sidestepRoom == 1.0f, "... never over 1");
        Row(at([](Snapshot& s) { s.sidestepRoom = 0.0f; }).sidestepRoom == 0.0f && ScoreFor([] { Snapshot s = Read(); s.sidestepRoom = 0.0f; return s; }(), ShippedTuning()) == 0.0f, "... none at all is a veto (a measured 0 is not an unread one)");
        Row(near(at([](Snapshot&) {}).sidestepShots, 2.5f), "his shots: 100 health / 40"); Row(near(at([](Snapshot& s) { s.foes[0].armor = 0.5f; }).sidestepShots, 5.0f), "... its armor halves them"); Row(near(at([](Snapshot& s) { s.foes[0].armor = 0.5f; s.self.hitIsMagic = true; }).sidestepShots, 2.5f), "... not a spell's");
        Row(at([](Snapshot& s) { s.self.hit = 0.001f; }).sidestepShots == Sidestep::kShotsMany, "... many, never more");
        Row(at([](Snapshot&) {}).foeSwinging, "a swing in the air, he in front of it"); Row(!at([](Snapshot& s) { s.foes[0].swinging = false; }).foeSwinging, "... none"); Row(!at([](Snapshot& s) { s.foes[0].faceX = 1.0f; }).foeSwinging, "... its back to him: not at him");
        Row(!at([](Snapshot& s) { s.foes[0].x = s.foes[0].dist = 900.0f; }).foeSwinging, "... far out of its reach: not at him"); Row(at([](Snapshot& s) { s.foes[0].faceX = 0.0f; }).foeSwinging, "... a facing nobody read rules nothing out");
        const auto pal = [&](const std::function<void(Combatant&)>& f) { return at([&](Snapshot& s) { s.allies = { Body(0x14, 500.0f) }; f(s.allies[0]); }).sidestepFriend; };
        Row(pal([](Combatant&) {}), "a friend with a blade 200 from the foe can take it"); Row(!pal([](Combatant& a) { a.x = 900.0f; }), "... not from 600"); Row(!pal([](Combatant& a) { a.downed = true; }) && !pal([](Combatant& a) { a.paralysed = true; }), "... not lying down or paralysed");
        Row(!pal([](Combatant& a) { a.rangedWeapon = true; }), "... not with a bow"); Row(!pal([](Combatant& a) { a.hpMax = 0.0f; }), "... not one nobody can read"); Row(!at([](Snapshot&) {}).sidestepFriend, "... alone: nobody");
        Row(at([](Snapshot&) {}).sidestepMissed == Tri::Yes, "what the last step did is passed on");
        Row(at([](Snapshot&) {}).dist == 300.0f, "how far it is"); Row(at([](Snapshot& s) { s.foes[0].hp = 0.0f; }).sidestepShots == -1.0f, "a foe with no health left needs no shot: not known");
        const auto beside = [&](float y) { return at([&](Snapshot& s) { Combatant& f = s.foes[0]; f.x = 0.0f; f.y = f.dist = 200.0f; f.faceX = 0.0f; f.faceY = y; }).foeSwinging; }; Row(beside(-1.0f) && !beside(1.0f), "the swing is judged across too, not only along");
    }

    // A FACT NOBODY READ IS NEUTRAL. For each consideration: with its fact unread no curve and no weight of it can change the score (so it gives no bonus and no veto), and the
    // same change does move the score once the fact is read (so the row can fail).
    void Unread() {
        struct Case { Cons cons; const char* fact; std::function<void(Snapshot&)> unread; };
        const Case cases[] = {
            { Cons::SidestepStrike, "its closing speed", [](Snapshot& s) { s.foes[0].closeSpeed = kInf; } }, { Cons::SidestepStrike, "its reach", [](Snapshot& s) { s.foes[0].handReach = -1.0f; } },
            { Cons::SidestepRoom, "the room", [](Snapshot& s) { s.sidestepRoom = -1.0f; } }, { Cons::SidestepShot, "his own hit", [](Snapshot& s) { s.self.hit = 0.0f; } },
            { Cons::SidestepSwing, "its swing", [](Snapshot& s) { s.foes[0].swinging = false; } }, { Cons::SidestepMissed, "the last step", [](Snapshot& s) { s.foes[0].sidestepMissed = Tri::Unknown; } },
        };
        const Tuning& t = ShippedTuning();
        for (const Case& k : cases) {
            Snapshot off = Read(); k.unread(off); const float was = ScoreFor(off, t), full = ScoreFor(Read(), t); bool still = was > 0.0f, moves = false;
            for (const float y : { 0.0f, 0.3f, 1.0f, 3.0f }) { Tuning x = t; Curve flat; flat.a = 0.0f; flat.b = y; x.curve[static_cast<std::size_t>(k.cons)] = flat; still = still && ScoreFor(off, x) == was; moves = moves || ScoreFor(Read(), x) != full; }
            Row(still, std::string("not read, ") + k.fact + ": no curve of " + std::string(Name(k.cons)) + " changes the score"); Row(moves, "... read, it does");
            Candidate c; std::vector<Term> terms; if (Get(off, c)) { const Mind m; (void)ScoreOne(c, m, Profile{}, t, 3, 0.0f, &terms); } bool named = false; for (const Term& q : terms) named = named || q.cons == k.cons;
            Row(!terms.empty() && !named, "... and it is not among the terms");
        }
        Row(ScoreFor(Bare(), t) > 0.0f, "nothing read but the distance: a step still has a score");
        Snapshot nan = Read(); nan.foes[0].closeSpeed = std::nanf(""); nan.foes[0].handReach = std::nanf(""); nan.sidestepRoom = std::nanf(""); Candidate c; Row(Get(nan, c) && c.f.sidestepStrikeSec == -1.0f && c.f.sidestepRoom == -1.0f, "a NaN is not read either");
    }

    void Scores() {
        const Tuning& t = ShippedTuning(); Profile no; no.family[static_cast<std::size_t>(Family::Sidestep)] = 0.0f; Row(ScoreFor(Read(), t, no) == 0.0f, "a class refuses it with a family weight of 0");
        const auto with = [&](const std::function<void(Snapshot&)>& f) { Snapshot s = Read(); f(s); return ScoreFor(s, t); }; const float is = with([](Snapshot&) {});
        Row(with([](Snapshot& s) { s.foes[0].closeSpeed = 100.0f; }) < is && with([](Snapshot& s) { s.foes[0].closeSpeed = 10.0f; }) == 0.0f, "less, the later it can strike, and nothing when that is far off"); Row(with([](Snapshot& s) { s.sidestepRoom = 60.0f; }) < is, "less, the narrower the way");
        Row(with([](Snapshot& s) { s.self.hp = 50.0f; }) > is, "more, the more he is hurt"); Row(with([](Snapshot& s) { s.self.hit = 200.0f; }) < is, "less, when his next shot ends it"); Row(with([](Snapshot& s) { s.foes[0].swinging = false; }) < is, "more with its swing in the air");
        Row(with([](Snapshot& s) { s.foes[0].sidestepMissed = Tri::No; }) < with([](Snapshot& s) { s.foes[0].sidestepMissed = Tri::Unknown; }), "less, when the last one did not help"); Row(with([](Snapshot& s) { s.allies = { Body(0x14, 500.0f) }; }) > is, "more with a friend beside the foe");
        Row(with([](Snapshot& s) { for (std::uint32_t i = 0; i < 2; ++i) { s.foes.push_back(Body(0x91 + i, 700.0f)); s.foes.back().targetId = kHe; } }) > is, "more with three on him");
        Tuning x = t; std::string why; Row(SetTuningScalar(x, "t.sidestepCd", 4.0f, &why) && x.sidestepCooldownSec == 4.0f && SetTuningScalar(x, "t.sidestepStep", 90.0f, &why) && x.sidestepStep == 90.0f && SetTuningScalar(x, "t.sidestepMaxSec", 1.0f, &why) && x.sidestepMaxSec == 1.0f, "the three t.sidestep* rows are set by name");
        Row(static_cast<int>(Family::Sidestep) == static_cast<int>(Family::Decast) + 1 && static_cast<int>(Cons::SidestepStrike) == static_cast<int>(Cons::HoldKept) + 1 && static_cast<std::size_t>(Cons::SidestepMissed) + 1 == kCons && Name(Family::Sidestep) == "sidestep", "the family and its considerations are APPENDED");
        for (std::size_t i = static_cast<std::size_t>(Cons::SidestepStrike); i < kCons; ++i) for (std::size_t f = 0; f < kFamilies; ++f) for (const auto& u : detail::SetFor(static_cast<Family>(f), static_cast<Family>(f))) if (u.cons == static_cast<Cons>(i) && f != static_cast<std::size_t>(Family::Sidestep)) Row(false, "a sidestep row in another family's set");
    }
}

int SidestepRows() {
    std::printf("\n== the sidestep (kernel/KSidestep.h) ==\n");
    Offered(); Kept(); WhichFoe(); TheFacts(); Unread(); Scores(); return g_bad;
}

#if defined(SIDESTEP_STANDALONE)
int main() { const int bad = SidestepRows(); std::printf("\n%d sidestep check(s) failed\n", bad); return bad; }
#endif
