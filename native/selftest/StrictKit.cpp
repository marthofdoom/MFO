// STRICT ROWS' SHARED KIT (DEV BUILDS ONLY; M-1 slice S2). Ported from origin/feat/anim-test's selftest/TestsStrict.cpp (the point planner, the
// roles, the shot counter, the lent loadout) so the five Stand rows (TestsStrict.cpp) and S3's order rows share one copy. Declarations:
// SelfTest_internal.h namespace StrictKit. Nothing is persisted. The planner and the heal / toast are MainThread::Posts (FormIDs captured and
// re-resolved there); the plan answers sit under the LEAF lock g_planMx. TO CHANGE THE POINT WINDOW: kPlan (SelfTest_internal.h). TO ADD A ROLE: a Who value + a row of LendWho.
#include "selftest/SelfTest_internal.h"
#include "MainThread.h"
#include "Vocabulary.h"
#include "Sightline.h"   // the bow lane: his own ray to the foe, a teammate in the line
#include "apmf/APMFBridge.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <unordered_map>

namespace MFO::SelfTest::StrictKit {

    namespace {
        std::mutex                              g_planMx;   // LEAF
        std::unordered_map<std::uint32_t, Plan> g_plans;
        std::uint32_t                           g_ticket = 1;   // WORKER

        // a_bow: the point must have a line to the foe (BowLane).
        bool BowLane(RE::Actor* a_f, RE::Actor* a_foe, const RE::NiPoint3& a_p) {
            if (!a_foe) return true;
            if (Sightline::PointSeenNow(a_foe, a_p, 128.0f) == Sightline::PointSight::Hidden) return false;   // a wall; Unavailable is not a wall
            return !Sightline::TeammateInFireLineFrom(a_f->GetFormID(), a_p, a_foe->GetFormID());
        }

        // MAIN THREAD.
        Plan PlanOnMain(RE::FormID a_f, RE::FormID a_foe, bool a_bow, bool a_haveNot, RE::NiPoint3 a_not) {
            Plan  o;
            auto* f  = RE::TESForm::LookupByID<RE::Actor>(a_f);
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (!f || !pc || f->IsDead() || !f->Is3DLoaded()) { o.why = "the follower is gone"; return o; }
            auto* foe = a_foe ? RE::TESForm::LookupByID<RE::Actor>(a_foe) : nullptr;
            if (foe && (foe->IsDead() || !foe->Is3DLoaded())) foe = nullptr;
            const auto me = f->GetPosition();
            int lanes = 0;
            const auto fit = [&](const RE::NiPoint3& p) {
                const float d = me.GetDistance(p);
                return d >= kPlan.startMin && d <= kPlan.startMax && p.GetDistance(pc->GetPosition()) <= kPlan.playerReach &&
                       (!foe || p.GetDistance(foe->GetPosition()) >= kPlan.foeGap) && (!a_haveNot || p.GetDistance(a_not) >= 60.0f) &&
                       (!a_bow || (++lanes <= 12 && BowLane(f, foe, p)));   // bounded: each lane read is three rays under the world lock
            };
            std::string nav;
            for (const auto& n : WalkPoints(f, foe, 450.0f, nav)) {
                if (!fit(n.p)) continue;
                o = { true, n.p, n.walk, std::format("by the navmesh, walk {:.0f}u", n.walk) };
                return o;
            }
            for (int i = 0; i < 8; ++i)
                for (const float d : { 250.0f, 180.0f }) {
                    std::uint32_t st = 0;
                    RE::NiPoint3  p{};
                    if (!APMFBridge::FindStandPoint(a_f, f->GetAngleZ() + 0.7854f * static_cast<float>(i), d, 40.0f, p, st) || !fit(p)) continue;
                    o = { true, p, me.GetDistance(p), "open ground (navmesh: " + nav + ")" };
                    return o;
                }
            if (a_haveNot) { o.why = "no other point with a clear lane here"; return o; }
            if (a_bow && !BowLane(f, foe, me)) { o.why = "no point with a clear lane to the foe (his own spot included; navmesh: " + nav + ")"; return o; }
            o = { true, me, 0.0f, "HIS OWN SPOT, no other point here (navmesh: " + nav + ")", true };
            return o;
        }
    }

    std::uint32_t PostPlan(RE::FormID a_f, RE::FormID a_foe, bool a_bow, const RE::NiPoint3* a_not) {
        const auto t = g_ticket++;
        const bool haveNot = a_not != nullptr;
        const RE::NiPoint3 notPt = a_not ? *a_not : RE::NiPoint3{};
        MainThread::Post([t, a_f, a_foe, a_bow, haveNot, notPt]() {
            Plan p = PlanOnMain(a_f, a_foe, a_bow, haveNot, notPt);
            std::lock_guard lk(g_planMx);
            g_plans[t] = std::move(p);
        });
        return t;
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
