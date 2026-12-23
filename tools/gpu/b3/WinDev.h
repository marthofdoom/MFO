#pragma once
// tools/gpu/b3/WinDev.h -- the device half of the window bench (win_dev.hip): the arena, the places, a stage at a time.
#include "gpu/b3/Win.h"
#include <vector>
namespace B3 {
    enum Stage { sFreeze, sExits, sReach, sGen, sPool, sOffer, sRoute, sAsks, sLook, sAnswer, sClose, sCount };
    inline const char* const kStageOf[sCount] = { "Freeze", "Exits", "Reach", "Gen", "Pool", "Offer", "Route", "Asks", "Look", "Answer", "Close" };
    struct ExitIn { i32 w, m; }; struct LookIn { i32 w, a; };
    struct Launches { double ms = 0, longest = 0; long n = 0; };
    void* CardAlloc(std::size_t n); bool CardPut(void* d, const void* h, std::size_t n); bool CardGet(void* h, const void* d, std::size_t n); void CardFree(void* p); double CardFreeGB();
    // items: one input struct each (null for a stage that takes a window an item). out: one output struct each. n items in launches that grow from `piece`; false = a launch over 20 ms or an error
    bool CardRun(int stage, const WinK* w, const PlaceD* places, const void* in, int n, void* out, Trip* room, bool plant, u32& piece, Launches& t);
    inline constexpr u32 kLanes = 8192; bool CardLanes();   // the rooms of the searches: so many at once
    void* HostPinned(std::size_t n);
    // the server's own work on the card, standing in for the list glue that is not built: every row of a window moved once, from the upload into its places or from them into the download.
    struct Slot { u32 from, to, bytes; }; bool CardMove(const Slot* s, const unsigned char* from, unsigned char* to, const WinK* heads, WinK* headsTo, int n);
    std::size_t InBytes(int stage); std::size_t OutBytes(int stage);
}
