#pragma once
// iaus_sim/Policy.h -- the followers' decision layer over a Fight (sim v2). HOST-ONLY.
//
// MakeSnapshot mirrors what native/iaus/Candidates.cpp Gather fills (the fields the game cannot fill yet stay
// hidden: Combatant::taunted unless --taunt-visible). Fire mirrors what an action DOES in the game:
//   attack        -> names the target; the engine AI does the swinging (Vocabulary kActAttack)
//   power attack  -> a forced power attack once in reach
//   taunt         -> one animated attempt (Taunt.h), a chance to pin the foe on him
//   retreat       -> he backs off
//   sneak         -> G2's hold row: still and quiet for this lap (the Wait idiom; Harbinger's ch.1 + ch.7 hold)
//   disengage     -> card G3: the hide run of a sneak class / the flee of any other disengage class (BeginRun / ServiceRun
//                    below mirror native/Concealment.cpp: the pick, the run, the hold, the ends, the cooldown from the end)
//   drink / cast / posture -> the body is busy for the animation; the effect lands at its frame
// A Policy decides for ONE follower when the pump serves him. IausPolicy is the game's own Generate + Decide.
#include <cstdlib>
#include "iaus_sim/World.h"
#include "iaus/Disengage.h"   // card G3: the pure questions the game's gather asks before it wants a point

#include <chrono>
#include <span>

namespace Sim {

    struct Served {            // the snapshot must outlive the candidates (string_views into it)
        Snapshot  sn;
        Generated g;
        Decision  d;
    };

    // The tuning every IausPolicy starts from (Tune.h points it at a searched copy; the default is the game's own).
    inline const Tuning*& ActiveTuning() { static const Tuning* t = &DefaultTuning(); return t; }

    // The estimate inputs of one actor, from what the GAME can read of him: his drawn weapon (or the spell in his hand) through the
    // engine's own damage and rate model (I8 research 2.1 / 2.4), his armor, his magic resistance, the damage he has been taking.
    inline void FillEstimate(const Fight& F, const Body& o, Combatant& k) {
        const Rules& r = F.D->rules; const ActorSpec& sp = *o.spec;
        k.hit = 0; k.hitsPerSec = 0; k.hitIsMagic = false;
        const Ctl* c = o.ctl >= 0 ? &F.ctl[static_cast<std::size_t>(o.ctl)] : nullptr;
        if (o.casterMode) {
            float best = 0, cast = 1.0f; const std::size_t n = c ? c->build->spells.size() : sp.spells.size();
            for (std::size_t i = 0; i < n; ++i) { const SimSpell* s = F.SpellOf(o, static_cast<int>(i)); if (!s || s->e.nature != Prune::Nature::Offense) continue;
                const float cost = c ? Fight::PickCost(*c, o, i) : F.CostOf(o, *s, i); if (cost > o.c.mp) continue; const float dm = s->dmg + s->dot * s->dotDur; if (dm > best) { best = dm; cast = s->castSec; } }
            if (best > 0) { k.hit = best * o.dmgScale; k.hitsPerSec = 1.0f / (cast + TM::castRecover + 0.25f); k.hitIsMagic = true; }
        }
        if (!(k.hit > 0)) {
            const bool ranged = o.rangedMode && sp.ranged.Has(); const Weapon& w = ranged ? sp.ranged : sp.melee;
            k.hit = WeaponDamage(r, sp, w, false) * o.dmgScale;
            k.hitsPerSec = (w.Has() ? w.speed : 1.0f) * static_cast<float>(ranged ? F.D->G("fCombatDPSBowSpeedMult", 0.2) : F.D->G("fCombatDPSMeleeSpeedMult", 1.0));
        }
        k.armor = ArmorMitigation(r, F.ArmorOf(o), sp.pieces); k.magicResist = F.ResistOf(o, kAvResistMagic); k.lossPerSec = o.recentDmg / 2.0f;
        // SIM V3 `burst` (iaus/Fills.cpp:587, written with lossPerSec): the gross rate and the largest burst, read at his last sample (World.h SampleBursts).
        if (g_v3.burst) { k.grossPerSec = o.burstGross; k.maxHit = o.burstMax; }
    }

    // WHAT THE SNAPSHOT IS TOLD of it: only the fills that are on (Fills.cpp `write what is switched on`). FillEstimate itself always measures all: the hit
    // sink reads it whatever is told (World.h NoteHit). TO ADD A FILL: its g_fill switch (Data.h), a line here, its row in shipped/ship_rows.py and Ship.h.
    inline void TellEstimate(const Fight& F, const Body& o, Combatant& k) {
        FillEstimate(F, o, k); static const Combatant none{};
        if (!g_fillArmor) { k.armor = none.armor; k.magicResist = none.magicResist; }
        if (!g_fillHit) { k.hit = none.hit; k.hitsPerSec = none.hitsPerSec; k.hitIsMagic = none.hitIsMagic; }
        if (!g_fillLoss) { k.lossPerSec = none.lossPerSec; k.grossPerSec = none.grossPerSec; k.maxHit = none.maxHit; }
    }

    // Concealment::Prepare: true when a FRESH point is known (younger than 3 s, of the kind asked). At most one pick per 1.5 s;
    // its answer lands a few frames later (0.1 s), so the lap that asks never has it.
    // kind (Concealment::Kind, batch I): 0 hide, 1 flee, 2 back-off (picked like a flee: a point away, no cover), 3 the hidden step
    // (its own candidates, for one foe). ONE pick slot per follower: a pick of another kind replaces the one before (MFO-B830).
    inline bool PreparePickKind(const Fight& F, const Ctl& c, const Body& self, int kind, std::uint32_t target = 0, bool bow = false) {
        Ctl::Pick& p = c.pick;
        const bool fresh = p.valid && p.kind == kind && (kind != 3 || p.target == target) && F.now >= p.readyAt && F.now - p.readyAt < 3.0;
        if (F.now - p.askedAt >= 1.5) { p.askedAt = F.now; float gx = 0, gy = 0;
            p.valid = kind == 3 ? F.StepPick(self, c, target, bow, gx, gy) : F.ConcealPick(self, c, kind != 0, gx, gy);
            p.flee = kind == 1; p.kind = kind; p.target = target; p.x = gx; p.y = gy; p.readyAt = F.now + 0.1; return fresh && p.valid; }
        return fresh;
    }
    inline bool PreparePick(const Fight& F, const Ctl& c, const Body& self, bool flee) { return PreparePickKind(F, c, self, flee ? 1 : 0); }

    // The tuning every IausPolicy starts from (Tune.h points it at a searched copy; the default is the game's own).

    // THE SPELL ESTIMATES OF ONE BOOK ENTRY, as the game's reader fills them (native iaus/Fills.cpp MeasureSpell, mirrored after fix/spell-worth).
    //   measured   every spell, except an OFFENSE spell with an indirect effect (SimSpell::indirect, from the record's archetypes) and NO direct health
    //              damage: Estimate::DamageUnmeasurable, native's own rule. A bolt with a rider is measured by its direct damage (a lower bound).
    //   damage     one cast's health total; a concentration spell is counted for ONE second (Fills.cpp Total), where the lab's SimSpell holds its 2 s stream.
    //   levelCap   the level cap of a Calm / Demoralize / Frenzy / Turn Undead effect (the record's magnitude; the lab has no cap perk).
    // NOT IN THE EXTRACT, so not mirrored: effect and MGEF conditions (native counts conditional damage effects once, by the largest; the lab sums every
    // effect), SPIT spellType (poisonType stays false: every spell reads magic resist first), the hazard a spell spawns (its damage is nobody's here).
    // `--spell-rules old` is the reader of the 11-23 field run: any indirect effect = unmeasured, no level cap read. `all` = every spell measured.
    [[nodiscard]] inline bool SpellMeasured(const SimSpell& s) {
        const bool off = s.e.nature == Prune::Nature::Offense; const float direct = s.dmg + s.dot * s.dotDur;
        if (g_spellRules == 2 || s.e.source != SpellSource::Spell) return true;
        if (g_spellRules == 1) return !(off && s.indirect);
        return !Estimate::DamageUnmeasurable(off, s.indirect, direct);
    }
    inline void FillSpellEstimate(const SimSpell& s, SpellEntry& e) {
        const float per = s.e.concentration ? 0.5f : 1.0f;   // Data.h Classify doubled a stream's per-second numbers for its 2 s
        e.measured = SpellMeasured(s);
        e.damage = e.measured ? (s.dmg + s.dot * s.dotDur) * per : 0.0f; e.heal = (s.heal + s.hot * s.hotDur) * per; e.controlSec = s.ctrl ? s.ctrlDur : 0.0f;
        e.levelCap = (g_spellRules == 0 && s.ctrl && !s.ctrlPar && s.ctrlMaxLevel < 1e8f && s.dmg + s.dot * s.dotDur <= 0.0f) ? (std::max)(1.0f, s.ctrlMaxLevel) : 0.0f;   // native iaus/Fills.cpp "if (damage > 0.0f) levelCap = 0.0f": a spell with a working health damage effect carries no cap (choice review, SEV-4)
        // S11b (native/iaus/SpellWorth.h; read only while sw.live > 0): the same inputs as native iaus/Fills.cpp ReadSpellForm / MeasureSpell
        const bool conc = s.e.concentration;
        e.chargeSec = s.castSec;   // a stream's is never read (it holds, it does not charge)
        if (!conc && e.measured) { e.dotPerSec = s.dot; e.dotSec = s.dotDur; e.directDamage = s.dmg; }
        e.buffResists.clear(); e.buffArmor = e.buffSec = -1.0f;
        if (s.e.nature == Prune::Nature::Buff) {
            if (s.armor > 0.0f) e.buffArmor = s.armor;
            if (s.resistBuff > 0.0f && s.resistBuffAv >= 0) e.buffResists.emplace_back(s.resistBuffAv, s.resistBuff);
            if (e.buffArmor >= 0.0f || !e.buffResists.empty()) e.buffSec = s.buffDur;
        }
    }
    // Generate, and under `--spell-rules old` the facts as the game of the 11-23 field run filled them: an unmeasured offense spell's damage did not apply
    // (expDamage < 0: DamageValue and Overkill off, so every such spell TIED), and the exploit term read the foe's resist for every spell (a measured one's
    // resist was counted in the damage too). The other parts of fix/spell-worth (immune pairs dropped, the per-second comparison) stay as native has them.
    [[nodiscard]] inline Generated SimGenerate(const Snapshot& sn, const ClassGate& gate, const Tuning& t) {
        Generated g = Generate(sn, gate, t);
        MFO_G0_CANDS(g)
        if (g_spellRules != 1) return g;
        for (Candidate& k : g.actions) { if (k.family != Family::CastOffense || !k.form) continue;
            const SpellEntry* e = nullptr; for (const SpellEntry& x : sn.book.entries) if (x.form == k.form) { e = &x; break; }
            if (!e || e->source != SpellSource::Spell) continue;
            if (!e->measured) { k.f.expDamage = -1.0f; k.f.expRate = -1.0f; k.f.effectRate = 0.0f; }
            if (e->resistAv >= 0) for (const Combatant& f : sn.foes) if (f.id == k.target) { const float r = f.Resist(e->resistAv); k.f.resist = std::isfinite(r) ? r : 0.0f; break; }
        }
        return g;
    }

