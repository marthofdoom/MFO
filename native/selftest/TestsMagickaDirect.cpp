// magicka.direct (dev builds only; MFO-B1174): does a DIRECT cast of MFO cost magicka once, twice or not at all? CastSpellImmediate may
// charge the caster itself (ENGINE_NOTES 0.9 says so, 0.22 measured package casts as free) and MFO's direct road deducts by hand. The test
// casts a self heal of each casting type through that road (Actuation::CastSelfDirect), with the hand deduction off (g_devNoDeduct,
// SelfTest.h) and on, with magicka regeneration held off, and reads his magicka. It MEASURES: PASS = every sample is there.
//
// The follower is the harmless target. His health is taken down to kHurtTo before each trial so that a heal stream is not ended at full
// health (hence essential or protected only, the runner's own rule for hurting him). Lines: Docs/SELFTEST.md section 15.
#include "selftest/SelfTest_internal.h"
#include "selftest/StrictJudge.h"
#include "CasterConsent.h"
#include "MainThread.h"
#include "Vocabulary.h"
#include "cast/Actuation.h"   // CastSelfDirect, SelfStreamLive; CostParity.h comes with it

#include <array>

namespace MFO::SelfTest {

    namespace {
        // ── the plan ──
        struct Trial { const char* part; bool conc, deduct; };
        constexpr Trial kTrials[] = {
            { "a-ff", false, false },  { "a-ff", false, false },  { "b-conc", true, false }, { "b-conc", true, false },
            { "c-ff", false, true },   { "c-ff", false, true },   { "c-conc", true, true },  { "c-conc", true, true },
        };
        constexpr int   kCount = static_cast<int>(std::size(kTrials));
        constexpr float kSettleSec = 1.0f, kHoldSec = 4.0f, kAfterSec = 2.0f, kHurtTo = 0.2f;
        constexpr int   kDeclines = 6, kMinHolds = 3;
        // Skyrim.esm local ids, read in the master 2026-12-24: SPEL FastHealing (fire and forget, self), Healing (concentration, self).
        constexpr RE::FormID kFastHealing = 0x0002F3B8, kHealing = 0x00012FCC;

        // ── what a trial gathered (written on MAIN by the posted samples, read on the WORKER) ──
        struct Got {
            float  before = -1.0f, after = -1.0f, end = -1.0f, engine = 0.0f, price = 0.0f, topUp = 0.0f, drop = 0.0f, mfo = 0.0f;
            int    holds = 0;
            bool   done = false;
            double startMs = 0.0;
        };
        std::mutex                 g_magMx;   // LEAF
        std::array<Got, kCount>    g_got{};
        std::atomic<RE::FormID>    g_owner{ 0 };   // one follower measures at a time (the deduction flag is one)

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

