// magicka.direct (dev builds only; MFO-B1174 / B1192): does a DIRECT cast of MFO cost the follower the price, once? CastSpellImmediate takes
// nothing inside the call, the engine pays a concentration channel it leaves casting, and MFO's direct road deducts the rest
// (CostParity::DirectOwed). The test casts through that road (Actuation::CastSelfDirect / CastTargetDirect) a HELD spell, with the hand
// deduction off (g_devNoDeduct, SelfTest.h) and on, with magicka regeneration held off, reads his magicka and JUDGES it (Judge::JudgePaid):
// what left his pool against P or E x the seconds MFO's deduct sites billed (CostParity::DevEvents), never price x the test's clock.
//
// The follower is the harmless target and nobody is hurt. A heal stream is not started on, and ends at, a full recipient: for the held
// trials SelfTest::g_devHoldFull switches that off for this caster, so the channel does not depend on anybody's health. A trial is judged
// only if the channel was live at every hold sample and the release was the expected one. e-full (flag off, him full) must be refused and
// cost nothing; e-cut (flag cleared half a second in, him full) must end as heal-full inside the first second and still cost P for it.
// The two target-stream trials heal ANOTHER follower; without one they are skipped. Lines: Docs/SELFTEST.md section 15.
#include "selftest/SelfTest_internal.h"
#include "selftest/StrictJudge.h"
#include "CasterConsent.h"
#include "Followers.h"
#include "MainThread.h"
#include "Vocabulary.h"
#include "cast/Actuation.h"   // CastSelfDirect / CastTargetDirect, their StreamLive; CostParity.h comes with it

#include <algorithm>
#include <array>
#include <string_view>
#include <vector>

namespace MFO::SelfTest {

    namespace {
        // ── the plan ──
        // Which spell of set[0] a trial casts.
        enum Slot : int { kConc = 0, kHands = 1 };
        enum class Kind : std::uint8_t { Held, Full, Cut };   // held 4 s; asked on a full recipient; cut inside the first second
        struct Trial { const char* part; Slot slot; Kind kind; bool deduct, atPartner; };
        constexpr Trial kTrials[] = {
            { "b-conc", kConc, Kind::Held, false, false },
            { "c-conc", kConc, Kind::Held, true, false },
            { "d-target", kHands, Kind::Held, true, true },   // the target stream
            { "d-proxy", kConc, Kind::Held, true, true },     // the target stream through the delivery proxy (a self heal aimed at another)
            { "e-full", kConc, Kind::Full, true, false },
            { "e-cut", kConc, Kind::Cut, true, false },
        };
        constexpr int   kCount = static_cast<int>(std::size(kTrials));
        constexpr float kSettleSec = 1.0f, kHoldSec = 4.0f, kAfterSec = 2.0f;
        constexpr float kCutBilledSec = 1.001f;   // e-cut billed more = it was released after the prepaid second
        constexpr float kLendSec = 16.0f;       // the concentration lend, so a build that takes P + E does not run the pool dry
        constexpr int   kDeclines = 6, kMinHolds = 3;
        // Skyrim.esm local ids, read in the master 2026-12-24: SPEL Healing (concentration, self); HealingHands (concentration, on a
        // target; Docs/ENGINE_NOTES.md 0.22). Each is checked for its shape before use.
        constexpr RE::FormID kHealing = 0x00012FCC, kHealingHands = 0x0004D3F2;

        // ── what a trial gathered (written on MAIN by the posted samples, read on the WORKER) ──
        struct Got {
            float       before = -1.0f, after = -1.0f, end = -1.0f, engine = 0.0f, price = 0.0f, topUp = 0.0f, drop = 0.0f, mfo = 0.0f, sec = 0.0f;
            int         holds = 0;
            bool        done = false, skipped = false;
            bool        noChannel = false;        // a hold sample found no live channel
            bool        released = false;         // a settle recorded its release reason
            const char* otherRelease = nullptr;   // a release reason that is not the one the trial expects
            bool        hurt = false, declined = false;   // at the first cast (worker): he was not full; the road said Declined
            double      startMs = 0.0;
        };
        std::mutex                 g_magMx;   // LEAF
        std::array<Got, kCount>    g_got{};
        std::atomic<RE::FormID>    g_owner{ 0 };   // one follower measures at a time (the two flags are one each)

