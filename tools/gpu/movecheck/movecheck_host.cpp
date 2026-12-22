// tools/gpu/movecheck/movecheck_host.cpp -- GPU slice G5c: the movement pass on the GPU against the same text on the host, window by window (see MoveCheck.h).
//   movecheck <out.txt> --golden <golden_move.txt> [--windows <file of SIM_SHADOW_RECORD>] [--lanes 1024,4096,16384,65536] [--expect-diff] [--measure]
// The windows: the 42 golden cases (their assignments are checked against the file too, so the test profile below cannot drift) and what a shadow run of the sim
// recorded. Each runs on the host and on the device with K:: math; the whole picture's digest after Freeze, phase 1 and the end must be the same: 0 differences.
// --expect-diff: the contraction self-test (the device half was built with -ffp-contract=fast): there MUST be differences.
// LAUNCHES: a window's phase 1 is cut into units and a launch runs lanes of one stage. Lanes that share a wave and take different ways run one AFTER the other
// (32 lanes of one Generate unit: 35 ms, where the slowest alone takes 3.4), so a launch is at most width x the slowest lane: lanes stand one a wave until kWaves
// waves are full, and only then more a wave, as the last launches of that stage say will take kAimMs.
// Over kLimitMs is a failure, but for one lane doing one unit (it cannot be cut further: kSoloMs, printed on its own). The desktop shares the card: a batch with a
// launch over the limit is run twice more by the same schedule and each launch is judged by its middle time; more than kMaxRepeated such launches fail.
// --measure: Measure.h. --lanes: ns per window, host (one thread, this text) and device (the launches' own time), for each lane count that fits the card.
#include "gpu/movecheck/Measure.h"
#include "gpu/dllequiv/ViewOf.h"
#include "iaus/Iaus_internal.h"
#include "iaus/MoveDump.h"

#include <chrono>
#include <cstdlib>
#include <fstream>

namespace {
    using namespace MoveCheck; namespace MD = MFO::Iaus::MoveDump;
    constexpr float kLimitMs = 20.0f, kSoloMs = 60.0f, kAimMs = 6.0f; constexpr int kMaxRepeated = 3, kWaves = 1024;
    std::FILE* g_out = nullptr;
    template <class... A> void Say(const char* f, A... a) { std::printf(f, a...); std::fprintf(g_out, f, a...); std::fflush(stdout); std::fflush(g_out); }
    [[noreturn]] void Die(const char* what) { Say("verdict BROKE: %s (%s)\n", what, DevError()); std::exit(2); }

