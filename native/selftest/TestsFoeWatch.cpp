// foe.watch_* (dev builds only; plan foe-ai-from-game 4.2, natural part): the test spawns a small group of foes, starts the fight ONCE and
// then only watches (FoeWatch.cpp) while the party fights them. No foe is steered. The follower under test runs the test's attack row
// alone, as in every fight test. Groups, counts and run length: FoeWatchCalc.h; how often: MeasureStats.h kRepeat; lines: Docs/SELFTEST.md 14.
//
// THE FOES are found by TRAIT among the base forms of Skyrim.esm as THIS game holds them (a list's edits included): what outfit, container
// and spells give, race, confidence. A group nothing fits is SKIPPED, said once. TO ADD ONE: FoeWatchCalc.h.
#include "selftest/FoeWatch.h"
#include "selftest/FoeWatchCalc.h"
#include "selftest/MeasureStats.h"
#include "selftest/Repeat.h"

#include <array>

namespace MFO::SelfTest {

    namespace {
        using namespace Foe;
        constexpr int kLevels = 3;   // Kind::Flee's confidence levels (Fits)

        // Skyrim.esm local ids, read in the master 2026-12-24: KYWD ActorTypeNPC, RACE DraugrRace.
        constexpr RE::FormID kKywdNpc = 0x00013794, kRaceDraugr = 0x00000D53;

        // ── who gives him a facet: his own record, or the template it points to; a levelled template cannot be known before the spawn ──
        const RE::TESNPC* From(const RE::TESNPC* a_npc, RE::ACTOR_BASE_DATA::TEMPLATE_USE_FLAG a_facet) {
            for (int i = 0; a_npc && i < 12; ++i) {
                if (!a_npc->actorData.templateUseFlags.all(a_facet) || !a_npc->baseTemplateForm) return a_npc;
                a_npc = a_npc->baseTemplateForm->As<RE::TESNPC>();
            }
            return nullptr;
        }
        GearSet GearOf(RE::TESForm* a_f, int a_level, int a_depth = 0) {
            GearSet g;
            if (!a_f || a_depth > 6) return g;
            if (auto* w = a_f->As<RE::TESObjectWEAP>()) {
                g.always = w->IsBow() || w->IsCrossbow() ? kBow
                           : w->IsStaff()                ? kStaff
                           : w->IsTwoHandedSword() || w->IsTwoHandedAxe() ? kTwoHand
                           : w->IsHandToHandMelee()      ? 0u
                                                         : kOneHand;
                g.ever = g.always;
            } else if (auto* ar = a_f->As<RE::TESObjectARMO>()) {
                g.always = g.ever = ar->IsShield() ? kShield : 0u;
            } else if (auto* l = a_f->As<RE::TESLevItem>()) {
                std::vector<GearSet> e;
                for (const auto& x : l->entries)
                    if (x.level <= a_level) e.push_back(GearOf(x.form, a_level, a_depth + 1));
                g = ListGear(e, (l->llFlags & RE::TESLeveledList::kUseAll) != 0, l->chanceNone != 0 || l->chanceGlobal != nullptr);
            }
            return g;
        }
        void SpellsOf(RE::TESForm* a_f, int a_level, Facts& a_out, int a_depth = 0) {
            if (!a_f || a_depth > 6) return;
            if (auto* s = a_f->As<RE::SpellItem>()) {
                if (s->data.spellType != RE::MagicSystem::SpellType::kSpell) return;
                a_out.anySpell = true;
                if (s->data.delivery != RE::MagicSystem::Delivery::kAimed) return;
                a_out.bolt   = a_out.bolt || s->data.castingType == RE::MagicSystem::CastingType::kFireAndForget;
                a_out.stream = a_out.stream || s->data.castingType == RE::MagicSystem::CastingType::kConcentration;
            } else if (auto* l = a_f->As<RE::TESLevSpell>()) {
                for (const auto& x : l->entries)
                    if (x.level <= a_level) SpellsOf(x.form, a_level, a_out, a_depth + 1);
            }
        }
        // What the plan's traits ask of one base form; nullopt = not an ordinary foe (unique, essential, a ghost, a townsman, a level of the
        // player's, a levelled template ...).
        std::optional<Facts> FactsOf(RE::TESNPC* a_npc, RE::FormID a_npcKywd, RE::FormID a_draugr) {
            using F = RE::ACTOR_BASE_DATA::Flag;
            using T = RE::ACTOR_BASE_DATA::TEMPLATE_USE_FLAG;
            const auto& fl = a_npc->actorData.actorBaseFlags;
            if (fl.any(F::kEssential, F::kIsChargenFacePreset, F::kUnique, F::kProtected, F::kIsGhost, F::kInvulnerable, F::kSummonable)) return std::nullopt;
            if (fl.none(F::kRespawn)) return std::nullopt;   // the encounter actors respawn; quest and scene ones do not
            const auto *traits = From(a_npc, T::kTraits), *stats = From(a_npc, T::kStats), *fac = From(a_npc, T::kFactions), *spells = From(a_npc, T::kSpells),
                       *ai = From(a_npc, T::kAIData), *inv = From(a_npc, T::kInventory);
            if (!traits || !stats || !fac || !spells || !ai || !inv) return std::nullopt;
            const int level = stats->actorData.level;
            if (stats->actorData.actorBaseFlags.any(F::kPCLevelMult) || level < 1 || level > kPlan.maxLevel) return std::nullopt;
            if (static_cast<int>(ai->GetAggressionLevel()) < 1 || fac->crimeFaction || !traits->race) return std::nullopt;
            Facts out;
            out.humanoid   = a_npcKywd && traits->race->HasKeywordID(a_npcKywd);
            out.draugr     = a_draugr && traits->race->GetFormID() == a_draugr;
            out.confidence = static_cast<int>(ai->GetConfidenceLevel());
            if (!out.humanoid && !out.draugr) return std::nullopt;
            if (inv->defaultOutfit)
                for (auto* o : inv->defaultOutfit->outfitItems) Add(out.gear, GearOf(o, level));
            inv->ForEachContainerObject([&](RE::ContainerObject& o) {
                Add(out.gear, GearOf(o.obj, level));
                return RE::BSContainer::ForEachResult::kContinue;
            });
            if (const auto* sp = spells->actorEffects) {
                for (std::uint32_t i = 0; i < sp->numSpells && sp->spells; ++i) SpellsOf(sp->spells[i], level, out);
                for (std::uint32_t i = 0; i < sp->numlevSpells && sp->levSpells; ++i) SpellsOf(sp->levSpells[i], level, out);
            }
            return out;
        }

