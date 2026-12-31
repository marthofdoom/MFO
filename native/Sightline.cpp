#include "PCH.h"
#include "Sightline.h"
#include "probes/Probes.h"   // N0 [probe-ray]: times the engine rays this file already casts (counters only)
#include "MainThread.h"
#include "Runtime.h"   // G1: Runtime::Known(), the exact-build gate
#include "Followers.h"   // TeammateInFireLine walks the maintained party list
#include "apmf/APMFBridge.h"   // LosOf: Harbinger's own line of sight (ABI v18) answers Basis::Own
#include "iaus/kernel/KSolids.h"   // kSightLayers: the one table of the layers that stop a look
#include <limits>        // SegDist's +inf sentinel -- NOT in the PCH (the v1.0.8/9 CI lesson)

namespace MFO::Sightline {

    namespace {

        using Clock = std::chrono::steady_clock;

        // A verdict is trusted this long, then reads as Unknown. ~5 evaluator
        // ticks: long enough that the 133 ms cadence always finds a warm entry
        // while the pump keeps refreshing, short enough that a foe stepping
        // through a doorway is not "occluded" for a whole fight.
        constexpr float kFreshSeconds = 1.0f;

        // Two Occluded readings further apart than this are not "agreeing": the run
        // restarts. Mirrors the callers' trust window (Actuation kHealLosTrustSec,
        // 3 s), which cannot be included here.
        constexpr float kOccRunTrustSeconds = 3.0f;

        // Per-PAIR floor between measurements. PickFoe runs once per RULE per
        // tick, so one follower with five foe selectors would otherwise queue
        // five identical measurement batches into the same frame.
        // PER PAIR, NOT PER VIEWER (field 2026-09-29). The floor used to be one
        // stamp per viewer, so whichever batch posted first in a window DROPPED
        // every other batch that viewer asked for in the same 0.3 s -- the foe
        // selectors, CastAuto and the heal pick (PickAlly) all want different
        // targets from the same viewer on the same lap. The heal pick's ally
        // batch lost that race for seconds at a time (Jesper -> Herd measured at
        // 14:30:04.2, then not again until the apply at 14:30:09.9), its verdict
        // aged past kFreshSeconds into Unknown, Unknown passes, and the heal rule
        // named an occluded ally that the main thread then refused. Keyed per
        // pair, a batch only skips the targets measured in the last 0.3 s, so no
        // caller can starve another and the cost per pair is unchanged.
        constexpr float kRepostSeconds = 0.3f;

        // One verdict slot. A pair has TWO (Entry::s), one per Basis, so an
        // engine-basis reader (melee, engage-on-sight) never sees the own-ray
        // verdict and a spell/bow reader never sees the engine's cached bool.
        struct Slot {
            bool              los = false;
            Clock::time_point at{};
            // CONSECUTIVE Occluded measurements (reset by any Visible one). The heal
            // recipient check asks for two agreeing readings before it calls a sight
            // loss, so one flicker of a borderline line does not drop the recipient
            // (field 2026-09-30, Jesper -> Herd). Written with `los` under g_mx.
            std::uint16_t     occRun = 0;
        };
        struct Entry { Slot s[2]; };   // indexed by Idx(Basis)

        constexpr int Idx(Basis a_b) { return a_b == Basis::Own ? 1 : 0; }

        // Written by the MAIN thread (the measurement), read by the WORKER
        // (the evaluator) -- cross-thread by design, so a real lock (#4).
        // This mutex is a LEAF: nothing is called while holding it, so it can
        // never participate in an inversion with MainThread's queue mutex or
        // the combat-group lock the caller may be inside.
        std::mutex g_mx;
        std::unordered_map<std::uint64_t, Entry> g_cache;
        std::unordered_map<std::uint64_t, Clock::time_point> g_lastPost[2];   // [Idx(basis)], Key(viewer, target)

        constexpr std::uint64_t Key(RE::FormID a_viewer, RE::FormID a_target) {
            return (static_cast<std::uint64_t>(a_viewer) << 32) | a_target;
        }