    // WHAT HIS CLASS USES, FOR THE BUFF RULE (review N1 of bdad70d2; the game: Logistics::BuffRolesFor): the ONE pick (Snapshot.h BuffRolesFor) over his gate
    // and his loadout. The lab's loadout is the kit's own (Setup.h FillConsumablesV1): a weapon user unless a mage, ranged for the ranged family, a caster for a
    // mage or a casting class; no lab body sneaks by its loadout (a sneak class does, through the gate). MakeSnapshot and the drink split both read this.
    [[nodiscard]] inline MFO::Iaus::BuffRoles SimBuffRoles(const Ctl& c) {
        MFO::Iaus::BuffRoles lo; lo.melee = c.fam != Cls::Mage; lo.ranged = c.fam == Cls::Ranged; lo.caster = c.fam == Cls::Mage || c.gate.spellsOnClass;
        return MFO::Iaus::BuffRolesFor(c.gate, lo);
    }

    // a_t: the tuning the gather reads (the game's gather reads DefaultTuning().bowWeaponRange, iaus/Candidates.cpp; the lab reads the searched copy so
    // `t.bowRange` moves the gather and the generator together).
    inline void MakeSnapshot(const Fight& F, int ci, Snapshot& sn, const Tuning& a_t = *ActiveTuning()) { SIM_PROF_SCOPE(MakeSnapshot);
        const Ctl& c = F.ctl[static_cast<std::size_t>(ci)]; const Body& self = F.b[static_cast<std::size_t>(c.body)];
        sn.self = self.c; sn.self.dist = 0; sn.self.targetId = c.steer ? c.steer : self.c.targetId;
        sn.drawn = c.drawn;   // before the foes: Reposition::InWeaponRange reads it (iaus/Candidates.cpp fills the posture first too)
        if (F.estimates) TellEstimate(F, self, sn.self);
        // 1dfcuabd22x (iaus/Fills.cpp:345): the share of his weapon damage that needs the LEFT hand, 1 = a bow / crossbow / two-hander (the lab carries no
        // second melee weapon: no 0.5 row). Filled with `hit`, and only where a stream HOLDS a hand (the `hands` switch): the v2 world has no such cost.
        if (F.estimates && g_v3.hands && g_mirror && !self.casterMode && sn.self.hit > 0.0f && F.TwoHandWeapon(self)) sn.self.weaponLeftShare = 1.0f;
        std::vector<int> elems;
        for (const auto& e : c.book.entries) if (e.resistAv >= 0 && std::find(elems.begin(), elems.end(), e.resistAv) == elems.end()) elems.push_back(e.resistAv);
        const Body& pl = F.b[0]; const bool his = &self == &pl;   // the player's own brain (g_playerFollower): in his party nobody is `the player`, his mates are allies like any other
        if (his) sn.self.isPlayer = false;
        // G2 Layer 1 (iaus/Candidates.cpp): each foe's GROUP record of him. One foe group in the lab, so every foe carries the same
        // answer, as every member of one group does in the game. Stealth off: not read (Unknown), as before the stealth model.
        const Tri detects = StealthModel() ? (F.GroupDetects(self) ? Tri::Yes : Tri::No) : Tri::Unknown;
        // SIM V3 (chase): the game's confidence cap (Confidence::ChaseRadius), in 3D, and the held-foe waiver of iaus/Candidates.cpp:345-353.
        if (g_v3.chase) sn.chaseCap = F.ChaseCap(self, c); else if (c.leashScale > 0.0f) F.NoteTrend(self, c);   // his leash reads the trend too
        int capLive = 0, capDropped = 0, capWaived = 0, capKept = 0;
        if (g_v3.chase && g_mirror && F.entryRoad && !c.entryEnded) {   // the Standing entry foe (World.h Ctl::entryFoe, MODEL)
            if (c.entryFoe == 0) { const Body* e = F.Find(self.c.targetId); if (e && e->role == Role::Foe && Fight::Up(*e)) c.entryFoe = e->c.id; }
            else { const Body* e = F.Find(c.entryFoe); if (!e || !Fight::Up(*e) || (self.c.targetId != 0 && self.c.targetId != c.entryFoe)) { c.entryFoe = 0; c.entryEnded = true; } } }
        for (const Body& o : F.b) {
            if (&o == &self || !o.alive) continue;
            if (o.role == Role::Foe) {
                if (o.c.downed) continue;
                Combatant k = o.c; k.dist = Fight::Dist(self, o); ++capLive;
                if (k.dist > sn.chaseCap) {
                    // kept while Harbinger holds the engagement on it AND it fights him or the player (marth 11-13), through the game's ONE reader
                    // (Snapshot.h ChaseWaived). heldId = his act.attack pin (Ctl::steer, APMFBridge::PinnedTarget). entryId = Harbinger's Standing-entry
                    // foe (APMFBridge::CombatEntryStateOf): MODEL, the foe his combat was entered on (World.h Ctl::entryFoe).
                    // --waiver self = the game of 10-19 (it must fight HIM); --waiver none = no waiver. v2 has no waiver.
                    const std::uint32_t heldId = g_v3.chase ? c.steer : 0u, entryId = g_v3.chase && F.entryRoad ? c.entryFoe : 0u;
                    const bool fights = g_waiver == 2 ? (o.c.targetId == self.c.id || (F.Find(o.c.targetId) && F.Find(o.c.targetId)->Party())) : g_waiver == 1 ? o.c.targetId == self.c.id : false;
                    if (ChaseWaived(o.c.id, heldId, entryId, fights)) { ++capWaived; k.chaseWaived = g_mirror; }   // act.attack scores it at the cap's edge (Catalogue.cpp ChaseX), no veto
                    // 11-17 A3 (iaus/Candidates.cpp): the cap limits MOVEMENT, not shots and not the threat read. Kept, marked noApproach: a foe inside
                    // his bow's range (Reposition::InWeaponRange, Tuning::bowWeaponRange) and any foe that targets HIM. v2 keeps none.
                    else if (g_v3.chase && g_mirror && (Reposition::InWeaponRange(sn, k.dist, a_t.bowWeaponRange) || o.c.targetId == self.c.id)) { ++capKept; k.noApproach = true; }
                    else { ++capDropped; continue; }
                }
                k.rangedWeapon = o.rangedMode && (g_fillHit || !F.estimates); k.swinging = g_fillSwing && (o.act == Act::Swing || o.act == Act::Power) && o.hitAt >= 0; k.casting = g_fillCasting && o.act == Act::Cast && o.hitAt >= 0;   // swinging: [Debug] bIausFillSwing (--no-fill-swing = the shipped default)
                if (!F.tauntVisible) k.taunted = false;
                k.tauntedByMe = F.tauntVisible && o.tauntBy == self.c.id && F.now < o.tauntUntil;   // Taunt::TauntedBy(foe, self)
                k.detectsMe = detects;
                const Body* tg = F.Find(o.c.targetId);
                k.targetIsCompanion = tg && tg->Party() && tg->c.id != self.c.id;
                k.paralysed = F.now < o.ctrlUntil; k.fleeing = F.now < o.fleeUntil; k.blocking = F.now < o.blockUntil;
                k.sight = F.Sees(self, o) ? Sight::Visible : Sight::Occluded; k.sightEngine = k.sight;
                // One ray model in the sim (sightEngine = sight), so one age serves both bases. The 1 ms floor is the
                // native NoteOcclusion's: 0 means untracked, which takes no hold.
                if (k.sight == Sight::Occluded) k.occludedSec = (std::max)(1.0e-3f, static_cast<float>(F.now - c.occSince.try_emplace(k.id, F.now).first->second));
                else c.occSince.erase(k.id);
                k.occludedSecEngine = k.occludedSec;
                k.resists.clear(); for (int av : elems) k.resists.push_back({ av, F.ResistOf(o, av) });
                if (F.estimates) TellEstimate(F, o, k);
                sn.foes.push_back(std::move(k));
            } else if (o.role == Role::Player || o.role == Role::Follower) {
                Combatant k = o.c; k.dist = Fight::Dist(self, o); k.sight = F.Sees(self, o) ? Sight::Visible : Sight::Occluded; k.sightEngine = k.sight;
                if (F.estimates) TellEstimate(F, o, k);
                if (F.estimates) for (const Body& h : F.b) if (&h != &self && h.ctl >= 0 && h.act == Act::Cast && h.hitAt >= 0 && h.actTarget == o.c.id) { const SimSpell* hs = F.SpellOf(h, h.actSpell); if (hs && hs->e.nature == Prune::Nature::Heal) k.beingHealed = true; }
                if (o.ctl >= 0) { const Ctl& oc = F.ctl[static_cast<std::size_t>(o.ctl)]; if (oc.gate.spellsOnClass) for (const SimSpell& hs : oc.build->spells) k.healer |= hs.healOther; }
                sn.allies.push_back(std::move(k));
            }
        }
        if (ci == 0) { Tally& vt = const_cast<Fight&>(F).t;   // the cap's tallies (a rollout copy's tallies are thrown away with it)
            if (capLive > 0) { ++vt.capLaps; vt.capSum += sn.chaseCap; if (capDropped > 0) ++vt.capDropLaps; if (capDropped == capLive) ++vt.capStarveLaps; vt.capWaived += capWaived; vt.capKept += capKept; } }
        if (g_v4.light) {   // S4 (iaus/Light.h): what the native fillers will read in G6
            const auto fill = [&](Combatant& k, const Body& o) {
                k.sneaking = o.sneaking; k.hideRun = F.WantsDarkNow(o) && !o.sneaking && F.now >= o.cloakUntil; k.invisible = F.now < o.cloakUntil || F.now < o.invisUntil; k.sneakClass = o.ctl >= 0 && F.ctl[static_cast<std::size_t>(o.ctl)].gate.darkClass;
                k.darkAgoSec = o.darkAt > -1e8 ? static_cast<float>(F.now - o.darkAt) : MFO::Iaus::kInf; k.light = g_lightScale * F.LightOn({ o.c.x, o.c.y, o.c.z }, o.nav.tri);
                k.inPlayerView = &o == &pl ? Tri::Yes : F.Sees(pl, o) && Fight::AngleDeg(pl, o) < 60.0f ? Tri::Yes : Tri::No; k.lights.clear(); for (const Body::Lit& q : o.lit) if (q.until > F.now) k.lights.push_back({ q.spell, q.caster, false });
                if (g_moveFault->noVeto) { k.sneaking = k.hideRun = k.invisible = k.sneakClass = false; k.darkAgoSec = MFO::Iaus::kInf; } if (g_moveFault->noNeed) { k.light = -1.0f; k.inPlayerView = Tri::Unknown; k.isPlayer = false; } };
            fill(sn.self, self); for (Combatant& a : sn.allies) if (const Body* o = F.Find(a.id)) fill(a, *o);
            sn.decastRoad = g_decastRoad; }
        sn.moveAsk = F.move && !g_moveFault->noMoveHeal;   // the movement pass pairs his ranking with places
        sn.playerId = his ? 0u : pl.c.id; sn.currentTargetId = sn.self.targetId;
        sn.hasBook = true; sn.book = c.book; sn.buffRoles = SimBuffRoles(c);
        for (std::size_t i = 0; i < sn.book.entries.size(); ++i) {
            SpellEntry& e = sn.book.entries[i]; e.activeOn.clear(); e.cost = Fight::PickCost(c, self, i);
            for (const auto& pr : c.active[i]) if (pr.second > F.now) e.activeOn.push_back(pr.first);
            e.liveSummon = c.summonUntil[i] > F.now;
            if (g_v4.light && c.build->spells[i].lights) {   // S4: a light spell, and whom the claim road's proxy serves (the player and every follower; native asks per recipient in G6)
                e.light = true; e.lightRadius = g_lightT.buffRadiusU; e.allyRoadOn.clear(); for (const Combatant& a : sn.allies) e.allyRoadOn.push_back(a.id); }
            if (F.estimates && g_fillSpells) FillSpellEstimate(c.build->spells[i], e);
        }
        sn.book.kit.arrows = self.spec->ranged.anim == 7 ? self.arrows : 0; sn.book.kit.bolts = self.spec->ranged.anim == 9 ? self.arrows : 0;
        {   // batch 3 part C: what his perks multiply (Snapshot::PerkRead), from the lab's perk chain (Load.h: atkMult at the melee weapon's skill,
            // rangedAtkMult at the bow's); the game does not fill it yet. Read only by Cons::BoostPosturePerks, shipped flat (bit-identical).
            sn.perks.read = true; const float mel = self.spec->melee.Has() ? self.spec->atkMult : 1.0f, rng = self.spec->rangedAtkMult > 0.0f ? self.spec->rangedAtkMult : 1.0f;
            sn.perks.weaponDamage = { mel, mel, rng, rng };
            if (g_v3.perks) {   // SIM V3 (perk-effects.md 9, iaus/PerkEffects.cpp:270): per School identity, the MEAN over the spells he knows of that school of what his perks multiply cost and magnitude by
                std::array<float, kSchools> cs{}, ms{}; std::array<int, kSchools> n{};
                for (std::size_t i = 0; i < c.build->spells.size() && i < c.book.entries.size(); ++i) { const SpellEntry& e = c.book.entries[i]; if (e.source != SpellSource::Spell || e.school < 0 || static_cast<std::size_t>(e.school) >= kSchools) continue;
                    const auto si = static_cast<std::size_t>(e.school); cs[si] += c.build->spells[i].perkCost; ms[si] += c.build->spells[i].perkMag; ++n[si]; }
                sn.perks.spellsRead = true;
                for (std::size_t si = 0; si < kSchools; ++si) if (n[si] > 0) { sn.perks.spellCost[si] = cs[si] / static_cast<float>(n[si]); sn.perks.spellMagnitude[si] = ms[si] / static_cast<float>(n[si]); sn.perks.spellCount[si] = static_cast<std::uint8_t>(std::min(n[si], 255)); }
            } }
        sn.meleeInRightHand = c.drawn == PostureKind::Melee || c.drawn == PostureKind::Silver;
        sn.meleeOnly = c.fam == Cls::Melee && sn.meleeInRightHand && !c.gate.spellsOnClass;
        // THE REACH READS (iaus/Fills.cpp LearnReach step 3, iaus/ReachBook.h): both EDGE values of the blade in his hand, 0 while nothing is learned or
        // another weapon is drawn (the readers then answer fMeleeReach). weaponEdge = one blow (the height line, StrikeReady); comboEdge = the sequence he
        // would start (the attack's range test, the swing gate of PowerAttack / Bash). marth 2026-11-17 supersedes rulings Q68 / Q70 here.
        if (g_learnReach && sn.meleeInRightHand && self.spec->melee.Has()) { sn.weaponEdge = c.reach.BlowEdge(self.c.id, kReachWeapon); sn.comboEdge = c.reach.ComboEdge(self.c.id, kReachWeapon); }
        sn.mortal = (g_followerDeath || his) && g_mortalKnown; sn.regroupRoad = g_regroupRoad; sn.groundRoad = g_groundRoad; sn.bashRoad = g_bashRoad;
        // The held guard (iaus/Candidates.cpp): Harbinger serves ch.31 Block and his hands can block now (MODEL: a melee weapon is drawn).
        // guardHeld = a request of his is out or the guard is up (APMFBridge::BlockHoldLive). --roads block keeps the older lab switch.
        sn.blockRoad = g_blockRoad || (g_t2.block && sn.meleeInRightHand && self.spec->melee.Has());
        sn.guardHeld = g_t2.block && self.act == Act::Block && self.actIaus && F.now < self.blockUntil;
        sn.equippedSpell = g_t2.range ? c.handSpell : 0u; sn.equippedSpellOther = g_t2.range && g_t2.hands ? c.handSpell2 : 0u; sn.touchSpent = g_t2.range && F.TouchSpent(c); sn.chosenCast = g_t2.range && g_t2.hands ? c.chosenForm : 0u;   // card H4: Snapshot::equippedSpell (MODEL: the last book spell he cast is the one in his hand)
        sn.tauntEnabled = g_taunt && c.gate.taunt; sn.tauntReach = g_tauntReach; sn.combatSec = static_cast<float>(F.now); sn.scrollRoad = F.scrollRoad;
        // card I6: no taunt candidate while his attempt is in flight or a foe is still pinned to him (Taunt::Busy)
        if (F.tauntVisible) { sn.tauntBusy = self.act == Act::Taunt && F.now < self.actEnd; for (const Body& o : F.b) if (o.role == Role::Foe && o.alive && o.tauntBy == self.c.id && F.now < o.tauntUntil) sn.tauntBusy = true; }
        // a heal of his own in flight: the hand it stands on is held, and the stream is live on its recipient
        if (self.act == Act::Cast && self.hitAt >= 0) { const SimSpell* s = F.SpellOf(self, self.actSpell);
            if (s && s->e.nature == Prune::Nature::Heal) { sn.handBusyLeft = sn.handBusyRight = true; sn.liveStreams.push_back({ s->e.form, self.actTarget == self.c.id ? 0u : self.actTarget, Tri::Yes }); } }
        if (g_v3.hands && self.stream.live) {   // SIM V3 (hands): a stream stands on his LEFT hand (cast/Actuation_internal.h:162). MODEL: the game fills handBusy for a heal only (design note N2)
            sn.handBusyLeft = true; const SimSpell* s = F.SpellOf(self, self.stream.spell);
            if (s && s->e.nature == Prune::Nature::Heal) sn.liveStreams.push_back({ s->e.form, self.stream.target == self.c.id ? 0u : self.stream.target, Tri::Yes }); }
        if (g_v3.casterhold) sn.spellsHoldPrev = c.spellsHold;   // Candidates::Build: the posture latch carries over
        if (StealthModel()) {   // the stance, the hold road, card G3's road and its point (iaus/Candidates.cpp Prepare, mirrored)
            sn.selfSneaking = self.stealthy && self.sneaking; sn.hideRoad = !g_stealthG1 && sn.selfSneaking;   // Candidates.cpp: selfSneaking = IsSneaking && (bSneakInCombat || the hide's claim)
            sn.concealRoad = g_hideRoad; sn.fleeRun = sn.concealRoad && c.runPhase == 3;
            bool hideOrFlee = false;
            if (sn.concealRoad && c.runPhase == 0 && !c.stanceHeld) {
                const float hpPct = self.c.hpMax > 0.0f ? self.c.hp / self.c.hpMax : 1.0f;
                const bool hide = !g_noG3 && c.gate.sneakClass && c.gate.disengage && Disengage::Found(sn);
                const bool flee = !g_noG3 && Disengage::FleeWanted(c.gate, hpPct, sn);
                if (hide || flee) sn.concealPoint = PreparePick(F, c, self, !hide);
                hideOrFlee = hide || flee;
            }
            if (sn.concealRoad && c.runPhase == 0) {   // a held stance (the hidden hold) does not bar these two: it is where the step is for
                // BATCH I (iaus/Candidates.cpp, mirrored): the two other short H3 runs share the hide road's switch and the ONE pick slot. A pick
                // is asked only while the generator could use it, and never while a hide or a flee is wanted.
                sn.backOffRoad = (g_t2.range && c.gate.spellsOnClass) || (g_t2.backoff && c.gate.backOffPressed);   // the road is the hide road's; the lab's switches gate WHO has a need
                sn.stepRoad = g_t2.step;
                if (!hideOrFlee && !sn.foes.empty()) {
                    if (sn.backOffRoad && Reposition::BackOffNeed(sn, c.gate) > 0.0f) sn.backOffPoint = PreparePickKind(F, c, self, 2);
                    else if (sn.stepRoad) { if (const Combatant* tgt = Reposition::StepTarget(sn)) sn.stepPoint = PreparePickKind(F, c, self, 3, tgt->id, sn.drawn == PostureKind::Bow); }
                }
            }
        }
        if (g_mirror) for (const Ctl::FireRefusal& r : c.fireRefused) {   // 11-17b (iaus/Candidates.cpp): a pair refused for the line of fire stays refused for Tuning::fireLineKeepSec
            if (F.now - r.at > static_cast<double>((std::max)(0.0f, a_t.fireLineKeepSec))) continue;
            const auto n = std::find_if(sn.willWork.begin(), sn.willWork.end(), [&](const SpellTargetNote& w) { return w.spell == r.spell && w.target == r.foe; });
            if (n != sn.willWork.end()) n->answer = Tri::No; else sn.willWork.push_back({ r.spell, r.foe, Tri::No }); }
        for (const SpellTarget& w : (F.g10Sticky ? c.asked : c.wants)) {   // G10: only the pairs the last decision ranked on top have an answer (main); sticky = experiment
            const Body* d = F.Find(w.target); if (!d) continue;
            for (std::size_t i = 0; i < c.book.entries.size(); ++i) if (c.book.entries[i].form == w.spell) sn.willWork.push_back({ w.spell, w.target, F.WillWorkFor(c, c.build->spells[i], *d) });
            if (std::find(c.wwMirror.begin(), c.wwMirror.end(), w) == c.wwMirror.end()) const_cast<Ctl&>(c).wwMirror.push_back(w);   // the ask is the prefetch
        }
    }

