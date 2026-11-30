// progression/SkillScale.cpp -- SKILL POINTS: the §4.2 skill reconcile, the §6
// class weights (WeightsFor + the dominant-sibling picks) and the §15 auto-scale
// (RecomputeSkills).
// Split out of the old native/ProgAllocator.cpp by the wave-1 subsystem-folder
// split (2026-09-24): a pure move, proven function by function with tools/splitcheck.
// The allocator's contract and design references are at the top of
// progression/Allocator.cpp.
#include "PCH.h"
#include <cmath>     // std::floor / std::isfinite — not guaranteed via the PCH
#include "ProgAllocator.h"
#include "ProgAllocator_internal.h"   // the split family's shared substrate
#include "Progression.h"
#include "Forms.h"   // §18.6: the addon-manifest sentinel keyword
#include "Board.h"
#include "Config.h"
#include "Followers.h"
#include "Rapport.h"
#include "MainThread.h"
#include "Serialization.h"
#include "State.h"
#include "Vocabulary.h"        // GrantClassRow: act.steal / act.pick_locks rows
#include "iaus/SkillGrant.h"   // the pure grant scorer (fix/progression-auto-skill)

namespace MFO::ProgAllocator {

    namespace {

        // The follower's TRUE natural for this skill, captured at enrollment
        // (§8 enrollBaseline). <0 = not captured (no floor available).
        float BaselineFloor(const ProgState& a_st, RE::ActorValue a_av) {
            for (const auto& b : a_st.baseline)
                if (b.av == a_av) return b.value;
            return -1.0f;
        }

        // ── the §4.2 skill reconcile (P2-proven) ────────────────────────────
        //
        //   cur     = GetBaseActorValue(av)
        //   natural = cancelEngineAwards ? enrollmentBaseline(a_floor)   // REVERT
        //                                : (cur==lastWrittenBase ? lastWrittenBase-points  // ADOPT
        //                                                        : cur)
        //   natural = max(natural, baselineFloor)            // hard floor
        //   desired = clamp(natural + newPoints, natural, cap)
        //   desired = max(desired, baselineFloor)            // belt-and-braces
        //   points  = desired - natural                      // APPLIED delta
        //
        // TWO SKILL MODELS, one call site (marth #74 revert-engine-awards):
        //  • cancelEngineAwards ON (DEFAULT): natural is FROZEN at the enrollment
        //    baseline (a_floor IS the serialized enrollBaseline, §8) — engine
        //    autocalc/level-up drift in `cur` is IGNORED and CLOBBERED by the
        //    single SetBaseActorValue below, so the base skill is pure MFO
        //    (enrollBaseline + MFOaward). Because MFO writes the BASE AV the value
        //    is PERMANENT if MFO is removed; the ~2s drift-watch re-applies each
        //    cycle so per-level engine gains are cancelled continuously — no new
        //    event hook. If a_floor<0 (baseline uncaptured, old save) it falls
        //    back to the ADOPT path so nothing regresses.
        //  • cancelEngineAwards OFF (compat, byte-identical to the shipped path):
        //    an engine recompute (autocalc, Requiem, level-up) is ADOPTED as the
        //    new natural rather than fought — engine leveling + MFO stack.
        //
        // TWO GUARANTEES (adversarial review of 9f45f3b, SEV-1):
        //  1. `points` records the delta actually WRITTEN (desired − natural),
        //     never the requested amount. Under cap saturation the requested
        //     and applied deltas differ; storing the request made the next
        //     recovery (`lastWrittenBase − points`) under-shoot natural, and a
        //     later SHRINK (class change, drift-watch dominance re-pick) then
        //     wrote the base BELOW the follower's true natural — permanently,
        //     into the save. Applied-delta storage makes recovery exact.
        //  2. The enrollment BASELINE is a hard floor on both the natural
        //     estimate and the written value: this is the ONLY call site of
        //     SetBaseActorValue in the module, so no path can ever leave a
        //     base skill below the captured natural — and a save corrupted by
        //     the pre-fix build self-heals here on its first post-load
        //     reconcile (fix-forward: stop writing it AND sweep it).
        void ReconcileSkill(RE::ActorValueOwner* a_avo, SkillAlloc& a_e,
                            float a_newPoints, float a_floor,
                            RE::FormID a_who, bool a_log) {
            const float cur = a_avo->GetBaseActorValue(a_e.av);
            float natural;
            if (g_econ.cancelEngineAwards && a_floor >= 0.0f) {
                // REVERT mode: freeze natural at the enrollment baseline and
                // discard engine drift in `cur`. The write below clobbers the
                // drift; the drift-watch re-runs this each cycle to cancel it.
                natural = a_floor;
            } else {
                // ADOPT mode (compat, or baseline uncaptured): the shipped path.
                natural = (a_e.lastWrittenBase < 0.0f)
                              ? cur
                              : (cur == a_e.lastWrittenBase ? a_e.lastWrittenBase - a_e.points
                                                            : cur);
            }
            if (a_floor >= 0.0f && natural < a_floor) natural = a_floor;
            float desired = std::max(natural,
                                     std::min(natural + a_newPoints, g_econ.skillCap));
            if (a_floor >= 0.0f && desired < a_floor) desired = a_floor;   // provably redundant
                                                                           // after the natural
                                                                           // clamp; kept as the
                                                                           // stated invariant
            if (desired != cur) {
                a_avo->SetBaseActorValue(a_e.av, desired);
                if (a_log)
                    spdlog::info("[prog] {:08X} skill {}: base {:.1f} -> {:.1f} "
                                 "(natural {:.1f} + alloc {:.0f}, floor {:.1f}, cap {:.0f})",
                                 a_who, AvName(a_e.av), cur, desired, natural,
                                 desired - natural, a_floor, g_econ.skillCap);
            }
            a_e.points = desired - natural;   // APPLIED delta — exact recovery
            a_e.lastWrittenBase = desired;
        }

