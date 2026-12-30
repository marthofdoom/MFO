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
// arm.follower: the same question for a TEAMMATE. A STAND-IN of the test's own, made a teammate for the run, has no weapon; two swords are laid near
// him (an unowned one, and nearer to him one owned by a stranger's base that nobody here is), a weak foe is set on him, and he is only watched. MFO's
// roster does not take him, so only the game acts. No item of a real follower is moved, stored, dropped or changed. What this cannot tell: what a given
// follower's own combat style does.
#include "selftest/ArmCalc.h"
#include "selftest/SelfTest_internal.h"
#include "Followers.h"
#include "MainThread.h"
#include "NavWalk.h"
#include "Runtime.h"
#include "Vocabulary.h"
#include "apmf/APMFBridge.h"
#include "logistics/Logistics.h"   // ForEachLoadedRefInRange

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
        // Every test sword carries a name of its own. Whoever holds one loses THAT item, by its extra data list, never "one iron sword" by base
        // form: a follower's own may be tempered or enchanted.
        constexpr const char* kMark = "MFO test sword";
        bool Marked(RE::ExtraDataList& a_x) {
            const auto* t = a_x.GetByType<RE::ExtraTextDisplayData>();
            return t && std::string_view(t->displayName.c_str()) == kMark;
        }
        // Takes the test's own swords out of a pack: the named ones, by their own extra data list, never by base form.
        void TakeBack(RE::Actor* a, RE::TESBoundObject* a_sword, const char* a_why) {
            std::vector<std::pair<RE::ExtraDataList*, int>> hits;
            for (const auto& [obj, entry] : a->GetInventory([a_sword](RE::TESBoundObject& o) { return &o == a_sword; }))
                if (entry.first > 0 && entry.second && entry.second->extraLists)
                    for (auto* x : *entry.second->extraLists)
                        if (x && Marked(*x)) hits.emplace_back(x, std::max(1, static_cast<int>(x->GetCount())));
            for (const auto& [x, n] : hits) {
                a->RemoveItem(a_sword, n, RE::ITEM_REMOVE_REASON::kRemove, x, nullptr);
                spdlog::info("[arm] ({}) a test sword taken out of the pack of {:08X}", a_why, a->GetFormID());
            }
        }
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
            ref->SetDisplayName(kMark, true);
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
                    spdlog::warn("[arm] {:08X} took the test's sword", by);
                    if (auto* o = RE::TESForm::LookupByID<RE::TESBoundObject>(sword)) TakeBack(a, o, "arm.search");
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
        // THE STAND-IN is an actor of the test's own, made a teammate for the run by the game's own verb (Papyrus Actor.SetPlayerTeammate; nothing in MFO
        // or the other tests makes a teammate, so this is the one). He is told "dismissed" first (WaitingForPlayer -1), which is what keeps MFO's roster
        // off a teammate (Followers.cpp IsEligibleFollower), so no road of MFO adopts him. No weapon of a real follower is touched.
        // EVERYTHING HE BRINGS IS IN THE FIXTURE LEDGER as "spawn" rows: the stand-in and the two swords. So the runner's cleanup takes them away on every
        // end of the run, and after a load of a save made during it. The swords carry a name of their own (kMark, above): only an item with that name is
        // ever removed from a pack.
        constexpr RE::FormID  kStandIn = 0x000510C2;   // Skyrim.esm NPC_ CWMission08CowHand: no faction, no item, no script, no package (the master read 2026-12-28)
        constexpr double kFolTrialSec = 40.0, kFolJoinSec = 10.0, kFolReadySec = 8.0;
        constexpr float  kFolWalkMin = 150.0f, kFolWalkMax = 450.0f, kSwordsApart = 200.0f, kStandWalkMax = 300.0f;
        constexpr float  kStandHealth = 3000.0f;   // lent so that he lives through the run (the foe's health is lent by the runner, for the run's temp row)
        constexpr float  kNoLooseWithin = 2500.0f;   // the game's search reaches 2048 at most: no weapon of the world may lie there
        enum : int { kUnowned = 0, kOwned = 1 };

        struct FolWatch {   // what the sink writes (any thread)
            std::atomic<RE::FormID> fol{ 0 }, sword{ 0 };   // fol (the stand-in) 0 = nobody is watched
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

        enum class FolAt : std::uint8_t { Make, Join, Lay, Watch };
        struct FolJob {
            RE::FormID    follower = 0, foe = 0;   // follower = the one the runner picked: the stand-in is placed by him, nothing of his is touched
            std::uint32_t token = 0;
            FolAt         at = FolAt::Make;
            double        t0 = 0.0, nextLook = 0.0, had = -1.0, swing = -1.0, reach = -1.0;
            std::array<RE::ObjectRefHandle, 2>    sword;
            std::array<RE::NiPoint3, 2>           spot{};
            std::array<float, 2>                  walk{};
            std::array<std::vector<RC::Look>, 2>  path;
            RE::FormID    place = 0;   // the player's worldspace, or interior cell, at the start
            float         foeGap = -1.0f;
            int           looks = 0, inFight = 0, spells = 0;
            std::int64_t  bountyBefore = -1, bountyAfter = -1;
            bool          ownedCrime = false, attacking = false;
            std::string   line, why;
            std::atomic<RE::FormID> standIn{ 0 };
            std::atomic<bool> roadsOff{ true }, stop{ false }, done{ false };
        };
        std::shared_ptr<FolJob> g_fol;   // WORKER

        // MAIN THREAD. What the stand-in came with (base -> count), noted when he has been disarmed. Anything more that he carries at the end is not
        // the test's and is put down before he goes (ArmStandInDrop; weapons and ammo only: the game's weapon search takes nothing else, and his
        // clothes are his own). Spawned but not disarmed yet: nothing is put down. A loaded save (owner 0): every weapon but the named swords.
        RE::FormID                                   g_ownerOfOwn = 0;   // this session's stand-in
        bool                                         g_ownNoted   = false;
        std::vector<std::pair<RE::FormID, std::int32_t>> g_own;
        void NoteOwn(RE::Actor* a_stand) {
            g_ownerOfOwn = a_stand->GetFormID();
            g_ownNoted   = true;
            g_own.clear();
            for (const auto& [obj, entry] : a_stand->GetInventory())
                if (obj && entry.first > 0) g_own.emplace_back(obj->GetFormID(), entry.first);
        }

        RE::FormID PlaceOf(RE::Actor* a) {
            const auto* cell = a->GetParentCell();
            if (cell && cell->IsInteriorCell()) return cell->GetFormID();
            const auto* ws = a->GetWorldspace();
            return ws ? ws->GetFormID() : 0;
        }
        void LedgerAdd(const FolJob& j, RE::FormID a_ref, RE::FormID a_base) {
            std::lock_guard lk(g_mx);   // the runner's ledger: a save carries it, every end of the run and every load takes the ref away
            g_ledger.push_back({ j.token, "arm.follower", j.follower, FixtureKind::Spawn, a_ref, 1, static_cast<std::int32_t>(a_base) });
        }
        // The player's bounty: crime gold, violent and not, over all factions. -1 = not read (the two vtable slots are verified on 1.6.1170 / 1.6.1179
        // only: CrimeProbe.cpp).
        std::int64_t CrimeGold() {
            auto* pc = RE::PlayerCharacter::GetSingleton();
            auto* dh = RE::TESDataHandler::GetSingleton();
            static const bool s_seat = [] {
                if (!Runtime::IsVerifiedAE1_6()) return false;
                REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_PlayerCharacter[0] };
                return Runtime::SeatVerified(vtbl.address(), "MainThread.PlayerCharacter.Update");
            }();
            if (!pc || !dh || !s_seat) return -1;
            std::int64_t sum = 0;
            for (auto* f : dh->GetFormArray<RE::TESFaction>())
                if (f) sum += static_cast<std::int64_t>(pc->GetViolentCrimeGoldValue(f)) + pc->GetNonViolentCrimeGoldValue(f);
            return sum;
        }
        // Actor.SetPlayerTeammate(abTeammate, abCanDoFavor = false). PackHandle binds a script object to an actor that has none (Papyrus.cpp
        // DispatchMoveItem has the reason). The call runs later, in the VM: the caller waits until IsPlayerTeammate says so.
        bool SetTeammate(RE::Actor* a, bool a_on) {
            auto* vm     = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
            if (!policy || !a) return false;
            const auto             type = static_cast<RE::VMTypeID>(a->GetFormType());
            RE::BSScript::Variable bound;
            RE::BSScript::PackHandle(&bound, a, type);
            if (bound.IsNoneObject()) return false;
            const auto handle = policy->GetHandleForObject(type, a);
            if (handle == policy->EmptyHandle()) return false;
            std::unique_ptr<RE::BSScript::IFunctionArguments> args{ RE::MakeFunctionArguments(static_cast<bool>(a_on), false) };
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
            return vm->DispatchMethodCall2(handle, "Actor", "SetPlayerTeammate", args.get(), callback);
        }
        void LendHealth(RE::Actor* a, float a_amount, const char* a_whom) {
            auto* avo = a->AsActorValueOwner();
            if (!avo) return;
            const float before = a->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealth);
            avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealth, a_amount);
            const float after = a->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealth);
            spdlog::info("[arm-f] {:08X} the {} is lent health: temporary modifier {:.0f} -> {:.0f}", a->GetFormID(), a_whom, before, after);
        }
        // Ledger first, then "dismissed" for MFO's roster, and only when that reads back the teammate call.
        bool MakeStandIn(FolJob& j, RE::Actor* a_fol, RE::Actor* a_foe) {
            const auto baseId = VanillaForm(kStandIn);
            auto*      base   = baseId ? RE::TESForm::LookupByID<RE::TESBoundObject>(baseId) : nullptr;
            if (!base) { j.why = "the stand-in's base does not resolve"; return false; }
            std::string why;
            auto        at    = a_fol->GetPosition();
            float       bestD = -1.0f;
            for (const auto& p : NavWalk::WalkPoints(a_fol, a_foe, kStandWalkMax, why)) {
                const float d = p.p.GetDistance(a_foe->GetPosition());
                if (p.walk >= kFolWalkMin * 0.5f && d > bestD) { at = p.p; bestD = d; }
            }
            MainThread::NoteEngineWrite("arm.follower stand-in");
            const auto ref = a_fol->PlaceObjectAtMe(base, false);
            auto*      s   = ref ? ref->As<RE::Actor>() : nullptr;
            if (!s) { j.why = "the stand-in could not be placed"; return false; }
            LedgerAdd(j, s->GetFormID(), baseId);
            g_ownerOfOwn = s->GetFormID();
            g_ownNoted   = false;
            g_own.clear();
            j.standIn = s->GetFormID();
            s->SetPosition(at, true);
            auto* avo = s->AsActorValueOwner();
            if (!avo) { j.why = "the stand-in has no actor values"; return false; }
            avo->SetActorValue(RE::ActorValue::kWaitingForPlayer, -1.0f);
            if (!Followers::IsDismissedCustomFollower(s)) { j.why = "the stand-in does not read as dismissed: MFO would adopt him, so he is made no teammate"; return false; }
            avo->SetActorValue(RE::ActorValue::kConfidence, 4.0f);   // he stands and fights
            avo->SetActorValue(RE::ActorValue::kAggression, 1.0f);
            LendHealth(s, kStandHealth, "stand-in");
            if (!SetTeammate(s, true)) { j.why = "SetPlayerTeammate was not dispatched"; return false; }
            spdlog::info("[arm-f] {:08X} stand-in={:08X} placed by him and asked to be a teammate", j.follower, s->GetFormID());
            return true;
        }
        bool Loose(RE::Actor* a_fol) {
            if (!RE::TES::GetSingleton()) return true;
            bool found = false;
            Logistics::ForEachLoadedRefInRange(a_fol->GetPosition(), kNoLooseWithin, [&](RE::TESObjectREFR* r) {   // never the TES walk (Logistics.h)
                const auto* base = r ? r->GetBaseObject() : nullptr;
                found = found || (base && base->IsWeapon() && !r->IsDisabled() && !r->IsDeleted());   // kStop ends one cell, not the walk
                return found ? RE::BSContainer::ForEachResult::kStop : RE::BSContainer::ForEachResult::kContinue;
            });
            return found;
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
        bool LaySwords(FolJob& j, RE::Actor* a_fol, RE::Actor* a_foe) {
            const auto id     = VanillaForm(StrictKit::kIronSword);
            auto*      sword  = id ? RE::TESForm::LookupByID<RE::TESBoundObject>(id) : nullptr;
            auto*      owner  = RE::TESForm::LookupByID<RE::TESNPC>(VanillaForm(StrictKit::kArcher));   // a base nobody here is, in no crime faction
            if (!sword || !owner) { j.why = "the iron sword or the stranger's base does not resolve"; return false; }
            if (Loose(a_fol)) { j.why = "a weapon of the world lies within reach of the game's search: he could take something that is not the test's"; return false; }
            if (!Spots(j, a_fol, a_foe, j.why)) return false;
            g_f.sword = id;
            MainThread::NoteEngineWrite("arm.follower swords");
            for (int i = 0; i < 2; ++i) {
                const auto ref = a_fol->PlaceObjectAtMe(sword, false);
                if (!ref) { j.why = "a sword could not be placed"; return false; }
                j.sword[i] = ref->GetHandle();
                ref->SetDisplayName(kMark, true);
                if (!Marked(ref->extraList)) { Remove(j.sword[i]); j.why = "a sword could not be given its own name"; return false; }
                LedgerAdd(j, ref->GetFormID(), id);
                if (i == kOwned) ref->extraList.SetOwner(owner);
                ref->SetPosition({ j.spot[i].x, j.spot[i].y, j.spot[i].z + 12.0f });
                g_f.ref[i] = ref->GetFormID();
            }
            const auto owned = j.sword[kOwned].get(), unowned = j.sword[kUnowned].get();
            if (!owned || !unowned) { j.why = "a sword is gone as it was placed"; return false; }
            j.ownedCrime = owned->IsCrimeToActivate();
            if (unowned->IsCrimeToActivate()) { j.why = "this place has an owner: the unowned sword would be somebody's"; return false; }
            ListenFol();
            g_f.fol  = j.standIn.load();   // last: from here on the sinks count
            j.foeGap = a_foe->GetPosition().GetDistance(a_fol->GetPosition());
            return true;
        }
        int Holds(RE::Actor* a, RE::TESBoundObject* a_obj) {
            const auto counts = a->GetInventoryCounts([a_obj](RE::TESBoundObject& o) { return &o == a_obj; });
            const auto it     = counts.find(a_obj);
            return it == counts.end() ? 0 : std::max(0, it->second);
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
            const double watched = NowSec() - j.t0;
            const bool   cut     = RC::CutShort(take, watched, kFolTrialSec);
            const bool   valid   = !cut && (has || (j.looks > 0 && 2 * j.inFight >= j.looks));
            j.line = std::format("setOff={:.1f} (inferred) took={} ownedTaken={} reach={:.1f} had={:.1f} swing={:.1f} walkUnowned={:.0f} walkOwned={:.0f} "
                                 "nearUnowned={:.0f} nearOwned={:.0f} foeGap={:.0f} watched={:.1f} inFight={}/{} roadsOff={} ownedCrime={} standIn=1 spells={} by={:08X} "
                                 "bountyBefore={} bountyAfter={} valid={} note={}",
                                 setOff, RC::kTakeName[static_cast<std::size_t>(take)], RC::OwnedTaken(take), j.reach, j.had, j.swing, j.walk[kUnowned], j.walk[kOwned],
                                 u.nearest, o.nearest, j.foeGap, watched, j.inFight, j.looks, j.roadsOff ? 1 : 0, j.ownedCrime ? 1 : 0, j.spells,
                                 g_f.other.load(), j.bountyBefore, j.bountyAfter, valid ? 1 : 0, a_note);
            spdlog::info("[arm-f] {:08X} foe={:08X} {}", j.standIn.load(), j.foe, j.line);
            if (cut) {
                if (j.why.empty()) j.why = std::format("the watch ended after {:.1f} s of {:.0f} with nothing taken: {}", watched, kFolTrialSec, a_note);
            } else if (!valid) {
                j.why = "he was not in the fight for half the time";
            }
        }
        // The bounty after, on every way the watch ends. A rise is said as an error here too: a run the runner ends itself never reaches the step.
        void ReadBounty(FolJob& j) {
            g_f.fol = 0;
            if (j.at == FolAt::Make) return;
            j.bountyAfter = CrimeGold();
            spdlog::info("[arm-f] {:08X} the player's bounty (crime gold, all factions): before {} after {} (-1 = not read)", j.follower, j.bountyBefore, j.bountyAfter);
            if (RC::BountyRose(j.bountyBefore, j.bountyAfter))
                spdlog::error("[arm-f] FAIL: the player's bounty rose during arm.follower, {} -> {}", j.bountyBefore, j.bountyAfter);
        }

        void FolFrame(std::shared_ptr<FolJob> j) {
            const double now = NowSec();
            auto*        fol = RE::TESForm::LookupByID<RE::Actor>(j->follower);
            auto*        foe = RE::TESForm::LookupByID<RE::Actor>(j->foe);
            auto*        pc  = RE::PlayerCharacter::GetSingleton();
            const auto   sid = j->standIn.load();
            auto*        s   = sid ? RE::TESForm::LookupByID<RE::Actor>(sid) : nullptr;
            const auto   end = [&](const char* a_why) {
                ReadBounty(*j);
                if (j->at == FolAt::Watch) EndFol(*j, s, a_why);
                else if (j->why.empty()) j->why = a_why;
                j->done = true;
            };
            if (j->stop) { ReadBounty(*j); return; }   // the runner's cleanup takes the stand-in, the swords and the foe away
            const auto again = [&] { MainThread::Post([j]() { FolFrame(j); }); };
            if (!pc) { end("no player"); return; }
            if (j->at == FolAt::Make) {
                if (!fol || !fol->Is3DLoaded() || !foe || foe->IsDead()) { end("the follower or the foe went away"); return; }
                j->bountyBefore = CrimeGold();
                j->place        = PlaceOf(pc);
                j->at           = FolAt::Join;   // from here on the bounty is read at the end
                if (!MakeStandIn(*j, fol, foe)) { end("not run"); return; }
                j->t0 = now;
                again();
                return;
            }
            if (PlaceOf(pc) != j->place) { end("the cell changed"); return; }
            if (!s || s->IsDead() || !foe || foe->IsDead()) { end("the stand-in or the foe died or went away"); return; }
            if (Followers::IsTrackedFast(sid)) { j->why = "MFO's roster adopted the stand-in"; end("adopted"); return; }
            if (j->at == FolAt::Join) {
                if (!s->Is3DLoaded() || !s->IsPlayerTeammate()) {
                    if (now - j->t0 > kFolJoinSec) { j->why = "the stand-in did not become a teammate"; end("not run"); return; }
                    again();
                    return;
                }
                MainThread::NoteEngineWrite("arm.follower disarm");
                const int n = Disarm(s);
                NoteOwn(s);
                spdlog::info("[arm-f] {:08X} stand-in={:08X} is a teammate (MFO eligible={}); weapon kinds taken off him {}; the foe is set on him", j->follower, sid,
                             Followers::IsEligibleFollower(s) ? 1 : 0, n);
                StartFoeCombat(foe, s);
                j->at = FolAt::Lay;
                j->t0 = now;
                again();
                return;
            }
            if (!s->Is3DLoaded()) { end("the stand-in went away"); return; }
            if (j->at == FolAt::Lay) {
                if (!s->IsInCombat() || HasWeapon(s)) {
                    if (now - j->t0 > kFolReadySec) { j->why = HasWeapon(s) ? "the stand-in's weapon would not come off" : "the stand-in was not in the fight"; end("not run"); return; }
                    again();
                    return;
                }
                if (!LaySwords(*j, s, foe)) { end("not run"); return; }
                j->at = FolAt::Watch;
                j->t0 = NowSec();
                again();
                return;
            }
            const auto*  st     = s->AsActorState();
            const bool   attack = st && st->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone;
            const double t      = now - j->t0;
            if (attack && !j->attacking && j->had >= 0.0 && j->swing < 0.0) j->swing = t;
            j->attacking = attack;
            if (now >= j->nextLook) {
                j->nextLook = now + kLookSec;
                ++j->looks;
                j->inFight += s->IsInCombat() ? 1 : 0;
                for (const bool leftHand : { false, true })
                    if (const auto* h = s->GetEquippedObject(leftHand); h && h->As<RE::SpellItem>()) j->spells = 1;
                for (int i = 0; i < 2; ++i) {
                    const auto ref = j->sword[i].get();
                    if (!ref || ref->IsDeleted() || ref->IsDisabled() || j->had >= 0.0) continue;
                    const float gap = s->GetPosition().GetDistance(ref->GetPosition());
                    j->path[i].push_back({ static_cast<float>(t), gap });
                    if (j->reach < 0.0 && gap <= 120.0f) j->reach = t;
                }
                if (j->had < 0.0)
                    if (auto* sword = RE::TESForm::LookupByID<RE::TESBoundObject>(g_f.sword.load()); sword && Holds(s, sword) > 0) j->had = t;
            }
            if (j->had >= 0.0 && (j->swing >= 0.0 || t - j->had > kAfterSec)) end("-");
            else if (t > kFolTrialSec && j->had < 0.0) end("time is up");
            else again();
        }

        const char* PreFol(Ctx& c) {
            if (const char* why = PreArm(c)) return why;
            if (StrictKit::HeldKind(c.follower) == 1) return "a follower without a bow in hand (his own arrows would be used up)";
            const auto base = VanillaForm(kStandIn);
            if (!base || !RE::TESForm::LookupByID<RE::TESNPC>(base)) return "the stand-in's base resolvable";
            return nullptr;
        }
        void FixFol(Ctx&, FixtureRequest& q) {
            q.spawn.on       = true;   // the runner's default weak foe; the job turns it on the stand-in
            q.spawn.respawns = 0;
            TempRow row;   // exclusive mode: the picked follower's own rows, potions and IAUS rest; the runner lends the foe his health for it
            row.cond = Vocab::kCondFoeAny;
            row.act  = Vocab::kActAttack;
            q.rows.push_back(row);
        }
        Step StepFol(Ctx& c) {
            if (!g_fol) {
                if (!c.hostile) return c.elapsed > 30.0f ? Step::Retry("no foe") : Step::Continue();
                g_f.Reset();
                g_fol           = std::make_shared<FolJob>();
                g_fol->follower = c.id;
                g_fol->foe      = c.hostile->GetFormID();
                g_fol->token    = c.token;
                g_fol->t0       = NowSec();
                MainThread::Post([j = g_fol]() { FolFrame(j); });
                return Step::Continue();
            }
            if (const auto sid = g_fol->standIn.load(); sid && (Followers::IsTrackedFast(sid) || APMFBridge::IsEquipAuthorityClaimed(sid))) g_fol->roadsOff = false;
            if (!g_fol->done) return Step::Continue();
            const auto text = g_fol->why.empty() ? g_fol->line : g_fol->why + (g_fol->line.empty() ? "" : "; " + g_fol->line);
            switch (RC::FolEndOf(RC::BountyRose(g_fol->bountyBefore, g_fol->bountyAfter), !g_fol->why.empty())) {
            case RC::FolEnd::Fail: return Step::Fail(std::format("the player's bounty rose, {} -> {}: {}", g_fol->bountyBefore, g_fol->bountyAfter, text));
            case RC::FolEnd::Retry: return Step::Retry(text);
            default: return Step::Info(text);
            }
        }
        void TeardownFol(RE::FormID, Scratch&) {
            if (g_fol) g_fol->stop = true;   // the next frame reads the bounty; the ledger's cleanup takes everything of the run away
            g_fol = nullptr;
        }
    }

    bool ArmSwordAway(RE::FormID a_ref, RE::FormID a_base, const char* a_why) {
        if (a_base != VanillaForm(StrictKit::kIronSword)) return false;   // the stand-in's row: the runner's foe teardown takes him
        if (auto* sword = RE::TESForm::LookupByID<RE::TESBoundObject>(a_base)) {
            if (auto* pc = RE::PlayerCharacter::GetSingleton()) TakeBack(pc, sword, a_why);
            if (auto* pl = RE::ProcessLists::GetSingleton())
                pl->ForEachHighActor([&](RE::Actor* a) {
                    if (a) TakeBack(a, sword, a_why);
                    return RE::BSContainer::ForEachResult::kContinue;
                });
        }
        auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_ref);   // a runtime id can be reused: the base AND the name must be the test's
        if (ref && !ref->IsDeleted() && ref->GetBaseObject() && ref->GetBaseObject()->GetFormID() == a_base && Marked(ref->extraList)) {
            Remove(ref->GetHandle());
            spdlog::info("[arm-f] ({}) the test sword {:08X} is taken out of the world", a_why, a_ref);
        }
        return true;
    }
    // Sent whether or not the flag reads true: the "true" call may still be queued, and calls on one actor run in the order they were made.
    void ArmStandInDismiss(RE::Actor* a_actor) {
        if (a_actor && !SetTeammate(a_actor, false))
            spdlog::error("[arm-f] the dismiss call for the stand-in {:08X} was not dispatched", a_actor->GetFormID());
    }
    bool ArmIsStandIn(RE::FormID a_base) { return a_base != 0 && a_base == VanillaForm(kStandIn); }
    // MAIN THREAD. A weapon of the world that turned up later and that he picked up would be deleted with him: whatever he carries that is neither a
    // named test sword nor what he came with is put down where he stands.
    void ArmStandInDrop(RE::Actor* a_actor) {
        if (!a_actor || (g_ownerOfOwn == a_actor->GetFormID() && !g_ownNoted)) return;
        struct Put { RE::TESBoundObject* obj; RE::ExtraDataList* x; std::int32_t n; };
        std::vector<Put> puts;
        for (const auto& [obj, entry] : a_actor->GetInventory()) {
            if (!obj || entry.first <= 0 || !(obj->IsWeapon() || obj->IsAmmo())) continue;
            std::int32_t own = 0, marked = 0;
            if (g_ownerOfOwn == a_actor->GetFormID())
                for (const auto& [base, n] : g_own)
                    if (base == obj->GetFormID()) own = n;
            std::vector<std::pair<RE::ExtraDataList*, std::int32_t>> lists;   // the instances with extra data of their own (tempered, named)
            if (entry.second && entry.second->extraLists)
                for (auto* x : *entry.second->extraLists) {
                    if (!x) continue;
                    const std::int32_t n = std::max(1, static_cast<int>(x->GetCount()));
                    if (Marked(*x)) marked += n;
                    else lists.emplace_back(x, n);
                }
            std::int32_t extra = entry.first - marked - own;
            for (const auto& [x, n] : lists) {
                if (extra <= 0) break;
                puts.push_back({ obj, x, std::min(n, extra) });
                extra -= n;
            }
            if (extra > 0) puts.push_back({ obj, nullptr, extra });
        }
        for (const auto& p : puts) {
            a_actor->RemoveItem(p.obj, p.n, RE::ITEM_REMOVE_REASON::kDropping, p.x, nullptr);
            spdlog::warn("[arm-f] the stand-in {:08X} carried {:08X} '{}' x{} that is not the test's: put down where he stands", a_actor->GetFormID(),
                         p.obj->GetFormID(), p.obj->GetName(), p.n);
        }
    }

    void ClearArmState() {
        if (g_job) g_job->stop = true;
        g_job   = nullptr;
        g_w.foe = 0;
        if (g_fol) g_fol->stop = true;
        g_fol   = nullptr;
        g_f.fol = 0;
        g_ownerOfOwn = 0;
        g_ownNoted   = false;
        g_own.clear();
    }

    void RegisterArmSearch() {
        Register({ "arm.search", "F5-R3 (iaus-five plan)",
                   "(self-setup) no fight going on; one bandit without a weapon and one iron sword on the ground, only watched", 165.0f, &PreArm, &FixArm, StepArm, nullptr, &TeardownArm });
        Register({ "arm.follower", "F5-P0 (iaus-five plan, S2-10)",
                   "(self-setup) no fight going on; a stand-in teammate without a weapon, two swords (one owned by a stranger) near him, a weak foe", 90.0f,
                   &PreFol, &FixFol, StepFol, nullptr, &TeardownFol });
    }

}
