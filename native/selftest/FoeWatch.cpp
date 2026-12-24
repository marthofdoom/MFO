// foe.watch's sampler (dev builds only; FoeWatch.h). How real enemies fight, for the simulator's enemy rules: every blow with its start, hit
// frame, end and what filled the gap to the next one, guards ([own-guard], Measure.cpp), casts, changes of target, flights, movement.
//
// PASSIVE: member reads and log lines. No hook, no engine write, no address: the fields CommonLib has no name for (CombatState +0x00 the flee
// ratio, +0x24 the stamp of his last hit frame or launch, DetectionState +0x14 / +0x15 / +0x18 / +0x38, player +0xAC8 the crowd count)
// were read in the 1.6.1170 executable (foe-ai-reads.md, foe-target-reread.md) and are read on that runtime only; elsewhere the lines carry -1.
// The strengths (1.6.1170, the ratio's own function 0x841C90 and its sum 0x80A950): ratio = own / enemy; own = CombatState::threatValue for
// himself plus CombatMember::threatValue of every member who is not fleeing (0x559490), enemy = CombatGroup::unkD0.
// THREADS: all state here is MAIN THREAD, but g_progress (g_pmx, leaf) and g_on.
// TO ADD A LINE: Emit() in Sample or a helper of it, and its format in Docs/SELFTEST.md section 14.
#include "selftest/FoeWatch.h"
#include "selftest/FoeWatchCalc.h"
#include "selftest/MeasureStats.h"
#include "selftest/StrictJudge.h"   // AngleOff
#include "CombatSense.h"            // BodyRadius
#include "MainThread.h"

#include <cmath>
#include <cstddef>
#include <filesystem>
#include <map>
#include <unordered_set>

extern "C" __declspec(dllimport) void* __stdcall GetModuleHandleA(const char* a_name);   // as Diagnostics.cpp declares it

namespace MFO::SelfTest::FoeWatch {

    namespace {
        using namespace Foe;

        // ── the lines ──
        constexpr float  kLinesPerSec = 25.0f, kLineBurst = 100.0f;
        constexpr double kSwitchMs = 1000.0, kCrowdMs = 500.0, kWalkMs = 100.0;
        Calc::LineBudget g_budget{ kLinesPerSec, kLineBurst, kLineBurst };
        double           g_now = 0.0;   // this frame's time (Measure.cpp's clock: the same t as [hit] and [own-guard])
        int              g_lines = 0;
        template <class... A>
        void Emit(std::format_string<A...> a_fmt, A&&... a_args) {
            if (!g_budget.Take(g_now / 1000.0)) return;
            ++g_lines;
            spdlog::info("{}", std::format(a_fmt, std::forward<A>(a_args)...));
        }
        // Long lists in lines of about 900 characters. Once per load each, outside the budget.
        class Long {
        public:
            explicit Long(std::string a_head) : head_(std::move(a_head)) {}
            ~Long() { Out(); }
            Long(const Long&) = delete;
            Long& operator=(const Long&) = delete;
            void Add(const std::string& a_item) {
                if (text_.size() + a_item.size() > 900) Out();
                text_ += " " + a_item;
            }

        private:
            void Out() {
                if (!text_.empty()) spdlog::info("{}{}", head_, text_);
                text_.clear();
            }
            std::string head_, text_;
        };

        // ── the unnamed fields: 1.6.1170 only ──
        bool Exact() {
            static const bool s_ok = REL::Module::IsExactly(SKSE::RUNTIME_SSE_1_6_1170);
            return s_ok;
        }
        static_assert(offsetof(RE::CombatState, unk00) == 0x00 && offsetof(RE::CombatState, unk24) == 0x24);
        static_assert(offsetof(RE::DetectionState, unk14) == 0x14 && offsetof(RE::DetectionState, unk15) == 0x15 &&
                      offsetof(RE::DetectionState, unk18) == 0x18 && offsetof(RE::DetectionState, unk38) == 0x38);
        static_assert(offsetof(RE::CombatState, threatValue) == 0x74 && offsetof(RE::CombatMember, threatValue) == 0x08 &&
                      offsetof(RE::CombatGroup, unkD0) == 0xD0);
        // The player's attacker count: a u32 the engine reads at player +0xAC8 on 1.6.1170 (0x8DC00F). CommonLib declares it (PLAYER_RUNTIME_DATA unkAC0)
        // only for a single-runtime build; ours is for all runtimes, where that struct is empty, so the verified offset is used.
        constexpr std::ptrdiff_t kPlayerCrowdOff = 0xAC8;
        bool g_crowdBad = false;   // a count no fight can have: the field is not what was read, said once and never used again this load
        int  PlayerCrowd() {
            auto* pc = Exact() && !g_crowdBad ? RE::PlayerCharacter::GetSingleton() : nullptr;
            if (!pc) return -1;
            const auto n = REL::RelocateMember<std::uint32_t>(pc, kPlayerCrowdOff);
            if (n <= 64u) return static_cast<int>(n);
            g_crowdBad = true;
            spdlog::error("[foe-crowd] REFUSED: player+0xAC8 reads {}, not a count of attackers; crowd=-1 from here on", n);
            return -1;
        }