        // ── the scan: once per load, on the first foe.watch pick (WORKER, form data only) ──
        struct Found { std::array<std::vector<RE::FormID>, std::size(kGroups)> by[kLevels]; };   // LOCAL ids
        std::optional<Found> g_found;
        const Found& Scan() {
            if (g_found) return *g_found;
            g_found.emplace();
            const auto t0  = std::chrono::steady_clock::now();
            const auto kw  = VanillaForm(kKywdNpc), dr = VanillaForm(kRaceDraugr);
            int        all = 0;
            if (auto* dh = RE::TESDataHandler::GetSingleton()) {
                for (auto* npc : dh->GetFormArray<RE::TESNPC>()) {
                    const auto local = npc ? npc->GetFormID() & 0x00FFFFFFu : 0u;
                    if (!npc || npc->GetFormID() != VanillaForm(local)) continue;   // Skyrim.esm's own forms: on every list
                    ++all;
                    const auto facts = FactsOf(npc, kw, dr);
                    if (!facts) continue;
                    for (std::size_t g = 0; g < std::size(kGroups); ++g)
                        for (int lv = 0; lv < (kGroups[g].kind == Kind::Flee ? kLevels : 1); ++lv)
                            if (Fits(kGroups[g].kind, *facts, lv)) g_found->by[lv][g].push_back(local);
                }
            }
            std::string text;
            for (std::size_t g = 0; g < std::size(kGroups); ++g) {
                text += std::format(" {}=", kGroups[g].id + 10);   // without "foe.watch_"
                const int levels = kGroups[g].kind == Kind::Flee ? kLevels : 1;
                for (int lv = 0; lv < levels; ++lv) {
                    auto& v = g_found->by[lv][g];
                    std::sort(v.begin(), v.end());
                    text += std::format("{}{}", lv ? "/" : "", v.size());
                }
            }
            spdlog::info("[foe-scan] {} actors of Skyrim.esm read in {} ms, base forms that fit:{}", all,
                         std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(), text);
            return *g_found;
        }

        // A base form that spawned dead (a corpse's: told by what the spawned actor IS, not by its name) leaves every list for this load,
        // so a later run takes another candidate (review F6).
        void DropBase(RE::FormID a_local) {
            if (!g_found) return;
            for (auto& level : g_found->by)
                for (auto& v : level) std::erase(v, a_local);
        }

        // ── the test ── (Scratch: b[0] = foes were asked, n[1] = their base form's local id, n[2] = the health lent to each)
        std::size_t IndexOf(const Group& a_g) { return static_cast<std::size_t>(&a_g - kGroups); }

