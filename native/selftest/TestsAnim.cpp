// THE ANIMATED-CAST TESTS (DEV BUILDS ONLY; anim-residue plan A1/A2, placed-spells M1/D2/M4; in-game-test-list.md "Animation session").
// marth: "Getting animations for everything is non negotiable"; the dev gambit must run on ANY follower in ANY environment: each test lends
// the spell (and a class, a foe, a pool of magicka), judges, and the runner takes it all back. Every test ends in ONE line:
//     [anim] RESULT <id>: PASS|FAIL|SKIP|INFO | <follower> | <measured facts>      (FinishStep, Runner.cpp)
// HOW IT JUDGES: the DEV LOG TAP (a spdlog sink, InstallLogTap) keeps MFO's own last lines of the code under test ([cast] UNANIMATED,
// [cast-hold], [buff], [summon], [iaus], [spellbook]), so a verdict is pinned to the very lines marth reads; plus the dev counters of the buff
// claim road (cast/BuffRoad.cpp), the engine's TESSpellCastEvent (the caster seat fired) and the EffectMirror (the effect / body exists).
// The tap also counts every UNANIMATED line of the session (process), which anim.session reports last.
// To add a test: a Pre / Fix / Step and one Register line. To add a line kind to the tap: kTapTags.
// THREADS: the sinks run on any thread and touch only their own leaf-locked tables (no engine call, no logging under them). Steps are
// WORKER reads; the two engine writes (StopCombat of the follower while the gap is being made, the foe set on him) are MainThread::Post.
#include "selftest/SelfTest_internal.h"
#include "CasterConsent.h"
#include "Config.h"
#include "Followers.h"
#include "MainThread.h"
#include "Vocabulary.h"
#include "apmf/APMFBridge.h"
#include "cast/Actuation.h"
#include "classes/Classes.h"
#include "iaus/AreaCensus.h"
#include "iaus/EffectMirror.h"
#include "iaus/Engine.h"
#include "iaus/SpellBook.h"

#include <spdlog/sinks/base_sink.h>

#include <cmath>
#include <deque>
#include <unordered_set>

namespace MFO::SelfTest {

    namespace {
        // ── tunables, one table ──────────────────────────────────────────────────────────────────
        struct Tuning {
            float foeHealth    = 6000.0f;
            float claimWait    = 45.0f;   // in combat this long without a claim = not picked / not cast
            float settle       = 3.0f;    // after the body exists: the road's up-read may be 2 s old
            float aliveWatch   = 12.0f;   // no second cast for this long while the creature lives
            float oneCastWatch = 8.0f;    // fire-once: exactly one cast in this long
            float recastMax    = 60.0f;   // fire-once: a re-cast is waited for only when the buff is this short
            float gapWait      = 12.0f;   // how long the gap is tried for
            int   gapPulls     = 6;       // StopCombat calls on the follower to keep him out of the fight
            float animWait     = 30.0f;   // own controller -> claim + effect
            int   blastLaps    = 30;
            float summonWait   = 150.0f;  // wait for a standing summon of his to end, then run anyway
            float pairCooldown = 12.0f;   // carrier_pairs: each pair row's own cooldown, so the two rows take turns
            float pairWait     = 60.0f;   // carrier_pairs: combat seconds for both spells to cast
            float ritualWatch  = 60.0f;   // ritual_dual: combat seconds measured
            float ritualMinFight = 10.0f; // ritual_dual: a fight shorter than this is a RETRY, longer an INFO of what it saw
            float lendMarginPct = 0.10f;  // ritual_dual: the lend covers cost x dual mult x (1 + this) ...
            float lendMarginMin = 30.0f;  // ... and at least this much over it
            float lendMax      = 9000.0f; // ritual_dual: a lend above this is refused (the ledger keeps x10 in 100000)
        };
        constexpr Tuning kT{};
        // Skyrim.esm local ids, read in the master 2026-11-24.
        // The census spells of Harbinger's [Probe] bCasterTypeCensus / P2 (double-proxy-plan 8: "Oakflesh (Armor row), Muffle (served Script), Flames, a ward,
        // Detect Life"). Skyrim.esm local ids, read in the master 2026-12-01 (tools/esp_inspect.py: Flames 00012FCD, Muffle 0008F3EB, DetectLife 000211EE).
        constexpr RE::FormID kFlames = 0x00012FCD, kMuffle = 0x0008F3EB, kDetectLife = 0x000211EE;
        constexpr RE::FormID kFlameAtronach = 0x000204C3, kFamiliar = 0x000640B6, kOakflesh = 0x0005AD5C, kCandlelight = 0x00043324,
                             kWardLesser = 0x00013018, kAbMagicka = 0x00105F16;   // AbHighElfMagicka (constant ability)
        // A spell-casting foe for the ward (field 11-24c: a melee mudcrab is no threat, so the engine's own Ward item said NO and no ward ever fired).
        // Skyrim.esm NPC_ EncBandit01MagicArgonianM (verified in the master 2026-11-24, tools/esp_inspect.py). Its spell list is NOT on the record
        // itself: ACBS template flags 0x0FBE, TPLT 00039D31, and the 0x08 bit takes the spells from that template; the list there is the same
        // plus LSpellBandit01FireFrostShock, so the foe does cast. Not essential, unique or protected; respawns; level 1; no VMAD; BanditFaction;
        // no crime faction, so no crime and no guards (inhabited places are refused anyway); not recruitable. Its loot goes with it when it is
        // disabled and deleted (the player may loot it first, harmless). It hits the player by design. Whether the engine's Ward item then says YES
        // is unproven. A plain base form of the master, load-order agnostic.
        constexpr RE::FormID kCasterFoe = 0x000C3C9F;

        double NowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

        // ── the log tap ─────────────────────────────────────────────────────────────────────────
        constexpr std::string_view kTapTags[] = { "[cast-hold] ", "[buff] ", "[summon] ", "[iaus] ", "[iaus-gen] ", "[spellbook] ", "[cast-guard] " };
        struct Line { std::uint64_t seq = 0; std::string text; };
        std::mutex                         g_tapMx;   // leaf
        std::deque<Line>                   g_lines;
        std::uint64_t                      g_seq = 0;
        struct Reason { int n = 0; std::string first; };
        std::map<std::string, Reason>      g_unanimated;   // reason -> lines this session (process)

        class Tap final : public spdlog::sinks::base_sink<std::mutex> {
        protected:
            void sink_it_(const spdlog::details::log_msg& a_m) override {
                const std::string_view t{ a_m.payload.data(), a_m.payload.size() };
                const bool             un = t.starts_with("[cast] ") && t.find("UNANIMATED road") != std::string_view::npos;
                bool                   keep = un;
                for (const auto tag : kTapTags) keep = keep || t.starts_with(tag);
                if (!keep) return;
                std::lock_guard lk(g_tapMx);
                g_lines.push_back({ ++g_seq, std::string(t) });
                while (g_lines.size() > 800) g_lines.pop_front();
                if (un) {
                    const auto  at = t.find(" -- ");
                    auto&       r  = g_unanimated[std::string(at == std::string_view::npos ? t : t.substr(at + 4))];
                    if (r.n++ == 0) r.first = std::string(t.substr(0, at));
                }
            }
            void flush_() override {}
        };

        std::uint64_t Seq() { std::lock_guard lk(g_tapMx); return g_seq; }
        // Lines after a_after that hold every needle (an empty needle always matches).
        std::vector<std::string> Lines(std::uint64_t a_after, std::string_view a_tag, std::string_view a_n1, std::string_view a_n2 = {}) {
            std::vector<std::string> out;
            std::lock_guard          lk(g_tapMx);
            for (const auto& l : g_lines)
                if (l.seq > a_after && l.text.starts_with(a_tag) && l.text.find(a_n1) != std::string::npos && l.text.find(a_n2) != std::string::npos)
                    out.push_back(l.text);
            return out;
        }
        std::string Hex(RE::FormID a) { return std::format("{:08X}", a); }
        std::string Last(const std::vector<std::string>& v) { return v.empty() ? std::string("none") : v.back().substr(0, 220); }

        // ── the caster seat's fires ─────────────────────────────────────────────────────────────
        struct Fired { RE::FormID caster = 0, spell = 0; double ms = 0; };
        std::mutex        g_fireMx;   // leaf
        std::deque<Fired> g_fires;
        class CastSink final : public RE::BSTEventSink<RE::TESSpellCastEvent> {
        public:
            static CastSink* GetSingleton() { static CastSink s; return &s; }
            RE::BSEventNotifyControl ProcessEvent(const RE::TESSpellCastEvent* a_e, RE::BSTEventSource<RE::TESSpellCastEvent>*) override {
                if (!a_e || !a_e->object) return RE::BSEventNotifyControl::kContinue;
                const RE::FormID id = a_e->object->GetFormID();
                if (!Followers::IsTrackedFast(id)) return RE::BSEventNotifyControl::kContinue;
                std::lock_guard lk(g_fireMx);
                g_fires.push_back({ id, a_e->spell, NowMs() });
                while (g_fires.size() > 128) g_fires.pop_front();
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // ── shared per-run state (Scratch) ──────────────────────────────────────────────────────
        // set[0] = { spell }, set[1] = proxies the claim drove; n[0] log seq, n[1] start ms, n[2] claims at start, n[3] fired-ends at start,
        // n[4..7] the test's own; b[0] init, b[1] a class restore point was asked for.
        RE::FormID Spell(Ctx& c) { return c.s->set[0].empty() ? 0 : c.s->set[0][0]; }
        RE::SpellItem* SpellForm(Ctx& c) { return RE::TESForm::LookupByID<RE::SpellItem>(Spell(c)); }
        std::uint64_t Since(Ctx& c) { return static_cast<std::uint64_t>(c.s->n[0]); }
        std::uint32_t Claims(Ctx& c) { return Actuation::DevBuffClaimCount(Spell(c)) - static_cast<std::uint32_t>(c.s->n[2]); }
        std::uint32_t FiredEnds(Ctx& c) { return Actuation::DevBuffFiredEndCount(Spell(c)) - static_cast<std::uint32_t>(c.s->n[3]); }
        void NoteProxy(Ctx& c) {
            const auto p = APMFBridge::GetOffenseCastProxy(c.id, APMFBridge::kApmfHandLeft);
            if (p && std::find(c.s->set[1].begin(), c.s->set[1].end(), p) == c.s->set[1].end() && Claims(c) > 0 && c.s->set[1].empty()) c.s->set[1].push_back(p);   // the first claim's proxy only: a later proxied cast must count as a second cast
        }
        int Fires(Ctx& c) {
            std::lock_guard lk(g_fireMx);
            int n = 0;
            for (const auto& f : g_fires) {
                if (f.caster != c.id || f.ms < c.s->n[1]) continue;
                const bool proxy = std::find(c.s->set[1].begin(), c.s->set[1].end(), f.spell) != c.s->set[1].end();
                if (f.spell == Spell(c) || proxy) ++n;
            }
            return n;
        }
        std::string QuotedName(Ctx& c) {
            auto* sp = SpellForm(c);
            return std::format("'{}'", sp && sp->GetName() && *sp->GetName() ? sp->GetName() : "?");
        }
        // Unanimated evidence against this run: the [cast] line (names the spell), or the summon's direct one-shot.
        std::string Unanimated(Ctx& c) {
            auto v = Lines(Since(c), "[cast] ", Hex(c.id) + ": UNANIMATED", QuotedName(c));
            if (v.empty()) v = Lines(Since(c), "[summon] " + Hex(c.id), Hex(Spell(c)), "road=direct");
            return v.empty() ? std::string{} : v.back().substr(0, 260);
        }
        bool FiredLine(Ctx& c) { return !Lines(Since(c), "[buff] " + Hex(c.id), Hex(Spell(c)), "fired -- left hand released").empty(); }
        float Pool(RE::Actor* a) {
            auto* avo = a->AsActorValueOwner();
            return avo ? avo->GetActorValue(RE::ActorValue::kMagicka) : 0.0f;
        }
        float MaxPool(RE::Actor* a) {
            auto* avo = a->AsActorValueOwner();
            return avo ? avo->GetPermanentActorValue(RE::ActorValue::kMagicka) +
                             a->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kMagicka)
                       : 0.0f;
        }
        // His PERMANENT magicka (base + permanent modifier): what the engine's combat-item admission reads (12-01 disasm, review F1). A fortify he carries
        // is a TEMPORARY modifier: it counts in MaxPool but never here.
        float PermanentMagicka(RE::Actor* a) {
            auto* avo = a ? a->AsActorValueOwner() : nullptr;
            return avo ? avo->GetPermanentActorValue(RE::ActorValue::kMagicka) : 0.0f;
        }
        // The lend (a permanent modifier): enough that his pool holds `need`, and that his PERMANENT magicka clears the dearest single cost + margin.
        float LendFor(RE::Actor* a, float need, float maxCost) {
            const float gate = maxCost + std::max(kT.lendMarginMin, maxCost * kT.lendMarginPct);
            return std::max({ 0.0f, std::ceil(need - MaxPool(a)), std::ceil(gate - PermanentMagicka(a)) });
        }
        bool EffectUp(RE::Actor* a, RE::SpellItem* sp) {
            const auto fx = a && sp ? EffectMirror::Get(a) : nullptr;
            if (!fx) return false;
            for (const auto& f : fx->fx) if (f.spell == sp && f.Live()) return true;
            // a proxy-driven cast carries the proxy as its spell: the effect record tells
            for (auto* e : sp->effects)
                if (e && e->baseEffect && fx->HasMagicEffect(e->baseEffect)) return true;
            return false;
        }
        RE::FormID Body(Ctx& c) {   // the creature from the lent spell (or the proxy that drove it)
            const auto fx = EffectMirror::Get(c.follower);
            if (!fx) return 0;
            for (const auto& f : fx->fx) {
                if (!f.summon || !f.commandedLive || !f.spell) continue;
                const auto id = f.spell->GetFormID();
                if (id == Spell(c) || std::find(c.s->set[1].begin(), c.s->set[1].end(), id) != c.s->set[1].end()) return f.commandedId;
            }
            return 0;
        }
        bool AnySummon(RE::Actor* a) {
            const auto fx = EffectMirror::Get(a);
            if (!fx) return false;
            for (const auto& f : fx->fx) if (f.summon && f.commandedLive) return true;
            return false;
        }
        void Begin(Ctx& c) {
            auto& s = *c.s;
            s.b[0]  = true;   // the baselines n[0..3] were taken in Lend(), before the fixture and the rows applied
        }
        void TempClass(Ctx& c, const char* a_slug) {
            std::string why;
            if (c.s->b[1] && !ApplyClass(c.id, a_slug, 5, false, why)) spdlog::warn("[anim] {:08X} temp class {} refused: {}", c.id, a_slug, why);
        }
        std::string Facts(Ctx& c) {
            return std::format("{} ({:08X}): claims {}, caster fired {}, pool {:.0f}", QuotedName(c), Spell(c), Claims(c), Fires(c), Pool(c.follower));
        }
        Step End(Step a_s) { if (a_s.evidence.size() > 900) a_s.evidence.resize(900); return a_s; }

