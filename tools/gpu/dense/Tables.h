#pragma once
// tools/gpu/dense/Tables.h -- the tables THE DENSE DECISION reads (Dense.h), its working memory and its answer. One text for the card and the host.
//   * what stands for a whole fight is built once: a KIT = his castable book as columns, every weight that does not change (family, role, school, perks) multiplied
//     into one `base`; a PROFILE = the curves of his class resolved a consideration (Term), a binary one as two numbers; his POTIONS and FOOD
//   * what a lap writes: BoardD, one ActorD a body, and row words only where a row has something to say (WillWork, streams, actives)
// TO ADD A RULE OR A FAMILY: README.md "To add a rule or a family".
#include "iaus/kernel/KAreaCensus.h"
#include "iaus/kernel/KCatalogue.h"
#include "iaus/kernel/KDecide.h"
#include "iaus/kernel/KDisengage.h"
#include "iaus/kernel/KReach.h"
#include "iaus/kernel/KReposition.h"
#include "iaus/kernel/KTuning.h"
#include "iaus/kernel/KWorth.h"
#include <bit>
#include <cmath>

// every function of the dense text is inlined on the card: a call would hide that Work is shared memory (flat, slow access) and put the Decider into private memory
#if defined(__HIP_DEVICE_COMPILE__)
#define DN_FN MFO_HD __attribute__((always_inline))
#define DN_LAMBDA __attribute__((always_inline))
#else
#define DN_FN MFO_HD
#define DN_LAMBDA
#endif
namespace Dn {
    using namespace MFO::Iaus;
    using u32 = std::uint32_t; using u16 = std::uint16_t; using u8 = std::uint8_t; using i32 = std::int32_t; using F = Family; using C = Cons;
#if defined(DN_PORT)   // a test: the bit-exact double-precision pow and exp of KCore.h, the sim's own
    DN_FN inline float Exp2(float x) { return ::K::Exp(x * 0.693147180559945f); }
    DN_FN inline float Log2(float x) { return __builtin_amdgcn_logf(x); }
    DN_FN inline float Root(float x) { return __builtin_amdgcn_sqrtf(x); }
#elif defined(__HIP_DEVICE_COMPILE__)
    DN_FN inline float Exp2(float x) { return __builtin_amdgcn_exp2f(x); }
    DN_FN inline float Log2(float x) { return __builtin_amdgcn_logf(x); }
    DN_FN inline float Root(float x) { return __builtin_amdgcn_sqrtf(x); }
#elif defined(__HIPCC__)
    DN_FN inline float Exp2(float x) { return __builtin_exp2f(x); }
    DN_FN inline float Log2(float x) { return __builtin_log2f(x); }
    DN_FN inline float Root(float x) { return __builtin_sqrtf(x); }
#else
    // the host's: a bit trick and a short polynomial, about 1e-7 relative (glibc's calls cost four times as much and stop the compiler from vectorising)
    // clamped on BOTH sides: past 128 it is infinite, as the card's own (without the upper clamp the exponent wraps: a curve far beyond its middle read 1 for 0)
    inline float Exp2(float x) {
        x = x < -126.0f ? -126.0f : x > 128.0f ? 128.0f : x; const float f = x + 12582912.0f; const i32 n = std::bit_cast<i32>(f) - 0x4B400000; const float r = x - static_cast<float>(n);   // r in [-0.5, 0.5]
        const float p = 1.0f + r * (0.693147180f + r * (0.240226507f + r * (0.0555041087f + r * (0.00961812911f + r * (0.00133335581f + r * 0.000154353139f))))); return std::bit_cast<float>(std::bit_cast<i32>(p) + (n << 23)); }
    inline float Log2(float x) {
        const i32 i = std::bit_cast<i32>(x) - 0x3F3504F3, e = i >> 23; const float m = std::bit_cast<float>((i & 0x7FFFFF) + 0x3F3504F3), t = (m - 1.0f) / (m + 1.0f), q = t * t;
        return static_cast<float>(e) + t * (2.88539008f + q * (0.961800545f + q * (0.576584342f + q * 0.434259751f))); }
    inline float Root(float x) { return std::sqrt(x); }
#endif
    // 1 - 2^x for x <= 0. Near 0 the power is near 1 and the difference would keep only the last units of it (a heal at 0.987 of his health: 3 parts in a million), so there it is
    // the series without its 1: the dense value is then the true one, and what is left between the two texts is the reference's own rounding
    DN_FN inline float Less2(float x) { return x < -0.5f ? 1.0f - Exp2(x) : -x * (0.693147180f + x * (0.240226507f + x * (0.0555041087f + x * (0.00961812911f + x * (0.00133335581f + x * 0.000154353139f))))); }
    DN_FN inline float Mx(float a, float b) { return a > b ? a : b; }
    DN_FN inline float Mn(float a, float b) { return a < b ? a : b; }
    DN_FN inline int IMax(int a, int b) { return a > b ? a : b; }
    DN_FN inline float C01(float x) { return Mn(Mx(x, 0.0f), 1.0f); }

