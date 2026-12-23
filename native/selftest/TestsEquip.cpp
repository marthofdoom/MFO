// selftest/TestsEquip.cpp -- the ch.17 equip tests (Harbinger's S1 / S2 fixes, deck 12-22): strict.deny_staff and strict.bow_quiver.
// Each takes over the follower's ch.17 declaration for its run (DeclarationHeld: MFO's own rebuild stands back and is sent whole again
// afterwards, which also restores his own never-wield list), declares through the same bridge MFO uses, and judges the counters here and
// Harbinger's own lines (APMF.log from a mark taken at the leg's start) by the pure rules in EquipJudge.h. Any follower, any place: the
// staff, the one-hander, the bow and the arrows are lent and taken back by the runner's ledger on every end. Bounded: every wait has a
// limit, a leg is redone at most twice.
//
// THREADS: step / teardown / EquipTick are WORKER; DeclarationHeld is any thread (g_emx is a LEAF lock).

#include "selftest/SelfTest_internal.h"
#include "selftest/EquipJudge.h"
#include "APMF_API.h"
#include "Followers.h"
#include "State.h"
#include "MainThread.h"
#include "Sightline.h"
#include "Vocabulary.h"
#include "apmf/APMFBridge.h"
#include "cast/Actuation.h"
#include "logistics/Logistics.h"

