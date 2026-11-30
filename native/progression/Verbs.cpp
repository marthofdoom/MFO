// progression/Verbs.cpp -- THE VERBS the board calls: Enroll, SetClass,
// AllocatePerk / AllocateNextEligible, Respec, RestoreNativePerks, the roster
// removal undo (ForgetFollower), and the §16 manual skill points
// (SetManualSkills / ApplyManualSkillPoint).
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
#include "iaus/SkillGrant.h"   // CraftPerkTail: the craft-point perk tail (review F3)

namespace MFO::ProgAllocator {

    namespace {

        // Vanilla PotentialFollowerFaction (Skyrim.esm 0x0005C84D) — the §9.5
        // provenance signal, recorded at enroll for the roster component.
        constexpr RE::FormID kPotentialFollowerFaction = 0x0005C84D;

        const Progression::SkillTree* FindTree(RE::ActorValue a_av) {
            for (const auto& tree : Progression::Get().skills)
                if (tree.av == a_av) return &tree;
            return nullptr;
        }

    }

    // ── verbs ───────────────────────────────────────────────────────────────

    bool Enroll(RE::Actor* a_actor) {
        if (!g_ready) { spdlog::info("[prog] enroll refused: addon absent"); return false; }
        if (!a_actor) { spdlog::warn("[prog] enroll refused: null actor"); return false; }
        if (Unmanaged(a_actor, "enroll")) return false;
        const auto id = a_actor->GetFormID();
        auto* base = a_actor->GetActorBase();
        if (!base) { spdlog::warn("[prog] enroll refused {:08X}: no TESNPC base", id); return false; }
        if (!Followers::IsPersistableID(id)) {
            spdlog::info("[prog] enroll refused {}: runtime (0xFF) id — never persistable", NameOf(a_actor));
            return false;
        }
        if (!base->IsUnique()) {
            // v1 scope (§15): base-array perk edits hit every actor sharing
            // the TESNPC — shared templates are out until v2's guard.
            spdlog::info("[prog] enroll refused {}: shared (non-unique) base {:08X} — v1 is unique-base only",
                         NameOf(a_actor), base->GetFormID());
            return false;
        }
        if (!Followers::IsEligibleFollower(a_actor)) {
            spdlog::info("[prog] enroll refused {}: not an eligible follower", NameOf(a_actor));
            return false;
        }
        auto& st = g_prog[id];
        if (st.enrolled) {
            spdlog::info("[prog] {} already enrolled (class {})", NameOf(a_actor), ClsName(st.clsId));
            return false;
        }
        st.enrolled = true;

        // §9.5 provenance: is this follower in the vanilla recruitable
        // faction right now? Logged AND flagged — the roster component
        // distinguishes "away on their own business" from "managed by their
        // own mod" with this bit.
        auto* pff = RE::TESForm::LookupByID<RE::TESFaction>(kPotentialFollowerFaction);
        st.wasInPotentialFollowerFaction = pff && a_actor->IsInFaction(pff);

        // The respec/un-enroll floor: the natural base of every skill at the
        // moment MFO first touched this follower.
        st.baseline.clear();
        if (auto* avo = a_actor->AsActorValueOwner()) {
            for (const auto& s : kSkillNames)
                st.baseline.push_back({ s.av, avo->GetBaseActorValue(s.av) });
            // §HMS: capture the base H/M/S floor at enrollment alongside the
            // skill baseline, so the redistribution never drives a pool below
            // the follower's true natural. hmsCaptured=true suppresses the
            // pre-v5 ADOPT fallback for a freshly enrolled follower.
            // HMS IS CORE (2026-10-01): an HMS-only record that already CAPTURED
            // keeps its whole HMS block (baseline, cumulative, withheld, credit,
            // held, retro bit). Re-capturing would zero hmsWithheld while the
            // engine's next re-slam brings those points back, so they would be
            // measured again as a fresh award.
            if (st.hmsCaptured) {
                spdlog::info("[prog] {} enrolled with its core HMS record kept (baseline H {:.0f} / M {:.0f} / "
                             "S {:.0f}, withheld {:.1f})", NameOf(a_actor), st.hmsBaseline[0],
                             st.hmsBaseline[1], st.hmsBaseline[2], st.hmsWithheld);
            } else {
                for (int p = 0; p < 3; ++p) {
                    const float v = avo->GetBaseActorValue(kHmsAV[p]);
                    st.hmsBaseline[p]   = v;
                    st.hmsTarget[p]     = v;
                    st.hmsSkew[p]       = 0.0f;
                    st.hmsCumulative[p] = 0.0f;
                }
                st.hmsWithheld = 0.0f; st.hmsParityCredit = 0.0f;   // PRGN v8 parity starts clean
                st.hmsRetroPending = true;   // an engine level jump before the 1st player level-up
                for (int p = 0; p < 3; ++p) st.hmsHeld[p] = st.hmsBaseline[p];   // v8: what he holds now
                st.hmsCaptured = true;
            }
        }

        // B′: strip the list-given catalog perks NOW (engagement); recorded for
        // the uninstall restore, never refunded (not credited, not debited).
        const int strippedN = StripNativePerks(a_actor, base, st);

        // §17: the perk-budget debit — tree ranks the follower STILL holds after
        // the strip (an actor-held rank the strip could not remove). Captured
        // ONCE, before MFO ever grants anything, so the derived pool can never
        // double-pay a pre-trained follower.
        st.nativeTreePerksAtEnroll =
            static_cast<std::uint16_t>(std::min(CountNativeTreeRanks(a_actor, base, st), 0xFFFF));

        spdlog::info("[prog] ENROLLED {} ({:08X}) — unique base {:08X}, PotentialFollowerFaction={}, "
                     "baseline {} skill(s) captured, {} native tree rank(s) STRIPPED (recorded), {} "
                     "left counted against the perk budget (§17). Progression INACTIVE until a class "
                     "is set (§15).",
                     NameOf(a_actor), id, base->GetFormID(),
                     st.wasInPotentialFollowerFaction ? "yes" : "NO",
                     st.baseline.size(), strippedN, st.nativeTreePerksAtEnroll);
        return true;
    }

