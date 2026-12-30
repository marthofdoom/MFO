#pragma once
#include <cmath>
#include <cstdint>

// THE PURE ARITHMETIC (no engine, no PCH): tools/iaus_harness and tools/iaus_sim include this header with MFO_COSTPARITY_PURE_ONLY.
namespace MFO::CostParity {

    struct Curve { float base = 0, scale = 1, mult = 1; };
    // The engine's skill cost curve, as disassembled (AE 1.6.1170 id 26505 @0x41AA40):
    //   (1 - powf(Base * skill, Scale)) * Mult      applied to the cost, NO clamp (the engine clamps the final cost at 0)
    // The skill is the school's actor value truncated to an int and floored at 0 (0x14FF30 / 0x14C2xx: cvttss2si, cmovg).
    [[nodiscard]] inline float Factor(const Curve& c, int a_skill) {
        return (1.0f - std::pow(c.base * static_cast<float>(a_skill < 0 ? 0 : a_skill), c.scale)) * c.mult;
    }

    // So a full pool is never missed by a fraction of a point (regen stops at the maximum; the gates test cost > pool).
    inline constexpr float kFullPoolSlack = 0.5f;

    // The engine cost times the measured P / E ratio; the ratio is never applied below 1.
    [[nodiscard]] constexpr float RatioPrice(float a_engine, float a_ratio) {
        return a_ratio > 1.0f ? a_engine * a_ratio : a_engine;
    }

    // THE CAP. The charge is clamped to the pool, so a price above the engine cost is judged no higher than his FULL pool: a
    // spell that costs more than he can ever hold is cast when he is full instead of never. An engine cost above the full pool
    // comes back as it is (refused, as ever). price <= engine (parity off / not applying) and an unreadable pool: unchanged.
    [[nodiscard]] constexpr float CapToPool(float a_engine, float a_price, float a_full) {
        if (!(a_price > a_engine) || !(a_full > 0.0f)) return a_price;
        const float cap = a_full - kFullPoolSlack;
        if (!(a_price > cap)) return a_price;
        return a_engine > cap ? a_engine : cap;
    }

    // THE DIRECT ROAD'S SHARE (MFO-B1192; marth: no cast without the full price, so the TOTAL is P). A concentration channel the
    // direct cast left on the follower's instant caster takes the engine cost E a second by itself: MFO owes only the difference.
    // No live channel (fire and forget, broken, another spell) = the engine takes nothing: MFO owes P in full.
    [[nodiscard]] constexpr float OwedRate(float a_price, float a_engine, bool a_engineChannel) {
        if (!a_engineChannel) return a_price;
        return a_price > a_engine ? a_price - a_engine : 0.0f;
    }

    // WHAT A STREAM'S END TAKES: the rate still owed x the seconds run past the last paid beat, plus a_share (what that beat
    // left to the engine) x the part of the prepaid first second that never ran. The first second then still totals P.
    [[nodiscard]] constexpr float SettleTake(float a_owed, float a_sec, float a_share, float a_unusedSec) {
        return a_owed * a_sec + a_share * a_unusedSec;
    }

    // ONE ENGINE CHANNEL, ONE STREAM. a_current = the form on the instant caster; a stream owns that channel only when it is the
    // form the stream really casts: its delivery proxy when it has one (a_proxy != 0), else the spell itself. A self stream and a
    // proxy stream of the same spell never both take the engine's share.
    [[nodiscard]] constexpr bool ChannelIs(std::uint32_t a_current, std::uint32_t a_spell, std::uint32_t a_proxy) {
        return a_current == (a_proxy ? a_proxy : a_spell);
    }

    // THE AUTO FAN'S ONE SHARE (main thread, one per fan). Offered to each target as it reaches its deduct, so a target the main
    // thread refuses never holds it; gone once a charge really found the channel.
    struct FanShare {
        bool taken = false;
        [[nodiscard]] constexpr bool Offer() const { return !taken; }
        constexpr void Charged(float a_engineTaken) { if (a_engineTaken > 0.0f) taken = true; }
    };
}

#ifndef MFO_COSTPARITY_PURE_ONLY
#include "PCH.h"

// FOLLOWER SPELL COST PARITY (ClickUp 1dfcuabcr0c; marth 2026-11-09: "if we know the real cost just charge that, then follower
// reductions").
//
// The engine's skill cost curve (id 26505, called from SpellItem::AdjustCost and, for an autocalc spell, per effect) has a
// PLAYER branch and an NPC branch with separate GMSTs; on some lists the NPC curve is the cheaper one, so a follower pays less
// than the player would. ParityCost(follower, spell) is what the PLAYER'S curve would have charged, at the FOLLOWER's own
// skill in the spell's school, then through the follower's OWN kModSpellCost perks (the engine's entry point 0x26, which runs
// AFTER the curve):
//     P = perk( playerFactor(skill) * base )        engine E = perk( npcFactor(skill) * base )
// MFO never needs `base`: the entry point is probed twice to get its affine form perk(v) = a*v + b, so
//     P = a * (x * pf / nf) + b   with   x = (E - b) / a      (x = the NPC-curved, pre-perk cost).
// PICKS AND GATES judge the same P, never the engine cost: Price() on the main thread, GateCost() anywhere else; the gates and
// the IAUS book cap it at his full pool (CappedCost). The charge itself is never capped here (the deducts clamp to the pool).
// DIRECT road: the deduct sites charge DirectOwed() = P, less what a live engine concentration channel already takes; the
// fire-and-forget-only sites (cast/Summon, cast/CastOn legacy-force, logistics/Service) charge Cost() = P.
// ANIMATED road: the engine has already charged E;
// OnObservedCast tops up P - E (a concentration spell per second, Tick). Never below 0 magicka. Only for a follower MFO manages.
// THREADING: Cost() runs on whatever thread its (main-thread posted) deduct site runs on. OnObservedCast and Tick do worker bookkeeping
// only; their Compute (CalculateMagickaCost + HandleEntryPoint) and magicka write are MainThread::Post'ed.

