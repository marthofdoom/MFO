// light.point, [light-why] and [light-follow] (dev builds only; Docs/SELFTEST.md section 16; iaus-five plan slice F5-R1). PASSIVE.
//
// CAN THE LIGHT AT A POINT BE READ? The game sums one function per light (id 108292 / 101303) that takes a point, but that function WRITES a
// field of the light it is given (BSLight+0x10, shared with the renderer), so it is NOT called. The same sum is made here from the scene's two
// light lists with plain reads, on the main thread, where the game itself makes it (inside the player's update) without a lock.
//
// THE PROOF: whenever the game refreshes the player's own light level, our sum at his point is compared with it (kSamples times).
//
// THE SELF-CHECK (SceneReadable): only on 1.6.1170 and 1.5.97, only when the three functions the formula was read from start with the bytes read
// then, and only when the light writer loads the very scene object this file reads. Anything else: refused, loudly, and nothing is read.
// Kept here and not in VerifiedAddresses.h, because a release DLL must not change by a dev test.
#include "selftest/LightCalc.h"
#include "selftest/SelfTest_internal.h"
#include "Followers.h"
#include "MainThread.h"
#include "Runtime.h"
#include "Sightline.h"
#include "apmf/APMFBridge.h"
#include "cast/Actuation.h"
#include "iaus/SpellBook.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <set>

namespace MFO::SelfTest {

    namespace {
        namespace LC = LightCalc;
        // Skyrim.esm SPEL Candlelight (Self) and Magelight (Aimed): esp_inspect.py on the master, 2026-12-24.
        constexpr RE::FormID kCandlelight = 0x00043324, kMagelight = 0x00043323;
        constexpr int        kGridHalf = 4;             // 9 x 9 points ...
        constexpr float      kGridStep = 150.0f;        // ... 150 units apart
        constexpr double     kCompareSec = 90.0;        // the comparing ends here with what it has
        constexpr int        kMaxLineRays = 12;         // shadow lights given a line test, per point
        constexpr float      kSunRay = 4096.0f;         // the game's own ray length for the sun

        double NowSec() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

        // ── the self-check ──
        using Head = std::array<std::uint8_t, 16>;
        struct Expect { const char* what; std::uint64_t se, ae; Head seHead, aeHead; };
        constexpr Expect kExpect[] = {
            { "light share", 101303, 108292,
              { 0x48, 0x83, 0xEC, 0x48, 0x4C, 0x8B, 0x49, 0x48, 0x4D, 0x3B, 0xC8, 0x75, 0x08, 0x0F, 0x57, 0xC0 },
              { 0x48, 0x83, 0xEC, 0x38, 0x4C, 0x8B, 0x49, 0x48, 0x4D, 0x3B, 0xC8, 0x75, 0x08, 0x0F, 0x57, 0xC0 } },
            { "scene sum", 99725, 106362,
              { 0x4C, 0x89, 0x4C, 0x24, 0x20, 0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x57, 0x48 },
              { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57 } },
            { "light writer", 38900, 39946,
              { 0x48, 0x8B, 0xC4, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8D },
              { 0x48, 0x8B, 0xC4, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8D } },
        };
        constexpr std::size_t kNodeLoad = 0xEB;   // in the light writer: mov r64, [rip + rel32] of the scene object, both runtimes

