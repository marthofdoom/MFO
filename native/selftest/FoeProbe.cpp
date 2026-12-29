// foe.probe's script and sampler (dev builds only; FoeProbe.h). A run: ONE spawned foe, one follower. The script asks Harbinger for the foe's
// guard, power attack, pin or standing spot; the sampler writes what each of the two then does and what every hit costs.
//
// STEERING: only through apmf/DevFoe.cpp (Harbinger claims), only the run's own spawn. The follower's guard (pinned probe) is his own gambit
// row, his stand (range probes) his own strict order: both from the test on the worker (TestsFoeProbe.cpp). The one engine write here is the foe's stamina, filled up before each of his guards, so that every guard starts alike.
// CLAIMS: Leave() / End() / OnSave() / Clear() are the ways out and each releases everything (DevFoeReleaseAll) before anything else.
// THREADS: all state here is MAIN THREAD, but g_progress and g_stands (g_pmx, leaf) and the atomics.
// TO ADD A PROBE: FoeProbeCalc.h kProbes, then a Drive* here. TO ADD A LINE: Emit(), and its format in Docs/SELFTEST.md section 17.
#include "selftest/FoeProbe.h"
#include "selftest/FoeProbeCalc.h"
#include "selftest/FoeWatch.h"
#include "selftest/MeasureStats.h"
#include "selftest/StrictJudge.h"   // AngleOff
#include "apmf/APMFBridge.h"        // MoveOrderStands
#include "apmf/DevFoe.h"
#include "CombatSense.h"            // BodyRadius
#include "MainThread.h"
#include "Sightline.h"              // PointSeenNow

#include <atomic>
#include <mutex>
#include <optional>

namespace MFO::SelfTest::FoeProbe {

    namespace {
        using namespace Steer;
        namespace Br = APMFBridge;

        // ── the lines ──
        Calc::LineBudget g_budget{ 25.0f, 100.0f, 100.0f };
        double           g_now = 0.0, g_lastOn = -1.0e9;
        constexpr double kTagTailMs = 6000.0;   // Measure.cpp's lines on this fight come up to its fight end (3 s) late
        template <class... A>
        void Emit(std::format_string<A...> a_fmt, A&&... a_args) {
            if (g_budget.Take(g_now / 1000.0)) spdlog::info("{} steered=1", std::format(a_fmt, std::forward<A>(a_args)...));
        }

        // ── small reads ──
        RE::Actor* ActorOf(RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::Actor>(a_id) : nullptr; }
        float Av(RE::Actor* a, RE::ActorValue a_av) {
            auto* o = a->AsActorValueOwner();
            return o ? o->GetActorValue(a_av) : -1.0f;
        }
        const char* NameOf(RE::TESForm* a_f) {
            const char* n = a_f ? a_f->GetName() : nullptr;
            return n && *n ? n : "?";
        }
        RE::TESObjectWEAP* WeaponOf(RE::Actor* a) {
            auto* o = a->GetEquippedObject(false);
            return o ? o->As<RE::TESObjectWEAP>() : nullptr;
        }
        bool ShieldOn(RE::Actor* a) {
            auto* o  = a->GetEquippedObject(true);
            auto* ar = o ? o->As<RE::TESObjectARMO>() : nullptr;
            return ar && ar->IsShield();
        }
        RE::FormID SpaceOf(RE::Actor* a) {   // the interior cell, or outdoors the worldspace
            auto* cell = a->GetParentCell();
            if (cell && cell->IsInteriorCell()) return cell->GetFormID();
            auto* ws = a->GetWorldspace();
            return ws ? ws->GetFormID() : 0;
        }

        // ── one of the two, one frame ──
        struct Look {
            Body         b;
            RE::NiPoint3 pos{};
            float        heading = 0.0f, hp = -1.0f, sp = -1.0f, mp = -1.0f;
            bool         stag = false;
            int          recoil = 0, casts = 0;   // casts: hands in the engine's Casting state
            RE::FormID   on = 0;                  // whom he fights now
        };
        Look LookAt(RE::Actor* a, RE::Actor* a_other) {
            using S = RE::MagicCaster::State;
            Look l;
            l.b.t     = g_now;
            l.pos     = a->GetPosition();
            l.heading = a->GetAngleZ();
            l.hp      = Av(a, RE::ActorValue::kHealth);
            l.sp      = Av(a, RE::ActorValue::kStamina);
            l.mp      = Av(a, RE::ActorValue::kMagicka);
            l.b.guard = a->IsBlocking();
            if (const auto tp = a->GetActorRuntimeData().currentCombatTarget.get()) l.on = tp->GetFormID();
            l.b.dist  = a_other ? l.pos.GetDistance(a_other->GetPosition()) : -1.0f;
            if (const auto* as = a->AsActorState()) {
                l.b.attack = static_cast<int>(as->GetAttackState());
                l.stag     = as->actorState2.staggered != 0 || as->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal;
                l.recoil   = static_cast<int>(as->actorState2.recoil);
            }
            if (Foe::Busy(l.b.attack)) {
                auto* proc = a->GetActorRuntimeData().currentProcess;
                if (auto* high = proc ? proc->high : nullptr)
                    if (const RE::NiPointer<RE::BGSAttackData> ad = high->attackData) {
                        l.b.power = ad->data.flags.any(RE::AttackData::AttackFlag::kPowerAttack);
                        l.b.bash  = ad->data.flags.any(RE::AttackData::AttackFlag::kBashAttack);
                    }
            }
            for (int i = 0; i < 3; ++i) {
                const auto* mc = a->GetMagicCaster(static_cast<RE::MagicSystem::CastingSource>(i));
                const auto  st = mc && mc->currentSpell ? mc->state.get() : S::kNone;
                l.b.casting    = l.b.casting || (st != S::kNone && st != S::kUnk08 && st != S::kUnk09);
                l.casts += st == S::kCasting ? 1 : 0;
            }
            return l;
        }

