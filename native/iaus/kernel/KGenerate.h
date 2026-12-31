#pragma once
// native/iaus/kernel/KGenerate.h -- THE CANDIDATE GENERATOR in the KERNEL SUBSET (GPU slice G4c2, Docs/research/2026-12/gpu-sim-plan.md 4 and 8;
// marth 2026-12-16, option A: one text, templated over the snapshot type). iaus/Generate.h is still the contract (what is generated, the P1-P3
// pruning, the facts, the lifetime); this file is its body.
//
// MOVED, NOT REWRITTEN from iaus/Generate.cpp: its anonymous namespace (Pct, Readable, Between, Note, Ctx and every family's generator: Swings,
// Holds, Decasts, Guards, Regroups, the worth-the-gold readers, Drinks, BuffPotions, the cast gates, Postures, Casts) is namespace GenK here, and
// Generate's body is GenK::GenerateInto. iaus/Generate.cpp's Generate is one call of it with the DLL's own types (no copy: Snapshot, Tuning and
// Generated themselves), so the DLL, the harness and the CPU sim run the very text they ran before; a GPU / slot-world build instantiates it with
// the views (kernel/KSnap.h SnapView, kernel/KTuning.h TuningView) and a GeneratedK (below), through GenK::TryGenerate.
// The spelling changes (tools: _agentlogs/mfo/gpu-g4c2-scripts/gen.py regenerates this file from the base text and logs each one with its count):
//   MFO_HD; a function of Ctx is a template over it (X); a reader of a Snapshot / SpellEntry / Combatant / Tuning is a template over that type
//   (the contracts, kernel/KSnap.h and kernel/KTuning.h); a parameter list of foes (std::vector<const Combatant*>) is any range of foe pointers
//   (FoeList); a loop's or a lambda's `const Combatant&` / `const SpellEntry&` / `const PotionBuff&` / `const Kit&` and a local `Candidate` ->
//   `auto`, a local `const Combatant*` -> the snapshot's element (X::C); std::isfinite -> K::IsFinite, std::sqrt -> K::Sqrt (G3), std::clamp ->
//   Prune::ClampStd (G4a; lo <= hi at every call here, all constants); std::find over a list of ids -> Kernel::Contains (G4c1);
//   std::array<bool, kSchools> -> bool[kSchools]; std::move(candidate) -> the candidate (a Candidate is trivially copyable: Ctx asserts it, so
//   the copy is the move); EmergencyLevel -> Kernel::EmergencyLevelOf (its one text, kernel/KTuning.h); Prune::TopFoes -> Kernel::TopFoesOf
//   (the same cut over TopFoesInto); the display names (Candidate::formName / targetName, string_views into the snapshot) are written through
//   SetFormName / SetTargetName (a GPU candidate has none and a view carries no name: then they write nothing).
// THE LISTS. Every list Generate builds is a GenList<G, T, N>: the output type's own choice. The DLL's Generated says std::vector (unbounded, as
//   before: nothing the game can meet is ever refused); a GeneratedK's are kernel/KList.h's bounded lists, which REFUSE LOUDLY past their capacity:
//   the element is not stored, the list's sticky `overflow` is set, and TryGenerate returns false, so the caller must refuse the WHOLE result (never a
//   silent truncation, plan trap 4). N > 0 in a GenList: a bound of the code, stored inside (CapVec). N = 0: a bound of the JOB's input, stored by the
//   caller (SpanVec). The scratch lists (the readable foes, the relevance rows, the party) come from the output's slots (ScratchList, GenSlot; the
//   host's are fresh vectors) and fold their flag into GeneratedK::scratchOverflow (FoldOverflow).
//   Two lists are bounded by the code itself and are fixed arrays for every caller: the kept foes (Ctx::top, at most Prune::kTopFoes) and the
//   per-kept-foe best spell (bestOn / bestRaw in Casts, indexed by them).
// THE CAPACITIES (GenCaps, GPU slice G5a; MFO-B1011). Never a measured maximum: GenTermsOf / CapsFor count the push sites below, loop nest by loop nest, over the
//   largest board the job can show (GenShape: GenShapeOf reads one snapshot, Merge keeps the larger of two). With K = min(foes, kTopFoes), P = allies + 1:
//     actions     Swings 3 K + 1, Holds 2, Regroups allies, Guards K + 5, Decasts lights, Drinks 3 (a pool's potion OR its food), BuffPotions
//                 (kBuffKinds - 1) + kSkillLines, Casts: offense and control K an entry, heal and buff P an entry, every other nature 1
//     moveOnly / moveOnlySight   heal entries x allies (himself is never out of his own reach; counted with P all the same)
//     fireBlocked / areaBlocked / capQueued   one a (offense or control entry, kept foe) each. capQueued may hold a pair a later test drops, so it does
//                 NOT follow the actions (MFO-B1015): the pair is its own bound
//     postures    4: one a carried category (melee, bow / crossbow, staff, silver), a bound of the code: kGenPostures
//     the scratch lists   foes, and P for the party
//   TO ADD a push site: its term in GenTermsOf. The fuzz (tools/gpu/dllequiv, stderr `caps5a`) draws boards at their CapsFor and must never see a refusal.
// TO CHANGE what is generated: here (the one text). TO READ another snapshot or tuning member: its contract first (kernel/KSnap.h, KTuning.h).
// The sim's knob kRangeVeto (Casts) lives here now (tools/iaus_sim/run.sh and const_probe.sh map it to this file).
#include "iaus/kernel/KAreaCensus.h"
#include "iaus/kernel/KBuff.h"
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KDisengage.h"
#include "iaus/kernel/KEstimate.h"
#include "iaus/kernel/KLight.h"
#include "iaus/kernel/KList.h"
#include "iaus/kernel/KPrune.h"
#include "iaus/kernel/KReach.h"      // Reach::kGate (SwingReach)
#include "iaus/kernel/KReposition.h"
#include "iaus/kernel/KSidestep.h"
#include "iaus/kernel/KSnap.h"
#include "iaus/kernel/KSpellWorth.h"
#include "iaus/kernel/KTuning.h"
#include "iaus/kernel/KTypes.h"
#include "iaus/kernel/KWorth.h"

#include <algorithm>   // std::max: constexpr, so host and device
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>     // std::declval (the type aliases only)

// ── 1. The plain rows of the output (MOVED VERBATIM from iaus/Generate.h; Generated::AreaBlocked is GenAreaBlocked there now) ──────────────────
namespace MFO::Iaus {

    // G10 (design 1.5): the (spell, target) pairs of the first a_n ranked cast-offense / cast-control candidates of
    // a decision. The engine side asks cast/WillWork for these only, so the next lap has their answers.
    struct SpellTarget {
        std::uint32_t spell = 0;
        std::uint32_t target = 0;
        bool operator==(const SpellTarget&) const = default;
    };
    // G10's ask list row (iaus/Generate.h NextAskList says how it is kept; G6n: moved verbatim from there).
    struct AskedPair {
        SpellTarget pair;
        bool        refused = false;   // its last answer was No
        double      lastNo = 0.0;      // when (seconds, the caller's monotonic clock)
        bool operator==(const AskedPair&) const = default;
    };

    // M2 (AreaCensus.h): the area casts a bystander closed this lap (bystander 0 = the picture was not readable), for the [area-guard] line
    struct GenAreaBlocked { std::uint32_t spell = 0, foe = 0, bystander = 0; AreaKind kind = AreaKind::Person; float dist = 0.0f, radius = 0.0f; };

    // A GeneratedK's (spell form, foe id) row of fireBlocked (Generated keeps its std::pair: the same two members, in the same order).
    struct GenFirePair { std::uint32_t first = 0, second = 0; };

}

// ── 2. The lists and the GPU output ────────────────────────────────────────────────────────────────────────────────────────────────────────
namespace MFO::Iaus::Kernel {

    inline constexpr int kGenPostures = 4;    // Generated::postures: one a carried category

    // An InlineVec with the spelling of the std::vector it stands for (kernel/KList.h CapVec since G5a; the name G4c2 gave it).
    template <class T, int N>
    using GenVec = Kern::CapVec<T, N>;

    // The output type's list of T: G::List<T, N>. N > 0: at most N elements, a bound of the code. N = 0: the job's input bounds it (GenCaps).
    template <class G, class T, int N>
    using GenList = typename G::template List<T, N>;

    // The scratch lists a job's input bounds: the output carries their storage (GeneratedK::Slot), the DLL's are fresh vectors (GenK::ScratchList).
    enum class GenSlot { Foes, Rel, RelNear, RelFar, IdxNear, IdxFar, Party };

    // The largest board a job shows Generate: how many of each thing CapsFor's loop nests run over.
    struct GenShape {
        int foes = 0, allies = 0;     // listed, readable or not
        int lights = 0;               // the live lights on him and his allies together
        int strikes = 0;              // book entries of nature offense or control, staves and dropped ones included
        int heals = 0, buffs = 0;     // of nature heal, of nature buff
        int others = 0;               // every other nature
    };
    [[nodiscard]] MFO_HD constexpr GenShape Merge(const GenShape& a, const GenShape& b) {
        return { (std::max)(a.foes, b.foes), (std::max)(a.allies, b.allies), (std::max)(a.lights, b.lights), (std::max)(a.strikes, b.strikes), (std::max)(a.heals, b.heals),
                 (std::max)(a.buffs, b.buffs), (std::max)(a.others, b.others) };
    }
    template <SnapContract S>
    [[nodiscard]] MFO_HD inline GenShape GenShapeOf(const S& a_s) {
        GenShape o;
        for ([[maybe_unused]] const auto& f : a_s.foes) ++o.foes;
        for ([[maybe_unused]] const auto& l : a_s.self.lights) ++o.lights;
        for (const auto& a : a_s.allies) { ++o.allies; for ([[maybe_unused]] const auto& l : a.lights) ++o.lights; }
        for (const auto& e : a_s.book.entries) {
            if (e.nature == Prune::Nature::Offense || e.nature == Prune::Nature::Control) ++o.strikes;
            else if (e.nature == Prune::Nature::Heal) ++o.heals;
            else if (e.nature == Prune::Nature::Buff) ++o.buffs;
            else ++o.others;
        }
        return o;
    }

    // The actions each generator can push for a board: its push sites, counted (THE CAPACITIES above; the fuzz checks every term by candidate family).
    struct GenTerms { int swings = 0, holds = 0, regroups = 0, guards = 0, decasts = 0, drinks = 0, buffs = 0, casts = 0; };
    [[nodiscard]] MFO_HD constexpr int KeptFoes(const GenShape& a_b) { return a_b.foes < static_cast<int>(Prune::kTopFoes) ? a_b.foes : static_cast<int>(Prune::kTopFoes); }
    [[nodiscard]] MFO_HD constexpr GenTerms GenTermsOf(const GenShape& a_b) {
        const int k = KeptFoes(a_b);
        GenTerms o;
        o.swings = 3 * k + 1;
        o.holds = 2;
        o.regroups = a_b.allies;
        o.guards = k + 5;   // GiveGround, Disengage, BackOff, Sidestep (beside a run that may not start yet), Block; Bash a kept foe
        o.decasts = a_b.lights;
        o.drinks = 3;
        o.buffs = static_cast<int>(kBuffKinds) - 1 + static_cast<int>(kSkillLines);
        o.casts = a_b.strikes * k + (a_b.heals + a_b.buffs) * (a_b.allies + 1) + a_b.others;
        return o;
    }
    struct GenCaps { int actions = 0, moveOnly = 0, pairs = 0, foes = 0, party = 0; };
    [[nodiscard]] MFO_HD constexpr GenCaps CapsFor(const GenShape& a_b) {
        const GenTerms n = GenTermsOf(a_b);
        GenCaps c;
        c.actions = n.swings + n.holds + n.regroups + n.guards + n.decasts + n.drinks + n.buffs + n.casts;
        c.moveOnly = a_b.heals * (a_b.allies + 1);
        c.pairs = a_b.strikes * KeptFoes(a_b);
        c.foes = a_b.foes;
        c.party = a_b.allies + 1;
        return c;
    }