    // ── a consideration under one profile ── its curve and its weight. e0 / e1 = the curve at 0 and 1, s0 / s1 = the same to the power of the weight
    struct Term { float a, b, floor, zA, zB, w; i32 kind; float e0, e1, s0, s1; i32 np; float px[6], py[6]; };
    // every set row of KCatalogue.h has its own terms, two families that share a set (stamina and magicka) too: a profile may part their curves
    struct TermRows { int at[Kernel::kSetRows + 1]; };
    consteval TermRows MakeTermRows() { TermRows t{}; for (int r = 0; r < Kernel::kSetRows; ++r) t.at[r + 1] = t.at[r] + Kernel::kSetTable.rows[r].count; return t; }
    inline constexpr TermRows kTermRows = MakeTermRows();
    inline constexpr int kTerms = kTermRows.at[Kernel::kSetRows];
    consteval int At(F f, C c, F of) { const int row = Kernel::SetRow(f, of); const Kernel::SetRange r = Kernel::kSetTable.rows[row]; for (int i = 0; i < r.count; ++i) if (Kernel::kSetTable.uses[r.first + i].cons == c) return kTermRows.at[row] + i; return -1; }
    struct ProfT { float fam[kFamilies]; float role[kRoleTags]; Term t[kTerms]; };   // fam = action weight x class weight

    // ── the kit ── its rows by GROUP; within a group in book order
    enum Grp : int { gOff = 0, gCtl, gHeal, gBuff, gSum, gWard, gScOff, gScCtl, gScHeal, gScBuff, gN };
    enum RowBit : u32 { kConc = 1, kTouch = 2, kSelf = 4, kTwo = 8, kUndead = 16, kSilent = 32, kMeas = 64, kHostile = 128, kMeleeB = 256, kLight = 512, kRoad = 1024, kPoison = 2048, kWall = 1 << 15, kWide = 1 << 16 };   // bits 12-14: the element (0 none, 1..6 = av 40..45). kWide: a wall or a hazard, the wide bystander margin
    struct RowsV { const u32 *form, *bits; const float *base, *reach, *area, *foeU, *cost, *dmg, *heal, *ctl, *cap, *fw, *perk, *school; const u16 *byCost, *book; };   // byCost: the offense and control rows, cheapest first. book: the row's place in the book's order (the order candidates are made in).
                                                                                                                                 // base = fw (action x family x role weight) x school x perk; the three apart, for a score to the bit (Dense.h LightX, FarX)
    struct Kit { i32 row0, at[gN + 1]; i32 nCost; float bestDmg, bestHeal; i32 farRow; u32 anyArea, anyUnmeas, anyCap, anyLight; };
    // a buff potion he can drink, in the order they are offered. use: when it is useful (PotUse)
    enum PotUse : u32 { uAlways = 0, uWeapon, uBlade, uBow, uSneak };
    enum PotBit : u32 { pActive = 1 << 8, pOpen = 1 << 9 };   // bits 0-4 the BuffKind, 5-7 the PotUse, 10-12 the restore mask
    struct PotRow { u32 form, bits, kinds; i32 count; float value; };
    struct FoodD { i32 count[3]; u32 form[3], kinds[3], restores[3]; float value[3], mag[3]; };
    struct LightRow { i32 slot; u32 form; };   // a light that may be ended (Light::WantsLightEnded, MayEnd, InParty), in Decasts' order
    struct AreaRow { float x, y, z, r; };      // a bystander that counts

