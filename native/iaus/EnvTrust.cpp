// iaus/EnvTrust.cpp -- marks, levels and what clears them (contract in iaus/EnvTrust.h). PURE.
// The bodies are kernel/KTrust.h's (GPU slice G5b), one text for the DLL, the sim and the GPU: each function here is one call of it with the host's Table.
// What lives here: the names, the [env-trust] line, and what a table says once a region.
#include "iaus/EnvTrust.h"

#include <algorithm>
#include <cstdio>

namespace MFO::Iaus::Trust {

    void Table::Say(Region region, const Mark& why) {
        const Level l = q::Of(*this, region);
        if (l == Level::Trusted) return;
        const std::pair<Region, Level> k{ region, l };
        if (std::find(said.begin(), said.end(), k) != said.end()) return;
        said.push_back(k); log.push_back({ region, l, why });
    }

    const char* Name(Level l) { return l == Level::Trusted ? "trusted" : l == Level::Doubted ? "doubted" : "distrusted"; }

    Region RegionOf(const Env::Vec3& p, const Rules& r) { return q::RegionOf(p, r); }
    Level Of(const Table& t, Region region) { return q::Of(t, region); }
    Level Of(const Table& t, const Env::Vec3& p) { return q::Of(t, p); }
    Level RouteLevel(const Table& t, const Env::Vec3& from, std::span<const Env::Vec3> via) { return q::RouteLevel(t, from, via); }
    bool Refused(const Table& t, FormID who, std::uint64_t spot) { return q::Refused(t, who, spot); }
    bool Note(Table& t, Sign s, FormID who, const Env::Vec3& at, const Env::Vec3& toward, double now, float a, float b, std::uint32_t leg) { return q::Note(t, s, who, at, toward, now, a, b, leg); }
    int Leg(Table& t, const LegEvent& e) { return q::Leg(t, e); }
    void Walked(Table& t, bool player, const Env::Vec3& a, const Env::Vec3& b, double now) { q::Walked(t, player, a, b, now); }
    void Forget(Table& t) { q::Forget(t); }
    void Decay(Table& t, double now) { q::Decay(t, now); }

    std::string Text(const Line& l, const char* cell) {
        const std::int64_t m = (std::int64_t{ 1 } << 21) - 1, o = std::int64_t{ 1 } << 20;
        char b[320];
        std::snprintf(b, sizeof b, "[env-trust] %s region %lld,%lld,%lld %s: %s (body %08x at %.0f %.0f %.0f going %.2f %.2f, planned %.0f, walked %.0f)", cell ? cell : "?",
            static_cast<long long>(((l.region >> 42) & m) - o), static_cast<long long>(((l.region >> 21) & m) - o), static_cast<long long>((l.region & m) - o), Name(l.level),
            l.why.sign < Sign::kCount ? q::RowOf(l.why.sign).name : "?", l.why.who, static_cast<double>(l.why.at.x), static_cast<double>(l.why.at.y), static_cast<double>(l.why.at.z),
            static_cast<double>(l.why.dx), static_cast<double>(l.why.dy), static_cast<double>(l.why.a), static_cast<double>(l.why.b));
        return b;
    }
}
