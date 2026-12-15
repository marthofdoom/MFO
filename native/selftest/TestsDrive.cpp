// THE SELF-DRIVING SELF-TESTS (dev builds only; Docs/SELFTEST.md "Self-driving"). marth 2026-11-10: "I can boot into lorerim and use the
// debug gambit on someone. It needs to be able to test everything on its own."
//
// Each test here asks the runner (through fixtures()) for everything its situation needs: TEMP ROWS in the follower's table, a CLASS
// SNAPSHOT (the test then applies a class through the C5c writers), a SPAWNED weak hostile, memory-only PROBE flags, fixture items /
// spells. The runner applies them, the test judges from OBSERVED state or the dev-only internal counters the subsystems expose
// (CostParity::DevEvents, Actuation::DevBuffClaimCount, Classes::DevReadCarriers, APMFBridge::DevReadAim, ...), and the runner puts every
// change back. A verdict is never derived from a timer alone: a window that ends without the observation is RETRY (or INFO with
// the numbers), not a pass.
//
// Reads only inside step() except the class writers a test calls on purpose (WORKER, mutex-guarded, snapshotted + restored by the
// runner) and the posted main-thread reads (MainThread::Post) whose results are cached under a leaf lock.

#include "selftest/SelfTest_internal.h"
#include "iaus/EffectMirror.h"   // INVARIANTS #84
#include "Config.h"
#include "Followers.h"
#include "MainThread.h"
#include "Vocabulary.h"
#include "apmf/APMFBridge.h"
#include "cast/Actuation.h"
#include "cast/CostParity.h"
#include "CasterConsent.h"   // EffectRestoresHealth: the one heal reader (costparity.* runtime heal fallback, field 1214c)
#include "classes/Classes.h"
#include "progression/ProgAllocator.h"

#include <cmath>

namespace MFO::SelfTest {

    namespace {

        // Skyrim.esm local ids, verified against the master's own records with tools/esp_inspect.py (2026-11-10).
        constexpr RE::FormID kHealing     = 0x00012FCC;   // SPEL Healing (self heal, Restoration; the costparity.* tests read its casting type at runtime, they do not trust a label)
        constexpr RE::FormID kFlames      = 0x00012FCD;   // SPEL Flames (concentration, Destruction)
        constexpr RE::FormID kFastHealing = 0x0002F3B8;   // SPEL FastHealing (self heal, Restoration; casting type read at runtime by costparity.*)
        constexpr RE::FormID kOakflesh    = 0x0005AD5C;   // SPEL Oakflesh (self Armor)
        constexpr RE::FormID kWardLesser  = 0x00013018;   // SPEL WardLesser (self Ward)
        constexpr RE::FormID kCourage     = 0x0004DEE8;   // SPEL Courage (aimed influence)
        constexpr RE::FormID kHuntingBow  = 0x00013985;   // WEAP HuntingBow
        constexpr RE::FormID kIronArrow   = 0x0001397D;   // AMMO IronArrow
        constexpr RE::FormID kCasterFoe   = 0x000C3C9F;   // NPC_ EncBandit01MagicArgonianM, a spell-casting foe (TestsCarrier.cpp kCasterFoe, esp_inspect 2026-11-30)

        double NowMs() {
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }
        double Mag(RE::Actor* a) {
            auto* avo = a ? a->AsActorValueOwner() : nullptr;
            return avo ? avo->GetActorValue(RE::ActorValue::kMagicka) : 0.0;
        }
        RE::FormID HandForm(RE::Actor* a, bool a_left) {
            auto* f = a ? a->GetEquippedObject(a_left) : nullptr;
            return f ? f->GetFormID() : 0;
        }
        TempRow Row(const char* a_cond, const char* a_act, RE::FormID a_form = 0, float a_param = 0.0f, std::uint8_t a_subject = 0) {
            TempRow r;
            r.cond = a_cond; r.act = a_act; r.form = a_form; r.condParam = a_param; r.subject = a_subject;
            return r;
        }
        // Is a_spell channelling in either hand of a_actor? (the same read CostParity::Channelling does)
        bool Channelling(RE::Actor* a_actor, RE::FormID a_spell) {
            for (const auto src : { RE::MagicSystem::CastingSource::kLeftHand, RE::MagicSystem::CastingSource::kRightHand }) {
                auto* mc = a_actor ? a_actor->GetMagicCaster(src) : nullptr;
                if (!mc || !mc->currentSpell || mc->currentSpell->GetFormID() != a_spell) continue;
                if (mc->state.get() == RE::MagicCaster::State::kCasting) return true;
            }
            return false;
        }
        const char* ClassPre() {
            if (!Classes::Active()) return "the class add-on live (MFO_Classes.esl + bClassTree = 1)";
            if (!Classes::Writable()) return "MCLS writable (the loaded record was newer than this DLL: read-only)";
            return nullptr;
        }
        bool V(RE::FormID a_local, RE::FormID& a_out) { a_out = VanillaForm(a_local); return a_out != 0; }
        // The standing fight rows: any enemy -> attack (so the follower fights the spawned hostile while the test's own rows run above).
        void AddFightRows(FixtureRequest& r) { r.rows.push_back(Row(Vocab::kCondFoeAny, Vocab::kActAttack)); }

        // ── cached main-thread reads (the carriers) ───────────────────────────────────────────────────
        struct CarrierRead {
            Classes::DevCarrierView v; bool found = false; bool inFlight = false; std::chrono::steady_clock::time_point at{};
            std::chrono::steady_clock::time_point postedAt{};   // when the in-flight request was posted (a dropped one is re-posted)
        };
        std::mutex                                g_cvMx;   // leaf lock
        std::unordered_map<RE::FormID, CarrierRead> g_cv;
        constexpr auto kCarrierRepost = std::chrono::seconds(3);   // an in-flight read older than this is taken as dropped and posted again
        void RequestCarrier(RE::FormID a_id) {
            const auto now = std::chrono::steady_clock::now();
            {
                std::lock_guard lk(g_cvMx);
                auto& r = g_cv[a_id];
                if (r.inFlight && now - r.postedAt < kCarrierRepost) return;   // review F2 of 1d9fca2b: a dropped closure must not wedge inFlight
                r.inFlight = true;
                r.postedAt = now;
            }
            MainThread::Post([a_id]() {
                const auto v = Classes::DevReadCarriers(a_id);
                std::lock_guard lk(g_cvMx);
                auto& r    = g_cv[a_id];
                r.v        = v;
                r.found    = true;
                r.inFlight = false;
                r.at       = std::chrono::steady_clock::now();
            });
        }
        bool FreshCarrier(RE::FormID a_id, std::chrono::steady_clock::time_point a_notBefore, Classes::DevCarrierView& a_out) {
            std::lock_guard lk(g_cvMx);
            auto it = g_cv.find(a_id);
            if (it == g_cv.end() || !it->second.found || it->second.at < a_notBefore) return false;
            a_out = it->second.v;
            return true;
        }