    // Engine::FillCooldowns over the sim's own store (Cooldowns::Remaining(T) = T - since while recent, else 0).
    inline void FillCooldowns(const Ctl& c, std::span<Candidate> cands, double now, const Tuning& T) {
        for (auto& k : cands) {
            const auto it = c.firedAt.find(CooldownId(KeyOf(k)));
            const float since = it == c.firedAt.end() ? kInf : static_cast<float>(now - it->second);
            k.f.hardCooldownLeft = k.f.hardCooldownSec > 0.0f && since < k.f.hardCooldownSec ? k.f.hardCooldownSec - since : 0.0f;
            k.f.sinceFired = since < T.softCooldownSec ? since : kInf;
        }
    }

    enum class Fired : std::uint8_t { Yes, Declined, Invalid };

    // ── CARD G3 IN THE LAB (native/Concealment.cpp Begin / Service / end, mirrored) ──────────────────────────────────────────
    // The run is the H3 drive: he runs to the point (World.h Brain, runPhase), nothing is swung or cast on the way (the ch.7 deny).
    //   HIDE (a sneak class): his decisions are skipped while it stands. It ends HIDDEN after two consecutive laps on which the foe
    //     group does not detect him (on the way or at the point; the stance claim is kept for G2's hold row), or when he is hit at
    //     the point, or FAILED after 10 s without arriving or 12 s at the point still detected.
    //   FLEE (any other disengage class): his decisions go on (Snapshot::fleeRun: no offense, his own heals boosted). It ends when
    //     he is healed past 30%, on arrival, or FAILED after 10 s.
    // The Disengage family's hard cooldown counts from the END, however it ended.
    [[nodiscard]] inline Key DisengageKey() { Candidate k; k.family = Family::Disengage; return KeyOf(k); }
    inline void EndRun(Fight& F, int ci, bool keepStance, int how) {   // how: 0 the purpose was met (hidden / healed), 1 ended without it (arrived / hit), 2 FAILED, 3 he went down on the run
        Ctl& c = F.ctl[static_cast<std::size_t>(ci)]; const bool flee = c.runPhase == 3; const Body& x = F.b[static_cast<std::size_t>(c.body)];
        if (F.trace) std::fprintf(F.trace, "%7.2f  G3 %s: %s run over (%s)%s\n", F.now, x.c.name.c_str(), flee ? "flee" : "hide", how == 0 ? (flee ? "healed past the line" : "hidden") : how == 1 ? (flee ? "arrived" : "hit at the point") : how == 3 ? "he went down" : "FAILED", keepStance ? ", the stance is kept for the hold row" : "");
        if (ci == 0) F.t.runLenSec += F.now - c.runStart;
        if (ci == 0 && how == 3) ++F.t.runDowns;
        else if (ci == 0) { Tally& t = F.t; if (flee) { (how == 0 ? t.fleeHealed : how == 1 ? t.fleeArrived : t.fleeFail)++; t.fleeHpGain += static_cast<double>((x.c.hp - c.runHp) / std::max(1.0f, x.c.hpMax)); } else if (how == 0) ++t.hideOk; else if (how == 2) ++t.hideFail; }
        RunOver(F, ci); c.runPhase = 0; c.hiddenReads = 0; c.stanceHeld = keepStance; c.firedAt[CooldownId(DisengageKey())] = F.now;
    }
    // fromOracle: the oracle's own flee may start above the 30% line; it then ends 15 points of health above where it began.
    inline bool BeginRun(Fight& F, int ci, bool flee, bool fromOracle = false) {
        Ctl& c = F.ctl[static_cast<std::size_t>(ci)]; Body& x = F.b[static_cast<std::size_t>(c.body)];
        if (c.runPhase != 0 || !c.pick.valid || c.pick.kind != (flee ? 1 : 0) || !Fight::Up(x)) return false;
        if (ci == 0) { ++F.t.runsBegun; c.runMeasured = true; c.runSafeAt = -1; }
        if (g_t2.dnd) { x.dndUntil = F.now + 6.0; if (ci == 0) ++F.t.dndRuns; }   // --disengage-dnd: started by the disengage pick, 6 s, every foe
        c.runPhase = flee ? 3 : 1; c.runStart = F.now; c.runX = c.pick.x; c.runY = c.pick.y; c.hiddenReads = 0; c.runHp = x.c.hp; c.pick.valid = false;   // Begin consumes the pick
        c.steer = 0; c.moveUntil = 0; x.holdUntil = 0; x.retreatUntil = 0; c.runFromOracle = fromOracle; RunFile(F, ci, flee ? RunKind::Flee : RunKind::Hide, c.runX, c.runY);
        c.fleeLine = fromOracle ? std::max(Disengage::kFleeHealthLine, x.c.hp / std::max(1.0f, x.c.hpMax) + 0.15f) : Disengage::kFleeHealthLine;
        if (ci == 0) { if (flee) ++F.t.flees; else ++F.t.hides; }
        if (F.trace) std::fprintf(F.trace, "%7.2f  G3 %s: %s run begins -> (%.0f, %.0f), %.0f units\n", F.now, x.c.name.c_str(), flee ? "flee" : "hide", c.runX, c.runY, std::hypot(c.runX - x.c.x, c.runY - x.c.y));
        return true;
    }
    // BATCH I: the two short runs (Concealment Kind::BackOff / Kind::Step). They do not stamp the Disengage cooldown (their families pace
    // themselves: Tuning::backOffCooldownSec / stepCooldownSec from the fire) and they are not counted as G3 runs.
    inline bool BeginShortRun(Fight& F, int ci, int kind) {
        Ctl& c = F.ctl[static_cast<std::size_t>(ci)]; Body& x = F.b[static_cast<std::size_t>(c.body)];
        if (c.runPhase != 0 || !c.pick.valid || c.pick.kind != kind || !Fight::Up(x)) return false;
        c.runPhase = kind == 2 ? 4 : 5; c.runStart = F.now; c.runX = c.pick.x; c.runY = c.pick.y; c.hiddenReads = 0; c.runHp = x.c.hp; c.pick.valid = false;
        c.moveUntil = 0; x.holdUntil = 0; x.retreatUntil = 0; c.runFromOracle = false; if (kind == 3) c.steer = 0; RunFile(F, ci, kind == 2 ? RunKind::BackOff : RunKind::Step, c.runX, c.runY);
        if (ci == 0) { if (kind == 2) ++F.t.backOffs; else ++F.t.steps; }
        if (F.trace) std::fprintf(F.trace, "%7.2f  %s %s: run begins -> (%.0f, %.0f), %.0f units\n", F.now, kind == 2 ? "BACK-OFF" : "STEP", x.c.name.c_str(), c.runX, c.runY, std::hypot(c.runX - x.c.x, c.runY - x.c.y));
        return true;
    }
    inline void EndShortRun(Fight& F, int ci, bool keepStance, const char* why) {
        Ctl& c = F.ctl[static_cast<std::size_t>(ci)];
        if (F.trace) std::fprintf(F.trace, "%7.2f  %s %s: run over (%s)\n", F.now, c.runPhase == 4 ? "BACK-OFF" : "STEP", F.b[static_cast<std::size_t>(c.body)].c.name.c_str(), why);
        RunOver(F, ci); c.runPhase = 0; c.hiddenReads = 0; if (keepStance) c.stanceHeld = true;
    }
    // Once per lap of that follower, before his decision. true = the run holds him (his scan is skipped this lap).
    inline bool ServiceRunOnce(Fight& F, int ci);
    inline bool ServiceRun(Fight& F, int ci) {   // idempotent within one world step (a rollout policy and the policy under it both ask)
        Ctl& c = F.ctl[static_cast<std::size_t>(ci)];
        if (c.runServedAt != F.now) { c.runServedAt = F.now; c.runServedHold = ServiceRunOnce(F, ci); }
        return c.runServedHold;
    }
    // Concealment.cpp Service, the blow from stealth: the hide's stance stands from the pick until the blow resolves: his hit (the mark of ForceDetect), or the swing
    // seen live and then over, a shot or a cast 1.5 s later (kBlowFlightMs). Not seen live yet = he walks to his target: the hold stands as it was, a reveal ends it.
    // Not mirrored: kBlowCapMs (6 s of one live engine action): no act of the lab is that long. Only with sneak OFF: under G1 the fight-long claim has the stance anyway.
    inline void ServiceBlow(Fight& F, Ctl& c, const Body& x) {
        if (c.blow == 0) return;
        const bool melee = x.act == Act::Swing || x.act == Act::Power || x.act == Act::Bash;
        const bool live = x.stream.live || ((melee || x.act == Act::Shoot || x.act == Act::Cast) && (x.hitAt >= 0 || F.now < x.actEnd));
        if (live && c.blow != 4) { c.blow = melee && !x.stream.live ? 2 : 3; c.blowAt = F.now; return; }
        if (c.blow == 1 && c.stanceHeld && !F.GroupDetects(x)) return;
        if ((c.blow == 2 || c.blow == 3) && F.now - c.blowAt <= (c.blow == 3 ? 1.5 : 0.0)) return;
        c.blow = 0; c.stanceHeld = false;
    }
    inline bool ServiceRunOnce(Fight& F, int ci) {
        Ctl& c = F.ctl[static_cast<std::size_t>(ci)]; Body& x = F.b[static_cast<std::size_t>(c.body)];
        ServiceBlow(F, c, x);
        if (c.runPhase == 0) { if (c.stanceHeld && c.blow == 0 && F.GroupDetects(x)) c.stanceHeld = false; return false; }   // a reveal ends the hide hold's claim
        if (!Fight::Up(x)) { if (c.runPhase >= 4) EndShortRun(F, ci, false, "he went down"); else EndRun(F, ci, false, 3); return false; }
        if (RunFailed(c) && c.runPhase != 2) { if (c.runPhase >= 4) EndShortRun(F, ci, false, "the way is blocked"); else EndRun(F, ci, false, 2); return false; }
        const float d = std::hypot(c.runX - x.c.x, c.runY - x.c.y);
        if (c.runPhase == 4) {   // BACK-OFF: his scan is NOT skipped (he keeps fighting on the way). Ends on arrival or at the 5 s cap (kBackOffMaxMs)
            if (d <= 90.0f) { if (ci == 0) ++F.t.backOffArrived; EndShortRun(F, ci, false, "backed off to the point; he fights on from there"); }
            else if (F.now - c.runStart > 5.0) EndShortRun(F, ci, false, "he did not reach the point in 5 s");
            return false;
        }
        if (c.runPhase == 5) {   // HIDDEN STEP: quiet (his scan is skipped, the drive denies every attack and cast). The moment a foe's group has him it stops
            if (F.GroupDetects(x)) { if (ci == 0) ++F.t.stepRevealed; EndShortRun(F, ci, false, "a foe detects him: the step stops"); return false; }
            if (d <= 90.0f) { if (ci == 0) ++F.t.stepArrived; EndShortRun(F, ci, true, "arrived: hidden at the new spot, the hold row looks again"); return false; }
            if (F.now - c.runStart > 8.0) { EndShortRun(F, ci, false, "he did not reach the step's point in 8 s"); return false; }
            return true;
        }
        if (c.runPhase == 3) {
            if (x.c.hp > c.fleeLine * x.c.hpMax) EndRun(F, ci, false, 0);
            else if (d <= 90.0f) EndRun(F, ci, false, 1);
            else if (F.now - c.runStart > 10.0) EndRun(F, ci, false, 2);
            return false;
        }
        bool anyFoe = false; for (const Body& o : F.b) if (o.role == Role::Foe && Fight::Up(o)) { anyFoe = true; break; }
        c.hiddenReads = anyFoe && !F.GroupDetects(x) ? c.hiddenReads + 1 : 0;
        if (c.hiddenReads >= 2) { EndRun(F, ci, true, 0); return false; }
        if (c.runPhase == 1) {
            if (d > 90.0f) { if (F.now - c.runStart > 10.0) { EndRun(F, ci, false, 2); return false; } return true; }
            c.runPhase = 2; c.runArrive = F.now; c.runHp = x.c.hp;   // arrived: the crouch (World.h StepWorld) and the hold start now
        }
        if (x.c.hp < c.runHp - 1.0f) { EndRun(F, ci, false, 1); return false; }
        if (F.now - c.runArrive > 12.0) { EndRun(F, ci, false, 2); return false; }
        return true;
    }

