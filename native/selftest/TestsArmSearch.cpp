// arm.search (dev builds only; Docs/SELFTEST.md section 16; iaus-five plan slice F5-R3): what a fighter without a weapon does when one lies near.
//
// The game's own search is a node of the combat behaviour tree (Docs/research/2026-12/weapon-search-re.md). Its choice sits on the behaviour
// thread's own stack, so it cannot be read from here without a new hook, and none is made. What is seen from outside: his way to the weapon, his
// animation events, the game's own events for "used", "changed owner" and "equipped", and his first blow. When he SET OFF is inferred from his feet.
//
// THE SCENE: one bandit is placed by the runner and set on the follower; his weapons are taken off him; one iron sword is laid on ground he can walk
// to, owned by his own base so that nobody of the party takes it. Up to kTrials times. NOTHING STEERS HIM. Afterwards the sword is taken away
// wherever it is. MAIN THREAD: everything but the step and the three event sinks.
//
// arm.follower: the same question for a FOLLOWER, the one under test. His own weapons go into the followers' MFO chest for the run (ledger "stow",
// Fixtures.cpp: given back on every end, and after a load), two swords are laid near him (an unowned one, and nearer to him one owned by a stranger's
// base that nobody here is), a weak foe is set on him, and he is only watched. MFO's own roads are off for the run (a temp row that never fires,
// and his equip claim released), so only the game acts.
#include "selftest/ArmCalc.h"
#include "selftest/SelfTest_internal.h"
#include "Forms.h"   // g_storageChest
#include "MainThread.h"
#include "NavWalk.h"
#include "Papyrus.h"
#include "apmf/APMFBridge.h"
#include "Vocabulary.h"

#include <array>
#include <cmath>

namespace MFO::SelfTest {

    namespace {
        namespace RC = ArmCalc;
        constexpr RE::FormID kBandit = 0x0003DE72;   // Skyrim.esm NPC_ EncBandit01Melee2HBerserkRedguardM (esp_inspect.py on the master, 2026-12-24): no shield
        constexpr int        kTrials = 3;
        constexpr double     kDisarmSec = 4.0, kTrialSec = 40.0, kAfterSec = 4.0, kLookSec = 0.1, kLineSec = 0.5;
        constexpr float      kWalkMin = 220.0f, kWalkMax = 480.0f;
        constexpr int        kRemoveLag = 30, kRemoveMax = 600;   // frames between "disabled seen" and the delete (Fixtures.cpp's phased teardown)

        double NowSec() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

        // ── what the sinks write (any thread: plain atomics, fixed size, no lock, no allocation) ──
        struct Tag { std::atomic<bool> ready{ false }; double t = 0.0; char text[48]{}; };
        struct Watch {
            std::atomic<RE::FormID> foe{ 0 }, sword{ 0 }, ref{ 0 };   // 0 = nobody is watched
            std::atomic<double>     used{ 0.0 }, taken{ 0.0 }, worn{ 0.0 };
            std::atomic<RE::FormID> takenBy{ 0 };
            std::array<Tag, 96>     tag;
            std::atomic<std::size_t> tags{ 0 };
            void Reset() {
                foe = 0;
                sword = 0;
                ref = 0;
                used = 0.0;
                taken = 0.0;
                worn = 0.0;
                takenBy = 0;
                for (auto& t : tag) t.ready = false;
                tags = 0;
            }
        };
        Watch g_w;
        void Once(std::atomic<double>& a_at) {
            double none = 0.0;
            a_at.compare_exchange_strong(none, NowSec());
        }