namespace MFO::CostParity {

    // kDataLoaded, MAIN thread, after Config::Read. Reads the six cost GMSTs, logs both curves and the NPC/player ratio at
    // skill 0/25/50/75/100.
    void StartupCheck();

    // True when the INI is on and the six GMSTs were read.
    bool Active();

    // What the direct-road deduct sites charge for one second (or one cast) of `a_spell` by `a_caster`: P when parity applies to
    // this follower and spell, else exactly the engine cost. Records that MFO billed this (caster, spell) itself, so the
    // animated top-up does not bill the same cast again.
    float Cost(RE::Actor* a_caster, RE::SpellItem* a_spell);

    // What one DirectOwed found, for the caller's log line: the price P, the E the engine's live channel takes (0 = no channel)
    // and what MFO owes, all per second (per cast for fire and forget).
    struct DirectRate {
        float price = 0.0f, engine = 0.0f, owed = 0.0f;
#ifdef MFO_DEV_SELFTEST
        std::uint32_t devMark = 0;   // the last DevEvent before this charge (DevNoteSpent)
#endif
    };

    // MAIN THREAD. The rate a direct deduct site takes: OwedRate over Cost() (so it stamps the direct bill like Cost). The
    // engine channel = a_engineShare, and the follower's instant caster is casting a concentration spell that is the form this
    // stream casts (ChannelIs: a_proxy, the delivery-flipped copy of a_spell, when the stream has one; 0 = a_spell itself); E is
    // the cost of that channelled form.
    float DirectOwed(RE::Actor* a_caster, RE::SpellItem* a_spell, RE::FormID a_proxy, bool a_engineShare, DirectRate* a_out = nullptr);

    // MAIN THREAD. The share a direct stream's last beat left to the engine (P less what MFO owed; 0 = no live channel), one entry
    // per caster, for the settle that ends the stream. TakeShare reads and drops it; another spell's entry reads 0 and stays.
    void  NoteShare(RE::FormID a_caster, RE::FormID a_spell, float a_share);
    float TakeShare(RE::FormID a_caster, RE::FormID a_spell);

    // MAIN THREAD ONLY (Compute runs the perk entry point). What Cost() would charge, with no side effect: no direct-bill
    // stamp (a pick must never swallow an animated top-up), no log line. Parity off / not applying = the engine cost.
    float Price(RE::Actor* a_caster, RE::SpellItem* a_spell);

    // ANY THREAD. What an affordability gate compares the pool with: the engine cost (the read the gates always made) times
    // the P / E ratio the main thread last measured for this (caster, spell) in Price / Cost / a top-up, capped by CappedCost.
    // No entry yet, or parity off = the engine cost. A missing or old entry posts one main-thread re-measure (throttled).
    float GateCost(RE::Actor* a_caster, RE::SpellItem* a_spell);

    // ANY THREAD. CapToPool against his FULL magicka less the fMagickaReserve share (permanent + the temporary modifier, the pair
    // the gates' reserve floor reads). Reads nothing when a_price <= a_engine.
    float CappedCost(RE::Actor* a_caster, float a_engine, float a_price);

    // WORKER, inside the SpellSink task's PumpTickGate: the engine's AI-fired road just cast `a_spellID` for `a_casterID`. Posts a
    // main-thread top-up of P - E (fire-and-forget) or opens a per-second channel (concentration). Skips an MFO-billed direct cast.
    // a_logAs: the spell a fire-and-forget bill is NAMED under (a claim's copy is billed as cast and logged as its source); 0 = itself.
    void OnObservedCast(RE::FormID a_casterID, RE::FormID a_spellID, RE::FormID a_logAs = 0);

    // WORKER (the follower sweep): once per call posts one main-thread job that bills the per-second delta of every open animated
    // channel for the elapsed time (capped, none while the game is paused) and closes the ended ones.
    void Tick();

    // Forget all per-session memory (kPreLoadGame / revert, via Followers::ClearTransientState).
    void Reset();

#ifdef MFO_DEV_SELFTEST
    // DEV BUILDS ONLY (native/selftest/TestsDrive.cpp, costparity.* tests): the last billing events this module made, the
    // log-equivalent internal counter the self-test judges by. A COPY under the leaf lock, ANY thread; newest last.
    enum class DevRoad : std::uint8_t { Direct, AnimatedOnce, AnimatedSlice };
    struct DevEvent {
        std::uint32_t seq = 0;
        double        atMs = 0.0;       // steady clock, ms
        RE::FormID    caster = 0, spell = 0;
        DevRoad       road = DevRoad::Direct;
        bool          applies = false;  // parity applied (P > E); false = the engine cost stood, nothing was added
        float         parity = 0.0f, engine = 0.0f, spent = 0.0f, sec = 0.0f;
        const char*   release = nullptr;   // a settle's release reason (a string literal); null = a beat
    };
    std::vector<DevEvent> DevEvents();
    // Writes what a direct deduct site REALLY took, and the seconds it billed, into that charge's Direct event.
    void DevNoteSpent(RE::FormID a_caster, RE::FormID a_spell, const DirectRate& a_rate, float a_spent, float a_sec,
                      const char* a_release = nullptr);
#endif
}
#endif   // MFO_COSTPARITY_PURE_ONLY
