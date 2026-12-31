// tools/gpu/dllequiv/fuzz.cpp -- GPU slice G3's DLL equivalence check (tools/gpu/accept/g3.sh step dllequiv). The SAME source is built with the
// DLL's compiler (MSVC cl, msvc-wine, the DLL's Release flags, static CRT so the libm is Microsoft's, not Wine's) against the base tree and
// against the branch, run on the same seeded random inputs, and the two outputs must be identical: every bit of Decide's Decision, of
// ScoreOne's score / veto / focus / explain terms, of DecidePosture, of both TopRanked forms, of Eval on random curves and of SharpPick / Unit;
// G4 adds detail::SetFor over every (family, scrollOf), Prune::TopFoes / FoeRelevance / SafeRatio / Finite, and draws every ScoreTuning member.
// G4b adds every Estimate:: and Disengage:: function over random Snapshots (Probe) and the ClassGate layout; in a tree with the snapshot views
// (kernel/KSnap.h) the same Probe runs on the views built from each Snapshot (ViewOf.h) and must give the same bits (stderr: view ... mismatches 0).
// G4c1 adds Generate's callees (Reposition, AreaCensus, the spell-worth reader and its terms, the light readers, FxReplaces / FxAllReplaced,
// PerkSpellEdge, BuffTypeOpen, KitBuffOf, the worth and buff readers, CentreReach) over a richer random Snapshot (Probe4c: every contracted scalar,
// the kit, the perk read, the area actors, random WorthTable / SpellWorth through their by-name surfaces); in a G4c1 tree Probe4c runs on the views
// too (stderr: view4c ... mismatches 0).
// G4c2 adds Generate ITSELF (kernel/KGenerate.h GenK::GenerateInto in a G4c2 tree): every member of its output, every candidate in order (the
// core, every fact member by member, both names), over Probe4c's random Snapshot, a random ClassGate and a random Tuning (every scalar Generate
// reads, the WorthTable and the SpellWorth). In a G4c2 tree the same Generate runs on the views (SnapView, TuningView) into a GeneratedK and must
// give the same record (stderr: view4c2 ... mismatches 0), and into a deliberately small GeneratedK whose TryGenerate must be false exactly when
// a list outgrew it, with every list the full output's prefix (stderr: overflow4c2 ... wrong 0). G5a: the first one is sized by Kernel::CapsFor for that
// board (a refusal there is a mismatch), and Board5a adds boards of the largest book and party any E1 job shows x 2, most of its options open, and the
// G4c2 review's three boards by name (stderr: caps5a ... refused 0, with the fullest list's share of its capacity).
// G5a adds the environment queries (iaus/EnvQuery.h: point location, the straight walk, rays, the route search) over random small meshes: EnvProbe.inc
// (stderr: view5a, overflow5a, caps5a, list5a, and in the g++ build sorttie: no comparator may leave two different rows equal).
// G6n adds the decision's own boards (lights, long boards, a mind that fires, the ask list): DecideProbe.inc (stderr: view6n, overflow6n, ask6n); there and on
// main's boards the kernel's entries (kernel/KDecide.h) run beside the host's.
// It uses only the public iaus/Core.h API (+ Iaus_internal.h's SetFor and Prune.h, G4), whose signatures G3 / G4 left unchanged, so one
// source compiles against both trees (g4.sh: G4 and its base). tools/gpu/dllequiv/plant.sh proves the fuzz sees a defect in every moved
// function. fill.inc (gen_fill.py) is the random fill of Facts, generated from each tree's own declaration (the signature line proves the two fills are the same).
// G5b adds the movement pass's pure half (iaus/Spots.h, EnvTrust.h, Light.h's field and detection formula, MoveOrder.h's rows): SpotProbe.inc (stderr: view5b,
// overflow5b, list5b).
// G5c adds the movement pass itself, whole windows (iaus/MovePass.h): MoveProbe.inc (stderr: view5c, overflow5c, list5c).
// K1 adds the sidestep (kernel/KSidestep.h), which no base tree has: SidestepProbe.inc, all of it on stderr (k1: its own hash, the views, the rules its boards reached).
//   fuzz <cases> <seed>   prints one line per 1000 cases (the running FNV-1a hash) and a last "total" line
#include "iaus/Core.h"
#include "iaus/Iaus_internal.h"   // detail::SetFor (G4)
#include "iaus/Prune.h"           // Prune::TopFoes, FoeRelevance, SafeRatio, Finite (G4)
#include "iaus/Disengage.h"       // G4b: Disengage:: (kernel/KDisengage.h in a G4b tree)
#include "iaus/MoveOrder.h"       // G5b: Spots.h, PartyPicture.h, EnvTrust.h, Light.h with it
#include "iaus/MovePass.h"        // G5c
#include "iaus/Estimate.h"        // G4b: Estimate:: (kernel/KEstimate.h in a G4b tree)
#include "iaus/Generate.h"        // G4c2: Generate (kernel/KGenerate.h in a G4c2 tree)
#include "iaus/EnvQuery.h"        // G5a: kernel/KEnvQuery.h, KPath.h
#if __has_include("iaus/kernel/KPath.h")
#include "iaus/kernel/KPath.h"
#endif
#include "iaus/Snapshot.h"
#include "iaus/AreaCensus.h"       // G4c1: kernel/KAreaCensus.h in a G4c1 tree
#include "iaus/ConsumableWorth.h"   // G4c1: kernel/KWorth.h
#include "iaus/Light.h"            // G4c1: kernel/KLight.h
#include "iaus/PotionBuff.h"       // G4c1: kernel/KBuff.h
#include "iaus/ReachBook.h"        // G4c1: kernel/KReach.h
#include "iaus/Reposition.h"       // G4c1: kernel/KReposition.h
#include "iaus/SpellWorth.h"       // G4c1: kernel/KSpellWorth.h
#if __has_include("iaus/kernel/KSnap.h")
#define DLLEQ_VIEW 1                 // a G4b tree: the snapshot views exist; check them against the real structs (stderr, never the hash)
#include "ViewOf.h"
#endif
#include "MoveTwin.h"            // G5c: a picture word by word, in any tree. In a G5c tree the kernel job too

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

using namespace MFO::Iaus;