    enum ActorBit : u32 { aPlayer = 1, aDowned = 2, aPar = 4, aFlee = 8, aBlocking = 16, aCaster = 32, aRanged = 64, aMagic = 128, aUndead = 256, aTaunted = 512, aTauntMe = 1024, aNoMelee = 2048, aWaived = 4096, aNoAppr = 8192,
                          aHealed = 1 << 14, aSwing = 1 << 15, aOnMe = 1 << 16, aOnPlayer = 1 << 17, aOnAlly = 1 << 18, aDark = 1 << 19, aHealer = 1 << 28, aCasting = 1 << 29, aUnholy = 1 << 30 };   // bits 20-21 sight, 22-23 the engine's sight, 24-25 detects me, 26-27 the light rank
    struct ActorD { float x, y, z, dist, hp, hpMax, level, dps, armor, loss, maxHit, light, res[6], occl, occlE, radius, height; u32 bits, id; i32 tgt, inAv; float mres; u32 pad; };   // res: av 40..45 of the resist list; mres: Combatant::magicResist, the primary magic resist (the kernel reads two numbers for av 44). tgt: the slot he targets, -1 none of the party. 112 bytes
    enum BoardBit : u32 { bSneak = 1, bHide = 2, bHandL = 4, bHandR = 8, bStep = 16, bBackOff = 32, bConceal = 64, bBlockRoad = 128, bMeleeOnly = 256, bTauntOk = 512, bGuard = 1024, bFlee = 2048, bPower = 4096, bDiseng = 8192, bBlock = 1 << 14, bSneakCls = 1 << 15,
                          bCasterLine = 1 << 16, bOnClass = 1 << 17, bMastered = 1 << 18, bDamage = 1 << 19, bPressed = 1 << 20, bMortal = 1 << 21, bTouchSpent = 1 << 22, bNoSpells = 1 << 23, bBook = 1 << 24, bMoveAsk = 1 << 25, bRefuse = 1u << 31 };   // bits 26-28: drawn
    enum BoardBit2 : u32 { cGround = 1, cBash = 2, cRegroup = 4, cScroll = 8, cHoldPrev = 16, cBlind = 32, cAmmo = 64, cStaffOk = 128, cKitMelee = 256, cOtherOff = 512, cHardBlock = 1024, cHardDis = 2048, cHardBack = 4096, cHardStep = 8192, cHardGround = 1 << 14, cWindow = 1 << 15 };   // bits 16-19: he owns melee / bow / staff / silver, 20-23: his class lets him draw it, 24-26: the posture he last chose
    struct BoardD {
        u32 bits, bits2; i32 kit, prof, actor0, nAlly, nFoe, rank;
        i32 rowMask, rowNo, rowFx, rowYes, pair0, pot0, nPot, food, light0, nLight, area0, nArea, soft0, nSoft;   // rowMask, rowNo, rowFx, rowYes: this board's row words (a kit's length each), -1 = all zero. pair0: where its row's pair words go
        float mp, mpMax, sp, spMax, meleeReach, weaponEdge, comboEdge, chaseCap, combatSec, tauntReach, drinkLine, gold, leftShare, perkMelee, perkBow;   // perk < 0 = not read
        i32 potion[3]; float potionValue[3]; i32 curTgt, playerTgt; u32 recent[4]; u32 runId, runForm, spotId, spotForm, epoch; u32 hardPower, hardTaunt, hardBash, hardRegroup; i32 eq0, eq1, chosen; std::uint64_t seed; };
    struct SoftRow { i32 row; i32 slot; float since; };   // a cast fired lately on somebody
    // WHO CAN STAND ON A BOARD. A foe is a bit of one u32 (rowNo, rowFx, rowYes, the hard cooldowns), a member one of kMem bits. The most a fight of the generated set can hold is 25 foes (10
    // summoners, what each calls and half as many more: ModeGen.h GenSpec, ModeSet.h) and 4 allies (the player and three mates). TO WIDEN: allies: kMem and the fields of MaskBit; foes past 32: the words
    inline constexpr int kFoes = 32, kAllies = 4, kMem = 1 + kAllies, kTop = static_cast<int>(Prune::kTopFoes);   // kTop: the foes the generator looks at
    enum MaskBit : u32 { mActive = 0, mRoad = kMem, mStream = 2 * kMem, mSummon = 3 * kMem, mStock = 16 };   // the row word of the party: a bit a member a field, the live summon, a scroll's count. The words of the foes, a bit a foe: rowNo = WillWork refused, rowFx = its live effects replace the spell's, rowYes = WillWork said yes (a level-capped row)
    static_assert(mSummon < mStock);
    struct Tune {   // every scalar the decision reads
        WorthTable worth; Sharpness sharp[5]; float focus[5]; float emHigh, emLow, castSec, chanSec, redraw, unmeas, waivedX, occlHold, softSec, bowRange, offBase, offLift, offCap, noHealRetreat, noHealDrink, hitsDiv, blockBase, dySelf, dyAlly, dyHits, kite, momentum, preempt, floor, tieEps, strictAt, spotMom, yield, postMom, postDist; i32 strict, maxTries, maxCand; };
    struct DTab { RowsV r; const Kit* kits; const ProfT* prof; const BoardD* boards; const ActorD* actors; const u32 *rowMask, *rowNo, *rowFx, *rowYes; const SoftRow* soft; const PotRow* pots; const FoodD* foods; const LightRow* lights; const AreaRow* area; const Tune* tune; u16* pairs; };
    // ── the answer ── an id: family << 24 | slot << 16 | row (the kit's row, the potion's place, 1 = food), 0xFFFFFFFF none
    inline constexpr u32 kNone = 0xFFFFFFFFu, kRun = 1u << 31, kSpot = 1u << 30, kGone = 1u << 29, kIdMask = (1u << 29) - 1u;
    enum BadBit : u32 { xShort = 2, xRefused = 4, xRows = 8, xNonCast = 16, xFar = 32 };
    enum OutFlag : u32 { oHold = 1, oOverCap = 2, oFire = 4, oCap = 8, oNew = 16 };   // his spells hold the posture, more were made than are read, the pair words carry fire lines / level-cap questions, a new decision
    struct MoveOut { u32 id; float score; };   // id | kGone = a heal he has to walk for
    struct Out { u32 verdict, id; float score; u32 bad, n, order[6], made, flags; i32 posture; float postureScore; u32 ask[6], nMove; MoveOut move[3]; float bestHeal; u8 top[8]; };   // made: how many candidates the generator makes (exact only over the cap). posture: a PostureKind, 0 none. top: the slots of the foes he looks at, 0xFF none. pair words, a bit a place in top: bits 0-4 a friend stands in the line, bits 8-12 to ask WillWork about