        // ── the run ──
        struct PendingHit { HitIn h; Look att0, tgt0, tgt1; bool have1 = false, foeAttacks = false, attStag = false, tgtStag = false; int attRecoil = 0, tgtRecoil = 0; float tgtSpMin = 0.0f, attSpMin = 0.0f; };
        struct BlowNow {   // the foe's running blow, until 400 ms after it
            bool     on = false, busy = false, power = false, bash = false, onHim = false;   // onHim: at the follower, not at somebody else
            double   t0 = 0.0, hit = -1.0, end = -1.0;
            int      cue = 0, held = kNeither, landed = 0, blocked = 0;
            float    d0 = 0.0f, face = 0.0f;
            Reaction react;
        };
        struct GuardNow { bool on = false, onHim = false; double t0 = 0.0; float sp0 = 0.0f, folSp0 = 0.0f, spMin = 0.0f; int hits = 0, blocked = 0, others = 0; Reaction react; };
        struct HeldSum { double ms = 0.0, onHim = 0.0, reach = 0.0, face = 0.0; int starts = 0, power = 0, bash = 0; };
        struct Spell { int shots = 0, casts = 0, melee = 0; std::vector<float> gaps, holds; double lastAt = -1.0, first = -1.0, bowMs = 0.0, ms = 0.0, d = 0.0; };
        struct RangeNow {
            int                   at = -1;   // index in kRanges
            bool                  searching = false, walking = false, on = false;
            std::vector<RE::NiPoint3> spots;
            std::size_t           next = 0;
            RE::NiPoint3          spot{};
            double                t0 = 0.0, there = -1.0, drawAt = -1.0;
            std::string           nav, state;
            RE::FormID            weapon = 0;         // the foe's, as of the last frame: the line is also written when he is gone or a load is on
            int                   type = -1;
            bool                  folStands = true;   // the follower's order stood in every frame that counts
            Spell                 s;
        };
        struct Run {
            std::uint32_t token = 0;
            const Row*    row = nullptr;
            RE::FormID    foe = 0, follower = 0, space = 0;
            double        t0 = -1.0, contactAt = -1.0, lastT = 0.0, foughtAt = -1.0, pinAt = -1.0;
            bool          said = false, loaded = false, held = false, done = false;
            int           pins = 0, stood = 0;
            std::string   skip;
            Look          foeLook, folLook;     // the last frame's
            bool          have = false;
            Cues          cues;
            std::uint32_t move = 0;             // the last ask's handle
            const char*   refusal = "none";     // the last refusal's reason
            int           cueN = 0, cueWait = 0;
            double        cueWaitAt = -1.0e9;
            BlowNow       blow;
            GuardNow      guard;
            HeldSum       heldBy[kHelds];
            RangeNow      range;
            std::vector<PendingHit> hits;
            int           blows = 0, guardHits = 0;
        };
        std::optional<Run> g_run;
        std::atomic<bool>  g_saved{ false }, g_on{ false };
        std::mutex         g_pmx;   // LEAF
        Progress           g_progress;
        std::uint32_t      g_stands = 0;   // the run whose follower stands under his order

        std::string Did(const Reaction& r) {
            return std::format("had={} first={} after={:.0f} n[swing={} power={} bash={} guard={} away={} cast={} shoot={}]", kDoName[r.began], kDoName[r.first], r.delay,
                               r.n[kSwing], r.n[kPower], r.n[kBash], r.n[kRaise], r.n[kAway], r.n[kCast], r.n[kShoot]);
        }
        float Facing(const Look& a_who, const Look& a_to) { return Judge::AngleOff(a_who.heading, a_to.pos.x - a_who.pos.x, a_to.pos.y - a_who.pos.y); }

