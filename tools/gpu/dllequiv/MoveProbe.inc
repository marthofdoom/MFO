// tools/gpu/dllequiv/MoveProbe.inc -- GPU slice G5c's part of fuzz.cpp (included once, inside its anonymous namespace, after SpotProbe.inc).
// Whole windows of the movement pass (iaus/MovePass.h) over random small meshes and parties, two to five in a row on ONE picture: bodies that move a little, a lot or
// not at all, foes that come and go, marks, trust events and light before and inside a window, answers late, partial, unknown and dated, a view that changes
// between windows or under one, phase 1 by the unit or whole, windows that end before phase 1 is done. After every call the whole picture is written out word by
// word (MoveTwin.h Write: every list, the working rows, the asks, the assignments) and hashed: base vs new. A copy of the picture runs the same phase 1: the caches
// they share must not be written under the original.
// In a G5c tree the same calls run on ONE kernel job (JobK, carved once at Move::CapsFor and kept over all windows, so a list that lost or shared its storage
// shows: MFO-B1025; the lists a call works in are overwritten after it, and now and then a Generate unit is cut after a few checks): stderr view5c ... mismatches 0 refused 0. Now and then the picture is copied into another job (CopyPicture), the old one is scribbled over
// and the new one goes on. Again on a job with one capacity too small, where a call may only refuse or give the same answer: overflow5c ... wrong 0. The list helpers against the standard ones: list5c ... wrong 0.
struct MoveCounts5c { long cases = 0, windows = 0, units = 0, spots = 0, paths = 0, asks = 0, answers = 0, late = 0, commits = 0, orders = 0, cut = 0, viewChanged = 0, unfinished = 0, avoided = 0, holds = 0,
                      viewed = 0, mismatch = 0, refused = 0, copies = 0, tight = 0, tightRefused = 0, tightWrong = 0, carves = 0, carveWrong = 0, skipped = 0, dropped = 0, mostPaths = 0, mostSpots = 0, lateDropped = 0, lists = 0, listWrong = 0; std::string first; } g_move;
std::uint64_t g_s5d = 0, g_s5dk = 0x3C6EF372FE94F82Bull;   // g_s5dk: the draws only a G5c tree makes
// A case of its own stream where triangles offer the points beside their centre too (spotSplitArea under the small meshes' triangles; at the default none is
// large enough, and a rule that reads a spot's distance from its triangle's centre was reached by chance or not at all: plant g5c-walkto).
std::uint64_t g_s5e = 0, g_s5ek = 0x510E527FADE682D1ull; bool g_split5c = false;
namespace MP5 = MFO::Iaus::MovePass;
Profile g_prof5c[4];
const Profile& Prof5c(std::uint8_t a_id) { return g_prof5c[a_id % 4]; }

// The holder's writes to the trust table, on either type.
struct Leg5c { TR::LegEvent e; std::vector<Env::Vec3> via; TR::Sign sign{}; int op = 0; double now = 0.0; };
void Trust5c(TR::Table& t, const Leg5c& l) {
    if (l.op == 0) { TR::LegEvent e = l.e; e.route = l.via; (void)TR::Leg(t, e); } else if (l.op == 1) (void)TR::Note(t, l.sign, l.e.who, l.e.at, l.e.toward, l.now, 1.0f, 2.0f, l.e.leg); else TR::Walked(t, l.op == 2, l.e.at, l.e.toward, l.now);
}
void Light5c(LT::Field& f, const LT::Sample& s) { LT::Add(f, s); }
#if defined(MOVETWIN_PASS)
#define DLLEQ_MOVE5C 1
int Rk5c(int n) { std::swap(g_s, g_s5dk); const int r = Ri(n); std::swap(g_s, g_s5dk); return r; }
void Trust5c(TR::TableK& t, const Leg5c& l) {
    if (l.op == 0) { TR::LegEventT<MFO::Kern::KSpan<const Env::Vec3>> f; f.who = l.e.who; f.spot = l.e.spot; f.end = l.e.end; f.t = l.e.t; f.leg = l.e.leg; f.laneClear = l.e.laneClear; f.at = l.e.at; f.toward = l.e.toward; f.planned = l.e.planned; f.walked = l.e.walked;
        f.route = MFO::Kern::KSpan<const Env::Vec3>(l.via.data(), static_cast<int>(l.via.size())); f.passed = l.e.passed; (void)TR::q::Leg(t, f); }
    else if (l.op == 1) (void)TR::q::Note(t, l.sign, l.e.who, l.e.at, l.e.toward, l.now, 1.0f, 2.0f, l.e.leg); else TR::q::Walked(t, l.op == 2, l.e.at, l.e.toward, l.now);
}
void Light5c(LT::FieldK& f, const LT::Sample& s) { LT::Add(f, s); }
#endif