        // ── small reads ──
        const char* NameOf(RE::TESForm* a_f) {
            const char* n = a_f ? a_f->GetName() : nullptr;
            return n && *n ? n : "?";
        }
        float Av(RE::Actor* a, RE::ActorValue a_av) {
            auto* o = a->AsActorValueOwner();
            return o ? o->GetActorValue(a_av) : -1.0f;
        }
        float HealthShare(RE::Actor* a) {
            auto*       o   = a->AsActorValueOwner();
            const float max = o ? o->GetPermanentActorValue(RE::ActorValue::kHealth) +
                                      a->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealth)
                                : 0.0f;
            return max > 0.0f ? 100.0f * o->GetActorValue(RE::ActorValue::kHealth) / max : -1.0f;
        }
        RE::Actor* ActorOf(RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::Actor>(a_id) : nullptr; }
        float Setting(const char* a_name, float a_def) {
            auto* gsc = RE::GameSettingCollection::GetSingleton();
            auto* s   = gsc ? gsc->GetSetting(a_name) : nullptr;
            return s && s->GetType() == RE::Setting::Type::kFloat ? s->GetFloat() : a_def;
        }
        RE::TESObjectWEAP* WeaponOf(RE::Actor* a) {
            auto* o = a->GetEquippedObject(false);
            return o ? o->As<RE::TESObjectWEAP>() : nullptr;
        }
        bool ShieldOn(RE::Actor* a) {
            auto* o  = a->GetEquippedObject(true);
            auto* ar = o ? o->As<RE::TESObjectARMO>() : nullptr;
            return ar && ar->IsShield();
        }
        // Centre to centre, as the attack leaf's reach test has it: weapon reach x fCombatDistance x his size (bare hands: his race's reach)
        // + both bodies' radii. NOMINAL: the leaf adds his and the target's travel until the hit frame.
        float ReachOf(RE::Actor* a, float a_radii) {
            static const float s_dist = Setting("fCombatDistance", 141.0f);
            auto*       w    = WeaponOf(a);
            auto*       race = a->GetRace();
            const float size = a->GetScale();
            const float edge = w && !w->IsHandToHandMelee() ? w->weaponData.reach * s_dist * size : (race ? race->data.unarmedReach : 96.0f) * size;
            return edge + a_radii;
        }

        // ── what he knows of a target ──
        float g_aiNow = 0.0f;   // the AI clock, seconds: the newest detection stamp seen (it has no declared accessor)
        struct Knows { int see = -1, cone = -1; float seenAge = -1.0f, recAge = -1.0f; };   // recAge: the record itself (the scorer drops one over 2 s old)
        Knows KnowsOf(RE::Actor* a_foe, RE::FormID a_target) {
            Knows k;
            auto* proc = Exact() ? a_foe->GetActorRuntimeData().currentProcess : nullptr;
            auto* high = proc ? proc->high : nullptr;
            if (!high || !a_target) return k;
            RE::NiPointer<RE::DetectionState> ds;
            {
                RE::BSReadLockGuard lk(high->knowledgeLock);
                for (const auto& e : high->knowledgeArray) {
                    if (e.first != a_target) continue;
                    if (e.second) ds = e.second->detectionState;
                    break;
                }
            }
            if (!ds) return k;
            g_aiNow   = std::max(g_aiNow, ds->unk38);
            k.see     = ds->unk15 ? 1 : 0;
            k.cone    = ds->unk14 ? 1 : 0;
            k.seenAge = ds->unk18 > 0.0f ? std::max(0.0f, g_aiNow - ds->unk18) : -1.0f;
            k.recAge  = ds->unk38 > 0.0f ? std::max(0.0f, g_aiNow - ds->unk38) : -1.0f;
            return k;
        }
        // How many of his group's members attack that target (CombatTarget::attackerCount).
        int AttackersOf(RE::Actor* a_foe, RE::Actor* a_target) {
            auto* cc = a_foe->GetActorRuntimeData().combatController;
            auto* g  = cc ? cc->combatGroup : nullptr;
            if (!g || !a_target) return -1;
            const auto h = a_target->GetHandle().native_handle();
            RE::BSReadLockGuard lk(g->lock);
            for (const auto& t : g->targets)
                if (t.targetHandle.native_handle() == h) return t.attackerCount;
            return -1;
        }
        // The ratio's two sides as the engine sums them (the header above); -1 = not read.
        struct Strength { float own = -1.0f, self = -1.0f, member = -1.0f, enemy = -1.0f; };
        Strength StrengthOf(RE::Actor* a_foe) {
            Strength s;
            auto* cc = Exact() ? a_foe->GetActorRuntimeData().combatController : nullptr;
            auto* g  = cc ? cc->combatGroup : nullptr;
            auto* cs = cc ? cc->state : nullptr;
            if (!g || !cs) return s;
            std::vector<std::pair<RE::ActorHandle, float>> members;   // copied: no handle is resolved under the group's lock
            {
                RE::BSReadLockGuard lk(g->lock);
                s.enemy = g->unkD0;
                for (const auto& m : g->members) members.emplace_back(m.memberHandle, m.threatValue);
            }
            s.self = cs->threatValue;
            s.own  = 0.0f;
            for (const auto& [h, v] : members) {
                const auto a = h.get();
                if (!a) continue;
                auto* mc = a->GetActorRuntimeData().combatController;
                if (a.get() == a_foe) {
                    s.member = v;
                    if (s.self > 0.0f) s.own += s.self;
                } else if (!(mc && mc->state && mc->state->isFleeing) && v > 0.0f) {
                    s.own += v;
                }
            }
            return s;
        }