        void SayFoe(Run& r, RE::Actor* a, RE::Actor* a_fol) {
            r.said     = true;
            auto* base = a->GetActorBase();
            auto* cc   = a->GetActorRuntimeData().combatController;
            auto* st   = cc && cc->combatStyle ? cc->combatStyle : base ? base->GetCombatStyle() : nullptr;
            auto *w = WeaponOf(a), *fw = WeaponOf(a_fol);
            Emit("[probe-foe] run={} foe={:08X} '{}' base={:08X} level={} style={:08X} off={:g} def={:g} powBlock={:g} bash={:g} bashAttack={:g} weapon={:08X} type={} "
                 "shield={} sp={:.0f} mp={:.0f} follower={:08X} folWeapon={:08X} folType={} folShield={} folSp={:.0f} folIaus={}",
                 r.token, r.foe, NameOf(a), base ? base->GetFormID() : 0u, a->GetLevel(), st ? st->GetFormID() : 0u, st ? st->generalData.offensiveMult : -1.0f,
                 st ? st->generalData.defensiveMult : -1.0f, st ? st->meleeData.powerAttackBlockingMult : -1.0f, st ? st->meleeData.bashMult : -1.0f,
                 st ? st->meleeData.bashAttackMult : -1.0f, w ? w->GetFormID() : 0u, w ? static_cast<int>(w->GetWeaponType()) : -1, ShieldOn(a) ? 1 : 0,
                 Av(a, RE::ActorValue::kStamina), Av(a, RE::ActorValue::kMagicka), r.follower, fw ? fw->GetFormID() : 0u,
                 fw ? static_cast<int>(fw->GetWeaponType()) : -1, ShieldOn(a_fol) ? 1 : 0, Av(a_fol, RE::ActorValue::kStamina),
                 IausCombatOverride(r.follower).value_or(false) ? 1 : 0);
        }

        // ── [probe-hit] ── what a weapon hit between the two cost each side
        void Hits(Run& r) {
            std::erase_if(r.hits, [&](PendingHit& p) {
                const bool  foeHits = p.h.by == r.foe;
                const Look &att = foeHits ? r.foeLook : r.folLook, &tgt = foeHits ? r.folLook : r.foeLook;
                if (!p.have1) { p.have1 = true; p.tgt1 = tgt; p.tgtSpMin = tgt.sp; p.attSpMin = att.sp; }
                p.tgtSpMin = std::min(p.tgtSpMin, tgt.sp);
                p.attSpMin = std::min(p.attSpMin, att.sp);
                p.attStag |= att.stag;
                p.tgtStag |= tgt.stag;
                p.attRecoil = std::max(p.attRecoil, att.recoil);
                p.tgtRecoil = std::max(p.tgtRecoil, tgt.recoil);
                if (g_now - p.h.t < kTune.hitTailMs) return false;
                Emit("[probe-hit] run={} t={:.0f} by={} melee={} blocked={} power={} bash={} guard={}>{} d={:.0f} tgt[sp={:.0f}>{:.0f} spMin={:.0f} hp={:.0f}>{:.0f} "
                     "stag={} recoil={}] att[sp={:.0f}>{:.0f} spMin={:.0f} stag={} recoil={}]",
                     r.token, p.h.t, foeHits ? "foe" : "follower", p.h.melee ? 1 : 0, p.h.blocked ? 1 : 0, p.h.power ? 1 : 0, p.h.bash ? 1 : 0, p.tgt0.b.guard ? 1 : 0,
                     tgt.b.guard ? 1 : 0, p.tgt0.b.dist, p.tgt0.sp, p.tgt1.sp, p.tgtSpMin, p.tgt0.hp, p.tgt1.hp, p.tgtStag ? 1 : 0, p.tgtRecoil, p.att0.sp, att.sp,
                     p.attSpMin, p.attStag ? 1 : 0, p.attRecoil);
                return true;
            });
        }

        // ── [probe-blow] ── every attack of the foe: the follower's reaction between its first frame and its hit frame, and how it landed
        void BlowLine(Run& r) {
            auto& b = r.blow;
            if (!b.on) return;
            b.react.Close();
            ++r.blows;
            if (b.onHim) {   // C: once a blow, when its kind is known; one at somebody else says nothing about him
                auto& h = r.heldBy[b.held];
                ++h.starts;
                h.power += b.power && !b.bash ? 1 : 0;
                h.bash += b.bash ? 1 : 0;
            }
            Emit("[probe-blow] run={} n={} cue={} onHim={} t={:.0f} kind={} hit={:.0f} end={:.0f} d={:.0f} folWas={} folFacing={:.0f} landed={} blocked={} | {}", r.token, r.blows, b.cue, b.onHim ? 1 : 0, b.t0,
                 b.bash ? "bash" : b.power ? "power" : "melee", b.hit < 0.0 ? -1.0 : b.hit - b.t0, b.end < 0.0 ? -1.0 : b.end - b.t0, b.d0, kHeldName[b.held], b.face,
                 b.landed, b.blocked, Did(b.react));
            b = BlowNow{};
        }
        void Blows(Run& r) {
            auto&      b     = r.blow;
            const int  now   = r.foeLook.b.attack;
            const bool melee = Foe::Busy(now) && now < 8;
            const bool anew  = melee && (!b.busy || (Foe::IsStart(now) && b.hit >= 0.0));   // the second: a chained blow
            if (anew) {
                if (b.busy) b.end = g_now;
                BlowLine(r);
                b.on    = b.busy = true;
                b.t0    = g_now;
                b.onHim = r.foeLook.on == r.follower;
                b.d0    = r.foeLook.b.dist;
                b.held  = HeldOf(r.folLook.b.guard, r.folLook.b.attack);
                b.face  = Facing(r.folLook, r.foeLook);
                b.cue   = g_now - r.cueWaitAt < 300.0 ? r.cueWait : 0;
                r.cueWaitAt = -1.0e9;
                b.react.Open(r.folLook.b);
            }
            if (!b.on) return;
            if (melee) {
                b.power = b.power || r.foeLook.b.power;
                b.bash  = b.bash || r.foeLook.b.bash || now == 6;
            } else if (b.busy) {
                b.busy = false;
                b.end  = g_now;
                b.react.Close();
            }
            if (b.busy && !anew) b.react.Feed(r.folLook.b);
            if (b.busy && b.hit < 0.0 && (Foe::IsHit(now) || Foe::IsAfter(now))) {
                b.hit = g_now;
                b.react.Close();
            }
            if (!b.busy && g_now - b.end >= kTune.hitTailMs) BlowLine(r);
        }

