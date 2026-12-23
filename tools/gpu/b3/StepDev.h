#pragma once
// tools/gpu/b3/StepDev.h -- the device half of the StepWorld bench (step_dev.hip), a stage at a time over the recorded items.
#include "gpu/b3/StepGeo.h"
namespace B3 { struct Launches { double ms = 0, longest = 0; long n = 0; }; void* CardAlloc(std::size_t n); bool CardPut(void* d, const void* h, std::size_t n); bool CardGet(void* h, const void* d, std::size_t n); double CardFreeGB(); }
namespace B3S {
    enum StepStage { pBody, pChoose, pTally, pBurst, pAway, pHide, pCount };
    inline const char* const kStepOf[pCount] = { "Body", "Choose", "Tally", "Burst", "Away", "Hide" };
    inline constexpr int kBurstMax = 256;
    struct StepSide { const Row* rows; const Sp* spells; const MFO::Iaus::Estimate::BurstSample* samples; const PlaceD* places; float* ring; MFO::Iaus::Estimate::BurstSample* scratch; Par par; };   // ring: 2 * kRows a tally. scratch: kBurstMax a lane, 65536 lanes
    bool StepRun(int stage, const StepSide& s, const void* in, int n, void* out, bool plant, std::uint32_t& piece, B3::Launches& t);
}