        float Since(Clock::time_point a_t) {
            if (a_t.time_since_epoch().count() == 0) return 1.0e9f;
            return std::chrono::duration<float>(Clock::now() - a_t).count();
        }

        // MAIN THREAD ONLY. MFO's OWN physics raycast. Basis::Engine: fired ONLY
        // when the engine LoS already says CLEAR, to catch what HasLineOfSight
        // ignores (camp tents, cloth, some anim-static geometry) and to forgive a
        // foe one step up or down. Basis::Own (spells and bows): it is the WHOLE
        // verdict -- the engine's HasLineOfSight for an NPC viewer is a cached
        // bool the engine refreshes on its own schedule (no raycast), so it can be
        // stale or false whatever the geometry (field 2026-09-30).
        //
        // Layer: kCharController. We ask "could a walking body travel this
        // line?" -- solid nav geometry (walls, tent walls, closed doors) stops
        // it, while a THIN point-ray at head/torso height passes OVER a railing
        // and THROUGH an open doorway/gate (there is no char-controller
        // collision in the opening), so we do not over-block on the things a
        // spell should sail past. The caster's own capsule is excluded by
        // matching the ray's system group to the caster's; the target's own
        // capsule is excluded by ending each ray a margin short of the sampled
        // body point (kCharController rays otherwise stop on any actor capsule).
        //
        // Multi-sample: feet / torso / head. If ANY sample is clear the verdict
        // is VISIBLE -- a foe one stair up, or behind a low sill, is not
        // "occluded." Blocked ONLY when every sample is blocked.
        //
        // Unavailable (no parent cell, no bhkWorld; with a_strict also no char
        // controller) is NOT a verdict. Engine basis: the engine's own VISIBLE
        // stands (fail-open, as before). Own basis: the caller uses the engine's
        // answer for that one measurement and logs it (principle 7: never mask).
        // a_why names the reason. The worldLock scope is unchanged: read lock
        // around the picks only, g_mx never held here.
        enum class Ray { Clear, Blocked, Unavailable };
        Ray CustomRay(RE::Actor* a_vf, RE::Actor* a_tf, bool a_strict, const char*& a_why) {
            auto* cell = a_vf->GetParentCell();
            if (!cell) { a_why = "no cell"; return Ray::Unavailable; }
            auto* world = cell->GetbhkWorld();
            if (!world) { a_why = "no bhkWorld"; return Ray::Unavailable; }
            if (a_strict && !a_vf->GetCharController()) { a_why = "no controller"; return Ray::Unavailable; }

            // System group of the caster, so the ray skips the caster's own
            // char-controller capsule (same non-zero group => not collided).
            std::uint32_t casterFilter = 0;
            if (auto* cc = a_vf->GetCharController()) cc->GetCollisionFilterInfo(casterFilter);
            const std::uint32_t systemGroup = casterFilter >> 16;
            const std::uint32_t rayFilter =
                (systemGroup << 16) |
                static_cast<std::uint32_t>(RE::COL_LAYER::kCharController);

            // Eye origin: the true head/eye node (no camera offset -- this is a
            // world query, not a first-person aim).
            RE::NiPoint3 eye{}, dir{};
            a_vf->GetEyeVector(eye, dir, false);

            // Feet / torso / head of the target. GetHeight() is the live capsule
            // height; a nonsense value falls back to a nominal humanoid.
            const RE::NiPoint3 feet = a_tf->GetPosition();
            float h = a_tf->GetHeight();
            if (h <= 1.0f) h = 120.0f;
            const RE::NiPoint3 samples[3] = {
                { feet.x, feet.y, feet.z + 16.0f },        // just off the floor (dodge terrain)
                { feet.x, feet.y, feet.z + h * 0.55f },    // torso
                { feet.x, feet.y, feet.z + h * 0.90f },    // head
            };

            const float scale = RE::bhkWorld::GetWorldScale();
            constexpr float kTargetMargin = 48.0f;  // clears the target's own ~30u capsule

            RE::BSReadLockGuard lock(world->worldLock);
            for (const auto& pt : samples) {
                // Pull the endpoint a margin short of the body along the ray so
                // the target's OWN capsule is never the thing we call a wall.
                RE::NiPoint3 to = pt;
                const RE::NiPoint3 seg = to - eye;
                const float len = seg.Length();
                // Point-blank (within the margin): the segment would end inside the
                // target's own capsule, and nothing can stand in that gap -> clear.
                if (len <= kTargetMargin) return Ray::Clear;
                {
                    const float f = (len - kTargetMargin) / len;
                    to = { eye.x + seg.x * f, eye.y + seg.y * f, eye.z + seg.z * f };
                }

                RE::bhkPickData pick;
                pick.rayInput.from = eye * scale;   // NiPoint3 -> hkVector4 (implicit)
                pick.rayInput.to   = to  * scale;
                pick.rayInput.enableShapeCollectionFilter = false;
                pick.rayInput.filterInfo = rayFilter;

                { Probes::RayTimer rt(Probes::RaySite::OwnRay); world->PickObject(pick); }
                if (!pick.rayOutput.HasHit()) return Ray::Clear;  // a clear sample -> visible, done
            }
            return Ray::Blocked;  // every sample blocked
        }

