// THE DECK MEASURING PART (dev builds only; Docs/SELFTEST.md section 13). Numbers for the combat simulator, gathered from whatever
// the followers and their foes do, tests or not. Tags: [hit] [own-guard] [push] [weapon-out] [no-start] [foe-cover] [measure].
// PASSIVE: reads and log lines only, but for one write: once a self-test session runs, the idle player is filled up when his health falls
// under Calc::kTopUpShare (TopUpPlayer; damage is restored, no god mode, nothing that stays). No hook, no engine seat.
//
// THREADS: everything is sampled and written by ONE closure on the MAIN thread that posts itself again every frame (Frame).
// The one fact that lives in worker-only state (a follower's own cast in flight, cast/Actuation.h) is read by Tick on the worker
// and published in g_casting; Frame never calls into cast/.
// The hit sink (any thread) copies ids and the target's HitData into a small queue under a leaf lock; Frame takes it.
// COST: one pass over the followers and their targets a frame (6 + 6 at most in play); the order read 4 times a second; at most
// one follower's foe-cover rays (5 rays) a frame. LINES: at most kBudget a second (dropped ones are counted and said).
// TO ADD A MEASURE: a member of Watch (per actor) or of the frame's state, filled in Frame, written with Emit().
#include "selftest/Measure.h"
#include "selftest/FoeWatch.h"
#include "selftest/FoeProbe.h"
#include "selftest/MeasureStats.h"
#include "selftest/StrictJudge.h"   // AngleOff
#include "APMF_API.h"               // MoveNotCarriedWhy's names
#include "Followers.h"
#include "MainThread.h"
#include "Sightline.h"
#include "apmf/APMFBridge.h"
#include "cast/Actuation.h"         // OwnCastInFlight (WORKER ONLY, PublishCasting): who took the weapon out of the hand

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace MFO::SelfTest::Measure {

    namespace {
        struct Tuning {
            double hitSettleMs = 300.0;     // a hit's line waits this long: the guard and the stagger "shortly after"
            double targetKeepMs = 5000.0;   // a foe stays watched this long after a follower leaves it
            double fightEndMs = 3000.0;     // out of combat this long = the fight is over
            double orderEveryMs = 250.0;
            double noStartMs = 3000.0;      // an order not under way this long after filing gets its line
            double magicHitMs = 250.0;      // spell hits of one pair taken for foe.watch at most this often
            double hitSameMs = 100.0;       // hit events of one follower on one target this close are one landed hit (one blow raises several)
            double stillOutMs = 10000.0;    // a weapon out this long gets its line without waiting for it to come back
            double coverEveryMs = 500.0;
            double beatMs = 60000.0;
            float  coverMoved = 20.0f;      // a foe that moved less than this between two samples did not take cover himself
        };
        constexpr Tuning kM{};

        using Clock = std::chrono::steady_clock;
        double NowMs() {
            static const auto s_t0 = Clock::now();
            return std::chrono::duration<double, std::milli>(Clock::now() - s_t0).count();
        }

        // ── the line budget ──
        Calc::LineBudget g_budget;    // main thread
        long long         g_lines = 0, g_droppedSaid = 0;
        template <class... A>
        void Emit(std::format_string<A...> a_fmt, A&&... a_args) {
            if (!g_budget.Take(NowMs() / 1000.0)) return;
            ++g_lines;
            spdlog::info("{}{}", std::format(a_fmt, std::forward<A>(a_args)...), FoeProbe::Tag());   // " steered=1" on every line of a foe.probe fight
        }

        // ── own casts in flight (worker -> frame) ──
        std::array<std::atomic<RE::FormID>, 16> g_casting{};   // followers whose own cast is in a live caster state
        void PublishCasting() {   // WORKER: OwnCastInFlight reads the worker-serial cast locks
            std::size_t n = 0;
            for (const auto& h : Followers::g_active) {
                auto  ptr = h.get();
                auto* a   = ptr.get();
                if (a && n < g_casting.size() && Actuation::OwnCastInFlight(a)) g_casting[n++].store(a->GetFormID());
            }
            for (; n < g_casting.size(); ++n) g_casting[n].store(0);
        }
        bool CastingPublished(RE::FormID a_id) {
            for (const auto& c : g_casting)
                if (c.load() == a_id) return true;
            return false;
        }

        // ── one watched actor ──
        struct Sample {
            double       t = 0.0;
            RE::NiPoint3 pos{};
            float        heading = 0.0f, hp = 0.0f, sp = 0.0f;
            bool         blocking = false, staggered = false, combat = false;
            int          recoil = 0, knock = 0, attack = 0;
            RE::FormID   target = 0;
        };
        enum PushKind : int { kStagger, kRecoil, kKnock, kOwnAttack, kPushKinds };
        constexpr const char* kPushName[kPushKinds] = { "stagger", "recoil", "knockdown", "attack" };
        struct Push {
            bool         on = false;
            double       t0 = 0.0;
            RE::NiPoint3 pos0{};
            float        heading0 = 0.0f, peak = 0.0f, gap0 = -1.0f;
            int          state = 0;   // the highest attack / knock / recoil state seen
            unsigned     also = 0;    // bits of the OTHER push kinds seen while this one ran: the lines share that travel
            RE::FormID   target = 0;
        };
        struct Hand {
            RE::FormID  weapon = 0;
            std::string name;
            bool        bound = false, out = false, said = false;
            double      t0 = 0.0;
            const char* cause = "";
            const char* by = "";
        };
        struct Watch {
            bool   follower = false, have = false, fighting = false;
            Sample cur, prev;
            double wantedAt = 0.0, combatAt = 0.0, guardAt = 0.0, disarmAt = -1.0e9;
            Push   push[kPushKinds];
            Hand   hand[2];   // 0 right, 1 left
            // the fight's counts
            int    meleeHits = 0, meleeBlocked = 0, guards = 0;
            double guardMs = 0.0;
        };
        std::unordered_map<RE::FormID, Watch> g_watch;   // main thread

        // ── hits (sink -> frame) ──
        struct RawHit {
            double     t = 0.0;
            RE::FormID cause = 0, target = 0, source = 0, projectile = 0;
            bool       blocked = false, power = false, bash = false, weapon = false, melee = false;
            // HitData, read from the target's process inside the event (hd = it named this aggressor and this target)
            bool          hd = false;
            float         pct = 0.0f, phys = 0.0f, stg = 0.0f;
            std::uint32_t flags = 0;
        };
        struct Hit {
            RawHit r;
            float  dist = -1.0f, sp0 = -1.0f, sp1 = -1.0f, hp0 = -1.0f, hp1 = -1.0f;
            double gap = -1.0;   // ms between the two samples around the hit
            bool   stag = false, tgtFollower = false, attFollower = false;
            int    recoil = 0;
        };
        std::mutex                     g_sinkMx;    // LEAF
        std::vector<RawHit>            g_raw;       // g_sinkMx
        struct Landed { std::uint32_t n = 0; RE::FormID on = 0; double at = -1.0e9; };
        std::unordered_map<RE::FormID, Landed> g_landed;   // g_sinkMx: by follower (LandedHits)
        std::unordered_map<std::uint64_t, double> g_magicAt;   // g_sinkMx: (cause, target) -> the last spell hit taken (foe.watch only)
        std::unordered_set<RE::FormID> g_wanted;    // g_sinkMx: who the frame watches
        std::vector<Hit>               g_hits;      // main thread: waiting for their settle time

        // HitData's layout: handles +0x18 / +0x1C, physical damage +0x54, blocked share +0x5C, stagger +0x68, flags +0x80, and
        // MiddleHighProcessData::lastHitData +0x190, read from the 1.6.1170 executable (0x140714e50, 0x1406b7bc0; posture plan
        // section 0). Not verified on any other runtime: nothing is read there.
        void ReadHitData(RE::TESObjectREFR* a_target, RE::TESObjectREFR* a_cause, RawHit& a_out) {
            static const bool s_ok = REL::Module::IsExactly(SKSE::RUNTIME_SSE_1_6_1170);
            if (!s_ok) return;
            auto* t    = a_target->As<RE::Actor>();
            auto* c    = a_cause->As<RE::Actor>();
            auto* proc = t ? t->GetActorRuntimeData().currentProcess : nullptr;
            auto* mh   = proc ? proc->middleHigh : nullptr;
            auto* hd   = mh ? mh->lastHitData : nullptr;
            if (!hd || !c) return;
            if (hd->aggressor.native_handle() != c->GetHandle().native_handle() ||
                hd->target.native_handle() != t->GetHandle().native_handle())
                return;
            a_out.hd    = true;
            a_out.pct   = hd->percentBlocked;
            a_out.phys  = hd->physicalDamage;
            a_out.stg   = hd->stagger;
            a_out.flags = hd->flags.underlying();
        }

        class HitSink final : public RE::BSTEventSink<RE::TESHitEvent> {
        public:
            static HitSink* GetSingleton() { static HitSink s; return &s; }
            RE::BSEventNotifyControl ProcessEvent(const RE::TESHitEvent* a_e, RE::BSTEventSource<RE::TESHitEvent>*) override {
                if (!a_e || !a_e->cause || !a_e->target) return RE::BSEventNotifyControl::kContinue;
                RawHit h;
                h.target = a_e->target->GetFormID();
                h.cause  = a_e->cause->GetFormID();
                {
                    std::lock_guard lk(g_sinkMx);
                    if (!g_wanted.contains(h.target)) return RE::BSEventNotifyControl::kContinue;
                }
                auto*      src  = a_e->source ? RE::TESForm::LookupByID(a_e->source) : nullptr;
                auto*      weap = src ? src->As<RE::TESObjectWEAP>() : nullptr;
                h.bash   = a_e->flags.any(RE::TESHitEvent::Flag::kBashAttack);
                h.t          = NowMs();
                if (!weap && !h.bash) {   // a spell or an effect, not a weapon hit: only foe.watch wants it, 4 a second per pair (a stream raises many)
                    if (!FoeWatch::On()) return RE::BSEventNotifyControl::kContinue;
                    std::lock_guard lk(g_sinkMx);
                    auto& last = g_magicAt[(static_cast<std::uint64_t>(h.cause) << 32) | h.target];
                    if (last > 0.0 && h.t - last < kM.magicHitMs) return RE::BSEventNotifyControl::kContinue;
                    last = h.t;
                    if (g_raw.size() < 128) g_raw.push_back(h);
                    return RE::BSEventNotifyControl::kContinue;
                }
                h.source     = a_e->source;
                h.projectile = a_e->projectile;
                h.blocked    = a_e->flags.any(RE::TESHitEvent::Flag::kHitBlocked);
                h.power      = a_e->flags.any(RE::TESHitEvent::Flag::kPowerAttack);
                h.weapon     = weap != nullptr;
                h.melee      = h.bash || (weap && !weap->IsBow() && !weap->IsCrossbow() && !weap->IsStaff());
                ReadHitData(a_e->target.get(), a_e->cause.get(), h);
                const bool landed = Followers::IsTrackedFast(h.cause) && !Followers::IsTrackedFast(h.target);
                std::lock_guard lk(g_sinkMx);
                if (landed) {
                    auto& l = g_landed[h.cause];
                    if (h.target != l.on || h.t - l.at >= kM.hitSameMs) ++l.n;
                    l.on = h.target;
                    l.at = h.t;
                }
                if (g_raw.size() < 128) g_raw.push_back(h);
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // ── small reads (main thread) ──
        const char* NameOf(RE::TESForm* a_f) {
            const char* n = a_f ? a_f->GetName() : nullptr;
            return n && *n ? n : "?";
        }
        float Av(RE::Actor* a, RE::ActorValue a_av) {
            auto* o = a->AsActorValueOwner();
            return o ? o->GetActorValue(a_av) : -1.0f;
        }
        bool Shield(RE::Actor* a) {
            auto* o  = a->GetEquippedObject(true);
            auto* ar = o ? o->As<RE::TESObjectARMO>() : nullptr;
            return ar && ar->IsShield();
        }
        Sample Read(RE::Actor* a, double a_now) {
            Sample s;
            s.t       = a_now;
            s.pos     = a->GetPosition();
            s.heading = a->GetAngleZ();
            s.hp      = Av(a, RE::ActorValue::kHealth);
            s.sp      = Av(a, RE::ActorValue::kStamina);
            s.combat  = a->IsInCombat();
            s.blocking = a->IsBlocking();
            if (auto* as = a->AsActorState()) {
                s.staggered = as->actorState2.staggered != 0;
                s.recoil    = static_cast<int>(as->actorState2.recoil);
                s.knock     = static_cast<int>(as->GetKnockState());
                s.attack    = static_cast<int>(as->GetAttackState());
            }
            const auto t = a->GetActorRuntimeData().currentCombatTarget.get();
            s.target     = t ? t->GetFormID() : 0;
            return s;
        }
        // The signed angle of (dx, dy) off a heading, degrees: 0 = ahead, + = to his right, 180 = behind.
        float Off(float a_heading, float a_dx, float a_dy) {
            const float d = Judge::AngleOff(a_heading, a_dx, a_dy);
            const float right = a_dx * std::cos(a_heading) - a_dy * std::sin(a_heading);
            return right < 0.0f ? -d : d;
        }
        float Gap(const RE::NiPoint3& a_p, RE::FormID a_other) {
            auto* o = a_other ? RE::TESForm::LookupByID<RE::Actor>(a_other) : nullptr;
            return o ? a_p.GetDistance(o->GetPosition()) : -1.0f;
        }
        const char* Who(const Watch& w) { return w.follower ? "follower" : "foe"; }

        // ── [own-guard] ──
        void Guard(RE::Actor* a, RE::FormID a_id, Watch& w) {
            if (!w.have || w.cur.blocking == w.prev.blocking) return;
            const Sample& s = w.cur;
            auto*         t = s.target ? RE::TESForm::LookupByID<RE::Actor>(s.target) : nullptr;
            float         dist = -1.0f, facing = -1.0f;
            int           swing = 0;
            if (t) {
                const auto tp = t->GetPosition();
                dist   = s.pos.GetDistance(tp);
                facing = Judge::AngleOff(t->GetAngleZ(), s.pos.x - tp.x, s.pos.y - tp.y);
                const auto* as = t->AsActorState();
                swing  = as && as->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone ? 1 : 0;
            }
            double held = 0.0;
            if (s.blocking) w.guardAt = s.t;
            else if (w.guardAt > 0.0) {
                held = s.t - w.guardAt;
                ++w.guards;
                w.guardMs += held;
                w.guardAt = 0.0;
            }
            Emit("[own-guard] {:08X} {} {} t={:.0f} held={:.0f} shield={} stamina={:.0f} target={:08X} dist={:.0f} targetFacing={:.0f} "
                 "targetSwing={} owner={}",
                 a_id, s.blocking ? "start" : "end", Who(w), s.t, held, Shield(a) ? 1 : 0, s.sp, s.target, dist, facing, swing,
                 APMFBridge::BlockHoldLive(a_id) ? "MFO" : "engine");
        }

        // ── [push] ──
        void Pushes(RE::FormID a_id, Watch& w) {
            const Sample& s = w.cur;
            const int     state[kPushKinds] = { s.staggered ? 1 : 0, s.recoil, s.knock, s.attack };
            for (int k = 0; k < kPushKinds; ++k) {
                Push& p = w.push[k];
                if (state[k] != 0 && !p.on) {
                    p        = Push{};
                    p.on     = true;
                    p.t0     = s.t;
                    p.pos0   = w.have ? w.prev.pos : s.pos;
                    p.heading0 = s.heading;
                    p.target = s.target;
                    p.gap0   = Gap(p.pos0, p.target);
                }
                if (p.on) {
                    p.state = std::max(p.state, state[k]);
                    p.peak  = std::max(p.peak, s.pos.GetDistance(p.pos0));
                    for (int j = 0; j < kPushKinds; ++j)
                        if (j != k && state[j] != 0) p.also |= 1u << j;
                }
                if (state[k] == 0 && p.on) {
                    p.on = false;
                    const float dx = s.pos.x - p.pos0.x, dy = s.pos.y - p.pos0.y, moved = std::hypot(dx, dy);
                    const float gap1 = Gap(s.pos, p.target);
                    std::string also;
                    for (int j = 0; j < kPushKinds; ++j)
                        if (p.also & (1u << j)) also += (also.empty() ? "" : "+") + std::string(kPushName[j]);
                    Emit("[push] {:08X} kind={} {} state={} start={:.0f} end={:.0f} ms={:.0f} moved={:.0f} dir={:.0f} peak={:.0f} target={:08X} "
                         "gap={:.0f}>{:.0f} also={}",
                         a_id, kPushName[k], Who(w), p.state, p.t0, s.t, s.t - p.t0, moved, moved > 1.0f ? Off(p.heading0, dx, dy) : 0.0f, p.peak,
                         p.target, p.gap0, gap1, also.empty() ? "-" : also.c_str());
                }
            }
        }

        // ── [weapon-out] ── (cause and by are read off the hand's state, not observed: every line says inferred=1)
        void WeaponLine(RE::Actor* a, RE::FormID a_id, Hand& h, int a_hand, double a_now, const char* a_end) {
            auto* o = a->GetEquippedObject(a_hand == 1);
            Emit("[weapon-out] {:08X} hand={} weapon='{}' {:08X} t={:.0f} ms={:.0f} cause={} by={} inferred=1 now='{}' end={}", a_id, a_hand ? "L" : "R",
                 h.name, h.weapon, h.t0, a_now - h.t0, h.cause, h.by, o ? NameOf(o) : "-", a_end);
        }
        void Weapons(RE::Actor* a, RE::FormID a_id, Watch& w) {
            auto* right = a->GetEquippedObject(false);
            for (int i = 0; i < 2; ++i) {
                Hand& h = w.hand[i];
                auto* o = i == 0 ? right : a->GetEquippedObject(true);
                if (i == 1 && o == right) o = nullptr;   // a two-handed weapon reads in both hands: the right hand's record has it
                auto* weap = o ? o->As<RE::TESObjectWEAP>() : nullptr;
                const bool drawn = w.cur.combat || (a->AsActorState() && a->AsActorState()->IsWeaponDrawn());
                if (weap) {
                    if (h.out) {
                        h.out = false;
                        WeaponLine(a, a_id, h, i, w.cur.t, weap->GetFormID() == h.weapon ? "back" : "another-weapon");
                    } else if (h.weapon && h.weapon != weap->GetFormID() && drawn) {
                        Emit("[weapon-out] {:08X} hand={} weapon='{}' {:08X} t={:.0f} ms=0 cause=swapped by={} inferred=1 now='{}' end=another-weapon", a_id,
                             i ? "L" : "R", h.name, h.weapon, w.cur.t, CastingPublished(a_id) ? "mfo-cast" : "unknown", NameOf(weap));
                    }
                    h.weapon = weap->GetFormID();
                    h.name   = NameOf(weap);
                    h.bound  = weap->IsBound();
                    continue;
                }
                if (h.weapon && !h.out && drawn) {
                    h.out  = true;
                    h.said = false;
                    h.t0   = w.cur.t;
                    h.cause = w.cur.t - w.disarmAt < 1000.0       ? "disarmed"
                              : h.bound                           ? "bound-ended"
                              : o && o->As<RE::SpellItem>()       ? "spell-in-hand"
                              : o                                 ? "other-item-in-hand"
                                                                  : "hand-empty";
                    h.by = CastingPublished(a_id)               ? "mfo-cast"
                           : APMFBridge::BlockHoldLive(a_id)    ? "mfo-block"
                           : w.cur.t - w.disarmAt < 1000.0      ? "foe"
                                                                : "unknown";
                } else if (h.out && !h.said && w.cur.t - h.t0 > kM.stillOutMs) {
                    h.said = true;
                    WeaponLine(a, a_id, h, i, w.cur.t, "still-out");
                } else if (h.out && !drawn) {
                    h.out    = false;
                    WeaponLine(a, a_id, h, i, w.cur.t, "fight-over");
                    h.weapon = 0;
                }
            }
        }

        // ── [no-start] ──
        struct Order {
            std::uint32_t handle = 0, why = 0, phase = 0;
            int           client = 0;
            std::uint32_t mode = 0;
            double        t0 = 0.0;
            bool          started = false, said = false;
        };
        std::unordered_map<RE::FormID, Order> g_orderWatch;   // main thread
        const char* WhyName(std::uint32_t a_why) {
            static constexpr const char* k[] = { "none", "NoArea", "OtherArea", "AreaOff", "AreaDisabled", "Waiting", "StoodDown", "NotAsked" };
            return a_why < std::size(k) ? k[a_why] : "unknown";
        }
        void NoStartLine(RE::FormID a_id, const Order& o, double a_now, const char* a_end) {
            Emit("[no-start] {:08X} client={} mode={} waited={:.0f} phase={} cause={} why={} inCombat={} end={}", a_id, o.client, o.mode,
                 a_now - o.t0, APMFBridge::DevPhaseName(o.phase), WhyName(o.why), o.why,
                 g_watch.contains(a_id) && g_watch[a_id].cur.combat ? 1 : 0, a_end);
        }
        void Orders(const std::vector<RE::FormID>& a_party, double a_now) {
            using namespace APMF_API;
            for (const RE::FormID id : a_party) {
                const auto v = APMFBridge::MoveOrderRead(id);
                auto&      o = g_orderWatch[id];
                if (o.handle && (!v.live || v.handle != o.handle)) {   // that claim is gone
                    if (!o.started && !o.said && Calc::NoStartWorth(a_now - o.t0)) NoStartLine(id, o, a_now, v.ended ? v.ended : "replaced");
                    o = Order{};
                }
                if (!v.live || !v.handle) continue;
                if (!o.handle) {
                    o        = Order{};
                    o.handle = v.handle;
                    o.t0     = a_now;
                }
                o.client = static_cast<int>(v.client);
                if (v.ours) {
                    o.mode  = v.mode;
                    o.phase = v.phase;
                    if (v.notCarriedWhy) o.why = v.notCarriedWhy;
                    if (v.phase == kMovePhase_Travelling || v.phase == kMovePhase_Standing || v.phase == kMovePhase_Returning) {
                        if (o.said && !o.started) NoStartLine(id, o, a_now, "started-late");
                        o.started = true;
                    }
                }
                if (v.cannotStartWhy) o.why = v.cannotStartWhy;
                if (!o.started && !o.said && a_now - o.t0 >= kM.noStartMs) {
                    o.said = true;
                    NoStartLine(id, o, a_now, "still-waiting");
                }
            }
        }

        // ── [hit] ──
        void TakeHits() {
            std::vector<RawHit> raw;
            {
                std::lock_guard lk(g_sinkMx);
                raw.swap(g_raw);
            }
            for (const auto& r : raw) {
                FoeWatch::OnHit(r.cause, r.target, r.t, r.weapon || r.bash, r.blocked);
                FoeProbe::OnHit({ r.cause, r.target, r.t, r.weapon, r.melee, r.blocked, r.power, r.bash });
                if (!r.weapon && !r.bash) continue;   // a spell hit: no [hit] line
                const auto it = g_watch.find(r.target);
                if (it == g_watch.end()) continue;
                Watch& w = it->second;
                Hit    h;
                h.r           = r;
                h.tgtFollower = w.follower;
                auto* att = RE::TESForm::LookupByID<RE::Actor>(r.cause);
                auto* tgt = RE::TESForm::LookupByID<RE::Actor>(r.target);
                if (const auto a = g_watch.find(r.cause); a != g_watch.end()) h.attFollower = a->second.follower;
                if (att && tgt) h.dist = att->GetPosition().GetDistance(tgt->GetPosition());
                // before = the last frame's sample older than the hit; after = the first one taken since
                const Sample* before = w.cur.t < r.t ? &w.cur : w.have && w.prev.t < r.t ? &w.prev : nullptr;
                if (before) { h.sp0 = before->sp; h.hp0 = before->hp; }
                if (w.cur.t >= r.t) {
                    h.sp1 = w.cur.sp;
                    h.hp1 = w.cur.hp;
                    if (before) h.gap = w.cur.t - before->t;
                }
                h.stag   = w.cur.staggered;
                h.recoil = w.cur.recoil;
                if (r.melee) {
                    ++w.meleeHits;
                    if (r.blocked) ++w.meleeBlocked;
                }
                if (r.hd && (r.flags & static_cast<std::uint32_t>(RE::HitData::Flag::kDisarm)) != 0) w.disarmAt = r.t;
                g_hits.push_back(h);
            }
        }
        void WriteHits(double a_now) {
            std::erase_if(g_hits, [&](const Hit& h) {
                if (a_now - h.r.t < kM.hitSettleMs) return false;
                const auto    it = g_watch.find(h.r.target);
                const Sample  s  = it == g_watch.end() ? Sample{} : it->second.cur;
                const auto    hd = h.r.hd ? std::format("pct={:.2f} phys={:.1f} stg={:.2f} flags={:#x}", h.r.pct, h.r.phys, h.r.stg, h.r.flags)
                                          : std::string("none");
                Emit("[hit] t={:.0f} att={:08X} {} tgt={:08X} {} blocked={} power={} bash={} ranged={} weapon={:08X} dist={:.0f} sp={:.0f}>{:.0f} "
                     "hp={:.0f}>{:.0f} gap={:.0f} stag={} recoil={} after={:.0f} stag={} recoil={} guard={} hd[{}]",
                     h.r.t, h.r.cause, h.attFollower ? "follower" : "other", h.r.target, h.tgtFollower ? "follower" : "foe", h.r.blocked ? 1 : 0,
                     h.r.power ? 1 : 0, h.r.bash ? 1 : 0, h.r.melee ? 0 : 1, h.r.source, h.dist, h.sp0, h.sp1, h.hp0, h.hp1, h.gap, h.stag ? 1 : 0,
                     h.recoil, a_now - h.r.t, s.staggered ? 1 : 0, s.recoil, s.blocking ? 1 : 0, hd);
                return true;
            });
        }

        // ── [foe-cover] ── (the foe is measured, never steered: marth 2026-12-23, real-cover-plan.md ruling 2)
        struct Cover {
            double       nextAt = 0.0;
            bool         have = false, on = false, pushedSince = false;
            RE::FormID   foe = 0;
            RE::NiPoint3 eye{}, foeAt{}, myAt{};
            float        foeHeight = 120.0f;
            // the episode
            double       t0 = 0.0;
            bool         full = false;
            unsigned     anyMask = 0, allMask = 0;   // heights hidden at any / at every sample of the episode
            const char*  by = "?";
            float        foeMoved = 0.0f, myMoved = 0.0f;
            std::uint32_t layer = 0;
            // the fight
            int                feet = 0, torso = 0, head = 0, low = 0;   // samples with that height hidden; low = hidden, not the torso
            int                samples = 0, covered = 0, partial = 0, byFoe = 0, byMe = 0, byBoth = 0, byPush = 0, byUnknown = 0;
            std::vector<float> durations;
        };
        std::unordered_map<RE::FormID, Cover> g_cover;   // main thread, by follower
        std::size_t g_coverTurn = 0;

        void EndEpisode(RE::FormID a_id, Cover& c, double a_now, const char* a_why) {
            if (!c.on) return;
            c.on = false;
            c.durations.push_back(static_cast<float>(a_now - c.t0));
            Emit("[foe-cover] {:08X} foe={:08X} t={:.0f} ms={:.0f} full={} hidden={} always={} by={} foeMoved={:.0f} followerMoved={:.0f} layer={} end={}",
                 a_id, c.foe, c.t0, a_now - c.t0, c.full ? 1 : 0, Calc::HeightNames(c.anyMask), Calc::HeightNames(c.allMask), c.by, c.foeMoved,
                 c.myMoved, c.layer, a_why);
        }
        // Mask of the three heights of the foe's standing body a wall stops, seen from a_eye.
        unsigned Blocked(RE::bhkWorld& a_world, const RE::NiPoint3& a_eye, const RE::NiPoint3& a_foe, float a_h, std::uint32_t a_filter,
                         std::uint32_t* a_layer = nullptr) {
            unsigned    mask = 0;
            const float z[3] = { 16.0f, a_h * 0.55f, a_h * 0.90f };
            for (int i = 0; i < 3; ++i) {
                const auto hit = Sightline::SolidRayNow(a_world, a_eye, { a_foe.x, a_foe.y, a_foe.z + z[i] }, a_filter);
                if (!hit.blocked) continue;
                mask |= 1u << i;
                if (a_layer) *a_layer = hit.layer;
            }
            return mask;
        }
        void CoverSample(RE::FormID a_id, double a_now) {
            auto& c = g_cover[a_id];
            const auto it = g_watch.find(a_id);
            if (it == g_watch.end() || a_now < c.nextAt) return;
            c.nextAt = a_now + kM.coverEveryMs;
            auto* me  = RE::TESForm::LookupByID<RE::Actor>(a_id);
            auto* foe = it->second.cur.target ? RE::TESForm::LookupByID<RE::Actor>(it->second.cur.target) : nullptr;
            auto* cell  = me ? me->GetParentCell() : nullptr;
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            if (!world || !it->second.cur.combat || !foe || foe->IsDead() || !foe->Is3DLoaded()) {
                EndEpisode(a_id, c, a_now, "no-fight");
                c.have = false;
                return;
            }
            if (foe->GetFormID() != c.foe) {
                EndEpisode(a_id, c, a_now, "other-foe");
                c.foe  = foe->GetFormID();
                c.have = false;
            }
            RE::NiPoint3 eye{}, dir{};
            me->GetEyeVector(eye, dir, false);
            float h = foe->GetHeight();
            if (!(h > 1.0f)) h = 120.0f;
            const auto at = foe->GetPosition(), mine = me->GetPosition();
            const auto filter = Sightline::PointRayFilter(me);
            std::uint32_t layer = 0;
            const unsigned mask = Blocked(*world, eye, at, h, filter, &layer);
            ++c.samples;
            const bool behind = Calc::BehindCover(mask);
            c.feet += (mask & Calc::kHidFeet) ? 1 : 0;
            c.torso += (mask & Calc::kHidTorso) ? 1 : 0;
            c.head += (mask & Calc::kHidHead) ? 1 : 0;
            if (mask == 7u) ++c.covered;
            else if (behind) ++c.partial;
            else if (mask) ++c.low;
            const auto fw = g_watch.find(c.foe);
            const bool pushed = fw != g_watch.end() && (fw->second.cur.staggered || fw->second.cur.knock != 0);
            c.pushedSince = c.pushedSince || pushed;
            if (behind && !c.on) {
                c.on   = true;
                c.t0   = a_now;
                c.full = false;
                c.anyMask = 0;
                c.allMask = 7u;
                c.layer = layer;
                c.by    = "unknown";   // already behind something at the first sample
                c.foeMoved = c.myMoved = 0.0f;
                if (c.have) {
                    c.foeMoved = at.GetDistance(c.foeAt);
                    c.myMoved  = mine.GetDistance(c.myAt);
                    // Where the follower WAS, is the foe now hidden (the foe's doing)? Where the foe WAS, is he hidden from the
                    // follower NOW (the follower's doing)?
                    const bool foeDid = c.foeMoved >= kM.coverMoved && Calc::BehindCover(Blocked(*world, c.eye, at, h, filter));
                    const bool meDid  = c.myMoved >= kM.coverMoved && Calc::BehindCover(Blocked(*world, eye, c.foeAt, c.foeHeight, filter));
                    c.by = c.pushedSince && c.foeMoved >= kM.coverMoved ? "pushed"
                           : foeDid && meDid                            ? "both"
                           : foeDid                                     ? "foe"
                           : meDid                                      ? "follower"
                           : c.foeMoved < kM.coverMoved && c.myMoved < kM.coverMoved ? "unknown"   // neither moved: a pose
                                                                        : "both";   // neither alone hides him: it took both
                }
                ++(std::string_view(c.by) == "foe" ? c.byFoe : std::string_view(c.by) == "follower" ? c.byMe
                   : std::string_view(c.by) == "both" ? c.byBoth : std::string_view(c.by) == "pushed" ? c.byPush : c.byUnknown);
            }
            if (mask == 7u) c.full = true;
            if (behind) {
                c.anyMask |= mask;
                c.allMask &= mask;
            } else EndEpisode(a_id, c, a_now, "in-sight");
            c.have = true;
            c.eye = eye;
            c.foeAt = at;
            c.myAt = mine;
            c.foeHeight = h;
            c.pushedSince = pushed;
        }

        // ── the fight's end ──
        void FightLines(RE::FormID a_id, Watch& w, double a_now) {
            Emit("[own-guard] {:08X} fight {} meleeHitsMet={} blocked={} guards={} held={:.0f}", a_id, Who(w), w.meleeHits, w.meleeBlocked,
                 w.guards, w.guardMs);
            w.meleeHits = w.meleeBlocked = w.guards = 0;
            w.guardMs = 0.0;
            const auto it = g_cover.find(a_id);
            if (it == g_cover.end()) return;
            Cover& c = it->second;
            EndEpisode(a_id, c, a_now, "fight-over");
            if (c.samples) {
                const auto s = Calc::SpreadOf(c.durations);
                Emit("[foe-cover] {:08X} fight samples={} full={} partial={} low={} hidden feet={} torso={} head={} episodes={} ms mean={:.0f} "
                     "min={:.0f} med={:.0f} p90={:.0f} max={:.0f} by foe={} follower={} both={} pushed={} unknown={}",
                     a_id, c.samples, c.covered, c.partial, c.low, c.feet, c.torso, c.head, s.n, s.mean, s.min, s.med, s.p90, s.max, c.byFoe,
                     c.byMe, c.byBoth, c.byPush, c.byUnknown);
            }
            g_cover.erase(it);
        }

        // ── the idle player ──
        std::atomic<bool> g_session{ false };
        int               g_topUps = 0;    // main thread
        void TopUpPlayer() {
            if (!g_session.load()) return;
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (!pc || pc->IsDead() || !pc->Is3DLoaded()) return;
            auto* avo = pc->AsActorValueOwner();
            if (!avo) return;
            const float health = avo->GetActorValue(RE::ActorValue::kHealth);
            const float max    = avo->GetPermanentActorValue(RE::ActorValue::kHealth) +
                                 pc->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealth);
            if (!Calc::NeedsTopUp(health, max)) return;
            const float lost = -pc->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth);
            if (lost <= 0.0f) return;
            avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, lost);
            spdlog::info("[session] player topped up #{}: health {:.0f} of {:.0f}, restored {:.0f}", ++g_topUps, health, max, lost);
        }

        // ── the frame ──
        std::uint64_t      g_epoch = 0;          // main thread
        std::atomic<bool>  g_running{ false };
        std::atomic<std::uint32_t> g_clearGen{ 0 };
        double             g_orderAt = 0.0, g_beatAt = 0.0;

        Calc::Faults g_faults;   // main thread
        void SampleFrame() {
            const double now = NowMs();
            const auto   snap = Followers::ActiveSnapshot();
            const std::vector<RE::FormID> party = snap ? *snap : std::vector<RE::FormID>{};
            const auto touch = [&](RE::FormID id, bool a_follower) -> RE::Actor* {
                auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
                if (!a || !a->Is3DLoaded()) return nullptr;
                auto& w    = g_watch[id];
                w.follower = w.follower || a_follower;
                w.wantedAt = now;
                return a;
            };
            for (const RE::FormID id : party)
                if (auto* a = touch(id, true))
                    if (const auto t = a->GetActorRuntimeData().currentCombatTarget.get(); t && !a->IsDead()) touch(t->GetFormID(), false);
            const auto foes = FoeWatch::Foes();   // foe.watch: every foe of the run, fought or not
            for (const RE::FormID id : foes) touch(id, false);
            for (const RE::FormID id : FoeProbe::Foes()) touch(id, false);   // foe.probe: the steered foe
            for (auto& [id, w] : g_watch) {
                auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
                if (!a || !a->Is3DLoaded() || a->IsDead() || now - w.wantedAt > kM.targetKeepMs) continue;
                const bool had = w.cur.t > 0.0 && now - w.cur.t < 1000.0;
                w.prev = w.cur;
                w.cur  = Read(a, now);
                w.have = had;
                Guard(a, id, w);
                Pushes(id, w);
                if (w.follower) Weapons(a, id, w);
            }
            TakeHits();
            FoeWatch::Sample(now);
            FoeProbe::Sample(now);
            WriteHits(now);
            {
                std::lock_guard lk(g_sinkMx);
                g_wanted.clear();
                for (const auto& [id, w] : g_watch) g_wanted.insert(id);
                if (!foes.empty()) g_wanted.insert(0x14);   // the player as a target: foe.watch counts who was struck
                else g_magicAt.clear();
            }
            if (now >= g_orderAt) {
                g_orderAt = now + kM.orderEveryMs;
                Orders(party, now);
            }
            if (!party.empty()) CoverSample(party[g_coverTurn++ % party.size()], now);
            for (auto& [id, w] : g_watch) {
                if (w.cur.combat && now - w.cur.t < 100.0) {
                    w.combatAt = now;
                    w.fighting = true;
                } else if (w.fighting && now - w.combatAt > kM.fightEndMs) {
                    w.fighting = false;
                    FightLines(id, w, now);
                }
            }
            std::erase_if(g_watch, [&](const auto& kv) { return !kv.second.fighting && now - kv.second.wantedAt > kM.targetKeepMs; });
            if (now >= g_beatAt) {
                g_beatAt = now + kM.beatMs;
                spdlog::info("[measure] t={:.0f} watching={} lines={} dropped={} (+{}) budget={:.0f}/s", now, g_watch.size(), g_lines,
                             g_budget.dropped, g_budget.dropped - g_droppedSaid, g_budget.perSec);
                g_droppedSaid = g_budget.dropped;
            }
        }

        void Frame(std::uint64_t a_epoch) {
            if (a_epoch != g_epoch) return;
            MainThread::Post([a_epoch]() { Frame(a_epoch); });   // FIRST: nothing below can end the chain
            if (auto* ui = RE::UI::GetSingleton(); ui && ui->GameIsPaused()) return;
            TopUpPlayer();   // before the sampler, and it goes on when the sampler has stopped
            if (Calc::Stopped(g_faults)) return;
            const auto fault = [](const char* a_what) {
                const bool stop = Calc::Faulted(g_faults);
                if (g_faults.total <= 20 || stop)
                    spdlog::error("[measure] the sampler threw ({} in a row, {} in all): {}{}", g_faults.row, g_faults.total, a_what,
                                  stop ? "; measuring STOPPED for this load" : "");
            };
            try {
                SampleFrame();
                Calc::Sampled(g_faults);
            } catch (const std::exception& e) {
                fault(e.what());
            } catch (...) {
                fault("not a std::exception");
            }
        }
    }

    void Tick() {
        PublishCasting();
        const auto gen = MainThread::ClearGeneration();
        if (g_running.load() && g_clearGen.load() == gen) return;
        g_running.store(true);
        g_clearGen.store(gen);
        MainThread::Post([]() {
            const auto e = ++g_epoch;   // one frame chain only: an older one ends at its next step
            spdlog::info("[measure] sampler started: [hit] [own-guard] [push] [weapon-out] [no-start] [foe-cover] (passive, dev build)");
            Frame(e);
        });
    }

    void SessionOn() { g_session.store(true); }

    void Clear() {
        g_session.store(false);
        g_topUps = 0;
        ++g_epoch;
        g_running.store(false);
        g_watch.clear();
        g_hits.clear();
        g_cover.clear();
        g_orderWatch.clear();
        g_orderAt = g_beatAt = 0.0;
        g_faults  = {};
        for (auto& c : g_casting) c.store(0);
        std::lock_guard lk(g_sinkMx);
        g_raw.clear();
        g_wanted.clear();
        g_landed.clear();
        g_magicAt.clear();
    }

    std::uint32_t LandedHits(RE::FormID a_follower) {
        std::lock_guard lk(g_sinkMx);
        const auto it = g_landed.find(a_follower);
        return it == g_landed.end() ? 0u : it->second.n;
    }

    void RegisterSink() {
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) holder->AddEventSink<RE::TESHitEvent>(HitSink::GetSingleton());
    }
}
