#pragma once
// tools/gpu/movecheck/MoveCheck.h -- GPU slice G5c: ONE RECORDED WINDOW of the movement pass, and the one text that replays it, shared by the host program
// (movecheck_host.cpp, g++) and the device side (movecheck_dev.hip, hipcc gfx1101). The bodies are kernel/KMovePass.h's own.
//   Window       a job's input: the view, the tuning, the profiles, the capacities, the picture as it stood BEFORE Freeze (packed rows, no spare
//                storage), the answers its rays got, the light rows read after phase 1. Its pointers all lie in one arena, so a copy of the arena is a copy
//                of every window (Moved adds the distance).
//   Open / Units / Close   the three launches: Freeze; phase 1 by a number of units; answer, phase 3, adopt, orders. The job stays in its lane's memory between
//                them. Each writes a digest of the whole picture (dllequiv/MoveTwin.h Write).
#include "gpu/dllequiv/MoveTwin.h"

namespace MoveCheck {
    using namespace MoveTwin; namespace spots = MFO::Iaus::Move::spots;

    struct PicHead {
        std::uint64_t envStamp = 0; double t = 0.0; std::uint64_t cursor = 0; MV::MoveCounts counts; TR::Rules rules, rulesNow; Light::DetectGmst detect; MV::RoadCaps caps; Env::SightTuning sight;
        std::uint32_t trustGen = 0, window = 0, gen = 0, genNow = 0; int n[20] = {}; MV::WorkStage stage = MV::WorkStage::Done; bool exterior = false, mesh = false;
    };
    // What the next Freeze reads of a picture (the floods, the units, the pairs and the pool are its own work: it throws them away first).
    template <class P, class F>
    MFO_HD inline void EachKept(P& p, F fn) {
        fn(0, p.party); fn(1, p.foes); fn(2, p.areas); fn(3, p.light); fn(4, p.lightField.samples); fn(5, p.trust.marks); fn(6, p.trust.refused); fn(7, p.trust.trail);
        fn(8, p.avoid); fn(9, p.facts.rows); fn(10, p.paths.rows); fn(11, p.carried); fn(12, p.late); fn(13, p.work.asked);
    }
    MFO_HD constexpr std::size_t Up16(std::size_t n) { return (n + 15) / 16 * 16; }

    struct Window {
        Env::ViewK v; Kernel::MoveTuningView t; MV::MoveCaps caps; pass::ProfilesK profiles;
        Kern::KSpan<const unsigned char> image; Kern::KSpan<const MV::RayAnswer> answers; Kern::KSpan<const MV::LightAt> light;
    };
    inline constexpr int kChecks = 8;   // a Generate unit makes up to 64 geometry checks, each a walk of up to 256 triangles: it is cut after so many
    inline constexpr int kOpen = 0, kUnits = 1, kClose = 2;   // the three launches
    struct LaneOut { std::uint64_t at[3][kSectionCount] = {}; std::int32_t units = 0, asks = 0, spots = 0, paths = 0, stage = 0, kind = 0; std::uint32_t refused = 0, done = 0; };   // at: the picture's digests after Freeze, after phase 1, at the end. stage: phase 1's next unit is of it, kind: and of this spot kind (Generate)

