#pragma once
#include "gpu/w1/Found.h"
namespace W1M {
    struct UnitRef { i32 lane, unit; };
    const char* FdError(); int FdSetup(const unsigned char* arena, std::size_t bytes, const Window* windows, int nw, const int* of, const std::size_t* offset, const std::size_t* lbytes, int lanes);
    int FdArena(std::size_t bytes, std::ptrdiff_t* at);
    int FdState(int what, int from, int n, LaneOut* out, float* ms);   // 0 Open, 1 a unit while the stage is Flood
    int FdSerial(int n, Res* out, int units, float* ms);                // one lane a window, its units one after the other (the CPU's method on the card)
    int FdDense(const UnitRef* u, int n, Res* out, float* ms, float* longest);   // one wave a unit
    void FdFree();
}