        // ── class weights (§6, ESL-authored order) ──────────────────────────
        //
        // The ESL FormList gives the ORDER; the weight is triangular over the
        // post-prune list (N entries: first = N/T, last = 1/T, T = N(N+1)/2).
        // With the shipped 6-entry Melee list pruned to 4 that lands on the
        // design's exact 40/30/20/10.
        //
        // SIBLING PRUNING (the documented convention): when a class list
        // carries BOTH weapon skills (OneHanded/TwoHanded) or BOTH armor
        // skills (Heavy/Light), the DLL keeps only the DOMINANT one for this
        // follower — the HIGHER BASE SKILL, ties to OneHanded / Light (the
        // Logistics ComputeWeaponRoles rule; for armor the wardrobe, ArmorPrefFor,
        // breaks an exact tie by perk votes first). That is how
        // "dominant weapon 40%" stays name-agnostic and author-tunable at
        // once: the author lists both siblings, the follower picks theirs.
        //
        // STRICT POINTS (marth 2026-09-13): dominance is read from the SKILLS
        // ONLY — never from the equipped weapon or the worn body armor. The
        // old loadout read re-homed the whole sibling share every ~2 s drift-
        // watch cycle on every equip/loot change (a looted light cuirass
        // moved the armor share from Heavy to Light and back), which is the
        // "fluidly managed" skill drift the player saw under points he had
        // placed himself. A base-skill compare is a fixed point: the sibling
        // holding the share grows further ahead, so the pick is stable until
        // the OTHER sibling genuinely overtakes it — which only the player's
        // own §16 manual points (or a class change / respec) can cause.
        // "Highest skill wins" — the same rule Part B uses for equipment.
        RE::ActorValue DominantWeaponSkill(RE::Actor* a_actor) {
            auto* avo = a_actor->AsActorValueOwner();
            if (avo && avo->GetBaseActorValue(RE::ActorValue::kTwoHanded) >
                           avo->GetBaseActorValue(RE::ActorValue::kOneHanded))
                return RE::ActorValue::kTwoHanded;
            return RE::ActorValue::kOneHanded;
        }

        RE::ActorValue DominantArmorSkill(RE::Actor* a_actor) {
            auto* avo = a_actor->AsActorValueOwner();
            // Ties fall to LIGHT here; the wardrobe (Logistics::ArmorPrefFor) breaks an exact
            // tie by perk votes first, then light (MFO-B17 b).
            if (avo && avo->GetBaseActorValue(RE::ActorValue::kHeavyArmor) >
                           avo->GetBaseActorValue(RE::ActorValue::kLightArmor))
                return RE::ActorValue::kHeavyArmor;
            return RE::ActorValue::kLightArmor;
        }

    }