    // What firing a candidate does to the world. Declined = transparent (the walk goes on); Invalid = IAUS offered
    // something the world cannot do at all (a defect, counted).
    // a_worth: the tuning the drink split classifies with (review N8): the deciding policy's own (IausPolicy passes its T), else the active one.
    inline Fired FireRaw(Fight& F, int ci, const Candidate& k, const MFO::Iaus::WorthTable* a_worth = nullptr) {
        Ctl& c = F.ctl[static_cast<std::size_t>(ci)]; Body& x = F.b[static_cast<std::size_t>(c.body)]; Tally& t = F.t; const bool subj = ci == 0;
        const Family fam = k.family; Body* tg = k.target ? F.Find(k.target) : nullptr;
        const bool hostile = fam == Family::Attack || fam == Family::PowerAttack || fam == Family::Taunt || fam == Family::CastOffense || fam == Family::CastControl || (fam == Family::Scroll && k.scrollOf == Family::CastOffense);
        if (hostile && (!tg || !Fight::Up(*tg) || tg->Party())) return Fired::Invalid;
        const bool bodyHeld = x.hitAt >= 0 || F.now < x.staggerUntil || F.now < x.ctrlUntil || (x.actIaus && F.now < x.actEnd);
        if (F.Ordered() && StrictNoAttack(F, x) && (hostile || fam == Family::Bash || fam == Family::Exploit)) return Fired::Declined;   // a disengage under way holds his attacks
        if (RunNoSwing(F, x) && (fam == Family::PowerAttack || fam == Family::Bash)) return Fired::Declined;
        if (F.move) if (const int r = MoveReplaces(F, ci, fam)) return r > 0 ? Fired::Yes : Fired::Declined;   // S2 --spots-replace
        auto peel = [&]() { if (subj && tg && c.pressureSince >= 0 && tg->c.targetId == F.b[0].c.id) { t.peelSum += F.now - c.pressureSince; ++t.peelN; c.pressureSince = -2; } };
        // 11-17b (cast/Hands.cpp CanPreemptHand, THREAT ON THE HEALER): a concentration heal does not keep its hand from a non-heal pick while a foe is hurting him.
        if (x.stream.live && g_mirror && c.healerThreat && (fam == Family::CastOffense || fam == Family::CastControl || fam == Family::CastBuff || fam == Family::CastSummon || fam == Family::CastWard)) {
            const SimSpell* hs = F.SpellOf(x, x.stream.spell); if (hs && hs->e.nature == Prune::Nature::Heal) { F.EndStream(x, false); if (subj) ++t.healYield; } }
        if (x.stream.live) switch (fam) {   // SIM V3 (hands): a stream stands on his left hand. No second cast; a potion or a run ends it; a blow needs a one-handed blade
            case Family::Scroll: case Family::CastOffense: case Family::CastControl: case Family::CastHeal: case Family::CastBuff: case Family::CastSummon: case Family::CastWard: return Fired::Declined;
            case Family::PowerAttack: case Family::Bash: case Family::Block: case Family::Taunt: if (F.StreamHolds(x)) return Fired::Declined; break;
            case Family::DrinkHealth: case Family::DrinkStamina: case Family::DrinkMagicka: case Family::DrinkBuff: case Family::Disengage: case Family::BackOff: case Family::Step: F.EndStream(x, false); break;
            default: break; }
        auto take = [&](Act a, double dur, double hit) { x.act = a; x.actEnd = F.now + dur; x.hitAt = hit >= 0 ? F.now + hit : -1; x.actIaus = true; x.actTarget = k.target; x.blockUntil = 0; };
        switch (fam) {
        case Family::Attack:
            if (subj && c.steer != tg->c.id && c.lastTarget && c.lastTarget != tg->c.id) {}
            c.steer = tg->c.id; c.lastTarget = tg->c.id; peel(); return Fired::Yes;
        case Family::PowerAttack: {
            // The engine's road (Harbinger ch.31 kCombatMove_PowerAttack, Q82): the move is asked, and when the game refuses it (an attack
            // under way, staggered, no stamina) the gambit's cooldown is given back (Q-melee-4, Cooldowns::Forget). In the lab a refusal is
            // Declined, which never stamps the cooldown: the same end state. The refusals are counted.
            if (bodyHeld) { if (subj) ++t.powRefused; return Fired::Declined; }
            if (x.c.sp < PowerStamina(F.D->rules, x.spec->melee)) { if (subj) ++t.powRefused; return Fired::Declined; }
            c.steer = tg->c.id; peel();
            if (Fight::Dist(x, *tg) > F.Reach(x, tg) * 0.95f || tg->c.outOfMeleeReach) return Fired::Declined;   // closes first (the steer stands)
            F.StartSwing(x, *tg, Act::Power, true); return Fired::Yes; }
        case Family::Taunt: {
            if (bodyHeld) return Fired::Declined;
            if (Fight::Dist(x, *tg) > g_tauntReach) return Fired::Declined;
            take(Act::Taunt, TM::taunt, TM::taunt * 0.7); peel();
            if (subj) { ++t.taunts; if (F.now < tg->tauntUntil) ++t.tauntRedundant;
                if (static_cast<float>(tg->c.level) > 1.3f * static_cast<float>(x.c.level)) ++t.tauntsOutmatched;
                const Body& pl = F.b[0]; if (tg->c.targetId == pl.c.id && pl.c.hp < 0.4f * pl.c.hpMax) ++t.tauntSaves; }
            return Fired::Yes; }
        case Family::Retreat: x.retreatUntil = F.now + TM::retreatSec; return Fired::Yes;
        case Family::Sneak: x.holdUntil = F.now + TM::pump * static_cast<double>(F.LapTicks(x)) + 0.05; c.steer = 0; return Fired::Yes;   // the hold row: still and quiet until his next lap
        case Family::Disengage: return BeginRun(F, ci, k.f.disengageFlee) ? Fired::Yes : Fired::Declined;
        case Family::GiveGround: { if (!tg || !Fight::Up(*tg)) return Fired::Invalid; if (bodyHeld) return Fired::Declined;
            const float dx = x.c.x - tg->c.x, dy = x.c.y - tg->c.y, l = std::max(1.0f, std::hypot(dx, dy));
            c.goalX = x.c.x + dx / l * 500.0f; c.goalY = x.c.y + dy / l * 500.0f; c.moveUntil = F.now + 2.0; c.sprint = false; c.moveFight = false; if (subj) ++t.grounds; return Fired::Yes; }
        case Family::Block: {
            // No stamina is asked at the raise: MFO's hold asks none (Harbinger CombatMoveBlock.cpp CannotGuard), and it ends when a blow leaves him none (World.h PayBlock). No dead loop: each raise meets one blow, then the rest.
            if (!g_t2.block) { if (bodyHeld) return Fired::Declined; x.act = Act::Block; x.blockUntil = F.now + 1.5; x.actEnd = x.blockUntil; x.hitAt = -1; x.actIaus = true; x.c.blocking = true; if (subj) ++t.blocks; return Fired::Yes; }   // the lab's own 1.5 s guard of section 26 (--roads block before batch S)
            // THE HELD GUARD (Harbinger ch.31 kCombatMove_Block, ABI v43; apmf/BlockClaims.cpp, Q-melee-1 / Q-melee-3). FACT (that file and
            // MFO.ini): one raise holds fBlockHoldSeconds (Data.h g_blockHold); asking again past 60% of the window renews it, at most once
            // (kMaxRenewals), and after ANY hold ends no new guard is asked for 1.5 s (kRest). While it stands his own offense does not
            // run: his body is busy until blockUntil (World.h Busy) and Generate offers nothing that would drop it (Snapshot::guardHeld).
            const bool live = x.act == Act::Block && x.actIaus && F.now < x.blockUntil;
            if (live) {
                if (c.blockRenewals >= 1 || F.now < x.blockUntil - 0.4 * static_cast<double>(g_blockHold)) return Fired::Declined;
                ++c.blockRenewals; x.blockUntil = F.now + static_cast<double>(g_blockHold); x.actEnd = x.blockUntil; c.blockRestUntil = x.blockUntil + 1.5; if (subj) ++t.blockRenewals; return Fired::Yes;
            }
            if (bodyHeld || F.now < c.blockRestUntil || !x.spec->melee.Has()) return Fired::Declined;
            x.act = Act::Block; x.blockUntil = F.now + static_cast<double>(g_blockHold); x.actEnd = x.blockUntil; x.hitAt = -1; x.actIaus = true; x.c.blocking = true; c.blockRenewals = 0; c.blockRestUntil = x.blockUntil + 1.5;
            if (subj) ++t.blocks; return Fired::Yes; }
        case Family::Decast: {   // S4: the light is ended at once (MODEL of the G6 call), hands free
            Body* r = F.Find(k.target); if (!r) return Fired::Invalid;
            const auto n = std::erase_if(r->lit, [&](const Body::Lit& q) { return q.spell == k.form && (q.caster != F.b[0].c.id || &x == &F.b[0]); }); if (!n) return Fired::Invalid;
            for (Ctl& o : F.ctl) for (std::size_t i = 0; i < o.book.entries.size() && i < o.active.size(); ++i) if (o.book.entries[i].form == k.form) std::erase_if(o.active[i], [&](const auto& a) { return a.first == r->c.id; });
            if (F.trace) std::fprintf(F.trace, "%7.2f  DECAST %s ends the light on %s\n", F.now, x.c.name.c_str(), r->c.name.c_str());
            return Fired::Yes; }
        case Family::BackOff: return BeginShortRun(F, ci, 2) ? Fired::Yes : Fired::Declined;
        case Family::Step:    return BeginShortRun(F, ci, 3) ? Fired::Yes : Fired::Declined;
        case Family::Bash: { if (!tg || !Fight::Up(*tg) || tg->Party()) return Fired::Invalid; if (bodyHeld || x.c.sp < F.BashCost() || Fight::Dist(x, *tg) > F.Reach(x, tg, true) * (g_hitRule ? 1.0f : 1.1f)) return Fired::Declined;
            F.StartSwing(x, *tg, Act::Bash, true); if (subj) ++t.bashes; return Fired::Yes; }
        case Family::Regroup: { if (!tg || !Fight::Up(*tg) || !tg->Party()) return Fired::Invalid; if (bodyHeld) return Fired::Declined;
            if (g_runOrders) { RunRegroup(F, ci, tg->c.x - 110.0f, tg->c.y + (x.c.y > tg->c.y ? 100.0f : -100.0f)); if (subj) ++t.regroups; return Fired::Yes; }
            c.goalX = tg->c.x - 110.0f; c.goalY = tg->c.y + (x.c.y > tg->c.y ? 100.0f : -100.0f); c.moveUntil = F.now + 4.0; c.sprint = false; c.moveFight = true; if (subj) ++t.regroups; return Fired::Yes; }
        case Family::DrinkBuff: {   // --consumables: the best potion of a kind (Generate.cpp BuffPotions sets the key's form)
            Kit& kit = c.book.kit; int bk = -1; for (std::size_t i = 0; i < kit.buff.size(); ++i) if (kit.buff[i].form != 0 && kit.buff[i].form == k.form) bk = static_cast<int>(i);
            int line = -1; for (std::size_t q = 0; q < kit.skillBuff.size(); ++q) if (kit.skillBuff[q].form != 0 && kit.skillBuff[q].form == k.form) { line = static_cast<int>(q); bk = static_cast<int>(MFO::Iaus::BuffKind::FortifySkill); }   // review N2: a FortifySkill candidate is one line's
            if (bk < 0 || kit.buff[static_cast<std::size_t>(bk)].count <= 0 || (line >= 0 && kit.skillBuff[static_cast<std::size_t>(line)].count <= 0)) return Fired::Invalid;
            if (bodyHeld) return Fired::Declined;
            PotionBuff& p = kit.buff[static_cast<std::size_t>(bk)]; const auto kind = static_cast<MFO::Iaus::BuffKind>(bk);
            const PotionBuff& drunk = line >= 0 ? kit.skillBuff[static_cast<std::size_t>(line)] : p;
            const bool open = MFO::Iaus::BuffTypeOpen(kit, kind, drunk.av, SimBuffRoles(c), a_worth ? *a_worth : ActiveTuning()->worth);   // marth 11-30: was the type unlocked when he drank (the drink split, sim.cpp btype.*); N8: the policy's tuning
            if (line >= 0) --kit.skillBuff[static_cast<std::size_t>(line)].count;
            --p.count; c.consumedGold += drunk.value; ++c.buffUses[static_cast<std::size_t>(bk)];
            { auto& tk = kit.buffTypes.kind[static_cast<std::size_t>(bk)]; if (tk > 0) --tk;   // his stock per buff type drops with the drink (one kind per lab potion)
              if (kind == MFO::Iaus::BuffKind::FortifySkill) { const int av = MFO::Iaus::BaseSkillAv(drunk.av); if (av >= 0 && kit.buffTypes.skill[static_cast<std::size_t>(av - 6)] > 0) --kit.buffTypes.skill[static_cast<std::size_t>(av - 6)]; } }
            take(Act::Drink, TM::drink, TM::drinkAt); x.actSpell = 10 + bk; if (subj && open) t.buffOpenSec += std::max(0.0, x.actEnd - F.now); return Fired::Yes; }
        case Family::DrinkHealth: case Family::DrinkStamina: case Family::DrinkMagicka:
            if (k.form != 0) {   // --consumables: a restore FOOD of that family (Generate.cpp Drinks: offered only with no restore potion of it)
                Kit& kit = c.book.kit; const int rf = fam == Family::DrinkHealth ? 0 : fam == Family::DrinkStamina ? 1 : 2; PotionBuff& fd = kit.restoreFood[static_cast<std::size_t>(rf)];
                if (fd.form != k.form || fd.count <= 0) return Fired::Invalid;
                if (bodyHeld) return Fired::Declined;
                --fd.count; c.consumedGold += fd.value; ++c.foodUses[static_cast<std::size_t>(rf)];
                take(Act::Drink, TM::drink, TM::drinkAt); x.actSpell = kFoodAct + rf; return Fired::Yes;
            }
            {
            Kit& kit = c.book.kit; std::int32_t& n = fam == Family::DrinkHealth ? kit.potionsHealth : fam == Family::DrinkStamina ? kit.potionsStamina : kit.potionsMagicka;
            if (n <= 0) return Fired::Invalid;
            if (bodyHeld) return Fired::Declined;
            if (subj && fam == Family::DrinkHealth) { ++t.selfHealN; t.selfHealAtSum += x.c.hp / std::max(1.0f, x.c.hpMax); if (x.c.hp < 0.25f * x.c.hpMax) ++t.selfHealLowN; }
            if (subj && fam == Family::DrinkHealth) { ++t.drinksH; t.drinkAtSum += x.c.hp / std::max(1.0f, x.c.hpMax); t.potFracSum += c.potH * std::max(1.0f, c.potDur[0]) / std::max(1.0f, x.c.hpMax); ++t.potFracN; }   // the decline record: when he drinks
            --n; take(Act::Drink, TM::drink, TM::drinkAt); x.actSpell = fam == Family::DrinkHealth ? 0 : fam == Family::DrinkMagicka ? 1 : 2; return Fired::Yes; }
        case Family::Scroll:
        case Family::CastOffense: case Family::CastControl: case Family::CastHeal: case Family::CastBuff: case Family::CastSummon: case Family::CastWard: {
            int si = -1; for (std::size_t i = 0; i < c.book.entries.size(); ++i) if (c.book.entries[i].form == k.form) si = static_cast<int>(i);
            if (si < 0) return Fired::Invalid;
            const SpellEntry& e = c.book.entries[static_cast<std::size_t>(si)]; const SimSpell& s = c.build->spells[static_cast<std::size_t>(si)];
            if (fam == Family::Scroll) { if (e.source != SpellSource::Scroll || e.count <= 0 || !c.gate.scrollUser) return Fired::Invalid; }
            else if (fam == Family::CastSummon && g_v4.summons && F.SummonGate(x, si) != Fight::kSummonClear) return Fired::Declined;   // native's gate at the cast (cast/Summon.cpp SummonGate)
            else if (e.cost > x.c.mp + (LabCosts() ? 0.5f : 0.0f) || !(c.gate.spellsOnClass || c.gate.spellsFromMastered)) return Fired::Invalid;
            if (e.source == SpellSource::Spell && Fight::UnderReserve(x, e.cost)) return Fired::Declined;
            // field 1117 A6 / the disengage ruling (cast/CastOn.cpp): with NO combat controller a combat-table SELF buff / ward is DEFERRED (transparent,
            // asked again every lap; never the unanimated direct cast), and so is a heal while a disengage runs. Other casts keep the direct road.
            if (g_v3.delivery && g_mirror && !g_deliveryOld && !x.ctrlLive && fam != Family::Scroll
                && (((fam == Family::CastBuff || fam == Family::CastWard) && (k.target == 0 || k.target == x.c.id)) || (fam == Family::CastHeal && c.runPhase != 0))) {
                if (subj) ++t.castDeferred; return Fired::Declined; }
            bool thrashed = false;
            if (bodyHeld) {
                // SIM V3 (delivery, --delivery old = before fix/iaus-claim-thrash): while a claim waits for its cast, a DIFFERENT non-heal pick takes the hand
                // and the wait starts again ("swapped the left hand 22 laps in 10 s with 0 fires"). On main a fresh incumbent keeps the hand: Declined.
                const SimSpell* cur = F.SpellOf(x, x.actSpell);
                const bool thrash = g_v3.delivery && g_deliveryOld && x.act == Act::Cast && x.actIaus && x.hitAt >= 0 && F.now < x.claimUntil && F.now >= x.staggerUntil && F.now >= x.ctrlUntil
                                    && x.actSpell != si && cur && cur->e.nature != Prune::Nature::Heal && s.e.nature != Prune::Nature::Heal
                                    && !(cur->e.nature == Prune::Nature::Offense && s.e.nature == Prune::Nature::Offense);   // the guard before the fix covered Offense over Offense only (cast/Hands.cpp CanPreemptHand)
                if (!thrash) return Fired::Declined;
                thrashed = true;
            }
            const std::uint32_t target = hostile ? tg->c.id : (k.target ? k.target : x.c.id);
            // cast/CastOn.cpp:744: past Tuning::occludedClaimReleaseSec of his OWN ray reading the foe occluded the pair is held off while it still reads so, "so the next lap picks another foe, a buff or a reposition"
            if (g_v4.caststart && hostile) { const auto oi = c.occSince.find(tg->c.id); const float lim = TableOf(x).occludedClaimReleaseSec;
                if (lim > 0.0f && oi != c.occSince.end() && F.now - oi->second >= static_cast<double>(lim)) { if (subj) ++t.castOccRelease; return Fired::Declined; } }
            if (g_v4.caststart && hostile && c.CastHeld(k.form, tg->c.id)) { if (subj) ++t.castHeldTurns; return Fired::Declined; }   // SIM V4: held off this fight (cast/CastOn.cpp:470 "offense claim never started this fight: held off"). The picker still ranks it and the refusal COSTS THE TURN, as in the game (review F4)
            if (hostile) {   // cast/Fire.cpp:430: a spell that can never affect this target is passed over, transparently, once the mirror has a verdict
                const SpellTarget pr{ k.form, tg->c.id }; const bool known = std::find(c.wwMirror.begin(), c.wwMirror.end(), pr) != c.wwMirror.end();
                if (!known) c.wwMirror.push_back(pr);
                else if (F.WillWorkFor(c, s, *tg) == Tri::No) { if (subj) ++t.wwDeclined; return Fired::Declined; }
            }
            if (subj) {
                if ((fam == Family::CastOffense || (fam == Family::Scroll && hostile)) && e.resistAv >= 0) { ++t.elemCasts; const float r = F.ResistOf(*tg, e.resistAv); if (r >= 50.0f) ++t.resistedCasts; if (r < 0.0f) ++t.weakCasts; if (r >= 100.0f) ++t.immuneCasts; }
                if (fam == Family::CastOffense) { ++t.offPickN; t.offPickDmg += s.dmg + s.dot * s.dotDur; t.offPickCost += e.cost; }
                if (fam == Family::CastHeal) { ++t.healPickN; t.healPickSize += s.heal + s.hot * s.hotDur; if (s.e.concentration) ++t.healPickConc; if (target == x.c.id) ++t.healPickSelf; }
                // (the health at which a heal BEGINS, healAt% / healLate% / selfHealLow%, is tallied in World.h StartCast since sim v4 slice 1: every heal he begins)
                if (fam == Family::CastHeal) {
                    for (const Body& o : F.b) if (&o != &x && o.role == Role::Follower && o.act == Act::Cast && o.hitAt >= 0 && o.actTarget == target) { const SimSpell* os = F.SpellOf(o, o.actSpell); if (os && os->e.nature == Prune::Nature::Heal) { ++t.doubleHeals; break; } }
                }
            }
            if (thrashed && subj) ++t.castThrash;   // the waiting claim is dropped; the new one starts its own wait
            F.StartCast(x, si, s, target, e.source == SpellSource::Staff ? 0.0f : Fight::ChargeOf(c, static_cast<std::size_t>(si)), true); if (hostile) { c.lastTarget = tg->c.id; peel(); }
            return Fired::Yes; }
        default: return Fired::Invalid;
        }
    }