    bool EnrollOnClassPick(RE::Actor* a_actor, std::string_view a_className) {
        if (!a_actor) return false;
        if (!g_ready) {
            spdlog::info("[prog] class pick \"{}\" on {}: Progression add-on absent, no enroll (no auto skill points)",
                         a_className, NameOf(a_actor));
            return false;
        }
        if (auto it = g_prog.find(a_actor->GetFormID()); it != g_prog.end() && it->second.enrolled) return true;
        if (Enroll(a_actor)) {
            spdlog::info("[prog] {} ENROLLED by his class pick \"{}\" (marth 11-30): the level match and auto skill "
                         "points follow on the next Progression poll", NameOf(a_actor), a_className);
            return true;
        }
        spdlog::warn("[prog] class pick \"{}\" did NOT enroll {} ({:08X}): see the enroll refusal line above; he gets no "
                     "auto skill points until he can enroll", a_className, NameOf(a_actor), a_actor->GetFormID());
        return false;
    }

    bool SetClass(RE::Actor* a_actor, RE::FormID a_classId) {
        if (!g_ready) { spdlog::info("[prog] set-class refused: addon absent"); return false; }
        if (!a_actor || Unmanaged(a_actor, "set-class")) return false;
        const auto id = a_actor->GetFormID();
        auto it = g_prog.find(id);
        if (it == g_prog.end() || !it->second.enrolled) {
            spdlog::info("[prog] set-class refused {}: not enrolled", NameOf(a_actor));
            return false;
        }
        const ClassDef* def = FindClassDef(a_classId);
        if (!def) {
            // §15 + §18.6: a concrete DECLARED class is required.
            spdlog::info("[prog] set-class refused {}: {:08X} is not a declared class",
                         NameOf(a_actor), a_classId);
            return false;
        }
        auto& st = it->second;
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto pl = player ? player->GetLevel() : std::uint16_t{ 1 };

        // First class pick = the on-ramp (§15): level-match to the player,
        // once. No point grant lives here any more — §17 derives the pool
        // from the level directly (floor(level/levelsPerPerkPoint) − spent), so
        // matching the level IS the catch-up.
        if (!st.veteranConsumed) {
            st.progressionLevel = pl;
            st.veteranConsumed = true;
            spdlog::info("[prog] {} level-matched to player level {} — {} perk point(s) "
                         "available (§17: floor(level/{}) − {} spent), {} craft point(s) (floor(level/{}))",
                         NameOf(a_actor), pl, PerkPointsAvailable(st),
                         g_econ.levelsPerPerkPoint, AllocatedRanks(st),
                         CraftPerkPointsAvailable(st), g_econ.levelsPerCraftPerkPoint);
        }

        const auto beforeName = std::string(ClsName(st.clsId));
        st.clsId = def->id;

        // v1.1 Phase 2: the base class (FollowerState::combatClassOverride) is the
        // stance AUTHORITY, set by the user via the Gambit tab (Board SetClassOverride)
        // and read by HMS/stance machinery through Followers::GetBaseClass. The
        // progression-tab SetClass sets the SKILL class (clsId) ONLY and must NOT
        // overwrite the base class: the old mirror wrote def->stance, which is parsed
        // from a GLOB editor-id suffix the engine discards at runtime (always 0), so it
        // only ever clobbered the user's correct Gambit pick with Auto. Mirror removed.

        RecomputeSkills(a_actor, st, /*log*/ true);
        AutoSpendPerks(a_actor, st);   // bAutoPerks (default OFF): the level-matched pool
        spdlog::info("[prog] {} class {} -> \"{}\" ({:08X}) — pending auto levels granted to level {} "
                     "({} skill(s) allocated; placed points never move, the new class steers "
                     "future levels), perk allocation unlocked",
                     NameOf(a_actor), beforeName, def->name, def->id,
                     st.progressionLevel, st.skills.size());
        return true;
    }

