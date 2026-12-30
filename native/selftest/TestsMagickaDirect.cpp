// magicka.direct (dev builds only; MFO-B1174 / B1192): does a DIRECT cast of MFO cost the follower the price, once? CastSpellImmediate takes
// nothing inside the call, the engine pays a concentration channel it leaves casting, and MFO's direct road deducts the rest
// (CostParity::DirectOwed). The test casts through that road (Actuation::CastSelfDirect / CastTargetDirect), with the hand deduction off
// (g_devNoDeduct, SelfTest.h) and on, with magicka regeneration held off, reads his magicka and JUDGES it (Judge::JudgePaid): what left his
// pool against P or E x the seconds MFO's deduct sites billed (CostParity::DevEvents), never price x the test's clock.
//
// The follower is the harmless target. His health is taken down to kHurtTo before each trial so that a heal stream is not ended at full
// health (hence essential or protected only, the runner's own rule for hurting him). The two target-stream trials heal ANOTHER follower
// (essential or protected, taken down to kPartnerTo and given back); without one they are skipped. Lines: Docs/SELFTEST.md section 15.
// While he is hurt the other follower is exclusive (MagickaDirectHolds), so nothing of MFO's drinks his potion for it.
#include "selftest/SelfTest_internal.h"
#include "selftest/StrictJudge.h"
#include "CasterConsent.h"
#include "Followers.h"
#include "MainThread.h"
#include "Vocabulary.h"
#include "cast/Actuation.h"   // CastSelfDirect / CastTargetDirect, their StreamLive; CostParity.h comes with it

#include <algorithm>
#include <array>
#include <vector>

namespace MFO::SelfTest {

    namespace {
        // ── the plan ──
        // Which spell of set[0] a trial casts.
        enum Slot : int { kFfA = 0, kConc = 1, kFfB = 2, kHands = 3 };
        struct Trial { const char* part; Slot slot; bool conc, deduct, atPartner; };
        constexpr Trial kTrials[] = {
            { "a-ff", kFfA, false, false, false },   { "a-ff", kFfB, false, false, false },
            { "b-conc", kConc, true, false, false }, { "b-conc", kConc, true, false, false },
            { "c-ff", kFfA, false, true, false },    { "c-ff", kFfB, false, true, false },
            { "c-conc", kConc, true, true, false },  { "c-conc", kConc, true, true, false },
            { "d-target", kHands, true, true, true },   // the target stream
            { "d-proxy", kConc, true, true, true },     // the target stream through the delivery proxy (a self heal aimed at another)
        };
        constexpr int   kCount = static_cast<int>(std::size(kTrials));
        constexpr float kSettleSec = 1.0f, kHoldSec = 4.0f, kAfterSec = 2.0f, kHurtTo = 0.2f;
        constexpr float kPartnerTo = 0.7f;      // the recipient of a target trial: hurt, but not enough to make him drink
        constexpr float kFullHealth = 0.99f;    // a recipient this healthy ends the stream early: the trial is not judged
        constexpr float kMinFfCost = 5.0f;      // a fire and forget spell must cost more than the judge's tolerance can hide
        constexpr float kLendSec = 16.0f;       // the concentration lend, so a build that takes P + E does not run the pool dry
        constexpr int   kDeclines = 6, kMinHolds = 3;
        // Skyrim.esm local ids, read in the master 2026-12-24: SPEL FastHealing (fire and forget, self), Healing (concentration, self).
        // Candlelight and Oakflesh (fire and forget, self) stand in when there is no such heal; HealingHands (concentration, on a
        // target; Docs/ENGINE_NOTES.md 0.22). Each is checked for its shape before use.
        constexpr RE::FormID kFastHealing = 0x0002F3B8, kHealing = 0x00012FCC, kCandlelight = 0x00043324, kOakflesh = 0x0005AD5C,
                             kHealingHands = 0x0004D3F2;

        // ── what a trial gathered (written on MAIN by the posted samples, read on the WORKER) ──
        struct Got {
            float  before = -1.0f, after = -1.0f, end = -1.0f, engine = 0.0f, price = 0.0f, topUp = 0.0f, drop = 0.0f, mfo = 0.0f, sec = 0.0f;
            int    holds = 0;
            bool   done = false, full = false, skipped = false;
            double startMs = 0.0;
        };
        std::mutex                 g_magMx;   // LEAF
        std::array<Got, kCount>    g_got{};
        std::atomic<RE::FormID>    g_owner{ 0 };   // one follower measures at a time (the deduction flag is one)
        std::atomic<RE::FormID>    g_partnerHeld{ 0 };   // the other follower, from before he is first hurt until teardown (MagickaDirectHolds)

