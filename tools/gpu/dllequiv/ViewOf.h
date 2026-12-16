#pragma once
// tools/gpu/dllequiv/ViewOf.h -- the host -> view builder for the snapshot VIEWS of native/iaus/kernel/KSnap.h (GPU slice G4b). HOST ONLY, a test
// instrument: fuzz.cpp builds a SnapView from each random Snapshot and checks that every templated kernel (KEstimate.h, KDisengage.h) gives the
// view the very bits it gives the Snapshot, and that each view's defaults are the host struct's. A slot world (G6a) builds its views from its own
// arrays, not through this.
// The scalars are copied through the contract's X-lists (MFO_K_*_SCALARS), so a member added to a list is copied and compared here by itself.
#include "iaus/Snapshot.h"
#include "iaus/kernel/KSnap.h"

#include <cstring>
#include <deque>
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
            return v;
        }
#undef DLLEQ_COPY
    };

    // How many scalar defaults of the views differ (bit for bit) from the host structs' (0 = the X-lists carry the host's defaults).
    inline int DefaultMismatches() {
        int bad = 0;
#define DLLEQ_CMP(T, n, d) { const T x = h.n, y = v.n; if (std::memcmp(&x, &y, sizeof(T)) != 0) ++bad; }
        { const FxKey h{}; const FxKeyView v{}; MFO_K_FXKEY_SCALARS(DLLEQ_CMP) }
        { const Combatant h{}; const CombatantView v{}; MFO_K_COMBATANT_SCALARS(DLLEQ_CMP) }
        { const SpellEntry h{}; const SpellEntryView v{}; MFO_K_SPELLENTRY_SCALARS(DLLEQ_CMP) }
        { const Snapshot h{}; const SnapView v{}; MFO_K_SNAPSHOT_SCALARS(DLLEQ_CMP) }
#undef DLLEQ_CMP
        return bad;
    }
}