    // Generate's output for a GPU / slot-world caller: Generated's members, the candidates POD (CandidateCore: the scorer's part; a view has no names
    // to point at), the lists in the caller's storage (CarveGenerated). Filled by GenK::TryGenerate, which resets it first and says whether it is whole.
    struct GenScalars {
        float worstPartyHp = 1.0f;
        float emergency = 0.0f;
        bool  selfUnreadable = false;
        std::size_t foesSeen = 0;
        std::size_t foesKept = 0;
        bool  closeRefused = false;
        bool  closeRefusing = false;
        bool  postureNoCurrentTarget = false;
        bool  spellsHold = false;
        bool  healRefused = false;
        std::uint16_t perFamily[kFamilies] = {};
        std::uint16_t droppedCost = 0, droppedClass = 0, droppedHand = 0, droppedTarget = 0;
        bool  scratchOverflow = false;   // a scratch list (the readable foes, the relevance rows, the party) refused an element
    };
    template <class T, int N>
    struct GenListK { using type = Kern::CapVec<T, N>; };
    template <class T>
    struct GenListK<T, 0> { using type = Kern::SpanVec<T>; };
    struct GeneratedK : GenScalars {
        template <class T, int N>
        using List = typename GenListK<T, N>::type;
        List<CandidateCore, 0> actions;
        List<CandidateCore, kGenPostures> postures;
        List<CandidateCore, 0> moveOnly;
        List<Sight, 0>         moveOnlySight;
        List<GenFirePair, 0>    fireBlocked;
        List<GenAreaBlocked, 0> areaBlocked;
        List<SpellTarget, 0>    capQueued;
        // the scratch lists' storage
        List<const CombatantView*, 0> foes, party;
        List<Prune::FoeIn, 0> rel, relNear, relFar;
        List<std::size_t, 0>  idxNear, idxFar;
        template <GenSlot W>
        [[nodiscard]] MFO_HD auto Slot() const {
            if constexpr (W == GenSlot::Foes) return foes;
            else if constexpr (W == GenSlot::Party) return party;
            else if constexpr (W == GenSlot::Rel) return rel;
            else if constexpr (W == GenSlot::RelNear) return relNear;
            else if constexpr (W == GenSlot::RelFar) return relFar;
            else if constexpr (W == GenSlot::IdxNear) return idxNear;
            else return idxFar;
        }
        [[nodiscard]] MFO_HD bool Overflowed() const {
            return scratchOverflow || actions.overflow || postures.overflow || moveOnly.overflow || moveOnlySight.overflow || fireBlocked.overflow
                   || areaBlocked.overflow || capQueued.overflow;
        }
        MFO_HD void Reset() {   // empty again, storage and capacities kept
            static_cast<GenScalars&>(*this) = GenScalars{};
            actions.Reset(); postures.Clear(); moveOnly.Reset(); moveOnlySight.Reset(); fireBlocked.Reset(); areaBlocked.Reset(); capQueued.Reset();
        }
    };
    // The lists cut from one block (a Carver with no block: only the size it needs).
    [[nodiscard]] MFO_HD inline GeneratedK CarveGenerated(Kern::Carver& a_c, const GenCaps& a_caps) {
        GeneratedK g;
        g.actions = a_c.Take<CandidateCore>(a_caps.actions); g.moveOnly = a_c.Take<CandidateCore>(a_caps.moveOnly); g.moveOnlySight = a_c.Take<Sight>(a_caps.moveOnly);
        g.fireBlocked = a_c.Take<GenFirePair>(a_caps.pairs); g.areaBlocked = a_c.Take<GenAreaBlocked>(a_caps.pairs); g.capQueued = a_c.Take<SpellTarget>(a_caps.pairs);
        g.foes = a_c.Take<const CombatantView*>(a_caps.foes); g.party = a_c.Take<const CombatantView*>(a_caps.party);
        g.rel = a_c.Take<Prune::FoeIn>(a_caps.foes); g.relNear = a_c.Take<Prune::FoeIn>(a_caps.foes); g.relFar = a_c.Take<Prune::FoeIn>(a_caps.foes);
        g.idxNear = a_c.Take<std::size_t>(a_caps.foes); g.idxFar = a_c.Take<std::size_t>(a_caps.foes);
        return g;
    }

    // Prune::TopFoes (iaus/Prune.h, the host's) over any list of FoeIn rows with data() / size(): the indices of the a_keep most relevant, most
    // relevant first. The same cut (TopFoesInto) into the same number of slots, min(rows, a_keep); a_keep is never above kTopFoes here.
    using TopIdx = Kern::InlineVec<std::size_t, static_cast<int>(Prune::kTopFoes)>;
    template <class L>
    [[nodiscard]] MFO_HD inline TopIdx TopFoesOf(const L& a_rel, std::size_t a_keep = Prune::kTopFoes) {
        int idx[Prune::kTopFoes] = {};
        std::size_t cap = a_rel.size() < a_keep ? a_rel.size() : a_keep;
        if (cap > Prune::kTopFoes) cap = Prune::kTopFoes;
        const int n = Prune::TopFoesInto(Kern::KSpan<const Prune::FoeIn>(a_rel.data(), static_cast<int>(a_rel.size())), Kern::KSpan<int>(idx, static_cast<int>(cap)));
        TopIdx out;
        for (int i = 0; i < n; ++i) out.Push(static_cast<std::size_t>(idx[i]));
        return out;
    }

}

// ── 3. Generate.cpp's anonymous namespace (namespace GenK) ─────────────────────────────────────────────────────────────────────────────────
namespace MFO::Iaus {

    namespace GenK {

        // The display names: a Candidate's string_views into the snapshot (the DLL, the harness, the sim). A GPU candidate (CandidateCore) has
        // no name members and a view carries no name: then nothing is written.
        template <class Cand, class Src>
        MFO_HD inline void SetTargetName(Cand& a_c, const Src& a_src) {
            if constexpr (requires { a_c.targetName = a_src.name; }) a_c.targetName = a_src.name;
        }
        template <class Cand, class Src>
        MFO_HD inline void SetFormName(Cand& a_c, const Src& a_src) {
            if constexpr (requires { a_c.formName = a_src.name; }) a_c.formName = a_src.name;
        }
        // An empty scratch list of type L: over the output's storage for slot W where it has one (GeneratedK), else L's own (the DLL: a new vector).
        template <class L, Kernel::GenSlot W, class G>
        [[nodiscard]] MFO_HD inline L ScratchList([[maybe_unused]] const G& a_out) {
            if constexpr (requires { a_out.template Slot<W>(); }) return a_out.template Slot<W>();
            else return L{};
        }
        // A bounded scratch list that refused an element refuses the whole GeneratedK (Overflowed). The DLL's lists (std::vector) never refuse.
        template <class G, class L>
        MFO_HD inline void FoldOverflow(G& a_out, const L& a_list) {
            if constexpr (requires { a_list.overflow; a_out.scratchOverflow; }) { if (a_list.overflow) a_out.scratchOverflow = true; }
        }

    }

}

namespace MFO::Iaus {

    namespace GenK {   // Generate.cpp's anonymous namespace (a header has none: G4c2)

        using Prune::Finite;
        using Prune::SafeRatio;

        MFO_HD inline float Pct(float a_cur, float a_max) { return Prune::ClampStd(SafeRatio(a_cur, a_max, 1.0f), 0.0f, 1.0f); }
        template <Kernel::CombatantContract C>
        MFO_HD inline bool  Readable(const C& a_u) { return K::IsFinite(a_u.hpMax) && a_u.hpMax > 0.0f; }

        template <Kernel::CombatantContract C>
        MFO_HD inline float Between(const C& a_a, const C& a_b) {
            const float dx = a_a.x - a_b.x, dy = a_a.y - a_b.y, dz = a_a.z - a_b.z;
            const float d = K::Sqrt(dx * dx + dy * dy + dz * dz);
            return K::IsFinite(d) ? d : 1.0e9f;   // an unreadable position is "far", never "inside the area"
        }

        template <class L>
            requires Kernel::KListOf<L, SpellTargetNote>
        MFO_HD inline Tri Note(const L& a_notes, std::uint32_t a_spell, std::uint32_t a_target) {
            for (const auto& n : a_notes)
                if (n.spell == a_spell && n.target == a_target) return n.answer;
            return Tri::Unknown;
        }

        template <class S, class T, class G>
        struct Ctx {
            using C = Kernel::ActorOf<S>;                                    // Combatant / CombatantView
            using E = Kernel::EntryOf<Kernel::BookOf<S>>;                   // SpellEntry / SpellEntryView
            using Cand = Kernel::KElem<decltype(std::declval<G&>().actions)>;   // Candidate / CandidateCore
            using Foes = Kernel::GenList<G, const C*, 0>;     // the readable foes (Generate) and a FoeList of none (BestHealRateOn)
            using Party = Kernel::GenList<G, const C*, 0>;    // himself and the readable allies (Casts)
            static_assert(std::is_trivially_copyable_v<Cand>, "a candidate is copied where Generate.cpp moved it: the same bits only if trivially copyable");
            const S&  s;
            const ClassGate& g;
            const T&    t;
            G&       out;
            float selfHp = 1.0f, selfSp = 1.0f, selfMp = 1.0f;
            int   foeCount = 0;
            int   partyCount = 1;
            Kernel::GenList<G, const C*, static_cast<int>(Prune::kTopFoes)> top;   // the P3 cut, most relevant first
            float pressure = 0.0f;               // feat/consumables: the kept foes' pressure on him (iaus/ConsumableWorth.h), 0..1
            float castsWanted = -1.0f;           // feat/consumables: the casts of his best measured spell the fight still asks for (Drinks); < 0 = unknown
            // estimates (iaus/Estimate.h); unknown = +inf / 0
            float selfIncoming = 0.0f;
            bool  closeRefusing = false;         // a Mage-line class that does not survive closing AND has a non-close castable offense to fall back to: close spells are refused (Casts, CanCastOffense)
            bool  casterLine = false;            // ClassGate::casterLine, resolved (marth 2026-11-13: Mage line only)
            float selfTtl = kInf;
            float playerTtl = kInf;
            // G2 Layer 1 (iaus/Hide.h): hidden from every listed foe while he sneaks (Yes), seen by one (No), or not known.
            Tri  unseen = Tri::Unknown;
            bool hold = false;          // the hold row stands: unseen Yes, a weapon posture
            bool strikeReady = false;   // some unaware foe is in reach (melee) or in sight (bow): the blow from stealth is ready
            bool holdQuiet = false;     // hold && !strikeReady: nothing LOUD is generated (no taunt, no cast whose sound the engine emits)
            bool guard = false;         // batch I item 4: a held guard stands (Snapshot::guardHeld): nothing that would drop it is generated
            bool fleeRun = false;       // card G3: a non-sneak flee run stands: no offense is generated, his own heals are boosted
            // An unaware foe he could strike now. Melee: inside the swing reach and not airborne beyond it; bow: in the
            // follower's own ray and inside the chase cap. A caster's posture (None / Staff) never holds or strikes.
            [[nodiscard]] MFO_HD bool StrikeReady(const C& a_foe) const { return Reposition::StrikeReady(s, a_foe); }

            MFO_HD void Push(const Cand& a_c) {
                ++out.perFamily[static_cast<std::size_t>(a_c.family)];
                if (a_c.family == Family::Posture) out.postures.push_back(a_c); else out.actions.push_back(a_c);   // a GeneratedK's two lists are two types: no ?: over them
            }
            // The reach of a swing he times himself (PowerAttack, Bash): the learned sequence reach when there is one (ruling Q68,
            // marth 2026-11-17), else fMeleeReach (MFO-B687).
            [[nodiscard]] MFO_HD float SwingReach(const C& a_foe) const {
                // The sequence he would start (comboEdge, lunge included) + this foe's radius, as the swing gate's x kGate;
                // fMeleeReach while nothing is learned (MFO-B687: an unknown learner must not switch the range test off).
                if (Finite(s.comboEdge, 0.0f) > 0.0f) return (std::max)(0.0f, Reposition::ComboReach(s, a_foe) * Reach::kGate);
                return (std::max)(0.0f, Finite(s.meleeReach, 0.0f));
            }
            // What every family may read about the follower and the fight.
            MFO_HD void Common(Facts& f) const {
                f.selfHp = selfHp;
                f.selfStamina = selfSp;
                f.selfMagicka = selfMp;
                f.combatSec = (std::max)(0.0f, Finite(s.combatSec, 0.0f));
                f.foeCount = foeCount;
                f.partyCount = partyCount;
                f.emergency = out.emergency;
                f.selfTtl = selfTtl;
                f.mortal = s.mortal;
                f.selfSneaking = s.selfSneaking;
                f.unseen = unseen;
                f.strikeReady = strikeReady;
            }
            MFO_HD void Foe(Facts& f, const C& a_foe, bool a_ownRay) const {
                f.dist = (std::max)(0.0f, Finite(a_foe.dist, 0.0f));
                f.sight = a_ownRay ? a_foe.sight : a_foe.sightEngine;
                f.occludedSec = Finite(a_ownRay ? a_foe.occludedSec : a_foe.occludedSecEngine, 0.0f);   // the age of the ray f.sight reads
                f.foeLevelRatio = SafeRatio(static_cast<float>(a_foe.level), static_cast<float>(s.self.level), 1.0f);
                f.foeHpPct = Pct(a_foe.hp, a_foe.hpMax);
                f.foeCaster = a_foe.caster;
                f.foeOnMe = a_foe.targetId != 0 && a_foe.targetId == s.self.id;
                f.foeOnCompanion = Kernel::FoeOnCompanion(a_foe);
                f.companionTarget = Kernel::IsCompanionTarget(s, a_foe.id);
                // The player's closeness to death belongs to the foe that is on him: only there (a taunt) does it say which foe to pull.
                f.playerTtl = a_foe.targetId != 0 && a_foe.targetId == s.playerId ? playerTtl : kInf;
                f.currentTarget = s.currentTargetId != 0 && a_foe.id == s.currentTargetId;
                f.foeBlocking = a_foe.blocking;
                f.foeStronger = a_foe.level > s.self.level;
                f.foeControlled = a_foe.paralysed || a_foe.fleeing;
                f.foeHelpless = a_foe.paralysed;
                f.foeTaunted = a_foe.taunted;
                f.foeOutOfMeleeReach = a_foe.outOfMeleeReach;
                f.foeChaseWaived = a_foe.chaseWaived || a_foe.noApproach;   // noApproach: the same clamp, a shot past the cap (11-17 A3)
                f.foeUnholy = a_foe.unholy;
                f.foeUnaware = a_foe.detectsMe == Tri::No ? Tri::Yes : (a_foe.detectsMe == Tri::Yes ? Tri::No : Tri::Unknown);
            }
            MFO_HD Cand Make(Family a_f, const C* a_target) const {
                Cand c;
                c.family = a_f;
                if (a_target) { c.target = a_target->id; SetTargetName(c, *a_target); }
                Common(c.f);
                return c;
            }
        };

