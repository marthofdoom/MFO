#pragma once
// iaus_sim/Arena.h -- THE ROLLOUT'S PER-STEP ALLOCATIONS FROM PER-THREAD FREE LISTS (gpu-sim-plan.md G1). HOST-ONLY, never in the DLL.
// Included by sim.cpp ONLY: it replaces the global operator new / delete of the sim binary, so it must be defined in exactly one TU.
//
// WHY: the oracle profile (gpu-sim-plan.md 1) spends 6.2% of a worker in malloc / free / new. Every step of every rollout builds and drops
// the same vectors (the snapshot's foes and allies and its copy of the spell book in MakeSnapshot, Generate's candidates, the movement
// pass's work lists, the decision's rows), in the same few sizes, millions of times. glibc's tcache keeps only 7 blocks a size; the rest
// goes through _int_malloc / _int_free. Here a freed block goes on its thread's list for its size class and the next request of that
// class takes it back: no lock, no search, no coalescing.
//
// WHY IT IS EXACT: an allocator decides WHERE an object lives, never its value. Nothing in the sim or in native/iaus reads an address as
// a value (no pointer-keyed ordered or hashed container; checked by grep at G1: only Prof.h's dry-run probes hash a view's addresses, and
// they only count). The proof is still E1 (tools/gpu/accept/g1.sh): the binary with this file and without it (-DSIM_NO_ARENA) give
// byte-equal output on the 14 shapes at 1 and 8 threads.
//
// SHAPE: a 16-byte header in front of each block holds its class (so delete needs no size and a block freed on another thread lands on
// THAT thread's list, which is safe: the memory is the same). Classes: 16-byte steps to 1 KB, then powers of two to 64 KB; larger blocks
// go straight to malloc / free (class kBig). Memory is never handed back to the system while the process runs: a thread's lists go to a
// shared pool when the thread ends (the sim starts a fresh set of workers for each phase) and the next thread takes them from there.
// The pool grows to the PEAK live bytes of each class, which the sim's runs keep small (one fight per worker and its rollout copies).
//
// SIM_NO_ARENA (-DSIM_NO_ARENA, e.g. SIM_CXXFLAGS=-DSIM_NO_ARENA): the ordinary allocator. The speed comparison and the E1 proof use it.
// TO TUNE: kSmallStep / kSmallMax / kBigMax below (classes); nothing else reads them.
#ifndef SIM_NO_ARENA
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <new>

namespace Sim::Arena {
    inline constexpr std::size_t kHeader = 16;          // keeps the block 16-aligned (__STDCPP_DEFAULT_NEW_ALIGNMENT__)
    inline constexpr std::size_t kSmallStep = 16, kSmallMax = 1024, kBigMax = 64 * 1024;
    inline constexpr std::uint32_t kSmallClasses = kSmallMax / kSmallStep;                // 64 classes of 16 .. 1024 bytes
    inline constexpr std::uint32_t kPow2Classes = 6;                                         // 2, 4, 8, 16, 32, 64 KB
    inline constexpr std::uint32_t kClasses = kSmallClasses + kPow2Classes;
    inline constexpr std::uint32_t kBig = 0xFFFFFFFFu;                                       // straight to malloc
    static_assert(kSmallMax << kPow2Classes == kBigMax);

    struct Free { Free* next; };
    // A thread's lists. Trivially destructible on purpose: other thread_local objects (RayMemo's tables, the env scratch) free memory in their
    // destructors, which may run after the Flusher below has handed the lists over; those frees then go to the shared pool (dead = true).
    struct Lists { Free* head[kClasses]; bool dead; bool registered; };
    inline thread_local Lists tl{};
    inline Free* g_pool[kClasses] = {};
    inline constinit std::mutex g_poolMx;

    [[nodiscard]] inline std::uint32_t ClassOf(std::size_t n) {
        if (n == 0) n = 1;
        if (n <= kSmallMax) return static_cast<std::uint32_t>((n + kSmallStep - 1) / kSmallStep - 1);
        if (n > kBigMax) return kBig;
        std::uint32_t c = 0; std::size_t s = kSmallMax * 2; while (s < n) { s <<= 1; ++c; }
        return kSmallClasses + c;
    }
    [[nodiscard]] inline std::size_t BytesOf(std::uint32_t c) { return c < kSmallClasses ? (c + 1) * kSmallStep : kSmallMax << (c - kSmallClasses + 1); }

    inline void GiveBack(std::uint32_t c, Free* first) {   // a whole list into the shared pool
        if (!first) return;
        Free* last = first; while (last->next) last = last->next;
        const std::lock_guard<std::mutex> lk(g_poolMx); last->next = g_pool[c]; g_pool[c] = first;
    }
    struct Flusher { ~Flusher() { tl.dead = true; for (std::uint32_t c = 0; c < kClasses; ++c) { Free* h = tl.head[c]; tl.head[c] = nullptr; GiveBack(c, h); } } };
    inline void Register() { tl.registered = true; static thread_local Flusher f; (void)f; }

    [[nodiscard]] inline void* Get(std::size_t n) {
        const std::uint32_t c = ClassOf(n);
        void* raw;
        if (c == kBig) { raw = std::malloc(n + kHeader); if (!raw) return nullptr; }
        else if (Free* f = tl.dead ? nullptr : tl.head[c]) { tl.head[c] = f->next; raw = f; }
        else {
            if (!tl.dead && !tl.registered) Register();
            Free* got = nullptr;
            { const std::lock_guard<std::mutex> lk(g_poolMx); got = g_pool[c]; g_pool[c] = nullptr; }   // take the class's whole pooled list
            if (got) { raw = got; if (tl.dead) GiveBack(c, got->next); else tl.head[c] = got->next; }
            else { raw = std::malloc(BytesOf(c) + kHeader); if (!raw) return nullptr; }
        }
        *static_cast<std::uint32_t*>(raw) = c;
        return static_cast<char*>(raw) + kHeader;
    }
    inline void Put(void* p) {
        if (!p) return;
        void* raw = static_cast<char*>(p) - kHeader; const std::uint32_t c = *static_cast<std::uint32_t*>(raw);
        if (c == kBig) { std::free(raw); return; }
        Free* f = static_cast<Free*>(raw);
        if (tl.dead) { f->next = nullptr; GiveBack(c, f); return; }
        f->next = tl.head[c]; tl.head[c] = f;
    }
    [[nodiscard]] inline void* GetOrThrow(std::size_t n) { if (void* p = Get(n)) return p; throw std::bad_alloc(); }
}

// The replaceable global forms ([new.delete.single], [new.delete.array]). The align_val_t forms are left to the library (they pair with
// each other and never reach these).
void* operator new(std::size_t n) { return Sim::Arena::GetOrThrow(n); }
void* operator new[](std::size_t n) { return Sim::Arena::GetOrThrow(n); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept { return Sim::Arena::Get(n); }
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept { return Sim::Arena::Get(n); }
void operator delete(void* p) noexcept { Sim::Arena::Put(p); }
void operator delete[](void* p) noexcept { Sim::Arena::Put(p); }
void operator delete(void* p, std::size_t) noexcept { Sim::Arena::Put(p); }
void operator delete[](void* p, std::size_t) noexcept { Sim::Arena::Put(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { Sim::Arena::Put(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { Sim::Arena::Put(p); }
#endif