    // ── the working memory of one board ──
    // what one board can fill, each refused by name past it (BadBit). Measured on the 16,384 boards of the largest books recorded (468 made) under the cap of 2048 (KTypes.h) and an act floor of 0.1, the lowest the
    // search offers, shipped and under 56 random tunings: at most 396 rows over the floor and 57 in the short list, one board of 917,504 past 64 there
    inline constexpr int kList = 640, kShort = 96, kCapRows = 768, kFarMax = 96;
    // TWO SIZES ON THE CARD: how many boards it works on at once hangs on the size of Work, and the full lists cost every board a quarter more. So a board runs with the small lists first, and the few
    // that overflow them once more with the full ones (decide_dev.hip RunDecide). The answer is the same: a list that is long enough has no other effect. The host has the full ones only
    inline constexpr int kListS = 128, kShortS = 40;
    inline constexpr u32 kRoomBits = xShort | xNonCast;   // the refusals a larger Work can lift
    struct TgtW { float dist, hp, hpPct, thrO, thrC, thrS, losO, losC, losS, onPl, plT, cur, onPlS, plTS, curS, bCast, bCastC, bCastS, focus, fMag, fPoi, minAlly, by, byLine, byLineR; float fe[7], re[7]; u32 bits; i32 slot; float best, bestRaw; };   // s-values: < 0 = the consideration is off
    struct MemW { float need, needS, urg, claim, los, losS, boost, boostS, focus, dist, missing, inMelee, hp, urgX, best, bestAny; u32 bits, hold, fast, fastAny, reached, dying; i32 tier; };
    template <int L, int S_> struct WorkT {
        static constexpr int kL = L, kS = S_;
        TgtW t[kTop]; MemW m[kMem]; float score[L]; u32 id[L];
        i32 top[kTop]; u8 rnk[kFoes];   // rnk: a foe's place by relevance
        i32 n, nTop, bad, lights, made, total, limBook, limLeft, nOC, capped, nFar, nRun; float cut, ask, bestHeal, bestOff, under;
        float selfHp, selfTtl, threatTtl, threatOnMe, playerTtl, pressure, emergency, castsWanted, minAllySelf, bySelf, handLost, nearHas; u32 closeRef, hold, strike, quiet, anyReach, party, flags;
        union {
            struct { float rs[S_], eff[S_], cost[S_], key[S_]; u32 rid[S_], form[S_], tid[S_], fl[S_]; i32 pos[S_], ord[S_], cl[S_]; };   // the short list
            float rel[kFoes];                                       // before it: a foe's relevance (Facts)
            u8 cnt[kCapRows];                                       // then: candidates a row (the cap)
            float d[kTop][kFoes];                                   // then: from each foe he looks at to every foe (the areas)
            struct { float fs[kFarMax]; u32 fid[kFarMax]; };         // before it: the heals he would have to walk for
        };
        float top6[6]; i32 have[6]; float farS[kMem]; u32 farId[kMem]; i32 ns; u32 farRow[kAllies]; float farOut[kAllies];
    };
    using Work = WorkT<kList, kShort>; using WorkS = WorkT<kListS, kShortS>;