        // ── attack / power attack / taunt / retreat ──────────────────────────────────────────────────────
        template <class X>
        MFO_HD inline void Swings(X& x) {
            const auto& s = x.s;
            if (x.fleeRun) return;   // card G3: during the flee he heals, he does not swing, shout or start another retreat
            const bool ranged = s.drawn == PostureKind::Bow || s.drawn == PostureKind::Staff;
            const bool melee  = s.drawn == PostureKind::Melee || s.drawn == PostureKind::Silver;
            // 11-17 field: a blade prefers a foe he can reach. An unreachable one (Reposition::MeleeUnreachableNow) is named only when no listed
            // foe is reachable (then the engine's own pursuit and the occluded approach are all there is).
            bool anyReachable = false;
            const auto skipped = [&](const auto& f) { return f.noApproach && !Reposition::InWeaponRange(s, f.dist, x.t.bowWeaponRange); };
            if (melee) for (const auto* f : x.top) if (!skipped(*f) && !Reposition::MeleeUnreachableNow(s, *f)) { anyReachable = true; break; }
            for (const auto* foe : x.top) {
                if (melee && anyReachable && Reposition::MeleeUnreachableNow(s, *foe)) continue;
                // 11-17 A3: a foe kept past the chase cap (noApproach) is shot at inside the bow's range and read by the Retreat family; nothing
                // else is named on it (no chase, no melee pick, no taunt): the cap limits movement, not shots.
                if (skipped(*foe)) continue;
                // G2 Layer 1: while the hold row stands (he sneaks, no listed foe detects him) a blow is named only on a foe he
                // can strike now. An unaware foe still out of reach is waited for, not chased: the chase is the noise.
                const bool holdsOff = x.hold && foe->detectsMe == Tri::No && !x.StrikeReady(*foe);
                // Today's reach gate: a melee-only follower never names a foe airborne out of his swing.
                if (x.guard) break;   // a held guard: no blow, no taunt (Fire refuses them; his Retreat below is not one)
                if (!holdsOff && !(s.meleeOnly && foe->outOfMeleeReach)) {
                    auto c = x.Make(Family::Attack, foe);
                    x.Foe(c.f, *foe, ranged);
                    c.role = ranged ? RoleTag::Ranged : RoleTag::Melee;
                    c.f.meleeRange = !ranged;
                    if (!ranged) c.f.chase = (std::max)(0.0f, Finite(s.chaseCap, 0.0f));   // act.attack names the target; the engine closes
                    c.f.reach = (std::max)(0.0f, ranged ? Finite(s.chaseCap, 0.0f) : Reposition::ComboReach(s, *foe));
                    x.Push(c);
                }
                if (!holdsOff && x.g.powerAttack && melee && !foe->outOfMeleeReach) {
                    auto c = x.Make(Family::PowerAttack, foe);
                    x.Foe(c.f, *foe, false);
                    c.role = RoleTag::Melee;
                    c.f.meleeRange = true;
                    c.f.reach = x.SwingReach(*foe);
                    // The class row's cooldown; a class with no declared one (and the tree OFF, marth Q63) gets the
                    // tuning floor, so "any follower may power attack" is never "every lap".
                    const float rowCd = (std::max)(0.0f, Finite(x.g.powerCooldownSec, 0.0f));
                    c.f.hardCooldownSec = rowCd > 0.0f ? rowCd : (std::max)(0.0f, Finite(x.t.rowlessPowerCooldownSec, 0.0f));
                    x.Push(c);
                }
                const bool onParty = Kernel::FoeOnCompanion(*foe);
                // Card I6 (sim finding R1): no candidate while his own taunt is in flight or still holds a foe (the
                // executor refuses then), the FoeTaunted gate reads Combatant::taunted (filled from the Taunt
                // module's own pins), and the taunt carries a HARD cooldown: the class row's, else the tuning floor.
                if (s.tauntEnabled && !s.tauntBusy && x.g.taunt && s.meleeInRightHand && onParty && !x.holdQuiet) {   // G2: a shout is noise
                    auto c = x.Make(Family::Taunt, foe);
                    x.Foe(c.f, *foe, false);
                    c.f.meleeRange = false;
                    c.f.reach = (std::max)(0.0f, Finite(s.tauntReach, 0.0f));
                    const float rowCd = (std::max)(0.0f, Finite(x.g.tauntCooldownSec, 0.0f));
                    c.f.hardCooldownSec = rowCd > 0.0f ? rowCd : (std::max)(0.0f, Finite(x.t.rowlessTauntCooldownSec, 0.0f));
                    // What he would be taking with this foe on him too (a foe already on him adds nothing).
                    c.f.tauntTtl = Estimate::Ttl(s.self.hp, x.selfIncoming + (foe->targetId == s.self.id ? 0.0f : Estimate::Dps(*foe, s.self)));
                    c.f.tauntChance = Estimate::TauntChance(s.self.level, foe->level);   // ruling Q69
                    x.Push(c);
                }
            }
            if (x.g.disengage && x.foeCount > 0) {
                auto c = x.Make(Family::Retreat, nullptr);
                c.f.disengageClass = true;
                c.f.rangedDrawn = ranged;
                c.f.threatTtl = Estimate::Ttl(s.self.hp, Estimate::ThreatOn(s, s.self));
                for (const auto& f : s.foes)   // the nearest foe on him that has to close to hurt him
                    if (f.targetId != 0 && f.targetId == s.self.id && !f.caster && !f.rangedWeapon && !f.paralysed && !f.fleeing && K::IsFinite(f.dist))
                        c.f.meleeThreatDist = K::Min(c.f.meleeThreatDist, (std::max)(0.0f, f.dist));
                x.Push(c);
            }
        }

        // ── G2 Layer 1: the hold row (Family::Sneak). He sneaks and no listed foe's group detects him: stay still and quiet
        // (no attack, no cast, no chase; MFO names nothing, the Wait idiom). It stands only while no blow from stealth is ready
        // (Cons::HoldStill gates it to 0 the moment one is); then the Attack / Power attack on that foe carry Cons::BoostStrike
        // and the engine's own sneak attack does the damage. No actor value is written anywhere.
        template <class X>
        MFO_HD inline void Holds(X& x) {
            if (!x.hold) return;
            auto c = x.Make(Family::Sneak, nullptr);
            if (x.s.self.light >= 0.0f) c.f.selfLight = x.s.self.light;   // S4: standing in the light is a worse place to hold
            x.Push(c);
            // G18 (batch I item 5, marth 11-12 Q-SIM-3): the hold row has no exit. Hidden with no blow ready, he steps quietly toward a foe
            // that does not detect him to gain a strike (blade) or a line of fire (bow), staying hidden: a short H3 run (Concealment Kind::Step)
            // to a point the main thread picked. Only with a fresh point; it outranks the hold row (Catalogue aw), so the hold stands only
            // when there is no step to take. Never a reveal by design: the run denies every attack and cast and ends the moment a foe has him.
            if (x.s.stepRoad && x.s.stepPoint && !x.strikeReady) {
                if (const auto* tgt = Reposition::StepTarget(x.s)) {
                    auto st = x.Make(Family::Step, tgt);
                    st.form = Reposition::kStepForm;
                    st.f.hardCooldownSec = (std::max)(0.0f, Finite(x.t.stepCooldownSec, 0.0f));
                    x.Push(st);
                }
            }
        }

        // ── S4: end a light of ours on a stealth class, or on anybody who wants the dark now (iaus/Light.h WantsLightEnded). His own caster's decision or the wearer's, free and instant. Never one the
        // player cast himself, never an item's. Nothing is generated while the road does not exist (the G6 call).
        template <class X>
        MFO_HD inline void Decasts(X& x) {
            const auto& s = x.s;
            if (!s.decastRoad) return;
            const auto at = [&](const auto& r, bool self) {
                if (!Light::WantsLightEnded(r)) return;
                for (const LiveLight& l : r.lights) {
                    if (!Light::MayEnd(l, s.playerId) || !Light::InParty(s, l.caster) || (!self && l.caster != s.self.id)) continue;
                    auto c = x.Make(Family::Decast, nullptr);
                    c.form = l.spell;
                    c.target = r.id;
                    SetTargetName(c, r);
                    c.f.lightOnStealth = true;
                    x.Push(c);
                }
            };
            at(s.self, true);
            for (const auto& a : s.allies) if (Readable(a)) at(a, false);
        }

