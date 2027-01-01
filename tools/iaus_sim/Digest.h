#pragma once
// iaus_sim/Digest.h -- THE DIGEST OF A FIGHT'S WHOLE STATE (gpu-ground-up-plan.md 1.4, bench B2). HOST-ONLY, a DIAGNOSTIC: it reads a fight and changes nothing.
//
// Two rollouts of one race on the same stream whose digests are equal at the same tick are the same fight from there on, so one of them need not be played. That
// holds only while the digest covers EVERYTHING that decides the future: the random state, the minds, the claims, the cooldowns, the pending events. So:
//   COVERAGE BY CONSTRUCTION   SIM_DIG names a struct's fields through a structured binding. A field that is added, removed or moved to another place breaks the
//                              BUILD here ("N names provided for structured binding") until this list is brought up to date. Never answer that error by
//                              leaving the field out: name it, and only then decide (below) whether it may be skipped.
//   WHAT IS SKIPPED, and why   (1) Tally: the report's counters. The five Utility() reads are in (WalkTally). The rest decide nothing: --digest-test puts another
//                              fight's tally in and the fight plays on the same. (2) the movement pass's caches of exact inputs (mesh, exitMemo, exitFlood,
//                              still: KMoveTypes.h "they change no result"). (3) Fight::trace. (4) shared records nobody writes in a fight (Data, SimEnv,
//                              FollowerBuild, PotWorth, SimSpell) are digested as their ADDRESS: siblings are copies of one fight and share them.
//                              (5) fields outside the tally that only the report reads ("REPORT" beside their struct): a sum of their own (`report`), tested as (1) is.
//   THE POLICY'S OWN STATE     RolloutPolicy may still hold an option's first action. It is not in the Fight, so the caller mixes it in (Policy.h Policy::Pending).
// Two numbers come out: `state` without the luck counters Fight::xs (how far each actor's stream has been drawn), and `luck`, those counters. Equal = both equal.
// xs is read without its trailing zeros: a stream not started and one that is not in the list yet are the same.
// Compared as bits: -0 and 0 are different, a NaN equals itself.
//
// TO ADD A STRUCT: a SIM_DIG line. A struct the walker does not know is a compile error (Dig<T> is not defined).
#include "iaus_sim/Policy.h"

#include <bit>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <type_traits>
#include <unordered_map>

namespace Sim::Digest {

    namespace MI = MFO::Iaus;

    template <class T> struct Dig;   // one specialization a struct: SIM_DIG
    template <class T> struct IsPair : std::false_type {}; template <class A, class B> struct IsPair<std::pair<A, B>> : std::true_type {}; template <class A, class B> struct IsPair<MFO::Kern::KPair<A, B>> : std::true_type {};
    template <class T> struct IsUmap : std::false_type {}; template <class K, class T, class H, class E, class A> struct IsUmap<std::unordered_map<K, T, H, E, A>> : std::true_type {};
    template <class T> concept List = requires(const T& x) { x.begin(); x.end(); x.size(); };

    struct Sum { std::uint64_t a = 0x243F6A8885A308D3ULL, b = 0x13198A2E03707344ULL; bool operator==(const Sum&) const = default; bool operator<(const Sum& o) const { return a != o.a ? a < o.a : b < o.b; } };
    // THE VISITORS. HashV: the digest. FieldV: one hash a field path (indices left out), to name what differs. PlantV: flips one bit of the n-th leaf (--digest-test).
    struct HashV { static constexpr bool kNames = false; Sum s, r; void Rep() { std::swap(s, r); }
        void Bits(std::uint64_t x) { s.a = (s.a ^ x) * 0x9E3779B97F4A7C15ULL; s.a ^= s.a >> 32; s.b = (s.b + x) * 0xD6E8FEB86659FD93ULL; s.b ^= s.b >> 29; }
        template <class T> void Leaf(const T& x) { std::uint64_t v = 0; std::memcpy(&v, &x, sizeof x); Bits(v); }
        void Size(std::size_t n) { Bits(n ^ 0xA5A5000000000000ULL); } void In(std::string_view) {} void Out() {} };
    struct FieldV { static constexpr bool kNames = true; bool rep = false; void Rep() { rep = !rep; } std::map<std::string, std::uint64_t> h; std::vector<std::string> at{ "" };
        void Bits(std::uint64_t x) { std::uint64_t& q = h[rep ? "~" + at.back() : at.back()]; q = Fight::Mix64(q ^ x); }
        template <class T> void Leaf(const T& x) { std::uint64_t v = 0; std::memcpy(&v, &x, sizeof x); Bits(v + 1); }
        void Size(std::size_t n) { Bits(n ^ 0xA5A5000000000000ULL); } void In(std::string_view n) { at.push_back(at.back().empty() ? std::string(n) : at.back() + "." + std::string(n)); } void Out() { at.pop_back(); } };
    struct PlantV { static constexpr bool kNames = true; bool rep = false; void Rep() { rep = !rep; } long want = 0, n = 0; std::string hit; std::vector<std::string> at{ "" }; static constexpr long kReport = -2;   // want < 0: count only; kReport: every report leaf at once (posHist* are indices: DigestTest.h swaps them for another fight's)
        void Bits(std::uint64_t) {}
        template <class T> void Leaf(const T& x) { if (n++ == want || (want == kReport && rep && at.back().rfind("posHist", 0) != 0)) { hit = (rep ? "~" : "") + at.back(); auto* p = reinterpret_cast<unsigned char*>(const_cast<std::remove_const_t<T>*>(&x)); *p ^= 1; } }
        void Size(std::size_t) {} void In(std::string_view s) { at.push_back(at.back().empty() ? std::string(s) : at.back() + "." + std::string(s)); } void Out() { at.pop_back(); } };

