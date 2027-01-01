#pragma once
// iaus_sim/FoeAi.h -- A FOE DECIDES BY THE GAME'S OWN RULES (iaus-sim-v4.md 40; the plan: foe-ai-from-game-plan.md). HOST-ONLY.
//
// One table (kFoeRules), one switch and one function per rule. Each function is the transcription of ONE engine function, whose 1.6.1170 address and Address Library id stand in its row.
// Marks:  READ = disassembled, a path that exists and not one that was seen running.  INFERRED = a reading of what a read part means.  MODEL = the simulator's own stand-in.
//
// TO ADD A RULE: a row in kFoeRules (and its terms in kFoeTerms), its function below, its switch in Data.h, its line in Ship.h kSwitches and in shipped/ship_rows.py MODEL, a block in FoeTest.h.
// The settings a rule reads are named in its row: Load.h refuses a list that lacks one while the rule plays, so a default is never played in silence.
//
// Who, foeTarget: everybody whose choice is his own AI's. Foes, summons, and a follower (the player among them) where no order names a foe: in the game that is one selector for all. Only the lab's scripted player keeps the lab's roll.
// Who, the other rules (foeAttack, foeAttackPick, foeGroup, foeBash, foeRanged, foeCast, foeFlee): those who fight by an actor's own style, Fight::OwnAi: foes and summons. A follower's own blows stay the lab's.
// No rule here reads who is the player but where the engine does: the group rule and the crowd it counts (foeGroup), nothing else.
// Under foeMix a fight draws how its foes depart from three of these rules (FoeMix.h); a row there marked engine is the rule as it stands here.
// KNOWN GAPS of foeTarget: (1) his clocks stand still while he is busy: the selector is asked from Brain, which a body in the middle of a blow, a cast or a stagger does not run, so a
// due ask waits for its end (the game asks from the combat update, whatever the body does), and "in sight under 2 s ago" ages meanwhile. (2) A target his group has lost is dropped at once and
// the ask runs without him: the game keeps scoring his current target as long as the group knows him, and with no candidate at all goes for the one he knew of last.
// Draws: none from R or V and no draw site (World.h kDrawSites stays). A rule that rolls uses Fight::EventUnit with its own FoeDraw number.
//
// Read by Load.h before World.h knows a Fight, so what needs one is a template.
#include "iaus_sim/Data.h"
#include "iaus_sim/FoeMix.h"