    inline Fired Fire(Fight& F, int ci, const Candidate& k, const MFO::Iaus::WorthTable* a_worth = nullptr) {
        const Fired r = FireRaw(F, ci, k, a_worth);
        if (r == Fired::Yes) switch (k.family) {   // scheduler/IausSource.cpp NoteBlow: the pick that fired is the blow, the hide hold's stance claim is released
        case Family::Attack: case Family::PowerAttack: case Family::CastOffense: case Family::CastControl: case Family::Bash: {
            Ctl& c = F.ctl[static_cast<std::size_t>(ci)];
            if (c.stanceHeld && !g_sneakInCombat && !g_blowStands) { if (c.blow == 0) c.blow = 1; }   // SG-4: this claim is all that holds the stance, so it outlives the pick (ServiceBlow)
            else if (c.stanceHeld) { c.stanceHeld = false; if (g_blowStands) F.b[static_cast<std::size_t>(c.body)].standUntil = F.now + 2.5; }   // --blow-stands: nothing else holds the stance, he is on his feet when the hit lands (MODEL 2.5 s until the class's own row crouches him again)
            break; }
        default: break; }
        return r;
    }

}
#include "iaus_sim/GpuRec.h"      // the GPU bench recorder (SIM_GPU_REC); nothing when off
namespace Sim {

