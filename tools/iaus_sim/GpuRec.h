#pragma once
// iaus_sim/GpuRec.h -- THE GPU BENCH RECORDER (tools/gpu/w0, GPU slice W0). HOST-ONLY, never in the DLL.
//
// OFF BY DEFAULT AND FREE WHEN OFF: without -DSIM_GPU_REC (SIM_CXXFLAGS=-DSIM_GPU_REC for run.sh) the macro below expands to nothing, so the default binary
// is the same code as before this file existed. ON, it only reads: no draw, no write to a fight.
//   SIM_REC_BOARDS=<file>  every SIM_REC_EVERY-th (default 7) decision of a served follower, up to SIM_REC_MAX (default 16384): the snapshot, the gate, the
//                          mind, the profile, the cooldowns and the sim's own answer (gpu/w0/BoardFile.h)
//   SIM_REC_WORLDS=<file>  every fight at its first served tick, up to SIM_REC_FIGHTS (default 4096): the bodies, their numbers and the place (gpu/w0/WorldFile.h)
// Both files are game data: they stay out of git. Written at exit. THREADS: one mutex; the order of the rows follows the threads.
#ifdef SIM_GPU_REC
#include "gpu/dllequiv/ViewOf.h"
#include "gpu/w0/BoardFile.h"
#include "gpu/w0/WorldFile.h"
#include "iaus/Iaus_internal.h"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <vector>

namespace Sim::GpuRec {
    inline long EnvN(const char* n, long d) { const char* e = std::getenv(n); return e && *e ? std::atol(e) : d; }
    struct Rec {
        std::mutex m; const char* boardsTo = std::getenv("SIM_REC_BOARDS"); const char* worldsTo = std::getenv("SIM_REC_WORLDS");
        long every = EnvN("SIM_REC_EVERY", 7), maxBoards = EnvN("SIM_REC_MAX", 16384), maxFights = EnvN("SIM_REC_FIGHTS", 4096), seen = 0; bool full = false;
        std::vector<W0::BoardK> boards; std::vector<unsigned char> arena; std::vector<unsigned char> tuning;
        std::map<std::uint64_t, int> fightSeen; std::map<const SimEnv*, int> places; std::vector<const SimEnv*> placeList;
        std::vector<W0::SpecR> specs; std::vector<W0::SpellR> spells; std::vector<W0::BodyR> bodies; std::vector<W0::FightR> fights; W0::RulesR rules; bool haveRules = false;
        
        void Board(const Fight& F, int ci, const Served& sv, const TickIn& in, const Tuning& T, const Mind& mindBefore) {
            const std::lock_guard l(m); if (full || seen++ % every) return;
            if (arena.capacity() == 0) { arena.reserve(std::size_t{ 3 } << 30); boards.reserve(static_cast<std::size_t>(maxBoards)); tuning.resize(sizeof(Tuning)); std::memcpy(tuning.data(), &T, sizeof T); }
            if (std::memcmp(tuning.data(), &T, sizeof T) != 0) return;   // one tuning a file
            const Ctl& c = F.ctl[static_cast<std::size_t>(ci)]; DllEquiv::ViewStore store; W0::BoardK b;
            b.sn = store.Of(sv.sn); b.gate = c.gate; b.mind = mindBefore; b.in = in; b.cls = static_cast<std::uint32_t>(c.gate.curveClass);
            b.prof.family = c.profile.family.data(); b.prof.role = c.profile.role.data(); b.prof.school = c.profile.school.data();
            b.prof.weights = MFO::Kern::KSpan<const ProfileWeight>(c.profile.weights.data(), static_cast<int>(c.profile.weights.size())); b.prof.curves = MFO::Kern::KSpan<const ProfileCurve>(c.profile.curves.data(), static_cast<int>(c.profile.curves.size()));
            std::vector<float> cool; for (const Candidate& k : sv.g.actions) { cool.push_back(k.f.hardCooldownLeft); cool.push_back(k.f.sinceFired); }
            b.cool = MFO::Kern::KSpan<const float>(cool.data(), static_cast<int>(cool.size()));
            b.gen = static_cast<std::uint32_t>(sv.g.actions.size()); b.verdict = static_cast<std::uint32_t>(sv.d.verdict); b.ranked = static_cast<std::uint32_t>(sv.d.ranked.size());
            if (!sv.d.order.empty()) { b.pick = sv.d.order[0].idx; for (const Scored& s : sv.d.ranked) if (s.idx == sv.d.order[0].idx) b.pickScore = s.score; }
            if (!W0::Flatten(b, arena)) { full = true; return; }
            boards.push_back(b); full = static_cast<long>(boards.size()) >= maxBoards;
        }