        // ── costparity.* ───────────────────────────────────────────────────────────────────────────────
        // marth 2026-11-09 "if we know the real cost just charge that": the follower must pay the PLAYER-curve cost P, not the engine's E, on
        // whichever road cast it. The follower is hurt and a temp row (self HP < 95% -> cast the heal on himself, highest priority) makes him
        // cast while the spawned hostile keeps him in combat. Judged from the CostParity billing events (the road, P, E of every bill) AND the
        // measured magicka drop: Fire-and-forget: drop == sum of P over the casts; concentration: drain rate == P per second.
        // The spell for a cost test is chosen by its RECORD's casting type (spell->GetCastingType()), not a hand label: of the two Skyrim.esm self
        // heals (kHealing, kFastHealing) the one whose type matches a_type is used, so a swapped label can never make costparity.concentration unreadable.
        // FIELD 1214c (costparity.fireforget "blocked" all load): Tuxborn makes BOTH Skyrim.esm self heals concentration spells (MFO.log: Fast
        // Healing "concentration=true", Healing billed per second), so a test that only knew those two could never find a fire-and-forget heal.
        // The fallback, list-agnostic and resolved at runtime: every castable spell of this casting type, self-delivered, whose EVERY effect
        // restores Health by the one heal reader (CasterConsent::EffectRestoresHealth). Scanned ONCE per type (worker; form data only); the
        // cheapest BY ITS RECORD is picked (RecordCost: never CalculateMagickaCost on the worker -- it runs the perk entry point, main thread
        // only, CostParity.cpp OnObservedCast; review F3 of 69fd1931). None in the load order = the precondition names it.
        const std::vector<RE::FormID>& SelfHealsOfType(RE::MagicSystem::CastingType a_type) {
            static std::unordered_map<int, std::vector<RE::FormID>> s_cache;   // WORKER-only (preconditions run on the worker)
            const int key = static_cast<int>(a_type);
            if (auto it = s_cache.find(key); it != s_cache.end()) return it->second;
            auto& out = s_cache[key];
            if (auto* dh = RE::TESDataHandler::GetSingleton()) {
                for (auto* sp : dh->GetFormArray<RE::SpellItem>()) {
                    if (!sp || sp->GetSpellType() != RE::MagicSystem::SpellType::kSpell || sp->GetCastingType() != a_type ||
                        sp->GetDelivery() != RE::MagicSystem::Delivery::kSelf || sp->effects.empty())
                        continue;
                    bool heal = true;
                    for (auto* e : sp->effects)
                        if (!e || !e->baseEffect || !CasterConsent::EffectRestoresHealth(e->baseEffect)) { heal = false; break; }
                    if (heal) out.push_back(sp->GetFormID());
                }
            }
            spdlog::info("[selftest] costparity: {} castable self-delivered {} heal spell(s) in the load order", out.size(),
                         a_type == RE::MagicSystem::CastingType::kConcentration ? "concentration" : "fire-and-forget");
            return out;
        }
        // The spell's cost as its RECORD states it, form data only (worker-safe): the SPIT cost override when flagged, else the sum of its
        // effects' load-time base costs (Effect::cost). No caster, no skill, no perk entry: an ORDER between candidates, never a bill.
        float RecordCost(const RE::SpellItem* a_sp) {
            if (!a_sp) return 0.0f;
            if (a_sp->data.flags.any(RE::SpellItem::SpellFlag::kCostOverride)) return static_cast<float>(a_sp->data.costOverride);
            float sum = 0.0f;
            for (const auto* e : a_sp->effects)
                if (e) sum += e->cost;
            return sum;
        }
        const char* CostPre(Ctx& c, RE::MagicSystem::CastingType a_type) {
            if (!CostParity::Active()) return "bFollowerSpellCostParity on and the six cost GMSTs read ([costparity] ACTIVE at startup)";
            RE::FormID sp = 0;
            for (const auto local : { kHealing, kFastHealing }) {
                RE::FormID id = 0;
                auto*      spell = V(local, id) ? RE::TESForm::LookupByID<RE::SpellItem>(id) : nullptr;
                if (spell && spell->GetCastingType() == a_type) { sp = id; break; }
            }
            if (!sp) {   // the runtime fallback (field 1214c, above): the cheapest heal of this type by its record (form data, worker)
                float best = 0.0f;
                for (const auto id : SelfHealsOfType(a_type)) {
                    auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(id);
                    if (!spell) continue;
                    const float cost = RecordCost(spell);
                    if (!(cost > 0.0f)) continue;   // a free spell bills nothing: no parity to read
                    if (!sp || cost < best) { sp = id; best = cost; }
                }
            }
            if (!sp) {   // none in this load order: the run starts with no setup and its first step is BLOCKED (never a silent "pending" all load)
                c.s->set[0].clear();
                c.s->note = a_type == RE::MagicSystem::CastingType::kConcentration
                                ? "this load order has no castable self-delivered concentration heal (Skyrim.esm's Healing / Fast Healing first, then a scan)"
                                : "this load order has no castable self-delivered fire-and-forget heal (Skyrim.esm's Healing / Fast Healing first, then a scan)";
                return nullptr;
            }
            if (c.inCombat) return "out of combat (the runner starts its own fight)";
            c.s->set[0] = { sp };
            return nullptr;
        }
        const char* CostFFPre(Ctx& c) { return CostPre(c, RE::MagicSystem::CastingType::kFireAndForget); }
        const char* CostConcPre(Ctx& c) { return CostPre(c, RE::MagicSystem::CastingType::kConcentration); }
        void CostFix(Ctx& c, FixtureRequest& r) {
            if (c.s->set[0].empty()) return;   // no heal of this type in the load order: nothing set up, the step BLOCKs
            r.spells.push_back(c.s->set[0][0]);
            r.magickaLendCover.push_back(c.s->set[0][0]);   // permanent magicka up to the cost + margin (taken back at teardown), never a wait for a pool he cannot have
            r.fillMagicka = true;
            r.rows.push_back(Row(Vocab::kCondSelfHpBelow, Vocab::kActCastSelf, c.s->set[0][0], 0.95f));
            AddFightRows(r);
            r.spawn.on = true;
            r.spawn.hurtPct = 45.0f;
        }
        // costparity.concentration: the rate needs a channel of >= 3 s, and 1214b saw a 2.1 s one (healed back over the 95% line that fast).
        // A deeper wound and a row that holds until 99% keep the channel open long enough to read a drain.
        void CostConcFix(Ctx& c, FixtureRequest& r) {
            CostFix(c, r);
            if (r.rows.empty()) return;   // nothing set up (no heal of this type): the step BLOCKs
            r.rows.front().condParam = 0.99f;
            r.spawn.hurtPct = 70.0f;
        }
        std::string RoadsSeen(unsigned a_mask) {
            std::string o;
            if (a_mask & 1) o += "direct ";
            if (a_mask & 2) o += "animated-once ";
            if (a_mask & 4) o += "animated-concentration-slice ";
            return o.empty() ? "none" : o;
        }
        // n[0] last pre-event pool, n[1] max seq at start, n[2] pool just before the first event, n[3] its time (ms), n[4] sum P, n[5] sum E,
        // n[6] events, n[7] last event ms. b[0] init, b[1] events seen, b[2] some event did not apply parity.
        Step CostFFStep(Ctx& c) {
            auto&            s  = *c.s;
            if (s.set[0].empty()) return Step::Blocked(s.note);
            const RE::FormID sp = s.set[0][0];
            const double     pool = Mag(c.follower);
            const auto       ev = CostParity::DevEvents();
            if (!s.b[0]) {
                s.b[0] = true;
                for (const auto& e : ev) s.n[1] = std::max<double>(s.n[1], e.seq);
                s.n[0] = pool;
                s.n[3] = NowMs();
                return Step::Continue();
            }
            double sumP = 0, sumE = 0, last = 0, topDelta = 0, topSpent = 0;
            int    cnt = 0;
            unsigned roads = 0;
            bool   allApply = true, anyApply = false;
            for (const auto& e : ev) {
                if (e.seq <= s.n[1] || e.caster != c.id || e.spell != sp) continue;
                ++cnt;
                last = std::max(last, e.atMs);
                roads |= 1u << static_cast<unsigned>(e.road);
                sumE += e.engine;
                sumP += e.applies ? e.parity : e.engine;
                if (e.applies && e.road == CostParity::DevRoad::AnimatedOnce) { topDelta += e.parity - e.engine; topSpent += e.spent; }
                if (e.applies) anyApply = true; else allApply = false;
            }
            if (cnt == 0) {
                s.n[0] = pool;
                s.n[3] = NowMs();
                s.note = std::format("no billing event for '{}' yet (the rule must cast it: self HP < 95%, in combat); pool {:.0f}", FormName(sp), pool);
                return c.inCombat ? Step::Continue() : Step::Retry("the fight ended before the follower cast the heal; " + s.note);
            }
            if (!s.b[1]) { s.b[1] = true; s.n[2] = s.n[0]; }
            s.n[4] = sumP; s.n[5] = sumE; s.n[6] = cnt; s.n[7] = last;
            s.note = std::format("{} bill(s) via [{}]: engine cost sum {:.2f}, player cost sum {:.2f}; pool {:.1f} -> {:.1f}", cnt, RoadsSeen(roads), sumE, sumP, s.n[2], pool);
            if (NowMs() - last < 1800.0) return Step::Continue();   // the top-up / the second cast may still land
            if (!anyApply)
                return Step::Info("parity does NOT apply to this follower and spell (the engine cost stands: the player curve is not costlier at his skill, "
                                  "or a Set-value perk, or a power); " + s.note);
            const double drop = s.n[2] - pool;
            const double regen = 0.5 * (NowMs() - s.n[3]) / 1000.0;
            const double tol = 2.0 + 0.1 * sumP + regen;
            if (s.n[2] < sumP + 2.0) return Step::RetryCant("the pool was too low to tell P from the clamp at 0; " + s.note);
            // the animated top-up is direct evidence: what the module billed must be P - E
            if (topDelta > 0.0 && std::fabs(topSpent - topDelta) > 1.0 + 0.1 * topDelta)
                return Step::Fail(std::format("the animated top-up billed {:.2f} but P - E is {:.2f}; {}", topSpent, topDelta, s.note));
            if (std::fabs(sumP - sumE) <= tol)
                return Step::Info(std::format("INDISTINGUISHABLE at this skill: P {:.2f} and E {:.2f} differ by less than the measurement tolerance {:.1f}, so the pool "
                                              "drop {:.1f} cannot show which cost was charged (not a pass); {}", sumP, sumE, tol, drop, s.note));
            if (std::fabs(drop - sumP) <= tol)
                return Step::Pass(std::format("magicka fell {:.1f}, expected the player-curve sum {:.1f} (tol {:.1f}); {}", drop, sumP, tol, s.note));
            if (std::fabs(drop - sumE) <= tol && std::fabs(sumP - sumE) > 2 * tol && allApply)
                return Step::Fail(std::format("magicka fell {:.1f} = the ENGINE cost sum {:.1f}, not the player-curve sum {:.1f}: the follower was not charged P; {}",
                                              drop, sumE, sumP, s.note));
            return Step::Retry(std::format("magicka fell {:.1f}, matching neither P {:.1f} nor E {:.1f} (other magicka use, absorb, or a cast the events did not see); {}",
                                           drop, sumP, sumE, s.note));
        }
        Step CostTimeout(Ctx& c) { return Step::RetryCant("no measurable cast in the window (no bill, or for a concentration heal no observed channel); " + c.s->note); }