        // ── one foe ──
        struct Extra {   // what a blow's line carries beside its cycle
            std::string ev;
            RE::FormID  target = 0;
            float       sp = -1.0f, chance = -1.0f;
            int         crowd = -1, att = -1, landed = 0, blocked = 0, other = 0;
            unsigned    flags = 0;
            double      mark = -1.0;
        };
        struct Cast {
            bool          on = false, stream = false;
            RE::SpellItem* spell = nullptr;
            RE::FormID    id = 0, target = 0;
            std::string   name, states;
            int           last = 0;
            double        t0 = 0.0, ready = -1.0, cast = -1.0;
            float         d0 = -1.0f, mp0 = -1.0f;
        };
        struct Watched {
            RE::FormID  id = 0;
            bool        dead = false, gone = false, said = false, fleeing = false, loaded = false, stillborn = false;
            Cycle       cycle;
            Extra       extra;
            Cast        cast[3];
            Mover       mover;
            Kept        kept;
            Gate        switchGate;
            std::map<RE::FormID, double> hits;    // who hit him last when
            RE::FormID  target = 0;
            double      targetAt = 0.0;
            RE::FormID  keptOld = 0;
            float       keptD = -1.0f, keptByD = -1.0f;
            float       stamp = 0.0f, ratio = -1.0f;
            // movement: velocity over at least kWalkMs
            double       walkAt = 0.0;
            RE::NiPoint3 walkFrom{};
            Way          way = Way::Still;
            double       wayAt = 0.0;
            float        wayD = -1.0f, wayBear = 0.0f, epD = -1.0f, epBear = 0.0f;
            bool         waySwing = false, epSwing = false;
            // the run's sums
            double lastT = 0.0, ms = 0.0, inReach = 0.0, thrown = 0.0, guard = 0.0, attack = 0.0, wayMs[4]{};
            int    blows = 0, shots = 0, bashes = 0, power = 0, landed = 0, casts = 0, switches = 0, kepts = 0;
            std::vector<float> toHit, toEnd, gap, wait;
        };
        struct Run {
            std::uint32_t token = 0;
            std::string   test;
            RE::FormID    follower = 0;
            float         lent = 0.0f;
            bool          onPlayer = false;
            double        t0 = -1.0, contactAt = -1.0, maxFrame = 0.0;
            long          frames = 0;
            int           ratios = 0, fled = 0, crowd = -2, crowdMax = 0;
            long long     dropped0 = 0;
            Gate          crowdGate;
            std::vector<Watched> foes;
        };
        std::optional<Run> g_run;
        std::atomic<bool>  g_on{ false };
        std::mutex         g_pmx;   // LEAF
        Progress           g_progress;