        std::string Hex(const std::uint8_t* a_p, std::size_t a_n) {
            std::string s;
            for (std::size_t i = 0; i < a_n; ++i) s += std::format("{}{:02X}", i ? " " : "", a_p[i]);
            return s;
        }
        std::string CheckScene() {
            const bool ae = REL::Module::IsExactly(SKSE::RUNTIME_SSE_1_6_1170), se = REL::Module::IsExactly(SKSE::RUNTIME_SSE_1_5_97);
            if (!ae && !se) return std::format("this game version ({}) was not read; only 1.6.1170 and 1.5.97 were", Runtime::BuildLabel());
            std::uintptr_t writer = 0;
            for (const auto& e : kExpect) {
                const auto  at   = REL::RelocationID(e.se, e.ae).address();
                const auto* have = reinterpret_cast<const std::uint8_t*>(at);
                const auto& want = se ? e.seHead : e.aeHead;
                if (std::memcmp(have, want.data(), want.size()) != 0)
                    return std::format("{} (id {}): expected {}, found {}", e.what, se ? e.se : e.ae, Hex(want.data(), want.size()), Hex(have, want.size()));
                writer = at;   // the last row
            }
            const auto*        load = reinterpret_cast<const std::uint8_t*>(writer + kNodeLoad);
            const std::uint8_t reg  = se ? 0x35 : 0x3D;   // rsi / rdi
            if (load[0] != 0x48 || load[1] != 0x8B || load[2] != reg)
                return std::format("the scene load at the light writer +{:X}: found {}", kNodeLoad, Hex(load, 7));
            std::int32_t rel = 0;
            std::memcpy(&rel, load + 3, sizeof(rel));
            const auto uses = writer + kNodeLoad + 7 + rel;
            const auto ours = reinterpret_cast<std::uintptr_t>(&RE::BSShaderManager::State::GetSingleton().shadowSceneNode[0]);
            if (uses != ours) return std::format("the light writer reads scene {:X}, this file {:X}", uses - REL::Module::get().base(), ours - REL::Module::get().base());
            return {};
        }
        // Empty = the scene may be read. Decided once, said once.
        const std::string& SceneRefused() {
            static const std::string s = [] {
                std::string why = CheckScene();
                if (why.empty()) spdlog::info("[light] self-check PASSED on {}: the light at a point can be summed", Runtime::BuildLabel());
                else spdlog::error("[light] REFUSED, no light is read: {}", why);
                return why;
            }();
            return s;
        }

        // ── the scene (MAIN THREAD) ──
        struct Spot {
            std::vector<LC::Lamp> lamps;   // those that can reach the point
            LC::Sun               sun;
            float                 sunNoFade = 0.0f;   // the NPC road leaves the sun's fade out
            int                   shadow = 0, reached = 0;
            [[nodiscard]] float Level() const { return LC::Level(lamps, sun); }
            // What the game's rule for everybody but the player gives: no line test, the sun always counted and without its fade.
            [[nodiscard]] float NpcLevel() const {
                auto all = lamps;
                for (auto& l : all) l.reaches = true;
                LC::Sun s = sun;
                s.counted = true;
                s.direct  = sunNoFade;
                return LC::Level(all, s);
            }
        };
        float Rgb(const RE::NiColor& a_c) { return a_c.red + a_c.green + a_c.blue; }

        // Is the way from a_from to the point free of solid things? A hit within 24 units of the point is the body standing there.
        bool Free(RE::bhkWorld& a_world, const RE::NiPoint3& a_from, const RE::NiPoint3& a_to, std::uint32_t a_filter) {
            const auto hit = Sightline::SolidRayNow(a_world, a_from, a_to, a_filter);
            return !hit.blocked || hit.at.GetDistance(a_to) <= 24.0f;
        }

        bool ReadSpot(const RE::NiPoint3& a_at, RE::Actor* a_for, Spot& a_out) {
            auto* node  = RE::BSShaderManager::State::GetSingleton().shadowSceneNode[0];
            auto* cell  = a_for ? a_for->GetParentCell() : nullptr;
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            if (!node || !world) return false;
            const auto  filter = Sightline::PointRayFilter(a_for);
            const auto& rt     = node->GetRuntimeData();
            int         rays   = 0;
            const auto  take   = [&](const RE::BSTArray<RE::NiPointer<RE::BSLight>>& a_list, LC::Array a_which) {
                for (const auto& b : a_list) {
                    const auto* ni = b ? b->light.get() : nullptr;
                    if (!ni) continue;
                    const auto& d = const_cast<RE::NiLight*>(ni)->GetLightRuntimeData();
                    LC::Lamp    l;
                    l.colour = Rgb(d.diffuse);
                    l.fade   = d.fade;
                    l.radius = d.radius.x;
                    l.dist   = ni->world.translate.GetDistance(a_at);
                    l.point  = b->pointLight;
                    l.array  = a_which;
                    if (!(LC::Share(l) > 0.0f)) continue;
                    if (a_which == LC::Array::Shadow) {
                        ++a_out.shadow;
                        if (rays < kMaxLineRays) {
                            ++rays;
                            l.reaches = !l.point || Free(*world, ni->world.translate, a_at, filter);
                        }
                        a_out.reached += l.reaches ? 1 : 0;
                    }
                    a_out.lamps.push_back(l);
                }
            };
            take(rt.activeLights, LC::Array::Active);
            take(rt.unk148, LC::Array::Shadow);   // the fork has no name for the scene's shadow lights
            if (auto* sun = rt.sunLight ? rt.sunLight->light.get() : nullptr) {
                const auto& d = sun->GetLightRuntimeData();
                a_out.sun.ambient = Rgb(d.ambient);
                a_out.sun.direct  = Rgb(d.diffuse) * d.fade;
                a_out.sunNoFade   = Rgb(d.diffuse);
            }
            if (auto* im = RE::ImageSpaceManager::GetSingleton()) a_out.sun.scale = im->data.baseData.hdr.sunlightScale;
            // The game drops the sun only outdoors, in a worldspace that is not of the fixed-dimensions kind, when the sun casts shadows and its ray is hit.
            const auto* ws  = a_for->GetWorldspace();
            const auto* dir = rt.shadowDirLight ? reinterpret_cast<const RE::BSLight*>(rt.shadowDirLight)->light.get() : nullptr;
            if (!cell->IsInteriorCell() && ws && dir && ws->flags.none(RE::TESWorldSpace::Flag::kFixedDimensions)) {
                const auto& r = dir->world.rotate.entry;
                const RE::NiPoint3 to{ a_at.x - r[0][0] * kSunRay, a_at.y - r[1][0] * kSunRay, a_at.z - r[2][0] * kSunRay };
                a_out.sun.counted = !Sightline::SolidRayNow(*world, a_at, to, filter).blocked;
            }
            return true;
        }