        // ── give ground / block / bash: lab families, each behind its road flag (Harbinger capabilities that do not exist yet) ──
        template <class X>
        MFO_HD inline void Guards(X& x) {
            const auto& s = x.s;
            if (x.foeCount == 0 || x.fleeRun) return;   // card G3: no guard, bash or second disengage during the flee
            const bool ranged = s.drawn == PostureKind::Bow || s.drawn == PostureKind::Staff;
            const bool melee  = s.drawn == PostureKind::Melee || s.drawn == PostureKind::Silver;
            const float strike = Estimate::StrikeDistance(s);
            const typename X::C* nearOn = nullptr;      // the nearest foe that targets him and has to close
            const typename X::C* swingOn = nullptr;     // a foe whose swing at him is in the air, in striking distance
            const typename X::C* lineOn = nullptr;      // Q-S-5: the nearest taunted foe on him in striking distance
            std::uint8_t tauntedOnMe = 0;           // Q-S-5: taunted foes that have him as their target
            for (const auto& f : s.foes) {
                if (!Readable(f) || f.targetId == 0 || f.targetId != s.self.id || f.paralysed || f.fleeing || !K::IsFinite(f.dist)) continue;
                if (Estimate::MustClose(f) && (!nearOn || f.dist < nearOn->dist)) nearOn = &f;
                if (f.swinging && f.dist <= strike && (!swingOn || f.dist < swingOn->dist)) swingOn = &f;
                // Q-S-5: foes under a live taunt of HIS (Combatant::tauntedByMe) that have him as their target; the nearest one in striking
                // distance is the blow to guard against, swing seen or not (the swing flag needs bIausFillSwing, which ships OFF)
                if (f.tauntedByMe) {
                    if (tauntedOnMe < 255) ++tauntedOnMe;
                    if (f.dist <= strike && (!lineOn || f.dist < lineOn->dist)) lineOn = &f;
                }
            }
            if (s.groundRoad && nearOn) {
                auto c = x.Make(Family::GiveGround, nearOn);
                c.f.dist = (std::max)(0.0f, nearOn->dist);
                c.f.rangedDrawn = ranged;
                c.f.meleeThreatDist = c.f.dist;
                c.f.threatTtl = Estimate::Ttl(s.self.hp, Estimate::ThreatOn(s, s.self));
                c.f.hardCooldownSec = (std::max)(0.0f, Finite(x.t.groundCooldownSec, 0.0f));
                x.Push(c);
            }
            // Card G3 (marth 2026-11-11: "the main purpose is to become hidden, and it simply doubles as a version of flee").
            // Generated only when the road is open AND Concealment already knows a point, so a chosen run can start at once.
            //   * A SNEAK class (kSneakAlways + kDisengage) that a foe has found: run to a point no foe sees, crouch, and the
            //     run ENDS the moment the engine says nobody detects him (Concealment::Service); G2's hold row takes over.
            //   * ANY OTHER class with kDisengage (class tree ON or OFF, Q63; one predicate, Disengage::FleeWanted): a FLEE to a point away from the foes
            //     when he is hurt (at or under the retreat's own health line) and a foe is on him. Healing is boosted while it runs.
            bool runNow = false;   // a hide run or a flee is offered this lap and may start: he takes no sidestep then
            if (s.concealRoad && s.concealPoint && !s.fleeRun) {
                const bool hide = x.g.sneakClass && x.g.disengage && Disengage::Found(s);
                const bool flee = Disengage::FleeWanted(x.g, x.selfHp, s);
                if (hide || flee) {
                    runNow = s.concealReady;
                    auto c = x.Make(Family::Disengage, nullptr);
                    c.f.disengageClass = true;
                    c.f.disengageFlee = !hide;
                    c.f.detectShare = Disengage::DetectShare(s);
                    c.f.rangedDrawn = ranged;
                    c.f.threatTtl = Estimate::Ttl(s.self.hp, Estimate::ThreatOn(s, s.self));
                    for (const auto& f : s.foes)   // RetreatDanger's kite term reads the same two facts the Retreat family fills
                        if (f.targetId != 0 && f.targetId == s.self.id && !f.caster && !f.rangedWeapon && !f.paralysed && !f.fleeing && K::IsFinite(f.dist))
                            c.f.meleeThreatDist = K::Min(c.f.meleeThreatDist, (std::max)(0.0f, f.dist));
                    c.f.hardCooldownSec = (std::max)(0.0f, Finite(x.t.disengageCooldownSec, 0.0f));
                    x.Push(c);
                }
            }
            // BLOCK (batch I item 4, marth 11-12 MFO-B800): only for a class whose table carries the Block row (Q-melee-2:
            // Knight, Great Knight, Ebony Warrior; everyone else blocks by the engine's own style). Generated while the guard
            // stands too, so the renewal past 60% of the window is asked for (ServiceBlock).
            // BACK OFF (batch I): a short H3 run to a point farther from the foes, then he fights on. A mage inside the minimum range of the spell
            // in his hand (H4), or a Mercenary two or more foes press (Q-T2-3). Only with the road open and a fresh point. Not during a held guard.
            if (s.backOffRoad && s.backOffPoint && !x.guard) {
                const float need = Reposition::BackOffNeed(s, x.g, !x.closeRefusing);   // the close-spell rule's one answer
                if (need > 0.0f) {
                    auto c = x.Make(Family::BackOff, nullptr);
                    c.form = Reposition::kBackOffForm;
                    c.f.backOffNeed = need;
                    c.f.hardCooldownSec = (std::max)(0.0f, Finite(x.t.backOffCooldownSec, 0.0f));
                    x.Push(c);
                }
            }
            // SIDESTEP (K1): one step across the line of a foe that is about to hurt him, shooting while he moves. The gate, the foe and the facts: kernel/KSidestep.h.
            if (const auto* foe = Sidestep::Open(s, runNow) ? Sidestep::FoeOnHim(s, x.t) : nullptr) {
                auto c = x.Make(Family::Sidestep, foe);
                c.form = Sidestep::kForm;
                Sidestep::Fill(c.f, s, *foe, x.t);
                x.Push(c);
            }
            // Q-S-5: the guard line = two or more taunted foes on him and one of them in striking distance: the block is generated for it
            // whether or not a swing is seen in the air.
            // marth "drink first when hurt": below the health potion's own line (ClassGate::drinkHealthLine, default kDrinkHealthLine) with a potion in stock the guard line is
            // OFF (no boost, no full need): a held guard would otherwise score 2.0 x 1.25 momentum, above the potion's 2.2 x need.
            const bool hurtWithPotion = x.selfHp < x.g.drinkHealthLine && s.book.kit.potionsHealth > 0;
            if (hurtWithPotion) tauntedOnMe = 0;
            const bool guardLine = tauntedOnMe >= kGuardLineFoes && lineOn;
            if (s.blockRoad && x.g.block && melee && (swingOn || guardLine)) {
                auto c = x.Make(Family::Block, swingOn ? swingOn : lineOn);
                c.f.foeSwinging = swingOn != nullptr;
                c.f.tauntedOnMe = tauntedOnMe;
                const float rowCd = (std::max)(0.0f, Finite(x.g.blockCooldownSec, 0.0f));
                // A guard that stands is asked again for its renewal (past 60% of the window, apmf/BlockClaims.cpp): that is the SAME hold, not a
                // new block, so the row's cooldown (counted from the raise) must not veto it -- 2.0 s against a 2.5 s window left only the last
                // half second to renew in (Q-S-5: sim share of guarded blows 56% with it, see iaus-sim-v2 31.12). The 1.5 s rest after a hold is Harbinger's.
                c.f.hardCooldownSec = x.guard ? 0.0f : (rowCd > 0.0f ? rowCd : (std::max)(0.0f, Finite(x.t.blockCooldownSec, 0.0f)));
                x.Push(c);
            }
            if (s.bashRoad && melee && !x.guard)
                for (const auto* foe : x.top) {
                    if (foe->outOfMeleeReach) continue;
                    auto c = x.Make(Family::Bash, foe);
                    x.Foe(c.f, *foe, false);
                    c.role = RoleTag::Melee;
                    c.f.meleeRange = true;
                    c.f.reach = x.SwingReach(*foe);
                    c.f.foeCasting = foe->casting;
                    c.f.foeSwinging = foe->swinging;
                    c.f.hardCooldownSec = (std::max)(0.0f, Finite(x.t.bashCooldownSec, 0.0f));
                    x.Push(c);
                }
        }
        // ── regroup: close on the player or a healer while fighting (Harbinger ch.24). Only once the road exists. ──
        template <class X>
        MFO_HD inline void Regroups(X& x) {
            const auto& s = x.s;
            if (!s.regroupRoad || x.foeCount == 0 || x.fleeRun) return;
            for (const auto& a : s.allies) {
                if (!Readable(a) || a.downed || !(a.isPlayer || a.healer)) continue;
                auto c = x.Make(Family::Regroup, &a);
                c.f.dist = (std::max)(0.0f, Finite(a.dist, 0.0f));
                c.f.recipientIsPlayer = a.isPlayer;
                c.f.anchorHealer = a.healer;
                c.f.recipientTtl = Estimate::Ttl(a.hp, Estimate::IncomingOn(s, a));
                c.f.hardCooldownSec = (std::max)(0.0f, Finite(x.t.regroupCooldownSec, 0.0f));
                // The anchor is "safer" when every foe that is hitting him stands clearly farther from the anchor.
                bool any = false, safer = true;
                const float strike = Estimate::StrikeDistance(s);
                for (const auto& f : s.foes) {
                    if (f.targetId == 0 || f.targetId != s.self.id || f.paralysed || f.fleeing) continue;
                    if (Estimate::MustClose(f) && Estimate::Apart(f, s.self) > strike) continue;
                    any = true;
                    if (Estimate::Apart(f, a) < Estimate::Apart(f, s.self) + 150.0f) { safer = false; break; }
                }
                c.f.anchorSafer = any && safer;
                x.Push(c);
            }
        }
        // ── worth-the-gold (feat/consumables, ClickUp 1dfcuabd2t0; iaus/ConsumableWorth.h) ───────────────────────────────────────────
        // The need of ONE restore family (0 health, 1 stamina, 2 magicka) in this fight, and of ONE buff kind. A mixed item's need is the MAX over
        // every effect it carries (kindMask / restoreMask); an item none of whose effects has a need here (invisibility, water breathing, a cure)
        // has none: -1 = the consideration is not applicable to it.
        // The CANNOT-WIN floor of a restore (review F1; WorthTable): the need the situation has whatever the pressure reads, from Snapshot facts only.
        // health: his time to live on the damage coming in; magicka: a caster the fight still asks casts of, no weapon offense, a spent pool;
        // stamina: a power-attack class with a melee weapon, a spent pool. Nothing in the fight (no kept foe) = 0.
        template <class X>
        MFO_HD inline float CannotWinFloor(const X& x, std::size_t a_family) {
            if (x.top.empty()) return 0.0f;
            const auto& k = x.s.book.kit;
            switch (a_family) {
            case 0: return DeathWinFloor(x.selfTtl, x.t.worth);
            case 1: return x.g.powerAttack && k.melee ? PoolWinFloor(x.selfSp, x.t.worth.staminaWinLine, x.t.worth) : 0.0f;
            case 2: {
                const bool otherOffense = k.melee || k.bow || k.crossbow || (k.staff && k.staffCharged);
                return x.castsWanted > 0.0f && !otherOffense ? PoolWinFloor(x.selfMp, x.t.worth.magickaWinLine, x.t.worth) : 0.0f;
            }
            default: return 0.0f;
            }
        }
        template <class X>
        MFO_HD inline float RestoreNeed(const X& x, std::size_t a_family) {
            const float pct = a_family == 0 ? x.selfHp : a_family == 1 ? x.selfSp : x.selfMp;
            // A heal is useful by how hurt the resource is, whatever the fight's pressure (WorthTable::restoreUseWeight), never below the cannot-win floor.
            const float useful = (1.0f - WorthUnit(pct)) * x.t.worth.restoreUseWeight;
            return (std::max)(useful, ResourceNeed(pct, x.pressure, x.g.drinkHealthLine, a_family == 0, x.t.worth, CannotWinFloor(x, a_family)));
        }
        template <class X>
        MFO_HD inline float KindNeed(const X& x, BuffKind a_kind) {
            if (IsFortify(a_kind) || IsResist(a_kind)) return x.pressure;   // the outcome without it: the fight's pressure alone
            switch (a_kind) {
            case BuffKind::RegenHealth:  return ResourceNeed(x.selfHp, x.pressure, x.g.drinkHealthLine, false, x.t.worth);
            case BuffKind::RegenStamina: return ResourceNeed(x.selfSp, x.pressure, x.g.drinkHealthLine, false, x.t.worth);
            case BuffKind::RegenMagicka: return ResourceNeed(x.selfMp, x.pressure, x.g.drinkHealthLine, false, x.t.worth);
            default: return -1.0f;
            }
        }
        template <class X>
        MFO_HD inline float ItemNeed(const X& x, std::uint32_t a_kindMask, std::uint8_t a_restoreMask) {
            float need = -1.0f;
            for (std::size_t f = 0; f < 3; ++f)
                if (a_restoreMask & (1u << f)) need = (std::max)(need, RestoreNeed(x, f));
            for (std::size_t i = 0; i < kBuffKinds; ++i)
                if (a_kindMask & (1u << i)) need = (std::max)(need, KindNeed(x, static_cast<BuffKind>(i)));
            return need;
        }
        // Facts::consumableWorth for an item of gold value a_value; need < 0 leaves it n/a.
        template <class X>
        MFO_HD inline void SetWorth(const X& x, typename X::Cand& a_c, float a_need, float a_value, std::int32_t a_count, bool a_restore) {
            if (!(a_need >= 0.0f)) return;
            a_c.f.consumableWorth = Worth(a_need, CostShare(a_value, x.s.book.kit.gold, x.t.worth, a_count, a_restore));
        }

        // What the magicka would buy: the casts of his best measured spell the fight still asks for. Offense first (the kept foes' health against
        // his best spell's damage), else healing (the party's missing health against his best heal). Unknown (no measured spell) = -1: the
        // potion is scored as before. Computed once in Generate (before any candidate) because the worth rule's cannot-win floor reads it too.
        template <class X>
        MFO_HD inline float CastsWanted(const X& x) {
            float bestDmg = 0.0f, bestHeal = 0.0f;
            for (const auto& e : x.s.book.entries) {
                if (e.source != SpellSource::Spell || e.drop != Prune::Drop::Keep) continue;
                if (!e.measured) continue;   // MFO-B684: an unmeasured entry says nothing
                if (e.nature == Prune::Nature::Offense) bestDmg = (std::max)(bestDmg, Estimate::Pos(e.damage));
                else if (e.nature == Prune::Nature::Heal) bestHeal = (std::max)(bestHeal, Estimate::Pos(e.heal));
            }
            float wanted = -1.0f;
            if (bestDmg > 0.0f) {
                float hp = 0.0f;
                for (const auto* f : x.top) hp += (std::max)(0.0f, Finite(f->hp, 0.0f));
                wanted = hp / bestDmg;
            } else if (bestHeal > 0.0f) {
                float missing = (std::max)(0.0f, Finite(x.s.self.hpMax, 0.0f) - Finite(x.s.self.hp, 0.0f));
                for (const auto& a : x.s.allies)
                    if (Readable(a)) missing += (std::max)(0.0f, Finite(a.hpMax, 0.0f) - Finite(a.hp, 0.0f));
                wanted = missing / bestHeal;
            }
            return K::IsFinite(wanted) ? wanted : -1.0f;
        }

        // ── the three drinks (P2: no stock, no candidate) ────────────────────────────────────────────────
        // A restore POTION is drunk through act.drink_<resource>_potion (form 0, DrinkBest picks the strongest); a restore FOOD or drink (feat/consumables)
        // is a candidate of the SAME family with its form set, drunk through act.drink_buff_potion (Logistics::DrinkPotionForm), and only while he
        // carries no restore potion of that resource and it restores at least WorthTable::foodMinGain of the resource's maximum.
        template <class X>
        MFO_HD inline void Drinks(X& x) {
            const auto& k = x.s.book.kit;
            const auto drink = [&](Family a_f, std::int32_t a_stock, std::size_t a_fam) {
                if (a_stock <= 0) return;
                auto c = x.Make(a_f, nullptr);
                c.f.stock = a_stock;
                c.f.fleeHeal = x.fleeRun && a_f == Family::DrinkHealth;   // card G3: a health potion while he flees is drunk first
                SetWorth(x, c, RestoreNeed(x, a_fam), k.restoreValue[a_fam], a_stock, true);
                x.Push(c);
            };
            const float poolMax[3] = { x.s.self.hpMax, x.s.self.spMax, x.s.self.mpMax };
            const auto food = [&](Family a_f, std::int32_t a_potions, std::size_t a_fam, float a_wanted) {
                const auto& fd = k.restoreFood[a_fam];
                if (fd.count <= 0 || fd.form == 0 || a_potions > 0) return;
                if (K::IsFinite(poolMax[a_fam]) && poolMax[a_fam] > 0.0f && fd.magnitude < x.t.worth.foodMinGain * poolMax[a_fam]) return;
                auto c = x.Make(a_f, nullptr);
                c.form = fd.form;
                SetFormName(c, fd);
                c.f.stock = fd.count;
                c.f.fleeHeal = x.fleeRun && a_f == Family::DrinkHealth;
                if (a_f == Family::DrinkMagicka) c.f.castsWanted = a_wanted;
                SetWorth(x, c, ItemNeed(x, fd.kindMask, fd.restoreMask), fd.value, fd.count, true);
                x.Push(c);
            };
            drink(Family::DrinkHealth, k.potionsHealth, 0);
            food(Family::DrinkHealth, k.potionsHealth, 0, -1.0f);
            drink(Family::DrinkStamina, k.potionsStamina, 1);
            food(Family::DrinkStamina, k.potionsStamina, 1, -1.0f);
            // What the magicka would buy: the casts of his best measured spell the fight still asks for. Offense first (the
            // kept foes' health against his best spell's damage), else healing (the party's missing health against his best
            // heal). Unknown (no measured spell) leaves the potion scored as before.
            if (k.potionsMagicka > 0 || k.restoreFood[2].count > 0) {
                const float wanted = x.castsWanted;
                if (k.potionsMagicka > 0) {
                    auto c = x.Make(Family::DrinkMagicka, nullptr);
                    c.f.stock = k.potionsMagicka;
                    c.f.castsWanted = wanted;
                    SetWorth(x, c, RestoreNeed(x, 2), k.restoreValue[2], k.potionsMagicka, true);
                    x.Push(c);
                }
                food(Family::DrinkMagicka, k.potionsMagicka, 2, wanted);
            }
        }