        // ── once per load: the settings, the loaded plugins, styles and attack tables ──
        bool g_headSaid = false;
        std::unordered_set<RE::FormID> g_styles, g_tables;
        void Head() {
            if (g_headSaid) return;
            g_headSaid = true;
            spdlog::info("[foe-head] runtime={} exact={} hz=per-frame clock=ms(same as [hit])", REL::Module::get().version().string("."), Exact() ? 1 : 0);
            {
                std::map<std::string, std::string> all;   // sorted: two logs can be compared line by line
                if (auto* gsc = RE::GameSettingCollection::GetSingleton())
                    for (const auto& item : gsc->settings) {
                        const auto*            s = item.second;
                        const std::string_view n = item.first ? item.first : "";
                        if (!s || (!n.starts_with("fCombat") && !n.starts_with("iCombat"))) continue;
                        const auto has = [&](std::string_view w) { return n.find(w) != std::string_view::npos; };
                        if (has("Dialogue") || has("AcquireWeapon") || has("Cover") || has("DiveBomb") || has("Orbit") || has("Hover")) continue;
                        all.emplace(n, s->GetType() == RE::Setting::Type::kFloat ? std::format("{:g}", s->GetFloat()) : std::format("{}", s->GetSInt()));
                    }
                Long out("[foe-settings]");
                for (const auto& [n, v] : all) out.Add(n + "=" + v);
            }
            Long            out("[foe-mods]");
            std::error_code ec;
            for (std::filesystem::directory_iterator it("Data/SKSE/Plugins", ec), end; !ec && it != end; it.increment(ec)) {
                const auto ext = it->path().extension().string();
                if (ext != ".dll" && ext != ".DLL") continue;
                const auto file = it->path().filename().string();
                out.Add(std::format("{}{}", file, GetModuleHandleA(file.c_str()) ? "" : "(not-loaded)"));
            }
        }
        void SayStyle(RE::TESCombatStyle* s) {
            if (!s || !g_styles.insert(s->GetFormID()).second) return;
            const auto& g = s->generalData;
            const auto& m = s->meleeData;
            const auto& c = s->closeRangeData;
            spdlog::info("[foe-style] {:08X} off={:g} def={:g} group={:g} avoid={:g} score[melee={:g} magic={:g} ranged={:g} shout={:g} unarmed={:g} staff={:g}] "
                         "atkStag={:g} powStag={:g} powBlock={:g} bash={:g} bashRecoil={:g} bashAttack={:g} bashPower={:g} special={:g} circle={:g} "
                         "fallback={:g} flank={:g} stalk={:g} strafe={:g} flags={:#x}",
                         s->GetFormID(), g.offensiveMult, g.defensiveMult, g.groupOffensiveMult, g.avoidThreatChance, g.meleeScoreMult, g.magicScoreMult,
                         g.rangedScoreMult, g.shoutScoreMult, g.unarmedScoreMult, g.staffScoreMult, m.attackIncapacitatedMult,
                         m.powerAttackIncapacitatedMult, m.powerAttackBlockingMult, m.bashMult, m.bashRecoilMult, m.bashAttackMult, m.bashPowerAttackMult,
                         m.specialAttackMult, c.circleMult, c.fallbackMult, c.flankDistanceMult, c.stalkTimeMult, s->longRangeData.strafeMult,
                         s->flags.underlying());
        }
        void SayAttacks(RE::TESForm* a_owner, const RE::BGSAttackDataForm* a_form, const char* a_of) {
            const auto* map = a_form ? a_form->attackDataMap.get() : nullptr;
            if (!map || map->attackDataMap.empty() || !g_tables.insert(a_owner->GetFormID()).second) return;
            Long out(std::format("[foe-attacks] {}={:08X}", a_of, a_owner->GetFormID()));
            for (const auto& [name, d] : map->attackDataMap)
                if (d)
                    out.Add(std::format("{}:chance={:g},flags={:#x},cone={:g},angle={:g},stam={:g}", name.c_str(), d->data.attackChance,
                                        d->data.flags.underlying(), d->data.strikeAngle, d->data.attackAngle, d->data.staminaMult));
        }
        void SayFoe(RE::Actor* a, Watched& f) {
            f.said     = true;
            auto* base = a->GetActorBase();
            auto* race = a->GetRace();
            auto* cc   = a->GetActorRuntimeData().combatController;
            auto* st   = cc && cc->combatStyle ? cc->combatStyle : base ? base->GetCombatStyle() : nullptr;
            auto* w    = WeaponOf(a);
            auto* tpl  = base ? base->baseTemplateForm : nullptr;
            const float r = CombatSense::BodyRadius(a);
            spdlog::info("[foe-spawn] run={} foe={:08X} '{}' base={:08X} from={:08X} race={:08X} level={} style={:08X} conf={:.0f} aggr={:.0f} weapon={:08X} "
                         "type={} wspeed={:.2f} wreach={:.2f} shield={} reach={:.0f} radius={:.0f} size={:.2f} hp={:.0f} lent={:.0f} sp={:.0f} mp={:.0f}",
                         g_run->token, f.id, NameOf(a), base ? base->GetFormID() : 0u, tpl ? tpl->GetFormID() : 0u, race ? race->GetFormID() : 0u, a->GetLevel(),
                         st ? st->GetFormID() : 0u, Av(a, RE::ActorValue::kConfidence), Av(a, RE::ActorValue::kAggression), w ? w->GetFormID() : 0u,
                         w ? static_cast<int>(w->GetWeaponType()) : -1, w ? w->weaponData.speed : 0.0f, w ? w->weaponData.reach : 0.0f, ShieldOn(a) ? 1 : 0,
                         ReachOf(a, r), r, a->GetScale(), Av(a, RE::ActorValue::kHealth), g_run->lent, Av(a, RE::ActorValue::kStamina),
                         Av(a, RE::ActorValue::kMagicka));
            SayStyle(st);
            if (race) SayAttacks(race, race, "race");
            if (base) SayAttacks(base, base, "base");
        }

        // ── [foe-blow] ──
        void BlowLine(Watched& f, const Blow& b) {
            const auto rel = [&](double t) { return t < 0.0 ? -1.0 : t - b.t0; };
            const auto& x  = f.extra;
            const bool  power = (x.flags & static_cast<unsigned>(RE::AttackData::AttackFlag::kPowerAttack)) != 0;
            ++(b.bow ? f.shots : f.blows);
            f.bashes += b.bash ? 1 : 0;
            f.power += power ? 1 : 0;
            f.landed += x.landed ? 1 : 0;
            if (b.hit >= 0.0) f.toHit.push_back(static_cast<float>(b.hit - b.t0));
            if (b.end >= 0.0) f.toEnd.push_back(static_cast<float>(b.end - b.t0));
            if (b.next >= 0.0) {
                f.gap.push_back(static_cast<float>(b.next - b.end));
                f.wait.push_back(static_cast<float>(b.why[kWaiting]));
            }
            Emit("[foe-blow] run={} foe={:08X} n={} ev={} kind={} power={} target={:08X} t={:.0f} hit={:.0f}{} end={:.0f} next={:.0f} cut={} d={:.0f} dhit={:.0f} "
                 "reach={:.0f} in={} inhit={} sp={:.0f} crowd={} att={} landed={} blocked={} other={} mark={:.0f} gap[wait={:.0f} walk={:.0f} guard={:.0f} "
                 "stag={:.0f} notarget={:.0f} combo={:.0f} dmin={:.0f} dmax={:.0f}]",
                 g_run->token, f.id, f.blows + f.shots, x.ev.empty() ? "?" : x.ev.c_str(), b.bow ? "bow" : b.bash ? "bash" : "melee", power ? 1 : 0, x.target, b.t0,
                 rel(b.hit), b.late ? "~" : "", rel(b.end), rel(b.next), b.cut ? 1 : 0, b.d0, b.dHit, b.reach, b.in0 ? 1 : 0, b.inHit ? 1 : 0, x.sp, x.crowd, x.att,
                 x.landed, x.blocked, x.other, rel(x.mark), b.why[kWaiting], b.why[kWalking], b.why[kGuarding], b.why[kStaggered], b.why[kNobody], b.combo, b.gapMin, b.gapMax);
        }

