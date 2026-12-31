// tools/gpu/dllequiv/SidestepProbe.inc -- slice K1 (kernel/KSidestep.h, movement-plan.md 3.2 and 5), included once by fuzz.cpp inside its anonymous namespace.
// No base tree has the sidestep, so none of this is in the hash that base and new are compared by: it has its own random stream and its own hash, all on stderr (plant.sh
// reads both streams). In a tree without KSidestep.h it is empty.
//   the boards   Generate with the road mostly open, over every hand, foe, friend and unread fact, on the real structs and on the views (CheckGen5a: bit for bit, at CapsFor)
//   neutral      a made step whose fact was not read is scored again with another curve for that consideration: the same bits, or `neutral wrong`
//   the decision DecideCase with the full vocabulary and the newer facts drawn: Decide, TopRanked and the kernel's entries on boards with sidesteps among everything else
//   the order    OrderRow::leashFree (KMoveTypes.h) and MoveOrder::flags, under any caps
//   the rules    every branch of the rule text, counted by what the board shows. `unreached` must be 0: a rule no board reaches is not proven by any of the above
// TO ADD a branch to KSidestep.h: a Seen line here and a row in plant.sh.
#if __has_include("iaus/kernel/KSidestep.h")
#include <map>
struct SideCounts { long cases = 0, made = 0, scored = 0, score0 = 0, neutral = 0, neutralWrong = 0, orders = 0, gen[5] = {}, viewed = 0, mismatch = 0, refused = 0, tightWrong = 0; std::uint64_t hash = 1469598103934665603ull; std::map<std::string_view, long> rule; } g_side;
std::uint64_t g_s1k = 0;
void Seen(std::string_view a_rule, bool a_yes) { g_side.rule[a_rule] += a_yes; }

void SideFoe(Combatant& f, const Combatant& self) {
    f.hpMax = Ri(20) == 0 ? (Ri(2) ? 0.0f : std::numeric_limits<float>::quiet_NaN()) : 50.0f + U01() * 400.0f; f.hp = Ri(20) == 0 ? 0.0f : 400.0f * U01();
    f.targetId = Ri(5) == 0 ? static_cast<std::uint32_t>(Ri(4)) : self.id; f.paralysed = Ri(12) == 0; f.fleeing = Ri(12) == 0; f.downed = Ri(12) == 0;
    f.x = (U01() - 0.5f) * 1600.0f; f.y = (U01() - 0.5f) * 1600.0f; f.z = 0.0f; f.dist = Ri(16) == 0 ? std::numeric_limits<float>::infinity() : Ri(3) == 0 ? U01() * 300.0f : std::hypot(f.x - self.x, f.y - self.y);
    f.rangedWeapon = Ri(4) == 0; f.caster = Ri(6) == 0; f.hitIsMagic = Ri(8) == 0; f.swinging = Ri(2) == 0; f.armor = Ri(12) == 0 ? std::numeric_limits<float>::quiet_NaN() : U01() * 1.2f;
    f.handReach = Ri(5) == 0 ? -1.0f : Ri(20) == 0 ? std::numeric_limits<float>::quiet_NaN() : U01() * 400.0f; f.closeSpeed = Ri(5) == 0 ? kInf : Ri(20) == 0 ? std::numeric_limits<float>::quiet_NaN() : (U01() - 0.25f) * 500.0f;
    if (Ri(4) != 0) { const float a = U01() * 6.2831853f; f.faceX = std::cos(a); f.faceY = std::sin(a); }
    f.sidestepMissed = static_cast<Tri>(Ri(3));
}
bool Unread(float v) { return !(v >= 0.0f) || !(v < kInf); }

