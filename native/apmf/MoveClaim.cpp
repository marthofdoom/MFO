// apmf/MoveClaim.cpp -- the engine half of the ch.24 precedence table (apmf/MoveClaim.h): does a client's claim stand, and end it.
// It owns no state, no lock and no log line: each client keeps its own table and its own mutex, and every reason text stays at the
// call site that hands it in.
//
// THREADS: Ask and Take run on the pump's AddTask worker, as every service / request of the six clients does.
// LOCK ORDER (the one place it is written). Each kOps call takes that client's OWN mutex and gives it back before it returns:
//   Heal g_approachMx, Offense g_offMx, Range g_rangeMx, Ground g_groundMx, Disengage g_disengageMx, Order g_orderMx.
//   They never nest, with ONE exception: the heal's Take at When::File runs UNDER g_approachMx (g_approachMx -> g_rangeMx, then
//   g_approachMx -> g_orderMx, one after the other). So:
//   * no client's release may take g_approachMx, or call Ask / Take, while it holds its own mutex;
//   * a client the heal takes from by rank (When::File) is released under g_approachMx: its mutex must be a leaf there;
//   * nobody else calls Ask or Take under a client mutex, and never under g_mx.
//   From outside: ClearTransientState holds g_mx and takes each of them (g_mx -> client mutex, never the reverse), EXCEPT g_groundMx:
//   g_steps is not cleared there (MFO-B915).
#include "APMFBridge.h"

#include <array>

namespace MFO::APMFBridge::MoveClaim {

    namespace {
        struct Ops {
            Client who;
            bool (*stands)(RE::FormID);
            void (*release)(RE::FormID, const char*);
        };
        constexpr std::array<Ops, kClientCount> kOps{ {
            { Client::Heal, &HealApproachStands, [](RE::FormID a_id, const char* a_why) { ReleaseHealApproach(a_id, a_why); } },
            { Client::Disengage, &DisengageStands, &ReleaseDisengage },
            { Client::Offense, &OffenseApproachStands, [](RE::FormID a_id, const char* a_why) { ReleaseOffenseApproach(a_id, a_why); } },
            { Client::Ground, &GroundStepStands, &ReleaseGroundStep },
            { Client::Range, &RangeCloseStands, &ReleaseRangeClose },
            { Client::Order, &MoveOrderStands, &MoveOrderClear },   // the lifecycle clear: a held heal ends the order whoever sent it
        } };
        consteval bool OpsSound() {
            for (std::size_t i = 0; i < kClientCount; ++i)
                if (static_cast<std::size_t>(kOps[i].who) != i || kOps[i].stands == nullptr || kOps[i].release == nullptr) return false;   // MFO-B1063
            return true;
        }
        static_assert(OpsSound(), "MoveClaim: kOps needs one row per Client, in enum order, with both calls");
    }

    Verdict Ask(Client a_asker, When a_when, std::uint32_t a_follower) {
        return AskWith(a_asker, a_when, [&](Client a_h) { return kOps[static_cast<std::size_t>(a_h)].stands(a_follower); });
    }

    void Take(Client a_asker, When a_when, std::uint32_t a_follower, const char* a_why) {
        TakeWith(a_asker, a_when, [&](Client a_h) { kOps[static_cast<std::size_t>(a_h)].release(a_follower, a_why); });
    }
}