    struct Policy {
        virtual ~Policy() = default;
        virtual void Serve(Fight& F, int ci) = 0;
        virtual void Window(Fight&) {}   // before every step: S5-C, the oracle gives its orders at the end of a movement window
        [[nodiscard]] virtual std::uint64_t Pending() const { return 0; }   // what the policy itself still holds back and will do later (Digest.h): 0 = nothing
    };

    inline void (*&ProfileHook())(Profile&) { static void (*h)(Profile&) = nullptr; return h; }   // weight overrides for every follower (Tune.h); under g_matesBase for the subject alone
    inline void (*&MateProfileHook())(Profile&) { static void (*h)(Profile&) = nullptr; return h; }   // ... and the base arm's weights for everybody else
    // whose table decides for controller ci, asked by a policy that plays `run`: the subject (ctl 0) plays it, under g_matesBase everybody else the base arm's
    [[nodiscard]] inline const Tuning& TableFor(int ci, const Tuning& run) { return g_matesBase && ci != 0 ? *BaseTuning() : run; }

    struct IausPolicy : Policy {
        const Tuning* T = ActiveTuning();
        bool timeIt = false;
        // Decide for the served follower and act on it. `forced` (oracle): fire this candidate instead of the decision's.
        void Serve(Fight& F, int ci) override { Served sv; ServeWith(F, ci, sv); }
        void ServeWith(Fight& F, int ci, Served& sv) {
            const Tuning* const T = &TableFor(ci, *this->T);
            Ctl& c = F.ctl[static_cast<std::size_t>(ci)]; Body& x = F.b[static_cast<std::size_t>(c.body)]; Tally& t = F.t; const bool subj = ci == 0;
            if (ServiceRun(F, ci)) return;   // card G3: while a hide run or its hold stands his scan is skipped (Concealment::Service); a run ends when he goes down
            if (!Fight::Up(x)) return;
            MakeSnapshot(F, ci, sv.sn, *T);
            const auto t0 = timeIt ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
            sv.g = SimGenerate(sv.sn, c.gate, *T);
            c.spellsHold = sv.g.spellsHold;
            if (g_mirror) {   // 11-17b (iaus/Candidates.cpp Build): the refused pairs are stamped (refreshed each lap they stay blocked), the cast layer learns the threat on the healer
                std::erase_if(c.fireRefused, [&](const Ctl::FireRefusal& r) { return F.now - r.at > static_cast<double>((std::max)(0.0f, T->fireLineKeepSec)); });
                for (const auto& [sp, foe] : sv.g.fireBlocked) { const auto f = std::find_if(c.fireRefused.begin(), c.fireRefused.end(), [&](const Ctl::FireRefusal& r) { return r.spell == sp && r.foe == foe; });
                    if (f != c.fireRefused.end()) f->at = F.now; else if (c.fireRefused.size() < 64) c.fireRefused.push_back({ sp, foe, F.now }); }
                c.healerThreat = Estimate::IncomingOn(sv.sn, sv.sn.self) > 0.0f;
            }
            FillCooldowns(c, sv.g.actions, F.now, *T); FillCooldowns(c, sv.g.postures, F.now, *T);
            TickIn in; in.now = F.now; in.rapportRank = c.rank; in.seed = c.seed; in.commitWindowSec = c.window;
            if (F.move && F.move->claim[static_cast<std::size_t>(ci)].on) { const auto& a = F.move->claim[static_cast<std::size_t>(ci)].act; in.hasSpotAction = true; in.spotAction = Key{ a.family, PostureKind::None, a.form, a.target }; }   // 8.1: flat at t.spotActionMomentum 1
            sv.d = Decide(c.mind, sv.g.actions, c.profile, *T, in);
            MFO_GPU_REC(F, ci, sv, in, *T, c.mind);   // off by default (GpuRec.h)
            if (F.move) { FillCooldowns(c, sv.g.moveOnly, F.now, *T); MoveNoteRanked(F, ci, sv.d, sv.g, *T); }   // S2: what the movement pass pairs with spots
            c.chosenForm = 0; if (!sv.d.ranked.empty()) { const Candidate& top = sv.g.actions[sv.d.ranked.front().idx]; if (top.family == Family::CastOffense || top.family == Family::CastControl) c.chosenForm = top.form; }   // Q-I-2 (Candidates::NoteDecision, mirrored)
            if (F.trace && std::getenv("SIM_WHY")) {   // debug: SIM_WHY=1 with --trace prints why the top candidates and every heal scored as they did
                std::fprintf(F.trace, "%7.2f  WHY %s: %zu candidates, %zu ranked, verdict %d, best heal %.3f\n", F.now, x.c.name.c_str(), sv.g.actions.size(), sv.d.ranked.size(), static_cast<int>(sv.d.verdict), sv.d.bestHeal);
                for (std::size_t i = 0; i < sv.d.ranked.size() && i < 3; ++i) std::fprintf(F.trace, "           #%zu %s\n", i + 1, FormatWhy(sv.g.actions[sv.d.ranked[i].idx], c.mind, c.profile, *T, c.rank, sv.d.bestHeal).c_str());
                if (F.now < 0.3) for (const SpellEntry& e : sv.sn.book.entries) std::fprintf(F.trace, "           book %-40s nature %d drop %d cost %.0f reach %.0f self %d conc %d heal %.0f dmg %.0f src %d n %d\n", e.name.c_str(), static_cast<int>(e.nature), static_cast<int>(e.drop), e.cost, e.reach, e.selfDelivery, e.concentration, e.heal, e.damage, static_cast<int>(e.source), e.count);
                for (const Candidate& k : sv.g.actions) if (k.family == Family::CastHeal || k.family == Family::Taunt || k.family == Family::PowerAttack || k.family == Family::Retreat) std::fprintf(F.trace, "           also %s\n", FormatWhy(k, c.mind, c.profile, *T, c.rank, sv.d.bestHeal).c_str());
            }
            if (timeIt && subj) { const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count(); t.dSum += us; t.dMax = std::max(t.dMax, us); ++t.dN; }
            const Decision& d = sv.d; const auto& acts = sv.g.actions;
            c.wants = TopSpellPairs(d, acts);
            for (const SpellTarget& w : sv.g.capQueued) if (std::find(c.wants.begin(), c.wants.end(), w) == c.wants.end()) c.wants.push_back(w);   // fix/spell-worth F2 (Candidates::NoteDecision a_extra): the pairs the book's cap would bar are asked, so the next lap knows
            if (g_mirror) {   // iaus/Candidates.cpp NoteDecision: a pair answered No STAYS on the ask list while its No is younger than kRefusedKeepSec (6 s) and is stamped again each lap it is
                              // still No, so a standing refusal never lapses (native's answer to sim finding D1; without it a refused pair came back every other lap)
                for (MFO::Iaus::AskedPair& a : c.askList) { const Body* d = F.Find(a.pair.target); const int bi = d ? [&] { for (std::size_t i = 0; i < c.book.entries.size(); ++i) if (c.book.entries[i].form == a.pair.spell) return static_cast<int>(i); return -1; }() : -1; if (bi < 0) continue;
                    const Tri ans = F.WillWorkFor(c, c.build->spells[static_cast<std::size_t>(bi)], *d); if (ans == Tri::No) { a.refused = true; a.lastNo = F.now; } else if (ans == Tri::Yes) a.refused = false; }   // the answer the snapshot of this lap carried
                c.askList = NextAskList(c.askList, c.wants, F.now, 6.0);
                c.wants.clear(); for (const MFO::Iaus::AskedPair& a : c.askList) c.wants.push_back(a.pair);
            }
            if (F.g10Sticky) for (const SpellTarget& w : c.wants) if (std::find(c.asked.begin(), c.asked.end(), w) == c.asked.end()) c.asked.push_back(w);
            if (subj) Account(F, c, x, sv);
            // posture layer
            if (!sv.g.postures.empty() && x.hitAt < 0 && !(x.actIaus && F.now < x.actEnd) && F.now >= x.staggerUntil && !x.stream.live && F.now >= x.reDrawUntil) {
                const int pi = DecidePosture(c.mind, sv.g.postures, c.profile, *T, c.rank);
                if (pi >= 0 && static_cast<std::size_t>(pi) < sv.g.postures.size()) { const Candidate& pc = sv.g.postures[static_cast<std::size_t>(pi)];
                    if (pc.f.posture != c.drawn && pc.f.posture != PostureKind::None) {
                        c.drawn = pc.f.posture; x.act = Act::Swap; x.actEnd = F.now + TM::swap; x.hitAt = -1; x.actIaus = true; OnPostureFired(c.mind, pc); c.firedAt[CooldownId(KeyOf(pc))] = F.now; if (subj) ++t.postureSwaps; } }
            }
            bool fired = false;
            if (d.verdict != Verdict::Idle) {
                const std::size_t tries = d.verdict == Verdict::Hold ? std::min<std::size_t>(1, d.order.size()) : d.order.size();
                for (std::size_t s = 0; s < tries && !fired; ++s) {
                    const Step& st = d.order[s]; if (st.idx >= acts.size()) { if (subj) ++t.invalid; continue; }
                    const Candidate& k = acts[st.idx];
                    const Fired r = Fire(F, ci, k, &T->worth);   // review N8: the drink split classifies with this policy's tuning
                    if (r == Fired::Invalid) { if (subj) ++t.invalid; continue; }
                    if (r == Fired::Declined) continue;
                    fired = true; OnFired(c.mind, k, st, F.now); c.firedAt[CooldownId(KeyOf(k))] = F.now;
                    if (k.family == Family::Attack) { c.steerNoApproach = false; for (const Combatant& f : sv.sn.foes) if (f.id == k.target) { c.steerNoApproach = f.noApproach; break; } }   // World.h Brain: a foe kept past the cap is shot at, not walked to
                    if (F.trace && (k.family != Family::Attack || d.newDecision)) std::fprintf(F.trace, "%7.2f  IAUS %s: %s%s%s -> %u  score %.3f  (%s, try %zu)\n", F.now, x.c.name.c_str(), std::string(Name(k.family)).c_str(), k.formName.empty() ? "" : " ", std::string(k.formName).c_str(), k.target, s < d.ranked.size() ? d.ranked[0].score : 0.0f, d.verdict == Verdict::Hold ? "hold" : "act", s);
                    if (subj) { ++t.fired; ++t.hist[static_cast<std::size_t>(k.family)]; if (d.newDecision && s == 0) ++t.switches;
                        t.actSec[static_cast<std::size_t>(k.family)] += k.family == Family::Attack ? TM::pump * static_cast<double>(F.Followers().size()) : k.family == Family::Retreat ? TM::retreatSec : k.family == Family::Sneak ? TM::pump * static_cast<double>(F.Followers().size()) : k.family == Family::Disengage ? 2.0 : std::max(0.0, x.actEnd - F.now);
                        if ((k.family == Family::DrinkHealth || k.family == Family::CastHeal) && c.lowSince >= 0 && !c.lowHealed && c.lowHadCand) { c.lowHealed = true; ++t.lowHealed; t.lowHealSecSum += F.now - c.lowSince; } }
                }
            }
            if (d.verdict == Verdict::Idle) c.steer = 0;   // the follower's own AI picks
        }
        static void Account(Fight& F, Ctl& c, Body& x, const Served& sv) {
            Tally& t = F.t; const Decision& d = sv.d; const auto& acts = sv.g.actions;
            ++t.ticks; t.badFacts += static_cast<long>(d.badFacts);
            const bool low = x.c.hp < 0.35f * x.c.hpMax;
            if (low && c.lowSince < 0) { c.lowSince = F.now; c.lowHealed = false; c.lowHadCand = false; ++t.lowEpisodes; }
            if (!low && c.lowSince >= 0) c.lowSince = -1;
            if (!d.ranked.empty() && d.ranked.front().idx < acts.size()) {   // batch C: the field's spell-choice failure (World.h Tally spTop)
                const Candidate& top = acts[d.ranked.front().idx]; int bi = -1; for (std::size_t i = 0; i < sv.sn.book.entries.size(); ++i) if (sv.sn.book.entries[i].form == top.form) bi = static_cast<int>(i);
                if (top.form && bi >= 0 && (top.family == Family::CastOffense || top.family == Family::CastControl) && sv.sn.book.entries[static_cast<std::size_t>(bi)].source == SpellSource::Spell) {
                    const SpellEntry& e = sv.sn.book.entries[static_cast<std::size_t>(bi)]; ++t.spTop; if (top.family == Family::CastOffense) ++t.spOffTop;
                    if (top.family == Family::CastOffense && !e.measured) { ++t.spUnmTop;
                        for (std::size_t r = 1; r < d.ranked.size(); ++r) { const Candidate& o = acts[d.ranked[r].idx]; if (o.family == Family::CastOffense && o.form != top.form && std::fabs(d.ranked[r].score - d.ranked.front().score) < 1e-5f) { ++t.spTie; break; } } }
                    if (top.family == Family::CastControl && static_cast<std::size_t>(bi) < c.build->spells.size()) { const SimSpell& ss = c.build->spells[static_cast<std::size_t>(bi)]; const Body* tg = F.Find(top.target);
                        if (tg && ss.ctrl && !ss.ctrlPar && static_cast<float>(tg->c.level) > ss.ctrlMaxLevel) ++t.spCapTop; } } }
            const bool hasCand = !acts.empty();
            if (!hasCand) ++t.noCandTicks;
            if (d.verdict == Verdict::Idle) ++t.idle; else if (d.verdict == Verdict::Hold) ++t.hold; else ++t.act;
            if (hasCand) { ++t.candTicks; if (d.verdict == Verdict::Idle) ++t.idleCand;
                bool inReach = false; for (const auto& f : sv.sn.foes) if (f.dist <= (c.fam == Cls::Melee ? sv.sn.meleeReach : 1500.0f)) inReach = true;
                if (inReach) { ++t.reachTicks; if (d.verdict == Verdict::Idle) ++t.idleReach; } }
            if (c.lowSince >= 0) { bool healCand = false; for (const auto& k : acts) if (k.family == Family::CastHeal || k.family == Family::DrinkHealth) healCand = true;
                if (healCand) { if (!c.lowHadCand) { c.lowHadCand = true; ++t.lowCandEpisodes; } ++t.lowCandTicks; if (d.verdict == Verdict::Hold) ++t.lowHoldTicks; } }
            bool weak = false; for (const auto& k : acts) if (k.family == Family::CastOffense && k.f.resist < 0.0f) weak = true;
            if (weak) ++t.weakOpp;
        }
    };