        // ── [foe-switch] (MFO-B1164) ──
        std::string Side(RE::Actor* a_foe, const Watched& f, RE::FormID a_id) {
            auto*       t = ActorOf(a_id);
            const auto  k = KnowsOf(a_foe, a_id);
            const auto  h = f.hits.find(a_id);
            const float d = t ? a_foe->GetPosition().GetDistance(t->GetPosition()) : -1.0f;
            return std::format("d={:.0f} see={} recAge={:.1f} cone={} seenAge={:.1f} melee={} hitAge={:.1f} dead={}", d, k.see, k.recAge, k.cone, k.seenAge,
                               t ? (StrictKit::HeldKind(t) == 0 ? 1 : 0) : -1, h == f.hits.end() ? -1.0 : (g_now - h->second) / 1000.0,
                               !t || t->IsDead() ? 1 : 0);
        }
        void Target(RE::Actor* a, Watched& f, RE::FormID a_new) {
            if (!a_new) return;   // for a moment none: the last one stands until another is named
            if (f.kept.Due(a_new, g_now)) {
                ++f.kepts;
                Emit("[foe-switch] foe={:08X} old={:08X} new={:08X} after={:.0f} kept=1 run={} t={:.0f} dThen={:.0f}/{:.0f} | old {} | new {}", f.id, f.kept.target,
                     f.kept.by, g_now - f.targetAt, g_run->token, g_now, f.keptD, f.keptByD, Side(a, f, f.kept.target), Side(a, f, f.kept.by));
                f.kept.Close();
            }
            if (a_new == f.target) return;
            if (f.target) {
                ++f.switches;
                if (f.switchGate.Take(g_now, kSwitchMs)) {
                    Emit("[foe-switch] foe={:08X} old={:08X} new={:08X} after={:.0f} kept=0 run={} t={:.0f} | old {} | new {}", f.id, f.target, a_new,
                         g_now - f.targetAt, g_run->token, g_now, Side(a, f, f.target), Side(a, f, a_new));
                }
            }
            f.target   = a_new;
            f.targetAt = g_now;
        }

        // ── [foe-cast] ──
        void Casts(RE::Actor* a, Watched& f, RE::Actor* a_target, float a_dist) {
            using S = RE::MagicCaster::State;
            constexpr const char* kHand[3] = { "L", "R", "other" };
            for (int i = 0; i < 3; ++i) {
                Cast&       c  = f.cast[i];
                const auto* mc = a->GetMagicCaster(static_cast<RE::MagicSystem::CastingSource>(i));
                const auto  st = mc ? mc->state.get() : S::kNone;
                const bool  on = mc && mc->currentSpell && st != S::kNone && st != S::kUnk08 && st != S::kUnk09;
                if (on && !c.on) {
                    c        = Cast{};
                    c.on     = true;
                    c.id     = mc->currentSpell->GetFormID();
                    c.name   = NameOf(mc->currentSpell);
                    c.stream = mc->currentSpell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration;
                    c.target = f.target;
                    c.t0     = g_now;
                    c.d0     = a_dist;
                    c.mp0    = Av(a, RE::ActorValue::kMagicka);
                }
                if (on && static_cast<int>(st) != c.last) {
                    c.last = static_cast<int>(st);
                    if (c.states.size() < 24) c.states += std::format("{}{}", c.states.empty() ? "" : ">", c.last);
                    if (st == S::kReady && c.ready < 0.0) c.ready = g_now;
                    if (st == S::kCasting && c.cast < 0.0) c.cast = g_now;
                }
                if (!on && c.on) {
                    c.on = false;
                    ++f.casts;
                    Emit("[foe-cast] run={} foe={:08X} hand={} spell={:08X} '{}' stream={} target={:08X} t={:.0f} ready={:.0f} cast={:.0f} end={:.0f} states={} "
                         "d={:.0f} dend={:.0f} mp={:.0f}>{:.0f}",
                         g_run->token, f.id, kHand[i], c.id, c.name, c.stream ? 1 : 0, c.target, c.t0, c.ready < 0.0 ? -1.0 : c.ready - c.t0,
                         c.cast < 0.0 ? -1.0 : c.cast - c.t0, g_now - c.t0, c.states, c.d0, a_target ? a_dist : -1.0f, c.mp0, Av(a, RE::ActorValue::kMagicka));
                }
            }
        }