void SideBoard(const Tuning& a_base) {
    Snapshot s; RandSnap4c(s); ClassGate g; RandGate4c2(g); Tuning t = a_base; RandTuning4c2(t); if (Ri(3) == 0) g = ClassGate{};   // no class at all, one board in three
    if (Ri(3) == 0) RandScalar(t.sidestepCooldownSec); if (Ri(3) == 0) t.sidestepStep = Ri(8) == 0 ? 0.0f : U01() * 300.0f;
    s.sidestepRoad = Ri(12) != 0; s.sidestepPoint = Ri(12) != 0; s.sidestepRoom = Ri(5) == 0 ? -1.0f : Ri(20) == 0 ? std::numeric_limits<float>::quiet_NaN() : Ri(8) == 0 ? 0.0f : U01() * 300.0f;
    s.guardHeld = Ri(12) == 0; s.fleeRun = Ri(12) == 0; s.self.hideRun = Ri(12) == 0; s.concealRoad = Ri(2) == 0; s.concealPoint = Ri(2) == 0;
    s.self.id = 7; s.self.x = (U01() - 0.5f) * 100.0f; s.self.y = 0.0f; s.self.hpMax = 100.0f + U01() * 300.0f; s.self.hp = s.self.hpMax * U01(); s.self.hit = Ri(5) == 0 ? 0.0f : Ri(10) == 0 ? 0.01f : U01() * 90.0f; s.self.hitIsMagic = Ri(3) == 0;
    const int hand = Ri(6); if (hand == 0) s.drawn = PostureKind::Bow; else if (hand == 1) s.drawn = PostureKind::Staff; else if (hand == 2) s.drawn = PostureKind::Melee; else if (hand == 3) s.drawn = PostureKind::None;
    if (hand >= 3 && !s.book.entries.empty()) { SpellEntry& e = s.book.entries[0]; e.form = 5; if (Ri(3)) { e.source = SpellSource::Spell; e.drop = Prune::Drop::Keep; e.nature = Prune::Nature::Offense; e.touch = Ri(6) == 0; e.selfDelivery = Ri(6) == 0; e.reach = U01() * 2500.0f; } (Ri(2) ? s.equippedSpell : s.equippedSpellOther) = 5; }
    s.foes.resize(static_cast<std::size_t>(Ri(6))); std::uint32_t id = 10; for (Combatant& f : s.foes) { SideFoe(f, s.self); f.id = id++; }
    for (Combatant& a : s.allies) { SideFoe(a, s.self); a.id = id++; if (!s.foes.empty() && Ri(2)) { a.x = s.foes[0].x + (U01() - 0.5f) * 500.0f; a.y = s.foes[0].y; } }

    const Generated real = Generate(s, g, t); std::vector<std::uint32_t> rec; Rec4c2(real, rec); HV(rec.size()); for (const std::uint32_t u : rec) HV(u);
#if defined(DLLEQ_VIEW4C2) && defined(DLLEQ_ENV5A)
    DllEquiv::ViewStore store; const MFO::Iaus::Kernel::SnapView v = store.Of(s); const MFO::Iaus::Kernel::TuningView tv = DllEquiv::ViewStore::Of(t);
    CheckGen5a(v, g, tv, real, rec, g_side.gen[0], g_side.gen[1], g_side.gen[2], g_side.gen[3], g_side.gen[4]);
#endif

    // ── what the board shows ──
    const Candidate* c = nullptr; for (const Candidate& a : real.actions) if (a.family == Family::Sidestep) c = &a;
    const auto on = [&](const Combatant& f) { return f.targetId == s.self.id && !f.paralysed && !f.fleeing && !f.downed && f.hpMax > 0.0f && f.dist < kInf; };
    const auto closes = [](const Combatant& f) { return !f.rangedWeapon && !f.caster && !f.hitIsMagic; };
    bool any = false, readable = false; for (const Combatant& f : s.foes) { any = any || on(f); readable = readable || f.hpMax > 0.0f; }
    const bool shoots = s.drawn == PostureKind::Bow || s.drawn == PostureKind::Staff, live = any && readable && !s.fleeRun, open = s.sidestepRoad && s.sidestepPoint && !s.guardHeld && !s.self.hideRun;
    const bool run = real.perFamily[static_cast<std::size_t>(Family::Disengage)] > 0; bool flee = false; for (const Candidate& a : real.actions) flee = flee || (a.family == Family::Disengage && a.f.disengageFlee);
    Seen("gate: the road is shut", live && !s.sidestepRoad && s.sidestepPoint && shoots && !run); Seen("gate: no point", live && s.sidestepRoad && !s.sidestepPoint && shoots && !run); Seen("gate: a guard is held", live && s.sidestepRoad && s.sidestepPoint && s.guardHeld && shoots && !run);
    Seen("gate: a hide run stands", live && s.sidestepRoad && s.sidestepPoint && !s.guardHeld && s.self.hideRun && shoots && !run); Seen("gate: a flee is offered", live && open && shoots && run && flee); Seen("gate: a hide run is offered", live && open && shoots && run && !flee);
    Seen("gate: hands that do not shoot", live && open && !run && !c); Seen("gate: a bow", c && s.drawn == PostureKind::Bow); Seen("gate: a staff", c && s.drawn == PostureKind::Staff);
    const auto far = [&](std::uint32_t form) { const auto* e = Reposition::ScoreableEntry(s.book, form); return e && Reposition::SpellRange(*e, s.meleeReach).minimum > 0.0f; }; const bool right = far(s.equippedSpell), other = far(s.equippedSpellOther);
    Seen("gate: a spell in the first hand", c && !shoots && right && !other); Seen("gate: a spell in the other hand", c && !shoots && !right && other); Seen("gate: a spell that wants the foe near", live && open && !run && !c && Reposition::ScoreableEntry(s.book, s.equippedSpell) && !right);
    Seen("gate: open, and nobody on him", open && shoots && !run && !s.fleeRun && readable && !any); Seen("gate: no class, and a step", c && !g.resolved);
    if (!c) { if (any && readable && open && !s.fleeRun && !run && (shoots || right || other)) Seen("MISSING: a step that should have been made", true); return; }
    ++g_side.made; const Combatant* foe = nullptr; int n = 0; for (const Combatant& f : s.foes) { if (f.id == c->target) foe = &f; n += on(f); }
    const auto other_ = [&](auto a_is) { for (const Combatant& f : s.foes) if (a_is(f)) return true; return false; };
    Seen("foe: not on him", other_([&](const Combatant& f) { return f.targetId != 7; })); Seen("foe: paralysed", other_([&](const Combatant& f) { return f.targetId == 7 && f.paralysed && !f.fleeing && !f.downed; })); Seen("foe: fleeing", other_([&](const Combatant& f) { return f.targetId == 7 && f.fleeing && !f.paralysed && !f.downed; }));
    Seen("foe: down", other_([&](const Combatant& f) { return f.targetId == 7 && f.downed && !f.paralysed && !f.fleeing; })); Seen("foe: unreadable health", other_([&](const Combatant& f) { return !(f.hpMax > 0.0f); })); Seen("foe: unreadable distance", other_([&](const Combatant& f) { return !(f.dist < kInf); }));
    Seen("foe: one that closes before a nearer one that shoots", closes(*foe) && other_([&](const Combatant& f) { return on(f) && !closes(f) && f.dist < foe->dist; })); Seen("foe: the nearer of two that close", closes(*foe) && other_([&](const Combatant& f) { return &f != foe && on(f) && closes(f); }));
    Seen("foe: the nearer of two that shoot", !closes(*foe) && n > 1); Seen("foes: one", n == 1); Seen("foes: more", n > 1);
    const Facts& f = c->f; const float reach = foe->handReach, speed = foe->closeSpeed;
    Seen("strike: it shoots", !closes(*foe)); Seen("strike: reach not read", closes(*foe) && Unread(reach)); const bool blade = closes(*foe) && !Unread(reach), away = blade && foe->dist > reach;
    Seen("strike: in reach", blade && !away); Seen("strike: in reach, pace not read", blade && !away && !(std::fabs(speed) < kInf)); Seen("strike: pace not read", away && !(std::fabs(speed) < kInf)); Seen("strike: not coming", away && speed <= 0.0f); Seen("strike: coming, not soon", away && speed > 0.0f && speed < kInf && f.sidestepStrikeSec == Sidestep::kStrikeFarSec);
    Seen("strike: soon", away && f.sidestepStrikeSec > 0.0f && f.sidestepStrikeSec < Sidestep::kStrikeFarSec);
    const float strike = Estimate::StrikeDistance(s); const bool in = foe->swinging && foe->dist <= strike, face = foe->faceX != 0.0f || foe->faceY != 0.0f;
    Seen("swing: none", !foe->swinging); Seen("swing: too far", foe->swinging && !in); Seen("swing: its back to him", in && face && !f.foeSwinging); Seen("swing: facing him", in && face && f.foeSwinging); Seen("swing: facing not read", in && !face && f.foeSwinging);
    Seen("shots: his hit not read", s.self.hit == 0.0f); Seen("shots: no health left", foe->hp == 0.0f); Seen("shots: armor", s.self.hit > 0.0f && !s.self.hitIsMagic && foe->armor > 0.0f && f.sidestepShots > 0.0f); Seen("shots: armor not read", s.self.hit > 0.0f && !s.self.hitIsMagic && !(foe->armor >= 0.0f)); Seen("shots: a spell", s.self.hitIsMagic && f.sidestepShots > 0.0f);
    Seen("shots: many", f.sidestepShots == Sidestep::kShotsMany); Seen("shots: counted", f.sidestepShots > 0.0f && f.sidestepShots < Sidestep::kShotsMany);
    const auto pal = [&](auto a_is) { for (const Combatant& a : s.allies) if (a_is(a, Estimate::Apart(a, *foe) <= strike)) return true; return false; }; const auto ok = [&](const Combatant& a) { return a.hpMax > 0.0f && !a.downed && !a.paralysed && closes(a); };
    Seen("friend: nobody", s.allies.empty()); Seen("friend: near", f.sidestepFriend); Seen("friend: too far", pal([&](const Combatant& a, bool near) { return ok(a) && !near; })); Seen("friend: down", pal([&](const Combatant& a, bool near) { return near && a.downed && !a.paralysed; })); Seen("friend: paralysed", pal([&](const Combatant& a, bool near) { return near && a.paralysed && !a.downed; }));
    Seen("friend: shoots", pal([&](const Combatant& a, bool near) { return near && !closes(a); })); Seen("friend: unreadable", pal([&](const Combatant& a, bool near) { return near && !(a.hpMax > 0.0f); }));
    Seen("room: not read", Unread(s.sidestepRoom)); Seen("room: none", f.sidestepRoom == 0.0f); Seen("room: a share", f.sidestepRoom > 0.0f && f.sidestepRoom < 1.0f); Seen("room: all of it", f.sidestepRoom == 1.0f);
    Seen("missed: yes", f.sidestepMissed == Tri::Yes); Seen("missed: no", f.sidestepMissed == Tri::No); Seen("missed: not known", f.sidestepMissed == Tri::Unknown); Seen("cooldown: none", f.hardCooldownSec == 0.0f); Seen("cooldown: its own", f.hardCooldownSec > 0.0f);

    // ── its score ──
    for (int i = kCons0; i < static_cast<int>(kCons); ++i) if (Ri(3) == 0) t.curve[static_cast<std::size_t>(i)] = RandomCurve();
    Candidate one = *c; if (Ri(6) == 0) one.f.hardCooldownLeft = 1.0f; Mind m; Profile p; if (Ri(6) == 0) p.family[static_cast<std::size_t>(Family::Sidestep)] = Ri(2) ? 0.0f : U01() * 2.0f; if (Ri(3) == 0) p.weights.push_back({ Family::Sidestep, static_cast<Cons>(kCons0 + Ri(static_cast<int>(kCons) - kCons0)), U01() * 3.0f });
    std::vector<Term> terms; Cons veto = Cons::kCount; const float was = ScoreOne(one, m, p, t, 3, 0.0f, &terms, &veto); HF(was); HV(Plain(veto)); for (const Term& x : terms) { HV(x.cons); HF(x.x); HF(x.raw); HF(x.w); HF(x.s); HF(x.comp); }
    ++g_side.scored; g_side.score0 += was == 0.0f; Seen("score: the cooldown vetoes", veto == Cons::CooldownHard); Seen("score: the time to the strike vetoes", veto == Cons::SidestepStrike); Seen("score: the room vetoes", veto == Cons::SidestepRoom); Seen("score: a class refuses it", veto == Cons::kCount && was == 0.0f); Seen("score: worth a step", was > 0.0f);
    const std::pair<Cons, bool> unread[] = { { Cons::SidestepStrike, !closes(*foe) || Unread(reach) || (away && !(std::fabs(speed) < kInf)) }, { Cons::SidestepRoom, Unread(s.sidestepRoom) }, { Cons::SidestepShot, s.self.hit == 0.0f }, { Cons::SidestepSwing, !foe->swinging }, { Cons::SidestepMissed, foe->sidestepMissed == Tri::Unknown } };
    for (const auto& [k, off] : unread) if (off) { Tuning x = t; Curve& q = x.curve[static_cast<std::size_t>(k)]; q = Curve{}; q.a = 0.0f; q.b = Ri(2) ? 0.0f : 2.0f * U01(); ++g_side.neutral; const float now = ScoreOne(one, m, p, x, 3, 0.0f, nullptr); if (std::memcmp(&now, &was, 4) != 0) ++g_side.neutralWrong; }
}

