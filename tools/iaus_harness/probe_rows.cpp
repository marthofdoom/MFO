// The rows of the iaus-five measuring slices (native/selftest/*Calc.h). Built and run by run.sh. Every group holds the
// planted fault the slice was asked for: the row must FAIL on it.
#include "selftest/AreaCalc.h"
#include "selftest/ArmCalc.h"
#include "selftest/FixtureKinds.h"
#include "selftest/LightCalc.h"
#include "selftest/RunnerCalc.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {
    int  g_bad = 0, g_n = 0;
    void Check(bool a_ok, const char* a_what) {
        ++g_n;
        if (a_ok) return;
        ++g_bad;
        std::printf("FAIL %s\n", a_what);
    }
    bool Near(float a, float b) { return std::fabs(a - b) < 0.01f; }

    void Light() {
        using namespace MFO::SelfTest::LightCalc;
        // A white lamp (colour sum 3, fade 1) of radius 200 at 100 units gives 1 - 0.25 = 0.75; a shadow lamp (sum 1.5, fade 2) of radius 100 at
        // 50 units gives 0.75 too; ambient 0.3 and direct 0.6 x scale 0.5 give 0.1 + 0.1. In all 170.
        const Lamp active{ 3.0f, 1.0f, 200.0f, 100.0f, true, Array::Active, true };
        const Lamp shadow{ 1.5f, 2.0f, 100.0f, 50.0f, true, Array::Shadow, true };
        const Sun  sun{ 0.3f, 0.6f, 0.5f, true };
        const std::vector<Lamp> both{ active, shadow };
        const float game = 170.0f;
        Check(Near(Level(both, sun), game), "light: the sum of both arrays by hand");
        Check(Agree(Level(both, sun), game), "light: agrees with the game's value");
        // THE PLANTED FAULT: one light array is skipped.
        Check(!Agree(Level(std::vector<Lamp>{ active }, sun), game), "light, planted: the shadow array skipped must not agree");
        Check(!Agree(Level(std::vector<Lamp>{ shadow }, sun), game), "light, planted: the active array skipped must not agree");
        {
            Tally t;
            for (int i = 0; i < kSamples; ++i) {
                const std::vector<Lamp> skipped{ active };
                const float             v = Level(skipped, sun);
                Count(t, Agree(v, game), OtherLineTest(skipped, sun, game), true);
            }
            Check(Judge(t) == End::Wrong, "light, planted: a run with one array skipped is judged Wrong");
        }
        Lamp hidden = shadow;
        hidden.reaches = false;
        const std::vector<Lamp> ours{ active, hidden };
        Check(Near(Level(ours, sun), 95.0f), "light: a shadow lamp with no line to him gives nothing");
        Check(OtherLineTest(ours, sun, game) == Other::Rare, "light: another line test would explain it");
        Check(OtherLineTest(ours, sun, 200.0f) == Other::None, "light: no line test explains 200");
        {
            // Eight shadow lamps of 7.5 to 60 points: their choices lie so close that any value is matched. Said to be chance, not a match.
            std::vector<Lamp> many;
            for (int i = 1; i <= 8; ++i) many.push_back({ 1.5f, 0.2f * static_cast<float>(i), 100.0f, 50.0f, true, Array::Shadow, false });
            Check(OtherLineTest(many, sun, 150.0f) == Other::Chance, "light: with many shadow lamps a match is chance");
            many.push_back(many.front());
            Check(OtherLineTest(many, sun, 1000.0f) == Other::Chance, "light: more shadow lamps than are searched is undecided, not wrong");
        }
        Lamp blockedActive = active;
        blockedActive.reaches = false;
        Check(Near(Level(std::vector<Lamp>{ blockedActive }, Sun{}), 75.0f), "light: an active lamp needs no line");
        Lamp far = active;
        far.dist = 400.0f;
        Check(Near(Share(far), 0.0f), "light: beyond the radius nothing");
        Lamp flat = far;
        flat.point = false;
        Check(Near(Share(flat), 1.0f), "light: a lamp that is no point light has no falloff");
        Lamp zero = active;
        zero.radius = 0.0f;
        Check(Near(Share(zero), 0.0f), "light: radius 0 is no division by zero");
        Sun dark = sun;
        dark.counted = false;
        Check(Near(Level({}, dark), 10.0f), "light: the sun behind a wall leaves the ambient part");
        Check(Agree(101.9f, 100.0f) == true && !Agree(105.1f, 100.0f) && Agree(1.9f, 0.0f) && !Agree(2.1f, 0.0f), "light: the tolerance's edges");
        Tally few;
        for (int i = 0; i < kFewest - 1; ++i) Count(few, true, Other::None, true);
        Check(Judge(few) == End::Few, "light: too few samples are not judged");
        Tally good, line;
        for (int i = 0; i < 100; ++i) { Count(good, i >= 5, Other::None, true); Count(line, i >= 40, Other::Rare, true); }
        Check(Judge(good) == End::Holds && Judge(line) == End::LineTest, "light: 95 of 100 hold; 40 explained by the line test are said so");
        Tally open, wrong;
        for (int i = 0; i < 100; ++i) { Count(open, i >= 40, Other::Chance, true); Count(wrong, i >= 40, Other::None, true); }
        Check(Judge(open) == End::Undecided && Judge(wrong) == End::Wrong, "light: chance matches neither hold the sum nor refute it");
        // Telling: the lamps give at least twice the tolerance (5% of 200 = 10, so 20 points).
        Check(Telling(20.0f, 200.0f) && !Telling(19.0f, 200.0f) && Telling(5.0f, 20.0f) && !Telling(4.9f, 20.0f), "light: telling needs twice the tolerance");
        Tally dim, dimWrong, enough, unseen;
        for (int i = 0; i < 100; ++i) {
            Count(dim, true, Other::None, i < kTellingFewest - 1);
            Count(dimWrong, false, Other::None, i < kTellingFewest - 1);
            Count(enough, true, Other::None, i < kTellingFewest);
            Count(unseen, i >= 4, Other::None, i < kTellingFewest);   // 96 of 100 agree, but 4 of the 20 telling ones do not
        }
        Check(Judge(dim) == End::Dim && Judge(enough) == End::Holds, "light: under 20 telling samples that agree is no PASS");
        Check(Judge(dimWrong) == End::Wrong, "light, planted: lamps our read misses are a FAIL, not a dim place");
        Check(Judge(unseen) == End::Wrong, "light: the telling samples must hold too");

        WhyIn w;
        w.selfDelivery = true;
        Check(Why(w) == (kD1 | kD2), "why: Candlelight at an ally out of combat today = D1 + D2");
        w.controller = true;
        Check(Why(w) == (kOther | kD2), "why: refused in a fight is not D1");
        w.served = w.asked = true;
        w.bookLight = true;
        Check(Why(w) == 0u, "why: served and marked = nothing stops it");
        w.asked = false;
        Check(Why(w) == kD3, "why: the player's answer used for another = D3");
        WhyIn m;
        m.aimed = true;
        Check(Why(m) == (kD4 | kD2), "why: Magelight = D4 + D2");
        WhyIn me;
        me.self = true;
        me.selfDelivery = true;
        Check(Why(me) == kD2, "why: at himself only the book's mark is missing");
    }

    void Area() {
        using namespace MFO::SelfTest::AreaCalc;
        const auto of = [](const SpellIn& a_s, const Fx& a_f) { return OfSpell(a_s, std::span<const Fx>(&a_f, 1)); };
        Fx cloak;
        cloak.cloak = true;
        cloak.cloakReach = 213.0f;
        cloak.duration = 60.0f;
        const Answer c = of({ true, false, false }, cloak);
        Check(c.kind == Kind::Follows && Near(c.radius, 213.0f) && Near(c.duration, 60.0f), "area: a cloak follows its caster");
        Fx modded = cloak;   // a mod's cloak with an area: the engine still reaches by the magnitude
        modded.area = 640.0f;
        Fx bare = modded;
        bare.cloakReach = 0.0f;
        Check(Near(of({}, modded).radius, 213.0f) && Near(of({}, bare).radius, 640.0f), "area: a cloak's magnitude comes before its area");
        Check(Near(SecondsLeft(15.0f, 60.0f, 4.0f), 11.0f) && Near(SecondsLeft(0.0f, 60.0f, 4.0f), 56.0f) && Near(SecondsLeft(15.0f, 60.0f, 20.0f), 0.0f),
              "area: what a circle has left");
        // THE PLANTED FAULT: a cloak marked fixed. Its area goes where he goes, so the live check contradicts it.
        const Trace withHim{ true, 400.0f, 390.0f }, stayed{ true, 400.0f, 0.0f };
        Check(JudgeLive(c.kind, withHim) == Live::Confirmed, "area: the live check confirms a cloak that goes with him");
        Check(JudgeLive(Kind::Fixed, withHim) == Live::Contradicted, "area, planted: a cloak marked fixed is contradicted");
        Check(JudgeLive(Kind::Fixed, stayed) == Live::Confirmed && JudgeLive(Kind::Follows, stayed) == Live::Contradicted, "area: a circle that stayed");
        Check(JudgeLive(Kind::Fixed, { true, 100.0f, 0.0f }) == Live::NotTested && JudgeLive(Kind::Fixed, {}) == Live::NotSeen, "area: no walk, no area = no verdict");
        Fx noRadius;
        noRadius.cloak = true;
        Check(of({ true, false, false }, noRadius).kind == Kind::Unknown, "area: a cloak with no radius is a named unknown");
        Fx circle;
        circle.spawnsHazard = circle.hazardRead = true;
        circle.hazardRadius = 320.0f;
        circle.duration = 60.0f;
        circle.hazardLife = 15.0f;
        Check(of({ true, false, false }, circle).kind == Kind::Fixed && Near(of({}, circle).duration, 15.0f), "area: a spawned hazard is fixed, with its own life");
        circle.hazardInherits = true;
        Check(Near(of({}, circle).duration, 60.0f), "area: or the effect's");
        Fx lost = circle;
        lost.hazardRead = false;
        Check(of({}, lost).kind == Kind::Unknown, "area: a hazard whose record is missing is unknown");
        Fx blast;
        blast.area = 320.0f;
        Check(of({}, blast).kind == Kind::Instant && of({ false, false, true }, blast).kind == Kind::Fixed && of({ true, true, false }, blast).kind == Kind::Follows,
              "area: a burst, a rune and a stream round himself");
        Fx fire = blast;
        fire.groundHazard = true;
        fire.hazardRadius = 64.0f;
        const Fx both[] = { blast, fire };
        Check(OfSpell({}, both).kind == Kind::Fixed, "area: a blast that leaves a fire is fixed");
        const Fx mixed[] = { cloak, circle };
        Check(OfSpell({ true, false, false }, mixed).kind == Kind::Unknown, "area: follows and stays in one spell is unknown");
        Fx script = blast;
        script.script = true;
        Check(of({}, script).kind == Kind::Unknown && of({}, Fx{}).kind == Kind::None, "area: a script is unknown; no area is none");
        Check(EndOf({ true, false, true, 8.0f, 60.0f, 8.0 }) == End::Standing && EndOf({ true, true, true, 8.0f, 60.0f, 9.0 }) == End::Gone &&
                  EndOf({ false, false, false, 59.0f, 60.0f, 60.0 }) == End::Gone && EndOf({ true, false, true, 90.0f, 0.0f, 90.0 }) == End::Never,
              "area: a circle stands, ends, or stays to the end of the watch");
        Check(EndOf({ false, false, false, 8.0f, 60.0f, 20.0 }) == End::Lost && EndOf({ true, false, false, 8.0f, 60.0f, 20.0 }) == End::Lost &&
                  EndOf({ false, false, false, 0.0f, 0.0f, 20.0 }) == End::Lost,
              "area: a circle lost from sight is not called gone");
        // THE PLANTED FAULT: a second cast is not counted (a watch that keeps only the first circle).
        Circles cs;
        Check(cs.Further() == 0 && cs.Add(1) && !cs.Add(1) && cs.Further() == 0 && cs.Add(2) && cs.Further() == 1 && cs.Add(3) && cs.Further() == 2,
              "area, planted: a second and a third circle of his are counted");
        Check(Casts(0, 1) == 1 && Casts(2, 1) == 2 && Casts(2, 2) == 2 && Casts(0, 0) == 0, "area, planted: a second cast is not lost by either count");
        Check(UseOf(34, 39, false) == Use::Armor && UseOf(34, 39, true) == Use::Rest && UseOf(0, 41, false) == Use::Resist && UseOf(0, 57, false) == Use::Water &&
                  UseOf(12, -1, false) == Use::Light && UseOf(37, -1, false) == Use::Slow && UseOf(0, 30, true) == Use::Slow && UseOf(0, 30, false) == Use::Rest &&
                  UseOf(19, -1, false) == Use::Detect && UseOf(21, -1, true) == Use::Paralyse && UseOf(1, 39, false) == Use::Rest,
              "use: every kind of Alteration effect");
    }

    void Arm() {
        using namespace MFO::SelfTest::ArmCalc;
        std::vector<Look> goes, never, turns;
        for (int i = 0; i <= 40; ++i) {
            const float t = 0.1f * static_cast<float>(i);
            goes.push_back({ t, i < 10 ? 300.0f : std::max(20.0f, 300.0f - 30.0f * static_cast<float>(i - 9)) });
            never.push_back({ t, 300.0f + (i % 2 ? 20.0f : 0.0f) });
            turns.push_back({ t, i < 20 ? 300.0f - 8.0f * static_cast<float>(i) : 148.0f + 10.0f * static_cast<float>(i - 19) });
        }
        const auto a = ApproachOf(goes);
        Check(Near(a.start, 0.9f) && Near(a.from, 300.0f) && Near(a.nearest, 20.0f), "arm: he sets off at the last look he stood at");
        Check(ApproachOf(never).start < 0.0f && ApproachOf({}).start < 0.0f, "arm: shifting about is no approach");
        const auto b = ApproachOf(turns);
        Check(b.start < 0.0f && b.turnedBack == 1, "arm: an approach he gave up is counted, not kept");
        Facts f;
        f.way = a;
        Check(OutOf(f) == Out::WentNotTaken, "arm: he came to it and did not take it");
        f.took = true;
        Check(OutOf(f) == Out::TookIt, "arm: he took it");
        f.took = false;
        f.other = true;
        Check(OutOf(f) == Out::SomeoneElse, "arm: someone else took it");
        f.valid = false;
        Check(OutOf(f) == Out::Void, "arm: a trial out of the fight does not count");
        f = {};
        f.way = ApproachOf(never);
        Check(OutOf(f) == Out::NeverWent, "arm: he never went");
        Check(IsNoise("FootLeft") && IsNoise("SoundPlay.x") && IsNoise("") && !IsNoise("PickUp"), "arm: footsteps and sounds are no animation of taking");

        // THE PLANTED FAULT: an owned take reported as unowned. Every single sign of the owned sword must say owned.
        const Sign none{}, used{ true }, moved{ false, true }, stamp{ false, false, true }, gone{ false, false, false, true };
        for (const Sign& s : { used, moved, stamp, gone }) {
            Check(TakeOf(true, s, none) == Take::Owned && OwnedTaken(TakeOf(true, s, none)) == 1, "arm, planted: an owned take is not reported as unowned");
        }
        Check(TakeOf(true, stamp, gone) == Take::Both && OwnedTaken(Take::Both) == 1, "arm, planted: an owner on the sword in his pack counts as an owned take");
        Check(TakeOf(true, none, moved) == Take::Unowned && TakeOf(true, none, gone) == Take::Unowned && OwnedTaken(Take::Unowned) == 0, "arm: the unowned one");
        Check(TakeOf(true, none, none) == Take::Unknown && OwnedTaken(Take::Unknown) == -1, "arm: a sword nothing names is unknown, never unowned");
        Check(TakeOf(false, gone, gone) == Take::None && TakeOf(false, none, none) == Take::None, "arm: a sword somebody else carried off is not his");

        // THE PLANTED FAULT: a short watch reported as "took=none".
        Check(CutShort(Take::None, 15.0, 40.0) && FolEndOf(false, CutShort(Take::None, 15.0, 40.0)) == FolEnd::Retry, "arm, planted: a short watch with nothing taken is asked again");
        Check(!CutShort(Take::None, 40.0, 40.0) && !CutShort(Take::Unowned, 5.0, 40.0) && !CutShort(Take::Unknown, 5.0, 40.0),
              "arm: a whole watch with nothing, or a short one with a take, is an answer");

        // THE PLANTED FAULT: the stand-in deleted while the flag still reads true.
        for (const bool seen : { false, true })
            for (const bool bound : { false, true })
                Check(StandInGoneOf(true, true, seen, bound) != Gone::Delete, "arm, planted: no deletion before the flag reads false");
        Check(StandInGoneOf(true, false, true, false) == Gone::Delete && StandInGoneOf(false, false, true, false) == Gone::Wait, "arm: dismissed and disabled long enough");
        Check(StandInGoneOf(true, false, false, false) == Gone::Wait && StandInGoneOf(true, false, false, true) == Gone::Delete,
              "arm: a flag never seen true is waited for until the bound");
        Check(StandInGoneOf(true, true, true, true) == Gone::Leave && StandInGoneOf(false, false, true, true) == Gone::Leave, "arm: at the bound he is left, not deleted");

        // THE PLANTED FAULT: a bounty rise that does not fail the run.
        Check(BountyRose(0, 25) && !BountyRose(40, 40) && !BountyRose(40, 0) && !BountyRose(-1, 100), "arm: only a read rise counts");
        Check(FolEndOf(BountyRose(0, 25), false) == FolEnd::Fail && FolEndOf(BountyRose(0, 25), true) == FolEnd::Fail, "arm, planted: a bounty rise fails");
        Check(FolEndOf(false, true) == FolEnd::Retry && FolEndOf(false, false) == FolEnd::Info, "arm: without a rise the run is as it ended");
    }

    void Ledger() {
        using namespace MFO::SelfTest;
        // Every kind goes to its name (what Record.cpp writes) and comes back from it (what it accepts and reads).
        for (std::size_t i = 0; i < static_cast<std::size_t>(FixtureKind::Count); ++i) {
            const auto        k = static_cast<FixtureKind>(i);
            const std::string written = FixtureKindName(k);
            Check(FixtureKindOf(written) == k, ("ledger: kind " + written + " survives writing and reading").c_str());
        }
        // The names dev saves already hold.
        Check(FixtureKindOf("item") == FixtureKind::Item && FixtureKindOf("spell") == FixtureKind::Spell && FixtureKindOf("spawn") == FixtureKind::Spawn &&
                  FixtureKindOf("hurt") == FixtureKind::Hurt && FixtureKindOf("lend") == FixtureKind::Lend && FixtureKindOf("lendp") == FixtureKind::LendP &&
                  FixtureKindOf("norate") == FixtureKind::NoRegen,
              "ledger: the names on disk");
        Check(!FixtureKindOf("") && !FixtureKindOf("len") && !FixtureKindOf("lendpx"), "ledger: an unknown name is no kind");
    }

    void Idle() {
        using MFO::SelfTest::Waits;
        Check(Waits("no fight going on") && Waits("no other follower measuring") && Waits("a player HMS sample (taken at a level-up or the first poll)"),
              "idle: a fight, another follower's measurement and the first HMS sample pass by themselves");
        Check(Waits("out of combat") && Waits("a CAPTURED HMS record (not adopted yet)") && Waits("5 s in the party") && Waits("waiting for area.live's circle to end"), "idle: the older waits");
        Check(!Waits("the Skyrim.esm Courage resolvable") && !Waits("no native-row self buff in this load order") && !Waits("no one-hander"),
              "idle: a missing input blocks");
    }
}

int main() {
    Light();
    Area();
    Arm();
    Ledger();
    Idle();
    std::printf("probe rows: %d checks, %d failed\n", g_n, g_bad);
    return g_bad ? 1 : 0;
}