    bool AllocatePerk(RE::Actor* a_actor, RE::FormID a_nodePerkID) {
        if (!g_ready) { spdlog::info("[prog] allocate refused: addon absent"); return false; }
        if (!a_actor || Unmanaged(a_actor, "allocate")) return false;
        auto* base = a_actor->GetActorBase();
        if (!base) return false;
        auto it = g_prog.find(a_actor->GetFormID());
        if (it == g_prog.end() || !it->second.enrolled) {
            spdlog::info("[prog] allocate refused {}: not enrolled", NameOf(a_actor));
            return false;
        }
        auto& st = it->second;
        if (FindClassDef(st.clsId) == nullptr) {
            spdlog::info("[prog] allocate refused {}: no class set (the §15 gate)", NameOf(a_actor));
            return false;
        }
        auto ref = FindNode(a_nodePerkID);
        if (!ref.node) {
            spdlog::info("[prog] allocate refused {}: perk {:08X} not in the catalog "
                         "(filtered as NPC-dead, or not a tree perk)", NameOf(a_actor), a_nodePerkID);
            return false;
        }
        std::string whyNot;
        const int target = GateNextRank(a_actor, base, st, *ref.node, whyNot);
        if (target == 0) {
            // THE §5 BACKEND REJECT — named, no mutation. The UI can be stale
            // or bypassed; this line is the guarantee it cannot over-allocate.
            spdlog::info("[prog] allocate REJECTED {} / {} ({:08X}): {}",
                         NameOf(a_actor), ref.node->name, a_nodePerkID, whyNot);
            return false;
        }
        return GrantRank(a_actor, base, st, *ref.node, target);
    }