        class ArmSink final : public RE::BSTEventSink<RE::TESActivateEvent>,
                              public RE::BSTEventSink<RE::TESContainerChangedEvent>,
                              public RE::BSTEventSink<RE::TESEquipEvent>,
                              public RE::BSTEventSink<RE::BSAnimationGraphEvent> {
        public:
            static ArmSink* GetSingleton() { static ArmSink s; return &s; }
            RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* e, RE::BSTEventSource<RE::TESActivateEvent>*) override {
                const auto foe = g_w.foe.load();
                if (foe && e && e->objectActivated && e->actionRef && e->actionRef->GetFormID() == foe && e->objectActivated->GetFormID() == g_w.ref.load()) Once(g_w.used);
                return RE::BSEventNotifyControl::kContinue;
            }
            RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* e, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override {
                const auto foe = g_w.foe.load();
                if (!foe || !e || e->oldContainer != 0 || e->newContainer == 0 || e->baseObj != g_w.sword.load() || g_w.ref.load() == 0) return RE::BSEventNotifyControl::kContinue;
                // Somebody else's iron sword from the ground is not this one: his own pick-up always is, another's only when the event names our reference.
                const auto ref = e->reference.get();
                if (e->newContainer != foe && !(ref && ref->GetFormID() == g_w.ref.load())) return RE::BSEventNotifyControl::kContinue;
                RE::FormID none = 0;
                if (g_w.takenBy.compare_exchange_strong(none, e->newContainer)) Once(g_w.taken);
                return RE::BSEventNotifyControl::kContinue;
            }
            RE::BSEventNotifyControl ProcessEvent(const RE::TESEquipEvent* e, RE::BSTEventSource<RE::TESEquipEvent>*) override {
                const auto foe = g_w.foe.load();
                if (foe && e && e->equipped && e->actor && e->actor->GetFormID() == foe && e->baseObject == g_w.sword.load()) Once(g_w.worn);
                return RE::BSEventNotifyControl::kContinue;
            }
            RE::BSEventNotifyControl ProcessEvent(const RE::BSAnimationGraphEvent* e, RE::BSTEventSource<RE::BSAnimationGraphEvent>*) override {
                const auto foe = g_w.foe.load();
                if (!foe || !e || !e->holder || e->holder->GetFormID() != foe) return RE::BSEventNotifyControl::kContinue;
                const char* text = e->tag.c_str();
                if (!text || RC::IsNoise(text)) return RE::BSEventNotifyControl::kContinue;
                const auto i = g_w.tags.fetch_add(1);
                auto&      t = g_w.tag[i % g_w.tag.size()];   // a ring: the last ones count
                t.ready = false;
                t.t     = NowSec();
                std::size_t n = 0;
                for (; n + 1 < sizeof(t.text) && text[n]; ++n) t.text[n] = text[n];
                t.text[n] = 0;
                t.ready   = true;
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        void Listen(RE::Actor* a_foe, bool a_on) {   // MAIN THREAD. His graphs, while he is watched (Diagnostics.cpp has the pattern)
            static bool s_events = false;
            if (auto* h = RE::ScriptEventSourceHolder::GetSingleton(); h && !s_events) {
                h->AddEventSink<RE::TESActivateEvent>(ArmSink::GetSingleton());
                h->AddEventSink<RE::TESContainerChangedEvent>(ArmSink::GetSingleton());
                h->AddEventSink<RE::TESEquipEvent>(ArmSink::GetSingleton());
                s_events = true;   // they stay for the session and do nothing while nobody is watched
            }
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> mgr;
            if (!a_foe || !a_foe->GetAnimationGraphManager(mgr) || !mgr) return;
            for (auto& g : mgr->graphs) {
                if (!g) continue;
                auto* src = static_cast<RE::BSTEventSource<RE::BSAnimationGraphEvent>*>(g.get());
                if (a_on) src->AddEventSink(ArmSink::GetSingleton());
                else src->RemoveEventSink(ArmSink::GetSingleton());
            }
        }

        // ── the sword ──
        // Phased like the runner's foes: Disable only QUEUES a task, so the delete waits until the disabling has been seen for a while.
        void Remove(RE::ObjectRefHandle a_ref, int a_frame = 0, int a_seenAt = -1) {
            const auto r = a_ref.get();
            if (!r || r->IsDeleted()) return;
            if (a_frame == 0) { MainThread::NoteEngineWrite("arm.search sword away"); r->Disable(); }
            if (a_seenAt < 0 && r->IsDisabled()) a_seenAt = a_frame;
            if (a_seenAt >= 0 && a_frame >= a_seenAt + kRemoveLag) { r->SetDelete(true); return; }
            if (a_frame >= kRemoveMax) { spdlog::error("[arm] the sword {:08X} was not disabled after {} frames: left there", r->GetFormID(), a_frame); return; }
            MainThread::Post([a_ref, a_frame, a_seenAt]() { Remove(a_ref, a_frame + 1, a_seenAt); });
        }
        RE::ObjectRefHandle Lay(RE::Actor* a_foe, RE::Actor* a_fol, RE::TESBoundObject* a_sword, float& a_walk, std::string& a_why) {
            const auto       pts  = NavWalk::WalkPoints(a_foe, a_fol, kWalkMax, a_why);
            const auto       fol  = a_fol->GetPosition();
            const auto*      best = static_cast<const NavWalk::NavPoint*>(nullptr);
            float            bestD = -1.0f;
            for (const auto& p : pts) {   // off the follower: the fight should not stand on it
                if (p.walk < kWalkMin) continue;
                const float d = std::min(p.p.GetDistance(fol), 600.0f);
                if (d > bestD) { best = &p; bestD = d; }
            }
            if (!best) return {};
            MainThread::NoteEngineWrite("arm.search sword");
            const auto ref = a_foe->PlaceObjectAtMe(a_sword, false);
            if (!ref) { a_why = "the sword could not be placed"; return {}; }
            ref->extraList.SetOwner(a_foe->GetActorBase());   // his own: no follower takes it, he may
            ref->SetPosition({ best->p.x, best->p.y, best->p.z + 12.0f });
            a_walk = best->walk;
            return ref->GetHandle();
        }
        // Every weapon, arrow and bolt he has. Returns how many kinds.
        int Disarm(RE::Actor* a_foe) {
            int n = 0;
            for (const auto& [obj, entry] : a_foe->GetInventory([](RE::TESBoundObject& o) { return o.IsWeapon() || o.IsAmmo(); })) {
                if (!obj || entry.first <= 0) continue;
                a_foe->RemoveItem(obj, entry.first, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
                ++n;
            }
            return n;
        }
        bool HasWeapon(RE::Actor* a) {
            for (const bool left : { false, true })
                if (const auto* o = a->GetEquippedObject(left); o && o->As<RE::TESObjectWEAP>() && !o->As<RE::TESObjectWEAP>()->IsHandToHandMelee()) return true;
            return false;
        }

        // ── one run ──
        enum class At : std::uint8_t { Disarm, Watch, After };
        struct Job {
            RE::FormID follower = 0, foe = 0;
            At         at = At::Disarm;
            int        trial = 0, valid = 0, took = 0, animated = 0;
            double     t0 = 0.0, nextLook = 0.0, nextLine = 0.0, swing = 0.0;
            RE::ObjectRefHandle sword;
            float      walk = 0.0f, gap0 = 0.0f, foeGap0 = 0.0f, reach = -1.0f;
            int        fists = 0, looks = 0, inFight = 0, taken = 0;
            bool       attacking = false, disarmed = false;
            std::vector<RC::Look> path;
            std::string summary, why;
            std::atomic<bool> stop{ false }, done{ false };
        };
        std::shared_ptr<Job> g_job;   // WORKER

        // MAIN THREAD. The sword leaves the world: off the ground, or out of the pocket of whoever of the party took it (the foe goes with his own).
        void Tidy(Job& j) {
            const auto by = g_w.takenBy.load(), sword = g_w.sword.load();
            auto*      foe = RE::TESForm::LookupByID<RE::Actor>(j.foe);
            g_w.foe = 0;
            Listen(foe, false);
            if (by && by != j.foe)
                if (auto* a = RE::TESForm::LookupByID<RE::Actor>(by); a && sword) {
                    if (auto* o = RE::TESForm::LookupByID<RE::TESBoundObject>(sword)) a->RemoveItem(o, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
                    spdlog::warn("[arm] {:08X} took the test's sword: it is taken back", by);
                }
            if (!by) Remove(j.sword);
            j.sword = {};
        }

        void EndTrial(Job& j, bool a_valid, const char* a_note) {
            g_w.foe = 0;   // the sinks stop writing before their notes are read
            const auto after = [&](double t) { return t > 0.0 ? static_cast<float>(t - j.t0) : -1.0f; };
            RC::Facts f;
            f.took  = g_w.takenBy.load() == j.foe && j.foe != 0;
            f.other = g_w.takenBy.load() != 0 && !f.took;
            f.valid = a_valid && j.looks > 0 && 2 * j.inFight >= j.looks;
            f.way   = RC::ApproachOf(j.path);
            const auto  out  = RC::OutOf(f);
            const float took = after(g_w.taken.load()), used = after(g_w.used.load());
            // The animation events between reaching it and having it.
            int         tags = 0;
            std::string text;
            if (f.took) {
                std::vector<std::pair<double, const char*>> seen;
                for (const auto& t : g_w.tag)
                    if (t.ready && t.t >= j.t0 + (j.reach >= 0.0f ? j.reach : std::max(0.0f, took - 3.0f)) && t.t <= j.t0 + took + 1.0) seen.emplace_back(t.t, t.text);
                std::sort(seen.begin(), seen.end());
                for (const auto& [t, s] : seen) {
                    if (t <= j.t0 + took) ++tags;
                    if (text.size() < 400) text += std::format("{}{}@{:.2f}", text.empty() ? "" : ",", s, t - j.t0);
                }
            }
            if (out != RC::Out::Void) ++j.valid;
            j.took += f.took ? 1 : 0;
            j.animated += tags > 0 ? 1 : 0;
            const auto line = std::format("trial={} out={} way={:.0f} gap={:.0f} foeGap={:.0f} setOff={:.1f} (inferred) reach={:.1f} used={:.1f} took={:.1f} worn={:.1f} "
                                          "swing={:.1f} fists={} turnedBack={} nearest={:.0f} animEvents={} note={}",
                                          j.trial, RC::kOutName[static_cast<std::size_t>(out)], j.walk, j.gap0, j.foeGap0, f.way.start, j.reach, used, took,
                                          after(g_w.worn.load()), after(j.swing), j.fists, f.way.turnedBack, f.way.nearest, tags, a_note);
            spdlog::info("[arm] {:08X} foe={:08X} {}", j.follower, j.foe, line);
            if (!text.empty()) spdlog::info("[arm] {:08X} foe={:08X} trial={} events={}", j.follower, j.foe, j.trial, text);
            j.summary += (j.summary.empty() ? "" : " | ") + std::format("{}: {} (set off {:.1f}, had it {:.1f}, first blow {:.1f}, {} animation events)", j.trial,
                                                                        RC::kOutName[static_cast<std::size_t>(out)], f.way.start, took, after(j.swing), tags);
            Tidy(j);
        }

        void Frame(std::shared_ptr<Job> j) {
            const double now = NowSec();
            auto*        foe = RE::TESForm::LookupByID<RE::Actor>(j->foe);
            auto*        fol = RE::TESForm::LookupByID<RE::Actor>(j->follower);
            const bool   laid = j->at != At::Disarm;
            if (j->stop) { if (laid) Tidy(*j); return; }
            const auto again = [&] { MainThread::Post([j]() { Frame(j); }); };
            if (!foe || !fol || foe->IsDead() || !foe->Is3DLoaded()) {
                j->why = "the foe died or went away";
                if (laid) EndTrial(*j, false, "the foe died or went away");
                j->done = true;
                return;
            }
            if (j->at == At::Disarm) {
                if (!j->disarmed) {
                    j->disarmed = true;
                    MainThread::NoteEngineWrite("arm.search disarm");
                    const int n = Disarm(foe);
                    spdlog::info("[arm] {:08X} foe={:08X} trial={} disarmed kinds={}", j->follower, j->foe, j->trial, n);
                }
                if (HasWeapon(foe) || !foe->IsInCombat()) {
                    if (now - j->t0 > kDisarmSec * 3.0) { j->why = HasWeapon(foe) ? "his weapon would not come off" : "he was not in the fight"; j->done = true; return; }
                    again();
                    return;
                }
                auto* sword = RE::TESForm::LookupByID<RE::TESBoundObject>(VanillaForm(StrictKit::kIronSword));
                std::string why;
                g_w.Reset();
                j->sword = sword ? Lay(foe, fol, sword, j->walk, why) : RE::ObjectRefHandle{};
                const auto ref = j->sword.get();
                if (!ref) { j->why = "no place for the sword: " + why; j->done = true; return; }
                j->path.clear();
                j->t0 = NowSec();
                j->nextLook = j->nextLine = j->swing = 0.0;
                j->reach  = -1.0f;
                j->fists  = j->looks = j->inFight = 0;
                j->gap0    = foe->GetPosition().GetDistance(ref->GetPosition());
                j->foeGap0 = foe->GetPosition().GetDistance(fol->GetPosition());
                g_w.sword = sword->GetFormID();
                g_w.ref   = ref->GetFormID();
                Listen(foe, true);
                g_w.foe = j->foe;   // last: from here on the sinks count
                j->at   = At::Watch;
                again();
                return;
            }
            // Watch / After: blows every frame, his way ten times a second, a line twice a second.
            const auto* st     = foe->AsActorState();
            const bool  attack = st && st->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone;
            const double taken = g_w.taken.load();
            if (attack && !j->attacking) {
                if (taken > 0.0) { if (!(j->swing > 0.0)) j->swing = now; }
                else ++j->fists;
            }
            j->attacking = attack;
            const auto ref = j->sword.get();
            if (now >= j->nextLook) {
                j->nextLook = now + kLookSec;
                ++j->looks;
                j->inFight += foe->IsInCombat() ? 1 : 0;
                if (ref && !(taken > 0.0)) {
                    const float gap = foe->GetPosition().GetDistance(ref->GetPosition());
                    const float t   = static_cast<float>(now - j->t0);
                    j->path.push_back({ t, gap });
                    if (j->reach < 0.0f && gap <= 120.0f) j->reach = t;
                }
                if (now >= j->nextLine) {
                    j->nextLine = now + kLineSec;
                    RE::NiPoint3 v{};
                    foe->GetLinearVelocity(v);
                    spdlog::info("[arm-way] {:08X} trial={} t={:.1f} gap={:.0f} foeGap={:.0f} speed={:.0f} attack={} fight={} armed={}", j->foe, j->trial, now - j->t0,
                                 j->path.empty() ? -1.0f : j->path.back().gap, foe->GetPosition().GetDistance(fol->GetPosition()), std::hypot(v.x, v.y), attack ? 1 : 0,
                                 foe->IsInCombat() ? 1 : 0, HasWeapon(foe) ? 1 : 0);
                }
            }
            const RE::FormID by = g_w.takenBy.load();
            if (by && by != j->foe) EndTrial(*j, true, "taken by another");
            else if (taken > 0.0 && (j->swing > 0.0 || now - taken > kAfterSec)) EndTrial(*j, true, "-");
            else if (now - j->t0 > kTrialSec && !(taken > 0.0)) EndTrial(*j, true, "time is up");
            else { again(); return; }
            if (++j->trial > kTrials) { j->done = true; return; }
            j->at        = At::Disarm;
            j->disarmed = false;
            j->t0        = NowSec();
            again();
        }

        const char* PreArm(Ctx& c) {
            auto* pc = RE::PlayerCharacter::GetSingleton();
            if (c.seenFor < 5.0f) return "5 s in the party";
            if (!c.follower->Is3DLoaded()) return "the follower loaded";
            if (c.inCombat || !pc || pc->IsInCombat()) return "no fight going on";
            if (c.follower->IsOnMount()) return "the follower on foot";
            if (pc->GetPosition().GetDistance(c.follower->GetPosition()) > StrictKit::kPlan.startNear) return "the player near the follower";
            return nullptr;
        }
        void FixArm(Ctx& c, FixtureRequest& q) {
            StrictKit::LendWho(StrictKit::Who::AsHeld, c.follower, q);
            q.spawn.on        = true;
            q.spawn.baseLocal = kBandit;
            q.spawn.respawns  = 1;
        }
        Step Verdict(const Job& j) {
            const auto text = std::format("{} counted trials, {} times he took the weapon, {} times with animation events before he had it. {}{}", j.valid, j.took, j.animated,
                                          j.summary, j.why.empty() ? "" : "; ended: " + j.why);
            return j.valid ? Step::Info(text) : Step::Retry("no trial counted: " + text);
        }
        Step StepArm(Ctx& c) {
            if (!g_job) {
                if (!c.hostile || !c.inCombat) return c.elapsed > 30.0f ? Step::Retry("no fight began") : Step::Continue();
                g_job           = std::make_shared<Job>();
                g_job->follower = c.id;
                g_job->foe      = c.hostile->GetFormID();
                g_job->trial    = 1;
                g_job->t0       = NowSec();
                MainThread::Post([j = g_job]() { Frame(j); });
                return Step::Continue();
            }
            return g_job->done ? Verdict(*g_job) : Step::Continue();
        }
        void TeardownArm(RE::FormID, Scratch&) {
            if (g_job) g_job->stop = true;   // the next frame takes the sword away and stops listening
            g_job = nullptr;
        }

        // ── arm.follower ──
        constexpr double kFolTrialSec = 40.0, kFolFightSec = 10.0, kFolAwaySec = 6.0;
        constexpr float  kFolWalkMin = 150.0f, kFolWalkMax = 450.0f, kSwordsApart = 200.0f;
        constexpr float  kNoLooseWithin = 2500.0f;   // the game's search reaches 2048 at most: no weapon of the world may lie there
        enum : int { kUnowned = 0, kOwned = 1 };

        struct FolWatch {   // what the sink writes (any thread)
            std::atomic<RE::FormID> fol{ 0 }, sword{ 0 };   // fol 0 = nobody is watched
            std::array<std::atomic<RE::FormID>, 2> ref{};
            std::array<std::atomic<bool>, 2>       used{}, moved{};
            std::atomic<RE::FormID>                other{ 0 };   // somebody else who took one of the two
            void Reset() {
                fol = 0;
                sword = 0;
                for (auto& r : ref) r = 0;
                for (auto& u : used) u = false;
                for (auto& m : moved) m = false;
                other = 0;
            }
        };
        FolWatch g_f;

        class FolSink final : public RE::BSTEventSink<RE::TESActivateEvent>, public RE::BSTEventSink<RE::TESContainerChangedEvent> {
        public:
            static FolSink* GetSingleton() { static FolSink s; return &s; }
            RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* e, RE::BSTEventSource<RE::TESActivateEvent>*) override {
                const auto fol = g_f.fol.load();
                if (fol && e && e->objectActivated && e->actionRef && e->actionRef->GetFormID() == fol)
                    for (int i = 0; i < 2; ++i)
                        if (e->objectActivated->GetFormID() == g_f.ref[i].load()) g_f.used[i] = true;
                return RE::BSEventNotifyControl::kContinue;
            }
            RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* e, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override {
                const auto fol = g_f.fol.load();
                if (!fol || !e || e->oldContainer != 0 || e->newContainer == 0 || e->baseObj != g_f.sword.load()) return RE::BSEventNotifyControl::kContinue;
                const auto ref = e->reference.get();
                for (int i = 0; ref && i < 2; ++i) {
                    if (ref->GetFormID() != g_f.ref[i].load()) continue;
                    if (e->newContainer == fol) g_f.moved[i] = true;
                    else g_f.other = e->newContainer;
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        void ListenFol() {   // MAIN THREAD. Once a session: they do nothing while nobody is watched
            static bool s_on = false;
            if (auto* h = RE::ScriptEventSourceHolder::GetSingleton(); h && !s_on) {
                h->AddEventSink<RE::TESActivateEvent>(FolSink::GetSingleton());
                h->AddEventSink<RE::TESContainerChangedEvent>(FolSink::GetSingleton());
                s_on = true;
            }
        }

        enum class FolAt : std::uint8_t { Stow, Lay, Watch };
        struct FolJob {
            RE::FormID    follower = 0, foe = 0;
            std::uint32_t token = 0;
            FolAt         at = FolAt::Stow;
            double        t0 = 0.0, nextLook = 0.0, had = -1.0, swing = -1.0, reach = -1.0;
            std::array<RE::ObjectRefHandle, 2>    sword;
            std::array<RE::NiPoint3, 2>           spot{};
            std::array<float, 2>                  walk{};
            std::array<std::vector<RC::Look>, 2>  path;
            std::vector<std::pair<RE::FormID, int>> stowed;
            RE::FormID    place = 0;   // the player's worldspace, or interior cell, at the start
            float         foeGap = -1.0f;
            int           looks = 0, inFight = 0, spells = 0;
            bool          ownedCrime = false, attacking = false;
            std::string   line, why;
            std::atomic<bool> roadsOff{ true }, stop{ false }, done{ false };
        };
        std::shared_ptr<FolJob> g_fol;   // WORKER
        std::atomic<bool>       g_folSaved{ false };

        RE::FormID PlaceOf(RE::Actor* a) {
            const auto* cell = a->GetParentCell();
            if (cell && cell->IsInteriorCell()) return cell->GetFormID();
            const auto* ws = a->GetWorldspace();
            return ws ? ws->GetFormID() : 0;
        }
        void LedgerAdd(const FolJob& j, FixtureKind a_kind, RE::FormID a_form, int a_added, int a_before) {
            std::lock_guard lk(g_mx);   // the runner's ledger: a save carries it, every end of the run and every load takes it back
            g_ledger.push_back({ j.token, "arm.follower", j.follower, a_kind, a_form, a_added, a_before });
        }
        bool Loose(RE::Actor* a_fol) {
            bool  found = false;
            auto* tes = RE::TES::GetSingleton();
            if (tes)
                tes->ForEachReferenceInRange(a_fol, kNoLooseWithin, [&](RE::TESObjectREFR* r) {
                    const auto* base = r ? r->GetBaseObject() : nullptr;
                    found = base && base->IsWeapon() && !r->IsDisabled() && !r->IsDeleted();
                    return found ? RE::BSContainer::ForEachResult::kStop : RE::BSContainer::ForEachResult::kContinue;
                });
            return found || !tes;
        }
        // Two spots he can walk to, away from the foe, apart from each other; the nearer one is the OWNED sword's: passing it over says something.
        bool Spots(FolJob& j, RE::Actor* a_fol, RE::Actor* a_foe, std::string& a_why) {
            auto       pts = NavWalk::WalkPoints(a_fol, a_foe, kFolWalkMax, a_why);
            const auto foe = a_foe->GetPosition();
            std::erase_if(pts, [](const NavWalk::NavPoint& p) { return p.walk < kFolWalkMin; });
            std::sort(pts.begin(), pts.end(), [&](const auto& x, const auto& y) { return x.p.GetDistance(foe) > y.p.GetDistance(foe); });
            for (std::size_t i = 1; i < pts.size(); ++i) {
                if (pts[i].p.GetDistance(pts[0].p) < kSwordsApart) continue;
                const bool firstNearer = pts[0].walk <= pts[i].walk;
                const auto& owned   = firstNearer ? pts[0] : pts[i];
                const auto& unowned = firstNearer ? pts[i] : pts[0];
                j.spot = { unowned.p, owned.p };
                j.walk = { unowned.walk, owned.walk };
                return true;
            }
            a_why = "no two places for the swords: " + a_why;
            return false;
        }
        // Checks first, so he is not disarmed for a run that cannot happen. Then each weapon: ledger row, then the move.
        bool StowWeapons(FolJob& j, RE::Actor* a_fol, RE::Actor* a_foe) {
            auto* chest = Forms::g_storageChest;
            if (!chest) { j.why = "MFO.esp 0x919 MFO_StorageChestRef did not resolve"; return false; }
            if (Loose(a_fol)) { j.why = "a weapon of the world lies within reach of the game's search: he could take something that is not the test's"; return false; }
            std::vector<std::pair<RE::TESBoundObject*, int>> his;
            for (const auto& [obj, n] : a_fol->GetInventoryCounts([](RE::TESBoundObject& o) { return o.IsWeapon(); })) {
                const auto* w = obj ? obj->As<RE::TESObjectWEAP>() : nullptr;
                if (!w || n <= 0 || !w->GetPlayable() || w->IsBound()) continue;
                if ((obj->GetFormID() >> 24) == 0xFF) { j.why = std::format("his '{}' is a runtime form the ledger cannot keep", FormName(obj->GetFormID())); return false; }
                if (StowCount(chest, obj) > 0) { j.why = std::format("the MFO chest already holds a '{}': the way back would not be his copy", FormName(obj->GetFormID())); return false; }
                his.emplace_back(obj, n);
            }
            if (his.empty()) { j.why = "he has no weapon to put away"; return false; }
            if (!Spots(j, a_fol, a_foe, j.why)) return false;
            MainThread::NoteEngineWrite("arm.follower stow");
            for (const auto& [obj, n] : his) {
                LedgerAdd(j, FixtureKind::Stow, obj->GetFormID(), n, n);
                j.stowed.emplace_back(obj->GetFormID(), n);
                if (!Papyrus::DispatchMoveItem(a_fol, obj, n, chest)) { j.why = std::format("'{}' could not be moved to the MFO chest", FormName(obj->GetFormID())); return false; }
                spdlog::info("[arm-f] {:08X} puts away '{}' x{} for the run", j.follower, FormName(obj->GetFormID()), n);
            }
            return true;
        }
        bool LaySwords(FolJob& j, RE::Actor* a_fol, RE::Actor* a_foe) {
            const auto id     = VanillaForm(StrictKit::kIronSword);
            auto*      sword  = id ? RE::TESForm::LookupByID<RE::TESBoundObject>(id) : nullptr;
            auto*      owner  = RE::TESForm::LookupByID<RE::TESNPC>(VanillaForm(StrictKit::kArcher));   // a base nobody here is, in no crime faction
            if (!sword || !owner) { j.why = "the iron sword or the stranger's base does not resolve"; return false; }
            if (StowCount(a_fol, sword) != 0) { j.why = "he still has an iron sword"; return false; }
            LedgerAdd(j, FixtureKind::Item, id, 2, 0);   // whatever of the two ends up in his pack goes away with the run
            g_f.sword = id;
            MainThread::NoteEngineWrite("arm.follower swords");
            for (int i = 0; i < 2; ++i) {
                const auto ref = a_fol->PlaceObjectAtMe(sword, false);
                if (!ref) { j.why = "a sword could not be placed"; return false; }
                j.sword[i] = ref->GetHandle();
                if (i == kOwned) ref->extraList.SetOwner(owner);
                ref->SetPosition({ j.spot[i].x, j.spot[i].y, j.spot[i].z + 12.0f });
                g_f.ref[i] = ref->GetFormID();
            }
            const auto owned = j.sword[kOwned].get(), unowned = j.sword[kUnowned].get();
            if (!owned || !unowned) { j.why = "a sword is gone as it was placed"; return false; }
            j.ownedCrime = owned->IsCrimeToActivate();
            if (unowned->IsCrimeToActivate()) { j.why = "this place has an owner: the unowned sword would be somebody's"; return false; }
            ListenFol();
            g_f.fol  = j.follower;   // last: from here on the sinks count
            j.foeGap = a_foe->GetPosition().GetDistance(a_fol->GetPosition());
            j.place  = PlaceOf(RE::PlayerCharacter::GetSingleton());
            return true;
        }
        // The swords leave the world. One he holds goes with the ledger's "item" row; one somebody else took is taken back here.
        void TidyFol(FolJob& j) {
            const auto other = g_f.other.load(), sword = g_f.sword.load();
            g_f.fol = 0;
            if (other)
                if (auto* a = RE::TESForm::LookupByID<RE::Actor>(other))
                    if (auto* o = RE::TESForm::LookupByID<RE::TESBoundObject>(sword)) {
                        a->RemoveItem(o, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
                        spdlog::warn("[arm-f] {:08X} took one of the test's swords: it is taken back", other);
                    }
            for (int i = 0; i < 2; ++i) {
                if (!g_f.used[i].load() && !g_f.moved[i].load()) Remove(j.sword[i]);
                j.sword[i] = {};
            }
        }
        void EndFol(FolJob& j, RE::Actor* a_fol, const char* a_note) {
            auto* sword = RE::TESForm::LookupByID<RE::TESBoundObject>(g_f.sword.load());
            std::array<RC::Sign, 2> sign;
            bool has = false;
            if (sword && a_fol) {
                const auto inv = a_fol->GetInventory([sword](RE::TESBoundObject& o) { return &o == sword; });
                if (const auto it = inv.find(sword); it != inv.end() && it->second.first > 0) {
                    has = true;
                    const auto* entry = it->second.second.get();
                    if (entry && entry->extraLists)
                        for (auto* x : *entry->extraLists)
                            if (x && x->GetOwner() && x->GetOwner()->GetFormID() == VanillaForm(StrictKit::kArcher)) sign[kOwned].stamp = true;
                }
            }
            for (int i = 0; i < 2; ++i) {
                const auto ref = j.sword[i].get();
                sign[i].used  = g_f.used[i].load();
                sign[i].moved = g_f.moved[i].load();
                sign[i].gone  = !ref || ref->IsDeleted() || ref->IsDisabled();
            }
            const auto take = RC::TakeOf(has, sign[kOwned], sign[kUnowned]);
            const auto u = RC::ApproachOf(j.path[kUnowned]), o = RC::ApproachOf(j.path[kOwned]);
            // Set off: the approach to the sword he took; with none taken, the earlier one that ended near a sword.
            float setOff = -1.0f;
            const auto Consider = [&](const RC::Approach& a, bool a_taken) {
                if (a.start >= 0.0f && (a_taken || (take == RC::Take::None && a.nearest <= 160.0f)) && (setOff < 0.0f || a.start < setOff)) setOff = a.start;
            };
            Consider(u, take == RC::Take::Unowned || take == RC::Take::Both || take == RC::Take::Unknown);
            Consider(o, take == RC::Take::Owned || take == RC::Take::Both || take == RC::Take::Unknown);
            const bool valid = has || (j.looks > 0 && 2 * j.inFight >= j.looks);
            std::string put;
            for (const auto& [id, n] : j.stowed) put += std::format("{}{:08X}x{}", put.empty() ? "" : ",", id, n);
            j.line = std::format("setOff={:.1f} (inferred) took={} ownedTaken={} reach={:.1f} had={:.1f} swing={:.1f} walkUnowned={:.0f} walkOwned={:.0f} "
                                 "nearUnowned={:.0f} nearOwned={:.0f} foeGap={:.0f} watched={:.1f} inFight={}/{} roadsOff={} ownedCrime={} stowed={} spells={} by={:08X} "
                                 "valid={} note={}",
                                 setOff, RC::kTakeName[static_cast<std::size_t>(take)], RC::OwnedTaken(take), j.reach, j.had, j.swing, j.walk[kUnowned], j.walk[kOwned],
                                 u.nearest, o.nearest, j.foeGap, NowSec() - j.t0, j.inFight, j.looks, j.roadsOff ? 1 : 0, j.ownedCrime ? 1 : 0, put, j.spells,
                                 g_f.other.load(), valid ? 1 : 0, a_note);
            spdlog::info("[arm-f] {:08X} foe={:08X} {}", j.follower, j.foe, j.line);
            if (!valid) j.why = "he was not in the fight for half the time";
            TidyFol(j);
        }

        void FolFrame(std::shared_ptr<FolJob> j) {
            const double now = NowSec();
            auto*        fol = RE::TESForm::LookupByID<RE::Actor>(j->follower);
            auto*        foe = RE::TESForm::LookupByID<RE::Actor>(j->foe);
            auto*        pc  = RE::PlayerCharacter::GetSingleton();
            const auto   end = [&](const char* a_why) {
                if (j->at == FolAt::Watch) EndFol(*j, fol, a_why);
                else TidyFol(*j);
                if (j->why.empty() && j->at != FolAt::Watch) j->why = a_why;
                j->done = true;
            };
            if (j->stop) { TidyFol(*j); return; }
            const auto again = [&] { MainThread::Post([j]() { FolFrame(j); }); };
            if (!fol || !pc || fol->IsDead() || !fol->Is3DLoaded()) { end("the follower died or went away"); return; }
            if (j->at == FolAt::Stow) {
                if (!fol->IsInCombat() || !foe) {
                    if (now - j->t0 > kFolFightSec) { end("he was not in the fight"); return; }
                    again();
                    return;
                }
                if (!StowWeapons(*j, fol, foe)) { end("not run"); return; }
                j->at = FolAt::Lay;
                j->t0 = now;
                again();
                return;
            }
            if (j->at == FolAt::Lay) {
                bool left = false;
                for (const auto& [id, n] : j->stowed)
                    if (auto* o = RE::TESForm::LookupByID<RE::TESBoundObject>(id)) left = left || StowCount(fol, o) > 0;
                if (left || !foe) {
                    if (now - j->t0 > kFolAwaySec) { j->why = "his weapons would not come off"; end("not run"); return; }
                    again();
                    return;
                }
                if (!LaySwords(*j, fol, foe)) { end("not run"); return; }
                j->at = FolAt::Watch;
                j->t0 = NowSec();
                again();
                return;
            }
            if (PlaceOf(pc) != j->place) { end("the cell changed"); return; }
            const auto*  st     = fol->AsActorState();
            const bool   attack = st && st->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone;
            const double t      = now - j->t0;
            if (attack && !j->attacking && j->had >= 0.0 && j->swing < 0.0) j->swing = t;
            j->attacking = attack;
            if (now >= j->nextLook) {
                j->nextLook = now + kLookSec;
                ++j->looks;
                j->inFight += fol->IsInCombat() ? 1 : 0;
                for (const bool leftHand : { false, true })
                    if (const auto* h = fol->GetEquippedObject(leftHand); h && h->As<RE::SpellItem>()) j->spells = 1;
                for (int i = 0; i < 2; ++i) {
                    const auto ref = j->sword[i].get();
                    if (!ref || ref->IsDeleted() || ref->IsDisabled() || j->had >= 0.0) continue;
                    const float gap = fol->GetPosition().GetDistance(ref->GetPosition());
                    j->path[i].push_back({ static_cast<float>(t), gap });
                    if (j->reach < 0.0 && gap <= 120.0f) j->reach = t;
                }
                if (j->had < 0.0)
                    if (auto* sword = RE::TESForm::LookupByID<RE::TESBoundObject>(g_f.sword.load()); sword && StowCount(fol, sword) > 0) j->had = t;
            }
            if (j->had >= 0.0 && (j->swing >= 0.0 || t - j->had > kAfterSec)) end("-");
            else if (t > kFolTrialSec && j->had < 0.0) end("time is up");
            else again();
        }

        const char* PreFol(Ctx& c) {
            if (const char* why = PreArm(c)) return why;
            if (!c.follower->IsEssential() && !c.follower->IsProtected()) return "an essential or protected follower (he fights without his weapons)";
            const auto* held = c.follower->GetEquippedObject(false);
            const auto* w    = held ? held->As<RE::TESObjectWEAP>() : nullptr;
            if (!w || w->IsStaff() || w->IsBound() || w->IsHandToHandMelee()) return "a follower with a weapon of his own in his right hand";
            if (!Forms::g_storageChest) return "MFO.esp 0x919 MFO_StorageChestRef resolvable";
            return nullptr;
        }
        void FixFol(Ctx&, FixtureRequest& q) {
            q.spawn.on       = true;   // the runner's default weak foe, set on him
            q.spawn.respawns = 1;
            q.rows.push_back({ Table::Combat, Vocab::kCondSelfHpAbove, Vocab::kActAttack, 100.0f, 0, 0 });   // never true: exclusive mode, nothing of MFO acts
        }
        Step StepFol(Ctx& c) {
            if (!g_fol) {
                if (!c.hostile || !c.inCombat) return c.elapsed > 30.0f ? Step::Retry("no fight began") : Step::Continue();
                APMFBridge::ReleaseEquipAuthority(c.id);   // a standing claim would deny him the sword; his next service after the run claims again
                g_folSaved      = false;
                g_f.Reset();   // before the first frame: nothing of an earlier run is tidied
                g_fol           = std::make_shared<FolJob>();
                g_fol->follower = c.id;
                g_fol->foe      = c.hostile->GetFormID();
                g_fol->token    = c.token;
                g_fol->t0       = NowSec();
                MainThread::Post([j = g_fol]() { FolFrame(j); });
                return Step::Continue();
            }
            StrictKit::PostHeal(c.id);   // and he is essential or protected: the run must not cost him his life
            if (!ExclusiveActive(c.id) || APMFBridge::IsEquipAuthorityClaimed(c.id)) g_fol->roadsOff = false;
            if (g_folSaved) return Step::Retry("a save was made: the run ends and his weapons are given back");
            if (!g_fol->done) return Step::Continue();
            if (!g_fol->why.empty()) return Step::Retry(g_fol->why + (g_fol->line.empty() ? "" : "; " + g_fol->line));
            return Step::Info(g_fol->line);
        }
        void TeardownFol(RE::FormID, Scratch&) {
            if (g_fol) g_fol->stop = true;   // the next frame takes the swords away; the ledger's cleanup gives his weapons back
            g_fol = nullptr;
        }
    }

    void ArmOnSave() { g_folSaved = true; }

    void ClearArmState() {
        if (g_job) g_job->stop = true;
        g_job   = nullptr;
        g_w.foe = 0;
        if (g_fol) g_fol->stop = true;
        g_fol   = nullptr;
        g_f.fol = 0;
    }

    void RegisterArmSearch() {
        Register({ "arm.search", "F5-R3 (iaus-five plan)",
                   "(self-setup) no fight going on; one bandit without a weapon and one iron sword on the ground, only watched", 165.0f, &PreArm, &FixArm, StepArm, nullptr, &TeardownArm });
        Register({ "arm.follower", "F5-P0 (iaus-five plan, S2-10)",
                   "(self-setup) no fight going on; an essential or protected follower with a weapon; his weapons are put away, two swords lie near, a weak foe", 90.0f,
                   &PreFol, &FixFol, StepFol, nullptr, &TeardownFol });
    }

}