        std::vector<std::pair<double, double>> g_cs;   // concentration samples (ms, pool); WORKER-only, one run at a time per test
        // b[0] init, b[1] first event seen, n[1] max seq, n[2] index of the sample before the first event, n[4] last channel-open ms,
        // n[5] pool then.
        Step CostConcStep(Ctx& c) {
            auto&            s  = *c.s;
            if (s.set[0].empty()) return Step::Blocked(s.note);
            const RE::FormID sp = s.set[0][0];
            const double     pool = Mag(c.follower);
            const auto       ev = CostParity::DevEvents();
            if (!s.b[0]) {
                s.b[0] = true;
                g_cs.clear();
                for (const auto& e : ev) s.n[1] = std::max<double>(s.n[1], e.seq);
            }
            g_cs.emplace_back(NowMs(), pool);
            float parity = 0, engine = 0;
            int   cnt = 0;
            bool  applies = false;
            unsigned roads = 0;
            for (const auto& e : ev) {
                if (e.seq <= s.n[1] || e.caster != c.id || e.spell != sp) continue;
                ++cnt;
                roads |= 1u << static_cast<unsigned>(e.road);
                engine = e.engine;
                if (e.applies) { applies = true; parity = e.parity; }
            }
            if (cnt > 0 && !s.b[1]) { s.b[1] = true; s.n[2] = g_cs.size() >= 2 ? static_cast<double>(g_cs.size() - 2) : 0.0; }
            const bool chan = Channelling(c.follower, sp);
            if (chan) { s.n[4] = NowMs(); s.n[5] = pool; }
            s.note = std::format("{} bill(s) via [{}], channel {}, pool {:.1f}", cnt, RoadsSeen(roads), chan ? "open" : "closed", pool);
            if (!s.b[1]) return c.inCombat ? Step::Continue() : Step::Retry("the fight ended before the concentration heal was cast; " + s.note);
            // 1214b: a bill with NO channel ever observed (a direct-road bill, t=1.3 s) left n[4] = 0, and the rate below read a "-52540.5 s"
            // channel. No observed channel = nothing to read a rate from yet: wait for one (the timeout says so if none comes).
            if (s.n[4] <= 0.0) {
                s.note += "; billed, but no open channel observed yet (a road with no channel cannot show a per-second drain)";
                return c.inCombat ? Step::Continue() : Step::Retry("the fight ended before a concentration channel was observed; " + s.note);
            }
            if (chan || NowMs() - s.n[4] < 1500.0) return Step::Continue();   // still channelling (or just ended)
            if (!applies)
                return Step::Info("parity does NOT apply to this follower and spell (the engine cost stands); " + s.note);
            const auto [t1, p1] = g_cs[static_cast<std::size_t>(s.n[2])];
            const double dt = (s.n[4] - t1) / 1000.0;
            if (dt < 3.0) return Step::RetryCant(std::format("the channel lasted only {:.1f}s (needs >= 3 s to read a rate); {}", dt, s.note));
            const double rate = (p1 - s.n[5]) / dt;
            const double tol = std::max(1.0, 0.2 * parity) + 1.0;
            if (std::fabs(parity - engine) <= tol)
                return Step::Info(std::format("INDISTINGUISHABLE at this skill: P {:.2f}/s and E {:.2f}/s differ by less than the tolerance {:.2f}/s; drain measured {:.2f}/s "
                                              "(not a pass); {}", parity, engine, tol, rate, s.note));
            if (std::fabs(rate - parity) <= tol)
                return Step::Pass(std::format("drain {:.2f}/s over {:.1f}s, expected P {:.2f}/s (tol {:.2f}; engine would be {:.2f}/s); {}", rate, dt, parity, tol, engine, s.note));
            if (std::fabs(rate - engine) <= tol && std::fabs(parity - engine) > 2 * tol)
                return Step::Fail(std::format("drain {:.2f}/s over {:.1f}s = the ENGINE rate {:.2f}/s, not P {:.2f}/s; {}", rate, dt, engine, parity, s.note));
            return Step::Retry(std::format("drain {:.2f}/s over {:.1f}s matches neither P {:.2f} nor E {:.2f}; {}", rate, dt, parity, engine, s.note));
        }