        // MAIN THREAD ONLY -- the actual raycast. Resolves ids fresh (a handle
        // captured on the worker could be a different actor by the time the
        // frame runs it) and refuses anything without loaded 3D: a raycast
        // against an unloaded ref answers nothing and asks the havok world
        // about geometry that is not there.
        // a_changeOnly (MeasureNow's caller): log a verdict only when it CHANGES or the
        // pair was never measured -- not again merely because the entry went stale, which
        // a probe slower than kFreshSeconds (a big party's service period) would hit on
        // every measurement.
        //
        // a_basis picks the verdict (see Basis in the header), set by the CALLER, never
        // inferred here:
        //   Engine -- today's two-stage: engine HasLineOfSight first, the own ray only
        //             when the engine says CLEAR (it can only turn VISIBLE to OCCLUDED).
        //   Own    -- our ray ALONE decides (any clear sample VISIBLE, all blocked
        //             OCCLUDED); HasLineOfSight is not consulted unless the ray cannot
        //             run, in which case its answer is used for that one measurement and
        //             the failure is logged (rate-limited).
        // Cost: one Measure per (viewer, target, basis) pair per kRepostSeconds through
        // Want(), at most 3 picks each (worldLock read-held per ray, exactly as before).
        void Measure(RE::FormID a_viewer, const std::vector<RE::FormID>& a_targets, Basis a_basis,
                     bool a_changeOnly = false) {
            auto* vf = RE::TESForm::LookupByID<RE::Actor>(a_viewer);
            if (!vf || vf->IsDead() || !vf->Is3DLoaded()) return;

            for (const auto tid : a_targets) {
                auto* tf = RE::TESForm::LookupByID<RE::Actor>(tid);
                if (!tf || tf->IsDead() || !tf->Is3DLoaded()) continue;

                bool los = true;
                if (a_basis == Basis::Own) {
                    const char* why = nullptr;
                    const Ray r = CustomRay(vf, tf, /*a_strict=*/true, why);
                    if (r == Ray::Unavailable) {
                        // Principle 7: say so, then use the engine's cached answer for this
                        // one measurement. Main thread only, so a plain static is safe.
                        bool arg2 = false;
                        { Probes::RayTimer rt(Probes::RaySite::EngineLos); los = vf->HasLineOfSight(tf, arg2); }
                        static std::unordered_map<std::uint64_t, Clock::time_point> s_unavailLog;
                        if (s_unavailLog.size() > 256) s_unavailLog.clear();
                        auto& last = s_unavailLog[Key(a_viewer, tid)];
                        if (Since(last) >= 10.0f) {
                            last = Clock::now();
                            spdlog::warn("[los] {:08X} -> {:08X}: own ray unavailable ({}) -- engine cache used ({})",
                                         a_viewer, tid, why, los ? "VISIBLE" : "OCCLUDED");
                        }
                    } else {
                        los = (r == Ray::Clear);
                    }
                } else {
                    // The engine's own combat-AI LoS read. a_arg2 is an out-param
                    // the engine sets alongside the answer; only the return is the
                    // verdict. Verified against the pinned NG rev: this thunks
                    // RELOCATION_ID(53029, 53829) -- no VR id, but this function
                    // is only ever reached through MainThread::Post, which is a
                    // documented no-op on VR (pump refused), so VR never gets here.
                    bool arg2 = false;
                    { Probes::RayTimer rt(Probes::RaySite::EngineLos); los = vf->HasLineOfSight(tf, arg2); }
                    // Cheap engine check FIRST; the ray runs ONLY on a CLEAR, fails OPEN.
                    const char* why = nullptr;
                    if (los && CustomRay(vf, tf, /*a_strict=*/false, why) == Ray::Blocked) los = false;
                }

                std::lock_guard lk(g_mx);
                auto& e = g_cache[Key(a_viewer, tid)].s[Idx(a_basis)];
                // Transition-only logging (#22j): a stable verdict at pump
                // cadence would be a 7.5 Hz flood per follower-foe pair.
                const bool fresh = Since(e.at) <= kFreshSeconds;
                const bool never = e.at.time_since_epoch().count() == 0;
                if (a_changeOnly ? (never || e.los != los) : (!fresh || e.los != los)) {
                    spdlog::info("[los] {:08X} -> {:08X}: {}{}", a_viewer, tid,
                                 los ? "VISIBLE" : "OCCLUDED", a_basis == Basis::Own ? " (own ray)" : "");
                }
                // A stale run is not "agreeing": readings further apart than the trust window
                // restart the count (the new reading is run 1). Measured against the PREVIOUS
                // reading's stamp, so it must run before e.at is refreshed.
                if (!never && Since(e.at) > kOccRunTrustSeconds) e.occRun = 0;
                e.los = los;
                e.at  = Clock::now();
                e.occRun = los ? 0 : static_cast<std::uint16_t>(std::min<int>(e.occRun + 1, 0xFFFF));
            }
        }

    }