    // ── curves ──
    // X = TO THE BIT: the kernel's own pow and exp (K::) and nothing else, in its own order. The kernel orders two kinds of row by an EXACT compare of their scores, the lights among themselves and the
    // heals he would have to walk for, so those two are worked out this way (Dense.h LightX, FarX) and every other score with the fast ones: they are only compared inside tieEps
    template <bool X = false> DN_FN inline float E(const Term& c, float x) {   // KScore.h Eval
        if (!(x <= c.zA) || !(x >= c.zB)) return 0.0f;
        float y = 0.0f;
        switch (c.kind) {
        case 0: y = c.a * x + c.b; break;
        case 1: { const float u = C01(x); if constexpr (X) y = K::Pow(u, c.a); else y = u > 0.0f ? Exp2(c.a * Log2(u)) : (c.a == 0.0f ? 1.0f : 0.0f); break; }
        case 2: if constexpr (X) y = 1.0f / (1.0f + K::Exp(-c.a * (x - c.b))); else y = 1.0f / (1.0f + Exp2(-c.a * 1.44269504f * (x - c.b))); break;
        case 3: { const float u = C01(x); if constexpr (X) y = 1.0f - K::Pow(u, c.a); else y = u > 0.0f ? Less2(c.a * Log2(u)) : (c.a == 0.0f ? 0.0f : 1.0f); break; }
        case 4: y = x >= 0.5f ? c.b : c.a; break;
        case 5: { const int last = c.np - 1; if (last < 0) break; if (x <= c.px[0]) { y = c.py[0]; break; } if (x >= c.px[last]) { y = c.py[last]; break; }
            int i = 1; while (i < last && x > c.px[i]) ++i; const float x0 = c.px[i - 1], sp = c.px[i] - x0, y0 = c.py[i - 1]; y = y0 + (sp > 0.0f ? (x - x0) / sp : 1.0f) * (c.py[i] - y0); break; }
        }
        return Mx(y, c.floor);
    }
    template <bool X = false> DN_FN inline float PowW(float y, float w) { y = Mn(y, 1.0f); if (!(y > 0.0f)) return 0.0f; if (w == 1.0f) return y; if constexpr (X) return K::Pow(y, w); else return Exp2(w * Log2(y)); }
    template <bool X = false> DN_FN inline float S(const Term& c, float x) { return PowW<X>(E<X>(c, x), c.w); }   // a shape consideration's s, 0 = veto
    DN_FN inline float Sb(const Term& c, bool v) { return v ? c.s1 : c.s0; }
    DN_FN inline float Eb(const Term& c, bool v) { return v ? c.e1 : c.e0; }
    // section 4.2 over the considerations that are on (s >= 0): the count first, then the product
    // the same operations in the same order as KScore.h Score, and the callers give the factors in the set's order (KCatalogue.h): two rows whose factors are equal must get equal
    // products here too. What the kernel orders by an exact compare (lights, heals to walk for) does not come from here but from Dense.h ProdX
    template <class... A> DN_FN inline float Prod(A... s) { const float n = (... + (s >= 0.0f ? 1.0f : 0.0f)), mod = n > 0.0f ? 1.0f - 1.0f / n : 0.0f; return (... * (s >= 0.0f ? s + (1.0f - s) * mod * s : 1.0f)); }

