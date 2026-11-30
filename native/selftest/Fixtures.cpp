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

#include "selftest/SelfTest_internal.h"
#include "EngineOps.h"
#include "MainThread.h"
#include "Sightline.h"
#include "apmf/APMFBridge.h"   // FindStandPoint (SpawnSpec::clearSpot)
#include "Runtime.h"

#include <cmath>

namespace MFO::SelfTest {

    namespace {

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

        // MAIN THREAD. SpawnSpec::clearSpot: a standable point the follower sees, the front first. a_distance (the spec's) is tried FIRST
        // (a test that wants the foe far away or near keeps it when the ground allows), then 900 (only when that was farther), 700, 500 ... as
        // before, so a default 700 spec walks exactly the list it always did.
        bool ClearSpot(RE::Actor* a_follower, RE::NiPoint3& a_out, float a_distance) {
            const float ang = a_follower->GetAngleZ();
            for (const float d : { a_distance, a_distance > 900.0f ? 900.0f : 0.0f, 700.0f, 500.0f, 350.0f, 250.0f })
                for (const float off : { 0.0f, 0.5f, -0.5f, 1.0f, -1.0f, 1.6f, -1.6f, 2.3f, -2.3f, 3.1f }) {
                    if (d < 180.0f) continue;   // the 0 placeholder, or a distance under the wall clamp below
                    std::uint32_t st = 0;
                    if (!APMFBridge::FindStandPoint(a_follower->GetFormID(), ang + off, d, 40.0f, a_out, st)) continue;
                    if (a_follower->GetPosition().GetDistance(a_out) < 180.0f) continue;   // clamped to a wall
                    if (Sightline::PointSeenNow(a_follower, a_out, 128.0f) == Sightline::PointSight::Seen) return true;
                }
            // no point in his view (a tight room): any standable one
            for (const float d : { 350.0f, 250.0f, 180.0f })
                for (int i = 0; i < 8; ++i) {
                    std::uint32_t st = 0;
                    if (APMFBridge::FindStandPoint(a_follower->GetFormID(), ang + 0.7854f * static_cast<float>(i), d, 40.0f, a_out, st) &&
                        a_follower->GetPosition().GetDistance(a_out) >= 120.0f) return true;
                }
            return false;
        }

        // MAIN THREAD. Places one hostile in front of the follower at ~700 units, records it in the ledger (same closure) and sets it on
        // him. Returns false + a_note on failure; whatever landed is in the ledger.
        bool SpawnHostile(RE::Actor* a_follower, const SpawnSpec& a_spec, std::uint32_t a_token, const std::string& a_testId,
                          std::string& a_note) {
            const RE::FormID baseId = VanillaForm(a_spec.baseLocal);
            auto*            base   = baseId ? RE::TESForm::LookupByID<RE::TESBoundObject>(baseId) : nullptr;
            if (!base) { a_note = std::format("Skyrim.esm base {:06X} does not resolve", a_spec.baseLocal); return false; }
            auto        pos = a_follower->GetPosition();
            const float ang = a_follower->GetAngleZ();
            pos.x += std::sin(ang) * a_spec.distance;
            pos.y += std::cos(ang) * a_spec.distance;
            if (a_spec.clearSpot && !ClearSpot(a_follower, pos, a_spec.distance)) { a_note = "no standable ground around the follower"; return false; }
            auto ref = a_follower->PlaceObjectAtMe(base, false);
            auto* foe = ref ? ref->As<RE::Actor>() : nullptr;
            if (!foe) { a_note = "PlaceObjectAtMe returned no actor"; return false; }
            {
                std::lock_guard lk(g_mx);   // ledger first: a failure below still gets the actor deleted
                g_ledger.push_back({ a_token, a_testId, a_follower->GetFormID(), FixtureKind::Spawn, foe->GetFormID(), 1,
                                     static_cast<std::int32_t>(baseId) });   // `before` = the BASE form id: cleanup only deletes an actor that still has it
                g_spawnRef[a_token] = foe->GetFormID();
            }
            if (a_spec.health > 0.0f)
                if (auto* avo = foe->AsActorValueOwner()) avo->SetBaseActorValue(RE::ActorValue::kHealth, a_spec.health);
            foe->SetPosition(pos, true);
            RE::Actor*  on = a_spec.onPlayer ? static_cast<RE::Actor*>(RE::PlayerCharacter::GetSingleton()) : a_follower;
            const bool engaged = on && StartCombatOn(foe, on);
            a_note = std::format("spawned {:08X} '{}' (Skyrim.esm base {:06X}) {:.0f} units from the follower; StartCombat on {} {}",
                                 foe->GetFormID(), foe->GetName() ? foe->GetName() : "?", a_spec.baseLocal, pos.GetDistance(a_follower->GetPosition()),
                                 a_spec.onPlayer ? "the player" : "him",
                                 engaged ? "issued" : "NOT issued (runtime/seat refused: it fights only if it aggroes on its own)");
            return true;
        }

