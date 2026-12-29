// foe.probe_* (dev builds only; plan foe-ai-from-game 4.2, steered part): ONE spawned foe does through Harbinger what foes rarely do by
// themselves (hold a guard, power attack on cue, stay on one target, stand at a set distance), and FoeProbe.cpp writes what the follower does
// about it and what the hits cost. Lines: Docs/SELFTEST.md section 17. Plan, bounds and pure rules: FoeProbeCalc.h.
//
// In the guard and the power probe the follower is FREE: no temp row (so no exclusive mode) and his IAUS switched on for the run by the dev
// override, because his decision is what is measured. In the pinned and the range probe he runs the test's rows alone: attack, and in the pinned
// one Block above it. His guard and (range) his stand go MFO's own roads (act.block, DevHoldFile), never through apmf/DevFoe.cpp.
#include "selftest/FoeProbe.h"
#include "selftest/FoeProbeCalc.h"
#include "selftest/FoeWatch.h"
#include "selftest/Repeat.h"
#include "apmf/APMFBridge.h"
#include "APMF_API.h"
#include "Config.h"
#include "Followers.h"
#include "Vocabulary.h"   // HealthPct

namespace MFO::SelfTest {

    namespace {
        using namespace Steer;
        using Clock = std::chrono::steady_clock;

        // WORKER. The ten minutes, and how long a probe has waited for a follower with a melee weapon.
        float             g_probeSpent = 0.0f;
        Clock::time_point g_meleeSince{};
        constexpr float   kMeleeWaitSec = 45.0f;

        bool Free(What a_w) { return a_w == What::Guard || a_w == What::Power; }

        // (Scratch: b[0] = a foe was asked, b[1] = the first step ran, b[2] = the follower stands (range), n[1] = the base form's local id, n[2] =
        // when the run was set up, n[3] = when the range probe's fight was first seen, both steady seconds)
        double Secs() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }

        const char* PreProbe(Ctx& c, const Row& r) {
            if (!MayStart(g_probeSpent, r.timeoutSec)) {
                Repeat::Give(r.id, kSpentAll);
                return kSpentAll;
            }
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (c.seenFor < 5.0f) return "5 s in the party";
            if (!c.follower->Is3DLoaded()) return "the follower loaded";
            if (c.inCombat || c.follower->IsInCombat() || !pc || pc->IsInCombat()) return "out of combat";
            if (c.follower->IsOnMount()) return "the follower on foot";
            if (pc->GetPosition().GetDistance(c.follower->GetPosition()) > StrictKit::kPlan.startNear) return "the player near the follower";
            if (Free(r.what) && StrictKit::HeldKind(c.follower) != 0) {   // a melee fighter's reaction is asked: whoever has a melee weapon goes first
                bool other = false;
                for (const auto& h : Followers::g_active) {
                    const auto a = h.get();
                    other = other || (a && a.get() != c.follower && !a->IsDead() && StrictKit::HeldKind(a.get()) == 0);
                }
                const auto now = Clock::now();
                if (g_meleeSince == Clock::time_point{}) g_meleeSince = now;
                if (other && std::chrono::duration<float>(now - g_meleeSince).count() < kMeleeWaitSec) return kWaitMelee;
            }
            return nullptr;
        }
        void FixProbe(Ctx& c, FixtureRequest& q, const Row& r) {
            const auto bases = FoeWatch::BasesFor(r.group);
            c.s->b[0] = !bases.empty();
            c.s->n[2] = Secs();
            if (bases.empty()) return;   // the step closes it as SKIPPED
            if (r.what == What::Pinned) {   // Block above the attack row: BlockClaims.cpp ends every guard and rests after it, so he fights in between
                StrictKit::LendWho(StrictKit::Who::Melee, c.follower, q);
                TempRow block;
                block.cond = Vocab::kCondFoeAny;
                block.act  = Vocab::kActBlock;
                q.rows.insert(q.rows.end() - 1, block);   // LendWho's last row is the attack
            }
            if (r.what == What::Range) StrictKit::LendWho(StrictKit::Who::AsHeld, c.follower, q);
            q.spawn.on              = true;
            q.spawn.natural         = true;   // the runner starts the fight once and lets it be
            q.spawn.steered         = true;
            q.spawn.respawns        = 0;
            q.spawn.count           = 1;
            q.spawn.holdAliveHealth = kTune.lend;
            q.spawn.baseLocal       = bases[Foe::PickIndex(Repeat::Runs(r.id), 3, bases.size())];
            c.s->n[1]               = static_cast<double>(q.spawn.baseLocal);
        }
        Step Closing(Ctx& c, const Row& r, const FoeProbe::Progress& p) {
            c.s->note = p.counted ? "counted" : p.skip.empty() ? "not counted" : "skipped";
            if (!p.skip.empty()) return Step::Info("SKIP: NOT SERVED: SKIPPED, " + p.skip);
            if (p.stillborn) {
                FoeWatch::DropBase(static_cast<RE::FormID>(c.s->n[1]));
                return Step::Retry("the foe was dead as spawned: the base is a corpse's and is not taken again | " + p.text);
            }
            if (!p.counted) return Step::Retry("the run does not count | " + p.text);
            Repeat::Leg(r.id, true);
            return Step::Info("MEASURED " + p.text);
        }
        // What of MFO's own the follower's part needs and this game does not serve; nullptr = nothing is missing.
        const char* FollowerUnserved(Ctx& c, What a_w) {
            if (a_w == What::Pinned) return APMFBridge::CombatMoveUnservedReason(c.id, APMF_API::kCombatMove_Block);
            if (a_w == What::Range) return APMFBridge::MoveOrderUnservedWhy();
            if (!Config::g_iausAvailable.load()) return "the IAUS available (bIausAvailable): his own decisions are what is measured";
            return nullptr;
        }
        Step StepProbe(Ctx& c, const Row& r) {
            if (!c.s->b[0]) {
                spdlog::warn("[probe-run] SKIPPED {}: no base form of Skyrim.esm fits on this list ({}) steered=1", r.id, r.group);
                return Step::Info(std::format("SKIP: NOT SERVED: SKIPPED, no base form of Skyrim.esm fits on this list ({})", r.group));
            }
            if (!c.s->b[1]) {
                c.s->b[1] = true;
                if (const char* no = FollowerUnserved(c, r.what)) return Step::Info(std::string("SKIP: NOT SERVED: SKIPPED, the follower's part: ") + no);
            }
            if (Free(r.what)) SetIausCombatOverride(c.id, true);   // every step, as TestsSweep.cpp does; DownProbe takes it back
            if (IntruderSeen(c.id, c.token)) {
                c.s->note = "void: an intruder";
                return Step::Retry("an intruder joined the fight (" + IntruderNote(c.id) + "): the run is void");
            }
            const auto p = FoeProbe::Read();
            if (p.token != c.token) return Step::Continue();   // the sampler's first frame is still to come
            if (p.over) return Closing(c, r, p);
            if (r.what == What::Range && !c.s->b[2] && p.fights && APMFBridge::InCombat(c.follower)) {   // he stands where he is, under his own strict order
                if (c.s->n[3] <= 0.0) c.s->n[3] = Secs();
                const char* no = APMFBridge::DevHoldFile(c.follower, c.follower->GetPosition(), kTune.leash);
                if (!no) {
                    c.s->b[2] = true;
                    FoeProbe::FollowerStands(c.token);
                } else if (Secs() - c.s->n[3] >= kTune.standWaitSec) {
                    c.s->note = "void: the follower's stand was not taken";
                    return Step::Retry(std::string("the follower's stand order was not taken: ") + no);
                }
            }
            if (const float hp = Vocab::HealthPct(c.follower); hp < 0.5f) {   // he must outlive it; above that his own hits stay readable
                spdlog::info("[probe-claim] run={} sec={:.1f} verb=heal follower from={:.0f}% steered=1", c.token, p.t, 100.0f * hp);
                StrictKit::PostHeal(c.id);
            }
            return Step::Continue();
        }
        Step TimeoutProbe(Ctx& c, const Row& r) {
            const auto p = FoeProbe::Read();
            if (p.token == c.token && p.over) return Closing(c, r, p);
            c.s->note = "void: the sampler did not close the run";
            return Step::Retry(c.s->note);
        }
        // EVERY end of the run (the runner calls it on each): the claims go here and now. Not while the world is replaced: Clear does it then.
        void DownProbe(RE::FormID a_id, Scratch& a_s) {
            ClearIausCombatOverride(a_id);
            if (a_s.b[2])   // his stand, if it is still the test's own (a stale handle at a load is a no-op, as in TestsStrict.cpp)
                if (const auto v = APMFBridge::DevHoldRead(a_id); v.stands && v.v.client == APMFBridge::OrderClient::Dev) APMFBridge::DevHoldRelease(a_id);
            if (!WorldReplacing()) APMFBridge::ReleaseBlock(a_id, "the probe is over");   // no request of his out = nothing is sent
            // b[0]: a run that asked for no foe (no base form) is no spawn run and may stand beside another follower's probe, whose claims are not its own.
            if (!WorldReplacing() && a_s.b[0]) FoeProbe::End(a_id, a_s.note.empty() ? "void: the runner ended it" : a_s.note);
            if (a_s.n[2] > 0.0) g_probeSpent += static_cast<float>(Secs() - a_s.n[2]) + (a_s.b[1] ? kTune.gapSec : 0.0f);   // also an intruder's hold before the first step
        }

        template <std::size_t I>
        void RegisterOne() {
            Register({ kProbes[I].id, "foe-ai plan 4.2 (steered)",
                       "(self-setup) any follower beside the player, a place where a foe may be spawned, Harbinger ABI 48: the foe is steered through it",
                       kProbes[I].timeoutSec, [](Ctx& c) { return PreProbe(c, kProbes[I]); }, [](Ctx& c, FixtureRequest& q) { FixProbe(c, q, kProbes[I]); },
                       [](Ctx& c) { return StepProbe(c, kProbes[I]); }, [](Ctx& c) { return TimeoutProbe(c, kProbes[I]); }, &DownProbe });
        }
        template <std::size_t... I>
        void RegisterEach(std::index_sequence<I...>) { (RegisterOne<I>(), ...); }
    }

    void RegisterFoeProbe() { RegisterEach(std::make_index_sequence<std::size(kProbes)>{}); }

    void ClearFoeProbeState() {
        FoeProbe::Clear();
        g_probeSpent = 0.0f;
        g_meleeSince = {};
    }
}
