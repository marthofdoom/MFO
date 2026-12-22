#pragma once
// tools/gpu/movecheck/Measure.h -- movecheck --measure: WHERE a window's time goes and what the card could do with it. INFORMATION, no threshold: the
// replay in movecheck_host.cpp is the gate. The picture's digests are left out here on both sides (they are the replay's, not the pass's).
//   stage      host and device ns a window by stage (Generate by spot kind), and how many independent items the stage holds
//   lanes      ns a window at 1, 8 and 32 lanes a wave, a launch's lanes all of one stage and one spot kind
//   coherent   one window in every lane: lanes of a wave never part, so its gap to `lanes` is what divergence costs
//   items      the geometry checks of many windows as one flat list, ONE CHECK A LANE, sorted by check: what a pass cut by item would get
// Every part takes its memory from what is free at that moment; a part that gets none prints `not measured, memory` and the rest goes on. A launch stays under 20 ms by cutting its units, then the checks a unit makes, then its width. The width a row really got is printed.
#include "gpu/movecheck/MoveCheck.h"
#include <chrono>

namespace MoveCheck::Measure {
    using Clock = std::chrono::steady_clock;
    inline double MsOf(Clock::time_point a) { return std::chrono::duration<double, std::milli>(Clock::now() - a).count(); }
    inline constexpr int kGroups = 10 + kSpotKindCount;   // Open, the eight stages that are not Generate, Close, then Generate's kinds
    inline int GroupOf(int what, const LaneOut& o) { const int s = o.stage; return what == kOpen ? 0 : what == kClose ? 9 : s == static_cast<int>(MV::WorkStage::Generate) ? 10 + o.kind : s == 0 ? 1 : s; }
    inline constexpr const char* kNames[] = { "Open", "Flood", "Merge", "Place", "Select", "Offer", "Queue", "Paths", "Asks", "Close" };
    inline constexpr const char* kItems[] = { "facts and paths kept", "walks", "hits", "spots", "hits", "spots x members", "offers", "routes", "pairs", "triples" };
    inline constexpr const char* kKinds[] = { "Stay", "Firing", "Cover", "HighGround", "Chokepoint", "Flank", "HealReach", "Peel", "Kite", "Regroup", "LootRoute", "RetreatExit", "ReachUnreach", "Hold" };
    static_assert(std::size(kKinds) == kSpotKindCount && static_cast<int>(SpotKind::RetreatExit) == 11);
    inline std::string NameOf(int g) { return g < 10 ? kNames[g] : std::string("Generate ") + (g == 10 ? "(no unit left)" : kKinds[g - 10]); }