    const char* VerdictName(Verdict a_v) {
        switch (a_v) {
        case Verdict::Visible:  return "visible";
        case Verdict::Occluded: return "occluded";
        default:                return "unknown";
        }
    }

    Verdict Check(RE::FormID a_viewer, RE::FormID a_target, Basis a_basis) {
        return CheckWithin(a_viewer, a_target, kFreshSeconds, a_basis);
    }

    Verdict CheckWithin(RE::FormID a_viewer, RE::FormID a_target, float a_maxAgeSeconds, Basis a_basis) {
        // HARBINGER OWN LINE OF SIGHT (ABI v18). Basis::Own = "our ray alone": with APMF >= v18
        // that ray is Harbinger's (the same recipe, kLosFreshMs = 1 s trust, so a caller's longer
        // window collapses to it). LosOf() is a lock-free any-thread read that also keeps the pair
        // measured. It returns false below v18 / APMF absent / service unarmed: then MFO's own
        // cache below answers, exactly as before. Basis::Engine (melee) never goes here.
        if (a_basis == Basis::Own) {
            APMFBridge::LosReading r;
            if (APMFBridge::LosOf(a_viewer, a_target, r))
                return r.ageMs > static_cast<std::uint32_t>(a_maxAgeSeconds * 1000.0f) ? Verdict::Unknown : r.verdict;
        }
        std::lock_guard lk(g_mx);
        const auto it = g_cache.find(Key(a_viewer, a_target));
        if (it == g_cache.end()) return Verdict::Unknown;
        const auto& e = it->second.s[Idx(a_basis)];
        if (Since(e.at) > a_maxAgeSeconds) return Verdict::Unknown;   // also the never-measured slot
        return e.los ? Verdict::Visible : Verdict::Occluded;
    }