        std::vector<std::pair<RE::ActorValue, float>> WeightsFor(RE::Actor* a_actor,
                                                                 const ClassDef& a_def) {
            std::vector<std::pair<RE::ActorValue, float>> out;
            const auto& spec = a_def;
            if (spec.skills.empty()) return out;

            const bool bothWeapon =
                std::find(spec.skills.begin(), spec.skills.end(), RE::ActorValue::kOneHanded) != spec.skills.end() &&
                std::find(spec.skills.begin(), spec.skills.end(), RE::ActorValue::kTwoHanded) != spec.skills.end();
            const bool bothArmor =
                std::find(spec.skills.begin(), spec.skills.end(), RE::ActorValue::kHeavyArmor) != spec.skills.end() &&
                std::find(spec.skills.begin(), spec.skills.end(), RE::ActorValue::kLightArmor) != spec.skills.end();
            const auto weapon = bothWeapon ? DominantWeaponSkill(a_actor) : RE::ActorValue::kNone;
            const auto armor  = bothArmor  ? DominantArmorSkill(a_actor)  : RE::ActorValue::kNone;

            std::vector<RE::ActorValue> kept;
            for (const auto av : spec.skills) {
                if (bothWeapon && (av == RE::ActorValue::kOneHanded || av == RE::ActorValue::kTwoHanded)
                    && av != weapon) continue;
                if (bothArmor && (av == RE::ActorValue::kHeavyArmor || av == RE::ActorValue::kLightArmor)
                    && av != armor) continue;
                if (std::find_if(kept.begin(), kept.end(),
                                 [av](RE::ActorValue k) { return k == av; }) == kept.end())
                    kept.push_back(av);
            }

            const std::size_t n = kept.size();
            const float total = static_cast<float>(n * (n + 1)) / 2.0f;
            for (std::size_t i = 0; i < n; ++i)
                out.emplace_back(kept[i], static_cast<float>(n - i) / total);
            return out;
        }

        // ── THE AUTO GRANT FILLER (fix/progression-auto-skill, marth 2026-11-30) ─────────────────────────────────────────────────────
        // iaus/SkillGrant.h scores; this fills its inputs from the class table and the live actor. MAIN thread (RecomputeSkills' callers,
        // AllocateNextEligible): the actor reads below are main-thread reads; Classes::GetEquipped / GetMastered lock their own leaf.
        // NOT SpellBook::Read (worker only): the spells are read off the actor here. NOTE (marth 11-19 "add-ons own their code"): the
        // class-row read (GrantClassRow) is class add-on logic living in MFO.dll, like the rest of classes/; it moves with it.
        namespace {
            namespace SG = Iaus::SkillGrant;
            static_assert(SG::Wpn::kDagger == Classes::Weapon::kDagger && SG::Wpn::kOneHand == Classes::Weapon::kOneHand &&
                          SG::Wpn::kTwoHand == Classes::Weapon::kTwoHand && SG::Wpn::kBow == Classes::Weapon::kBow &&
                          SG::Wpn::kCrossbow == Classes::Weapon::kCrossbow && SG::Wpn::kStaff == Classes::Weapon::kStaff &&
                          SG::Wpn::kShield == Classes::Weapon::kShield && SG::Wpn::kUnrestricted == Classes::Weapon::kUnrestricted,
                          "SkillGrant::Wpn mirrors Classes::Weapon");
            static_assert(static_cast<int>(SG::Line::Melee) == static_cast<int>(Classes::Line::Melee) &&
                          static_cast<int>(SG::Line::Ranged) == static_cast<int>(Classes::Line::Ranged) &&
                          static_cast<int>(SG::Line::Mage) == static_cast<int>(Classes::Line::Mage) &&
                          static_cast<int>(SG::Line::Hybrid) == static_cast<int>(Classes::Line::Hybrid), "SkillGrant::Line mirrors Classes::Line");
            static_assert(static_cast<int>(RE::ActorValue::kOneHanded) == SG::kFirstSkillAv &&
                          static_cast<int>(RE::ActorValue::kEnchanting) == SG::kFirstSkillAv + 17 &&
                          static_cast<int>(RE::ActorValue::kAlteration) == SG::kFirstSkillAv + static_cast<int>(SG::Skill::Alteration) &&
                          static_cast<int>(RE::ActorValue::kRestoration) == SG::kFirstSkillAv + static_cast<int>(SG::Skill::Restoration),
                          "SkillGrant::Skill is the ActorValue skill order");

