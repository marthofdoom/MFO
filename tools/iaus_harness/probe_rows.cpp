// The rows of the iaus-five measuring slices (native/selftest/*Calc.h). Built and run by run.sh. Every group holds the
// planted fault the slice was asked for: the row must FAIL on it.
#include "selftest/LightCalc.h"

#include <cstdio>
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
                Count(t, Agree(v, game), SomeLineTestAgrees(skipped, sun, game), true);
            }
            Check(Judge(t) == End::Wrong, "light, planted: a run with one array skipped is judged Wrong");
        }
        Lamp hidden = shadow;
        hidden.reaches = false;
        const std::vector<Lamp> ours{ active, hidden };
        Check(Near(Level(ours, sun), 95.0f), "light: a shadow lamp with no line to him gives nothing");
        Check(SomeLineTestAgrees(ours, sun, game), "light: another line test would explain it");
        Check(!SomeLineTestAgrees(ours, sun, 200.0f), "light: no line test explains 200");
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
        for (int i = 0; i < kFewest - 1; ++i) Count(few, true, false, true);
        Check(Judge(few) == End::Few, "light: too few samples are not judged");
        Tally good, line;
        for (int i = 0; i < 100; ++i) { Count(good, i >= 5, false, true); Count(line, i >= 40, i < 40, true); }
        Check(Judge(good) == End::Holds && Judge(line) == End::LineTest, "light: 95 of 100 hold; 40 explained by the line test are said so");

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
}

int main() {
    Light();
    std::printf("probe rows: %d checks, %d failed\n", g_n, g_bad);
    return g_bad ? 1 : 0;
}
