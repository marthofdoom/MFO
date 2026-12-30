// THE FIXTURE LEDGER (dev builds only). marth 2026-11-09: "If the follower doesnt have the equipment
// the gambit spawns it for the test then remove only what it ADDED".
//
// RULES (Docs/SELFTEST.md "Fixtures"):
//   * ADD only what is missing: an item is topped up to the test's `atLeast` (the follower's own copies
//     count toward it), a spell is taught only if the follower does not know it.
//   * RECORD exactly what was added (form, count added, the follower's own count before) in g_ledger,
//     in the SAME main-thread closure as the engine call, so a save (main thread too) can never see an
//     add without its ledger entry or a ledger entry without its add.
//   * REMOVE only what was added and never the follower's own: an item comes off as
//     min(added, now - before), so the count never drops below what he had before the test (whatever
//     the test consumed is gone already and is not taken out of his own stock). A taught spell is
//     deselected from a hand that holds it, then removed.
//   * The runner never equips anything itself; the gambits under test do, through MFO's own roads,
//     and those roads own their release. The one equip state the runner can leave behind is a taught
//     spell still selected in a hand, which the cleanup deselects (Actor::DeselectSpell, the call
//     Papyrus UnequipSpell makes; Loadout.cpp uses it for the same reason).
//   * The ledger is in the 'MFST' co-save, so a save taken mid-test carries it; the first tick after
//     the load removes those orphans (Runner.cpp). A crash never saved anything newer than the last
//     save, whose ledger matches its world.

#include "selftest/ArmCalc.h"
#include "selftest/SelfTest_internal.h"
#include "selftest/FoeWatch.h"
#include "selftest/FoeProbe.h"
#include "MainThread.h"
#include "Runtime.h"
#include "cast/Actuation.h"   // SummonLimitNow (86e3e89w7 S1: the summon run's limit lift)
#include "cast/CostParity.h"   // Price: magickaLendCover sizes the lend by what he is really charged (field 1214c)

#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
#include <cmath>
#include <optional>
#include <unordered_map>

namespace MFO::SelfTest {

    RE::NiPoint3 SpawnPointFor(RE::Actor* a_follower) {
        auto pos = a_follower->GetPosition();
        const float base = a_follower->GetAngleZ();
        pos.x += std::sin(base) * kSpawnAhead;
        pos.y += std::cos(base) * kSpawnAhead;
        return pos;
    }

    namespace {
        // Spawned-hostile teardown state, per spawned ref (main thread only: PostFixtureCleanup's closure). See PostFixtureCleanup.
        struct FoeTeardown { int pass = 0; int disabledSeenPass = 0; std::uint32_t token = 0; bool seenTeammate = false; };
        constexpr float kConcLendSeconds = 8.0f;   // magickaLendCover for a CONCENTRATION spell: seconds of channel the lend covers (its cost is per second)
        constexpr int kTeardownDeleteLag = 30;   // passes (~frames) between IsDisabled() first seen and SetDelete: the queued disable task sets the flag mid-way (12-06 crash diag), so leave it time to finish
        std::unordered_map<RE::FormID, FoeTeardown> g_foeTeardown;
        constexpr float kSpawnApart = 110.0f;   // between two foes of one run
        constexpr int kTeardownMaxPasses = 120;   // ~2 s of frames at 60 fps; then ERROR and leave the foe disabled-pending, undeleted
        constexpr int kStandInMaxPasses = 1800;   // arm.follower's stand-in waits for a Papyrus call: ~30 s of frames at 60 fps
        constexpr int kDismissEvery = 60;         // passes between two "dismiss" calls while he still reads as a teammate

        // The same relocation row Probe.cpp uses (Probe.StartCombat, ids 38561 / 37608); the project's seat self-check refuses a
        // build that does not match. a_foe starts a fight with a_target. MAIN THREAD.
        bool StartCombatOn(RE::Actor* a_foe, RE::Actor* a_target) {
            if (!Runtime::Known()) return false;
            using func_t = bool(RE::Actor*, RE::Actor*, void*);
            static REL::Relocation<func_t> func{ REL::RelocationID(37608, 38561) };
            static const bool verified = Runtime::SeatVerified(func.address(), "Probe.StartCombat");
            if (!verified) return false;
            return func(a_foe, a_target, nullptr);
        }

        // MAIN THREAD. A bad placement must be VISIBLE (SetPosition does no ground / navmesh snap): ~2 s after the spawn, one line with the
        // foe's Z minus the follower's Z, whether it has 3D and sits in an attached cell. Reposts itself each frame until the deadline
        // (dev only, a few frames long); a foe or follower that is gone by then says so.
        void PostPlacementCheck(RE::FormID a_foe, RE::FormID a_follower, const std::string& a_testId) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            auto step = std::make_shared<std::function<void()>>();
            *step = [step, a_foe, a_follower, testId = a_testId, deadline]() {
                if (std::chrono::steady_clock::now() < deadline) { MainThread::Post(*step); return; }
                auto* foe = RE::TESForm::LookupByID<RE::Actor>(a_foe);
                auto* fol = RE::TESForm::LookupByID<RE::Actor>(a_follower);
                if (!foe || !fol) { spdlog::info("[selftest] spawn {:08X} placement check for {}: foe or follower no longer resolves", a_foe, testId); return; }
                const auto* cell = foe->GetParentCell();
                spdlog::info("[selftest] spawn {:08X} placement check for {} (~2 s after): foe Z - follower Z = {:.0f}, 3D loaded={}, cell {:08X} attached={}, distance {:.0f}, dead={}",
                             a_foe, testId, foe->GetPosition().z - fol->GetPosition().z, foe->Is3DLoaded(), cell ? cell->GetFormID() : 0u,
                             cell ? cell->IsAttached() : false, foe->GetPosition().GetDistance(fol->GetPosition()), foe->IsDead());
            };
            MainThread::Post(*step);
        }