        // ── buff potions (feat/buff-potions, ClickUp 1dfcuabd18f): every beneficial potion effect that is not a restore ───────────────
        // One candidate per KIND he carries (Kit::buff, iaus/PotionBuff.h), the best potion of the kind. PLACEHOLDER relevance rules, NOT searched
        // (the sim / oracle set them later; marth Q-potion-value "sim calibrates it"): which kinds are worth offering when, and the 0.5 foe weight
        // below. Each kind fills ONLY the fact its consideration reads (Core.h Facts::buff*); the others stay at their n/a sentinel.
        //   resist_*      the share of the kept foes whose incoming element it answers (a foe on him counts 1, a foe on someone else 0.5)
        //   fortify_*     an opener (FightStart): offered when he can use the stat (a weapon in hand, a spell he casts, a skill of his line)
        //   regen_*       the resource's pct now (DrinkNeed's curve: low = need), same relevance as the fortify of that resource
        //   invisibility  stealth intent: he sneaks, or his class is a sneak class
        //   waterbreathing, cure_*  catalogued, never a candidate (nothing in the snapshot says he is under water, poisoned or diseased)
        template <class X>
        MFO_HD inline float ElementShare(const X& x, BuffKind a_kind) {
            const int av = ResistAvOf(a_kind);
            float num = 0.0f, den = 0.0f;
            for (const auto* foe : x.top) {
                const float w = (foe->targetId != 0 && foe->targetId == x.s.self.id) ? 1.0f : 0.5f;
                den += w;
                // Resist Magic answers every spell; an element potion answers the element the foe's spell names.
                const bool match = a_kind == BuffKind::ResistMagic ? (foe->caster || foe->incomingAv >= 0) : foe->incomingAv == av;
                if (match) num += w;
            }
            return den > 0.0f ? num / den : 0.0f;
        }
        // feat/consumables: the old level rule (kBuffFortifyFoeRatio: some kept foe at least his level) is REPLACED by the worth-the-gold rule
        // (WorthTable): a fortify is offered only when Worth(need = the fight's pressure, cost share) clears WorthTable::floor. Every other kind
        // carries the same worth fact, so Cons::ConsumableWorth scores (and vetoes) it too.
        template <class X>
        MFO_HD inline void BuffPotions(X& x) {
            const auto& s = x.s;
            if (x.fleeRun) return;   // card G3: during the flee he heals and runs
            const auto& k = s.book.kit;
            const bool weapon = s.drawn == PostureKind::Melee || s.drawn == PostureKind::Silver || s.drawn == PostureKind::Bow;
            bool casts = false;
            bool school[kSchools] = {};
            for (const auto& e : s.book.entries) {
                if (e.source != SpellSource::Spell || e.drop != Prune::Drop::Keep || !e.onClass) continue;
                casts = true;
                if (e.school >= 0 && static_cast<std::size_t>(e.school) < kSchools) school[static_cast<std::size_t>(e.school)] = true;
            }
            // One candidate per carried kind, and per SKILL LINE for FortifySkill (review N2 of bdad70d2: Kit::skillBuff; the kind's single best potion
            // could be a fortify smithing that hides 20 fortify one-handed). Lines in skill order, at the kind's place, so a kit with one line generates
            // exactly what the per-kind record did.
            const auto one = [&](const auto& p, std::size_t i) {
                if (p.count <= 0 || p.form == 0) return;   // P2: no stock, no candidate
                const auto kind = static_cast<BuffKind>(i);
                // THE PER-TYPE UNLOCK (marth 2026-11-30: "above 3 of one type unlocks that type"; WorthTable "BUFF TYPES", Snapshot.h BuffTypeOpen): a type
                // useful to what his class uses (Snapshot::buffRoles, the ONE roles reader) that he holds more than the reserve of may be drunk whenever
                // it is useful: its need is 1, so the worth-the-gold gate opens at any price. At the reserve or under, today's emergency rule (the fight's
                // pressure) exactly. Every other gate below stays. Invisibility has no need (n/a) and is not touched.
                const bool open = BuffTypeOpen(k, kind, p.av, s.buffRoles, x.t.worth);
                const auto buffNeed = [open](float a_need) { return open && a_need >= 0.0f ? 1.0f : a_need; };
                auto c = x.Make(Family::DrinkBuff, nullptr);
                c.form = p.form;
                SetFormName(c, p);
                c.f.stock = p.count;
                c.f.alreadyActive = p.active;
                c.f.buffKind = static_cast<std::uint8_t>(i);
                if (IsResist(kind)) {
                    c.f.buffThreat = ElementShare(x, kind);
                } else if (IsFortify(kind) || IsRegen(kind)) {
                    bool useful = false;
                    float pct = 1.0f;
                    switch (kind) {
                    case BuffKind::FortifyHealth: useful = true; break;
                    case BuffKind::FortifyStamina: useful = weapon; break;
                    case BuffKind::FortifyMagicka: useful = casts; break;
                    case BuffKind::FortifyAttack: useful = weapon; break;
                    case BuffKind::FortifySkill:
                        switch (SkillGroupOf(BaseSkillAv(p.av))) {
                        case SkillGroup::Melee:   useful = s.drawn == PostureKind::Melee || s.drawn == PostureKind::Silver; break;
                        case SkillGroup::Ranged:  useful = s.drawn == PostureKind::Bow; break;
                        case SkillGroup::Magic: {
                            const int sc = SkillSchoolOf(p.av);
                            useful = sc >= 0 && school[static_cast<std::size_t>(sc)];
                            break;
                        }
                        // Sneak only (review N6): pickpocket and lockpicking help no fight (PotionBuff.h BuffUseful says the same).
                        case SkillGroup::Stealth: useful = BaseSkillAv(p.av) == 15 && s.selfSneaking; break;
                        case SkillGroup::Other:   break;
                        }
                        break;
                    case BuffKind::RegenHealth:  useful = true; pct = x.selfHp; break;
                    case BuffKind::RegenStamina: useful = weapon; pct = x.selfSp; break;
                    case BuffKind::RegenMagicka: useful = casts; pct = x.selfMp; break;
                    default: break;
                    }
                    if (!useful) return;
                    if (IsFortify(kind)) {
                        SetWorth(x, c, buffNeed(ItemNeed(x, p.kindMask | (1u << i), p.restoreMask)), p.value, p.count, p.restoreMask != 0);
                        if (c.f.consumableWorth < x.t.worth.floor) return;
                    }
                    if (IsRegen(kind)) c.f.buffRegenPct = pct;
                    else               c.f.buffOpener = true;
                } else if (kind == BuffKind::Invisibility) {
                    if (!s.selfSneaking) return;   // review F1/F2: stealth intent = he sneaks NOW (a sneak class alone would drink it in open melee)
                    c.f.buffStealth = Tri::Yes;
                } else {
                    return;   // water breathing and the cures: catalogued only
                }
                if (c.f.consumableWorth < 0.0f) SetWorth(x, c, buffNeed(ItemNeed(x, p.kindMask | (1u << i), p.restoreMask)), p.value, p.count, p.restoreMask != 0);   // resist, regen (fortify set it above); invisibility has no need: n/a
                x.Push(c);
            };
            for (std::size_t i = 0; i < kBuffKinds; ++i) {
                if (static_cast<BuffKind>(i) != BuffKind::FortifySkill) { one(k.buff[i], i); continue; }
                for (const auto& line : k.skillBuff) one(line, i);
            }
        }

        // The spellsHold latch's re-gate margin: a released follower is held again only when his pool clears this x the cheapest kept
        // offense's cost (a held one stays held down to the cost itself). PLACEHOLDER, the sim tunes it (marth 2026-11-13 review, finding 4).
        constexpr float kHoldRegate = 1.25f;

        // THE CLOSE-SPELL RULE (marth 2026-11-13; Reposition.h CloseSpell / SurvivesClosing): a Mage-line class does not pick a close offense /
        // control spell unless he survives closing, while he has a non-close one to fall back to ("refuse the dagger, not Frostbite": a book
        // of close spells alone keeps them). True = this spell is refused now. Computed once per Generate (Ctx::closeRefusing).
        template <class X>
        MFO_HD inline bool CloseRefused(const X& x, const typename X::E& e) {
            return x.closeRefusing && Reposition::CloseSpell(e, x.s.meleeReach);
        }

        // THE WEAPON HAND LOST TO A CHANNEL (ClickUp 1dfcuabd22x, field 11-12: Auri's bow was denied for as long as Transmutate Stride channelled). A
        // CONCENTRATION buff / ward holds his left hand for the whole stream (cast/Actuation_internal.h: a self cast, heal, buff and any concentration
        // spell take the left hand), so a weapon that needs that hand (Combatant::weaponLeftShare: bow, crossbow, two-hander; half for a second melee
        // weapon) is put away for the channel and drawn again after it. The cost is the weapon damage forgone, as the share of the foes' health still to
        // deal on the foe he is on: share x his damage per second on the top kept foe x (the channel + the redraw) / that foe's current health (the share of
        // the current target's time-to-kill the channel costs), clamped 0..1.
        // < 0 = NOT APPLICABLE (bit-identical): not a concentration spell, a weapon that does not need the hand, damage not measured, or no foe.
        // Fire-and-forget spells release on fire and never reach this. Tunables: Tuning::concChannelSec / handRedrawSec, the curve of Cons::HandLost.
        template <class X>
        MFO_HD inline float HandLostShare(const X& x, const typename X::E& e) {
            if (!e.concentration) return -1.0f;
            const float share = Finite(x.s.self.weaponLeftShare, 0.0f);
            if (!(share > 0.0f) || x.top.empty()) return -1.0f;
            const float dps = Estimate::Dps(x.s.self, *x.top.front());
            if (!(dps > 0.0f)) return -1.0f;
            const float hp = (std::max)(0.0f, Finite(x.top.front()->hp, 0.0f));
            if (!(hp > 0.0f)) return -1.0f;
            const float secs = (std::max)(0.0f, Finite(x.t.concChannelSec, 0.0f)) + (std::max)(0.0f, Finite(x.t.handRedrawSec, 0.0f));
            return Prune::ClampStd(share * dps * secs / hp, 0.0f, 1.0f);
        }

        // 11-17b (field Jesper): a spell's effect per SECOND OF CAST, the rate the tie-break and Cons::HealRate compare at. A concentration stream's measured effect
        // is already per second (Fills.cpp counts it for 1 s); a fire-and-forget cast's total is spread over Tuning::spellCastSec. 0 = not measured.
        template <class X>
        MFO_HD inline float EffectRate(const X& x, const typename X::E& e, float a_effect) {
            const float v = Estimate::Pos(a_effect);
            if (!(v > 0.0f) || !e.measured) return 0.0f;
            if (e.concentration) return v;
            const float sec = Finite(x.t.spellCastSec, 0.0f);
            return sec > 0.0f ? v / sec : v;
        }

        // S11b (iaus/SpellWorth.h): what ONE cast of e on a_target is worth in the reader's unit. known = false whenever Tuning::spellWorth.live is 0 (SHIPPED), so every
        // call below keeps today's number bit for bit; a cast the reader does not know keeps today's number at any `live`.
        // THE CENSUS OF ONE ENTRY (its centre, radii and pads): every offense / control area asks this one.
        template <Kernel::SnapContract S, Kernel::SpellEntryContract E, Kernel::CombatantContract C, class FoeList>
        MFO_HD inline AreaHits EntryCensus(const S& s, const E& e, const C& a_target, const FoeList& a_foes) {
            return Estimate::AreaCensus(s, a_foes, e.selfDelivery ? s.self : a_target, e.areaUnits, AreaAllyPad(e), AreaBystanderMargin(e), e.FoeUnits());
        }

        template <class X, class FoeList>
        MFO_HD inline Estimate::Worth WorthOf(const X& x, const typename X::E& e, const typename X::C& a_target, const FoeList& a_foes) {
            if (!(x.t.spellWorth.live > 0.0f)) return {};
            float foes = -1.0f, friends = -1.0f;
            if (e.nature == Prune::Nature::Offense && e.areaUnits > 0.0f) {   // the same area test the candidate's foesInArea / splashSafe make
                const AreaHits hits = EntryCensus(x.s, e, a_target, a_foes);
                foes = static_cast<float>(hits.foes); friends = static_cast<float>(hits.allies + hits.bystanders);
            }
            const Estimate::SpellIn in = Estimate::MakeSpellIn(e, a_target, x.s, x.t.spellWorth, foes, friends);
            return Estimate::SpellWorthOn(e, a_target, x.s, x.t.spellWorth, in, x.t.concChannelSec);
        }
        // today + live x (worth - today): live 0 returns a_today untouched, 1 the reader's answer; a_worth < 0 = not known = today.
        template <class X>
        MFO_HD inline float LiveBlend(const X& x, float a_today, float a_worth) {
            const float live = Prune::ClampStd(x.t.spellWorth.live, 0.0f, 1.0f);
            if (!(live > 0.0f) || !(a_worth >= 0.0f)) return a_today;
            return a_today + live * (a_worth - a_today);
        }

