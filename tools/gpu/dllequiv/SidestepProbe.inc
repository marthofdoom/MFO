// tools/gpu/dllequiv/SidestepProbe.inc -- slice K1 (kernel/KSidestep.h, movement-plan.md 3.2 and 5), included once by fuzz.cpp inside its anonymous namespace.
// No base tree has the sidestep, so none of this is in the hash that base and new are compared by: it has its own random stream and its own hash, all on stderr (plant.sh
// reads both streams). In a tree without KSidestep.h it is empty.
//   the boards   Generate with the road mostly open, over every hand, foe, friend and unread fact, on the real structs and on the views (CheckGen5a: bit for bit, at CapsFor)
//   the choice   whom he steps from and why, against a second text of the rule (Expect)
//   the pass     the rows the movement pass reads (both TopRanked forms) with a sidestep ranked are the rows without it, running or not (MFO-B1285)
//   shut         the newer members filled and the road shut: the candidates and their scores are the ones of a board that has none of them (MFO-B1292)
//   neutral      a made step whose fact was not read is scored again with another curve for that consideration: the same bits, or `neutral wrong`
//   the decision DecideCase with the full vocabulary and the newer facts drawn: Decide, TopRanked and the kernel's entries on boards with sidesteps among everything else
//   the order    OrderRow::leashFree (KMoveTypes.h) and MoveOrder::flags, under any caps
//   the rules    every branch of the rule text, counted by what the board shows. `unreached` must be 0: a rule no board reaches is not proven by any of the above
// TO ADD a branch to KSidestep.h: a Seen line here and a row in plant.sh.
#if __has_include("iaus/kernel/KSidestep.h")
#include <map>
struct SideCounts { long cases = 0, made = 0, scored = 0, score0 = 0, neutral = 0, neutralWrong = 0, orders = 0, choice = 0, choiceWrong = 0, shut = 0, shutWrong = 0, full = 0, fullWrong = 0, pass = 0, passHeld = 0, passWrong = 0, gen[5] = {}, viewed = 0, mismatch = 0, refused = 0, tightWrong = 0; std::uint64_t hash = 1469598103934665603ull; std::map<std::string_view, long> rule; } g_side;
std::uint64_t g_s1k = 0;
void Seen(std::string_view a_rule, bool a_yes) { g_side.rule[a_rule] += a_yes; }