            // A declared cast row's school (the old ClassWeights SchoolOf, same mapping): -1 = none (None / Attack).
            int SchoolOfRole(Classes::SpellRole a_role) {
                using R = Classes::SpellRole;
                switch (a_role) {
                case R::Armor: case R::Paralyze:                                               return 0;   // Alteration
                case R::Summon: case R::BoundWeapon: case R::Reanimate:                        return 1;   // Conjuration
                case R::Destruction: case R::Fire: case R::Frost: case R::Shock: case R::Area: return 2;   // Destruction
                case R::Fear: case R::Calm:                                                    return 3;   // Illusion
                case R::Heal: case R::TurnUndead: case R::Ward:                                return 4;   // Restoration
                default:                                                                       return -1;
                }
            }
            void CountSchools(const Classes::ClassDef& a_def, std::array<std::uint8_t, SG::kGrantSchools>& a_out) {
                for (std::uint8_t i = 0; a_def.gambits && i < a_def.gambitCount; ++i) {
                    const auto& g = a_def.gambits[i];
                    if (g.pendingRuling) continue;   // a T1 row (kept as data only); a todo row still declares its role
                    const int s = SchoolOfRole(g.role);
                    if (s >= 0 && a_out[static_cast<std::size_t>(s)] < 0xFF) ++a_out[static_cast<std::size_t>(s)];
                }
            }
            bool CastingLine(const Classes::ClassDef& a_d) { return a_d.line == Classes::Line::Mage || a_d.line == Classes::Line::Hybrid; }
            // Every CASTING class this one is built from, recursively (a hybrid's school parent; Grand Battlemage -> Spellsword -> Evoker).
            void CollectCastingParents(const Classes::ClassDef& a_def, Classes::Mask& a_seen, std::array<std::uint8_t, SG::kGrantSchools>& a_out) {
                for (std::size_t i = 0; i < Classes::kClassCount; ++i) {
                    const auto id = static_cast<Classes::Id>(i);
                    if ((a_def.parentMask & Classes::Bit(id)) == 0 || (a_seen & Classes::Bit(id)) != 0) continue;
                    a_seen |= Classes::Bit(id);
                    const auto& p = Classes::Get(id);
                    if (!CastingLine(p)) continue;
                    CountSchools(p, a_out);
                    CollectCastingParents(p, a_seen, a_out);
                }
            }
            SG::ClassRow GrantClassRow(Classes::Id a_id) {
                const auto& d = Classes::Get(a_id);
                SG::ClassRow r;
                r.valid = true;
                r.line = static_cast<SG::Line>(d.line);
                r.root = static_cast<SG::Root>(d.rootT1 <= 3 ? d.rootT1 : 0);
                r.weapons = d.weapons;
                r.sneaks = (d.flags & Classes::Flag::kSneakAlways) != 0;
                r.dark = Classes::WantsDark(d.flags);
                for (std::uint8_t i = 0; d.gambits && i < d.gambitCount; ++i) {
                    const auto& g = d.gambits[i];
                    if (g.pendingRuling || !g.act) continue;
                    const std::string_view act(g.act);
                    if (act == Vocab::kActSteal) r.steals = true;
                    else if (act == Vocab::kActPickLocks) r.picksLocks = true;
                }
                CountSchools(d, r.ownSchoolRows);
                for (std::size_t i = 0; i < Classes::kClassCount; ++i)   // review F2: built from a hybrid = inherits casting (FitOf)
                    if ((d.parentMask & Classes::Bit(static_cast<Classes::Id>(i))) != 0 &&
                        Classes::Get(static_cast<Classes::Id>(i)).line == Classes::Line::Hybrid)
                        r.hybridParent = true;
                if (CastingLine(d) || r.hybridParent) {
                    Classes::Mask seen = Classes::Bit(a_id);
                    CollectCastingParents(d, seen, r.parentSchoolRows);
                }
                return r;
            }