    DN_FN inline float Dist(const ActorD& a, const ActorD& b) { const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z; return Root(x * x + y * y + z * z); }
    DN_FN inline float DpsOn(const ActorD& f, const ActorD& a) { return f.dps * ((f.bits & aMagic) ? 1.0f : 1.0f - C01(a.armor)); }
    DN_FN inline u32 Sight3(const ActorD& a, bool own) { return (a.bits >> (own ? 20 : 22)) & 3u; }
    DN_FN inline bool Close(const ActorD& f) { return !(f.bits & (aRanged | aCaster | aMagic)); }
    DN_FN inline float LineDist(const ActorD& p, const ActorD& a, const ActorD& b) {   // Estimate::SegmentDist
        const float bx = b.x - a.x, by = b.y - a.y, bz = b.z - a.z, px = p.x - a.x, py = p.y - a.y, pz = p.z - a.z, l2 = bx * bx + by * by + bz * bz; if (l2 <= 1.0f) return Root(px * px + py * py + pz * pz);
        const float t = (px * bx + py * by + pz * bz) / l2; if (!(t >= 0.0f && t <= 1.0f)) return 1.0e30f; const float x = px - bx * t, y = py - by * t, z = pz - bz * t; return Root(x * x + y * y + z * z); }
    DN_FN inline u32 Id(F f, int slot, int row) { return static_cast<u32>(f) << 24 | static_cast<u32>(slot) << 16 | static_cast<u32>(row); }
    DN_FN inline float Ttl(float hp, float in) { return in > 0.0f ? hp / in : kInf; }

}