void SideFoe(Combatant& f, const Combatant& self) {
    f.hpMax = Ri(20) == 0 ? (Ri(2) ? 0.0f : std::numeric_limits<float>::quiet_NaN()) : 50.0f + U01() * 400.0f; f.hp = Ri(20) == 0 ? 0.0f : 400.0f * U01();
    f.targetId = Ri(5) == 0 ? static_cast<std::uint32_t>(Ri(4)) : self.id; f.paralysed = Ri(12) == 0; f.fleeing = Ri(12) == 0; f.downed = Ri(12) == 0;
    f.x = (U01() - 0.5f) * 1600.0f; f.y = (U01() - 0.5f) * 1600.0f; f.z = 0.0f; f.dist = Ri(16) == 0 ? std::numeric_limits<float>::infinity() : Ri(3) == 0 ? U01() * 300.0f : std::hypot(f.x - self.x, f.y - self.y);
    f.rangedWeapon = Ri(4) == 0; f.caster = Ri(6) == 0; f.hitIsMagic = Ri(8) == 0; f.swinging = Ri(2) == 0; f.hit = Ri(2) ? 0.0f : U01() * 60.0f; f.armor = Ri(12) == 0 ? std::numeric_limits<float>::quiet_NaN() : U01() * 1.2f;
    f.handReach = Ri(5) == 0 ? -1.0f : Ri(20) == 0 ? std::numeric_limits<float>::quiet_NaN() : U01() * (Ri(4) == 0 ? 800.0f : 400.0f); f.closeSpeed = Ri(5) == 0 ? kInf : Ri(10) == 0 ? 0.0f : Ri(20) == 0 ? std::numeric_limits<float>::quiet_NaN() : (U01() - 0.25f) * 500.0f;
    if (Ri(4) != 0) { const float a = U01() * 6.2831853f; f.faceX = std::cos(a); f.faceY = std::sin(a); }
    f.sidestepMissed = static_cast<Tri>(Ri(3)); f.noticed = Ri(6) == 0 ? Tri::No : Ri(2) ? Tri::Yes : Tri::Unknown; f.casting = Ri(3) == 0; f.sight = static_cast<Sight>(Ri(4));
    const int aim = Ri(8); f.shotHitSec = aim < 2 ? kInf : aim == 2 ? std::numeric_limits<float>::quiet_NaN() : aim == 3 ? -1.0f : aim == 4 ? 0.0f : aim == 5 ? U01() * 0.4f : U01() * 12.0f;
    const int blow = Ri(8); f.blowHitSec = blow < 3 ? kInf : blow == 3 ? std::numeric_limits<float>::quiet_NaN() : blow == 4 ? -1.0f : blow == 5 ? 0.0f : blow == 6 ? U01() * 0.4f : U01() * (Ri(4) == 0 ? 14.0f : 2.0f);
    f.followDeg = Ri(5) == 0 ? -1.0f : Ri(20) == 0 ? std::numeric_limits<float>::quiet_NaN() : Ri(8) == 0 ? 0.0f : U01() * 250.0f;
}
bool Unread(float v) { return !(v >= 0.0f) || !(v < kInf); }
// The rule again, in other words: the seconds until this foe can strike (hand), until its blow in the air lands (lands) and until its shot hits (shot) as the scorer reads them, -1 = not known. sec = how soon its harm comes, order = when that harm is expected
// to land, which it is chosen by, follow = how far its blow can follow him against his step.
struct Expect {
    bool blade = false, shoots = false, reachRead = false, paceRead = false, in = false, faces = false, leaves = false, inAir = false, atHim = false, swing = false, lunge = false, unread = false, late = false, lateBlow = false, byShot = false;
    float band = 0.0f, hand = -1.0f, lands = -1.0f, shot = -1.0f, sec = -1.0f, order = -1.0f, follow = -1.0f;
    Expect(const Snapshot& s, const Combatant& f, const Tuning& t) {
        const float strike = 2.0f * std::max(150.0f, s.meleeReach < kInf ? s.meleeReach : 200.0f); reachRead = !Unread(f.handReach); paceRead = std::fabs(f.closeSpeed) < kInf;
        const bool timed = std::fabs(f.blowHitSec) < kInf; inAir = timed ? !(f.blowHitSec < 0.0f) : f.swinging; band = reachRead ? std::max(strike, std::max(300.0f, 2.0f * f.handReach)) : strike;
        if (!f.rangedWeapon && !f.hitIsMagic) blade = !f.caster || inAir || f.hit > 0.0f;
        shoots = f.rangedWeapon || f.caster || f.hitIsMagic; in = f.dist <= band; leaves = f.closeSpeed < 0.0f && reachRead && !(f.dist <= f.handReach); faces = !(f.faceX * (s.self.x - f.x) + f.faceY * (s.self.y - f.y) < 0.0f);
        atHim = inAir && in && faces && !leaves; if (blade && atHim && timed) lands = std::min(f.blowHitSec, 10.0f); lateBlow = lands >= 0.0f && lands < t.sidestepLateSec;
        if (blade && reachRead) { if (f.dist <= f.handReach) hand = 0.0f; else if (atHim) lunge = true; else if (paceRead) { hand = f.closeSpeed > 0.0f ? (f.dist - f.handReach) / f.closeSpeed : 10.0f; if (!(hand < 10.0f)) hand = 10.0f; } }
        if (f.sight != Sight::Occluded) { if (!(std::fabs(f.shotHitSec) < kInf)) unread = f.casting; else if (f.shotHitSec >= 0.0f) shot = std::min(f.shotHitSec, 10.0f); }
        swing = atHim && !reachRead; late = shot >= 0.0f && shot < t.sidestepLateSec;
        sec = hand; if (hand < 0.0f && blade && in) sec = 1.0f; if (lands >= 0.0f && hand < 0.0f) sec = lands;
        order = sec < 0.0f ? -1.0f : lateBlow ? 9.0f : lands >= 0.0f ? lands : atHim ? 1.0f : t.sidestepBlowSec + (hand < 0.0f ? 1.0f : hand); const float s2 = unread ? 1.0f : shot, o2 = late ? 9.0f : s2; if (s2 >= 0.0f && (sec < 0.0f || o2 < order)) { sec = s2; order = o2; byShot = true; }
        if (f.noticed == Tri::No) { sec = order = -1.0f; byShot = false; }   // whatever it does, to him nothing comes
        if (!byShot && !Unread(f.followDeg)) { const float turns = std::atan2(t.sidestepStep, reachRead ? std::min(f.dist, f.handReach) : f.dist) * 57.29578f; follow = turns > 0.0f ? std::min(f.followDeg / turns, 4.0f) : 4.0f; }
    }
};
// Every member the base trees have not, back at its default (the X-lists say which: OldMember)
void Forget(Snapshot& s) {
#define DLLEQ_OLD(T, n, d) if constexpr (!OldMember(#n)) o.n = d;
    { Snapshot& o = s; MFO_K_SNAPSHOT_SCALARS(DLLEQ_OLD) } const auto one = [](Combatant& o) { MFO_K_COMBATANT_SCALARS(DLLEQ_OLD) }; one(s.self); for (Combatant& f : s.foes) one(f); for (Combatant& a : s.allies) one(a);
#undef DLLEQ_OLD
}
// Everything the generator and the scorer say about a board. ScoreOne reads the candidate's facts, which Rec4c2 leaves out where they are newer than the base trees.
std::vector<std::uint32_t> Said(const Snapshot& s, const ClassGate& g, const Tuning& t) {
    const Generated gen = Generate(s, g, t); std::vector<std::uint32_t> r; Rec4c2(gen, r); const Mind m; const Profile p; const auto put = [&](float v) { std::uint32_t u; std::memcpy(&u, &v, 4); r.push_back(u); };
    for (const auto* l : { &gen.actions, &gen.postures, &gen.moveOnly }) for (const Candidate& c : *l) put(ScoreOne(c, m, p, t, 3, 0.0f, nullptr));
    r.push_back(static_cast<std::uint32_t>(gen.perFamily[static_cast<std::size_t>(Family::Sidestep)])); return r;
}
// What the movement pass is handed of a ranking that holds a sidestep: the same rows as when nobody had ranked it.
void SidePass(const Generated& gen, const Tuning& t) {
    Mind m; Profile p; TickIn in; in.now = 10.0; in.rapportRank = 3; Decision d = Decide(m, gen.actions, p, t, in); std::size_t at = d.ranked.size();
    for (std::size_t i = 0; i < d.ranked.size(); ++i) if (gen.actions[d.ranked[i].idx].family == Family::Sidestep) at = i;
    if (at == d.ranked.size()) return;
    if (Ri(2)) { for (Scored& s : d.ranked) s.running = false; const std::size_t run = Ri(2) ? at : static_cast<std::size_t>(Ri(static_cast<int>(d.ranked.size()))); d.ranked[run].running = true; g_side.passHeld += run == at; }
    Decision w = d; w.ranked.erase(w.ranked.begin() + static_cast<std::ptrdiff_t>(at)); ++g_side.pass; const auto rows = [&](const Decision& a_d, bool a_far) {
        std::array<RankedAction, 3> top{}; const std::size_t n = a_far ? TopRanked(a_d, gen.actions, top, MoveAsk{ gen.moveOnly, gen.moveOnlySight, m, p, t }) : TopRanked(a_d, gen.actions, top); std::vector<std::uint32_t> r; RecRows(top.data(), n, r); return r; };
    for (const bool far : { false, true }) if (rows(d, far) != rows(w, far)) ++g_side.passWrong;
}
// The board that makes every candidate of Guards at once: its term in the capacities is full (MFO-B1286), on the real structs and at CapsFor on the views.
void FullGuards(const Tuning& t) {
    Snapshot s; s.hasBook = true; s.self.id = 7; s.self.hp = 20.0f; s.self.hpMax = 100.0f; s.self.sp = s.self.spMax = 100.0f; s.drawn = PostureKind::Melee; s.combatSec = 5.0f;
    s.groundRoad = s.concealRoad = s.concealPoint = s.backOffRoad = s.backOffPoint = s.sidestepRoad = s.sidestepPoint = s.blockRoad = s.bashRoad = true; s.concealReady = false;
    SpellEntry e; e.form = 5; e.source = SpellSource::Spell; e.drop = Prune::Drop::Keep; e.nature = Prune::Nature::Offense; e.reach = 2000.0f; s.book.entries.push_back(e); s.equippedSpellOther = 5;
    for (std::uint32_t i = 0; i < 7; ++i) { Combatant f; f.id = 10 + i; f.targetId = 7; f.hp = f.hpMax = 100.0f; f.x = f.dist = 100.0f + static_cast<float>(i); f.swinging = true; f.sight = f.sightEngine = Sight::Visible; s.foes.push_back(f); }
    ClassGate g; g.disengage = g.block = g.backOffPressed = true; const Generated real = Generate(s, g, t); std::vector<std::uint32_t> rec; Rec4c2(real, rec);
    int n = 0; for (const Family f : { Family::GiveGround, Family::Disengage, Family::BackOff, Family::Sidestep, Family::Block, Family::Bash }) n += real.perFamily[static_cast<std::size_t>(f)];
    ++g_side.full; if (n != static_cast<int>(Prune::kTopFoes) + 5) ++g_side.fullWrong;
#if defined(DLLEQ_VIEW4C2) && defined(DLLEQ_ENV5A)
    DllEquiv::ViewStore store; const MFO::Iaus::Kernel::SnapView v = store.Of(s); const MFO::Iaus::Kernel::TuningView tv = DllEquiv::ViewStore::Of(t); const auto was = g_gen5a.full[3]; const auto bad = g_gen5a.termWrong;
    CheckGen5a(v, g, tv, real, rec, g_side.gen[0], g_side.gen[1], g_side.gen[2], g_side.gen[3], g_side.gen[4]); if (g_gen5a.full[3] != was + 1 || g_gen5a.termWrong != bad) ++g_side.fullWrong;
#endif
}