        const char* PreFoe(Ctx& c) {
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (c.seenFor < 5.0f) return "5 s in the party";
            if (!c.follower->Is3DLoaded()) return "the follower loaded";
            if (c.inCombat || c.follower->IsInCombat() || !pc || pc->IsInCombat()) return "out of combat";
            if (c.follower->IsOnMount()) return "the follower on foot";
            if (pc->GetPosition().GetDistance(c.follower->GetPosition()) > StrictKit::kPlan.startNear) return "the player near the follower";
            return nullptr;
        }
        void FixFoe(Ctx& c, FixtureRequest& q, const Group& g) {
            const auto& found = Scan();
            const auto  i     = IndexOf(g);
            const int   run   = Repeat::Runs(g.id);   // begun this load: the base form changes with each run
            const auto* row   = Calc::RepeatOf(g.id);
            const int   runs  = row ? row->target : 1;
            const int   levels = g.kind == Kind::Flee ? kLevels : 1;
            const std::vector<RE::FormID>* from = nullptr;
            int level = 0;
            for (int k = 0; k < levels && !from; ++k) {   // Flee: the confidence levels in turn, a level nobody has is passed over
                level = (run + k) % levels;
                if (!found.by[level][i].empty()) from = &found.by[level][i];
            }
            c.s->b[0] = from != nullptr;
            if (!from) return;   // nothing to set up: the step closes it as SKIPPED
            StrictKit::LendWho(StrictKit::Who::AsHeld, c.follower, q);
            q.spawn.on              = true;
            q.spawn.natural         = true;
            q.spawn.respawns        = 0;
            q.spawn.count           = g.count;
            q.spawn.onPlayer        = g.onPlayer;
            q.spawn.holdAliveHealth = LendOf(g, run / levels);
            q.spawn.baseLocal       = (*from)[PickIndex(run / levels, std::max(1, runs / levels), from->size())];
            c.s->n[1]               = static_cast<double>(q.spawn.baseLocal);
            c.s->n[2]               = q.spawn.holdAliveHealth;
        }
        // The fight is over (its time, or no foe left): does it count?
        Step EndOf(Ctx& c, const Group& g, const FoeWatch::Progress& p) {
            const bool  ok   = Counts(g.kind, p.events, p.ratios, p.contactAt);
            const auto  text = std::format("{}: {} foes (health lent {:.0f}), {} left, {} blows / shots / casts, {} flee readings in {:.0f} s (first at {:.1f} s)", g.text,
                                           p.foes, c.s->n[2], p.alive, p.events, p.ratios, p.t, p.contactAt);
            c.s->note = ok ? "counted" : "not counted: hardly anything happened";
            if (!ok) return Step::Retry("hardly anything happened, the run does not count | " + text);
            Repeat::Leg(g.id, true);
            return Step::Info("MEASURED " + text);
        }
        Step StepFoe(Ctx& c, const Group& g) {
            if (!c.s->b[0]) {
                spdlog::warn("[foe-scan] SKIPPED {}: no base form of Skyrim.esm fits on this list ({})", g.id, g.text);
                return Step::Info(std::format("SKIP: NOT SERVED: SKIPPED, no base form of Skyrim.esm fits on this list ({})", g.text));
            }
            if (IntruderSeen(c.id, c.token)) {   // the watch stopped the fight and started it again: not a natural fight any more
                c.s->note = "void: an intruder";
                return Step::Retry("an intruder joined the fight (" + IntruderNote(c.id) + "): the run is void");
            }
            const auto p = FoeWatch::Read();
            if (p.token != c.token) return Step::Continue();   // the sampler's first frame is still to come
            if (p.stillborn > 0) {                             // before the run's end is judged: with every foe a corpse it is over at once
                const auto local = static_cast<RE::FormID>(c.s->n[1]);
                DropBase(local);
                c.s->note = "void: a corpse base";
                return Step::Retry(std::format("{} of {} foes were dead as spawned (Skyrim.esm base {:06X}): the base is a corpse's and is not taken again", p.stillborn,
                                               p.foes, local));
            }
            StrictKit::PostHeal(c.id);                         // the follower must outlive it, as in the strict tests
            return RunOver(p.t, p.contactAt, p.alive) ? EndOf(c, g, p) : Step::Continue();
        }
        Step TimeoutFoe(Ctx& c, const Group& g) {
            const auto p = FoeWatch::Read();
            if (p.token == c.token) return EndOf(c, g, p);
            c.s->note = "void: the sampler never saw it";
            return Step::Retry("the sampler never saw the run");
        }
        void DownFoe(RE::FormID a_id, Scratch& a_s) {
            if (a_s.b[0] && !WorldReplacing()) FoeWatch::End(a_id, a_s.note.empty() ? "void: the runner ended it" : a_s.note);
        }

        template <std::size_t I>
        void RegisterOne() {
            Register({ kGroups[I].id, "foe-ai plan 4.2 (natural)", "(self-setup) any follower beside the player, a place where foes may be spawned: a natural fight, only watched",
                       kPlan.timeoutSec, &PreFoe, [](Ctx& c, FixtureRequest& q) { FixFoe(c, q, kGroups[I]); }, [](Ctx& c) { return StepFoe(c, kGroups[I]); },
                       [](Ctx& c) { return TimeoutFoe(c, kGroups[I]); }, &DownFoe });
        }
        template <std::size_t... I>
        void RegisterEach(std::index_sequence<I...>) { (RegisterOne<I>(), ...); }
    }

    std::vector<RE::FormID> FoeWatch::BasesFor(std::string_view a_groupId) {
        const auto* g = GroupOf(a_groupId);
        return g ? Scan().by[0][IndexOf(*g)] : std::vector<RE::FormID>{};
    }
    void FoeWatch::DropBase(RE::FormID a_local) { SelfTest::DropBase(a_local); }

    void RegisterFoeWatch() { RegisterEach(std::make_index_sequence<std::size(kGroups)>{}); }

    void ClearFoeWatchState() {
        FoeWatch::Clear();
        g_found.reset();
    }
}