    bool AllocateNextEligible(RE::Actor* a_actor) {
        if (!g_ready || !a_actor || Unmanaged(a_actor, "auto-pick")) return false;
        auto* base = a_actor->GetActorBase();
        if (!base) return false;
        auto it = g_prog.find(a_actor->GetFormID());
        if (it == g_prog.end() || !it->second.enrolled || !HasGrantClass(a_actor->GetFormID(), it->second)) {
            spdlog::info("[prog] auto-pick refused {}: not enrolled or no class", NameOf(a_actor));
            return false;
        }
        auto& st = it->second;
        const ClassDef* def = FindClassDef(st.clsId);   // the Progression tab class; null with only an add-on class
        std::string whyNot;
        // ONE SCORER (marth 11-30 "have it trained by the same metrics as the skills via iaus"): the trees in the auto GRANT's weight
        // order (iaus/SkillGrant.h through GrantWeightsFor: class base, mastered true path, usage, crafting minor, sneak classes).
        bool fromClass = false;
        std::string note;
        const auto weights = GrantWeightsFor(a_actor, def, &note, &fromClass);

        // 1) the addon-declared perk priority for the Progression tab class, in list order, ONLY on the list path (classes off for
        // him): with classes on, his equipped class is the base and the tab class's list is not read (marth 11-30).
        // An entry may be any rank form of a node — match either way.
        static const std::vector<RE::FormID> kNoPriority;
        for (const auto fid : (def && !fromClass) ? def->perkPriority : kNoPriority) {
            for (const auto& tree : Progression::Get().skills) {
                for (const auto& node : tree.nodes) {
                    const bool match = node.perkFormID == fid ||
                                       std::find_if(node.ranks.begin(), node.ranks.end(),
                                                    [fid](const auto& r) { return r.perkFormID == fid; })
                                           != node.ranks.end();
                    if (!match) continue;
                    if (const int target = GateNextRank(a_actor, base, st, node, whyNot))
                        return GrantRank(a_actor, base, st, node, target);
                }
            }
        }

        // 2) name-agnostic fallback (§6): walk the GRANT weights' trees, highest
        // first; within a tree, nodes in catalog (BFS ≈ depth) order —
        // deterministic under any overhaul, no EDIDs anywhere. Effective
        // ranks first; marginal only when nothing effective is takeable.
        // Review F3: then the CRAFT-POINT TAIL (iaus/SkillGrant.h CraftPerkTail): the crafting trees the weights leave out (at or over
        // craftCeiling), walked ONLY while a craft point is available, so craft points are SPENT on the craft trees, never stranded.
        namespace SG = Iaus::SkillGrant;
        std::vector<std::pair<RE::ActorValue, bool>> trees;   // (tree, craft-point-only)
        SG::Vec wv{};
        for (const auto& [av, w] : weights) {
            trees.emplace_back(av, false);
            const int i = static_cast<int>(av) - SG::kFirstSkillAv;
            if (i >= 0 && i < static_cast<int>(SG::kSkills)) wv[static_cast<std::size_t>(i)] = w;
        }
        for (const auto s : SG::CraftPerkTail(wv)) trees.emplace_back(static_cast<RE::ActorValue>(SG::kFirstSkillAv + static_cast<int>(s)), true);
        for (const bool wantEffective : { true, false }) {
            for (const auto& [av, craftOnly] : trees) {
                if (craftOnly && CraftPerkPointsAvailable(st) <= 0) continue;
                const auto* tree = FindTree(av);
                if (!tree) continue;
                for (const auto& node : tree->nodes) {
                    const int have = [&]() {
                        for (const auto& p : st.perks)
                            if (p.nodePerkID == node.perkFormID) return static_cast<int>(p.rank);
                        return 0;
                    }();
                    if (have >= static_cast<int>(node.ranks.size())) continue;
                    const bool effective =
                        node.ranks[static_cast<std::size_t>(have)].verdict == Progression::Verdict::kEffective;
                    if (effective != wantEffective) continue;
                    if (const int target = GateNextRank(a_actor, base, st, node, whyNot))
                        return GrantRank(a_actor, base, st, node, target);
                }
            }
        }
        spdlog::info("[prog] auto-pick {}: no eligible perk right now ({} point(s) available, {} craft point(s)) — "
                     "gates (skill reqs / prereqs) block everything reachable [by {}]",
                     NameOf(a_actor), PerkPointsAvailable(st), CraftPerkPointsAvailable(st), note);
        return false;
    }