        // nullptr = judge it; else why not.
        const char* NotJudged(const Trial& t, const Got& g) {
            if (!g.done) return "nothing cast or samples missing";
            if (t.kind != Kind::Held && g.hurt) return "he was hurt";
            if (t.kind == Kind::Full) return nullptr;
            if (g.noChannel) return "no live channel";
            if (g.otherRelease) return g.otherRelease;
            // e-cut: the settle that records the release is posted only for the unused rest itself, so its absence IS the fault: judge the drop.
            if (!g.released && t.kind != Kind::Cut) return "no release recorded";
            if (t.kind == Kind::Cut && g.sec > kCutBilledSec) return "released after the first second";
            return nullptr;
        }
        Judge::Paid Verdict(const Trial& t, const Got& g) {
            if (NotJudged(t, g)) return Judge::Paid::Retry;
            if (t.kind == Kind::Full) return Judge::JudgeNoCast(g.declined, g.drop);
            return Judge::JudgePaid(true, t.deduct, g.drop, g.sec, g.price, g.engine, g.end);
        }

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
        // Another follower the target trials may cast at; 0 = none. WORKER (the serial task, the runner's own read of g_active).
        RE::FormID PartnerFor(RE::Actor* a_f) {
            for (const auto& h : Followers::g_active) {
                auto p = h.get();
                if (!p || p.get() == a_f || p->IsDead() || !p->Is3DLoaded() || p->IsInCombat() || HasRunRows(p->GetFormID()))
                    continue;
                if (auto* s = RE::TESForm::LookupByID<RE::SpellItem>(VanillaForm(kHealing)); s && !Actuation::HealInReach(a_f, p.get(), s))
                    continue;
                return p->GetFormID();
            }
            return 0;
        }