        // ── [foe-flee] ── ev=ratio: the engine worked the ratio out anew (every 5 s) and he stayed or runs on; start / end: he began / stopped fleeing
        void Flee(RE::Actor* a, Watched& f, float a_dist) {
            auto* cc = a->GetActorRuntimeData().combatController;
            auto* cs = cc ? cc->state : nullptr;
            if (!cs) return;
            const bool  fl    = cs->isFleeing;
            const float ratio = Exact() ? cs->unk00 : -1.0f;
            const bool  moved = ratio != f.ratio, turned = fl != f.fleeing;
            f.ratio   = ratio;
            f.fleeing = fl;
            if (!moved && !turned) return;
            ++g_run->ratios;
            if (turned && fl) ++g_run->fled;
            int alive = 0, away = 0;
            for (const auto& o : g_run->foes) {
                alive += o.dead || o.gone ? 0 : 1;
                away += !o.dead && !o.gone && o.fleeing ? 1 : 0;
            }
            int members = -1, groupFled = -1, targets = -1;
            if (auto* g = cc->combatGroup) {
                RE::BSReadLockGuard lk(g->lock);
                members   = static_cast<int>(g->members.size());
                targets   = static_cast<int>(g->targets.size());
                groupFled = static_cast<int>(g->fleeCount);
            }
            const auto str = StrengthOf(a);
            Emit("[foe-flee] run={} foe={:08X} ev={} t={:.0f} ratio={:.3f} conf={:.0f} mod={:.2f} fleeing={} hp={:.0f} share={:.0f} alive={} running={} members={} "
                 "targets={} groupFlee={} d={:.0f} own={:.1f} self={:.1f} member={:.1f} enemy={:.1f}",
                 g_run->token, f.id, turned ? (fl ? "start" : "end") : "ratio", g_now, ratio, Av(a, RE::ActorValue::kConfidence), cs->confidenceModifier, fl ? 1 : 0,
                 Av(a, RE::ActorValue::kHealth), HealthShare(a), alive, away, members, targets, groupFled, a_dist,
                 str.own, str.self, str.member, str.enemy);
        }

        // ── [foe-move] ── aside and back episodes (circling, falling back, backing off)
        void Moves(RE::Actor* a, Watched& f, RE::Actor* a_target, float a_dist) {
            const auto pos = a->GetPosition();
            if (f.walkAt <= 0.0) { f.walkAt = g_now; f.walkFrom = pos; f.wayAt = g_now; return; }
            const double dt = g_now - f.walkAt;
            if (dt < kWalkMs) return;
            const float dx = pos.x - f.walkFrom.x, dy = pos.y - f.walkFrom.y;
            const float speed = std::hypot(dx, dy) * 1000.0f / static_cast<float>(dt);
            const double at   = f.walkAt;
            f.walkAt   = g_now;
            f.walkFrom = pos;
            if (!a_target) return;
            const auto  tp   = a_target->GetPosition();
            const float path = std::atan2(dx, dy);   // Skyrim heading: 0 = +y, clockwise
            const Way   way  = WayOf(speed, Judge::AngleOff(path, tp.x - pos.x, tp.y - pos.y));
            const float bear = std::atan2(pos.x - tp.x, pos.y - tp.y) * 57.29578f;
            f.wayMs[static_cast<int>(way)] += dt;
            if (way != f.way || f.wayD < 0.0f) {
                const auto* as = a_target->AsActorState();
                f.way      = way;
                f.wayAt    = at;
                f.wayD     = a_dist;
                f.wayBear  = bear;
                f.waySwing = as && as->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone;
            }
            const auto ep = f.mover.Feed(g_now, way);
            if (!ep) return;
            if (ep->way == Way::Aside || ep->way == Way::Away) {
                const float arc = std::remainder(f.wayBear - f.epBear, 360.0f);
                Emit("[foe-move] run={} foe={:08X} way={} t={:.0f} ms={:.0f} d={:.0f}>{:.0f} arc={:.0f} target={:08X} targetSwing={} facing={:.0f} guard={}", g_run->token,
                     f.id, kWayName[static_cast<int>(ep->way)], ep->t0, ep->ms, f.epD, f.wayD, arc, f.target, f.epSwing ? 1 : 0,
                     Judge::AngleOff(a->GetAngleZ(), tp.x - pos.x, tp.y - pos.y), a->IsBlocking() ? 1 : 0);
            }
            f.epD     = f.wayD;
            f.epBear  = f.wayBear;
            f.epSwing = f.waySwing;
        }

