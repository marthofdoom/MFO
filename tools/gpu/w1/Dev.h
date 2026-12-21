#pragma once
// tools/gpu/w1/Dev.h -- the thin line between a W1 bench's host half (g++) and its device half (hipcc): memory, and what a timed group of launches reports.
#include <cstddef>
#include <cstdint>
namespace W1 {
    struct Launches { double ms = 0, longest = 0; int n = 0; };   // the card's own clock
    void* CardUp(const void* p, std::size_t bytes); void* CardAlloc(std::size_t bytes); bool CardDown(void* host, const void* dev, std::size_t bytes); void CardFree(void* p); bool CardPut(void* dev, const void* host, std::size_t bytes);
    template <class T> T* Up(const T* p, std::size_t n) { return static_cast<T*>(CardUp(p, sizeof(T) * n)); }
}