        // Where the game reads an actor's light: his torso node, else half his height above his feet.
        RE::NiPoint3 BodyPoint(RE::Actor* a) {
            const auto* p  = a->GetActorRuntimeData().currentProcess;
            const auto* mh = p ? p->middleHigh : nullptr;
            if (mh && mh->torsoNode) return mh->torsoNode->world.translate;
            auto at = a->GetPosition();
            at.z += a->GetHeight() * 0.5f;
            return at;
        }
        struct Cached { bool ok = false; float level = 0.0f, at = 0.0f; };   // at: the game time of the last refresh (high+0x3B0)
        Cached CachedOf(RE::Actor* a) {
            const auto* p = a->GetActorRuntimeData().currentProcess;
            const auto* h = p ? p->high : nullptr;
            return h ? Cached{ true, h->lightLevel, h->pCapVoiceFailsafeTimer } : Cached{};   // the fork's name for +0x3B0 is wrong: section 16
        }
        float       Hour() { auto* c = RE::Calendar::GetSingleton(); return c ? c->GetHour() : -1.0f; }
        const char* Where(RE::Actor* a) {
            auto* cell = a->GetParentCell();
            return !cell ? "?" : cell->IsInteriorCell() ? "indoors" : "outdoors";
        }

        // ── [light-follow] (MAIN THREAD) ──
        bool FollowLine(RE::FormID a_id) {
            auto* a  = RE::TESForm::LookupByID<RE::Actor>(a_id);
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (!a || !pc || a->IsDead() || !a->Is3DLoaded()) return false;
            const auto c = CachedOf(a), mine = CachedOf(pc);
            Spot       s;
            if (!c.ok || !ReadSpot(BodyPoint(a), a, s)) return false;
            const float age = mine.ok ? mine.at - c.at : -1.0f;   // the player's is at most half a second old
            const float npc = s.NpcLevel();
            spdlog::info("[light-follow] {:08X} where={} hour={:.1f} game={:.1f} age={:.1f} npcSum={:.1f} playerSum={:.1f} agree={} lamps={} shadow={} sneak={}",
                         a_id, Where(a), Hour(), c.level, age, npc, s.Level(), LC::Agree(npc, c.level) ? 1 : 0, s.lamps.size(), s.shadow, a->IsSneaking() ? 1 : 0);
            return true;
        }

        // ── the job of one run (MAIN THREAD, one step a frame) ──
        struct Job {
            std::vector<RE::FormID> party;
            double       t0 = 0.0;
            bool         have = false;
            float        lastAt = 0.0f;
            Spot         prev;
            LC::Tally    tally;
            float        worst = 0.0f;
            int          row = -kGridHalf;
            int          gridPoints = 0;
            float        gridMin = 0.0f, gridMax = 0.0f;
            std::uint32_t load = 0;
            std::string  why;
            std::atomic<bool> stop{ false }, done{ false };
        };
        std::shared_ptr<Job> g_job;   // WORKER