#include <algorithm>
#include <format>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace MFO::SelfTest {

    namespace {
        using namespace StrictKit;
        namespace J = EquipJudge;

        // TO RETUNE: here (the judging marks are EquipJudge.h).
        struct Tuning {
            float fightWait = 20.0f;      // no fight for this long at a leg's start = the leg is judged on nothing (RETRY)
            float staffLeg = 30.0f;       // strict.deny_staff: each leg
            float staffFlip = 10.0f;      // leg B: the staff is denied this far into it
            float reach = 200.0f;         // the foe "in reach"
            float wornOff = 2.0f;         // bow: the arrows are left undeclared this long, so the declare that follows equips them
            float bowLeg = 40.0f;
            float quiverLeg = 15.0f;      // bow leg 2: the arrows down to 1, then 20 more
            float quiverAdd = 1.0f;       // ... after this long
            float onTop = 250.0f;         // the foe closer than this is "on top of him"
            int   redos = 2;
        };
        inline constexpr Tuning kE{};
        constexpr RE::FormID kStaffFirebolt = 0x0004C6CA;   // Skyrim.esm WEAP StaffFirebolt (tools/esp_inspect.py --list WEAP, 2026-12-22)
        constexpr int        kArrowsLent = 40, kArrowsBack = 20;

        std::mutex                     g_emx;    // LEAF
        std::unordered_set<RE::FormID> g_held;   // g_emx: followers whose ch.17 declaration a test holds
        void Hold(RE::FormID a_id, bool a_on) {
            std::lock_guard lk(g_emx);
            if (a_on) g_held.insert(a_id);
            else      g_held.erase(a_id);
        }

        enum class Which { Staff, Quiver };
        enum class Phase { Start, WornOff, Wait, A, B, Quiver };
        struct Run {
            Which         which = Which::Staff;
            Phase         phase = Phase::Start;
            std::uint32_t token = 0;
            RE::FormID    foe = 0;
            float         t = 0.0f;               // seconds in this phase (EquipTick)
            float         combatSec = 0.0f, reachSec = 0.0f, staffSec = 0.0f, lastHeld = -1.0f;
            float         laneSec = 0.0f, legSec = 0.0f, badFoeSec = 0.0f, gap = 0.0f, longestGap = 0.0f;
            AttackSampler atk;
            std::optional<std::uint64_t> mark;
            bool          flipped = false, added = false, absent = false, inRedo = false, heldBefore = false;
            bool          emptied = false;        // bow leg 1: his quiver ran dry (the leg ends there)
            int           redo = 0, arrows = 0, arrowsBefore = -1, count = J::kNoEquipLine, releases = 0, releases2 = 0;
            std::string   legA, note;
        };
        std::unordered_map<RE::FormID, Run> g_eruns;   // WORKER

        RE::FormID Staff() { return VanillaForm(kStaffFirebolt); }
        RE::FormID Sword() { return VanillaForm(kIronSword); }
        RE::FormID Bow()   { return VanillaForm(kHuntingBow); }
        RE::FormID Arrow() { return VanillaForm(kIronArrow); }
        std::string Hex(RE::FormID a) { return std::format("{:08X}", a); }

        APMF_API::APMF_EquipEntry Entry(RE::FormID a_form, std::uint8_t a_slot) {
            APMF_API::APMF_EquipEntry e{};
            e.form = a_form;
            e.slot = a_slot;
            return e;
        }
        bool Declare(RE::FormID a_id, std::uint32_t a_owned, const std::vector<RE::FormID>& a_deny, const std::vector<APMF_API::APMF_EquipEntry>& a_set) {
            bool fresh = false;
            return APMFBridge::ClaimEquipAuthority(a_id, &fresh) && APMFBridge::DeclareEquipScope(a_id, a_owned, 0) &&
                   APMFBridge::DeclareEquipDenyItems(a_id, a_deny) && APMFBridge::DeclareEquipSet(a_id, a_set);
        }
        constexpr std::uint32_t kHands = APMF_API::kEquipCat_Right | APMF_API::kEquipCat_Left;

        // Harbinger's install lines sit at the head of its log.
        bool StaffSeatAbsent() {
            const auto head = HarbingerLogHead();
            return head && head->find("the staff deny at selection is ABSENT") != std::string::npos;
        }

        void ResetCounters(Run& r) {
            r.t = r.combatSec = r.reachSec = r.staffSec = 0.0f;
            r.lastHeld = -1.0f;
            r.laneSec = r.legSec = r.badFoeSec = r.gap = r.longestGap = 0.0f;
            r.releases = 0;
            r.emptied = false;
            r.atk = AttackSampler{};
        }
        void Enter(Run& r, Phase p) {
            r.phase = p;
            ResetCounters(r);
        }

        J::StaffFacts StaffFactsOf(const Run& r, RE::FormID a_id) {
            J::StaffFacts f;
            f.absent = r.absent;
            f.staffSec = r.staffSec;
            f.attacks = r.atk.attacks;
            f.combatSec = r.combatSec;
            f.reachSec = r.reachSec;
            f.heldAfterFlip = r.lastHeld < 0.0f ? 0.0f : r.lastHeld;
            f.heldBefore = r.heldBefore;
            if (r.mark)
                if (const auto log = HarbingerLogFrom(*r.mark)) {
                    f.logRead = true;
                    f.log = J::ReadStaffLog(*log, Hex(a_id), Hex(Staff()));
                }
            return f;
        }
        std::string StaffText(const J::StaffFacts& f) {
            return std::format("{} attack starts, staff in hand {:.1f}s, live combat {:.1f}s (foe in reach {:.1f}s), {}", f.attacks, f.staffSec, f.combatSec, f.reachSec,
                               f.logRead ? std::format("sink refusals {}, LOOP lines {}, 0x0F NO lines {}", f.log.denies, f.log.loops, f.log.asked)
                                         : std::string("APMF.log NOT readable: its clauses are skipped"));
        }
        Step Finish(const char* a_id, RE::FormID a_who, J::V a_v, std::string a_text) {
            spdlog::info("[strict] RESULT {} {:08X}: {} | {}", a_id, a_who, a_v == J::V::Pass ? "PASS" : a_v == J::V::Fail ? "FAIL" : "INFO", a_text);
            if (a_v == J::V::Pass) return Step::Pass(std::move(a_text));
            if (a_v == J::V::Fail) return Step::Fail(std::move(a_text));
            return Step::Info(std::move(a_text));
        }

        const char* PreEquip(Ctx& c) {
            if (c.seenFor < 5.0f) return "5 s in the party";
            if (!c.follower->Is3DLoaded()) return "the follower loaded";
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (c.inCombat || !pc || pc->IsInCombat()) return "out of combat (the test spawns its own foe)";
            if (c.follower->IsOnMount()) return "the follower on foot";
            return nullptr;
        }
        const char* Unserved() {
            if (!APMFBridge::EquipItemDenySupported()) return "INFO: needs Harbinger ABI 33 and MFO's equip authority ([APMF] bApmfEquipAuthority)";
            if (!APMFBridge::IsEquipAuthorityEnforced()) return "INFO: Harbinger does not enforce the equip authority here (observe-only or the seat is not installed)";
            return nullptr;
        }
        // Items he had BEFORE the lends (read by the precondition pass, before the fixtures).
        const char* PreStaff(Ctx& c) {
            if (const char* why = PreEquip(c)) return why;
            c.s->b[1] = Staff() && CountItem(c.follower, Staff()) > 0;
            return nullptr;
        }
        const char* PreQuiver(Ctx& c) {
            if (const char* why = PreEquip(c)) return why;
            c.s->n[0] = Arrow() ? CountItem(c.follower, Arrow()) : 0;
            return nullptr;
        }
        void FixEquip(Ctx& c, FixtureRequest& q, Which a_which) {
            TempRow attack;
            attack.cond = Vocab::kCondFoeAny;
            attack.act  = Vocab::kActAttack;
            q.rows.push_back(attack);   // exclusive: only this row and the test's declaration act on him
            q.spawn.on       = true;
            q.spawn.respawns = 2;
            if (a_which == Which::Staff) {
                if (!c.s->b[1]) q.items.push_back({ Staff(), 1 });
                q.items.push_back({ Sword(), 1 });
                q.spawn.baseLocal = kMelee;
            } else {
                q.items.push_back({ Bow(), 1 });
                q.items.push_back({ Arrow(), kArrowsLent });
                q.spawn.baseLocal = kArcher;   // a ranged foe keeps its distance
            }
        }
        void FixStaff(Ctx& c, FixtureRequest& q) { FixEquip(c, q, Which::Staff); }
        void FixQuiver(Ctx& c, FixtureRequest& q) { FixEquip(c, q, Which::Quiver); }

        Run& Begin(Ctx& c, Which a_which) {
            auto& r = g_eruns[c.id];
            if (!c.s->b[0]) {
                c.s->b[0] = true;
                r = Run{};
                r.which = a_which;
                r.token = c.token;
                Hold(c.id, true);
            }
            r.foe = c.hostile ? c.hostile->GetFormID() : r.foe;
            return r;
        }

        // ── strict.deny_staff ────────────────────────────────────────────────────
        Step StaffStep(Ctx& c) {
            constexpr const char* kId = "strict.deny_staff";
            if (const char* why = Unserved()) return Step::Info(why);
            if (c.s->b[1]) return Step::Info("INFO: he already carries the test's staff: nothing of his is touched");
            auto& r = Begin(c, Which::Staff);
            if (r.phase == Phase::Start) {
                r.absent = StaffSeatAbsent();
                if (!Declare(c.id, kHands, { Staff() }, { Entry(Sword(), APMF_API::kEquipSlot_Right) }))
                    return Step::Retry("the ch.17 declaration could not be sent");
                r.mark = HarbingerLogSize();
                Enter(r, Phase::Wait);
                return Step::Continue();
            }
            if (r.phase == Phase::Wait) {
                if (r.combatSec > 0.0f) { const float had = r.combatSec; Enter(r, r.inRedo ? Phase::B : Phase::A); r.combatSec = had; return Step::Continue(); }
                if (r.t > kE.fightWait) return Step::Retry("no fight began (the foe is blocked, dead, or never engaged him)");
                return Step::Continue();
            }
            if (r.phase == Phase::A) {
                if (r.t < kE.staffLeg) return Step::Continue();
                const auto f = StaffFactsOf(r, c.id);
                const auto o = J::StaffLegA(f);
                r.legA = "leg A (denied): " + StaffText(f);
                spdlog::info("[strict] {:08X} {} {}: {}{}", c.id, kId, r.legA, o.v == J::V::Pass ? "PASS" : o.v == J::V::Fail ? "FAIL " : "again ", o.why);
                if (o.v == J::V::Fail) return Finish(kId, c.id, o.v, std::format("{} -- {}", o.why, r.legA));
                if (o.v == J::V::Retry) {
                    if (++r.redo > kE.redos) return Finish(kId, c.id, J::V::Retry, std::format("{} -- {}", o.why, r.legA));
                    r.mark = HarbingerLogSize();
                    Enter(r, Phase::Wait);
                    return Step::Continue();
                }
                // Leg B: the staff declared (left hand) and allowed, then denied.
                if (!Declare(c.id, kHands, {}, { Entry(Sword(), APMF_API::kEquipSlot_Right), Entry(Staff(), APMF_API::kEquipSlot_Left) }))
                    return Step::Retry("the ch.17 declaration could not be sent (leg B); " + r.legA);
                r.inRedo = true;   // Wait enters B from here on
                Enter(r, Phase::Wait);
                return Step::Continue();
            }
            // Phase::B
            if (!r.flipped) {
                if (r.t < kE.staffFlip) return Step::Continue();
                r.mark = HarbingerLogSize();
                if (!Declare(c.id, kHands, { Staff() }, { Entry(Sword(), APMF_API::kEquipSlot_Right) }))
                    return Step::Retry("the ch.17 declaration could not be sent (the flip); " + r.legA);
                r.flipped = true;
                r.heldBefore = r.staffSec > 0.0f;
                ResetCounters(r);   // every counter of leg B runs from the flip
                return Step::Continue();
            }
            if (r.t < kE.staffLeg - kE.staffFlip) return Step::Continue();
            const auto f = StaffFactsOf(r, c.id);
            const auto o = J::StaffLegB(f);
            const auto text = std::format("{} | leg B (denied from second {:.0f}): {}, staff last in hand {:.1f}s after the flip", r.legA, kE.staffFlip, StaffText(f),
                                          f.heldAfterFlip);
            return Finish(kId, c.id, o.v, o.v == J::V::Fail ? std::format("{} -- {}", o.why, text) : text);
        }

        // ── strict.bow_quiver ────────────────────────────────────────────────────
        void PostArrows(RE::FormID a_who, std::int32_t a_delta) {   // a_delta < 0: take away. The fixture ledger takes back min(lent, held - before).
            MainThread::Post([a_who, a_delta, form = Arrow()]() {
                auto* a = RE::TESForm::LookupByID<RE::Actor>(a_who);
                auto* o = RE::TESForm::LookupByID<RE::TESBoundObject>(form);
                if (!a || !o) return;
                if (a_delta > 0) a->AddObjectToContainer(o, nullptr, a_delta, nullptr);
                else if (a_delta < 0) a->RemoveItem(o, -a_delta, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            });
        }
        constexpr std::uint32_t kBowCats = APMF_API::kEquipCat_Right | APMF_API::kEquipCat_Left | APMF_API::kEquipCat_Ammo;

        Step QuiverStep(Ctx& c) {
            constexpr const char* kId = "strict.bow_quiver";
            if (const char* why = Unserved()) return Step::Info(why);
            auto& r = Begin(c, Which::Quiver);
            r.arrowsBefore = static_cast<int>(c.s->n[0]);
            if (r.foe) Sightline::Want(c.id, { r.foe }, Sightline::Basis::Own);
            if (r.phase == Phase::Start) {
                // A redo starts on a full quiver again: the leg before it shot some away.
                if (const int want = kArrowsLent + std::max(0, r.arrowsBefore), have = CountItem(c.follower, Arrow()); r.redo > 0 && have < want)
                    PostArrows(c.id, want - have);
                if (!Declare(c.id, kBowCats, {}, { Entry(Bow(), APMF_API::kEquipSlot_Default) }))   // no arrows yet: a worn one is taken off
                    return Step::Retry("the ch.17 declaration could not be sent");
                Enter(r, Phase::WornOff);
                return Step::Continue();
            }
            if (r.phase == Phase::WornOff) {
                if (r.t < kE.wornOff) return Step::Continue();
                r.mark   = HarbingerLogSize();
                r.arrows = CountItem(c.follower, Arrow());
                if (!Declare(c.id, kBowCats, {}, { Entry(Bow(), APMF_API::kEquipSlot_Default), Entry(Arrow(), APMF_API::kEquipSlot_Default) }))
                    return Step::Retry("the ch.17 declaration could not be sent (the arrows)");
                Enter(r, Phase::Wait);
                return Step::Continue();
            }
            if (r.phase == Phase::Wait) {
                if (r.combatSec > 0.0f) { Enter(r, Phase::A); return Step::Continue(); }
                if (r.t > kE.fightWait) return Step::Retry("no fight began (the foe is blocked, dead, or never engaged him)");
                return Step::Continue();
            }
            if (r.phase == Phase::A) {
                if (r.t < kE.bowLeg && !r.emptied) return Step::Continue();
                J::BowFacts f;
                if (r.mark)
                    if (const auto log = HarbingerLogFrom(*r.mark)) {
                        f.logRead = true;
                        f.count = J::ReadArrowCount(*log, Hex(c.id), Hex(Arrow()));
                    }
                f.carried = r.arrows;
                f.releases = r.releases;
                f.longestGap = r.longestGap;
                f.laneSec = r.laneSec;
                f.legSec = r.legSec;
                f.badFoeSec = r.badFoeSec;
                const auto o = J::BowLeg(f);
                r.legA = std::format("leg 1: count={} with {} carried, {} releases, longest gap {:.1f}s, arrows {} -> {}, clear lane {:.1f}s of {:.1f}s{}",
                                     f.count == J::kNoEquipLine ? "no equip line" : f.count == J::kNoCountField ? "none written" : std::to_string(f.count), f.carried,
                                     f.releases, f.longestGap, r.arrows, CountItem(c.follower, Arrow()), f.laneSec, f.legSec,
                                     f.logRead ? "" : " (APMF.log NOT readable: its clause is skipped)");
                spdlog::info("[strict] {:08X} {} {}: {}{}", c.id, kId, r.legA, o.v == J::V::Pass ? "PASS" : o.v == J::V::Fail ? "FAIL " : "again ", o.why);
                if (o.v == J::V::Fail) return Finish(kId, c.id, o.v, std::format("{} -- {}", o.why, r.legA));
                if (o.v == J::V::Retry) {
                    if (++r.redo > kE.redos) return Finish(kId, c.id, J::V::Retry, std::format("{} -- {}", o.why, r.legA));
                    Enter(r, Phase::Start);
                    return Step::Continue();
                }
                // Leg 2 takes the declared arrows down to 1: never with arrows of his own in the stack.
                if (r.arrowsBefore > 0)
                    return Finish(kId, c.id, J::V::Pass, r.legA + std::format("; leg 2 NOT run: he carried {} iron arrows of his own", r.arrowsBefore));
                if (const int have = CountItem(c.follower, Arrow()); have > 1) PostArrows(c.id, 1 - have);
                Enter(r, Phase::Quiver);
                return Step::Continue();
            }
            // Phase::Quiver
            if (!r.added && r.t >= kE.quiverAdd) {
                r.added = true;
                PostArrows(c.id, kArrowsBack);
            }
            if (r.t < kE.quiverLeg) return Step::Continue();
            r.releases2 = r.releases;
            const auto text = std::format("{} | leg 2 (down to 1, then {} more while worn): {} releases, clear lane {:.1f}s", r.legA, kArrowsBack, r.releases2, r.laneSec);
            if (r.releases2 >= 2) return Finish(kId, c.id, J::V::Pass, text);
            return Finish(kId, c.id, r.laneSec >= kE.quiverLeg * J::kBowLaneShare ? J::V::Fail : J::V::Retry, "he did not keep shooting after the arrows were picked up -- " + text);
        }

        Step TimeoutEquip(Ctx& c) {
            const auto it = g_eruns.find(c.id);
            return Step::Retry(it == g_eruns.end() ? std::string("timeout before it began") : "timeout; " + it->second.legA);
        }
        void TeardownEquip(RE::FormID a_id, Scratch& s) {
            if (!s.b[0]) return;
            s.b[0] = false;
            Hold(a_id, false);
            g_eruns.erase(a_id);
            // Exclusive mode: no rebuild ran while held, so the change detector still names the pre-test set and an unchanged set
            // would never be sent. Forget it, and rebuild NOW (no service runs for him in his own combat).
            Logistics::ResendEquipDeclaration(a_id);
            bool now = false;
            if (!WorldReplacing() && APMFBridge::IsEquipAuthorityClaimed(a_id)) {
                auto* a = RE::TESForm::LookupByID<RE::Actor>(a_id);
                if (const auto rec = g_followers.find(a_id); a && rec != g_followers.end()) {
                    const auto [right, left] = Actuation::ForcedHoldFor(a_id);
                    const bool leftReserved = APMFBridge::IsHealCastActive(a_id) || APMFBridge::IsOwnedCastActiveOnHand(a_id, APMFBridge::kApmfHandLeft);
                    Logistics::RefreshEquipDeclaration(a, rec->second, right, left, leftReserved, /*judgeArmor*/true, "self-test over");
                    now = true;
                }
            }
            spdlog::info("[strict] {:08X}: self-test over, his own ch.17 declaration is sent again ({})", a_id,
                         now ? "rebuilt now" : "at the next rebuild");
        }
    }

    bool DeclarationHeld(RE::FormID a_follower) {
        std::lock_guard lk(g_emx);
        return g_held.contains(a_follower);
    }

    void EquipTick(float a_dt) {
        for (auto& [id, r] : g_eruns) {
            auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
            const auto* as = a ? a->AsActorState() : nullptr;
            float held = 0.0f;
            if (!as || !a->Is3DLoaded() || IntruderHeld(id, r.token, held)) continue;
            auto* foe = r.foe ? RE::TESForm::LookupByID<RE::Actor>(r.foe) : nullptr;
            const bool live = foe && !foe->IsDead() && !foe->IsDisabled();
            const float dist = live ? a->GetPosition().GetDistance(foe->GetPosition()) : -1.0f;
            const bool fighting = live && APMFBridge::InCombat(a);
            const int shots0 = r.atk.shots;
            r.atk.Sample(static_cast<int>(as->GetAttackState()));
            const int shot = r.atk.shots - shots0;
            r.t += a_dt;
            if (fighting) {
                r.combatSec += a_dt;
                if (dist <= kE.reach) r.reachSec += a_dt;
            }
            if (r.which == Which::Staff) {
                const RE::FormID staff = Staff();
                auto* rh = a->GetEquippedObject(false);
                auto* lh = a->GetEquippedObject(true);
                if ((rh && rh->GetFormID() == staff) || (lh && lh->GetFormID() == staff)) {
                    r.staffSec += a_dt;
                    r.lastHeld = r.t;
                }
                continue;
            }
            if (r.phase != Phase::A && r.phase != Phase::Quiver) continue;
            r.releases += shot;
            // An empty quiver ends leg 1: the time after it is no gap and no lane time.
            if (r.phase == Phase::A && r.arrows > 0 && r.releases > 0 && CountItem(a, Arrow()) == 0) {
                r.emptied = true;
                continue;
            }
            r.legSec += a_dt;
            if (!live || dist < kE.onTop) r.badFoeSec += a_dt;
            const bool lane = fighting && dist >= kE.onTop && Sightline::CheckWithin(id, r.foe, 1.5f, Sightline::Basis::Own) == Sightline::Verdict::Visible;
            if (lane) r.laneSec += a_dt;
            if (shot > 0) r.gap = 0.0f;
            else if (lane) r.longestGap = std::max(r.longestGap, r.gap += a_dt);
        }
    }

    void ClearEquipState() {
        g_eruns.clear();
        std::lock_guard lk(g_emx);
        g_held.clear();
    }

    void RegisterEquip() {
        const char* ref = "deck 12-22 S1/S2";
        Register({ "strict.deny_staff", ref, "(any follower, any place) a Staff of Firebolt and an iron sword are lent; a melee foe: the denied staff is never taken",
                   240.0f, PreStaff, FixStaff, StaffStep, TimeoutEquip, TeardownEquip });
        Register({ "strict.bow_quiver", ref, "(any follower, any place) a hunting bow and 40 iron arrows are lent; an archer foe: he keeps shooting",
                   240.0f, PreQuiver, FixQuiver, QuiverStep, TimeoutEquip, TeardownEquip });
    }

}