        double SteadyMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

        bool Fit(RE::SpellItem* a_s, RE::MagicSystem::CastingType a_type) {
            return a_s && a_s->data.spellType == RE::MagicSystem::SpellType::kSpell && a_s->data.delivery == RE::MagicSystem::Delivery::kSelf &&
                   a_s->data.castingType == a_type && CasterConsent::ClassifySpell(a_s) == CasterConsent::SpellKind::Heal;
        }
        // The vanilla heal when this game still has it in that shape (cheap, no rider), else one of his own; 0 = none.
        RE::FormID SpellFor(RE::Actor* a_f, RE::FormID a_vanilla, RE::MagicSystem::CastingType a_type) {
            if (auto* s = RE::TESForm::LookupByID<RE::SpellItem>(VanillaForm(a_vanilla)); Fit(s, a_type)) return s->GetFormID();
            if (auto* base = a_f->GetActorBase(); base && base->actorEffects)
                for (std::uint32_t i = 0; i < base->actorEffects->numSpells && base->actorEffects->spells; ++i)
                    if (Fit(base->actorEffects->spells[i], a_type)) return base->actorEffects->spells[i]->GetFormID();
            for (auto* s : a_f->GetActorRuntimeData().addedSpells)
                if (Fit(s, a_type)) return s->GetFormID();
            return 0;
        }
        // The two fire and forget spells: the self heal, else Candlelight, Oakflesh. One with and one without a charge time when
        // the candidates allow it; one candidate serves both tries; { 0, 0 } = none.
        std::pair<RE::FormID, RE::FormID> FfSpells(RE::Actor* a_f) {
            std::vector<RE::SpellItem*> all;
            for (const RE::FormID id : { SpellFor(a_f, kFastHealing, RE::MagicSystem::CastingType::kFireAndForget), VanillaForm(kCandlelight),
                                         VanillaForm(kOakflesh) }) {
                auto* s = id ? RE::TESForm::LookupByID<RE::SpellItem>(id) : nullptr;
                if (s && s->data.spellType == RE::MagicSystem::SpellType::kSpell && s->data.delivery == RE::MagicSystem::Delivery::kSelf &&
                    s->data.castingType == RE::MagicSystem::CastingType::kFireAndForget && s->CalculateMagickaCost(a_f) > kMinFfCost)
                    all.push_back(s);
            }
            if (all.empty()) return { 0, 0 };
            auto* a = all.front();
            auto* b = all.size() > 1 ? all[1] : a;
            for (auto* s : all)
                if ((s->data.chargeTime > 0.0f) != (a->data.chargeTime > 0.0f)) { b = s; break; }
            return { a->GetFormID(), b->GetFormID() };
        }
        // Another follower the target trials may hurt and heal; 0 = none. WORKER (the serial task, the runner's own read of g_active).
        RE::FormID PartnerFor(RE::Actor* a_f) {
            for (const auto& h : Followers::g_active) {
                auto p = h.get();
                if (!p || p.get() == a_f || p->IsDead() || !p->Is3DLoaded() || p->IsInCombat() || (!p->IsEssential() && !p->IsProtected()) ||
                    HasRunRows(p->GetFormID()))
                    continue;
                if (auto* s = RE::TESForm::LookupByID<RE::SpellItem>(VanillaForm(kHealing)); s && !Actuation::HealInReach(a_f, p.get(), s))
                    continue;
                return p->GetFormID();
            }
            return 0;
        }

