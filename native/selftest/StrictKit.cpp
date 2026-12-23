// STRICT ROWS' SHARED KIT (DEV BUILDS ONLY; M-1 slice S2). Ported from origin/feat/anim-test's selftest/TestsStrict.cpp (the point planner, the
// roles, the shot counter, the lent loadout) so the five Stand rows (TestsStrict.cpp) and S3's order rows share one copy. Declarations:
// SelfTest_internal.h namespace StrictKit. Nothing is persisted. The planner and the heal / toast are MainThread::Posts (FormIDs captured and
// re-resolved there); the plan answers sit under the LEAF lock g_planMx. A search is spread over main frames (PlanStep). TO CHANGE THE POINT WINDOW: kPlan (SelfTest_internal.h). TO ADD A ROLE: a Who value + a row of LendWho.
#include "selftest/SelfTest_internal.h"
#include "selftest/StrictJudge.h"
#include "selftest/MeasureStats.h"
#include "MainThread.h"
#include "Vocabulary.h"
#include "Sightline.h"   // the bow lane: his own ray to the foe, a teammate in the line
#include "apmf/APMFBridge.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace MFO::SelfTest::StrictKit {

    namespace {
        std::mutex                              g_planMx;   // LEAF
        std::unordered_map<std::uint32_t, Plan> g_plans;
        std::uint32_t                           g_ticket = 1;   // WORKER
        std::uint32_t                           g_cleared = 0;  // g_planMx: tickets up to this one were dropped by ClearPlans
        std::unordered_map<std::uint32_t, Picked> g_picks;      // g_planMx

        struct TrailAt { float t = 0.0f; RE::NiPoint3 p{}; RE::FormID space = 0; };
        struct Trail { float clock = 0.0f; std::deque<TrailAt> at; };
        std::unordered_map<RE::FormID, Trail>   g_trails;       // WORKER

        // The interior cell, or outdoors the worldspace: points of another space are not walkable from here.
        RE::FormID SpaceOf(RE::Actor* a) {
            auto* cell = a->GetParentCell();
            if (cell && cell->IsInteriorCell()) return cell->GetFormID();
            auto* ws = a->GetWorldspace();
            return ws ? ws->GetFormID() : 0;
        }

        // MAIN THREAD. The order rows' pick (PickSpec, SelfTest_internal.h).
        Picked Choose(const PickSpec& s) {
            Picked out;
            auto*  f   = RE::TESForm::LookupByID<RE::Actor>(s.follower);
            auto*  pc  = RE::PlayerCharacter::GetSingleton();
            if (!f || !pc || f->IsDead() || !f->Is3DLoaded()) { out.why = "the follower is gone"; return out; }
            auto* foe = s.foe ? RE::TESForm::LookupByID<RE::Actor>(s.foe) : nullptr;
            if (foe && (foe->IsDead() || !foe->Is3DLoaded())) foe = nullptr;
            if (s.foeMax > 0.0f && !foe) { out.why = "the foe is gone"; return out; }
            const auto  me = f->GetPosition();
            out.runSpeed = f->GetRunSpeed();
            std::string navWhy;
            const auto  nav = WalkPoints(f, foe, s.maxD * kPick.maxDetour, navWhy);
            const auto  walkTo = [&](const RE::NiPoint3& p) {   // -1 = no navmesh point near it
                float best = kPick.onMesh, walk = -1.0f;
                for (const auto& n : nav)
                    if (const float d = n.p.GetDistance(p); d <= best) { best = d; walk = n.walk; }
                return walk;
            };
            const auto inWindow = [&](const RE::NiPoint3& p) {
                const float d = me.GetDistance(p);
                if (d < s.minD || d > s.maxD || p.GetDistance(pc->GetPosition()) > kPlan.playerReach) return false;
                for (const auto& q : s.avoid)
                    if (p.GetDistance(q) < kPick.apart) return false;
                for (const auto& q : out.pts)
                    if (p.GetDistance(q) < kPick.apart) return false;
                if (s.foeMax <= 0.0f) return true;
                const float off = p.GetDistance(foe->GetPosition());
                return off >= s.foeMin && off <= s.foeMax;
            };
            RE::NiPoint3 ideal = me;
            if (s.awayFromFoe && foe) {
                auto dir = me - foe->GetPosition();
                dir.z = 0.0f;
                if (const float len = std::hypot(dir.x, dir.y); len > 1.0f) ideal = me + dir * (s.awayDist / len);
            }
            int fromTrail = 0, fromNav = 0, fromOpen = 0;
            for (int k = 0; k < s.count; ++k) {
                bool         found = false;
                float        best  = 1e9f;
                RE::NiPoint3 pt{};
                // 0: a trail point the navmesh confirms; 1: a trail point it cannot read; 2: a navmesh point; 3: open ground
                for (int pass = 0; pass < 4 && !found; ++pass) {
                    const auto consider = [&](const RE::NiPoint3& p) {
                        const float score = s.awayFromFoe ? p.GetDistance(ideal) : std::fabs(me.GetDistance(p) - s.prefD);
                        if (score < best) { best = score; pt = p; found = true; }
                    };
                    if (pass < 2) {
                        for (const auto& p : s.trail) {
                            if (!inWindow(p)) continue;
                            const float walk = walkTo(p);
                            if (pass == 0 ? walk < 0.0f || walk > kPick.maxDetour * me.GetDistance(p) : walk >= 0.0f) continue;
                            consider(p);
                        }
                        if (found) ++fromTrail;
                    } else if (pass == 2) {
                        for (const auto& n : nav)
                            if (inWindow(n.p) && n.walk <= kPick.maxDetour * me.GetDistance(n.p)) consider(n.p);
                        if (found) ++fromNav;
                    } else {   // the trail and the navmesh gave none (an idle save): Harbinger's own ray query, as Gather does
                        for (int i = 0; i < 12; ++i)
                            for (const float d : { s.prefD, (s.minD + s.prefD) * 0.5f, s.minD + 30.0f }) {
                                std::uint32_t st = 0;
                                RE::NiPoint3  p{};
                                if (APMFBridge::FindStandPoint(s.follower, f->GetAngleZ() + 0.5235988f * static_cast<float>(i), d, 40.0f, p, st) &&
                                    inWindow(p))
                                    consider(p);
                            }
                        if (found) ++fromOpen;
                    }
                }
                if (!found) break;
                out.pts.push_back(pt);
            }
            out.ok  = static_cast<int>(out.pts.size()) == s.count;
            out.why = std::format("{} of {} point(s): {} from the trail ({} trail point(s)), {} from the navmesh ({}), {} from open ground",
                                  out.pts.size(), s.count, fromTrail, s.trail.size(), fromNav, navWhy, fromOpen);
            return out;
        }

        using Clock = std::chrono::steady_clock;

        // One search, spread over frames (PlanStep). Every counter is points, summed over its rounds.
        struct Search {
            std::uint32_t ticket = 0;
            RE::FormID    follower = 0, foe = 0;
            bool          bow = false, haveNot = false;
            float         contactR = 0.0f;
            RE::NiPoint3  notPt{};
            Clock::time_point deadline{}, resumeAt{};
            std::vector<NavPoint> todo;   // this round's window survivors, round-robin over eight directions
            std::vector<bool>     byNav;
            std::size_t   next = 0;
            bool          gathered = false;
            int           rounds = 0, seen = 0, window = 0, leash = 0, wall = 0, mate = 0, rayUnavailable = 0, unread = 0;
            std::map<RE::FormID, std::pair<int, RE::NiPoint3>> mates;   // who stood in the lane: points, his offset from the last one
            std::string   nav;
        };

        std::string Reasons(const Search& s) {
            std::string out = std::format("{} point(s) in {} search(es): distance window {}, too far from the player {}, wall {}, teammate {}, not read "
                                          "{}, ray unavailable {}", s.seen, s.rounds, s.window, s.leash, s.wall, s.mate, s.unread, s.rayUnavailable);
            for (const auto& [id, m] : s.mates) {
                auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
                out += std::format("; '{}' {:08X} in {} lane(s), offset {:.0f},{:.0f},{:.0f}", a && a->GetName() ? a->GetName() : "?", id, m.first,
                                   m.second.x, m.second.y, m.second.z);
            }
            return out + "; navmesh: " + s.nav;
        }

        // MAIN THREAD. The window a point must be in (no ray).
        bool InWindow(const Search& s, RE::Actor* f, RE::Actor* foe, const RE::NiPoint3& p) {
            const float d = f->GetPosition().GetDistance(p);
            if (d < kPlan.startMin || d > kPlan.startMax) return false;
            if (s.haveNot && p.GetDistance(s.notPt) < 60.0f) return false;
            if (!foe) return true;
            const float off = p.GetDistance(foe->GetPosition());
            return s.contactR > 0.0f ? off >= kPlan.contactMin && off <= s.contactR : off >= kPlan.foeGap;
        }

        // MAIN THREAD. A bow point's lane: a wall (his own ray) or a teammate in it refuses it. Unavailable is not a wall.
        bool LaneClear(Search& s, RE::Actor* f, RE::Actor* foe, const RE::NiPoint3& p) {
            if (!foe) return true;
            const auto sight = Sightline::PointSeenNow(foe, p, 128.0f);
            if (sight == Sightline::PointSight::Hidden) { ++s.wall; return false; }
            if (sight == Sightline::PointSight::Unavailable) ++s.rayUnavailable;
            RE::FormID   who = 0;
            RE::NiPoint3 off{};
            if (!Sightline::TeammateInFireLineFrom(f->GetFormID(), p, foe->GetFormID(), &who, &off)) return true;
            ++s.mate;
            auto& m = s.mates[who];
            ++m.first;
            m.second = off;
            return false;
        }

        // MAIN THREAD. This round's candidates: the navmesh points and open ground on twelve bearings, the window applied, then taken one
        // per direction in turn so the first lane reads already cover every side of him.
        void Gather(Search& s, RE::Actor* f, RE::Actor* foe) {
            const auto me = f->GetPosition();
            std::vector<std::pair<NavPoint, bool>> sector[8];
            const auto put = [&](const NavPoint& n, bool nav) {
                ++s.seen;
                if (auto* pc = RE::PlayerCharacter::GetSingleton(); pc && n.p.GetDistance(pc->GetPosition()) > kPlan.playerReach) { ++s.leash; return; }
                if (!InWindow(s, f, foe, n.p)) { ++s.window; return; }
                const float a = std::atan2(n.p.x - me.x, n.p.y - me.y) + 3.14159265f;
                sector[static_cast<int>(a / 6.2831853f * 8.0f) & 7].push_back({ n, nav });
            };
            for (const auto& n : WalkPoints(f, foe, 450.0f, s.nav)) put(n, true);
            for (int i = 0; i < 12; ++i)
                for (const float d : { 310.0f, 250.0f, 180.0f }) {
                    std::uint32_t st = 0;
                    RE::NiPoint3  p{};
                    if (APMFBridge::FindStandPoint(s.follower, f->GetAngleZ() + 0.5235988f * static_cast<float>(i), d, 40.0f, p, st))
                        put({ p, me.GetDistance(p) }, false);
                }
            s.todo.clear();
            s.byNav.clear();
            for (std::size_t k = 0;; ++k) {
                bool any = false;
                for (const auto& v : sector)
                    if (k < v.size()) { s.todo.push_back(v[k].first); s.byNav.push_back(v[k].second); any = true; }
                if (!any) break;
            }
            s.next     = 0;
            s.gathered = true;
            ++s.rounds;
        }

        void Answer(const Search& s, Plan a_plan) {
            std::lock_guard lk(g_planMx);
            g_plans[s.ticket] = std::move(a_plan);
        }

        // MAIN THREAD. One frame of a search, then itself again on the next frame until a point is found or retrySec is over.
        void PlanStep(std::shared_ptr<Search> a_s) {
            Search& s  = *a_s;
            {
                std::lock_guard lk(g_planMx);
                if (s.ticket <= g_cleared) return;   // a load replaced the world
            }
            auto*   f  = RE::TESForm::LookupByID<RE::Actor>(s.follower);
            auto*   pc = RE::PlayerCharacter::GetSingleton();
            if (!f || !pc || f->IsDead() || !f->Is3DLoaded()) { Answer(s, { false, {}, 0.0f, "the follower is gone" }); return; }
            auto* foe = s.foe ? RE::TESForm::LookupByID<RE::Actor>(s.foe) : nullptr;
            if (foe && (foe->IsDead() || !foe->Is3DLoaded())) foe = nullptr;
            const auto again = [&] { MainThread::Post([a_s]() { PlanStep(a_s); }); };
            const auto now = Clock::now();
            if (now < s.resumeAt) return again();
            if (!s.gathered) Gather(s, f, foe);
            for (int reads = 0; s.next < s.todo.size() && reads < kPlan.lanePerFrame; ++s.next) {
                const auto& n = s.todo[s.next];
                if (s.bow) {
                    ++reads;
                    if (!LaneClear(s, f, foe, n.p)) continue;
                }
                s.unread += static_cast<int>(s.todo.size() - s.next - 1);
                Answer(s, { true, n.p, n.walk, std::format("{}, walk {:.0f}u; {}", s.byNav[s.next] ? "by the navmesh" : "open ground", n.walk, Reasons(s)) });
                return;
            }
            if (s.next < s.todo.size()) return again();
            if (now < s.deadline) {
                s.gathered = false;
                s.resumeAt = now + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(kPlan.roundGapSec));
                return again();
            }
            if (s.haveNot) { Answer(s, { false, {}, 0.0f, "no other point with a clear lane here: " + Reasons(s) }); return; }
            // His own spot is the last legal answer: a bow needs its lane there too, a contact leg needs the foe in reach of it.
            const auto me = f->GetPosition();
            if (s.bow && !LaneClear(s, f, foe, me)) {
                Answer(s, { false, {}, 0.0f, "no point with a clear lane to the foe (his own spot included): " + Reasons(s) });
                return;
            }
            if (s.contactR > 0.0f && (!foe || me.GetDistance(foe->GetPosition()) > s.contactR)) {
                Answer(s, { false, {}, 0.0f, std::format("no point in contact with the foe (his own spot is {:.0f}u from it): {}",
                                                          foe ? me.GetDistance(foe->GetPosition()) : -1.0f, Reasons(s)) });
                return;
            }
            Answer(s, { true, me, 0.0f, "HIS OWN SPOT, no other point here: " + Reasons(s), true });
        }
    }

    std::uint32_t PostPlan(RE::FormID a_f, RE::FormID a_foe, bool a_bow, const RE::NiPoint3* a_not, float a_contactR) {
        auto s = std::make_shared<Search>();
        s->ticket   = g_ticket++;
        s->follower = a_f;
        s->foe      = a_foe;
        s->bow      = a_bow;
        s->contactR = a_contactR;
        s->haveNot  = a_not != nullptr;
        if (a_not) s->notPt = *a_not;
        s->deadline = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(kPlan.retrySec));
        const auto t = s->ticket;
        MainThread::Post([s]() { PlanStep(s); });
        return t;
    }

    void Residue(const char* a_name, float a_value, int a_n, const char* a_gait, const std::vector<float>* a_samples) {
        std::vector<float> one;
        if (!a_samples && a_n == 1) one.push_back(a_value);
        const auto  s    = Calc::SpreadOf(a_samples ? *a_samples : one);
        const auto  tail = s.n ? std::format(" min={:.2f} med={:.2f} p90={:.2f} max={:.2f}", s.min, s.med, s.p90, s.max) : std::string{};
        spdlog::info("[residue] {}={:.2f} n={} build={} apmf={}{}{}{}", a_name, a_value, a_n, MFO_BUILD_SHA, APMFBridge::AbiVersion(),
                     a_gait ? " gait=" : "", a_gait ? a_gait : "", tail);
    }
    std::string GaitName(RE::Actor* a) {
        const auto* as = a ? a->AsActorState() : nullptr;
        if (!as) return "?";
        const auto& s = as->actorState1;
        std::string g = s.sprinting ? "sprint" : s.running ? "run" : s.walking ? "walk" : "still";
        if (s.sneaking) g += "+sneak";
        return g;
    }
    std::optional<Plan> TakePlan(std::uint32_t a_t) {
        std::lock_guard lk(g_planMx);
        const auto it = g_plans.find(a_t);
        if (it == g_plans.end()) return std::nullopt;
        auto p = std::move(it->second);
        g_plans.erase(it);
        return p;
    }
    void ClearPlans() {
        std::lock_guard lk(g_planMx);
        g_plans.clear();
        g_picks.clear();
        g_cleared = g_ticket - 1;   // a search still running ends at its next frame
    }

    void TrailSample(RE::Actor* a, float a_dt) {
        if (!a || !a->Is3DLoaded()) return;
        auto& t = g_trails[a->GetFormID()];
        t.clock += a_dt;
        while (!t.at.empty() && t.clock - t.at.front().t > kTrail.keepSec) t.at.pop_front();
        if (!t.at.empty() && t.clock - t.at.back().t < kTrail.everySec) return;
        t.at.push_back({ t.clock, a->GetPosition(), SpaceOf(a) });
    }
    std::vector<RE::NiPoint3> TrailPoints(RE::Actor* a) {
        std::vector<RE::NiPoint3> out;
        if (!a) return out;
        const auto space = SpaceOf(a);
        for (const RE::FormID id : { a->GetFormID(), RE::FormID{ 0x14 } })
            if (const auto it = g_trails.find(id); it != g_trails.end())
                for (const auto& s : it->second.at)
                    if (s.space == space) out.push_back(s.p);
        return out;
    }
    void TrailClear() { g_trails.clear(); }

    std::uint32_t PostPick(PickSpec a_spec) {
        const auto t = g_ticket++;
        MainThread::Post([t, s = std::move(a_spec)]() {
            {
                std::lock_guard lk(g_planMx);
                if (t <= g_cleared) return;   // a load replaced the world
            }
            auto p = Choose(s);
            std::lock_guard lk(g_planMx);
            g_picks[t] = std::move(p);
        });
        return t;
    }
    std::optional<Picked> TakePick(std::uint32_t a_t) {
        std::lock_guard lk(g_planMx);
        const auto it = g_picks.find(a_t);
        if (it == g_picks.end()) return std::nullopt;
        auto p = std::move(it->second);
        g_picks.erase(it);
        return p;
    }

    namespace {
        // Harbinger's own path resolution (core/Log.cpp): game-root relative, else the SKSE log folder.
        std::ifstream OpenHarbingerLog() {
            std::ifstream f("Data/SKSE/Plugins/APMF.log", std::ios::binary);
            if (!f)
                if (auto dir = SKSE::log::log_directory()) return std::ifstream(*dir / "APMF.log", std::ios::binary);
            return f;
        }
        constexpr std::uint64_t kLogReadCap = 4u << 20;
    }
    std::optional<std::uint64_t> HarbingerLogSize() {
        auto f = OpenHarbingerLog();
        if (!f) return std::nullopt;
        f.seekg(0, std::ios::end);
        const auto n = f.tellg();
        if (n < 0) return std::nullopt;
        return static_cast<std::uint64_t>(n);
    }
    std::optional<std::string> HarbingerLogHead() {
        auto f = OpenHarbingerLog();
        if (!f) return std::nullopt;
        std::string out(1u << 20, '\0');
        f.read(out.data(), static_cast<std::streamsize>(out.size()));
        out.resize(static_cast<std::size_t>(f.gcount()));
        return out;
    }
    std::optional<std::string> HarbingerLogFrom(std::uint64_t a_mark) {
        const auto size = HarbingerLogSize();
        // shorter than the mark = not the file the mark was taken in; more than the cap past it = the early lines would be missing
        if (!size || !Judge::LogWhole(*size, a_mark, kLogReadCap)) return std::nullopt;
        auto f = OpenHarbingerLog();
        if (!f) return std::nullopt;
        const auto from = a_mark;
        std::string out(static_cast<std::size_t>(*size - from), '\0');
        f.seekg(static_cast<std::streamoff>(from));
        f.read(out.data(), static_cast<std::streamsize>(out.size()));
        out.resize(static_cast<std::size_t>(f.gcount()));
        return out;
    }

    // The test must not cost him his life or end in bleedout: damage on his Health is given back while it runs.
    void PostHeal(RE::FormID a_f) {
        MainThread::Post([a_f]() {
            auto* f   = RE::TESForm::LookupByID<RE::Actor>(a_f);
            auto* avo = f && !f->IsDead() ? f->AsActorValueOwner() : nullptr;
            if (!avo) return;
            const float lost = -f->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth);
            if (lost > 0.0f) avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, lost);
        });
    }
    void PostAggro(RE::FormID a_foe, RE::FormID a_follower) {
        MainThread::Post([a_foe, a_follower]() {
            auto* foe = RE::TESForm::LookupByID<RE::Actor>(a_foe);
            auto* f   = RE::TESForm::LookupByID<RE::Actor>(a_follower);
            if (foe && f && !foe->IsDead() && !f->IsDead()) StartFoeCombat(foe, f);
        });
    }
    void Toast(std::string a_text) {
        MainThread::Post([t = std::move(a_text)]() { RE::DebugNotification(t.c_str()); });
    }

    int HeldKind(RE::Actor* a) {
        auto* o = a->GetEquippedObject(false);
        if (!o) return 0;
        if (auto* w = o->As<RE::TESObjectWEAP>()) return w->IsStaff() ? -1 : w->IsBow() || w->IsCrossbow() ? 1 : 0;
        return -1;
    }
    std::string Hands(RE::Actor* a) {
        auto* r = a->GetEquippedObject(false);
        auto* l = a->GetEquippedObject(true);
        return std::format("R '{}' L '{}'", r && r->GetName() ? r->GetName() : "-", l && l->GetName() ? l->GetName() : "-");
    }
    float Quantile(std::vector<float> v, float q) {
        if (v.empty()) return -1.0f;
        std::sort(v.begin(), v.end());
        return v[static_cast<std::size_t>(q * static_cast<float>(v.size() - 1) + 0.5f)];
    }

    bool LendWho(Who a_who, RE::Actor* a_follower, FixtureRequest& q) {
        using A = RE::ATTACK_STATE_ENUM;
        static_assert(static_cast<int>(A::kBowReleasing) == 11 && static_cast<int>(A::kBowNextAttack) == 13 && static_cast<int>(A::kFiring) == 16 &&
                      static_cast<int>(A::kFired) == 17, "IsBowRelease's ordinals follow the fork's ATTACK_STATE_ENUM");
        const bool bow = a_who == Who::Bow || (a_who == Who::AsHeld && HeldKind(a_follower) == 1);
        TempRow attack;
        attack.cond = Vocab::kCondFoeAny;
        attack.act  = Vocab::kActAttack;
        if (bow) {
            q.items.push_back({ VanillaForm(kHuntingBow), 1 });
            q.items.push_back({ VanillaForm(kIronArrow), 200 });
            if (a_who == Who::Bow) {
                TempRow eq;
                eq.cond = Vocab::kCondFoeAny;
                eq.act  = Vocab::kActEquipRanged;
                q.rows.push_back(eq);
            }
        } else {
            q.items.push_back({ VanillaForm(kIronSword), 1 });
            if (a_who == Who::Melee) {
                TempRow eq;
                eq.cond = Vocab::kCondFoeAny;
                eq.act  = Vocab::kActEquipMelee;
                q.rows.push_back(eq);
            }
        }
        q.rows.push_back(attack);   // an order governs movement only: the fight itself keeps going on this row (exclusive mode gates the rest)
        return bow;
    }

    bool IsBowRelease(int x) { return (x >= 11 && x <= 13) || x == 16 || x == 17; }

    AttackSampler::Edge AttackSampler::Sample(int at) {
        Edge e;
        e.attacking = at != 0;
        if (have && prev == 0 && at != 0) { ++attacks; e.attackStart = true; }
        if (at == 0) chain = 0;
        if (have && (at == 2 || at == 6) && !(prev == 2 || prev == 6)) {   // kSwing / kBash begins, a chained one too
            ++swings;
            chainMax = std::max(chainMax, ++chain);
            e.swingStart = true;
        }
        if (have && !IsBowRelease(prev) && IsBowRelease(at)) ++shots;
        prev = at;
        have = true;
        return e;
    }
}