        // THE HEAL SAFETY RULE (field 11-17b, Jesper stood channelling a concentration heal on a recipient a foe was already on, and died holding the hand): the
        // close-spell rule's shape (CloseRefused) applied to a heal. A CONCENTRATION or TOUCH heal holds the healer on the spot for its whole channel / until he is
        // beside the recipient, so it is refused while a foe can hurt the RECIPIENT here and the recipient would not survive (Reposition::SurvivesNear), as long as the book
        // keeps a fire-and-forget aimed heal to fall back to (a book of channelled heals alone keeps them, as the close-spell rule keeps a book of close spells).
        // RECIPIENT-AWARE (review of c8ac55be): a fallback counts only when it can be cast at THIS recipient now, by the heal loop's own tests: a fire-and-forget heal
        // (not concentration, not touch) that is affordable, with a hand free, and either self-delivery for himself (vanilla Fast Healing) or, for another, aimed (or served at an
        // ally by a proxy road: allyRoad) inside its reach and not Occluded.
        // Actuation::HealInReach's test: inside the reach and not measured Occluded.
        template <Kernel::SpellEntryContract E, Kernel::CombatantContract C>
        MFO_HD inline bool HealReaches(const E& e, const C& a_recipient) { return !((e.reach > 0.0f && a_recipient.dist > e.reach) || a_recipient.sight == Sight::Occluded); }
        // Can this kept heal entry be cast at THIS recipient now (the heal loop's own tests)? a_fastOnly = a fire-and-forget heal only (not concentration, not touch).
        // a_anyReach: as if he stood where every one of them reaches (the move-only heal).
        template <class X>
        MFO_HD inline bool HealCastableOn(const X& x, const typename X::E& o, const typename X::C& a_recipient, bool a_self, bool a_fastOnly, bool a_anyReach) {
            const auto& s = x.s;
            if (o.source != SpellSource::Spell || o.drop != Prune::Drop::Keep || o.nature != Prune::Nature::Heal) return false;
            if (a_fastOnly && (o.concentration || o.touch)) return false;
            const float pool = Finite(s.self.mp, 0.0f);
            const bool  poolOk = K::IsFinite(s.self.mpMax) && s.self.mpMax > 0.0f;
            const bool  anyBusy = s.handBusyLeft || s.handBusyRight, bothBusy = s.handBusyLeft && s.handBusyRight;
            if (o.twoHanded ? anyBusy : bothBusy) return false;
            if (o.cost > 0.0f && (!poolOk || !Prune::Affordable(o.cost, pool))) return false;
            if (a_self) return true;   // his own heal: self-delivery or aimed, either lands on him
            if (o.selfDelivery && !o.AllyRoadTo(a_recipient.id)) return false;
            return a_anyReach || HealReaches(o, a_recipient);
        }
        template <class X>
        MFO_HD inline bool FastHealAvailable(const X& x, const typename X::C& a_recipient, bool a_self, bool a_anyReach) {
            for (const auto& o : x.s.book.entries)
                if (HealCastableOn(x, o, a_recipient, a_self, true, a_anyReach)) return true;
            return false;
        }
        // His best healing per second of cast among the heals he can cast at this recipient now (Cons::HealRate's yardstick: heals are ranked among themselves,
        // never against offense). 0 = none measured.
        template <class X>
        MFO_HD inline float BestHealRateOn(const X& x, const typename X::C& a_recipient, bool a_self, bool a_anyReach) {
            float best = 0.0f;
            for (const auto& o : x.s.book.entries)
                if (HealCastableOn(x, o, a_recipient, a_self, false, a_anyReach)) {
                    float rate = EffectRate(x, o, o.heal);
                    if (const Estimate::Worth w = WorthOf(x, o, a_recipient, typename X::Foes{}); w.known) rate = LiveBlend(x, rate, w.PerSecond());   // S11b: the same blend as the candidate's healRate
                    best = (std::max)(best, rate);
                }
            return best;
        }
        // A concentration / touch heal holds the HEALER where he stands (the channel, or the walk to touch range): refused when the recipient is in a foe's reach and would not
        // survive, AND when the healer himself is in a foe's reach and would not survive (Jesper died of his own exposure channelling on Cicero), while a fallback exists for this recipient.
        template <class X>
        MFO_HD inline bool HealRefused(const X& x, const typename X::E& e, const typename X::C& a_recipient, bool a_self, bool a_anyReach) {
            if (!(e.concentration || e.touch)) return false;
            const auto exposed = [&](const auto& c) { return Reposition::FoeCanHurtHere(x.s, c) && !Reposition::SurvivesNear(x.s, c, x.t.worth); };
            if (!exposed(a_recipient) && !(!a_self && exposed(x.s.self))) return false;
            return FastHealAvailable(x, a_recipient, a_self, a_anyReach);
        }

        // THE ONE SET OF CAST GATES a kept offense / control spell meets before any foe is looked at (Casts and CanCastOffense both read them,
        // so the posture layer's "he can cast" never disagrees with the cast layer's "he can cast").
        template <class X>
        MFO_HD inline bool CastBarred(const X& x, const typename X::E& e) {
            if (x.guard) return true;                                   // a held guard denies all his own casts
            if (x.holdQuiet && !e.silent) return true;                   // G2: hidden, no blow ready: a loud cast is not made
            if (e.selfDelivery && !(e.areaUnits > 0.0f)) return true;    // a self blast with no area reaches nothing
            return false;
        }
        // ... and the per-foe gates: its own undead-only rule, and effects that would all merely replace ones live on that foe.
        template <Kernel::SpellEntryContract E, Kernel::CombatantContract C>
        MFO_HD inline bool FoeBarred(const E& e, const C& foe) {
            return (e.undeadOnly && !foe.undead) || FxAllReplaced(e.lingerFx, foe.liveFx);
        }

        // Does he carry a kept offense / control spell he can pay for and cast with a free hand on a foe on the board? (the Casts() tests)
        // a_costScale 1 = affordable now; > 1 = the pool must clear cost x scale (the spellsHold latch's re-gate margin).
        // a_nonCloseOnly: count only spells that are not close (the fallback test that decides closeRefusing).
        // a_costOnly: the held latch's RELEASE test: any kept offense / control spell he can pay for with a free hand, whatever else bars it now
        // (guard, holdQuiet, a foe's lingering effect, close refusal, flee run): only the magicka cost edge may release a hold, never a lull.
        template <class X>
        MFO_HD inline bool CanCastOffense(const X& x, float a_costScale, bool a_nonCloseOnly, bool a_costOnly = false) {
            const auto& s = x.s;
            if (!a_costOnly && x.fleeRun) return false;
            const bool poolOk = K::IsFinite(s.self.mpMax) && s.self.mpMax > 0.0f;
            const float pool  = Finite(s.self.mp, 0.0f);
            const bool anyBusy  = s.handBusyLeft || s.handBusyRight;
            const bool bothBusy = s.handBusyLeft && s.handBusyRight;
            for (const auto& e : s.book.entries) {
                if (e.source != SpellSource::Spell || e.drop != Prune::Drop::Keep) continue;
                if (e.nature != Prune::Nature::Offense && e.nature != Prune::Nature::Control) continue;
                if (e.twoHanded ? anyBusy : bothBusy) continue;
                if (e.cost > 0.0f && (!poolOk || !Prune::Affordable(K::Min(e.cost * a_costScale, s.self.mpMax), pool))) continue;   // the margin never exceeds the pool's own size (an expensive book can latch)
                if (!a_costOnly && CastBarred(x, e)) continue;
                const bool close = Reposition::CloseSpell(e, s.meleeReach);
                if (a_costOnly) return true;   // the latch's release test: only the pool and a free hand count
                if (close && (a_nonCloseOnly || CloseRefused(x, e))) continue;   // a spell he may not pick is no reason to keep the dagger away
                for (const auto* foe : x.top)
                    if (!foe->noApproach && !FoeBarred(e, *foe)) return true;
            }
            return false;
        }

        // ── posture: the categories he carries, against the foe he is fighting ───────────────────────────
        template <class X, class FoeList>
        MFO_HD inline void Postures(X& x, const FoeList& a_foes) {
            const auto& s = x.s;
            x.out.spellsHold = s.spellsHoldPrev;   // an early return below is no verdict: the latch carries over (only the pool releases it)
            if (x.guard) return;   // a held guard: no weapon change (cast/Fire.cpp refuses the equips)
            const auto&      k = s.book.kit;
            const typename X::C* tgt = nullptr;
            for (const auto* f : a_foes)
                if (s.currentTargetId != 0 && f->id == s.currentTargetId) { tgt = f; break; }
            x.out.postureNoCurrentTarget = s.currentTargetId != 0 && !tgt;   // the fallback below judges ANOTHER foe: no answer for his own target
            if (!tgt)
                for (const auto* f : a_foes)
                    if (!tgt || f->dist < tgt->dist) tgt = f;
            if (!tgt) return;
            const bool gated = x.g.resolved && x.g.strict;
            // SPELLS STAY ON SPELLS (marth 2026-11-13, Jesper/Evoker closed to dagger range and went down; gate the source, not the output):
            // a Mage-line class (ClassGate::casterLine, "Mage line only") with a kept offense / control spell he can afford carries no melee or silver posture candidate, so a carried
            // dagger never outscores the spells it replaces. The dagger is a candidate again the moment the pool cannot pay for any
            // (or there is no such spell). The weapon-gambit road (act.equip_melee from a board rule) is not this layer and stays.
            // Interim: the sim tunes the real "spells" posture candidate (REVIEW-BACKLOG / MAP IAUS posture).
            // LATCH (review finding 4): once held he stays held until the pool no longer pays the cheapest kept offense; once released he is
            // held again only when the pool clears kHoldRegate x its cost, so the magicka cost edge never flips a dagger in and out.
            const bool spellsHold = x.casterLine && (s.spellsHoldPrev ? CanCastOffense(x, 1.0f, false, true) : CanCastOffense(x, kHoldRegate, false));
            x.out.spellsHold = spellsHold;
            const auto posture = [&](PostureKind a_kind, RoleTag a_role, bool a_classAllows) {
                auto c = x.Make(Family::Posture, nullptr);   // the posture Key's target stays 0 (I2 convention)
                c.role = a_role;
                c.f.posture = a_kind;
                c.f.postureCurrent = s.drawn == a_kind;
                c.f.dist = (std::max)(0.0f, Finite(tgt->dist, 0.0f));
                c.f.foeOutOfMeleeReach = tgt->outOfMeleeReach;
                c.f.foeUnholy = tgt->unholy;
                c.f.outOfAmmo = !((k.bow && k.arrows > 0) || (k.crossbow && k.bolts > 0));
                c.f.staffCharged = k.staffCharged;
                c.f.classAllowsWeapon = (!gated || a_classAllows) && !(spellsHold && (a_kind == PostureKind::Melee || a_kind == PostureKind::Silver));
                if (s.perks.read && (a_kind == PostureKind::Melee || a_kind == PostureKind::Silver || a_kind == PostureKind::Bow)) {   // batch 3 part C
                    const auto& wd = s.perks.weaponDamage;
                    const float mel = (std::max)(wd[static_cast<std::size_t>(PerkWeapon::OneHand)], wd[static_cast<std::size_t>(PerkWeapon::TwoHand)]);
                    const float rng = wd[static_cast<std::size_t>(k.bow || !k.crossbow ? PerkWeapon::Bow : PerkWeapon::Crossbow)];
                    const float mine = a_kind == PostureKind::Bow ? rng : mel, sum = mel + rng;
                    if (sum > 0.0f && K::IsFinite(sum)) c.f.perkShare = mine / sum;
                }
                x.Push(c);
            };
            if (k.melee) posture(PostureKind::Melee, RoleTag::Melee, x.g.weaponMelee);
            if (k.bow || k.crossbow)
                posture(PostureKind::Bow, RoleTag::Ranged, (k.bow && x.g.weaponBow) || (k.crossbow && x.g.weaponCrossbow));
            if (k.staff) posture(PostureKind::Staff, RoleTag::Staff, x.g.weaponStaff);
            if (k.silver) posture(PostureKind::Silver, RoleTag::Silver, x.g.weaponMelee);
        }