        // ── one foe, one frame ──
        void SampleFoe(Watched& f) {
            auto* a = ActorOf(f.id);
            if (f.dead || f.gone) return;
            if (!a || !a->Is3DLoaded() || a->IsDisabled()) {
                if (a && !a->IsDisabled() && !f.loaded && g_now - g_run->t0 < kLoadMs) return;   // just spawned, still loading
                f.gone = true;
                if (const auto b = f.cycle.Flush()) BlowLine(f, *b);
                return;
            }
            f.loaded = true;
            if (a->IsDead()) {
                f.dead      = true;
                f.stillborn = Stillborn(g_now - g_run->t0, !f.hits.empty());
                if (const auto b = f.cycle.Flush()) BlowLine(f, *b);
                Emit("[foe-dead] run={} foe={:08X} t={:.0f} fleeing={} stillborn={}", g_run->token, f.id, g_now, f.fleeing ? 1 : 0, f.stillborn ? 1 : 0);
                return;
            }
            const auto* as = a->AsActorState();
            const auto  tp = a->GetActorRuntimeData().currentCombatTarget.get();   // held for this frame
            RE::Actor*  t  = tp.get();
            if (!f.said && a->IsInCombat() && a->GetActorRuntimeData().combatController) SayFoe(a, f);
            const float d = t ? a->GetPosition().GetDistance(t->GetPosition()) : -1.0f;
            Target(a, f, t ? t->GetFormID() : 0u);
            (void)KnowsOf(a, f.target);   // each frame: the AI clock behind recAge moves with the current target's record (review F4)

            Frame fr;
            fr.t          = g_now;
            fr.attack     = as ? static_cast<int>(as->GetAttackState()) : 0;
            fr.thrown     = as && (as->actorState2.staggered != 0 || as->actorState2.recoil != 0 || as->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal);
            fr.guard      = a->IsBlocking();
            fr.haveTarget = t != nullptr;
            fr.dist       = d;
            fr.reach      = ReachOf(a, CombatSense::BodyRadius(a) + (t ? CombatSense::BodyRadius(t) : 0.0f));
            const auto done = f.cycle.Feed(fr);
            if (done) BlowLine(f, *done);

            auto*       cc    = a->GetActorRuntimeData().combatController;
            auto*       cs    = Exact() && cc ? cc->state : nullptr;
            const float stamp = cs ? cs->unk24.timeStamp : 0.0f;
            if (f.cycle.InBlow()) {
                if (f.cycle.Start() == g_now) {
                    f.extra        = Extra{};
                    f.extra.target = t ? t->GetFormID() : 0u;
                    f.extra.sp     = Av(a, RE::ActorValue::kStamina);
                    f.extra.crowd  = PlayerCrowd();
                    f.extra.att    = AttackersOf(a, t);
                }
                auto* proc = a->GetActorRuntimeData().currentProcess;
                if (auto* high = proc ? proc->high : nullptr)
                    if (const RE::NiPointer<RE::BGSAttackData> ad = high->attackData) {   // the attack in hand: an event name and its flags
                        f.extra.ev    = ad->event.c_str() ? ad->event.c_str() : "";
                        f.extra.flags = ad->data.flags.underlying();
                    }
                if (g_run->contactAt < 0.0) g_run->contactAt = g_now;
            }
            if (cs && stamp != f.stamp) {
                if (f.stamp != 0.0f && f.extra.mark < 0.0) f.extra.mark = g_now;   // the engine's own hit frame or launch
                f.stamp = stamp;
            }
            Casts(a, f, t, d);
            if (g_run->contactAt < 0.0 && std::any_of(std::begin(f.cast), std::end(f.cast), [](const Cast& c) { return c.on; })) g_run->contactAt = g_now;
            Flee(a, f, d);
            Moves(a, f, t, d);

            const double dt = f.lastT > 0.0 ? std::min(g_now - f.lastT, kMaxFrameMs) : 0.0;
            f.lastT = g_now;
            f.ms += dt;
            if (fr.haveTarget && d <= fr.reach) f.inReach += dt;
            if (fr.thrown) f.thrown += dt;
            else if (Busy(fr.attack)) f.attack += dt;
            else if (fr.guard) f.guard += dt;
        }

