// tools/gpu/dllequiv/SpotProbe.inc -- GPU slice G5b's part of fuzz.cpp (included once, inside its anonymous namespace, after EnvProbe.inc).
// The movement pass's pure half over random small meshes (EnvProbe.inc's, and one larger one in twelve: the two short walks fill their triangle budgets there):
// iaus/Spots.h (floods, points, doorways, octants, every generator and geometry check over every triangle's points, the kind rules, the spot score with its terms),
// iaus/EnvTrust.h (random lives of a table whose bounds are small, so that rows are dropped), iaus/Light.h's field and detection formula, iaus/MoveOrder.h's
// order rows. Every answer goes into the hash: base vs new.
// In a G5b tree the same questions run on the kernel twins (ViewK with KernelFactsOf's facts, PartyPictureK and SpotScrK carved at Move::CapsFor, TableK, FieldK,
// MoveTuningView): stderr view5b ... mismatches 0 refused 0. Again with one working list too small, where a call may only refuse or give the same answer:
// overflow5b ... wrong 0. And kernel/KList.h's map, set, erase and resize against the standard ones: list5b ... wrong 0.
struct SpotCounts { long cases = 0, gens = 0, offered = 0, checks = 0, passed = 0, scores = 0, vetoed = 0, marks = 0, cleared = 0, distrusted = 0, lit = 0, octFull = 0, exitFull = 0,
                    viewed = 0, mismatch = 0, refused = 0, tight = 0, tightRefused = 0, tightWrong = 0, lists = 0, listWrong = 0; } g_spot;
std::uint64_t g_s5c = 0, g_s5ck = 0x1F83D9ABFB41BD6Bull;   // g_s5ck: the draws only a G5b tree makes
int Rk5b(int n) { std::swap(g_s, g_s5ck); const int r = Ri(n); std::swap(g_s, g_s5ck); return r; }
namespace MV = MFO::Iaus::Move;
namespace TR = MFO::Iaus::Trust;
namespace LT = MFO::Iaus::Light;

#if __has_include("iaus/kernel/KSpots.h")
#define DLLEQ_SPOT5B 1
void ListProbe5b() {
    namespace KN = MFO::Kern;
    struct Row { int no; float v; bool operator==(const Row&) const = default; };
    ++g_spot.lists; bool ok = true;
    const int cap = Rk5b(12); std::vector<KN::KPair<int, Row>> mem(12); KN::KMap<int, Row> m; m.rows = KN::SpanVec<KN::KPair<int, Row>>(mem.data(), cap);
    std::vector<int> smem(12); KN::KSet<int> s; s.rows = KN::SpanVec<int>(smem.data(), cap);
    std::map<int, Row> hm; std::set<int> hs; bool full = false, sfull = false;
    const auto same = [&] {
        ok &= m.size() == hm.size() && s.size() == hs.size() && m.empty() == hm.empty() && s.empty() == hs.empty() && m.Overflowed() == full && s.Overflowed() == sfull;
        auto i = m.begin(); for (const auto& [k, v] : hm) { ok &= i != m.end() && i->first == k && i->second == v; ++i; }
        auto j = s.begin(); for (const int k : hs) { ok &= j != s.end() && *j == k; ++j; } };
    for (int n = Rk5b(40); n > 0 && ok; --n) {
        const int k = Rk5b(16), op = Rk5b(8); const Row v{ n, static_cast<float>(k) };
        const bool room = hm.size() < static_cast<std::size_t>(cap) || hm.count(k), sroom = hs.size() < static_cast<std::size_t>(cap) || hs.count(k);
        if (op < 3) { const auto r = m.try_emplace(k, v); if (room) { const auto h = hm.try_emplace(k, v); ok &= r.second == h.second && r.first->second == h.first->second; } else { full = true; ok &= !r.second; } }
        else if (op < 4) { m[k] = v; if (room) hm[k] = v; else full = true; }
        else if (op < 6) { const bool r = s.insert(k); if (sroom) ok &= r == hs.insert(k).second; else { sfull = true; ok &= !r; } }
        else if (op < 7) { const auto odd = [&](const auto& e) { return (e.first + n) % 3 == 0; }; ok &= KN::EraseIf(m, odd) == std::erase_if(hm, odd); }
        else { const auto f = m.find(k); const auto& cm = m; ok &= (f != m.end()) == (hm.count(k) == 1) && (cm.find(k) != cm.end()) == (hm.count(k) == 1) && m.count(k) == hm.count(k) && s.count(k) == hs.count(k); if (f != m.end()) ok &= f->second == hm[k]; }
        same();
    }
    m.clear(); hm.clear(); s.clear(); hs.clear(); same();
    std::vector<int> a, amem(12); for (int i = Rk5b(12); i > 0; --i) a.push_back(Rk5b(6)); KN::SpanVec<int> b(amem.data(), 12); for (const int x : a) b.push_back(x);
    const auto eq = [&] { ok &= a.size() == b.size(); for (std::size_t i = 0; ok && i < a.size(); ++i) ok &= a[i] == b[i]; };
    const auto two = [](int x) { return x % 2 == 0; }; ok &= KN::EraseIf(b, two) == static_cast<std::size_t>(std::erase_if(a, two)); eq();
    if (!a.empty()) { const std::size_t i = static_cast<std::size_t>(Rk5b(static_cast<int>(a.size()))); a.erase(a.begin() + static_cast<std::ptrdiff_t>(i)); KN::EraseAt(b, i); eq(); }
    const std::size_t to = static_cast<std::size_t>(Rk5b(13)); a.resize(to, 9); b.resize(to, 9); eq(); b.resize(13, 1); ok &= b.overflow && b.size() == to;
    const KN::KPair<int, float> x{ 1, 2.0f }, y{ 1, 3.0f }, z{ 2, 0.0f }; ok &= x < y && y < z && !(z < x) && x == KN::KPair<int, float>{ 1, 2.0f };
    if (!ok) ++g_spot.listWrong;
}
// caps -> the picture (when asked) and the scratch over m
void Carve5b(Mem& m, const MV::MoveCaps& caps, MV::PartyPictureK* p, MV::SpotScrK& s) {
    const auto all = [&](MFO::Kern::Carver& c, MV::PartyPictureK& a) { if (p) a = MV::CarvePicture(c, caps); return MV::CarveSpotScr(c, caps); };
    MV::PartyPictureK none; MFO::Kern::Carver need{}; (void)all(need, none);
    m.bytes.assign(need.used / sizeof(Env::Vec3) + 4, Env::Vec3{ -7.5f, -7.5f, -7.5f });
    MFO::Kern::Carver c{ m.At(), need.used }; s = all(c, p ? *p : none);
    if (c.overflow || c.used != need.used) ++g_spot.mismatch;
}
void Same5b(const Rec& a, const Rec& b) { ++g_spot.viewed; if (a != b) ++g_spot.mismatch; }
#endif

