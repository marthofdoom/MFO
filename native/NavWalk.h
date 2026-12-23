#pragma once
// NavWalk.h -- WALKABLE POINTS AROUND AN ACTOR, from the decoded navmesh (NavWalk.cpp). One walker for the hide search
// (Concealment.cpp) and the dev self-tests' point search (selftest/StrictKit.cpp, Fixtures.cpp).
#include "PCH.h"

#include <string>
#include <vector>

namespace MFO::NavWalk {

    struct NavPoint { RE::NiPoint3 p{}; float walk = 0.0f; };

    // MAIN THREAD ONLY. The points of the navmesh within a_maxWalk units of WALK from a_from, nearest walk first (ledges
    // and door portals not crossed; a_foe only adds its cell's meshes, may be null). a_why says what was read.
    std::vector<NavPoint> WalkPoints(RE::Actor* a_from, RE::Actor* a_foe, float a_maxWalk, std::string& a_why);

}
