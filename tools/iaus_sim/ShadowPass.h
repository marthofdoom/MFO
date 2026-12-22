#pragma once
// iaus_sim/ShadowPass.h -- GPU slice G5c: the movement pass run twice. HOST-ONLY, a debug build (run.sh SIM_SHADOW_PASS=1 -> -DSIM_SHADOW_PASS); without it SP is
// MovePass itself and nothing here exists.
// Every call of the pass (MoveWorld.h, Oracle.h) loads the picture into a kernel job carved at Move::CapsFor, runs the host's pass, runs the kernel's
// (kernel/KMovePass.h Try* entries, this build's math) and compares picture, asks and assignments word by word (gpu/dllequiv/MoveTwin.h). A difference or a list that
// refuses aborts the run. At the end: how full each list got (most rows, its capacity there, the highest share), and what the sorted maps moved.
//   SIM_SHADOW_RECORD=<file> [SIM_SHADOW_WINDOWS=2000]   writes the first windows for tools/gpu/movecheck (their pictures before Freeze, answers, light rows).
// TO ADD an entry of the pass: its wrapper below, its call site through SP::.
#ifndef SIM_SHADOW_PASS
namespace Sim { namespace SP = MFO::Iaus::MovePass; }
#else
#include "gpu/dllequiv/ViewOf.h"
#include "gpu/movecheck/MoveCheck.h"
#include "iaus/Iaus_internal.h"
#include "iaus/Spots.h"

#include <cstdio>
#include <cstdlib>
#include <mutex>

namespace Sim::SP {
    using namespace MoveTwin; using MFO::Iaus::Tuning; using MFO::Iaus::MovePass::ClassProfiles;

    struct Fill { std::string name; int peak = 0, cap = 0, P = 0, F = 0, T = 0; double share = 0.0; long long moved = 0, worst = 0; bool query = false; };
    struct Book {
        std::mutex mu; std::vector<Fill> fills; long long calls = 0, windows = 0; MoveCheck::Tape tape; std::size_t record = 0; const char* to = std::getenv("SIM_SHADOW_RECORD"); bool saved = false;
        Book() { const char* n = std::getenv("SIM_SHADOW_WINDOWS"); if (to) record = n ? static_cast<std::size_t>(std::atoi(n)) : 2000; }
        void Save() { if (to && !saved) { saved = true; std::printf("SHADOW record: %zu windows, %.1f MB, %s\n", tape.windows.size(), static_cast<double>(tape.arena.size()) / 1048576.0, tape.Save(to) ? to : "WRITE FAILED"); } }
        ~Book() {
            Save(); std::printf("SHADOW calls %lld windows %lld differences 0 refused 0\n", calls, windows);
            for (const Fill& f : fills) std::printf("SHADOW fill %-18s most %6d of %6d  highest share %5.1f%%%s  (party %d foes %d triangles %d)  rows moved %lld, most in a call %lld\n", f.name.c_str(), f.peak, f.cap, 100.0 * f.share, f.query ? " (sized to it)" : "", f.P, f.F, f.T, f.moved, f.worst);
        }
        void Note(pass::JobK& j, const MV::MoveCaps& c) {
            const std::lock_guard lock(mu); ++calls; std::size_t i = 0; const char* last = "";
            EachList(j, [&](const char* n, auto& l, bool q) {
                if (std::strcmp(n, last) != 0) { if (*last) ++i; last = n; if (i == fills.size()) { Fill f; f.name = n; f.query = q; fills.push_back(f); } }
                Fill& f = fills[i]; if (l.peak > f.peak) { f.peak = l.peak; f.cap = l.cap; }
                const double s = l.cap ? static_cast<double>(l.peak) / l.cap : 0.0; if (s > f.share) { f.share = s; f.P = c.party; f.F = c.foes; f.T = c.tris; }
                f.moved += l.moved; if (l.moved > f.worst) f.worst = l.moved; });
        }
    };
    inline Book& TheBook() { static Book b; return b; }

