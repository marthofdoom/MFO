#pragma once
#include "gpu/w1/Dev.h"
#include "gpu/w1/Snap.h"
namespace W1 { bool RunSnap(const SnapIn* in, u32 n, u32& piece, Launches& l); bool RunDecideAll(const DTab* t, u32 n, Out* out, u32& piece, Launches& l); }
