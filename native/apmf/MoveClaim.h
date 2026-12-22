#pragma once
// apmf/MoveClaim.h -- WHO MAY HOLD A FOLLOWER'S ONE ch.24 CLAIM (M1 = S5a; Docs/research/2026-12/m1-move-order-adoption-plan.md 3.2).
// The ch.24 clients (five plain claims and the strict move order) ask this ONE table instead of each other. The rules below are PURE (no engine type, no lock, no state):
// tools/iaus_harness runs them. The engine half (does a claim stand, release it) is apmf/MoveClaim.cpp.
//
// THE RULE: a client that outranks another TAKES the channel from it (the holder is released), a client that is outranked is REFUSED
// while the higher one stands, and equal ranks do not know each other (Harbinger then keeps the EARLIER claim: every client files at
// kOwnBasis). WHEN each happens is the client's own: yieldsAt / takesAt.
// THE PINS: the pairs whose behaviour today is NOT what the ranks say. Each one is an oddity kept on purpose (this slice changes no
// behaviour). A pin is the WHOLE truth of its ordered pair. Deleting it hands the pair back to the ranks: a behaviour change.
//
// TO ADD A CLIENT: its Client value (before kCount), its kClients row, its kOps row in MoveClaim.cpp; it calls Ask / Take at the moments
// its row names. The other clients then yield to it, or take from it, by rank. TO CHANGE A RANK: that one field (and the pins of the pairs
// meant to change). WHAT THE RANKS DO NOT DO FOR A NEW CLIENT (check each):
//   * reason texts: a new refuser of a disengage (Disengage.cpp RequestDisengage) or of a range close (RangeApproach.cpp) is reported with
//     the held heal's text until it gets its own;
//   * the offense approach takes a lower rank only at When::Lap (the IAUS lap's SIGHT WINS branch), never on the gambit road;
//   * outranking the offense approach or the range close only REFUSES them: their standing claim lingers up to 3.5 s unless the new client
//     calls Take;
//   * the hook bits are hand-written: the static_assert below trusts them, so a bit set without its Ask / Take call compiles and the rule
//     never runs.

#include <array>
#include <cstddef>
#include <cstdint>

namespace MFO::APMFBridge::MoveClaim {

    enum class Client : std::uint8_t { Heal, Disengage, Offense, Ground, Range, Order, kCount };   // Order: apmf/MoveOrder.cpp's strict claim, whichever OrderClient sent it
    inline constexpr std::size_t kClientCount = static_cast<std::size_t>(Client::kCount);

    // The moment of the asker's own filing road at which a rule is applied.
    enum class When : std::uint8_t {
        Lap,        // the IAUS lap, before the client's service is called at all (scheduler/IausSource.cpp; the gambit road has no such step)
        Entry,      // the service / request is called, before the client looks at a claim of its own (whether or not one gets filed)
        File,       // nothing of its own stands and it is about to file
        Accepted,   // Harbinger accepted its new claim
    };
    constexpr std::uint8_t Bit(When a_w) { return static_cast<std::uint8_t>(1u << static_cast<unsigned>(a_w)); }

    enum class Effect : std::uint8_t {
        None,            // the asker goes on and the holder stays (it is the earlier claim, so Harbinger keeps the channel with it)
        Refuse,          // the asker stops
        RefuseAndDrop,   // the asker stops and releases its OWN standing claim
        Take,            // the holder is released
    };

    struct Rule { Effect effect = Effect::None; When when = When::Entry; };

    struct ClientRow {
        Client       who;
        std::uint8_t rank;       // higher = outranks. Equal = neither yields nor takes
        When         yieldsAt;   // where a higher rank's claim refuses it
        When         takesAt;    // where it releases a lower rank's claim
        bool         oneShot;    // its own standing claim refuses a second request (else it refreshes / repoints its own)
        std::uint8_t askHooks;   // the moments its code calls Ask  (a rule at any other moment would never run: static_assert below)
        std::uint8_t takeHooks;  // the moments its code calls Take
    };

    // Row order is the order holders are asked and released in (a disengage releases offense, ground, range: its log order).
    inline constexpr std::array<ClientRow, kClientCount> kClients{ {
        //  who                rank yieldsAt     takesAt         oneShot  askHooks                                                takeHooks
        { Client::Heal,        5, When::Entry, When::File,     false, Bit(When::Entry),                                       static_cast<std::uint8_t>(Bit(When::Entry) | Bit(When::File)) },
        { Client::Disengage,   4, When::Entry, When::Accepted, true,  Bit(When::Entry),                                       Bit(When::Accepted) },
        { Client::Offense,     3, When::Entry, When::Lap,      false, static_cast<std::uint8_t>(Bit(When::Lap) | Bit(When::Entry)), Bit(When::Lap) },
        { Client::Ground,      3, When::Entry, When::Entry,    true,  Bit(When::Entry),                                       Bit(When::Entry) },
        { Client::Range,       1, When::Entry, When::File,     false, static_cast<std::uint8_t>(Bit(When::Lap) | Bit(When::Entry) | Bit(When::File)), 0 },   // the lowest: takes from nobody
        // M2: the strict move order. Its asker is MoveOrderSend when NOTHING of its own stands (a re-point asks nobody). Who may re-point whose
        // order is not this table's: kOrderClients in MoveOrderRules.h.
        { Client::Order,       4, When::File,  When::Accepted, false, Bit(When::File),                                        Bit(When::Accepted) },
    } };

