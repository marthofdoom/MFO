#pragma once
// tools/gpu/dense/Decide.h -- decide_dev.hip's entry
#include "gpu/dense/Tables.h"
#include "gpu/w1/Dev.h"
namespace Dn { bool RunDecide(const DTab* t, const u32* list, u32 n, Out* out, u32& piece, W1::Launches& l, u32* second = nullptr); int WorkBytes(bool small);
    bool WarmUp(); }   // waits until the card is at its working clock and free, see decide_dev.hip
