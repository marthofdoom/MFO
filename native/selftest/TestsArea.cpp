// area.census, [use-kinds] and area.live (dev builds only; Docs/SELFTEST.md section 16; iaus-five plan slice F5-R2).
//
// area.census reads the RECORDS of every castable spell of this load order (main thread, kPerFrame a frame) and says whether its area moves with the
// caster, stays, or is over at once (AreaCalc.h). Nothing is cast and nothing is written but log lines.
// area.live is the one check in the world: the follower gets a helping circle (it heals and turns undead, it harms nobody), walks away in a small
// fight, and the circle's own reference is watched. A cloak is not cast: every cloak of the base game hurts what stands near.
#include "selftest/AreaCalc.h"
#include "selftest/SelfTest_internal.h"
#include "MainThread.h"
#include "apmf/APMFBridge.h"
#include "cast/Actuation.h"
#include "iaus/Prune.h"

#include <array>
#include <cmath>
#include <map>

namespace MFO::SelfTest {

    namespace {
        namespace AC = AreaCalc;
        namespace Prune = Iaus::Prune;
        using Arch = RE::EffectArchetypes::ArchetypeID;
        using AV   = RE::ActorValue;
        static_assert(static_cast<int>(Arch::kValueModifier) == AC::Arch::kValue && static_cast<int>(Arch::kDualValueModifier) == AC::Arch::kDualValue &&
                      static_cast<int>(Arch::kLight) == AC::Arch::kLight && static_cast<int>(Arch::kDarkness) == AC::Arch::kDarkness &&
                      static_cast<int>(Arch::kNightEye) == AC::Arch::kNightEye && static_cast<int>(Arch::kDetectLife) == AC::Arch::kDetectLife &&
                      static_cast<int>(Arch::kTelekinesis) == AC::Arch::kTelekinesis && static_cast<int>(Arch::kParalysis) == AC::Arch::kParalysis &&
                      static_cast<int>(Arch::kValueAndParts) == AC::Arch::kValueAndParts && static_cast<int>(Arch::kPeakValueModifier) == AC::Arch::kPeakValue &&
                      static_cast<int>(Arch::kSlowTime) == AC::Arch::kSlowTime);
        static_assert(static_cast<int>(AV::kSpeedMult) == AC::Av::kSpeedMult && static_cast<int>(AV::kDamageResist) == AC::Av::kDamageResist &&
                      static_cast<int>(AV::kPoisonResist) == AC::Av::kPoisonResist && static_cast<int>(AV::kResistDisease) == AC::Av::kResistDisease &&
                      static_cast<int>(AV::kNightEye) == AC::Av::kNightEye && static_cast<int>(AV::kWaterBreathing) == AC::Av::kWaterBreathing &&
                      static_cast<int>(AV::kWaterWalking) == AC::Av::kWaterWalking);

        constexpr std::size_t kPerFrame = 100;                     // spells a frame
        constexpr int         kLines[]  = { 0, 40, 60, 15, 40 };   // spell lines per kind (none, follows, fixed, instant, unknown); all are counted
        constexpr int         kNames    = 6;                       // names per use

