#pragma once
#include "gpu/w1/Dev.h"
#include "gpu/w1/Left.h"
namespace W1 { extern double g_bw; bool RunTally(const LeftIn* in, u32 worlds, u32& piece, Launches& l); bool RunBursts(const LeftIn* in, u32 rows, u32& piece, Launches& l); }