RankedAction Act5c(const std::vector<std::uint32_t>& ids, int party) {   // half of them what a fight ranks: a foe to hit from range or up close, a friend to heal, a way out
    RankedAction a = RandAct(ids); a.form = static_cast<std::uint32_t>(0x100 + Ri(3)); a.sight = static_cast<Sight>(Ri(4)); a.score = Ri(150) == 0 ? std::numeric_limits<float>::quiet_NaN() : Ri(30) == 0 ? -U01() : Ri(12) == 0 ? 0.5f : U01() * 1.4f;   // 0.5: ties are real
    if (a.reach > 0.0f && !a.melee) a.reach = 300.0f + U01() * 1500.0f; const int foes = static_cast<int>(ids.size()) - party;
    if (Ri(2)) { const int k = Ri(6); const Family f[] = { Family::CastOffense, Family::Attack, Family::CastOffense, Family::CastHeal, Family::Retreat, Family::GiveGround }; a.family = f[k]; a.moveOnly = Ri(4) == 0; a.melee = k == 1 && Ri(2); a.reach = k > 3 ? 0.0f : a.melee ? 120.0f + U01() * 80.0f : 400.0f + U01() * 1600.0f;
        a.sight = k > 3 ? Sight::None : Ri(3) ? Sight::Occluded : Sight::Visible; a.target = k > 3 ? 0u : ids[static_cast<std::size_t>(k == 3 ? Ri(party) : party + Ri(foes))]; }
    return a;
}

#if defined(DLLEQ_MOVE5C)
// The list helpers of the pass against the standard ones, on short lists of small numbers (so rows repeat).
void ListCase5c() {
    namespace KN = MFO::Kern; ++g_move.lists; int room[24], tmp[24]; const auto less = [](int a, int b) { return a < b; }; bool ok = true;
    const auto draw = [&](std::vector<int>& v, KN::SpanVec<int>& k) { v.clear(); k = KN::SpanVec<int>(room, 24); for (int n = Rk5c(25); n > 0; --n) { v.push_back(Rk5c(9)); k.push_back(v.back()); } };
    const auto same = [&](const std::vector<int>& v, const KN::SpanVec<int>& k) { return v.size() == static_cast<std::size_t>(k.count) && std::equal(v.begin(), v.end(), k.items) && !k.overflow; };
    std::vector<int> v; KN::SpanVec<int> k;
    draw(v, k); { const std::size_t n = static_cast<std::size_t>(Rk5c(static_cast<int>(v.size()) + 1)); v.erase(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(n)); KN::DropFront(k, n); ok = ok && same(v, k); }
    draw(v, k); v.erase(std::unique(v.begin(), v.end()), v.end()); KN::DropRepeats(k, [](int a, int b) { return a == b; }); ok = ok && same(v, k);
    draw(v, k); { const std::size_t n = static_cast<std::size_t>(Rk5c(static_cast<int>(v.size()) + 1)); std::vector<int> w = v; std::partial_sort(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(n), v.end()); KN::PartialSort(k.data(), n, v.size(), less);
        ok = ok && std::equal(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(n), k.items) && std::is_permutation(w.begin(), w.end(), k.items); }   // the rest stand in no stated order
    draw(v, k); { const int x = Rk5c(9); const auto at = static_cast<std::size_t>(std::find(v.begin(), v.end(), x) - v.begin()); ok = ok && KN::FindIf(k.data(), v.size(), [&](int a) { return a == x; }) == at && KN::Has(k.data(), v.size(), x) == (at != v.size()); }
    draw(v, k); { const auto keep = [](int a) { return a % 3 == 0; }; const auto n = static_cast<std::size_t>(std::stable_partition(v.begin(), v.end(), keep) - v.begin()); ok = ok && KN::StablePartition(k.data(), v.size(), tmp, keep) == n && same(v, k); }
    draw(v, k); { int other[24]; KN::SpanVec<int> to(other, Rk5c(25)); const bool fits = k.count <= to.cap; ok = ok && KN::Copy(to, k) == fits && to.overflow == !fits && (!fits || (same(v, to) && to.items == other)); }
    if (!ok) { ++g_move.listWrong; if (g_move.first.empty()) g_move.first = "a list helper"; }
}
#endif