    struct Pin { Client asker, holder; Rule rule; };
    inline constexpr std::array kPins{
        // The heal releases the offense approach on EVERY call, before it knows whether it will file (blocked recipient, refile gap, own claim).
        Pin{ Client::Heal, Client::Offense, { Effect::Take, When::Entry } },
        // The heal files over a standing run or step without touching it: that one is the earlier claim and keeps the channel until it ends.
        Pin{ Client::Heal, Client::Disengage, {} },
        Pin{ Client::Heal, Client::Ground, {} },
        // Only the IAUS lap yields the offense approach to a run, and drops a standing one. The gambit road (Evaluator PickFoe) files blind.
        Pin{ Client::Offense, Client::Disengage, { Effect::RefuseAndDrop, When::Lap } },
        // A step back never looks at a run.
        Pin{ Client::Ground, Client::Disengage, {} },
        // The close drops its own standing claim for a heal (the others are only refused).
        Pin{ Client::Range, Client::Heal, { Effect::RefuseAndDrop, When::Entry } },
        // A run stops a NEW close only: a standing one is still refreshed.
        Pin{ Client::Range, Client::Disengage, { Effect::Refuse, When::File } },
        // The close is not asked for in a lap while an offense approach stands; a direct call does not look.
        Pin{ Client::Range, Client::Offense, { Effect::Refuse, When::Lap } },
        // The close files over a step back without looking.
        Pin{ Client::Range, Client::Ground, {} },
        // An order never files over a run on the plain claim: the run is the earlier claim and would keep the channel. (Order and Disengage are
        // equal in rank: a run asked for while an order stands either rides it as OrderClient::Run or, on the plain road, files blind as before.)
        Pin{ Client::Order, Client::Disengage, { Effect::Refuse, When::File } },
    };

    constexpr const ClientRow& RowOf(Client a_c) { return kClients[static_cast<std::size_t>(a_c)]; }

    // What a_asker does about a_holder's STANDING claim, and when. The one reader of both tables.
    constexpr Rule RuleFor(Client a_asker, Client a_holder) {
        const ClientRow& me = RowOf(a_asker);
        if (a_asker == a_holder) return me.oneShot ? Rule{ Effect::Refuse, me.yieldsAt } : Rule{};
        for (const Pin& p : kPins)
            if (p.asker == a_asker && p.holder == a_holder) return p.rule;
        const ClientRow& him = RowOf(a_holder);
        if (him.rank > me.rank) return { Effect::Refuse, me.yieldsAt };
        if (him.rank < me.rank) return { Effect::Take, me.takesAt };
        return {};
    }

    struct Verdict {
        bool   refused = false;
        bool   drop = false;             // release your own standing claim too
        Client by = Client::kCount;      // the holder that refused (the asker itself = its own claim stands)
        constexpr explicit operator bool() const { return refused; }
    };

    // May a_asker go on? a_stands(Client) is called ONLY for a holder that could refuse at this moment (it takes that client's lock), the
    // others first and the asker's own claim last; the first refusal answers.
    template <class Stands>
    constexpr Verdict AskWith(Client a_asker, When a_when, Stands&& a_stands) {
        const auto test = [&](Client a_h) -> Verdict {
            const Rule r = RuleFor(a_asker, a_h);
            if (r.when != a_when || (r.effect != Effect::Refuse && r.effect != Effect::RefuseAndDrop) || !a_stands(a_h)) return {};
            return { true, r.effect == Effect::RefuseAndDrop, a_h };
        };
        for (const ClientRow& h : kClients)
            if (h.who != a_asker)
                if (const Verdict v = test(h.who)) return v;
        return test(a_asker);
    }

    // Release what a_asker takes at this moment. a_release(Client) is called WITHOUT asking whether a claim stands: every release is
    // idempotent, and ReleaseOffenseApproach also ends the sight dwell runs when nothing stands.
    template <class Release>
    constexpr void TakeWith(Client a_asker, When a_when, Release&& a_release) {
        for (const ClientRow& h : kClients) {
            const Rule r = RuleFor(a_asker, h.who);
            if (r.effect == Effect::Take && r.when == a_when) a_release(h.who);
        }
    }

    // The table's own shape: rows in enum order, one pin per pair, and no rule at a moment its asker's code never reaches.
    constexpr bool TableSound() {
        for (std::size_t i = 0; i < kClientCount; ++i)
            if (static_cast<std::size_t>(kClients[i].who) != i) return false;
        for (std::size_t i = 0; i < kPins.size(); ++i) {
            if (kPins[i].asker == kPins[i].holder) return false;
            for (std::size_t j = i + 1; j < kPins.size(); ++j)
                if (kPins[i].asker == kPins[j].asker && kPins[i].holder == kPins[j].holder) return false;
        }
        for (const ClientRow& a : kClients)
            for (const ClientRow& h : kClients) {
                const Rule r = RuleFor(a.who, h.who);
                if (r.effect == Effect::None) continue;
                const std::uint8_t hooks = r.effect == Effect::Take ? a.takeHooks : a.askHooks;
                if ((hooks & Bit(r.when)) == 0) return false;
            }
        return true;
    }
    static_assert(TableSound(), "MoveClaim: a row out of enum order, a doubled pin, or a rule at a moment its client never asks");

    // ── The engine half (apmf/MoveClaim.cpp). Worker only. Follower ids are RE::FormID. ──
    Verdict Ask(Client a_asker, When a_when, std::uint32_t a_follower);
    void    Take(Client a_asker, When a_when, std::uint32_t a_follower, const char* a_why);
}
