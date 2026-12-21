// iaus/Spots.cpp -- the host side of the spot generators, the spot considerations' combination and the mesh helpers of the movement pass (S1). PURE.
// The bodies are kernel/KSpots.h's (GPU slice G5b), one text for the DLL, the sim and the GPU: each function here is one call of it with the host's types.
// What lives here: the builders of the per-place facts (FactsOf, WallVerts), the working memory of a thread, the exit walk's cache.
#include "iaus/Spots.h"
#include "iaus/Iaus_internal.h"

namespace MFO::Iaus::Move {

    using spots::Mid;

    float Dist(const Env::Vec3& a, const Env::Vec3& b) { return spots::Dist(a, b); }
    float Work::Flood::At(std::int32_t tri) const { return WalkAt(d, tri); }
    std::uint32_t Work::Offered(std::int32_t spot, std::uint32_t member, std::uint8_t action) const { return OfferedIn(offers, spot, member, action); }

    static_assert(FloodContract<Work::Flood> && MeshContract<MeshFacts> && PicContract<PartyPicture> && spots::GenContract<GenIn>, "a host type breaks the movement contract");

    std::shared_ptr<const MeshFacts> FactsOf(const Env::View& v) {
        auto m = std::make_shared<MeshFacts>();
        m->cen.resize(v.tris.size()); m->in.resize(v.tris.size()); m->out.resize(v.tris.size());
        for (std::size_t i = 0; i < v.tris.size(); ++i) m->cen[i] = Env::Centroid(v, static_cast<std::int32_t>(i));
        for (std::size_t i = 0; i < v.tris.size(); ++i)
            for (std::size_t k = 0; k < 3; ++k) {
                const Env::Tri& T = v.tris[i]; const std::int32_t nb = T.nb[k];
                if (nb < 0 || static_cast<std::size_t>(nb) >= v.tris.size()) continue;
                const Env::Vec3 e = Mid(v.verts[T.v[k]], v.verts[T.v[(k + 1) % 3]]);
                m->in[i][k] = Dist(m->cen[i], e); m->out[i][k] = Dist(e, m->cen[static_cast<std::size_t>(nb)]);
            }
        return m;
    }

    void WallVerts(const Env::View& v, std::vector<std::uint8_t>& out) {
        out.assign(v.verts.size(), 0);
        for (const Env::Tri& T : v.tris)
            for (int k = 0; k < 3; ++k)
                if (T.kind[k] == Env::Edge::Wall) { out[T.v[k]] = 1; out[T.v[(k + 1) % 3]] = 1; }
    }

    void KernelFactsOf(Env::ViewK& to, const MeshFacts& m, const std::vector<std::uint8_t>& wall) {
        static_assert(sizeof(std::array<float, 3>) == sizeof(float[3]));
        const auto rows = [](const std::vector<std::array<float, 3>>& v) { return Kern::KSpan<const float[3]>(reinterpret_cast<const float(*)[3]>(v.data()), static_cast<int>(v.size())); };
        to.cen = Kern::KSpan<const Env::Vec3>(m.cen.data(), static_cast<int>(m.cen.size())); to.in = rows(m.in); to.out = rows(m.out);
        to.wallVert = Kern::KSpan<const std::uint8_t>(wall.data(), static_cast<int>(wall.size()));
    }

    namespace {
        // The host's working memory, one a thread, only the triangles touched are cleaned again (a 16k mesh cost 63 KB a flood, 60 to 80 floods a window).
        struct SpotScr {
            std::vector<HeapRow> heap;
            std::vector<float> best; std::vector<std::int32_t> touched;
            Work::Flood oct;
            std::vector<float> here;
        };
        static_assert(SpotScrContract<SpotScr>, "SpotScr breaks the scratch contract");
        SpotScr& Scr() { thread_local SpotScr s; return s; }

        // What the kernel text asks of the host: the profiled out-of-line ray, and CheckExit's walk kept in the picture (PartyPicture::exitFlood).
        struct HostOps {
            Env::Sight CastRay(const Env::View& v, const Env::Vec3& a, const Env::Vec3& b, Env::Scratch& s, const Env::SightTuning& t, float endMargin) const { return Env::CastRay(v, a, b, s, t, endMargin); }
            std::shared_ptr<const Work::Flood> ExitFlood(const GenIn& g, const Cand& c, float radius, SpotScr&) const {
                const std::pair<SpotKey, std::uint32_t> id{ c.key, WalkerBits(g.m.who) };
                auto& memo = g.pic.exitFlood;
                const auto find = [&]() -> std::shared_ptr<const Work::Flood> {
                    if (!memo) return {};
                    const auto it = memo->find(id);
                    return it != memo->end() && it->second.radius == radius && it->second.p.x == c.p.x && it->second.p.y == c.p.y && it->second.p.z == c.p.z ? it->second.f : nullptr; };
                auto kept = find();
                if (!kept) {
                    auto made = std::make_shared<Work::Flood>();
                    Flood(g.v, c.p, c.tri, g.m.who, radius, kExitTris, *made, g.pic.mesh.get());
                    kept = made;
                    if (!memo || memo->size() >= kExitFloods) memo = std::make_shared<Work::ExitFloods>();
                    else if (memo.use_count() > 1) memo = std::make_shared<Work::ExitFloods>(*memo);   // a copy of the picture reads it: never written under it
                    (*memo)[id] = { c.p, radius, kept };
                }
                return kept;
            }
        };
    }