    // The picture out of its image. false = a list refused.
    [[nodiscard]] MFO_HD inline bool Unpack(MV::PartyPictureK& p, const Window& w) {
        const PicHead& h = *reinterpret_cast<const PicHead*>(w.image.data); const unsigned char* at = w.image.data + Up16(sizeof(PicHead));
        p.envStamp = h.envStamp; p.t = h.t; p.counts = h.counts; p.trust.rules = h.rules; p.trustNow.rules = h.rulesNow; p.detect = h.detect; p.caps = h.caps; p.sight = h.sight;
        p.trustGen = h.trustGen; p.window = h.window; p.trust.gen = h.gen; p.trustNow.gen = h.genNow; p.exterior = h.exterior; p.work.stage = h.stage; p.work.cursor = static_cast<std::size_t>(h.cursor);
        p.mesh = nullptr; p.wallVert = h.mesh ? w.v.wallVert : Kern::KSpan<const std::uint8_t>{};
        EachKept(p, [&](int k, auto& l) {
            using T = std::remove_cvref_t<decltype(l[0])>; const T* rows = reinterpret_cast<const T*>(at); l.clear();
            for (int i = 0; i < h.n[k]; ++i) l.push_back(rows[i]);
            at += Up16(static_cast<std::size_t>(h.n[k]) * sizeof(T));
        });
        return !p.Overflowed();
    }
    template <class... X> MFO_HD inline void DigestOf(std::uint64_t (&a_to)[kSectionCount], const MV::PartyPictureK& p, const X&... lists) { Digest d; Write(d, p); int no = 27; (List(d, no++, lists), ...); for (int i = 0; i < kSectionCount; ++i) a_to[i] = d.h[i]; }

    // A lane: the job's headers, then what they point at. LaneBytes(w) is a block that holds it.
    [[nodiscard]] MFO_HD inline std::size_t HeadBytes() { return Up16(sizeof(pass::JobK)); }
    [[nodiscard]] MFO_HD inline std::size_t LaneBytes(const Window& w) { pass::JobK j; Kern::Carver need{}; (void)pass::TryCarveJob(need, w.caps, j); return HeadBytes() + Up16(need.used); }
    MFO_HD inline void Next(const pass::JobK& j, LaneOut& o) { const MV::WorkK& k = j.pic.work; o.stage = static_cast<std::int32_t>(k.stage); o.kind = k.stage == MV::WorkStage::Generate && k.cursor < static_cast<std::size_t>(k.gen.count) ? static_cast<std::int32_t>(k.gen[k.cursor].kind) : 0; }
    // a_digest: off in Measure.h, which times the pass and not the replay's digests.
    MFO_HD inline void Open(const Window& w, unsigned char* a_mem, std::size_t a_bytes, LaneOut& o, bool a_digest = true) {
        pass::JobK& j = *reinterpret_cast<pass::JobK*>(a_mem); o = LaneOut{};
        Kern::Carver c{ a_mem + HeadBytes(), a_bytes - HeadBytes() }; j = pass::JobK{};
        if (!pass::TryCarveJob(c, w.caps, j)) { o.refused = 1; return; }
        if (!Unpack(j.pic, w)) { o.refused = 2; return; }
        if (!pass::TryFreeze(j.pic, w.v, w.t, j.e, j.lists)) { o.refused = 3; return; }
        if (a_digest) DigestOf(o.at[0], j.pic); Next(j, o);
    }
    // Units of one stage only: a launch's lanes do work of one kind, so its length can be foreseen from the last one of that stage.
    MFO_HD inline void Units(const Window& w, unsigned char* a_mem, int a_units, LaneOut& o, int a_checks = kChecks, bool a_digest = true) {
        if (o.refused || o.done) return;
        pass::JobK& j = *reinterpret_cast<pass::JobK*>(a_mem);
        for (int i = 0; i < a_units && !o.done && (i == 0 || static_cast<std::int32_t>(j.pic.work.stage) == o.stage); ++i) {
            bool done = false; ++o.units;
            if (!pass::TryPhase1(j.pic, w.v, w.profiles, w.t, j.asks, 1, j.e, j.lists, done, a_checks)) { o.refused = 4; return; }
            o.done = done;
        }
        Next(j, o);
        if (o.done) { o.asks = Kern::Len(j.asks); o.spots = Kern::Len(j.pic.pool); o.paths = Kern::Len(j.pic.paths.rows); if (a_digest) DigestOf(o.at[1], j.pic, j.asks); }
    }
    MFO_HD inline void Close(const Window& w, unsigned char* a_mem, LaneOut& o, bool a_digest = true) {
        if (o.refused || !o.done) return;
        pass::JobK& j = *reinterpret_cast<pass::JobK*>(a_mem);
        j.pic.light.clear(); for (const MV::LightAt& l : w.light) j.pic.light.push_back(l);
        if (j.pic.light.overflow || !pass::TryAnswer(j.pic, w.answers, w.t)) { o.refused = 5; return; }
        if (!pass::TryPhase3(j.pic, w.profiles, w.t, j.as, j.e, j.lists)) { o.refused = 6; return; }
        const auto as = Kern::KSpan<const MV::Assignment>(j.as.items, j.as.count);
        if (!pass::TryAdopt(j.pic, as) || !pass::TryOrders(j.pic, as, w.t)) { o.refused = 7; return; }
        if (a_digest) DigestOf(o.at[2], j.pic, j.asks, j.as);
    }