    // The golden file's class 1 (tools/iaus_harness/move_rows.cpp Profiles).
    const Profile& Golden(std::uint8_t id) {
        static const Profile none; static const Profile one = [] { Profile p;
            p.weights = { { Family::CastOffense, Cons::SpotPath, 1.4f }, { Family::CastOffense, Cons::SpotRange, 0.6f }, { Family::Attack, Cons::SpotPath, 0.7f }, { Family::Attack, Cons::SpotExposure, 2.3f }, { Family::CastHeal, Cons::SpotExposure, 1.7f } };
            p.spot[static_cast<std::size_t>(SpotKind::Firing)] = 1.2f; p.spot[static_cast<std::size_t>(SpotKind::HighGround)] = 1.35f; p.spot[static_cast<std::size_t>(SpotKind::Stay)] = 0.9f;
            p.hold = { 1.4f, 0.6f, 0.0f, 1.7f, 0.8f, 1.2f, 2.0f, 1.0f, 0.5f, 1.3f }; return p; }();
        return id == 1 ? one : none;
    }
    // The golden cases as windows. Their expected assignments stay beside them.
    std::vector<std::vector<MD::Expect>> AddGolden(Tape& tape, const char* path) {
        std::ifstream f(path, std::ios::binary); std::string err; MD::Mesh before; std::vector<std::vector<MD::Expect>> want; Room room;
        std::vector<Kernel::ScoreProfile> rows; for (int i = 0; i < 256; ++i) rows.push_back(detail::ProfileView(Golden(static_cast<std::uint8_t>(i))));
        while (auto c = MD::Read(f, err, &before)) {
            before = c->mesh; Tuning t = ShippedTuning(); for (const auto& [n, x] : c->tuning) if (!SetTuningScalar(t, n, x)) Die("a golden case's tuning name");
            const Env::View hv = c->mesh.Get(); const auto facts = MV::FactsOf(hv); std::vector<std::uint8_t> wall; MV::WallVerts(hv, wall);
            Env::ViewK v = Env::KernelViewOf(hv); MV::KernelFactsOf(v, *facts, wall); const Kernel::MoveTuningView kt = DllEquiv::MoveOf(t); const MV::MoveCaps caps = MV::CapsFor(ShapeOf(c->pic, v), c->pic.trust.rules, kt);
            if (!room.Fit(caps) || !Load(room.j.pic, c->pic, &v)) Die("a golden picture does not load");
            std::vector<MV::LightAt> light(c->pic.light.begin(), c->pic.light.end()); tape.Finish(tape.Begin(v, kt, caps, room.j.pic), rows.data(), c->answers, light); want.push_back(c->expect);
        }
        if (!err.empty() || want.size() != 42) Die("the golden file was not read whole"); return want;
    }
    double Ms(std::chrono::steady_clock::time_point a) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count(); }

    int MaxWidth() { const char* e = std::getenv("MOVECHECK_WIDTH"); return e ? std::atoi(e) : 1; }
    struct Launch { int what = 0, stage = 0, width = 1, units = 1; std::vector<int> lanes; float ms[3] = {}; };
    struct Batch { std::vector<Launch> plan; std::vector<LaneOut> out; double ms = 0.0; int overFirst = 0, over = 0, solo = 0; bool noMemory = false; float longest = 0.0f, longestSolo = 0.0f; };
    // Lanes of the listed windows, opened, stepped and closed. The schedule is made as it goes; a batch that met the limit is run again by it.
    Batch Run(const std::vector<int>& of, const std::vector<std::size_t>& bytes, bool a_information = false) {   // a_information: no memory for it is an answer, not a failure
        Batch b; const int n = static_cast<int>(of.size()); std::vector<std::size_t> at(of.size()), size(of.size()); std::size_t sum = 0; for (std::size_t i = 0; i < of.size(); ++i) { at[i] = sum; size[i] = bytes[static_cast<std::size_t>(of[i])]; sum += size[i]; }
        if (DevLanes(of.data(), at.data(), size.data(), n)) { if (a_information && DevNoMemory()) { b.noMemory = true; return b; } Die("the lanes' memory"); }
        if (DevWarm()) Die("the card does not warm up");
        b.out.resize(of.size()); struct Pace { int width = 1, waves = 256, units = 1; } pace[16];
        const auto go = [&](int what, int stage, const std::vector<int>& all) {
            Pace& p = pace[what == kUnits ? stage : 13 + what / 2]; const MV::WorkStage st = static_cast<MV::WorkStage>(stage); const bool one = what != kUnits || st == MV::WorkStage::Flood || st == MV::WorkStage::Generate || st == MV::WorkStage::Paths;   // a unit of these is a route or a walk's every point: one a launch, and half the waves (1,018 real floods after a launch of empty ones: 23 ms)
            const int waves = one ? kWaves / 2 : kWaves;
            for (std::size_t i = 0; i < all.size();) {
                Launch l; l.what = what; l.stage = stage; l.units = p.units; const std::size_t k = std::min(all.size() - i, static_cast<std::size_t>(p.width) * static_cast<std::size_t>(p.waves)); l.width = std::min(p.width, static_cast<int>((k + static_cast<std::size_t>(p.waves) - 1) / static_cast<std::size_t>(p.waves)));
                l.lanes.assign(all.begin() + static_cast<std::ptrdiff_t>(i), all.begin() + static_cast<std::ptrdiff_t>(i + k)); i += k;
                if (DevRun(what, l.lanes.data(), static_cast<int>(k), l.width, l.units, &l.ms[0])) Die("a launch"); const float ms = l.ms[0]; const bool full = l.width == p.width && k == static_cast<std::size_t>(p.width) * static_cast<std::size_t>(p.waves); b.plan.push_back(std::move(l));
                if (ms > kAimMs) { if (p.units > 1) p.units /= 2; else if (p.width > 1) p.width /= 2; else p.waves = std::max(1, static_cast<int>(static_cast<float>(k) * kAimMs / ms)); }
                else if (ms < 0.5f * kAimMs) { if (static_cast<std::size_t>(p.width) * static_cast<std::size_t>(p.waves) < all.size()) { if (full) { if (p.waves < waves) p.waves = std::min(waves, p.waves * 2); else if (p.width < MaxWidth()) p.width *= 2; } } else if (!one && p.units < 16) p.units *= 2; }
            } };
        std::vector<int> all(of.size()); for (int i = 0; i < n; ++i) all[static_cast<std::size_t>(i)] = i;
        go(kOpen, 0, all); if (DevOut(b.out.data(), n)) Die("reading the lanes");
        for (;;) {
            std::vector<int> by[16]; bool any = false; for (int i = 0; i < n; ++i) { const LaneOut& o = b.out[static_cast<std::size_t>(i)]; if (!o.refused && !o.done) { by[o.stage & 15].push_back(i); any = true; } }
            if (!any) break; for (int s = 0; s < 13; ++s) if (!by[s].empty()) go(kUnits, s, by[s]); if (DevOut(b.out.data(), n)) Die("reading the lanes");
        }
        go(kClose, 0, all); if (DevOut(b.out.data(), n)) Die("reading the lanes");
        for (const Launch& l : b.plan) if (l.ms[0] > kLimitMs) ++b.overFirst;
        if (b.overFirst) { std::vector<LaneOut> again(of.size()); for (int r = 1; r < 3; ++r) { for (Launch& l : b.plan) if (DevRun(l.what, l.lanes.data(), static_cast<int>(l.lanes.size()), l.width, l.units, &l.ms[r])) Die("a launch again");
                if (DevOut(again.data(), n)) Die("reading the lanes"); for (std::size_t i = 0; i < again.size(); ++i) if (std::memcmp(&again[i], &b.out[i], sizeof(LaneOut)) != 0) Die("a repeated batch gave another answer"); } }
        if (std::getenv("MOVECHECK_LAUNCHES")) for (const Launch& l : b.plan) std::printf("launch what %d stage %d lanes %zu width %d units %d ms %.2f %.2f %.2f\n", l.what, l.stage, l.lanes.size(), l.width, l.units, static_cast<double>(l.ms[0]), static_cast<double>(l.ms[1]), static_cast<double>(l.ms[2]));
        for (Launch& l : b.plan) { if (b.overFirst) std::sort(l.ms, l.ms + 3); const float ms = b.overFirst ? l.ms[1] : l.ms[0]; b.ms += static_cast<double>(ms); const bool lone = l.lanes.size() == 1 && l.units == 1;
            if (ms > kLimitMs) { if (lone && ms <= kSoloMs) ++b.solo; else ++b.over; } if (lone && ms > kLimitMs) b.longestSolo = std::max(b.longestSolo, ms); else b.longest = std::max(b.longest, ms); }
        return b;
    }
}