        // ── the spells of the load order, scanned once (form data only, worker) ─────────────────
        struct Pools {
            bool done = false;
            std::vector<RE::FormID> summons, fireOnce, blasts;   // blasts = the HAZARD arm only since M4 (Prune::IsSelfHazardBlock, Drop::SelfBlast): the spells still kept out
            std::vector<RE::FormID> areaBlasts;                  // M4: Self hostile-area blasts IAUS offers (Drop::Keep), smallest guard first
            std::map<RE::FormID, std::pair<float, float>> radii; // areaBlasts: { guard units, foe units } from the record (the book's own numbers are read later)
            const char* unservedWhy = nullptr;                   // a blast shape the claim road cannot serve (BlastClaimUnservedWhy), when no one is
            // anim.carrier_pairs: Self buffs of ONE start shape (delivery, casting type, equip slot, ward effect: the fields the start animation is
            // modelled on, double-proxy-plan 2.3) with members on two or more engine caster types; every member of every row is kept (the test picks
            // the pair at run time, by cost and by what is already on him); groups with a Script row first.
            struct PairGroup { std::string key; bool script = false; std::map<Actuation::EngineRow, std::vector<std::pair<float, RE::FormID>>> rows; };
            std::vector<PairGroup>                         pairGroups;
            std::vector<RE::FormID>                        rituals;   // anim.ritual_dual: both-hands spells the claim road serves (buff, summon, offense)
        };
        Pools g_pools;   // WORKER-ONLY
        float Cost(RE::SpellItem* sp, RE::Actor* a) { return sp->CalculateMagickaCost(a); }
        float Duration(RE::SpellItem* sp) {
            float d = 0.0f;
            for (auto* e : sp->effects) if (e) d = std::max(d, static_cast<float>(e->effectItem.duration));
            return d;
        }
        bool SummonOk(RE::SpellItem* sp) {
            if (!sp || sp->data.spellType != RE::MagicSystem::SpellType::kSpell || sp->effects.empty() || !Vocab::IsCastableSpell(sp)) return false;
            if (sp->GetDelivery() != RE::MagicSystem::Delivery::kTargetLocation || !Actuation::IsSummonSpell(sp)) return false;
            if (Actuation::CastRoadUnsupported(sp) || Actuation::SummonClaimUnservedWhy(sp, Actuation::ClassifyArchetype(sp))) return false;
            auto drop = Iaus::Prune::Drop::Keep;
            (void)Iaus::SpellBook::WouldWeigh(sp, Iaus::ClassGate{}, nullptr, &drop);
            return drop == Iaus::Prune::Drop::Keep;
        }
        // M4: a Self, fire-and-forget, Offense-kind spell with a hostile effect of its own area and no hazard left on the ground (the shape the claim road serves, read by the
        // shared readers, never by name). Served + offered (Drop::Keep) = a candidate of anim.self_blast; a shape no Harbinger row serves records why, for the SKIP.
        void BlastShape(RE::SpellItem* sp, Iaus::Prune::Drop a_drop) {
            if (sp->GetDelivery() != RE::MagicSystem::Delivery::kSelf || sp->GetCastingType() != RE::MagicSystem::CastingType::kFireAndForget ||
                CasterConsent::ClassifySpell(sp) != CasterConsent::SpellKind::Offense || Actuation::IsSummonSpell(sp))
                return;
            const auto arch = Actuation::ClassifyArchetype(sp);
            if (arch.hostileImpact || arch.hazardHostile || arch.spawnHazard) return;
            float foeFeet = 0.0f, widestFeet = 0.0f;
            for (auto* e : sp->effects) {
                if (!e || !e->baseEffect) continue;
                widestFeet = std::max(widestFeet, static_cast<float>(e->effectItem.area));
                if (e->baseEffect->IsHostile()) foeFeet = std::max(foeFeet, static_cast<float>(e->effectItem.area));
            }
            const float foe = Iaus::Prune::AreaUnits(foeFeet);
            if (!(foe >= 64.0f)) return;   // no hostile area of its own (an explosion-only or single-target effect): not the shape under test
            if (const char* why = Actuation::BlastClaimUnservedWhy(sp, arch)) {
                if (!g_pools.unservedWhy) g_pools.unservedWhy = why;
                return;
            }
            if (a_drop != Iaus::Prune::Drop::Keep) return;
            g_pools.areaBlasts.push_back(sp->GetFormID());
            g_pools.radii[sp->GetFormID()] = { std::max(Iaus::Prune::AreaUnits(widestFeet), foe), foe };
        }
        // ── shape readers for anim.carrier_pairs / anim.ritual_dual (form data only, never a name) ──
        // The caster type a claim runs for the spell: its predicted engine row; a rowless spell is served the Script row by Harbinger's seat 0
        // (ServeRowless), so NoRow counts as Script.
        Actuation::EngineRow CasterRow(const Actuation::SpellArchetype& a_a) {
            return a_a.row == Actuation::EngineRow::NoRow ? Actuation::EngineRow::Script : a_a.row;
        }
        bool WardEffect(RE::SpellItem* sp) {
            for (auto* e : sp->effects)
                if (e && e->baseEffect && e->baseEffect->data.primaryAV == RE::ActorValue::kWardPower) return true;
            return false;
        }
        std::string StartShape(RE::SpellItem* sp) {
            auto* slot = static_cast<RE::BGSEquipType*>(sp)->equipSlot;   // the member, not the vfunc
            return std::format("delivery {} casting {} slot {:08X} ward {}", static_cast<int>(sp->GetDelivery()), static_cast<int>(sp->GetCastingType()),
                               slot ? slot->GetFormID() : 0u, WardEffect(sp) ? "yes" : "no");
        }
        using PairGroups = std::map<std::string, std::map<Actuation::EngineRow, std::vector<std::pair<float, RE::FormID>>>>;
        void PairCandidate(RE::SpellItem* sp, PairGroups& a_groups) {
            if (sp->GetDelivery() != RE::MagicSystem::Delivery::kSelf || CasterConsent::ClassifySpell(sp) != CasterConsent::SpellKind::Buff) return;
            if (Actuation::CastRoadUnsupported(sp) || Actuation::IsSummonSpell(sp) || Duration(sp) < 2.0f) return;
            const auto a = Actuation::ClassifyArchetype(sp);
            if (a.anyHostile || a.twoHanded || a.spawnHazard || a.rowApprox || a.row == Actuation::EngineRow::Unknown) return;
            if (a.shape == Actuation::SpellShape::Reanimate || a.shape == Actuation::SpellShape::BoundWeapon || a.shape == Actuation::SpellShape::SelfHazard) return;
            a_groups[StartShape(sp)][CasterRow(a)].emplace_back(Duration(sp), sp->GetFormID());
        }
        void PairsFrom(PairGroups& a_groups) {
            for (auto& [key, rows] : a_groups) {
                if (rows.size() < 2) continue;
                for (auto& [row, ids] : rows) std::sort(ids.begin(), ids.end());   // the shortest buff of each row first
                g_pools.pairGroups.push_back({ key, rows.contains(Actuation::EngineRow::Script), rows });
            }
            std::stable_sort(g_pools.pairGroups.begin(), g_pools.pairGroups.end(), [](const auto& x, const auto& y) { return x.script && !y.script; });
        }
        void RitualCandidate(RE::SpellItem* sp, std::vector<std::pair<int, RE::FormID>>& a_out) {
            const auto a = Actuation::ClassifyArchetype(sp);
            if (!a.twoHanded || a.spawnHazard || a.shape == Actuation::SpellShape::Reanimate || a.shape == Actuation::SpellShape::SelfHazard) return;
            if (sp->GetDelivery() == RE::MagicSystem::Delivery::kSelf && a.anyHostile) return;   // a self area blast: the party guard's (anim.self_blast)
            if (Actuation::CastRoadUnsupported(sp)) return;
            const bool summon = Actuation::IsSummonSpell(sp);
            if (summon && Actuation::SummonClaimUnservedWhy(sp, a)) return;
            const auto kind = CasterConsent::ClassifySpell(sp);
            a_out.emplace_back(summon ? 1 : kind == CasterConsent::SpellKind::Buff ? 0 : kind == CasterConsent::SpellKind::Offense ? 2 : 3, sp->GetFormID());
        }

