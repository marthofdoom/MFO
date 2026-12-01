// S2a acceptance 2 (sim-plan-1130): known-answer rows for the PURE contact-cause reader (ContactCause.h) on the hand-made fixtures. Each row says what it
// proves. tools/iaus_sim/rejudge/cause_test.sh builds it plain (every row must pass) and with CAUSE_MUTANT=1..6 (each mutant must fail a row).
#include "iaus_sim/Env.h"
#include "iaus_sim/ContactCause.h"
#include <cstdio>
using namespace Sim;
namespace C = MFO::Iaus::Contact;

static int g_fail = 0, g_rows = 0;
static void Row(bool ok, const char* what) { ++g_rows; if (!ok) ++g_fail; std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what); }

struct Place {
    std::shared_ptr<SimEnv> E; int H = 0; std::vector<EQ::Door> doors;
    EQ::View V() const { return E->View(doors, 7); }
    EQ::Vec3 At(int col, int row) const { return { col * 128.0f + 64.0f, (H - 1 - row) * 128.0f + 64.0f, 0.0f }; }
};
static Place Load(const char* n, int rows) {
    Place p; std::string err; p.E = LoadEnv(std::string(SIM_ENV_DIR) + "/" + n + ".mfoenv", &err);
    if (!p.E) { std::printf("cannot load %s: %s\n", n, err.c_str()); std::exit(2); }
    p.H = rows; p.doors = p.E->doors0; return p;
}
static C::EscapeOut Esc(const Place& P, EQ::Vec3 me, std::vector<C::FoeAt> foes, const C::ContactTuning& T, EQ::Walker who = {}, bool leash = false, EQ::Vec3 pl = {}, float lr = 0.0f) {
    const EQ::View v = P.V(); C::EscapeIn in; in.v = &v; in.me = me; in.tri = EQ::TriAt(v, me); in.who = who; in.foes = foes; in.leash = leash; in.player = pl; in.leashR = lr;
    if (in.tri < 0) { std::printf("  (no triangle under %.0f,%.0f)\n", me.x, me.y); }
    return C::FindEscape(in, T);
}
// Plays an episode: the start facts, then `ticks` ticks of dt with the tick facts given by f(t). Returns the label of every tick.
template <class F> static std::vector<C::Why> Play(const C::StartFacts& sf, const C::EscapeOut& e, float hisRun, int ticks, F&& f, const C::ContactTuning& T) {
    std::vector<C::Why> out; C::Episode ep; ep.live = true; ep.why = C::Classify(sf, e); ep.start = 0.0; ep.grace = C::GraceOf(hisRun, T); out.push_back(ep.why);
    for (int i = 1; i < ticks; ++i) { const double now = i / 30.0; C::TickFacts tf = f(now); out.push_back(C::Advance(ep, now, tf, &e, T)); }
    return out;
}
static double Share(const std::vector<C::Why>& w, C::Why k) { int n = 0; for (auto x : w) n += x == k; return double(n) / double(w.size()); }