namespace {
    // THE OLD VOCABULARY (K1): the families and considerations every tree this check compares has. All boards but SidestepProbe.inc's draw from it, so the random stream and
    // the hash of a tree with newer ones is the base tree's. kCount itself is hashed as 0xFE: its number is not the same in two trees.
    // TO ADD a family or a consideration: nothing here. Its own boards draw from g_fam / g_cons = the tree's full count, on their own stream and hash.
    constexpr int kFam0 = static_cast<int>(Family::Decast) + 1, kCons0 = static_cast<int>(Cons::HoldKept) + 1;
    int g_fam = kFam0, g_cons = kCons0;
    bool g_newer = false;      // FillFacts draws the newer facts too
    int Ri(int n);
    Family FamAt(int i) { return i < g_fam ? static_cast<Family>(i) : static_cast<Family>(static_cast<int>(Family::kCount) + i - g_fam); }   // past the last: kCount, and out of range
    Family RandFam() { return static_cast<Family>(Ri(g_fam)); }
    Cons RandCons() { return static_cast<Cons>(Ri(g_cons)); }
    Family Plain(Family f) { return f == Family::kCount ? static_cast<Family>(0xFE) : f; }
    Cons Plain(Cons c) { return c == Cons::kCount ? static_cast<Cons>(0xFE) : c; }
    constexpr bool OldMember(std::string_view n) {   // a contracted member the base trees have (kernel/KSnap.h X-lists); a newer one keeps its default on every older board
        for (const std::string_view x : { "closeSpeed", "handReach", "faceX", "faceY", "sidestepMissed", "sidestepRoad", "sidestepPoint", "sidestepRoom", "shotHitSec", "followDeg", "blowHitSec", "noticed", "concealReady" }) if (n == x) return false;
        return true;
    }
    std::uint64_t g_s = 0;
    std::uint64_t g_s4b = 0;   // G4b's own stream (see the G4b block)
    std::uint64_t g_s4c = 0;   // G4c1's own stream (see the G4c1 block)
    std::uint64_t g_s4d = 0;   // G4c2's own stream (see the G4c2 block)
    std::uint64_t g_s5a = 0;   // G5a's own streams (EnvProbe.inc, GenProbe.inc)
    std::uint64_t g_s5b = 0;
    std::uint64_t g_s6n = 0;   // G6n's own streams (DecideProbe.inc, LearnProbe.inc)
    std::uint64_t g_s6l = 0;
    long g_sortTies = 0;       // G5a: rows a kernel sort could not tell apart that are not the same bytes (kernel/KList.h MFO_SORT_CHECK)
    long g_sortNaN = 0;
    std::uint64_t Next() {
        std::uint64_t z = (g_s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    int Ri(int n) { return static_cast<int>(Next() % static_cast<std::uint64_t>(n)); }
    float U01() { return static_cast<float>(Next() >> 40) * (1.0f / 16777216.0f); }
    // a fact: mostly 0..1.5, plus the sentinels and the edges the scorer branches on
    float RF() {
        switch (Ri(20)) {
        case 0: return -1.0f;
        case 1: return 0.0f;
        case 2: return 1.0f;
        case 3: return Ri(100) == 0 ? std::numeric_limits<float>::infinity() : 0.5f;
        case 4: return U01() * 3000.0f;
        case 5: return -U01();
        case 6: return U01() * 20.0f;
        default: return U01() * 1.5f;
        }
    }
    float RFT() { return Ri(3) == 0 ? std::numeric_limits<float>::infinity() : U01() * 15.0f; }   // a time to live, a distance
    void FillFacts(Facts& f) {
#include "fill.inc"
        if (!g_newer) return;
#include "fill_new.inc"
    }
    Curve RandomCurve() {
        Curve c;
        c.kind = static_cast<CurveKind>(Ri(6));
        c.a = (U01() - 0.3f) * 12.0f;
        c.b = U01() * 1.5f;
        if (c.kind == CurveKind::Bin) { c.a = U01(); c.b = 1.0f + U01(); }
        if (c.kind == CurveKind::Pow || c.kind == CurveKind::Inv) c.a = 0.2f + U01() * 3.0f;
        c.floor = Ri(3) == 0 ? U01() * 0.3f : 0.0f;
        if (Ri(4) == 0) c.zeroAbove = 0.5f + U01() * 2.0f;
        if (Ri(4) == 0) c.zeroBelow = -0.5f + U01();
        c.np = static_cast<std::uint8_t>(c.kind == CurveKind::Piece ? Ri(7) : 0);
        float x = -0.2f;
        for (int i = 0; i < c.np; ++i) { x += (Ri(8) == 0 ? 0.0f : 0.05f + U01() * 0.4f); c.px[i] = x; c.py[i] = U01() * 1.2f; }
        return c;
    }
    std::uint64_t g_h = 1469598103934665603ull;
    void H(const void* p, std::size_t n) { const auto* b = static_cast<const unsigned char*>(p); for (std::size_t i = 0; i < n; ++i) { g_h ^= b[i]; g_h *= 1099511628211ull; } }
    template <class T> void HV(const T& v) { H(&v, sizeof v); }
    void HF(float v) { std::uint32_t u; std::memcpy(&u, &v, 4); HV(u); }
    void HR(const RankedAction& r) {
        HV(Plain(r.family)); HV(r.scrollOf); HV(r.form); HV(r.target); HF(r.score); HF(r.reach); HV(r.melee); HV(r.sight); HV(r.moveOnly);
    }
    // ── G4b: the estimates and the flee questions over a random Snapshot ──────────────────────────────────────────────────────────────────
    // Probe asks every Estimate:: / Disengage:: question that reads an actor, a spell or the snapshot, and records each answer's bits. It is a
    // template so the SAME probe runs on the DLL's Snapshot (the hash, base vs new) and, in a tree that has them, on the views built from it
    // (kernel/KSnap.h, ViewOf.h): the two records must be equal bit for bit.
    struct ProbeIn { int pick[3][6]; float area[6]; float hpPct; std::uint32_t allyId; };
    template <class S, class C, class G>
    void Probe(const S& s, const G& g, const ProbeIn& x, std::vector<std::uint32_t>& out) {
        const auto F = [&](float v) { std::uint32_t u; std::memcpy(&u, &v, 4); out.push_back(u); };
        const auto B = [&](bool b) { out.push_back(b ? 1u : 0u); };
        std::vector<const C*> who, foes, all;
        who.push_back(&s.self);
        for (const C& a : s.allies) who.push_back(&a);
        for (const C& f : s.foes) foes.push_back(&f);
        all = who; all.insert(all.end(), foes.begin(), foes.end());
        F(Estimate::StrikeDistance(s));
        for (const C* w : who) { F(Estimate::ThreatOn(s, *w)); F(Estimate::IncomingOn(s, *w)); F(Estimate::HitsToDown(w->hp, *w)); }
        for (const C* f : foes) {
            B(Estimate::MustClose(*f)); B(Disengage::FoeHasFound(*f));
            for (const C* w : who) { F(Estimate::Dps(*f, *w)); F(Estimate::Apart(*f, *w)); F(Estimate::Dps(*w, *f)); }
        }
        for (int k = 0; k < 6; ++k) {
            const C& p = *all[static_cast<std::size_t>(x.pick[0][k]) % all.size()];
            const C& a = *all[static_cast<std::size_t>(x.pick[1][k]) % all.size()];
            const C& b = *all[static_cast<std::size_t>(x.pick[2][k]) % all.size()];
            F(Estimate::SegmentDist(p, a, b)); B(Estimate::InLineOfFire(a, b, p, x.area[k]));
        }
        for (const auto& e : s.book.entries) {
            out.push_back(static_cast<std::uint32_t>(Estimate::PrimaryResistAv(e))); F(e.FoeUnits()); B(e.AllyRoadTo(x.allyId));
            for (const C* f : foes) F(Estimate::SpellOn(e, *f));
            F(Estimate::SpellOn(e, s.self));
        }
        B(Disengage::Found(s)); F(Disengage::DetectShare(s)); B(Disengage::Threatened(s)); B(Disengage::FleeWanted(g, x.hpPct, s));
    }
    // a value an estimate reads: mostly ordinary, plus 0, negatives, NaN and inf (every guard of the moved bodies)
    float RE(float a_scale) {
        switch (Ri(16)) {
        case 0: return 0.0f;
        case 1: return -U01() * a_scale;
        case 2: return std::numeric_limits<float>::quiet_NaN();
        case 3: return std::numeric_limits<float>::infinity();
        case 4: return -0.0f;
        default: return U01() * a_scale;
        }
    }
    void RandActor(Combatant& c) {
        c.id = static_cast<std::uint32_t>(Ri(7));
        c.targetId = static_cast<std::uint32_t>(Ri(7));
        c.paralysed = Ri(6) == 0; c.fleeing = Ri(6) == 0; c.rangedWeapon = Ri(4) == 0; c.caster = Ri(4) == 0; c.hitIsMagic = Ri(4) == 0;
        c.detectsMe = static_cast<Tri>(Ri(3));
        c.level = Ri(60);
        c.hp = RE(300.0f); c.hit = RE(60.0f); c.hitsPerSec = RE(2.0f); c.armor = RE(1.4f); c.magicResist = RE(140.0f);
        c.lossPerSec = RE(40.0f); c.grossPerSec = RE(40.0f); c.maxHit = RE(150.0f);
        const int pk = Ri(10);   // positions: spread, close, the same point, a degenerate segment
        c.x = pk == 0 ? 0.0f : (U01() - 0.5f) * (pk < 4 ? 400.0f : 4000.0f); c.y = pk == 0 ? 0.0f : (U01() - 0.5f) * 4000.0f; c.z = pk == 0 ? 0.0f : (U01() - 0.5f) * 200.0f;
        if (Ri(40) == 0) c.x = std::numeric_limits<float>::infinity();
        if (Ri(40) == 0) c.y = std::numeric_limits<float>::quiet_NaN();
        c.resists.clear();
        for (int i = Ri(4); i > 0; --i) {
            const int avs[] = { 40, 44, 41, 42, 43, 45 };
            c.resists.emplace_back(avs[Ri(6)], Ri(8) == 0 ? (Ri(2) ? 100.0f : std::numeric_limits<float>::quiet_NaN()) : (U01() - 0.2f) * 120.0f);
        }
    }
    void RandSpell(SpellEntry& e) {
        e.measured = Ri(4) != 0; e.damage = RE(120.0f); e.poisonType = Ri(4) == 0;
        const int avs[] = { -1, 40, 44, 41, 42, 43 };
        e.resistAv = avs[Ri(6)];
        e.levelCap = Ri(3) == 0 ? static_cast<float>(Ri(40)) : RE(40.0f);
        e.areaUnits = RE(400.0f); e.blastFoeUnits = RE(300.0f); e.selfDelivery = Ri(2) == 0;
        e.allyRoad = Ri(4) == 0; e.allyRoadOn.clear();
        for (int i = Ri(3); i > 0; --i) e.allyRoadOn.push_back(static_cast<std::uint32_t>(Ri(7)));
    }
    // ── G4c1: Generate's callees over a random Snapshot (Reposition, AreaCensus, the spell-worth reader, the light readers, KSnap section 4) ──
    // Every contracted scalar of an actor, a spell and the snapshot is drawn through the X-lists (kernel/KSnap.h, the same in both trees: G4c1
    // adds lists, it changes none), then the G4b fills set the ids, positions and reads that need their own ranges; the kit and the perk read
    // (no X-list in the base tree) are drawn member by member. Probe4c is a template so the SAME probe runs on the DLL's Snapshot (the hash) and,
    // in a G4c1 tree, on the views built from it (the record must be equal bit for bit).
    template <class T>
    void RandScalar(T& v) {
        if constexpr (std::is_same_v<T, bool>) v = Ri(2) == 0;
        else if constexpr (std::is_floating_point_v<T>) {
            const T d = v;
            switch (Ri(12)) {
            case 0: v = T(0); break;
            case 1: v = -static_cast<T>(U01() * 100.0f); break;
            case 2: v = std::numeric_limits<T>::quiet_NaN(); break;
            case 3: v = std::numeric_limits<T>::infinity(); break;
            case 4: break;   // the default
            case 5: v = static_cast<T>(U01()); break;
            case 6: v = d * static_cast<T>(0.5f + U01()); break;
            case 7: v = static_cast<T>(U01() * 5000.0f); break;
            default: v = static_cast<T>(U01() * 400.0f); break;
            }
        } else if constexpr (std::is_enum_v<T>) v = static_cast<T>(static_cast<std::underlying_type_t<T>>(Ri(3)));   // every contracted enum has >= 3 values
        else if constexpr (std::is_integral_v<T>) { const int k = Ri(4); if (k == 1) v = static_cast<T>(Ri(60)); else if (k != 0) v = static_cast<T>(Ri(7)); }
    }
#define DLLEQ_RAND(T, n, d) if constexpr (OldMember(#n)) RandScalar(o.n);
    void RandFx(FxKey& o) {
        MFO_K_FXKEY_SCALARS(DLLEQ_RAND)
        o.mgef = static_cast<std::uint32_t>(Ri(5));
        o.keywords.clear();
        for (int i = Ri(3); i > 0; --i) o.keywords.push_back(static_cast<std::uint32_t>(Ri(6)));
    }
    void RandActor4c(Combatant& o) {
        MFO_K_COMBATANT_SCALARS(DLLEQ_RAND)
        RandActor(o);   // G4b's: ids, positions, health, the hit reads and the resists in their own ranges
        o.detectsMe = static_cast<Tri>(Ri(3)); o.inPlayerView = static_cast<Tri>(Ri(3));
        o.sight = static_cast<Sight>(Ri(4)); o.sightEngine = static_cast<Sight>(Ri(4));
        if (Ri(3) == 0) o.darkAgoSec = U01() * 10.0f;
        o.liveFx.resize(static_cast<std::size_t>(Ri(3)));
        for (FxKey& k : o.liveFx) RandFx(k);
        o.lights.clear();
        for (int i = Ri(3); i > 0; --i) o.lights.push_back(LiveLight{ static_cast<std::uint32_t>(Ri(4)), static_cast<std::uint32_t>(Ri(7)), Ri(4) == 0 });
    }
    void RandSpell4c(SpellEntry& o) {
        MFO_K_SPELLENTRY_SCALARS(DLLEQ_RAND)
        RandSpell(o);   // G4b's: damage, the resist av, the level cap, the areas and the ally road
        o.form = static_cast<std::uint32_t>(Ri(7));
        o.nature = static_cast<Prune::Nature>(Ri(7));
        o.source = static_cast<SpellSource>(Ri(3));
        o.school = static_cast<std::int8_t>(Ri(6) - 1);
        o.role = static_cast<RoleTag>(Ri(static_cast<int>(kRoleTags)));
        o.reach = Ri(4) == 0 ? 0.0f : RE(3000.0f);
        o.cost = RE(150.0f);
        o.activeOn.clear();
        for (int i = Ri(3); i > 0; --i) o.activeOn.push_back(static_cast<std::uint32_t>(Ri(7)));
        o.lingerFx.resize(static_cast<std::size_t>(Ri(2))); for (FxKey& k : o.lingerFx) RandFx(k);
        o.fx.resize(static_cast<std::size_t>(Ri(3))); for (FxKey& k : o.fx) RandFx(k);
        o.buffResists.clear();
        for (int i = Ri(3); i > 0; --i) o.buffResists.emplace_back(40 + Ri(6), RE(100.0f));
    }
#undef DLLEQ_RAND
    void RandPotion(PotionBuff& p) {
        p.form = static_cast<std::uint32_t>(Ri(6)); p.count = Ri(6) - 1; p.magnitude = RE(50.0f); p.duration = RE(60.0f);
        p.av = Ri(3) == 0 ? 6 + Ri(19) : -1; p.active = Ri(4) == 0; p.value = RE(100.0f);
        p.kindMask = static_cast<std::uint32_t>(Next() & 0x1FFFFu); p.restoreMask = static_cast<std::uint8_t>(Ri(8));
    }
    void RandKit(Kit& k) {
        RandScalar(k.potionsHealth); RandScalar(k.potionsStamina); RandScalar(k.potionsMagicka); k.gold = RE(2000.0f);
        RandScalar(k.arrows); RandScalar(k.bolts); RandScalar(k.melee); RandScalar(k.silver); RandScalar(k.bow); RandScalar(k.crossbow);
        RandScalar(k.staff); RandScalar(k.staffCharged); k.precisionWeaponLength = RE(200.0f);
        for (PotionBuff& p : k.buff) RandPotion(p);
        for (PotionBuff& p : k.skillBuff) RandPotion(p);
        for (PotionBuff& p : k.restoreFood) RandPotion(p);
        for (auto& n : k.buffTypes.kind) n = Ri(7) - 1;
        for (auto& n : k.buffTypes.skill) n = Ri(7) - 1;
        for (float& v : k.restoreValue) v = RE(100.0f);
        for (float& v : k.restoreBestMag) v = RE(100.0f);
    }
    void RandPerks(PerkRead& p) {
        p.read = Ri(2) == 0; p.spellsRead = Ri(3) != 0; p.armorRead = Ri(2) == 0; p.blockRead = Ri(2) == 0; p.blockPct = Ri(3) == 0 ? 1.0f : RE(2.0f);
        for (float& v : p.weaponDamage) v = Ri(3) == 0 ? 1.0f : RE(2.0f);
        for (float& v : p.spellCost) v = Ri(3) == 0 ? 1.0f : RE(1.5f);
        for (float& v : p.spellMagnitude) v = Ri(3) == 0 ? 1.0f : RE(2.5f);
        for (auto& v : p.spellCount) v = static_cast<std::uint8_t>(Ri(3));
        for (auto& v : p.dualCast) v = Ri(2) == 0;
        for (float& v : p.armorRating) v = Ri(3) == 0 ? 1.0f : RE(2.0f);
    }
    void RandSnap4c(Snapshot& o) {
#define DLLEQ_RAND(T, n, d) if constexpr (OldMember(#n)) RandScalar(o.n);
        MFO_K_SNAPSHOT_SCALARS(DLLEQ_RAND)
#undef DLLEQ_RAND
        RandActor4c(o.self);
        if (Ri(6) == 0) o.self.isPlayer = false;
        o.foes.resize(static_cast<std::size_t>(Ri(7)));
        for (Combatant& f : o.foes) { RandActor4c(f); if (Ri(3) == 0) f.targetId = o.self.id; }
        o.allies.resize(static_cast<std::size_t>(Ri(4)));
        for (Combatant& a : o.allies) RandActor4c(a);
        o.book.entries.resize(static_cast<std::size_t>(Ri(6)));
        for (SpellEntry& e : o.book.entries) RandSpell4c(e);
        RandKit(o.book.kit);
        RandPerks(o.perks);
        o.buffRoles.melee = Ri(2) == 0; o.buffRoles.ranged = Ri(2) == 0; o.buffRoles.caster = Ri(2) == 0; o.buffRoles.sneaks = Ri(2) == 0;
        o.areaActors.resize(static_cast<std::size_t>(Ri(6)));
        for (AreaActor& b : o.areaActors) {
            b.id = static_cast<std::uint32_t>(Ri(9)); b.x = (U01() - 0.5f) * 800.0f; b.y = (U01() - 0.5f) * 800.0f; b.z = (U01() - 0.5f) * 100.0f;
            if (Ri(30) == 0) b.x = std::numeric_limits<float>::quiet_NaN();
            b.radius = Ri(3) == 0 ? 0.0f : RE(40.0f); b.kind = static_cast<AreaKind>(Ri(7)); b.crimeNotFighting = Ri(4) == 0;
        }
        o.willWork.clear(); o.liveStreams.clear();
        for (int i = Ri(3); i > 0; --i) o.willWork.push_back(SpellTargetNote{ static_cast<std::uint32_t>(Ri(7)), static_cast<std::uint32_t>(Ri(7)), static_cast<Tri>(Ri(3)) });
        for (int i = Ri(2); i > 0; --i) o.liveStreams.push_back(SpellTargetNote{ static_cast<std::uint32_t>(Ri(7)), static_cast<std::uint32_t>(Ri(7)), static_cast<Tri>(Ri(3)) });
        const int mr = Ri(8);
        o.meleeReach = mr == 0 ? std::numeric_limits<float>::quiet_NaN() : mr == 1 ? 0.0f : mr == 2 ? 100.0f : 100.0f + U01() * 300.0f;
        o.equippedSpell = static_cast<std::uint32_t>(Ri(7)); o.equippedSpellOther = static_cast<std::uint32_t>(Ri(7)); o.chosenCast = static_cast<std::uint32_t>(Ri(7));
        if (o.book.entries.size() >= 2 && Ri(3) == 0) {   // both hands armed from the book (HandsRange's touch / distance picks need two scoreable spells)
            SpellEntry& a = o.book.entries[0]; SpellEntry& b = o.book.entries[1];
            for (SpellEntry* e : { &a, &b }) { e->source = SpellSource::Spell; e->drop = Prune::Drop::Keep; e->nature = Ri(2) ? Prune::Nature::Offense : Prune::Nature::Control; }
            a.form = 5; b.form = 6; if (Ri(2)) { a.touch = b.touch = Ri(2) == 0; }
            o.equippedSpell = 5; o.equippedSpellOther = 6; if (Ri(2)) o.chosenCast = static_cast<std::uint32_t>(5 + Ri(2));
        }
        o.drawn = static_cast<PostureKind>(Ri(5)); o.areaPicture = static_cast<AreaPicture>(Ri(3));
    }
    void RandGate(ClassGate& g) {
        g.resolved = Ri(2) == 0; g.treeOn = Ri(2) == 0; g.strict = Ri(3) == 0; g.spellsOnClass = Ri(4) != 0; g.casterLine = Ri(3) == 0;
        g.spellsFromMastered = Ri(3) == 0; g.backOffPressed = Ri(2) == 0; g.sneakClass = Ri(3) == 0; g.darkClass = Ri(3) == 0; g.damage = Ri(2) == 0;
        g.weaponMelee = Ri(4) != 0; g.weaponBow = Ri(3) != 0; g.weaponCrossbow = Ri(3) != 0; g.weaponStaff = Ri(3) != 0; g.disengage = Ri(2) == 0;
    }
    // the two tables, through their own by-name surfaces (the valid ranges are SetWorthKnob's; a refused value keeps the default)
    const char* const kWorthNames[] = { "ratioCap", "pressureFull", "dangerSpan", "hurtWeight", "magickaWinLine", "staminaWinLine", "winNeed", "ttlFloorSec",
        "ttlSpanSec", "wealthFrac", "wealthFloor", "costWeight", "scarcityRate", "restoreCostScale", "restoreUseWeight", "floor", "foodMinGain", "buffTypeReserve",
        "buffTypeBuyBelow", "buffTypeAim", "buffTypeRule", "buffTypeWeightShare", "buffRankFortifyHealth", "buffRankResist", "buffRankAttack", "buffRankSkill",
        "buffRankPool", "buffRankRegen", "buffRankInvisibility" };
    void RandWorth(WorthTable& w) {
        for (const char* n : kWorthNames) {
            if (Ri(2) != 0) continue;
            const int k = Ri(5);
            const float v = k == 0 ? 0.0f : k == 1 ? U01() : k == 2 ? U01() * 10.0f : k == 3 ? 1.0f : U01() * 200.0f;
            (void)SetWorthKnob(w, n, v);
        }
    }
    void RandSpellWorth(SpellWorth& t) {
        for (std::size_t i = 0;; ++i) {
            const std::string_view n = SpellWorthKnobName(i);
            if (n.empty()) break;
            if (Ri(2) != 0) continue;
            float d = 0.0f; (void)GetSpellWorthKnob(t, n, d);
            const int k = Ri(5);
            (void)SetSpellWorthKnob(t, n, k == 0 ? 0.0f : k == 1 ? U01() : k == 2 ? d * (0.5f + U01()) : k == 3 ? 1.0f : U01() * 20.0f);
        }
    }
    // ── G4c2: Generate's full output as one record (every list in order, capped at a_cap* for the small-GeneratedK check) ──
    // One template for the DLL's Generated (std::vector of Candidate) and a G4c2 tree's GeneratedK (GenVec of CandidateCore). The facts are
    // recorded member by member (facts_hash.inc, generated from Facts' own declaration), never through their padding. Names are not here
    // (the views carry none): the hash adds them for the real output.
    template <class GO>
    void Rec4c2(const GO& g, std::vector<std::uint32_t>& out, std::size_t a_capA = ~std::size_t{}, std::size_t a_capP = ~std::size_t{},
                std::size_t a_capM = ~std::size_t{}, std::size_t a_capX = ~std::size_t{}) {
        const auto HF = [&](float v) { std::uint32_t u; std::memcpy(&u, &v, 4); out.push_back(u); };
        const auto HV = [&](auto v) { out.push_back(static_cast<std::uint32_t>(v)); };
        const auto Cands = [&](const auto& a_l, std::size_t a_cap) {
            const std::size_t n = a_l.size() < a_cap ? a_l.size() : a_cap;
            HV(n);
            for (std::size_t i = 0; i < n; ++i) {
                const CandidateCore& c = a_l[i];
                HV(c.family); HV(c.scrollOf); HV(c.role); HV(c.school); HF(c.schoolBump); HV(c.form); HV(c.target);
                const Facts& f = c.f;
#include "facts_hash.inc"
                if (static_cast<int>(c.family) >= kFam0) {   // K1: the newer facts, on a newer family's candidate alone
#include "facts_new_hash.inc"
                }
            }
        };
        Cands(g.actions, a_capA); Cands(g.postures, a_capP); Cands(g.moveOnly, a_capM);
        { const std::size_t n = g.moveOnlySight.size() < a_capM ? g.moveOnlySight.size() : a_capM; HV(n); for (std::size_t i = 0; i < n; ++i) HV(g.moveOnlySight[i]); }
        HF(g.worstPartyHp); HF(g.emergency); HV(g.selfUnreadable); HV(g.foesSeen); HV(g.foesKept); HV(g.closeRefused); HV(g.closeRefusing);
        HV(g.postureNoCurrentTarget); HV(g.spellsHold); HV(g.healRefused);
        { const std::size_t n = g.fireBlocked.size() < a_capX ? g.fireBlocked.size() : a_capX; HV(n); for (std::size_t i = 0; i < n; ++i) { HV(g.fireBlocked[i].first); HV(g.fireBlocked[i].second); } }
        { const std::size_t n = g.areaBlocked.size() < a_capX ? g.areaBlocked.size() : a_capX; HV(n);
          for (std::size_t i = 0; i < n; ++i) { const auto& a = g.areaBlocked[i]; HV(a.spell); HV(a.foe); HV(a.bystander); HV(a.kind); HF(a.dist); HF(a.radius); } }
        { const std::size_t n = g.capQueued.size() < a_capX ? g.capQueued.size() : a_capX; HV(n); for (std::size_t i = 0; i < n; ++i) { HV(g.capQueued[i].spell); HV(g.capQueued[i].target); } }
        for (int i = 0; i < kFam0; ++i) HV(g.perFamily[i]);
        HV(g.droppedCost); HV(g.droppedClass); HV(g.droppedHand); HV(g.droppedTarget);
    }
    // every Tuning scalar Generate reads (kernel/KTuning.h's list, by name: the base tree has no list), the WorthTable and the SpellWorth
    void RandTuning4c2(Tuning& t) {
        for (float* v : { &t.bowWeaponRange, &t.emergencyHpHigh, &t.emergencyHpLow, &t.rowlessPowerCooldownSec, &t.rowlessTauntCooldownSec,
                          &t.concChannelSec, &t.handRedrawSec, &t.spellCastSec, &t.groundCooldownSec, &t.disengageCooldownSec, &t.blockCooldownSec,
                          &t.bashCooldownSec, &t.backOffCooldownSec, &t.stepCooldownSec, &t.regroupCooldownSec, &t.unmeasuredDamage, &t.lightDarkHoldSec })
            if (Ri(3) == 0) RandScalar(*v);
        RandWorth(t.worth);
        RandSpellWorth(t.spellWorth);
    }
    void RandGate4c2(ClassGate& g) {
        RandGate(g);
        g.powerAttack = Ri(2) == 0; g.block = Ri(2) == 0; g.taunt = Ri(2) == 0;
        if (Ri(2) == 0) g.powerCooldownSec = U01() * 12.0f;
        if (Ri(2) == 0) g.blockCooldownSec = U01() * 6.0f;
        if (Ri(2) == 0) g.tauntCooldownSec = U01() * 30.0f;
        g.curveClass = static_cast<std::uint8_t>(Ri(4) == 0 ? 0xFF : Ri(12));
        for (float& b : g.schoolBump) if (Ri(4) == 0) b = U01() * 0.2f;
        if (Ri(3) == 0) g.drinkHealthLine = U01();
        if (Ri(3) == 0) g.touchSpentSec = U01() * 6.0f;
    }
#include "EnvProbe.inc"
#include "GenProbe.inc"
#include "DecideProbe.inc"
#include "SpotProbe.inc"
#include "MoveProbe.inc"
#include "LearnProbe.inc"
#include "SidestepProbe.inc"
    struct ProbeIn4c { float d[8]; std::uint32_t form[3]; bool b[3]; std::uint32_t id; float fail; float regen; };
    template <class L, class P>
    std::uint32_t IdxOf(const L& a_l, const P* a_p) {
        if (!a_p) return 0xFFFFFFFFu;
        std::uint32_t i = 0;
        for (const auto& e : a_l) { if (&e == a_p) return i; ++i; }
        return 0xFFFFFFFEu;
    }
    template <class S, class C>
    void Probe4c(const S& s, const ClassGate& g, const WorthTable& w, const SpellWorth& sw, const Tuning& tn, const ProbeIn4c& x,
                 std::vector<std::uint32_t>& out) {
        const auto F = [&](float v) { std::uint32_t u; std::memcpy(&u, &v, 4); out.push_back(u); };
        const auto B = [&](bool b) { out.push_back(b ? 1u : 0u); };
        const auto U = [&](std::uint32_t u) { out.push_back(u); };
        const auto Hits = [&](const AreaHits& h) { U(static_cast<std::uint32_t>(h.foes)); U(static_cast<std::uint32_t>(h.allies)); U(static_cast<std::uint32_t>(h.bystanders));
                                                   B(h.blind); U(h.firstBystander); U(static_cast<std::uint32_t>(h.firstKind)); F(h.firstDist); B(h.BystandersSafe()); };
        const auto Actor = [&](const C* p) { U(p == &s.self ? 0xFFFFFFFDu : IdxOf(s.foes, p) != 0xFFFFFFFEu ? IdxOf(s.foes, p) : 0x10000u + IdxOf(s.allies, p)); };
        std::vector<const C*> who, foes;
        who.push_back(&s.self);
        for (const C& a : s.allies) who.push_back(&a);
        for (const C& f : s.foes) foes.push_back(&f);
        const float mr = s.meleeReach;
        // Reposition: the snapshot questions
        { const auto h = Reposition::HandsRange(s); F(h.range.desired); F(h.range.minimum); B(h.mixed); B(h.touchChosen); U(h.touchForm); }
        { const auto h = Reposition::HandsRange(s, x.b[0]); F(h.range.desired); F(h.range.minimum); B(h.mixed); B(h.touchChosen); U(h.touchForm); }
        { const auto h = Reposition::HandsRange(s.book, x.form[0], x.form[1], x.d[0], x.b[1], x.form[2], x.b[2]); F(h.range.desired); F(h.range.minimum); B(h.mixed); B(h.touchChosen); U(h.touchForm); }
        B(Reposition::SurvivesClosing(s, w)); B(Reposition::HasFarOffense(s.book, mr)); B(Reposition::HasFarOffense(s.book, x.d[0]));
        U(IdxOf(s.book.entries, Reposition::ScoreableEntry(s.book, x.form[0]))); U(IdxOf(s.book.entries, Reposition::EquippedEntry(s)));
        B(Reposition::SpellPhase(s)); B(Reposition::InWeaponRange(s, x.d[1], x.d[2])); B(Reposition::SightHeld(s, x.d[2]));
        Actor(Reposition::PinnedFoe(s, x.d[2])); Actor(Reposition::RangeFoe(s)); Actor(Reposition::StepTarget(s));
        F(Reposition::HeightReach(s));
        for (int closeOk = 0; closeOk < 2; ++closeOk) {
            Reposition::Close c; c.foe = 77u; c.radius = -3.0f; c.far = true;
            B(Reposition::RangeToHold(s, g, c, closeOk != 0)); U(c.foe); F(c.radius); B(c.far);
            F(Reposition::MageBackOffNeed(s, g, closeOk != 0)); F(Reposition::BackOffNeed(s, g, closeOk != 0));
        }
        U(static_cast<std::uint32_t>(Reposition::PressingFoes(s))); F(Reposition::PressedBackOffNeed(s, g));
        F(Estimate::FightSec(s));
        for (const C* p : who) { B(Reposition::SurvivesNear(s, *p, w)); B(Reposition::FoeCanHurtHere(s, *p)); }
        // the light readers
        for (const C* p : who) { B(Light::WantsNow(*p)); B(Light::WantsDark(*p, tn)); B(Light::WantsLightEnded(*p)); F(Light::RecipientRank(*p)); }
        for (std::uint32_t id = 0; id < 8; ++id) B(Light::InParty(s, id));
        for (const C* p : foes) {
            const C& f = *p;
            B(Reposition::ApproachEligible(s, f, x.d[2])); B(Reposition::MeleeUnreachableNow(s, f)); B(Reposition::StrikeReady(s, f));
            F(Reposition::BladeReach(s, f)); F(Reposition::ComboReach(s, f));
            B(Light::WantsNow(f)); B(Light::WantsDark(f, tn)); B(Light::WantsLightEnded(f)); F(Light::RecipientRank(f));
            for (const auto& l : f.lights) B(Light::MayEnd(l, x.id));
            // the area census: a point and an actor as the centre, the line
            Hits(Estimate::AreaCensus(s, foes, f.x, f.y, f.z, x.d[3], x.d[4]));
            Hits(Estimate::AreaCensus(s, foes, f, x.d[3], x.d[4], x.d[5], x.d[6]));
            Hits(Estimate::AreaCensusLine(s, s.self, f, x.d[3], x.d[5]));
            F(Estimate::AreaDist(f.x, f.y, f.z, s.self.x, s.self.y, s.self.z));
            F(Estimate::FoeLifeSec(s, f)); F(Estimate::ControlEffect(sw, x.d[7], f));
            // KSnap section 4 over his live effects
            bool kw = false;
            for (const auto& a : s.self.liveFx) for (const auto& l : f.liveFx) { B(FxReplaces(a, l, kw)); B(kw); }
            B(FxAllReplaced(s.self.liveFx, f.liveFx)); B(FxAllReplaced(f.liveFx, f.liveFx));
        }
        for (const auto& b : s.areaActors) B(CountsAsBystander(s, b));
        // per spell: the reach readers, the area pads, the worth reader and its terms
        for (const auto& e : s.book.entries) {
            { const auto r = Reposition::SpellRange(e, mr); F(r.desired); F(r.minimum); B(r.Known()); }
            { const auto r = Reposition::SpellRange(e, x.d[0]); F(r.desired); F(r.minimum); }
            B(Reposition::CloseSpell(e, mr)); F(AreaAllyPad(e)); F(AreaBystanderMargin(e));
            for (const C* p : foes) for (const auto& l : p->liveFx) { bool kw = false; for (const auto& a : e.fx) { B(FxReplaces(a, l, kw)); B(kw); } }
            for (const C* p : foes) B(FxAllReplaced(e.fx, p->liveFx));
            std::vector<const C*> targets = foes; targets.push_back(&s.self); if (!s.allies.empty()) targets.push_back(&s.allies[0]);
            for (const C* p : targets) {
                const Estimate::SpellIn in = Estimate::MakeSpellIn(e, *p, s, sw, x.d[5], x.d[6]);
                F(in.chargeSec); F(in.dotPerSec); F(in.dotSec); F(in.directDamage); F(in.failShare); F(in.foesInArea); F(in.friendsInArea); F(in.foeLifeSec);
                F(in.fightSec); F(in.summonDps); F(in.buffPerSec); F(in.buffSec); F(in.wardPerSec); F(in.wardPower); B(in.redundant); F(in.magickaRegenPerSec);
                const Estimate::Worth wo = Estimate::SpellWorthOn(e, *p, s, sw, in, x.d[7]);
                B(wo.known); F(wo.effect); F(wo.onTarget); F(wo.seconds); F(wo.magicka); F(wo.PerSecond()); F(wo.PerMagicka());
                const float held = Estimate::HeldSeconds(e, *p, sw, in, x.d[7]);
                F(held); F(Estimate::OffenseOnTarget(e, *p, sw, in, held)); F(Estimate::CastSeconds(e, sw, in, held)); F(Estimate::CastSeconds(e, sw, in, x.d[1]));
                // the inputs MakeSpellIn never sets (the fail share, the regen) and a redundant cast, through the same reader
                Estimate::SpellIn in2 = in; in2.failShare = x.fail; in2.magickaRegenPerSec = x.regen; in2.redundant = x.b[1];
                const Estimate::Worth w2 = Estimate::SpellWorthOn(e, *p, s, sw, in2, x.d[7]);
                B(w2.known); F(w2.effect); F(w2.onTarget); F(w2.seconds); F(w2.magicka); F(Estimate::CastSeconds(e, sw, in2, held));
            }
        }
        // the perk edge and the kit readers
        for (int school = -1; school <= static_cast<int>(kSchools); ++school) F(PerkSpellEdge(s.perks, school));
        for (std::size_t k = 0; k <= kBuffKinds; ++k) {
            const BuffKind bk = static_cast<BuffKind>(k);
            for (int av = 5; av <= 25; av += 4) {
                B(BuffTypeOpen(s.book.kit, bk, av, s.buffRoles, w));
                out.push_back(static_cast<std::uint32_t>(s.book.kit.buffTypes.Of(bk, av)));
            }
            for (std::uint32_t form = 0; form < 4; ++form) {
                const auto& p = KitBuffOf(s.book.kit, k, form);
                U(p.form); U(static_cast<std::uint32_t>(p.count)); F(p.magnitude); F(p.duration); U(static_cast<std::uint32_t>(p.av)); B(p.active); F(p.value);
                U(p.kindMask); U(p.restoreMask);
            }
        }
    }
}

#if defined(MFO_SORT_CHECK) && defined(DLLEQ_ENV5A)
// Two wall crossings of a ray from a point at infinity both have t = NaN: no order exists, and CastRay's answer does not depend on it (the gap test is
// false for every pair, so any leaving row blocks at NaN). Counted apart: only rows with real numbers must be told apart.
namespace MFO::Kern {
    void SortTie(const void* a_a, const void* a_b, std::size_t a_n) {
        float x, y; std::memcpy(&x, a_a, 4); std::memcpy(&y, a_b, 4);
        if (a_n == sizeof(MFO::Iaus::Env::WallCross) && x != x && y != y) ++g_sortNaN;
        else if (std::memcmp(a_a, a_b, a_n) != 0) ++g_sortTies;
    }
}
#endif

int main(int argc, char** argv) {
    const long cases = argc > 1 ? std::atol(argv[1]) : 20000;
    g_s = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 1;
    g_s4b = g_s ^ 0x6A09E667F3BCC909ull;
    g_s4c = g_s ^ 0xBB67AE8584CAA73Bull;
    g_s4d = g_s ^ 0x3C6EF372FE94F82Bull;
    g_s5a = g_s ^ 0xA54FF53A5F1D36F1ull;
    g_s5b = g_s ^ 0x9B05688C2B3E6C1Full;
    g_s6n = g_s ^ 0x1F83D9ABFB41BD6Bull;
    g_s6l = g_s ^ 0xCBBB9D5DC1059ED8ull;
    g_s5c = g_s ^ 0x5BE0CD19137E2179ull;
    g_s5d = g_s ^ 0xBB67AE8584CAA73Bull;
    g_s5e = g_s ^ 0x510E527FADE682D1ull;
    const Tuning& base = DefaultTuning();
    long nCand = 0, nEval = 0, nAct = 0, nHold = 0, nRolled = 0, nPruned = 0, nBad = 0, nTerms = 0, nCapped = 0;
    long g4bAnswers = 0, viewCases = 0, viewMismatch = 0;   // G4b
    long g4c1Answers = 0, view4cCases = 0, view4cMismatch = 0;   // G4c1
    long g4c2Cases = 0, g4c2HealRefused = 0, g4c2Drop[4] = {}, g4c2Actions = 0, g4c2Postures = 0, g4c2MoveOnly = 0, g4c2Pairs = 0, g4c2Max = 0;   // G4c2
    long view4c2Cases = 0, view4c2Mismatch = 0, overflow4c2Cases = 0, overflow4c2Hit = 0, overflow4c2Wrong = 0;
    long gen5a[5] = {};   // G5a: CheckGen5a's counts over the large boards (cases, mismatches, too small: cases, refused, wrong)
    NamedBoard(base, 12, 65, 9, gen5a); NamedBoard(base, 26, 135, 9, gen5a); NamedBoard(base, 0, 5, 9, gen5a);
    for (long k = 0; k < cases; ++k) {
        Tuning t = base;
        for (std::size_t i = 0; i < kCons0; ++i) if (Ri(4) == 0) t.curve[i] = RandomCurve();
        for (std::size_t i = 0; i < kFam0; ++i) if (Ri(3) == 0) t.actionWeight[i] = Ri(10) == 0 ? 0.0f : U01() * 2.5f;
        for (auto& f : t.focus) if (Ri(3) == 0) f = 1.0f + U01();
        // floor <= 1 (a pool that admits nothing at floor > 1 sends Decide's Hold to stepFor(-1): an out-of-range read the tuning never allows)
        for (auto& sh : t.sharp) if (Ri(2) == 0) { sh.k = Ri(6); sh.floor = 0.5f + U01() * 0.5f; sh.tau = Ri(3) == 0 ? 0.0f : U01() * 0.2f; }
        if (Ri(2) == 0) t.tieEps = U01() * 0.05f;
        if (Ri(2) == 0) t.actFloor = U01() * 0.4f;
        if (Ri(2) == 0) t.momentum = 1.0f + U01();
        if (Ri(2) == 0) t.preemptMargin = U01() * 0.5f;
        if (Ri(2) == 0) t.maxTries = Ri(8);
        if (Ri(3) == 0) t.emergencyOnlyMastered = true;
        if (Ri(2) == 0) t.kiteDistance = U01() * 800.0f;
        if (Ri(2) == 0) t.blockBase = U01();
        if (Ri(2) == 0) t.concChannelSec = U01() * 15.0f;
        if (Ri(2) == 0) t.occlusionHoldSec = U01() * 6.0f;
        if (Ri(2) == 0) t.urgencyHitsDiv = Ri(4) == 0 ? 0.0f : U01() * 5.0f;
        // MFO-B994 (G3 review F3): EVERY ScoreTuning member (kernel/KScore.h; TuneView in Catalogue.cpp) is drawn on its own, so a swapped field in
        // TuneView cannot hide behind two equal defaults (noHealRetreat, dyingSelfHp and dyingAllyHp all ship 0.25). postureDist is kPostureDist,
        // a constant, not a Tuning member. TO ADD a ScoreTuning member: one line here.
        if (Ri(2) == 0) t.waivedRangeX = 0.3f + U01();
        if (Ri(2) == 0) t.softCooldownSec = U01() * 8.0f;
        if (Ri(2) == 0) t.emergencyStrictAt = U01();
        if (Ri(2) == 0) t.offClassBase = U01() * 0.6f;
        if (Ri(2) == 0) t.offClassEmergencyLift = U01() * 0.8f;
        if (Ri(2) == 0) t.offClassCap = 0.2f + U01() * 0.9f;
        if (Ri(2) == 0) t.noHealRetreat = U01() * 0.9f;
        if (Ri(2) == 0) t.noHealDrink = U01() * 0.9f;
        if (Ri(2) == 0) t.dyingSelfHp = U01() * 0.6f;
        if (Ri(2) == 0) t.dyingAllyHp = U01() * 0.6f;
        if (Ri(2) == 0) t.dyingHitsToDown = U01() * 3.0f;
        Profile p;
        for (std::size_t i = 0; i < kFam0; ++i) if (Ri(3) == 0) p.family[i] = U01() * 2.0f;
        for (auto& v : p.role) if (Ri(3) == 0) v = U01() * 2.0f;
        for (auto& v : p.school) if (Ri(3) == 0) v = U01();
        for (int i = Ri(4); i > 0; --i) p.weights.push_back({ RandFam(), RandCons(), U01() * 3.0f });
        for (int i = Ri(3); i > 0; --i) p.curves.push_back({ RandFam(), RandCons(), RandomCurve() });
        const int n = 1 + Ri(40);
        std::vector<Candidate> cands(static_cast<std::size_t>(n));
        for (Candidate& c : cands) {
            c.family = RandFam();
            const Family so[] = { Family::CastOffense, Family::CastHeal, Family::CastBuff, Family::CastWard };
            c.scrollOf = so[Ri(4)];
            c.role = static_cast<RoleTag>(Ri(static_cast<int>(kRoleTags)));
            c.school = static_cast<std::int8_t>(Ri(7) - 1);
            c.schoolBump = Ri(3) == 0 ? U01() * 0.3f : 0.0f;
            c.form = static_cast<std::uint32_t>(Ri(6));
            c.target = static_cast<std::uint32_t>(Ri(5));
            FillFacts(c.f);
            if (Ri(3) == 0) c.f = cands[0].f;   // equal facts: ties
            // the generator's invariant (Generate.cpp: a light is a buff cast or a buff scroll). A light that is itself a heal or a ward yields to
            // itself, leaves Decide's pool empty and sends its Hold to stepFor(-1), an out-of-range read no real board reaches.
            if (!(c.family == Family::CastBuff || (c.family == Family::Scroll && c.scrollOf == Family::CastBuff))) c.f.lightBuff = false;
        }
        Mind m;
        m.epoch = static_cast<std::uint32_t>(Ri(100));
        m.recentN = static_cast<std::uint8_t>(Ri(5));
        for (auto& r : m.recent) r = static_cast<std::uint32_t>(Ri(6));
        if (Ri(2) == 0) { const Candidate& c = cands[static_cast<std::size_t>(Ri(n))]; m.hasRunning = true; m.running = Key{ c.family, c.f.posture, c.form, c.target }; m.firedAt = U01() * 10.0; }
        if (Ri(2) == 0) { const Candidate& c = cands[static_cast<std::size_t>(Ri(n))]; m.hasPosture = true; m.posture = Key{ c.family, c.f.posture, c.form, c.target }; }
        TickIn in;
        in.now = U01() * 12.0;
        in.rapportRank = static_cast<std::uint8_t>(Ri(7));
        in.commitWindowSec = U01() * 3.0;
        in.seed = Next();
        if (Ri(3) == 0) { const Candidate& c = cands[static_cast<std::size_t>(Ri(n))]; in.hasSpotAction = true; in.spotAction = Key{ c.family, c.f.posture, c.form, c.target }; }

        const Decision d = Decide(m, cands, p, t, in);
        HV(d.verdict); HV(d.newDecision); HV(d.rolled); HF(d.roll); HV(d.proposedEpoch); HV(d.generated); HV(d.evaluated); HV(d.vetoed);
        HV(d.pruned); HV(d.overCap); HV(d.buffCapped); for (int i = 0; i < kCons0; ++i) HV(d.vetoByCons[i]); HV(d.badFacts); HV(d.firstBadFact); HF(d.bestHeal); HV(d.rapportRank);
        for (const Scored& s : d.ranked) { HV(s.idx); HF(s.score); HF(s.base); HF(s.focus); HV(s.running); }
        for (const Step& s : d.order) { HV(s.idx); HV(s.rank); HV(s.epoch); HV(s.running); }
        nCand += n; nEval += static_cast<long>(d.evaluated); nAct += d.verdict == Verdict::Act; nHold += d.verdict == Verdict::Hold; nRolled += d.rolled;
        nPruned += static_cast<long>(d.pruned); nBad += static_cast<long>(d.badFacts); nCapped += static_cast<long>(d.buffCapped);
        std::vector<Term> terms;
        for (const Candidate& c : cands) {
            Cons vetoBy = Cons::kCount; float focus = -1.0f; terms.clear();
            HF(ScoreOne(c, m, p, t, in.rapportRank, U01(), &terms, &vetoBy, &focus)); HV(Plain(vetoBy)); HF(focus);
            nTerms += static_cast<long>(terms.size());
            for (const Term& x : terms) { HV(x.cons); HF(x.x); HF(x.raw); HF(x.w); HF(x.s); HF(x.comp); }
        }
        float ps = -1.0f;
        HV(DecidePosture(m, cands, p, t, in.rapportRank, &ps)); HF(ps);
        std::array<RankedAction, 3> top{};
        const std::size_t nt = TopRanked(d, cands, top);
        HV(nt); for (std::size_t i = 0; i < nt; ++i) HR(top[i]);
        std::vector<Sight> sight(cands.size());
        for (Sight& s : sight) s = static_cast<Sight>(Ri(4));
        const MoveAsk ask{ std::span<const Candidate>(cands).subspan(0, static_cast<std::size_t>(Ri(n + 1))), sight, m, p, t };
        std::array<RankedAction, 3> top2{};
        const std::size_t nt2 = TopRanked(d, cands, top2, ask);
        HV(nt2); for (std::size_t i = 0; i < nt2; ++i) HR(top2[i]);
#if defined(DLLEQ_DECIDE6N)
        { const std::uint64_t own = g_s; CheckDecide(m, cands, p, t, in, ask.cands, sight); g_s = own; }   // G6n: the same board through the kernel's entries
#endif
        for (int i = 0; i < 8; ++i) { const Curve c = RandomCurve(); HF(Eval(c, Ri(10) == 0 ? std::numeric_limits<float>::quiet_NaN() : (U01() - 0.2f) * 2.0f)); }
        std::vector<float> sc(static_cast<std::size_t>(Ri(20)));
        float v = 1.0f;
        for (float& s : sc) { v -= Ri(3) == 0 ? 0.0f : U01() * 0.1f; s = v; }
        Sharpness sh; sh.k = Ri(20); sh.floor = U01(); sh.tau = Ri(4) == 0 ? 0.0f : U01() * 0.3f;
        HV(SharpPick(sc, sh, U01()));
        const std::uint64_t us = Next(); const std::uint32_t ue = static_cast<std::uint32_t>(Next());
        HF(Unit(us, ue));
        // G4: the consideration sets as data (kernel/KCatalogue.h behind detail::SetFor), every (family, scrollOf) incl. kCount and an out-of-range one
        if (k == 0)
            for (int f = 0; f <= kFam0 + 1; ++f)
                for (int so = 0; so <= kFam0; ++so) {
                    const auto set = detail::SetFor(FamAt(f), FamAt(so));
                    HV(set.size()); for (const detail::Use& u : set) { HV(u.cons); HF(u.w); }
                }
        // G4: the P3 cut (kernel/KPrune.h TopFoesInto behind Prune::TopFoes): random foes with equal relevances, equal ids, NaN / inf reads
        {
            std::vector<Prune::FoeIn> fs(static_cast<std::size_t>(Ri(12)));
            for (Prune::FoeIn& f : fs) {
                f.id = static_cast<std::uint32_t>(Ri(6));
                const int dk = Ri(8);
                f.dist = dk == 0 ? std::numeric_limits<float>::quiet_NaN() : dk == 1 ? std::numeric_limits<float>::infinity() : dk == 2 ? -U01() * 100.0f
                       : dk == 3 ? 5000.0f : dk == 4 ? 512.0f : U01() * 4096.0f;
                f.hpPct = Ri(6) == 0 ? std::numeric_limits<float>::quiet_NaN() : Ri(4) == 0 ? 1.0f : U01() * 1.2f;
                f.onMe = Ri(3) == 0; f.onCompanion = Ri(3) == 0; f.companionTarget = Ri(3) == 0; f.current = Ri(4) == 0; f.onDyingPlayer = Ri(4) == 0;
                if (Ri(3) == 0 && &f != fs.data()) f = fs[0];   // a full tie
                HF(Prune::FoeRelevance(f));
            }
            const std::size_t keep = static_cast<std::size_t>(Ri(8));
            const auto top = Prune::TopFoes(fs, keep);
            HV(top.size()); for (const std::size_t i : top) HV(i);
            const float a = RF(), b = RF();
            HF(Prune::SafeRatio(a, b, 0.5f)); HF(Prune::Finite(a, -2.0f));
        }
        // G4b: Estimate:: and Disengage:: over a random Snapshot (kernel/KEstimate.h, KDisengage.h), the scalar estimates, and the class gate's layout
        {
            // its own random stream (g_s4b), so the draws above stay G4a's sequence and the G4a plants keep the inputs that catch them
            std::swap(g_s, g_s4b);
            Snapshot s;
            RandActor(s.self);
            s.foes.resize(static_cast<std::size_t>(Ri(9)));
            for (Combatant& f : s.foes) { RandActor(f); if (Ri(4) == 0) f.targetId = s.self.id; }
            s.allies.resize(static_cast<std::size_t>(Ri(4)));
            for (Combatant& a : s.allies) RandActor(a);
            s.book.entries.resize(static_cast<std::size_t>(Ri(5)));
            for (SpellEntry& e : s.book.entries) RandSpell(e);
            const int mr = Ri(8);
            s.meleeReach = mr == 0 ? std::numeric_limits<float>::quiet_NaN() : mr == 1 ? 0.0f : mr == 2 ? 100.0f : 100.0f + U01() * 300.0f;
            ClassGate g;
            g.sneakClass = Ri(3) == 0; g.disengage = Ri(3) != 0;
            ProbeIn x{};
            for (auto& row : x.pick) for (int& v : row) v = Ri(64);
            for (float& a : x.area) a = Ri(3) == 0 ? 0.0f : U01() * 300.0f;
            const int hk = Ri(4);
            x.hpPct = hk == 0 ? 0.30f : hk == 1 ? std::nextafter(0.30f, 1.0f) : U01();
            x.allyId = static_cast<std::uint32_t>(Ri(7));
            std::vector<std::uint32_t> real;
            Probe<Snapshot, Combatant>(s, g, x, real);
            HV(real.size()); for (const std::uint32_t u : real) HV(u);
            g4bAnswers += static_cast<long>(real.size());
#if defined(DLLEQ_VIEW)
            DllEquiv::ViewStore store;
            const MFO::Iaus::Kernel::SnapView v = store.Of(s);
            std::vector<std::uint32_t> viewed;
            Probe<MFO::Iaus::Kernel::SnapView, MFO::Iaus::Kernel::CombatantView>(v, g, x, viewed);
            ++viewCases; if (viewed != real) ++viewMismatch;
#endif
            const float a = RE(500.0f), b = RE(60.0f);
            HF(Estimate::StrikeDistance(a)); HF(Estimate::Ttl(a, b)); HF(Estimate::Pos(b));
            HF(Estimate::LapGross(RE(200.0f), static_cast<unsigned>(Ri(4)), RE(100.0f)));
            HF(Estimate::TauntChance(Ri(80), Ri(80)));
            HV(Estimate::DamageUnmeasurable(Ri(2) == 0, Ri(2) == 0, RE(20.0f))); HV(Estimate::ResistCarriedByDamage(Ri(2) == 0, Ri(2) == 0, RE(20.0f)));
            HF(Estimate::UnmeasuredWorth(RE(100.0f), Ri(5) == 0 ? 1.5f : RE(1.0f)));
            HV(Estimate::LevelCapBars(Ri(3) == 0 ? static_cast<float>(Ri(40)) : RE(40.0f), Ri(40)));
            std::vector<Estimate::BurstSample> bs(static_cast<std::size_t>(Ri(12)));
            double t = 4.0;
            for (Estimate::BurstSample& q : bs) { t += Ri(4) == 0 ? 0.0 : U01() * 0.6; q.t = t; q.gross = RE(80.0f); }
            float gross = -1.0f, mx = -1.0f;
            Estimate::BurstReads(bs, t + U01() * 3.0, Ri(6) == 0 ? 0.0 : 4.0, 8.0, Ri(4) == 0 ? 0.25 : 0.5, gross, mx);
            HF(gross); HF(mx);
            if (k == 0) {   // the class gate's layout and defaults (ClassGate: schoolBump became float[kSchools], G4b)
                const ClassGate d{};
                HV(sizeof(ClassGate)); HV(offsetof(ClassGate, resolved)); HV(offsetof(ClassGate, curveClass)); HV(offsetof(ClassGate, touchSpentSec));
                for (std::size_t i = 0; i < kSchools; ++i) HF(d.schoolBump[i]);
                HV(d.resolved); HV(d.spellsOnClass); HV(d.scrollUser); HV(d.disengage); HV(d.sneakClass); HV(d.weaponMelee); HV(d.weaponStaff); HV(d.curveClass);
                HF(d.drinkHealthLine); HF(d.touchSpentSec); HF(kDrinkHealthLine); HF(Disengage::kFleeHealthLine);
            }
            std::swap(g_s, g_s4b);
        }
        // G4c1: Generate's callees over a random Snapshot (kernel/KReposition.h, KAreaCensus.h, KSpellWorth.h, KLight.h, KSnap.h section 4) and the
        // scalar readers (KWorth.h, KBuff.h, KReach.h, the spell-worth terms). Its own stream (g_s4c), so the G4a and G4b draws and plants keep theirs.
        {
            std::swap(g_s, g_s4c);
            Snapshot s;
            RandSnap4c(s);
            ClassGate g;
            RandGate(g);
            WorthTable w{};
            RandWorth(w);
            SpellWorth sw{};
            RandSpellWorth(sw);
            Tuning tn = base;
            if (Ri(2) == 0) tn.lightDarkHoldSec = U01() * 10.0f;
            ProbeIn4c x{};
            for (float& d : x.d) d = Ri(5) == 0 ? RE(50.0f) : RE(3000.0f);
            for (auto& f : x.form) f = static_cast<std::uint32_t>(Ri(7));
            for (bool& b : x.b) b = Ri(2) == 0;
            x.id = static_cast<std::uint32_t>(Ri(7));
            x.fail = Ri(3) == 0 ? -1.0f : RE(1.5f); x.regen = RE(20.0f);
            std::vector<std::uint32_t> real;
            Probe4c<Snapshot, Combatant>(s, g, w, sw, tn, x, real);
            HV(real.size()); for (const std::uint32_t u : real) HV(u);
            g4c1Answers += static_cast<long>(real.size());
#if defined(DLLEQ_VIEW4C)
            DllEquiv::ViewStore store;
            const MFO::Iaus::Kernel::SnapView v = store.Of(s);
            std::vector<std::uint32_t> viewed;
            Probe4c<MFO::Iaus::Kernel::SnapView, MFO::Iaus::Kernel::CombatantView>(v, g, w, sw, tn, x, viewed);
            ++view4cCases; if (viewed != real) ++view4cMismatch;
#endif
            const float a = RE(1.5f), b = RE(1.5f), c = RE(30.0f);
            HF(WorthUnit(a)); HF(FoePressureShare(RE(5.0f), w)); HF(Pressure(RE(3.0f), w)); HF(PoolWinFloor(a, b, w)); HF(DeathWinFloor(c, w));
            HF(ResourceNeed(a, b, RE(1.0f), Ri(2) == 0, w, RE(1.0f))); HF(ResourceNeed(a, b, RE(1.0f), Ri(2) == 0, w));
            HF(CostShare(RE(500.0f), RE(3000.0f), w, Ri(5), Ri(2) == 0)); HF(CostShare(RE(500.0f), RE(3000.0f), w));
            HV(BuffTypeUnlocked(Ri(8) - 1, w)); HF(Worth(a, b));
            HF(ReachBook::CentreReach(RE(200.0f), RE(200.0f), Ri(2) == 0 ? ReachBook::Use::Blow : ReachBook::Use::Combo, RE(60.0f), RE(300.0f)));
            HV(Reposition::OutOfVerticalReach(RE(300.0f) - 100.0f, RE(200.0f), RE(200.0f), RE(300.0f))); HV(Reposition::OutOfVerticalReach(RE(300.0f), RE(200.0f), RE(200.0f), RE(300.0f), RE(50.0f)));
            HF(Estimate::ChannelSeconds(sw, c)); HF(Estimate::AreaFactor(sw, RE(6.0f), RE(3.0f))); HF(Estimate::DotOverLife(sw, RE(30.0f), RE(10.0f), RE(20.0f)));
            HF(Estimate::ControlHeldSec(sw, RE(10.0f), RE(20.0f)));
            Estimate::SpellIn in;
            if (Ri(2) == 0) in.buffPerSec = RE(40.0f);
            if (Ri(2) == 0) in.buffSec = RE(60.0f);
            if (Ri(2) == 0) in.wardPerSec = RE(40.0f);
            if (Ri(2) == 0) in.wardPower = RE(200.0f);
            if (Ri(2) == 0) in.summonDps = RE(40.0f);
            if (Ri(2) == 0) in.fightSec = RE(60.0f);
            in.redundant = Ri(4) == 0;
            HF(Estimate::BuffEffect(sw, in)); HF(Estimate::WardEffect(sw, in, RE(30.0f))); HF(Estimate::SummonEffect(sw, in, RE(60.0f)));
            HF(Estimate::MagickaShare(sw, RE(200.0f), RE(3.0f), RE(300.0f), RE(5.0f), RE(60.0f)));
            const BuffKind bk = static_cast<BuffKind>(Ri(static_cast<int>(kBuffKinds) + 1));
            const int av = Ri(5) == 0 ? 96 + Ri(60) : Ri(30) - 2;
            BuffRoles r; r.melee = Ri(2) == 0; r.ranged = Ri(2) == 0; r.caster = Ri(2) == 0; r.sneaks = Ri(2) == 0;
            HV(ResistAvOf(bk)); HV(IsResist(bk)); HV(IsFortify(bk)); HV(IsRegen(bk)); HV(BaseSkillAv(av)); HV(SkillGroupOf(av)); HV(SkillSchoolOf(av));
            HV(SkillLineOf(av)); HV(BuffUseful(bk, av, r)); HV(BuffUseful(BuffKind::FortifySkill, av, r));
            std::swap(g_s, g_s4c);
        }
        // G4c2: Generate itself over a random Snapshot, ClassGate and Tuning: the full output, base vs new (the hash), and in a G4c2 tree the
        // same Generate on the views and the loud overflow. Its own stream (g_s4d), so every earlier draw and plant keeps its inputs.
        {
            std::swap(g_s, g_s4d);
            Snapshot s;
            RandSnap4c(s);
            if (Ri(4) != 0) { s.self.hpMax = 100.0f + U01() * 400.0f; s.self.hp = s.self.hpMax * U01(); }   // mostly readable maxima: candidates
            if (Ri(40) == 0) {   // rarely a crowd (G4c2: past the fixed scratch lists GeneratedK had then)
                s.foes.resize(static_cast<std::size_t>(17 + Ri(4)));
                for (Combatant& f : s.foes) { RandActor4c(f); f.id = static_cast<std::uint32_t>(10 + Ri(50)); f.hpMax = 100.0f; f.hp = 50.0f; }
            }
            for (Combatant& f : s.foes) if (Ri(3) != 0) { f.hpMax = 50.0f + U01() * 400.0f; f.hp = f.hpMax * U01(); }
            for (Combatant& a : s.allies) if (Ri(3) != 0) { a.hpMax = 50.0f + U01() * 400.0f; a.hp = a.hpMax * U01() * 0.7f; }   // hurt allies: heals
            if (!s.book.entries.empty() && Ri(2) == 0) {   // a kept heal (the moveOnly road when the pass asks and the ally is past its reach)
                SpellEntry& e = s.book.entries.back();
                e.source = SpellSource::Spell; e.drop = Prune::Drop::Keep; e.nature = Prune::Nature::Heal; e.selfDelivery = Ri(3) == 0;
                e.reach = Ri(2) == 0 ? 120.0f : 2000.0f; e.cost = U01() * 30.0f;
                e.concentration = Ri(3) == 0; e.touch = Ri(3) == 0;   // the close-heal safety rule (HealRefused)
                if (s.book.entries.size() >= 3 && Ri(2) == 0) {   // ... and a fast heal beside it (the fallback the rule needs)
                    SpellEntry& h = s.book.entries[1];
                    h = e; h.form = e.form + 1; h.concentration = false; h.touch = false;
                }
            }
            if (s.book.entries.size() >= 2 && Ri(2) == 0) {   // a kept area offense (the area and fire-line guards, the level cap)
                SpellEntry& e = s.book.entries.front();
                e.source = SpellSource::Spell; e.drop = Prune::Drop::Keep; e.nature = Prune::Nature::Offense; e.areaUnits = 150.0f + U01() * 300.0f;
                e.reach = 3000.0f; e.cost = U01() * 30.0f; if (Ri(2) == 0) e.levelCap = static_cast<float>(Ri(40));
                if (Ri(2) == 0) {   // a ranged bolt with foes around its reach (the 1.15 x range veto)
                    e.areaUnits = 0.0f; e.selfDelivery = false; e.touch = false; e.reach = 300.0f + U01() * 700.0f;
                    for (Combatant& f : s.foes) if (Ri(2) == 0) f.dist = e.reach * (0.9f + U01() * 0.5f);
                }
                e.undeadOnly = Ri(4) == 0;
            }
            {   // names (the hash carries every candidate's form and target name)
                static const char* const kNames[] = { "Alda", "Brem", "Cyr", "Dov", "Eki", "Fal", "Gor" };
                s.self.name = kNames[Ri(7)];
                for (Combatant& f : s.foes) f.name = kNames[Ri(7)];
                for (Combatant& a : s.allies) a.name = kNames[Ri(7)];
                for (SpellEntry& e : s.book.entries) e.name = kNames[Ri(7)];
            }
            if (Ri(2) == 0) s.moveAsk = true;
            if (Ri(2) == 0) { s.handBusyLeft = false; s.handBusyRight = false; s.self.mpMax = 100.0f + U01() * 300.0f; s.self.mp = s.self.mpMax * U01(); }
            for (SpellEntry& e : s.book.entries) if (Ri(2) == 0) { e.twoHanded = false; e.measured = true; e.damage = 10.0f + U01() * 60.0f; }
            ClassGate g;
            RandGate4c2(g);
            Tuning tn = base;
            RandTuning4c2(tn);
            const Generated real = Generate(s, g, tn);
            std::vector<std::uint32_t> rec;
            Rec4c2(real, rec);
            HV(rec.size()); for (const std::uint32_t u : rec) HV(u);
            for (const auto* l : { &real.actions, &real.postures, &real.moveOnly })
                for (const Candidate& c : *l) { HV(c.formName.size()); H(c.formName.data(), c.formName.size()); HV(c.targetName.size()); H(c.targetName.data(), c.targetName.size()); }
            if (real.healRefused) ++g4c2HealRefused;
            g4c2Drop[0] += real.droppedCost; g4c2Drop[1] += real.droppedClass; g4c2Drop[2] += real.droppedHand; g4c2Drop[3] += real.droppedTarget;
            ++g4c2Cases; g4c2Actions += static_cast<long>(real.actions.size()); g4c2Postures += static_cast<long>(real.postures.size());
            g4c2MoveOnly += static_cast<long>(real.moveOnly.size());
            g4c2Pairs += static_cast<long>(real.fireBlocked.size() + real.areaBlocked.size() + real.capQueued.size());
            if (static_cast<long>(real.actions.size()) > g4c2Max) g4c2Max = static_cast<long>(real.actions.size());
#if defined(DLLEQ_VIEW4C2) && defined(DLLEQ_ENV5A)
            DllEquiv::ViewStore store;
            const MFO::Iaus::Kernel::SnapView v = store.Of(s);
            const MFO::Iaus::Kernel::TuningView tv = DllEquiv::ViewStore::Of(tn);
            CheckGen5a(v, g, tv, real, rec, view4c2Cases, view4c2Mismatch, overflow4c2Cases, overflow4c2Hit, overflow4c2Wrong);
#endif
            std::swap(g_s, g_s4d);
        }
        std::swap(g_s, g_s5a); EnvCase(); std::swap(g_s, g_s5a);   // G5a
        std::swap(g_s, g_s5b); Board5a(base, gen5a); std::swap(g_s, g_s5b);
        std::swap(g_s, g_s6n); DecideCase(base); std::swap(g_s, g_s6n);   // G6n
        std::swap(g_s, g_s5c); SpotCase(base); std::swap(g_s, g_s5c);   // G5b
        MoveCases5c(base);   // G5c
        std::swap(g_s, g_s6l); LearnCase(); std::swap(g_s, g_s6l);   // G6n: the reach book
        SidestepCase(base);   // K1: its own stream and its own hash
        if ((k + 1) % 1000 == 0) std::printf("cases %ld hash %016llx\n", k + 1, static_cast<unsigned long long>(g_h));
    }
    std::printf("coverage candidates %ld evaluated %ld pruned %ld bad_facts %ld capped %ld verdict_act %ld verdict_hold %ld rolled %ld terms %ld\n",
                nCand, nEval, nPruned, nBad, nCapped, nAct, nHold, nRolled, nTerms);
    std::printf("g4b answers %ld\n", g4bAnswers);
    std::printf("g4c1 answers %ld\n", g4c1Answers);
    std::printf("g4c2 cases %ld actions %ld postures %ld moveOnly %ld pairs %ld max_actions %ld dropped cost %ld class %ld hand %ld target %ld heal_refused %ld\n", g4c2Cases,
                g4c2Actions, g4c2Postures, g4c2MoveOnly, g4c2Pairs, g4c2Max, g4c2Drop[0], g4c2Drop[1], g4c2Drop[2], g4c2Drop[3], g4c2HealRefused);
    std::printf("g5a cases %ld invalid %ld rays %ld blocked %ld walks %ld stopped %ld paths %ld reached %ld drops %ld most_crossings %ld\n", g_env.cases, g_env.invalid,
                g_env.rays, g_env.blocked, g_env.walks, g_env.stopped, g_env.paths, g_env.found, g_env.drops, g_env.crossings);
    std::printf("g5a boards %ld max_actions %ld max_moveOnly %ld named %ld wrong %ld\n", g_gen5a.boards, g_gen5a.maxActions, g_gen5a.maxMove, g_gen5a.named, g_gen5a.namedWrong);
    std::printf("g6n boards %ld ranked %ld most %ld act %ld hold %ld idle %ld empty_pool %ld lights %ld under_heal %ld far %ld asks %ld\n", g_dec.boards, g_dec.rows, g_dec.most, g_dec.act, g_dec.hold,
                g_dec.idle, g_dec.emptyPool, g_dec.lights, g_dec.underHeal, g_dec.far, g_dec.asks);
    std::printf("g6l cases %ld outcomes %ld sequences %ld most %ld restarts %ld combo_over_blow %ld\n", g_learn.cases, g_learn.outcomes, g_learn.seqs, g_learn.most,
                g_learn.restarts, g_learn.combo);
    std::printf("g5b cases %ld generators %ld offered %ld checks %ld passed %ld scores %ld vetoed %ld marks %ld cleared %ld distrusted %ld lit %ld\n", g_spot.cases, g_spot.gens, g_spot.offered,
                g_spot.checks, g_spot.passed, g_spot.scores, g_spot.vetoed, g_spot.marks, g_spot.cleared, g_spot.distrusted, g_spot.lit);
    std::printf("g5c cases %ld windows %ld units %ld spots %ld paths %ld asks %ld answers %ld late %ld commits %ld orders %ld holds %ld view_changed %ld unfinished %ld avoided %ld floods_cut %ld paths_skipped %ld (most %ld) spots_most %ld spots_dropped %ld late_dropped %ld\n", g_move.cases, g_move.windows, g_move.units, g_move.spots,
                g_move.paths, g_move.asks, g_move.answers, g_move.late, g_move.commits, g_move.orders, g_move.holds, g_move.viewChanged, g_move.unfinished, g_move.avoided, g_move.cut, g_move.skipped, g_move.mostPaths, g_move.mostSpots, g_move.dropped, g_move.lateDropped);
    std::printf("total cases %ld hash %016llx\n", cases, static_cast<unsigned long long>(g_h));
#if defined(DLLEQ_VIEW)
    // G4b: the views (kernel/KSnap.h) against the real structs, on stderr (the base tree has no views; plant.sh reads both streams)
    std::fprintf(stderr, "view cases %ld mismatches %ld default_mismatches %d\n", viewCases, viewMismatch, DllEquiv::DefaultMismatches());
#endif
#if defined(DLLEQ_VIEW4C)
    // G4c1: Probe4c on the views (the kit, the perk read, the buff roles) against the real structs
    std::fprintf(stderr, "view4c cases %ld mismatches %ld\n", view4cCases, view4cMismatch);
#endif
#if defined(DLLEQ_VIEW4C2) && defined(DLLEQ_ENV5A)
    // G4c2: Generate on the views (SnapView, TuningView, GeneratedK) against the real output, and the small GeneratedK's loud overflow
    std::fprintf(stderr, "view4c2 cases %ld mismatches %ld\n", view4c2Cases, view4c2Mismatch);
    std::fprintf(stderr, "overflow4c2 cases %ld overflowed %ld wrong %ld\n", overflow4c2Cases, overflow4c2Hit, overflow4c2Wrong);
#endif
#if defined(DLLEQ_ENV5A)
    // G5a: the queries on the kernel's view, with lists at their stated capacity (never refused), with lists too small, and KList.h's functions
    std::fprintf(stderr, "view5a cases %ld mismatches %ld refused %ld\n", g_env.viewed, g_env.mismatch, g_env.refused);
    std::fprintf(stderr, "overflow5a cases %ld refused %ld wrong %ld\n", g_env.tight, g_env.tightRefused, g_env.tightWrong);
    std::fprintf(stderr, "caps5a cases %ld refused %ld fullest %.3f boards %ld mismatches %ld too_small %ld refused %ld scratch %ld wrong %ld\n", g_gen5a.capped, g_gen5a.refused, g_gen5a.fullest,
                 gen5a[0], gen5a[1], gen5a[2], gen5a[3], g_gen5a.scratch, gen5a[4]);
    std::fprintf(stderr, "terms5a wrong %ld, boards that fill a term: swings %ld holds %ld regroups %ld guards %ld decasts %ld drinks %ld buffs %ld casts %ld\n", g_gen5a.termWrong, g_gen5a.full[0],
                 g_gen5a.full[1], g_gen5a.full[2], g_gen5a.full[3], g_gen5a.full[4], g_gen5a.full[5], g_gen5a.full[6], g_gen5a.full[7]);
#if defined(DLLEQ_SOLIDS)
    std::fprintf(stderr, "solids rays %ld blocked %ld wrong %ld hash %016llx\n", g_env.solidRays, g_env.solidHits, g_env.solidWrong, static_cast<unsigned long long>(g_env.solidHash));
#endif
    std::fprintf(stderr, "list5a cases %ld wrong %ld\n", g_env.lists, g_env.listWrong);
#endif
#if defined(DLLEQ_DECIDE6N)
    // G6n: the kernel's entries at CapsFor's capacities against the host's answers, with one list too small (hits by list: ranked order key pos rows slot eligible
    // scores far rows lights farRows), and the ask list
    std::fprintf(stderr, "view6n cases %ld mismatches %ld refused %ld open %ld cluster %ld\n", g_dec.viewed, g_dec.mismatch, g_dec.refused, g_dec.open, g_dec.cluster);
    std::fprintf(stderr, "overflow6n cases %ld wrong %ld refused", g_dec.tight, g_dec.tightWrong); for (const long x : g_dec.tightHit) std::fprintf(stderr, " %ld", x); std::fprintf(stderr, "\n");
    std::fprintf(stderr, "ask6n cases %ld wrong %ld refused %ld\n", g_dec.ask, g_dec.askWrong, g_dec.askRefused);
#endif
#if defined(DLLEQ_LEARN6N)
    // G6n: the kernel's reach book against the host's, with one list too small (hits by list: weapons seqs), and ComboEdge under shuffled insertions
    std::fprintf(stderr, "view6l cases %ld mismatches %ld refused %ld copies %ld\n", g_learn.viewed, g_learn.mismatch, g_learn.refused, g_learn.copies);
    std::fprintf(stderr, "overflow6l cases %ld wrong %ld refused %ld %ld\n", g_learn.tight, g_learn.tightWrong, g_learn.tightHit[0], g_learn.tightHit[1]);
    std::fprintf(stderr, "shuffle6l cases %ld wrong %ld moved %ld\n", g_learn.shuffles, g_learn.shuffleWrong, g_learn.moved);
#endif
#if defined(DLLEQ_SPOT5B)
    // G5b: the spot, trust, light and score bodies on the kernel twins at CapsFor's capacities, with one working list too small, and KList.h's map, set and erase
    std::fprintf(stderr, "view5b cases %ld mismatches %ld refused %ld octants_full %ld exits_cut %ld\n", g_spot.viewed, g_spot.mismatch, g_spot.refused, g_spot.octFull, g_spot.exitFull);
    std::fprintf(stderr, "overflow5b cases %ld refused %ld wrong %ld\n", g_spot.tight, g_spot.tightRefused, g_spot.tightWrong);
    std::fprintf(stderr, "list5b cases %ld wrong %ld\n", g_spot.lists, g_spot.listWrong);
#endif
#if defined(DLLEQ_MOVE5C)
    // G5c: the pass on one kernel job over all its windows, on a job with one capacity too small, and a block too small for its job
    std::fprintf(stderr, "view5c cases %ld mismatches %ld refused %ld copies %ld carves %ld carve_wrong %ld%s%s\n", g_move.viewed, g_move.mismatch, g_move.refused, g_move.copies, g_move.carves, g_move.carveWrong, g_move.first.empty() ? "" : " first ", g_move.first.c_str());
    std::fprintf(stderr, "overflow5c cases %ld refused %ld wrong %ld\n", g_move.tight, g_move.tightRefused, g_move.tightWrong);
    std::fprintf(stderr, "list5c cases %ld wrong %ld\n", g_move.lists, g_move.listWrong);
#endif
    SidestepReport();   // K1
#if defined(MFO_SORT_CHECK) && defined(DLLEQ_ENV5A)
    std::fprintf(stderr, "sorttie %ld nan %ld\n", g_sortTies, g_sortNaN);
#endif
    return 0;
}