        // ── the records ──
        void ReadHazard(const RE::BGSHazard* a_h, std::uint32_t a_efitFeet, AC::Fx& a_out) {
            const auto& d = a_h->data;
            a_out.hazardRadius   = std::max(a_out.hazardRadius, Prune::HazardFootprintUnits(d.flags.any(RE::BGSHazardData::BGSHazardFlags::kInheritRadius), a_efitFeet, d.radius));
            a_out.hazardLife     = std::max(a_out.hazardLife, d.lifetime);
            a_out.hazardInherits = d.flags.any(RE::BGSHazardData::BGSHazardFlags::kInheritDuration);
        }
        void ReadExplosion(const RE::BGSExplosion* a_e, std::uint32_t a_efitFeet, AC::Fx& a_out) {
            if (!a_e) return;
            if (a_e->data.damage > 0.0f || a_e->formEnchanting) {
                a_out.explosion       = true;
                a_out.explosionRadius = std::max(a_out.explosionRadius, a_e->data.radius);
            }
            // What the explosion puts down is a form of any kind; the fork's type name for the field is a guess, so only its form type is asked.
            if (auto* placed = reinterpret_cast<RE::TESForm*>(a_e->data.impactPlacedObject))
                if (const auto* h = placed->As<RE::BGSHazard>()) {
                    a_out.groundHazard = true;
                    ReadHazard(h, a_efitFeet, a_out);
                }
        }
        AC::Answer AreaOf(RE::SpellItem* a_sp, const Actuation::SpellArchetype& a_arch) {
            AC::SpellIn in;
            in.self   = a_sp->GetDelivery() == RE::MagicSystem::Delivery::kSelf;
            in.stream = a_sp->GetCastingType() == RE::MagicSystem::CastingType::kConcentration;
            in.rune   = a_arch.shape == Actuation::SpellShape::Rune;
            std::vector<AC::Fx> fx;
            for (const auto* e : a_sp->effects) {
                const auto* b = e ? e->baseEffect : nullptr;
                if (!b) continue;
                const auto& d    = b->data;
                const auto  feet = e->effectItem.area;
                AC::Fx      f;
                f.cloak        = d.archetype == Arch::kCloak;
                f.script       = d.archetype == Arch::kScript;
                f.spawnsHazard = d.archetype == Arch::kSpawnHazard;
                f.area         = Prune::AreaUnits(static_cast<float>(feet));
                f.duration     = static_cast<float>(e->effectItem.duration);
                if (f.cloak) f.cloakReach = Prune::AreaUnits(e->effectItem.magnitude);
                if (f.spawnsHazard)
                    if (const auto* h = d.associatedForm ? d.associatedForm->As<RE::BGSHazard>() : nullptr) {
                        f.hazardRead = true;
                        ReadHazard(h, feet, f);
                    }
                ReadExplosion(d.explosion, feet, f);
                if (d.projectileBase) {
                    f.barrier = d.projectileBase->IsBarrier();
                    ReadExplosion(d.projectileBase->data.explosionType, feet, f);
                }
                if (a_arch.impactHazardDrops && d.impactDataSet) {   // the classifier walked the impact sets: its answer, not a second walk
                    f.groundHazard = true;
                    f.hazardRadius = std::max(f.hazardRadius, a_arch.impactHazardUnits);
                }
                fx.push_back(f);
            }
            return AC::OfSpell(in, fx);
        }
        bool Cast(const RE::SpellItem* a_sp) {   // a spell somebody casts; the rest are parts of other spells, items, races and abilities
            using T = RE::MagicSystem::SpellType;
            const auto t = a_sp->GetSpellType();
            return t == T::kSpell || t == T::kPower || t == T::kLesserPower || t == T::kVoicePower;
        }

        // ── the census (MAIN THREAD, one step a frame) ──
        struct UseRow { int effects = 0, spells = 0, harms = 0; float durMin = 0.0f, durMax = 0.0f; std::string names; int named = 0; };
        struct Census {
            std::size_t next = 0, all = 0, cast = 0, noHarmCloak = 0;
            int         n[5] = {}, printed[5] = {};
            std::map<std::string, int> why;
            std::map<std::string, UseRow> use;
            std::string harmlessCloak;
            double      worstMs = 0.0;
            std::atomic<bool> stop{ false }, done{ false };
        };
        std::shared_ptr<Census> g_census;   // WORKER