        // ── main thread ──
        // Health taken down to a_to of its maximum, recorded in the ledger (given back at the end and after a load).
        void Hurt(std::uint32_t a_token, RE::Actor* a_a, float a_to) {
            auto* avo = a_a->AsActorValueOwner();
            if (!avo) return;
            const float max = avo->GetPermanentActorValue(RE::ActorValue::kHealth) +
                              a_a->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealth);
            const float dmg = avo->GetActorValue(RE::ActorValue::kHealth) - a_to * max;
            if (!(dmg > 1.0f)) return;
            avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, -dmg);
            std::lock_guard lk(g_mx);
            g_ledger.push_back({ a_token, "magicka.direct", a_a->GetFormID(), FixtureKind::Hurt, 0, static_cast<std::int32_t>(dmg * 10.0f + 0.5f), 0 });
        }
        // His effects of a_spell, dispelled.
        void Dispel(RE::Actor* a_a, RE::FormID a_spell) {
            auto* mt = a_a->AsMagicTarget();
            if (!mt) return;
            MainThread::NoteLiveRead(__FUNCTION__);   // INVARIANTS #84: a live list, main thread only
            auto* list = mt->GetActiveEffectList();
            if (!list) return;
            std::vector<RE::ActiveEffect*> hits;
            for (auto* ae : *list)   // collect first: Dispel changes the list (cast/Direct.cpp DispelSpellEffectsOn)
                if (ae && ae->spell && ae->spell->GetFormID() == a_spell) hits.push_back(ae);
            if (hits.empty()) return;
            MainThread::NoteEngineWrite("selftest.magicka-dispel");
            for (auto* ae : hits) ae->Dispel(true);
        }
        // Before a trial: (first one) regeneration off, his magicka full, his health down, the price read.
        void PostPrepare(std::uint32_t a_token, RE::FormID a_id, RE::FormID a_spell, RE::FormID a_partner, int a_trial) {
            MainThread::Post([a_token, a_id, a_spell, a_partner, a_trial]() {
                auto* a   = RE::TESForm::LookupByID<RE::Actor>(a_id);
                auto* sp  = RE::TESForm::LookupByID<RE::SpellItem>(a_spell);
                auto* avo = a ? a->AsActorValueOwner() : nullptr;
                if (!avo || !sp) return;
                if (const float rate = avo->GetActorValue(RE::ActorValue::kMagickaRate); rate > 0.0f) {
                    avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kMagickaRate, -rate);
                    {
                        std::lock_guard lk(g_mx);
                        g_ledger.push_back({ a_token, "magicka.direct", a_id, FixtureKind::NoRegen, 0, static_cast<std::int32_t>(rate * 100.0f + 0.5f), 0 });
                    }
                    spdlog::info("[magicka] {:08X} regeneration held off: MagickaRate {:.2f} -> {:.2f}", a_id, rate, avo->GetActorValue(RE::ActorValue::kMagickaRate));
                }
                if (const float lost = -a->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kMagicka); lost > 0.0f)
                    avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kMagicka, lost);
                Hurt(a_token, a, kHurtTo);
                if (auto* p = a_partner ? RE::TESForm::LookupByID<RE::Actor>(a_partner) : nullptr) Hurt(a_token, p, kPartnerTo);
                if (!kTrials[a_trial].conc) Dispel(a, a_spell);   // the already-up guard of the direct road would skip the cast
                const float engine = sp->CalculateMagickaCost(a), price = CostParity::Price(a, sp);
                spdlog::info("[magicka] {:08X} trial={} part={} spell={:08X} '{}' charge-time={:.2f} recipient={:08X} mfo-deduct={} price engine={:.2f} "
                             "parity={:.2f} pool={:.0f} (permanent {:.0f})", a_id, a_trial + 1, kTrials[a_trial].part, a_spell, FormName(a_spell),
                             sp->data.chargeTime, a_partner ? a_partner : a_id, kTrials[a_trial].deduct ? "on" : "off", engine, price,
                             avo->GetActorValue(RE::ActorValue::kMagicka), avo->GetPermanentActorValue(RE::ActorValue::kMagicka));
                std::lock_guard lk(g_magMx);
                g_got[a_trial]        = {};
                g_got[a_trial].engine = engine;
                g_got[a_trial].price  = price;
                g_got[a_trial].startMs = SteadyMs();
            });
        }
        enum class At : std::uint8_t { Before, RightAfter, Hold, ReleaseWait, End };
        void PostSample(RE::FormID a_id, int a_trial, At a_at, float a_sec, RE::FormID a_spell, RE::FormID a_partner) {
            MainThread::Post([a_id, a_trial, a_at, a_sec, a_spell, a_partner]() {
                auto* a   = RE::TESForm::LookupByID<RE::Actor>(a_id);
                auto* avo = a ? a->AsActorValueOwner() : nullptr;
                if (!avo) return;
                constexpr const char* kName[] = { "before", "right-after", "hold", "release-wait", "end" };
                const float mp = avo->GetActorValue(RE::ActorValue::kMagicka);
                spdlog::info("[magicka] {:08X} sample trial={} part={} at={} t={:.1f} magicka={:.2f} rate={:.2f} health={:.0f}%", a_id, a_trial + 1,
                             kTrials[a_trial].part, kName[static_cast<int>(a_at)], a_sec, mp, avo->GetActorValue(RE::ActorValue::kMagickaRate),
                             100.0f * Vocab::HealthPct(a));
                float topUp = 0.0f;   // cost parity's animated top-up, should the engine report this cast: MFO's money, not the engine's
                float taken = 0.0f, billed = 0.0f;   // what MFO's direct deduct sites really took, and the seconds they billed
                if (a_at == At::End) {
                    double since = 0.0;
                    {
                        std::lock_guard lk(g_magMx);
                        since = g_got[a_trial].startMs;
                    }
                    for (const auto& e : CostParity::DevEvents()) {
                        if (e.caster != a_id || e.atMs < since) continue;
                        if (e.road != CostParity::DevRoad::Direct) topUp += e.spent;
                        else if (e.spell == a_spell) { taken += e.spent; billed += e.sec; }
                    }
                }
                auto* p = a_partner ? RE::TESForm::LookupByID<RE::Actor>(a_partner) : nullptr;
                const bool full = p && Vocab::HealthPct(p) >= kFullHealth;
                std::lock_guard lk(g_magMx);
                auto& g = g_got[a_trial];
                if (full && a_at == At::Hold) g.full = true;
                if (a_at == At::Before) g.before = mp;
                if (a_at == At::RightAfter) g.after = mp;
                if (a_at == At::Hold) ++g.holds;
                if (a_at == At::End) { g.end = mp; g.topUp = topUp; g.mfo = taken; g.sec = billed; }
            });
        }

        // ── the test ── (Scratch: n[0] = trial, n[1] = phase, n[2] = since when, n[3] = cast at, n[5] = declines;
        // set[0] = the spells by Slot, 0 = none; set[1] = { the other follower for the target trials, 0 = none })
        const char* PreMagicka(Ctx& c) {
            if (const auto o = g_owner.load(); o && o != c.id) return "no other follower measuring";
            if (AreaCircleUp()) return "waiting for area.live's circle to end";
            if (c.seenFor < 5.0f) return "5 s in the party";
            if (!c.follower->Is3DLoaded()) return "the follower loaded";
            if (c.inCombat || c.follower->IsInCombat()) return "out of combat";
            if (c.follower->IsOnMount()) return "the follower on foot";
            if (!c.follower->IsEssential() && !c.follower->IsProtected()) return "an essential or protected follower (his health is taken down)";
            return nullptr;
        }
        void FixMagicka(Ctx& c, FixtureRequest& q) {
            const auto [ffA, ffB] = FfSpells(c.follower);
            const RE::FormID conc  = SpellFor(c.follower, kHealing, RE::MagicSystem::CastingType::kConcentration);
            const RE::FormID other = PartnerFor(c.follower);
            RE::FormID       hands = 0;
            if (auto* s = RE::TESForm::LookupByID<RE::SpellItem>(VanillaForm(kHealingHands));
                other && s && s->data.spellType == RE::MagicSystem::SpellType::kSpell && s->data.delivery != RE::MagicSystem::Delivery::kSelf &&
                s->data.castingType == RE::MagicSystem::CastingType::kConcentration &&
                CasterConsent::ClassifySpell(s) == CasterConsent::SpellKind::Heal)
                hands = s->GetFormID();
            c.s->set[0] = { ffA, conc, ffB, hands };   // by Slot
            c.s->set[1] = { other };
            for (const auto id : c.s->set[0]) {
                if (!id || std::find(q.spells.begin(), q.spells.end(), id) != q.spells.end()) continue;
                q.spells.push_back(id);
                q.magickaLendCover.push_back(id);
            }
            q.concLendSec = kLendSec;
            q.fillMagicka = true;
            TempRow row;   // never fires out of combat: it puts him in exclusive mode, so nothing else of MFO casts and spends
            row.cond = Vocab::kCondFoeAny;
            row.act  = Vocab::kActAttack;
            q.rows.push_back(row);
            spdlog::info("[magicka] {:08X} spells: fire-and-forget {:08X} '{}' and {:08X} '{}', concentration {:08X} '{}', on a target {:08X} '{}', "
                         "other follower {:08X}", c.id, ffA, FormName(ffA), ffB, FormName(ffB), conc, FormName(conc), hands, FormName(hands), other);
        }

        // Every trial is through: any FAIL fails, else any unjudged trial retries, else PASS (INFO when a part could not run here).
        Step Conclude() {
            std::string failed, again, skipped, passed;
            std::lock_guard lk(g_magMx);
            for (int i = 0; i < kCount; ++i) {
                const auto& t    = kTrials[i];
                const auto& g    = g_got[i];
                const auto  name = std::format(" {}({})", t.part, i + 1);
                if (g.skipped || (t.atPartner && g.full)) { skipped += name; continue; }
                if (!g.done) { again += name; continue; }
                switch (Judge::JudgePaid(t.conc, t.deduct, g.drop, g.sec, g.price, g.engine, g.end)) {
                case Judge::Paid::Pass: passed += name; break;
                case Judge::Paid::Fail:
                    failed += std::format("{} drop {:.2f}, MFO took {:.2f} over {:.2f} s, P {:.2f} E {:.2f};", name, g.drop, g.mfo, g.sec, g.price, g.engine);
                    break;
                default: again += name; break;
                }
            }
            if (!failed.empty()) return Step::Fail("the total was not the price:" + failed);
            if (!again.empty()) return Step::Retry("not judged (nothing cast, the pool ran out or samples missing):" + again);
            if (!skipped.empty()) return Step::Info("PASSED" + passed + " | SKIPPED (no such spell, no second follower, or he was healed full):" + skipped);
            return Step::Pass("the total was the price on every road:" + passed);
        }

        Step StepMagicka(Ctx& c) {
            // Claimed here, not in the fixtures: the runner may still drop a start after asking for them, and then no teardown would free it.
            if (RE::FormID none = 0; !g_owner.compare_exchange_strong(none, c.id) && none != c.id) return Step::Retry("another follower is measuring");
            auto&       s = *c.s;
            const int   i = static_cast<int>(s.n[0]);
            if (i >= kCount) return Conclude();
            if (c.inCombat) return Step::Retry("combat began");
            const Trial&     t       = kTrials[i];
            const RE::FormID spell   = s.set[0][t.slot];
            const RE::FormID other   = t.atPartner ? s.set[1][0] : 0;
            auto*            sp      = spell ? RE::TESForm::LookupByID<RE::SpellItem>(spell) : nullptr;
            auto*            partner = other ? RE::TESForm::LookupByID<RE::Actor>(other) : nullptr;
            const auto       next    = [&](double a_phase) { s.n[1] = a_phase; s.n[2] = c.elapsed; };
            const auto       skip    = [&] {
                {
                    std::lock_guard lk(g_magMx);
                    g_got[i].skipped = true;
                }
                s.n[0] = i + 1;
                next(0);
            };
            if (!sp || (t.atPartner && (!partner || !partner->Is3DLoaded() || partner->IsDead()))) { skip(); return Step::Continue(); }
            const auto cast = [&] {
                return t.atPartner ? Actuation::CastTargetDirect(c.follower, sp, partner) : Actuation::CastSelfDirect(c.follower, sp);
            };
            const auto  sample = [&](At a_at) { PostSample(c.id, i, a_at, c.elapsed, spell, other); };
            const float held   = c.elapsed - static_cast<float>(s.n[2]);
            switch (static_cast<int>(s.n[1])) {
            case 0:   // prepare (the flag stays as set until the next trial: the release's settle charge is read under it too)
                g_devNoDeduct.store(t.deduct ? 0 : c.id);
                if (other) g_partnerHeld.store(other);   // before the post that hurts him: no tick of his may drink for it
                PostPrepare(c.token, c.id, spell, other, i);
                s.n[5] = 0;
                next(1);
                break;
            case 1:   // the first cast
                if (held < kSettleSec) break;
                sample(At::Before);   // posted before the apply, run before it
                if (cast() != Actuation::SelfCast::Applied) {
                    if (++s.n[5] >= kDeclines) {
                        if (t.atPartner) { skip(); break; }
                        return Step::Retry(std::format("the direct road did not cast '{}' in {} tries", FormName(spell), kDeclines));
                    }
                    break;
                }
                sample(At::RightAfter);   // posted after the apply
                s.n[3] = c.elapsed;
                next(2);
                break;
            case 2:   // fire and forget: 2 s later. concentration: held, each step a sample
                if (t.conc) {
                    if (c.elapsed - s.n[3] < kHoldSec) {
                        (void)cast();
                        sample(At::Hold);
                        break;
                    }
                } else {
                    if (c.elapsed - s.n[3] < kAfterSec) break;
                    sample(At::End);
                }
                next(3);
                break;
            case 3:   // not asked again: the road releases the stream as stale and settles what it still owes
                if (t.atPartner ? Actuation::TargetStreamLive(c.id, spell, other) : Actuation::SelfStreamLive(c.id, spell)) {
                    if (t.conc) sample(At::ReleaseWait);
                    break;
                }
                next(4);
                break;
            case 4:
                if (t.conc) {
                    if (held < kAfterSec) break;
                    sample(At::End);
                }
                next(5);
                break;
            default: {   // the samples have run by now (a step is 0.5 s, the posts run next frame)
                std::lock_guard lk(g_magMx);
                auto& g = g_got[i];
                if (g.before < 0.0f || g.after < 0.0f || g.end < 0.0f || (t.conc && g.holds < kMinHolds)) {
                    if (held < 5.0f) break;
                } else {
                    g.done = true;
                    g.drop = g.before - g.end - g.topUp;
                    const auto verdict = Judge::JudgePaid(t.conc, t.deduct, g.drop, g.sec, g.price, g.engine, g.end);
                    spdlog::info("[magicka] {:08X} VERDICT trial={} part={} mfo-deduct={} {} before={:.2f} right-after={:.2f} end={:.2f} drop={:.2f} "
                                 "billed-seconds={:.2f} mfo-took={:.2f} top-up={:.2f} price engine={:.2f} parity={:.2f} hold-samples={} "
                                 "recipient-full={} engine-pays={}", c.id, i + 1, t.part, t.deduct ? "on" : "off",
                                 verdict == Judge::Paid::Pass ? "ok" : verdict == Judge::Paid::Fail ? "WRONG" : "not-judged", g.before, g.after,
                                 g.end, g.drop, g.sec, g.mfo, g.topUp, g.engine, g.price, g.holds, g.full,
                                 Judge::EnginePays(g.drop, g.mfo, g.price) ? "yes" : "no");
                }
                s.n[0] = i + 1;
                next(0);
                break;
            }
            }
            return Step::Continue();
        }
        void DownMagicka(RE::FormID a_id, Scratch&) {
            if (g_owner.load() != a_id) return;
            g_devNoDeduct.store(0);
            g_partnerHeld.store(0);   // the ledger's hurt entry still holds him until his health is back
            g_owner.store(0);
        }
    }

    // ANY THREAD (Setup.cpp ExclusiveActive). A follower this test hurt is exclusive: no row, IAUS or logistics of his may drink HIS
    // potion for it. The ledger entry outlives teardown until the health is given back, and it comes back with a mid-run save.
    bool MagickaDirectHolds(RE::FormID a_follower) {
        if (a_follower && g_partnerHeld.load() == a_follower) return true;
        std::lock_guard lk(g_mx);
        for (const auto& f : g_ledger)
            if (f.follower == a_follower && f.kind == FixtureKind::Hurt && f.testId == "magicka.direct") return true;
        return false;
    }

    void RegisterMagickaDirect() {
        auto def = Peaceful({ "magicka.direct", "MFO-B1192",
                              "(self-setup) an essential or protected follower out of combat: casts through the direct road, the magicka taken judged", 180.0f, &PreMagicka,
                              &FixMagicka, &StepMagicka, nullptr, &DownMagicka });
        def.quiet = true;   // the other follower takes part: he starts no test of his own mid-trial
        Register(def);
    }

    void ClearMagickaDirectState() {
        g_devNoDeduct.store(0);
        g_partnerHeld.store(0);
        g_owner.store(0);
        std::lock_guard lk(g_magMx);
        g_got = {};
    }
}
