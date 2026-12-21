#pragma once
// tools/gpu/dllequiv/ViewOf.h -- the host -> view builder for the snapshot VIEWS of native/iaus/kernel/KSnap.h (GPU slice G4b). HOST ONLY, a test
// instrument: fuzz.cpp builds a SnapView from each random Snapshot and checks that every templated kernel (KEstimate.h, KDisengage.h) gives the
// view the very bits it gives the Snapshot, and that each view's defaults are the host struct's. A slot world (G6a) builds its views from its own
// arrays, not through this.
// The scalars are copied through the contract's X-lists (MFO_K_*_SCALARS), so a member added to a list is copied and compared here by itself.
// G4c1: the kit, its potion records and the perk read (KitView, PotionBuffView, PerkReadView) and the buff roles, in a tree that has them
// (DLLEQ_VIEW4C: kernel/KSpellWorth.h is G4c1's); the arrays are copied through MFO_K_*_ARRAYS the same way.
#include "iaus/Snapshot.h"
#include "iaus/kernel/KSnap.h"
#if __has_include("iaus/kernel/KSpellWorth.h")
#define DLLEQ_VIEW4C 1
#endif
// G4c2: the tuning view (kernel/KTuning.h) for Generate on the views, in a tree that has it (DLLEQ_VIEW4C2: kernel/KGenerate.h is G4c2's)
#if __has_include("iaus/kernel/KGenerate.h")
#define DLLEQ_VIEW4C2 1
#include "iaus/kernel/KGenerate.h"
#include "iaus/kernel/KTuning.h"
#endif

// G6n: the decision's tuning view (kernel/KDecide.h), in a tree that has it (DLLEQ_DECIDE6N)
#if __has_include("iaus/kernel/KDecide.h")
#define DLLEQ_DECIDE6N 1
#include "iaus/kernel/KDecide.h"
#endif
// G6n: the reach book's kernel text (kernel/KReachBook.h), in a tree that has it (DLLEQ_LEARN6N)
#if __has_include("iaus/kernel/KReachBook.h")
#define DLLEQ_LEARN6N 1
#include "iaus/kernel/KReachBook.h"
#endif
// G5b: the movement pass's tuning view, in a tree that has it (DLLEQ_VIEW5B: kernel/KSpots.h is G5b's)
#if __has_include("iaus/kernel/KSpots.h")
#define DLLEQ_VIEW5B 1
#include "iaus/kernel/KTuning.h"
#endif

#include <cstring>
#include <deque>
#include <string>
#include <vector>

namespace DllEquiv {
    using namespace MFO::Iaus;
    using namespace MFO::Iaus::Kernel;

    // Owns every array a view points into. A list is kept in its own std::vector inside a deque: neither moves an element buffer once built.
    struct ViewStore {
        std::deque<std::vector<std::uint32_t>>  u32;
        std::deque<std::vector<FxKeyView>>      fx;
        std::deque<std::vector<ResistRow>>      rows;
        std::deque<std::vector<LiveLight>>      lights;
        std::deque<std::vector<CombatantView>>  actors;
        std::deque<std::vector<SpellEntryView>> spells;
        std::deque<std::vector<AreaActor>>      area;
        std::deque<std::vector<SpellTargetNote>> notes;