template <class F> void PutFlood(Rec& r, const F& f) { Put(r, static_cast<std::uint32_t>(f.d.size())); for (const auto& e : f.d) { Put(r, e.first); Put(r, e.second); } Put(r, f.bound); Put(r, f.cut); }
template <class L> void PutPoints(Rec& r, const L& l) { Put(r, static_cast<std::uint32_t>(l.size())); for (const MV::SpotPoint& c : l) { Put(r, static_cast<std::uint32_t>(c.key)); Put(r, static_cast<std::uint32_t>(c.key >> 32)); Put(r, c.p); Put(r, c.tri); } }
void Put64(Rec& r, std::uint64_t v) { Put(r, static_cast<std::uint32_t>(v)); Put(r, static_cast<std::uint32_t>(v >> 32)); }

Env::Vec3 Unit5b() { const float a = U01() * 6.2831f; return { std::cos(a), std::sin(a), 0.0f }; }
Tri Tri5b() { return static_cast<Tri>(Ri(3)); }
float Fact5b(float a_most) { return Ri(3) == 0 ? -1.0f : Ri(200) == 0 ? std::numeric_limits<float>::quiet_NaN() : U01() * a_most; }

// ── trust: a random life, then the readers ──
void TrustCase() {
    TR::Table t; TR::Rules& R = t.rules;
    if (Ri(2)) { R.marks = Ri(8); R.trail = Ri(5); R.refused = Ri(4); } if (Ri(3) == 0) { R.repeat = 1 + Ri(3); R.regionU = 100.0f + U01() * 600.0f; R.eventSec = U01() * 4.0f; R.repeatSec = U01() * 3.0f; }
    const auto P = [&] { return Ri(80) == 0 ? Env::Vec3{ std::numeric_limits<float>::quiet_NaN(), 0, 0 } : Ri(60) == 0 ? Env::Vec3{ -3.0e9f, 1.0e9f, 9.0e8f } : Env::Vec3{ (U01() - 0.5f) * 900.0f, (U01() - 0.5f) * 900.0f, (U01() - 0.5f) * 300.0f }; };
#if defined(DLLEQ_SPOT5B)
    TR::TableK k; Mem mem;
    { MFO::Kern::Carver need{}; (void)TR::CarveTable(need, TR::TrustCapsFor(R)); mem.bytes.assign(need.used / sizeof(Env::Vec3) + 4, Env::Vec3{ -7.5f, -7.5f, -7.5f }); MFO::Kern::Carver c{ mem.At(), need.used }; k = TR::CarveTable(c, TR::TrustCapsFor(R)); k.rules = R; if (c.overflow) ++g_spot.mismatch; }
#endif
    double now = 100.0; Rec h, kr;
    for (int n = 4 + Ri(24); n > 0; --n) {
        const float most = Ri(4) == 0 ? 14.0f : 2.0f; now += Ri(30) == 0 ? 70.0 : static_cast<double>(U01() * most); const std::uint32_t who = static_cast<std::uint32_t>(1 + Ri(3)); const Env::Vec3 a = P(), b = P(); const std::size_t before = t.marks.size();
        switch (Ri(9)) {
        case 0: case 1: { const auto s = static_cast<TR::Sign>(Ri(static_cast<int>(TR::kSigns) + 1)); const float x = U01(), y = U01(); const std::uint32_t leg = static_cast<std::uint32_t>(Ri(4)); Put(h, TR::Note(t, s, who, a, b, now, x, y, leg));
#if defined(DLLEQ_SPOT5B)
            Put(kr, TR::q::Note(k, s, who, a, b, now, x, y, leg));
#endif
            break; }
        case 2: case 3: case 4: { TR::LegEvent e; e.who = who; e.spot = static_cast<std::uint64_t>(Ri(5)) | (Ri(2) ? MV::kStayBit : 0); e.end = static_cast<TR::End>(Ri(5)); e.t = now; e.leg = static_cast<std::uint32_t>(Ri(5)); e.laneClear = Ri(5) != 0;
            e.at = a; e.toward = b; e.planned = Ri(8) == 0 ? 0.0f : 100.0f + U01() * 400.0f; e.walked = e.planned * U01() * 4.0f; std::vector<Env::Vec3> via; for (int i = Ri(3) == 0 ? 30 + Ri(6) : Ri(6); i > 0; --i) via.push_back(P()); e.route = via; e.passed = static_cast<std::uint32_t>(Next()) & static_cast<std::uint32_t>(Next()); Put(h, TR::Leg(t, e));
#if defined(DLLEQ_SPOT5B)
            TR::LegEventT<MFO::Kern::KSpan<const Env::Vec3>> f; f.who = e.who; f.spot = e.spot; f.end = e.end; f.t = e.t; f.leg = e.leg; f.laneClear = e.laneClear; f.at = e.at; f.toward = e.toward; f.planned = e.planned; f.walked = e.walked;
            f.route = MFO::Kern::KSpan<const Env::Vec3>(via.data(), static_cast<int>(via.size())); f.passed = e.passed; Put(kr, TR::q::Leg(k, f));
#endif
            break; }
        case 5: case 6: { Env::Vec3 from = a, to = b; if (!t.marks.empty() && Ri(3) != 0) { const TR::Mark& m = t.marks[static_cast<std::size_t>(Ri(static_cast<int>(t.marks.size())))]; const float off = (U01() - 0.5f) * 120.0f, by = (U01() - 0.5f) * 60.0f;   // along a mark, near its line
                from = { m.at.x - 90.0f * m.dx - off * m.dy, m.at.y - 90.0f * m.dy + off * m.dx, m.at.z }; to = { m.at.x + 140.0f * m.dx - (off + by) * m.dy, m.at.y + 140.0f * m.dy + (off + by) * m.dx, m.at.z + (U01() - 0.5f) * 220.0f }; }
            const bool pl = Ri(2) == 0; TR::Walked(t, pl, from, to, now); if (t.marks.size() < before) ++g_spot.cleared;
#if defined(DLLEQ_SPOT5B)
            TR::q::Walked(k, pl, from, to, now);
#endif
            break; }
        case 7: TR::Decay(t, now);
#if defined(DLLEQ_SPOT5B)
            TR::q::Decay(k, now);
#endif
            break;
        default: if (Ri(6) == 0) { TR::Forget(t);
#if defined(DLLEQ_SPOT5B)
            TR::q::Forget(k);
#endif
            } break; }
        if (t.marks.size() > before) g_spot.marks += static_cast<long>(t.marks.size() - before);
        const Env::Vec3 q = !t.marks.empty() && Ri(2) ? t.marks.back().at : P(); std::vector<Env::Vec3> via; for (int i = Ri(5); i > 0; --i) via.push_back(!t.marks.empty() && Ri(2) ? t.marks[static_cast<std::size_t>(Ri(static_cast<int>(t.marks.size())))].at : P());
        const TR::Region reg = Ri(2) && !t.marks.empty() ? t.marks[0].region : TR::RegionOf(q, R); const std::uint64_t spot = static_cast<std::uint64_t>(Ri(5));
        const auto read = [&](Rec& r, const auto& T, TR::Level place, TR::Level region, TR::Level route, bool refused) {
            Put(r, place); Put(r, region); Put(r, route); Put(r, refused); Put(r, T.gen); Put(r, static_cast<std::uint32_t>(T.marks.size())); Put(r, static_cast<std::uint32_t>(T.refused.size())); Put(r, static_cast<std::uint32_t>(T.trail.size()));
            for (const TR::Mark& m : T.marks) { Put64(r, static_cast<std::uint64_t>(m.region)); Put(r, m.sign); Put(r, m.who); Put(r, static_cast<float>(m.t)); Put(r, m.at); Put(r, m.dx); Put(r, m.dy); Put(r, m.a); Put(r, m.b); Put(r, m.leg); }
            for (const TR::Refusal& m : T.refused) { Put(r, m.who); Put64(r, m.spot); Put(r, static_cast<float>(m.t)); } for (const TR::Trail& m : T.trail) { Put(r, m.p); Put(r, static_cast<float>(m.t)); } };
        const TR::Level lv = TR::Of(t, reg); if (lv == TR::Level::Distrusted) ++g_spot.distrusted;
        Put64(h, static_cast<std::uint64_t>(TR::RegionOf(q, R))); read(h, t, TR::Of(t, q), lv, TR::RouteLevel(t, q, via), TR::Refused(t, who, spot));
#if defined(DLLEQ_SPOT5B)
        Put64(kr, static_cast<std::uint64_t>(TR::q::RegionOf(q, R))); read(kr, k, TR::q::Of(k, q), TR::q::Of(k, reg), TR::q::RouteLevel(k, q, MFO::Kern::KSpan<const Env::Vec3>(via.data(), static_cast<int>(via.size()))), TR::q::Refused(k, who, spot));
        if (k.Overflowed() || k.headRoom.overflow) ++g_spot.refused;
#endif
    }
    HashRec(h); HV(t.log.size()); for (const TR::Line& l : t.log) { const std::string s = TR::Text(l, "cell"); H(s.data(), s.size()); }
    { const auto s = static_cast<TR::Sign>(Ri(static_cast<int>(TR::kSigns))); HV(TR::Seen(s, U01() * 130.0f)); const std::string n = TR::Name(static_cast<TR::Level>(Ri(3))); H(n.data(), n.size()); }
#if defined(DLLEQ_SPOT5B)
    Same5b(h, kr);
#endif
}