    struct Pace { int width = 1, units = 1, checks = 1, topWidth = 32, topUnits = 16, topChecks = 8; };   // top: a launch over 15 ms showed that more is too much for this group
    struct Sweep { double ms[kGroups] = {}, total = 0.0, lanes[kGroups] = {}, waves[kGroups] = {}; int launches = 0, over = 0; float longest = 0.0f; };
    // Every window of `of` once, its lanes already placed. pace: kept from the last sweep, so a row is measured with its launches found.
    inline Sweep Run(const std::vector<int>& of, int a_width, Pace (&pace)[kGroups], void (*die)(const char*), int a_until = -1, std::size_t a_waves = 512) {
        Sweep s; const int n = static_cast<int>(of.size()); std::vector<LaneOut> out(of.size());
        const auto go = [&](int what, int g, const std::vector<int>& all) {
            Pace& p = pace[g]; const bool gen = g >= 10, one = g == 0 || g == 1 || g == 7 || g == 9 || gen;   // one: a unit is a walk, a route or every check of a kind
            for (std::size_t i = 0; i < all.size();) {
                const std::size_t k = std::min(all.size() - i, static_cast<std::size_t>(p.width) * (one ? a_waves : 1024)); float ms = 0.0f; const int w = std::min(p.width, static_cast<int>(k));
                if (DevRun(what, all.data() + i, static_cast<int>(k), w, p.units, &ms, p.checks, false)) die("a launch"); i += k;
                s.ms[g] += static_cast<double>(ms); s.total += static_cast<double>(ms); s.lanes[g] += static_cast<double>(k); s.waves[g] += static_cast<double>((k + static_cast<std::size_t>(w) - 1) / static_cast<std::size_t>(w)); ++s.launches; s.over += ms > 20.0f; s.longest = std::max(s.longest, ms);
                if (ms > 9.0f) { int &x = p.units > 1 ? p.units : gen && p.checks > 1 ? p.checks : p.width, &top = p.units > 1 ? p.topUnits : gen && p.checks > 1 ? p.topChecks : p.topWidth; x = std::max(1, x / 2); if (ms > 15.0f) top = x; }
                else if (ms < 3.0f) { if (p.width < std::min(a_width, p.topWidth)) p.width *= 2; else if (gen && p.checks < p.topChecks) p.checks *= 2; else if (!one && p.units < p.topUnits) p.units *= 2; }
            } };
        std::vector<int> all(of.size()); for (int i = 0; i < n; ++i) all[static_cast<std::size_t>(i)] = i;
        go(kOpen, 0, all); if (DevOut(out.data(), n)) die("reading the lanes");
        for (;;) {
            std::vector<int> by[kGroups]; bool any = false; for (int i = 0; i < n; ++i) { const LaneOut& o = out[static_cast<std::size_t>(i)]; if (o.refused) die("a lane refused"); if (!o.done && o.stage != a_until) { by[GroupOf(kUnits, o)].push_back(i); any = true; } }
            if (!any) break; for (int g = 0; g < kGroups; ++g) if (!by[g].empty()) go(kUnits, g, by[g]); if (DevOut(out.data(), n)) die("reading the lanes");
        }
        if (a_until < 0) go(kClose, 9, all); return s;
    }
    inline Sweep Best(const std::vector<int>& of, int a_width, void (*die)(const char*), std::size_t a_waves = 512) { Pace pace[kGroups]; Sweep b; for (int r = 0; r < 4; ++r) { const Sweep s = Run(of, a_width, pace, die, -1, a_waves); if (r == 1 || (r > 1 && s.total < b.total)) b = s; } return b; }   // the first finds the paces
    inline std::size_t RoomNow(void (*die)(const char*)) { std::size_t r = 0; if (DevRoom(&r)) die("the free memory"); return r; }
    inline bool Place(const std::vector<int>& of, const std::vector<std::size_t>& bytes, void (*die)(const char*)) {   // false = the card has no room for them now
        const std::size_t room = RoomNow(die);
        std::vector<std::size_t> at, b; std::size_t sum = 0; for (const int w : of) { at.push_back(sum); b.push_back(bytes[static_cast<std::size_t>(w)]); sum += b.back(); } if (sum > room) return false;
        if (DevLanes(of.data(), at.data(), b.data(), static_cast<int>(of.size()))) { if (!DevNoMemory()) die("the lanes' memory"); return false; } if (DevWarm()) die("the card does not warm up"); return true;
    }

