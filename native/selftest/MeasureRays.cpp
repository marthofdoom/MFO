// dev.ray_census (dev builds only; Docs/SELFTEST.md section 13, Docs/research/2026-12/real-cover-plan.md): about 1,000 fixed point pairs
// over the navmesh around the player, each rayed eye height to the three crouched heights the hiding search reads, through
// Sightline::SolidRayNow (the search's own ray). It answers what the rays of this place hit. Rays on the MAIN thread, kPairsPerFrame
// pairs a frame; nothing is moved and nothing saved. One [census] line per pair, a header and a total.
#include "selftest/SelfTest_internal.h"
#include "MainThread.h"
#include "NavWalk.h"
#include "Sightline.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <random>

namespace MFO::SelfTest {

    namespace {
        constexpr float       kWalk = 4000.0f, kEye = 108.0f, kBody = 120.0f, kShort = 400.0f, kLong = 1500.0f;
        constexpr std::size_t kPairs = 1000, kPairsPerFrame = 10;   // 3 rays a pair: 30 rays a frame

        struct Census {
            std::vector<std::pair<RE::NiPoint3, RE::NiPoint3>> pairs;   // main thread
            std::size_t       next = 0;
            int               rays = 0, blocked = 0;
            double            sumUs = 0.0, worstUs = 0.0;
            std::string       why;
            std::atomic<bool> done{ false };
            bool              ok = false;
        };
        std::shared_ptr<Census> g_census;   // WORKER

        // The same pairs for the same cell and navmesh: mt19937's own output, seeded by the cell, indices by the remainder.
        void MakePairs(Census& a_c, const std::vector<NavWalk::NavPoint>& a_pts, std::uint32_t a_seed) {
            std::mt19937      rng(a_seed);
            const std::size_t third = kPairs / 3;
            std::size_t       longs = 0, shorts = 0, mids = 0;
            for (int tries = 0; tries < 60000 && a_c.pairs.size() < kPairs && a_pts.size() > 1; ++tries) {
                const auto& a = a_pts[rng() % a_pts.size()].p;
                const auto& b = a_pts[rng() % a_pts.size()].p;
                const float d = a.GetDistance(b);
                if (d < 64.0f) continue;
                std::size_t& bucket = d > kLong ? longs : d < kShort ? shorts : mids;
                if (bucket >= (&bucket == &mids ? kPairs - 2 * third : third) && tries < 40000) continue;   // a bucket the place cannot fill is made up
                ++bucket;
                a_c.pairs.emplace_back(a, b);
            }
        }

        void Step_(std::shared_ptr<Census> a_c) {
            auto* pc    = RE::PlayerCharacter::GetSingleton();
            auto* cell  = pc ? pc->GetParentCell() : nullptr;
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            if (!world) {
                a_c->why = "the player's cell or its physics world went away";
                a_c->done = true;
                return;
            }
            const auto filter = Sightline::PointRayFilter(pc);
            for (std::size_t n = 0; n < kPairsPerFrame && a_c->next < a_c->pairs.size(); ++n, ++a_c->next) {
                const auto& [from, to] = a_c->pairs[a_c->next];
                const RE::NiPoint3 eye{ from.x, from.y, from.z + kEye };
                const float        z[3] = { 16.0f, kBody * 0.35f, kBody * 0.65f };
                std::string        text;
                for (int i = 0; i < 3; ++i) {
                    const auto t0  = std::chrono::steady_clock::now();
                    const auto hit = Sightline::SolidRayNow(*world, eye, { to.x, to.y, to.z + z[i] }, filter);
                    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
                    ++a_c->rays;
                    a_c->sumUs += us;
                    a_c->worstUs = std::max(a_c->worstUs, us);
                    if (hit.blocked) {
                        ++a_c->blocked;
                        text += std::format(" h{}[L{}@{:.2f} ref={:08X} base={:08X} n={}]", i, hit.layer, hit.fraction, hit.ref, hit.base, hit.passes);
                    } else {
                        text += std::format(" h{}[clear n={}]", i, hit.passes);
                    }
                }
                spdlog::info("[census] i={} from={:.0f},{:.0f},{:.0f} to={:.0f},{:.0f},{:.0f} d={:.0f}{}", a_c->next, from.x, from.y, from.z, to.x, to.y,
                             to.z, from.GetDistance(to), text);
            }
            if (a_c->next < a_c->pairs.size()) {
                MainThread::Post([a_c]() { Step_(a_c); });
                return;
            }
            a_c->ok   = !a_c->pairs.empty();
            a_c->done = true;
        }

        void Start(std::shared_ptr<Census> a_c) {
            auto* pc   = RE::PlayerCharacter::GetSingleton();
            auto* cell = pc ? pc->GetParentCell() : nullptr;
            if (!cell) {
                a_c->why  = "no player cell";
                a_c->done = true;
                return;
            }
            std::string why;
            const auto  pts = NavWalk::WalkPoints(pc, nullptr, kWalk, why);
            MakePairs(*a_c, pts, cell->GetFormID() * 2654435761u + static_cast<std::uint32_t>(pts.size()));
            const auto* ws  = pc->GetWorldspace();
            const auto* ext = cell->IsExteriorCell() ? cell->GetCoordinates() : nullptr;
            spdlog::info("[census] START cell={:08X} worldspace={:08X} grid={},{} scale={} build={} points={} ({}) pairs={}", cell->GetFormID(),
                         ws ? ws->GetFormID() : 0, ext ? ext->cellX : 0, ext ? ext->cellY : 0, RE::bhkWorld::GetWorldScale(), MFO_BUILD_SHA,
                         pts.size(), why, a_c->pairs.size());
            a_c->why = why;
            Step_(a_c);
        }

        const char* PreCensus(Ctx& c) {
            if (c.seenFor < 5.0f) return "5 s in the party";
            if (c.inCombat) return "out of combat";
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (!pc || pc->IsInCombat()) return "the player out of combat";
            return nullptr;
        }
        Step StepCensus(Ctx& c) {
            if (!c.s->b[0]) {
                c.s->b[0] = true;
                g_census  = std::make_shared<Census>();
                MainThread::Post([p = g_census]() { Start(p); });
                return Step::Continue();
            }
            if (!g_census || !g_census->done.load()) return Step::Continue();
            const auto& z = *g_census;
            if (!z.ok) return Step::Retry("no pairs to ray: " + z.why);
            return Step::Info(std::format("{} pairs, {} rays, {} blocked ({:.0f}%), ray time mean {:.0f} us worst {:.0f} us", z.pairs.size(), z.rays,
                                          z.blocked, 100.0 * z.blocked / std::max(1, z.rays), z.sumUs / std::max(1, z.rays), z.worstUs));
        }
    }

    void RegisterRayCensus() {
        Register(Peaceful({ "dev.ray_census", "RC-G1 (real-cover plan)", "(any place) out of combat; rays about 1,000 pairs around the player, once",
                            180.0f, &PreCensus, nullptr, StepCensus, nullptr }));
    }

}
