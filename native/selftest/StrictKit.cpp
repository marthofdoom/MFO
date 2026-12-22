// STRICT ROWS' SHARED KIT (DEV BUILDS ONLY; M-1 slice S2). Ported from origin/feat/anim-test's selftest/TestsStrict.cpp (the point planner, the
// roles, the shot counter, the lent loadout) so the five Stand rows (TestsStrict.cpp) and S3's order rows share one copy. Declarations:
// SelfTest_internal.h namespace StrictKit. Nothing is persisted. The planner and the heal / toast are MainThread::Posts (FormIDs captured and
// re-resolved there); the plan answers sit under the LEAF lock g_planMx. A search is spread over main frames (PlanStep). TO CHANGE THE POINT WINDOW: kPlan (SelfTest_internal.h). TO ADD A ROLE: a Who value + a row of LendWho.
#include "selftest/SelfTest_internal.h"
#include "MainThread.h"
#include "Vocabulary.h"
#include "Sightline.h"   // the bow lane: his own ray to the foe, a teammate in the line
#include "apmf/APMFBridge.h"

#include <algorithm>
#include <chrono>
#include <cmath>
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
            int           rounds = 0, seen = 0, window = 0, wall = 0, mate = 0, rayUnavailable = 0, unread = 0;
            std::map<RE::FormID, std::pair<int, RE::NiPoint3>> mates;   // who stood in the lane: points, his offset from the last one
            std::string   nav;
        };

        std::string Reasons(const Search& s) {
            std::string out = std::format("{} point(s) in {} search(es): distance window {}, wall {}, teammate {}, not read {}, ray unavailable {}",
                                          s.seen, s.rounds, s.window, s.wall, s.mate, s.unread, s.rayUnavailable);
            for (const auto& [id, m] : s.mates) {
                auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
                out += std::format("; '{}' {:08X} in {} lane(s), offset {:.0f},{:.0f},{:.0f}", a && a->GetName() ? a->GetName() : "?", id, m.first,
                                   m.second.x, m.second.y, m.second.z);
            }
            return out + "; navmesh: " + s.nav;
        }

        // MAIN THREAD. The window a point must be in (no ray).
        bool InWindow(const Search& s, RE::Actor* f, RE::Actor* foe, const RE::NiPoint3& p) {
            auto* pc = RE::PlayerCharacter::GetSingleton();
            const float d = f->GetPosition().GetDistance(p);
            if (d < kPlan.startMin || d > kPlan.startMax || (pc && p.GetDistance(pc->GetPosition()) > kPlan.playerReach)) return false;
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

    void Residue(const char* a_name, float a_value, int a_n, const char* a_gait) {
        spdlog::info("[residue] {}={:.2f} n={} build={} apmf={}{}{}", a_name, a_value, a_n, MFO_BUILD_SHA, APMFBridge::AbiVersion(),
                     a_gait ? " gait=" : "", a_gait ? a_gait : "");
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
        g_cleared = g_ticket - 1;   // a search still running ends at its next frame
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