        void Uses(Census& z, RE::SpellItem* a_sp) {
            std::map<std::string, bool> here;
            for (const auto* e : a_sp->effects) {
                const auto* b = e ? e->baseEffect : nullptr;
                if (!b || b->data.associatedSkill != AV::kAlteration) continue;
                const bool harms = b->IsHostile() || b->IsDetrimental();
                const auto u     = AC::UseOf(static_cast<int>(b->data.archetype), static_cast<int>(b->data.primaryAV), harms);
                const auto key   = u == AC::Use::Rest ? std::format("rest:archetype={}", static_cast<int>(b->data.archetype))
                                                      : std::string(AC::kUseName[static_cast<std::size_t>(u)]);
                auto&       r   = z.use[key];
                const float dur = static_cast<float>(e->effectItem.duration);
                r.durMin = r.effects ? std::min(r.durMin, dur) : dur;
                r.durMax = std::max(r.durMax, dur);
                ++r.effects;
                r.harms += harms ? 1 : 0;
                if (here[key]) continue;
                here[key] = true;
                ++r.spells;
                if (r.named < kNames) {
                    ++r.named;
                    r.names += std::format("{}{:08X}", r.names.empty() ? "" : ",", a_sp->GetFormID());
                }
            }
        }
        void One(Census& z, RE::SpellItem* a_sp) {
            const auto  arch = Actuation::ClassifyArchetype(a_sp);
            const auto  a    = AreaOf(a_sp, arch);
            const auto  k    = static_cast<std::size_t>(a.kind);
            Uses(z, a_sp);
            ++z.n[k];
            if (a.kind == AC::Kind::None) return;
            ++z.why[std::format("{}:{}", AC::kKindName[k], a.why)];
            if (a.kind == AC::Kind::Follows && arch.shape == Actuation::SpellShape::Cloak && !arch.anyHostile) {
                // The cloak's own spell does the work; harmless only when that one is too.
                bool harms = false;
                for (const auto* e : a_sp->effects)
                    if (const auto* s = e && e->baseEffect && e->baseEffect->data.associatedForm ? e->baseEffect->data.associatedForm->As<RE::SpellItem>() : nullptr)
                        for (const auto* i : s->effects) harms = harms || (i && i->baseEffect && (i->baseEffect->IsHostile() || i->baseEffect->IsDetrimental()));
                if (!harms && z.noHarmCloak++ == 0) z.harmlessCloak = std::format("{:08X}", a_sp->GetFormID());
            }
            if (z.printed[k] >= kLines[k]) return;
            ++z.printed[k];
            spdlog::info("[area-census] spell={:08X} '{}' kind={} why={} radius={:.0f} lasts={:.0f} shape={} hostile={}", a_sp->GetFormID(),
                         a_sp->GetName() ? a_sp->GetName() : "?", AC::kKindName[k], a.why, a.radius, a.duration, Actuation::ShapeName(arch.shape),
                         arch.anyHostile || arch.hazardHostile ? 1 : 0);
        }
        void CensusStep(std::shared_ptr<Census> z) {
            if (z->stop) return;
            auto* dh = RE::TESDataHandler::GetSingleton();
            if (!dh) { z->done = true; return; }
            const auto  t0  = std::chrono::steady_clock::now();
            const auto& all = dh->GetFormArray<RE::SpellItem>();
            z->all = all.size();
            for (std::size_t n = 0; n < kPerFrame && z->next < all.size(); ++n, ++z->next) {
                auto* sp = all[z->next];
                if (!sp || !Cast(sp)) continue;
                ++z->cast;
                One(*z, sp);
            }
            z->worstMs = std::max(z->worstMs, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            if (z->next < all.size()) { MainThread::Post([z]() { CensusStep(z); }); return; }
            for (const auto& [w, c] : z->why) spdlog::info("[area-census] count {}={}", w, c);
            for (const auto& [u, r] : z->use)
                spdlog::info("[use-kinds] kind={} spells={} effects={} harms={} lasts={:.0f}-{:.0f} spell={}", u, r.spells, r.effects, r.harms, r.durMin, r.durMax, r.names);
            z->done = true;
        }

        const char* PreCensus(Ctx& c) {
            if (c.seenFor < 5.0f) return "5 s in the party";
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (c.inCombat || !pc || pc->IsInCombat()) return "out of combat";
            return nullptr;
        }
        Step StepAreaCensus(Ctx& c) {
            if (!c.s->b[0]) {
                c.s->b[0] = true;
                if (g_census) g_census->stop = true;
                g_census = std::make_shared<Census>();
                MainThread::Post([z = g_census]() { CensusStep(z); });
                return Step::Continue();
            }
            if (!g_census || !g_census->done) return Step::Continue();
            const auto& z = *g_census;
            if (z.cast == 0) return Step::Retry("no spell record was read");
            return Step::Info(std::format("{} spell records, {} cast by somebody: follows {}, fixed {}, instant {}, unknown {}, no area {}; cloaks that harm nobody {}{}; "
                                          "worst frame {:.1f} ms",
                                          z.all, z.cast, z.n[1], z.n[2], z.n[3], z.n[4], z.n[0], z.noHarmCloak,
                                          z.harmlessCloak.empty() ? "" : " (first " + z.harmlessCloak + ")", z.worstMs));
        }
        void TeardownCensus(RE::FormID, Scratch&) {
            if (g_census) g_census->stop = true;
            g_census = nullptr;
        }

        // ── area.live ──
        // Skyrim.esm SPEL GuardianCircle and CircleOfProtection (esp_inspect.py on the master, 2026-12-24): Self, a spawned hazard.
        constexpr RE::FormID kCircles[] = { 0x000E0CCF, 0x0005312D };
        constexpr double     kFindSec = 5.0, kWatchSec = 40.0, kLeastSec = 8.0;
        double NowSec() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

        struct LiveJob {   // main thread but for the atomics
            RE::FormID          caster = 0, spell = 0;
            AC::Answer          said;
            RE::BGSHazard*      record = nullptr;
            RE::ObjectRefHandle area;
            RE::NiPoint3        castAt{}, firstAt{};
            AC::Trace           trace;
            double              t0 = 0.0, nextT = 0.0;
            float               life = 0.0f, radius = 0.0f, lastAge = 0.0f;
            std::string         why;
            std::atomic<bool>   stop{ false }, done{ false };
        };
        std::shared_ptr<LiveJob> g_live;   // WORKER

        // THE CIRCLE IN THE WORLD outlives the run that cast it (30 to 60 s): magicka.direct waits for it (it heals him and bills the cast).
        std::atomic<double>        g_circleUntil{ 0.0 };   // NowSec() up to which it may stand
        std::atomic<std::uint32_t> g_circleGen{ 0 };       // bumped by ClearAreaState: an older watch stops
        constexpr double           kCircleSlack = 1.0;
        void WatchCircle(RE::ObjectRefHandle a_area, float a_recordSec, std::uint32_t a_gen) {   // MAIN THREAD, once a frame until it is gone
            if (a_gen != g_circleGen) return;
            const auto  ref  = a_area.get();
            const auto* cell = ref ? ref->GetParentCell() : nullptr;
            float       left = 0.0f;
            if (cell && cell->IsAttached() && !ref->IsDeleted() && !ref->IsDisabled()) {   // in an unattached cell it reaches nobody
                const auto& h = static_cast<RE::Hazard*>(ref.get())->GetHazardRuntimeData();
                left          = AC::SecondsLeft(h.lifetime, a_recordSec, h.age);
            }
            g_circleUntil = left > 0.0f ? NowSec() + left + kCircleSlack : 0.0;
            if (left > 0.0f) MainThread::Post([a_area, a_recordSec, a_gen]() { WatchCircle(a_area, a_recordSec, a_gen); });
        }

        void LiveStep(std::shared_ptr<LiveJob> j) {
            if (j->stop) return;
            const auto   again = [&] { MainThread::Post([j]() { LiveStep(j); }); };
            auto*        a     = RE::TESForm::LookupByID<RE::Actor>(j->caster);
            const double now   = NowSec();
            if (!a || a->IsDead() || !a->Is3DLoaded()) { j->why = "the caster went away"; j->done = true; return; }
            if (now < j->nextT) { again(); return; }
            j->nextT = now + 0.25;
            const auto pos = a->GetPosition();
            j->trace.casterMoved = std::max(j->trace.casterMoved, pos.GetDistance(j->castAt));
            if (!j->trace.seen) {
                RE::TESObjectREFR* found = nullptr;
                if (auto* tes = RE::TES::GetSingleton())
                    tes->ForEachReferenceInRange(a, 1500.0f, [&](RE::TESObjectREFR* r) {
                        if (r && r->GetFormType() == RE::FormType::PlacedHazard && r->GetBaseObject() == j->record) {
                            const auto owner = static_cast<RE::Hazard*>(r)->GetHazardRuntimeData().ownerActor.get();
                            if (owner && owner->GetFormID() == j->caster) found = r;
                        }
                        return found ? RE::BSContainer::ForEachResult::kStop : RE::BSContainer::ForEachResult::kContinue;
                    });
                if (!found) {
                    if (now - j->t0 > kFindSec) { j->why = "no hazard of his was found within 1500 units in 5 s"; j->done = true; return; }
                    again();
                    return;
                }
                const auto& h   = static_cast<RE::Hazard*>(found)->GetHazardRuntimeData();
                j->trace.seen   = true;
                j->area         = found->GetHandle();
                j->firstAt      = found->GetPosition();
                j->life         = h.lifetime;
                j->radius       = Prune::AreaUnits(h.radius);   // the game holds it in feet; every radius here is in units
                spdlog::info("[area-live] {:08X} area={:08X} seen={:.1f} lasts={:.0f} radius={:.0f} fromCaster={:.0f}", j->caster, found->GetFormID(), now - j->t0,
                             h.lifetime, j->radius, j->firstAt.GetDistance(j->castAt));
                WatchCircle(j->area, j->said.duration, g_circleGen);
                again();
                return;
            }
            const auto ref = j->area.get();
            if (!ref || ref->IsDeleted() || ref->IsDisabled()) {
                j->why = std::format("the area ended after {:.1f} s", now - j->t0);
                j->done = true;
                return;
            }
            j->lastAge = static_cast<RE::Hazard*>(ref.get())->GetHazardRuntimeData().age;
            j->trace.areaMoved = std::max(j->trace.areaMoved, ref->GetPosition().GetDistance(j->firstAt));
            if ((j->trace.casterMoved >= AC::kWalked && now - j->t0 >= kLeastSec) || now - j->t0 >= kWatchSec) { j->done = true; return; }
            again();
        }
        void CastCircle(std::shared_ptr<LiveJob> j) {   // MAIN THREAD
            auto* a = RE::TESForm::LookupByID<RE::Actor>(j->caster);
            for (const auto local : kCircles) {
                auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(VanillaForm(local));
                if (!sp) continue;
                const auto said = AreaOf(sp, Actuation::ClassifyArchetype(sp));
                RE::BGSHazard* rec = nullptr;
                for (const auto* e : sp->effects)
                    if (e && e->baseEffect && e->baseEffect->data.archetype == Arch::kSpawnHazard && e->baseEffect->data.associatedForm)
                        rec = e->baseEffect->data.associatedForm->As<RE::BGSHazard>();
                if (said.kind != AC::Kind::Fixed || !rec) continue;
                j->spell  = sp->GetFormID();
                j->said   = said;
                j->record = rec;
                break;
            }
            auto* sp     = j->spell ? RE::TESForm::LookupByID<RE::SpellItem>(j->spell) : nullptr;
            auto* caster = a ? a->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant) : nullptr;
            if (!sp || !caster || a->IsDead()) {
                j->why  = sp ? "no caster" : "neither helping circle of Skyrim.esm is a spawned hazard in this load order";
                j->done = true;
                return;
            }
            MainThread::NoteEngineWrite("area.live cast");
            j->castAt = a->GetPosition();
            j->t0     = NowSec();
            caster->CastSpellImmediate(sp, false, a, 1.0f, false, 0.0f, a);
            g_circleUntil = j->t0 + j->said.duration + kCircleSlack;   // until the watch finds it (or for good, if it is never found)
            spdlog::info("[area-live] {:08X} cast={:08X} said={} why={} radius={:.0f} lasts={:.0f}", j->caster, j->spell, AC::kKindName[static_cast<std::size_t>(j->said.kind)],
                         j->said.why, j->said.radius, j->said.duration);
            LiveStep(j);
        }