        const Pools& Scan() {
            if (g_pools.done) return g_pools;
            g_pools.done = true;
            auto* dh = RE::TESDataHandler::GetSingleton();
            if (!dh) return g_pools;
            std::unordered_set<RE::FormID> taught;   // only what a spell tome teaches: meant for a person, never a creature's or a script's own spell
            for (auto* b : dh->GetFormArray<RE::TESObjectBOOK>())
                if (b && b->TeachesSpell()) if (auto* sp = b->GetSpell()) taught.insert(sp->GetFormID());
            const auto bit = [](Actuation::EngineRow r) { return 1u << static_cast<std::uint32_t>(r); };
            const std::uint32_t wantRows = bit(Actuation::EngineRow::Script) | bit(Actuation::EngineRow::Restore);
            std::vector<std::pair<float, RE::FormID>> fire;
            PairGroups                                groups;
            std::vector<std::pair<int, RE::FormID>>   rits;
            for (const RE::FormID id : taught) {
                auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(id);
                if (!sp || sp->data.spellType != RE::MagicSystem::SpellType::kSpell || sp->effects.empty() || !Vocab::IsCastableSpell(sp)) continue;
                auto drop = Iaus::Prune::Drop::Keep;
                (void)Iaus::SpellBook::WouldWeigh(sp, Iaus::ClassGate{}, nullptr, &drop);
                if (drop == Iaus::Prune::Drop::SelfBlast) g_pools.blasts.push_back(id);
                BlastShape(sp, drop);
                if (SummonOk(sp)) g_pools.summons.push_back(id);
                PairCandidate(sp, groups);
                RitualCandidate(sp, rits);
                if (sp->GetDelivery() != RE::MagicSystem::Delivery::kSelf || sp->GetCastingType() == RE::MagicSystem::CastingType::kConcentration) continue;
                if (CasterConsent::ClassifySpell(sp) != CasterConsent::SpellKind::Buff || Actuation::CastRoadUnsupported(sp)) continue;
                const auto a = Actuation::ClassifyArchetype(sp);
                if (a.anyHostile || a.twoHanded || a.spawnHazard || Actuation::IsSummonSpell(sp) || Duration(sp) < 2.0f) continue;
                if (a.shape == Actuation::SpellShape::Reanimate || a.shape == Actuation::SpellShape::BoundWeapon ||
                    a.shape == Actuation::SpellShape::SelfHazard) continue;
                if (!Actuation::BuffFireOnce(a)) continue;
                fire.emplace_back(Duration(sp) + (a.rowMask == wantRows ? 0.0f : 1.0e6f), id);   // the Script + Restore shape first, the shortest first
            }
            std::sort(fire.begin(), fire.end());
            for (const auto& f : fire) g_pools.fireOnce.push_back(f.second);
            PairsFrom(groups);
            std::sort(rits.begin(), rits.end());
            for (const auto& r : rits) g_pools.rituals.push_back(r.second);
            std::sort(g_pools.summons.begin(), g_pools.summons.end());
            std::sort(g_pools.blasts.begin(), g_pools.blasts.end());
            std::sort(g_pools.areaBlasts.begin(), g_pools.areaBlasts.end(), [](RE::FormID a, RE::FormID b) {
                const auto ra = g_pools.radii[a].first, rb = g_pools.radii[b].first;
                return ra != rb ? ra < rb : a < b;
            });
            spdlog::info("[anim] spell scan: {} taught spell(s): {} location summon(s), {} fire-once buff(s), {} self hazard(s) kept out, {} self area blast(s) offered{}, "
                         "{} carrier group(s) (one start shape, two or more caster types), {} both-hands ritual(s)", taught.size(),
                         g_pools.summons.size(), g_pools.fireOnce.size(), g_pools.blasts.size(), g_pools.areaBlasts.size(),
                         g_pools.areaBlasts.empty() && g_pools.unservedWhy ? std::format(" (none served: {})", g_pools.unservedWhy) : std::string{},
                         g_pools.pairGroups.size(), g_pools.rituals.size());
            return g_pools;
        }
        // The first affordable one (the lent magicka ability adds 50), else 0.
        RE::FormID Affordable(Ctx& c, const std::vector<RE::FormID>& a_ids) {
            for (const auto id : a_ids)
                if (auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(id); sp && Cost(sp, c.follower) <= MaxPool(c.follower) + 45.0f && !EffectUp(c.follower, sp)) return id;
            return 0;
        }
        void Lend(Ctx& c, FixtureRequest& r, float a_casts = 1.0f) {
            auto* sp = SpellForm(c);
            auto& s  = *c.s;   // the log / count baselines, taken BEFORE the fixture and the temp rows apply (a rate-limited first line must not precede them)
            s.n[0]   = static_cast<double>(Seq());
            s.n[1]   = NowMs();
            s.n[2]   = Actuation::DevBuffClaimCount(Spell(c));
            s.n[3]   = Actuation::DevBuffFiredEndCount(Spell(c));
            r.spells.push_back(Spell(c));
            r.fillMagicka = true;
            if (Cost(sp, c.follower) * a_casts > MaxPool(c.follower))
                if (const auto ab = VanillaForm(kAbMagicka)) r.spells.push_back(ab);
        }
        void Foe(FixtureRequest& r) {
            r.spawn.on = true;
            r.spawn.clearSpot = true;
            r.spawn.health = kT.foeHealth;
        }
        void Snap(Ctx& c, FixtureRequest& r) {
            c.s->b[1]      = Classes::Active() && Classes::Writable();
            r.cls.snapshot = c.s->b[1];
        }
        TempRow CastRow(RE::FormID a_spell) {
            TempRow t;
            t.cond = Vocab::kCondAlways;
            t.act  = Vocab::kActCastSelf;
            t.form = a_spell;
            return t;
        }
        TempRow AttackRow() {
            TempRow t;
            t.cond = Vocab::kCondFoeAny;
            t.act  = Vocab::kActAttack;
            return t;
        }
        const char* Ready(Ctx& c) {
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (c.seenFor < 5.0f) return "5 s in the party";
            if (!c.follower->Is3DLoaded()) return "the follower loaded";
            if (c.inCombat || !pc || pc->IsInCombat()) return "out of combat";
            if (c.follower->IsOnMount()) return "the follower on foot";
            return nullptr;
        }
        const char* NoLog() { return Config::g_enableLogging.load() ? nullptr : "bEnableLogging = 0 (the verdicts read the log lines)"; }
        const char* NoHarbinger() {
            if (!APMFBridge::Available()) return "Harbinger is absent";
            if (!APMFBridge::CastSeatsSupported() || !APMFBridge::OffenseCastClaimSupported()) return "Harbinger is too old for the cast seats";
            if (!Config::g_apmfCast.load() || Config::g_legacyCastHybrid.load() || !Config::g_equipToCast.load() || !Config::g_castSelf.load())
                return "the claim road is switched off in MFO.ini (bApmfCast, bLegacyCastHybrid, bEquipToCast, bCastSelf)";
            return nullptr;
        }

        // ── anim.summon_* ───────────────────────────────────────────────────────────────────────
        // n[4] elapsed when the body was first seen, n[5] claims then + settle, n[6] combat seconds without a claim; b[2] body seen, b[3] baseline taken.
        std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> g_summonWait;   // WORKER-ONLY
        const char* SummonPre(Ctx& c) {
            if (const char* r = Ready(c)) return r;
            const auto now = std::chrono::steady_clock::now();
            if (AnySummon(c.follower)) {   // his own (or the last test's) creature takes the summon slot: wait, bounded
                auto& at = g_summonWait[c.id];
                if (at == std::chrono::steady_clock::time_point{}) at = now;
                if (now - at < std::chrono::duration<float>(kT.summonWait)) return "his standing summon to end";
            }
            g_summonWait.erase(c.id);
            std::vector<RE::FormID> ids;
            for (const auto l : { kFlameAtronach, kFamiliar })
                if (const auto id = VanillaForm(l); id && SummonOk(RE::TESForm::LookupByID<RE::SpellItem>(id))) ids.push_back(id);
            for (const auto id : Scan().summons) ids.push_back(id);
            c.s->set[0].clear();
            if (const auto id = Affordable(c, ids)) c.s->set[0] = { id };
            return nullptr;
        }
        void SummonFix(Ctx& c, FixtureRequest& r, bool a_iaus) {
            if (!Spell(c) || NoLog() || NoHarbinger() || (a_iaus && !Config::g_iausAvailable.load())) return;
            Lend(c, r);
            Foe(r);
            r.iaus = a_iaus ? 1 : 0;
            if (a_iaus) Snap(c, r);
            else { r.rows.push_back(CastRow(Spell(c))); r.rows.push_back(AttackRow()); }
        }
        void SummonFixIaus(Ctx& c, FixtureRequest& r) { SummonFix(c, r, true); }
        void SummonFixGambit(Ctx& c, FixtureRequest& r) { SummonFix(c, r, false); }
        Step SummonStep(Ctx& c, bool a_iaus) {
            auto& s = *c.s;
            if (const char* why = NoLog()) return Step::Skip(why);
            if (const char* why = NoHarbinger()) return Step::Skip(why);
            if (a_iaus && !Config::g_iausAvailable.load()) return Step::Skip("bIausAvailable = 0");
            if (!Spell(c)) return Step::Skip(std::format("no Target Location conjuration he could pay for (magicka {:.0f})", MaxPool(c.follower)));
            if (!s.b[0]) { Begin(c); if (a_iaus) TempClass(c, "conjurer"); return Step::Continue(); }
            NoteProxy(c);
            if (const auto bad = Unanimated(c); !bad.empty()) return End(Step::Fail("cast UNANIMATED: " + bad));
            const auto claims = Claims(c);
            const int  fires  = Fires(c);
            const auto picks  = a_iaus ? Lines(Since(c), "[iaus] ", "(" + Hex(c.id) + ")", QuotedName(c).substr(1, QuotedName(c).size() - 2)) : std::vector<std::string>{};
            const auto body   = Body(c);
            s.note = Facts(c) + std::format(", body {:08X}{}", body, a_iaus ? ", IAUS lines that name it " + std::to_string(picks.size()) + ", last: " + Last(picks) : std::string{});
            if (body && !s.b[2]) { s.b[2] = true; s.n[4] = c.elapsed; }
            if (!s.b[2]) {
                if (!c.inCombat) return Step::Retry("the fight ended before the summon; " + s.note);
                if (claims == 0) s.n[6] += 0.5;
                if (s.n[6] < kT.claimWait) return Step::Continue();
                if (const auto lim = Lines(Since(c), "[summon] " + Hex(c.id), Hex(Spell(c)), "limit"); !lim.empty()) return End(Step::Skip("his summon slot is taken: " + Last(lim)));
                if (AnySummon(c.follower)) return End(Step::Skip("another creature of his holds the summon slot; " + s.note));
                if (Pool(c.follower) < Cost(SpellForm(c), c.follower)) return End(Step::Skip("his magicka never reached the cost; " + s.note));
                if (a_iaus) {
                    const auto all = Lines(Since(c), "[iaus] ", "(" + Hex(c.id) + ")");
                    const auto gen = Lines(Since(c), "[iaus-gen] ", "(" + Hex(c.id) + ")");
                    if (all.empty()) return End(Step::Retry("no IAUS decision was logged (he was never served in the fight); " + s.note));
                    return End(Step::Fail(std::format("IAUS never had it cast in {:.0f} s: last decision {} | {}", kT.claimWait, Last(all), Last(gen))));
                }
                const auto why = Lines(Since(c), "[buff] " + Hex(c.id), Hex(Spell(c)));
                return End(Step::Fail(std::format("no claim in {:.0f} s of combat: {} | last [buff]: {}", kT.claimWait, s.note, Last(why))));
            }
            const float alive = c.elapsed - static_cast<float>(s.n[4]);
            if (claims == 0) return End(Step::Info("cast outside MFO's claim (the body exists, no claim was filed: the vanilla AI cast it); " + s.note));
            if (fires > 1) return End(Step::Fail(std::format("cast {} times while the creature lives ({:.1f} s); {}", fires, alive, s.note)));
            if (alive < kT.settle) return Step::Continue();
            if (!s.b[3]) { s.b[3] = true; s.n[5] = claims; }
            if (body && claims > static_cast<std::uint32_t>(s.n[5])) return End(Step::Fail("a second claim was filed while the creature lives; " + s.note));
            if (body && alive < kT.aliveWatch) return Step::Continue();
            if (fires == 0 && !FiredLine(c)) return End(Step::Info("the claim was filed and the body exists, but no cast event named the spell: animated delivery not proven; " + s.note));
            return End(Step::Pass(std::format("ANIMATED: claim filed, caster seat fired once, body {:08X}, no second cast in {:.1f} s alive, no UNANIMATED line; {}",
                                              body, alive, s.note)));
        }
        Step SummonIaus(Ctx& c) { return SummonStep(c, true); }
        Step SummonGambit(Ctx& c) { return SummonStep(c, false); }
        Step AnyTimeout(Ctx& c) {
            if (!c.s->b[0]) return Step::Retry("never began");
            return End(Claims(c) > 0 ? Step::Fail("claimed but not completed in the window: " + c.s->note) : Step::Retry("nothing in the window: " + c.s->note));
        }

