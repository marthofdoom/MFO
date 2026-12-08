#include "PCH.h"
#include "RapportBias.h"
#include "Config.h"
#include "State.h"
#include "Forms.h"
#include "Followers.h"
#include "EngineOps.h"
#ifdef MFO_DEV_SELFTEST
#include "selftest/SelfTest.h"
#endif
#include <unordered_set>

namespace MFO::RapportBias {

    static_assert(kRows == static_cast<std::size_t>(Forms::kRapportRows) && kMaxStep == Forms::kRapportSteps,
                  "RapportBias.h's table and Forms.h's ability grid must agree");

    namespace {
        // What this file last put on one follower, plus the inputs that produced it (so the next tick can tell nothing changed without
        // reading the engine). Session state only, worker-domain, no lock (#4). NOT the truth: the truth is HasSpell on his own
        // abilities, read at first sight after every load.
        struct Entry {
            int          want[kRows] = {};
            std::uint8_t rank = 0;
            float        strength = -1.0f;
            bool         enabled = false;
            bool         verify = false;   // a write was posted: read it back once an unpaused tick has passed since the post
            long         verifyDue = 0;    // g_unpausedTicks value at which the read-back may run
        };
        std::unordered_map<RE::FormID, Entry> g_entries;

        // Released but not yet confirmed gone: unresolved at release time (retried each tick), or removal posted (read back next tick).
        struct Pending { bool posted = false; int tries = 0; long due = 0; };
        std::unordered_map<RE::FormID, Pending> g_pending;
        constexpr int kPendingGiveUp = 600;   // ticks (~80 s at the pump rate) before an actor that never resolves is given up on, said

        // The load sweep for followers MFO knows (g_followers) who are not in the active party: once per session each.
        std::unordered_map<RE::FormID, int> g_sweepTries;
        std::unordered_set<RE::FormID>      g_swept;

        // Posts drain only in the player's per-frame Update, never under a pause (MainThread.h), so a read-back is due only after one
        // UNPAUSED tick has run since the post (the engine had a frame to drain it). Counted per Tick call while the game is not paused.
        long g_unpausedTicks = 0;
        bool g_paused = false;

        RE::SpellItem* Ability(std::size_t a_row, int a_step) {
            if (a_row >= kRows || a_step < 1 || a_step > kMaxStep) return nullptr;
            return Forms::g_rapportAbility[a_row][a_step - 1];
        }

        // The step he HAS now (largest held), 0 when he holds none, and `many` when he holds more than one for a row (stale or
        // unexplained: said by the caller).
        int HeldStep(RE::Actor* a_actor, std::size_t a_row, bool& a_many) {
            int held = 0, found = 0;
            for (int s = 1; s <= kMaxStep; ++s) {
                auto* sp = Ability(a_row, s);
                if (sp && a_actor->HasSpell(sp)) { held = s; ++found; }
            }
            a_many = found > 1;
            return held;
        }

        float Permanent(RE::Actor* a_actor, const RapportBiasRow& a_row) {
            auto* avo = a_actor->AsActorValueOwner();
            return avo ? avo->GetPermanentActorValue(a_row.av) : 0.0f;
        }
        float Current(RE::Actor* a_actor, const RapportBiasRow& a_row) {
            auto* avo = a_actor->AsActorValueOwner();
            return avo ? avo->GetActorValue(a_row.av) : 0.0f;
        }

        // The world is loading or just changed: the process lists are mid-rebuild and every follower reads absent, so "not in the party"
        // cannot be judged (Followers.cpp kLoadWindowS, the window the follower claim-through-load rule uses).
        bool InLoadWindow() {
            auto* ui = RE::UI::GetSingleton();
            if (!ui || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) return true;
            const float since = Followers::SecondsSinceTransition();
            return since >= 0.0f && since <= 60.0f;
        }

