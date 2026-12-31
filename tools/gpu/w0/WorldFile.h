#pragma once
// tools/gpu/w0/WorldFile.h -- the fight starts and places the sim records (iaus_sim/GpuRec.h) and W0 plays (world_*.{cpp,hip}). Plain rows, no pointers.
#include <cstdint>

namespace W0 {
    enum SpecFlag : std::uint32_t { kParty = 1, kPlayer = 2, kLargeBody = 4, kShield = 8, kTwoHand = 16, kHasMelee = 32, kHasBow = 64, kCaster = 128, kBowFirst = 256, kNoStagger = 512, kHasStyle = 1024, kFollower = 2048, kMassy = 4096 };
    enum SpellNature : std::int32_t { kOffense = 0, kHeal = 1 };
    enum SpellFlag : std::uint32_t { kTouch = 1, kConc = 2, kHealOther = 4, kSpellStagger = 8, kPar = 16, kFear = 32 };
    // One spell a fighter's own combat AI may cast (offense and heals: BrainCast reads no other).
    // cost = what his AI compares his magicka with, charge = what the cast takes (World.h EngineGate / ChargeOf; the same number for anyone but a follower). Both for the
    // whole cast: a stream is played as its 2 s at once.
    struct SpellR { std::int32_t nature = 0; std::uint32_t flags = 0; float cost = 0, charge = 0, castSec = 0, recovery = 0, reach = 0, area = 0, dmg = 0, dot = 0, dotDur = 0, heal = 0, hot = 0, hotDur = 0, ctrlDur = 0, ctrlMaxLevel = 0; std::int32_t resist = -1; };   // resist 0 fire 1 frost 2 shock 3 poison
    // One fighter's numbers, every derived one computed by the sim's own functions (WeaponDamage, Reach, PowerStamina, PoiseDamage).
    struct SpecR {
        std::uint32_t flags = 0; std::int32_t level = 1, conf = 2, spell0 = 0, spells = 0;
        float hpMax = 100, mpMax = 50, spMax = 100, hpTick = 0, mpTick = 0, spTick = 0;      // regeneration a tick
        float hit = 0, hitPower = 0, hitBow = 0, powCost = 0, swingSec = 1, powerSec = 1, drawSec = 1, reach = 200, run = 370, radius = 30, mass = 1;
        float armor = 0, pieces = 0, blockFrac = 0, resist[5] = {};                          // fire frost shock poison magic
        float poiseMax = 0, poiseHit = 0, poisePower = 0, poiseBow = 0, poiseBash = 0;       // the blow's poise damage before the target's armor
        float off = 1, def = 1, bash = 1, powStag = 1, powBlock = 1, fallback = 0.2f, avoid = 0.2f;
    };
    struct RulesR { float armorScale = 0, armorMax = 0, armorPiece = 0, toPC = 1, byPC = 1, blockPow = 0.5f, bleedout = 0.15f, delayHp = 0.5f, delayMp = 0.5f, delaySp = 0.5f, rangedMin = 256, rangedDist = 1024, maxResistPC = 85, poiseRegen = 0, poiseToPC = 1, poiseToNPC = 1; std::int32_t poise = 0;
                    float staBlockBase = 0, staBlockDmg = 0, staBlockStagger = 0, staBash = 20, immuneNpc = 0, immunePc = 0; std::int32_t guardBreak = 0; };   // what a blocked hit and a bash cost, the bar on a new stagger: recorded, W0 does not play them yet (MFO-B1111)
    struct BodyR { std::int32_t spec = 0; float x = 0, y = 0, z = 0; std::int32_t tri = -1; float dmgScale = 1; std::int32_t potions = 0; };
    struct FightR { std::int32_t place = 0, body0 = 0, bodies = 0; };
    // The place's rows follow it in the file: verts, tris, doors, walls, weak, walk, triStart, triItems, wallStart, wallItems, solids.nodes, solids.rows (kernel/KEnv.h's own types).
    // The last two are there only when the recorded run had the real shapes and looked at them (SightTuning::solids): then the card looks at them too.
    struct PlaceR { std::int32_t n[12] = {}; float x0 = 0, y0 = 0, cell = 0; std::int32_t nx = 0, ny = 0, interior = 0, crossCap = 0; };
    struct WorldHead { char magic[8] = { 'W', '0', 'W', 'O', 'R', 'L', 'D', '4' }; std::int32_t specs = 0, spells = 0, bodies = 0, fights = 0, places = 0; RulesR rules; };
}