        // ── anim.fire_once ──────────────────────────────────────────────────────────────────────
        // n[4] elapsed at the first fire, b[2] first fire seen, b[3] one cast proven, n[5] claims when it was.
        const char* FireOncePre(Ctx& c) {
            if (const char* r = Ready(c)) return r;
            c.s->set[0].clear();
            if (!NoHarbinger() && APMFBridge::FireOnceSupported())
                if (const auto id = Affordable(c, Scan().fireOnce)) c.s->set[0] = { id };
            return nullptr;
        }
        void FireOnceFix(Ctx& c, FixtureRequest& r) {
            if (!Spell(c)) return;
            Lend(c, r, 2.0f);
            Foe(r);
            r.rows.push_back(CastRow(Spell(c)));
            r.rows.push_back(AttackRow());
        }
        Step FireOnceStep(Ctx& c) {
            auto& s = *c.s;
            if (const char* why = NoLog()) return Step::Skip(why);
            if (const char* why = NoHarbinger()) return Step::Skip(why);
            if (!APMFBridge::FireOnceSupported()) return Step::Skip("Harbinger does not serve fire-once (ABI 47, [CastSeats] EnableFireOnce)");
            if (!Spell(c)) return Step::Skip(std::format("no ambiguous-row duration buff a tome teaches in this load order that he could pay for ({} of the shape)", Scan().fireOnce.size()));
            if (!s.b[0]) { Begin(c); return Step::Continue(); }
            NoteProxy(c);
            if (const auto bad = Unanimated(c); !bad.empty()) return End(Step::Fail("cast UNANIMATED: " + bad));
            const int  fires = Fires(c);
            const auto filed = Lines(Since(c), "[buff] " + Hex(c.id), Hex(Spell(c)), "FIRE-ONCE");
            const bool up    = EffectUp(c.follower, SpellForm(c));
            s.note = Facts(c) + std::format(", FIRE-ONCE claim line {}, end reason Fired {}, released line {}, up {}, duration {:.0f} s", filed.empty() ? "no" : "yes",
                                            FiredEnds(c) ? "yes" : "no", FiredLine(c) ? "yes" : "no", up ? "yes" : "no", Duration(SpellForm(c)));
            const bool fired = fires > 0 || FiredLine(c);
            if (fired && !s.b[2]) { s.b[2] = true; s.n[4] = c.elapsed; }
            if (!s.b[2]) {
                if (!c.inCombat) return Step::Retry("the fight ended before the cast; " + s.note);
                if (Claims(c) == 0) s.n[6] += 0.5;
                if (s.n[6] >= kT.claimWait || c.elapsed > 60.0f) return End(Step::Fail("no fire: " + s.note + " | last [buff]: " + Last(Lines(Since(c), "[buff] " + Hex(c.id), Hex(Spell(c))))));
                return Step::Continue();
            }
            const float t = c.elapsed - static_cast<float>(s.n[4]);
            if (!s.b[3]) {
                const bool due = t >= std::min(kT.oneCastWatch, std::max(2.0f, Duration(SpellForm(c)) - 1.0f));
                if (fires > 1) return End(Step::Fail(std::format("cast {} times within {:.1f} s of the first; {}", fires, t, s.note)));
                if (!due) return Step::Continue();
                if (filed.empty()) return End(Claims(c) == 0 ? Step::Info("cast outside MFO's claim (it fired, no claim was filed: the vanilla AI cast it); " + s.note)
                                                             : Step::Fail("the claim was not filed FIRE-ONCE; " + s.note));
                if (FiredEnds(c) == 0) return End(Step::Fail("GetClaimEndReason never read Fired; " + s.note));
                if (!FiredLine(c)) return End(Step::Fail("the claim was not released on the fire; " + s.note));
                s.b[3] = true;
                s.n[5] = Claims(c);
            }
            if (Duration(SpellForm(c)) > kT.recastMax)
                return End(Step::Pass("fire-once: one cast, Fired, released (a re-cast was not waited for, the buff is long); " + s.note));
            if (Claims(c) > static_cast<std::uint32_t>(s.n[5]) && fires > 1) return End(Step::Pass("fire-once: one cast, Fired, released, and cast again after it ran out; " + s.note));
            if (!c.inCombat || t > Duration(SpellForm(c)) + 25.0f) return End(Step::Info("one cast, Fired, released; no re-cast seen before the window ended; " + s.note));
            return Step::Continue();
        }

        // ── anim.party_gap / anim.party_gap_conc ────────────────────────────────────────────────
        // The foe is set on the PLAYER. While the party fights and he has no controller, the lent buff must be HELD ([cast-hold]). He is kept
        // out with StopCombat (bounded, and never once a claim stands). Then he is brought in and the buff must go animated.
        // n[4] elapsed of the hold, n[5] pulls, n[7] elapsed of the controller; b[2] hold seen, b[3] controller after it, b[4] foe sent to him, n[6] claims at the hold line.
        const char* GapPre(Ctx& c) {
            if (const char* r = Ready(c)) return r;
            c.s->set[0].clear();
            std::vector<RE::FormID> ids;
            for (const auto l : { kOakflesh, kCandlelight })
                if (const auto id = VanillaForm(l)) ids.push_back(id);
            if (const auto id = Affordable(c, ids)) c.s->set[0] = { id };
            return nullptr;
        }
        const char* GapConcPre(Ctx& c) {
            if (const char* r = Ready(c)) return r;
            c.s->set[0].clear();
            // The ward needs a foe that gives it a reason (a spell-casting one): no resolvable caster foe = nothing lent = SKIP with the reason.
            const auto foe = VanillaForm(kCasterFoe);
            if (!foe || !RE::TESForm::LookupByID<RE::TESNPC>(foe)) return nullptr;
            if (const auto id = VanillaForm(kWardLesser)) c.s->set[0] = { id };
            return nullptr;
        }
        void GapFix(Ctx& c, FixtureRequest& r) {
            if (!Spell(c) || NoLog() || NoHarbinger()) return;
            Lend(c, r, 2.0f);
            Foe(r);
            r.spawn.onPlayer = true;
            r.rows.push_back(CastRow(Spell(c)));
        }
        void GapConcFix(Ctx& c, FixtureRequest& r) {
            GapFix(c, r);
            if (r.spawn.on) r.spawn.baseLocal = kCasterFoe;   // the ward's foe: a spell-caster, not the default mudcrab
        }
        Step GapStep(Ctx& c) {
            auto& s = *c.s;
            if (const char* why = NoLog()) return Step::Skip(why);
            if (const char* why = NoHarbinger()) return Step::Skip(why);
            if (!Spell(c)) return Step::Skip("no buff to lend (Oakflesh / Candlelight / Lesser Ward): not in the load order, already on him, or too dear (the ward also needs the spell-casting bandit mage of Skyrim.esm as its foe)");
            if (!s.b[0]) { Begin(c); return Step::Continue(); }
            NoteProxy(c);
            if (const auto bad = Unanimated(c); !bad.empty()) return End(Step::Fail("cast UNANIMATED: " + bad));
            auto*      pc     = RE::PlayerCharacter::GetSingleton();
            const bool ctrl   = c.follower->GetActorRuntimeData().combatController != nullptr;
            const auto held   = Lines(Since(c), "[cast-hold] " + Hex(c.id), Hex(Spell(c)));
            const auto claims = Claims(c);
            const bool up     = EffectUp(c.follower, SpellForm(c));
            s.note = Facts(c) + std::format(", own controller {}, kept out {:.0f}x, hold lines {}, effect up {} | {}", ctrl ? "yes" : "no", s.n[5], held.size(), up ? "yes" : "no", Last(held));
            if (!held.empty() && !s.b[2]) { s.b[2] = true; s.n[4] = c.elapsed; s.n[6] = claims; }   // n[6] claims at the hold line: PASS needs a newer one
            if (!s.b[2]) {
                if (claims > 0) return End(Step::Retry("he joined the fight and claimed before a gap lap was seen; " + s.note));
                if (!ctrl && pc && !pc->IsInCombat() && c.elapsed > 8.0f) return End(Step::Retry("the party fight did not start; " + s.note));
                if (c.elapsed > kT.gapWait) return End(Step::Retry("no gap lap was seen; " + s.note));
                if (ctrl && s.n[5] < kT.gapPulls) {
                    s.n[5] += 1;
                    MainThread::Post([id = c.id]() {
                        if (auto* a = RE::TESForm::LookupByID<RE::Actor>(id); a && !a->IsDead()) a->StopCombat();
                    });
                }
                return Step::Continue();
            }
            if (!ctrl && !s.b[4] && c.elapsed - static_cast<float>(s.n[4]) > 2.0f && c.hostile) {   // he stays out on his own: bring him in
                s.b[4] = true;
                PostEngage(c.hostile->GetFormID(), c.id);
            }
            if (ctrl && !s.b[3]) { s.b[3] = true; s.n[7] = c.elapsed; }
            if (claims > static_cast<std::uint32_t>(s.n[6]) && s.b[3] && (Fires(c) > 0 || up || FiredLine(c)))
                return End(Step::Pass("held in the gap, then ANIMATED with his own controller, no UNANIMATED line; " + s.note));
            if (c.elapsed - static_cast<float>(s.b[3] ? s.n[7] : s.n[4]) < kT.animWait) return Step::Continue();
            if (!s.b[3]) return End(Step::Info("held in the gap, nothing unanimated; he never got a controller of his own, so the animated half is not judged; " + s.note));
            return End(Step::Fail(std::format("held in the gap, but not cast {:.0f} s after his controller appeared; {} | last [buff]: {}", kT.animWait, s.note,
                                              Last(Lines(Since(c), "[buff] " + Hex(c.id), Hex(Spell(c)))))));
        }

        // ── anim.blocked_blast ──────────────────────────────────────────────────────────────────
        // Since M4 only the HAZARD arm stays blocked (Prune::IsSelfHazardBlock, Drop::SelfBlast: Blizzard, the damage circles); the area arm (Frost Nova, Fire Storm) is offered
        // and is anim.self_blast's. The spell is picked at runtime from the taught spells whose static drop is SelfBlast (Scan().blasts), never by name.
        // n[4] IAUS laps seen, n[5] the last drop.
        const char* BlastPre(Ctx& c) {
            if (const char* r = Ready(c)) return r;
            c.s->set[0].clear();
            if (const auto id = Affordable(c, Scan().blasts)) c.s->set[0] = { id };
            else if (!Scan().blasts.empty()) c.s->set[0] = { Scan().blasts.front() };
            return nullptr;
        }
        void BlastFix(Ctx& c, FixtureRequest& r) {
            if (!Spell(c) || NoLog() || !Config::g_iausAvailable.load()) return;
            Lend(c, r);
            Foe(r);
            Snap(c, r);
            r.iaus = 1;
        }
        Step BlastStep(Ctx& c) {
            auto& s = *c.s;
            if (const char* why = NoLog()) return Step::Skip(why);
            if (!Config::g_iausAvailable.load()) return Step::Skip("bIausAvailable = 0");
            if (!Spell(c)) return Step::Skip("no self hazard spell (a spawned hostile hazard, Prune::IsSelfHazardBlock: Blizzard, a damage circle) is taught by a tome in this load order");
            if (!s.b[0]) { Begin(c); TempClass(c, "evoker"); return Step::Continue(); }
            const char* why  = nullptr;
            auto        drop = Iaus::Prune::Drop::Keep;
            const bool  weighs = Iaus::SpellBook::WouldWeigh(SpellForm(c), Iaus::ClassGate{}, &why, &drop);
            const auto  name = QuotedName(c).substr(1, QuotedName(c).size() - 2);
            Iaus::Readout ro;
            double        age = 1.0e9;
            if (Iaus::Engine::ReadReadout(c.id, ro, &age) && age < 0.75 && APMFBridge::InCombat(c.follower)) s.n[4] += 1;
            const auto named = Lines(Since(c), "[iaus] ", "(" + Hex(c.id) + ")", name);
            const bool affordable = Cost(SpellForm(c), c.follower) <= MaxPool(c.follower);
            s.note = std::format("{} ({:08X}): IAUS samples {:.0f}, named in a decision {}, fired {}, Teach page reason '{}', affordable {}", QuotedName(c), Spell(c), s.n[4],
                                 named.size(), Fires(c), Iaus::Prune::DropName(drop), affordable ? "yes" : "no");
            if (Fires(c) > 0) return End(Step::Fail("the blocked blast was CAST; " + s.note));
            if (weighs || drop != Iaus::Prune::Drop::SelfBlast) return End(Step::Fail("the self hazard spell is not blocked (Prune::IsSelfHazardBlock); " + s.note));
            if (!named.empty()) return End(Step::Fail("IAUS weighed it: " + Last(named) + "; " + s.note));
            if (s.n[4] >= kT.blastLaps) return End(affordable ? Step::Pass("never offered, never picked; " + s.note) : Step::Info("never offered (but he could not pay for it); " + s.note));
            if (!c.inCombat) return Step::Retry("the fight ended first; " + s.note);
            return Step::Continue();
        }
        Step BlastTimeout(Ctx& c) { return Step::Retry("too few IAUS laps in the window; " + c.s->note); }


