#pragma once
// selftest/FoeProbeCalc.h -- the PURE part of foe.probe (dev builds only; TestsFoeProbe.cpp, FoeProbe.cpp, apmf/DevFoe.cpp; line formats in
// Docs/SELFTEST.md section 17): the plan, the ten-minute bound, the claims' ledger, every way out of a run, the cue clock, the
// reaction reader. No engine type: tools/iaus_harness/harness.cpp includes it and tables it.
//
// TO ADD A PROBE: a row in kProbes, its row in kRepeat (MeasureStats.h, target 1), and its script in FoeProbe.cpp Drive. TO RETUNE: kTune.
#include "selftest/FoeWatchCalc.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace MFO::SelfTest::Steer {

    // ── THE PLAN ── (in the order of value: a session stopped early has the first ones)
    enum class What : std::uint8_t { Guard, Power, Pinned, Range };
    struct Row {
        const char* id;
        What        what;
        const char* group;      // whose base forms: a foe.watch group (FoeWatchCalc.h kGroups)
        float       timeoutSec; // the runner's bound
        const char* text;
    };
    inline constexpr Row kProbes[] = {
        { "foe.probe_guard_shield", What::Guard, "foe.watch_shield", 70.0f, "a foe with a shield holds his guard against one follower" },
        { "foe.probe_guard_twohand", What::Guard, "foe.watch_twohand", 70.0f, "a foe with a two-handed weapon holds his guard against one follower" },
        { "foe.probe_power", What::Power, "foe.watch_twohand", 65.0f, "a foe makes power attacks on cue against one follower" },
        { "foe.probe_pin_guard", What::Pinned, "foe.watch_shield", 65.0f, "a foe pinned to a follower who holds a guard, then fights, in turn" },
        { "foe.probe_range_archer", What::Range, "foe.watch_archer", 95.0f, "an archer standing at set distances" },
        { "foe.probe_range_mage", What::Range, "foe.watch_mage_bolt", 95.0f, "a mage standing at set distances" },
    };
    struct Tune {
        float lend = 12000.0f;           // health lent to the foe: he must outlive the run (foe.watch's kLong)
        float maxSec = 600.0f;           // all of foe.probe, wall clock, the pauses between runs included
        float gapSec = 13.0f;            // between two runs: clean-up, the fight's end, the spawn
        float contactSec = 12.0f;        // the cues start when he is this close, or after this long
        float contactDist = 260.0f;
        float powerDist = 230.0f;        // a power attack is asked only this close
        int   guards = 3;                // A: the guards
        float guardSec = 10.0f, restSec = 3.5f;   // Harbinger's longest hold is 10 s
        int   powers = 8;                // B: the cues, one every powerEverySec
        float powerEverySec = 6.0f;
        float pinnedSec = 45.0f;         // C: the fight, from the contact on
        float rangeSec = 20.0f;          // D: one distance, the walk to it included
        float walkSec = 8.0f;            // D: ... which counts as arrived until then
        float leash = 64.0f, thereDist = 90.0f;   // D: the stand's radius; near enough to count as there
        float offShare = 0.15f;          // D: a spot may be this much nearer or farther than asked
        float hitTailMs = 400.0f;        // a hit's cost is read this long after it
        float awayDist = 60.0f;          // he "steps away": this much farther than the nearest since the cue
        int   pins = 6;                  // the pin is asked again at most this often
        float noFightSec = 15.0f;        // the fight has not begun this long after the spawn, or
        float fightLostSec = 6.0f;       // ... he has not been in one for so long: over
        float standWaitSec = 10.0f;      // D: the follower's own stand order must be taken by then (from his fight on)
    };
    inline constexpr Tune kTune{};
    inline constexpr float kRanges[] = { 600.0f, 150.0f, 1200.0f, 2000.0f };   // in this order: a short way first
    [[nodiscard]] constexpr const Row* RowOf(std::string_view a_id) {
        for (const auto& r : kProbes)
            if (a_id == r.id) return &r;
        return nullptr;
    }
    [[nodiscard]] constexpr bool IsProbe(std::string_view a_id) { return a_id.starts_with("foe.probe_"); }
    // What the precondition answers beside the runner's usual reasons (RunnerCalc.h Waits: the first passes by itself, the second never does).
    inline constexpr const char* kWaitMelee = "waiting for a follower with a melee weapon (he goes first)";
    inline constexpr const char* kSpentAll  = "the ten minutes of the foe.probe tests are used up";
    // May a run of at most a_timeout seconds start, a_spent seconds (wall clock, pauses between runs included) being used up already.
    [[nodiscard]] constexpr bool MayStart(float a_spent, float a_timeout) { return a_spent + kTune.gapSec + a_timeout <= kTune.maxSec; }

    // ── THE CLAIMS ── every claim of a run is a slot here from the moment Harbinger gave its handle. One Close empties it and refuses
    // every later Add, so nothing can be filed behind a way out.
    enum class Verb : std::uint8_t { Pin, Stand, Guard };
    struct Slot { Verb verb = Verb::Pin; std::uint32_t actor = 0, handle = 0; };
    class Claims {
    public:
        void Open() { open_ = true; slots_.clear(); }
        [[nodiscard]] bool IsOpen() const { return open_; }
        // One slot per verb and actor: a newer guard takes the older one over, as at Harbinger.
        [[nodiscard]] bool Add(Slot a_s) {
            if (!open_ || a_s.handle == 0) return false;
            Drop(a_s.verb, a_s.actor);
            slots_.push_back(a_s);
            return true;
        }
        void Drop(Verb a_v, std::uint32_t a_actor) {
            std::erase_if(slots_, [&](const Slot& s) { return s.verb == a_v && s.actor == a_actor; });
        }
        [[nodiscard]] std::uint32_t Find(Verb a_v, std::uint32_t a_actor) const {
            for (const auto& s : slots_)
                if (s.verb == a_v && s.actor == a_actor) return s.handle;
            return 0;
        }
        [[nodiscard]] std::vector<Slot> Close() {
            open_ = false;
            return std::exchange(slots_, {});
        }
        [[nodiscard]] std::size_t Size() const { return slots_.size(); }

    private:
        bool              open_ = false;
        std::vector<Slot> slots_;
    };
    // The release itself: a guard is no claim, it is lowered; the others are released. The reverse of the order they were filed in.
    template <class Api>
    std::size_t ReleaseAll(Claims& a_c, Api&& a_api) {
        const auto all = a_c.Close();
        for (auto it = all.rbegin(); it != all.rend(); ++it) {
            if (it->verb == Verb::Guard) a_api.Lower(it->actor);
            else a_api.Release(it->handle);
        }
        return all.size();
    }

    // ── THE WAYS OUT ── read each frame; the first that holds ends the run and releases every claim
    enum class Exit : std::uint8_t { None, End, Timeout, FoeDead, FoeGone, FollowerDead, FollowerGone, CellChange, CombatOver, Saved, Loaded, Stopped, kCount };
    inline constexpr const char* kExitName[] = { "none", "end", "timeout", "foe-dead", "foe-gone", "follower-dead", "follower-gone", "cell-change", "combat-over",
                                                 "saved", "loaded", "stopped" };
    static_assert(std::size(kExitName) == static_cast<std::size_t>(Exit::kCount));
    struct Now {
        bool  scriptDone = false, foeDead = false, foeGone = false, followerDead = false, followerGone = false, spaceChanged = false, saved = false;
        bool  combatOver = false;   // FightOver below
        bool  loaded = false, stopped = false;   // stopped: the runner ended the run (any verdict, an intruder, the follower dismissed)
        float t = 0.0f, timeout = 0.0f;
    };
    // a_t: seconds since the run began; a_lastFight: when he was last seen in combat, on the same clock (< 0 = never yet).
    [[nodiscard]] constexpr bool FightOver(float a_t, float a_lastFight) {
        return a_lastFight < 0.0f ? a_t >= kTune.noFightSec : a_t - a_lastFight >= kTune.fightLostSec;
    }
    // The ways out whose data is whole up to there: Counts decides over them. After the others the run never counts.
    [[nodiscard]] constexpr bool Whole(Exit a_e) { return a_e == Exit::End || a_e == Exit::Timeout || a_e == Exit::CombatOver; }
    [[nodiscard]] constexpr Exit ExitOf(const Now& n) {
        if (n.loaded) return Exit::Loaded;
        if (n.saved) return Exit::Saved;
        if (n.stopped) return Exit::Stopped;
        if (n.foeDead) return Exit::FoeDead;
        if (n.foeGone) return Exit::FoeGone;
        if (n.followerDead) return Exit::FollowerDead;
        if (n.followerGone) return Exit::FollowerGone;
        if (n.spaceChanged) return Exit::CellChange;
        if (n.scriptDone) return Exit::End;
        if (n.combatOver) return Exit::CombatOver;
        if (n.t >= n.timeout) return Exit::Timeout;
        return Exit::None;
    }

    // ── THE CUE CLOCK ── asks a move a_count times: waits for Harbinger's answer, tries again while he is busy, gives a cue up after
    // giveUpMs. Every direction is bounded, so the run always gets past it.
    enum class Seen : std::uint8_t { Nothing, Live, Refused, Over };   // what became of the last ask, this frame
    enum class Act : std::uint8_t { None, Ask, GiveUp, Began, Ended };
    struct CueTiming { double everyMs = 0.0, restMs = 0.0, retryMs = 300.0, giveUpMs = 4000.0, answerMs = 2000.0, longestMs = 12000.0; };
    class Cues {
    public:
        Cues() = default;
        Cues(int a_count, CueTiming a_t) : t_(a_t), left_(a_count) {}
        // a_may: an ask makes sense now (close enough, not in an attack).
        [[nodiscard]] Act Feed(double a_now, Seen a_seen, bool a_may) {
            switch (at_) {
            case At::Rest:
                if (left_ <= 0 || a_now < next_) return Act::None;
                at_    = At::Asking;
                since_ = a_now;
                retry_ = a_now;
                [[fallthrough]];
            case At::Asking:
                if (a_now - since_ >= t_.giveUpMs) { ++lost_; Rest(a_now); return Act::GiveUp; }
                if (!a_may || a_now < retry_) return Act::None;
                at_    = At::Asked;
                asked_ = a_now;
                return Act::Ask;
            case At::Asked:
                if (a_seen == Seen::Live) { at_ = At::On; on_ = a_now; ++began_; return Act::Began; }
                if (a_seen == Seen::Nothing && a_now - asked_ < t_.answerMs) return Act::None;
                at_    = At::Asking;
                retry_ = a_now + t_.retryMs;
                return Act::None;
            case At::On:
                if (a_seen == Seen::Live && a_now - on_ < t_.longestMs) return Act::None;
                Rest(a_now);
                return Act::Ended;
            }
            return Act::None;
        }
        [[nodiscard]] bool Done() const { return left_ <= 0 && at_ == At::Rest; }
        [[nodiscard]] int  Began() const { return began_; }
        [[nodiscard]] int  Lost() const { return lost_; }
        [[nodiscard]] bool On() const { return at_ == At::On; }

    private:
        enum class At : std::uint8_t { Rest, Asking, Asked, On };
        void Rest(double a_now) {
            at_ = At::Rest;
            --left_;
            next_ = std::max(a_now + t_.restMs, t_.everyMs > 0.0 ? since_ + t_.everyMs : 0.0);
        }
        CueTiming t_{};
        At        at_ = At::Rest;
        int       left_ = 0, began_ = 0, lost_ = 0;
        double    next_ = 0.0, since_ = 0.0, retry_ = 0.0, asked_ = 0.0, on_ = 0.0;
    };

    // ── THE REACTION ── what one actor does first, and how often what, from a cue on (one sample a frame)
    enum Do : int { kNothing, kSwing, kPower, kBash, kRaise, kAway, kCast, kShoot, kDos };
    inline constexpr const char* kDoName[kDos] = { "none", "swing", "power", "bash", "guard", "away", "cast", "shoot" };
    struct Body {
        double t = 0.0;
        int    attack = 0;               // ATTACK_STATE_ENUM
        bool   power = false, bash = false;   // of the attack in hand
        bool   guard = false, casting = false;
        float  dist = 0.0f;              // to the other one
    };
    class Reaction {
    public:
        void Open(const Body& b) {
            *this  = Reaction{};
            open_  = true;
            t0_    = b.t;
            prev_  = b;
            near_  = b.dist;
            began  = b.guard ? kRaise : b.casting ? kCast : Foe::Busy(b.attack) ? KindOf(b) : kNothing;
        }
        void Feed(const Body& b) {
            if (!open_) return;
            // An attack's kind is read kSettleMs after its first frame (the attack data can still be the last one's), or when it ends.
            if (at_ >= 0.0 && Foe::Busy(b.attack)) { kind_ = KindOf(b); }
            if (at_ >= 0.0 && (!Foe::Busy(b.attack) || b.t - at_ >= kSettleMs)) { Take(kind_, at_); at_ = -1.0; }
            const bool start = Foe::Busy(b.attack) && (!Foe::Busy(prev_.attack) || (Foe::IsStart(b.attack) && !Foe::IsStart(prev_.attack)));
            if (start) { at_ = b.t; kind_ = KindOf(b); }
            if (b.guard && !prev_.guard) Take(kRaise, b.t);
            if (b.casting && !prev_.casting) Take(kCast, b.t);
            near_ = std::min(near_, b.dist);
            if (!away_ && b.dist >= near_ + kTune.awayDist) { away_ = true; Take(kAway, b.t); }
            prev_ = b;
        }
        void Close() {
            if (open_ && at_ >= 0.0) Take(kind_, at_);
            at_   = -1.0;
            open_ = false;
        }
        [[nodiscard]] bool IsOpen() const { return open_; }
        int    began = kNothing;     // what he was doing already when the cue came
        int    first = kNothing;     // what he did first after it
        double delay = -1.0;         // ms from the cue
        int    n[kDos]{};

    private:
        static constexpr double kSettleMs = 120.0;
        [[nodiscard]] static constexpr int KindOf(const Body& b) {
            return b.attack >= 8 ? kShoot : b.bash || b.attack == 6 ? kBash : b.power ? kPower : kSwing;
        }
        void Take(int a_do, double a_t) {
            ++n[a_do];
            if (first != kNothing) return;
            first = a_do;
            delay = a_t - t0_;
        }
        bool   open_ = false, away_ = false;
        double t0_ = 0.0, at_ = -1.0;
        int    kind_ = kSwing;
        float  near_ = 0.0f;
        Body   prev_{};
    };

    // ── C ── what the follower is, from the foe's side
    enum Held : int { kGuarding, kSwinging, kNeither, kHelds };
    inline constexpr const char* kHeldName[kHelds] = { "guard", "swing", "neither" };
    [[nodiscard]] constexpr Held HeldOf(bool a_guard, int a_attack) { return Foe::Busy(a_attack) ? kSwinging : a_guard ? kGuarding : kNeither; }

    // ── D ── the spot nearest to the asked distance among those a_n (index), -1 = none inside the tolerance. a_dist: from the follower.
    [[nodiscard]] inline std::vector<int> SpotsFor(const std::vector<float>& a_dist, float a_want) {
        std::vector<int> out;
        for (int i = 0; i < static_cast<int>(a_dist.size()); ++i)
            if (std::max(a_dist[static_cast<std::size_t>(i)], a_want) - std::min(a_dist[static_cast<std::size_t>(i)], a_want) <= a_want * kTune.offShare) out.push_back(i);
        const auto off = [&](int i) { const float d = a_dist[static_cast<std::size_t>(i)] - a_want; return d < 0.0f ? -d : d; };
        std::sort(out.begin(), out.end(), [&](int x, int y) { return off(x) < off(y); });
        return out;
    }

    // Does a finished run count: guards or cues that began, seconds in reach under the guard (C), distances he stood at (D).
    [[nodiscard]] constexpr bool Counts(What a_w, int a_began, float a_guardedSec, int a_stood) {
        switch (a_w) {
        case What::Guard:  return a_began >= 2;
        case What::Power:  return a_began >= 3;
        case What::Pinned: return a_guardedSec >= 10.0f;
        case What::Range:  return a_stood >= 2;
        }
        return false;
    }
}
