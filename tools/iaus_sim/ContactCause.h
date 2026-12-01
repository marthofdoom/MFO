#pragma once
// iaus_sim/ContactCause.h -- WHY a follower is in melee contact (sim-plan-1130 S2a.1; marth 11-30: "It'll need to know why they are in melee range,
// have they been rushed, or is it a close hallway fight? The reason matters significantly"). PURE: plain inputs and Env::View only, no Fight, no
// random number, no state anything else reads. Its own scratch (thread_local below). S2b lifts this file into native/iaus unchanged.
//
// Each contact tick of the subject gets exactly ONE cause:
//   CONFINED  no escape point exists (dead_end, corridor, small_room, surrounded), or every escape point is outside his class leash (leash)
//   RUSHED    an escape exists but: his body was not free when the episode began (held), the episode began within `react` of a foe first targeting
//             him or of a late arrival (ambush), a foe in contact on him is faster than his away speed and he did not close (outrun), or the foe
//             closed on him and he is still inside his reaction window (reacting: react + contactR / his speed from the episode's start)
//   CHOSEN    he moved toward the foe / began a swing in the lookback (closed), his class go-in rule holds (ruling), or none of the above holds
//             any longer and the grace has passed (stayed)
// A rushed or confined episode turns CHOSEN:stayed once its reason ends and the grace passes.
//
// TO ADD A SUB-REASON: a Why row (and its name in kWhyNames), its test in Classify / Reason. TO ADD A THRESHOLD: a ContactTuning member and its
// kContactRows row (it is then a `--set cause.<name>=` knob by itself). Every number here is a labelled PLACEHOLDER until a sim search or a field
// session sets it.
#include "iaus/EnvQuery.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace MFO::Iaus::Contact {

    // THE ONE TABLE. PLACEHOLDER = every row.
    struct ContactTuning {
        float contactR     = 260.0f;   // PLACEHOLDER (World.h PlaystyleTally's own contact radius: a foe this close = contact)
        float margin       = 60.0f;    // PLACEHOLDER: the flood's hot zone = contactR + margin around an up foe
        float escapeRadius = 900.0f;   // PLACEHOLDER: how far (path length) an escape may lie
        float holdDist     = 500.0f;   // PLACEHOLDER: an escape point is at least this far from every up foe that has him as target
        float passMin      = 100.0f;   // PLACEHOLDER: the flood never passes nearer than this to a foe, even when he stands nearer now
        float react        = 1.5f;     // PLACEHOLDER: seconds a body needs to react (ambush, the reacting window)
        float lookback     = 2.0f;     // PLACEHOLDER: seconds read back at an episode's start (closed / outrun)
        float closeMinU    = 25.0f;    // PLACEHOLDER: his own displacement toward the foe over the lookback that counts as closing
        float evalSec      = 0.5f;     // PLACEHOLDER: the escape flood at most this often while in contact (cached by triangles + stamp)
        float frontierFrac = 0.8f;     // PLACEHOLDER: a geometry flood point this far out (x escapeRadius) is a way out (the sub-reason)
        float maxTris      = 4000.0f;  // PLACEHOLDER: a flood stops after this many triangles (its bound is then where it stopped)
    };
    inline ContactTuning g_contactT;
    struct ContactRow { const char* name; float ContactTuning::*f; };
    inline constexpr ContactRow kContactRows[] = {
        { "contactR", &ContactTuning::contactR }, { "margin", &ContactTuning::margin }, { "escapeRadius", &ContactTuning::escapeRadius },
        { "holdDist", &ContactTuning::holdDist }, { "passMin", &ContactTuning::passMin }, { "react", &ContactTuning::react },
        { "lookback", &ContactTuning::lookback }, { "closeMinU", &ContactTuning::closeMinU }, { "evalSec", &ContactTuning::evalSec },
        { "frontierFrac", &ContactTuning::frontierFrac }, { "maxTris", &ContactTuning::maxTris } };
    // `--set cause.<name>=<v>` (Tune.h SetParam). false = no such row.
    inline bool SetTuning(std::string_view a_name, float a_v) {
        for (const ContactRow& r : kContactRows) if (a_name == r.name) { g_contactT.*(r.f) = a_v; return true; }
        return false;
    }

    enum class Cause : std::uint8_t { Chosen = 0, Rushed, Confined, kCount };
    enum class Why : std::uint8_t { Closed = 0, Ruling, Stayed, Held, Ambush, Outrun, Reacting, DeadEnd, Corridor, SmallRoom, Surrounded, Leash, kCount };
    inline constexpr std::size_t kWhyCount = static_cast<std::size_t>(Why::kCount);
    inline constexpr std::array<const char*, kWhyCount> kWhyNames = { "chosen.closed", "chosen.ruling", "chosen.stayed", "rushed.held", "rushed.ambush", "rushed.outrun",
                                                                      "rushed.reacting", "confined.dead_end", "confined.corridor", "confined.small_room", "confined.surrounded", "confined.leash" };
    [[nodiscard]] constexpr Cause CauseOf(Why a_w) {
        return a_w <= Why::Stayed ? Cause::Chosen : a_w <= Why::Reacting ? Cause::Rushed : Cause::Confined;
    }

    // ── the escape flood ─────────────────────────────────────────────────────────────────────────────────────────────────────────────
    struct FoeAt { Env::Vec3 p; bool onMe = false; };   // an up hostile foe; onMe = it has him as its target
    struct EscapeIn {
        const Env::View* v = nullptr; Env::Vec3 me; std::int32_t tri = -1; Env::Walker who;
        std::span<const FoeAt> foes;
        bool leash = false; Env::Vec3 player; float leashR = 0.0f;   // ch.23: an escape point must stay within leashR of the player
    };
    struct EscapeOut {
        bool any = false;        // an escape point exists (at least holdDist from every foe on him, reached without passing a foe)
        bool inLeash = false;    // ... and one lies inside his leash (always true without a leash)
        Why  geom = Why::Surrounded;   // the sub-reason when !any (dead_end, corridor, small_room, surrounded)
    };

    namespace Detail {
        [[nodiscard]] inline float D3(const Env::Vec3& a, const Env::Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }
        [[nodiscard]] inline bool OpenTo(const Env::View& v, const Env::Tri& n, const Env::Walker& w) {   // the walker's own test (Spots.cpp OpenTo)
            if (w.large && (n.flags & Env::kTriNoLarge)) return false;
            if (n.door < 0 || static_cast<std::size_t>(n.door) >= v.doors.size()) return true;
            const auto s = v.doors[static_cast<std::size_t>(n.door)].state;
            return s == Env::DoorState::Open || (w.opensDoors && (s == Env::DoorState::Closed || w.unlocks));
        }
        [[nodiscard]] inline bool Walks(const Env::View& v, Env::Edge e) { return e == Env::Edge::Walk || (e == Env::Edge::Portal && v.portalsOpen); }
        // Dijkstra over triangle centroids from (me, tri), path length <= radius. blocked(tri) = never entered. Calls a_visit(tri, centroid, d).
        template <class Blocked, class Visit>
        inline void Flood(const Env::View& v, const Env::Vec3& me, std::int32_t tri, const Env::Walker& who, float radius, int maxTris, Blocked&& blocked, Visit&& visit) {
            if (tri < 0 || static_cast<std::size_t>(tri) >= v.tris.size()) return;
            using N = std::pair<float, std::int32_t>;
            thread_local std::vector<N> heap; thread_local std::vector<float> best; thread_local std::vector<std::int32_t> touched;   // OWN scratch (the observer rule)
            heap.clear(); if (best.size() < v.tris.size()) best.resize(v.tris.size(), 1e30f);
            for (const auto i : touched) if (static_cast<std::size_t>(i) < best.size()) best[static_cast<std::size_t>(i)] = 1e30f;
            touched.clear();
            const auto push = [&](N n) { heap.push_back(n); std::push_heap(heap.begin(), heap.end(), std::greater<N>{}); };
            push({ 0.0f, tri }); best[static_cast<std::size_t>(tri)] = 0.0f; touched.push_back(tri);
            int n = 0;
            while (!heap.empty()) {
                std::pop_heap(heap.begin(), heap.end(), std::greater<N>{});
                const auto [d, at] = heap.back(); heap.pop_back();
                if (best[static_cast<std::size_t>(at)] < 0.0f || d > best[static_cast<std::size_t>(at)]) continue;
                best[static_cast<std::size_t>(at)] = -1.0f;
                if (++n > maxTris) break;
                const Env::Vec3 here = at == tri ? me : Env::Centroid(v, at);
                visit(at, here, d);
                const Env::Tri& T = v.tris[static_cast<std::size_t>(at)];
                for (int k = 0; k < 3; ++k) {
                    const std::int32_t nb = T.nb[k];
                    if (nb < 0 || static_cast<std::size_t>(nb) >= v.tris.size() || !Walks(v, T.kind[k]) || best[static_cast<std::size_t>(nb)] < 0.0f) continue;
                    if (!OpenTo(v, v.tris[static_cast<std::size_t>(nb)], who)) continue;
                    const Env::Vec3 c = Env::Centroid(v, nb);
                    if (blocked(c)) continue;
                    const float nd = d + D3(here, c);
                    if (nd > radius || nd >= best[static_cast<std::size_t>(nb)]) continue;
                    if (best[static_cast<std::size_t>(nb)] >= 1e29f) touched.push_back(nb);
                    best[static_cast<std::size_t>(nb)] = nd; push({ nd, nb });
                }
            }
        }
    }

    // Is there a way out? Two floods from his triangle: (1) avoiding every point nearer a foe than min(contactR + margin, max(passMin, his own
    // distance to it)), so he may back away from a foe beside him but never pass one; an escape point = a reached centroid at least holdDist from
    // every foe on him (inside the leash when he has one). (2) when there is none, the same flood without the foes, for the geometry sub-reason:
    // no point beyond frontierFrac x escapeRadius = small_room; the ways out in one bearing group (of 8 octants) = dead_end, in several = corridor,
    // in five or more octants (open ground) = surrounded.
    [[nodiscard]] inline EscapeOut FindEscape(const EscapeIn& in, const ContactTuning& T = g_contactT) {
        EscapeOut out;
        if (!in.v || in.tri < 0) { out.any = out.inLeash = true; return out; }   // no mesh under him: the plane, nothing confines
        const Env::View& v = *in.v;
        std::array<float, 32> keep{}; const std::size_t nf = std::min<std::size_t>(in.foes.size(), keep.size());
        for (std::size_t i = 0; i < nf; ++i) keep[i] = std::min(T.contactR + T.margin, std::max(T.passMin, Detail::D3(in.me, in.foes[i].p)));
        auto blocked = [&](const Env::Vec3& c) { for (std::size_t i = 0; i < nf; ++i) if (Detail::D3(c, in.foes[i].p) < keep[i]) return true; return false; };
        bool anyOnMe = false; for (std::size_t i = 0; i < nf; ++i) anyOnMe |= in.foes[i].onMe;
        Detail::Flood(v, in.me, in.tri, in.who, T.escapeRadius, static_cast<int>(T.maxTris), blocked, [&](std::int32_t, const Env::Vec3& c, float) {
            if (out.inLeash) return;
            bool far = true; if (anyOnMe) for (std::size_t i = 0; i < nf; ++i) if (in.foes[i].onMe && Detail::D3(c, in.foes[i].p) < T.holdDist) { far = false; break; }
            if (!far) return;
            out.any = true;
            if (!in.leash || std::hypot(c.x - in.player.x, c.y - in.player.y) <= in.leashR) out.inLeash = true; });
        if (out.any) return out;
        std::uint8_t oct = 0;
        Detail::Flood(v, in.me, in.tri, in.who, T.escapeRadius, static_cast<int>(T.maxTris), [](const Env::Vec3&) { return false; }, [&](std::int32_t, const Env::Vec3& c, float d) {
            if (d < T.frontierFrac * T.escapeRadius) return;
            const float a = std::atan2(c.y - in.me.y, c.x - in.me.x);
            const int k = static_cast<int>(std::floor((a + 3.14159265f) / (2.0f * 3.14159265f) * 8.0f)) & 7;
            oct = static_cast<std::uint8_t>(oct | (1u << k)); });
        int open = 0, groups = 0; for (int k = 0; k < 8; ++k) { const bool on = oct & (1u << k), prev = oct & (1u << ((k + 7) & 7)); open += on; groups += on && !prev; }
        if (open == 8) groups = 1;
        out.geom = oct == 0 ? Why::SmallRoom : open >= 5 ? Why::Surrounded : groups <= 1 ? Why::DeadEnd : Why::Corridor;
        return out;
    }

    // ── the episode ───────────────────────────────────────────────────────────────────────────────────────────────────────────────────
    // What the observer knows at an episode's START (the lookback is the caller's position history).
    struct StartFacts {
        bool closed = false;        // his own displacement toward the contact foe over the lookback >= closeMinU, or he began a swing / shot at it in the lookback
        bool ruling = false;        // his class go-in rule sends him in (World.h GoInOk with a go-in class)
        bool held = false;          // his body is not free (stagger, control, a committed act: Oracle.h OracleHeld's terms)
        bool ambush = false;        // a foe first targeted him, or arrived late, within react before now
        bool outrun = false;        // a foe in contact and on him is faster than his away speed
    };
    // Per tick while the episode runs.
    struct TickFacts { bool held = false, outrun = false; };

    struct Episode {
        bool live = false; Why why = Why::Stayed; double start = 0.0, reasonEnd = -1.0, grace = 0.0;
    };
    // The label at the episode's start. Order (the reviewer's question: a chosen tick may never be read as rushed by the lookback, so CLOSED is
    // tested first): closed, confined (no escape / leash), ruling, held, ambush, outrun, else the foe came to him: reacting, then stayed.
    [[nodiscard]] inline Why Classify(const StartFacts& s, const EscapeOut& e) {
        if (s.closed) return Why::Closed;
        if (!e.any) return e.geom;
        if (!e.inLeash) return Why::Leash;
        if (s.ruling) return Why::Ruling;
        if (s.held) return Why::Held;
        if (s.ambush) return Why::Ambush;
        if (s.outrun) return Why::Outrun;
        return Why::Reacting;
    }
    // Does the episode's reason still hold? (Only rushed / confined reasons end; chosen labels are kept.) -1 = not known this tick (a confined
    // reason between two escape evaluations: a_esc null), 0 = ended, 1 = holds.
    [[nodiscard]] inline int ReasonHolds(const Episode& ep, double now, const TickFacts& t, const EscapeOut* esc, const ContactTuning& T = g_contactT) {
        switch (ep.why) {
        case Why::Held: return t.held ? 1 : 0;
        case Why::Ambush: return now - ep.start < T.react ? 1 : 0;
        case Why::Outrun: return t.outrun ? 1 : 0;
        case Why::Reacting: return 0;   // its window is the grace itself, counted from the episode's start
        case Why::DeadEnd: case Why::Corridor: case Why::SmallRoom: case Why::Surrounded: return !esc ? -1 : esc->any ? 0 : 1;
        case Why::Leash: return !esc ? -1 : esc->inLeash ? 0 : 1;
        default: return 1;
        }
    }
    // One tick of an episode already live: may turn a rushed / confined label into chosen:stayed (reason ended + grace), or a stayed one back into
    // confined / outrun when that situation arises (an escape that existed is closed off; a faster foe reaches him). Returns the tick's label.
    [[nodiscard]] inline Why Advance(Episode& ep, double now, const TickFacts& t, const EscapeOut* esc, const ContactTuning& T = g_contactT) {
        if (CauseOf(ep.why) != Cause::Chosen) {
            const int h = ReasonHolds(ep, now, t, esc, T);
            if (h == 1) ep.reasonEnd = -1.0;
            else if (h == 0 && ep.reasonEnd < 0.0) ep.reasonEnd = ep.why == Why::Reacting ? ep.start : now;
            if (ep.reasonEnd >= 0.0 && now - ep.reasonEnd >= ep.grace) { ep.why = Why::Stayed; ep.reasonEnd = -1.0; }
        } else if (ep.why == Why::Stayed) {
            if (esc && !esc->any) ep.why = esc->geom;
            else if (esc && !esc->inLeash) ep.why = Why::Leash;
            else if (t.outrun) ep.why = Why::Outrun;
        }
        return ep.why;
    }

    // ── the observer's own state, one per fight (the caller's tally glue fills it; nothing a decision reads) ───────────────────────────────
    struct Observer {
        struct Pos { float x = 0, y = 0, z = 0; double t = -1.0; };
        static constexpr int kRing = 128;                       // 4.2 s at 30 steps a second: lookback is clamped to it
        std::array<Pos, kRing> ring{}; int head = 0, n = 0;     // his positions, newest at head - 1
        struct Seen { std::uint32_t id = 0; double firstUp = -1.0, firstOnMe = -1.0; };
        std::vector<Seen> foes;                                  // per foe: when it was first up, when it first had him as target
        Episode ep; double lastTick = -1.0;
        double swingAt = -1.0; std::uint32_t swingTarget = 0;     // the last time he was in a melee blow, and at whom
        std::uint64_t escKey = 0; double escAt = -1.0; EscapeOut esc;   // the escape cache (his triangle, the foes' triangles, the mesh stamp)
        std::uint8_t powRow = 0;                                 // the IAUS power row at his last decision: 0 none offered, 1 on cooldown, 2 ready
    };
}