        // ── b1a.weapon_stays_right ─────────────────────────────────────────────────────────────────────
        // MFO-B1a (92b6e84): heal LEFT + a one-hander RIGHT + an offense cast rule: the weapon stays, no right claim is minted. The temp rows
        // are the heal (self HP < 95%) and the offense (any enemy -> Flames). Observed: the RIGHT hand over the run. n[0] samples, n[1]
        // heal-left samples, n[2] right-hand SPELL samples, n[3] weapon-right samples; set[0] = start weapon.
        bool IsMeleeWeapon(RE::TESForm* f) {
            auto* w = f ? f->As<RE::TESObjectWEAP>() : nullptr;
            return w && !w->IsBow() && !w->IsCrossbow() && !w->IsStaff() && !w->IsBound();
        }
        const char* B1aPre(Ctx& c) {
            RE::FormID h = 0, f = 0;
            if (!V(kHealing, h) || !V(kFlames, f)) return "the Skyrim.esm Healing / Flames resolvable";
            auto* rf = c.follower->GetEquippedObject(false);
            // The weapon-less case is judged by b1.heal_left_offense_right: not runnable on THIS follower, the other one takes it.
            if (!IsMeleeWeapon(rf)) return "a follower with a one-handed weapon in the right hand (b1.heal_left_offense_right covers the caster loadout)";
            c.s->set[0] = { rf->GetFormID() };
            return nullptr;
        }
        void B1aFix(Ctx&, FixtureRequest& r) {
            RE::FormID h = VanillaForm(kHealing), f = VanillaForm(kFlames);
            r.spells.push_back(h);
            r.spells.push_back(f);
            r.rows.push_back(Row(Vocab::kCondSelfHpBelow, Vocab::kActCastSelf, h, 0.95f));
            r.rows.push_back(Row(Vocab::kCondFoeAny, Vocab::kActCastTarget, f));
            AddFightRows(r);
            r.spawn.on = true;
            r.spawn.hurtPct = 40.0f;
        }
        Step B1aStep(Ctx& c) {
            auto& s = *c.s;
            const RE::FormID L = HandForm(c.follower, true), R = HandForm(c.follower, false);
            const RE::FormID h = VanillaForm(kHealing), f = VanillaForm(kFlames);
            s.n[0] += 1;
            if (L == h) s.n[1] += 1;
            if (R == s.set[0][0]) s.n[3] += 1;
            auto* rf = R ? RE::TESForm::LookupByID(R) : nullptr;
            // 12-07d: the verdict counts a right-hand SPELL only on samples where the heal holds the left (the displacement the test is about);
            // 1207d filed a FAIL on 6 right-spell samples that predated the heal. n[4] = run time of the first such sample, set[1] = its form.
            if (rf && rf->As<RE::SpellItem>() && L == h) {
                s.n[2] += 1;
                if (s.n[2] == 1) { s.n[4] = c.elapsed; s.set[1] = { R }; }
            }
            s.note = std::format("samples {:.0f}: heal-left {:.0f}, start weapon '{}' in the right {:.0f}, a SPELL in the right while heal-left {:.0f}{} (Flames is '{}'); last L '{}' R '{}'",
                                 s.n[0], s.n[1], FormName(s.set[0][0]), s.n[3], s.n[2],
                                 s.n[2] > 0 ? std::format(" (first at t={:.1f}s: '{}')", s.n[4], FormName(s.set[1][0])) : std::string(),
                                 FormName(f), L ? FormName(L) : "empty", R ? FormName(R) : "empty");
            if (s.n[1] >= 2 && s.n[2] > 0)
                return Step::Fail("a right claim displaced the weapon with a spell while the heal held the left hand; " + s.note);
            if (s.n[1] >= 3 && s.n[3] >= 3 && s.n[2] == 0 && c.elapsed >= 20.0f)
                return Step::Pass("heal in the left, the weapon stayed in the right, no spell was ever planted in the right hand; " + s.note);
            if (!c.inCombat) return Step::Retry("the fight ended first; " + s.note);
            return Step::Continue();
        }
        Step B1aTimeout(Ctx& c) {
            return Step::Retry("the window ended without >= 3 heal-left + weapon-right samples (the heal never held the left hand long enough); " + c.s->note);
        }