void SideBoard(const Tuning& a_base) {
    Snapshot s; RandSnap4c(s); ClassGate g; RandGate4c2(g); Tuning t = a_base; RandTuning4c2(t); if (Ri(3) == 0) g = ClassGate{};   // no class at all, one board in three
    if (Ri(3) == 0) RandScalar(t.sidestepCooldownSec); if (Ri(3) == 0) t.sidestepStep = Ri(8) == 0 ? 0.0f : U01() * 300.0f; if (Ri(3) == 0) t.sidestepLateSec = Ri(6) == 0 ? 0.0f : U01() * 3.0f; if (Ri(3) == 0) t.sidestepBlowSec = Ri(6) == 0 ? 0.0f : U01() * 3.0f;
    s.sidestepRoad = Ri(12) != 0; s.sidestepPoint = Ri(12) != 0; s.sidestepRoom = Ri(5) == 0 ? -1.0f : Ri(20) == 0 ? std::numeric_limits<float>::quiet_NaN() : Ri(8) == 0 ? 0.0f : U01() * 300.0f;
    s.guardHeld = Ri(12) == 0; s.fleeRun = Ri(12) == 0; s.self.hideRun = Ri(12) == 0; s.concealRoad = Ri(2) == 0; s.concealPoint = Ri(2) == 0; s.concealReady = Ri(3) != 0;
    s.self.id = 7; s.self.x = (U01() - 0.5f) * 100.0f; s.self.y = 0.0f; s.self.hpMax = 100.0f + U01() * 300.0f; s.self.hp = s.self.hpMax * U01(); s.self.hit = Ri(5) == 0 ? 0.0f : Ri(10) == 0 ? 0.01f : U01() * 90.0f; s.self.hitIsMagic = Ri(3) == 0;
    const int hand = Ri(6); if (hand == 0) s.drawn = PostureKind::Bow; else if (hand == 1) s.drawn = PostureKind::Staff; else if (hand == 2) s.drawn = PostureKind::Melee; else if (hand == 3) s.drawn = PostureKind::None;
    if (hand >= 3 && !s.book.entries.empty()) { SpellEntry& e = s.book.entries[0]; e.form = 5; if (Ri(3)) { e.source = SpellSource::Spell; e.drop = Prune::Drop::Keep; e.nature = Prune::Nature::Offense; e.touch = Ri(6) == 0; e.selfDelivery = Ri(6) == 0; e.reach = U01() * 2500.0f; } (Ri(2) ? s.equippedSpell : s.equippedSpellOther) = 5; }
    s.foes.resize(static_cast<std::size_t>(Ri(6))); std::uint32_t id = 10; for (Combatant& f : s.foes) { SideFoe(f, s.self); f.id = id++; }
    if (Ri(5) == 0) for (Combatant& f : s.foes) if (f.dist < kInf) { f.handReach = f.dist + U01() * 50.0f; f.targetId = 7; f.rangedWeapon = f.caster = f.hitIsMagic = false; f.shotHitSec = -1.0f; }   // a press: they all reach him, and which one strikes decides
    for (Combatant& a : s.allies) { SideFoe(a, s.self); a.id = id++; a.isPlayer = Ri(2) == 0; if (!s.foes.empty() && Ri(2)) { a.x = s.foes[0].x + (U01() - 0.5f) * 500.0f; a.y = s.foes[0].y; } }

    const Generated real = Generate(s, g, t); std::vector<std::uint32_t> rec; Rec4c2(real, rec); HV(rec.size()); for (const std::uint32_t u : rec) HV(u);
#if defined(DLLEQ_VIEW4C2) && defined(DLLEQ_ENV5A)
    DllEquiv::ViewStore store; const MFO::Iaus::Kernel::SnapView v = store.Of(s); const MFO::Iaus::Kernel::TuningView tv = DllEquiv::ViewStore::Of(t);
    CheckGen5a(v, g, tv, real, rec, g_side.gen[0], g_side.gen[1], g_side.gen[2], g_side.gen[3], g_side.gen[4]);
#endif

    {   // the newer members filled, the road shut: nobody else reads them
        Snapshot shut = s; if (Ri(2)) shut.sidestepRoad = false; else shut.sidestepPoint = false;
        Snapshot none = shut; Forget(none); ++g_side.shut; if (Said(shut, g, t) != Said(none, g, t)) ++g_side.shutWrong;
    }

    // ── what the board shows ──
    const Candidate* c = nullptr; for (const Candidate& a : real.actions) if (a.family == Family::Sidestep) c = &a;
    const auto on = [&](const Combatant& f) { return f.targetId == s.self.id && !f.paralysed && !f.fleeing && !f.downed && f.hpMax > 0.0f && f.dist < kInf; };
    const auto closes = [](const Combatant& f) { return !f.rangedWeapon && !f.caster && !f.hitIsMagic; };
    bool near = false, any = false, readable = false; const Combatant* first = nullptr;   // near: somebody is on him. any: one of them is a reason. first: the reason
    for (const Combatant& f : s.foes) {
        near = near || on(f); readable = readable || f.hpMax > 0.0f; const float sec = on(f) ? Expect(s, f, t).order : -1.0f; if (sec < 0.0f) continue; any = true;
        const float best = first ? Expect(s, *first, t).order : 0.0f; if (!first || sec < best || (sec == best && f.dist < first->dist)) first = &f;
    }
    const bool shoots = s.drawn == PostureKind::Bow || s.drawn == PostureKind::Staff, live = any && readable && !s.fleeRun, open = s.sidestepRoad && s.sidestepPoint && !s.guardHeld && !s.self.hideRun;
    const bool offered = real.perFamily[static_cast<std::size_t>(Family::Disengage)] > 0, run = offered && s.concealReady; bool flee = false; for (const Candidate& a : real.actions) flee = flee || (a.family == Family::Disengage && a.f.disengageFlee);
    Seen("gate: the road is shut", live && !s.sidestepRoad && s.sidestepPoint && shoots && !run); Seen("gate: no point", live && s.sidestepRoad && !s.sidestepPoint && shoots && !run); Seen("gate: a guard is held", live && s.sidestepRoad && s.sidestepPoint && s.guardHeld && shoots && !run);
    Seen("gate: a hide run stands", live && s.sidestepRoad && s.sidestepPoint && !s.guardHeld && s.self.hideRun && shoots && !run); Seen("gate: a flee is offered", live && open && shoots && run && flee); Seen("gate: a hide run is offered", live && open && shoots && run && !flee);
    Seen("gate: a flee is offered and cools: a step", c && offered && flee); Seen("gate: a hide run is offered and cools: a step", c && offered && !flee);
    Seen("gate: hands that do not shoot", live && open && !run && !c); Seen("gate: a bow", c && s.drawn == PostureKind::Bow); Seen("gate: a staff", c && s.drawn == PostureKind::Staff);
    const auto far = [&](std::uint32_t form) { const auto* e = Reposition::ScoreableEntry(s.book, form); return e && Reposition::SpellRange(*e, s.meleeReach).minimum > 0.0f; }; const bool right = far(s.equippedSpell), other = far(s.equippedSpellOther);
    Seen("gate: a spell in the first hand", c && !shoots && right && !other); Seen("gate: a spell in the other hand", c && !shoots && !right && other); Seen("gate: a spell that wants the foe near", live && open && !run && !c && Reposition::ScoreableEntry(s.book, s.equippedSpell) && !right);
    Seen("gate: open, and nobody on him", open && shoots && !run && !s.fleeRun && readable && !near); Seen("gate: open, and nobody on him is a reason", open && shoots && !run && !s.fleeRun && near && !any); Seen("gate: no class, and a step", c && !g.resolved);
    if (!c) { if (any && readable && open && !s.fleeRun && !run && (shoots || right || other)) Seen("MISSING: a step that should have been made", true); return; }
    ++g_side.choice; if (!first || c->target != first->id) ++g_side.choiceWrong;
    SidePass(real, t); ++g_side.made; const Combatant* foe = nullptr; int n = 0, all = 0; for (const Combatant& f : s.foes) { if (f.id == c->target) foe = &f; const float soon = on(f) ? Expect(s, f, t).sec : -1.0f; n += soon >= 0.0f && soon < 10.0f; all += on(f); }
    const auto other_ = [&](auto a_is) { for (const Combatant& f : s.foes) if (a_is(f)) return true; return false; };
    Seen("foe: not on him", other_([&](const Combatant& f) { return f.targetId != 7; })); Seen("foe: paralysed", other_([&](const Combatant& f) { return f.targetId == 7 && f.paralysed && !f.fleeing && !f.downed; })); Seen("foe: fleeing", other_([&](const Combatant& f) { return f.targetId == 7 && f.fleeing && !f.paralysed && !f.downed; }));
    Seen("foe: down", other_([&](const Combatant& f) { return f.targetId == 7 && f.downed && !f.paralysed && !f.fleeing; })); Seen("foe: unreadable health", other_([&](const Combatant& f) { return !(f.hpMax > 0.0f); })); Seen("foe: unreadable distance", other_([&](const Combatant& f) { return !(f.dist < kInf); }));
    const Expect why(s, *foe, t); const auto sec = [&](const Combatant& f) { return on(f) ? Expect(s, f, t).order : -1.0f; }; const auto shooter = [&](const Combatant& f) { return Expect(s, f, t).byShot; };
    Seen("foe: a shot before a blade that is later", why.byShot && other_([&](const Combatant& f) { return sec(f) > why.order && !shooter(f); })); Seen("foe: a blade before a shot that is later", !why.byShot && other_([&](const Combatant& f) { return sec(f) > why.order && shooter(f); }));
    Seen("foe: the sooner one is not the nearer one", other_([&](const Combatant& f) { return sec(f) > why.order && f.dist < foe->dist; })); Seen("foe: as soon, the nearer one", other_([&](const Combatant& f) { return &f != foe && sec(f) == why.order && f.dist > foe->dist; }));
    const auto idle = [&](const Combatant& f) { const Expect e(s, f, t); return on(f) && !e.byShot && e.hand == 0.0f && !e.atHim && f.dist < foe->dist; };   // it reaches him, is nearer and has not begun
    Seen("foe: a blow in the air before a nearer one that only could strike", !why.byShot && why.lands >= 0.0f && !why.lateBlow && other_(idle)); Seen("foe: ... its time not read", !why.byShot && why.atHim && why.lands < 0.0f && other_(idle)); Seen("foe: a shot before a nearer one that only could strike", why.byShot && why.shot >= 0.0f && !why.late && other_(idle)); Seen("foe: a cast nobody read before a nearer one that only could strike", why.byShot && why.unread && other_(idle));
    Seen("foe: one that only could strike before a blow in the air that is later", !why.byShot && why.hand >= 0.0f && !why.atHim && other_([&](const Combatant& f) { const Expect e(s, f, t); return on(f) && !e.byShot && e.lands > why.order && !e.lateBlow; })); Seen("foe: two blows in the air, the one that lands first", !why.byShot && why.lands >= 0.0f && !why.lateBlow && other_([&](const Combatant& f) { const Expect e(s, f, t); return on(f) && !e.byShot && e.lands > why.lands && f.dist < foe->dist; }));
    Seen("foe: one whose harm he does not notice is passed over", other_([&](const Combatant& f) { Combatant k = f; k.noticed = Tri::Yes; return on(f) && f.noticed == Tri::No && Expect(s, k, t).order >= 0.0f && Expect(s, k, t).order < why.order; })); Seen("foe: he notices it", foe->noticed == Tri::Yes); Seen("foe: nobody read whether he notices it", foe->noticed == Tri::Unknown);
    Seen("foe: a nearer shooter that aims at nobody is passed over", other_([&](const Combatant& f) { return on(f) && Expect(s, f, t).shoots && sec(f) < 0.0f && f.dist < foe->dist; })); Seen("foe: a blade out of striking distance, nothing read, is passed over", other_([&](const Combatant& f) { const Expect e(s, f, t); return on(f) && e.blade && e.hand < 0.0f && !e.in && sec(f) < 0.0f; }));
    Seen("foe: a shot behind a wall is passed over", other_([&](const Combatant& f) { return on(f) && f.sight == Sight::Occluded && f.shotHitSec == 0.0f && sec(f) < 0.0f; })); Seen("foe: a cast that is read as no shot is passed over", other_([&](const Combatant& f) { return on(f) && f.sight != Sight::Occluded && f.casting && f.shotHitSec < 0.0f && sec(f) < 0.0f; }));
    Seen("foe: a shot past stepping from, after a harm that is later", other_([&](const Combatant& f) { return on(f) && Expect(s, f, t).byShot && Expect(s, f, t).late && !why.late && Expect(s, f, t).sec < why.sec; })); Seen("foe: a shot past stepping from, and nothing else soon", why.byShot && why.late);
    Seen("foe: its own late shot gives way to its blade", why.late && !why.byShot && why.hand > why.shot); Seen("foes: none is soon", n == 0); Seen("foes: one", n == 1); Seen("foes: more", n > 1); Seen("foes: on him, and nothing comes from it: not counted", all > n && n > 0);
    const Facts& f = c->f; const float reach = foe->handReach, speed = foe->closeSpeed; const auto same = [](float x, float y) { return std::fabs(x - y) <= 0.0001f * std::max(1.0f, std::fabs(y)); };
    if (!same(f.sidestepShotHitSec, why.byShot ? why.shot : -1.0f) || !same(f.sidestepStrikeSec, why.byShot ? -1.0f : why.hand) || !same(f.sidestepBlowSec, why.byShot ? -1.0f : why.lands) || Sidestep::BlowAtHim(s, *foe) != why.atHim) ++g_side.choiceWrong;
    if (f.sidestepFoes != n || !same(f.sidestepFollow, why.follow)) ++g_side.choiceWrong;
    const bool blade = why.blade && why.reachRead && !why.byShot, away = blade && foe->dist > reach;
    Seen("aim: read, now", why.byShot && foe->shotHitSec == 0.0f); Seen("aim: read, soon", why.byShot && foe->shotHitSec > 0.0f && foe->shotHitSec < 10.0f); Seen("aim: read, far off", why.byShot && foe->shotHitSec > 10.0f && foe->shotHitSec < kInf); Seen("aim: not read, it casts", why.byShot && !(std::fabs(foe->shotHitSec) < kInf));
    Seen("aim: a blade that casts or throws", why.byShot && !why.shoots); Seen("strike: a caster with a blade", !why.byShot && foe->caster); Seen("strike: ... whose blow in the air alone says so", !why.byShot && foe->caster && foe->hit == 0.0f);
    Seen("strike: reach not read, in striking distance", !why.byShot && !why.reachRead); Seen("strike: ... swinging at him", !why.byShot && !why.reachRead && why.swing);
    Seen("strike: in reach", blade && !away); Seen("strike: in reach, pace not read", blade && !away && !why.paceRead); Seen("strike: pace not read", away && !why.lunge && !why.paceRead); Seen("strike: not coming", away && !why.lunge && speed <= 0.0f);
    Seen("strike: swinging from past its reach, standing there", why.lunge && !why.byShot && speed == 0.0f); Seen("strike: swinging from past its reach, going away: by its pace", away && why.inAir && why.in && why.faces && why.leaves && why.hand >= 0.0f); Seen("strike: swinging from past its reach, coming", why.lunge && !why.byShot && speed > 0.0f && why.paceRead); Seen("strike: swinging from past its reach, its back to him: by its pace", away && why.inAir && why.in && !why.faces && why.hand >= 0.0f);
    Seen("strike: swinging from out of the band: by its pace", away && why.inAir && !why.in && why.faces && why.hand >= 0.0f); Seen("strike: ... inside its own band, past his strike distance: not known", why.lunge && !why.byShot && foe->dist > Estimate::StrikeDistance(s)); Seen("strike: pace not read, inside its own band, past his strike distance: a reason", away && !why.lunge && !why.paceRead && foe->dist > Estimate::StrikeDistance(s));
    Seen("strike: coming, not soon", away && speed > 0.0f && speed < kInf && f.sidestepStrikeSec == Sidestep::kStrikeFarSec);
    Seen("strike: soon", away && f.sidestepStrikeSec > 0.0f && f.sidestepStrikeSec < Sidestep::kStrikeFarSec);
    const float strike = Estimate::StrikeDistance(s); const bool in = why.inAir && why.in, face = foe->faceX != 0.0f || foe->faceY != 0.0f;
    Seen("swing: none", !why.inAir); Seen("swing: too far", why.inAir && !why.in); Seen("swing: past its reach, inside the band", in && why.reachRead && foe->dist > reach && why.atHim); Seen("swing: in its reach, past the strike distance", why.atHim && why.reachRead && foe->dist <= reach && foe->dist > strike);
    Seen("swing: its back to him", in && face && !why.faces); Seen("swing: facing him", in && face && why.atHim); Seen("swing: facing not read", in && !face && why.atHim); Seen("swing: going away, and he in its reach", why.atHim && speed < 0.0f && why.reachRead); Seen("swing: going away, its reach not read", why.atHim && speed < 0.0f && !why.reachRead);
    Seen("blow: in the air, its time not read", !why.byShot && why.atHim && why.lands < 0.0f); Seen("blow: read as none, and `swinging`", !why.byShot && foe->swinging && foe->blowHitSec < 0.0f); Seen("blow: read, and not `swinging`", !why.byShot && !foe->swinging && f.sidestepBlowSec >= 0.0f); Seen("blow: lands now", f.sidestepBlowSec == 0.0f); Seen("blow: soon", f.sidestepBlowSec > 0.0f && f.sidestepBlowSec < 10.0f); Seen("blow: far off in time", f.sidestepBlowSec == Sidestep::kStrikeFarSec);
    Seen("blow: from past its reach", f.sidestepBlowSec >= 0.0f && f.sidestepStrikeSec == -1.0f && why.reachRead); Seen("blow: in its reach", f.sidestepBlowSec >= 0.0f && f.sidestepStrikeSec == 0.0f); Seen("blow: read, and it cannot land", !why.byShot && foe->blowHitSec >= 0.0f && foe->blowHitSec < kInf && f.sidestepBlowSec == -1.0f); Seen("blow: a shot has none", why.byShot && why.lands >= 0.0f);
    Seen("foe: a blow that cannot land hides nobody, however soon", other_([&](const Combatant& f) { const Expect e(s, f, t); return on(f) && e.blade && e.inAir && !e.atHim && f.blowHitSec < why.sec && f.blowHitSec >= 0.0f; })); Seen("foe: a blow past stepping from, after a harm that is later", other_([&](const Combatant& f) { const Expect e(s, f, t); return on(f) && !e.byShot && e.lateBlow && !why.late && !why.lateBlow && e.sec < why.sec; }));
    Seen("foe: a blow past stepping from, and nothing else soon", !why.byShot && why.lateBlow); Seen("foe: its own late blow gives way to its shot", why.byShot && why.lateBlow && (why.shot > why.lands || why.unread)); Seen("foe: a blow in the air before a blade that is later", !why.byShot && why.lands >= 0.0f && other_([&](const Combatant& f) { return sec(f) > why.order && !shooter(f); }));
    Seen("follow: not read", !why.byShot && Unread(foe->followDeg)); Seen("follow: a shot has none", why.byShot && !Unread(foe->followDeg) && f.sidestepFollow == -1.0f); Seen("follow: not at all", f.sidestepFollow == 0.0f); Seen("follow: less than his step", f.sidestepFollow > 0.0f && f.sidestepFollow < 1.0f);
    Seen("follow: more than his step", f.sidestepFollow > 1.0f && f.sidestepFollow < Sidestep::kFollowMany); Seen("follow: many times", f.sidestepFollow == Sidestep::kFollowMany); Seen("follow: from its reach, not from where it stands", away && f.sidestepFollow > 0.0f && f.sidestepFollow < Sidestep::kFollowMany); Seen("follow: its reach not read", !why.reachRead && f.sidestepFollow > 0.0f);
    Seen("shots: his hit not read", s.self.hit == 0.0f); Seen("shots: no health left", foe->hp == 0.0f); Seen("shots: armor", s.self.hit > 0.0f && !s.self.hitIsMagic && foe->armor > 0.0f && f.sidestepShots > 0.0f); Seen("shots: armor not read", s.self.hit > 0.0f && !s.self.hitIsMagic && !(foe->armor >= 0.0f)); Seen("shots: a spell", s.self.hitIsMagic && f.sidestepShots > 0.0f);
    Seen("shots: many", f.sidestepShots == Sidestep::kShotsMany); Seen("shots: counted", f.sidestepShots > 0.0f && f.sidestepShots < Sidestep::kShotsMany);
    const auto pal = [&](auto a_is) { for (const Combatant& a : s.allies) if (a_is(a, Estimate::Apart(a, *foe) <= strike)) return true; return false; }; const auto ok = [&](const Combatant& a) { return a.hpMax > 0.0f && !a.downed && !a.paralysed && closes(a); };
    { bool friends = false; for (const Combatant& a : s.allies) friends = friends || (ok(a) && Estimate::Apart(a, *foe) <= strike); if (friends != f.sidestepFriend) ++g_side.choiceWrong; }
    Seen("friend: the player alone", f.sidestepFriend && !pal([&](const Combatant& a, bool near) { return near && ok(a) && !a.isPlayer; })); Seen("friend: nobody", s.allies.empty()); Seen("friend: near", f.sidestepFriend); Seen("friend: too far", pal([&](const Combatant& a, bool near) { return ok(a) && !near; })); Seen("friend: down", pal([&](const Combatant& a, bool near) { return near && a.downed && !a.paralysed; })); Seen("friend: paralysed", pal([&](const Combatant& a, bool near) { return near && a.paralysed && !a.downed; }));
    Seen("friend: shoots", pal([&](const Combatant& a, bool near) { return near && !closes(a); })); Seen("friend: unreadable", pal([&](const Combatant& a, bool near) { return near && !(a.hpMax > 0.0f); }));
    Seen("room: not read", Unread(s.sidestepRoom)); Seen("room: none", f.sidestepRoom == 0.0f); Seen("room: a share", f.sidestepRoom > 0.0f && f.sidestepRoom < 1.0f); Seen("room: all of it", f.sidestepRoom == 1.0f);
    Seen("missed: yes", f.sidestepMissed == Tri::Yes); Seen("missed: no", f.sidestepMissed == Tri::No); Seen("missed: not known", f.sidestepMissed == Tri::Unknown); Seen("cooldown: none", f.hardCooldownSec == 0.0f); Seen("cooldown: its own", f.hardCooldownSec > 0.0f);

    // ── its score ──
    for (int i = kCons0; i < static_cast<int>(kCons); ++i) if (Ri(3) == 0) t.curve[static_cast<std::size_t>(i)] = RandomCurve();
    Candidate one = *c; if (Ri(6) == 0) one.f.hardCooldownLeft = 1.0f; Mind m; Profile p; if (Ri(6) == 0) p.family[static_cast<std::size_t>(Family::Sidestep)] = Ri(2) ? 0.0f : U01() * 2.0f; if (Ri(3) == 0) p.weights.push_back({ Family::Sidestep, static_cast<Cons>(kCons0 + Ri(static_cast<int>(kCons) - kCons0)), U01() * 3.0f });
    std::vector<Term> terms; Cons veto = Cons::kCount; const float was = ScoreOne(one, m, p, t, 3, 0.0f, &terms, &veto); HF(was); HV(Plain(veto)); for (const Term& x : terms) { HV(x.cons); HF(x.x); HF(x.raw); HF(x.w); HF(x.s); HF(x.comp); }
    ++g_side.scored; g_side.score0 += was == 0.0f; Seen("score: the cooldown vetoes", veto == Cons::CooldownHard); Seen("score: the time to the strike vetoes", veto == Cons::SidestepStrike); Seen("score: the time to the shot vetoes", veto == Cons::SidestepAim); Seen("score: the room vetoes", veto == Cons::SidestepRoom); Seen("score: a shot too late still has one", why.byShot && why.shot == 0.0f && was > 0.0f); Seen("score: a class refuses it", veto == Cons::kCount && was == 0.0f); Seen("score: a blow about to land still has one", !why.byShot && why.lands == 0.0f && was > 0.0f); Seen("score: worth a step", was > 0.0f);
    const std::pair<Cons, bool> unread[] = { { Cons::SidestepStrike, why.byShot || why.hand < 0.0f }, { Cons::SidestepAim, !why.byShot || why.shot < 0.0f }, { Cons::SidestepFollow, why.follow < 0.0f }, { Cons::SidestepRoom, Unread(s.sidestepRoom) }, { Cons::SidestepShot, s.self.hit == 0.0f }, { Cons::SidestepSwing, why.byShot || why.lands < 0.0f }, { Cons::SidestepMissed, foe->sidestepMissed == Tri::Unknown } };
    for (const auto& [k, off] : unread) if (off) { Tuning x = t; Curve& q = x.curve[static_cast<std::size_t>(k)]; q = Curve{}; q.a = 0.0f; q.b = Ri(2) ? 0.0f : 2.0f * U01(); ++g_side.neutral; const float now = ScoreOne(one, m, p, x, 3, 0.0f, nullptr); if (std::memcmp(&now, &was, 4) != 0) ++g_side.neutralWrong; }
}

