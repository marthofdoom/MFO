#pragma once
// tools/gpu/w1/Decide.h -- decide_dev.hip's entry. part -1 = the whole decision, 0..5 = up to that phase (for the breakdown)
#include "gpu/w1/Dense.h"
#include "gpu/w1/Dev.h"
namespace W1 { bool RunDecide(const DTab* t, const u32* list, u32 n, Out* out, int part, u32& piece, Launches& l); }