    // bAutoPerks (the Progression add-on's MCM, default OFF; marth 11-30 "remove auto perks, but lets do option 2"): spend every perk
    // point he has, one AllocateNextEligible at a time, until the pools are empty or nothing is takeable. MAIN thread (Poll level-up,
    // the on-ramps). Bounded: each grant spends a point, so the loop ends; kMax is a belt.
    int AutoSpendPerks(RE::Actor* a_actor, ProgState& a_st) {
        if (!g_econ.autoPerks || !a_actor) return 0;
        constexpr int kMax = 64;
        int n = 0;
        while (n < kMax && (PerkPointsAvailable(a_st) > 0 || CraftPerkPointsAvailable(a_st) > 0)) {
            if (!AllocateNextEligible(a_actor)) break;
            ++n;
        }
        if (n > 0)
            spdlog::info("[prog] auto perks {}: {} perk(s) picked (bAutoPerks); {} point(s) and {} craft point(s) left",
                         NameOf(a_actor), n, PerkPointsAvailable(a_st), CraftPerkPointsAvailable(a_st));
        return n;
    }

    bool Respec(RE::Actor* a_actor) {
        if (!g_ready) { spdlog::info("[prog] respec refused: addon absent"); return false; }
        if (!a_actor || Unmanaged(a_actor, "respec")) return false;
        auto* base = a_actor->GetActorBase();
        if (!base) return false;
        const auto id = a_actor->GetFormID();
        auto it = g_prog.find(id);
        if (it == g_prog.end() || !it->second.enrolled) {
            spdlog::info("[prog] respec refused {}: not enrolled", NameOf(a_actor));
            return false;
        }
        auto& st = it->second;
        // A″ (marth 2026-09-13): "Respec returns ALL points" — every skill
        // point placed since enrollment, auto AND manual, plus the perks.
        float autoPlaced = 0.0f, manualPlaced = 0.0f;
        for (const auto& e : st.skills) { autoPlaced += e.autoPoints; manualPlaced += e.manualPoints; }
        if (st.perks.empty() && autoPlaced <= 0.0f && manualPlaced <= 0.0f) {
            // Nothing placed, no cost — the rapport hit is FOR the reset, and a
            // no-op reset must not bill anyone.
            spdlog::info("[prog] respec {}: nothing allocated — no perks removed, no rapport spent",
                         NameOf(a_actor));
            return false;
        }

        int removed = 0;
        const auto probe = ProbeBefore(a_actor, base, nullptr);
        for (const auto& p : st.perks) {
            auto ref = FindNode(p.nodePerkID);
            RE::BGSPerk* held = nullptr;
            if (ref.node && p.rank >= 1 && p.rank <= ref.node->ranks.size())
                held = PerkByID(ref.node->ranks[p.rank - 1].perkFormID);
            if (!held) held = PerkByID(p.nodePerkID);   // off-catalog: best effort on the node id
            if (held && base->GetPerkIndex(held).has_value()) {
                const std::uint8_t had = BaseRankOf(base, held);
                base->RemovePerk(held);
                SetLivePerkRank(a_actor, held, had, 0);   // §4.1: its live entries go with it (never ApplyPerksFromBase)
                ++removed;
            }
        }
        ProbeAfter(probe, a_actor, base, "respec");
        st.perks.clear();
        // §17: the refund is AUTOMATIC — clearing the allocs removes the
        // debit and the derived pool rises by exactly the ranks returned.

        // SKILLS (A″): every placed point comes off (autoPoints/manualPoints
        // -> 0) and the ledgers restart from enrollment: under AUTO the
        // RecomputeSkills below re-grants every level by the CURRENT weights;
        // under MANUAL the baseline drops to 1 so the whole pool is the
        // player's. Settles through the single ReconcileSkill (baseline floor).
        for (auto& e : st.skills) { e.autoPoints = 0.0f; e.manualPoints = 0.0f; }
        st.autoLevelsGranted    = 0;
        st.manualPointsApplied  = 0;
        st.manualExcludedLevels = 0;
        if (st.manualSkills) st.manualBaselineLevel = 1;
        RecomputeSkills(a_actor, st, /*log*/ true);

        // §15: free of gold, −500 rapport (record default; the follower
        // resents the reset). Reuses the Rapport rank machinery wholesale —
        // EXCEPT the one free post-migration respec (ProgState::freeRespec),
        // which skips the spend and clears the flag; the next one pays.
        const bool wasFree = st.freeRespec;
        if (wasFree) {
            st.freeRespec = false;
            spdlog::info("[prog] RESPEC {} -- FREE (one-time, post-migration)", NameOf(a_actor));
        } else {
            Rapport::Spend(id, g_econ.respecRapportCost, "progression respec");
        }

        spdlog::info("[prog] RESPEC {} ({:08X}): {} perk(s) removed -> {} point(s) available; "
                     "{:.0f} auto + {:.0f} manual skill point(s) returned, manual {} ({} pooled, "
                     "{} auto level(s) re-granted), rapport -{:.0f}",
                     NameOf(a_actor), id, removed, PerkPointsAvailable(st),
                     autoPlaced, manualPlaced, st.manualSkills ? "ON" : "OFF", ManualAvail(st),
                     st.autoLevelsGranted, wasFree ? 0.0f : g_econ.respecRapportCost);
        return true;
    }