            // "what he uses": hands, carried weapons, worn armor, known spells per school.
            SG::UseFacts ReadUse(RE::Actor* a_actor) {
                SG::UseFacts u;
                auto kindOf = [](const RE::TESObjectWEAP* w) -> int {
                    if (!w) return -1;
                    if (w->IsBow() || w->IsCrossbow()) return 2;
                    if (w->IsOneHandedSword() || w->IsOneHandedDagger() || w->IsOneHandedAxe() || w->IsOneHandedMace()) return 0;
                    if (w->IsTwoHandedSword() || w->IsTwoHandedAxe()) return 1;
                    return -1;   // staff, hand-to-hand: no weapon skill
                };
                for (const bool left : { false, true }) {
                    auto* obj = a_actor->GetEquippedObject(left);
                    if (!obj) continue;
                    if (auto* sh = obj->As<RE::TESObjectARMO>(); sh && sh->IsShield()) { u.equipped[3] = true; continue; }
                    if (const int k = kindOf(obj->As<RE::TESObjectWEAP>()); k >= 0) u.equipped[static_cast<std::size_t>(k)] = true;
                }
                const auto inv = a_actor->GetInventory([](RE::TESBoundObject& a_x) { return a_x.IsWeapon() || a_x.IsArmor(); });
                for (const auto& [obj, data] : inv) {
                    if (!obj || data.first <= 0) continue;
                    if (auto* w = obj->As<RE::TESObjectWEAP>()) {
                        if (const int k = kindOf(w); k >= 0) u.carried[static_cast<std::size_t>(k)] = true;
                    } else if (auto* a = obj->As<RE::TESObjectARMO>(); a && a->IsShield()) {
                        u.carried[3] = true;
                    }
                }
                std::array<const RE::TESObjectARMO*, 4> seen{};
                std::size_t n = 0;
                using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
                for (const auto slot : { Slot::kBody, Slot::kHands, Slot::kFeet, Slot::kHead }) {
                    const auto* a = a_actor->GetWornArmor(slot);
                    if (!a || std::find(seen.begin(), seen.begin() + n, a) != seen.begin() + n) continue;
                    seen[n++] = a;
                    if (a->IsHeavyArmor()) ++u.heavyWorn;
                    else if (a->IsLightArmor()) ++u.lightWorn;
                }
                auto addSpell = [&](const RE::SpellItem* a_s) {
                    if (!a_s || a_s->GetSpellType() != RE::MagicSystem::SpellType::kSpell) return;
                    const int av = static_cast<int>(a_s->GetAssociatedSkill());   // vfunc 0x66, the engine's own school getter (CostParity.cpp)
                    const int s = av - static_cast<int>(RE::ActorValue::kAlteration);
                    if (s >= 0 && s < static_cast<int>(SG::kGrantSchools) && u.spellsKnown[static_cast<std::size_t>(s)] < 0xFF)
                        ++u.spellsKnown[static_cast<std::size_t>(s)];
                };
                if (auto* npc = a_actor->GetActorBase())
                    if (auto* sl = npc->GetSpellList())
                        for (std::uint32_t i = 0; sl->spells && i < sl->numSpells; ++i) addSpell(sl->spells[i]);
                for (auto* sp : a_actor->GetActorRuntimeData().addedSpells) addSpell(sp);
                return u;
            }
        }

        bool HasGrantClass(RE::FormID a_id, const ProgState& a_st) {
            if (a_st.clsId != 0 && FindClassDef(a_st.clsId) != nullptr) return true;
            return Classes::Active() && Classes::GetEquipped(a_id) < Classes::kClassCount;
        }