namespace {
    // Where a window first differs, word for word: it runs alone on both sides up to that point, the lane's whole block comes back and is read here.
    std::string Explain(const Window& w, int a_window, int a_to, std::size_t a_bytes) {
        std::vector<unsigned char> hm(a_bytes + 16), dm(a_bytes + 16); const auto al = [](std::vector<unsigned char>& v) { return v.data() + (16 - reinterpret_cast<std::uintptr_t>(v.data()) % 16) % 16; };
        unsigned char *h = al(hm), *d = al(dm); LaneOut ho, dout; const std::size_t zero = 0; const int lane = 0; float ms = 0.0f; std::ptrdiff_t at = 0;
        if (DevLanes(&a_window, &zero, &a_bytes, 1)) Die("a lane alone");
        const auto step = [&](int what) { if (what == kOpen) Open(w, h, a_bytes, ho); else if (what == kUnits) Units(w, h, 1, ho); else Close(w, h, ho); if (DevRun(what, &lane, 1, 1, 1, &ms) || DevOut(&dout, 1)) Die("a lane alone"); };
        const auto differ = [&]() -> std::string {
            if (DevBlock(d, a_bytes, &at)) Die("a lane alone"); pass::JobK& dj = *reinterpret_cast<pass::JobK*>(d); pass::JobK& hj = *reinterpret_cast<pass::JobK*>(h);
            EachList(dj, [&](const char*, auto& l, bool) { if (l.items) l.items = reinterpret_cast<decltype(l.items)>(d + (reinterpret_cast<std::ptrdiff_t>(l.items) - at)); });
            Words a, b; Write(a, hj.pic); Write(b, dj.pic); return a.Off(b); };
        step(kOpen); std::string off = differ(); int unit = 0;
        while (off.empty() && a_to > 0 && !ho.done && !ho.refused && !dout.refused) { ++unit; step(kUnits); off = differ(); }
        if (off.empty() && a_to > 1) { step(kClose); off = differ(); unit = -1; }
        return off.empty() ? "nowhere when it runs alone" : (unit < 0 ? std::string("at the end: ") : unit ? "after unit " + std::to_string(unit) + ": " : std::string("after Freeze: ")) + off + " (host against device)";
    }
}

