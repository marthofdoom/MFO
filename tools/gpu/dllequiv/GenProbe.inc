// tools/gpu/dllequiv/GenProbe.inc -- GPU slice G5a's last commit (MFO-B1011..B1014), included once by fuzz.cpp inside its anonymous namespace.
// Board5a: Generate over boards as large as twice the largest an E1 job shows (measured over g4c2.sh's 23 jobs: kBig* below), and the G4c2 review's
// three boards by name. Its answers go into the hash (base vs new). In a G5a tree CheckGen5a runs the same board on the views into a GeneratedK carved at
// Kernel::CapsFor(GenShapeOf(board)), twice into the same object, and into ones that are too small.
struct GenCounts { long boards = 0, named = 0, namedWrong = 0, capped = 0, refused = 0, scratch = 0; double fullest = 0.0; long termWrong = 0, full[8] = {}; long maxActions = 0, maxMove = 0; } g_gen5a;
constexpr int kBigFoes = 24, kBigAllies = 16, kBigBook = 264, kUsualBook = 64;   // measured 12 foes, 3 allies (16 is MFO-B1014's), 132 book entries (475 actions)

#if defined(DLLEQ_VIEW4C2) && defined(DLLEQ_ENV5A)
MFO::Iaus::Kernel::GeneratedK CarveGen(std::vector<double>& a_mem, const MFO::Iaus::Kernel::GenCaps& a_caps) {
    MFO::Kern::Carver need{}; (void)MFO::Iaus::Kernel::CarveGenerated(need, a_caps);
    a_mem.assign(need.used / sizeof(double) + 4, -7.5);   // never zeroed memory
    MFO::Kern::Carver c{ reinterpret_cast<unsigned char*>((reinterpret_cast<std::uintptr_t>(a_mem.data()) + 15) / 16 * 16), need.used };
    return MFO::Iaus::Kernel::CarveGenerated(c, a_caps);
}
void CheckGen5a(const MFO::Iaus::Kernel::SnapView& v, const ClassGate& g, const MFO::Iaus::Kernel::TuningView& tv, const Generated& real, const std::vector<std::uint32_t>& rec,
                long& a_viewCases, long& a_viewMismatch, long& a_overCases, long& a_overHit, long& a_overWrong) {
    namespace KN = MFO::Iaus::Kernel;
    static std::vector<double> mem;
    {   // every generator inside its own term (CapsFor's sum could hide a short one behind another's slack)
        const KN::GenTerms m = KN::GenTermsOf(KN::GenShapeOf(v)); const auto n = [&](std::initializer_list<Family> l) { int k = 0; for (const Family f : l) k += real.perFamily[static_cast<std::size_t>(f)]; return k; };
        int newer = 0; for (std::size_t f = kFam0; f < kFamilies; ++f) newer += real.perFamily[f];   // K1: the sidestep, in the guards' term
        using enum Family; int casts = static_cast<int>(real.actions.size());
        const int got[7] = { n({ Attack, PowerAttack, Taunt, Retreat }), n({ Sneak, Step }), n({ Regroup }), n({ GiveGround, Disengage, BackOff, Block, Bash }) + newer, n({ Decast }),
                             n({ DrinkHealth, DrinkStamina, DrinkMagicka }), n({ DrinkBuff }) }, room[7] = { m.swings, m.holds, m.regroups, m.guards, m.decasts, m.drinks, m.buffs };
        for (int i = 0; i < 7; ++i) { casts -= got[i]; if (got[i] > room[i]) ++g_gen5a.termWrong; if (got[i] == room[i] && room[i] > 0) ++g_gen5a.full[i]; }
        if (casts > m.casts) ++g_gen5a.termWrong; if (casts == m.casts && casts > 0) ++g_gen5a.full[7];
    }
    const KN::GenCaps caps = KN::CapsFor(KN::Merge(KN::GenShapeOf(v), KN::GenShape{}));
    {   // at the stated capacity: whole, the DLL's record, and the same again into the same object (TryGenerate resets it)
        KN::GeneratedK big = CarveGen(mem, caps); std::vector<std::uint32_t> one, two;
        const bool ok = GenK::TryGenerate(v, g, tv, big); Rec4c2(big, one);
        const bool again = GenK::TryGenerate(v, g, tv, big); Rec4c2(big, two);
        ++a_viewCases; ++g_gen5a.capped; if (!ok || !again) ++g_gen5a.refused; if (one != rec || two != rec) ++a_viewMismatch;
        if (caps.actions > 0) g_gen5a.fullest = std::max(g_gen5a.fullest, static_cast<double>(big.actions.count) / caps.actions);
    }
    {   // small lists: false exactly when one outgrew its room, and every list the full output's prefix. Then true again on the same object with room
        KN::GenCaps c = caps; const std::size_t kA = 3, kM = 1, kX = 1; c.actions = 3; c.moveOnly = 1; c.pairs = 1;
        KN::GeneratedK small = CarveGen(mem, c); const bool ok = GenK::TryGenerate(v, g, tv, small);
        const bool want = real.actions.size() > kA || real.moveOnly.size() > kM || real.moveOnlySight.size() > kM || real.fireBlocked.size() > kX || real.areaBlocked.size() > kX || real.capQueued.size() > kX;
        std::vector<std::uint32_t> a, b; Rec4c2(real, a, kA, ~std::size_t{}, kM, kX); Rec4c2(small, b, kA, ~std::size_t{}, kM, kX);
        ++a_overCases; if (want) ++a_overHit; if (ok == want || a != b) ++a_overWrong;
    }
    {   // a scratch list too small (the foes' five, or the party's): refused, or the same record. More readable foes than room is always refused
        KN::GenCaps c = caps; if (Rk(2)) c.foes /= 2; else c.party = 1;
        KN::GeneratedK less = CarveGen(mem, c); const bool ok = GenK::TryGenerate(v, g, tv, less); std::vector<std::uint32_t> a; Rec4c2(less, a);
        ++a_overCases; if (!ok) { ++a_overHit; ++g_gen5a.scratch; } if (ok && (a != rec || real.foesSeen > static_cast<std::size_t>(c.foes))) ++a_overWrong;
    }
}
#endif