    bool HasFreeRespec(RE::FormID a_actorID) {
        const auto it = g_prog.find(a_actorID);
        return it != g_prog.end() && it->second.enrolled && it->second.freeRespec;
    }

    bool RestoreNativePerks(RE::Actor* a_actor) {
        if (!a_actor) return false;
        auto* base = a_actor->GetActorBase();
        auto it = g_prog.find(a_actor->GetFormID());
        if (!base || it == g_prog.end() || !it->second.enrolled) return false;
        const int n = RestoreNativePerksImpl(a_actor, base, it->second);
        spdlog::info("[prog] {}: safe-removal restore -- {} native perk(s) back, record cleared", NameOf(a_actor), n);
        return true;
    }

    // ── ROSTER REMOVAL (ClickUp 86e3eewaf + 86e3940zh) ─────────────────────
    // The Follower-tab "remove from roster" undo. Runs on the MAIN thread inside the
    // closure Followers::RequestRosterRemoval posts, AFTER the worker already released
    // his held engine state (Followers::ReleaseHeldState) and BEFORE the worker erases
    // his FLWR / MSTK / PGIV entries. Deliberately NOT gated on Unmanaged (a T#78 OFF
    // follower is removable too: OFF stops new writes, it never undid the old ones) nor
    // on g_ready (an HMS-only record and the base AV writes exist without the add-on).
    bool ForgetFollower(RE::FormID a_actorID) {
        auto it = g_prog.find(a_actorID);
        if (it == g_prog.end()) {
            spdlog::info("[roster] {:08X}: no progression record -- nothing to undo", a_actorID);
            return true;
        }
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_actorID);
        auto* base  = actor ? actor->GetActorBase() : nullptr;
        if (!actor || !base) {
            spdlog::error("[roster] {:08X}: REMOVAL ABORTED -- the actor does not resolve, so MFO cannot undo "
                          "its perks / skills / H/M/S on him; every record is KEPT (try again where he is loaded)",
                          a_actorID);
            return false;
        }
        auto& st = it->second;
        spdlog::info("[roster] {:08X} '{}': undoing progression ({}, {} perk alloc(s), {} stripped native(s), "
                     "{} skill ledger(s))",
                     a_actorID, NameOf(actor), st.enrolled ? "enrolled" : "HMS-only", st.perks.size(),
                     st.strippedPerks.size(), st.skills.size());