int main(int argc, char** argv) {
    const char *golden = nullptr, *file = nullptr; std::vector<int> lanes; bool expectDiff = false, measure = false; if (argc < 2 || !(g_out = std::fopen(argv[1], "w"))) { std::fprintf(stderr, "usage: movecheck <out.txt> --golden <file> [--windows <file>] [--lanes a,b] [--expect-diff]\n"); return 2; }
    for (int i = 2; i < argc; ++i) { const std::string a = argv[i]; if (a == "--expect-diff") expectDiff = true; else if (a == "--measure") measure = true; else if (i + 1 >= argc) Die("arguments"); else if (a == "--golden") golden = argv[++i]; else if (a == "--windows") file = argv[++i];
        else if (a == "--lanes") { for (const char* s = argv[++i]; *s;) { char* e = nullptr; lanes.push_back(static_cast<int>(std::strtol(s, &e, 10))); s = *e ? e + 1 : e; } } else Die("arguments"); }
    if (!golden) Die("no --golden");
    char name[96] = {}; std::size_t freeB = 0, totalB = 0; if (DevInfo(name, sizeof name, &freeB, &totalB)) Die("no device"); Say("device %s free %.2f of %.2f GB\n", name, static_cast<double>(freeB) / 1.0e9, static_cast<double>(totalB) / 1.0e9);

    // the windows: one arena, the host's addresses; the device's copy of it is rebased to where it lies there
    Tape tape; if (file && !tape.Read(file)) Die("the recorded windows were not read (another build's rows?)"); const int recorded = static_cast<int>(tape.windows.size());
    const auto want = AddGolden(tape, golden); const int nw = static_cast<int>(tape.windows.size()); std::ptrdiff_t dev = 0;
    if (DevArena(tape.arena.size(), &dev)) Die("the arena"); tape.Rebase(dev); if (DevTape(tape.arena.data(), tape.arena.size(), tape.windows.data(), nw)) Die("the tape"); tape.Rebase(reinterpret_cast<std::ptrdiff_t>(tape.arena.data()));
    std::vector<std::size_t> bytes; std::size_t most = 0, all = 0; int tris = 0; for (const Window& w : tape.windows) { bytes.push_back(LaneBytes(w)); most = std::max(most, bytes.back()); all += bytes.back(); tris = std::max(tris, w.caps.tris); }
    Say("windows %d (recorded %d, golden %zu), arena %.1f MB, a lane %.2f MB on the average and %.2f at most, triangles up to %d\n", nw, recorded, want.size(), static_cast<double>(tape.arena.size()) / 1.0e6, static_cast<double>(all) / nw / 1.0e6, static_cast<double>(most) / 1.0e6, tris);

    // the host
    std::vector<LaneOut> host(static_cast<std::size_t>(nw)); std::vector<unsigned char> mem(most + 16); unsigned char* m = mem.data() + (16 - reinterpret_cast<std::uintptr_t>(mem.data()) % 16) % 16; int badGolden = 0, refused = 0; long units = 0, asks = 0, spots = 0; std::vector<double> cost(static_cast<std::size_t>(nw), 1.0e9);
    for (int r = 0; r < 3; ++r) for (int i = 0; i < nw; ++i) {
        const Window& w = tape.windows[static_cast<std::size_t>(i)]; LaneOut& o = host[static_cast<std::size_t>(i)]; const std::size_t k = bytes[static_cast<std::size_t>(i)];
        const auto t0 = std::chrono::steady_clock::now(); Open(w, m, k, o); while (!o.done && !o.refused) Units(w, m, 1 << 20, o); Close(w, m, o); cost[static_cast<std::size_t>(i)] = std::min(cost[static_cast<std::size_t>(i)], Ms(t0));
        if (r) continue; refused += o.refused != 0; units += o.units; asks += o.asks; spots += o.spots;
        if (i >= recorded) { const auto& as = reinterpret_cast<const pass::JobK*>(m)->as; const auto& e = want[static_cast<std::size_t>(i - recorded)]; bool ok = static_cast<std::size_t>(as.count) == e.size();
            for (std::size_t j = 0; ok && j < e.size(); ++j) ok = as[j].who == e[j].who && as[j].key == e[j].key && static_cast<int>(as[j].action) == e[j].family && as[j].form == e[j].form && as[j].target == e[j].target && std::fabs(as[j].score - e[j].score) <= 1.0e-4f; badGolden += !ok; }
    }
    double hostMs = 0.0; for (const double c : cost) hostMs += c; Say("host refused %d, units %ld, asks %ld, spots %ld, golden assignments off %d\n", refused, units, asks, spots, badGolden);

    // the replay, in batches the card holds
    int firstOff = -1, firstTo = 0, differ = 0, overFirst = 0, over = 0, solo = 0, devRefused = 0; std::size_t launches = 0; float longest = 0.0f, longestSolo = 0.0f; const std::size_t room = (freeB - tape.arena.size()) / 10 * 9;
    for (int from = 0; from < nw;) {
        std::vector<int> of; std::size_t sum = 0; while (from < nw && of.size() < 1024 && sum + bytes[static_cast<std::size_t>(from)] <= room) { sum += bytes[static_cast<std::size_t>(from)]; of.push_back(from++); } if (of.empty()) Die("a window does not fit the card");
        const Batch b = Run(of, bytes); launches += b.plan.size(); overFirst += b.overFirst; over += b.over; solo += b.solo; longest = std::max(longest, b.longest); longestSolo = std::max(longestSolo, b.longestSolo);
        for (std::size_t i = 0; i < of.size(); ++i) { const LaneOut &d = b.out[i], &h = host[static_cast<std::size_t>(of[i])]; devRefused += d.refused != 0;
            const char* where = nullptr; std::string list; for (int s = 0; s < 3 && !where; ++s) for (int k = 0; k < kSectionCount; ++k) if (d.at[s][k] != h.at[s][k]) { where = s == 0 ? "Freeze" : s == 1 ? "phase 1" : "the end"; list += std::string(list.empty() ? "" : ", ") + kSections[k]; }
            if (!where) where = d.refused != h.refused ? "refused" : d.units != h.units || d.asks != h.asks || d.spots != h.spots || d.paths != h.paths ? "the counts" : nullptr;
            if (where && differ++ < 5) { if (firstOff < 0) { firstOff = of[i]; firstTo = std::strcmp(where, "Freeze") == 0 ? 0 : std::strcmp(where, "phase 1") == 0 ? 1 : 2; } Say("differs window %d at %s in %s (device refused %u, host %u)\n", of[i], where, list.c_str(), d.refused, h.refused); } }
    }
    if (firstOff >= 0 && !expectDiff) Say("window %d alone: %s\n", firstOff, Explain(tape.windows[static_cast<std::size_t>(firstOff)], firstOff, firstTo, bytes[static_cast<std::size_t>(firstOff)]).c_str());
    Say("replay windows %d differences %d refused %d launches %zu longest_ms %.2f over_20ms %d first_seen_over %d\n", nw, differ, devRefused, launches, static_cast<double>(longest), over, overFirst);
    Say("solo (one lane, one unit, over 20 ms) %d longest_ms %.2f limit %.0f\n", solo, static_cast<double>(longestSolo), static_cast<double>(kSoloMs));

    // ns per window
    Say("host ns_per_window %.0f (one thread, this text, the best of 3)\n", hostMs * 1.0e6 / nw);
    for (const int n : lanes) {
        std::vector<int> of; std::size_t sum = 0; double h = 0.0; for (int i = 0; i < n; ++i) { of.push_back(i % nw); sum += bytes[static_cast<std::size_t>(i % nw)]; h += cost[static_cast<std::size_t>(i % nw)]; }
        std::size_t room = 0; if (DevRoom(&room)) Die("the free memory");
        if (sum > room) { Say("lanes %d does not fit: %.1f GB needed, %.1f GB usable, about %zu lanes fit\n", n, static_cast<double>(sum) / 1.0e9, static_cast<double>(room) / 1.0e9, room / (all / static_cast<std::size_t>(nw))); continue; }
        double best = 1.0e30, wall = 1.0e30; std::size_t plan = 0; float worst = 0.0f; int rowOver = 0, rowFirst = 0; bool noMemory = false; for (int r = 0; r < 3; ++r) { const auto t0 = std::chrono::steady_clock::now(); const Batch b = Run(of, bytes, true); if ((noMemory = b.noMemory)) break; const double w = Ms(t0); if (b.ms < best) { best = b.ms; plan = b.plan.size(); } wall = std::min(wall, w); worst = std::max(worst, b.longest); rowOver += b.over; rowFirst += b.overFirst; }
        over += rowOver; overFirst += rowFirst;
        if (noMemory) { Say("lanes %d not measured, memory\n", n); continue; }
        Say("lanes %d host_ns %.0f device_ns %.0f speedup %.1f (launches %zu, longest %.2f ms, over_20ms %d, first_seen_over %d, with the driver's own time %.0f ns)\n", n, h * 1.0e6 / n, best * 1.0e6 / n, h / best, plan, static_cast<double>(worst), rowOver, rowFirst, wall * 1.0e6 / n);
    }
    // where the time goes and what lanes, coherence and items change: no threshold (Measure.h). The --lanes rows above carry the replay's digests, these do not
    if (measure) Measure::Report(tape.windows, bytes, lanes, [](const char* f, auto... a) { Say(f, a...); }, [](const char* s) { Die(s); });
    DevFree();
    const bool ok = expectDiff ? differ > 0 : differ == 0 && refused == 0 && devRefused == 0 && badGolden == 0 && over == 0 && overFirst <= kMaxRepeated;
    if (!expectDiff && (over != 0 || overFirst > kMaxRepeated)) Say("launches over the limit, the lanes rows with it: over_20ms %d (0 allowed), first_seen_over %d (%d allowed)\n", over, overFirst, kMaxRepeated);
    Say("verdict %s%s\n", ok ? "PASS" : "FAIL", expectDiff ? (ok ? " (contraction is seen)" : " (contraction was NOT seen)") : ""); return ok ? 0 : 1;
}