        std::string Join(const std::vector<std::string>& a_parts) {
            std::string out;
            for (const auto& p : a_parts) out += (out.empty() ? "" : ", ") + p;
            return out.empty() ? std::string("nothing (the follower had everything)") : out;
        }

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
            if (req.spawn.on) {   // SAFETY FIRST: nothing is added when a hostile may not be spawned here (RETRY, not an error)
                if (const char* why = SpawnUnsafeReason(actor)) {
                    std::lock_guard lk(g_mx);
                    g_acks[a_token] = { false, std::string("refused, ") + why, true };
                    return;
                }
                RE::NiPoint3 spot{};
                if (req.spawn.clearSpot && !ClearSpot(actor, spot, req.spawn.distance)) {
                    std::lock_guard lk(g_mx);
                    g_acks[a_token] = { false, "no standable ground for the foe around the follower", true, true };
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
            if (failed.empty() && req.magickaLend > 0.0f) {   // the sized magicka lend: a PERMANENT modifier (the engine's combat-item admission reads GetPermanentActorValue: base + permanent, never the temporary one; 12-01 disasm), read back, recorded with what landed
                const float permBefore = actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kPermanent, RE::ActorValue::kMagicka);
                const bool  ran       = EngineOps::ModActorValueModifier(actor, RE::ACTOR_VALUE_MODIFIER::kPermanent, RE::ActorValue::kMagicka,
                                                                         req.magickaLend, "selftest magicka lend");
                const float permAfter  = actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kPermanent, RE::ActorValue::kMagicka);
                const float landed    = permAfter - permBefore;
                if (landed > 0.05f)
                    rec.push_back({ a_token, testId, a_follower, FixtureKind::LendP, 0, static_cast<std::int32_t>(landed * 10.0f + 0.5f),
                                    static_cast<std::int32_t>(std::lround(permBefore * 10.0f)) + kLendBeforeBias });
                if (!ran || std::abs(landed - req.magickaLend) > 0.5f)   // never mask: the lend did not land as asked
                    failed = std::format("magicka lend of {:.0f} did not land (ran in place {}, permanent modifier {:.1f} -> {:.1f})", req.magickaLend,
                                         ran ? "yes" : "no", permBefore, permAfter);
                else
                    did.push_back(std::format("magicka lent +{:.0f} (permanent modifier {:.1f} -> {:.1f})", landed, permBefore, permAfter));
            }
            if (failed.empty() && req.fillMagicka) {
                if (auto* avo = actor->AsActorValueOwner()) {
                    const float lost = std::max(0.0f, -actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kMagicka));
                    if (lost > 0.0f) {
                        avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kMagicka, lost);
                        did.push_back(std::format("magicka refilled by {:.0f}", lost));
                    }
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
            std::vector<Fixture> mine;
            {
                std::lock_guard lk(g_mx);
                for (const auto& f : g_ledger)
                    if (f.token == a_token) mine.push_back(f);
                if (a_token == 0) g_orphanCleanupInFlight = false;
            }
            if (mine.empty()) return;