        // ── anim.self_blast (M4) ────────────────────────────────────────────────────────────────
        // A lent Self hostile-area blast (picked at runtime by the shared readers, Scan().areaBlasts: the smallest guard first), a foe placed INSIDE its radius, and nobody
        // friendly within the guard. LEG 1: the claim (the [buff] SELF BLAST line), ONE animated cast per claim, the foe hit, no UNANIMATED. LEG 2: once someone stands in the PARTY PAD ring
        // (past the blast's reach, inside the guard's pad), NO cast while inside and no standing claim afterwards. LEG 3: once clear again, a cast while the foe remains.
        // SAFETY: nothing here moves or hurts the player. Leg 1 starts only with the player and every party member beyond the pad; leg 2 is judged only while the
        // nearest friend is OUTSIDE the blast's own reach (guard units + 96), so a failed guard still cannot reach him. A leg nobody stands in is SKIPPED, never forced.
        // Per run state (WORKER-ONLY), keyed by the follower; cleared by ClearAnimState and at Begin.
        struct SelfBlastRun {
            bool   fired = false, leg1 = false, ring = false, leg2 = false, clearSeen = false;
            float  firedAt = 0, clearAt = 0, ringAt = 0, clearSecs = 0, lastElapsed = 0, foeHp = 0;
            int    firesAtClear = 0, firesGrace = 0;
            bool   graceTaken = false;
            std::string leg1Note, leg2Note;
        };
        std::unordered_map<RE::FormID, SelfBlastRun>                           g_selfBlast;   // WORKER-ONLY
        std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point>  g_selfBlastWait;   // WORKER-ONLY: since when the party stood too close
        constexpr float kBlastReachPad  = 96.0f;    // leg 2 only counts a friend this far past the blast's own reach
        constexpr float kBlastClearPad  = 64.0f;    // leg 1 / 3 "clear": past the pad by this much (the census margin has hysteresis)
        constexpr float kBlastGiveUpSec = 150.0f;   // leg 1 never started because the party never stood clear: SKIP
        // The nearest friend (player or another party member): his distance from the follower, or a huge number. WORKER read.
        float NearestFriend(Ctx& c) {
            float best = 1.0e9f;
            const auto me = c.follower->GetPosition();
            if (auto* pc = RE::PlayerCharacter::GetSingleton()) best = std::min(best, pc->GetPosition().GetDistance(me));
            if (const auto snap = Followers::ActiveSnapshot())
                for (const auto id : *snap) {
                    if (id == c.id) continue;
                    auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
                    if (a && !a->IsDead() && a->Is3DLoaded()) best = std::min(best, a->GetPosition().GetDistance(me));
                }
            return best;
        }
        const Iaus::SpellEntry* BlastEntry(const std::shared_ptr<const Iaus::Book>& a_book, RE::FormID a_spell) {
            if (a_book) for (const auto& e : a_book->entries) if (e.form == a_spell) return &e;
            return nullptr;
        }
        const char* SelfBlastPre(Ctx& c) {
            if (const char* r = Ready(c)) return r;
            auto& s = *c.s;
            s.set[0].clear();
            s.note.clear();
            const auto& sc = Scan();
            if (sc.areaBlasts.empty()) {
                s.note = sc.unservedWhy ? std::string(sc.unservedWhy) : std::string("no self hostile area blast a tome teaches (and IAUS offers) in this load order");
                return nullptr;   // Step SKIPs with it
            }
            RE::FormID pick = Affordable(c, sc.areaBlasts);
            if (!pick) pick = sc.areaBlasts.front();
            s.set[0] = { pick };
            const auto& rad = sc.radii.at(pick);
            s.n[4] = rad.second;   // foe units (the foe is placed half that far)
            s.n[5] = rad.first;    // guard units, from the record (the book's own number is read in the run)
            // The party stands clear: past the guard + the ally pad + a margin. The follower follows the player, so this waits for the player to walk off (bounded).
            const float need = static_cast<float>(rad.first) + Iaus::Estimate::kFireBodyPad + Iaus::kAreaGuard.selfBlastAllyMargin + Iaus::kAreaGuard.safetyMargin;
            const float near = NearestFriend(c);
            if (near > need) { g_selfBlastWait.erase(c.id); return nullptr; }
            const auto now = std::chrono::steady_clock::now();
            auto&      at  = g_selfBlastWait[c.id];
            if (at == std::chrono::steady_clock::time_point{}) at = now;
            if (now - at >= std::chrono::duration<float>(kBlastGiveUpSec)) {
                s.set[0].clear();
                s.note = std::format("the player and the party never stood more than {:.0f} units from him in {:.0f} s (the blast's guard + party pad), so the claim could not be judged", need, kBlastGiveUpSec);
                return nullptr;
            }
            static char buf[200];
            std::snprintf(buf, sizeof buf, "the player and the party more than %.0f units from him (walk away; his blast's party pad)", need);
            return buf;
        }
        void SelfBlastFix(Ctx& c, FixtureRequest& r) {
            if (!Spell(c) || NoLog() || NoHarbinger() || !Config::g_iausAvailable.load()) return;
            Lend(c, r, 3.0f);
            Foe(r);
            r.spawn.distance = std::clamp(static_cast<float>(c.s->n[4]) * 0.5f, 96.0f, 450.0f);   // INSIDE the hostile effect's radius
            Snap(c, r);
            r.iaus = 1;
        }
        // The foe was hit: the blast's effect on him, or his health below what it was at the cast.
        bool FoeHit(Ctx& c, float a_hpAtFire) {
            if (!c.hostile) return false;
            if (EffectUp(c.hostile, SpellForm(c))) return true;
            auto* avo = c.hostile->AsActorValueOwner();
            return avo && avo->GetActorValue(RE::ActorValue::kHealth) < a_hpAtFire - 0.5f;
        }
        float FoeHealth(Ctx& c) {
            auto* avo = c.hostile ? c.hostile->AsActorValueOwner() : nullptr;
            return avo ? avo->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
        }
        Step SelfBlastStep(Ctx& c) {
            auto& s = *c.s;
            if (const char* why = NoLog()) return Step::Skip(why);
            if (!Config::g_iausAvailable.load()) return Step::Skip("bIausAvailable = 0");
            if (const char* why = NoHarbinger()) return Step::Skip(why);
            if (!Spell(c)) return Step::Skip(s.note.empty() ? "no self hostile area blast to lend" : s.note);
            if (!s.b[0]) { Begin(c); TempClass(c, "evoker"); g_selfBlast[c.id] = {}; return Step::Continue(); }
            auto& g = g_selfBlast[c.id];
            NoteProxy(c);
            const float dt = std::max(0.0f, c.elapsed - g.lastElapsed);
            g.lastElapsed  = c.elapsed;
            const auto book = Iaus::SpellBook::Read(c.follower);
            const auto* e   = BlastEntry(book, Spell(c));
            if (!e) return Step::Continue();   // the book refreshes within ~5 s of the lend
            const float guard = e->areaUnits, reach = guard + kBlastReachPad, pad = guard + Iaus::AreaAllyPad(*e);
            const float near  = NearestFriend(c);
            const bool  clear = near > pad + kBlastClearPad;
            const auto  facts = std::format("{} guard {:.0f}u, foe radius {:.0f}u, party pad edge {:.0f}u, nearest friend {:.0f}u", Facts(c), guard, e->FoeUnits(), pad, near);
            s.note = facts;
            const auto claimLine = Lines(Since(c), "[buff] " + Hex(c.id), Hex(Spell(c)), "SELF BLAST");
            if (const auto un = Unanimated(c); !un.empty()) return End(Step::Fail("UNANIMATED: " + un + "; " + facts));
            // ── leg 1 ──
            if (!g.fired) {
                if (Fires(c) > 0) {
                    g.fired = true; g.firedAt = c.elapsed; g.foeHp = FoeHealth(c);
                    if (claimLine.empty()) return End(Step::Fail("he cast it without a SELF BLAST claim ([buff] line): " + facts));
                    return Step::Continue();
                }
                if (!c.inCombat) return Step::Retry("the fight ended first; " + facts);
                if (clear && c.hostile) g.clearSecs += dt;
                if (g.clearSecs >= kT.claimWait)
                    return End(Step::Fail(std::format("no cast in {:.0f} s of a foe inside his radius with nobody within the pad; last [buff]: {}; {}", kT.claimWait,
                                                      Last(Lines(Since(c), "[buff] " + Hex(c.id), Hex(Spell(c)))), facts)));
                return Step::Continue();
            }
            if (!g.leg1) {
                if (c.elapsed - g.firedAt < kT.settle) return Step::Continue();
                if (claimLine.empty()) return End(Step::Fail("cast but no SELF BLAST claim line: " + facts));
                if (Fires(c) > static_cast<int>(Claims(c))) return End(Step::Fail(std::format("{} cast(s) for {} claim(s): more than one cast per claim; {}", Fires(c), Claims(c), facts)));
                if (c.hostile && !FoeHit(c, g.foeHp)) return End(Step::Fail("the foe inside his radius was not hit (no effect on him, his health unchanged); " + facts));
                g.leg1 = true;
                g.leg1Note = std::format("leg 1 PASS: claim line, {} cast(s) for {} claim(s), foe {}, no UNANIMATED", Fires(c), Claims(c), c.hostile ? "hit" : "gone before the read");
                return Step::Continue();
            }
            // ── leg 2: somebody in the ring (past the blast's reach, inside the party pad) ──
            if (!g.leg2) {
                if (!c.inCombat || !c.hostile) return End(Step::Pass(g.leg1Note + "; leg 2 SKIP: the fight ended before anyone stood in the pad; " + facts));
                const bool inRing = near > reach && near <= pad;
                if (!inRing) { g.ring = false; g.graceTaken = false; return Step::Continue(); }
                if (!g.ring) { g.ring = true; g.ringAt = c.elapsed; g.graceTaken = false; return Step::Continue(); }
                const float dwell = c.elapsed - g.ringAt;
                if (!g.graceTaken && dwell >= 2.0f) { g.graceTaken = true; g.firesGrace = Fires(c); return Step::Continue(); }   // a charge already in flight is the engine's, not MFO's, to cut
                if (g.graceTaken && Fires(c) > g.firesGrace)
                    return End(Step::Fail(std::format("he cast while a friend stood {:.0f}u away, inside the pad (edge {:.0f}u); {}", near, pad, facts)));
                if (dwell >= 8.0f) {
                    if (Actuation::StandingSelfBlast(c.id)) return End(Step::Fail("the blast claim still stands 8 s after a friend came inside the pad (not released); " + facts));
                    g.leg2 = true;
                    g.leg2Note = std::format("leg 2 PASS: no cast in {:.0f} s with a friend {:.0f}u away inside the pad, no claim left standing; last guard line: {}", dwell, near,
                                             Last(Lines(Since(c), "[cast-guard] " + Hex(c.id), "self blast party hold")));
                }
                return Step::Continue();
            }
            // ── leg 3: clear again, the foe remains: he casts ──
            if (!c.inCombat || !c.hostile) return End(Step::Pass(g.leg1Note + "; " + g.leg2Note + "; leg 3 not judged: the fight ended"));
            if (!clear) { g.clearSeen = false; return Step::Continue(); }
            if (!g.clearSeen) { g.clearSeen = true; g.clearAt = c.elapsed; g.firesAtClear = Fires(c); return Step::Continue(); }
            if (Fires(c) > g.firesAtClear) return End(Step::Pass(g.leg1Note + "; " + g.leg2Note + "; leg 3 PASS: cast once the pad was clear; " + facts));
            if (c.elapsed - g.clearAt >= 40.0f)
                return End(Step::Fail("no cast 40 s after the party stood clear of the pad again with the foe still inside his radius; " + g.leg2Note + "; " + facts));
            return Step::Continue();
        }
        Step SelfBlastTimeout(Ctx& c) {
            const auto it = g_selfBlast.find(c.id);
            if (it == g_selfBlast.end() || !it->second.leg1) return Step::Retry("leg 1 did not finish in the window; " + c.s->note);
            const auto& g = it->second;
            if (!g.leg2) return End(Step::Pass(g.leg1Note + "; leg 2 SKIP: nobody stood between the blast's reach and the edge of the party pad while the foe lived (walk to that ring beside him to run it); " + c.s->note));
            return End(Step::Pass(g.leg1Note + "; " + g.leg2Note + "; leg 3 not judged: the party never stood clear again; " + c.s->note));
        }