        // ── buff.animated_claim_road ───────────────────────────────────────────────────────────────────
        // bbf90fd: Oakflesh (Armor) and Lesser Ward (Ward) cast by a follower go through the animated self-buff CLAIM road (cast/BuffRoad.cpp):
        // a ch.8b claim on the LEFT hand, the engine's own caster fires. Two always-true temp rows cast them in turn (the first becomes
        // "buff already up", transparent, and the scan falls to the second). Judged per spell by the road's own counters (claims filed, casts
        // landed) AND the effect being active on him; the archetype must predict a row (not NoRow).
        const char* BuffPre(Ctx&) {
            RE::FormID o = 0, w = 0;
            if (!V(kOakflesh, o) || !V(kWardLesser, w)) return "the Skyrim.esm Oakflesh / Lesser Ward resolvable";
            return nullptr;
        }
        void BuffFix(Ctx&, FixtureRequest& r) {
            const RE::FormID o = VanillaForm(kOakflesh), w = VanillaForm(kWardLesser);
            r.spells.push_back(o);
            r.spells.push_back(w);
            r.rows.push_back(Row(Vocab::kCondAlways, Vocab::kActCastSelf, o));
            r.rows.push_back(Row(Vocab::kCondAlways, Vocab::kActCastSelf, w));
            AddFightRows(r);
            r.spawn.on = true;
            // 1214b: the Lesser Ward claim was filed and never fired in 120 s against the Mudcrab. A ward is cast by the engine only against an
            // incoming SPELL, so the foe must cast one: the same spell-casting foe the carrier ward tests use (TestsCarrier.cpp kCasterFoe).
            r.spawn.baseLocal = kCasterFoe;
        }
        bool EffectUp(RE::Actor* a, RE::SpellItem* sp) {
            const auto fx = a ? EffectMirror::Get(a) : nullptr;   // INVARIANTS #84: the main-built mirror (not yet = not up: a step polls again)
            if (!fx || !sp) return false;
            for (auto* e : sp->effects) {
                auto* mgef = e ? e->baseEffect : nullptr;
                if (mgef && fx->HasMagicEffect(mgef)) return true;
            }
            return false;
        }
        // n[0], n[1] claim counts at the start (Oakflesh, Ward); n[2], n[3] landed at the start; n[4] the start (NowMs). b[0] init. b[1], b[2] spell done.
        // "Landed" for a CONCENTRATION spell (Lesser Ward) is the observed animated cast (the engine's TESSpellCastEvent, CastsSince): the road's own
        // landed counter (BuffRoad "buff is up") is never reached by a channelled ward. A fire-and-forget spell keeps the road's counter + the effect.
        struct BuffFact { std::uint32_t claims = 0, landed = 0, casts = 0, animated = 0, direct = 0; bool up = false, conc = false, done = false; };
        BuffFact BuffFacts(Ctx& c, int i) {
            const RE::FormID id    = VanillaForm(i ? kWardLesser : kOakflesh);
            auto*            spell = RE::TESForm::LookupByID<RE::SpellItem>(id);
            BuffFact         f;
            f.claims = Actuation::DevBuffClaimCount(id) - static_cast<std::uint32_t>(c.s->n[i]);
            f.landed = Actuation::DevBuffLandedCount(id) - static_cast<std::uint32_t>(c.s->n[2 + i]);
            f.casts  = CastsSinceOrCopy(c.id, id, c.s->n[4]);   // 12-07d: the carrier copy (FF000AA7) is what the engine fires
            f.up     = EffectUp(c.follower, spell);
            f.conc   = spell && spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration;
            if (CostParity::Active())   // the billing road per cast (TESSpellCastEvent cannot tell animated from direct): bills since the start
                for (const auto& e : CostParity::DevEvents())
                    if (e.caster == c.id && (e.spell == id || IsCopyOfSpell(e.spell, id)) && e.atMs >= c.s->n[4]) (e.road == CostParity::DevRoad::Direct ? f.direct : f.animated)++;
            f.done   = f.claims > 0 && (f.conc ? (f.casts > 0 || f.up) && (!CostParity::Active() || (f.animated > 0 && f.direct == 0)) : (f.up || f.landed > 0));
            return f;
        }
        Step BuffStep(Ctx& c) {
            auto&            s = *c.s;
            const RE::FormID sp[2] = { VanillaForm(kOakflesh), VanillaForm(kWardLesser) };
            if (!s.b[0]) {
                s.b[0] = true;
                s.n[4] = NowMs();
                for (int i = 0; i < 2; ++i) { s.n[i] = Actuation::DevBuffClaimCount(sp[i]); s.n[2 + i] = Actuation::DevBuffLandedCount(sp[i]); }
                if (!APMFBridge::CastSeatsSupported())
                    return Step::Info("Harbinger is absent or older than ABI 19: the animated claim road is not served and these buffs take the direct road by design "
                                      "(a documented degrade, nothing to verify)");
            }
            std::string detail;
            for (int i = 0; i < 2; ++i) {
                auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(sp[i]);
                const auto f    = BuffFacts(c, i);
                const auto arch = spell ? Actuation::ClassifyArchetype(spell) : Actuation::SpellArchetype{};
                if (f.done) s.b[1 + i] = true;
                detail += std::format("{}{} '{}': claim(s) filed {}, landed {}{}, effect active {}, predicted row {}", i ? "; " : "", i + 1, FormName(sp[i]), f.claims,
                                      f.conc ? f.casts : f.landed, f.conc ? " (animated casts observed; concentration)" : "", f.up ? "yes" : "no", Actuation::EngineRowName(arch.row));
            }
            s.note = detail;
            if (const auto w = BuffFacts(c, 1); w.conc && CostParity::Active() && w.direct > 0)   // a direct bill means the DIRECT road cast the ward
                return Step::Fail(std::format("the Lesser Ward was billed on the DIRECT road ({} direct, {} animated bill(s)): not the animated claim road; {}", w.direct, w.animated, detail));
            if (s.b[1] && s.b[2] && !CostParity::Active() && BuffFacts(c, 1).conc)   // parity off: no event tells the animated cast from a direct one
                return Step::Info("cannot prove the animated road (cost parity off): the Lesser Ward cast was observed, but only the cost-parity bills say which road cast it; " + detail);
            if (s.b[1] && s.b[2]) return Step::Pass("both buffs rode the animated claim road: " + detail + " (the caster the engine built is judged by the effect landing; [ctcensus] is log-only)");
            if (!c.inCombat && c.elapsed > 15.0f) return Step::Retry("the fight ended before both buffs landed; " + detail);
            return Step::Continue();
        }
        Step BuffTimeout(Ctx& c) {
            // A claim that never fires is the failure this test exists to catch, but only when the rule was actually reached. Oakflesh (Armor row)
            // filing a claim the engine never fires is the KNOWN open item (hc1-plan 11.4): INFO when the Ward half completed; no claim at all stays FAIL.
            const auto ok = BuffFacts(c, 0), ward = BuffFacts(c, 1);
            if (!ok.done && ok.claims > 0 && ok.casts == 0 && ward.done)
                return Step::Info("Oakflesh: known Armor-row no-fire (hc1-plan 11.4): the claim was filed and the engine never fired it; Lesser Ward rode the animated road: " + c.s->note);
            return Step::Fail("not both buffs completed the claim road in the window: " + c.s->note);
        }