        std::vector<std::pair<RE::ActorValue, float>> GrantWeightsFor(RE::Actor* a_actor, const ClassDef* a_def, std::string* a_note,
                                                                      bool* a_fromClass) {
            std::vector<std::pair<RE::ActorValue, float>> out;
            auto* avo = a_actor ? a_actor->AsActorValueOwner() : nullptr;
            if (!avo) return out;
            const auto id = a_actor->GetFormID();
            SG::GrantIn in;
            const std::uint8_t eq = Classes::Active() ? Classes::GetEquipped(id) : Classes::kNoClass;
            std::string clsName;
            if (eq < Classes::kClassCount) {   // classes ON for him: the equipped class is the base (the Progression list is not read)
                in.classesOn = true;
                in.equipped = GrantClassRow(static_cast<Classes::Id>(eq));
                clsName = std::string(Classes::Get(static_cast<Classes::Id>(eq)).name);
                const Classes::Mask mastered = Classes::GetMastered(id);
                for (std::size_t i = 0; i < Classes::kClassCount; ++i)
                    if (i != eq && (mastered & Classes::Bit(static_cast<Classes::Id>(i))) != 0)
                        in.mastered.push_back(GrantClassRow(static_cast<Classes::Id>(i)));
            } else if (a_def) {                // classes OFF for him: the Progression tab class's list
                for (const auto& [av, w] : WeightsFor(a_actor, *a_def)) {
                    const int i = static_cast<int>(av) - SG::kFirstSkillAv;
                    if (i >= 0 && i < static_cast<int>(SG::kSkills)) in.list[static_cast<std::size_t>(i)] += w;
                }
                clsName = a_def->name;
            }
            for (std::size_t i = 0; i < SG::kSkills; ++i)
                in.skill[i] = avo->GetBaseActorValue(static_cast<RE::ActorValue>(SG::kFirstSkillAv + static_cast<int>(i)));
            in.use = ReadUse(a_actor);
            const auto g = SG::Grant(in);
            if (a_fromClass) *a_fromClass = g.fromClass;
            if (a_note)
                *a_note = std::format("{} \"{}\", {} mastered: {}", g.fromClass ? "class" : "progression list", clsName.empty() ? "none" : clsName,
                                      in.mastered.size(), SG::Explain(g, 18));
            if (!g.any) return out;
            for (const auto s : SG::PerkTreeOrder(g.w))   // highest first: the perk pick walks this order
                out.emplace_back(static_cast<RE::ActorValue>(SG::kFirstSkillAv + static_cast<int>(s)), g.w[s]);
            return out;
        }