// The order of a place he takes, under any caps: what leashFree adds to it.
void SideOrder(const Tuning& t) {
    MV::PartyPicture pic; pic.caps.strict = Ri(3) != 0; pic.caps.kite = Ri(2) == 0; pic.caps.disengage = Ri(2) == 0; pic.caps.pin = Ri(2) == 0; MV::Member m; m.id = 7; m.decides = Ri(8) != 0; if (Ri(3) == 0) m.kinds = static_cast<std::uint32_t>(Next()) & 0x3FFFu;
    MV::Assignment a; a.who = 7; a.spot = Ri(4) - 1; a.kinds = Ri(2) ? 1u << Ri(14) : static_cast<std::uint32_t>(Next()) & 0x3FFFu; a.p.x = 100.0f; a.tri = 1; const MV::MoveOrder o = MV::OrderOf(pic, m, a, t); HV(o.mode); HV(o.flags); ++g_side.orders;
    Seen("order: go there, then fight free inside a leash", (o.flags & MV::kOrderLeashFree) != 0); Seen("order: no leash", o.flags == 0 && o.mode != MV::MoveMode::Free); Seen("order: a regroup without the strict cap", !pic.caps.strict && m.decides && (a.kinds & MV::KindBit(SpotKind::Regroup)) && o.flags == 0);
}

void SidestepCase(const Tuning& a_base) {
    if (g_side.cases++ == 0) { for (const detail::Use& u : detail::SetFor(Family::Sidestep, Family::Sidestep)) { std::swap(g_h, g_side.hash); HV(u.cons); HF(u.w); std::swap(g_h, g_side.hash); } g_s1k = g_s6l ^ 0x1D8E4E27C47D124Full; }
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
    std::fprintf(stderr, "k1 neutral cases %ld wrong %ld missing %ld\n", g_side.neutral, g_side.neutralWrong, miss == g_side.rule.end() ? 0L : miss->second);
    std::fprintf(stderr, "k1 rules %zu unreached %ld%s\n", g_side.rule.size(), unreached, which.c_str());
    for (const auto& [n, k] : g_side.rule) std::fprintf(stderr, "k1   %8ld %s\n", k, std::string(n).c_str());
}
#else
void SidestepCase(const Tuning&) {}
void SidestepReport() {}
#endif