        bool Compare(Job& j, RE::PlayerCharacter* pc) {   // true = enough
            Spot cur;
            const auto c = CachedOf(pc);
            if (!c.ok || !ReadSpot(BodyPoint(pc), pc, cur)) { j.why = "the player's process or cell went away"; return true; }
            if (j.have && c.at != j.lastAt) {   // the game wrote it since our last frame: either of the two frames' sums may be the one
                const bool   prev = std::fabs(j.prev.Level() - c.level) < std::fabs(cur.Level() - c.level);
                const Spot&  s    = prev ? j.prev : cur;
                const float  ours = s.Level();
                const bool   ok   = LC::Agree(ours, c.level);
                const auto   other = ok ? LC::Other::None : LC::OtherLineTest(s.lamps, s.sun, c.level);
                float        active = 0.0f, shadow = 0.0f;   // points each light array gives
                std::size_t  nActive = 0;
                std::string  shares;                          // every shadow light's share, ":0" = our line test says it does not reach
                for (const auto& l : s.lamps) {
                    const float v = 100.0f * LC::Share(l);
                    if (l.array == LC::Array::Active) {
                        ++nActive;
                        active += v;
                        continue;
                    }
                    shares += std::format("{}{:.1f}:{}", shares.empty() ? "" : ",", v, l.reaches ? 1 : 0);
                    if (l.reaches) shadow += v;
                }
                LC::Count(j.tally, ok, other, LC::Telling(active + shadow, c.level));
                j.worst = std::max(j.worst, std::fabs(ours - c.level));
                spdlog::info("[light-cmp] i={} game={:.2f} ours={:.2f} agree={} otherLineTest={} active={}({:.1f}) shadowLamps={}({:.1f}) shadow={}/{} shares={} "
                             "ambient={:.1f} sun={:.1f} counted={} frame={}",
                             j.tally.n, c.level, ours, ok ? 1 : 0, other == LC::Other::Rare ? "1" : other == LC::Other::Chance ? "chance" : "0", nActive,
                             active, s.lamps.size() - nActive, shadow, s.reached, s.shadow, shares.empty() ? "-" : shares, 100.0f * s.sun.ambient / 3.0f,
                             100.0f * s.sun.scale * s.sun.direct / 3.0f, s.sun.counted ? 1 : 0, prev ? "before" : "this");
            }
            j.have   = true;
            j.lastAt = c.at;
            j.prev   = std::move(cur);
            return j.tally.n >= LC::kSamples || NowSec() - j.t0 > kCompareSec;
        }
        void GridRow(Job& j, RE::PlayerCharacter* pc) {
            const auto  feet = pc->GetPosition();
            const float up   = std::clamp(BodyPoint(pc).z - feet.z, 30.0f, 120.0f);
            std::string row;
            for (int x = -kGridHalf; x <= kGridHalf; ++x) {
                const RE::NiPoint3 at{ feet.x + kGridStep * x, feet.y + kGridStep * j.row, feet.z };
                float              ground = 0.0f;
                Spot               s;
                if (!Sightline::GroundAtNow(pc, at, 200.0f, ground) || !ReadSpot({ at.x, at.y, ground + up }, pc, s)) { row += " -"; continue; }
                const float v = s.Level();
                row += std::format(" {:.0f}", v);
                j.gridMin = j.gridPoints ? std::min(j.gridMin, v) : v;
                j.gridMax = j.gridPoints ? std::max(j.gridMax, v) : v;
                ++j.gridPoints;
            }
            spdlog::info("[light-grid] y={:+.0f} step={:.0f} |{}", kGridStep * j.row, kGridStep, row);
            ++j.row;
        }
        void Frame(std::shared_ptr<Job> j) {
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (j->stop) return;
            if (!pc || !pc->Is3DLoaded() || !pc->GetParentCell()) j->why = "the player is not loaded";
            else if (j->tally.n < LC::kSamples && j->row == -kGridHalf && !Compare(*j, pc)) { MainThread::Post([j]() { Frame(j); }); return; }
            else if (j->why.empty() && j->row <= kGridHalf) { GridRow(*j, pc); MainThread::Post([j]() { Frame(j); }); return; }
            else if (j->why.empty())
                for (const auto id : j->party) FollowLine(id);
            j->done = true;
        }