        // ── anim.carrier_pairs ──────────────────────────────────────────────────────────────────
        // For Harbinger's [Probe] bCarrierProbe P2 (double-proxy-plan 2.3 / 8: "two spells of one shape on different caster types"): a pair picked at
        // runtime by the shape readers (Scan().pairs, never by name), both lent, each on its own Always cast-self row with a cooldown so the rows take
        // turns, a spawned fight. PASS = both cast through their own claims with no UNANIMATED line; the start-tag comparison itself is the Harbinger
        // log's ([carrier P2] start ... caster type ... start tag ...), named in the line.
        // set[0] = { A, B }; n[2] claims of A at start (Lend), n[4] claims of B at start, n[5] combat seconds; s.note starts as the pair's shape.
        int FiresOf(Ctx& c, RE::FormID a_spell) {
            std::lock_guard lk(g_fireMx);
            int n = 0;
            for (const auto& f : g_fires) if (f.caster == c.id && f.ms >= c.s->n[1] && f.spell == a_spell) ++n;
            return n;
        }
        std::string NameOf(RE::FormID a_id) {
            auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(a_id);
            return sp && sp->GetName() && *sp->GetName() ? sp->GetName() : "?";
        }
        std::string UnanimatedOf(Ctx& c, RE::FormID a_spell) {
            const auto v = Lines(Since(c), "[cast] ", Hex(c.id) + ": UNANIMATED", "'" + NameOf(a_spell) + "'");
            return v.empty() ? std::string{} : v.back().substr(0, 260);
        }
        // Per run state (WORKER-ONLY), keyed by the follower; cleared by ClearAnimState.
        struct PairRun { float perm = 0, lend = 0, need = 0, costA = 0, costB = 0, durA = 0, durB = 0, tactical = 0; };
        std::unordered_map<RE::FormID, PairRun> g_pairRun;
        float TacticalDuration() {   // the GMST an item's category is cut at (a Script item lasting at least this lands in list 4)
            auto* gsc = RE::GameSettingCollection::GetSingleton();
            auto* set = gsc ? gsc->GetSetting("fCombatMagicTacticalDuration") : nullptr;
            return set ? set->GetFloat() : 0.0f;
        }
        // The magicka a pair needs: both costs + the margin; the lend is what his pool lacks.
        void PairNeed(RE::Actor* a_f, RE::SpellItem* a, RE::SpellItem* b, float& a_need, float& a_lend) {
            const float sum = Cost(a, a_f) + Cost(b, a_f);
            a_need = sum + std::max(kT.lendMarginMin, sum * kT.lendMarginPct);
            a_lend = LendFor(a_f, a_need, std::max(Cost(a, a_f), Cost(b, a_f)));
        }
        const char* PairsPre(Ctx& c) {
            if (const char* r = Ready(c)) return r;
            auto& s = *c.s;
            s.set[0].clear();
            s.note.clear();
            const auto& sc = Scan();
            if (sc.pairGroups.empty()) { s.note = "no two self buffs a tome teaches share one start shape on different caster types in this load order"; return nullptr; }
            struct Cand { int noScript, shortScript; float cost; RE::FormID a, b; std::string key; Actuation::EngineRow ra, rb; };
            std::vector<Cand> cands;
            std::vector<std::string> passed;   // the candidates passed over, with why
            std::size_t passedN = 0;
            const float tactical = TacticalDuration();
            const auto  pass = [&](RE::SpellItem* sp, Actuation::EngineRow row, const char* why) {
                ++passedN;
                if (passed.size() < 8)
                    passed.push_back(std::format("'{}' {:08X} {} cost {:.0f}: {}", NameOf(sp->GetFormID()), sp->GetFormID(), Actuation::EngineRowName(row), Cost(sp, c.follower), why));
            };
            for (const auto& g : sc.pairGroups) {
                const auto script = g.rows.find(Actuation::EngineRow::Script);
                // a Script group pairs each Script member with a member of another row; a group without one pairs the members of any two rows
                for (auto x = g.rows.begin(); x != g.rows.end(); ++x) {
                    if (g.script && x != script) continue;
                    for (auto y = g.rows.begin(); y != g.rows.end(); ++y) {
                        if (y == x || (!g.script && y->first < x->first)) continue;
                        for (const auto& [dx, ia] : x->second) {
                            auto* a = RE::TESForm::LookupByID<RE::SpellItem>(ia);
                            if (!a) continue;
                            if (EffectUp(c.follower, a)) { pass(a, x->first, "up (already on him)"); continue; }
                            for (const auto& [dy, ib] : y->second) {
                                auto* b = RE::TESForm::LookupByID<RE::SpellItem>(ib);
                                if (!b) continue;
                                if (EffectUp(c.follower, b)) { pass(b, y->first, "up (already on him)"); continue; }
                                float need = 0, lend = 0;
                                PairNeed(c.follower, a, b, need, lend);
                                if (lend > kT.lendMax) { pass(b, y->first, std::format("pair with '{}' needs a lend of {:.0f}, over the {:.0f} cap", NameOf(ia), lend, kT.lendMax).c_str()); continue; }
                                cands.push_back({ g.script ? 0 : 1, g.script && !(dx >= tactical) ? 1 : 0, Cost(a, c.follower) + Cost(b, c.follower), ia, ib, g.key, x->first, y->first });
                            }
                        }
                    }
                }
            }
            if (cands.empty()) {
                std::string list;
                for (const auto& p : passed) list += (list.empty() ? "" : "; ") + p;
                s.note = std::format("{} group(s) of one start shape, no pair he could take ({} candidate(s) passed over{}{})", sc.pairGroups.size(), passedN,
                                     list.empty() ? "" : ": ", list);
                return nullptr;
            }
            std::sort(cands.begin(), cands.end(), [](const Cand& x, const Cand& y) {
                return std::tie(x.noScript, x.shortScript, x.cost, x.a, x.b) < std::tie(y.noScript, y.shortScript, y.cost, y.a, y.b);
            });
            const auto& k  = cands.front();
            auto*       a  = RE::TESForm::LookupByID<RE::SpellItem>(k.a);
            auto*       b  = RE::TESForm::LookupByID<RE::SpellItem>(k.b);
            auto&       pr = g_pairRun[c.id];
            pr = {};
            pr.tactical = tactical;
            pr.costA = Cost(a, c.follower);
            pr.costB = Cost(b, c.follower);
            pr.durA  = Duration(a);
            pr.durB  = Duration(b);
            PairNeed(c.follower, a, b, pr.need, pr.lend);
            pr.perm = PermanentMagicka(c.follower);
            s.set[0] = { k.a, k.b };
            s.note   = std::format("{}: {} vs {}", k.key, Actuation::EngineRowName(k.ra), Actuation::EngineRowName(k.rb));
            return nullptr;
        }
        void PairsFix(Ctx& c, FixtureRequest& r) {
            auto& s = *c.s;
            if (s.set[0].size() < 2 || NoLog() || NoHarbinger()) return;
            const RE::FormID a = s.set[0][0], b = s.set[0][1];
            auto* sa = RE::TESForm::LookupByID<RE::SpellItem>(a);
            auto* sb = RE::TESForm::LookupByID<RE::SpellItem>(b);
            if (!sa || !sb) { s.set[0].clear(); s.note = "a pair member no longer resolves"; return; }
            auto& pr = g_pairRun[c.id];   // re-sized here with his pool as it is now (the lend is exact, like RitualFix)
            PairNeed(c.follower, sa, sb, pr.need, pr.lend);
            pr.perm = PermanentMagicka(c.follower);
            if (pr.lend > kT.lendMax) {
                s.set[0].clear();
                s.note = std::format("the pair '{}' + '{}' needs a magicka lend of {:.0f}, over the {:.0f} cap", NameOf(a), NameOf(b), pr.lend, kT.lendMax);
                return;
            }
            s.n[0] = static_cast<double>(Seq());   // the baselines, as Lend() takes them
            s.n[1] = NowMs();
            s.n[2] = Actuation::DevBuffClaimCount(a);
            s.n[3] = Actuation::DevBuffFiredEndCount(a);
            s.n[4] = Actuation::DevBuffClaimCount(b);
            r.spells.push_back(a);
            r.spells.push_back(b);
            r.fillMagicka = true;
            r.magickaLend = pr.lend;
            Foe(r);
            for (const RE::FormID id : { a, b }) {
                TempRow t = CastRow(id);
                t.cooldownTenths = static_cast<std::uint16_t>(kT.pairCooldown * 10.0f);
                r.rows.push_back(t);
            }
            r.rows.push_back(AttackRow());
        }
        Step PairsStep(Ctx& c) {
            auto& s = *c.s;
            if (const char* why = NoLog()) return Step::Skip(why);
            if (const char* why = NoHarbinger()) return Step::Skip(why);
            if (s.set[0].size() < 2) return Step::Skip(s.note.empty() ? "no carrier pair to lend" : s.note);
            if (!s.b[0]) {
                Begin(c);
                s.n[5] = 0;   // combat seconds
                s.n[6] = 0;   // elapsed when both had cast
                const auto& pr = g_pairRun[c.id];
                s.note = std::format("pair {} | A {:08X} cost {:.0f} dur {:.0f} s, B {:08X} cost {:.0f} dur {:.0f} s, magicka lend +{:.0f} (permanent; need {:.0f}, permanent magicka before {:.0f}), tactical {:.0f} s",
                                     s.note, s.set[0][0], pr.costA, pr.durA, s.set[0][1], pr.costB, pr.durB, pr.lend, pr.need, pr.perm, pr.tactical);
                return Step::Continue();
            }
            const RE::FormID a = s.set[0][0], b = s.set[0][1];
            const auto       ca = Actuation::DevBuffClaimCount(a) - static_cast<std::uint32_t>(s.n[2]);
            const auto       cb = Actuation::DevBuffClaimCount(b) - static_cast<std::uint32_t>(s.n[4]);
            const int        fa = FiresOf(c, a), fb = FiresOf(c, b);
            auto*            sa = RE::TESForm::LookupByID<RE::SpellItem>(a);
            auto*            sb = RE::TESForm::LookupByID<RE::SpellItem>(b);
            const auto       row = [](RE::SpellItem* sp) { return sp ? Actuation::EngineRowName(CasterRow(Actuation::ClassifyArchetype(sp))) : "?"; };
            const std::string shape = s.note.substr(0, s.note.find(" | "));
            const auto&       pr    = g_pairRun[c.id];
            s.note = std::format("{} | A '{}' ({:08X}, caster {}, cost {:.0f}, dur {:.0f} s): claims {}, cast {}; B '{}' ({:08X}, caster {}, cost {:.0f}, dur {:.0f} s): claims {}, "
                                 "cast {}; magicka lend +{:.0f} (permanent, permanent magicka before {:.0f}), pool {:.0f}; compare the two [carrier P2] start lines (Harbinger log, [Probe] bCarrierProbe=1)",
                                 shape, NameOf(a), a, row(sa), pr.costA, pr.durA, ca, fa, NameOf(b), b, row(sb), pr.costB, pr.durB, cb, fb, pr.lend, pr.perm, Pool(c.follower));
            for (const RE::FormID id : { a, b })
                if (const auto bad = UnanimatedOf(c, id); !bad.empty()) return End(Step::Fail("cast UNANIMATED: " + bad + "; " + s.note));
            if (c.inCombat) s.n[5] += 0.5;
            if (fa > 0 && fb > 0) {
                if (s.n[6] == 0) s.n[6] = c.elapsed;
                if (c.elapsed - static_cast<float>(s.n[6]) < kT.settle) return Step::Continue();
                if (ca == 0 || cb == 0)
                    return End(Step::Info("both cast, but not both through MFO's claim (the vanilla AI cast one): the caster type is not the claim's; " + s.note));
                return End(Step::Pass("both spells of the shape cast through their own claims, animated, no UNANIMATED line; " + s.note));
            }
            if (!c.inCombat) return Step::Retry("the fight ended before both were cast; " + s.note);
            if (s.n[5] >= kT.pairWait)
                return End(Step::Fail(std::format("not both cast in {:.0f} s of combat; {} | last [buff]: {}", kT.pairWait, s.note,
                                                  Last(Lines(Since(c), "[buff] " + Hex(c.id), Hex(fa == 0 ? a : b))))));
            return Step::Continue();
        }