    // LooseV: the digest without the fields named in a list (one path a line, as FieldV spells them). NOT SOUND, a bench's question only: how much would merge if a field that seldom matters any more were let go, and how often that is wrong.
    struct Loose { std::set<std::uint64_t> out; static std::uint64_t Step(std::uint64_t h, std::string_view n) { for (const char c : n) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ULL; return (h ^ '.') * 1099511628211ULL; }
        void Add(std::string_view path) { std::uint64_t h = 0; while (true) { const std::size_t c = path.find('.'); h = Step(h, path.substr(0, c)); if (c == std::string_view::npos) break; path.remove_prefix(c + 1); } out.insert(h); } };
    struct LooseV { static constexpr bool kNames = true; const Loose& l; HashV h{}; std::vector<std::uint64_t> at{ 0 }; int off = 0, rep = 0; void Rep() { rep ^= 1; }
        void Bits(std::uint64_t x) { if (!off && !rep) h.Bits(x); } template <class T> void Leaf(const T& x) { if (!off && !rep) h.Leaf(x); } void Size(std::size_t n) { if (!off && !rep) h.Size(n); }
        void In(std::string_view n) { at.push_back(Loose::Step(at.back(), n)); off += static_cast<int>(l.out.count(at.back())); } void Out() { off -= static_cast<int>(l.out.count(at.back())); at.pop_back(); } };

    template <class V, class T> void Walk(V& v, const T& x) {
        if constexpr (std::is_arithmetic_v<T> || std::is_enum_v<T>) v.Leaf(x);
        else if constexpr (std::is_same_v<T, std::string>) { v.Size(x.size()); if constexpr (std::is_same_v<V, HashV>) { std::uint64_t q = 0; std::size_t i = 0; for (char c : x) { q = q << 8 | static_cast<unsigned char>(c); if (++i % 8 == 0) { v.Bits(q); q = 0; } } v.Bits(q); } else for (const char& c : x) v.Leaf(c); }
        else if constexpr (std::is_pointer_v<T>) { v.In("(address)"); v.Bits(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(x))); v.Out(); }
        else if constexpr (std::is_array_v<T>) { for (const auto& e : x) Walk(v, e); }
        else if constexpr (IsPair<T>::value) { Walk(v, x.first); Walk(v, x.second); }
        else if constexpr (IsUmap<T>::value) {   // its order is the library's: the entries are summed
            v.Size(x.size()); if constexpr (std::is_same_v<V, PlantV>) { for (const auto& e : x) { v.In("(key)"); Walk(v, e.first); v.Out(); Walk(v, e.second); } }
            else { Sum t{ 0, 0 }; for (const auto& e : x) { HashV one; Walk(one, e.first); Walk(one, e.second); t.a += one.s.a; t.b += one.s.b; } v.Bits(t.a); v.Bits(t.b); } }
        else if constexpr (List<T>) { v.Size(x.size()); for (const auto& e : x) Walk(v, e); }
        else Dig<T>::Go(v, x); }
    // the fields of one struct, each under its own name ("a, b, c" as the macro spelled them). REPORT: names of the same spelling that only the report reads.
    template <std::size_t N> struct Str { char c[N]{}; constexpr Str(const char (&s)[N]) { for (std::size_t i = 0; i < N; ++i) c[i] = s[i]; } [[nodiscard]] constexpr std::string_view V() const { return { c, N - 1 }; } };
    template <std::size_t N> consteval std::array<std::string_view, N> Split(std::string_view s) { std::array<std::string_view, N> o{}; for (std::size_t i = 0; i < N; ++i) { const std::size_t c = s.find(','); std::string_view n = s.substr(0, c); while (!n.empty() && n.front() == ' ') n.remove_prefix(1); o[i] = n; s = c == std::string_view::npos ? std::string_view{} : s.substr(c + 1); } return o; }
    consteval std::size_t Count(std::string_view s) { return s.empty() ? 0 : 1 + static_cast<std::size_t>(std::count(s.begin(), s.end(), ',')); }
    template <Str Names, Str Rep, std::size_t N> consteval std::array<bool, N> Reports() { std::array<bool, N> o{}; const auto n = Split<N>(Names.V()); const auto r = Split<Count(Rep.V())>(Rep.V()); for (const auto& x : r) { bool found = false; for (std::size_t i = 0; i < N; ++i) if (n[i] == x) o[i] = found = true; if (!found) throw "a REPORT name is no field"; } return o; }
    template <Str Names, Str Rep = "", class V, class... A> void Each(V& v, const A&... a) {
        static constexpr std::size_t N = sizeof...(A); static constexpr auto names = Split<N>(Names.V()); static constexpr auto rep = Reports<Names, Rep, N>();
        [&]<std::size_t... I>(std::index_sequence<I...>) { ([&] { if constexpr (rep[I]) v.Rep(); v.In(names[I]); Walk(v, a); v.Out(); if constexpr (rep[I]) v.Rep(); }(), ...); }(std::make_index_sequence<N>{}); }