        // ── [light-follow] through the session: one line per follower, kind of place and three-hour slice of the day ──
        constexpr float        kFollowEverySec = 30.0f;
        constexpr std::size_t  kFollowMax = 96;
        std::mutex             g_followMx;   // leaf
        std::set<std::string>  g_followSaid;
        float                  g_followT = 0.0f;   // WORKER

        std::vector<RE::FormID> PartyIds() {   // WORKER
            std::vector<RE::FormID> out;
            for (const auto& h : Followers::g_active)
                if (auto p = h.get(); p && !p->IsDead()) out.push_back(p->GetFormID());
            return out;
        }

        // ── the test ──
        const char* PreLight(Ctx& c) {
            if (c.seenFor < 5.0f) return "5 s in the party";
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (c.inCombat || !pc || pc->IsInCombat()) return "out of combat";
            return nullptr;
        }
        void FixLight(Ctx&, FixtureRequest& q) {
            for (const auto id : { kCandlelight, kMagelight })
                if (const auto f = VanillaForm(id)) q.spells.push_back(f);
        }
        Step StepLight(Ctx& c) {
            if (!c.s->b[0]) {
                c.s->b[0] = true;
                (void)Iaus::SpellBook::Read(c.follower);   // asks for a fresh book: the two lent spells are in it a few seconds later
                if (g_job) g_job->stop = true;
                g_job = nullptr;
                if (SceneRefused().empty()) {
                    g_job        = std::make_shared<Job>();
                    g_job->party = PartyIds();
                    g_job->t0    = NowSec();
                    MainThread::Post([j = g_job]() { Frame(j); });
                }
                return Step::Continue();
            }
            if (!c.s->b[1] && c.elapsed >= 8.0f) {
                c.s->b[1] = true;
                LightWhy(c.follower);
            }
            if (!c.s->b[1]) return Step::Continue();
            if (!SceneRefused().empty()) return Step::Info("REFUSED, the light of a point is not read here: " + SceneRefused());
            if (!g_job || !g_job->done) return Step::Continue();
            const auto& j = *g_job;
            const auto& t = j.tally;
            const auto  text = std::format("{} samples, {} within {:.0f} points or {:.0f}%, {} more if another line test is assumed, {} undecided, worst {:.1f} off; "
                                           "{} telling (lamps of twice the tolerance), {} of them within; grid {} points {:.0f} to {:.0f}{}",
                                           t.n, t.agree, LC::kAbsTol, 100.0f * LC::kRelTol, t.lineOnly, t.undecided, j.worst, t.telling, t.tellingAgree,
                                           j.gridPoints, j.gridMin, j.gridMax, j.why.empty() ? "" : "; " + j.why);
            switch (LC::Judge(t)) {
            case LC::End::Dim: return Step::Info("not enough light here: " + text);
            case LC::End::Holds: return Step::Pass(text);
            case LC::End::LineTest: return Step::Info("the sum may hold, our line test differs from the game's: " + text);
            case LC::End::Undecided: return Step::Info("undecided, with these shadow lights a match can be chance: " + text);
            case LC::End::Wrong: return Step::Fail("our sum is not the game's: " + text);
            default: return Step::Retry("too few samples: " + text);
            }
        }
        void TeardownLight(RE::FormID, Scratch&) {
            if (g_job) g_job->stop = true;
            g_job = nullptr;
        }
    }