        // ── casts ────────────────────────────────────────────────────────────────────────────────────────
        template <class X, class FoeList>
        MFO_HD inline void Casts(X& x, const FoeList& a_foes) {
            const auto& s = x.s;
            if (x.guard) return;   // a held guard denies all his own casts, heals included (marth Q-melee-3)
            const bool anyBusy  = s.handBusyLeft || s.handBusyRight;
            const bool bothBusy = s.handBusyLeft && s.handBusyRight;
            const float pool    = Finite(s.self.mp, 0.0f);
            const bool poolOk   = K::IsFinite(s.self.mpMax) && s.self.mpMax > 0.0f;
            // class_fit (ruling Q34) comes from the LIVE gate, read this tick. SpellEntry::onClass / fromMastered
            // are the same bits as the book measured them (up to 5 s old): the log and the board read those.
            const bool onClass      = !x.g.resolved || x.g.spellsOnClass;
            const bool fromMastered = x.g.resolved && x.g.spellsFromMastered;

            // Recipients of a heal or buff: himself first, then the readable allies.
            typename X::Party party = ScratchList<typename X::Party, Kernel::GenSlot::Party>(x.out); party.push_back(&s.self);   // the vector's initializer list
            for (const auto& a : s.allies)
                if (Readable(a)) party.push_back(&a);
            FoldOverflow(x.out, party);   // a bounded party that refused an ally refuses the whole result

            bool casterOnMe = false;
            for (const auto* f : a_foes)
                if (f->caster && f->targetId != 0 && f->targetId == s.self.id) { casterOnMe = true; break; }

            // His best castable offense spell on each kept foe (DamageValue's denominator), ONCE per tick: one pass over
            // the book per foe, not one per (spell, foe) pair.
            // MFO-B684: "castable" means the SAME tests the candidate loop below makes for that spell on that foe (class
            // Q34, hand P1, cost P2, its own target rule, a blast with no area) plus the reach the range curve vetoes at.
            // Without them a strong undead-only or out-of-reach spell shrank every offense score against a foe it can
            // never be cast on.
            constexpr float kRangeVeto = 1.15f;   // Cons::RangeSpell and RangeMelee veto above 1.15 x the reach (Catalogue.cpp)
            // F5: in EffectRate's unit (effect per cast second) so a stream, a bolt and a long DoT compare fairly; bestRaw keeps the best RAW cast (the placeholder
            // of an unmeasured spell is a share of it, and Overkill reads raw casts).
            float bestOn[Prune::kTopFoes] = {}, bestRaw[Prune::kTopFoes] = {};   // indexed by x.top, which holds at most kTopFoes
            for (const auto& o : s.book.entries) {
                if (o.source != SpellSource::Spell || o.drop != Prune::Drop::Keep || o.nature != Prune::Nature::Offense) continue;
                if (!o.measured || !(o.damage > 0.0f)) continue;
                if (!onClass && !fromMastered) continue;
                if (o.twoHanded ? anyBusy : bothBusy) continue;
                if (o.cost > 0.0f && (!poolOk || !Prune::Affordable(o.cost, pool))) continue;
                if (o.selfDelivery && !(o.areaUnits > 0.0f)) continue;
                const float oReach = (std::max)(0.0f, Finite(o.touch ? s.meleeReach : (o.selfDelivery ? o.FoeUnits() : o.reach), 0.0f));
                // M4 F6: a SELF blast is an option under the candidate loop's own tests (the foe inside, no 1.15 x; the census open), else it would be the yardstick
                // of every other spell without being a candidate itself.
                const bool selfArea = o.selfDelivery && o.areaUnits > 0.0f;
                if (selfArea) {
                    const AreaHits hits = EntryCensus(s, o, s.self, a_foes);
                    if (hits.allies > 0 || !hits.BystandersSafe()) continue;
                }
                for (std::size_t ti = 0; ti < x.top.size(); ++ti) {
                    const auto& foe = *x.top[ti];
                    if (o.undeadOnly && !foe.undead) continue;
                    if (Note(s.willWork, o.form, foe.id) == Tri::No) continue;   // F3 (and the level cap, F2): a pair WillWork refused is no option on that foe
                    if (oReach > 0.0f && Finite(foe.dist, 0.0f) > oReach * kRangeVeto) continue;
                    if (selfArea && !(Finite(foe.dist, 1.0e9f) <= oReach)) continue;
                    float raw = Estimate::SpellOn(o, foe);
                    float rate = EffectRate(x, o, raw);
                    if (const Estimate::Worth w = WorthOf(x, o, foe, a_foes); w.known) {   // S11b: both yardsticks in the candidate's units
                        raw = LiveBlend(x, raw, w.onTarget);
                        rate = LiveBlend(x, rate, w.PerSecond());
                    }
                    bestRaw[ti] = (std::max)(bestRaw[ti], raw);
                    bestOn[ti]  = (std::max)(bestOn[ti], rate);
                }
            }
            for (const auto& e : s.book.entries) {
                if (e.source == SpellSource::Staff) continue;        // staves: the posture layer
                if (x.holdQuiet && !e.silent) continue;              // G2 (CastBarred's): hidden and no blow ready -> a loud cast is not made (a soundless one is)
                // Scrolls (card S3): a candidate only once a scroll can be read as a cast (Snapshot::scrollRoad), for a
                // scroll user (ruling Q36), with one in stock. Offense / control / heal / buff only (the scroll sets).
                const bool scroll = e.source == SpellSource::Scroll;
                if (scroll && !(s.scrollRoad && x.g.scrollUser && e.count > 0)) continue;
                if (scroll && (e.nature == Prune::Nature::Summon || e.nature == Prune::Nature::Ward)) continue;
                if (e.drop != Prune::Drop::Keep) continue;           // P1 + "never generated"
                const Family fam = Prune::FamilyOf(e.nature);
                if (fam == Family::kCount) continue;
                // Ruling Q34: an off-class spell is a candidate ONLY when a mastered class grants it. (A scroll is
                // Q36's: the scroll-user gate above.)
                if (!scroll && !onClass && !fromMastered) { ++x.out.droppedClass; continue; }
                // P1: a two-hander needs both hands; while a heal stands on one it is not a candidate.
                if (e.twoHanded ? anyBusy : bothBusy) { ++x.out.droppedHand; continue; }
                // P2: cost over the pool drops every pair of this spell. An unreadable pool drops a priced spell.
                const bool priced = e.cost > 0.0f;
                if (priced && (!poolOk || !Prune::Affordable(e.cost, pool))) { ++x.out.droppedCost; continue; }

                const auto base = [&](const typename X::C* a_target) {
                    auto c = x.Make(scroll ? Family::Scroll : fam, a_target);
                    if (scroll) {
                        c.scrollOf = fam == Family::CastHeal || fam == Family::CastBuff ? fam : Family::CastOffense;
                        c.f.stock = e.count;
                    }
                    c.role = e.role;
                    // marth 11-12: scrolls IGNORE school affinity (no wave, no mastery bump).
                    if (!scroll) c.school = e.school;
                    if (!scroll && e.school >= 0 && static_cast<std::size_t>(e.school) < kSchools) c.schoolBump = x.g.schoolBump[static_cast<std::size_t>(e.school)];
                    // 1dfcuabd2pk: what his perks do for this spell's school (a spell he casts himself only: a scroll or a staff pays no magicka and
                    // the cost / magnitude entry points were asked about his SPELLS). < 0 = not known: Cons::BoostSpellPerks is then not applicable.
                    if (e.source == SpellSource::Spell) c.f.spellPerkEdge = PerkSpellEdge(s.perks, e.school);
                    c.form = e.form;
                    SetFormName(c, e);
                    if (priced) { c.f.cost = e.cost; c.f.magicka = pool; c.f.magickaMax = s.self.mpMax; }
                    c.f.handFree = true;   // the P1 test above already dropped a held hand
                    c.f.onClass = scroll ? true : onClass;
                    c.f.damageClass = x.g.damage;   // Decide caps a buff's score at the best viable offense (marth 2026-11-13)
                    c.f.fromMastered = fromMastered;
                    return c;
                };

                switch (e.nature) {
                case Prune::Nature::Offense:
                case Prune::Nature::Control: {
                    if (x.fleeRun) break;   // card G3: no offense while he flees
                    if (!scroll && CloseRefused(x, e)) { ++x.out.droppedTarget; x.out.closeRefused = true; break; }   // marth 2026-11-13: not until he survives closing
                    // Reach: Touch = a swing's reach; a Self-delivered blast reaches its own area; else the aimed
                    // reach (0 = the record gives none: range is then not applicable).
                    const float reach = e.touch ? s.meleeReach : (e.selfDelivery ? e.FoeUnits() : e.reach);
                    if (CastBarred(x, e)) { ++x.out.droppedTarget; break; }   // (the guard / holdQuiet gates were met above; this is the blast-area one)
                    for (std::size_t ti = 0; ti < x.top.size(); ++ti) {
                        const auto* foe = x.top[ti];
                        if (foe->noApproach) continue;   // 11-17: a foe kept past the chase cap is a threat read, never a cast target (spell reach 0 would not veto it)
                        if (e.undeadOnly && !foe->undead) { ++x.out.droppedTarget; continue; }   // its own target rule (FoeBarred's)
                        // M4 (placed-spells-plan 3.3): a SELF blast is centred on HIM, so the foe it is for must stand inside its radius (the range curve's 1.15 x slack is for a
                        // spell that is aimed: this one lands nowhere else). A foe past it is no target (not a candidate); the same unit as the census (units, centre to centre).
                        if (e.selfDelivery && e.areaUnits > 0.0f && !(Finite(foe->dist, 1.0e9f) <= e.FoeUnits())) { ++x.out.droppedTarget; continue; }
                        // marth 2026-11-13 ("all effect spell detection"): a spell whose lingering effects would all merely replace ones live on
                        // THIS foe (same base MGEF, or a keyword dispel: SpellBook's FoeFx mirror) is invalid until they run out.
                        if (FxAllReplaced(e.lingerFx, foe->liveFx)) { ++x.out.droppedTarget; continue; }
                        // fix/spell-worth C5 / F2: a level-capped effect (Calm / Frenzy / Demoralize / Rally / Turn Undead / Reanimate) cannot land on a foe above its
                        // cap, but the BOOK's cap was asked once against his current target and the perks that move it can be target-conditioned: it may not remove a
                        // pair on its own. The pair is skipped only when WillWork has answered No for it (its own per-foe verdict); while it has not answered, the
                        // pair stays for this lap and is queued into the ask list (Generated::capQueued -> NoteDecision), so the next lap knows. The spell is never vetoed.
                        if (Estimate::LevelCapBars(e.levelCap, foe->level)) {
                            const Tri ww = Note(s.willWork, e.form, foe->id);
                            if (ww == Tri::No) { ++x.out.droppedTarget; continue; }
                            if (ww == Tri::Unknown) x.out.capQueued.push_back({ e.form, foe->id });
                        }
                        // F1: a MEASURED offense spell that does nothing to THIS foe (an immune one: SpellOn 0 at 100 points of resist) is no candidate on it. Exploit
                        // used to veto it at resist 100; it no longer reads a resist the damage carries, so the veto is made here, and a fire book on a flame atronach
                        // never scores at full.
                        if (e.nature == Prune::Nature::Offense && e.measured && Estimate::Pos(e.damage) > 0.0f && !(Estimate::SpellOn(e, *foe) > 0.0f)) { ++x.out.droppedTarget; continue; }
                        auto c = base(foe);
                        x.Foe(c.f, *foe, true);
                        c.f.meleeRange = false;
                        c.f.reach = (std::max)(0.0f, Finite(reach, 0.0f));
                        c.f.concentration = e.concentration;
                        c.f.willWork = Note(s.willWork, e.form, foe->id);
                        if (e.undeadOnly) c.f.targetCond = Tri::Yes;
                        if (e.nature == Prune::Nature::Control && e.measured) {
                            c.f.controlSec = Estimate::Pos(e.controlSec);
                            if (x.t.spellWorth.live > 0.0f)   // S11b: the held seconds never run past the foe's expected life (the reader's own term)
                                c.f.controlSec = LiveBlend(x, c.f.controlSec, Estimate::ControlHeldSec(x.t.spellWorth, c.f.controlSec, Estimate::FoeLifeSec(s, *foe)));
                        }
                        // EXPLOIT (the resist consideration) is for the resist the damage does NOT carry (fix/spell-worth C3): a measured offense spell's
                        // SpellOn already read this foe's resists, so exploit reads none for it (0 = neutral); an unmeasured one and a control spell keep it.
                        if (e.resistAv >= 0 && !Estimate::ResistCarriedByDamage(e.nature == Prune::Nature::Offense, e.measured, e.damage))
                            c.f.resist = Finite(foe->Resist(e.resistAv), 0.0f);
                        if (e.nature == Prune::Nature::Offense) {   // what this cast does to THIS foe, against his best castable option on it
                            // fix/spell-worth C2: an UNMEASURED spell is worth a labelled placeholder share of his best measured option on this foe (Tuning::unmeasuredDamage,
                            // strictly below it), never a free pass: DamageValue and Overkill read a number instead of standing "not applicable". < 0 only when nothing
                            // is measured on this foe (MFO-B684's old answer).
                            c.f.expDamage = e.measured ? Estimate::SpellOn(e, *foe) : Estimate::UnmeasuredWorth(bestRaw[ti], x.t.unmeasuredDamage);
                            // F5: DamageValue's numerator, in the unit of its denominator (effect per cast second); the placeholder is a share of the best RATE
                            c.f.expRate = e.measured ? EffectRate(x, e, c.f.expDamage) : Estimate::UnmeasuredWorth(bestOn[ti], x.t.unmeasuredDamage);
                            if (e.measured && !(c.f.expDamage > 0.0f)) c.f.expRate = 0.0f;   // a measured 0 is a real 0
                            // F4: an unmeasured spell that has a yardstick gets NO weakness bonus (a placeholder is not a reason to prefer an element); the resist
                            // and immune side stays (it can only lower the spell)
                            if (!e.measured && c.f.expRate >= 0.0f) c.f.resist = (std::max)(c.f.resist, 0.0f);
                            c.f.effectRate = EffectRate(x, e, c.f.expDamage);   // 11-17b: the tie-break's first read
                            c.f.foeHealth = (std::max)(0.0f, Finite(foe->hp, 0.0f));
                            c.f.bestDamage = bestOn[ti];
                        }
                        if (e.areaUnits > 0.0f) {
                            // marth: never splash the party (the caster himself is not in the census) and, M2, never a bystander: ONE reader (iaus/AreaCensus.h).
                            // 11-17b: a blast at the TARGET reaches a body past its area (Estimate::kFireBodyPad, the ch.25 cast guard's area + 64); his own blast a body and a movement margin past it (AreaAllyPad, M4 F1)
                            // M3 review F2: a wall's hazard lives 30 s, so its bystander margin is a walking distance (kAreaGuard.wallMargin), not the cast moment's
                            const AreaHits hits = EntryCensus(s, e, *foe, a_foes);
                            c.f.hasArea = true;
                            c.f.foesInArea = static_cast<float>(hits.foes);
                            c.f.splashSafe = hits.allies == 0;
                            // Every offense area is guarded; a control area only when an effect of it is hostile (Harmony's calm is not), and then for allies too.
                            const bool control = e.nature == Prune::Nature::Control;
                            if (!control || e.hostileArea) {
                                c.f.areaGuardOk = hits.BystandersSafe() && !(control && hits.allies > 0);
                                if (!hits.BystandersSafe()) x.out.areaBlocked.push_back({ e.form, foe->id, hits.blind ? 0u : hits.firstBystander, hits.firstKind, hits.firstDist, e.areaUnits });
                            }
                        }
                        // M3 (placed-spells-plan 3.2): a WALL's stream also runs from him to the foe, and what it touches on the way is hit (a crime for a bystander).
                        // The footprint round the foe was read above (areaUnits is the hazard's radius); this is the line, with the same bystander rules. Allies on
                        // the line are the line-of-fire test's below.
                        if (e.wall && !e.selfDelivery) {
                            const AreaHits line = Estimate::AreaCensusLine(s, s.self, *foe, e.areaUnits, kAreaGuard.wallMargin);
                            if (!line.BystandersSafe()) {
                                const bool told = !c.f.areaGuardOk;   // the footprint already closed it and logged it
                                c.f.areaGuardOk = false;
                                if (!told) x.out.areaBlocked.push_back({ e.form, foe->id, line.blind ? 0u : line.firstBystander, line.firstKind, line.firstDist, e.areaUnits });
                            }
                        }
                        if (e.nature == Prune::Nature::Offense) {   // S11b: the reader's answer, blended in where it KNOWS the cast (live 0: this block changes nothing)
                            if (const Estimate::Worth w = WorthOf(x, e, *foe, a_foes); w.known) {
                                c.f.expDamage = LiveBlend(x, c.f.expDamage, w.onTarget);   // ONE foe: Overkill compares it with his health
                                c.f.expRate = LiveBlend(x, c.f.expRate, w.PerSecond());
                                c.f.effectRate = LiveBlend(x, c.f.effectRate, w.PerSecond());
                            }
                        }
                        // 11-17b THE LINE OF FIRE (field Jesper): the ch.25 cast guard refuses a cast with a party member in the corridor (80 u) or the blast, and the
                        // claim then sat 3-8.5 s unfired. The same test, ONE reader (Estimate::InLineOfFire), vetoes the candidate through splash_safe (a gate), and the
                        // pair is noted so Candidates remembers it a few seconds (Tuning::fireLineKeepSec) and the next lap re-picks instead of re-claiming it.
                        if (!e.selfDelivery && !e.touch)
                            for (const auto& a : s.allies)
                                if (Readable(a) && Estimate::InLineOfFire(s.self, *foe, a, e.areaUnits)) {
                                    c.f.splashSafe = false;
                                    x.out.fireBlocked.emplace_back(e.form, foe->id);
                                    break;
                                }
                        x.Push(c);
                    }
                    break;
                }
                case Prune::Nature::Heal:
                case Prune::Nature::Buff: {
                    const bool heal = e.nature == Prune::Nature::Heal;
                    for (const auto* r : party) {
                        const bool self = r == &s.self;
                        // self-delivery = himself only (design section 2), except a buff or heal a proxy road serves at an ally
                        // right now (e.allyRoad: Harbinger's delivery-flip proxy, or MFO's ConcProxy for a concentration spell;
                        // fix/mage-buff-loop item 5, heals since 1dfcuabd309). The candidate is the SOURCE spell; the reach below
                        // is e.reach, which for a Self spell is Heal Other's (Actuation::HealReach), the same test the road makes.
                        if (!self && e.selfDelivery && !e.AllyRoadTo(r->id)) continue;
                        const float hp = self ? x.selfHp : Pct(r->hp, r->hpMax);
                        if (heal && !Prune::Hurt(hp)) continue;   // hurt targets only
                        if (!heal && Kernel::Contains(e.activeOn, r->id)) {
                            ++x.out.droppedTarget;                // already active
                            continue;
                        }
                        const bool far = !self && !HealReaches(e, *r);
                        if (far) ++x.out.droppedTarget;
                        if (far && !(heal && s.moveAsk)) continue;   // a far heal is kept for the movement pass alone (Generated::moveOnly), when it asks
                        if (heal && !scroll && HealRefused(x, e, *r, self, far)) { if (!far) { ++x.out.droppedTarget; x.out.healRefused = true; } continue; }   // 11-17b: the heal safety rule
                        auto c = base(self ? nullptr : r);
                        if (self) SetTargetName(c, s.self);
                        c.f.inHealReach = Tri::Yes;
                        c.f.sight = self ? Sight::None : far ? Sight::Visible : r->sight;
                        if (heal && !self && s.moveAsk) c.f.reach = (std::max)(0.0f, Finite(e.reach, 0.0f));   // what the pass plans a place by. No heal consideration reads it
                        c.f.recipientHp = hp;
                        c.f.fleeHeal = heal && self && x.fleeRun;   // card G3: his own heal while he flees is cast first
                        c.f.recipientIsPlayer = r->isPlayer;
                        c.f.recipientDowned = r->downed;
                        if (heal) {
                            c.f.expHeal = e.measured ? Estimate::Pos(e.heal) : 0.0f;
                            c.f.concentration = e.concentration;
                            c.f.healRate = EffectRate(x, e, e.heal);
                            if (const Estimate::Worth w = WorthOf(x, e, *r, a_foes); w.known) {   // S11b: the rate never counts more than is missing (live 0: unchanged)
                                c.f.expHeal = LiveBlend(x, c.f.expHeal, w.onTarget);   // uncapped: HealFit is the overheal brake
                                c.f.healRate = LiveBlend(x, c.f.healRate, w.PerSecond());
                            }
                            c.f.effectRate = c.f.healRate;
                            c.f.bestHealRate = BestHealRateOn(x, *r, self, far);
                            c.f.recipientSelf = self;
                            c.f.recipientMissing = (std::max)(0.0f, Finite(r->hpMax, 0.0f) - Finite(r->hp, 0.0f));
                            c.f.recipientTtl = self ? x.selfTtl : Estimate::Ttl(r->hp, Estimate::IncomingOn(s, *r));
                            c.f.recipientHitsToDown = Estimate::HitsToDown(self ? s.self.hp : r->hp, self ? s.self : *r);   // 11-17g
                            c.f.recipientBeingHealed = r->beingHealed;
                        }
                        if (heal) {
                            c.f.alreadyActive = Note(s.liveStreams, e.form, self ? 0u : r->id) == Tri::Yes;
                        } else {
                            c.f.meleeBuff = e.meleeBuff;
                            if (e.light) {   // S4: whom a light goes to, and to whom never
                                c.f.lightBuff = true;
                                c.f.recipientWantsDark = Light::WantsDark(*r, x.t);
                                c.f.recipientLight = r->light;
                                c.f.lightRank = Light::RecipientRank(*r);
                            }
                            if (!scroll) c.f.handLost = HandLostShare(x, e);   // a scroll is read, never channelled
                            for (const auto* foe : a_foes)
                                if (Between(*foe, *r) <= s.meleeReach) { c.f.recipientInMelee = true; break; }
                        }
                        if (far) { x.out.moveOnlySight.push_back(r->sight); x.out.moveOnly.push_back(c); continue; }
                        x.Push(c);
                    }
                    break;
                }
                case Prune::Nature::Summon: {
                    if (e.liveSummon) { ++x.out.droppedTarget; break; }   // no live summon from it
                    auto c = base(nullptr);
                    c.f.liveSummon = false;
                    x.Push(c);
                    break;
                }
                case Prune::Nature::Ward: {
                    auto c = base(nullptr);
                    if (!scroll) c.f.handLost = HandLostShare(x, e);
                    c.f.casterOnMe = casterOnMe;
                    c.f.alreadyActive = Kernel::Contains(e.activeOn, s.self.id);
                    x.Push(c);
                    break;
                }
                case Prune::Nature::Unknown: break;
                }
            }
        }

    }

}