// ── light: the field and the detection formula ──
void LightCase(const Tuning& t) {
    LT::Field f; Rec h, kr; double now = 50.0; const bool many = Ri(12) == 0; const float span = many ? 6000.0f : 900.0f;
#if defined(DLLEQ_SPOT5B)
    const MFO::Iaus::Kernel::MoveTuningView tv = DllEquiv::MoveOf(t); std::vector<LT::Sample> rows(LT::kFieldSamples); LT::FieldK k{ MFO::Kern::SpanVec<LT::Sample>(rows.data(), static_cast<int>(rows.size())) };
#endif
    for (int n = many ? 460 : 6 + Ri(20); n > 0; --n) {
        LT::Sample s; s.p = { (U01() - 0.5f) * span, (U01() - 0.5f) * span, U01() * 260.0f - 60.0f }; s.level = Ri(20) == 0 ? -1.0f : Ri(50) == 0 ? std::numeric_limits<float>::infinity() : U01() * 160.0f; s.source = static_cast<LT::Source>(Ri(3));
        now += many ? 0.01 : static_cast<double>(U01()) * 2.0; s.t = Ri(60) == 0 ? std::numeric_limits<double>::quiet_NaN() : now - static_cast<double>(U01() * 4.0f); if (Ri(4) == 0 && !f.samples.empty()) s.p = f.samples[static_cast<std::size_t>(Ri(static_cast<int>(f.samples.size())))].p;
        LT::Add(f, s); const bool old = Ri(6) == 0; if (old) LT::Decay(f, now, t);
        const Env::Vec3 q{ (U01() - 0.5f) * span, (U01() - 0.5f) * span, U01() * 260.0f - 60.0f }; const LT::Read r = LT::At(f, q, now, t); if (r.Known()) ++g_spot.lit; Put(h, r.level); Put(h, r.conf);
#if defined(DLLEQ_SPOT5B)
        LT::Add(k, s); if (old) LT::Decay(k, now, tv); const LT::Read rk = LT::At(k, q, now, tv); Put(kr, rk.level); Put(kr, rk.conf);
#endif
    }
    const auto put = [](Rec& r, const auto& F) { for (const LT::Sample& s : F.samples) { Put(r, s.p); Put(r, s.level); Put(r, static_cast<float>(s.t)); Put(r, s.source); } }; put(h, f);
    for (int n = 0; n < 6; ++n) {
        LT::DetectGmst g; if (Ri(3) == 0) { g.attenExp = 0.5f + U01() * 3.0f; g.actionMult = (U01() - 0.3f) * 5.0f; g.base = (U01() - 0.5f) * 40.0f; g.lightMod = U01() * 40.0f; g.viewCone = U01() * 360.0f; g.alertMod = U01(); g.losMultExt = U01() * 2.0f; }
        LT::DetectIn i; i.dist = Ri(60) == 0 ? std::numeric_limits<float>::quiet_NaN() : U01() * 4000.0f * U01(); i.angleDeg = U01() * 180.0f; i.losGeom = Ri(4) != 0; i.exterior = Ri(2) == 0; i.flying = Ri(8) == 0; i.inCombatO = Ri(3) != 0; i.targetIsOsTarget = Ri(2) == 0; i.oHasTarget = Ri(3) != 0;
        i.skillO = Ri(40) == 0 ? 1.0e12f : U01() * 130.0f; i.skillT = U01() * 130.0f; i.sneakingT = Ri(2) == 0; i.moving = Ri(2) == 0; i.running = Ri(3) == 0; i.invisible = Ri(6) == 0; i.noiseMult = U01() * 1.4f - 0.2f; i.moveMod = U01() * 1.5f; i.weight = U01() * 90.0f; i.action = Ri(3) == 0 ? U01() * 80.0f : 0.0f;
        i.light = Ri(30) == 0 ? 500.0f : Ri(500) == 0 ? 1.0e30f : U01() * 200.0f; if (Ri(80) == 0) { g.lightMax = 1.0e20f; i.light = 1.0e15f; }   // a score no int holds
        const LT::DetectOut o = LT::DetectLevel(g, i); for (const float v : { o.sound, o.light, o.skill, o.score, o.range, LT::DetectLightTerm(i.light, i.exterior, g) }) Put(h, v); Put(h, o.level); Put(h, o.ran); Put(h, o.los); Put(h, o.inViewCone);
    }
    HashRec(h);
#if defined(DLLEQ_SPOT5B)
    put(kr, k); h.resize(kr.size()); Same5b(h, kr); if (k.samples.overflow) ++g_spot.refused;
#endif
}