        // ── the auto-scale (§15) — PRGN v7 ACCUMULATOR (marth: "auto placed
        // skill points are equally as permanent, there is no shift"). 1) GRANT
        // the not-yet-granted auto levels × skillPointsPerLevel by the weights
        // AT THIS MOMENT (largest remainder) into autoPoints — a placed point is
        // never read or moved. 2) HOLD natural + auto + manual through the single
        // ReconcileSkill. Respec zeroes both ledgers; this step re-grants (A″).
        void RecomputeSkills(RE::Actor* a_actor, ProgState& a_st, bool a_log) {
            const ClassDef* def = FindClassDef(a_st.clsId);   // the Progression tab class; null = none (an add-on class may still grant)
            if (!HasGrantClass(a_actor->GetFormID(), a_st)) return;   // no class of either kind (marth 11-30: "anyone with a class gets points")
            auto* avo = a_actor->AsActorValueOwner();
            if (!avo) {
                spdlog::warn("[prog] {:08X}: no ActorValueOwner — skill auto-scale skipped",
                             a_actor->GetFormID());
                return;
            }
            const auto id = a_actor->GetFormID();

            const int effAutoLvl = std::max(0,
                (a_st.manualSkills ? static_cast<int>(a_st.manualBaselineLevel)
                                   : static_cast<int>(a_st.progressionLevel)) -
                static_cast<int>(a_st.manualExcludedLevels));
            const int targetGranted = std::max(0, effAutoLvl - 1);
            const int pending = targetGranted - static_cast<int>(a_st.autoLevelsGranted);

            // 1) GRANT the pending levels by the weights of this moment. The
            // EXACT float share goes into autoPoints (Fable F3 on 4a62688: a
            // per-level largest-remainder split starved the 10 % skill of a
            // 40/30/20/10 class FOREVER at the shipped 5 pts/level — 2/2/1/0 every
            // level); the whole-point floor is taken at HOLD time below, so the
            // fractions carry across levels and every skill converges on its
            // exact share (20 levels × 5 → 40/30/20/10, not 40/40/20/0).
            if (pending > 0) {
                const float pts = g_econ.skillPointsPerLevel * static_cast<float>(pending);
                std::string note;
                const auto weights = GrantWeightsFor(a_actor, def, &note);
                if (pts > 0.0f && !weights.empty()) {
                    std::string diag;
                    for (const auto& [av, w] : weights) {
                        const float share = pts * w;
                        if (share <= 0.0f) continue;
                        auto* e = [&]() -> SkillAlloc* {
                            for (auto& x : a_st.skills)
                                if (x.av == av) return &x;
                            a_st.skills.push_back({ av, 0.0f, -1.0f });
                            return &a_st.skills.back();
                        }();
                        e->autoPoints += share;
                        diag += std::format("{}{}+{:.2f}={:.2f}", diag.empty() ? "" : " ", AvName(av), share, e->autoPoints);
                    }
                    if (a_log)
                        spdlog::info("[prog] {:08X}: GRANT {} auto level(s) = {:g} point(s) by {}: {} "
                                     "(granted levels {} -> {}; placed points never move)",
                                     id, pending, pts, note, diag, a_st.autoLevelsGranted, targetGranted);
                } else if (a_log && pts > 0.0f) {
                    spdlog::warn("[prog] {:08X}: GRANT {} auto level(s) = {:g} point(s) NOT PLACED: the scorer gave no weights ({}); "
                                 "the levels count as granted", id, pending, pts, note);
                }
                a_st.autoLevelsGranted = static_cast<std::uint16_t>(std::min(targetGranted, 0xFFFF));
            }

            // 2) HOLD. Entries with nothing placed settle back to natural and
            // drop (the baseline floor rides: a shrink can never land below the
            // captured natural — SEV-1 guarantee, single choke point).
            for (auto it = a_st.skills.begin(); it != a_st.skills.end();) {
                if (it->autoPoints <= 0.0f && it->manualPoints <= 0.0f) {
                    ReconcileSkill(avo, *it, 0.0f, BaselineFloor(a_st, it->av), id, a_log);
                    it = a_st.skills.erase(it);
                } else {
                    ++it;
                }
            }
            // Whole points only reach the actor: floor the exact auto ledger
            // (+1e-3 so an accumulated 39.99999f reads as 40); the fraction
            // stays in autoPoints for the next grant to complete.
            for (auto& e : a_st.skills)
                ReconcileSkill(avo, e, std::floor(e.autoPoints + 1.0e-3f) + e.manualPoints,
                               BaselineFloor(a_st, e.av), id, a_log);
        }

        // ── engine auto-calc drift hold, UNLEDGERED skills (2026-10-04) ──────
        // The engine's auto-calc (ACBS 0x10, often with PC level mult) recomputes a
        // follower's skills from class weights x level on level-up and on load.
        // ReconcileSkill only cancels that for skills with a ledger entry, so every
        // other skill drifted freely (Jesper's Heavy/Light Armor 46 -> 100). MFO owns
        // a managed follower's skill growth, so the same cancel now covers ALL 18:
        // a skill with no ledger entry is held at its enrollment baseline. It routes
        // through ReconcileSkill with a throwaway zero-point entry, so the baseline
        // floor and the one SetBaseActorValue call site stay as they were. Same
        // switch as the ledger path (cancelEngineAwards), same cadence (the drift
        // watch). A baseline <= 0 (old save, never captured) is skipped, never
        // written. LIMITATION: a skill another mod trains on a managed follower is
        // held back too, exactly as a ledger skill's engine gains already are.
        void HoldUnledgeredSkills(RE::Actor* a_actor, const ProgState& a_st) {
            if (!g_econ.cancelEngineAwards || a_st.baseline.empty()) return;
            auto* avo = a_actor->AsActorValueOwner();
            if (!avo) return;
            const auto id = a_actor->GetFormID();
            static std::unordered_map<std::uint64_t, std::chrono::steady_clock::time_point> s_lastLog;
            const auto now = std::chrono::steady_clock::now();
            for (const auto& b : a_st.baseline) {
                if (!(b.value > 0.0f) || !std::isfinite(b.value)) continue;   // never write 0
                if (!IsKnownSkillAv(static_cast<std::uint32_t>(b.av))) continue;
                bool ledgered = false;
                // A settled entry (no points either way) owns nothing: hold it too.
                // RecomputeSkills erases those, but returns early for a class-less
                // follower, which would otherwise leave its drift uncancelled.
                for (const auto& e : a_st.skills)
                    if (e.av == b.av && (e.autoPoints > 0.0f || e.manualPoints > 0.0f)) { ledgered = true; break; }
                if (ledgered) continue;
                const float cur = avo->GetBaseActorValue(b.av);
                if (cur == b.value) continue;
                SkillAlloc tmp;
                tmp.av = b.av;
                ReconcileSkill(avo, tmp, 0.0f, b.value, id, /*log*/ false);
                const std::uint64_t key = (static_cast<std::uint64_t>(id) << 8) | static_cast<std::uint8_t>(b.av);
                auto& last = s_lastLog[key];
                if (last.time_since_epoch().count() == 0 || now - last >= std::chrono::seconds(30)) {
                    last = now;
                    spdlog::info("[prog] {:08X} {} engine auto-calc drift {:.1f} -> {:.1f} cancelled",
                                 id, AvName(b.av), cur, b.value);
                }
            }
        }

