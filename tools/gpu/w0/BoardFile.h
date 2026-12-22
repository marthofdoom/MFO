#pragma once
// tools/gpu/w0/BoardFile.h -- the decision boards the sim records (iaus_sim/GpuRec.h) and P1 replays (decide_*.{cpp,hip}). HOST ONLY.
// A board is a kernel SnapView (native/iaus/kernel/KSnap.h) flattened into one block: every KSpan's data pointer holds an OFFSET into the block. Relocate()
// turns the offsets into addresses for any base, so the same walk serves the host copy and the block uploaded to the card.
#include "iaus/Core.h"
#include "iaus/kernel/KSnap.h"
#include <cstdint>
#include <cstring>
#include <vector>

namespace W0 {
    using namespace MFO::Iaus;
    using MFO::Kern::KSpan;

    // One recorded decision. `act` / `form` / ... = what the sim's own Decide answered.
    struct BoardK {
        Kernel::SnapView sn;
        ClassGate gate;
        Mind mind;
        TickIn in;
        Kernel::ScoreProfile prof;            // family, role, school, weights, curves (spot / hold null)
        KSpan<const float> cool;              // per generated action: hardCooldownLeft, sinceFired (the sim's cooldown store)
        std::uint32_t gen = 0;                // the actions the sim generated
        std::uint32_t verdict = 0, ranked = 0;
        std::int32_t  pick = -1;              // the first step's candidate, -1 = none
        float pickScore = 0.0f;
        std::uint32_t cls = 0;
    };
    static_assert(std::is_trivially_copyable_v<BoardK>);
    static_assert(std::is_trivially_copyable_v<Tuning>, "the recorder writes the Tuning as bytes");

    struct FileHead { char magic[8] = { 'W', '0', 'B', 'O', 'A', 'R', 'D', '1' }; std::uint64_t boards = 0, arena = 0; std::uint32_t boardSize = sizeof(BoardK), tuningSize = sizeof(Tuning); };

    // f(span) is called for every span, outer before inner; an inner list is read through f's own answer (the address where the HOST can read the rows).
    template <class T> struct Inner { template <class F> static void Of(T&, F&&) {} };
    template <class T, class F> void Walk(KSpan<const T>& s, F&& f) { T* rows = f(s); if (rows) for (int i = 0; i < s.count; ++i) Inner<T>::Of(rows[i], f); }
    template <> struct Inner<Kernel::FxKeyView> { template <class F> static void Of(Kernel::FxKeyView& v, F&& f) { Walk(v.keywords, f); } };
    template <> struct Inner<Kernel::CombatantView> { template <class F> static void Of(Kernel::CombatantView& v, F&& f) { Walk(v.liveFx, f); Walk(v.lights, f); Walk(v.resists, f); } };
    template <> struct Inner<Kernel::SpellEntryView> { template <class F> static void Of(Kernel::SpellEntryView& v, F&& f) { Walk(v.activeOn, f); Walk(v.lingerFx, f); Walk(v.fx, f); Walk(v.allyRoadOn, f); Walk(v.buffResists, f); } };
    template <> struct Inner<BoardK> { template <class F> static void Of(BoardK& b, F&& f) {
        Inner<Kernel::CombatantView>::Of(b.sn.self, f); Walk(b.sn.foes, f); Walk(b.sn.allies, f); Walk(b.sn.areaActors, f); Walk(b.sn.book.entries, f); Walk(b.sn.willWork, f); Walk(b.sn.liveStreams, f);
        Walk(b.prof.weights, f); Walk(b.prof.curves, f); Walk(b.cool, f);
        KSpan<const float> a(b.prof.family, static_cast<int>(kFamilies)), r(b.prof.role, static_cast<int>(kRoleTags)), c(b.prof.school, static_cast<int>(kSchools)); Walk(a, f); Walk(r, f); Walk(c, f); b.prof.family = a.data; b.prof.role = r.data; b.prof.school = c.data; } };

    // Offsets -> addresses at `target`, the rows read at `host`.
    inline void Relocate(BoardK& b, unsigned char* host, const unsigned char* target) {
        Inner<BoardK>::Of(b, [&](auto& s) { using T = std::remove_const_t<std::remove_pointer_t<decltype(s.data)>>; const std::size_t off = reinterpret_cast<std::size_t>(s.data);
            if (!s.count) { s.data = nullptr; return static_cast<T*>(nullptr); } s.data = reinterpret_cast<const T*>(target + off); return reinterpret_cast<T*>(host + off); }); }

    // Appends every list of `b` to the arena; b's spans then hold offsets. The arena must have been reserved (a growing arena moves the rows being walked).
    inline bool Flatten(BoardK& b, std::vector<unsigned char>& arena) {
        bool ok = true;
        Inner<BoardK>::Of(b, [&](auto& s) { using T = std::remove_const_t<std::remove_pointer_t<decltype(s.data)>>; if (!s.count || !s.data) { s.count = 0; s.data = nullptr; return static_cast<T*>(nullptr); }
            const std::size_t off = (arena.size() + 15) / 16 * 16, n = sizeof(T) * static_cast<std::size_t>(s.count); if (off + n > arena.capacity()) { ok = false; s.count = 0; s.data = nullptr; return static_cast<T*>(nullptr); }
            arena.resize(off + n); std::memcpy(arena.data() + off, s.data, n); s.data = reinterpret_cast<const T*>(off); return reinterpret_cast<T*>(arena.data() + off); });
        return ok;
    }
}