        int Spec(const Fight& F, const Body& x) {
            const Data& D = *F.D; const Rules& r = D.rules; const ActorSpec& a = *x.spec; const Ctl* c = x.ctl >= 0 ? &F.ctl[static_cast<std::size_t>(x.ctl)] : nullptr; W0::SpecR s; const Style& st = F.StyleOf(x); const float dt = TM::dt;
            s.level = x.c.level; s.conf = a.conf; s.hpMax = x.c.hpMax; s.mpMax = x.c.mpMax; s.spMax = x.c.spMax;
            s.hpTick = x.c.hpMax * a.hpR / 100.0f * r.combatHp * dt * a.rateMult[0]; s.mpTick = x.c.mpMax * a.mpR / 100.0f * r.combatMp * dt * a.rateMult[1]; s.spTick = x.c.spMax * a.spR / 100.0f * r.combatSp * dt * a.rateMult[2];
            const float spd = std::max(0.3f, a.melee.Has() ? a.melee.speed : 1.0f); s.swingSec = (!a.melee.Has() ? TM::swingCreature : a.melee.TwoH() ? TM::swing2H : TM::swing1H) / spd; s.powerSec = s.swingSec * TM::powerMult;
            s.hit = WeaponDamage(r, a, a.melee, false); s.hitPower = WeaponDamage(r, a, a.melee, true); s.hitBow = WeaponDamage(r, a, a.ranged, false); s.powCost = PowerStamina(r, a.melee);
            s.drawSec = a.ranged.anim == 9 ? TM::crossbowReload : TM::bowNock + r.bowDraw / std::max(0.3f, a.ranged.speed) * 0.6f; s.reach = F.Reach(x); s.run = a.run; s.radius = EnvRadius(x); s.mass = a.mass;
            s.armor = a.ar; s.pieces = static_cast<float>(a.pieces); const float sk = a.Skill(kAvBlock) / 100.0f; s.blockFrac = a.shield ? 0.45f + 0.30f * sk : 0.30f + 0.20f * sk;
            s.resist[0] = a.rFire; s.resist[1] = a.rFrost; s.resist[2] = a.rShock; s.resist[3] = a.rPoison; s.resist[4] = a.rMagic;
            Body bare = x; auto naked = std::make_shared<ActorSpec>(a); naked->ar = 0; naked->pieces = 0; bare.spec = naked; bare.armorBuff = 0;   // PoiseDamage against no armor = 0.8 x the blow's own figure
            s.poiseMax = x.poiseMax; s.poiseHit = F.PoiseDamage(x, bare, s.hit, false, false, false, 0) / 0.8f; s.poisePower = F.PoiseDamage(x, bare, s.hitPower, true, false, false, 0) / 0.8f; s.poiseBow = F.PoiseDamage(x, bare, s.hitBow, false, true, false, 0) / 0.8f; s.poiseBash = F.PoiseDamage(x, bare, 0, false, false, true, 0) / 0.8f;
            s.off = st.off; s.def = st.def; s.bash = st.bash; s.powStag = st.powStaggered; s.powBlock = st.powBlocking; s.fallback = st.fallback; s.avoid = st.avoidThreat;
            const bool drawnBow = c && c->drawn == PostureKind::Bow, drawnNone = c && (c->drawn == PostureKind::None || c->drawn == PostureKind::Staff);
            s.flags = (x.Party() ? W0::kParty : 0u) | (x.role == Role::Player ? W0::kPlayer : 0u) | (WalkerOf(x).large ? W0::kLargeBody : 0u) | (a.shield ? W0::kShield : 0u) | (a.melee.TwoH() ? W0::kTwoHand : 0u) | (a.melee.Has() ? W0::kHasMelee : 0u)
                    | (a.ranged.Has() && (!c || drawnBow) ? W0::kHasBow : 0u) | (a.mass >= 6.0f ? W0::kNoStagger : 0u) | (a.hasStyle ? W0::kHasStyle : 0u) | (c ? W0::kFollower : 0u) | (a.mass > 2.0f ? W0::kMassy : 0u);
            if (a.ranged.Has() && (drawnBow || (!c && (st.wRanged > st.wMelee || !a.melee.Has())))) s.flags |= W0::kBowFirst;
            s.spell0 = static_cast<std::int32_t>(spells.size()); const std::size_t n = c ? c->build->spells.size() : a.spells.size();
            for (std::size_t i = 0; i < n && s.spells < 6; ++i) { const SimSpell* q = F.SpellOf(x, static_cast<int>(i)); if (!q) continue; W0::SpellR o;
                if (c && (c->book.entries[i].source != SpellSource::Spell || !c->gate.spellsOnClass)) continue;
                if (q->e.nature == Prune::Nature::Heal) { if (c) continue; o.nature = W0::kHeal; } else if (q->e.nature != Prune::Nature::Offense || !(q->dmg + q->dot * q->dotDur > 0)) continue;
                o.flags = (q->e.touch ? W0::kTouch : 0u) | (q->e.concentration ? W0::kConc : 0u) | (q->healOther ? W0::kHealOther : 0u) | (q->stagger ? W0::kSpellStagger : 0u) | (q->ctrl && q->ctrlPar ? W0::kPar : 0u) | (q->ctrl && !q->ctrlPar && !q->ctrlCalm && !q->ctrlFrenzy ? W0::kFear : 0u);
                o.cost = c ? Fight::EngineGate(*c, i) / (LabCosts() ? 1.0f : Fight::PerSecond(*q)) : F.CostOf(x, *q, i); o.charge = c ? Fight::ChargeOf(*c, i) : o.cost; o.castSec = q->castSec; o.recovery = std::max(0.0f, q->recovery); o.reach = q->e.reach; o.area = q->e.areaUnits; o.dmg = q->dmg; o.dot = q->dot; o.dotDur = q->dotDur; o.heal = q->heal; o.hot = q->hot; o.hotDur = q->hotDur; o.ctrlDur = q->ctrlDur; o.ctrlMaxLevel = q->ctrlMaxLevel;
                const int av = q->e.resistAv; o.resist = av == kAvResistFire ? 0 : av == kAvResistFrost ? 1 : av == kAvResistShock ? 2 : av == kAvPoisonResist ? 3 : -1; spells.push_back(o); ++s.spells; }
            if (s.spells && (c ? drawnNone : st.wMagic >= 0.9f)) s.flags |= W0::kCaster;
            for (std::size_t i = 0; i < specs.size(); ++i) { W0::SpecR t = specs[i]; const int s0 = t.spell0; t.spell0 = s.spell0; if (std::memcmp(&t, &s, sizeof s) == 0 && (s.spells == 0 || std::memcmp(&spells[static_cast<std::size_t>(s0)], &spells[static_cast<std::size_t>(s.spell0)], sizeof(W0::SpellR) * static_cast<std::size_t>(s.spells)) == 0)) { spells.resize(static_cast<std::size_t>(s.spell0)); return static_cast<int>(i); } }
            specs.push_back(s); return static_cast<int>(specs.size()) - 1;
        }
        void World(const Fight& F) {
            if (!F.env || !F.env->memoId || F.now > 0.4 || F.meshEdit) return;   // memoId: a pool place, which lives unedited for the process
            const std::lock_guard l(m); if (static_cast<long>(fights.size()) >= maxFights || !fightSeen.try_emplace(F.avSeed, 0).second) return;
            for (const Body& x : F.b) if (x.nav.tri < 0 || x.airborne || x.perch || x.spec->dragon) return;   // the slice has no flight
            if (F.b.size() > 24) return;
            if (!haveRules) { haveRules = true; const Rules& r = F.D->rules; const PoiseRules& p = F.D->poise;
                rules = { r.armorScale, r.armorMax, r.armorBasePiece, r.diffToPC, r.diffByPC, r.blockPowMult, r.bleedoutDefault, r.delayHp, r.delayMp, r.delaySp, r.rangedMin, r.rangedDist, r.maxResist, p.regen, p.toPC, p.toNPC, p.on ? 1 : 0,
                          g_blockStamina ? r.staBlockBase : 0.0f, g_blockStamina ? r.staBlockDmg : 0.0f, g_blockStamina ? r.staBlockStagger : 0.0f, F.BashCost(), p.immuneNpc, p.immunePc, g_guardBreak }; }
            const auto [it, fresh] = places.try_emplace(F.env, static_cast<int>(placeList.size())); if (fresh) placeList.push_back(F.env);
            W0::FightR f; f.place = it->second; f.body0 = static_cast<std::int32_t>(bodies.size()); f.bodies = static_cast<std::int32_t>(F.b.size());
            for (const Body& x : F.b) { W0::BodyR b; b.spec = Spec(F, x); b.x = x.c.x; b.y = x.c.y; b.z = x.c.z; b.tri = x.nav.tri; b.dmgScale = x.dmgScale; b.potions = x.role == Role::Player ? x.potions : 0; bodies.push_back(b); }
            fights.push_back(f);
        }
        ~Rec() {
            if (boardsTo && !boards.empty()) if (std::FILE* f = std::fopen(boardsTo, "wb")) { W0::FileHead h; h.boards = boards.size(); h.arena = arena.size(); std::fwrite(&h, sizeof h, 1, f); std::fwrite(tuning.data(), 1, tuning.size(), f);
                std::fwrite(boards.data(), sizeof(W0::BoardK), boards.size(), f); std::fwrite(arena.data(), 1, arena.size(), f); std::fclose(f); std::fprintf(stderr, "GPUREC boards %zu, %.1f KB of lists a board\n", boards.size(), static_cast<double>(arena.size()) / 1024.0 / static_cast<double>(boards.size())); }
            if (worldsTo && !fights.empty()) if (std::FILE* f = std::fopen(worldsTo, "wb")) {
                W0::WorldHead h; h.specs = static_cast<int>(specs.size()); h.spells = static_cast<int>(spells.size()); h.bodies = static_cast<int>(bodies.size()); h.fights = static_cast<int>(fights.size()); h.places = static_cast<int>(placeList.size()); h.rules = rules;
                std::fwrite(&h, sizeof h, 1, f); std::fwrite(specs.data(), sizeof specs[0], specs.size(), f); std::fwrite(spells.data(), sizeof(W0::SpellR), spells.size(), f); std::fwrite(bodies.data(), sizeof bodies[0], bodies.size(), f); std::fwrite(fights.data(), sizeof fights[0], fights.size(), f);
                for (const SimEnv* e : placeList) { std::vector<EQ::Door> doors = e->doors0; for (EQ::Door& d : doors) if (d.state == EQ::DoorState::Closed) d.state = EQ::DoorState::Open;   // the slice opens no doors: every door that can be opened stands open
                    EQ::View v = e->View(doors, 1); if (!g_sightT.solids) v.solids = nullptr; const EQ::ViewK k = EQ::KernelViewOf(v); W0::PlaceR p; p.x0 = k.grid.x0; p.y0 = k.grid.y0; p.cell = k.grid.cell; p.nx = k.grid.nx; p.ny = k.grid.ny; p.interior = k.interior; p.crossCap = k.crossCap;
                    int i = 0; const auto n = [&](const auto& s) { p.n[i++] = s.count; }; const auto w = [&](const auto& s) { std::fwrite(s.data, sizeof(*s.data), static_cast<std::size_t>(s.count), f); };
                    const auto all = [&](auto&& g) { g(k.verts); g(k.tris); g(k.doors); g(k.walls); g(k.weak); g(k.walk); g(k.grid.triStart); g(k.grid.triItems); g(k.grid.wallStart); g(k.grid.wallItems); g(k.solids.nodes); g(k.solids.rows); };
                    all(n); std::fwrite(&p, sizeof p, 1, f); all(w); }
                std::fclose(f); std::fprintf(stderr, "GPUREC fights %zu places %zu specs %zu spells %zu bodies %zu\n", fights.size(), placeList.size(), specs.size(), spells.size(), bodies.size()); }
        }
    };
    inline Rec g_rec;
}
#define MFO_GPU_REC(F, ci, sv, in, T, mind) do { if (::Sim::GpuRec::g_rec.worldsTo) ::Sim::GpuRec::g_rec.World(F); if (::Sim::GpuRec::g_rec.boardsTo) ::Sim::GpuRec::g_rec.Board(F, ci, sv, in, T, mind); } while (0)
#else
#define MFO_GPU_REC(F, ci, sv, in, T, mind) ((void)0)
#endif