#include <array>
#include <cfloat>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace Sim {

    // The `quantity` of Fight::EventUnit, one per kind of roll, never used twice. The guard is the first (World.h OwnGuard).
    enum FoeDraw : std::uint64_t { kDrawOwnGuard = 1, kDrawAttack = 2, kDrawPickOne = 3, kDrawPickRoll = 4, kDrawBash = 5, kDrawOffBash = 6,
                                   kDrawShot = 7, kDrawBowHold = 8, kDrawSpell = 9, kDrawCast = 10, kDrawCastHold = 11, kDrawStream = 12, kDrawStreamWait = 13, kDrawNerve = 14,
                                   kDrawWay = 15, kDrawSpread = 16, kDrawLunge = 17 };   // foeMix: which behaviour (no body: the axis) / the spread of a score (| the candidate's id << 32)

    enum class FoeMark { Read, Inferred, Model };
    inline constexpr const char* kFoeMarkName[] = { "READ", "INFERRED", "MODEL" };

    struct FoeRule {
        const char* name;                      // = its switch in Ship.h
        bool (*on)();
        const char* engine;                    // 1.6.1170 rva (id); 1.5.97 rva (id)
        const char* settings;                  // the game settings it reads, space between
        FoeMark mark;
        bool fitted;                           // held against the Deck's own counts
    };
    inline constexpr FoeRule kFoeRules[] = {
        { "foeTarget", [] { return g_foeTarget != 0; }, "scorer 0x84D280 (47195), cache 0x84CFE0 (47191); 1.5.97 0x7B5FF0 (45922), 0x7B5E50 (45918)", "fCombatSelectTargetUpdateTime fCombatSelectTargetSwitchUpdateTime", FoeMark::Read, false },
        { "foeAttack", [] { return g_foeAttack != 0; }, "chance 0x8DCC20 (50674), tree 0x8A46D0 (49182), leaf 0x8A4080 / 0x8A5850 (49178 / 49213); 1.5.97 0x845A10 (49747), tree 0x80DF60 (48151), leaf 0x80D8C0 / 0x80DE30 (48147 / 48150)",
          "fCombatAttackChanceMin fCombatAttackChanceMax fCombatAttackChanceBlockingSwingMult fCombatAttackChanceBlockingMultMax fCombatAttackChanceBlockingMultMin fCombatAttackChanceLastAttackBonus fCombatAttackChanceLastAttackBonusTime", FoeMark::Read, false },
        { "foeAttackPick", [] { return g_foeAttackPick != 0; }, "loop 0x8A28B0 (49170), weight 0x8DCD30 (50675), list 0x8A3960 (49176), hit times 0x8A3D30 (49177); 1.5.97 0x80C020 (48139), 0x845B30 (49748), list not read, 0x80D560 (48146); cone 0x852C30 (47297)", "fCombatAttackStrikeAngleMult", FoeMark::Read, false },
        { "foeGroup", [] { return g_foeGroup != 0; }, "0x8DBFD0 (50637), the count 0x763C60 (41238); 1.5.97 0x844C70 (49710), 0x6CF960 (40235)", "fCombatGroupOffensiveMultMin fCombatActiveCombatantLastSeenTime fCombatActiveCombatantAttackRangeDistance", FoeMark::Read, false },
        { "foeBash", [] { return g_foeBash != 0; }, "0x8DD020 / 0x8DD080 (50682 / 50683), mult 0x8DD0E0 (50684), tree 0x86B780 (47843), leaf 0x86C3B0 (47860); 1.5.97 0x845E20 / 0x845E80 (49755 / 49756), 0x845EE0 (49757), tree 0x7D4620 (46640)",
          "fCombatBashChanceMin fCombatBashChanceMax fCombatOffensiveBashChanceMin fCombatOffensiveBashChanceMax fCombatBashTargetBlockingMult fCombatBashReach", FoeMark::Read, false },
        { "foeRanged", [] { return g_foeRanged != 0; }, "chance 0x8DD860 (50700), hold 0x8DD8F0 (50701), tree 0x556880 (33149), leaf 0x556390 (33145); 1.5.97 0x846580 (49772), 0x846610 (49773), tree not read",
          "fCombatRangedAttackChanceMin fCombatRangedAttackChanceMax fCombatRangedAttackChanceLastAttackBonus fCombatRangedAttackChanceLastAttackBonusTime fCombatRangedAttackHoldTimeMax fCombatRangedAttackHoldTimeMin fCombatRangedAttackHoldTimeAbsoluteMin fCombatRangedAttackHoldTimeMinDistance", FoeMark::Read, false },
        { "foeCast", [] { return g_foeCast != 0; }, "by kind 0x81E810 (45353); a bolt 0x8DC9C0 / 0x8DC9F0 (50667 / 50668), a stream 0x8DCAA0 / 0x8DCAD0 / 0x8DCB30 (50669 / 50670 / 50671), start and stop 0x81E7B0 / 0x81E7F0 / 0x81EA30 / 0x81EB10 (45351 / 45352 / 45355 / 45356), tree 0x8A0720 (49112); 1.5.97 0x782520 (43961), 0x845710 / 0x845740 (49740 / 49741), 0x845820 / 0x845850 / 0x8458F0, tree not read",
          "fCombatCastImmediateOffensiveMagicChanceMin fCombatCastImmediateOffensiveMagicChanceMax fCombatCastImmediateOffensiveMagicHoldTimeMax fCombatCastImmediateOffensiveMagicHoldTimeMin fCombatCastImmediateOffensiveMagicHoldTimeAbsoluteMin fCombatCastImmediateOffensiveMagicHoldTimeMinDistance fCombatCastConcentrationOffensiveMagicChanceMin fCombatCastConcentrationOffensiveMagicChanceMax fCombatCastConcentrationOffensiveMagicCastTimeMin fCombatCastConcentrationOffensiveMagicCastTimeMax fCombatCastConcentrationOffensiveMagicWaitTimeMin fCombatCastConcentrationOffensiveMagicWaitTimeMax", FoeMark::Read, false },
        { "foeFlee", [] { return g_foeFlee != 0; }, "0x841DE0 (46957), ratio 0x841C90 (46956), sides 0x80A950 / 0x80A5F0 (44780 / 44778), strength 0x6B66B0 (38558), threshold 0x1D9380 (14456), nerve 0x840A90 (46937); 1.5.97 0x7AAD70 (45660), 0x7AAC00 (45659), sides not read, 0x624F20 (37605), 0x18DE40 (14324)",
          "fConfidenceCowardly fConfidenceCautious fConfidenceAverage fConfidenceBrave fConfidenceFoolhardy fCombatConfidenceModifierMin fCombatConfidenceModifierMax fCombatThreatRatioUpdateTime fCombatDPSMeleeSpeedMult fCombatDPSBowSpeedMult fArmorScalingFactor fArmorBaseFactor fCombatFleeDistanceExterior fCombatFleeDistanceInterior fCombatHideFailedTargetDistance fCombatHideFailedTargetLOSDistance", FoeMark::Read, false },
    };
    struct FoeTerm { const char* rule; const char* what; FoeMark mark; const char* stand; };   // stand: what the simulator puts there
    inline constexpr FoeTerm kFoeTerms[] = {
        { "foeTarget", "+1000 he sees him: line of sight on the last detection pass, that pass under 2 s old", FoeMark::Read, "Fight::Level's line of sight at the ask (MODEL: the pass is always fresh)" },
        { "foeTarget", "+1000 instead, his current target only: in sight less than 2 s ago", FoeMark::Read, "the last step Fight::Sees held (MODEL: without the detection range)" },
        { "foeTarget", "+100 in his view cone on that pass", FoeMark::Read, "Fight::Level's view cone" },
        { "foeTarget", "+100 his current target", FoeMark::Read, "his combat target, a taunt's while it lasts" },
        { "foeTarget", "+100 both hold a melee weapon or nothing, or neither does", FoeMark::Read, "MeleeArmed (MODEL: the stance, not the item)" },
        { "foeTarget", "+1000 x (1 - min(distance, 2048) / 2048); another cell counts as 2048", FoeMark::Read, "Fight::Dist; one place is one cell, so the cell terms (-2500 without a path) cannot act" },
        { "foeTarget", "+ a float at 0x31AB8C8 when somebody else already attacks him", FoeMark::Inferred, "0: nothing in the image writes it by address" },
        { "foeTarget", "-2000 outside his combat area, unless his own reach is fCombatRangedDistance or more: the area is a sphere, 0x55B310 (33261) to 0x7F9B40; no area counts as inside; a path is asked only in another cell", FoeMark::Read, "NOT PLAYED: a fight here has no combat area, so nobody is outside it. That he cannot be reached is no part of the score" },
        { "foeTarget", "-500 fleeing", FoeMark::Read, "Combatant::fleeing" },
        { "foeTarget", "-500 dead", FoeMark::Read, "cannot act: a dead or downed body is no candidate (MODEL for the downed)" },
        { "foeTarget", "scored are only those his group detects and has not lost, or his current target while the group knows him", FoeMark::Read, "Fight::GroupHas for a foe; the party knows every foe (MODEL), as in the lab" },
        { "foeTarget", "no candidate at all: the one he knew of last", FoeMark::Read, "NOT PLAYED: he has no target, as in the lab (how a foe searches is unread)" },
        { "foeTarget", "asked again after 1 s, 3 s after a change; at once when the cached one is gone", FoeMark::Read, "the two settings; at once also when his group has lost him; not while he is busy (MODEL: the two known gaps above)" },
        { "foeTarget", "equal scores: the first in the group's list, which grows at its end (0x803A10 (44704)): whom they noticed first", FoeMark::Read, "the nearer one (MODEL: they notice the nearest first). It decides who is chosen when everybody is past 2048 units" },
        { "foeAttack", "chance = min + (max - min) x offensive mult, not clamped; x the style's larger stagger mult on a staggered target; while he guards x 0 against a swing, x (0.67 to 0.2 by his defense) else; up to x 1.5 over 5 s since his last hit frame", FoeMark::Read, "AttackChance, term by term; held against the engine's own numbers (--foe-golden)" },
        { "foeAttack", "asked 0.25 s after a miss, at once after a blow", FoeMark::Read, "Body::think: 0.25 s, a step of the simulator more on average. The lab's pause is not played beside it" },
        { "foeAttack", "a blow lasts until the next may start (attack state 4 or 0: 0x6B9030 (38597)); AttackWinStart is what sets 4 (0x7B7AC0 (42812))", FoeMark::Read, "the animation's AttackWinStart, else its attackStop, else its whole length, mean over the clips of the attack (MODEL: the mean), over the weapon's speed" },
        { "foeAttack", "AttackWinEnd sets state 5 (0x7B7B00 (42813)): one who has not struck by then starts no blow and no bash until attackStop sets 0 (0x7B7B40 (42814))", FoeMark::Read, "FoeShut: such an ask is a miss. On all three lists the plain blow of a greatsword (1.23 to 1.67 s, may strike from 1.05), the forward power attack of every one-handed weapon (1.33 to 1.5 s, may strike from 1.17: the second ask falls into it), a greatsword's power attack on the spot and the club's; most others leave no ask in it" },
        { "foeAttack", "a list whose bonus time is 0 s: the engine divides by it", FoeMark::Read, "the whole bonus at once (MODEL), here and for the bow" },
        { "foeAttack", "what ends a blow frees him: the tree asks again with his body, no closed window left behind", FoeMark::Inferred, "Fight::CutShort: a stagger, a paralysis, a calm, a side step. The Deck: 0.37 s median after a stagger" },
        { "foeAttack", "no blow against one swinging while he guards, a blow else ends the guard", FoeMark::Inferred, "FoeFromGuard: the cut is READ, that the blow takes the guard down is INFERRED" },
        { "foeAttack", "no cut while guarding against one who holds a hostile spell", FoeMark::Read, "HoldsMagic (MODEL: the stance, not the spell in hand)" },
        { "foeAttack", "out of reach is a miss like any other", FoeMark::Read, "the lab's own reach gate; no travel of the attack, no prediction of where the two will be (MODEL)" },
        { "foeAttack", "the target's recoil state 2 counts as staggered", FoeMark::Read, "NOT PLAYED: the simulator has one recoil, off a shield, and which state that is was not read. It counts for the bash only" },
        { "foeAttackPick", "draw by weight, then roll that weight again; on a failure that attack is out and the draw repeats", FoeMark::Read, "FoePick" },
        { "foeAttackPick", "his attacks: his own records or his template's, with an attack race that race's behind them, else his race's (0x1CC4D0 (14098), 0x442F20 (27405), 0x3BAD70 (24720)); those whose event the animation set of his weapon has, no bash; not in their own cooldown; without stamina only the free ones", FoeMark::Read, "<list>.attacks.json (extract_attacks.py). A leveled template: its first actor, and only for a placement of that race (MODEL). The cooldown runs from the start of the blow (MODEL). Free: all but the power attacks (MODEL, as the lab charges)" },
        { "foeAttackPick", "weight = the record's chance; on a staggered target x the style's mult for a plain or a power attack; else a power attack at one who guards and faces him x the style's", FoeMark::Read, "AttackWeight" },
        { "foeAttackPick", "strike cone: his heading + the record's attack angle within its strike angle x 0.67 of the target (0x852C30 (47297))", FoeMark::Read, "InStrikeCone: an attack to the side is out on a target in front" },
        { "foeAttackPick", "reach at the hit frame", FoeMark::Read, "NOT PLAYED: the lab's reach gate has let him through (MODEL)" },
        { "foeAttackPick", "the left hand's attacks and no others when the slot of what he strikes with is the left hand (context 0x8A25B0 (49167), list 0x8A3960 (49176)); bare hands have the slot of RACE UNES (0x812720 (44889))", FoeMark::Read, "AttackBook::For: the atronachs of flame and storm, the ash guardian. A second weapon in the left hand: NOT PLAYED, the world data does not say who holds one" },
        { "foeAttackPick", "nothing in the list: no blow", FoeMark::Read, "so: a dragon priest, a seeker, a ballista strikes no melee blow" },
        { "foeAttackPick", "the record's damage mult, an attack with several hits", FoeMark::Model, "NOT PLAYED: a power attack hits as in the lab, a blow hits once" },
        { "foeGroup", "offensive mult x max(group mult ^ (n - 1), 0.1) for one whose target is the PLAYER while n > 1 are on him", FoeMark::Read, "OffMult. On a follower never, as the engine has it" },
        { "foeGroup", "n: foes whose target is the player, who saw him under 5 s ago, within their weapon's range + 512", FoeMark::Read, "Crowd (MODEL: a bow's and a spell's range is fCombatRangedDistance; the group's own state is not asked)" },
        { "foeBash", "out of the open: chance by the offensive mult; from behind his guard: by his defense; asked every 0.25 s", FoeMark::Read, "FoeBash. Before the attack where both are due (MODEL: which slot goes first)" },
        { "foeBash", "x the style's bash, then the first that holds: target recoiling, in a power swing, in a swing, guarding and facing him (x 0). A casting target counts for nothing", FoeMark::Read, "BashMult" },
        { "foeBash", "then the pick loop over the race's bash attacks", FoeMark::Read, "FoePick; needs stamina and something to bash with; a power bash is a bash (MODEL)" },
        { "foeBash", "reach: fCombatBashReach + both radii", FoeMark::Read, "with the lab's radii and its 0.9" },
        { "foeRanged", "chance = min + (max - min) x offensive mult, x up to 1.5 over the 10 s since his last shot left", FoeMark::Read, "ShotChance, held against the engine's own numbers (--foe-golden); the offensive mult with foeGroup's part" },
        { "foeRanged", "asked 0.25 s after a miss (Ranged Attack Idle), at once after a shot", FoeMark::Read, "Body::think. The lab's pause is not played beside it" },
        { "foeRanged", "the drawn bow (attack state 10) is held U(0.1, 1.5 down to 0.25 by his offense) s; nearer than 256 + both radii the upper end is 0.25", FoeMark::Read, "HoldTime. Nock and draw before it are the lab's (MODEL). A crossbow: behind the lab's reload (INFERRED: that it is held too)" },
        { "foeRanged", "when the hold is over and the line or the 30 degree arc is not free: asked again every 0.25 s, let down after 10 s", FoeMark::Read, "NOT PLAYED: the arrow leaves, and what stands in its way stops it" },
        { "foeRanged", "the strafe between two shots", FoeMark::Read, "NOT PLAYED: his feet are the lab's" },
        { "foeCast", "a bolt: chance 0.05 to 0.75 by his offense; a stream: 0.25 to 1. No bonus for the time since his last cast, that is the bow's and the blade's alone", FoeMark::Read, "CastChance" },
        { "foeCast", "the tree asks that chance of the caster in his hand, 0.25 s after a miss, at once after a cast", FoeMark::Read, "Body::think" },
        { "foeCast", "the casters that heal, ward and the rest: chance 1, no hold (0x81E000 / 0x81E010 (45334 / 45335) in their tables)", FoeMark::Read, "FoeCastAsk: a heal is not rolled. The gates in front of them are slice F5's" },
        { "foeCast", "a charged bolt is held U(0.1, 1.5 down to 0.5 by his offense) s; nearer than 256 + both radii the upper end is 0.5", FoeMark::Read, "HoldTime, behind the record's charge time" },
        { "foeCast", "a stream lasts U(4, 4 to 10 by his offense) s + its charge time, or until he cannot pay", FoeMark::Read, "whole 2 s parts, the unit of the simulator's streams (Data.h Classify), rounded to the nearest (MODEL); it ends too when the target is out of sight or reach (MODEL). Charge time of a stream: 0 (MODEL: the world data drops it)" },
        { "foeCast", "after a stream that caster starts none for max(0.5, U(0.5, 2.5 down to 0.5 by his offense) - charge time) s", FoeMark::Read, "Body::spellReady of that spell, from the stream's end; from the cut when it was broken off (INFERRED)" },
        { "foeCast", "a launched spell is his last attack like an arrow: 0x7E46C0 (44108) stamps the time for whoever launches", FoeMark::Read, "Body::hitFrameAt, all but spells on himself (MODEL: a touch counts too)" },
        { "foeCast", "which spell he takes", FoeMark::Model, "the lab's choice, with the lab's spread, rolled by EventUnit: slice F5" },
        { "foeCast", "one cast in three with both hands (fCombatMagicDualCastChance), the spread of his aim", FoeMark::Read, "NOT PLAYED" },
        { "foeFlee", "he flees while T(confidence + nerve) > ratio; T: 1000 at 0, then the list's four settings, a straight line between", FoeMark::Read, "WantsFlee, FleeThreshold" },
        { "foeFlee", "nerve = U(fCombatConfidenceModifierMin, Max), drawn once a fight, none for a coward (0) or the foolhardy (4)", FoeMark::Read, "Nerve: one EventUnit, always the same number" },
        { "foeFlee", "ratio = his side's strength / the other side's; every 5 s; 100 while there is nothing to compare", FoeMark::Read, "FleeRatio. His own side counts himself and everybody of it who does not flee, the other everybody his side has for a target and who does not flee (MODEL: a side is one combat group)" },
        { "foeFlee", "strength = what he holds in damage a second x his health of the moment / (1 - min(0.99, armor))", FoeMark::Read, "Strength. No health threshold anywhere: health acts through this" },
        { "foeFlee", "the strengths themselves are 1 s (his) and 2 s (the group's) old", FoeMark::Read, "NOT PLAYED: fresh at each ask (MODEL)" },
        { "foeFlee", "damage a second: weapon damage x speed x 1, a bow x 0.2; a spell the sum of its effects, a bolt over charge time + 1", FoeMark::Read, "HeldDps. Damage and damage over time count, the best spell he has stands for the one in his hand (MODEL)" },
        { "foeFlee", "the ratio stays 100 while state+0x28 is 120 s old or more; it starts at minus infinity", FoeMark::Inferred, "the time he was last hurt (Body::hurtAt): the only other reader found compares it with fCombatAdvanceLastDamagedThreshold. So one whom nobody has hurt runs only as a coward" },
        { "foeFlee", "aggression 3: the ratio stays 100", FoeMark::Read, "ActorSpec::aggr" },
        { "foeFlee", "no target: no. Bleeding out or a child: yes", FoeMark::Read, "the target he has. Bleeding out, a child: NOT PLAYED (a foe here dies at 0)" },
        { "foeFlee", "his target falls and he gets another: the selector writes the next one over it (0x559930 (33236)), so the flee context stays on (0x8921A0 (48735) alone clears state+4, when the tree leaves it), the change resets neither the ratio nor its 5 s (0x8415D0 (46949)), and his path keeps the old target's place", FoeMark::Read, "he runs his way to its end on the ratio he has, then compares. The step he takes the new one in he does nothing else (MODEL). With no other target the flight is over" },
        { "foeFlee", "while he flees and is on a path the ratio is not asked again", FoeMark::Inferred, "the test is 0x693E10 (37828), slot 0x58 of IMovementQueryPathingState: that it means 'he is on a path' is a reading. So: while he runs, not while he hides" },
        { "foeFlee", "his path ends when he is d + 4096 (outside) or d + 2048 (inside) from where his target stood, d their distance at the start; past twice that he does not run at all (0x88B4A0 (48555))", FoeMark::Read, "FoeFlight, a summon's like a foe's. Outside a foe is out of the fight past 4096 from the player (MODEL: the lab's)" },
        { "foeFlee", "which way: a path round everybody his group has for a target (their radius + 256), then the same without a ban", FoeMark::Read, "away from the nearest foe, step by step, as in the lab (MODEL)" },
        { "foeFlee", "before that the tree tries to reach an ally, then a door, then cover (0x88BE10 (48563))", FoeMark::Read, "NOT PLAYED: where to hide is the slices' of real cover" },
        { "foeFlee", "no path: Boost Confidence (0x841B80 (46954)), one step braver for the rest of the fight; never the coward (threshold 100 or more) nor the foolhardy. So a cornered one turns and fights", FoeMark::Read, "FoeBraver. No path = held up for 0.5 s, or 3 s without getting any farther from where his target stood (MODEL)" },
        { "foeFlee", "at the end of the path he hides: looks round after 1 s, then every 0.5 s (0x88BAA0 (48560))", FoeMark::Read, "he stands there (MODEL: no crouch, no cover)" },
        { "foeFlee", "found: his target nearer than 384 + radii with a flag, 128 + radii without, or he was hurt since he hides. Then a step braver, and all of it once more while he still wants to flee", FoeMark::Read, "that the flag means 'in sight' is INFERRED; the engine takes the distance half a second ahead, here it is the present one (MODEL)" },
        { "foeFlee", "a calm or a paralysis on the run", FoeMark::Model, "it ends the flight, he asks anew when he is free" },
    };

    // The rules in force, for the line every run says ("" = none): foeTarget:engine(unfitted).
    [[nodiscard]] inline std::string FoeLine() { std::string o; for (const FoeRule& r : kFoeRules) if (r.on()) o += (o.empty() ? "" : ",") + std::string(r.name) + ":engine" + (r.fitted ? "" : "(unfitted)");
        if (const std::string m = FoeMixWord(); !m.empty()) o += (o.empty() ? "" : ",") + m; return o; }
    // The first setting a rule in force reads that `has` does not know ("" = none).
    template <class Has> [[nodiscard]] std::string FoeMissing(const Has& has) {
        for (const FoeRule& r : kFoeRules) if (r.on()) { const std::string s = r.settings; for (std::size_t p = 0; p < s.size();) { std::size_t q = s.find(' ', p); if (q == std::string::npos) q = s.size(); if (const std::string k = s.substr(p, q - p); !has(k)) return k; p = q + 1; } }
        return {}; }
    // --foe-rules
    inline void PrintFoeRules() {
        for (const FoeRule& r : kFoeRules) { std::printf("%s  %s%s  %s\n    settings: %s\n", r.name, kFoeMarkName[static_cast<int>(r.mark)], r.fitted ? "" : " (unfitted: no Deck count yet)", r.engine, r.settings);
            for (const FoeTerm& t : kFoeTerms) if (std::string(t.rule) == r.name) std::printf("    %-8s  %s  |  %s\n", kFoeMarkName[static_cast<int>(t.mark)], t.what, t.stand); }
        PrintFoeWays(); }

    // ── foeTarget ───────────────────────────────────────────────────────────────────────────────────────────────────────────────────
    // THE SCORE of one candidate, 0x84D280 (47195) line by line. What it does NOT hold: who hit him, how hard, how often. The record behind the first terms (0x68F7A0) is his DETECTION
    // state of the candidate: 0x7B1AF0 (42760) writes it from CalculateDetection's own outputs (+0x15 line of sight, +0x14 view cone, +0x18 last in sight, +0x38 last pass).
    struct TargetFacts { float dist = 0; bool sees = false, sawLately = false, inCone = false, current = false, sameArms = false, outside = false, fleeing = false; };
    inline constexpr float kCrowdScore = 0.0f;
    [[nodiscard]] inline float TargetScore(const TargetFacts& q) {
        float s = 0.0f;
        if (q.sees || (q.current && q.sawLately)) s = 1000.0f;
        if (q.inCone) s += 100.0f;
        if (q.current) s += 100.0f;
        if (q.sameArms) s += 100.0f;
        s += (1.0f - std::min(q.dist, 2048.0f) * (1.0f / 2048.0f)) * 1000.0f;
        s += kCrowdScore;
        if (q.outside) s -= 2000.0f;
        if (q.fleeing) s -= 500.0f;
        return s;
    }
    // Is his choice his own AI's under this switch?
    template <class F, class B> [[nodiscard]] bool FoeTargetOn(const F& f, const B& x) { return g_foeTarget != 0 && !(&x == &f.b[0] && x.ctl < 0); }
    // 0x853D80 (47303): the right hand's weapon is one of the six melee kinds, or both hands are empty. A spell, a staff, a bow: no.
    // A foe before his first choice stands in no stance yet (Brain sets it after the target): then what he carries and favours says it, by Brain's own test at no distance.
    template <class F, class B> [[nodiscard]] bool MeleeArmed(const F& f, const B& x) {
        if (x.ctl < 0) { if (x.stanceSet) return !x.rangedMode && !x.casterMode; const Style& st = f.StyleOf(x); const bool bow = x.spec->ranged.Has() && x.arrows > 0;
            return !(!x.spec->spells.empty() && st.wMagic >= 0.9f) && !(bow && (st.wRanged > st.wMelee || !x.spec->melee.Has())); }
        const auto& c = f.ctl[static_cast<std::size_t>(x.ctl)]; using P = decltype(c.drawn);
        return c.drawn == P::Melee || c.drawn == P::Silver || (c.drawn == P::None && c.build->spells.empty()); }
    template <class F, class B> [[nodiscard]] bool RangedArmed(const F& f, const B& x) {
        if (x.ctl < 0) return (x.spec->ranged.Has() && x.arrows > 0) || !x.spec->spells.empty();
        const auto& c = f.ctl[static_cast<std::size_t>(x.ctl)]; using P = decltype(c.drawn);
        return c.drawn == P::Bow || c.drawn == P::Staff || (c.drawn == P::None && !c.build->spells.empty()); }
    // Can he not get at the other? Off the ground, or the place's floors under the two are joined by no link of any kind. MODEL of the test Harbinger's aversion makes of the next best (no part of the score).
    template <class F, class B> [[nodiscard]] bool NoWay(const F& f, const B& x, const B& o) {
        if (RangedArmed(f, x)) return false;
        if (o.c.outOfMeleeReach) return true;
        if (!f.env || x.nav.tri < 0 || o.nav.tri < 0) return false;
        const auto& w = f.env->weak; const auto a = static_cast<std::size_t>(x.nav.tri), c = static_cast<std::size_t>(o.nav.tri);
        return a < w.size() && c < w.size() && w[a] != w[c]; }
    template <class F, class B> [[nodiscard]] TargetFacts FactsOf(const F& f, const B& x, const B& o) {
        TargetFacts q; const auto d = f.Level(x, o); q.dist = f.Dist(x, o); q.sees = d.los; q.inCone = d.inViewCone; q.current = o.c.id == x.c.targetId; q.sawLately = f.now - x.sawTargetAt < 2.0;
        q.sameArms = MeleeArmed(f, x) == MeleeArmed(f, o); q.fleeing = o.c.fleeing; return q; }
    // Who may be scored: the selector takes only a target his group knows and has not lost.
    template <class F, class B> [[nodiscard]] bool MayTarget(const F& f, const B& x, const B& o) {
        return &o != &x && F::Up(o) && (o.Party() != x.Party() || f.now < x.frenzyUntil) && (x.Party() || f.GroupHas(o)); }
    // foeMix, the axis `pick`: the engine's score, a spread one, or the weakest he can reach before everybody else. k: his roll's number, one for the whole ask.
    inline constexpr float kWeakReach = 2048.0f;   // where the engine's own nearness ends
    template <class F, class B> [[nodiscard]] float FoePickScore(const F& f, const B& x, const B& o, std::uint32_t k) {
        const TargetFacts q = FactsOf(f, x, o); const float s = TargetScore(q); if (x.Party()) return s; const FoeWayRow& w = WayRow(f, FoeAxis::Pick);
        if (w.weakest) { if (q.dist > kWeakReach || NoWay(f, x, o) || (RangedArmed(f, x) && !q.sees && !(q.current && q.sawLately))) return s;
            const float hp = Strength(f.D->rules, 1.0f, std::max(0.0f, o.c.hp), o.spec->ar + o.armorBuff, static_cast<float>(o.spec->pieces) * f.D->rules.armorBasePiece); return 1e4f * (1.0f + 100.0f / (100.0f + hp)); }   // above every score of the engine's (2300 at most), less health = more
        return w.v > 0.0f ? s * (1.0f + w.v * (2.0f * f.EventUnit(x, kDrawSpread | static_cast<std::uint64_t>(o.c.id) << 32, k) - 1.0f)) : s; }
    // The ask: the best, or, when it is averted from him (Harbinger ch.32: the scorer runs again without him, and that answer counts when it is one he may go for: not fleeing, not out of his reach), the next.
    template <class F, class B> [[nodiscard]] B* FoeAsk(F& f, B& x) {
        B* best = nullptr; B* next = nullptr; float bs = -FLT_MAX, ns = -FLT_MAX; const std::uint32_t k = !x.Party() && WayRow(f, FoeAxis::Pick).v > 0.0f ? x.foeAsks++ : 0u;
        for (B& o : f.b) { if (!MayTarget(f, x, o)) continue; const float s = FoePickScore(f, x, o, k);
            if (s > bs || (s == bs && best && F::Dist(x, o) < F::Dist(x, *best))) { next = best; ns = bs; best = &o; bs = s; } else if (s > ns) { next = &o; ns = s; } }   // equal: whom his group noticed first, so the nearer (kFoeTerms)
        if (!x.Party() && best && f.AvertedNow(x, *best)) { const bool ok = next && !next->c.fleeing && !NoWay(f, x, *next); if (best->ctl == 0) ++(ok ? f.t.averted : f.t.avertKept); if (ok) return next; }
        return best; }
    // 0x84CFE0 (47191): the cached pick, asked again on its timer. `pinned`: who a taunt or an order names (Harbinger ch.20 answers after the selector, which runs on underneath, so its pick is there when the pin ends).
    // --disengage-dnd: while somebody is no valid target, the pick on him is asked again at once.
    template <class F, class B> [[nodiscard]] B* FoeTarget(F& f, B& x, B* pinned) {
        B* p = f.Find(x.foePick); const bool gone = !p || !MayTarget(f, x, *p), barred = !gone && !x.Party() && g_t2.dnd && f.now < p->dndUntil;
        if (gone || barred || f.now > x.retargetAt) {
            p = FoeAsk(f, x); const std::uint32_t id = p ? p->c.id : 0; const auto& r = f.D->rules;
            x.retargetAt = f.now + static_cast<double>(id != x.foePick ? r.selSwitch : r.selSame); x.foePick = id; }
        B* tg = pinned ? pinned : p; if (tg && tg->c.id != x.c.targetId) x.sawTargetAt = -1e9;
        return tg; }
    // ── foeGroup ────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
    [[nodiscard]] inline float FoeLerp(float t, float a, float b) { return a + (b - a) * t; }   // the engine's (0x8DC050): not clamped, LoreRim's styles go past 1
    // 0x8DBFD0 (50637). n = player + 0xAC8.
    [[nodiscard]] inline float OffMult(const Rules& r, float off, float group, bool vsPlayer, int n) { return group >= 1.0f || !vsPlayer || n <= 1 ? off : off * std::max(std::pow(group, static_cast<float>(n - 1)), r.grpMin); }
    // 0x763C60 (41238): how many are on the player (p: whoever is asked about, FoeHold 2).
    template <class F, class B> [[nodiscard]] int Crowd(const F& f, const B& p) {
        const Rules& r = f.D->rules; int n = 0;
        for (const auto& o : f.b) if (!o.Party() && F::Up(o) && o.c.targetId == p.c.id && f.now - o.sawTargetAt < static_cast<double>(r.crowdSeen) && F::Dist(o, p) <= std::max(f.Reach(o), RangedArmed(f, o) ? r.rangedDist : 0.0f) + r.crowdRange) ++n;
        return n; }
    template <class F, class B> [[nodiscard]] float FoeOff(const F& f, const B& x, const B& tg) {
        const Style& st = f.StyleOf(x); const int hold = FoeHold(f); if (!hold) return st.off;
        const bool pc = &tg == &f.b[0] || (hold == 2 && tg.Party()); return OffMult(f.D->rules, st.off, st.groupOff, pc, pc && st.groupOff < 1.0f ? Crowd(f, tg) : 0); }   // 2 = the same for every companion, not the engine's: foeMix draws it (FoeMix.h hold-all), no word of Ship.h's switch

    // ── foeAttack ───────────────────────────────────────────────────────────────────────────────────────────────────────────────────
    inline constexpr double kFoeAskSec = 0.25;   // the trees' idle leaf, 0x85BF80 (47442)
    // How much of the bonus the time since his last has earned. A list may say 0 s: the whole of it at once (MODEL: the engine divides by it).
    [[nodiscard]] inline float BonusShare(double since, float sec) { return sec > 0.0f ? std::clamp(static_cast<float>(since), 0.0f, sec) / sec : 1.0f; }
    struct AttackFacts { float off = 0, def = 0, atkStag = 1, powStag = 1; bool staggered = false, guards = false, tgSwings = false, tgMagic = false; double sinceHit = 0; };
    // 0x8DCC20 (50674) line by line. sinceHit: seconds since his own last hit frame.
    [[nodiscard]] inline float AttackChance(const Rules& r, const AttackFacts& q) {
        float p = FoeLerp(q.off, r.atkMin, r.atkMax);
        if (q.staggered) p *= std::max(q.powStag, q.atkStag);
        else if (q.guards) { if (q.tgSwings) p *= r.atkSwing; else if (!q.tgMagic) p *= FoeLerp(q.def, r.atkBlockMax, r.atkBlockMin); }
        return p * (1.0f + (r.atkBonus - 1.0f) * BonusShare(q.sinceHit, r.atkBonusSec)); }
    // 0x853E10 (47304): a hostile spell in a hand.
    template <class F, class B> [[nodiscard]] bool HoldsMagic(const F& f, const B& x) {
        if (x.ctl < 0) return x.casterMode; const auto& c = f.ctl[static_cast<std::size_t>(x.ctl)]; using P = decltype(c.drawn); return c.drawn == P::Staff || (c.drawn == P::None && !c.build->spells.empty()); }
    // A stagger, not the recoil off a shield (World.h Stagger: only the first moves staggerEnd).
    template <class F, class B> [[nodiscard]] bool FoeStaggered(const F& f, const B& o) { return f.now < o.staggerUntil && o.staggerEnd >= o.staggerUntil; }
    template <class F, class B> [[nodiscard]] bool FoeRecoils(const F& f, const B& o) { return f.now < o.staggerUntil && o.staggerEnd < o.staggerUntil; }
    template <class F, class B> [[nodiscard]] bool FoeGuards(const F& f, const B& o, const B& from) { return f.now < o.blockUntil && F::InArc(o, from); }
    // Between AttackWinEnd and attackStop no blow and no bash starts: 0x6B9030 (38597) lets one start in attack state 0 or 4 alone, and AttackWinEnd leaves 5.
    template <class F, class B> [[nodiscard]] bool FoeShut(const F& f, const B& x) { return f.now >= x.winShut && f.now < x.winFree; }
    template <class F, class B> [[nodiscard]] bool FoeAttackAsk(const F& f, B& x, const B& tg, bool guards) {
        if (FoeShut(f, x)) return false;
        const Style& st = f.StyleOf(x); AttackFacts q; q.off = FoeOff(f, x, tg); q.def = st.def; q.atkStag = st.atkStaggered; q.powStag = st.powStaggered; q.staggered = FoeStaggered(f, tg); q.guards = guards;
        using A = decltype(tg.act); q.tgSwings = (tg.act == A::Swing || tg.act == A::Power) && tg.hitAt >= 0; q.tgMagic = HoldsMagic(f, tg); q.sinceHit = f.now - x.hitFrameAt;
        return AttackChance(f.D->rules, q) >= f.EventUnit(x, kDrawAttack, x.foeAsks++); }
    // ── foeMix, eager (FoeMix.h): THE WAIT between two of his attacks, the engine's divided by FoeEager. ALL of it: behind the hit frame what is left of the animation, the window in which none starts, the asks that
    // miss and the step back; before it how long he holds a drawn bow or a charged bolt; the rest behind a stream. The wind-up stays the engine's: what his target sees coming takes as long as ever. At 1 nothing moves.
    template <class F, class B> [[nodiscard]] double FoeAskIn(const F& f, const B& x) { return kFoeAskSec / static_cast<double>(FoeEager(f, x)); }   // after an ask that missed
    // He has begun an attack: when he asks for the next. An eager one breaks his recovery off, the other is free and holds back.
    template <class F, class B> [[nodiscard]] double FoePace(const F& f, B& x) {
        const double k = static_cast<double>(FoeEager(f, x)); if (k == 1.0) return x.actEnd;
        const auto at = [&](double t) { return t > x.hitAt ? x.hitAt + (t - x.hitAt) / k : t; };
        if (x.act == decltype(x.act)::Cast) { const auto* s = f.SpellOf(x, x.actSpell); if (!s || s->e.nature != Prune::Nature::Offense) return x.actEnd; if (const auto i = static_cast<std::size_t>(x.actSpell); x.castSpell < 0 && i < x.spellReady.size()) x.spellReady[i] = at(x.spellReady[i]); }   // a stream: its parts follow each other at once (actEnd is hitAt), behind the last one its recovery is paced here and its rest in FoeStreamEnd
        x.winShut = at(x.winShut); x.winFree = at(x.winFree); const double next = at(x.actEnd); x.actEnd = std::min(x.actEnd, next); return next; }

    // ── foeAttackPick ───────────────────────────────────────────────────────────────────────────────────────────────────────────────
    // 0x8DCD30 (50675).
    [[nodiscard]] inline float AttackWeight(float chance, bool power, bool staggered, bool tgGuards, const Style& st) { return staggered ? chance * (power ? st.powStaggered : st.atkStaggered) : power && tgGuards ? chance * st.powBlocking : chance; }
    [[nodiscard]] inline const std::vector<AttackRow>& AttacksOf(const ActorSpec& a) { return a.attacks ? *a.attacks : kAttackDefault; }
    template <class F, class B> [[nodiscard]] const std::vector<AttackRow>& RowsOf(const F& f, const B& x);   // HitRule.h: the same, and a follower's own under that rule
    // 0x852C30 (47297). dev: where the target stands, degrees off his front, to his left (the simulator's bearings turn left, the record's angle right).
    [[nodiscard]] inline bool InStrikeCone(const Rules& r, const AttackRow& a, float dev) { return std::fabs(std::remainder(a.angle + dev, 360.0f)) <= a.strike * r.atkCone + 0.01f; }
    // Seconds from one plain or power blow of his to the next, at chance (no guard, no stagger, no bonus): how long they take on average, and the misses between. 0: he strikes none. For the strength bands (Setup.h PowerOf). Left out: the second roll of foeAttackPick (a pick that fails is a miss too) and the asks lost in a closed window, so with those rules the true time is a little longer.
    [[nodiscard]] inline float FoeBlowSec(const Rules& r, const ActorSpec& a) {
        float sum = 0.0f, len = 0.0f; for (const AttackRow& q : AttacksOf(a)) if (!q.bash && q.end > 0.0f && InStrikeCone(r, q, 0.0f)) { sum += q.chance; len += q.chance * q.end; }
        return sum > 0.0f ? len / sum / std::max(0.3f, a.melee.Has() ? a.melee.speed : 1.0f) + static_cast<float>(kFoeAskSec) * (1.0f / std::clamp(FoeLerp(a.st.off, r.atkMin, r.atkMax), 0.01f, 1.0f) - 1.0f) : 0.0f; }
    template <class B> [[nodiscard]] float BearingOff(const B& x, const B& o) { const float dx = o.c.x - x.c.x, dy = o.c.y - x.c.y; return std::hypot(dx, dy) < 1.0f ? 0.0f : std::atan2(x.hx * dy - x.hy * dx, x.hx * dx + x.hy * dy) * 57.29578f; }
    // The blow has begun: an attack with a recovery of its own is out until that is over.
    template <class F, class B> void FoeBook(const F& f, B& x, const AttackRow& a) {
        if (!(a.cooldown > 0.0f)) return; const int k = static_cast<int>(&a - AttacksOf(*x.spec).data());
        std::erase_if(x.cool, [&](const auto& c) { return c.first == k || f.now >= c.second; }); x.cool.push_back({ k, f.now + static_cast<double>(a.cooldown) }); }
    enum class BlowKind { Plain, Power, Bash, Blow };   // Blow = plain or power
    [[nodiscard]] inline bool IsKind(const AttackRow& a, BlowKind k) { return k == BlowKind::Bash ? a.bash : !a.bash && (k == BlowKind::Blow || a.power == (k == BlowKind::Power)); }
    // 0x8A28B0 (49170): draw by weight, roll the weight, on a failure take it out and draw again (what fails the cone behind that roll is left out from the start: the same shares). nullptr: none, a miss. `sure`: without the second roll (the lab has already said what kind of blow it is, this only says how long it takes).
    template <class F, class B> [[nodiscard]] const AttackRow* FoePick(const F& f, B& x, const B& tg, BlowKind kind, bool sure = false) {
        const std::vector<AttackRow>& all = RowsOf(f, x); const Style& st = f.StyleOf(x); const bool stag = FoeStaggered(f, tg), guard = FoeGuards(f, tg, x); const float dev = BearingOff(x, tg);
        std::array<std::pair<float, const AttackRow*>, 32> in; std::size_t n = 0; float sum = 0.0f;
        for (const AttackRow& a : all) { if (n == in.size() || !IsKind(a, kind) || !InStrikeCone(f.D->rules, a, dev) || ((a.power || a.bash) && a.stamina > 0.0f && !(x.c.sp > 0.0f))) continue;
            if (a.cooldown > 0.0f && !sure) { bool cool = false; for (const auto& c : x.cool) cool |= c.first == static_cast<int>(&a - all.data()) && f.now < c.second; if (cool) continue; }
            if (const float w = AttackWeight(a.chance, a.power, stag, guard, st); w > 0.0f) { in[n++] = { w, &a }; sum += w; } }
        while (n) { float u = f.EventUnit(x, kDrawPickOne, x.foeAsks) * sum; std::size_t i = 0; while (i + 1 < n && u >= in[i].first) u -= in[i++].first;
            const auto [w, a] = in[i]; if (sure || f.EventUnit(x, kDrawPickRoll, x.foeAsks++) <= w) { if (sure) ++x.foeAsks; return a; }
            sum -= w; in[i] = in[--n]; }
        return nullptr; }

    // ── foeBash ─────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
    // 0x8DD0E0 (50684): only the first that holds counts. swings = any part of a blow, attack state not 0 (0x6B8EA0).
    [[nodiscard]] inline float BashMult(const Rules& r, const Style& st, bool recoils, bool powerSwing, bool swings, bool guards) { return st.bash * (recoils ? st.bashRecoil : powerSwing ? st.bashPow : swings ? st.bashAtk : guards ? r.bashBlocking : 1.0f); }
    [[nodiscard]] inline float BashChance(const Rules& r, float def, float mult) { return FoeLerp(def, r.bashMin, r.bashMax) * mult; }                 // 0x8DD020 (50682)
    [[nodiscard]] inline float OffBashChance(const Rules& r, float off, float mult) { return FoeLerp(off, r.offBashMin, r.offBashMax) * mult; }         // 0x8DD080 (50683)
    template <class F, class B> [[nodiscard]] bool FoeBarred(const F& f, const B& x, const B& tg) { return tg.c.outOfMeleeReach || (f.env && !EnvMeleeClear(f, x, tg)); }   // as Brain asks before a blow
    // One ask of the block tree's bash leaves. true: he bashes now.
    template <class F, class B> bool FoeBash(F& f, B& x, B& tg, bool guards) {
        if (f.now < x.nextBash || FoeShut(f, x) || !(x.spec->shield || x.spec->melee.Has()) || f.LeftHeld(x)) return false;
        x.nextBash = f.now + kFoeAskSec; const Rules& r = f.D->rules; const Style& st = f.StyleOf(x); using A = decltype(tg.act);
        const bool on = f.now < tg.actEnd, pow = on && tg.act == A::Power; const float m = BashMult(r, st, FoeRecoils(f, tg), pow, pow || (on && tg.act == A::Swing), FoeGuards(f, tg, x));
        const float p = guards ? BashChance(r, st.def, m) : OffBashChance(r, FoeOff(f, x, tg), m);
        if (!(p >= f.EventUnit(x, guards ? kDrawBash : kDrawOffBash, x.foeAsks++)) || !(p > 0.0f)) return false;
        const float own = f.Reach(x, &tg) - f.ArmOf(x);   // the two radii inside Reach
        if (F::Dist(x, tg) > (r.bashReach + own) * 0.9f || FoeBarred(f, x, tg)) return false;
        const AttackRow* a = FoePick(f, x, tg, BlowKind::Bash); if (!a) return false;
        x.act = A::None; x.c.blocking = false; x.blockUntil = f.now; f.StartSwing(x, tg, A::Bash, false, a); x.think = std::max(x.think, x.actEnd); return true; }
    // What his blow is, once he may strike (Brain, his guard): the engine's draw, or the lab's own (`lab`) with the engine's length. false = a miss, asked again in 0.25 s.
    template <class F, class B> [[nodiscard]] bool FoeBlow(F& f, B& x, const B& tg, decltype(x.act)& kind, const AttackRow*& row) {
        using A = decltype(x.act);
        if (g_foeAttackPick) { row = FoePick(f, x, tg, BlowKind::Blow); if (!row) { x.think = f.now + FoeAskIn(f, x); return false; } kind = row->power ? A::Power : A::Swing; }
        else if (g_foeAttack) { row = FoePick(f, x, tg, kind == A::Power ? BlowKind::Power : BlowKind::Plain, true); if (!row) row = FoePick(f, x, tg, BlowKind::Blow, true); }   // a race without a blow of that kind: as long as the one it has
        return true; }
    template <class F, class B> [[nodiscard]] bool MayStart(const F& f, const B& x, const B& tg);   // HitRule.h
    // Behind his own guard the attack tree and the block tree go on: he may bash or strike out of it.
    template <class F, class B> void FoeFromGuard(F& f, B& x) {
        B* tg = f.Find(x.c.targetId); if (!tg || !F::Up(*tg) || f.now < x.staggerUntil || f.now < x.ctrlUntil) return;
        if (g_foeBash && FoeBash(f, x, *tg, true)) return;
        if (!g_foeAttack || f.now < x.think) return;
        x.think = f.now + FoeAskIn(f, x); if (F::Dist(x, *tg) > f.Reach(x, tg) * 0.9f || FoeBarred(f, x, *tg) || (g_hitRule && !g_foeAttackPick && !MayStart(f, x, *tg)) || !FoeAttackAsk(f, x, *tg, true)) return;
        using A = decltype(x.act); A kind = A::Swing; const AttackRow* row = nullptr;   // foeAttackPick=lab: out of his guard a plain one (MODEL: the lab's guard never struck)
        if (!FoeBlow(f, x, *tg, kind, row)) return;
        x.act = A::None; x.c.blocking = false; x.blockUntil = f.now; f.StartSwing(x, *tg, kind, false, row); x.think = FoePace(f, x); }

    // ── foeRanged, foeCast ──────────────────────────────────────────────────────────────────────────────────────────────────────────
    [[nodiscard]] inline float ShotChance(const Rules& r, float off, double sinceShot) { return FoeLerp(off, r.bowMin, r.bowMax) * (1.0f + r.bowBonus * BonusShare(sinceShot, r.bowBonusSec)); }   // 0x8DD860 (50700)
    // 0x8DD8F0 (50701) and 0x8DC9F0 (50668), the same shape: how long the drawn bow or the charged spell is held. u: the roll.
    [[nodiscard]] inline float HoldTime(float off, float dist, float radii, float nearAt, float longest, float shortest, float least, float u) { return FoeLerp(u, least, FoeLerp(dist < nearAt + radii ? 1.0f : off, longest, shortest)); }
    [[nodiscard]] inline float BowHold(const Rules& r, float off, float dist, float radii, float u) { return HoldTime(off, dist, radii, r.holdMinDist, r.bowHoldMax, r.bowHoldMin, r.holdAbsMin, u); }
    [[nodiscard]] inline float BoltHold(const Rules& r, float off, float dist, float radii, float u) { return HoldTime(off, dist, radii, r.ffHoldDist, r.ffHoldMax, r.ffHoldMin, r.ffHoldAbs, u); }
    [[nodiscard]] inline float CastChance(const Rules& r, float off, bool stream) { return stream ? FoeLerp(off, r.conMin, r.conMax) : FoeLerp(off, r.ffMin, r.ffMax); }   // 0x8DC9C0 (50667) / 0x8DCAA0 (50669)
    [[nodiscard]] inline float StreamTime(const Rules& r, float off, float charge, float u) { return FoeLerp(u, r.conCastMin, FoeLerp(off, r.conCastMin, r.conCastMax)) + charge; }                             // 0x8DCAD0 (50670)
    [[nodiscard]] inline float StreamWait(const Rules& r, float off, float charge, float u) { return std::max(r.conWaitMin, FoeLerp(u, r.conWaitMin, FoeLerp(off, r.conWaitMax, r.conWaitMin)) - charge); }      // 0x8DCB30 (50671)
    template <class F, class B> [[nodiscard]] float FoeRadii(const F& f, const B& x) { return f.Reach(x) - f.ArmOf(x); }   // the two bodies' radii inside Fight::Reach
    template <class F, class B> [[nodiscard]] bool FoeShotAsk(const F& f, B& x, const B& tg) { return ShotChance(f.D->rules, FoeOff(f, x, tg), f.now - x.hitFrameAt) >= f.EventUnit(x, kDrawShot, x.foeAsks++); }
    template <class F, class B> [[nodiscard]] float FoeBowHold(const F& f, B& x, const B& tg) { return BowHold(f.D->rules, FoeOff(f, x, tg), F::Dist(x, tg), FoeRadii(f, x), f.EventUnit(x, kDrawBowHold, x.foeAsks++)) / FoeEager(f, x); }
    // The spell he has taken: does he start it now? Only a hostile one is rolled.
    template <class F, class B, class S> [[nodiscard]] bool FoeCastAsk(const F& f, B& x, const B* tg, const S& s) {
        return s.e.nature != Prune::Nature::Offense || !tg || CastChance(f.D->rules, FoeOff(f, x, *tg), s.e.concentration) >= f.EventUnit(x, kDrawCast, x.foeAsks++); }
    // This part of the stream is one of several: the next begins the moment it ends.
    template <class B> void FoeStreamPart(B& x) { x.castBeat = x.hitAt; if (x.hitAt < x.castUntil - 1.0) x.actEnd = x.hitAt; }
    // He has begun it: the hold of a bolt, the length of a stream.
    template <class F, class B> void FoeCastTimes(const F& f, B& x, int i, const B* tg) {
        const auto* s = f.SpellOf(x, i); x.castSpell = -1; if (!s || !tg || s->e.nature != Prune::Nature::Offense) return; const Rules& r = f.D->rules; const float off = FoeOff(f, x, *tg);
        if (s->e.concentration) { x.castSpell = i; x.castUntil = f.now + static_cast<double>(StreamTime(r, off, 0.0f, f.EventUnit(x, kDrawStream, x.foeAsks++))); FoeStreamPart(x); return; }
        const double hold = static_cast<double>(BoltHold(r, off, F::Dist(x, *tg), FoeRadii(f, x), f.EventUnit(x, kDrawCastHold, x.foeAsks++)) / FoeEager(f, x)); x.hitAt += hold; x.actEnd += hold; }
    // The stream is over, at its end or cut: its spell waits from now.
    template <class F, class B> void FoeStreamEnd(const F& f, B& x, const B* tg) {
        const auto k = static_cast<std::size_t>(x.castSpell); const auto* s = f.SpellOf(x, x.castSpell); x.castSpell = -1; const float rest = StreamWait(f.D->rules, tg ? FoeOff(f, x, *tg) : f.StyleOf(x).off, 0.0f, f.EventUnit(x, kDrawStreamWait, x.foeAsks++));
        if (k < x.spellReady.size()) x.spellReady[k] = f.now + static_cast<double>(std::max(rest, s ? s->recovery : 0.0f) / FoeEager(f, x)); }
    // He is free again behind a part of his stream. true: the next part has begun. false: the stream is over.
    template <class F, class B> bool FoeStreamOn(F& f, B& x, B* tg) {
        const int i = x.castSpell; const auto k = static_cast<std::size_t>(i); const auto* s = f.SpellOf(x, i);
        if (s && tg && f.now - x.castBeat < 0.1 && f.now < x.castUntil - 1.0) { const float cost = f.CostOf(x, *s, k), d = F::Dist(x, *tg);
            if (cost <= x.c.mp && f.Sees(x, *tg) && (s->e.touch ? d <= f.Reach(x) : !(s->e.reach > 0.0f) || d <= s->e.reach)) { f.StartCast(x, i, *s, tg->c.id, cost, false); FoeStreamPart(x); return true; } }
        FoeStreamEnd(f, x, tg); return false; }

    // ── foeFlee ─────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
    [[nodiscard]] inline float Strength(const Rules& r, float dps, float hp, float armor, float armorBase) { return dps * hp / (1.0f - std::min(0.99f, r.armorScale * 0.01f * armor + armorBase)); }   // 0x6B66B0 (38558). hp: his health of the moment
    [[nodiscard]] inline float FleeThreshold(const Rules& r, float c) { const float k = std::clamp(c, 0.0f, 4.0f); const int i = std::min(3, static_cast<int>(k)); return FoeLerp(k - static_cast<float>(i), r.confT[i], r.confT[i + 1]); }   // 0x1D9380 (14456)
    // 0x841C90 (46956). keep: he is running and has a way.
    [[nodiscard]] inline float FleeRatio(float was, bool keep, double sinceHurt, int aggression, float own, float other) { return keep ? was : sinceHurt >= 120.0 || aggression == 3 || !(own >= 0.0f && other > 0.0f) ? 100.0f : own / other; }
    // His confidence now: the record's, and a step for each time the flee tree's Boost Confidence has run.
    template <class B> [[nodiscard]] int Confidence(const B& x) { return std::min(4, x.spec->conf + x.braver); }
    // 0x841B80 (46954): one step braver for the rest of the fight. Not the foolhardy, and not one whose threshold is 100 or more, which is the coward's.
    template <class F, class B> bool FoeBraver(const F& f, B& x) { const int c = Confidence(x); if (c >= 4 || FleeThreshold(f.D->rules, static_cast<float>(c)) >= 100.0f) return false; ++x.braver; return true; }
    [[nodiscard]] inline bool WantsFlee(const Rules& r, int confidence, float nerve, float ratio) { return FleeThreshold(r, static_cast<float>(confidence) + (confidence > 0 && confidence < 4 ? nerve : 0.0f)) > ratio; }   // 0x841DE0 (46957)
    template <class F, class B> [[nodiscard]] float Nerve(const F& f, const B& x) { return FoeLerp(f.EventUnit(x, kDrawNerve, 0), f.D->rules.confModMin, f.D->rules.confModMax); }   // once a fight, so by no count
    // 0x855E50 (47334) over what he holds (0x679560 (37531)).
    template <class F, class B> [[nodiscard]] float HeldDps(const F& f, const B& x) {
        const Rules& r = f.D->rules; const ActorSpec& a = *x.spec; const bool set = x.ctl >= 0 || x.stanceSet, magic = set ? HoldsMagic(f, x) : !a.spells.empty() && f.StyleOf(x).wMagic >= 0.9f;
        if (magic) { float best = 0.0f; for (int i = 0; const auto* s = f.SpellOf(x, i); ++i) if (s->e.nature == Prune::Nature::Offense) { const float sum = s->dmg + s->dot * s->dotDur; best = std::max(best, s->e.concentration ? sum * 0.5f : sum / (s->castSec + 1.0f)); }   // * 0.5: a stream is written down for 2 s
            if (best > 0.0f) return best; }
        const bool bow = !magic && a.ranged.Has() && (x.ctl < 0 && set ? x.rangedMode : !MeleeArmed(f, x)); const Weapon& w = bow ? a.ranged : a.melee;
        return WeaponDamage(r, a, w, false) * (w.Has() ? w.speed : 1.0f) * (bow ? r.dpsBow : r.dpsMelee); }
    template <class F, class B> [[nodiscard]] float StrengthOf(const F& f, const B& x) { return Strength(f.D->rules, HeldDps(f, x), std::max(0.0f, x.c.hp), x.spec->ar + x.armorBuff, static_cast<float>(x.spec->pieces) * f.D->rules.armorBasePiece); }
    // Asked when he is free to act; between two asks the answer stands for kFoeAskSec (World.h Brain, fleeUntil).
    template <class F, class B> [[nodiscard]] bool FoeFlees(const F& f, B& x) {
        const B* tg = f.Find(x.c.targetId); if (!tg || !F::Up(*tg)) return false;   // he ran, and his target has fallen: Brain gives him another. The flight and its ratio stand (kFoeTerms)
        if (!x.foeFled) x.fleeGo = 0.0f;   // no flight goes on from an older one
        if (f.now > x.ratioAt) { x.ratioAt = f.now + static_cast<double>(f.D->rules.ratioSec);
            const bool path = x.fleeGo > 0.0f && x.hideAt < 0.0; float own = 0.0f, other = 0.0f; const auto runs = [](const B& o) { return o.c.fleeing || o.foeFled; };
            for (const B& o : f.b) { if (!F::Up(o)) continue; if (o.Party() == x.Party()) { if (&o == &x || !runs(o)) own += StrengthOf(f, o); } else if (!runs(o) && (x.Party() || f.GroupHas(o))) other += StrengthOf(f, o); }
            x.foeRatio = FleeRatio(x.foeRatio, x.foeFled && path, f.now - x.hurtAt, x.spec->aggr, own, other); }
        x.foeFled = WantsFlee(f.D->rules, Confidence(x), Nerve(f, x), x.foeRatio); return x.foeFled; }
    inline constexpr double kFleeNoGain = 3.0;   // MODEL of a path that cannot be found: so many seconds without getting any farther from where his target stood. Not the ground he covers: a way round a corner is long and still one
    inline constexpr double kHideFirst = 1.0, kHideLook = 0.5;   // 0x88BAA0 (48560): he looks round after the first second, then twice a second
    // One step of a flight he wants (World.h Brain), the flee tree 0x88BE10 (48563): he runs until he is far enough from where his target stood, then he hides there. No way, or found where he
    // hides: a step braver, and from the top while he still wants to flee. So a cornered one turns and fights, a coward never does.
    template <class F, class B> void FoeFlight(F& f, B& x, const B& threat, float dt) {
        const B* tg = f.Find(x.c.targetId); if (!tg) return;
        const Rules& r = f.D->rules; const auto hide = [&] { x.hideAt = f.now; x.hideAsk = f.now + kHideFirst; };
        if (!(x.fleeGo > 0.0f)) {   // 0x88B4A0 (48555)
            const float d = F::Dist(x, *tg), far = f.interior ? r.fleeIn : r.fleeOut; x.fleeX = tg->c.x; x.fleeY = tg->c.y; x.fleeGo = d + far; x.fleeFar = d; x.fleeGainAt = f.now; x.fleeHeld = 0.0f; x.hideAt = -1.0; if (d > 2.0f * far) hide(); }
        if (x.hideAt < 0.0 && std::hypot(x.c.x - x.fleeX, x.c.y - x.fleeY) >= x.fleeGo) hide();
        if (x.hideAt >= 0.0) { f.Look(x, tg->c.x, tg->c.y); if (f.now < x.hideAsk) return; x.hideAsk = f.now + kHideLook;
            if (x.hurtAt > x.hideAt || F::Dist(x, *tg) - FoeRadii(f, x) < (f.Sees(x, *tg) ? r.hideSeen : r.hideBlind)) { (void)FoeBraver(f, x); x.fleeGo = 0.0f; }
            return; }
        const float x0 = x.c.x, y0 = x.c.y, ax = 2.0f * x0 - threat.c.x, ay = 2.0f * y0 - threat.c.y; f.Move(x, ax, ay, x.spec->run, true); f.Look(x, ax, ay);
        x.fleeHeld = std::hypot(x.c.x - x0, x.c.y - y0) > 1.0f ? 0.0f : x.fleeHeld + dt; if (const float away = std::hypot(x.c.x - x.fleeX, x.c.y - x.fleeY); away > x.fleeFar + 1.0f) { x.fleeFar = away; x.fleeGainAt = f.now; }
        if (x.fleeHeld >= 0.5f || f.now - x.fleeGainAt >= kFleeNoGain) { if (FoeBraver(f, x)) hide(); else x.fleeGo = 0.0f; } }

    // What the report counts of the foes' choices, whichever rule makes them (Tally::foeSw, foeOn).
    template <class F> void FoeMeter(F& f, double dt) {
        for (auto& x : f.b) { if (x.Party() || !F::Up(x) || !x.c.targetId) continue; const auto* o = f.Find(x.c.targetId); if (!o || !o->Party()) continue;
            if (x.foeWas && x.foeWas != x.c.targetId) ++f.t.foeSw; x.foeWas = x.c.targetId;
            f.t.foeOn[o == &f.b[0] ? 0 : o->ctl == 0 ? 1 : o->ctl > 0 ? 2 : 3] += dt;
            if (!x.rangedMode && !x.casterMode && F::Dist(x, *o) <= f.Reach(x)) f.t.foeNear += dt; } }
}