        // ROSTER REMOVAL (ClickUp 86e3eewaf). MFO's skill writes are BASE actor values,
        // which persist in the save (see ReconcileSkill's header), so they are taken
        // back here and not left to a reload. Each ledgered entry MFO ever wrote
        // (lastWrittenBase >= 0) goes through the SAME single write site with ZERO
        // points, so the base lands on the natural ReconcileSkill itself measures:
        // the enrollment baseline under cancelEngineAwards (the default), else the
        // ADOPT estimate (lastWrittenBase - points while the base still reads what MFO
        // wrote; an engine slam since then already replaced MFO's value, and the
        // reconcile leaves it). The baseline floor still applies, so this can never put
        // a base below the follower's captured natural. LIMITATION, logged per skill
        // below: under cancelEngineAwards MFO had also been cancelling the engine's own
        // per-level skill growth (here and in HoldUnledgeredSkills); that growth is not
        // recorded anywhere, so the follower returns to his ENROLLMENT skills and the
        // engine re-applies its own values at his next auto-calc level-up, not now.
        int UndoSkills(RE::Actor* a_actor, ProgState& a_st) {
            auto* avo = a_actor ? a_actor->AsActorValueOwner() : nullptr;
            if (!avo) return 0;
            const auto id = a_actor->GetFormID();
            int changed = 0;
            for (auto& e : a_st.skills) {
                if (e.lastWrittenBase < 0.0f) continue;   // MFO never wrote this skill
                const float before = avo->GetBaseActorValue(e.av);
                // Review F2 (mirrors UndoHms): only a base that still reads what MFO last
                // wrote is MFO's to take back. Anything else was written since (an engine
                // auto-calc slam, another mod, the player's console), most of all on a T#78
                // OFF follower MFO stopped reconciling. REVERT mode would otherwise write
                // the enrollment baseline over it regardless of the live value.
                if (before != e.lastWrittenBase) {
                    spdlog::warn("[roster] {:08X} skill {} NOT UNDONE: base {:.1f} is not what MFO last wrote "
                                 "({:.1f}); something else changed it since, MFO leaves it", id, AvName(e.av),
                                 before, e.lastWrittenBase);
                    continue;
                }
                ReconcileSkill(avo, e, 0.0f, BaselineFloor(a_st, e.av), id, /*log*/ false);
                const float after = avo->GetBaseActorValue(e.av);
                if (after != before) ++changed;
                spdlog::info("[roster] {:08X} skill {}: base {:.1f} -> {:.1f} (MFO's {:.0f} auto + {:.0f} manual "
                             "point(s) taken back{})", id, AvName(e.av), before, after, e.autoPoints,
                             e.manualPoints,
                             g_econ.cancelEngineAwards ? "; the engine's own level growth was held off by MFO "
                                                         "and returns at his next auto-calc level-up" : "");
            }
            return changed;
        }

}