        // Post the removal of every one of our abilities (EngineOps re-checks HasSpell on the main thread, so a repeat is harmless).
        void PostRemoveAll(RE::Actor* a_actor) {
            for (std::size_t i = 0; i < kRows; ++i)
                for (int s = 1; s <= kMaxStep; ++s)
                    if (auto* sp = Ability(i, s)) EngineOps::RemoveSpell(a_actor, sp);
        }

        // Does he still hold any of our abilities? Said with its ids when asked, never guessed.
        bool HoldsAny(RE::Actor* a_actor) {
            for (std::size_t i = 0; i < kRows; ++i)
                for (int s = 1; s <= kMaxStep; ++s) {
                    auto* sp = Ability(i, s);
                    if (sp && a_actor->HasSpell(sp)) return true;
                }
            return false;
        }

        void ReadBack(RE::Actor* a_actor, RE::FormID a_id, const Entry& a_e) {
            bool bad = false, valueKnown = true;
            float cur[kRows], perm[kRows];
            // An actor out of the high process has no applied effects yet: his current value is not readable, which is not a failed write.
            if (!a_actor->GetHighProcess()) valueKnown = false;
            int   held[kRows];
            for (std::size_t i = 0; i < kRows; ++i) {
                bool many = false;
                held[i] = HeldStep(a_actor, i, many);
                perm[i] = Permanent(a_actor, kRapportBiasRows[i]);
                cur[i]  = Current(a_actor, kRapportBiasRows[i]);
                if (many || held[i] != a_e.want[i]) bad = true;
                else if (valueKnown && a_e.want[i] > 0 && cur[i] + 0.01f < perm[i] + static_cast<float>(a_e.want[i])) bad = true;   // below his own + our step
            }
            const char* nm = a_actor->GetName() ? a_actor->GetName() : "?";
            const auto text = [&]() {
                return std::format("conf want +{} has +{} value {:.2f} (permanent {:.2f}); assist want +{} has +{} value {:.2f} (permanent {:.2f})",
                                   a_e.want[0], held[0], cur[0], perm[0], a_e.want[1], held[1], cur[1], perm[1]);
            };
            if (bad)
                spdlog::warn("[rapport] read-back {} {:08X}: NOT as written: {} -- the abilities he holds differ, or the value is lowered by another effect "
                             "(a write that did not land is named by EngineOps on the main thread); left as is (the next load's reconcile corrects the abilities)",
                             nm, a_id, text());
            else if (!valueKnown)
                spdlog::info("[rapport] read-back {}: cannot read his value (not in the high process); abilities held: {}", nm, text());
            else
                spdlog::info("[rapport] read-back {}: {}", nm, text());
        }
    }

    int BiasStep(const RapportBiasRow& a_row, std::uint8_t a_rank, float a_strength) {
        const float rank = static_cast<float>(std::clamp<std::uint8_t>(a_rank, 1, kMaxRank));
        const float frac = (rank - 1.0f) / static_cast<float>(kMaxRank - 1);   // rank I 0.0 ... rank V 1.0
        const float raw  = a_row.peak * frac * a_strength;
        return std::clamp(static_cast<int>(std::floor(raw + 0.0001f)), 0, kMaxStep);   // the epsilon keeps 0.9999999 from flooring to 0
    }