    void Flood(const Env::View& v, const Env::Vec3& from, std::int32_t tri, const Env::Walker& who, float radius, int maxTris, Work::Flood& out, const MeshFacts* mesh) { spots::Flood(v, from, tri, who, radius, maxTris, out, mesh, Scr()); }
    void Points(const Env::View& v, std::int32_t tri, const Tuning& t, std::vector<Cand>& out, const MeshFacts* mesh) { spots::Points(v, tri, t, out, mesh); }
    std::uint64_t DoorwayOf(const Env::View& v, const std::vector<std::uint8_t>& wall, std::int32_t tri, int k, const Tuning& t) { return spots::DoorwayOf(v, wall, tri, k, t); }
    std::array<std::uint64_t, 2> PortalsAt(const Env::View& v, const std::vector<std::uint8_t>& wall, std::int32_t tri, const Env::Vec3& p, const Tuning& t) { return spots::PortalsAt(v, wall, tri, p, t); }
    std::uint8_t OpenOctants(const Env::View& v, std::int32_t tri, const Env::Vec3& p, const Env::Walker& who, const Tuning& t, const MeshFacts* mesh) { return spots::OpenOctants(v, tri, p, who, t, mesh, Scr()); }
    std::uint8_t ExitsOf(std::uint8_t open, const Env::Vec3& p, const std::vector<Foe>& foes, const Tuning& t) { return spots::ExitsOf(open, p, foes, t); }
    std::uint8_t ExitsAt(const Env::View& v, std::int32_t tri, const Env::Vec3& p, const std::vector<Foe>& foes, const Env::Walker& who, const Tuning& t) {
        return ExitsOf(OpenOctants(v, tri, p, who, t), p, foes, t);
    }
    bool GeomSees(const Env::View& v, const Env::Vec3& a, const Env::Vec3& b, const Tuning& t, Env::Scratch& s, const Env::SightTuning& sight) { return spots::GeomSees(HostOps{}, v, a, b, t, s, sight); }

    bool GenFiring(const GenIn& g, const Cand& c, float& r) { return spots::GenFiring(g, c, r); }
    bool GenCover(const GenIn& g, const Cand& c, float& r) { return spots::GenCover(g, c, r); }
    bool GenHighGround(const GenIn& g, const Cand& c, float& r) { return spots::GenHighGround(g, c, r); }
    bool GenChokepoint(const GenIn& g, const Cand& c, float& r) { return spots::GenChokepoint(g, c, r); }
    bool GenFlank(const GenIn& g, const Cand& c, float& r) { return spots::GenFlank(g, c, r); }
    bool GenHealReach(const GenIn& g, const Cand& c, float& r) { return spots::GenHealReach(g, c, r); }
    bool GenPeel(const GenIn& g, const Cand& c, float& r) { return spots::GenPeel(g, c, r); }
    bool GenKite(const GenIn& g, const Cand& c, float& r) { return spots::GenKite(g, c, r); }
    bool GenRegroup(const GenIn& g, const Cand& c, float& r) { return spots::GenRegroup(g, c, r); }
    bool GenRetreatExit(const GenIn& g, const Cand& c, float& r) { return spots::GenRetreatExit(g, c, r); }
    bool GenReachUnreach(const GenIn& g, const Cand& c, float& r) { return spots::GenReachUnreach(g, c, r); }
    bool CheckSight(const GenIn& g, const Cand& c, Env::Scratch& s) { return spots::CheckSight(HostOps{}, g, c, s); }
    bool CheckCover(const GenIn& g, const Cand& c, Env::Scratch& s) { return spots::CheckCover(HostOps{}, g, c, s); }
    bool CheckExit(const GenIn& g, const Cand& c, Env::Scratch&) { return spots::CheckExit(HostOps{}, g, c, Scr()); }

    bool KeptHolds(SpotKind k, const GenIn& g, const Cand& c) { return spots::KeptHolds(k, g, c); }
    bool IsMove(Family f) { return spots::IsMove(f); }
    bool HoldPoint(const Member& m, Env::Vec3& p, std::int32_t& tri) { return spots::HoldPoint(m, p, tri); }
    bool HoldOffered(const PartyPicture& pic, const Member& m, const RankedAction& a, const Tuning& t) { return spots::HoldOffered(pic, m, a, t); }
    std::uint32_t AllowedKinds(const RoadCaps& c, const Tuning& t) { return spots::AllowedKinds(c, t); }
    std::uint32_t SpotKindsFor(const ClassGate& g) { return spots::SpotKindsFor(g); }

    float ScoreSpot(const SpotFacts& f, Family fam, const Profile& p, const Tuning& t, std::vector<Term>* terms) {
        if (!terms) return spots::ScoreSpot(f, fam, detail::ProfileView(p), t, nullptr);
        spots::SpotTerms list; const float out = spots::ScoreSpot(f, fam, detail::ProfileView(p), t, &list);
        terms->insert(terms->end(), list.begin(), list.end());
        return out;
    }
}