#define SIM_DIG(T, ...) SIM_DIG_R(T, "", __VA_ARGS__)
#define SIM_DIG_R(T, REPORT, ...) template <> struct Dig<T> { template <class V> static void Go(V& vis_, const T& x_) { const auto& [__VA_ARGS__] = x_; Each<#__VA_ARGS__, REPORT>(vis_, __VA_ARGS__); } }

    // ── the structs, in the order a Fight reaches them (field order = the struct's) ──
    SIM_DIG_R(Sim::Body, "dmgDealt, lofWaited, foeWas", c, spec, role, ctl, alive, act, actEnd, hitAt, actTarget, actSpell, actIaus, actCost, swingDist, think, retargetAt, blockUntil,
        staggerUntil, ctrlUntil, tauntUntil, fleeUntil, fearUntil, downUntil, frenzyUntil, retreatUntil, backUntil, tauntBy, lastAttacker, regenAt, fx,
        spellReady, recentDmg, burst, burstHp, burstN, burstFloor, burstGross, burstMax, dmgDealt, arrows, potions, rangedMode, casterMode, airUntil,
        groundUntil, armorBuff, calmed, poise, poiseMax, dmgScale, tag, stealthy, sneaking, lit, darkAt, rec, pairLvl, movedAt, cloakUntil, cloakReady,
        holdUntil, standUntil, noiseUntil, invisUntil, noise, ranLast, dndUntil, corpseUsed, lookX, lookY, blow, hx, hy, perchPath, climbAt, airborne, perch, fcx, fcy, fr0,
        frFar, fAlt, fTh0, fDir, fZ0, fT0, fT, claimAt, claimUntil, ctrlLive, lofWaited, castStarted, strafeUntil, sgx, sgy, swFoe, swWalk, backing, swSince,
        stream, reDrawUntil, staggerEnd, ownAsks, ownGuarded, ownBlow, foePick, foeWas, sawTargetAt, stanceSet, hitFrameAt, nextBash, foeAsks, cool, foeRatio, ratioAt, hurtAt, foeFled, castSpell, castUntil, castBeat,
        winShut, winFree, fleeX, fleeY, fleeGo, fleeFar, fleeHeld, fleeGainAt, hideAt, hideAsk, braver, nav);
    SIM_DIG(MI::Combatant, id, liveFx, name, hp, hpMax, mp, mpMax, sp, spMax, x, y, z, dist, bodyRadius, bodyHeight, level, targetId, targetIsCompanion, isPlayer,
        downed, paralysed, fleeing, blocking, caster, rangedWeapon, swinging, casting, healer, undead, unholy, taunted, tauntedByMe, outOfMeleeReach,
        chaseWaived, noApproach, detectsMe, hit, hitsPerSec, hitIsMagic, incomingAv, weaponLeftShare, armor, magicResist, lossPerSec, grossPerSec, maxHit,
        beingHealed, sneaking, hideRun, invisible, sneakClass, darkAgoSec, light, inPlayerView, lights, sight, sightEngine, occludedSec, occludedSecEngine,
        closeSpeed, handReach, faceX, faceY, sidestepMissed, shotHitSec, followDeg, blowHitSec, noticed, resists);
    SIM_DIG(MI::FxKey, mgef, dispelByKeyword, keywords);
    SIM_DIG(MI::LiveLight, spell, caster, fromItem);
    SIM_DIG(Sim::ActorSpec, name, race, level, hp, mp, sp, hpR, mpR, spR, skill, melee, ranged, staff, shield, ammoDmg, unarmed, unarmedReach, atkDmgMult,
        ar, pieces, rFire, rFrost, rShock, rMagic, rPoison, spells, spellPerk, st, hasStyle, conf, aggr, run, mass, undead, dragon, daedra, animal, creature, immunePar,
        atkMult, powMult, rangedAtkMult, rateMult, attacks, strHp, strDps);
    SIM_DIG(Sim::Weapon, name, dmg, speed, reach, stagger, crit, weight, anim, skill, silver);
    SIM_DIG(Sim::Style, off, def, groupOff, wMelee, wMagic, wRanged, wShout, wUnarmed, wStaff, avoidThreat, atkStaggered, powStaggered, powBlocking, bash,
        bashRecoil, bashAtk, bashPow, special, circle, fallback, flankDist, stalk, strafe, dueling, flanking, dualWield);
    SIM_DIG(Sim::Effect, kind, v, av, until, src, buff);
    SIM_DIG(MI::Estimate::BurstSample, t, gross);
    SIM_DIG(Sim::Body::Blow, commitAt, aimAt, angle, strike, aimX, aimY, lunge);
    SIM_DIG(Sim::Ctl::Run, kind, since, freeAt, ordered, hand);
    SIM_DIG(Sim::Body::Lit, spell, caster, until);
    SIM_DIG(Sim::Body::Rec, level, sp, known, lost, lastKnown, lostAt, lx, ly);
    SIM_DIG(Sim::Body::Stream, live, spell, target, end, nextBeat, hazardAt, iaus, beats);
    SIM_DIG_R(Sim::Nav, "stuckSince, legAt, legDx, legDy, legSx, legSy, legGx, legGy, legG0x, legG0y, walked, legReach, legLong, legLen, endX, endY, hadEnd", tri, goalTri, goal, goalBody, pts, n, i, reach, blocked, cut, pathAt, holdUntil, stamp, wantAt, progAt, px, py, stuckNoted, stuckSince,
        stuckWant, blockSince, passUntil, blocker, door, doorAt, dropUntil, dropTo, dropTri, legAt, legDx, legDy, legSx, legSy, legGx, legGy, legG0x, legG0y,
        walked, legOpen, legReach, legLong, away, exact, legLen, awayUntil, exactUntil, endX, endY, hadEnd);
    SIM_DIG(MI::Env::Vec3, x, y, z);
    SIM_DIG(MI::Env::PathPoint, p, tri, kind);
    SIM_DIG_R(Sim::Ctl, "lowSince, lowHealed, lowHadCand, pressureSince, buffUses, foodUses, runSafeAt, runMeasured, runFromOracle, lastTarget", occSince, body, fam, gate, profile, build, book, active, summonUntil, mind, reach, pkg, powerShare, leash, leashScale, shareMax, shareMin, atkWin,
        atkN, atkAt, aversion, aimBudget, aimWin, aimN, aimAt, aimFlying, pkgClass, handSpell, chosenForm, handSpell2, blockRenewals, blockRestUntil,
        runSafeAt, runMeasured, rows, drawn, firedAt, wants, askList, asked, wwMirror, steer, rank, seed, window, potH, potM, potS, potDur, consumedGold,
        buffUses, foodUses, buffMag, buffDur, lowSince, lowHealed, lowHadCand, pressureSince, commitUntil, goalX, goalY, moveUntil, sprint, moveFight,
        potions0, pot0, worth, lastKey, hasLastKey, lastTarget, forbid, sneakAtkClass, noiseClass, flank, cloak, sneakClass, nearPlayer, entryOdds, goIn,
        partyPct, armorWeight, pick, run, runPhase, hiddenReads, stanceHeld, runFromOracle, blow, blowAt, runStart, runArrive, runServedAt, runX, runY, runHp, fleeLine,
        runServedHold, trend, trendHead, trendCount, spellsHold, lastFireForm, lastFireTarget, lastFireAt, csHeld, csOnce, apprDrops, apprBlocked, nzZeros,
        nzHeld, steerNoApproach, fireRefused, healerThreat, entryFoe, entryEnded);
    SIM_DIG(MI::ClassGate, schoolBump, resolved, treeOn, strict, spellsOnClass, casterLine, spellsFromMastered, scrollUser, powerAttack, powerCooldownSec,
        block, blockCooldownSec, taunt, tauntCooldownSec, disengage, damage, backOffPressed, sneakClass, darkClass, weaponMelee, weaponBow, weaponCrossbow,
        weaponStaff, curveClass, drinkHealthLine, touchSpentSec);
    SIM_DIG(MI::Profile, family, role, weights, curves, school, spot, hold);
    SIM_DIG(MI::ProfileWeight, family, cons, w);
    SIM_DIG(MI::ProfileCurve, family, cons, curve);
    SIM_DIG(MI::Curve, kind, a, b, floor, zeroAbove, zeroBelow, px, py, np);
    SIM_DIG(MI::Book, entries, kit);
    SIM_DIG(MI::SpellEntry, form, source, nature, drop, role, school, resistAv, cost, reach, areaUnits, blastFoeUnits, leavesHazard, selfDelivery,
        targetActor, touch, twoHanded, concentration, undeadOnly, meleeBuff, silent, onClass, fromMastered, liveSummon, count, charge, charged, activeOn,
        lingerFx, fx, allyRoad, light, lightRadius, allyRoadOn, damage, heal, controlSec, measured, levelCap, poisonType, chargeSec, dotPerSec, dotSec,
        directDamage, summonHit, summonHitsPerSec, summonHp, buffArmor, buffResists, buffSec, wardPower, hostileArea, wall, name);
    SIM_DIG(MI::Kit, potionsHealth, potionsStamina, potionsMagicka, buff, buffTypes, skillBuff, restoreValue, restoreBestMag, restoreFood, gold, arrows,
        bolts, melee, silver, bow, crossbow, staff, staffCharged, precisionWeaponLength);
    SIM_DIG(MI::PotionBuff, form, count, magnitude, duration, av, active, value, kindMask, restoreMask, name);
    SIM_DIG(MI::BuffTypeStock, kind, skill);
    SIM_DIG_R(MI::Mind, "decidedAt, hasLogged, logged, loggedVerdict, loggedFired, loggedAt", hasRunning, running, epoch, firedAt, decidedAt, recent, recentN, recentHead, hasPosture, posture, hasLogged, logged, loggedVerdict,
        loggedFired, loggedAt);
    SIM_DIG(MI::Key, family, posture, form, target);
    SIM_DIG(MI::ReachBook::WeaponReach, weapon, seq);
    SIM_DIG(MI::Reach::Learner, start, r, dist, hit, n, head, hits, misses);
    SIM_DIG(Sim::GRow, cond, act, param, role, cooldown, applied);
    SIM_DIG(MI::SpellTarget, spell, target);
    SIM_DIG(MI::AskedPair, pair, refused, lastNo);
    SIM_DIG(Sim::Ctl::Pick, valid, flee, x, y, readyAt, askedAt, kind, target);
    SIM_DIG(Sim::Ctl::ApprBlock, foe, x, y, stamp);
    SIM_DIG(Sim::Ctl::FireRefusal, spell, foe, at);
    SIM_DIG(Sim::Occluder, x, y, r);
    SIM_DIG(MI::Env::Door, tri, state, key, id, leaf, ax, ay, bx, by, z0, z1);
    SIM_DIG_R(Sim::MoveState, "trustLog, forceUsed, last", pic, claim, asks, asked, legs, meterAt, winStart, winEnd, open, trustLog, lastAt, playerWas, playerSeen, force, forceVar,
        forceGen, forced, forceUsed, forceRule, refuse, last);
    SIM_DIG(MI::Move::Member, id, p, tri, ageSec, decides, top, nTop, classId, kinds, who, speed, anchor, leash, anchorVel, anchorMoves, wantsDark,
        sneakSkill, invisible, commit, order, marks, seen, threats, portals, exits, fixed);
    SIM_DIG(MI::RankedAction, family, scrollOf, form, target, score, reach, melee, sight, moveOnly);
    SIM_DIG(MI::Env::Walker, radius, opensDoors, unlocks, large, drops, maxDrop);
    SIM_DIG(MI::Move::Commit, on, key, p, tri, kinds, act, held, at);
    SIM_DIG(MI::Move::MoveOrder, mode, p, tri, leashR, arriveR, flags, target, gen);
    SIM_DIG(MI::Move::Foe, id, p, tri, ageSec, target, faceX, faceY, skill, reach, speed, ranged);
    SIM_DIG(MI::Move::Area, p, r);
    SIM_DIG(MI::Move::LightAt, key, level);
    SIM_DIG(MI::Light::Field, samples);
    SIM_DIG(MI::Light::Sample, p, level, t, source);
    SIM_DIG(MI::Light::DetectGmst, base, skillMult, alertMod, combatMod, percMin, percMax, maxDist, extDistMult, flyDistMult, attenExp, nonTargetDistMult,
        losAngle, losMultExt, losMultInt, viewCone, soundsMult, soundLosMult, actionMult, runningMult, weightBase, weightMult, lightMult, lightExtMult,
        lightMoveMult, lightRunMult, lightMod, lightMax, largeSizeMult, lostTime, lostNoticedDist, barSneak, bar, spMax, spRegenLostWait, updateMin,
        soundSilent, soundNormal, actionTimer);
    SIM_DIG(MI::Move::RoadCaps, point, hold, pin, facing, gait, strict, kite, disengage);
    SIM_DIG(MI::Env::SightTuning, gapU, gapExteriorU, wallH, wallBelow, stepH, probeU, cliffMaxH, terrain, walls, solids, anyHit);
    SIM_DIG(MI::Trust::Table, rules, marks, refused, trail, said, log, gen);
    SIM_DIG(MI::Trust::Rules, regionU, regionZ, repeat, repeatSec, eventSec, aheadU, clearU, clearAheadU, clearCos, routeU, levelU, trailU, trailSec,
        trailStepU, lengthFloorU, refusedSec, doubtMult, distrustMult, marks, trail, refused);
    SIM_DIG(MI::Trust::Mark, region, sign, who, t, at, dx, dy, a, b, leg);
    SIM_DIG(MI::Trust::Refusal, who, spot, t);
    SIM_DIG(MI::Trust::Trail, p, t);
    SIM_DIG(MI::Trust::Line, region, level, why);
    SIM_DIG(MI::Move::PairFact, sees, t, actorTri, actorAt, spotAt);
    SIM_DIG(MI::Move::PathKey, who, fromTri, to, toTri, actor);
    SIM_DIG(MI::Move::PathFact, reachable, length, climb, drop, from, at, nAt, portals, nPortals, via, nVia, narrow);
    SIM_DIG(MI::Move::RayAsk, spot, p, viewer, t, viewerAt, viewerTri);
    SIM_DIG(MI::Move::Work::Flood, who, d, bound, cut);
    SIM_DIG(MI::Move::Spot, key, p, tri, kinds, portals, exits);
    SIM_DIG(MI::Move::MoveCounts, spotsDropped, pathsSkipped, asksShort, asksCarried, triplesDropped, generated, paths, triples, unfinished, floodsShort,
        viewChanged, lateDropped);
    SIM_DIG(MI::Move::Work, stage, cursor, memberFlood, foeFlood, hits, offers, points, gen, pathUnits, pairs, reach, narrow, asked);
    SIM_DIG(MI::Move::Work::Walked, who, f);
    SIM_DIG(MI::Move::SpotHit, s, rank);
    SIM_DIG(MI::Move::SpotOffer, spot, member, action, kinds);
    SIM_DIG(MI::Move::SpotPoint, key, p, tri, walk, lit);
    SIM_DIG(MI::Move::GenUnit, member, action, kind);
    SIM_DIG(MI::Move::PathUnit, member, spot, actor, near);
    SIM_DIG(MI::Move::PathPair, member, spot, path, exposedSec);
    SIM_DIG(Sim::StrictHand, order, orderGen, phase, stopAt, nextPick, notBefore, carriedAt, retryAt, dueBlock, blockDraw, blocks, nBlocks, filed,
        notCarried, next, nextAt, fearSeen, fearFree, actSeen, stopUntil, pick);
    SIM_DIG(Sim::OrderPick, on, fresh, spot, mode, key, kinds, act, until, askAt, end);
    SIM_DIG(MI::Move::Assignment, who, spot, key, p, tri, kinds, action, form, target, score, kept, act);
    SIM_DIG(Sim::Shot, at, src, tgt, dmg, spell, power, fromIaus, x, y, mag, corrected, dodged);
    SIM_DIG(Sim::Hazard, x, y, z, r, until, nextTick, interval, owner, party, pcOnly, spell);
    SIM_DIG(Sim::HazardHit, victim, owner, spell, at);
    SIM_DIG(Sim::Commanded, owner, body, ctl, spell, until, deadAt);
    SIM_DIG(Sim::Area, x, y, r, until, src, follows, hostile, perSec, armor, av, spell, z);
    SIM_DIG(Sim::Spawn, at, spec, x, y, tag, dmgScale, halfOf);

    // ── the ones with a rule of their own ──
    template <> struct Dig<Rng> { template <class V> static void Go(V& v, const Rng& x) { const auto& [g] = x; static_assert(std::is_trivially_copyable_v<std::remove_cvref_t<decltype(g)>> && sizeof g % 8 == 0); std::array<std::uint64_t, sizeof g / 8> w; std::memcpy(w.data(), &g, sizeof g);
        if constexpr (std::is_same_v<V, PlantV>) v.Leaf(*reinterpret_cast<const std::uint64_t*>(&g)); else for (const std::uint64_t z : w) v.Bits(z); } };
    template <> struct Dig<std::shared_ptr<const ActorSpec>> { template <class V> static void Go(V& v, const std::shared_ptr<const ActorSpec>& x) { v.Size(x ? 1 : 0); if (x) Walk(v, *x); } };   // by value: a summon's is made in the fight
    template <> struct Dig<std::shared_ptr<const FollowerBuild>> { template <class V> static void Go(V& v, const std::shared_ptr<const FollowerBuild>& x) { Walk(v, x.get()); } };
    template <> struct Dig<std::shared_ptr<const SimSpell>> { template <class V> static void Go(V& v, const std::shared_ptr<const SimSpell>& x) { Walk(v, x.get()); } };
    template <> struct Dig<std::shared_ptr<const MI::Move::Work::Flood>> { template <class V> static void Go(V& v, const std::shared_ptr<const MI::Move::Work::Flood>& x) { v.Size(x ? 1 : 0); if (x) Walk(v, *x); } };
    // ReachBook::Book keeps its map private and native/ is not edited for a diagnostic: the language's own way in (an explicit instantiation may name a private member)
    using ReachMap = std::unordered_map<std::uint64_t, MI::ReachBook::WeaponReach>;
    template <ReachMap MI::ReachBook::Book::* M> struct ReachDoor { friend const ReachMap& MapOf(const MI::ReachBook::Book& b) { return b.*M; } };
    const ReachMap& MapOf(const MI::ReachBook::Book& b); template struct ReachDoor<&MI::ReachBook::Book::m_map>;
    template <> struct Dig<MI::ReachBook::Book> { template <class V> static void Go(V& v, const MI::ReachBook::Book& x) { static_assert(sizeof x == sizeof(ReachMap), "a field was added"); Walk(v, MapOf(x)); } };
    template <> struct Dig<MoveClaim> { template <class V> static void Go(V& v, const MoveClaim& x) { static_assert(sizeof(MoveClaim) - sizeof(StrictHand) == 248, "a field was added to MoveClaim: name it below (a class with a base has no structured binding)");
        Walk(v, static_cast<const StrictHand&>(x)); Each<"on, arrived, dropDue, key, p, tri, kinds, act, since, dx, dy, driftAt, top, nTop, topAt, burstSeen, walks, leg, len, walked, from, via, passed, walkAt">(v, x.on, x.arrived, x.dropDue, x.key, x.p, x.tri, x.kinds,
            x.act, x.since, x.dx, x.dy, x.driftAt, x.top, x.nTop, x.topAt, x.burstSeen, x.walks, x.leg, x.len, x.walked, x.from, x.via, x.passed, x.walkAt); } };
    template <> struct Dig<MI::Move::PartyPicture> { template <class V> static void Go(V& v, const MI::Move::PartyPicture& x) {
        const auto& [envStamp, t, party, foes, areas, light, lightField, exterior, detect, caps, sight, trust, trustNow, avoid, trustGen, facts, paths, carried, late, wallVert, mesh, exitMemo, exitFlood, still, window, pool, counts, work] = x;
        (void)mesh; (void)exitMemo; (void)exitFlood; (void)still;   // caches (2); wallVert is a function of envStamp too, so its size says enough
        Each<"envStamp, t, party, foes, areas, light, lightField, exterior, detect, caps, sight, trust, trustNow, avoid, trustGen, facts, paths, carried, late, window, pool, counts, work">(v, envStamp, t, party, foes, areas, light, lightField, exterior, detect, caps, sight,
            trust, trustNow, avoid, trustGen, facts, paths, carried, late, window, pool, counts, work); v.In("wallVert"); v.Size(wallVert.size()); v.Out(); } };
    template <> struct Dig<MoveBox> { template <class V> static void Go(V& v, const MoveBox& x) { const auto& s = x.s; v.Size(s ? 1 : 0); if (s) Walk(v, *s); } };

    // What Utility() reads of the tally (Oracle.h DownsOf, UtilityV1). Everything else in it is the report's.
    template <class V> void WalkTally(V& v, const Tally& t) { Each<"downs, partyDowns, allyDowns, selfDeaths, allyDeaths">(v, t.downs, t.partyDowns, t.allyDowns, t.selfDeaths, t.allyDeaths); }
    [[nodiscard]] inline std::size_t Drawn(const std::vector<std::uint64_t>& xs) { std::size_t n = xs.size(); while (n && !xs[n - 1]) --n; return n; }
    template <class V> void WalkLuck(V& v, const Fight& F) { const std::size_t n = Drawn(F.xs); v.In("xs"); v.Size(n); for (std::size_t i = 0; i < n; ++i) v.Leaf(F.xs[i]); v.Out(); }
    template <class V> void WalkState(V& v, const Fight& F) {
        const auto& [D, R, b, ctl, occ, posHist, posHistBodies, posHistAt, posHistN, posHistLast, lean, meshEdit, engineTrue, env, doors, doorStamp, sanityAt, move, shots, hazards, hazardHits, commanded, areas, V_, split, splitSeed, xs, late, foeHpTotal, now, nextPump, maxSec, burstAt,
            decCrossAt, decDowned, rr, tauntVisible, engineCasts, g10Sticky, over, entryRoad, scrollRoad, arenaX, arenaY, arenaR, arenaSet, light, interior, nextDetect, dg, raceSeed, avHold, avHoldWin, avSeed, foeWay, estimates, t, nextId, trace, lastTauntBy0] = F;
        (void)xs; (void)trace;
        Each<"D, R, b, ctl, occ, posHist, posHistBodies, posHistAt, posHistN, posHistLast, lean, meshEdit, engineTrue, env, doors, doorStamp, sanityAt, move, shots, hazards, hazardHits, commanded, areas, V, split, splitSeed, late, foeHpTotal, now, nextPump, maxSec, burstAt, decCrossAt, decDowned, rr", "posHist, posHistBodies, posHistAt, posHistN, posHistLast, decCrossAt, decDowned, sanityAt">(v, D, R, b, ctl, occ, posHist, posHistBodies, posHistAt, posHistN, posHistLast, lean, meshEdit.get(), engineTrue, env, doors, doorStamp, sanityAt, move, shots, hazards, hazardHits, commanded, areas, V_, split, splitSeed, late, foeHpTotal, now, nextPump, maxSec, burstAt, decCrossAt, decDowned, rr);
        Each<"tauntVisible, engineCasts, g10Sticky, over, entryRoad, scrollRoad, arenaX, arenaY, arenaR, arenaSet, light, interior, nextDetect, dg, raceSeed, avHold, avHoldWin, avSeed, foeWay, estimates, nextId, lastTauntBy0", "lastTauntBy0">(v, tauntVisible, engineCasts, g10Sticky, over, entryRoad, scrollRoad, arenaX, arenaY, arenaR, arenaSet, light, interior, nextDetect, dg, raceSeed, avHold, avHoldWin, avSeed, foeWay, estimates, nextId, lastTauntBy0);
        v.In("t"); WalkTally(v, t); v.Out(); }

    struct Mark { Sum state, luck, report; [[nodiscard]] bool Same(const Mark& o) const { return state == o.state && luck == o.luck; } };   // Same: the fights go on alike
    [[nodiscard]] inline Mark Of(const Fight& F, std::uint64_t pending = 0) { HashV s, l; WalkState(s, F); s.Bits(pending); WalkLuck(l, F); return { s.s, l.s, s.r }; }
    [[nodiscard]] inline Sum OfLoose(const Fight& F, std::uint64_t pending, const Loose& l) { LooseV v{ l }; WalkState(v, F); WalkLuck(v, F); v.Bits(pending); return v.h.s; }
    [[nodiscard]] inline std::map<std::string, std::uint64_t> Fields(const Fight& F, std::uint64_t pending = 0) { FieldV v; WalkState(v, F); WalkLuck(v, F); v.In("(pending option)"); v.Bits(pending); v.Out(); return std::move(v.h); }

}