    // THE PLAYER'S BRAIN (g_playerFollower): the follower's own, WHATEVER is served beside him: a table under search, the gambit rows, the oracle. Its table is a mate's, the base arm's
    // (g_matesBase, TableFor above), so two arms differ by the subject alone; without that switch the compiled one, as set here.
    [[nodiscard]] inline IausPolicy& PlayerBrain() { thread_local IausPolicy p; p.T = &DefaultTuning(); return p; }
    // THE ROUND ROBIN, the one place: one follower a tick of the pump. The player takes no tick of theirs (the game's scheduler does not serve him, so a follower waits for no longer than in
    // the game). His own turn comes as often as a follower's in a party with one more in it: every n + 1 ticks beside n followers (World.h LapTicks).
    inline void NextFollower(Fight& F) { const int n = static_cast<int>(F.Followers().size()); F.rr = n > 0 ? (F.rr + 1) % n : 0; if (F.PlayerLed() && std::llround(F.nextPump / TM::pump) % F.LapTicks(F.b[0]) == 0) PlayerBrain().Serve(F, F.b[0].ctl); }
    inline int Pump(Fight& F, Policy& P) {   // -> the follower served, < 0 = it was not time
        if (!(F.now >= F.nextPump) || F.ctl.empty()) return -1;
        F.nextPump += TM::pump; const int ci = F.rr; if (static_cast<std::size_t>(ci) < F.Followers().size()) P.Serve(F, ci);
        NextFollower(F); return ci; }

    // Run a fight to its end: the world at 30 Hz, one follower served per pump tick, round-robin.
    inline void RunFight(Fight& F, Policy& P) {
        F.SetArena();   // review F1: the room stands before the first decision
        while (!F.over) {
            Pump(F, P);
            P.Window(F);
            F.StepWorld();
        }
    }

}