// `want` = { actions, moveOnly } of a named board, -1 = random
void RunBoard(const Snapshot& s, const ClassGate& g, const Tuning& tn, long a_wantA, long a_wantM, [[maybe_unused]] long* a_c) {
    const Generated real = Generate(s, g, tn); std::vector<std::uint32_t> rec; Rec4c2(real, rec);
    HV(rec.size()); for (const std::uint32_t u : rec) HV(u);
    ++g_gen5a.boards; g_gen5a.maxActions = std::max(g_gen5a.maxActions, static_cast<long>(real.actions.size())); g_gen5a.maxMove = std::max(g_gen5a.maxMove, static_cast<long>(real.moveOnly.size()));
    if (a_wantA >= 0) { ++g_gen5a.named; if (static_cast<long>(real.actions.size()) != a_wantA || static_cast<long>(real.moveOnly.size()) != a_wantM) ++g_gen5a.namedWrong; }
#if defined(DLLEQ_VIEW4C2) && defined(DLLEQ_ENV5A)
    DllEquiv::ViewStore store; const MFO::Iaus::Kernel::SnapView v = store.Of(s); const MFO::Iaus::Kernel::TuningView tv = DllEquiv::ViewStore::Of(tn);
    CheckGen5a(v, g, tv, real, rec, a_c[0], a_c[1], a_c[2], a_c[3], a_c[4]);
#endif
}
// The review's board: 5 foes, 3 hurt allies out of reach, 3 heals, n offense spells (review-gpu-g4c2.md F1).
void NamedBoard(const Tuning& a_t, int a_spells, long a_wantA, long a_wantM, long* a_c) {
    Snapshot s; s.hasBook = true; s.moveAsk = true; s.self.id = 1; s.self.level = 20; s.self.hp = s.self.hpMax = 300.0f; s.self.sp = s.self.spMax = 200.0f; s.self.mp = s.self.mpMax = 1000.0f;
    for (int i = 0; i < 5; ++i) { Combatant f; f.id = static_cast<std::uint32_t>(10 + i); f.level = 20; f.hp = f.hpMax = 200.0f; f.dist = 400.0f; f.x = 400.0f; f.y = static_cast<float>(i) * 300.0f; s.foes.push_back(f); }
    for (int i = 0; i < 3; ++i) { Combatant a; a.id = static_cast<std::uint32_t>(20 + i); a.level = 20; a.hp = 50.0f; a.hpMax = 300.0f; a.dist = 3000.0f; a.x = -3000.0f; a.y = static_cast<float>(i) * 100.0f; s.allies.push_back(a); }
    for (int i = 0; i < a_spells + 3; ++i) { SpellEntry e; e.form = static_cast<std::uint32_t>(100 + i); e.source = SpellSource::Spell; e.drop = Prune::Drop::Keep; e.cost = 10.0f; e.onClass = true;
        e.nature = i < a_spells ? Prune::Nature::Offense : Prune::Nature::Heal; e.reach = i < a_spells ? 2000.0f : 500.0f; s.book.entries.push_back(e); }
    RunBoard(s, ClassGate{}, a_t, a_wantA, a_wantM, a_c);
}
void Board5a(const Tuning& a_base, long* a_c) {
    Snapshot s; RandSnap4c(s); ClassGate g; RandGate4c2(g); Tuning tn = a_base; RandTuning4c2(tn);
    s.hasBook = true; s.self.hpMax = 100.0f + U01() * 400.0f; s.self.hp = s.self.hpMax * (0.2f + 0.8f * U01()); s.self.mpMax = 5000.0f; s.self.mp = 5000.0f; s.handBusyLeft = s.handBusyRight = false; s.guardHeld = Ri(8) == 0; s.fleeRun = Ri(8) == 0; s.moveAsk = Ri(3) != 0;
    s.foes.resize(static_cast<std::size_t>(Ri(kBigFoes + 1))); int id = 10;
    for (Combatant& f : s.foes) { RandActor4c(f); f.id = static_cast<std::uint32_t>(id++); f.hpMax = 50.0f + U01() * 400.0f; f.hp = f.hpMax * U01(); if (Ri(3) == 0) f.targetId = s.self.id; if (Ri(4) != 0) f.noApproach = false; }
    s.allies.resize(static_cast<std::size_t>(Ri(kBigAllies + 1)));
    for (Combatant& a : s.allies) { RandActor4c(a); a.id = static_cast<std::uint32_t>(id++); a.hpMax = 50.0f + U01() * 400.0f; a.hp = a.hpMax * U01(); }
    s.book.entries.resize(static_cast<std::size_t>(Ri((Ri(16) == 0 ? kBigBook : kUsualBook) + 1)));   // a full-size book one board in sixteen (time)
    const int heavy = Ri(4);   // 0 a mixed book, 1 all strikes, 2 all heals, 3 all buffs
    for (SpellEntry& e : s.book.entries) { RandSpell4c(e); if (Ri(5) != 0) { e.source = SpellSource::Spell; e.drop = Prune::Drop::Keep; e.cost = U01() * 20.0f; e.twoHanded = false; e.undeadOnly = false; e.onClass = true; e.selfDelivery = Ri(4) == 0;
        if (heavy) e.nature = heavy == 1 ? (Ri(2) ? Prune::Nature::Offense : Prune::Nature::Control) : heavy == 2 ? Prune::Nature::Heal : Prune::Nature::Buff; } }
    if (Ri(2) == 0) { g = ClassGate{}; g.powerAttack = g.block = g.taunt = g.disengage = true; }
    RunBoard(s, g, tn, -1, -1, a_c);
}
