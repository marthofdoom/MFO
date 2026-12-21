// iaus/PathSearch.cpp -- FindPath: the ONE route search, game and simulator (contract in iaus/EnvQuery.h; design in
// Docs/research/2026-11/iaus-sim-v4.md 2.2). Standard headers only. NOT CALLED BY THE DLL YET (sim v4 batch W).
//
// A* over triangles. A node is a triangle with the point he entered it at (the middle of the edge he came through), the
// heuristic is the straight line to the goal times the cheapest cost multiplier (so it never overestimates). The corners
// come from the funnel over the corridor's portals, each portal's ends pulled in by a share of his radius.
//
// Edges: Walk both ways. Drop one way, only for a walker whose abilities allow it and no deeper than his maxDrop. LedgeUp
// never. Portal only when the view says the portals are open. A closed door he can open costs its open time. One he cannot
// open costs PathTuning::blockPenalty: a path that still needs it is reported BLOCKED and ends in front of that door,
// which is what the engine's Movement Blocked looks like from outside.
// GPU slice G5a: the body is kernel/KPath.h (path::FindPath), one text for the DLL, the sim and the GPU; this is its call with the host's own types.
#include "iaus/EnvQuery.h"
#include "iaus/kernel/KPath.h"

namespace MFO::Iaus::Env {

    bool FindPath(const View& a_v, const PathQuery& a_q, Scratch& a_s, Path& a_out, const PathTuning& a_t) { return path::FindPath(a_v, a_q, a_s, a_out, a_t, HostOps{}); }

}