        template <class T>
        static MFO::Kern::KSpan<const T> Keep(std::deque<std::vector<T>>& a_into, std::vector<T> a_v) {
            a_into.push_back(std::move(a_v));
            const std::vector<T>& k = a_into.back();
            return MFO::Kern::KSpan<const T>(k.data(), static_cast<int>(k.size()));
        }
        MFO::Kern::KSpan<const ResistRow> Rows(const std::vector<std::pair<int, float>>& a_v) {
            std::vector<ResistRow> r;
            for (const auto& p : a_v) r.push_back(ResistRow{ p.first, p.second });
            return Keep(rows, std::move(r));
        }
        FxKeyView Of(const FxKey& a) {
            FxKeyView v;
#define DLLEQ_COPY(T, n, d) v.n = a.n;
            MFO_K_FXKEY_SCALARS(DLLEQ_COPY)
            v.keywords = Keep(u32, a.keywords);
            return v;
        }
        MFO::Kern::KSpan<const FxKeyView> Fx(const std::vector<FxKey>& a_v) {
            std::vector<FxKeyView> r;
            for (const FxKey& k : a_v) r.push_back(Of(k));
            return Keep(fx, std::move(r));
        }
        CombatantView Of(const Combatant& a) {
            CombatantView v;
            MFO_K_COMBATANT_SCALARS(DLLEQ_COPY)
            v.liveFx = Fx(a.liveFx);
            v.lights = Keep(lights, a.lights);
            v.resists = Rows(a.resists);
            return v;
        }
        SpellEntryView Of(const SpellEntry& a) {
            SpellEntryView v;
            MFO_K_SPELLENTRY_SCALARS(DLLEQ_COPY)
            v.activeOn = Keep(u32, a.activeOn);
            v.lingerFx = Fx(a.lingerFx);
            v.fx = Fx(a.fx);
            v.allyRoadOn = Keep(u32, a.allyRoadOn);
            v.buffResists = Rows(a.buffResists);
            return v;
        }
        SnapView Of(const Snapshot& a) {
            SnapView v;
            MFO_K_SNAPSHOT_SCALARS(DLLEQ_COPY)
            v.self = Of(a.self);
            std::vector<CombatantView> fs, as;
            for (const Combatant& c : a.foes) fs.push_back(Of(c));
            for (const Combatant& c : a.allies) as.push_back(Of(c));
            v.foes = Keep(actors, std::move(fs));
            v.allies = Keep(actors, std::move(as));
            v.areaActors = Keep(area, a.areaActors);
            std::vector<SpellEntryView> es;
            for (const SpellEntry& e : a.book.entries) es.push_back(Of(e));
            v.book.entries = Keep(spells, std::move(es));
            v.willWork = Keep(notes, a.willWork);
            v.liveStreams = Keep(notes, a.liveStreams);
#if defined(DLLEQ_VIEW4C)
            v.book.kit = Of(a.book.kit);
            v.buffRoles = a.buffRoles;
            v.perks = Of(a.perks);
#endif
            return v;
        }
#if defined(DLLEQ_VIEW4C)
#define DLLEQ_COPYARR(T, n, N) for (std::size_t i = 0; i < (N); ++i) v.n[i] = a.n[i];
        PotionBuffView Of(const PotionBuff& a) {
            PotionBuffView v;
            MFO_K_POTIONBUFF_SCALARS(DLLEQ_COPY)
            return v;
        }
        BuffTypeStockView Of(const BuffTypeStock& a) {
            BuffTypeStockView v;
            MFO_K_BUFFTYPESTOCK_ARRAYS(DLLEQ_COPYARR)
            return v;
        }
        KitView Of(const Kit& a) {
            KitView v;
            MFO_K_KIT_SCALARS(DLLEQ_COPY)
            MFO_K_KIT_ARRAYS(DLLEQ_COPYARR)
            for (std::size_t i = 0; i < kBuffKinds; ++i) v.buff[i] = Of(a.buff[i]);
            for (std::size_t i = 0; i < kSkillLines; ++i) v.skillBuff[i] = Of(a.skillBuff[i]);
            for (std::size_t i = 0; i < 3; ++i) v.restoreFood[i] = Of(a.restoreFood[i]);
            v.buffTypes = Of(a.buffTypes);
            return v;
        }
        PerkReadView Of(const PerkRead& a) {
            PerkReadView v;
            MFO_K_PERKREAD_SCALARS(DLLEQ_COPY)
            MFO_K_PERKREAD_ARRAYS(DLLEQ_COPYARR)
            return v;
        }
#undef DLLEQ_COPYARR
#endif
#if defined(DLLEQ_VIEW4C2)
        static TuningView Of(const Tuning& a) {
            TuningView v;
            MFO_K_TUNING_SCALARS(DLLEQ_COPY)
            v.worth = a.worth;
            v.spellWorth = a.spellWorth;
            return v;
        }
#endif
#undef DLLEQ_COPY
    };

#if defined(DLLEQ_DECIDE6N)
    inline DecideTuningView DecideTuningOf(const Tuning& a) {
        DecideTuningView v;
#define DLLEQ_COPY6N(T, n, d) v.n = a.n;
        MFO_K_DECIDE_SCALARS(DLLEQ_COPY6N)
#undef DLLEQ_COPY6N
        for (std::size_t i = 0; i < a.sharp.size(); ++i) v.sharp[i] = a.sharp[i];
        return v;
    }
#endif
#if defined(DLLEQ_VIEW5B)
    // The curve table stays the Tuning's: a_t must outlive the view.
    inline MoveTuningView MoveOf(const Tuning& a) {
        MoveTuningView v;
#define DLLEQ_COPY(T, n, d) v.n = a.n;
        MFO_K_MOVE_SCALARS(DLLEQ_COPY)
#undef DLLEQ_COPY
        v.curve = a.curve.data();
        return v;
    }
#endif