        // ── class.c6_carriers ───────────────────────────────────────────────────────────────────────────
        // 84678a5: the class passive carriers follow the class state. Five scenarios, applied through the C5c writers (the runner restores the
        // snapshot): the rank read-back (faction MFOC_P_<Name>) must equal CarrierRanks() for every class that HAS a carrier, with the explicit
        // expectations the test list names. n[0] scenario, n[1] elapsed when applied; b[0] applied.
        const char* CarrierPre(Ctx&) { return ClassPre(); }
        void ClassSnapFix(Ctx&, FixtureRequest& r) { r.cls.snapshot = true; }
        struct Scn { const char* name; };
        constexpr Scn kScn[5] = { { "Warrior L7 equipped" }, { "Warrior mastered, Knight L3 equipped" }, { "T4 Living Legend equipped over mastered T3s" },
                                  { "Mercenary L5 equipped" }, { "classes OFF (nothing equipped)" } };
        bool ApplyScn(Ctx& c, int i, std::string& why) {
            const RE::FormID id = c.id;
            using Classes::Id;
            switch (i) {
            case 0: Classes::SetMastered(id, 0); return ApplyClass(id, "warrior", 7, false, why);
            case 1: Classes::SetMastered(id, Classes::Bit(Id::Warrior)); return ApplyClass(id, "knight", 3, false, why);
            case 2: {
                Classes::Mask m = 0;
                for (int k = static_cast<int>(Id::GreatKnight); k <= static_cast<int>(Id::Scout); ++k) m |= Classes::Bit(static_cast<Id>(k));
                Classes::SetMastered(id, m);
                return ApplyClass(id, "living-legend", 3, false, why);
            }
            case 3: Classes::SetMastered(id, 0); return ApplyClass(id, "mercenary", 5, false, why);
            default: {
                why.clear();
                const bool ok = Classes::ClearEquipped(id);
                Followers::RepublishActiveMirror();   // C10 HOOK (Classes.h)
                return ok;
            }
            }
        }
        Step CarrierStep(Ctx& c) {
            auto&       s = *c.s;
            const int   i = static_cast<int>(s.n[0]);
            if (i >= 5) return Step::Pass("all five scenarios read back as CarrierRanks() predicts; " + s.note);
            if (!s.b[0]) {
                std::string why;
                if (!ApplyScn(c, i, why)) return Step::RetryCant(std::format("scenario {} '{}' could not be applied: {}", i, kScn[i].name, why));
                Classes::RefreshCarriers(c.id);
                s.b[0] = true;
                s.n[1] = c.elapsed;
                s.n[2] = 0;
                s.n[3] = NowMs();
                RequestCarrier(c.id);
                return Step::Continue();
            }
            Classes::DevCarrierView v;
            const auto notBefore = std::chrono::steady_clock::now() - std::chrono::milliseconds(static_cast<long long>(NowMs() - s.n[3]));
            if (!FreshCarrier(c.id, notBefore, v)) { RequestCarrier(c.id); return Step::Continue(); }
            const auto fc = Classes::GetFollower(c.id);
            if (!fc) return Step::RetryCant("the follower has no class record");
            if (!v.resolved) return Step::RetryCant("the carrier forms are not resolved / the follower is not loaded (the ESL carriers did not resolve: see [classes] carriers)");
            const auto want = Classes::CarrierRanks(*fc);
            std::string diff;
            int topCapRanks = 0;
            for (std::size_t k = 0; k < Classes::kClassCount; ++k) {
                if (!v.hasFaction[k]) continue;
                if (v.ranks[k] != want[k])
                    diff += std::format(" {}: read {} want {};", Classes::Get(static_cast<Classes::Id>(k)).slug, v.ranks[k], static_cast<int>(want[k]));
                if (v.ranks[k] == 20 && i == 2) ++topCapRanks;
            }
            std::string expectFail;
            auto rk = [&](Classes::Id id) { return v.ranks[static_cast<std::size_t>(id)]; };
            if (i == 0 && rk(Classes::Id::Warrior) != 7) expectFail = "Warrior L7 must read rank 7";
            if (i == 1 && (rk(Classes::Id::Warrior) != Classes::kRankMasteredUnequipped || rk(Classes::Id::Knight) != 3))
                expectFail = std::format("mastered Warrior must read 100 (quarter) with Knight L3 equipped: read warrior {} knight {}", rk(Classes::Id::Warrior), rk(Classes::Id::Knight));
            if (i == 2 && topCapRanks < 2) expectFail = std::format("a T4 must lift its two T3 parents to the cap (20): {} found", topCapRanks);
            if (i == 3 && !v.mercFull) expectFail = "equipped Mercenary must carry the full ability spell";
            if (i == 4) {
                for (std::size_t k = 0; k < Classes::kClassCount; ++k) if (v.ranks[k] != 0) expectFail = "classes OFF must leave every rank 0";
                if (v.mercFull || v.mercQuarter || v.scoutQuarter || v.scoutLevel) expectFail += " abilities must be removed";
            }
            if (i == 0) {
                if (v.perksOnBase != v.perksExpected) expectFail += std::format(" the carrier perks on the base NPC: {} of {}", v.perksOnBase, v.perksExpected);
                if (v.processLive && v.entriesLive < v.entriesExpected) expectFail += std::format(" live perk entries {} of {}", v.entriesLive, v.entriesExpected);
            }
            const bool ok = diff.empty() && expectFail.empty();
            if (!ok) {
                s.n[2] += 1;
                if (c.elapsed - s.n[1] < 8.0f) { RequestCarrier(c.id); return Step::Continue(); }   // the reconcile retries on the main thread; allow 8 s
                return Step::Fail(std::format("scenario {} '{}': mismatch after 8 s:{}{} {}", i, kScn[i].name, diff, diff.empty() ? "" : ";", expectFail));
            }
            s.note += std::format("[{}: OK{}] ", kScn[i].name, i == 0 ? std::format(" perks {}/{} on base, entries {}/{} live{}", v.perksOnBase, v.perksExpected, v.entriesLive,
                                                                                    v.entriesExpected, v.processLive ? "" : " (no live process: entries not counted)") : std::string{});
            s.n[0] += 1;
            s.b[0] = false;
            return Step::Continue();
        }
        // TIMEOUT (review F1 of a34533c4 and F2 of 1d9fca2b, SELFTEST.md 8.1 item 5). A mismatch FAILs inside the step after 8 s, so only a
        // read-back that never came back fresh reaches here. DevReadCarriers always publishes when it runs, and RequestCarrier re-posts a read
        // in flight longer than kCarrierRepost, so a scenario applied >= 8 s ago (the step's own allowance) with no fresh read is the
        // main-thread pump not running the posted read: FAIL, named as that stall. Applied later than that, or none applied: RETRY.
        Step CarrierTimeout(Ctx& c) {
            const auto& s = *c.s;
            const int   i = static_cast<int>(s.n[0]);
            if (!s.b[0] || i < 0 || i >= 5) return Step::Retry(std::format("no scenario applied at the timeout (scenario {}); {}", i, s.note));
            const double since = c.elapsed - s.n[1];
            if (since < 8.0)
                return Step::Retry(std::format("scenario {} '{}' applied only {:.1f}s before the timeout, no read-back yet; {}", i, kScn[i].name, since, s.note));
            return Step::Fail(std::format("scenario {} '{}' applied at t={:.1f}s, and in {:.1f}s no carrier read-back came back fresh: the main-thread pump "
                                          "never ran the posted Classes::DevReadCarriers (re-posted every {}s), a pump / harness stall, not a carrier "
                                          "mismatch; {}",
                                          i, kScn[i].name, s.n[1], since, kCarrierRepost.count(), s.note));
        }

        // ── class.scout_speed ──────────────────────────────────────────────────────────────────────────
        // Scout +20% speed must apply at once (reviewer SEV-3-field: not only after he loots something). SpeedMult read before and after
        // equipping a mastered Scout through the writers; no looting is involved. n[0] before, b[0] applied.
        Step ScoutStep(Ctx& c) {
            auto&  s = *c.s;
            auto*  avo = c.follower->AsActorValueOwner();
            const double sp = avo ? avo->GetActorValue(RE::ActorValue::kSpeedMult) : 0.0;
            if (!s.b[0]) {
                s.n[0] = sp;
                std::string why;
                if (!ApplyClass(c.id, "scout", 20, true, why)) return Step::RetryCant("could not equip a mastered Scout: " + why);
                Classes::RefreshCarriers(c.id);
                s.b[0] = true;
                s.n[1] = c.elapsed;
                return Step::Continue();
            }
            RequestCarrier(c.id);
            Classes::DevCarrierView v;
            const bool haveV = FreshCarrier(c.id, std::chrono::steady_clock::now() - std::chrono::seconds(2), v);
            s.note = std::format("SpeedMult {:.1f} -> {:.1f} ({:.1f}% of before) {:.1f}s after the equip; Scout ability level present {}", s.n[0], sp,
                                 s.n[0] > 0 ? 100.0 * sp / s.n[0] : 0.0, c.elapsed - s.n[1], haveV ? v.scoutLevel : -1);
            if (s.n[0] > 0 && sp >= s.n[0] * 1.10) return Step::Pass("Scout speed applied immediately, no loot involved: " + s.note);
            if (c.elapsed - s.n[1] < 8.0f) return Step::Continue();
            return Step::Fail("Scout speed did NOT apply within 8 s of the equip: " + s.note);
        }