    [[noreturn]] inline void Stop(const char* a_call, const std::string& why) { std::fprintf(stderr, "SIM_SHADOW_PASS: %s: %s: abort\n", a_call, why.c_str()); std::abort(); }

    struct Shadow {
        Room room; Words host, kern; Env::ViewK v; MFO::Iaus::Kernel::MoveTuningView kt; std::vector<MFO::Iaus::Kernel::ScoreProfile> rows; MV::MoveCaps caps;
        // the window being recorded: closed by phase 3
        bool open = false; MoveCheck::Window win; std::vector<MV::RayAnswer> answers;

        void Profiles(const ClassProfiles& of) { rows.resize(256); for (int i = 0; i < 256; ++i) rows[static_cast<std::size_t>(i)] = MFO::Iaus::detail::ProfileView(of(static_cast<std::uint8_t>(i))); }
        [[nodiscard]] pass::ProfilesK Of() const { return { MFO::Kern::KSpan<const MFO::Iaus::Kernel::ScoreProfile>(rows.data(), 256) }; }
        void View(const MV::PartyPicture& p, const Env::View* a_v) { v = a_v ? Env::KernelViewOf(*a_v) : Env::ViewK{}; if (p.mesh) MV::KernelFactsOf(v, *p.mesh, p.wallVert); }
        // The kernel's job as the host's picture stands.
        void Take(const char* a_call, const MV::PartyPicture& p, const Tuning* t, int a_tris, int a_cross) {
            if (t) kt = DllEquiv::MoveOf(*t);   // Adopt has none: the last call's
            caps = MV::CapsFor(MV::MoveShape{ static_cast<int>(p.party.size()), static_cast<int>(p.foes.size()), a_tris, static_cast<int>(p.areas.size()), static_cast<int>(p.light.size()), a_cross, 0 }, p.trust.rules, kt);
            if (!room.Fit(caps)) Stop(a_call, "the job does not carve");
            if (!Load(room.j.pic, p, &v)) Stop(a_call, "a list refused the host's picture (" + Full() + ")");
        }
        [[nodiscard]] std::string Full() { std::string o; EachList(room.j, [&](const char* n, auto& l, bool) { if (l.overflow) o += std::string(o.empty() ? "" : ", ") + n + " at " + std::to_string(l.cap); }); return o; }
        void Judge(const char* a_call, bool ran, const MV::PartyPicture& p, const std::vector<MV::RayAsk>* asks, const std::vector<MV::Assignment>* as) {
            if (!ran) Stop(a_call, "the kernel pass refused (" + Full() + ")");
            host.Clear(); kern.Clear(); Write(host, p); Write(kern, room.j.pic);
            if (asks) { List(host, 27, *asks); List(kern, 27, room.j.asks); } if (as) { List(host, 28, *as); List(kern, 28, room.j.as); }
            if (const std::string off = host.Off(kern); !off.empty()) Stop(a_call, "the kernel pass differs at " + off);
            TheBook().Note(room.j, caps);
        }
    };
    inline Shadow& Mine() { static thread_local Shadow s; return s; }