        // 1+2. PERKS. Base perk edits are not written to the save, but they DO persist
        // in memory across a same-session reload (review F1: the SPID pattern), so no
        // "this session" gate can tell whether MFO's grants are on the base. Respec's
        // own removal, ungated: the held rank form, GetPerkIndex-guarded (a form not on
        // the base is skipped). THEN the natives MFO stripped go back on
        // (RestoreNativePerks, 86e3940zh, idempotent: it re-adds only recorded natives
        // missing from the base), so a native rank MFO later granted as its own ends up
        // back on the base. Known limit, shared with Respec (backlog MFO-B249 F6): an
        // allocated rank form the load order now ALSO grants natively is removed too.
        int removed = 0;
        const auto probe = ProbeBefore(actor, base, nullptr);
        for (const auto& p : st.perks) {
            auto ref = FindNode(p.nodePerkID);
            RE::BGSPerk* held = nullptr;
            if (ref.node && p.rank >= 1 && p.rank <= ref.node->ranks.size())
                held = PerkByID(ref.node->ranks[p.rank - 1].perkFormID);
            if (!held) held = PerkByID(p.nodePerkID);   // off-catalog: best effort on the node id
            if (held && base->GetPerkIndex(held).has_value()) {
                const std::uint8_t had = BaseRankOf(base, held);
                base->RemovePerk(held);
                SetLivePerkRank(actor, held, had, 0);   // its live entries go with it (never ApplyPerksFromBase)
                ++removed;
                spdlog::info("[roster] {:08X}: MFO perk '{}' ({:08X}) removed", a_actorID, NameOf(held),
                             held->GetFormID());
            }
        }
        if (removed) ProbeAfter(probe, actor, base, "forget");
        st.perks.clear();
        if (st.enrolled) RestoreNativePerks(actor);

        // 3. SKILLS (base AVs persist in the save: taken back now).
        const int skillsChanged = UndoSkills(actor, st);

        // 4. H/M/S (see UndoHms for what a leveling follower keeps until his next level).
        UndoHms(actor, st);