// The order of a place he takes, under any caps: what leashFree adds to it.
void SideOrder(const Tuning& t) {
    MV::PartyPicture pic; pic.caps.strict = Ri(3) != 0; pic.caps.kite = Ri(2) == 0; pic.caps.disengage = Ri(2) == 0; pic.caps.pin = Ri(2) == 0; MV::Member m; m.id = 7; m.decides = Ri(8) != 0; if (Ri(3) == 0) m.kinds = static_cast<std::uint32_t>(Next()) & 0x3FFFu;
    MV::Assignment a; a.who = 7; a.spot = Ri(4) - 1; a.kinds = Ri(2) ? 1u << Ri(14) : static_cast<std::uint32_t>(Next()) & 0x3FFFu; a.p.x = 100.0f; a.tri = 1; const MV::MoveOrder o = MV::OrderOf(pic, m, a, t); HV(o.mode); HV(o.flags); ++g_side.orders;
    Seen("order: go there, then fight free inside a leash", (o.flags & MV::kOrderLeashFree) != 0); Seen("order: no leash", o.flags == 0 && o.mode != MV::MoveMode::Free); Seen("order: a regroup without the strict cap", !pic.caps.strict && m.decides && (a.kinds & MV::KindBit(SpotKind::Regroup)) && o.flags == 0);
}