    void Tick() {
        const bool  on       = Config::g_rapportBias.load();
        const float strength = on ? std::clamp(Config::g_rapportBiasStrength.load(), 0.0f, 2.0f) : 0.0f;
        const bool  biasOn   = on && strength > 0.0f;
        {
            auto* ui = RE::UI::GetSingleton();
            g_paused = !ui || ui->GameIsPaused();
            if (!g_paused) ++g_unpausedTicks;
        }

        for (const auto& h : Followers::g_active) {
            auto* actor = h.get().get();
            if (!actor) continue;
            const auto id  = actor->GetFormID();
            const auto rec = g_followers.find(id);
            // MFO off for him wants nothing (Followers::ReleaseHeldState also took it back; this covers a load that left it on him).
            const bool enabled = biasOn && rec != g_followers.end() && rec->second.mfoEnabled;
            std::uint8_t rank = rec != g_followers.end() ? std::clamp<std::uint8_t>(rec->second.rank, 1, kMaxRank) : 1;
#ifdef MFO_DEV_SELFTEST
            if (const auto ov = SelfTest::RapportRankOverride(id)) rank = std::clamp<std::uint8_t>(*ov, 1, kMaxRank);   // DEV self-test only: a rank that is never stored
#endif

            auto [it, first] = g_entries.try_emplace(id);
            auto& e = it->second;
            if (first) { g_pending.erase(id); g_sweepTries.erase(id); }

            if (e.verify && !g_paused && g_unpausedTicks >= e.verifyDue) { e.verify = false; ReadBack(actor, id, e); }

            // What he should have: the rank's step, never past his room (engine max minus his PERMANENT value; temporary effects such as
            // Courage do not shrink it, so it is stable).
            int want[kRows];
            float perm[kRows];
            for (std::size_t i = 0; i < kRows; ++i) {
                const auto& row = kRapportBiasRows[i];
                perm[i] = Permanent(actor, row);
                const int room = static_cast<int>(std::floor(row.engineMax - perm[i] + 0.0001f));
                want[i] = enabled ? std::clamp(std::min(BiasStep(row, rank, strength), room), 0, kMaxStep) : 0;
            }
            bool differs = first;
            for (std::size_t i = 0; i < kRows; ++i) if (want[i] != e.want[i]) differs = true;
            if (!differs) { e.rank = rank; e.enabled = enabled; e.strength = strength; continue; }

            // The abilities he holds right now: after a load these are the ones the save kept (ours, found by HasSpell, not guessed).
            int  held[kRows];
            bool anyMany = false;
            for (std::size_t i = 0; i < kRows; ++i) { bool many = false; held[i] = HeldStep(actor, i, many); anyMany |= many; }
            const char* nm = actor->GetName() ? actor->GetName() : "?";
            if (first && (held[0] != 0 || held[1] != 0 || anyMany))
                spdlog::info("[rapport] bias {} {:08X}: found our abilities from an earlier session (conf +{}, assist +{}{}); now wants conf +{}, assist +{}",
                             nm, id, held[0], held[1], anyMany ? ", more than one step held" : "", want[0], want[1]);

            for (std::size_t i = 0; i < kRows; ++i) {
                for (int s = 1; s <= kMaxStep; ++s) {
                    auto* sp = Ability(i, s);
                    if (!sp) {
                        if (s == want[i])   // said, never masked: the ESP lacks the form (Forms::Resolve named it at load)
                            spdlog::warn("[rapport] bias {} {:08X}: {} +{} ability is not in MFO.esp (old ESP?), nothing added", nm, id, kRapportBiasRows[i].name, s);
                        continue;
                    }
                    // No worker-side HasSpell filter: a removal may still be queued (a load sweep, a release), so the worker's read can lie.
                    // EngineOps re-checks HasSpell on main and posts drain in order, so the LAST post wins.
                    if (s == want[i]) EngineOps::AddSpell(actor, sp);
                    else EngineOps::RemoveSpell(actor, sp);
                }
            }
            spdlog::info("[rapport] bias {} {:08X} conf +{}->+{} (his permanent {:.2f}) assist +{}->+{} (his permanent {:.2f}) (rank {}, strength {:.2f}, {})",
                         nm, id, held[0], want[0], perm[0], held[1], want[1], perm[1], rank, strength, enabled ? "on" : "off");
            for (std::size_t i = 0; i < kRows; ++i) e.want[i] = want[i];
            e.rank = rank; e.enabled = enabled; e.strength = strength; e.verify = true; e.verifyDue = g_unpausedTicks + 1;
        }

        // Released followers: retry the unresolved, then read back the removal.
        for (auto it = g_pending.begin(); it != g_pending.end();) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(it->first);
            if (!actor) {
                if (++it->second.tries >= kPendingGiveUp) {
                    spdlog::warn("[rapport] bias release {:08X}: the actor never resolved in {} ticks -- any ability of ours on him stays in the save "
                                 "(the first sight of him after a load removes it)", it->first, kPendingGiveUp);
                    it = g_pending.erase(it);
                } else ++it;
                continue;
            }
            if (!it->second.posted) {
                PostRemoveAll(actor);
                it->second.posted = true;
                it->second.due = g_unpausedTicks + 1;
                spdlog::info("[rapport] bias {} {:08X}: released late (he resolves now), our abilities removed", actor->GetName() ? actor->GetName() : "?", it->first);
                ++it;
                continue;
            }
            if (g_paused || g_unpausedTicks < it->second.due) { ++it; continue; }   // the removal cannot have drained yet
            if (HoldsAny(actor))
                spdlog::warn("[rapport] read-back {} {:08X}: released, but he still holds one of our abilities (the removal was skipped); the next load's "
                             "reconcile removes it", actor->GetName() ? actor->GetName() : "?", it->first);
            else
                spdlog::info("[rapport] read-back {}: released, none of our abilities held", actor->GetName() ? actor->GetName() : "?");
            it = g_pending.erase(it);
        }

