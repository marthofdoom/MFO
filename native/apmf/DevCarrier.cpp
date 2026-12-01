// DEV BUILDS ONLY. M-C0, the carrier driver (Harbinger ABI v50, kCastFlag_CarrierRow; plan _agentlogs/mfo/hc1-plan.md section 9 step 3).
// A self-test (native/selftest/TestsCarrier.cpp) names a (follower, spell) whose cast claims should carry the carrier bit; the ONE
// request builder (Bridge.cpp BuildCastRequestLocked) asks DevCarrierWish and writes the bit, and the claim's identity carries it, so a
// change of the wish re-files the claim. Nothing here decides WHICH spell is carried in a real game: that is M-C1's chooser. A release
// build compiles none of this (CMake adds this file only with MFO_DEV_SELFTEST).
// THREADS: any. g_devMx is a LEAF lock (no engine call, no logging and no other lock under it); callers may hold the bridge's g_mx.
#ifdef MFO_DEV_SELFTEST
#include "APMFBridge.h"
#include "APMFBridge_internal.h"
#include "APMF_API.h"

#include <map>
#include <mutex>
#include <set>
#include <utility>

#include <spdlog/spdlog.h>

namespace MFO::APMFBridge {

    namespace {
        // Harbinger's first ABI that serves the bit (APMF_API.h "ABI v50: CARRIER ROW"). The literal is that fact.
        constexpr std::uint32_t kCarrierAbi = 50;
        using Key = std::pair<RE::FormID, RE::FormID>;   // (follower, spell)
        std::mutex                     g_devMx;           // leaf
        std::set<Key>                  g_wish;
        std::map<Key, DevCarrierStats> g_stats;
    }

    const char* DevCarrierUnservedWhy() {
        const auto abi = AbiVersion();
        if (abi == 0) return "Harbinger (APMF.dll) is absent";
        if (abi < kCarrierAbi) return "Harbinger is older than ABI 50 (an APMF under v50 ignores kCastFlag_CarrierRow)";
        const auto seats = CastSeatCoverage();
        if (!(seats & APMF_API::kCastSeat_CarrierRow))
            return "Harbinger ABI >= 50 but castSeats lacks kCastSeat_CarrierRow: the carrier is not armed on this install ([CastSeats] "
                   "EnableCarrierRow=0, or a rowless / Script seat failed its check: APMF.log '[ch.8b carrier]' install line says which)";
        if (!(seats & APMF_API::kCastSeat_Script)) return "castSeats lacks kCastSeat_Script (the carrier needs the Script seats)";
        return nullptr;
    }

    void DevSetCarrier(RE::FormID a_follower, RE::FormID a_spell, bool a_on) {
        if (!a_follower || !a_spell) return;
        bool changed = false;
        {
            std::lock_guard lk(g_devMx);
            changed = a_on ? g_wish.insert({ a_follower, a_spell }).second : g_wish.erase({ a_follower, a_spell }) > 0;
            g_stats.try_emplace({ a_follower, a_spell });   // watched from now on: plain filings are counted too (a native window)
        }
        if (changed)
            spdlog::info("[apmf] {:08X} DEV carrier (M-C0): spell {:08X} {} -- its next cast claim is filed {} kCastFlag_CarrierRow", a_follower,
                         a_spell, a_on ? "CARRIED" : "no longer carried", a_on ? "WITH" : "without");
    }

    void DevClearCarriers(RE::FormID a_follower) {
        std::size_t n = 0;
        {
            std::lock_guard lk(g_devMx);
            for (auto it = g_wish.begin(); it != g_wish.end();)
                if (a_follower == 0 || it->first == a_follower) { it = g_wish.erase(it); ++n; } else ++it;
            if (a_follower == 0) g_stats.clear();
            else std::erase_if(g_stats, [&](const auto& kv) { return kv.first.first == a_follower; });
        }
        if (n) spdlog::info("[apmf] DEV carrier (M-C0): {} carrier wish(es) cleared ({})", n,
                            a_follower ? std::format("follower {:08X}", a_follower) : std::string("every follower"));
    }

    DevCarrierStats DevReadCarrier(RE::FormID a_follower, RE::FormID a_spell) {
        std::lock_guard lk(g_devMx);
        const auto      it = g_stats.find({ a_follower, a_spell });
        return it == g_stats.end() ? DevCarrierStats{} : it->second;
    }

    bool DevCarrierWish(std::uint32_t a_abi, RE::FormID a_follower, RE::FormID a_spell, bool a_denyOnly, std::uint32_t a_stopPct,
                        std::int32_t a_hand, bool a_corpse) {
        // Harbinger REFUSES the bit with a deny-only floor, a stop percent, a dual cast and a corpse target (APMF_API.h "ABI v50"): such a
        // claim is filed without it, never refused for it.
        if (a_abi < kCarrierAbi || a_denyOnly || a_stopPct != 0 || a_hand == kApmfHandDualCast || a_corpse || !a_spell) return false;
        {
            std::lock_guard lk(g_devMx);
            if (!g_wish.contains({ a_follower, a_spell })) return false;
        }
        const auto seats = CastSeatCoverage();   // atomics once known (the test's precondition asked first)
        return (seats & APMF_API::kCastSeat_CarrierRow) && (seats & APMF_API::kCastSeat_Script);
    }

    void DevNoteCarrierFiled(RE::FormID a_follower, RE::FormID a_spell, bool a_carrier, APMF_API::Handle a_handle) {
        if (!a_spell) return;
        bool tracked = false;
        {
            std::lock_guard lk(g_devMx);
            // Count only what a test asked about: a wish now, or a wish earlier in this run (stats exist).
            const Key k{ a_follower, a_spell };
            tracked = g_wish.contains(k) || g_stats.contains(k);
            if (!tracked) return;
            auto& s = g_stats[k];
            if (!a_carrier) ++s.plain;
            else if (a_handle != APMF_API::kInvalidHandle) { ++s.filed; s.lastHandle = a_handle; }
            else { ++s.refused; s.lastHandle = APMF_API::kInvalidHandle; }
        }
        if (a_carrier && a_handle != APMF_API::kInvalidHandle)
            spdlog::info("[apmf] {:08X} DEV carrier (M-C0): cast claim of spell {:08X} filed WITH kCastFlag_CarrierRow, handle {}", a_follower,
                         a_spell, a_handle);
        else if (a_carrier)
            spdlog::warn("[apmf] {:08X} DEV carrier (M-C0): cast claim of spell {:08X} WITH kCastFlag_CarrierRow REFUSED (kInvalidHandle): "
                         "APMF.log's RequestCast WARN says why", a_follower, a_spell);
        else
            spdlog::info("[apmf] {:08X} DEV carrier (M-C0): cast claim of spell {:08X} filed WITHOUT the bit (no wish, or not served), handle {}",
                         a_follower, a_spell, a_handle);
    }

}
#endif