        // ── anim.ritual_dual ────────────────────────────────────────────────────────────────────
        // For Harbinger's P3 (the AI's dual road under a claim): a both-hands ritual a tome teaches (Scan().rituals: picked by the shape readers, the
        // claim road serving it, a self area blast left to anim.self_blast), lent with a MAGICKA LEND sized from his own cost of it x the dual cost
        // multiplier (GMST fMagicDualCastingCostMult) + a margin, a TEMPORARY modifier (FixtureRequest::magickaLend: EngineOps on the main thread, in
        // the ledger, taken back at the end and swept on load). The spell's cost is never changed: the item the probe measures stays the engine's.
        // INFO, never PASS / FAIL: "dual road entered k times in N s" = rising edges of his LEFT caster's dual bit (the dual start runs the left caster),
        // sampled every 0.5 s, with how often both hands held it, the casts and the claims. The AI's dual chance is random (0.33 x its cast chance).
        // Per run state (WORKER-ONLY), keyed by the follower; cleared by ClearAnimState and at Begin.
        struct RitualRun {
            float combatSecs = 0, lastElapsed = 0, lend = 0, need = 0, mult = 0;
            int   dualEntries = 0, bothEntries = 0, samples = 0;
            bool  lastDual = false, lastBoth = false;
        };
        std::unordered_map<RE::FormID, RitualRun> g_ritual;   // WORKER-ONLY
        float DualCostMult() {
            auto* gsc = RE::GameSettingCollection::GetSingleton();
            auto* set = gsc ? gsc->GetSetting("fMagicDualCastingCostMult") : nullptr;
            return set ? set->GetFloat() : 0.0f;
        }
        // The minimum-skill test of the engine's add-item, from form data, the same read as Harbinger's SkillGateRefuses (per effect, an effect with no
        // associated skill is skipped): empty when he passes, else "AV n need x has y".
        std::string SkillGate(RE::Actor* a_f, RE::SpellItem* sp) {
            auto* avo = a_f ? a_f->AsActorValueOwner() : nullptr;
            if (!avo || !sp) return {};
            for (const auto* eff : sp->effects) {
                if (!eff || !eff->baseEffect) continue;
                const auto av = eff->baseEffect->data.associatedSkill;
                if (av == RE::ActorValue::kNone) continue;
                const float have = avo->GetActorValue(av);
                const auto  need = eff->baseEffect->data.minimumSkill;
                if (have >= static_cast<float>(need)) continue;
                return std::format("AV {} need {} has {:.0f}", static_cast<int>(av), need, have);
            }
            return {};
        }
        // The engine builds a combat item only when his PERMANENT magicka (base + permanent modifier) >= the spell's cost (12-01 disasm); logged at the pick.
        void LogPick(Ctx& c, RE::SpellItem* sp, const char* a_why) {
            spdlog::info("[anim] ritual pick {:08X} '{}' ({}): cost {:.0f} vs permanent magicka {:.0f} (the lend is a permanent modifier, added before the fight)",
                         sp->GetFormID(), sp->GetName() ? sp->GetName() : "?", a_why, Cost(sp, c.follower), PermanentMagicka(c.follower));
        }
        const char* RitualPre(Ctx& c) {
            if (const char* r = Ready(c)) return r;
            auto& s = *c.s;
            s.set[0].clear();
            s.note.clear();
            const auto& sc = Scan();
            // A ritual he meets the skill for first: the add-item test refuses a spell whose effect needs more skill than he has (every vanilla ritual is a
            // master spell), which would leave no combat item and make the dual road unreachable. Only when none is clean is the first one taken, and said.
            RE::FormID gated = 0;
            for (const auto id : sc.rituals) {
                auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(id);
                if (!sp || EffectUp(c.follower, sp) || (Actuation::IsSummonSpell(sp) && AnySummon(c.follower))) continue;
                if (!SkillGate(c.follower, sp).empty()) { if (!gated) gated = id; continue; }
                s.set[0] = { id };
                LogPick(c, sp, "skill clean");
                return nullptr;
            }
            if (gated) { s.set[0] = { gated }; LogPick(c, RE::TESForm::LookupByID<RE::SpellItem>(gated), "skill-gated, none clean"); return nullptr; }
            s.note = sc.rituals.empty() ? "no both-hands spell a tome teaches that the claim road serves in this load order"
                                        : "every both-hands spell is already on him (or his summon slot is taken)";
            return nullptr;
        }
        void RitualFix(Ctx& c, FixtureRequest& r) {
            auto& s = *c.s;
            auto* sp = SpellForm(c);
            if (!sp || NoLog() || NoHarbinger()) return;
            auto& g = g_ritual[c.id];
            g = {};
            g.mult = DualCostMult();
            if (!(g.mult > 0.0f)) {
                s.set[0].clear();
                s.note = "the GMST fMagicDualCastingCostMult does not read, so the lend cannot be sized";
                return;
            }
            const float dual = Cost(sp, c.follower) * g.mult;
            g.need = dual + std::max(kT.lendMarginMin, dual * kT.lendMarginPct);
            g.lend = LendFor(c.follower, g.need, dual);
            if (g.lend > kT.lendMax) {
                s.set[0].clear();
                s.note = std::format("'{}' costs him {:.0f} dual ({:.0f} x {:.2f}); a lend of {:.0f} is over the {:.0f} cap", sp->GetName() ? sp->GetName() : "?", dual,
                                     Cost(sp, c.follower), g.mult, g.lend, kT.lendMax);
                return;
            }
            s.n[0] = static_cast<double>(Seq());   // the baselines, as Lend() takes them
            s.n[1] = NowMs();
            s.n[2] = Actuation::DevBuffClaimCount(Spell(c));
            s.n[3] = Actuation::DevBuffFiredEndCount(Spell(c));
            r.spells.push_back(Spell(c));
            r.fillMagicka = true;
            r.magickaLend = g.lend;
            Foe(r);
            if (CasterConsent::ClassifySpell(sp) == CasterConsent::SpellKind::Offense && !Actuation::IsSummonSpell(sp))
                r.rows.push_back({ Table::Combat, Vocab::kCondFoeAny, Vocab::kActCastTarget, 0.0f, Spell(c), 0 });
            else
                r.rows.push_back(CastRow(Spell(c)));
            r.rows.push_back(AttackRow());
        }
        bool OursOn(Ctx& c, RE::MagicItem* a_m) {
            if (!a_m) return false;
            const auto id = a_m->GetFormID();
            return id == Spell(c) || std::find(c.s->set[1].begin(), c.s->set[1].end(), id) != c.s->set[1].end();
        }
        std::string RitualReport(Ctx& c, const RitualRun& g) {
            auto* sp = SpellForm(c);
            const auto a = sp ? Actuation::ClassifyArchetype(sp) : Actuation::SpellArchetype{};
            const auto un = Unanimated(c);
            const auto gate = sp ? SkillGate(c.follower, sp) : std::string{};
            const std::string skill = gate.empty() ? "skill clean" : "skill-gated (" + gate + ")";
            return std::format("{}; dual road entered {} time(s) in {:.0f} s of combat (his LEFT caster's dual bit rising, sampled every 0.5 s, {} samples); both hands "
                               "held it {} time(s); {}: claims {}, cast {}; caster row {}, slot {}; magicka lend +{:.0f} (his cost {:.0f} x dual {:.2f} + margin = {:.0f}), "
                               "pool {:.0f}, permanent magicka {:.0f}; UNANIMATED {}; see Harbinger's [carrier P3] lines ([Probe] bCarrierProbe=1)",
                               skill, g.dualEntries, g.combatSecs, g.samples, g.bothEntries, QuotedName(c), Claims(c), Fires(c),
                               Actuation::EngineRowName(CasterRow(a)), sp ? StartShape(sp) : std::string("?"), g.lend, sp ? Cost(sp, c.follower) : 0.0f, g.mult,
                               g.need, Pool(c.follower), PermanentMagicka(c.follower), un.empty() ? std::string("none") : un);
        }
        // claimed but never cast: the test must not close it as "the fight ended first" (that masked a missing combat item on 11-30).
        Step RitualVerdict(Ctx& c, const std::string& a_prefix, const std::string& a_note) {
            if (Claims(c) > 0 && Fires(c) == 0)
                return Step::Fail(std::format("claimed {} time(s), never cast: no combat item reached the AI for this BothHands spell (Harbinger: [ctcensus] VERDICT NOT BUILT, "
                                              "no [t2a seat 0x0F] line for the form); the dual road could not be entered; {}{}", Claims(c), a_prefix, a_note));
            return Step::Info(a_prefix + a_note);
        }
        Step RitualStep(Ctx& c) {
            auto& s = *c.s;
            if (const char* why = NoLog()) return Step::Skip(why);
            if (const char* why = NoHarbinger()) return Step::Skip(why);
            if (!Spell(c)) return Step::Skip(s.note.empty() ? "no both-hands ritual to lend" : s.note);
            if (!s.b[0]) {
                Begin(c);
                g_ritual[c.id].lastElapsed = c.elapsed;
                return Step::Continue();
            }
            auto& g = g_ritual[c.id];
            NoteProxy(c);
            const float dt = std::max(0.0f, c.elapsed - g.lastElapsed);
            g.lastElapsed  = c.elapsed;
            if (c.inCombat) g.combatSecs += dt;
            // WORKER read of his two hand casters (a flag and a pointer compare, no call).
            auto* l = c.follower->GetActorRuntimeData().magicCasters[RE::Actor::SlotTypes::kLeftHand];
            auto* rt = c.follower->GetActorRuntimeData().magicCasters[RE::Actor::SlotTypes::kRightHand];
            const bool dual = l && l->flags.any(RE::ActorMagicCaster::Flags::kDualCasting);
            const bool both = l && rt && OursOn(c, l->currentSpell) && OursOn(c, rt->currentSpell);
            ++g.samples;
            if (dual && !g.lastDual) ++g.dualEntries;
            if (both && !g.lastBoth) ++g.bothEntries;
            g.lastDual = dual;
            g.lastBoth = both;
            s.note = RitualReport(c, g);
            if (g.combatSecs >= kT.ritualWatch) return End(RitualVerdict(c, "", s.note));
            if (!c.inCombat) {
                if (g.combatSecs >= kT.ritualMinFight) return End(RitualVerdict(c, "the fight ended first; ", s.note));
                return Step::Retry("the fight ended before " + std::format("{:.0f}", kT.ritualMinFight) + " s of combat; " + s.note);
            }
            return Step::Continue();
        }
        Step RitualTimeout(Ctx& c) {
            if (!c.s->b[0]) return Step::Retry("never began");
            const auto it = g_ritual.find(c.id);
            if (it == g_ritual.end() || it->second.combatSecs < kT.ritualMinFight) return Step::Retry("too little combat in the window; " + c.s->note);
            return End(RitualVerdict(c, "the window ended; ", c.s->note));
        }