    // ONE geometry check of a Generate unit, for Measure.h's flat list. j: the window's job, standing at Generate (its floods and its party are only read). 0, 1, 2 = refused.
    struct CheckItem { std::int32_t window; MV::GenUnit u; MV::CheckId check; MV::Cand c; };
    [[nodiscard]] MFO_HD inline std::uint8_t CheckOne(const Window& w, const pass::JobK& j, const CheckItem& x, MV::SpotScrK& s) {
        const auto g = pass::MakeGen(j.pic, w.v, w.t, x.u.member, x.u.action); bool ok = false;
        return !spots::TryCheck(x.check, g, x.c, s, ok) ? 2 : ok ? 1 : 0;
    }
}

#if !defined(__HIPCC__) || !defined(__HIP_DEVICE_COMPILE__)
#include <algorithm>
#include <cstdio>
#include <map>
namespace MoveCheck {
    template <class T> inline void MovePtr(Kern::KSpan<const T>& s, std::ptrdiff_t d) { if (s.count) s.data = reinterpret_cast<const T*>(reinterpret_cast<std::uintptr_t>(s.data) + static_cast<std::uintptr_t>(d)); else s.data = nullptr; }
    inline void MovePtr(const float*& p, std::ptrdiff_t d) { p = reinterpret_cast<const float*>(reinterpret_cast<std::uintptr_t>(p) + static_cast<std::uintptr_t>(d)); }
    // Every pointer of a window, moved by d bytes. The profile rows lie in the arena themselves: MoveProfiles, once a table.
    inline void Moved(Window& w, std::ptrdiff_t d) {
        MovePtr(w.v.verts, d); MovePtr(w.v.tris, d); MovePtr(w.v.doors, d); MovePtr(w.v.walls, d); MovePtr(w.v.weak, d); MovePtr(w.v.walk, d);
        MovePtr(w.v.grid.triStart, d); MovePtr(w.v.grid.triItems, d); MovePtr(w.v.grid.wallStart, d); MovePtr(w.v.grid.wallItems, d);
        MovePtr(w.v.cen, d); MovePtr(w.v.in, d); MovePtr(w.v.out, d); MovePtr(w.v.wallVert, d); MovePtr(w.v.solids.nodes, d); MovePtr(w.v.solids.rows, d);
        w.t.curve = reinterpret_cast<const Curve*>(reinterpret_cast<std::uintptr_t>(w.t.curve) + static_cast<std::uintptr_t>(d));
        MovePtr(w.profiles.rows, d); MovePtr(w.image, d); MovePtr(w.answers, d); MovePtr(w.light, d);
    }
    inline void MoveProfiles(Kernel::ScoreProfile* rows, std::ptrdiff_t d) {
        for (int i = 0; i < 256; ++i) { Kernel::ScoreProfile& p = rows[i]; MovePtr(p.family, d); MovePtr(p.role, d); MovePtr(p.school, d); MovePtr(p.weights, d); MovePtr(p.curves, d); MovePtr(p.spot, d); MovePtr(p.hold, d); }
    }