        // ── class.ally_buff_strength ───────────────────────────────────────────────────────────────────
        // marth Q58: how much stronger do Warlock / Nightblade make ally buffs, and the reviewer's rule that the bonus must NOT apply to an
        // ally buff. A temp row casts Courage on the nearest ally; the magnitude of the ACTIVE EFFECT on that ally is read three times (no
        // class, Warlock, Nightblade), each reading a FRESH cast (elapsedSeconds < 4). Verdict INFO with the three numbers.
        RE::Actor* OtherAlly(Ctx& c) {
            const auto snap = Followers::ActiveSnapshot();
            for (const RE::FormID f : *snap) {
                if (f == c.id || f == 0x14) continue;
                auto* a = RE::TESForm::LookupByID<RE::Actor>(f);
                if (a && !a->IsDead() && !a->IsDisabled()) return a;
            }
            return nullptr;
        }
        const char* AllyPre(Ctx& c) {
            if (const char* r = ClassPre()) return r;
            RE::FormID k = 0;
            if (!V(kCourage, k)) return "the Skyrim.esm Courage resolvable";
            if (!OtherAlly(c)) return "a second ally in the party (Courage is cast on the nearest ally; a lone follower has none)";
            return nullptr;
        }
        void AllyFix(Ctx&, FixtureRequest& r) {
            const RE::FormID k = VanillaForm(kCourage);
            r.cls.snapshot = true;
            r.spells.push_back(k);
            r.rows.push_back(Row(Vocab::kCondAlways, Vocab::kActCastTarget, k, 0.0f, 2 /*NearestAlly*/));
            r.magickaLendCover.push_back(k);   // 1207d: parity billed 75 against Cicero's permanent 64: starved for ~40 s after each cast (as bound_bow)
            AddFightRows(r);
            r.spawn.on = true;
        }
        // reads the Courage effect the row's cast put on an ally. a_fresh = the effect STARTED after the phase was applied (its age is under the
        // time since the apply, a_sinceApply), so a reading can never be an effect from the previous phase's cast.
        // 1207d read the FIRST other follower, 1207d's fix the NEAREST one at the read; 1214b: the row's NearestAlly pick is the product's, made
        // where he stands when it fires, and it was not the ally nearest at the read either (every cast landed on 750012C6 while the read looked
        // at 00015D09, so no fresh reading ever came and the run hit its timeout). The read now takes the YOUNGEST Courage instance on ANY other
        // party ally, so wherever the cast landed it is read; a_who names that ally.
        bool ReadCourage(Ctx& c, float a_sinceApply, double& a_mag, bool& a_fresh, RE::FormID* a_who = nullptr) {
            auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(VanillaForm(kCourage));
            if (!sp || sp->effects.empty() || !sp->effects[0]) return false;
            auto* want = sp->effects[0]->baseEffect;
            // The YOUNGEST matching instance (smallest elapsed): a stale or duplicate one (an earlier cast, a carrier copy sharing the MGEF)
            // must not stall the read.
            const EffectMirror::Fx* youngest = nullptr;
            RE::FormID              who      = 0;
            std::vector<EffectMirror::Ptr> keep;   // the mirrors the pointer may point into stay alive until the read
            const auto snap = Followers::ActiveSnapshot();
            for (const RE::FormID f : *snap) {
                if (f == c.id || f == 0x14) continue;
                auto* ally = RE::TESForm::LookupByID<RE::Actor>(f);
                if (!ally || ally->IsDead() || ally->IsDisabled()) continue;
                const auto fx = EffectMirror::Get(ally);   // INVARIANTS #84: the main-built mirror
                if (!fx || !fx->hasList) continue;
                keep.push_back(fx);
                for (const auto& e : fx->fx) {
                    if (!e.base || e.base != want) continue;
                    if (!youngest || e.elapsed < youngest->elapsed) { youngest = &e; who = f; }
                }
            }
            if (!youngest) return false;
            a_mag = youngest->magnitude;
            a_fresh = youngest->elapsed < a_sinceApply;
            if (a_who) *a_who = who;
            return true;
        }
        // n[0..2] magnitudes (none, Warlock, Nightblade), n[4] phase, b[0] phase applied, n[5] elapsed when applied.
        Step AllyStep(Ctx& c) {
            auto& s = *c.s;
            const int ph = static_cast<int>(s.n[4]);
            if (ph >= 3)
                return Step::Info(std::format("Courage on an ally: magnitude {:.2f} with no class, {:.2f} with Warlock (mastered), {:.2f} with Nightblade (mastered). The bonus must not "
                                              "apply to an ally buff, so all three should be equal{}", s.n[0], s.n[1], s.n[2],
                                              (std::fabs(s.n[1] - s.n[0]) > 0.01 || std::fabs(s.n[2] - s.n[0]) > 0.01) ? " -- THEY DIFFER: the bonus reaches ally buffs" : " -- they are equal"));
            if (!s.b[0]) {
                std::string why;
                bool ok = true;
                Classes::SetMastered(c.id, 0);
                if (ph == 0) { ok = Classes::ClearEquipped(c.id); Followers::RepublishActiveMirror(); }
                else ok = ApplyClass(c.id, ph == 1 ? "warlock" : "nightblade", 99, true, why);
                if (!ok) return Step::RetryCant(std::format("phase {} could not be set: {}", ph, why));
                Classes::RefreshCarriers(c.id);
                s.b[0] = true;
                s.n[5] = c.elapsed;
                return Step::Continue();
            }
            if (c.elapsed - s.n[5] < 3.0f) return Step::Continue();   // let the carriers settle before the cast that is read
            double mag = 0;
            bool fresh = false;
            RE::FormID who = 0;
            if (ReadCourage(c, static_cast<float>(c.elapsed - s.n[5]), mag, fresh, &who) && fresh) {
                s.n[ph] = mag;
                s.n[4] += 1;
                s.b[0] = false;
                s.note += std::format("phase {} read {:.2f} on {:08X} at t={:.0f}s; ", ph, mag, who, c.elapsed);
            }
            return Step::Continue();
        }
        // 1214b: no onTimeout made this a timer-only FAIL ("timeout after 420s"). A cast the engine's own caster did not fire in the window
        // judges nothing about the bonus: RETRY with the phases read so far.
        Step AllyTimeout(Ctx& c) {
            return Step::Retry(std::format("only {} of 3 phases read a fresh Courage cast in the window (the animated ally-buff claim fires when the engine's "
                                           "own caster does); {}", static_cast<int>(c.s->n[4]), c.s->note.empty() ? "nothing read" : c.s->note));
        }