        // ── anim.census_spells ──────────────────────────────────────────────────────────────────
        // The MFO step of the double-proxy plan's package P: lends the five census spells (Oakflesh, Muffle, Flames, a ward, Detect Life: vanilla Skyrim.esm
        // forms by local id, VanillaForm) so Harbinger's census / P2 see each of them claimed once. Each rides its own cast row with a cooldown so the rows
        // take turns (Flames, an offense spell, a cast-at-foe row), a spawned fight, a magicka lend sized for two casts of all five. PASS = all five cast;
        // INFO = some did not (named); FAIL = an UNANIMATED line. The table itself is the Harbinger log's ([ctcensus], [carrier P2] start).
        // set[0] = the spells that resolved; n[1] start ms (FiresOf); per run state below.
        struct CensusRun { float combatSecs = 0, lastElapsed = 0, lend = 0, need = 0; std::map<RE::FormID, std::uint32_t> base; std::string missing, costs; };
        std::unordered_map<RE::FormID, CensusRun> g_census;   // WORKER-ONLY
        constexpr float kCensusWatch = 45.0f, kCensusMinFight = 10.0f, kCensusCooldown = 8.0f;
        const char* CensusPre(Ctx& c) {
            if (const char* r = Ready(c)) return r;
            auto& s = *c.s;
            s.set[0].clear();
            s.note.clear();
            auto& g = g_census[c.id];
            g = {};
            for (const RE::FormID local : { kOakflesh, kMuffle, kFlames, kWardLesser, kDetectLife }) {
                const auto id = VanillaForm(local);
                auto*      sp = id ? RE::TESForm::LookupByID<RE::SpellItem>(id) : nullptr;
                if (!sp || EffectUp(c.follower, sp)) { g.missing += std::format(" {:08X}({})", local, sp ? "up" : "absent"); continue; }
                if (local == kWardLesser) {   // the ward needs a spell-casting foe to have a reason to cast: none resolvable = it is left out
                    const auto foe = VanillaForm(kCasterFoe);
                    if (!foe || !RE::TESForm::LookupByID<RE::TESNPC>(foe)) { g.missing += std::format(" {:08X}(no caster foe)", local); continue; }
                }
                s.set[0].push_back(id);
            }
            if (s.set[0].empty()) s.note = "none of the census spells is free to lend:" + g.missing;
            return nullptr;
        }
        void CensusFix(Ctx& c, FixtureRequest& r) {
            auto& s = *c.s;
            if (s.set[0].empty() || NoLog() || NoHarbinger()) return;
            auto& g = g_census[c.id];
            float sum = 0.0f, maxCost = 0.0f;
            std::string costs;
            for (const auto id : s.set[0])
                if (auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(id)) {
                    const float cst = Cost(sp, c.follower);
                    sum += cst * 2.0f;
                    maxCost = std::max(maxCost, cst);
                    costs += std::format(" {:08X} cost {:.0f};", id, cst);
                }
            g.need = sum + std::max(kT.lendMarginMin, sum * kT.lendMarginPct);
            g.lend = LendFor(c.follower, g.need, maxCost);
            g.costs = std::format("permanent magicka {:.0f} (max pool {:.0f}) before the lend;{}", PermanentMagicka(c.follower), MaxPool(c.follower), costs);
            if (g.lend > kT.lendMax) {
                s.set[0].clear();
                s.note = std::format("the census spells need a magicka lend of {:.0f}, over the {:.0f} cap", g.lend, kT.lendMax);
                return;
            }
            s.n[0] = static_cast<double>(Seq());
            s.n[1] = NowMs();
            for (const auto id : s.set[0]) {
                g.base[id] = Actuation::DevBuffClaimCount(id);
                r.spells.push_back(id);
            }
            r.fillMagicka = true;
            r.magickaLend = g.lend;
            Foe(r);
            if (r.spawn.on) r.spawn.baseLocal = kCasterFoe;   // the ward needs a spell-casting foe (see GapConcFix); CensusPre keeps the ward out when none resolves
            for (const auto id : s.set[0]) {
                auto* sp = RE::TESForm::LookupByID<RE::SpellItem>(id);
                TempRow t = sp && CasterConsent::ClassifySpell(sp) == CasterConsent::SpellKind::Offense && !Actuation::IsSummonSpell(sp)
                                ? TempRow{ Table::Combat, Vocab::kCondFoeAny, Vocab::kActCastTarget, 0.0f, id, 0 }
                                : CastRow(id);
                t.cooldownTenths = static_cast<std::uint16_t>(kCensusCooldown * 10.0f);
                r.rows.push_back(t);
            }
            r.rows.push_back(AttackRow());
        }
        Step CensusStep(Ctx& c) {
            auto& s = *c.s;
            if (const char* why = NoLog()) return Step::Skip(why);
            if (const char* why = NoHarbinger()) return Step::Skip(why);
            if (s.set[0].empty()) return Step::Skip(s.note.empty() ? "no census spell to lend" : s.note);
            auto& g = g_census[c.id];
            if (!s.b[0]) { Begin(c); g.lastElapsed = c.elapsed; return Step::Continue(); }
            const float dt = std::max(0.0f, c.elapsed - g.lastElapsed);
            g.lastElapsed  = c.elapsed;
            if (c.inCombat) g.combatSecs += dt;
            int         cast = 0;
            std::string facts, notCast;
            for (const auto id : s.set[0]) {
                const int  n  = FiresOf(c, id);
                const auto cl = Actuation::DevBuffClaimCount(id) - g.base[id];
                facts += std::format(" '{}' {:08X}: claims {}, cast {};", NameOf(id), id, cl, n);
                if (n > 0) ++cast; else notCast += (notCast.empty() ? "" : ", ") + NameOf(id);
                if (const auto bad = UnanimatedOf(c, id); !bad.empty()) return End(Step::Fail("cast UNANIMATED: " + bad));
            }
            s.note = std::format("{} of {} census spell(s) cast;{} magicka lend +{:.0f} (permanent), pool {:.0f}; {}; not lent:{}; the table is Harbinger's [ctcensus] / [carrier P2] lines",
                                 cast, s.set[0].size(), facts, g.lend, Pool(c.follower), g.costs, g.missing.empty() ? " none" : g.missing);
            if (cast == static_cast<int>(s.set[0].size())) return End(Step::Pass(s.note));
            if (g.combatSecs >= kCensusWatch) return End(Step::Info("not cast in " + std::format("{:.0f}", kCensusWatch) + " s of combat: " + notCast + "; " + s.note));
            if (!c.inCombat) {
                if (g.combatSecs >= kCensusMinFight) return End(Step::Info("the fight ended first, not cast: " + notCast + "; " + s.note));
                return Step::Retry("the fight ended before " + std::format("{:.0f}", kCensusMinFight) + " s of combat; " + s.note);
            }
            return Step::Continue();
        }
        Step CensusTimeout(Ctx& c) {
            if (!c.s->b[0]) return Step::Retry("never began");
            const auto it = g_census.find(c.id);
            if (it == g_census.end() || it->second.combatSecs < kCensusMinFight) return Step::Retry("too little combat in the window; " + c.s->note);
            return End(Step::Info("the window ended; " + c.s->note));
        }

        // ── anim.session ────────────────────────────────────────────────────────────────────────
        const char* SessionPre(Ctx&) { return OnlyBlockedLeft("anim.session") ? nullptr : "the other tests finished (or blocked) first"; }
        Step SessionStep(Ctx&) {
            int         total = 0, other = 0;
            std::string text, bad;
            {
                std::lock_guard lk(g_tapMx);
                for (const auto& [reason, r] : g_unanimated) {
                    const bool heal = reason.find("no combat controller: the animated heal needs the follower's own combat AI") != std::string::npos;   // party-fight heal, plan D1
                    total += r.n;
                    if (!heal) { other += r.n; bad += std::format(" [{}x {} | first: {}]", r.n, reason, r.first); }
                    else text += std::format(" [{}x party-fight heal]", r.n);
                }
            }
            const auto line = std::format("{} UNANIMATED line(s) since the game started, {} of them not party-fight heals:{}{}", total, other, bad, text);
            return End(other ? Step::Fail(line) : Step::Pass(line));
        }
    }

    void InstallLogTap() {
        if (auto l = spdlog::default_logger()) l->sinks().push_back(std::make_shared<Tap>());
    }

    void AnimSinks() {
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) holder->AddEventSink<RE::TESSpellCastEvent>(CastSink::GetSingleton());
    }

    void ClearAnimState() {
        g_summonWait.clear();
        g_ritual.clear();
        g_pairRun.clear();
        g_census.clear();
        g_selfBlast.clear();
        g_selfBlastWait.clear();
        g_pools = {};
        std::lock_guard lk(g_fireMx);
        g_fires.clear();
    }

    void RegisterAnim() {
        const char* ref = "anim-residue plan / placed-spells";
        Register({ "anim.summon_iaus", ref, "(any follower) a lent location summon, Sentient AI on, a spawned fight", 120.0f, SummonPre, SummonFixIaus, SummonIaus, AnyTimeout, true });
        Register({ "anim.fire_once", ref, "(any follower) a lent ambiguous-row buff (SKIP when the load order has none)", 150.0f, FireOncePre, FireOnceFix, FireOnceStep, AnyTimeout, true });
        Register({ "anim.party_gap", ref, "(any follower) a lent buff while only the player fights", 80.0f, GapPre, GapFix, GapStep, AnyTimeout, true });
        Register({ "anim.party_gap_conc", ref, "(any follower) the same with Lesser Ward (concentration) against a spell-casting foe", 80.0f, GapConcPre, GapConcFix, GapStep, AnyTimeout, true });
        Register({ "anim.blocked_blast", ref, "(any follower) a lent self hazard spell (the arm M4 keeps out), Sentient AI on", 70.0f, BlastPre, BlastFix, BlastStep, BlastTimeout, true });
        Register({ "anim.self_blast", ref, "(any follower, outside an inhabited place) a lent self hostile area blast, a foe inside its radius, the party outside its pad, then inside it", 240.0f, SelfBlastPre, SelfBlastFix, SelfBlastStep, SelfBlastTimeout, true });
        Register({ "anim.carrier_pairs", ref, "(any follower) two lent self buffs of one start shape (delivery, casting, equip slot, ward) on different engine caster types, picked at runtime (feeds Harbinger's [carrier P2])", 150.0f, PairsPre, PairsFix, PairsStep, AnyTimeout, true });
        Register({ "anim.ritual_dual", ref, "(any follower) a lent both-hands ritual with a magicka lend sized for a dual cast; INFO: how often the AI's dual road is entered (feeds Harbinger's [carrier P3])", 150.0f, RitualPre, RitualFix, RitualStep, RitualTimeout, true });
        Register({ "anim.census_spells", ref, "(any follower) the five census spells lent (Oakflesh, Muffle, Flames, a ward, Detect Life) so Harbinger's census sees each claimed (feeds [ctcensus] / [carrier P2])", 150.0f, CensusPre, CensusFix, CensusStep, CensusTimeout, true });
        Register({ "anim.summon_gambit", ref, "(any follower) the summon through a gambit row (after the first creature is gone)", 120.0f, SummonPre, SummonFixGambit, SummonGambit, AnyTimeout, true });
    }
    void RegisterAnimSession() {
        Register({ "anim.session", "anim-residue plan", "every other test finished or blocked: counts the session's UNANIMATED lines by reason", 20.0f, SessionPre, nullptr, SessionStep, nullptr });
    }

}