MV::Member RandMember(const Mesh& m, std::uint32_t id, int foes, const Tuning& t) {
    MV::Member a; a.id = id; a.p = RandPoint(m, false); Env::Vec3 on; a.tri = Env::NearestTri(m.view, a.p, 700.0f, on); if (a.tri >= 0) a.p = on;
    a.who = RandWalker(); a.anchor = RandPoint(m, false); a.leash = Ri(3) == 0 ? 0.0f : 100.0f + U01() * 900.0f; a.kinds = Ri(3) == 0 ? static_cast<std::uint32_t>(Next()) : 0xFFFFFFFFu;
    for (auto& x : a.threats) x = Ri(3) == 0 ? -1 : Ri(foes + 1);
    if (Ri(2)) { a.order.mode = static_cast<MV::MoveMode>(1 + Ri(5)); a.order.p = Ri(2) ? a.p : RandPoint(m, false); a.order.p.x += U01() * 90.0f; a.order.tri = a.tri; a.order.leashR = U01() * 80.0f + t.orderLeashPin; }
    return a;
}
RankedAction RandAct(const std::vector<std::uint32_t>& ids) {
    RankedAction a; const Family some[] = { Family::Attack, Family::PowerAttack, Family::CastOffense, Family::CastHeal, Family::CastBuff, Family::CastControl, Family::Taunt, Family::Retreat, Family::GiveGround, Family::Scroll, Family::Block };
    a.family = Ri(4) == 0 ? static_cast<Family>(Ri(static_cast<int>(kFamilies) + 1)) : some[Ri(11)]; const Family so[] = { Family::CastOffense, Family::CastHeal, Family::CastBuff, Family::CastWard }; a.scrollOf = so[Ri(4)];
    a.target = Ri(8) == 0 ? 0u : ids[static_cast<std::size_t>(Ri(static_cast<int>(ids.size())))]; a.reach = Ri(8) == 0 ? 0.0f : 80.0f + U01() * 1200.0f; a.melee = Ri(2) == 0; a.moveOnly = Ri(6) == 0; return a;
}

