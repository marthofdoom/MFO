#include "PCH.h"
#include "RapportBias.h"
#include "Config.h"
#include "State.h"
#include "Followers.h"
#include "EngineOps.h"

namespace MFO::RapportBias {

    namespace {
        // What this file has ADDED to one follower's temporary modifiers, per row, plus the inputs that produced it (so the next
        // tick can tell nothing changed without reading the engine). Worker-domain, no lock (#4).
        struct Ledger {
            float        added[kRows] = {};
            std::uint8_t rank = 0;
            float        strength = -1.0f;
            bool         enabled = false;
        };
        std::unordered_map<RE::FormID, Ledger> g_ledger;

        // The most this file can ever add (peak x the strength cap of 2.0). A temporary modifier found at first sight within
        // (0, kStaleCap] is taken to be ours, left by a save written with the bias applied: the engine keeps the actor's
        // modifiers in the save and this plugin's ledger is session state. Frenzy / Fortify effects reach well past it.
        constexpr float kStaleCap = 4.01f;

        float Total(RE::Actor* a_actor, const RapportBiasRow& a_row) {
            auto* avo = a_actor->AsActorValueOwner();
            return avo ? avo->GetActorValue(a_row.av) : 0.0f;
        }
    }

    float BiasFor(const RapportBiasRow& a_row, std::uint8_t a_rank, float a_strength) {
        const float rank = static_cast<float>(std::clamp<std::uint8_t>(a_rank, 1, kMaxRank));
        const float frac = (rank - 1.0f) / static_cast<float>(kMaxRank - 1);   // rank I 0.0 ... rank V 1.0
        return std::max(0.0f, a_row.peak * frac * a_strength);
    }

    void Tick() {
        const bool  on       = Config::g_rapportBias.load();
        const float strength = on ? std::clamp(Config::g_rapportBiasStrength.load(), 0.0f, 2.0f) : 0.0f;
        const bool  enabled  = on && strength > 0.0f;

        for (const auto& h : Followers::g_active) {
            auto* actor = h.get().get();
            if (!actor) continue;
            const auto id  = actor->GetFormID();
            const auto rec = g_followers.find(id);
            // MFO off for him: Followers::ReleaseHeldState already took the bias back (Release); nothing to do here.
            if (rec == g_followers.end() || !rec->second.mfoEnabled) continue;
            const std::uint8_t rank = std::clamp<std::uint8_t>(rec->second.rank, 1, kMaxRank);

            auto [it, first] = g_ledger.try_emplace(id);
            auto& led = it->second;
            if (first) {
                // FIRST SIGHT this session (or after a load): sweep what an old save may have kept (see kStaleCap).
                for (std::size_t i = 0; i < kRows; ++i) {
                    const float t = actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, kRapportBiasRows[i].av);
                    if (t > 0.0f && t <= kStaleCap) led.added[i] = t;
                }
            }
            if (!first && led.rank == rank && led.enabled == enabled && led.strength == strength) continue;   // nothing changed

            float before[kRows], after[kRows], want[kRows];
            bool  changed = false;
            for (std::size_t i = 0; i < kRows; ++i) {
                const auto& row = kRapportBiasRows[i];
                const float cur = Total(actor, row);
                const float own = cur - led.added[i];   // his value without our modifier
                // Up only, then clamped so his own value plus ours never passes the engine's maximum (his own value stays if it is already past it).
                want[i]   = enabled ? std::clamp(BiasFor(row, rank, strength), 0.0f, std::max(0.0f, row.engineMax - own)) : 0.0f;
                before[i] = cur;
                after[i]  = own + want[i];
                if (std::fabs(want[i] - led.added[i]) > 0.001f) changed = true;
            }
            if (changed) {
                for (std::size_t i = 0; i < kRows; ++i) {
                    const float d = want[i] - led.added[i];
                    if (std::fabs(d) > 0.001f) EngineOps::AddTemporaryActorValueModifier(actor, kRapportBiasRows[i].av, d);
                    led.added[i] = want[i];
                }
                spdlog::info("[rapport] bias {} aggr {:.2f}->{:.2f} conf {:.2f}->{:.2f} assist {:.2f}->{:.2f} (rank {}, strength {:.2f}, {})",
                             actor->GetName() ? actor->GetName() : "?", before[0], after[0], before[1], after[1], before[2], after[2],
                             rank, strength, enabled ? "on" : "off");
            }
            led.rank = rank; led.enabled = enabled; led.strength = strength;
        }
    }

    void Release(RE::FormID a_actorID) {
        const auto it = g_ledger.find(a_actorID);
        if (it == g_ledger.end()) return;
        const auto led = it->second;
        g_ledger.erase(it);
        bool any = false;
        for (float v : led.added) if (std::fabs(v) > 0.001f) any = true;
        if (!any) return;
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_actorID);
        if (!actor) {
            // Said, never masked: the modifier stays on an actor that does not resolve; the next first sight of him sweeps it.
            spdlog::warn("[rapport] bias release {:08X}: the actor does not resolve -- his modifier ({:.2f} / {:.2f} / {:.2f}) is left "
                         "until he is next seen", a_actorID, led.added[0], led.added[1], led.added[2]);
            return;
        }
        float before[kRows], after[kRows];
        for (std::size_t i = 0; i < kRows; ++i) {
            before[i] = Total(actor, kRapportBiasRows[i]);
            after[i]  = before[i] - led.added[i];
            if (std::fabs(led.added[i]) > 0.001f)
                EngineOps::AddTemporaryActorValueModifier(actor, kRapportBiasRows[i].av, -led.added[i]);
        }
        spdlog::info("[rapport] bias {} aggr {:.2f}->{:.2f} conf {:.2f}->{:.2f} assist {:.2f}->{:.2f} (released)",
                     actor->GetName() ? actor->GetName() : "?", before[0], after[0], before[1], after[1], before[2], after[2]);
    }

    void Reset() { g_ledger.clear(); }
}