        // ── main thread ──
        // Before a trial: (first one) regeneration off, his magicka full, the price read.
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
        void PostSample(RE::FormID a_id, int a_trial, At a_at, float a_sec, RE::FormID a_spell) {
            MainThread::Post([a_id, a_trial, a_at, a_sec, a_spell]() {
                auto* a   = RE::TESForm::LookupByID<RE::Actor>(a_id);
                auto* avo = a ? a->AsActorValueOwner() : nullptr;
                if (!avo) return;
                constexpr const char* kName[] = { "before", "right-after", "hold", "release-wait", "end" };
                const float mp = avo->GetActorValue(RE::ActorValue::kMagicka);
                const Trial& t = kTrials[a_trial];
                bool channel = false;   // the instant caster is casting the stream's form (its proxy for d-proxy)
                if (a_at == At::Hold) {
                    auto* mc  = a->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant);
                    auto* cur = mc ? mc->currentSpell : nullptr;
                    if (cur && mc->state.get() == RE::MagicCaster::State::kCasting) {
                        channel = cur->GetFormID() == a_spell;
                        if (!channel && t.atPartner && t.slot == kConc) {
                            const auto proxies = Actuation::ConcProxyForms();
                            channel = std::find(proxies.begin(), proxies.end(), cur->GetFormID()) != proxies.end();
                        }
                    }
                }
                spdlog::info("[magicka] {:08X} sample trial={} part={} at={} t={:.1f} magicka={:.2f} rate={:.2f} health={:.0f}%{}", a_id, a_trial + 1,
                             t.part, kName[static_cast<int>(a_at)], a_sec, mp, avo->GetActorValue(RE::ActorValue::kMagickaRate),
                             100.0f * Vocab::HealthPct(a), a_at != At::Hold ? "" : channel ? " channel=yes" : " channel=no");
                float topUp = 0.0f;   // cost parity's animated top-up, should the engine report this cast: MFO's money, not the engine's
                float taken = 0.0f, billed = 0.0f;   // what MFO's direct deduct sites really took, and the seconds they billed
                bool        released = false;
                const char* other = nullptr;
                const std::string_view want = t.kind == Kind::Cut ? "heal-full" : "stale";
                if (a_at == At::End) {
                    double since = 0.0;
                    {
                        std::lock_guard lk(g_magMx);
                        since = g_got[a_trial].startMs;
                    }
                    for (const auto& e : CostParity::DevEvents()) {
                        if (e.caster != a_id || e.atMs < since) continue;
                        if (e.road != CostParity::DevRoad::Direct) topUp += e.spent;
                        else if (e.spell == a_spell) {
                            taken += e.spent;
                            billed += e.sec;
                            if (e.release) {
                                released = true;
                                if (want != e.release) other = e.release;
                            }
                        }
                    }
                }
                std::lock_guard lk(g_magMx);
                auto& g = g_got[a_trial];
                if (a_at == At::Before) g.before = mp;
                if (a_at == At::RightAfter) g.after = mp;
                if (a_at == At::Hold) { ++g.holds; g.noChannel = g.noChannel || !channel; }
                if (a_at == At::End) { g.end = mp; g.topUp = topUp; g.mfo = taken; g.sec = billed; g.released = released; g.otherRelease = other; }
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
            return nullptr;
        }
        void FixMagicka(Ctx& c, FixtureRequest& q) {
            const RE::FormID conc  = SpellFor(c.follower, kHealing, RE::MagicSystem::CastingType::kConcentration);
            const RE::FormID other = PartnerFor(c.follower);
            RE::FormID       hands = 0;
            if (auto* s = RE::TESForm::LookupByID<RE::SpellItem>(VanillaForm(kHealingHands));
                other && s && s->data.spellType == RE::MagicSystem::SpellType::kSpell && s->data.delivery != RE::MagicSystem::Delivery::kSelf &&
                s->data.castingType == RE::MagicSystem::CastingType::kConcentration &&
                CasterConsent::ClassifySpell(s) == CasterConsent::SpellKind::Heal)
                hands = s->GetFormID();
            c.s->set[0] = { conc, hands };   // by Slot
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
            spdlog::info("[magicka] {:08X} spells: concentration {:08X} '{}', on a target {:08X} '{}', other follower {:08X}", c.id, conc,
                         FormName(conc), hands, FormName(hands), other);
        }

        // Every trial is through: any FAIL fails, else any unjudged trial retries, else PASS (INFO when a part could not run here).
        Step Conclude() {
            std::string failed, again, skipped, passed;
            std::lock_guard lk(g_magMx);
            for (int i = 0; i < kCount; ++i) {
                const auto& t    = kTrials[i];
                const auto& g    = g_got[i];
                const auto  name = std::format(" {}({})", t.part, i + 1);
                if (g.skipped) { skipped += name; continue; }
                switch (Verdict(t, g)) {
                case Judge::Paid::Pass: passed += name; break;
                case Judge::Paid::Fail:
                    failed += std::format("{} drop {:.2f}, MFO took {:.2f} over {:.2f} s, P {:.2f} E {:.2f};", name, g.drop, g.mfo, g.sec, g.price, g.engine);
                    break;
                default: again += std::format("{} ({})", name, NotJudged(t, g) ? NotJudged(t, g) : "the pool ran out"); break;
                }
            }
            if (!failed.empty()) return Step::Fail("the total was not the price:" + failed);
            if (!again.empty()) return Step::Retry("not judged:" + again);
            if (!skipped.empty()) return Step::Info("PASSED" + passed + " | SKIPPED (no such spell or no second follower):" + skipped);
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
            const auto  sample = [&](At a_at) { PostSample(c.id, i, a_at, c.elapsed, spell); };
            const float held   = c.elapsed - static_cast<float>(s.n[2]);
            switch (static_cast<int>(s.n[1])) {
            case 0:   // prepare (the no-deduct flag stays as set until the next trial: the release's settle charge is read under it too)
                g_devNoDeduct.store(t.deduct ? 0 : c.id);
                g_devHoldFull.store(t.kind == Kind::Full ? 0 : c.id);
                PostPrepare(c.token, c.id, spell, other, i);
                s.n[5] = 0;
                next(1);
                break;
            case 1: {   // the first cast
                if (held < kSettleSec) break;
                sample(At::Before);   // posted before the apply, run before it
                const bool hurt     = !(Vocab::HealthPct(c.follower) >= Vocab::kHealFull);   // the read HealStreamDone makes
                const bool declined = cast() == Actuation::SelfCast::Declined;
                if (t.kind != Kind::Full && declined) {
                    if (++s.n[5] >= kDeclines) {
                        if (t.atPartner) { skip(); break; }
                        return Step::Retry(std::format("the direct road did not cast '{}' in {} tries", FormName(spell), kDeclines));
                    }
                    break;
                }
                {
                    std::lock_guard lk(g_magMx);
                    g_got[i].hurt     = hurt;
                    g_got[i].declined = declined;
                }
                sample(At::RightAfter);   // posted after the apply
                s.n[3] = c.elapsed;
                next(2);
                break;
            }
            case 2:   // held: each step a sample. e-cut: one sample, then the flag off so this tick's reconcile releases. e-full: nothing
                if (t.kind == Kind::Held && c.elapsed - s.n[3] < kHoldSec) {
                    (void)cast();
                    sample(At::Hold);
                    break;
                }
                if (t.kind == Kind::Cut) {
                    sample(At::Hold);
                    g_devHoldFull.store(0);
                }
                next(3);
                break;
            case 3:   // not asked again: the road releases the stream as stale and settles what it still owes
                if (t.atPartner ? Actuation::TargetStreamLive(c.id, spell, other) : Actuation::SelfStreamLive(c.id, spell)) {
                    sample(At::ReleaseWait);
                    break;
                }
                next(4);
                break;
            case 4:
                if (held < kAfterSec) break;
                sample(At::End);
                next(5);
                break;
            default: {   // the samples have run by now (a step is 0.5 s, the posts run next frame)
                std::lock_guard lk(g_magMx);
                auto& g = g_got[i];
                const int minHolds = t.kind == Kind::Held ? kMinHolds : t.kind == Kind::Cut ? 1 : 0;
                if (g.before < 0.0f || g.after < 0.0f || g.end < 0.0f || g.holds < minHolds) {
                    if (held < 5.0f) break;
                } else {
                    g.done = true;
                    g.drop = g.before - g.end - g.topUp;
                    const auto verdict = Verdict(t, g);
                    const char* why = NotJudged(t, g);
                    spdlog::info("[magicka] {:08X} VERDICT trial={} part={} mfo-deduct={} {} before={:.2f} right-after={:.2f} end={:.2f} drop={:.2f} "
                                 "billed-seconds={:.2f} mfo-took={:.2f} top-up={:.2f} price engine={:.2f} parity={:.2f} hold-samples={} "
                                 "channel={} declined={} engine-pays={}{}{}", c.id, i + 1, t.part, t.deduct ? "on" : "off",
                                 verdict == Judge::Paid::Pass ? "ok" : verdict == Judge::Paid::Fail ? "WRONG" : "not-judged", g.before, g.after,
                                 g.end, g.drop, g.sec, g.mfo, g.topUp, g.engine, g.price, g.holds,
                                 g.holds == 0 ? "-" : g.noChannel ? "no" : "yes", g.declined,
                                 Judge::EnginePays(g.drop, g.mfo, g.price) ? "yes" : "no", why ? " why=" : "", why ? why : "");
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
            g_devHoldFull.store(0);
            g_owner.store(0);
        }
    }

    // ANY THREAD (Setup.cpp ExclusiveActive). A follower an EARLIER build of this test hurt is exclusive until his health is given back:
    // the ledger entry comes back with a mid-run save. This build hurts nobody.
    bool MagickaDirectHolds(RE::FormID a_follower) {
        std::lock_guard lk(g_mx);
        for (const auto& f : g_ledger)
            if (f.follower == a_follower && f.kind == FixtureKind::Hurt && f.testId == "magicka.direct") return true;
        return false;
    }

    void RegisterMagickaDirect() {
        auto def = Peaceful({ "magicka.direct", "MFO-B1192",
                              "(self-setup) a follower out of combat: held casts through the direct road, the magicka taken judged", 180.0f, &PreMagicka,
                              &FixMagicka, &StepMagicka, nullptr, &DownMagicka });
        def.quiet = true;   // the other follower takes part: he starts no test of his own mid-trial
        Register(def);
    }

    void ClearMagickaDirectState() {
        g_devNoDeduct.store(0);
        g_devHoldFull.store(0);
        g_owner.store(0);
        std::lock_guard lk(g_magMx);
        g_got = {};
    }
}