// ── 4. Generate's body (GenK::GenerateInto; iaus/Generate.cpp's Generate calls it) ──────────────────────────────────────────────────────────
namespace MFO::Iaus::GenK {

    template <Kernel::SnapContract S, Kernel::TuningContract T, class G>
    MFO_HD inline void GenerateInto(const S& a_s, const ClassGate& a_gate, const T& a_t, G& out) {   // out: a fresh G (the DLL: a new Generated)
        using X = Ctx<S, T, G>;
        if (!Readable(a_s.self)) { out.selfUnreadable = true; return; }   // unloaded: skip, never divide

        X x{ a_s, a_gate, a_t, out, 1.0f, 1.0f, 1.0f, 0, 1, {} };
        x.selfHp = Pct(a_s.self.hp, a_s.self.hpMax);
        x.selfSp = Pct(a_s.self.sp, a_s.self.spMax);
        x.selfMp = Pct(a_s.self.mp, a_s.self.mpMax);
        x.selfIncoming = Estimate::IncomingOn(a_s, a_s.self);
        x.selfTtl = Estimate::Ttl(a_s.self.hp, x.selfIncoming);
        x.fleeRun = a_s.fleeRun;
        x.casterLine = a_gate.resolved && a_gate.casterLine;
        x.guard = a_s.guardHeld;
        for (const auto& a : a_s.allies)
            if (a.isPlayer && Readable(a)) { x.playerTtl = Estimate::Ttl(a.hp, Estimate::IncomingOn(a_s, a)); break; }

        out.worstPartyHp = x.selfHp;
        for (const auto& a : a_s.allies) {
            if (!Readable(a)) continue;
            ++x.partyCount;
            out.worstPartyHp = K::Min(out.worstPartyHp, Pct(a.hp, a.hpMax));
        }
        out.emergency = Kernel::EmergencyLevelOf(out.worstPartyHp, a_t);

        // P3: the readable foes, then the top 5 by relevance.
        using Rels = Kernel::GenList<G, Prune::FoeIn, 0>;
        using Idxs = Kernel::GenList<G, std::size_t, 0>;
        typename X::Foes   foes = ScratchList<typename X::Foes, Kernel::GenSlot::Foes>(out);
        Rels  rel = ScratchList<Rels, Kernel::GenSlot::Rel>(out);
        for (const auto& f : a_s.foes) {
            if (!Readable(f) || f.id == 0 || f.id == a_s.self.id) continue;
            foes.push_back(&f);
            Prune::FoeIn in;
            in.id = f.id;
            in.dist = f.dist;
            in.hpPct = Pct(f.hp, f.hpMax);
            in.onMe = f.targetId != 0 && f.targetId == a_s.self.id;
            in.onCompanion = Kernel::FoeOnCompanion(f);
            in.current = a_s.currentTargetId != 0 && f.id == a_s.currentTargetId;
            in.companionTarget = Kernel::IsCompanionTarget(a_s, f.id);
            in.onDyingPlayer = f.targetId != 0 && f.targetId == a_s.playerId && x.playerTtl < kDyingSec;
            rel.push_back(in);
        }
        x.foeCount = static_cast<int>(foes.size());   // klint-allow(list-size): a GenList (std::size_t on the host's vector and on the kernel's lists), not a contracted member
        {   // 11-17: foes kept past the chase cap (noApproach: threat / detection reads, a bow's shots) rank AFTER every eligible foe, so a far foe
            // that targets him (onMe) cannot crowd a near one out of the top five. Not the foe on a dying player: he ranks with the near ones
            // (MFO-B1170, an archer's shot at him) and stays noApproach, so no walk and no cast.
            Rels relNear = ScratchList<Rels, Kernel::GenSlot::RelNear>(out), relFar = ScratchList<Rels, Kernel::GenSlot::RelFar>(out);
            Idxs idxNear = ScratchList<Idxs, Kernel::GenSlot::IdxNear>(out), idxFar = ScratchList<Idxs, Kernel::GenSlot::IdxFar>(out);
            for (std::size_t i = 0; i < foes.size(); ++i) { const bool far = foes[i]->noApproach && !rel[i].onDyingPlayer; (far ? relFar : relNear).push_back(rel[i]), (far ? idxFar : idxNear).push_back(i); }   // klint-allow(list-size): a GenList (std::size_t on the host's vector and on the kernel's lists), not a contracted member
            for (const std::size_t i : Kernel::TopFoesOf(relNear)) x.top.push_back(foes[idxNear[i]]);
            if (x.top.size() < Prune::kTopFoes)   // klint-allow(list-size): a GenList (std::size_t on the host's vector and on the kernel's lists), not a contracted member
                for (const std::size_t i : Kernel::TopFoesOf(relFar, Prune::kTopFoes - x.top.size())) x.top.push_back(foes[idxFar[i]]);   // klint-allow(list-size): a GenList (std::size_t on the host's vector and on the kernel's lists), not a contracted member
            FoldOverflow(out, foes); FoldOverflow(out, rel); FoldOverflow(out, relNear); FoldOverflow(out, relFar); FoldOverflow(out, idxNear); FoldOverflow(out, idxFar); FoldOverflow(out, x.top);   // bounded scratch lists: a refusal refuses the whole result
        }
        {   // feat/consumables: the fight's pressure, from the kept foes' levels against his (the same ratio Cons::FoeThreat reads)
            float share = 0.0f;
            for (const auto* f : x.top)
                share += FoePressureShare(SafeRatio(static_cast<float>(f->level), static_cast<float>(a_s.self.level), 1.0f), a_t.worth);
            x.pressure = Pressure(share, a_t.worth);
            x.castsWanted = CastsWanted(x);
        }
        out.foesSeen = foes.size();   // klint-allow(list-size): a GenList (std::size_t on the host's vector and on the kernel's lists), not a contracted member
        out.foesKept = x.top.size();   // klint-allow(list-size): a GenList (std::size_t on the host's vector and on the kernel's lists), not a contracted member

        // G2 Layer 1: hidden from every listed foe? (one detected foe = seen; one unknown = not known; none sneaking = not hidden)
        if (!foes.empty()) {
            bool anyYes = false, anyUnknown = false;
            for (const auto* f : foes) {
                if (f->detectsMe == Tri::Yes) anyYes = true;
                else if (f->detectsMe == Tri::Unknown) anyUnknown = true;
            }
            x.unseen = anyYes ? Tri::No : (anyUnknown ? Tri::Unknown : (a_s.selfSneaking ? Tri::Yes : Tri::No));
        }
        x.hold = a_s.hideRoad && x.unseen == Tri::Yes && (a_s.drawn == PostureKind::Melee || a_s.drawn == PostureKind::Silver || a_s.drawn == PostureKind::Bow);
        if (x.hold)
            for (const auto* f : foes)
                if (x.StrikeReady(*f)) { x.strikeReady = true; break; }
        x.holdQuiet = x.hold && !x.strikeReady;

        // The close-spell rule (needs x.top, holdQuiet, guard): refused only when he has a non-close castable offense to fall back to.
        // x.closeRefusing is still false here, which is what the fallback question needs.
        x.closeRefusing = x.casterLine && !Reposition::SurvivesClosing(a_s, a_t.worth) && CanCastOffense(x, 1.0f, true);
        x.out.closeRefusing = x.closeRefusing;

        Swings(x);
        Holds(x);
        Regroups(x);
        Guards(x);
        Decasts(x);
        if (a_s.hasBook) {
            Drinks(x);
            BuffPotions(x);
            Postures(x, foes);
            Casts(x, foes);
        }
        return;
    }

    // THE KERNEL ENTRY (MFO-B1012): the output is reset, filled, and true only when every list held it all. False: a_out is not a result, refuse the job.
    template <Kernel::SnapContract S, Kernel::TuningContract T>
    [[nodiscard]] MFO_HD inline bool TryGenerate(const S& a_s, const ClassGate& a_gate, const T& a_t, Kernel::GeneratedK& a_out) {
        a_out.Reset();
        GenK::GenerateInto(a_s, a_gate, a_t, a_out);
        return !a_out.Overflowed();
    }

}