        // ── main thread ──
        // Before a trial: (first one) regeneration off, his magicka full, his health down, the price read.
        void PostPrepare(std::uint32_t a_token, RE::FormID a_id, RE::FormID a_spell, int a_trial) {
            MainThread::Post([a_token, a_id, a_spell, a_trial]() {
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
                const float max = avo->GetPermanentActorValue(RE::ActorValue::kHealth) +
                                  a->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealth);
                if (const float dmg = avo->GetActorValue(RE::ActorValue::kHealth) - kHurtTo * max; dmg > 1.0f) {
                    avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, -dmg);
                    std::lock_guard lk(g_mx);
                    g_ledger.push_back({ a_token, "magicka.direct", a_id, FixtureKind::Hurt, 0, static_cast<std::int32_t>(dmg * 10.0f + 0.5f), 0 });
                }
                const float engine = sp->CalculateMagickaCost(a), price = CostParity::Price(a, sp);
                spdlog::info("[magicka] {:08X} trial={} part={} spell={:08X} '{}' mfo-deduct={} price engine={:.2f} parity={:.2f} pool={:.0f} (permanent {:.0f})",
                             a_id, a_trial + 1, kTrials[a_trial].part, a_spell, FormName(a_spell), kTrials[a_trial].deduct ? "on" : "off", engine, price,
                             avo->GetActorValue(RE::ActorValue::kMagicka), avo->GetPermanentActorValue(RE::ActorValue::kMagicka));
                std::lock_guard lk(g_magMx);
                g_got[a_trial]        = {};
                g_got[a_trial].engine = engine;
                g_got[a_trial].price  = price;
                g_got[a_trial].startMs = SteadyMs();
            });
        }
        enum class At : std::uint8_t { Before, RightAfter, Hold, ReleaseWait, End };
        void PostSample(RE::FormID a_id, int a_trial, At a_at, float a_sec) {
            MainThread::Post([a_id, a_trial, a_at, a_sec]() {
                auto* a   = RE::TESForm::LookupByID<RE::Actor>(a_id);
                auto* avo = a ? a->AsActorValueOwner() : nullptr;
                if (!avo) return;
                constexpr const char* kName[] = { "before", "right-after", "hold", "release-wait", "end" };
                const float mp = avo->GetActorValue(RE::ActorValue::kMagicka);
                spdlog::info("[magicka] {:08X} sample trial={} part={} at={} t={:.1f} magicka={:.2f} rate={:.2f} health={:.0f}%", a_id, a_trial + 1,
                             kTrials[a_trial].part, kName[static_cast<int>(a_at)], a_sec, mp, avo->GetActorValue(RE::ActorValue::kMagickaRate),
                             100.0f * Vocab::HealthPct(a));
                float topUp = 0.0f;   // cost parity's animated top-up, should the engine report this cast: MFO's money, not the engine's
                if (a_at == At::End) {
                    double since = 0.0;
                    {
                        std::lock_guard lk(g_magMx);
                        since = g_got[a_trial].startMs;
                    }
                    for (const auto& e : CostParity::DevEvents())
                        if (e.caster == a_id && e.road != CostParity::DevRoad::Direct && e.atMs >= since) topUp += e.spent;
                }
                std::lock_guard lk(g_magMx);
                auto& g = g_got[a_trial];
                if (a_at == At::Before) g.before = mp;
                if (a_at == At::RightAfter) g.after = mp;
                if (a_at == At::Hold) ++g.holds;
                if (a_at == At::End) { g.end = mp; g.topUp = topUp; }
            });
        }

        // ── the test ── (Scratch: n[0] = trial, n[1] = phase, n[2] = since when, n[3] = cast at, n[4] = billed seconds, n[5] = declines;
        // set[0] = { fire-and-forget spell, concentration spell }, 0 = none)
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
            const RE::FormID ff   = SpellFor(c.follower, kFastHealing, RE::MagicSystem::CastingType::kFireAndForget);
            const RE::FormID conc = SpellFor(c.follower, kHealing, RE::MagicSystem::CastingType::kConcentration);
            c.s->set[0]           = { ff, conc };
            for (const auto id : c.s->set[0]) {
                if (!id) continue;
                q.spells.push_back(id);
                q.magickaLendCover.push_back(id);
            }
            q.fillMagicka = true;
            TempRow row;   // never fires out of combat: it puts him in exclusive mode, so nothing else of MFO casts and spends
            row.cond = Vocab::kCondFoeAny;
            row.act  = Vocab::kActAttack;
            q.rows.push_back(row);
            spdlog::info("[magicka] {:08X} spells: fire-and-forget {:08X} '{}', concentration {:08X} '{}'", c.id, ff, FormName(ff), conc, FormName(conc));
        }

        // Every trial is through: a verdict line per part, then PASS when all samples are there.
        Step Conclude(Ctx& c) {
            std::string missing, skipped, text;
            std::lock_guard lk(g_magMx);
            for (int i = 0; i < kCount; i += 2) {   // the two tries of a part lie side by side
                const auto& t = kTrials[i];
                if (!c.s->set[0][t.conc ? 1 : 0]) { skipped += std::format(" {}", t.part); continue; }
                const auto& x = g_got[i];
                const auto& y = g_got[i + 1];
                if (!x.done || !y.done) { missing += std::format(" {}", t.part); continue; }
                const bool pays = Judge::EnginePays((x.drop + y.drop) / 2.0f, (x.mfo + y.mfo) / 2.0f, x.price);
                spdlog::info("[magicka] {:08X} VERDICT part={} mfo-deduct={} engine-pays={} (drop {:.2f} and {:.2f}; MFO's own charge {:.2f} and {:.2f}; price engine "
                             "{:.2f} parity {:.2f})", c.id, t.part, t.deduct ? "on" : "off", pays ? "yes" : "no", x.drop, y.drop, x.mfo, y.mfo, x.engine, x.price);
                text += std::format("{}{} engine-pays={}", text.empty() ? "" : "; ", t.part, pays ? "yes" : "no");
            }
            if (!missing.empty()) return Step::Retry("samples are missing for" + missing);
            if (!skipped.empty()) return Step::Info(std::format("MEASURED {} | SKIPPED (no self heal of that casting type):{}", text, skipped));
            return Step::Pass("all samples there: " + text);
        }

        Step StepMagicka(Ctx& c) {
            // Claimed here, not in the fixtures: the runner may still drop a start after asking for them, and then no teardown would free it.
            if (RE::FormID none = 0; !g_owner.compare_exchange_strong(none, c.id) && none != c.id) return Step::Retry("another follower is measuring");
            auto&       s = *c.s;
            const int   i = static_cast<int>(s.n[0]);
            if (i >= kCount) return Conclude(c);
            if (c.inCombat) return Step::Retry("combat began");
            const Trial&     t     = kTrials[i];
            const RE::FormID spell = s.set[0][t.conc ? 1 : 0];
            auto*            sp    = spell ? RE::TESForm::LookupByID<RE::SpellItem>(spell) : nullptr;
            const auto       next  = [&](double a_phase) { s.n[1] = a_phase; s.n[2] = c.elapsed; };
            if (!sp) { s.n[0] = i + 1; next(0); return Step::Continue(); }
            const float held = c.elapsed - static_cast<float>(s.n[2]);
            switch (static_cast<int>(s.n[1])) {
            case 0:   // prepare (the flag stays as set until the next trial: the release's settle charge is read under it too)
                g_devNoDeduct.store(t.deduct ? 0 : c.id);
                PostPrepare(c.token, c.id, spell, i);
                s.n[5] = 0;
                next(1);
                break;
            case 1:   // the first cast
                if (held < kSettleSec) break;
                PostSample(c.id, i, At::Before, c.elapsed);   // posted before the apply, run before it
                if (Actuation::CastSelfDirect(c.follower, sp) != Actuation::SelfCast::Applied) {
                    if (++s.n[5] >= kDeclines) return Step::Retry(std::format("the direct road did not cast '{}' in {} tries", FormName(spell), kDeclines));
                    break;
                }
                PostSample(c.id, i, At::RightAfter, c.elapsed);   // posted after the apply
                s.n[3] = c.elapsed;
                next(2);
                break;
            case 2:   // fire and forget: 2 s later. concentration: held, each step a sample
                if (t.conc) {
                    if (c.elapsed - s.n[3] < kHoldSec) {
                        (void)Actuation::CastSelfDirect(c.follower, sp);
                        PostSample(c.id, i, At::Hold, c.elapsed);
                        break;
                    }
                } else {
                    if (c.elapsed - s.n[3] < kAfterSec) break;
                    PostSample(c.id, i, At::End, c.elapsed);
                }
                next(3);
                break;
            case 3:   // not asked again: the road releases the stream as stale and settles what it still owes
                if (Actuation::SelfStreamLive(c.id, spell)) {
                    if (t.conc) PostSample(c.id, i, At::ReleaseWait, c.elapsed);
                    break;
                }
                s.n[4] = c.elapsed - s.n[3];   // the seconds MFO billed
                next(4);
                break;
            case 4:
                if (t.conc) {
                    if (held < kAfterSec) break;
                    PostSample(c.id, i, At::End, c.elapsed);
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
                    g.mfo  = t.deduct ? g.price * (t.conc ? static_cast<float>(s.n[4]) : 1.0f) : 0.0f;
                    spdlog::info("[magicka] {:08X} trial={} part={} mfo-deduct={} before={:.2f} right-after={:.2f} end={:.2f} drop={:.2f} seconds={:.1f} "
                                 "mfo-charge={:.2f} top-up={:.2f} hold-samples={} engine-pays={}", c.id, i + 1, t.part, t.deduct ? "on" : "off", g.before, g.after,
                                 g.end, g.drop, t.conc ? s.n[4] : 0.0, g.mfo, g.topUp, g.holds, Judge::EnginePays(g.drop, g.mfo, g.price) ? "yes" : "no");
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
            g_owner.store(0);
        }
    }

    void RegisterMagickaDirect() {
        Register(Peaceful({ "magicka.direct", "MFO-B1174",
                            "(self-setup) an essential or protected follower out of combat: self heals through the direct road, his magicka read", 115.0f, &PreMagicka,
                            &FixMagicka, &StepMagicka, nullptr, &DownMagicka }));
    }

    void ClearMagickaDirectState() {
        g_devNoDeduct.store(0);
        g_owner.store(0);
        std::lock_guard lk(g_magMx);
        g_got = {};
    }
}