        const char* PreLive(Ctx& c) {
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (c.seenFor < 5.0f) return "5 s in the party";
            if (!c.follower->Is3DLoaded()) return "the follower loaded";
            if (c.inCombat || !pc || pc->IsInCombat()) return "no fight going on";
            if (c.follower->IsOnMount()) return "the follower on foot";
            if (pc->GetPosition().GetDistance(c.follower->GetPosition()) > StrictKit::kPlan.startNear) return "the player near the follower";
            return nullptr;
        }
        void FixLive(Ctx& c, FixtureRequest& q) {
            StrictKit::LendWho(StrictKit::Who::Melee, c.follower, q);   // he must walk to his foe
            q.spawn.on = true;
            for (const RE::FormID id : { 0x00043324u, 0x00043323u })   // Candlelight, Magelight: for the [light-why] lines of a fight
                if (const auto f = VanillaForm(id)) q.spells.push_back(f);
        }
        Step StepLive(Ctx& c) {
            if (!c.s->b[0]) {
                c.s->b[0] = true;
                if (g_live) g_live->stop = true;
                g_live         = std::make_shared<LiveJob>();
                g_live->caster = c.id;
                MainThread::Post([j = g_live]() { CastCircle(j); });
                return Step::Continue();
            }
            if (!c.s->b[1] && c.inCombat && c.elapsed >= 6.0f) {
                c.s->b[1] = true;
                LightWhy(c.follower);
            }
            if (!g_live || !g_live->done || (!c.s->b[1] && c.elapsed < 20.0f)) return Step::Continue();
            const auto& j = *g_live;
            if (!j.spell) return Step::Blocked(j.why);   // this load order changed both circles
            const auto  v = AC::JudgeLive(j.said.kind, j.trace);
            const auto  text = std::format("spell {:08X}: its records say {} ({}); he went {:.0f} units, the area moved {:.0f}; the game gives it {:.0f} s and radius {:.0f}, "
                                           "the records {:.0f} s and {:.0f} (both radii in units){}",
                                           j.spell, AC::kKindName[static_cast<std::size_t>(j.said.kind)], j.said.why, j.trace.casterMoved, j.trace.areaMoved, j.life, j.radius,
                                           j.said.duration, j.said.radius, j.why.empty() ? "" : "; " + j.why);
            spdlog::info("[area-live] {:08X} end said={} casterMoved={:.0f} areaMoved={:.0f} age={:.1f} seen={} verdict={}", c.id,
                         AC::kKindName[static_cast<std::size_t>(j.said.kind)], j.trace.casterMoved, j.trace.areaMoved, j.lastAge, j.trace.seen ? 1 : 0,
                         v == AC::Live::Confirmed ? "confirmed" : v == AC::Live::Contradicted ? "contradicted" : v == AC::Live::NotSeen ? "not-seen" : "not-tested");
            switch (v) {
            case AC::Live::Confirmed: return Step::Pass(text);
            case AC::Live::Contradicted: return Step::Fail(text);
            default: return Step::Retry((v == AC::Live::NotSeen ? "the area was not seen: " : "he did not walk far enough: ") + text);
            }
        }
        void TeardownLive(RE::FormID, Scratch&) {
            if (g_live) g_live->stop = true;
            g_live = nullptr;
        }
    }

    bool AreaCircleUp() { return NowSec() < g_circleUntil; }

    void ClearAreaState() {
        ++g_circleGen;
        g_circleUntil = 0.0;
        if (g_census) g_census->stop = true;
        if (g_live) g_live->stop = true;
        g_census = nullptr;
        g_live   = nullptr;
    }

    void RegisterArea() {
        Register(Peaceful({ "area.census", "F5-R2 (iaus-five plan)", "(any place) out of combat; reads the records of every castable spell, once", 90.0f, &PreCensus, nullptr,
                            StepAreaCensus, nullptr, &TeardownCensus }));
        Register({ "area.live", "F5-R2 (iaus-five plan)", "(self-setup) no fight going on; a helping circle is cast on him and a weak foe is placed so that he walks away", 60.0f,
                   &PreLive, &FixLive, StepLive, nullptr, &TeardownLive });
    }

}