        std::string SpreadText(const std::vector<float>& a_v) {
            const auto s = Calc::SpreadOf(a_v);
            return std::format("{}/{:.0f}/{:.0f}/{:.0f}", s.n, s.min, s.med, s.p90);
        }
        void Publish() {
            Progress p;
            p.token     = g_run->token;
            p.t         = static_cast<float>((g_now - g_run->t0) / 1000.0);
            p.contactAt = g_run->contactAt < 0.0 ? -1.0f : static_cast<float>((g_run->contactAt - g_run->t0) / 1000.0);
            p.foes      = static_cast<int>(g_run->foes.size());
            p.ratios    = g_run->ratios;
            for (const auto& f : g_run->foes) {
                p.alive += f.dead || f.gone ? 0 : 1;
                p.stillborn += f.stillborn ? 1 : 0;
                p.events += f.blows + f.shots + f.casts;
            }
            std::lock_guard lk(g_pmx);
            g_progress = p;
        }
        void Close(const std::string& a_why) {
            if (!g_run) return;
            int dead = 0, gone = 0;
            for (auto& f : g_run->foes) {
                if (const auto b = f.cycle.Flush()) BlowLine(f, *b);
                dead += f.dead ? 1 : 0;
                gone += f.gone ? 1 : 0;
                const double s = f.ms > 0.0 ? 100.0 / f.ms : 0.0;
                spdlog::info("[foe-sum] run={} foe={:08X} sec={:.1f} blows={} shots={} bash={} power={} landed={} casts={} switches={} kept={} share%[inreach={:.0f} "
                             "attack={:.0f} guard={:.0f} stag={:.0f} still={:.0f} toward={:.0f} aside={:.0f} back={:.0f}] n/min/med/p90[hit={} end={} gap={} wait={}] dead={}",
                             g_run->token, f.id, f.ms / 1000.0, f.blows, f.shots, f.bashes, f.power, f.landed, f.casts, f.switches, f.kepts, f.inReach * s, f.attack * s,
                             f.guard * s, f.thrown * s, f.wayMs[0] * s, f.wayMs[1] * s, f.wayMs[2] * s, f.wayMs[3] * s, SpreadText(f.toHit), SpreadText(f.toEnd),
                             SpreadText(f.gap), SpreadText(f.wait), f.dead ? 1 : 0);
            }
            spdlog::info("[foe-run] end run={} test={} t={:.0f} sec={:.1f} contact={:.1f} foes={} dead={} gone={} fled={} crowdMax={} frame={:.1f} frameMax={:.0f} lines={} "
                         "dropped={} | {}",
                         g_run->token, g_run->test, g_now, g_run->t0 < 0.0 ? 0.0 : (g_now - g_run->t0) / 1000.0,
                         g_run->contactAt < 0.0 ? -1.0 : (g_run->contactAt - g_run->t0) / 1000.0, g_run->foes.size(), dead, gone, g_run->fled, g_run->crowdMax,
                         g_run->frames > 1 ? (g_now - g_run->t0) / static_cast<double>(g_run->frames - 1) : 0.0, g_run->maxFrame, g_lines,
                         g_budget.dropped - g_run->dropped0, a_why);
            g_run.reset();
            g_on.store(false);
            std::lock_guard lk(g_pmx);
            g_progress = {};
        }
    }

    void Begin(std::uint32_t a_token, const std::string& a_testId, RE::FormID a_follower, std::vector<RE::FormID> a_foes, float a_lent, bool a_onPlayer) {
        Close("another run began");
        Head();
        g_run.emplace();
        g_run->token    = a_token;
        g_run->test     = a_testId;
        g_run->follower = a_follower;
        g_run->lent     = a_lent;
        g_run->onPlayer = a_onPlayer;
        g_run->dropped0 = g_budget.dropped;
        g_lines         = 0;
        for (const auto id : a_foes) {
            Watched f;
            f.id = id;
            g_run->foes.push_back(std::move(f));
        }
        g_on.store(true);
        auto* fol = ActorOf(a_follower);
        auto* pc  = RE::PlayerCharacter::GetSingleton();
        spdlog::info("[foe-run] begin run={} test={} foes={} aim={} follower={:08X} playerDist={:.0f} lent={:.0f} natural=1", a_token, a_testId, a_foes.size(),
                     a_onPlayer ? "player" : "follower", a_follower, fol && pc ? fol->GetPosition().GetDistance(pc->GetPosition()) : -1.0f, a_lent);
    }

    void End(RE::FormID a_follower, std::string a_why) {
        MainThread::Post([a_follower, why = std::move(a_why)]() {
            if (g_run && g_run->follower == a_follower) Close(why);
        });
    }

    void Sample(double a_nowMs) {
        if (!g_run) return;
        const double was = g_now;
        g_now = a_nowMs;
        if (g_run->t0 < 0.0) g_run->t0 = a_nowMs;
        else g_run->maxFrame = std::max(g_run->maxFrame, a_nowMs - was);
        ++g_run->frames;
        for (auto& f : g_run->foes) SampleFoe(f);
        const int crowd = PlayerCrowd();
        g_run->crowdMax = std::max(g_run->crowdMax, crowd);
        if (crowd != g_run->crowd && g_run->crowdGate.Take(g_now, kCrowdMs)) {
            g_run->crowd = crowd;
            int onHim = 0, near = 0;
            for (const auto& f : g_run->foes) {
                if (f.dead || f.gone || f.target != 0x14) continue;
                ++onHim;
                auto* a  = ActorOf(f.id);
                auto* pc = RE::PlayerCharacter::GetSingleton();
                if (a && pc && a->GetPosition().GetDistance(pc->GetPosition()) <= ReachOf(a, CombatSense::BodyRadius(a) + CombatSense::BodyRadius(pc))) ++near;
            }
            Emit("[foe-crowd] run={} t={:.0f} count={} onPlayer={} inReach={}", g_run->token, g_now, crowd, onHim, near);
        }
        Publish();
    }

    void OnHit(RE::FormID a_by, RE::FormID a_target, double a_t, bool a_weapon, bool a_blocked) {
        if (!g_run) return;
        for (auto& f : g_run->foes) {
            if (f.id == a_by && a_weapon) {   // his blow: his hit events come before the next blow's start closes this one
                if (a_target == f.extra.target) {
                    ++f.extra.landed;
                    f.extra.blocked += a_blocked ? 1 : 0;
                } else ++f.extra.other;
            }
            if (f.id != a_target || a_by == f.id) continue;
            f.hits[a_by] = a_t;
            if (!f.kept.Hit(a_by, f.target, a_t)) continue;
            auto* a = ActorOf(f.id);
            auto* o = ActorOf(f.target);
            auto* b = ActorOf(a_by);
            f.keptD   = a && o ? a->GetPosition().GetDistance(o->GetPosition()) : -1.0f;
            f.keptByD = a && b ? a->GetPosition().GetDistance(b->GetPosition()) : -1.0f;
        }
    }

    std::vector<RE::FormID> Foes() {
        std::vector<RE::FormID> out;
        if (g_run)
            for (const auto& f : g_run->foes) out.push_back(f.id);
        return out;
    }
    bool On() { return g_on.load(); }
    Progress Read() {
        std::lock_guard lk(g_pmx);
        return g_progress;
    }
    void Clear() {
        g_run.reset();
        g_on.store(false);
        g_headSaid = g_crowdBad = false;
        g_styles.clear();
        g_tables.clear();
        g_aiNow = 0.0f;
        std::lock_guard lk(g_pmx);
        g_progress = {};
    }
}