    // Windows and their arena. While they are gathered every pointer is an offset into the arena (base 0); Base turns them into addresses.
    struct Tape {
        std::vector<unsigned char> arena = std::vector<unsigned char>(16); std::vector<Window> windows; std::ptrdiff_t base = 0;
        std::multimap<std::uint64_t, std::pair<std::size_t, std::size_t>> kept;   // equal arrays are kept once: a place's mesh is the same for every window
        std::size_t Keep(const void* p, std::size_t n) {
            if (!n) return 0;
            const auto* b = static_cast<const unsigned char*>(p); std::uint64_t h = 1469598103934665603ull ^ n; for (std::size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
            const auto r = kept.equal_range(h); for (auto i = r.first; i != r.second; ++i) if (i->second.second == n && std::memcmp(arena.data() + i->second.first, p, n) == 0) return i->second.first;
            const std::size_t at = arena.size(); arena.insert(arena.end(), b, b + n); arena.resize(Up16(arena.size())); kept.insert({ h, { at, n } }); return at;
        }
        template <class T> Kern::KSpan<const T> Put(const Kern::KSpan<const T>& s) { return Kern::KSpan<const T>(reinterpret_cast<const T*>(Keep(s.data, static_cast<std::size_t>(s.count) * sizeof(T))), s.count); }
        const float* Floats(const float* p, std::size_t n) { return reinterpret_cast<const float*>(Keep(p, n * sizeof(float))); }

        Kern::KSpan<const unsigned char> Image(const MV::PartyPictureK& p) {
            std::vector<unsigned char> b(Up16(sizeof(PicHead))); PicHead h;
            h.envStamp = p.envStamp; h.t = p.t; h.counts = p.counts; h.rules = p.trust.rules; h.rulesNow = p.trustNow.rules; h.detect = p.detect; h.caps = p.caps; h.sight = p.sight;
            h.trustGen = p.trustGen; h.window = p.window; h.gen = p.trust.gen; h.genNow = p.trustNow.gen; h.exterior = p.exterior; h.stage = p.work.stage; h.cursor = p.work.cursor; h.mesh = !p.wallVert.empty();
            EachKept(p, [&](int k, const auto& l) { h.n[k] = l.count; const auto* r = reinterpret_cast<const unsigned char*>(l.items); b.insert(b.end(), r, r + static_cast<std::size_t>(l.count) * sizeof(l.items[0])); b.resize(Up16(b.size())); });
            std::memcpy(b.data(), &h, sizeof h); return Kern::KSpan<const unsigned char>(reinterpret_cast<const unsigned char*>(Keep(b.data(), b.size())), static_cast<int>(b.size()));
        }
        // A window in two steps: Begin before Freeze (v with KernelFactsOf's facts, before: the picture as Freeze will find it), Finish when its answers are known (of: 256 rows).
        Window Begin(const Env::ViewK& v, const Kernel::MoveTuningView& t, const MV::MoveCaps& caps, const MV::PartyPictureK& before) {
            Window w; w.v = v; w.caps = caps; w.t = t;
            w.v.verts = Put(v.verts); w.v.tris = Put(v.tris); w.v.doors = Put(v.doors); w.v.walls = Put(v.walls); w.v.weak = Put(v.weak); w.v.walk = Put(v.walk);
            w.v.grid.triStart = Put(v.grid.triStart); w.v.grid.triItems = Put(v.grid.triItems); w.v.grid.wallStart = Put(v.grid.wallStart); w.v.grid.wallItems = Put(v.grid.wallItems);
            w.v.cen = Put(v.cen); w.v.in = Put(v.in); w.v.out = Put(v.out); w.v.wallVert = Put(v.wallVert); w.v.solids.nodes = Put(v.solids.nodes); w.v.solids.rows = Put(v.solids.rows);
            w.t.curve = reinterpret_cast<const Curve*>(Keep(t.curve, sizeof(Curve) * kCons)); w.image = Image(before); return w;
        }
        void Finish(Window w, const Kernel::ScoreProfile* of, const std::vector<MV::RayAnswer>& answers, const std::vector<MV::LightAt>& light) {
            std::vector<Kernel::ScoreProfile> rows(of, of + 256);
            for (Kernel::ScoreProfile& p : rows) { p.family = Floats(p.family, kFamilies); p.role = Floats(p.role, kRoleTags); p.school = Floats(p.school, kSchools); p.weights = Put(p.weights); p.curves = Put(p.curves); p.spot = Floats(p.spot, kSpotKindCount); p.hold = Floats(p.hold, kHoldCons); }
            w.profiles.rows = Put(Kern::KSpan<const Kernel::ScoreProfile>(rows.data(), 256));
            w.answers = Put(Kern::KSpan<const MV::RayAnswer>(answers.data(), static_cast<int>(answers.size()))); w.light = Put(Kern::KSpan<const MV::LightAt>(light.data(), static_cast<int>(light.size())));
            w.caps.light = std::max(w.caps.light, static_cast<int>(light.size())); windows.push_back(w);
        }
        void Rebase(std::ptrdiff_t to) {   // to: the address (or 0) the arena's first byte is to have. The arena must not move after it
            std::map<std::size_t, bool> seen; const std::ptrdiff_t d = to - base;
            for (Window& w : windows) { const std::size_t at = reinterpret_cast<std::uintptr_t>(w.profiles.rows.data) - static_cast<std::uintptr_t>(base);
                if (seen.emplace(at, true).second) MoveProfiles(reinterpret_cast<Kernel::ScoreProfile*>(arena.data() + at), d); Moved(w, d); }
            base = to;
        }
        bool Save(const char* path) const {   // base 0 only
            std::FILE* f = std::fopen(path, "wb"); if (!f || base) return false; const std::uint64_t h[4] = { 0x31304B4C4157564Dull, sizeof(Window), windows.size(), arena.size() };
            const bool ok = std::fwrite(h, sizeof h, 1, f) == 1 && std::fwrite(windows.data(), sizeof(Window), windows.size(), f) == windows.size() && std::fwrite(arena.data(), 1, arena.size(), f) == arena.size(); return std::fclose(f) == 0 && ok;
        }
        bool Read(const char* path) {
            std::FILE* f = std::fopen(path, "rb"); if (!f) return false; std::uint64_t h[4] = {}; bool ok = std::fread(h, sizeof h, 1, f) == 1 && h[0] == 0x31304B4C4157564Dull && h[1] == sizeof(Window);
            if (ok) { windows.resize(h[2]); arena.resize(h[3]); ok = std::fread(windows.data(), sizeof(Window), windows.size(), f) == windows.size() && std::fread(arena.data(), 1, arena.size(), f) == arena.size(); } base = 0; kept.clear(); std::fclose(f); return ok;
        }
    };