void SpotCase(const Tuning& base) {
    static Env::Scratch scratch;
    Tuning t = base; ++g_spot.cases;
    if (Ri(2)) { t.spotExitU = 120.0f + U01() * 600.0f; t.spotPortalU = 80.0f + U01() * 300.0f; t.spotSplitArea = U01() * 40000.0f; t.spotPeelU = 100.0f + U01() * 400.0f; t.spotHighU = U01() * 200.0f; t.spotEyeU = 40.0f + U01() * 120.0f; t.spotPortalStandU = U01() * 200.0f; t.spotArriveU = U01() * 300.0f; }
    if (Ri(2)) { t.spotPinKinds = static_cast<float>(Ri(2)); t.orderHoldMomentum = 0.5f + U01() * 2.0f; t.orderLeashPin = U01() * 90.0f; t.lightNearU = 60.0f + U01() * 500.0f; t.lightStoreyU = U01() * 200.0f; t.lightMaxAgeSec = 2.0f + U01() * 30.0f; t.lightMinConf = U01() * 0.6f; }
    for (std::size_t i = 0; i < kCons; ++i) if (Ri(8) == 0) t.curve[i] = RandomCurve();
    const bool large = Ri(12) == 0, even = Ri(6) == 0;   // a large mesh fills the short walks' triangle budgets, an even one has equal walks
    if (large) t.spotExitU = Ri(3) == 0 ? t.spotExitU : 600.0f + U01() * 600.0f;
    TrustCase(); LightCase(t);
#if defined(DLLEQ_SPOT5B)
    ListProbe5b(); const MFO::Iaus::Kernel::MoveTuningView tv = DllEquiv::MoveOf(t);
#endif
    // the rules of a kind, the order rows, the class and road masks
    { Rec r; for (const auto& k : MV::kSpotKinds) { Put(r, k.kind); H(k.name, std::strlen(k.name)); Put(r, k.gen != nullptr); Put(r, k.check == nullptr ? 0 : k.check == &MV::CheckSight ? 1 : k.check == &MV::CheckCover ? 2 : 3); Put64(r, k.families); Put(r, k.needs); }
      const std::uint32_t kinds = static_cast<std::uint32_t>(Next()) & static_cast<std::uint32_t>(Next()) & 0x3FFFu; const auto& o = MV::OrderRowOf(kinds); Put(r, o.kind); Put(r, o.mode); Put(r, o.pin);
      ClassGate g; RandGate4c2(g); g.resolved = Ri(5) != 0; g.casterLine = Ri(2) == 0; g.weaponMelee = Ri(3) != 0; g.weaponBow = Ri(2) == 0; g.weaponCrossbow = Ri(3) == 0; g.weaponStaff = Ri(3) == 0; g.spellsOnClass = Ri(3) == 0; g.disengage = Ri(2) == 0; g.sneakClass = Ri(3) == 0; g.backOffPressed = Ri(3) == 0;
      Put(r, MV::SpotKindsFor(g)); for (int f = 0; f <= static_cast<int>(kFamilies); ++f) Put(r, MV::IsMove(static_cast<Family>(f)));
      HashRec(r); }
    // the small plain rows' own functions: a list of offers, one order against another, the keys
    { MV::Work w; for (int i = Ri(9); i > 0; --i) w.offers.push_back({ Ri(3), static_cast<std::uint32_t>(Ri(3)), static_cast<std::uint8_t>(Ri(3)), static_cast<std::uint32_t>(1 + Ri(99)) });
      const auto less = [](const auto& a, const auto& b) { return a.spot != b.spot ? a.spot < b.spot : a.member != b.member ? a.member < b.member : a.action < b.action; };
      std::stable_sort(w.offers.begin(), w.offers.end(), less); w.offers.erase(std::unique(w.offers.begin(), w.offers.end(), [&](const auto& a, const auto& b) { return !less(a, b) && !less(b, a); }), w.offers.end());
      Rec r; for (int i = 0; i < 27; ++i) Put(r, w.Offered(i / 9, static_cast<std::uint32_t>(i / 3 % 3), static_cast<std::uint8_t>(i % 3)));
      MV::MoveOrder a, b; a.mode = static_cast<MV::MoveMode>(Ri(2)); b.mode = static_cast<MV::MoveMode>(Ri(2)); a.p.x = static_cast<float>(Ri(2)); a.tri = Ri(2); b.tri = Ri(2); a.leashR = static_cast<float>(Ri(2)); b.arriveR = static_cast<float>(Ri(2)); Put(r, a.Same(b));
      MV::RayAsk x, y; x.spot = static_cast<MV::SpotKey>(Ri(2)); x.viewer = static_cast<std::uint32_t>(Ri(2)); x.t = 1.0; Put(r, x == y); Put64(r, MV::KeyOfPoint(Ri(5000), Ri(4))); Put64(r, MV::KeyOfStay(static_cast<std::uint32_t>(Ri(99)))); HashRec(r); }
    // the score
    for (int n = 0; n < 6; ++n) {
        SpotFacts f; f.pathSec = Fact5b(12); f.pathExposedSec = Fact5b(6); f.climb = Fact5b(400); f.drop = Fact5b(400); f.sees = Tri5b(); f.fireLineClear = Tri5b(); f.inHostileArea = Tri5b(); f.foeReachable = Tri5b(); f.laneCrossed = Tri5b(); f.portalBusy = Tri5b(); f.serves = Tri5b();
        f.exposure = Fact5b(2); f.rangeX = Fact5b(1.3f); f.exits = Fact5b(8); f.allyDist = Fact5b(600); f.leashX = Fact5b(1.5f); f.detected = Fact5b(2); f.light = Fact5b(160); f.pathLitSec = Fact5b(6); f.spotRegionTrust = Fact5b(2); f.pathRegionTrust = Fact5b(2); f.coversAlly = Ri(3) == 0;
        f.hold = Ri(2) == 0; f.holdKept = Ri(2) == 0; f.holdFoesOn = Fact5b(4); f.holdContactSec = Fact5b(6); f.holdFoeSpeed = Fact5b(2); f.holdFoeRanged = Fact5b(1); f.holdCover = Fact5b(1); f.holdNarrowU = Fact5b(200); f.holdPlayer = Fact5b(2); f.holdSight = Tri5b(); f.holdAllyFront = Tri5b();
        const Family fam = static_cast<Family>(Ri(static_cast<int>(kFamilies))); Profile p; for (auto& v : p.spot) if (Ri(2)) v = U01() * 2.0f; for (auto& v : p.hold) if (Ri(2)) v = Ri(4) == 0 ? 0.0f : U01() * 2.0f;
        for (int i = Ri(4); i > 0; --i) p.weights.push_back({ fam, static_cast<Cons>(Ri(static_cast<int>(kCons))), U01() * 3.0f }); for (int i = Ri(3); i > 0; --i) p.curves.push_back({ fam, static_cast<Cons>(Ri(static_cast<int>(kCons))), RandomCurve() });
        for (Cons c = Cons::SpotPath; Ri(3) == 0;) { p.weights.push_back({ fam, static_cast<Cons>(static_cast<int>(c) + Ri(20)), U01() * 3.0f }); break; }
        std::vector<Term> ts; const float s = MV::ScoreSpot(f, fam, p, t, &ts); ++g_spot.scores; if (!(s > 0.0f)) ++g_spot.vetoed; Rec r; Put(r, s); const auto put = [](Rec& o, const Term& e) { static_assert(sizeof(Term) == 24); std::uint32_t w[6]{}; std::memcpy(w, &e, 24); o.push_back(static_cast<std::uint32_t>(e.cons)); for (int i = 1; i < 6; ++i) o.push_back(w[i]); }; for (const Term& e : ts) put(r, e);
        Put(r, MV::ScoreSpot(f, fam, p, t)); HashRec(r);
#if defined(DLLEQ_SPOT5B)
        MFO::Iaus::Kernel::ScoreProfile kp = detail::ProfileView(p); if (std::memcmp(kp.spot, p.spot.data(), sizeof p.spot) != 0 || std::memcmp(kp.hold, p.hold.data(), sizeof p.hold) != 0) ++g_spot.mismatch;
        MV::spots::SpotTerms ks; Rec k; Put(k, MV::spots::ScoreSpot(f, fam, kp, tv, &ks)); for (const Term& e : ks) put(k, e); Put(k, MV::spots::ScoreSpot(f, fam, kp, tv, nullptr)); Same5b(r, k); if (ks.overflow) ++g_spot.refused;
#endif
    }
    // the mesh half
    Mesh m; RandMesh(m, large ? 13 : 2, large ? 3 : 5, even ? 0.0f : 0.4f); const Env::View& v = m.view; if (m.tris.empty() || Env::Invalid(v)) { HV(1); return; }
    const int nt = static_cast<int>(m.tris.size()); const auto facts = MV::FactsOf(v); std::vector<std::uint8_t> wall; MV::WallVerts(v, wall); H(wall.data(), wall.size());
    for (std::size_t i = 0; i < facts->cen.size(); ++i) { Rec r; Put(r, facts->cen[i]); for (std::size_t k = 0; k < 3; ++k) { Put(r, facts->in[i][k]); Put(r, facts->out[i][k]); } HashRec(r); }
    MV::PartyPicture pic; pic.mesh = facts; pic.wallVert = wall; pic.caps.strict = Ri(2) == 0; pic.caps.point = Ri(6) != 0; pic.caps.kite = Ri(2) == 0; pic.caps.disengage = Ri(2) == 0; pic.caps.pin = Ri(2) == 0; pic.caps.facing = Ri(2) == 0; pic.caps.gait = Ri(2) == 0;
    if (Ri(4) == 0) { pic.sight.gapU = U01() * 300.0f; pic.sight.walls = Ri(3) != 0; }
    const int np = 1 + Ri(4), nf = Ri(5); std::vector<std::uint32_t> ids;
    for (int i = 0; i < np; ++i) ids.push_back(static_cast<std::uint32_t>(10 + i)); for (int i = 0; i < nf; ++i) ids.push_back(static_cast<std::uint32_t>(50 + i));
    for (int i = 0; i < nf; ++i) { MV::Foe f; f.id = static_cast<std::uint32_t>(50 + i); f.p = RandPoint(m, false); Env::Vec3 on; f.tri = Env::NearestTri(v, f.p, 700.0f, on); if (f.tri >= 0) f.p = on; f.target = Ri(4) == 0 ? 0u : static_cast<std::uint32_t>(10 + Ri(np)); if (Ri(4) != 0) { const Env::Vec3 u = Unit5b(); f.faceX = u.x; f.faceY = u.y; } pic.foes.push_back(f); }
    for (int i = 0; i < np; ++i) pic.party.push_back(RandMember(m, static_cast<std::uint32_t>(10 + i), nf, t));
    std::vector<int> cuts;
    for (const MV::Foe& f : pic.foes) if (f.tri >= 0 && Ri(4) != 0) { const int cut = Ri(3) == 0 ? 1 + Ri(40) : 2048; cuts.push_back(cut); auto fl = std::make_shared<MV::Work::Flood>(); fl->who = f.id; MV::Flood(v, f.p, f.tri, Env::Walker{}, t.spotRadius, cut, *fl, facts.get()); pic.work.foeFlood.push_back({ f.id, fl }); Rec r; PutFlood(r, *fl); HashRec(r); }
#if defined(DLLEQ_SPOT5B)
    Env::ViewK kv = Env::KernelViewOf(v); MV::KernelFactsOf(kv, *facts, wall);
    const MV::MoveCaps caps = MV::CapsFor(MV::MoveShape{ np, nf, nt, 0, 0, kv.crossCap, 0 }, pic.trust.rules, tv); Mem mem, small; MV::PartyPictureK pk; MV::SpotScrK sk; Carve5b(mem, caps, &pk, sk);
    pk.caps = pic.caps; pk.sight = pic.sight; pk.wallVert = kv.wallVert; pk.mesh = &kv; for (const auto& x : pic.party) pk.party.push_back(x); for (const auto& x : pic.foes) pk.foes.push_back(x);
    if (caps.hits != np * 3 * 11 * MV::kMoveBudget.perGen || pk.work.foeFlood.cap != MV::kMoveBudget.foeFloods) ++g_spot.mismatch;
    { std::size_t n = 0; for (const MV::Foe& f : pic.foes) if (n < pic.work.foeFlood.size() && pic.work.foeFlood[n].who == f.id) { MV::WalkedK& w = pk.work.foeFlood.items[n]; w.who = w.f.who = f.id;   // the rows are there: only the count moves
          if (!MV::spots::TryFlood(kv, f.p, f.tri, Env::Walker{}, tv.spotRadius, cuts[n], w.f, &kv, sk)) ++g_spot.refused; pk.work.foeFlood.count = static_cast<int>(++n); Rec a, b; PutFlood(a, *pic.work.foeFlood[n - 1].f); PutFlood(b, w.f); Same5b(a, b); } }
    MV::MoveCaps less = caps; { int* const l[] = { &less.heap, &less.tris, &less.octRows, &less.exitRows, &less.foes, &less.env.cross }; int* const x = l[Rk5b(6)]; *x = *x / (2 + Rk5b(8)); }
    MV::SpotScrK s2; Carve5b(small, less, nullptr, s2);
    const auto tight = [&](bool ok, const Rec& a, const Rec& want) { ++g_spot.tight; if (!ok) ++g_spot.tightRefused; else if (a != want) ++g_spot.tightWrong; };
#endif
    std::vector<MV::SpotPoint> cand;
    for (int i = 0; i < nt; ++i) { MV::Points(v, i, t, cand, Ri(2) ? facts.get() : nullptr); }
    { Rec r; PutPoints(r, cand); HashRec(r);
#if defined(DLLEQ_SPOT5B)
      std::vector<MV::SpotPoint> room(static_cast<std::size_t>(4 * nt)); MFO::Kern::SpanVec<MV::SpotPoint> l(room.data(), 4 * nt); bool ok = true; for (int i = 0; i < nt; ++i) ok &= MV::spots::TryPoints(kv, i, tv, l, &kv); Rec k; PutPoints(k, l); Same5b(r, k); if (!ok) ++g_spot.refused;
      MFO::Kern::SpanVec<MV::SpotPoint> one(room.data(), Rk5b(4)); const int at = Rk5b(nt); const bool fits = MV::spots::TryPoints(kv, at, tv, one, &kv); ++g_spot.tight; if (!fits) ++g_spot.tightRefused; std::vector<MV::SpotPoint> real; MV::Points(v, at, t, real, facts.get()); if (fits != (static_cast<int>(real.size()) <= one.cap)) ++g_spot.tightWrong;
#endif
    }
    { Rec r, k; for (int i = 0; i < nt; ++i) for (int e = 0; e < 3; ++e) { Put64(r, MV::DoorwayOf(v, wall, i, e, t));
#if defined(DLLEQ_SPOT5B)
        Put64(k, MV::spots::DoorwayOf(kv, kv.wallVert, i, e, tv));
#endif
      }
      for (int n = 0; n < 12; ++n) { const MV::SpotPoint& c = cand.empty() ? MV::SpotPoint{} : cand[static_cast<std::size_t>(Ri(static_cast<int>(cand.size())))]; const auto p = MV::PortalsAt(v, wall, c.tri, c.p, t); Put64(r, p[0]); Put64(r, p[1]);
#if defined(DLLEQ_SPOT5B)
        const auto q = MV::spots::PortalsAt(kv, kv.wallVert, c.tri, c.p, tv); Put64(k, q[0]); Put64(k, q[1]);
#endif
      }
      HashRec(r);
#if defined(DLLEQ_SPOT5B)
      Same5b(r, k);
#endif
    }
    for (int n = 0; n < (large ? 24 : 5); ++n) {   // floods, octants, sight
        const int at = Ri(20) == 0 ? -1 : Ri(nt); const Env::Vec3 any = RandPoint(m, false), p = even && at >= 0 ? facts->cen[static_cast<std::size_t>(at)] : any, b = RandPoint(m, false); const Env::Walker who = RandWalker(); const float radius = U01() * 2500.0f; const int most = Ri(3) == 0 ? 1 + Ri(60) : 2048; const auto* mf = Ri(2) ? facts.get() : nullptr;
        MV::Work::Flood f; MV::Flood(v, p, at, who, radius, most, f, mf); Rec r; PutFlood(r, f); HashRec(r); HF(f.At(Ri(nt)));
        const std::uint8_t open = MV::OpenOctants(v, at, p, who, t, mf), out = MV::ExitsOf(open, p, pic.foes, t); const bool sees = MV::GeomSees(v, p, b, t, scratch, pic.sight); Rec r2; Put(r2, open); Put(r2, out); Put(r2, sees); HashRec(r2); HV(MV::ExitsAt(v, at, p, pic.foes, who, t));
#if defined(DLLEQ_SPOT5B)
        const Env::ViewK* const none = nullptr; const Env::ViewK* const mk = mf ? &kv : none; std::uint8_t ok8 = 0; bool sk8 = false;
        { std::vector<MV::FloodRow> room(static_cast<std::size_t>(nt)); MV::FloodK fk; fk.d = MFO::Kern::SpanVec<MV::FloodRow>(room.data(), nt); if (!MV::spots::TryFlood(kv, p, at, who, radius, most, fk, mk, sk)) ++g_spot.refused; Rec k; PutFlood(k, fk); if (at < 0) { k = r; }   /* no triangle: bound and cut stay the caller's */ Same5b(r, k);
          Rec k2; bool ok = MV::spots::TryOpenOctants(kv, at, p, who, tv, mk, sk, ok8); if (static_cast<int>(sk.oct.d.size()) >= MV::kOctTris) ++g_spot.octFull; Put(k2, ok8); Put(k2, MV::spots::ExitsOf(ok8, p, pk.foes, tv)); ok &= MV::spots::TryGeomSees(kv, p, b, tv, sk, pic.sight, sk8); Put(k2, sk8); Same5b(r2, k2); if (!ok) ++g_spot.refused;
          fk.d.Reset(); fk.d.cap = Rk5b(2) ? nt : Rk5b(nt + 1); bool a = MV::spots::TryFlood(kv, p, at, who, radius, most, fk, mk, s2); Rec k3; PutFlood(k3, fk); if (at < 0) k3 = r; tight(a, k3, r);
          a = MV::spots::TryOpenOctants(kv, at, p, who, tv, mk, s2, ok8); Rec k4; Put(k4, ok8); tight(a, k4, Rec{ r2[0] }); a = MV::spots::TryGeomSees(kv, p, b, tv, s2, pic.sight, sk8); Rec k5; Put(k5, sk8); tight(a, k5, Rec{ r2[2] }); }
#endif
    }
    // the generators: each member with two actions, every kind over the points
    for (const MV::Member& me : pic.party) for (int n = 0; n < 2; ++n) {
        const RankedAction act = RandAct(ids); MV::Work::Flood own; if (me.tri >= 0) MV::Flood(v, me.p, me.tri, me.who, t.spotRadius, 2048, own, facts.get());
        Env::Vec3 target{}; bool has = false, ally = false; int foe = -1; for (std::size_t i = 0; i < pic.foes.size(); ++i) if (pic.foes[i].id == act.target) { foe = static_cast<int>(i); target = pic.foes[i].p; has = true; }
        for (const MV::Member& o : pic.party) if (o.id == act.target) { target = o.p; has = ally = true; } const bool unreach = Ri(2) == 0;
        const MV::GenIn g{ pic, v, t, me, act, own, target, has, foe >= 0 ? &pic.foes[static_cast<std::size_t>(foe)] : nullptr, ally, unreach };
        Rec rules; Env::Vec3 hp; std::int32_t ht = -1; Put(rules, MV::HoldPoint(me, hp, ht)); Put(rules, hp); Put(rules, ht); Put(rules, MV::HoldOffered(pic, me, act, t)); Put(rules, MV::AllowedKinds(pic.caps, t));
        for (std::size_t k = 0; k < kSpotKindCount; ++k) Put(rules, MV::Pairs(static_cast<SpotKind>(k), act)); HashRec(rules);
#if defined(DLLEQ_SPOT5B)
        const MV::Member& mk = pk.party[static_cast<std::size_t>(&me - pic.party.data())]; MV::FloodK ownK; std::vector<MV::FloodRow> rows(own.d.begin(), own.d.end()); ownK.d = MFO::Kern::SpanVec<MV::FloodRow>(rows.data(), static_cast<int>(rows.size())); ownK.d.count = ownK.d.cap; ownK.bound = own.bound; ownK.cut = own.cut;
        const MV::spots::GenInK gk{ pk, kv, tv, mk, act, ownK, target, has, foe >= 0 ? &pk.foes[static_cast<std::size_t>(foe)] : nullptr, ally, unreach };
        { Rec k; Env::Vec3 p; std::int32_t q = -1; Put(k, MV::spots::HoldPoint(mk, p, q)); Put(k, p); Put(k, q); Put(k, MV::spots::HoldOffered(pk, mk, act, tv)); Put(k, MV::spots::AllowedKinds(pk.caps, tv)); for (std::size_t j = 0; j < kSpotKindCount; ++j) Put(k, MV::Pairs(static_cast<SpotKind>(j), act)); Same5b(rules, k); }
#endif
        const int step = 1 + static_cast<int>(cand.size()) / 40; int dear = 0;
        for (std::size_t c0 = static_cast<std::size_t>(Ri(step)); c0 < cand.size(); c0 += static_cast<std::size_t>(step)) {
            MV::SpotPoint c = cand[c0]; const float w = own.At(c.tri); c.walk = w < 0.0f ? U01() * 1500.0f : w; Rec r, kr;
            for (const auto& row : MV::kSpotKinds) {
                float rank = -1.0f; const bool in = row.gen && row.gen(g, c, rank); ++g_spot.gens; if (in) ++g_spot.offered; Put(r, in); Put(r, rank); Put(r, MV::KeptHolds(row.kind, g, c));
                const bool ask = row.check && (in || row.kind == SpotKind::RetreatExit) && dear < 24; bool good = false; if (ask) { ++dear; good = row.check(g, c, scratch); ++g_spot.checks; if (good) ++g_spot.passed; Put(r, good); }
#if defined(DLLEQ_SPOT5B)
                const MV::SpotRule& rule = MV::kSpotRules[static_cast<std::size_t>(row.kind)]; float rk = -1.0f; const bool ik = MV::spots::GenOf(row.kind, gk, c, rk); Put(kr, ik); Put(kr, rk); Put(kr, MV::spots::KeptHolds(row.kind, gk, c));
                if (ask) { bool ok = false; if (!MV::spots::TryCheck(rule.check, gk, c, sk, ok)) ++g_spot.refused; Put(kr, ok); if (rule.check == MV::CheckId::Exit && sk.exit.cut) ++g_spot.exitFull;
                           ok = false; const bool a = MV::spots::TryCheck(rule.check, gk, c, s2, ok); ++g_spot.tight; if (!a) ++g_spot.tightRefused; else if (ok != good) ++g_spot.tightWrong; }
#endif
            }
            HashRec(r);
#if defined(DLLEQ_SPOT5B)
            Same5b(r, kr);
#endif
        }
        if (n == 0 && !cand.empty()) {   // the exit walk's cache: the same spot for another reach, from another point, and through a copy of the picture that must not write into this one
            MV::SpotPoint c = cand[static_cast<std::size_t>(Ri(static_cast<int>(cand.size())))]; c.walk = U01() * 300.0f; MV::SpotPoint c2 = c; c2.p.x += 40.0f; Tuning u = t; u.spotExitU = t.spotExitU * (0.3f + U01() * 0.5f);
            const MV::PartyPicture copy = pic; const MV::GenIn gu{ pic, v, u, me, act, own, target, has, g.foe, ally, unreach }, gc{ copy, v, u, me, act, own, target, has, g.foe, ally, unreach }; Rec r;
            const auto seen = [&](const MV::PartyPicture& p) { Put(r, p.exitFlood ? static_cast<std::uint32_t>(p.exitFlood->size()) : 0u); if (p.exitFlood) for (const auto& [k, e] : *p.exitFlood) if (k.first == c.key) { Put(r, e.radius); Put(r, e.p); Put(r, static_cast<std::uint32_t>(e.f->d.size())); } };
            Put(r, MV::CheckExit(g, c, scratch)); seen(pic); Put(r, MV::CheckExit(gc, c, scratch)); seen(copy); seen(pic); Put(r, MV::CheckExit(gu, c, scratch)); seen(pic); Put(r, MV::CheckExit(g, c2, scratch)); seen(pic); HashRec(r);
        }
    }
#if defined(DLLEQ_SPOT5B)
    if (pk.Overflowed()) ++g_spot.refused;
#endif
}