void MoveCase(const Tuning& base) {
#if defined(DLLEQ_MOVE5C)
    ListCase5c();
#endif
    static Env::Scratch scratch;
    Tuning t = base; ++g_move.cases;
    if (Ri(3) == 0) { t.spotExitU = 120.0f + U01() * 500.0f; t.spotPortalU = 80.0f + U01() * 300.0f; t.spotRadius = 300.0f + U01() * 1500.0f; t.spotPeelU = 100.0f + U01() * 400.0f; t.spotArriveU = U01() * 200.0f; t.spotFactMoveU = U01() * 250.0f; t.spotFactMaxAgeSec = 1.0f + U01() * 6.0f; }
    if (Ri(3) == 0) { t.spotMomentum = 0.8f + U01(); t.spotPreempt = U01() * 0.4f; t.spotUnknownExposure = U01(); t.spotKeptAgeSec = U01() * 3.0f; t.orderLeash = 40.0f + U01() * 120.0f; t.orderLeashPin = U01() * 90.0f; t.orderArrive = U01() * 120.0f; t.orderLeadSec = U01() * 3.0f; t.lightLitLevel = Ri(5) == 0 ? 0.0f : 20.0f + U01() * 80.0f; t.lightGenU = U01() * 600.0f; t.lightNearU = 60.0f + U01() * 500.0f; t.lightMinConf = U01() * 0.4f; t.lightMaxAgeSec = 0.5f + U01() * 4.0f; }
    if (g_split5c) t.spotSplitArea = U01() * 40000.0f;
    for (Profile& p : g_prof5c) { p = Profile{}; if (Ri(3) == 0) continue; for (auto& v : p.spot) if (Ri(2)) v = Ri(9) == 0 ? 0.0f : U01() * 2.0f; for (auto& v : p.hold) if (Ri(3) == 0) v = U01() * 2.0f; for (int i = Ri(4); i > 0; --i) p.weights.push_back({ static_cast<Family>(Ri(static_cast<int>(kFamilies))), static_cast<Cons>(static_cast<int>(Cons::SpotPath) + Ri(20)), U01() * 3.0f }); }
    // a crowd on a wide mesh, now and then deaf: more triangles than a flood gathers, more walks than a window searches, more open questions than `late` holds
    const bool crowd = Ri(150) == 0, deaf = crowd && Ri(3) != 0; if (crowd) { t.spotRadius = 50000.0f; t.spotFactMaxAgeSec = 60.0f; }
    Mesh ms[2]; const bool large = Ri(16) == 0; for (Mesh& m : ms) RandMesh(m, crowd ? 38 : large ? 10 : 3, crowd ? 3 : large ? 4 : 6, 0.4f); for (const Mesh& m : ms) if (Env::Invalid(m.view)) { HV(2); return; }
    if (ms[0].tris.empty()) { HV(3); return; }
    // the party, before its first window
    const int np = crowd ? 16 : 1 + Ri(4), nf = crowd ? 6 + Ri(6) : Ri(6), most = nf + 2; std::vector<std::uint32_t> ids; for (int i = 0; i < np; ++i) ids.push_back(static_cast<std::uint32_t>(10 + i)); for (int i = 0; i < most; ++i) ids.push_back(static_cast<std::uint32_t>(50 + i));
    const Mesh* m = &ms[0];
    const auto Place = [&](Env::Vec3& p) { p = RandPoint(*m, false); Env::Vec3 on; if (Ri(12) != 0 && Env::NearestTri(m->view, p, 900.0f, on) >= 0) p = on; };
    const auto MakeFoe = [&](int i) { MV::Foe f; f.id = static_cast<std::uint32_t>(50 + i); Place(f.p); if (Ri(90) == 0) f.p.x = std::numeric_limits<float>::quiet_NaN(); f.target = Ri(5) == 0 ? 0u : static_cast<std::uint32_t>(10 + Ri(np)); if (Ri(4) != 0) { const Env::Vec3 u = Unit5b(); f.faceX = u.x; f.faceY = u.y; }
        f.skill = Ri(4) == 0 ? -1.0f : U01() * 120.0f; f.reach = Ri(4) == 0 ? -1.0f : 60.0f + U01() * 200.0f; f.speed = Ri(4) == 0 ? -1.0f : Ri(20) == 0 ? 0.0f : U01() * 600.0f; f.ranged = Tri5b(); f.ageSec = U01(); return f; };
    MV::PartyPicture pic; std::vector<MV::Member> party; std::vector<MV::Foe> foes; std::vector<MV::Area> areas;
    for (int i = 0; i < np; ++i) { MV::Member a = RandMember(*m, static_cast<std::uint32_t>(10 + i), 0, t); a.threats = { -1, -1 }; Place(a.p); a.classId = static_cast<std::uint8_t>(Ri(256)); a.decides = Ri(8) != 0; a.speed = Ri(20) == 0 ? 0.0f : 200.0f + U01() * 400.0f; a.wantsDark = Ri(3) == 0; a.sneakSkill = Ri(3) == 0 ? -1.0f : U01() * 120.0f; a.invisible = Ri(6) == 0;
        a.anchorMoves = Ri(2) == 0; a.anchorVel = { U01() * 300.0f, U01() * 300.0f, 0.0f }; a.nTop = static_cast<std::uint8_t>(Ri(12) == 0 ? 0 : Ri(40) == 0 ? 5 : 1 + Ri(3)); for (auto& x : a.top) x = Act5c(ids, np); if (Ri(3) != 0) { a.who = Env::Walker{}; a.kinds = 0xFFFFFFFFu; if (a.leash > 0.0f) a.leash += 600.0f; } if (crowd) { a.decides = true; a.nTop = 3; a.who = Env::Walker{}; a.kinds = 0xFFFFFFFFu; a.leash = 0.0f; } party.push_back(a); }
    if (np > 1 && Ri(10) == 0) party.push_back(party[0]);   // the same body twice: the first stays
    for (int i = nf; i-- > 0;) foes.push_back(MakeFoe(i));
    for (int i = Ri(3); i > 0; --i) { MV::Area a; Place(a.p); a.r = U01() * 500.0f; areas.push_back(a); }
    MV::RoadCaps rc; rc.point = Ri(12) != 0; rc.hold = Ri(8) != 0; rc.pin = Ri(2) == 0; rc.facing = Ri(2) == 0; rc.gait = Ri(2) == 0; rc.strict = Ri(3) != 0; rc.kite = Ri(2) == 0; rc.disengage = Ri(2) == 0; if (crowd) { rc.point = rc.pin = rc.kite = rc.disengage = true; }
    TR::Rules rules; if (Ri(3) == 0) { rules.marks = 1 + Ri(12); rules.trail = 1 + Ri(8); rules.refused = 1 + Ri(4); rules.repeat = 1 + Ri(2); rules.regionU = 100.0f + U01() * 500.0f; }
    Env::SightTuning st; if (Ri(6) == 0) { st.gapU = U01() * 300.0f; st.walls = Ri(3) != 0; } const bool exterior = Ri(2) == 0;
    const auto begin = [&](auto& p) { for (const auto& x : party) p.party.push_back(x); for (const auto& x : foes) p.foes.push_back(x); for (const auto& x : areas) p.areas.push_back(x); p.caps = rc; p.trust.rules = rules; p.sight = st; p.exterior = exterior; };
    begin(pic);
    std::vector<MV::RayAsk> asks, copyAsks; std::vector<MV::Assignment> as; MoveTwin::Words host, copied;
#if defined(DLLEQ_MOVE5C)
    namespace pass = MP5::pass; namespace KN = MFO::Kern;
    MFO::Iaus::Kernel::MoveTuningView tv = DllEquiv::MoveOf(t); std::vector<MFO::Iaus::Kernel::ScoreProfile> rows(256); for (int i = 0; i < 256; ++i) rows[static_cast<std::size_t>(i)] = detail::ProfileView(Prof5c(static_cast<std::uint8_t>(i)));
    const pass::ProfilesK profs{ KN::KSpan<const MFO::Iaus::Kernel::ScoreProfile>(rows.data(), 256) };
    Env::ViewK kvs[2]; std::shared_ptr<const MV::MeshFacts> facts[2]; std::vector<std::uint8_t> wall[2]; for (int i = 0; i < 2; ++i) { facts[i] = MV::FactsOf(ms[i].view); MV::WallVerts(ms[i].view, wall[i]); kvs[i] = Env::KernelViewOf(ms[i].view); MV::KernelFactsOf(kvs[i], *facts[i], wall[i]); }
    const MV::MoveCaps caps = MV::CapsFor(MV::MoveShape{ np + 1, most, static_cast<int>(std::max(ms[0].tris.size(), ms[1].tris.size())), 2, 8, std::max(kvs[0].crossCap, kvs[1].crossCap), 0 }, rules, tv);
    static MoveTwin::Room room[2], small; int at = 0; bool tight = Rk5c(2) == 0; MV::MoveCaps less = caps; std::string why;
    if (!room[0].Fit(caps) || !room[1].Fit(caps)) ++g_move.refused;
    { static_assert(sizeof(MV::MoveCaps) % sizeof(int) == 0 && std::is_trivially_copyable_v<MV::MoveCaps>); int c[sizeof(MV::MoveCaps) / sizeof(int)]; std::memcpy(c, &less, sizeof less); int& x = c[Rk5c(static_cast<int>(std::size(c)))]; x = Rk5c(2) ? x / (2 + Rk5c(30)) : Rk5c(4); std::memcpy(&less, c, sizeof less); }   // every member is a capacity
    if (tight && !small.Fit(less)) ++g_move.refused;
    begin(room[0].j.pic); if (tight) { begin(small.j.pic); if (small.j.pic.Overflowed()) { tight = false; ++g_move.tight; ++g_move.tightRefused; } }
    { ++g_move.carves; std::vector<unsigned char> b(room[0].used + 16); KN::Carver c{ b.data() + (16 - reinterpret_cast<std::uintptr_t>(b.data()) % 16) % 16, room[0].used - 1 - static_cast<std::size_t>(Rk5c(Rk5c(2) ? 64 : static_cast<int>(room[0].used - 1))) }; pass::JobK j; if (pass::TryCarveJob(c, caps, j)) ++g_move.carveWrong;
        KN::Carver need{}; (void)TR::CarveTable(need, caps.trust); KN::Carver cut{ b.data() + (16 - reinterpret_cast<std::uintptr_t>(b.data()) % 16) % 16, need.used - 1 - static_cast<std::size_t>(Rk5c(caps.trust.marks * static_cast<int>(sizeof(void*)))) };   // the block ends inside headRoom
        if (!TR::CarveTable(cut, caps.trust).Overflowed()) ++g_move.carveWrong; }   // a block that is too small says so (MFO-B1027)
    // one call on the kernel's jobs: f(job) is the entry's own answer
    MoveTwin::Words kern;
    const auto same = [&](pass::JobK& j, bool withAsks, bool withAs) { kern.Clear(); MoveTwin::Write(kern, j.pic); if (withAsks) MoveTwin::List(kern, 27, j.asks); if (withAs) MoveTwin::List(kern, 28, j.as); return kern.w == host.w; };
    const auto twin = [&](const char* call, auto f, bool withAsks = false, bool withAs = false) {
        ++g_move.viewed; pass::JobK& j = room[at].j;
        if (!f(j)) { ++g_move.refused; if (g_move.first.empty()) g_move.first = std::string(call) + " refused"; }
        else if (!same(j, withAsks, withAs)) { ++g_move.mismatch; if (g_move.first.empty()) g_move.first = std::string(call) + ": " + host.Off(kern); }
        MoveTwin::Scrub(j);
        if (tight) { ++g_move.tight; if (!f(small.j)) { ++g_move.tightRefused; tight = false; } else if (!same(small.j, withAsks, withAs)) { ++g_move.tightWrong; tight = false; if (g_move.first.empty()) g_move.first = std::string("tight ") + call + ": " + host.Off(kern); } }
    };
    const auto both = [&](auto f) { f(pic); f(room[at].j.pic); if (tight) { f(small.j.pic); if (small.j.pic.Overflowed()) { tight = false; ++g_move.tight; ++g_move.tightRefused; } } };
#else
    const auto both = [&](auto f) { f(pic); };
#endif
    const auto told = [&](bool withAsks, bool withAs) { host.Clear(); MoveTwin::Write(host, pic); if (withAsks) MoveTwin::List(host, 27, asks); if (withAs) MoveTwin::List(host, 28, as); HashRec(host.w); };
    const auto memos = [&](const MV::PartyPicture& p) { std::uint32_t n = 0; if (p.exitMemo) for (const auto o : p.exitMemo->open) n += o != 0xFFFF; HV(n); HV(p.still.size()); for (const auto& s : p.still) { HV(s.who); HV(s.bits); HF(s.radius); HF(s.exitU); HV(s.open); HV(s.flood ? s.flood->d.size() : 0u); } HV(p.exitFlood ? p.exitFlood->size() : 0u); };
    const auto events = [&](double now) { for (int n = Ri(3) == 0 ? 1 + Ri(3) : 0; n > 0; --n) { Leg5c l; l.now = now; l.op = Ri(4); l.sign = static_cast<TR::Sign>(Ri(static_cast<int>(TR::kSigns))); l.e.who = static_cast<std::uint32_t>(10 + Ri(np)); l.e.t = now; l.e.leg = static_cast<std::uint32_t>(Ri(4)); l.e.end = static_cast<TR::End>(Ri(5)); l.e.laneClear = Ri(5) != 0;
            l.e.spot = !pic.pool.empty() && Ri(3) != 0 ? pic.pool[static_cast<std::size_t>(Ri(static_cast<int>(pic.pool.size())))].key : MV::KeyOfPoint(Ri(static_cast<int>(m->tris.size()) + 1), Ri(4)); Place(l.e.at); Place(l.e.toward); l.e.planned = 100.0f + U01() * 400.0f; l.e.walked = l.e.planned * U01() * 4.0f; for (int i = Ri(4); i > 0; --i) { Env::Vec3 p; Place(p); l.via.push_back(p); } l.e.passed = static_cast<std::uint32_t>(Ri(16));
            both([&](auto& p) { Trust5c(p.trust, l); }); } };
    double now = 100.0; const int windows = 2 + Ri(4); std::vector<MV::RayAsk> old;
    for (int w = 0; w < windows; ++w) {
        ++g_move.windows; now += Ri(10) == 0 ? 6.0 : 0.5 + static_cast<double>(U01());
        // what the holder writes before a window
        if (w > 0 && Ri(7) == 0 && !ms[1].tris.empty()) m = m == &ms[0] ? &ms[1] : &ms[0];
        both([&](auto& p) { p.t = now; });
        if (w > 0 && Ri(8) == 0) {   // the tuning changes under the caches of exact inputs
            t.spotExitU = 120.0f + U01() * 500.0f; if (Ri(2)) t.spotRadius = 300.0f + U01() * 1500.0f;
#if defined(DLLEQ_MOVE5C)
            tv = DllEquiv::MoveOf(t);
#endif
        }
        if (w > 0 && Ri(12) == 0) { rc.kite = Ri(2) == 0; rc.disengage = Ri(2) == 0; rc.pin = Ri(2) == 0; rc.hold = Ri(4) != 0; both([&](auto& p) { p.caps = rc; }); }   // the road changes under a commitment
        for (std::size_t i = 0; i < pic.party.size(); ++i) { MV::Member n = pic.party[i]; const int how = w == 0 ? 0 : Ri(6); if (how == 5) Place(n.p); else if (how == 4) { n.p.x += (U01() - 0.5f) * 260.0f; n.p.y += (U01() - 0.5f) * 260.0f; } else if (how == 3) n.p.x += U01() * 20.0f; if (n.commit.on && Ri(4) == 0) n.p = n.commit.p;
            if (w > 0 && Ri(3) == 0) n.top[static_cast<std::size_t>(Ri(3))] = Act5c(ids, np); if (Ri(5) == 0) n.marks |= 1u << Ri(8); if (Ri(20) == 0) n.order = MV::MoveOrder{}; if (w > 0 && Ri(10) == 0) n.kinds = Ri(2) ? 0xFFFFFFFFu : static_cast<std::uint32_t>(Next() & 0x3FFF); both([&](auto& p) { p.party[i] = n; }); }
        for (std::size_t i = 0; i < pic.foes.size(); ++i) { MV::Foe n = pic.foes[i]; const int how = w == 0 ? 0 : Ri(5); if (how == 4) Place(n.p); else if (how == 3) { n.p.x += (U01() - 0.5f) * 200.0f; n.p.y += (U01() - 0.5f) * 200.0f; } if (Ri(8) == 0) n.target = static_cast<std::uint32_t>(10 + Ri(np)); both([&](auto& p) { p.foes[i] = n; }); }
        if (w > 0 && !pic.foes.empty() && Ri(8) == 0) { const std::size_t i = static_cast<std::size_t>(Ri(static_cast<int>(pic.foes.size()))); both([&](auto& p) { MFO::Kern::EraseAt(p.foes, i); }); }
        if (w > 0 && static_cast<int>(pic.foes.size()) < most && Ri(6) == 0) { const MV::Foe f = MakeFoe(Ri(most)); both([&](auto& p) { p.foes.push_back(f); }); }   // an id that is there already: the first stays
        for (int n = Ri(4); n > 0; --n) { LT::Sample s; Place(s.p); s.level = U01() * 120.0f; s.t = now; s.source = static_cast<LT::Source>(Ri(3)); both([&](auto& p) { Light5c(p.lightField, s); }); }
        events(now); both([&](auto& p) { p.light.clear(); });
        const Env::View& v = m->view; const int which = m == &ms[0] ? 0 : 1; (void)which;
#if defined(DLLEQ_MOVE5C)
        const Env::ViewK* kv = &kvs[which];
        if (Rk5c(6) == 0) {   // the picture moves to another job, whole: nothing of the old one may be read again
            ++g_move.copies; pass::JobK& from = room[at].j; pass::JobK& to = room[1 - at].j; from.pic.work.genTested = 5; from.pic.work.genKept = 2; if (!MV::CopyPicture(to.pic, from.pic)) ++g_move.refused; MoveTwin::Words was, is; MoveTwin::Write(was, from.pic); MoveTwin::Write(is, to.pic); if (was.w != is.w || to.pic.work.genTested != 5 || to.pic.work.genKept != 2) { ++g_move.mismatch; if (g_move.first.empty()) g_move.first = "CopyPicture: " + was.Off(is); } std::memset(room[at].mem.data(), 0x5A, room[at].mem.size()); if (!room[at].Fit(caps)) ++g_move.refused; at = 1 - at; }
#endif
        MP5::Freeze(pic, v, t); told(false, false); if (!pic.avoid.empty()) ++g_move.avoided;
#if defined(DLLEQ_MOVE5C)
        twin("Freeze", [&](pass::JobK& j) { j.pic.work.genTested = 3; j.pic.work.genKept = 1; return pass::TryFreeze(j.pic, *kv, tv, j.e, j.lists); });   // as if a cut Generate unit had been left there
#endif
        events(now);   // a leg that ends inside the window: the frozen table does not see it
        MV::PartyPicture copy = pic; const bool runCopy = Ri(3) == 0, byUnit = Ri(3) == 0, every = byUnit && Ri(6) == 0; const int stop = Ri(14) == 0 ? Ri(60) : -1, turn = Ri(16) == 0 && !ms[1].tris.empty() ? Ri(80) : -1;
        bool done = false;
        for (int n = 0; !done; ++n) {
            if (n == stop) break;
            const Mesh& on = n == turn ? (m == &ms[0] ? ms[1] : ms[0]) : *m;
            done = MP5::Phase1(pic, on.view, scratch, &Prof5c, t, asks, byUnit || stop >= 0 || turn >= 0 ? 0.0f : kInf); ++g_move.units;
            if (every || done) told(done, false);
#if defined(DLLEQ_MOVE5C)
            bool one = false, all = false; const int units = byUnit || stop >= 0 || turn >= 0 ? 1 : 0;
            const auto run = [&](pass::JobK& j) { bool d = false; do { j.asks.overflow = true; if (!pass::TryPhase1(j.pic, n == turn ? kvs[1 - which] : *kv, profs, tv, j.asks, units ? 1 : 5, j.e, j.lists, d, units ? 0x7fffffff : 1 + Rk5c(12))) return false; MoveTwin::Scrub(j); } while (!units && !d); if (&j == &room[at].j) one = d; else all = d; return true; };
            if (every || done) { all = done; twin("Phase1", run, done, false); if (one != done || all != done) ++g_move.mismatch; }
            else { if (!run(room[at].j)) ++g_move.refused; MoveTwin::Scrub(room[at].j); if (one) ++g_move.mismatch; if (tight && !run(small.j)) { tight = false; ++g_move.tight; ++g_move.tightRefused; } }
#endif
        }
        if (runCopy && turn < 0) { bool d = false; for (int n = 0; !d && n != stop; ++n) d = MP5::Phase1(copy, v, scratch, &Prof5c, t, copyAsks, stop >= 0 ? 0.0f : kInf); copied.Clear(); MoveTwin::Write(copied, copy); HashRec(copied.w); }
        memos(pic); memos(copy);
        if (!done) { asks.clear(); ++g_move.unfinished; } g_move.viewChanged += pic.counts.viewChanged; g_move.cut += pic.counts.floodsShort; g_move.skipped += pic.counts.pathsSkipped; g_move.dropped += pic.counts.spotsDropped; g_move.mostPaths = std::max(g_move.mostPaths, static_cast<long>(pic.counts.paths)); g_move.mostSpots = std::max(g_move.mostSpots, static_cast<long>(pic.pool.size())); g_move.lateDropped += pic.counts.lateDropped; g_move.spots += static_cast<long>(pic.pool.size()); g_move.paths += static_cast<long>(pic.counts.paths); g_move.asks += static_cast<long>(asks.size());
        // the light sampler's rows, the answers: this window's, an earlier one's, nobody's
        if (Ri(3) == 0) { std::vector<MV::LightAt> ls; for (int n = Ri(8); n > 0 && !pic.pool.empty(); --n) ls.push_back({ pic.pool[static_cast<std::size_t>(Ri(static_cast<int>(pic.pool.size())))].key, Ri(6) == 0 ? -1.0f : U01() * 120.0f }); both([&](auto& p) { for (const auto& l : ls) p.light.push_back(l); }); }
        std::vector<MV::RayAnswer> an; for (const auto& a : asks) if (Ri(6) != 0 && !deaf) { MV::RayAnswer r; r.spot = a.spot; r.viewer = a.viewer; r.sees = Tri5b(); if (Ri(2)) { r.t = now + static_cast<double>(Ri(4) == 0 ? -4.0f * U01() : U01() - 0.5f); Place(r.viewerAt); if (Ri(2)) r.viewerAt = a.viewerAt; } an.push_back(r); }
        for (const auto& a : old) if (Ri(2)) { an.push_back({ a.spot, a.viewer, Ri(2) ? Tri::Yes : Tri::No, -1.0, {} }); ++g_move.late; } if (Ri(5) == 0) an.push_back({ 3, 51, Tri::Yes, -1.0, {} });
        old = pic.late; g_move.answers += static_cast<long>(an.size());
        const std::size_t half = Ri(3) == 0 ? an.size() / 2 : an.size();
        for (int k = 0; k < 2; ++k) { const std::size_t b = k ? half : 0, e = k ? an.size() : half; if (k && b == e) break; MP5::Answer(pic, std::span<const MV::RayAnswer>(an.data() + b, e - b), t); told(false, false);
#if defined(DLLEQ_MOVE5C)
            twin("Answer", [&](pass::JobK& j) { return pass::TryAnswer(j.pic, KN::KSpan<const MV::RayAnswer>(an.data() + b, static_cast<int>(e - b)), tv); });
#endif
        }
        MP5::Phase3(pic, &Prof5c, t, as); told(false, true); for (const auto& a : as) if (a.kinds == MV::KindBit(SpotKind::Hold)) ++g_move.holds;
#if defined(DLLEQ_MOVE5C)
        twin("Phase3", [&](pass::JobK& j) { j.as.overflow = true; return pass::TryPhase3(j.pic, profs, tv, j.as, j.e, j.lists); }, false, true);
        const auto rowsOf = [](pass::JobK& j) { return KN::KSpan<const MV::Assignment>(j.as.items, j.as.count); };
#endif
        if (Ri(12) == 0) { MP5::File(pic); told(false, false);
#if defined(DLLEQ_MOVE5C)
            twin("File", [&](pass::JobK& j) { return pass::TryFile(j.pic); });
#endif
        }
        if (Ri(12) == 0) continue;   // a window nobody adopts
        MP5::Adopt(pic, as); told(false, false); for (const auto& x : pic.party) g_move.commits += x.commit.on;
#if defined(DLLEQ_MOVE5C)
        twin("Adopt", [&](pass::JobK& j) { return pass::TryAdopt(j.pic, rowsOf(j)); });
#endif
        MP5::Orders(pic, as, t); told(false, false); for (const auto& x : pic.party) g_move.orders += x.order.mode != MV::MoveMode::Free;
#if defined(DLLEQ_MOVE5C)
        twin("Orders", [&](pass::JobK& j) { return pass::TryOrders(j.pic, rowsOf(j), tv); });
#endif
    }
    for (int i = 0; i < 4; ++i) { const float s = Ri(8) == 0 ? std::numeric_limits<float>::quiet_NaN() : Ri(8) == 0 ? -3.0e30f : (U01() - 0.4f) * 1.0e4f; const std::int64_t q = MP5::Quant(s); HV(static_cast<std::uint64_t>(q));
#if defined(DLLEQ_MOVE5C)
        if (pass::Quant(s) != q) ++g_move.mismatch;
#endif
    }
}
void MoveCases5c(const Tuning& base) {
    std::swap(g_s, g_s5d); for (int i = 0; i < 3; ++i) MoveCase(base); std::swap(g_s, g_s5d);
    std::swap(g_s, g_s5e); std::swap(g_s5dk, g_s5ek); g_split5c = true; MoveCase(base); g_split5c = false; std::swap(g_s5dk, g_s5ek); std::swap(g_s, g_s5e);
}