        // ── [probe-guard] ── one held guard: the foe's (A) or the follower's (C)
        void GuardOn(Run& r, const Look& a_holder) {
            auto& g  = r.guard;
            g        = GuardNow{};
            g.on     = true;
            g.t0     = g_now;
            g.onHim  = r.foeLook.on == r.follower;
            g.sp0    = g.spMin = a_holder.sp;
            g.folSp0 = r.folLook.sp;
            g.react.Open(r.folLook.b);
        }
        void GuardOff(Run& r, bool a_foes, const char* a_why) {
            auto& g = r.guard;
            if (!g.on) return;
            g.react.Close();
            Emit("[probe-guard] run={} n={} holder={} onHim={} t={:.0f} ms={:.0f} end={} sp={:.0f}>{:.0f} spMin={:.0f} folSp={:.0f}>{:.0f} hits={} blocked={} byOthers={} | {}", r.token, r.cueN,
                 a_foes ? "foe" : "follower", g.onHim ? 1 : 0, g.t0, g_now - g.t0, a_why, g.sp0, a_foes ? r.foeLook.sp : r.folLook.sp, g.spMin, g.folSp0, r.folLook.sp, g.hits, g.blocked,
                 g.others, a_foes ? Did(g.react) : std::string("-"));
            g.on = false;
        }

        // Harbinger answered an ask with a refusal: for good (nothing of the run can work) or for now.
        void Refused(Run& r, const char* a_verb, const std::string& a_why, bool a_forGood) {
            Emit("[probe-claim] run={} t={:.0f} verb={} refused='{}' forGood={}", r.token, g_now, a_verb, a_why, a_forGood ? 1 : 0);
            if (a_forGood && !g_saved.load() && r.cues.Began() == 0 && r.stood == 0) r.skip = std::format("{}: {}", a_verb, a_why);
        }