    // How many scalar defaults of the views differ (bit for bit) from the host structs' (0 = the X-lists carry the host's defaults). a_names: the
    // members that differ, for the harness row (MFO-B1002) and the fuzz line.
    inline int DefaultMismatches(std::string* a_names = nullptr) {
        int bad = 0;
        const auto off = [&](const char* a_n) { ++bad; if (a_names) { *a_names += ' '; *a_names += a_n; } };
#define DLLEQ_CMP(T, n, d) { const T x = h.n, y = v.n; if (std::memcmp(&x, &y, sizeof(T)) != 0) off(#n); }
        { const FxKey h{}; const FxKeyView v{}; MFO_K_FXKEY_SCALARS(DLLEQ_CMP) }
        { const Combatant h{}; const CombatantView v{}; MFO_K_COMBATANT_SCALARS(DLLEQ_CMP) }
        { const SpellEntry h{}; const SpellEntryView v{}; MFO_K_SPELLENTRY_SCALARS(DLLEQ_CMP) }
        { const Snapshot h{}; const SnapView v{}; MFO_K_SNAPSHOT_SCALARS(DLLEQ_CMP) }
#if defined(DLLEQ_VIEW4C)
#define DLLEQ_CMPARR(T, n, N) for (std::size_t i = 0; i < (N); ++i) { const T x = h.n[i], y = v.n[i]; if (std::memcmp(&x, &y, sizeof(T)) != 0) off(#n); }
        { const PotionBuff h{}; const PotionBuffView v{}; MFO_K_POTIONBUFF_SCALARS(DLLEQ_CMP) }
        { const BuffTypeStock h{}; const BuffTypeStockView v{}; MFO_K_BUFFTYPESTOCK_ARRAYS(DLLEQ_CMPARR) }
        { const Kit h{}; const KitView v{}; MFO_K_KIT_SCALARS(DLLEQ_CMP) MFO_K_KIT_ARRAYS(DLLEQ_CMPARR) }
        { const PerkRead h{}; const PerkReadView v{}; MFO_K_PERKREAD_SCALARS(DLLEQ_CMP) MFO_K_PERKREAD_ARRAYS(DLLEQ_CMPARR) }
        {   // the kit's own records (each a PotionBuff, default) and the snapshot's buff roles
            const Kit kh{}; const KitView kv{};
            for (std::size_t j = 0; j < kBuffKinds; ++j) { const PotionBuff& h = kh.buff[j]; const PotionBuffView& v = kv.buff[j]; MFO_K_POTIONBUFF_SCALARS(DLLEQ_CMP) }
            for (std::size_t j = 0; j < kSkillLines; ++j) { const PotionBuff& h = kh.skillBuff[j]; const PotionBuffView& v = kv.skillBuff[j]; MFO_K_POTIONBUFF_SCALARS(DLLEQ_CMP) }
            for (std::size_t j = 0; j < 3; ++j) { const PotionBuff& h = kh.restoreFood[j]; const PotionBuffView& v = kv.restoreFood[j]; MFO_K_POTIONBUFF_SCALARS(DLLEQ_CMP) }
            const Snapshot sh{}; const SnapView sv{};
            if (sh.buffRoles.melee != sv.buffRoles.melee || sh.buffRoles.ranged != sv.buffRoles.ranged || sh.buffRoles.caster != sv.buffRoles.caster
                || sh.buffRoles.sneaks != sv.buffRoles.sneaks) off("buffRoles");
        }
#undef DLLEQ_CMPARR
#endif
#if defined(DLLEQ_VIEW4C2)
        {   // G4c2: the tuning view's scalars and its two tables (bit for bit) against Tuning's defaults
            const Tuning h{}; const TuningView v{}; MFO_K_TUNING_SCALARS(DLLEQ_CMP)
            if (std::memcmp(&h.worth, &v.worth, sizeof(WorthTable)) != 0 || std::memcmp(&h.spellWorth, &v.spellWorth, sizeof(SpellWorth)) != 0) off("worth/spellWorth");
        }
#endif
#if defined(DLLEQ_DECIDE6N)
        { const Tuning h{}; const DecideTuningView v{}; MFO_K_DECIDE_SCALARS(DLLEQ_CMP)
          if (std::memcmp(DefaultTuning().sharp.data(), v.sharp, sizeof v.sharp) != 0) off("sharp"); }   // filled by DefaultTuning, not by Tuning{}
        { const Decision h{}; const DecisionK v{}; MFO_K_DECISION_SCALARS(DLLEQ_CMP) }
#endif
#if defined(DLLEQ_VIEW5B)
        { const Tuning h{}; const MoveTuningView v{}; MFO_K_MOVE_SCALARS(DLLEQ_CMP) }
#endif
#undef DLLEQ_CMP
        return bad;
    }
}
