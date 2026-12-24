#pragma once
// selftest/FoeWatchCalc.h -- the PURE part of foe.watch (dev builds only; TestsFoeWatch.cpp, FoeWatch.cpp; line formats in Docs/SELFTEST.md
// section 14): the group plan, the gear rule that finds a group's foes, the blow cycle, the movement episodes, the kept-target rule. No
// engine type: tools/iaus_harness/harness.cpp includes it and tables it.
//
// TO ADD A GROUP: a row in kGroups, its row in kRepeat (MeasureStats.h), and a case in Fits when no Kind matches. TO RETUNE: kPlan.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace MFO::SelfTest::Foe {

    // ── THE PLAN ──
    enum class Kind : std::uint8_t { Shield, TwoHand, Melee, Archer, Bolt, Stream, Draugr, Flee };
    struct Group {
        const char* id;
        Kind        kind;
        int         count;      // foes a run spawns, all of one base form (one faction: they are allies)
        bool        onPlayer;   // placed around and started on the player; else the follower under test
        float       lend;       // health lent to each foe: he must outlive the run (Flee: a little, so that he dies during it)
        const char* text;
    };
    inline constexpr float kLong = 12000.0f, kShort = 1000.0f;
    // Flight: a second cycle of the levels lends more, so brave foes start above their threshold and cross it (review F2).
    inline constexpr float kShortAgain = 4000.0f;
    // In the order of use: what is still open first (the blow cycle of a sword, the crowd), then the rest.
    inline constexpr Group kGroups[] = {
        { "foe.watch_shield", Kind::Shield, 3, false, kLong, "humanoids with a shield and a one-handed weapon" },
        { "foe.watch_twohand", Kind::TwoHand, 3, false, kLong, "humanoids with a two-handed weapon" },
        { "foe.watch_crowd_player", Kind::Melee, 4, true, kLong, "four melee foes started on the player" },
        { "foe.watch_crowd_follower", Kind::Melee, 4, false, kLong, "four melee foes started on the follower" },
        { "foe.watch_flee", Kind::Flee, 4, false, kShort, "four melee foes of one confidence that die: Brave, Foolhardy, then Cautious or Cowardly" },
        { "foe.watch_archer", Kind::Archer, 2, false, kLong, "humanoid archers" },
        { "foe.watch_mage_bolt", Kind::Bolt, 2, false, kLong, "mages who know only fire-and-forget attack spells" },
        { "foe.watch_mage_stream", Kind::Stream, 2, false, kLong, "mages who know only stream attack spells" },
        { "foe.watch_draugr", Kind::Draugr, 3, false, kLong, "draugr with melee weapons (another attack table)" },
    };
    struct Plan {
        float fightSec   = 30.0f;    // a run's length from the first blow, shot or cast (or from contactSec without one)
        float contactSec = 10.0f;
        float timeoutSec = 60.0f;    // the runner's bound (walk-up included)
        int   minEvents  = 3;        // blows + shots + casts (Flee: ratio lines) that make a run count
        int   maxLevel   = 20;       // of a base form
    };
    inline constexpr Plan kPlan{};
    [[nodiscard]] constexpr const Group* GroupOf(std::string_view a_id) {
        for (const auto& g : kGroups)
            if (a_id == g.id) return &g;
        return nullptr;
    }
    // The health lent to each foe of a run; a_cycle: how often the group's levels have all had their run (Flee; else 0 or more, no matter).
    [[nodiscard]] constexpr float LendOf(const Group& a_g, int a_cycle) { return a_g.kind == Kind::Flee && a_cycle > 0 ? kShortAgain : a_g.lend; }
    // Does a finished run count? A flight run needs contact too: every foe's FIRST ratio reading is one by itself (review F1).
    [[nodiscard]] constexpr bool Counts(Kind a_k, int a_events, int a_ratios, float a_contactAt) {
        if (a_k != Kind::Flee) return a_events >= kPlan.minEvents;
        return a_contactAt >= 0.0f && a_ratios + a_events >= kPlan.minEvents;
    }
    // A foe found dead this soon after the sampler's first frame, and never hit, was spawned a corpse (review F6): the base is one. A foe not
    // yet loaded is waited for kLoadMs before he counts as gone.
    inline constexpr double kStillbornMs = 3000.0, kLoadMs = 3000.0;
    [[nodiscard]] constexpr bool Stillborn(double a_sinceStartMs, bool a_everHit) { return !a_everHit && a_sinceStartMs < kStillbornMs; }
    // Which of a_n candidates (sorted by form id) run number a_run takes: spread over the whole list, another one each run.
    [[nodiscard]] constexpr std::size_t PickIndex(int a_run, int a_runs, std::size_t a_n) {
        if (a_n == 0) return 0;
        const auto runs = static_cast<std::size_t>(std::max(1, a_runs));
        const auto run  = static_cast<std::size_t>(std::max(0, a_run));
        return (run * std::max<std::size_t>(1, a_n / runs)) % a_n;
    }
    // Is the run over, a_t seconds after it began. a_contactAt < 0 = nobody struck yet. a_alive: foes not dead and still loaded.
    [[nodiscard]] constexpr bool RunOver(float a_t, float a_contactAt, int a_alive) {
        if (a_alive <= 0) return true;
        const float from = a_contactAt >= 0.0f ? std::min(a_contactAt, kPlan.contactSec) : kPlan.contactSec;
        return a_t >= from + kPlan.fightSec;
    }

    // ── WHO A BASE FORM IS: what his outfit and container always give (every roll) and ever give (some roll) ──
    enum Gear : unsigned { kOneHand = 1u, kTwoHand = 2u, kBow = 4u, kShield = 8u, kStaff = 16u };
    struct GearSet { unsigned always = 0, ever = 0; };
    constexpr void Add(GearSet& a_s, GearSet a_b) { a_s.always |= a_b.always; a_s.ever |= a_b.ever; }   // he gets both
    // A levelled list from its entries that can roll. a_useAll: he gets them all; a_mayBeEmpty: a chance of none.
    [[nodiscard]] inline GearSet ListGear(const std::vector<GearSet>& a_e, bool a_useAll, bool a_mayBeEmpty) {
        GearSet out;
        if (a_e.empty()) return out;
        out.always = a_useAll ? 0u : ~0u;
        for (const auto& e : a_e) {
            out.ever |= e.ever;
            out.always = a_useAll ? out.always | e.always : out.always & e.always;
        }
        if (a_mayBeEmpty) out.always = 0;
        return out;
    }
    struct Facts {
        bool    humanoid = false, draugr = false;
        GearSet gear;
        bool    bolt = false, stream = false, anySpell = false;   // aimed fire-and-forget / concentration spells; any spell at all
        int     confidence = 0;
    };
    // a_level (Flee only): 0 = Brave (3), 1 = Foolhardy (4), 2 = Cautious or Cowardly (1, 2).
    [[nodiscard]] constexpr bool Fits(Kind a_k, const Facts& f, int a_level = 0) {
        const unsigned al = f.gear.always, ev = f.gear.ever;
        const bool melee = (al & (kOneHand | kTwoHand)) != 0 && (ev & (kBow | kStaff)) == 0;
        switch (a_k) {
        case Kind::Shield:  return f.humanoid && (al & kOneHand) && (al & kShield) && !(ev & (kTwoHand | kBow | kStaff)) && !f.anySpell;
        case Kind::TwoHand: return f.humanoid && (al & kTwoHand) && !(ev & (kShield | kBow | kStaff)) && !f.anySpell;
        case Kind::Melee:   return f.humanoid && melee && !f.anySpell;
        case Kind::Archer:  return f.humanoid && (al & kBow) && !f.bolt && !f.stream;
        case Kind::Bolt:    return f.humanoid && f.bolt && !f.stream && !(ev & (kBow | kStaff));
        case Kind::Stream:  return f.humanoid && f.stream && !f.bolt && !(ev & (kBow | kStaff));
        case Kind::Draugr:  return f.draugr && melee;
        case Kind::Flee:
            return f.humanoid && melee && !f.anySpell &&
                   (a_level == 0 ? f.confidence == 3 : a_level == 1 ? f.confidence == 4 : f.confidence == 1 || f.confidence == 2);
        }
        return false;
    }

    // ── THE BLOW CYCLE ── (the engine's ATTACK_STATE_ENUM as numbers: the attack leaf holds its slot in 1, 2, 3, 5, 6 and lets go at 0 or
    // 4 = NextAttack; 3 is the hit frame; 8..17 are the bow's.) One frame sample in, one finished cycle out: the blow and the gap after it.
    [[nodiscard]] constexpr bool Busy(int s) { return (s >= 1 && s <= 3) || s == 5 || s == 6 || (s >= 8 && s <= 12) || (s >= 14 && s <= 17); }
    [[nodiscard]] constexpr bool IsStart(int s) { return s == 1 || s == 2 || s == 6 || s == 8; }
    [[nodiscard]] constexpr bool IsHit(int s) { return s == 3 || s == 11 || s == 12 || s == 16; }
    [[nodiscard]] constexpr bool IsAfter(int s) { return s == 5 || s == 14 || s == 17; }   // follow-through: the hit frame is past
    enum Why : int { kWaiting, kWalking, kGuarding, kStaggered, kNobody, kWhys };
    struct Frame {
        double t = 0.0;          // ms
        int    attack = 0;
        bool   thrown = false;   // stagger, recoil or knock-down
        bool   guard = false;
        bool   haveTarget = false;
        float  dist = 0.0f, reach = 0.0f;
    };
    // What a frame without an attack is: thrown before all, then guarding, then out of reach, else he stands in reach and waits.
    [[nodiscard]] constexpr Why WhyIdle(const Frame& f) {
        if (f.thrown) return kStaggered;
        if (f.guard) return kGuarding;
        if (!f.haveTarget) return kNobody;
        return f.dist > f.reach ? kWalking : kWaiting;
    }
    struct Blow {
        double t0 = 0.0, hit = -1.0, end = -1.0, next = -1.0;   // next < 0: none followed inside kGapMs
        bool   late = false;     // the hit frame fell between two samples: `hit` is the first follow-through sample
        bool   cut = false;      // thrown out of the attack before its hit
        bool   bow = false, bash = false;
        float  d0 = 0.0f, dHit = -1.0f, reach = 0.0f;
        bool   in0 = false, inHit = false;   // target in reach at the start / at the hit
        double why[kWhys]{};     // ms of the gap
        double combo = 0.0;      // ms of the gap spent in NextAttack (4 / 13)
        float  gapMin = -1.0f, gapMax = -1.0f;   // the target's distance in the gap, smallest and largest; -1 = no target in it
    };
    inline constexpr double kGapMs = 6000.0, kMaxFrameMs = 250.0;
    class Cycle {
    public:
        [[nodiscard]] std::optional<Blow> Feed(const Frame& f) {
            std::optional<Blow> out;
            const double dt   = have_ ? std::clamp(f.t - prev_.t, 0.0, kMaxFrameMs) : 0.0;
            const bool   was  = have_ && Busy(prev_.attack), is = Busy(f.attack);
            const bool   anew = is && (!was || (IsStart(f.attack) && (IsHit(prev_.attack) || IsAfter(prev_.attack))));
            if (open_ && blow_.end >= 0.0) {   // in the gap: the time since the last frame goes to what he was then
                blow_.why[WhyIdle(prev_)] += dt;
                if (prev_.haveTarget) {
                    blow_.gapMin = blow_.gapMin < 0.0f ? prev_.dist : std::min(blow_.gapMin, prev_.dist);
                    blow_.gapMax = std::max(blow_.gapMax, prev_.dist);
                }
                if (prev_.attack == 4 || prev_.attack == 13) blow_.combo += dt;
            }
            if (open_ && was && (!is || anew)) {
                blow_.end = f.t;
                blow_.cut = f.thrown && blow_.hit < 0.0;
            }
            if (anew) {
                if (open_) { blow_.next = f.t; out = blow_; }
                open_       = true;
                blow_       = Blow{};
                blow_.t0    = f.t;
                blow_.d0    = f.dist;
                blow_.reach = f.reach;
                blow_.in0   = f.haveTarget && f.dist <= f.reach;
                blow_.bow   = f.attack >= 8;
                blow_.bash  = f.attack == 6;
            }
            if (open_ && is && blow_.hit < 0.0 && (IsHit(f.attack) || IsAfter(f.attack))) {
                blow_.hit   = f.t;
                blow_.late  = !IsHit(f.attack);
                blow_.dHit  = f.dist;
                blow_.inHit = f.haveTarget && f.dist <= f.reach;
            }
            if (open_ && !out && blow_.end >= 0.0 && f.t - blow_.end > kGapMs) { out = blow_; open_ = false; }
            have_ = true;
            prev_ = f;
            return out;
        }
        // The run ended or he died: what is open, as far as it got.
        [[nodiscard]] std::optional<Blow> Flush() {
            if (!open_) return std::nullopt;
            open_ = false;
            return blow_;
        }
        [[nodiscard]] bool InBlow() const { return open_ && blow_.end < 0.0; }
        [[nodiscard]] double Start() const { return blow_.t0; }

    private:
        bool  have_ = false, open_ = false;
        Frame prev_{};
        Blow  blow_{};
    };

    // ── MOVEMENT EPISODES ── where he goes, seen from the line to his target
    enum class Way : std::uint8_t { Still, Toward, Aside, Away };
    inline constexpr const char* kWayName[] = { "still", "toward", "aside", "back" };
    [[nodiscard]] constexpr Way WayOf(float a_speed, float a_offDeg) {   // a_offDeg: his path off the direction to the target, 0..180
        if (a_speed < 25.0f) return Way::Still;
        return a_offDeg < 60.0f ? Way::Toward : a_offDeg <= 120.0f ? Way::Aside : Way::Away;
    }
    inline constexpr double kEpisodeMs = 400.0, kFlickerMs = 200.0;
    struct Episode { Way way = Way::Still; double t0 = 0.0, ms = 0.0; };
    class Mover {   // a change of way counts once it has held for kFlickerMs; episodes under kEpisodeMs are not reported
    public:
        [[nodiscard]] std::optional<Episode> Feed(double a_t, Way a_way) {
            std::optional<Episode> out;
            if (!have_) { have_ = true; cur_ = { a_way, a_t, 0.0 }; newAt_ = -1.0; return out; }
            if (a_way == cur_.way) { newAt_ = -1.0; return out; }
            if (newAt_ < 0.0 || a_way != new_) { new_ = a_way; newAt_ = a_t; }
            if (a_t - newAt_ < kFlickerMs) return out;
            cur_.ms = newAt_ - cur_.t0;
            if (cur_.ms >= kEpisodeMs) out = cur_;
            cur_   = { new_, newAt_, 0.0 };
            newAt_ = -1.0;
            return out;
        }

    private:
        bool    have_ = false;
        Episode cur_{};
        Way     new_ = Way::Still;
        double  newAt_ = -1.0;
    };

    // ── [foe-switch] kept=1 (MFO-B1164): somebody other than his target hit him, and kKeptMs later the target is still the same one ──
    inline constexpr double kKeptMs = 4500.0;
    struct Kept {
        std::uint32_t by = 0, target = 0;   // by 0 = nothing open
        double        t = 0.0;
        // true = opened. One at a time: a second hitter inside the window changes nothing.
        constexpr bool Hit(std::uint32_t a_by, std::uint32_t a_target, double a_t) {
            if (by || !a_by || !a_target || a_by == a_target) return false;
            by = a_by; target = a_target; t = a_t;
            return true;
        }
        // Each frame. true = kept: say so (the caller reads by / target, then calls Close). A change of target drops it: that has its own line.
        constexpr bool Due(std::uint32_t a_targetNow, double a_t) {
            if (!by) return false;
            if (a_targetNow != target) { Close(); return false; }
            return a_t - t >= kKeptMs;
        }
        constexpr void Close() { by = target = 0; }
    };
    // At most one line per a_ms (switches of one foe, the crowd count): false = counted, not said.
    struct Gate {
        double    at = -1.0e9;
        long long held = 0;
        constexpr bool Take(double a_t, double a_ms) {
            if (a_t - at < a_ms) { ++held; return false; }
            at = a_t;
            return true;
        }
    };
}