            std::vector<std::size_t> doneIdx;   // indices into `mine` that are settled (removed or moot)
            for (std::size_t i = 0; i < mine.size(); ++i) {
                const auto& f     = mine[i];
                if (f.kind == FixtureKind::Spawn) {   // needs no follower; handled FIRST. A raw runtime id can be reused after a load: check the base.
                    auto* foe = RE::TESForm::LookupByID<RE::Actor>(f.form);
                    auto* bo  = foe ? foe->GetBaseObject() : nullptr;
                    if (!foe || !bo || bo->GetFormID() != static_cast<RE::FormID>(f.before)) {
                        spdlog::info("[selftest] fixture removed ({}): spawned hostile {:08X} is gone (or that id now holds something else: base {:08X}, "
                                     "expected {:08X}) -- nothing deleted", why, f.form, bo ? bo->GetFormID() : 0u, static_cast<RE::FormID>(f.before));
                    } else {
                        const std::string nm = foe->GetName() ? foe->GetName() : "?";
                        // STAGED: stop + disable now, delete on a LATER pass (Runner Tick, 1.5 s), and only once no actor's fight still points at
                        // it, so nothing is deleted under a live combat target. The ledger keeps the entry until then (a save carries it).
                        if (!foe->IsDisabled()) {
                            foe->StopCombat();
                            foe->Disable();
                            spdlog::info("[selftest] fixture removed ({}): spawned hostile {:08X} '{}' stopped and disabled (it was {}); deleted once no "
                                         "fight points at it", why, f.form, nm, foe->IsDead() ? "dead" : "alive");
                            continue;
                        }
                        RE::FormID held = 0;
                        if (auto* pl = RE::ProcessLists::GetSingleton())
                            pl->ForEachHighActor([&](RE::Actor* x) {
                                if (x && x != foe && x->GetActorRuntimeData().currentCombatTarget.get().get() == foe) {
                                    held = x->GetFormID();
                                    return RE::BSContainer::ForEachResult::kStop;
                                }
                                return RE::BSContainer::ForEachResult::kContinue;
                            });
                        if (held) {
                            spdlog::info("[selftest] spawned hostile {:08X} '{}' not deleted yet: {:08X} still has it as combat target", f.form, nm, held);
                            continue;
                        }
                        foe->SetDelete(true);
                        spdlog::info("[selftest] fixture removed ({}): spawned hostile {:08X} '{}' marked for deletion", why, f.form, nm);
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
                    // "lendp" was lent as a permanent modifier; an old "lend" orphan was lent as a temporary one and is given back from there
                    const auto mod = f.kind == FixtureKind::LendP ? RE::ACTOR_VALUE_MODIFIER::kPermanent : RE::ACTOR_VALUE_MODIFIER::kTemporary;
                    // Take back what was lent, never below his own permanent modifier from before the lend (a fortify that came or went
                    // during the run, or a save that did not keep the lend, is SAID, never covered by taking his own value).
                    const float lent  = f.added / 10.0f;
                    const float floor = static_cast<float>(f.before - kLendBeforeBias) / 10.0f;
                    const float tmp   = actor->GetActorValueModifier(mod, RE::ActorValue::kMagicka);
                    // Live run (token set): take back EXACTLY what was lent, so a boost of his own that ended mid-test cannot leave part
                    // of the lend with him for good (review M1). The floor is kept only for an orphan loaded from a save.
                    const float take  = f.token != 0 ? lent : std::clamp(tmp - floor, 0.0f, lent);
                    if (take > 0.0f)
                        EngineOps::ModActorValueModifier(actor, mod, RE::ActorValue::kMagicka, -take,
                                                         "selftest magicka lend back");
                    const float after = actor->GetActorValueModifier(mod, RE::ActorValue::kMagicka);
                    if (take + 0.5f < lent)
                        spdlog::error("[selftest] fixture cleanup ({}): {:08X} magicka lend: took back only {:.1f} of {:.1f} (permanent modifier {:.1f} -> {:.1f}, "
                                      "{:.1f} before the lend): something else changed it, or the save did not keep the lend; never taken below his own value",
                                      why, f.follower, take, lent, tmp, after, floor);
                    else
                        spdlog::info("[selftest] fixture removed ({}): {:08X} magicka lend of {:.1f} taken back (permanent modifier {:.1f} -> {:.1f}, his own {:.1f})",
                                     why, f.follower, take, tmp, after, floor);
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
        });
    }

    void PostEngage(RE::FormID a_foe, RE::FormID a_follower) {
        MainThread::Post([a_foe, a_follower]() {
            auto* foe = RE::TESForm::LookupByID<RE::Actor>(a_foe);
            auto* f   = RE::TESForm::LookupByID<RE::Actor>(a_follower);
            if (!foe || !f || foe->IsDead() || foe->IsDisabled() || f->IsDead()) return;
            spdlog::info("[selftest] hostile {:08X} set on {:08X}: {}", a_foe, a_follower, StartCombatOn(foe, f) ? "issued" : "NOT issued");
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

}