    // WORKER. One line per light spell he knows and per recipient: which of the plan's causes D1 to D4 stops it now.
    void LightWhy(RE::Actor* a_f) {
        auto* pc = RE::PlayerCharacter::GetSingleton();
        if (!a_f || !pc) return;
        const auto isLight = [](RE::SpellItem* a_sp) {
            for (const auto* e : a_sp->effects)
                if (e && e->baseEffect && e->baseEffect->data.archetype == RE::EffectArchetypes::ArchetypeID::kLight) return true;
            return false;
        };
        const auto                  book = Iaus::SpellBook::Read(a_f);
        std::vector<RE::SpellItem*> spells;
        const auto add = [&](RE::FormID a_id) {
            auto* sp = a_id ? RE::TESForm::LookupByID<RE::SpellItem>(a_id) : nullptr;
            if (sp && isLight(sp) && spells.size() < 8 && std::find(spells.begin(), spells.end(), sp) == spells.end()) spells.push_back(sp);
        };
        add(VanillaForm(kCandlelight));
        add(VanillaForm(kMagelight));
        if (book)
            for (const auto& e : book->entries)
                if (e.source == Iaus::SpellSource::Spell) add(e.form);
        std::vector<RE::Actor*> to{ a_f, pc };
        for (const auto& h : Followers::g_active)
            if (auto p = h.get(); p && p.get() != a_f && !p->IsDead() && to.size() < 6) to.push_back(p.get());   // held by g_active this tick
        const bool controller = a_f->GetActorRuntimeData().combatController != nullptr;
        spdlog::info("[light-why] {:08X} fight={} book={} spells={} recipients={} harbinger={} castSeats={}", a_f->GetFormID(), controller ? 1 : 0,
                     book ? "read" : "not-read", spells.size(), to.size(), APMFBridge::Available() ? 1 : 0, APMFBridge::CastSeatsSupported() ? 1 : 0);
        for (auto* sp : spells) {
            const Iaus::SpellEntry* entry = nullptr;
            if (book)
                for (const auto& e : book->entries)
                    if (e.form == sp->GetFormID() && e.source == Iaus::SpellSource::Spell) entry = &e;
            const bool forPlayer = Actuation::BuffServedAtAlly(a_f, sp, pc);
            for (auto* r : to) {
                LC::WhyIn i;
                i.self         = r == a_f;
                i.selfDelivery = sp->GetDelivery() == RE::MagicSystem::Delivery::kSelf;
                i.aimed        = Actuation::BuffAimedLightWhy(sp, Actuation::ClassifyArchetype(sp)) != nullptr;
                i.controller   = controller;
                i.served       = !i.self && Actuation::BuffServedAtAlly(a_f, sp, r);
                i.asked        = forPlayer;
                i.bookLight    = entry && entry->light;
                const unsigned w = LC::Why(i);
                std::string    stops;
                static constexpr std::pair<unsigned, const char*> kNames[] = { { LC::kD1, "D1" }, { LC::kD2, "D2" }, { LC::kD3, "D3" }, { LC::kD4, "D4" }, { LC::kOther, "other" } };
                for (const auto& [bit, name] : kNames)
                    if (w & bit) stops += (stops.empty() ? "" : "+") + std::string(name);
                bool       held   = false;
                const bool ooc    = !controller && Actuation::SubstrateRoadFor(a_f, sp, r, /*a_oocTable=*/true, held);
                spdlog::info("[light-why] {:08X} spell={:08X} '{}' to={:08X} {} fight={} delivery={} inBook={} drop={} road={} oocRoad={} stops={}", a_f->GetFormID(),
                             sp->GetFormID(), FormName(sp->GetFormID()), r->GetFormID(), i.self ? "himself" : r == pc ? "player" : "follower", controller ? 1 : 0,
                             i.selfDelivery ? "self" : i.aimed ? "aimed" : "other", entry ? 1 : 0, entry ? static_cast<int>(entry->drop) : -1, i.served ? 1 : 0,
                             ooc ? 1 : 0, stops.empty() ? "nothing" : stops);
            }
        }
    }

    // WORKER, every unpaused pump tick.
    void LightTick(float a_dt) {
        if ((g_followT += a_dt) < kFollowEverySec) return;
        g_followT = 0.0f;
        auto ids = PartyIds();
        if (ids.empty()) return;
        MainThread::Post([ids = std::move(ids)]() {
            if (!SceneRefused().empty()) return;
            for (const auto id : ids) {
                auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
                if (!a || !a->Is3DLoaded()) continue;
                const auto key = std::format("{:08X} {} {}", id, Where(a), static_cast<int>(Hour() / 3.0f));
                {
                    std::lock_guard lk(g_followMx);
                    if (g_followSaid.size() >= kFollowMax || g_followSaid.contains(key)) continue;
                }
                if (!FollowLine(id)) continue;
                std::lock_guard lk(g_followMx);
                g_followSaid.insert(key);
            }
        });
    }

    void ClearLightState() {
        if (g_job) g_job->stop = true;
        g_job     = nullptr;
        g_followT = 0.0f;
        std::lock_guard lk(g_followMx);
        g_followSaid.clear();
    }

    void RegisterLight() {
        Register(Peaceful({ "light.point", "F5-R1 (iaus-five plan)",
                            "(any place, best with a lamp near) out of combat; compares the light sum of a point with the game's own value for the player, once",
                            140.0f, &PreLight, &FixLight, StepLight, nullptr, &TeardownLight }));
    }

}