    int OccludedRun(RE::FormID a_viewer, RE::FormID a_target, float a_maxAgeSeconds, Basis a_basis) {
        if (a_basis == Basis::Own) {   // Harbinger's APMF_LosInfo::occludedRun (see CheckWithin)
            APMFBridge::LosReading r;
            if (APMFBridge::LosOf(a_viewer, a_target, r))
                return (r.verdict == Verdict::Occluded &&
                        r.ageMs <= static_cast<std::uint32_t>(a_maxAgeSeconds * 1000.0f))
                           ? static_cast<int>(r.occludedRun) : 0;
        }
        std::lock_guard lk(g_mx);
        const auto it = g_cache.find(Key(a_viewer, a_target));
        if (it == g_cache.end()) return 0;
        const auto& e = it->second.s[Idx(a_basis)];
        if (e.los) return 0;
        if (Since(e.at) > a_maxAgeSeconds) return 0;
        return e.occRun;
    }

    void Want(RE::FormID a_viewer, std::vector<RE::FormID> a_targets, Basis a_basis) {
        if (!a_viewer || a_targets.empty()) return;
        if (a_basis == Basis::Own) {
            // Harbinger keeps a pair measured while somebody ASKS for it (GetLineOfSight is the ask),
            // so with ABI >= 18 the "want" is a lock-free read per target and nothing is Posted.
            // If the first ask says Harbinger cannot answer (below v18 / unarmed) fall through to
            // MFO's own measurement below.
            APMFBridge::LosReading r;
            if (APMFBridge::LosOf(a_viewer, a_targets.front(), r)) {
                for (std::size_t i = 1; i < a_targets.size(); ++i) APMFBridge::LosOf(a_viewer, a_targets[i], r);
                return;
            }
        }
        auto& lastPost = g_lastPost[Idx(a_basis)];   // throttled per (pair, basis)
        {
            std::lock_guard lk(g_mx);
            // Bounded: a long session meets many foes. Stamps older than the
            // floor carry no information, so drop them when the map grows.
            if (lastPost.size() > 1024)
                std::erase_if(lastPost, [](const auto& kv) { return Since(kv.second) >= kRepostSeconds; });
            const auto now = Clock::now();
            std::erase_if(a_targets, [&](RE::FormID t) {
                auto& last = lastPost[Key(a_viewer, t)];
                if (Since(last) < kRepostSeconds) return true;   // measured (or queued) just now
                last = now;
                return false;
            });
            if (a_targets.empty()) return;
        }
        // Post OUTSIDE our lock (leaf-mutex discipline; MainThread has its own
        // queue mutex). Capture by value: FormIDs, never handles or pointers,
        // so the frame that runs this re-resolves against the live world.
        MainThread::Post([a_viewer, a_basis, targets = std::move(a_targets)]() {
            Measure(a_viewer, targets, a_basis);
        });
    }

    // Card G3 (Concealment.cpp). MAIN THREAD ONLY. The picks are CustomRay's: the same filter, the same world lock.
    namespace {
        // What stops MFO's own point rays (the reason for each layer: PointSeenNow's comment). One list for PointSeenNow and GroundAtNow.
        // The numbers stand in ONE table that the kernel's ray over a place's real shapes reads too (iaus/kernel/KSolids.h kSightLayers); here they are held to their names.
        constexpr std::uint64_t kCover = Iaus::Env::SightLayerBits();
        static_assert(kCover == ((1ull << static_cast<int>(RE::COL_LAYER::kStatic)) | (1ull << static_cast<int>(RE::COL_LAYER::kAnimStatic)) |
                                 (1ull << static_cast<int>(RE::COL_LAYER::kTrees)) | (1ull << static_cast<int>(RE::COL_LAYER::kProps)) |
                                 (1ull << static_cast<int>(RE::COL_LAYER::kTerrain)) | (1ull << static_cast<int>(RE::COL_LAYER::kGround))) &&
                          Iaus::Env::kLandLayer == static_cast<std::uint8_t>(RE::COL_LAYER::kTerrain),
                      "kSightLayers is not the list of layers named here");
        constexpr std::int8_t kBroadPhasePhantom = 2;   // hkpWorldObject::BroadPhaseType (Harbinger core/Sightline.cpp:276)
    }

#ifdef MFO_DEV_SELFTEST
    namespace {
        // RC-G1 names the thing a ray hit. TESHavokUtilities::FindCollidableRef is called only on 1.6.1170 and only when the
        // library resolves it to the address verified there (0x3FD3D0, the row Harbinger verifies for the same id 26003).
        void NameHit(const RE::hkpCollidable& a_coll, SolidHit& a_out) {
            static const bool s_ok = REL::Module::IsExactly(SKSE::RUNTIME_SSE_1_6_1170) &&
                                     REL::Relocation<std::uintptr_t>{ RE::Offset::TESHavokUtilities::FindCollidableRef }.address() -
                                             REL::Module::get().base() == 0x3FD3D0;
            if (!s_ok) return;
            if (auto* r = RE::TESHavokUtilities::FindCollidableRef(a_coll)) {
                a_out.ref = r->GetFormID();
                const auto* bo = r->GetBaseObject();
                a_out.base = bo ? bo->GetFormID() : 0;
            }
        }
    }
#endif

    std::uint32_t PointRayFilter(RE::Actor* a_who) {
        std::uint32_t f = 0;
        if (auto* cc = a_who ? a_who->GetCharController() : nullptr) cc->GetCollisionFilterInfo(f);
        return ((f >> 16) << 16) | static_cast<std::uint32_t>(RE::COL_LAYER::kCharController);
    }

    SolidHit SolidRayNow(RE::bhkWorld& a_world, const RE::NiPoint3& a_from, const RE::NiPoint3& a_to, std::uint32_t a_filter) {
        SolidHit     out;
        const float  scale = RE::bhkWorld::GetWorldScale();
        const float  whole = (a_to - a_from).Length();
        RE::NiPoint3 from = a_from;
        RE::BSReadLockGuard lock(a_world.worldLock);
        for (int pass = 0; pass < 6; ++pass) {
            const RE::NiPoint3 seg = a_to - from;
            const float        len = seg.Length();
            if (len <= 8.0f) break;
            RE::bhkPickData pick;
            pick.rayInput.from = from * scale;
            pick.rayInput.to   = a_to * scale;
            pick.rayInput.enableShapeCollectionFilter = false;
            pick.rayInput.filterInfo = a_filter;
            { Probes::RayTimer rt(Probes::RaySite::PointRay); a_world.PickObject(pick); }
            ++out.passes;
            if (!pick.rayOutput.HasHit()) break;   // nothing (more) on the way
            const auto* coll  = pick.rayOutput.rootCollidable;
            const auto  layer = static_cast<std::uint32_t>(coll->GetCollisionLayer());
            if (coll->broadPhaseHandle.type != kBroadPhasePhantom && layer < 64 && (kCover & (1ull << layer)) != 0) {
                const float h = pick.rayOutput.hitFraction;
                out.blocked  = true;
                out.layer    = layer;
                out.at       = { from.x + seg.x * h, from.y + seg.y * h, from.z + seg.z * h };
                out.fraction = whole > 0.0f ? (out.at - a_from).Length() / whole : 0.0f;
#ifdef MFO_DEV_SELFTEST
                NameHit(*coll, out);
#endif
                break;
            }
            const float f = pick.rayOutput.hitFraction + 8.0f / len;
            if (!(f < 1.0f)) break;                // what was hit stands at the end itself
            from = { from.x + seg.x * f, from.y + seg.y * f, from.z + seg.z * f };
        }
        return out;
    }

    bool GroundAtNow(RE::Actor* a_who, const RE::NiPoint3& a_point, float a_reach, float& a_groundZ) {
        if (!Runtime::Known() || !a_who) return false;
        auto* cell  = a_who->GetParentCell();
        auto* world = cell ? cell->GetbhkWorld() : nullptr;
        if (!world) return false;
        const auto hit = SolidRayNow(*world, { a_point.x, a_point.y, a_point.z + a_reach }, { a_point.x, a_point.y, a_point.z - a_reach },
                                     PointRayFilter(a_who));
        if (!hit.blocked) return false;
        a_groundZ = hit.at.z;
        return true;
    }

    PointSight PointSeenNow(RE::Actor* a_viewer, const RE::NiPoint3& a_point, float a_bodyHeight, SolidHit* a_heights) {
        if (!Runtime::Known() || !a_viewer || a_viewer->IsDead() || !a_viewer->Is3DLoaded()) return PointSight::Unavailable;
        auto* cell = a_viewer->GetParentCell();
        if (!cell) return PointSight::Unavailable;
        auto* world = cell->GetbhkWorld();
        if (!world) return PointSight::Unavailable;
        const std::uint32_t rayFilter = PointRayFilter(a_viewer);
        RE::NiPoint3 eye{}, dir{};
        a_viewer->GetEyeVector(eye, dir, false);
        const float h = a_bodyHeight > 1.0f ? a_bodyHeight : 120.0f;
        const RE::NiPoint3 samples[3] = {
            { a_point.x, a_point.y, a_point.z + 16.0f },       // just off the ground
            { a_point.x, a_point.y, a_point.z + h * 0.35f },   // a crouched torso
            { a_point.x, a_point.y, a_point.z + h * 0.65f },   // a crouched head
        };
        // ONLY SOLID WORLD GEOMETRY IS COVER. The character-controller ray also meets things that hide nobody:
        // other actors' capsules (the follower himself often stands between the viewer and a point behind him),
        // trigger and trap volumes, actor zones, stair helpers, collision boxes, invisible walls, glass. Harbinger's
        // line of sight learned this in the field (its core/Sightline.cpp "THE HIT FILTER": stair helpers and overlap
        // volumes read as walls). Here the rule is an ALLOW-LIST, because a point wrongly read as hidden is the
        // defect and a point wrongly read as seen only costs a candidate: a hit is a wall only on STATIC,
        // ANIMSTATIC, TREES, PROPS, TERRAIN or GROUND, and never when it is a phantom (an overlap volume). Any
        // other hit is passed through: the ray goes on from 8 units past it. Six hits in a row without a wall read
        // as Seen. PickObject's output is the CLOSEST hit (Harbinger core/SpaceQuery.cpp reads it the same way).
        bool seen = false;
        for (int i = 0; i < 3; ++i) {
            const auto hit = SolidRayNow(*world, eye, samples[i], rayFilter);
            if (a_heights) a_heights[i] = hit;
            if (!hit.blocked) {
                seen = true;
                if (!a_heights) break;
            }
        }
        return seen ? PointSight::Seen : PointSight::Hidden;
    }

    Verdict MeasureNow(RE::FormID a_viewer, RE::FormID a_target, Basis a_basis) {
        if (!a_viewer || !a_target || !Runtime::Known()) return Verdict::Unknown;   // G1: exact builds only (was VR-only)
        if (a_basis == Basis::Own) {   // Harbinger's stored verdict (the first ask reads Unknown: fail-open)
            APMFBridge::LosReading r;
            if (APMFBridge::LosOf(a_viewer, a_target, r)) return r.verdict;
        }
        auto* vf = RE::TESForm::LookupByID<RE::Actor>(a_viewer);
        auto* tf = RE::TESForm::LookupByID<RE::Actor>(a_target);
        // Measure() skips these without writing, and an older cache entry for the pair
        // must not answer for a measurement that did not happen.
        if (!vf || vf->IsDead() || !vf->Is3DLoaded()) return Verdict::Unknown;
        if (!tf || tf->IsDead() || !tf->Is3DLoaded()) return Verdict::Unknown;
        Measure(a_viewer, { a_target }, a_basis, /*a_changeOnly=*/true);
        return Check(a_viewer, a_target, a_basis);
    }

    void ClearTransientState() {
        std::lock_guard lk(g_mx);
        g_cache.clear();
        g_lastPost[0].clear();
        g_lastPost[1].clear();
    }

    namespace {

        // Distance from point p to segment [a,b] -- but only when p projects
        // BETWEEN the endpoints (an ally behind the caster or past the target
        // is not in the line of fire). Returns +inf otherwise. Same math as
        // CasterConsent's SegDist (its copy is private to the CheckCast hook).
        float SegDist(const RE::NiPoint3& p, const RE::NiPoint3& a, const RE::NiPoint3& b) {
            const RE::NiPoint3 ab = b - a, ap = p - a;
            const float len2 = ab.x * ab.x + ab.y * ab.y + ab.z * ab.z;
            if (len2 <= 1.0f) return ap.Length();
            const float t = (ap.x * ab.x + ap.y * ab.y + ap.z * ab.z) / len2;
            if (t < 0.0f || t > 1.0f) return std::numeric_limits<float>::max();
            const RE::NiPoint3 proj{ a.x + ab.x * t, a.y + ab.y * t, a.z + ab.z * t };
            return (p - proj).Length();
        }

        // ~a body off the line, CasterConsent's kLinePad.
        constexpr float kFireLinePad = 80.0f;

    }

    // #10 SEV-1: this can be called off the pump domain (the mid-stream ffWatch
    // runs from Packages::Pump), so it must NOT walk the live g_active vector the
    // job worker reallocates in Refresh. It reads the immutable FormID snapshot
    // Refresh publishes atomically under g_mx (ActiveSnapshot) and re-resolves
    // each id -- lock-free and UAF-free from any thread.
    bool TeammateInFireLine(RE::FormID a_caster, RE::FormID a_target) {
        if (!a_caster || !a_target || a_caster == a_target) return false;
        auto* cf = RE::TESForm::LookupByID<RE::Actor>(a_caster);
        auto* tf = RE::TESForm::LookupByID<RE::Actor>(a_target);
        if (!cf || !tf) return false;   // fail open -- see the header
        const auto cpos = cf->GetPosition();
        const auto tpos = tf->GetPosition();

        // THE PLAYER FIRST. The CheckCast hook's WouldHitTeammate walks
        // highActorHandles, which never contains the player -- a beam swept
        // across the player was invisible to it. A stream is exactly the
        // spell shape that catches the player, so the player is checked here
        // by name (and skipped when the player IS the intended target: a
        // heal stream aimed at the player must not hold on the player).
        if (auto* pc = RE::PlayerCharacter::GetSingleton();
            pc && pc != tf && pc != cf &&
            SegDist(pc->GetPosition(), cpos, tpos) <= kFireLinePad) {
            return true;
        }
        if (auto active = Followers::ActiveSnapshot()) {
            for (const RE::FormID id : *active) {
                auto* ally = RE::TESForm::LookupByID<RE::Actor>(id);
                if (!ally || ally == cf || ally == tf) continue;
                if (ally->IsDead() || !ally->Is3DLoaded()) continue;
                if (SegDist(ally->GetPosition(), cpos, tpos) <= kFireLinePad) return true;
            }
        }
        return false;
    }

#ifdef MFO_DEV_SELFTEST
    // Same test from a POINT (the caster's body is not at it yet): the strict-order dev client picks a point with a lane before he stands there.
    bool TeammateInFireLineFrom(RE::FormID a_caster, const RE::NiPoint3& a_from, RE::FormID a_target, RE::FormID* a_who, RE::NiPoint3* a_offset) {
        auto* cf = a_caster ? RE::TESForm::LookupByID<RE::Actor>(a_caster) : nullptr;
        auto* tf = a_target ? RE::TESForm::LookupByID<RE::Actor>(a_target) : nullptr;
        if (!cf || !tf) return false;   // fail open, as above
        const auto tpos = tf->GetPosition();
        if (auto* pc = RE::PlayerCharacter::GetSingleton();
            pc && pc != tf && pc != cf && SegDist(pc->GetPosition(), a_from, tpos) <= kFireLinePad) {
            if (a_who) *a_who = pc->GetFormID();
            if (a_offset) *a_offset = pc->GetPosition() - a_from;
            return true;
        }
        if (auto active = Followers::ActiveSnapshot()) {
            for (const RE::FormID id : *active) {
                auto* ally = RE::TESForm::LookupByID<RE::Actor>(id);
                if (!ally || ally == cf || ally == tf) continue;
                if (ally->IsDead() || !ally->Is3DLoaded()) continue;
                if (SegDist(ally->GetPosition(), a_from, tpos) <= kFireLinePad) {
                    if (a_who) *a_who = id;
                    if (a_offset) *a_offset = ally->GetPosition() - a_from;
                    return true;
                }
            }
        }
        return false;
    }
#endif

}