        // ── aim.h5_miss_budget ─────────────────────────────────────────────────────────────────────────
        // H5 (APMF 62dc4e7 + MFO 7e8dc21): the ch.29 projectile-aim claim keeps an Archer's last-10-shots window within the miss budget. Archer
        // class + a bow + arrows fixture + the spawned hostile; the rows declare the ranged loadout and attack. Counters from APMF's own
        // GetProjectileAimState (shots / corrected / hits / misses / the window). PASS: >= 10 shots resolved and the window obeys the budget.
        const char* AimPre(Ctx& c) {
            if (const char* r = ClassPre()) return r;
            if (!Config::g_aimBudget.load()) return "bAimBudget on (the H5 miss budget)";
            if (!APMFBridge::DevReadAim(c.id).api) return "Harbinger ABI >= 36 (ch.29 projectile aim)";
            return nullptr;
        }
        void AimFix(Ctx&, FixtureRequest& r) {
            r.cls.snapshot = true;
            r.items.push_back({ VanillaForm(kHuntingBow), 1 });
            r.items.push_back({ VanillaForm(kIronArrow), 40 });
            r.rows.push_back(Row(Vocab::kCondFoeAny, Vocab::kActEquipRanged));
            r.rows.push_back(Row(Vocab::kCondFoeAny, Vocab::kActAttack));
            r.spawn.on = true;
            r.spawn.respawns = 6;
            r.probes = kProbeAim;
        }
        // b[0] class applied, n[0] elapsed when applied, n[1] seen a claim
        Step AimStep(Ctx& c) {
            auto& s = *c.s;
            if (!s.b[0]) {
                std::string why;
                if (!ApplyClass(c.id, "archer", 5, false, why)) return Step::RetryCant("could not equip Archer: " + why);
                s.b[0] = true;
                s.n[0] = c.elapsed;
                return Step::Continue();
            }
            const auto a = APMFBridge::DevReadAim(c.id);
            s.note = std::format("state {} budget {}: shots {} corrected {} hits {} hitsOther {} misses {} pending {} window {}/{} misses | uncorrectable {} wouldCorrect {} rankStood {}",
                                 a.state, a.budget, a.shots, a.corrected, a.hits, a.hitsOther, a.misses, a.pending, a.windowMisses, a.windowFill, a.uncorrectable,
                                 a.wouldCorrect, a.rankStood);
            if (a.state >= 1 && a.state <= 2) s.n[1] = 1;
            // 1214b: Tuxborn's APMF.log said "[ch.29] projectile-aim seat NOT installed -- Fire's launch call no longer calls Projectile::Launch
            // (another patcher got there first)": an input of THIS load order, not an MFO result. BLOCKED (retired for the load, not persisted).
            if (a.state == 3) return Step::Blocked("Harbinger refused the ch.29 AimSolve seat (state 3; MFO cannot see the reason): read APMF.log for the '[ch.29] ... NOT installed' line, which names why the seat was not installed (another plugin patching the launch call, VR, an APMF.ini switch; ClickUp 1dfcuabg82n): " + s.note);
            if (s.n[1] == 0 && c.elapsed - s.n[0] > 45.0f)
                return Step::Fail("no ch.29 claim engaged 45 s after the Archer equip (the sweep files one per ranged class follower): " + s.note);
            if (a.windowFill >= 10) {
                if (a.budget >= 10)
                    return Step::Info(std::format("budget {} = observe only (nothing is corrected, so no pass is possible); the window holds {} miss(es); {}", a.budget,
                                                  a.windowMisses, s.note));
                if (a.corrected == 0 && a.wouldCorrect == 0)
                    return Step::Fail("10+ shots resolved but Harbinger corrected none and would-correct none (the claim is not governing): " + s.note);
                if (a.windowMisses <= a.budget)
                    return Step::Pass(std::format("the last-10 window holds {} miss(es) <= budget {}; {}", a.windowMisses, a.budget, s.note));
                return Step::Fail(std::format("the last-10 window holds {} misses > budget {}; {}", a.windowMisses, a.budget, s.note));
            }
            return Step::Continue();
        }
        Step AimTimeout(Ctx& c) { return Step::RetryCant("fewer than 10 shots resolved in the window (the hostile died / no line of sight / he did not shoot); " + c.s->note); }

        // ── census.* (log-only features: counters present) ────────────────────────────────────────────
        Step ShapeCensusStep(Ctx&) {
            const auto d = Actuation::DevShapeCensus();
            if (!Config::g_spellShapeCensus.load())
                return Step::Info("bSpellShapeCensus = 0: the C0 shape census is silenced by the INI (nothing to judge)");
            if (d.ran && d.total > 0 && d.buckets > 0)
                return Step::Pass(std::format("the shape census ran at load: {} castable spell(s), {} skipped, {} bucket(s), wall {} selfHazard {} scriptRider {}", d.total, d.skipped,
                                              d.buckets, d.wall, d.selfHazard, d.scriptRider));
            return Step::Fail(std::format("bSpellShapeCensus is on but the census never reached its totals line (ran {}, total {}, buckets {})", d.ran, d.total, d.buckets));
        }
        Step InheritCensusStep(Ctx& c) {
            const auto d = ProgAllocator::ReadInheritCensusStats();
            c.s->note = std::format("{} summary line(s) this load, treePerksHeld {} of {}, held-in-no-tree {}", d.summaries, d.treePerksHeld, d.treeSet, d.heldNoTree);
            if (d.summaries == 0) return Step::Continue();
            if (d.treePerksHeld <= 0)
                return Step::Fail("the census ran but treePerksHeld = 0 (HasPerk is not answering on this character: an INVALID census); " + c.s->note);
            return Step::Info("the hidden-perk census ran; BRING THE [inherit-census] LIST TO MARTH (rule vs bonus) before card C2: " + c.s->note);
        }
        Step InheritCensusTimeout(Ctx& c) { return Step::Retry("no census summary within the window (the player poll has not completed a pass); " + c.s->note); }
        const char* AlwaysPre(Ctx&) { return nullptr; }

    }

    void ClearDrivenState() {
        {
            std::lock_guard lk(g_cvMx);
            g_cv.clear();
        }
        g_cs.clear();
    }

    void RegisterDriven() {
        // Highest value first (registry order = pick order). The fixtures() functions are the SELF-SETUP: rows, spawn, class, probes.
        Register({ "costparity.fireforget", "1dfcuabcr0c",
                   "(self-setup) cost parity on a fire-and-forget self heal (Skyrim.esm's, else the load order's cheapest): a hurt follower in a spawned fight casts it; magicka drops by the player-curve cost P",
                   120.0f, CostFFPre, CostFix, CostFFStep, CostTimeout });
        Register({ "costparity.concentration", "1dfcuabcr0c",
                   "(self-setup) cost parity on a concentration heal (Fast Healing): drain is P per second",
                   150.0f, CostConcPre, CostConcFix, CostConcStep, CostTimeout });
        Register({ "b1a.weapon_stays_right", "MFO-B1a (92b6e84)",
                   "(self-setup) a one-hander in the right hand: heal-left + offense rule leaves the weapon, no right claim",
                   120.0f, B1aPre, B1aFix, B1aStep, B1aTimeout });
        Register({ "buff.animated_claim_road", "bbf90fd",
                   "(self-setup) Oakflesh + Lesser Ward take the animated claim road and land",
                   120.0f, BuffPre, BuffFix, BuffStep, BuffTimeout });
        Register({ "class.c6_carriers", "84678a5 (C6)", "(self-setup) the class add-on live; the runner equips five class states and restores yours", 120.0f,
                   CarrierPre, ClassSnapFix, CarrierStep, CarrierTimeout });
        Register({ "class.scout_speed", "C6 reviewer SEV-3-field", "(self-setup) the class add-on live; a mastered Scout is equipped for the run", 60.0f,
                   CarrierPre, ClassSnapFix, ScoutStep, nullptr });
        Register({ "aim.h5_miss_budget", "H5 (62dc4e7 + 7e8dc21)",
                   "(self-setup) class add-on + Harbinger ABI 36 + bAimBudget; the runner equips Archer, a bow + arrows, and spawns a hostile",
                   360.0f, AimPre, AimFix, AimStep, AimTimeout });
        Register({ "class.ally_buff_strength", "marth Q58 (C6)",
                   "(self-setup) the class add-on live + a SECOND ally in the party; Courage is cast on the ally with no class / Warlock / Nightblade",
                   420.0f, AllyPre, AllyFix, AllyStep, AllyTimeout });
        Register({ "census.shape_ran", "bbf90fd", "(self-setup) nothing: reads the shape-census counters from load", 20.0f, AlwaysPre,
                   nullptr, ShapeCensusStep, nullptr });
        Register({ "census.hidden_perk_ran", "92604e0", "(self-setup) nothing: reads the inherit-census counters (the player must be in the world)", 90.0f,
                   AlwaysPre, nullptr, InheritCensusStep, InheritCensusTimeout });
    }

}