        // ── the scripts ──
        // One cue clock for the guard and the power attack. a_ask files it and returns Harbinger's reason ("" = taken).
        template <class Ask>
        Act Cue(Run& r, const char* a_verb, bool a_may, bool a_until, Ask&& a_ask) {
            Seen seen = Seen::Nothing;
            const char* why = "none";
            if (r.move) {
                const auto m = Br::DevFoeMove(r.move);
                why  = m.why;
                seen = m.refused ? Seen::Refused : m.over ? Seen::Over : m.live ? (r.cues.On() && !a_until ? Seen::Over : Seen::Live) : Seen::Nothing;
                if (m.refused && !r.cues.On()) {
                    if (std::string_view(why) != r.refusal) Refused(r, a_verb, why, m.permanent);
                    r.refusal = why;
                    r.move    = 0;
                }
            }
            const Act act = r.cues.Feed(g_now, seen, a_may);
            if (act == Act::Ask) {
                r.move = 0;
                if (const auto no = a_ask(r.move); !no.empty()) Refused(r, a_verb, no, true);
            }
            if (act == Act::Began) { ++r.cueN; r.refusal = "none"; }
            if (act == Act::GiveUp) Emit("[probe-claim] run={} t={:.0f} verb={} gave-up last='{}'", r.token, g_now, a_verb, r.refusal);
            if (act == Act::Ended) { r.refusal = why; r.move = 0; }
            return act;
        }
        void DriveGuard(Run& r, RE::Actor* a_foe) {
            const Act act = Cue(r, "guard", r.foeLook.b.attack == 0, true, [&](std::uint32_t& a_h) {
                auto* avo = a_foe->AsActorValueOwner();   // each guard starts with full stamina
                if (const float lost = -a_foe->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kStamina); avo && lost > 0.0f) {
                    avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kStamina, lost);
                    Emit("[probe-claim] run={} t={:.0f} verb=refill sp+={:.0f}", r.token, g_now, lost);
                }
                return Br::DevFoeGuard(kTune.guardSec, a_h);
            });
            if (act == Act::Began) GuardOn(r, r.foeLook);
            if (act == Act::Ended) { GuardOff(r, true, r.refusal); Br::DevFoeLower(); }
            r.done = r.cues.Done();
        }
        void DrivePower(Run& r) {
            const bool close = r.foeLook.b.dist <= kTune.powerDist;
            const Act  act   = Cue(r, "power-attack", close && r.foeLook.b.attack == 0, Foe::Busy(r.foeLook.b.attack),
                                  [&](std::uint32_t& a_h) { return Br::DevFoePower(r.follower, a_h); });
            if (act == Act::Began) {
                if (r.blow.on && r.blow.busy && g_now - r.blow.t0 < 300.0) r.blow.cue = r.cueN;
                else { r.cueWait = r.cueN; r.cueWaitAt = g_now; }
            }
            r.done = r.cues.Done() && !r.blow.on;
        }
        void DrivePinned(Run& r) {
            // His guard is his own Block row's (TestsFoeProbe.cpp FixProbe); here it is only read.
            const bool up = r.folLook.b.guard;
            if (up && !r.guard.on) { ++r.cueN; GuardOn(r, r.folLook); }
            if (!up && r.guard.on) GuardOff(r, false, "lowered");
            r.done = g_now - r.contactAt >= kTune.pinnedSec * 1000.0;
        }

        // ── D: [probe-range], [probe-shot] ──
        void RangeLine(Run& r, const char* a_end) {   // reads no actor: a load ends runs too
            auto&       g    = r.range;
            auto&       s    = g.s;
            const auto  gap  = Calc::SpreadOf(s.gaps), hold = Calc::SpreadOf(s.holds);
            const float want = kRanges[g.at];
            Emit("[probe-range] run={} want={:.0f} d={:.0f} there={} walk={:.0f} sec={:.1f} state={} folStands={} weapon={:08X} type={} bow%={:.0f} shots={} casts={} melee={} first={:.0f} "
                 "gap[n={} min={:.0f} med={:.0f} p90={:.0f}] draw[n={} min={:.0f} med={:.0f} p90={:.0f}] mp={:.0f} end={}",
                 r.token, want, s.ms > 0.0 ? s.d / s.ms : -1.0, g.there >= 0.0 ? 1 : 0, g.there < 0.0 ? -1.0 : g.there - g.t0, s.ms / 1000.0, g.state,
                 g.folStands ? 1 : 0, g.weapon, g.type, s.ms > 0.0 ? 100.0 * s.bowMs / s.ms : 0.0, s.shots, s.casts, s.melee, s.first,
                 gap.n, gap.min, gap.med, gap.p90, hold.n, hold.min, hold.med, hold.p90, r.foeLook.mp, a_end);
            if (g.there >= 0.0) ++r.stood;
            g.on = false;
        }
        void NextRange(Run& r, RE::Actor* a_foe, RE::Actor* a_fol) {
            auto& g = r.range;
            const int at = g.at + 1;
            g    = RangeNow{};
            g.at = at;
            if (at >= static_cast<int>(std::size(kRanges))) { r.done = true; return; }
            // From where the FOE stands: he can walk to every point of the answer, and the search reaches farther out with each distance.
            const float want = kRanges[at];
            const auto  nav  = WalkPoints(a_foe, a_fol, want * 1.5f + 1200.0f, g.nav);
            std::vector<float> d;
            for (const auto& n : nav) d.push_back(n.p.GetDistance(r.folLook.pos));
            for (const int i : SpotsFor(d, want)) g.spots.push_back(nav[static_cast<std::size_t>(i)].p);
            g.searching = true;
        }
        void DriveRange(Run& r, RE::Actor* a_foe, RE::Actor* a_fol, double a_dt) {
            auto& g = r.range;
            if (!r.held) {   // the follower stands still first: the distance is from him. The test's step sends his order (worker).
                {
                    std::lock_guard lk(g_pmx);
                    r.held = g_stands == r.token;
                }
                if (r.held) NextRange(r, a_foe, a_fol);
                return;
            }
            if (g.searching) {   // the nearest to the asked distance the follower has a clear line to; a few rays a frame
                for (int k = 0; k < 4 && g.searching; ++k) {
                    if (g.next >= g.spots.size() || g.next >= 60) {
                        Emit("[probe-range] run={} want={:.0f} SKIPPED no spot: {} at that distance, {} without a clear line (navmesh: {})", r.token, kRanges[g.at], g.spots.size(),
                             g.next, g.nav);
                        NextRange(r, a_foe, a_fol);
                        return;
                    }
                    const auto p = g.spots[g.next++];
                    if (Sightline::PointSeenNow(a_fol, p, 128.0f) != Sightline::PointSight::Seen) continue;
                    g.searching = false;
                    g.on = g.walking = true;
                    g.spot = p;
                    g.t0   = g_now;
                    if (const auto no = Br::DevFoeStand(p, kTune.leash); !no.empty()) { Refused(r, "stand", no, true); NextRange(r, a_foe, a_fol); }
                }
                return;
            }
            if (!g.on) return;
            bool holding = false;
            g.state = Br::DevFoeStandState(holding);
            if (auto* w = WeaponOf(a_foe)) { g.weapon = w->GetFormID(); g.type = static_cast<int>(w->GetWeaponType()); }
            if (g.there < 0.0 && r.foeLook.pos.GetDistance(g.spot) <= kTune.thereDist) g.there = g_now;
            if (g.walking && (g.there >= 0.0 || g_now - g.t0 >= kTune.walkSec * 1000.0)) g.walking = false;
            if (!g.walking) {
                auto& s = g.s;
                s.ms += a_dt;
                s.d += r.foeLook.b.dist * a_dt;
                g.folStands = g.folStands && Br::MoveOrderStands(r.follower);
                if (StrictKit::HeldKind(a_foe) == 1) s.bowMs += a_dt;
            }
            if (g_now - g.t0 >= kTune.rangeSec * 1000.0) {
                RangeLine(r, "time");
                NextRange(r, a_foe, a_fol);
            }
        }
        void Shots(Run& r, const Look& a_was) {   // D, each frame: the releases and casts, walking there or standing
            auto& g = r.range;
            if (!g.on) return;
            const int  now = r.foeLook.b.attack, was = a_was.b.attack;
            const bool shot = StrictKit::IsBowRelease(now) && !StrictKit::IsBowRelease(was), cast = r.foeLook.casts > a_was.casts;
            if (Foe::Busy(now) && now >= 8 && !StrictKit::IsBowRelease(now) && !(Foe::Busy(was) && was >= 8 && !StrictKit::IsBowRelease(was))) g.drawAt = g_now;
            if (Foe::Busy(now) && now < 8 && !Foe::Busy(was) && !g.walking) ++g.s.melee;
            if (!shot && !cast) return;
            auto&        s    = g.s;
            const double hold = shot && g.drawAt >= 0.0 ? g_now - g.drawAt : -1.0, gap = s.lastAt < 0.0 ? -1.0 : g_now - s.lastAt;
            Emit("[probe-shot] run={} want={:.0f} t={:.0f} kind={} d={:.0f} draw={:.0f} gap={:.0f} walking={}", r.token, kRanges[g.at], g_now, shot ? "shot" : "cast", r.foeLook.b.dist,
                 hold, gap, g.walking ? 1 : 0);
            if (g.walking) return;
            ++(shot ? s.shots : s.casts);
            if (s.first < 0.0) s.first = g_now - (g.there >= 0.0 ? g.there : g.t0 + kTune.walkSec * 1000.0);
            if (gap >= 0.0) s.gaps.push_back(static_cast<float>(gap));
            if (hold >= 0.0) s.holds.push_back(static_cast<float>(hold));
            s.lastAt = g_now;
        }

        // ── the pin ── asked once he fights; an ended one is asked again (kTune.pins times at most)
        void Pin(Run& r) {
            std::uint32_t end = 0;
            if (r.pins > 0 && Br::DevFoePinLive(end)) return;
            if (r.pins > 0 && end == 0 && g_now - r.pinAt < 1000.0) return;   // just asked: live a frame later
            if (r.pins > kTune.pins) return;
            if (r.pins > 0) Emit("[probe-claim] run={} t={:.0f} verb=pin ended={} again={}", r.token, g_now, end, r.pins < kTune.pins ? 1 : 0);
            if (r.pins++ >= kTune.pins) return;
            r.pinAt = g_now;
            if (const auto no = Br::DevFoePin(r.follower); !no.empty()) Refused(r, "pin", no, true);
        }

        void Publish(const Run& r, Exit a_exit) {
            double guarded = r.heldBy[kGuarding].reach / 1000.0;
            Progress p;
            p.token   = r.token;
            p.t       = r.t0 < 0.0 ? 0.0f : static_cast<float>((g_now - r.t0) / 1000.0);
            p.over    = a_exit != Exit::None;
            p.fights  = r.foughtAt >= 0.0 && g_now - r.foughtAt < 1000.0;
            p.skip    = r.skip;
            p.counted = r.skip.empty() && Whole(a_exit) && Counts(r.row->what, r.cues.Began(), static_cast<float>(guarded), r.stood);
            p.stillborn = a_exit == Exit::FoeDead && Foe::Stillborn(g_now - r.t0, r.guardHits > 0 || r.contactAt >= 0.0);
            p.text    = std::format("{}: way out {}, {:.0f} s, {} cue(s) began, {} given up, {} blow(s) of the foe, {:.0f} s in his reach under a guard, {} distance(s) stood", r.row->text,
                                    kExitName[static_cast<std::size_t>(a_exit)], p.t, r.cues.Began(), r.cues.Lost(), r.blows, guarded, r.stood);
            std::lock_guard lk(g_pmx);
            g_progress = std::move(p);
        }

        // THE ONE END of a run on the main thread: the claims first, then the open lines.
        void Leave(Exit a_exit, const std::string& a_why) {
            const auto released = Br::DevFoeReleaseAll(kExitName[static_cast<std::size_t>(a_exit)]);
            if (!g_run) return;
            Run& r = *g_run;
            GuardOff(r, r.row->what == What::Guard, kExitName[static_cast<std::size_t>(a_exit)]);
            if (r.range.on) RangeLine(r, kExitName[static_cast<std::size_t>(a_exit)]);
            BlowLine(r);
            if (r.row->what == What::Pinned)
                for (int i = 0; i < kHelds; ++i) {
                    const auto& h = r.heldBy[i];
                    Emit("[probe-pin] run={} follower={} sec={:.1f} onHim={:.1f} inReach={:.1f} foeAttacks={} power={} bash={} facing={:.0f}", r.token, kHeldName[i], h.ms / 1000.0, h.onHim / 1000.0, h.reach / 1000.0,
                         h.starts, h.power, h.bash, h.reach > 0.0 ? h.face / h.reach : -1.0);
                }
            Publish(r, a_exit);
            spdlog::info("[probe-run] end run={} test={} t={:.0f} sec={:.1f} exit={} contact={:.1f} cues={} lost={} blows={} stood={} released={} skip='{}' | {} steered=1", r.token, r.row->id,
                         g_now, r.t0 < 0.0 ? 0.0 : (g_now - r.t0) / 1000.0, kExitName[static_cast<std::size_t>(a_exit)],
                         r.contactAt < 0.0 ? -1.0 : (r.contactAt - r.t0) / 1000.0, r.cues.Began(), r.cues.Lost(), r.blows, r.stood, released, r.skip, a_why);
            g_run.reset();
            g_on.store(false);
        }
    }

    void Begin(std::uint32_t a_token, const std::string& a_testId, RE::FormID a_follower, RE::FormID a_foe) {
        Leave(Exit::Stopped, "another run began");
        const auto* row = RowOf(a_testId);
        if (!row) return;
        g_saved.store(false);
        g_run.emplace();
        Run& r     = *g_run;
        r.token    = a_token;
        r.row      = row;
        r.foe      = a_foe;
        r.follower = a_follower;
        g_on.store(true);
        auto* fol  = ActorOf(a_follower);
        r.space    = fol ? SpaceOf(fol) : 0;
        const auto ms = [](float s) { return static_cast<double>(s) * 1000.0; };
        switch (row->what) {
        case What::Guard:  r.cues = Cues(kTune.guards, { .restMs = ms(kTune.restSec), .longestMs = ms(kTune.guardSec) + 2000.0 }); break;
        case What::Power:  r.cues = Cues(kTune.powers, { .everyMs = ms(kTune.powerEverySec), .restMs = 500.0, .longestMs = 4000.0 }); break;
        case What::Pinned:
        case What::Range:  break;
        }
        r.skip = Br::DevFoeOpen(a_foe);
        spdlog::info("[probe-run] begin run={} test={} foe={:08X} follower={:08X} natural=0 steered=1", a_token, a_testId, a_foe, a_follower);
    }

    void End(RE::FormID a_follower, std::string a_why) {
        (void)Br::DevFoeReleaseAll("runner-ended");   // here and now, whatever becomes of the main-thread pump
        MainThread::Post([a_follower, why = std::move(a_why)]() {
            if (g_run && g_run->follower == a_follower) Leave(Exit::Stopped, why);
            std::lock_guard lk(g_pmx);
            g_progress = {};
        });
    }
    void OnSave() {
        if (!g_on.load()) return;
        g_saved.store(true);   // first: the sampler asks nothing more
        (void)Br::DevFoeReleaseAll("saved");
    }
    void FollowerStands(std::uint32_t a_token) {
        std::lock_guard lk(g_pmx);
        g_stands = a_token;
    }
    void Clear() {
        Leave(Exit::Loaded, "load / revert");
        g_saved.store(false);
        g_lastOn = -1.0e9;
        std::lock_guard lk(g_pmx);
        g_stands   = 0;
        g_progress = {};
    }

    void Sample(double a_nowMs) {
        g_now = a_nowMs;
        if (!g_run) return;
        Run& r   = *g_run;
        g_lastOn = a_nowMs;
        if (r.t0 < 0.0) r.t0 = r.lastT = a_nowMs;
        auto *foe = ActorOf(r.foe), *fol = ActorOf(r.follower);
        const bool foeUp = foe && foe->Is3DLoaded() && !foe->IsDisabled(), folUp = fol && fol->Is3DLoaded() && !fol->IsDisabled();
        r.loaded = r.loaded || foeUp;
        Now n;
        n.saved        = g_saved.load();
        n.foeDead      = foe && foe->IsDead();
        n.foeGone      = !foeUp && (r.loaded || !foe || a_nowMs - r.t0 >= Foe::kLoadMs);
        n.followerDead = fol && fol->IsDead();
        n.followerGone = !folUp;
        n.spaceChanged = (fol && SpaceOf(fol) != r.space) || (foeUp && SpaceOf(foe) != r.space);
        n.scriptDone   = r.done || !r.skip.empty();
        n.t            = static_cast<float>((a_nowMs - r.t0) / 1000.0);
        const bool fights = foeUp && foe->IsInCombat() && foe->GetActorRuntimeData().combatController;
        if (fights) r.foughtAt = a_nowMs;
        n.combatOver   = FightOver(n.t, r.foughtAt < 0.0 ? -1.0f : static_cast<float>((r.foughtAt - r.t0) / 1000.0));
        n.timeout      = r.row->timeoutSec - 2.0f;   // before the runner's own bound: its onTimeout finds the run closed
        if (const Exit e = ExitOf(n); e != Exit::None) {
            Leave(e, r.skip.empty() ? "sampler" : "SKIPPED: " + r.skip);
            return;
        }
        if (!foeUp) return;   // just spawned, still loading

        const double dt  = std::min(a_nowMs - r.lastT, Foe::kMaxFrameMs);
        r.lastT          = a_nowMs;
        const Look was   = r.foeLook;
        r.foeLook        = LookAt(foe, fol);
        r.folLook        = LookAt(fol, foe);
        Hits(r);
        if (fights) Pin(r);
        if (r.contactAt < 0.0 && fights && (r.foeLook.b.dist <= kTune.contactDist || n.t >= kTune.contactSec)) r.contactAt = a_nowMs;
        if (!r.said && fights && (r.contactAt >= 0.0 || r.row->what == What::Range)) SayFoe(r, foe, fol);   // both are armed by now, and the IAUS override stands
        Blows(r);
        {
            const auto  h     = HeldOf(r.folLook.b.guard, r.folLook.b.attack);
            const float reach = kTune.powerDist;   // C: near enough to be attacked
            r.heldBy[h].ms += dt;
            if (r.foeLook.on == r.follower) r.heldBy[h].onHim += dt;
            if (r.foeLook.b.dist <= reach) {
                r.heldBy[h].reach += dt;
                r.heldBy[h].face += Facing(r.folLook, r.foeLook) * dt;
            }
        }
        if (r.guard.on) {
            r.guard.spMin = std::min(r.guard.spMin, (r.row->what == What::Guard ? r.foeLook : r.folLook).sp);
            r.guard.react.Feed(r.folLook.b);
        }
        if (r.skip.empty()) {
            switch (r.row->what) {
            case What::Guard:  if (r.contactAt >= 0.0) DriveGuard(r, foe); break;
            case What::Power:  if (r.contactAt >= 0.0) DrivePower(r); break;
            case What::Pinned: if (r.contactAt >= 0.0) DrivePinned(r); break;
            case What::Range:
                if (!fights && !r.held) break;
                if (r.have) Shots(r, was);
                DriveRange(r, foe, fol, dt);
                break;
            }
        }
        r.have = true;
        Publish(r, Exit::None);
    }

    void OnHit(const HitIn& h) {
        if (!g_run || !g_run->have) return;
        Run& r = *g_run;
        if (!h.weapon && !h.bash) return;
        if (h.target == r.foe) {
            ++r.guardHits;
            if (r.guard.on && r.row->what == What::Guard) {
                if (h.by != r.follower) ++r.guard.others;
                else { ++r.guard.hits; r.guard.blocked += h.blocked ? 1 : 0; }
            }
        }
        if (h.by == r.foe && h.target == r.follower) {
            if (r.blow.on) { ++r.blow.landed; r.blow.blocked += h.blocked ? 1 : 0; }
            if (r.guard.on && r.row->what == What::Pinned) { ++r.guard.hits; r.guard.blocked += h.blocked ? 1 : 0; }
        }
        const bool pair = (h.by == r.foe && h.target == r.follower) || (h.by == r.follower && h.target == r.foe);
        if (!pair || r.hits.size() >= 32) return;
        for (const auto& p : r.hits)
            if (p.h.by == h.by && h.t - p.h.t < 100.0) return;   // one blow raises several events (Measure.cpp hitSameMs)
        PendingHit p;
        p.h    = h;
        p.att0 = h.by == r.foe ? r.foeLook : r.folLook;   // the last frame's: before the hit
        p.tgt0 = h.by == r.foe ? r.folLook : r.foeLook;
        r.hits.push_back(p);
    }

    std::vector<RE::FormID> Foes() { return g_run ? std::vector<RE::FormID>{ g_run->foe } : std::vector<RE::FormID>{}; }
    const char* Tag() { return g_run || g_now - g_lastOn < kTagTailMs ? " steered=1" : ""; }
    Progress Read() {
        std::lock_guard lk(g_pmx);
        return g_progress;
    }
}