    // ── the device side (movecheck_dev.hip). 0 = good, else DevError says why ──
    const char* DevError();
    int DevInfo(char* name, int cap, std::size_t* free, std::size_t* total);
    int DevWarm();                       // the card at its working clock, before anything is timed
    int DevRoom(std::size_t* room);      // the lanes are dropped; what new ones may take of the memory that is free now
    bool DevNoMemory();                  // the last error was: no memory
    int DevArena(std::size_t bytes, std::ptrdiff_t* at);                                              // where the arena will lie
    int DevTape(const unsigned char* arena, std::size_t bytes, const Window* windows, int n);         // rebased to `at`
    int DevLanes(const int* window, const std::size_t* offset, const std::size_t* bytes, int lanes);  // which window a lane replays, where its memory is. Allocates it
    int DevRun(int what, const int* lanes, int n, int width, int units, float* ms, int checks = kChecks, bool digest = true);   // one launch over these lanes, `width` (1 to 32) of them a wave
    int DevOut(LaneOut* out, int lanes);
    int DevItems(const CheckItem* items, int n, std::size_t scratch, std::size_t room, int width, std::uint8_t* out, double* ms, float* longest);   // lane i = window i, standing at Generate; `scratch` bytes an item, `room` in all
    int DevBlock(unsigned char* to, std::size_t bytes, std::ptrdiff_t* at);                           // the first lane's memory, and where it lies on the device
    void DevFree();
}
#endif
