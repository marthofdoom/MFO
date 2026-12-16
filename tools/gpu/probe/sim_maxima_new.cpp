// tools/gpu/probe/sim_maxima_new.cpp -- G0 probe (e): the per-thread byte count of operator new that SimMaxima.h reads around a rollout's
// copy of a fight (Oracle.h Stream). Linked ONLY into the -DMFO_SIM_MAXIMA build (tools/gpu/accept/g0.sh), never into the ordinary sim.
#include <cstddef>
#include <cstdlib>
#include <new>

thread_local std::size_t g_g0NewBytes = 0;

void* operator new(std::size_t n) { g_g0NewBytes += n; if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { g_g0NewBytes += n; if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new(std::size_t n, std::align_val_t a) { g_g0NewBytes += n; const std::size_t al = static_cast<std::size_t>(a); if (void* p = std::aligned_alloc(al, (n + al - 1) / al * al)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n, std::align_val_t a) { return operator new(n, a); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }
