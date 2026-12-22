// iaus/MovePass.cpp -- the host side of the movement pass (contract in iaus/MovePass.h). PURE.
// The bodies are kernel/KMovePass.h's (GPU slice G5c), one text for the DLL, the sim and the GPU: each function here is one call of it with the host's types.
// What lives here: the clock of phase 1, the working memory of a thread, and the picture's caches of exact inputs (HostSide: they change no result, and a
// shared one is never written).
#include "iaus/MovePass.h"
#include "iaus/Iaus_internal.h"
#include "iaus/MoveOrder.h"
#include "iaus/kernel/KMovePass.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace MFO::Iaus::MovePass {

    namespace {
        // The working memory of one call, one a thread (the kernel's twin: pass::ListsK). It keeps its storage, never a result.
        struct Lists {
            std::map<Trust::Region, float> price; std::vector<pass::NearRow> nearFoes; std::vector<pass::FoeNearRow> foeNear;
            std::vector<pass::GenRank> found; std::map<SpotKey, SpotHit> all; std::vector<SpotHit> fresh; std::map<FormID, bool> sight;
            std::vector<PathUnit> walks; std::vector<pass::QueueRow> queue;
            std::vector<RayAsk> want, part; std::vector<pass::AskRank> ranks, mine; std::set<std::int32_t> asked; std::set<std::uint32_t> stays;
            std::vector<pass::Plan> plans; std::vector<const pass::Triple*> picked; std::vector<std::uint8_t> open; std::vector<pass::Triple> table;
            std::vector<pass::RowOrder> order; std::vector<float> stay, inc;
            Env::Path route;
        };
        static_assert(pass::ListsContract<Lists>, "Lists breaks the working memory's contract");
        Lists& Mine() { thread_local Lists l; return l; }

        // The class profiles as the text reads them.
        struct HostProfiles { ClassProfiles of; Kernel::ScoreProfile operator()(std::uint8_t a_id) const { return detail::ProfileView(of(a_id)); } };

        // Who answers the pass on the host: the profiled out-of-line queries, and the picture's caches.
        struct HostSide {
            Lists& lists; Env::Scratch* e = nullptr;   // e: the routes' and the rays'. Only phase 1 asks them

            std::int32_t TriAt(const Env::View& v, const Env::Vec3& p) const { return Env::TriAt(v, p); }
            float HeightAt(const Env::View& v, std::int32_t tri, float x, float y) const { return Env::HeightAt(v, tri, x, y); }
            std::int32_t NearestTri(const Env::View& v, const Env::Vec3& p, float a_max, Env::Vec3& a_on) const { return Env::NearestTri(v, p, a_max, a_on); }
            bool FindPath(const Env::View& v, const Env::Vec3& from, const Env::Vec3& to, std::int32_t fromTri, std::int32_t toTri, const Env::Walker& who, const std::vector<float>& avoid) const {
                return Env::FindPath(v, { from, to, fromTri, toTri, who, avoid }, *e, lists.route);
            }
            const std::vector<Env::CorridorStep>& Corridor() const { return e->corridor; }
            bool GeomSees(const Env::View& v, const Env::Vec3& a, const Env::Vec3& b, const Tuning& t, const Env::SightTuning& sight) const { return Move::GeomSees(v, a, b, t, *e, sight); }
            std::size_t Resume(const PartyPicture&, int&, int&) const { return 0; }   // a unit is never cut on the host: the clock stands between units
            bool Pause(const PartyPicture&, int, int) const { return false; }
            bool Check(CheckId id, const GenIn& g, const Cand& c) const { return kSpotChecks[static_cast<std::size_t>(id)](g, c, *e); }
            void Points(const PartyPicture& pic, const Env::View& v, std::int32_t tri, const Tuning& t, std::vector<Cand>& out) const { Move::Points(v, tri, t, out, pic.mesh.get()); }

            void NewMesh(PartyPicture& pic, const Env::View& v, bool moved) const {
                if (moved) WallVerts(v, pic.wallVert);
                if (moved || !pic.mesh || pic.mesh->cen.size() != v.tris.size()) { pic.mesh = FactsOf(v); pic.exitMemo.reset(); pic.exitFlood.reset(); pic.still.clear(); }
                std::erase_if(pic.still, [&](const auto& s) { return !pass::ById(pic.party, s.who) && !pass::ById(pic.foes, s.who); });
            }
            void WalkOf(PartyPicture& pic, const Env::View& v, Work::Walked& out, FormID who, const Env::Vec3& p, std::int32_t tri, const Env::Walker& w, const Tuning& t) const { out = { who, KeptWalk(pic, v, who, p, tri, w, t.spotRadius) }; }
            std::vector<Cand>& PointsOf(PartyPicture& pic, std::uint32_t member) const {   // his candidate points, once for all his (action, kind) units
                auto& all = pic.work.points; if (all.size() < pic.party.size()) all.resize(pic.party.size());
                return all[member];
            }

        // His walk, or last window's when he has not moved at all (a flood reads the mesh, the doors, the point and WalkerBits).
        static PartyPicture::Still& StillOf(PartyPicture& pic, FormID who, const Env::Vec3& p, std::int32_t tri, const Env::Walker& w) {
            PartyPicture::Still* s = nullptr;
            for (auto& e : pic.still) if (e.who == who) { s = &e; break; }
            if (!s) { pic.still.push_back({}); s = &pic.still.back(); s->who = who; }
            if (s->tri != tri || s->p.x != p.x || s->p.y != p.y || s->p.z != p.z || s->bits != WalkerBits(w)) { *s = {}; s->who = who; s->p = p; s->tri = tri; s->bits = WalkerBits(w); }
            return *s;
        }
        static std::shared_ptr<const Work::Flood> KeptWalk(PartyPicture& pic, const Env::View& v, FormID who, const Env::Vec3& p, std::int32_t tri, const Env::Walker& w, float radius) {
            PartyPicture::Still& s = StillOf(pic, who, p, tri, w);
            if (!s.flood || s.radius != radius) { auto f = std::make_shared<Work::Flood>(); f->who = who; Flood(v, p, tri, w, radius, kMoveBudget.gatherTris, *f, pic.mesh.get()); s.flood = f; s.radius = radius; }
            return s.flood;
        }
        static std::uint8_t OwnExits(PartyPicture& pic, const Env::View& v, const Member& m, const Tuning& t) {
            PartyPicture::Still& s = StillOf(pic, m.id, m.p, m.tri, m.who);
            if (s.exitU != t.spotExitU) { s.open = OpenOctants(v, m.tri, m.p, m.who, t, pic.mesh.get()); s.exitU = t.spotExitU; }
            return ExitsOf(s.open, m.p, pic.foes, t);
        }
        // A spot's ways out: the mesh's half is worked out once per spot (only for the exact point of its key, and the plain walker's bits).
        static std::uint8_t SpotExits(PartyPicture& pic, const Env::View& v, SpotKey key, std::int32_t tri, const Env::Vec3& p, const Env::Walker& w, const Tuning& t) {
            const auto plain = [&] {
                if (key != KeyOfPoint(tri, static_cast<int>(key & 3)) || tri < 0 || static_cast<std::size_t>(tri) >= pic.mesh->cen.size() || WalkerBits(w) != WalkerBits(Env::Walker{})) return false;
                const Env::Vec3 c = pic.mesh->cen[static_cast<std::size_t>(tri)]; Env::Vec3 q = c;
                if (key & 3) { const Env::Vec3& k = v.verts[v.tris[static_cast<std::size_t>(tri)].v[(key & 3) - 1]]; q = { 0.5f * (c.x + k.x), 0.5f * (c.y + k.y), 0.5f * (c.z + k.z) }; }
                return q.x == p.x && q.y == p.y && q.z == p.z; };
            if (!plain()) return ExitsOf(OpenOctants(v, tri, p, w, t, pic.mesh.get()), p, pic.foes, t);
            const auto slot = static_cast<std::size_t>(key);
            if (!pic.exitMemo || pic.exitMemo->exitU != t.spotExitU || pic.exitMemo->open.size() != v.tris.size() * 4) {
                pic.exitMemo = std::make_shared<ExitMemo>(); pic.exitMemo->exitU = t.spotExitU; pic.exitMemo->open.assign(v.tris.size() * 4, 0xFFFF); }
            if (pic.exitMemo->open[slot] == 0xFFFF) {
                const std::uint8_t o = OpenOctants(v, tri, p, w, t, pic.mesh.get());
                if (pic.exitMemo.use_count() > 1) pic.exitMemo = std::make_shared<ExitMemo>(*pic.exitMemo);   // a copy of the picture reads it: never written under it
                pic.exitMemo->open[slot] = o;
            }
            return ExitsOf(static_cast<std::uint8_t>(pic.exitMemo->open[slot]), p, pic.foes, t);
        }
        };
    }

    std::int64_t Quant(float s) { return pass::Quant(s); }
    void File(PartyPicture& pic) { pass::File(pic); }
    void Freeze(PartyPicture& pic, const Env::View& v, const Tuning& t) { pass::Freeze(pic, v, t, HostSide{ Mine() }); }

    bool Phase1(PartyPicture& pic, const Env::View& v, Env::Scratch& s, const ClassProfiles& profiles, const Tuning& t, std::vector<RayAsk>& asks, float sliceMs) {
        const HostSide side{ Mine(), &s }; const HostProfiles of{ profiles };
        // The clock only decides where to pause. What is computed never depends on it.
        const auto t0 = std::chrono::steady_clock::now();
        const auto more = [&] { return sliceMs > 0.0f && std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count() < sliceMs; };
        do { if (pass::Phase1Units(pic, v, of, t, asks, 1, side)) return true; } while (more());
        return false;
    }

    void Answer(PartyPicture& pic, std::span<const RayAnswer> answers, const Tuning& t) { pass::Answer(pic, answers, t); }
    void Phase3(PartyPicture& pic, const ClassProfiles& profiles, const Tuning& t, std::vector<Assignment>& out) { pass::Phase3(pic, HostProfiles{ profiles }, t, out, HostSide{ Mine() }); }
    void Adopt(PartyPicture& pic, std::span<const Assignment> as) { pass::Adopt(pic, as); }
    void Orders(PartyPicture& pic, std::span<const Assignment> as, const Tuning& t) { pass::Orders(pic, as, t); }
}

namespace MFO::Iaus::Move {
    MoveOrder OrderOf(const PartyPicture& pic, const Member& m, const Assignment& a, const Tuning& t) { return MovePass::pass::OrderOf(pic, m, a, t); }
}