void SidestepCase(const Tuning& a_base) {
    if (g_side.cases++ == 0) { for (const detail::Use& u : detail::SetFor(Family::Sidestep, Family::Sidestep)) { std::swap(g_h, g_side.hash); HV(u.cons); HF(u.w); std::swap(g_h, g_side.hash); } g_s1k = g_s6l ^ 0x1D8E4E27C47D124Full; std::swap(g_s, g_s1k); FullGuards(a_base); std::swap(g_s, g_s1k); }
    std::swap(g_s, g_s1k); std::swap(g_h, g_side.hash); const DecideCounts dec = g_dec;
    for (int i = 0; i < 4; ++i) SideBoard(a_base);
    SideOrder(a_base);
    g_fam = static_cast<int>(kFamilies); g_cons = static_cast<int>(kCons); g_newer = true;
    { Tuning t = a_base; for (int i = kCons0; i < static_cast<int>(kCons); ++i) if (Ri(3) == 0) t.curve[static_cast<std::size_t>(i)] = RandomCurve(); DecideCase(t); }
    g_fam = kFam0; g_cons = kCons0; g_newer = false;
    g_side.viewed += g_dec.viewed - dec.viewed; g_side.mismatch += g_dec.mismatch - dec.mismatch; g_side.refused += g_dec.refused - dec.refused; g_side.tightWrong += (g_dec.tightWrong - dec.tightWrong) + (g_dec.askWrong - dec.askWrong); g_dec = dec;
    std::swap(g_h, g_side.hash); std::swap(g_s, g_s1k);
}
void SidestepReport() {
    long unreached = 0; std::string which; for (const auto& [n, k] : g_side.rule) if (k == 0) { ++unreached; which += " | " + std::string(n); }
    const auto miss = g_side.rule.find("MISSING: a step that should have been made");
    std::fprintf(stderr, "k1 cases %ld boards %ld steps %ld scored %ld at_zero %ld orders %ld hash %016llx\n", g_side.cases, g_side.cases * 4, g_side.made, g_side.scored, g_side.score0, g_side.orders, static_cast<unsigned long long>(g_side.hash));
    std::fprintf(stderr, "k1 views cases %ld mismatches %ld small %ld refused %ld wrong %ld\n", g_side.gen[0], g_side.gen[1], g_side.gen[2], g_side.gen[3], g_side.gen[4]);
    std::fprintf(stderr, "k1 decisions cases %ld mismatches %ld refused %ld small_wrong %ld\n", g_side.viewed, g_side.mismatch, g_side.refused, g_side.tightWrong);
    std::fprintf(stderr, "k1 choice cases %ld wrong %ld\nk1 shut cases %ld wrong %ld\nk1 full_guards cases %ld wrong %ld\nk1 pass cases %ld held %ld wrong %ld\n", g_side.choice, g_side.choiceWrong, g_side.shut, g_side.shutWrong, g_side.full, g_side.fullWrong, g_side.pass, g_side.passHeld, g_side.passWrong);
    std::fprintf(stderr, "k1 neutral cases %ld wrong %ld missing %ld\n", g_side.neutral, g_side.neutralWrong, miss == g_side.rule.end() ? 0L : miss->second);
    std::fprintf(stderr, "k1 rules %zu unreached %ld%s\n", g_side.rule.size(), unreached, which.c_str());
    for (const auto& [n, k] : g_side.rule) std::fprintf(stderr, "k1   %8ld %s\n", k, std::string(n).c_str());
}
#else
void SidestepCase(const Tuning&) {}
void SidestepReport() {}
#endif