        // 5. ERASE. One main-thread closure: the poll, the board views and SaveCallback
        // (all main thread) see the record whole or not at all.
        g_prog.erase(it);
        PublishReapplyPending();
        {
            std::scoped_lock lk(g_hmsFireMx);
            g_hmsFiredMask.erase(a_actorID);
        }
        PublishBoardViews();
        spdlog::info("[roster] {:08X}: progression undone ({} skill base(s) changed) and PRGN record erased",
                     a_actorID, skillsChanged);
        return true;
    }

    // ── §16 manual skill points ─────────────────────────────────────────────

    bool SetManualSkills(RE::Actor* a_actor, bool a_on) {
        if (!g_ready) { spdlog::info("[prog] manual-skills refused: addon absent"); return false; }
        if (!a_actor || Unmanaged(a_actor, "manual-skills")) return false;
        auto it = g_prog.find(a_actor->GetFormID());
        if (it == g_prog.end() || !it->second.enrolled || it->second.clsId == 0) {
            spdlog::info("[prog] manual-skills refused {}: not enrolled or no class (§15 gate)",
                         NameOf(a_actor));
            return false;
        }
        auto& st = it->second;
        if (st.manualSkills == a_on) return true;   // idempotent no-op
        // §16 (round-4 correction): manual is an OVERRIDE, never additive.
        // OFF→ON starts a fresh stint: latch the baseline at the current
        // level (auto growth FREEZES here) and zero the applied counter (the
        // pool accrues from zero). ON→OFF banks the stint's levels into
        // manualExcludedLevels so resumed auto growth can never back-fill
        // levels that were progressed manually — no double-dip in either
        // toggle direction.
        if (a_on) {
            st.manualBaselineLevel = std::max<std::uint16_t>(1, st.progressionLevel);
            st.manualPointsApplied = 0;
        } else {
            const int stint = std::max(0, static_cast<int>(st.progressionLevel) -
                                           static_cast<int>(st.manualBaselineLevel));
            st.manualExcludedLevels = static_cast<std::uint16_t>(
                std::min(st.manualExcludedLevels + stint, 0xFFFF));
        }
        st.manualSkills = a_on;
        // Re-reconcile NOW so the auto share freezes/unfreezes immediately
        // (same single SetBaseActorValue path; the baseline floor rides).
        RecomputeSkills(a_actor, st, /*log*/ true);
        spdlog::info("[prog] {} manual skill points {} (stint baseline {}, {} available, "
                     "flat {}/level, {} level(s) excluded from auto — manual REPLACES "
                     "auto growth while ON)",
                     NameOf(a_actor), a_on ? "ON" : "OFF", st.manualBaselineLevel,
                     ManualAvail(st), g_econ.manualSkillPtsPerLevel, st.manualExcludedLevels);
        return true;
    }

    bool ApplyManualSkillPoint(RE::Actor* a_actor, RE::ActorValue a_av) {
        if (!g_ready) { spdlog::info("[prog] apply-skill refused: addon absent"); return false; }
        if (!a_actor || Unmanaged(a_actor, "apply-skill")) return false;
        auto it = g_prog.find(a_actor->GetFormID());
        if (it == g_prog.end() || !it->second.enrolled || it->second.clsId == 0) {
            spdlog::info("[prog] apply-skill refused {}: not enrolled or no class", NameOf(a_actor));
            return false;
        }
        auto& st = it->second;
        if (!st.manualSkills) {
            spdlog::info("[prog] apply-skill refused {}: manual skill points are OFF", NameOf(a_actor));
            return false;
        }
        if (!IsKnownSkillAv(static_cast<std::uint32_t>(a_av))) {
            spdlog::info("[prog] apply-skill refused {}: AV {} is not one of the 18 skills",
                         NameOf(a_actor), static_cast<std::uint32_t>(a_av));
            return false;
        }
        if (ManualAvail(st) < 1) {
            spdlog::info("[prog] apply-skill refused {}: no pooled points "
                         "(level {} - baseline {} at flat {}/level, {} applied)",
                         NameOf(a_actor), st.progressionLevel, st.manualBaselineLevel,
                         g_econ.manualSkillPtsPerLevel, st.manualPointsApplied);
            return false;
        }
        auto* avo = a_actor->AsActorValueOwner();
        if (!avo) return false;
        if (avo->GetBaseActorValue(a_av) + 0.5f >= g_econ.skillCap) {
            spdlog::info("[prog] apply-skill refused {}: {} already at the cap ({:g})",
                         NameOf(a_actor), AvName(a_av), g_econ.skillCap);
            return false;   // refuse instead of silently absorbing at the clamp
        }
        auto* e = [&]() -> SkillAlloc* {
            for (auto& s : st.skills)
                if (s.av == a_av) return &s;
            st.skills.push_back({ a_av, 0.0f, -1.0f });
            return &st.skills.back();
        }();
        e->manualPoints += 1.0f;
        st.manualPointsApplied = static_cast<std::uint16_t>(st.manualPointsApplied + 1);
        // The write goes through the SAME reconcile every other skill write
        // uses (RecomputeSkills → ReconcileSkill, the one SetBaseActorValue
        // call site) — floor discipline and exact recovery hold by
        // construction; manual is just one more term in the target.
        RecomputeSkills(a_actor, st, /*log*/ true);
        spdlog::info("[prog] {} manual +1 {} -> base {:.0f} ({} point(s) left)",
                     NameOf(a_actor), AvName(a_av), avo->GetBaseActorValue(a_av),
                     ManualAvail(st));
        return true;
    }

}