    struct Count { long sum = 0, most = 0, units = 0; std::size_t windows = 0; };
    template <class SayFn> void Report(const std::vector<Window>& windows, const std::vector<std::size_t>& bytes, const std::vector<int>& lanes, SayFn say, void (*die)(const char*)) {
        const int nw = static_cast<int>(windows.size()); std::size_t most = 0; for (const std::size_t b : bytes) most = std::max(most, b);
        std::vector<unsigned char> mem(most + 16), smem; unsigned char* m = mem.data() + (16 - reinterpret_cast<std::uintptr_t>(mem.data()) % 16) % 16; pass::JobK& j = *reinterpret_cast<pass::JobK*>(m);
        // ── the host: time by group, then the items, counted one check a call ──
        std::vector<std::array<double, kGroups>> cost(windows.size()); std::vector<double> whole(windows.size()); Count count[kGroups]; long points[kGroups] = {}; std::vector<CheckItem> items; std::vector<std::uint8_t> want; double itemMs[4] = {}; std::size_t scratch = 0;
        for (const Window& w : windows) { Kern::Carver need{}; (void)MV::CarveSpotScr(need, w.caps); scratch = std::max(scratch, Up16(need.used)); } smem.resize(scratch + 16); unsigned char* sm = smem.data() + (16 - reinterpret_cast<std::uintptr_t>(smem.data()) % 16) % 16;
        for (int i = 0; i < nw; ++i) {
            const Window& w = windows[static_cast<std::size_t>(i)]; const std::size_t k = bytes[static_cast<std::size_t>(i)]; auto& c = cost[static_cast<std::size_t>(i)]; c.fill(1.0e9);
            for (int r = 0; r < 3; ++r) {
                std::array<double, kGroups> a{}; LaneOut o; auto t0 = Clock::now(); Open(w, m, k, o, false); a[0] = MsOf(t0);
                while (!o.done && !o.refused) { const int g = GroupOf(kUnits, o); t0 = Clock::now(); Units(w, m, 1, o, 1 << 20, false); a[static_cast<std::size_t>(g)] += MsOf(t0); }
                t0 = Clock::now(); Close(w, m, o, false); a[9] = MsOf(t0); if (o.refused) die("the host refused"); for (int g = 0; g < kGroups; ++g) c[static_cast<std::size_t>(g)] = std::min(c[static_cast<std::size_t>(g)], a[static_cast<std::size_t>(g)]);
            }
            for (const double x : c) whole[static_cast<std::size_t>(i)] += x;
            long own[kGroups] = {}; LaneOut o; Open(w, m, k, o, false); own[0] = j.pic.facts.rows.count + j.pic.paths.rows.count; const std::size_t first = items.size();
            while (!o.done) {
                const int g = GroupOf(kUnits, o); const auto& wk = j.pic.work; const std::size_t at = wk.cursor; const int tested = wk.genTested; ++count[g].units;
                if (g == 2 || g == 4) own[g] += wk.hits.count; else if (g == 5) own[g] += j.pic.party.count; else if (g == 6) own[g] += wk.offers.count; else if (g == 8) own[g] += wk.pairs.count; else if (g < 10) ++own[g];
                Units(w, m, 1, o, 1, false);
                if (g >= 10 && at < static_cast<std::size_t>(wk.gen.count)) { const MV::GenUnit u = wk.gen[at]; const MV::CheckId id = MV::kSpotRules[u.kind].check; if (tested == 0) points[g] += wk.points.count;
                    if (id == MV::CheckId::None) own[g] += j.lists.found.count; else if (j.lists.found.count > 0) { ++own[g]; items.push_back({ i, u, id, j.lists.found[static_cast<std::size_t>(tested)].c }); } }
            }
            Close(w, m, o, false); own[9] = static_cast<long>(j.pic.counts.triples); for (int g = 0; g < kGroups; ++g) { count[g].sum += own[g]; count[g].most = std::max(count[g].most, own[g]); count[g].windows += own[g] > 0; }
            // this window's checks again, each alone: the floods and the party still stand as Generate read them
            Kern::Carver cs{ sm, scratch }; MV::SpotScrK s = MV::CarveSpotScr(cs, w.caps); want.resize(items.size());
            Open(w, m, k, o, false); while (o.stage == 0 && !o.done) Units(w, m, 1, o, 1, false);
            for (std::size_t x = first; x < items.size(); ++x) { double b = 1.0e9; for (int r = 0; r < 3; ++r) { const auto t0 = Clock::now(); want[x] = CheckOne(w, j, items[x], s); b = std::min(b, MsOf(t0)); } itemMs[static_cast<int>(items[x].check)] += b; }
        }
        double hostAll = 0.0; for (const double x : whole) hostAll += x;
        // ── stage: the windows in turn, as many lanes as the card holds whole rounds of them ──
        std::vector<int> each(windows.size()), many; for (int i = 0; i < nw; ++i) each[static_cast<std::size_t>(i)] = i;
        { std::size_t one = 0; for (const std::size_t b : bytes) one += b; const std::size_t rounds = std::min<std::size_t>(RoomNow(die) / one, 8); for (std::size_t r = rounds; r; --r) many.insert(many.end(), each.begin(), each.end()); }
        while (!many.empty() && !Place(many, bytes, die)) many.resize(many.size() - each.size());
        if (many.empty()) say("stage: not measured, memory\n"); else {
        const Sweep s1 = Best(many, 1, die), s32 = Best(many, 32, die); const double nd = static_cast<double>(many.size());
        say("measure host %.0f ns a window (one thread, no digests); device %.0f at one lane a wave, %.0f at up to 32 (%d windows, %zu lanes)\n", hostAll * 1.0e6 / nw, s1.total * 1.0e6 / nd, s32.total * 1.0e6 / nd, nw, many.size());
        for (int g = 0; g < kGroups; ++g) { double h = 0.0; for (const auto& c : cost) h += c[static_cast<std::size_t>(g)]; if (!count[g].units && g >= 10) continue; const Count& c = count[g];
            say("stage %-22s host_ns %7.0f (%4.1f%%) device_ns %7.0f (%4.1f%%) at32 %7.0f (width %4.1f) items %7.1f mean %5ld max of %s, in %zu windows%s\n", NameOf(g).c_str(), h * 1.0e6 / nw, 100.0 * h / hostAll, s1.ms[g] * 1.0e6 / nd, 100.0 * s1.ms[g] / s1.total, s32.ms[g] * 1.0e6 / nd,
                s32.waves[g] > 0.0 ? s32.lanes[g] / s32.waves[g] : 0.0, static_cast<double>(c.sum) / nw, c.most, g < 10 ? kItems[g] : MV::kSpotRules[static_cast<std::size_t>(g - 10)].check == MV::CheckId::None ? "candidates (no check)" : "checks", c.windows, g >= 10 ? (", points scanned " + std::to_string(points[g] / nw)).c_str() : ""); }
        }
        // ── lanes ──
        for (const int n : lanes) {
            std::vector<int> of; double h = 0.0; for (int i = 0; i < n; ++i) { of.push_back(i % nw); h += whole[static_cast<std::size_t>(i % nw)]; } if (!Place(of, bytes, die)) { say("lanes %d not measured, memory\n", n); continue; }
            for (const int width : { 1, 8, 32 }) { const Sweep s = Best(of, width, die); double l = 0.0, v = 0.0; for (int g = 0; g < kGroups; ++g) { l += s.lanes[g]; v += s.waves[g]; }
                say("lanes %5d width %2d (got %4.1f) host_ns %.0f device_ns %.0f speedup %.2f launches %d longest_ms %.1f over_20ms %d\n", n, width, l / v, h * 1.0e6 / n, s.total * 1.0e6 / n, h / s.total, s.launches, static_cast<double>(s.longest), s.over); }
        }
        // ── coherent: a cheap, a median and a heavy window ──
        std::vector<int> order = each; std::sort(order.begin(), order.end(), [&](int a, int b) { return whole[static_cast<std::size_t>(a)] < whole[static_cast<std::size_t>(b)]; });
        for (const auto& [name, share] : { std::pair{ "cheap", 0.10 }, std::pair{ "median", 0.50 }, std::pair{ "heavy", 0.95 } }) {
            // 256 waves a launch: every lane meets the window's heaviest unit in the same launch (512 of them: 24 ms)
            const int w = order[static_cast<std::size_t>(share * (nw - 1))]; const std::size_t b = bytes[static_cast<std::size_t>(w)]; int waves = static_cast<int>(std::min<std::size_t>(1024, RoomNow(die) / b / 32));
            std::vector<int> of(static_cast<std::size_t>(waves) * 32, w); while (waves > 0 && !Place(of, bytes, die)) of.resize(static_cast<std::size_t>(waves /= 2) * 32);
            if (waves == 0) { say("coherent %-6s window %4d not measured, memory\n", name, w); continue; }
            const Sweep a = Best(of, 1, die, 256), c = Best(of, 32, die, 256); double l = 0.0, v = 0.0; for (int g = 0; g < kGroups; ++g) { l += c.lanes[g]; v += c.waves[g]; } const double h = whole[static_cast<std::size_t>(w)] * 1.0e6, n = waves * 32.0;
            say("coherent %-6s window %4d x %5.0f lanes host_ns %.0f device_ns %.0f at one lane a wave, %.0f at 32 (got %.1f) speedup %.2f longest_ms %.1f over_20ms %d\n", name, w, n, h, a.total * 1.0e6 / n, c.total * 1.0e6 / n, l / v, h / (c.total * 1.0e6 / n), static_cast<double>(c.longest), c.over);
        }
        // ── items ──
        std::vector<int> by(items.size()); for (std::size_t i = 0; i < by.size(); ++i) by[i] = static_cast<int>(i); std::stable_sort(by.begin(), by.end(), [&](int a, int b) { const auto &x = items[static_cast<std::size_t>(a)], &y = items[static_cast<std::size_t>(b)]; return x.check != y.check ? x.check < y.check : x.u.kind < y.u.kind; });
        Pace pace[kGroups]; if (!Place(each, bytes, die)) { say("items: not measured, memory\n"); return; } (void)Run(each, 1, pace, die, static_cast<int>(MV::WorkStage::Generate)); long off = 0;
        for (const auto& [id, name] : { std::pair{ MV::CheckId::Sight, "Sight (a ray)" }, std::pair{ MV::CheckId::Cover, "Cover (rays)" }, std::pair{ MV::CheckId::Exit, "Exit (a walk of 256 triangles)" } }) {
            std::vector<CheckItem> l; std::vector<std::uint8_t> need, got; for (const int i : by) if (items[static_cast<std::size_t>(i)].check == id) { l.push_back(items[static_cast<std::size_t>(i)]); need.push_back(want[static_cast<std::size_t>(i)]); }
            if (l.empty()) { say("items %s: none in these windows\n", name); continue; } const std::size_t real = l.size(); while (l.size() < 131072) { l.push_back(l[l.size() - real]); need.push_back(need[need.size() - real]); }   // a short list is repeated: the card is judged full
            const int n = static_cast<int>(l.size()); got.resize(l.size()); double ms[2] = {}; float longest = 0.0f; const int width[2] = { 1, 32 };
            bool none = false; for (int k = 0; k < 2 && !none; ++k) { if (DevItems(l.data(), n, scratch, std::size_t{ 1 } << 30, width[k], got.data(), &ms[k], &longest)) { if (!DevNoMemory()) die("the items"); none = true; break; } for (std::size_t i = 0; i < got.size(); ++i) off += got[i] != need[i]; }
            if (none) { say("items %s: not measured, memory\n", name); continue; }
            const double h = itemMs[static_cast<int>(id)] * 1.0e6 / static_cast<double>(real); say("items %s: %zu checks, host_ns %.0f device_ns %.0f at one a wave, %.0f at 32 speedup %.1f longest_ms %.1f\n", name, real, h, ms[0] * 1.0e6 / n, ms[1] * 1.0e6 / n, h / (ms[1] * 1.0e6 / n), static_cast<double>(longest));
        }
        say("items answers unlike the host's %ld\n", off);
    }
}