        // THE LOAD SWEEP for followers MFO knows but who are not in the party now (dismissed in an earlier session, or not recruited
        // yet this load): once each, remove any of OUR abilities he carries. Anyone else is never touched.
        const bool loadWindow = InLoadWindow();
        for (const auto& [id, rec] : g_followers) {
            if (loadWindow) break;   // absence from g_active is not a fact while the lists rebuild
            if (g_entries.count(id) || g_pending.count(id) || g_swept.count(id)) continue;
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
            if (!actor) {
                if (++g_sweepTries[id] >= kPendingGiveUp) {
                    spdlog::warn("[rapport] sweep {:08X}: the actor never resolved -- not swept this session", id);
                    g_swept.insert(id);
                }
                continue;
            }
            // Still a follower (eligible teammate, e.g. waiting in another cell, not yet in the process list): never swept; judged again later.
            if (Followers::IsEligibleFollower(actor)) continue;
            g_swept.insert(id);
            if (HoldsAny(actor)) {
                PostRemoveAll(actor);
                spdlog::info("[rapport] sweep {} {:08X}: he is not in the party and carried our abilities from an earlier session, removed",
                             actor->GetName() ? actor->GetName() : "?", id);
                g_pending[id] = Pending{ true, 0, g_unpausedTicks + 1 };   // read back after an unpaused tick
            }
        }
    }

    void Release(RE::FormID a_actorID) {
        const auto it = g_entries.find(a_actorID);
        const bool had = it != g_entries.end() && (it->second.want[0] > 0 || it->second.want[1] > 0);
        if (it != g_entries.end()) g_entries.erase(it);
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_actorID);
        if (!actor) {
            if (!had) return;   // nothing of ours was put on him this session; a save's leftover is swept at his first sight
            // Said, never masked: retried each tick (Tick) until he resolves.
            spdlog::warn("[rapport] bias release {:08X}: the actor does not resolve -- his abilities of ours are removed when he does (retried each tick)",
                         a_actorID);
            g_pending[a_actorID] = Pending{};
            return;
        }
        if (!had && !HoldsAny(actor)) return;
        PostRemoveAll(actor);
        g_pending[a_actorID] = Pending{ true, 0, g_unpausedTicks + 1 };   // read back after an unpaused tick
        spdlog::info("[rapport] bias {} {:08X} released: our abilities removed", actor->GetName() ? actor->GetName() : "?", a_actorID);
    }

    void Reset() {
        g_entries.clear();
        g_pending.clear();
        g_sweepTries.clear();
        g_swept.clear();
    }
}