        // MAIN THREAD. Places one hostile in front of the follower at ~700 units, records it in the ledger (same closure) and sets it on
        // him. Returns false + a_note on failure; whatever landed is in the ledger.
        // a_index > 0: a further foe of a run with SpawnSpec::count > 1; a_used: the points taken, a_ids: the foes placed.
        bool SpawnOne(RE::Actor* a_follower, const SpawnSpec& a_spec, std::uint32_t a_token, const std::string& a_testId, std::string& a_note,
                      int a_index, std::vector<RE::NiPoint3>& a_used, std::vector<RE::FormID>& a_ids) {
            RE::Actor* aim = a_spec.onPlayer ? RE::PlayerCharacter::GetSingleton() : a_follower;   // whom he is placed near and started on
            if (!aim) { a_note = "no player"; return false; }
            const RE::FormID baseId = VanillaForm(a_spec.baseLocal);
            auto*            base   = baseId ? RE::TESForm::LookupByID<RE::TESBoundObject>(baseId) : nullptr;
            if (!base) { a_note = std::format("Skyrim.esm base {:06X} does not resolve", a_spec.baseLocal); return false; }
            auto ref = a_follower->PlaceObjectAtMe(base, false);
            auto* foe = ref ? ref->As<RE::Actor>() : nullptr;
            if (!foe) { a_note = "PlaceObjectAtMe returned no actor"; return false; }
            {
                std::lock_guard lk(g_mx);   // ledger first: a failure below still gets the actor deleted
                g_ledger.push_back({ a_token, a_testId, a_follower->GetFormID(), FixtureKind::Spawn, foe->GetFormID(), 1,
                                     static_cast<std::int32_t>(baseId) });   // `before` = the BASE form id: cleanup only deletes an actor that still has it
                if (a_index == 0) g_spawnRef[a_token] = foe->GetFormID();
                else g_spawnMore[a_token].push_back(foe->GetFormID());
            }
            a_ids.push_back(foe->GetFormID());
            // REACHABLE PLACEMENT (1214b: the foe stood 258-402 units ABOVE the follower, SetPosition does no ground / navmesh snap, so a straight-ahead
            // point inside a slope put him on a ledge he could not walk off; his controller dropped after ~12 s and the fight never began). The point is
            // taken from the follower's own walkable navmesh (NavWalk.cpp WalkPoints: ledges are not crossed), as close as possible to the old
            // straight-ahead point, with a walk between 0.6 and 1.5 x kSpawnAhead. No navmesh read = the old point, said in the note (never masked).
            const RE::NiPoint3 ideal = SpawnPointFor(aim);
            RE::NiPoint3       at    = ideal;
            std::string        placeNote;
            {
                std::string why;
                const auto  pts  = WalkPoints(aim, nullptr, kSpawnAhead * 1.5f, why);
                const auto* best = static_cast<const NavPoint*>(nullptr);
                float       bestD = 0.0f;
                for (const auto& n : pts) {
                    if (n.walk < kSpawnAhead * 0.6f) continue;
                    if (std::any_of(a_used.begin(), a_used.end(), [&](const RE::NiPoint3& u) { return u.GetDistance(n.p) < kSpawnApart; })) continue;
                    const float dx = n.p.x - ideal.x, dy = n.p.y - ideal.y;
                    const float d  = dx * dx + dy * dy;
                    if (!best || d < bestD) { best = &n; bestD = d; }
                }
                if (best) {
                    at        = best->p;
                    placeNote = std::format("placed on his walkable navmesh (walk {:.0f} u, {:.0f} u from the straight-ahead point, dz {:.0f})", best->walk,
                                            std::sqrt(bestD), best->p.z - aim->GetPosition().z);
                } else {
                    at.x += kSpawnApart * static_cast<float>(a_index);   // never two on one spot
                    placeNote = std::format("NO walkable navmesh point {:.0f}-{:.0f} u away ({}): the straight-ahead point, which may be unreachable",
                                            kSpawnAhead * 0.6f, kSpawnAhead * 1.5f, why);
                }
            }
            a_used.push_back(at);
            foe->SetPosition(at, true);
            if (a_spec.setElements) {
                if (auto* avo = foe->AsActorValueOwner()) {
                    const std::pair<RE::ActorValue, float> want[] = { { RE::ActorValue::kResistFire, a_spec.resistFire },
                                                                      { RE::ActorValue::kResistFrost, a_spec.resistFrost } };
                    for (const auto& [av, value] : want) {
                        const float before = avo->GetActorValue(av);
                        avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, av, value - before);
                        spdlog::info("[selftest] spawn {:08X}: actor value {} set {:.0f} -> {:.0f} (wanted {:.0f})", foe->GetFormID(), static_cast<int>(av),
                                     before, avo->GetActorValue(av), value);
                    }
                }
            }
            if (a_spec.holdAliveHealth > 0.0f) {   // Q2: keep him alive until the verdict (the party killed the 12-07 foes in ~5 s); deleted at teardown, no take-back
                if (auto* avo = foe->AsActorValueOwner()) {
                    const float before = foe->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealth);
                    avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealth, a_spec.holdAliveHealth);
                    const float after = foe->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealth);
                    if (after - before < a_spec.holdAliveHealth * 0.99f)
                        spdlog::error("[selftest] spawn {:08X}: health lend of {:.0f} did NOT land (temporary modifier {:.1f} -> {:.1f}); the party may kill him before the verdict",
                                      foe->GetFormID(), a_spec.holdAliveHealth, before, after);
                    else
                        spdlog::info("[selftest] spawn {:08X}: health lent +{:.0f} (temporary modifier {:.1f} -> {:.1f}; current health {:.0f}) so he outlives the run",
                                     foe->GetFormID(), a_spec.holdAliveHealth, before, after, avo->GetActorValue(RE::ActorValue::kHealth));
                }
            }
            // THE FIGHT IS STARTED BOTH WAYS (1214b): the foe on the follower, and the follower on the foe. Exclusive mode gates his own
            // out-of-combat engage-on-sight (scheduler/CombatScan.cpp), and a follower does not start a fight on his own, so with only the foe's
            // side he fought only if the foe reached and hit him. Being in a fight with the run's own foe is the fixture every spawn test asks
            // for; the runner's "fight never started" check (Runner.cpp) says so loudly when even this does not hold.
            const bool engaged    = StartCombatOn(foe, aim);
            const bool folEngaged = a_index == 0 && StartCombatOn(a_follower, foe);   // one foe is enough to bring him into the fight
            a_note = std::format("spawned {:08X} '{}' (Skyrim.esm base {:06X}) ~{:.0f} units from the follower, {}; StartCombat {}, follower on the foe {}",
                                 foe->GetFormID(), foe->GetName() ? foe->GetName() : "?", a_spec.baseLocal,
                                 at.GetDistance(a_follower->GetPosition()), placeNote,
                                 engaged ? "issued" : "NOT issued (runtime/seat refused: it fights only if it aggroes on its own)",
                                 folEngaged ? "issued" : a_index ? "not asked (a further foe)" : "NOT issued");
            PostPlacementCheck(foe->GetFormID(), a_follower->GetFormID(), a_testId);
            return true;
        }
        // MAIN THREAD. Every foe of the run (SpawnSpec::count). false = one did not land; those that did are in the ledger.
        bool SpawnHostile(RE::Actor* a_follower, const SpawnSpec& a_spec, std::uint32_t a_token,
                          const std::string& a_testId, std::string& a_note) {
            std::vector<RE::NiPoint3> used;
            std::vector<RE::FormID>   ids;
            for (int i = 0; i < std::max(1, a_spec.count); ++i) {
                std::string note;
                const bool  ok = SpawnOne(a_follower, a_spec, a_token, a_testId, note, i, used, ids);
                a_note += (a_note.empty() ? "" : " / ") + note;
                if (!ok) return false;
            }
            if (a_spec.steered) {   // foe.probe: never one of foe.watch's natural fights
                FoeProbe::Begin(a_token, a_testId, a_follower->GetFormID(), ids.front());
                return true;
            }
            if (a_spec.natural) FoeWatch::Begin(a_token, a_testId, a_follower->GetFormID(), std::move(ids), a_spec.holdAliveHealth, a_spec.onPlayer);
            return true;
        }

        // MAIN THREAD. One magicka lend (M-C0): raises his PERMANENT (a_permanent) or TEMPORARY magicka modifier by a_amount, reads it back
        // and records what landed (kind "lendp" / "lend"). False + a_note when it did not land as asked (never masked); whatever did land is
        // in a_rec so the run's cleanup takes it back.
        bool LendMagicka(RE::Actor* a_actor, float a_amount, bool a_permanent, std::uint32_t a_token, const std::string& a_testId,
                         std::vector<Fixture>& a_rec, std::string& a_note) {
            const auto mod    = a_permanent ? RE::ACTOR_VALUE_MODIFIER::kPermanent : RE::ACTOR_VALUE_MODIFIER::kTemporary;
            const char* which = a_permanent ? "permanent" : "temporary";
            auto*       avo   = a_actor->AsActorValueOwner();
            if (!avo) { a_note = std::format("magicka lend of {:.0f} ({}): no actor-value owner", a_amount, which); return false; }
            const float before = a_actor->GetActorValueModifier(mod, RE::ActorValue::kMagicka);
            avo->RestoreActorValue(mod, RE::ActorValue::kMagicka, a_amount);   // adds a_amount to that modifier (the call the hurt fixture makes with kDamage)
            const float after  = a_actor->GetActorValueModifier(mod, RE::ActorValue::kMagicka);
            const float landed = after - before;
            if (landed > 0.05f)
                a_rec.push_back({ a_token, a_testId, a_actor->GetFormID(), a_permanent ? FixtureKind::LendP : FixtureKind::Lend, 0,
                                  static_cast<std::int32_t>(landed * 10.0f + 0.5f), static_cast<std::int32_t>(std::lround(before * 10.0f)) + kLendBeforeBias });
            if (std::abs(landed - a_amount) > 0.5f) {
                a_note = std::format("magicka lend of {:.0f} did not land ({} modifier {:.1f} -> {:.1f})", a_amount, which, before, after);
                return false;
            }
            a_note = std::format("magicka lent +{:.0f} ({} modifier {:.1f} -> {:.1f}; permanent magicka now {:.0f})", landed, which, before, after,
                                 avo->GetPermanentActorValue(RE::ActorValue::kMagicka));
            return true;
        }

        // ── THE SUMMON RUN (86e3e89w7 S1; SelfTest_internal.h SummonSpec). All MAIN THREAD. ─────────────────────────────
        constexpr const char* kSummonGmst = "iMaxSummonedCreatures";

        RE::Setting* SummonGmst() {
            auto* gsc = RE::GameSettingCollection::GetSingleton();
            auto* st  = gsc ? gsc->GetSetting(kSummonGmst) : nullptr;
            return (st && st->GetType() == RE::Setting::Type::kSignedInteger) ? st : nullptr;
        }

        // Put a slot's GMST lift back (when it lifted) and dispel the run's creatures (a_dispel). Logs both. The slot itself is
        // freed by the caller.
        void UndoSummonSlot(const SummonRunSlot& a_slot, bool a_dispel, const char* a_why) {
            if (a_dispel) {
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_slot.follower);
                auto* mt    = actor ? actor->AsMagicTarget() : nullptr;
                if (mt) MainThread::NoteLiveRead(__FUNCTION__);   // INVARIANTS #84: a live list, main thread only
                auto* list  = mt ? mt->GetActiveEffectList() : nullptr;
                std::vector<RE::ActiveEffect*> hits;
                std::string                   who;
                if (list) {
                    for (auto* ae : *list) {   // collect first: Dispel changes the list (cast/Direct.cpp DispelSpellEffectsOn)
                        if (!ae || !ae->spell || ae->spell->GetFormID() != a_slot.spell) continue;
                        hits.push_back(ae);
                        if (auto* se = skyrim_cast<RE::SummonCreatureEffect*>(ae)) {
                            auto cmd = se->commandedActor.get();
                            who += std::format("{}{:08X}", who.empty() ? "" : " ", cmd ? cmd->GetFormID() : 0u);
                        }
                    }
                }
                if (!hits.empty()) MainThread::NoteEngineWrite("selftest.summon-dispel");
                for (auto* ae : hits) ae->Dispel(true);
                spdlog::info("[selftest] fixture removed ({}): {:08X} dispelled {} effect(s) of '{}' (the run's creatures: {})", a_why,
                             a_slot.follower, hits.size(), FormName(a_slot.spell), who.empty() ? std::string("none") : who);
            }
            if (a_slot.lifted) {
                auto* st = SummonGmst();
                if (!st) {
                    spdlog::error("[selftest] fixture cleanup ({}): GMST {} not found as an integer -- the lift ({} -> {}) could NOT be put back",
                                  a_why, kSummonGmst, a_slot.gmstBefore, a_slot.gmstSet);
                    return;
                }
                const std::int32_t now = st->data.i;
                if (now != a_slot.gmstSet)
                    spdlog::warn("[selftest] fixture cleanup ({}): GMST {} is {}, not the {} the run set (something else changed it) -- "
                                 "putting the run's starting value {} back anyway", a_why, kSummonGmst, now, a_slot.gmstSet, a_slot.gmstBefore);
                st->data.i = a_slot.gmstBefore;
                if (st->GetSInt() != a_slot.gmstBefore)
                    spdlog::error("[selftest] fixture cleanup ({}): GMST {} restore did NOT take (reads {}, wanted {})", a_why, kSummonGmst,
                                  st->GetSInt(), a_slot.gmstBefore);
                else
                    spdlog::info("[selftest] fixture removed ({}): GMST {} put back {} -> {} (in memory only; GMSTs are not in the save)",
                                 a_why, kSummonGmst, now, a_slot.gmstBefore);
            }
        }

        std::string Join(const std::vector<std::string>& a_parts) {
            std::string out;
            for (const auto& p : a_parts) out += (out.empty() ? "" : ", ") + p;
            return out.empty() ? std::string("nothing (the follower had everything)") : out;
        }

    }

    // The runner's fight start, as at the spawn (1214b): the foe on the follower AND the follower on the foe. True when the foe's side was issued.
    bool StartFoeCombat(RE::Actor* a_foe, RE::Actor* a_target) {
        const bool ok = StartCombatOn(a_foe, a_target);
        if (a_target && a_foe) StartCombatOn(a_target, a_foe);
        return ok;
    }

    void PostFixtureAdd(std::uint32_t a_token, const std::string& a_testId, RE::FormID a_follower,
                        FixtureRequest a_req) {
        MainThread::Post([a_token, testId = a_testId, a_follower, req = std::move(a_req)]() {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_follower);
            if (!actor) {
                std::lock_guard lk(g_mx);
                g_acks[a_token] = { false, std::format("follower {:08X} did not resolve", a_follower), false };
                return;
            }
            if (req.spawn.hurtPct > 0.0f && !actor->IsEssential() && !actor->IsProtected()) {   // never damage a follower who can die of it
                std::lock_guard lk(g_mx);
                g_acks[a_token] = { false, "refused, the follower is neither essential nor protected: hurting him for the run could kill him", true };
                return;
            }
            if (req.summon.on) {   // 86e3e89w7 S1: ONE summon run at a time (the GMST lift is process wide); busy = RETRY, nothing added
                std::lock_guard lk(g_mx);
                if (g_summonSlot.token != 0 && g_summonSlot.token != a_token) {
                    g_acks[a_token] = { false, std::format("refused, another summon run (token {}, follower {:08X}) holds the summon slot",
                                                           g_summonSlot.token, g_summonSlot.follower), true };
                    return;
                }
                g_summonSlot          = {};
                g_summonSlot.token    = a_token;
                g_summonSlot.follower = a_follower;
                g_summonSlot.spell    = req.summon.spell;
            }
            if (req.summon.on) Actuation::DevResetSummon(a_follower, req.summon.spell);   // F1: per-RUN baseline for the dev counters (main, g_mx released, g_summonMx leaf inside)
            if (req.spawn.on) {   // SAFETY FIRST: nothing is added when a hostile may not be spawned here (RETRY, not an error)
                if (const char* why = SpawnUnsafeReason(actor)) {
                    std::lock_guard lk(g_mx);
                    g_acks[a_token] = { false, std::string("refused, ") + why, true };
                    return;
                }
            }
            std::vector<std::string> did;
            std::vector<Fixture>     rec;
            std::string              failed;
            for (const auto& it : req.items) {
                auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(it.form);
                if (!obj) { failed = std::format("item {:08X} does not resolve", it.form); break; }
                const std::int32_t cur = CountItem(actor, it.form);
                if (cur >= it.atLeast) continue;
                const std::int32_t want = it.atLeast - cur;
                actor->AddObjectToContainer(obj, nullptr, want, nullptr);
                const std::int32_t after = CountItem(actor, it.form);
                const std::int32_t got   = after - cur;
                if (got > 0) {
                    rec.push_back({ a_token, testId, a_follower, FixtureKind::Item, it.form, got, cur });
                    did.push_back(std::format("{} x{} (had {})", FormName(it.form), got, cur));
                }
                if (got != want) {   // never mask: the add did not land as asked
                    failed = std::format("added {} of {} '{}' (count {} -> {})", got, want, FormName(it.form),
                                         cur, after);
                    break;
                }
            }
            if (failed.empty()) {
                for (const auto sid : req.spells) {
                    auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(sid);
                    if (!sp) { failed = std::format("spell {:08X} does not resolve", sid); break; }
                    if (actor->HasSpell(sp)) continue;
                    actor->AddSpell(sp);
                    if (!actor->HasSpell(sp)) {
                        failed = std::format("AddSpell '{}' did not take", FormName(sid));
                        break;
                    }
                    rec.push_back({ a_token, testId, a_follower, FixtureKind::Spell, sid, 1, 0 });
                    did.push_back(std::format("taught '{}'", FormName(sid)));
                }
            }
            float coverLend = 0.0f;   // magickaLendCover: permanent magicka up to the dearest listed spell's cost + margin (three casts at least)
            if (failed.empty() && !req.magickaLendCover.empty()) {
                float want = 0.0f;
                for (const auto sid : req.magickaLendCover)
                    if (auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(sid)) {
                        // FIELD 1214c: the PRODUCT charges the cost-parity price P (CostParity.h), up to ~3x the engine's NPC cost on a list
                        // whose NPC curve is cheaper (Tuxborn: Conjure Familiar E 38.85 P 91.54; Bound Bow E 84.23 P 198.47). A lend sized from E
                        // alone left his maximum under P (summon: "magicka ran short" every lap) or one cast short (carrier.pairs' carried half:
                        // "cannot afford, cost 65.4, has 65.3"). Price is never below E, and with parity off it is E.
                        const float cost = CostParity::Price(actor, sp);
                        const bool conc = sp->GetCastingType() == RE::MagicSystem::CastingType::kConcentration;
                        // a concentration spell's cost is PER SECOND: size the lend in seconds of channel, not casts
                        const float concSec = req.concLendSec > 0.0f ? req.concLendSec : kConcLendSeconds;
                        want = std::max(want, conc ? cost * concSec : std::max(cost * 3.0f, cost + std::max(30.0f, cost * 0.10f)));
                    }
                auto* avo = actor->AsActorValueOwner();
                coverLend = std::max(0.0f, std::ceil(want - (avo ? avo->GetPermanentActorValue(RE::ActorValue::kMagicka) : 0.0f)));
            }
            for (const auto& [amount, perm] : { std::pair{ std::max(req.magickaLend, coverLend), true }, std::pair{ req.magickaLendTemp, false } }) {
                if (!failed.empty() || !(amount > 0.0f)) continue;
                std::string note;
                if (LendMagicka(actor, amount, perm, a_token, testId, rec, note)) did.push_back(note);
                else failed = note;
            }
            if (failed.empty() && req.fillMagicka) {
                const float lost = std::max(0.0f, -actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kMagicka));
                if (auto* avo = actor->AsActorValueOwner(); avo && lost > 0.0f) {
                    avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kMagicka, lost);
                    did.push_back(std::format("magicka refilled by {:.0f}", lost));
                }
            }
            if (failed.empty() && req.spawn.hurtPct > 0.0f) {
                if (auto* avo = actor->AsActorValueOwner()) {
                    const float dmg = std::max(0.0f, avo->GetActorValue(RE::ActorValue::kHealth) * req.spawn.hurtPct / 100.0f);
                    if (dmg > 0.0f) {
                        avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, -dmg);
                        rec.push_back({ a_token, testId, a_follower, FixtureKind::Hurt, 0, static_cast<std::int32_t>(dmg * 10.0f + 0.5f), 0 });
                        did.push_back(std::format("hurt Health by {:.0f} ({:.0f}%)", dmg, req.spawn.hurtPct));
                    }
                }
            }
            if (failed.empty() && req.summon.on) {   // 86e3e89w7 S1: the list's limit, lifted to 2 in memory when asked
                auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(req.summon.spell);
                const int before = sp ? Actuation::SummonLimitNow(actor, sp) : 0;
                int  after  = before;
                bool lifted = false;
                std::int32_t gmstBefore = 0, gmstSet = 0;
                if (!sp) {
                    failed = std::format("summon spell {:08X} does not resolve", req.summon.spell);
                } else if (req.summon.liftTo2 && before < 2) {
                    if (auto* st = SummonGmst(); !st) {
                        failed = std::format("GMST {} not found as an integer: the limit cannot be lifted", kSummonGmst);
                    } else {
                        gmstBefore = st->data.i;
                        gmstSet    = gmstBefore + (2 - before);
                        MainThread::NoteEngineWrite("selftest.summon-lift");
                        st->data.i = gmstSet;
                        lifted     = true;
                        after      = Actuation::SummonLimitNow(actor, sp);
                        spdlog::info("[selftest] fixture {}: GMST {} raised {} -> {} IN MEMORY for the run (his summon limit for '{}' {} -> {})",
                                     testId, kSummonGmst, gmstBefore, gmstSet, FormName(req.summon.spell), before, after);
                        did.push_back(std::format("GMST {} {} -> {} (limit {} -> {})", kSummonGmst, gmstBefore, gmstSet, before, after));
                        if (after < 2) failed = std::format("the lift did not raise his summon limit to 2 (reads {})", after);
                    }
                } else {
                    did.push_back(std::format("summon limit {} (no lift)", before));
                }
                std::lock_guard lk(g_mx);   // recorded in the same closure as the write: the cleanup / ClearAll put it back
                if (g_summonSlot.token == a_token) {
                    g_summonSlot.limitRead   = sp != nullptr;
                    g_summonSlot.limitBefore = before;
                    g_summonSlot.limitAfter  = after;
                    g_summonSlot.lifted      = lifted;
                    g_summonSlot.gmstBefore  = gmstBefore;
                    g_summonSlot.gmstSet     = gmstSet;
                }
            }
            if (failed.empty() && req.spawn.on) {
                std::string note;
                if (!SpawnHostile(actor, req.spawn, a_token, testId, note)) failed = "spawn failed: " + note;
                else did.push_back(note);
            }
            {
                // Whatever DID land is in the ledger even when a later part failed, so the cleanup that
                // follows the aborted run removes it.
                std::lock_guard lk(g_mx);
                for (auto& f : rec) g_ledger.push_back(std::move(f));
                g_acks[a_token] = { failed.empty(), failed.empty() ? Join(did) : failed + "; added so far: " + Join(did), false };
            }
        });
    }

    void PostFixtureCleanup(std::uint32_t a_token, const char* a_why) {
        MainThread::Post([a_token, why = std::string(a_why ? a_why : "")]() {
            // 86e3e89w7 S1: the summon run's creatures and GMST lift, in the SAME closure that unteaches the lent spell (below).
            std::optional<SummonRunSlot> slot;
            {
                std::lock_guard lk(g_mx);
                if (a_token != 0 && g_summonSlot.token == a_token) {
                    slot         = g_summonSlot;
                    g_summonSlot = {};
                }
            }
            if (slot) UndoSummonSlot(*slot, true, why.c_str());
            std::vector<Fixture> mine;
            {
                std::lock_guard lk(g_mx);
                for (const auto& f : g_ledger)
                    if (f.token == a_token) mine.push_back(f);
                if (a_token == 0) g_orphanCleanupInFlight = false;
            }
            if (mine.empty()) return;

            bool                     pending = false;   // a spawned hostile is still mid-teardown: this cleanup reposts itself (next frame)
            std::vector<std::size_t> doneIdx;   // indices into `mine` that are settled (removed or moot)
            for (std::size_t i = 0; i < mine.size(); ++i) {
                const auto& f     = mine[i];
                if (f.kind == FixtureKind::Spawn) {   // needs no follower; handled FIRST. A raw runtime id can be reused after a load: check the base.
                    if (f.testId == "arm.follower" && ArmSwordAway(f.form, static_cast<RE::FormID>(f.before), why.c_str())) {   // a sword, not an actor
                        doneIdx.push_back(i);
                        continue;
                    }
                    auto* foe = RE::TESForm::LookupByID<RE::Actor>(f.form);
                    auto* bo  = foe ? foe->GetBaseObject() : nullptr;
                    if (!foe || !bo || bo->GetFormID() != static_cast<RE::FormID>(f.before)) {
                        spdlog::info("[selftest] fixture removed ({}): spawned hostile {:08X} is gone (or that id now holds something else: base {:08X}, "
                                     "expected {:08X}) -- nothing deleted", why, f.form, bo ? bo->GetFormID() : 0u, static_cast<RE::FormID>(f.before));
                        g_foeTeardown.erase(f.form);
                    } else {
                        // PHASED TEARDOWN (12-06 Deck crash, diag-carrier-crash-1206): Actor::Disable only QUEUES a task (BSTaskPool::QueueDisable)
                        // that the job thread runs later; SetDelete in the same pass let the engine drop the actor first and the late disable built a
                        // movement controller from formID 0. So: pass 0 StopCombat + Disable, then SetDelete only on a pass AFTER the one that saw
                        // IsDisabled() true. The row stays in the ledger (and the cleanup reposts itself) until then.
                        const std::string nm = foe->GetName() ? foe->GetName() : "?";
                        // by his base: the run's own foe has a row with the same test id (review S2-1); the sword rows were handled above
                        const bool        standIn = f.testId == "arm.follower" && ArmIsStandIn(static_cast<RE::FormID>(f.before));
                        auto              it = g_foeTeardown.find(f.form);
                        // A state left by a chain that a load cut off is not this one: start again.
                        if (it != g_foeTeardown.end() && standIn && (it->second.token != f.token || (it->second.disabledSeenPass != 0 && !foe->IsDisabled()))) {
                            g_foeTeardown.erase(it);
                            it = g_foeTeardown.end();
                        }
                        if (it == g_foeTeardown.end()) {
                            const bool teammate = standIn && foe->IsPlayerTeammate();
                            if (standIn) {
                                ArmStandInDismiss(foe);
                                ArmStandInDrop(foe);
                            }
                            foe->StopCombat();
                            foe->Disable();
                            g_foeTeardown[f.form] = { 0, 0, f.token, teammate };
                            spdlog::info("[selftest] fixture teardown ({}): spawned hostile {:08X} '{}' (it is {}) stopped, disable QUEUED (pass 0); "
                                         "it is deleted on a later pass, once IsDisabled() has been seen true on an earlier one",
                                         why, f.form, nm, foe->IsDead() ? "dead" : "alive");
                            pending = true;
                            continue;
                        }
                        auto& st = it->second;
                        ++st.pass;
                        if (standIn) {
                            if (st.disabledSeenPass == 0 && foe->IsDisabled()) st.disabledSeenPass = st.pass;
                            const bool teammate = foe->IsPlayerTeammate();
                            st.seenTeammate = st.seenTeammate || teammate;
                            const bool ready = st.disabledSeenPass != 0 && st.pass >= st.disabledSeenPass + kTeardownDeleteLag;
                            switch (ArmCalc::StandInGoneOf(ready, teammate, st.seenTeammate, st.pass >= kStandInMaxPasses)) {
                            case ArmCalc::Gone::Delete:
                                foe->SetDelete(true);
                                spdlog::info("[selftest] fixture removed ({}): the stand-in {:08X} '{}' reads as no teammate, marked for deletion on pass {}{}", why,
                                             f.form, nm, st.pass, st.seenTeammate ? "" : " (never seen as a teammate: waited to the bound)");
                                g_foeTeardown.erase(it);
                                doneIdx.push_back(i);
                                break;
                            case ArmCalc::Gone::Leave:
                                spdlog::error("[selftest] fixture teardown ({}): the stand-in {:08X} '{}' is NOT DELETED after {} passes (teammate={} disabled={}): "
                                              "his row stays in the ledger, the next load of a save that holds it tries again. Do not keep playing on this save",
                                              why, f.form, nm, st.pass, teammate ? 1 : 0, foe->IsDisabled() ? 1 : 0);
                                g_foeTeardown.erase(it);
                                break;
                            default:
                                if (teammate && st.pass % kDismissEvery == 0) ArmStandInDismiss(foe);
                                pending = true;
                                break;
                            }
                            continue;
                        }
                        if (st.disabledSeenPass != 0 && st.pass >= st.disabledSeenPass + kTeardownDeleteLag) {
                            foe->SetDelete(true);
                            spdlog::info("[selftest] fixture removed ({}): spawned hostile {:08X} '{}' marked for deletion on pass {} (IsDisabled seen true on pass {})",
                                         why, f.form, nm, st.pass, st.disabledSeenPass);
                            g_foeTeardown.erase(it);
                        } else if (st.disabledSeenPass == 0 && foe->IsDisabled()) {
                            st.disabledSeenPass = st.pass;
                            spdlog::info("[selftest] fixture teardown ({}): spawned hostile {:08X} '{}' IsDisabled seen true on pass {}; delete on a later pass",
                                         why, f.form, nm, st.pass);
                            pending = true;
                            continue;
                        } else if (st.pass >= kTeardownMaxPasses) {
                            spdlog::error("[selftest] fixture teardown ({}): spawned hostile {:08X} '{}' was NOT disabled after {} passes -- left UNDELETED "
                                          "(deleting it now could crash the engine)", why, f.form, nm, st.pass);
                            g_foeTeardown.erase(it);
                        } else {
                            pending = true;
                            continue;
                        }
                    }
                    doneIdx.push_back(i);
                    continue;
                }
                auto*       actor = RE::TESForm::LookupByID<RE::Actor>(f.follower);
                if (!actor) {
                    spdlog::error("[selftest] fixture cleanup ({}): follower {:08X} does not resolve -- '{}' "
                                  "NOT removed yet, kept in the ledger for the next try",
                                  why, f.follower, FormName(f.form));
                    continue;
                }
                if (f.kind == FixtureKind::Item) {
                    auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(f.form);
                    if (!obj) {
                        spdlog::error("[selftest] fixture cleanup ({}): item {:08X} no longer resolves -- "
                                      "dropped from the ledger, nothing to remove", why, f.form);
                        doneIdx.push_back(i);
                        continue;
                    }
                    const std::int32_t cur    = CountItem(actor, f.form);
                    const std::int32_t remove = std::min(f.added, std::max(0, cur - f.before));
                    if (remove > 0)
                        actor->RemoveItem(obj, remove, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
                    const std::int32_t after = CountItem(actor, f.form);
                    spdlog::info("[selftest] fixture removed ({}): {:08X} '{}' x{} of {} added (count {} -> {}, "
                                 "his own before the test {}){}",
                                 why, f.follower, FormName(f.form), remove, f.added, cur, after, f.before,
                                 remove < f.added ? std::format(" -- {} used up during the test", f.added - remove)
                                                  : std::string{});
                    if (after != cur - remove)
                        spdlog::error("[selftest] fixture cleanup ({}): '{}' count is {} after removing {} from {}",
                                      why, FormName(f.form), after, remove, cur);
                    doneIdx.push_back(i);
                } else if (f.kind == FixtureKind::Lend || f.kind == FixtureKind::LendP) {
                    // Take back what was lent ("lendp" from the permanent modifier, "lend" from the temporary one). A live run takes back
                    // exactly the lend; an orphan loaded from a save never goes below his own modifier from before the lend.
                    const auto  mod   = f.kind == FixtureKind::LendP ? RE::ACTOR_VALUE_MODIFIER::kPermanent : RE::ACTOR_VALUE_MODIFIER::kTemporary;
                    const float lent  = f.added / 10.0f;
                    const float floor = static_cast<float>(f.before - kLendBeforeBias) / 10.0f;
                    const float cur   = actor->GetActorValueModifier(mod, RE::ActorValue::kMagicka);
                    const float take  = f.token != 0 ? lent : std::clamp(cur - floor, 0.0f, lent);
                    if (auto* avo = actor->AsActorValueOwner(); avo && take > 0.0f) avo->RestoreActorValue(mod, RE::ActorValue::kMagicka, -take);
                    const float after = actor->GetActorValueModifier(mod, RE::ActorValue::kMagicka);
                    const char* which = f.kind == FixtureKind::LendP ? "permanent" : "temporary";
                    if (take + 0.5f < lent || std::abs((cur - after) - take) > 0.5f)
                        spdlog::error("[selftest] fixture cleanup ({}): {:08X} magicka lend ({}): took back {:.1f} of {:.1f} (modifier {:.1f} -> {:.1f}, "
                                      "{:.1f} before the lend): something else changed it, or the save did not keep the lend; never taken below his own value",
                                      why, f.follower, which, cur - after, lent, cur, after, floor);
                    else
                        spdlog::info("[selftest] fixture removed ({}): {:08X} magicka lend ({}) of {:.1f} taken back (modifier {:.1f} -> {:.1f})",
                                     why, f.follower, which, take, cur, after);
                    doneIdx.push_back(i);
                } else if (f.kind == FixtureKind::NoRegen) {
                    // Give the rate back. An orphan loaded from a save only up to what the temporary modifier still takes off.
                    const float held = f.added / 100.0f;
                    const float cur  = actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kMagickaRate);
                    const float give = f.token != 0 ? held : std::clamp(-cur, 0.0f, held);
                    if (auto* avo = actor->AsActorValueOwner(); avo && give > 0.0f)
                        avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kMagickaRate, give);
                    const float after = actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kMagickaRate);
                    if (std::abs((after - cur) - give) > 0.05f)
                        spdlog::error("[selftest] fixture cleanup ({}): {:08X} MagickaRate not given back: {:.2f} of {:.2f} asked, modifier {:.2f} -> {:.2f}",
                                      why, f.follower, give, held, cur, after);
                    else
                        spdlog::info("[selftest] fixture removed ({}): {:08X} MagickaRate {:.2f} of {:.2f} given back (modifier {:.2f} -> {:.2f})", why,
                                     f.follower, give, held, cur, after);
                    doneIdx.push_back(i);
                } else if (f.kind == FixtureKind::Hurt) {
                    auto* avo = actor->AsActorValueOwner();
                    const float want = f.added / 10.0f;
                    const float dmg  = std::max(0.0f, -actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth));
                    const float heal = std::min(want, dmg);
                    if (avo && heal > 0.0f) avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, heal);
                    spdlog::info("[selftest] fixture removed ({}): {:08X} Health damage the test dealt: gave back {:.0f} of {:.0f} (damage now {:.0f})",
                                 why, f.follower, heal, want, dmg - heal);
                    doneIdx.push_back(i);
                } else {
                    auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(f.form);
                    if (!sp) { doneIdx.push_back(i); continue; }
                    for (const bool left : { true, false })
                        if (actor->GetEquippedObject(left) == sp) actor->DeselectSpell(sp);
                    actor->RemoveSpell(sp);
                    const bool still = actor->HasSpell(sp);
                    if (still)
                        spdlog::error("[selftest] fixture cleanup ({}): RemoveSpell '{}' on {:08X} did not take",
                                      why, FormName(f.form), f.follower);
                    else
                        spdlog::info("[selftest] fixture removed ({}): {:08X} unlearned '{}' (taught for {})",
                                     why, f.follower, FormName(f.form), f.testId);
                    doneIdx.push_back(i);
                }
            }

            {
                std::lock_guard lk(g_mx);
                for (const auto i : doneIdx) {
                    const auto& d = mine[i];
                    for (auto it = g_ledger.begin(); it != g_ledger.end(); ++it) {
                        if (it->token == d.token && it->follower == d.follower && it->kind == d.kind &&
                            it->form == d.form && it->testId == d.testId) {
                            g_ledger.erase(it);
                            break;
                        }
                    }
                }
            }
            if (pending) PostFixtureCleanup(a_token, why.c_str());   // the drain is swap-then-run: this runs on a LATER frame
        });
    }

    void PostMagickaLend(std::uint32_t a_token, const std::string& a_testId, RE::FormID a_follower, float a_amount, bool a_permanent) {
        {
            std::lock_guard lk(g_mx);
            g_lendAcks[a_token] = {};
        }
        MainThread::Post([a_token, testId = a_testId, a_follower, a_amount, a_permanent]() {
            auto*                actor = RE::TESForm::LookupByID<RE::Actor>(a_follower);
            std::vector<Fixture> rec;
            std::string          note = std::format("follower {:08X} did not resolve", a_follower);
            const bool           ok   = actor && LendMagicka(actor, a_amount, a_permanent, a_token, testId, rec, note);
            if (ok) spdlog::info("[selftest] mid-run fixture for {} on {:08X}: {}", testId, a_follower, note);
            else spdlog::error("[selftest] mid-run fixture for {} on {:08X} FAILED: {}", testId, a_follower, note);
            std::lock_guard lk(g_mx);
            for (auto& f : rec) g_ledger.push_back(std::move(f));
            g_lendAcks[a_token] = { true, ok, note };
        });
    }

    void PostRespawn(std::uint32_t a_token, const std::string& a_testId, RE::FormID a_follower, const SpawnSpec& a_spec) {
        MainThread::Post([a_token, testId = a_testId, a_follower, spec = a_spec]() {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_follower);
            if (!actor) return;
            if (const char* why = SpawnUnsafeReason(actor)) {
                spdlog::info("[selftest] respawn for {} refused: {}", testId, why);
                return;
            }
            std::string note;
            if (SpawnHostile(actor, spec, a_token, testId, note)) spdlog::info("[selftest] respawn for {}: {}", testId, note);
            else spdlog::error("[selftest] respawn for {} FAILED: {}", testId, note);
        });
    }

    void PostManaTopUp(RE::FormID a_follower) {
        MainThread::Post([a_follower]() {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_follower);
            auto* avo   = actor ? actor->AsActorValueOwner() : nullptr;
            if (!avo) return;
            const float dmg = -actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kMagicka);
            if (dmg <= 0.0f) return;
            MainThread::NoteEngineWrite("selftest.mana-topup");
            avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kMagicka, dmg);
        });
    }

    void PostDispelSummons(RE::FormID a_follower, RE::FormID a_spell, const char* a_why) {
        MainThread::Post([a_follower, a_spell, why = std::string(a_why)]() {
            SummonRunSlot slot;   // UndoSummonSlot's dispel only: no GMST lift to put back
            slot.follower = a_follower;
            slot.spell    = a_spell;
            UndoSummonSlot(slot, true, why.c_str());
        });
    }

    void RestoreSummonSlotNow(const char* a_why) {
        std::optional<SummonRunSlot> slot;
        {
            std::lock_guard lk(g_mx);
            if (g_summonSlot.token != 0) {
                slot         = g_summonSlot;
                g_summonSlot = {};
            }
        }
        // No dispel here: the world is being replaced (load / revert); a creature in a save lasts the spell's own duration.
        if (slot) UndoSummonSlot(*slot, false, a_why);
    }

}