    inline void Freeze(MV::PartyPicture& p, const Env::View& v, const Tuning& t) {
        Shadow& s = Mine(); Book& b = TheBook(); s.View(p, &v); s.Take("Freeze", p, &t, static_cast<int>(v.tris.size()), s.v.crossCap); const bool had = p.mesh != nullptr;
        MFO::Iaus::MovePass::Freeze(p, v, t); s.View(p, &v); if (!had) s.room.j.pic.wallVert = {};
        {   const std::lock_guard lock(b.mu); ++b.windows; s.open = b.record && b.tape.windows.size() < b.record;
            if (s.open) { s.answers.clear(); s.win = b.tape.Begin(s.v, s.kt, s.caps, s.room.j.pic); } }
        const bool ran = pass::TryFreeze(s.room.j.pic, s.v, s.kt, s.room.j.e, s.room.j.lists); s.Judge("Freeze", ran, p, nullptr, nullptr);
    }
    inline bool Phase1(MV::PartyPicture& p, const Env::View& v, Env::Scratch& e, const ClassProfiles& of, const Tuning& t, std::vector<MV::RayAsk>& asks, float sliceMs) {
        Shadow& s = Mine(); s.View(p, &v); s.Profiles(of); s.Take("Phase1", p, &t, static_cast<int>(v.tris.size()), s.v.crossCap);
        const bool done = MFO::Iaus::MovePass::Phase1(p, v, e, of, t, asks, sliceMs); bool kdone = false;
        const bool ran = pass::TryPhase1(s.room.j.pic, s.v, s.Of(), s.kt, s.room.j.asks, sliceMs > 0.0f ? 0x7fffffff : 1, s.room.j.e, s.room.j.lists, kdone);
        if (ran && kdone != done) Stop("Phase1", "the kernel pass is done at another unit"); s.Judge("Phase1", ran, p, done ? &asks : nullptr, nullptr); return done;
    }
    // The entries without a view: the job is as wide as the picture's mesh.
    inline int Tris(const MV::PartyPicture& p) { return p.mesh ? static_cast<int>(p.mesh->cen.size()) : 0; }
    inline void Answer(MV::PartyPicture& p, std::span<const MV::RayAnswer> a, const Tuning& t) {
        Shadow& s = Mine(); s.View(p, nullptr); s.Take("Answer", p, &t, Tris(p), 0); MFO::Iaus::MovePass::Answer(p, a, t); if (s.open) s.answers.insert(s.answers.end(), a.begin(), a.end());
        s.Judge("Answer", pass::TryAnswer(s.room.j.pic, MFO::Kern::KSpan<const MV::RayAnswer>(a.data(), static_cast<int>(a.size())), s.kt), p, nullptr, nullptr);
    }
    inline void Phase3(MV::PartyPicture& p, const ClassProfiles& of, const Tuning& t, std::vector<MV::Assignment>& out) {
        Shadow& s = Mine(); s.View(p, nullptr); s.Profiles(of); s.Take("Phase3", p, &t, Tris(p), 0);
        if (s.open) {   // the window is whole: its light rows are the ones read here
            s.open = false; Book& b = TheBook(); const std::lock_guard lock(b.mu);
            if (b.tape.windows.size() < b.record) {
                b.tape.Finish(s.win, s.rows.data(), s.answers, p.light); if (b.tape.windows.size() == b.record) b.Save(); }
        }
        MFO::Iaus::MovePass::Phase3(p, of, t, out);
        s.Judge("Phase3", pass::TryPhase3(s.room.j.pic, s.Of(), s.kt, s.room.j.as, s.room.j.e, s.room.j.lists), p, nullptr, &out);
    }
    inline void Adopt(MV::PartyPicture& p, std::span<const MV::Assignment> as) {
        Shadow& s = Mine(); s.View(p, nullptr); s.Take("Adopt", p, nullptr, Tris(p), 0); MFO::Iaus::MovePass::Adopt(p, as);
        s.Judge("Adopt", pass::TryAdopt(s.room.j.pic, MFO::Kern::KSpan<const MV::Assignment>(as.data(), static_cast<int>(as.size()))), p, nullptr, nullptr);
    }
    inline void Orders(MV::PartyPicture& p, std::span<const MV::Assignment> as, const Tuning& t) {
        Shadow& s = Mine(); s.View(p, nullptr); s.Take("Orders", p, &t, Tris(p), 0); MFO::Iaus::MovePass::Orders(p, as, t);
        s.Judge("Orders", pass::TryOrders(s.room.j.pic, MFO::Kern::KSpan<const MV::Assignment>(as.data(), static_cast<int>(as.size())), s.kt), p, nullptr, nullptr);
    }
}
#endif