int main() {
    C::ContactTuning T;   // the shipped placeholders
    // ── CONFINED ──
    {   Place P = Load("dead-end", 9);
        const auto e = Esc(P, P.At(9, 1), { { P.At(9, 3), true } }, T);
        Row(!e.any && e.geom == C::Why::DeadEnd, "dead-end: deep in the pocket room, the foe on him between him and its mouth -> confined:dead_end");
        C::StartFacts sf; Row(C::Classify(sf, e) == C::Why::DeadEnd, "dead-end: the episode starts confined:dead_end when he did not walk in");
        sf.closed = true; Row(C::Classify(sf, e) == C::Why::Closed, "dead-end: a subject who walked in on the foe is chosen:closed even in the pocket (closed is read first)");
        const auto h = Esc(P, P.At(13, 6), { { P.At(11, 6), true } }, T);
        Row(h.any && h.inLeash, "dead-end: in the hall with the foe to the west, the hall runs on east -> an escape exists (not confined)");
        const auto w = Esc(P, P.At(13, 6), { { P.At(11, 6), true }, { P.At(15, 6), true } }, T);
        Row(!w.any, "dead-end: in the hall with a foe on each side (3 squares wide) -> no escape point 500 u clear of both");
    }
    {   Place P = Load("corridor-l", 16);
        const auto e = Esc(P, P.At(14, 4), { { P.At(12, 4), true }, { P.At(16, 4), true } }, T);
        Row(!e.any && e.geom == C::Why::Corridor, "corridor-l: in the long corridor with a foe on each side -> confined:corridor (ways out both sides)");
        const auto o = Esc(P, P.At(14, 4), { { P.At(12, 4), true } }, T);
        Row(o.any, "corridor-l: the same corridor with one foe on the west side -> the corridor east is an escape");
    }
    {   Place P = Load("island", 6);
        const auto e = Esc(P, P.At(13, 2), { { P.At(15, 2), true } }, T);
        Row(!e.any, "island: on the small island with the foe between him and its far end -> confined (the other floor is not joined)");
        C::ContactTuning L = T; L.holdDist = 300.0f;
        Row(Esc(P, P.At(13, 2), { { P.At(15, 2), true } }, L).any, "island: the same scene with holdDist 300 (--set cause.holdDist) -> an escape exists: the knob is read");
    }
    {   Place P = Load("doorway", 9);
        C::ContactTuning D = T; D.holdDist = 1100.0f; D.escapeRadius = 2500.0f;
        EQ::Walker shut; shut.opensDoors = false;
        Row(!Esc(P, P.At(9, 4), { { P.At(5, 4), true } }, D, shut).any, "doorway: the door shut and he cannot open it, the far room is the only point 1100 u clear -> confined");
        for (auto& d : P.doors) d.state = EQ::DoorState::Open;
        Row(Esc(P, P.At(9, 4), { { P.At(5, 4), true } }, D, shut).any, "doorway: the same with the door OPEN -> an escape through it (the door state is read)");
    }
    {   Place P = Load("open-room", 18);
        const auto e = Esc(P, P.At(12, 8), { { P.At(14, 8), true } }, T);
        Row(e.any, "open-room: one foe beside him in the open -> an escape exists");
        Row(Esc(P, P.At(12, 8), { { P.At(14, 8), true } }, T, {}, true, P.At(12, 8), 99999.0f).inLeash, "open-room: a leash that covers the room -> inside the leash");
        const auto l = Esc(P, P.At(12, 8), { { P.At(14, 8), true } }, T, {}, true, P.At(13, 8), 150.0f);
        Row(l.any && !l.inLeash && C::Classify({}, l) == C::Why::Leash, "open-room: every escape lies outside a 150 u leash around the player beside the foe -> confined:leash");
        std::vector<C::FoeAt> ring; for (int k = 0; k < 8; ++k) { const float a = k * 0.785398f; ring.push_back({ { P.At(12, 8).x + 220.0f * std::cos(a), P.At(12, 8).y + 220.0f * std::sin(a), 0.0f }, true }); }
        const auto s = Esc(P, P.At(12, 8), ring, T);
        Row(!s.any && s.geom == C::Why::Surrounded, "open-room: eight foes in a ring of 220 u around him -> confined:surrounded");
        // RUSHED and CHOSEN on the open ground
        C::StartFacts fast; fast.outrun = C::Outruns(400.0f, 300.0f, false, 150.0f);
        Row(fast.outrun && C::Classify(fast, e) == C::Why::Outrun, "open-room: a foe at 400 u/s on a class that may not disengage (backpedal 150) -> rushed:outrun");
        Row(!C::Outruns(250.0f, 300.0f, true, 150.0f), "speed test: a 250 u/s foe does not outrun a disengaging 300 u/s subject");
        C::StartFacts slow; slow.outrun = C::Outruns(100.0f, 300.0f, false, 150.0f);
        const auto w = Play(slow, e, 300.0f, 150, [](double) { return C::TickFacts{}; }, T);   // 5 s in contact with a slow foe he could leave
        const double g = 1.5 + 260.0 / 300.0;   // the placeholders' grace, written out (react + contactR / his run)
        Row(w.front() == C::Why::Reacting && Share(w, C::Why::Stayed) > 0.4, "open-room: a slow foe walks up; he is rushed:reacting for the grace, then chosen:stayed");
        Row(std::abs(Share(w, C::Why::Reacting) * 5.0 - g) < 0.1, "the reacting window is the grace (react + contactR / his run)");
        C::StartFacts ordered; ordered.closed = true; ordered.outrun = true;
        Row(C::Classify(ordered, e) == C::Why::Closed, "a ranged subject ordered into melee (he closed) is chosen:closed even with a faster foe there");
        C::StartFacts rule; rule.ruling = true; Row(C::Classify(rule, e) == C::Why::Ruling, "his go-in rule holds -> chosen:ruling");
        C::StartFacts amb; amb.ambush = true; Row(C::Classify(amb, e) == C::Why::Ambush, "a foe first targeted him within react -> rushed:ambush");
        const auto a = Play(amb, e, 300.0f, 150, [](double) { return C::TickFacts{}; }, T);
        Row(std::abs(Share(a, C::Why::Ambush) * 5.0 - (1.5 + g)) < 0.1, "an ambush lasts react, then the grace, then he stays by choice");
        // HELD: not free at the start; once free, a new hold does not re-arm it
        C::StartFacts held; held.held = true;
        const auto hw = Play(held, e, 300.0f, 150, [](double t) { C::TickFacts f; f.held = t < 0.5 || (t > 0.6 && t < 4.0); return f; }, T);
        Row(hw.front() == C::Why::Held && hw.back() == C::Why::Stayed, "held at the start, free at 0.5 s, busy again from 0.6 s: the hold ended at 0.5 s and the grace runs out (it never re-arms)");
        // a stayed episode turns rushed:outrun when a faster foe arrives
        const auto so = Play(slow, e, 300.0f, 150, [](double t) { C::TickFacts f; f.outrun = t > 4.0; return f; }, T);
        Row(so.back() == C::Why::Outrun, "stayed -> rushed:outrun when a faster foe reaches him");
    }
    // ── POWER AVAILABILITY (S2a.2) ──
    using B = C::Blow;
    Row(C::BlowClass(true, false, false, true, 0) == B::PowerAvail, "power: a power attack begun with stamina, the engine draw open -> available, taken");
    Row(C::BlowClass(false, false, false, true, 0) == B::PlainAvail, "power: a plain blow with a power attack available -> available, not taken");
    Row(C::BlowClass(false, false, true, true, 2) == B::Stamina, "power: a plain blow under the power cost -> not available: stamina (whatever the roads)");
    Row(C::BlowClass(false, false, false, false, 1) == B::Cooldown, "power: engine draw shut, the IAUS row offered but cooling -> not available: cooldown");
    Row(C::BlowClass(false, false, false, false, 0) == B::Ineligible, "power: engine draw shut, no row offered -> not available: ineligible");
    Row(C::BlowClass(false, false, false, false, 2) == B::PlainAvail, "power: engine draw shut but the IAUS row ready -> available");
    Row(C::BlowClass(false, true, false, true, 2) == B::Held, "power: body not free -> not available: held");
    std::printf("%d rows, %d failed (CAUSE_MUTANT=%d)\n", g_rows, g_fail, CAUSE_MUTANT);
    return g_fail ? 1 : 0;
}
