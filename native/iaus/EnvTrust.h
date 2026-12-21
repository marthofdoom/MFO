#pragma once
// iaus/EnvTrust.h -- TRUST: which parts of the mesh the pass may plan on (S3, iaus-sim-v4.md 8.9). PURE: standard headers only, no engine type, no caller in
// the DLL yet. ONE reader for everybody: spots and routes ask Of / RouteLevel here and nowhere else.
//
// A REGION is a cell of 512 x 512 x 256 units. A MARK is one sign, seen once, at a place, going a way. Marks decay. A region is
//   trusted     no mark
//   doubted     one mark (one blocked leg is only a blocked leg)
//   distrusted  two different signs, or one sign Rules::repeat times, or a static sign whose row says so alone
//   Lived marks of ONE EVENT count once: one leg (Mark::leg), or everything within Rules::eventSec, whoever it was and whatever the signs (S3 review R4).
// WHAT TAKES A MARK AWAY: its own decay. A walk ACROSS the place it was seen at, THE WAY it was going (the player's or a follower's): an edge walkable one way only
// is not proven by the other way. It clears the marks it crosses and no other (R3). Across = past what stopped him: Rules::clearAheadU beyond where he stood, near
// the mark's own line and along it. A slide along an oblique wall gains ground too, but sideways (R2). A stamp change (a door, a cell attached): everything goes.
// A place the player himself stood on lately reads trusted whatever its region says (Table::trail).
//
// TO ADD A SIGN: one row of kTrustSigns (and its enumerator, in order). A lived sign also needs the LegEvent or the Note call of whoever sees it.
// TO CHANGE A NUMBER: a sign's own in its row, everything else in Rules. The price of low trust: Catalogue.cpp SpotRegionTrust / SpotPathTrust.
#include "iaus/EnvQuery.h"
#include "iaus/kernel/KTrust.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace MFO::Iaus::Trust {

    // FormID, Region, Level, Sign, SignRow, THE SIGNS (kTrustSigns), Seen, THE RULES (Rules, kTrustRules), Mark, Refusal, Trail, End, LegEvent (LegEventT over the
    // route's list): kernel/KTrust.h (GPU slice G5b).
    [[nodiscard]] const char* Name(Level);

    struct Line { Region region = 0; Level level = Level::Trusted; Mark why; };

    // Learned for the session, shared by the party, in no save (it lives in the party picture).
    struct Table {
        Rules rules;
        std::vector<Mark> marks;         // oldest first
        std::vector<Refusal> refused;
        std::vector<Trail> trail;        // the player's, oldest first
        std::vector<std::pair<Region, Level>> said;   // what was logged: once per region and level
        std::vector<Line> log;           // to print: the holder takes it ([env-trust])
        std::uint32_t gen = 0;           // moves when a mark comes or goes
        [[nodiscard]] bool Clean() const { return marks.empty(); }
        [[nodiscard]] std::vector<const Mark*> Heads() const { return {}; }   // Of's working list
        void Say(Region a_region, const Mark& a_why);                         // log / said, after a mark (Note)
    };
    static_assert(TrustContract<Table>, "Table breaks the trust contract");

    using LegEvent = LegEventT<std::span<const Env::Vec3>>;

    [[nodiscard]] Region RegionOf(const Env::Vec3& a_p, const Rules& a_r = kTrustRules);
    [[nodiscard]] Level Of(const Table& a_t, Region a_region);
    [[nodiscard]] Level Of(const Table& a_t, const Env::Vec3& a_p);              // a place to stand on: the player's trail proves it
    // A route from a_from over a_via. The part inside the region he already stands in counts only where it crosses a mark: leaving a bad region is not depending on it.
    [[nodiscard]] Level RouteLevel(const Table& a_t, const Env::Vec3& a_from, std::span<const Env::Vec3> a_via);
    [[nodiscard]] bool  Refused(const Table& a_t, FormID a_who, std::uint64_t a_spot);

    bool Note(Table& a_t, Sign a_s, FormID a_who, const Env::Vec3& a_at, const Env::Vec3& a_toward, double a_now, float a_a = 0.0f, float a_b = 0.0f, std::uint32_t a_leg = 0);   // one mark. false = the same event again
    int  Leg(Table& a_t, const LegEvent& a_e);                                    // what an end says: marks and refusals. Returns the marks made
    void Walked(Table& a_t, bool a_player, const Env::Vec3& a_from, const Env::Vec3& a_to, double a_now);   // a short piece of somebody's walk (one sample): clears, and the player's trail
    void Forget(Table& a_t);                                                      // a stamp change. What was said stays said
    void Decay(Table& a_t, double a_now);
    [[nodiscard]] std::string Text(const Line& a_l, const char* a_cell);          // the [env-trust] line
}
