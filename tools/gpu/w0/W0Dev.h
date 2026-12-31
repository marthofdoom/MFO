#pragma once
// tools/gpu/w0/W0Dev.h -- the card's half of W0 as the host calls it.
#include "gpu/w0/World.h"
#include <vector>
namespace W0 {
    struct HostPlace { std::vector<EQ::Vec3> verts; std::vector<EQ::Tri> tris; std::vector<EQ::Door> doors; std::vector<EQ::Wall> walls; std::vector<u32> weak, walk, triStart, triItems, wallStart, wallItems; std::vector<EQ::SolidNode> solidNodes; std::vector<EQ::SolidRow> solidRows; PlaceR r; std::vector<u16> dist; std::vector<u32> sight; std::vector<float> cen, step; std::vector<i32> nb; std::vector<WallF> wf; std::vector<TriF> tf; std::vector<MeshF> mf; std::vector<u32> hop; std::vector<ExitF> exit; int shut = 0; float unit = 1; PlaceK View() const; };
    struct RunTimes { double ms = 0, stage[gCount] = {}, wall = 0, longest = 0; long launches = 0; double seen[gCount] = {}; };   // seen: lanes that had work, a tick
    struct Pair { i32 place, a, b; float x, y, z, X, Y, Z; };                                                                    // a route or ray question
    int  DevTables(const Tables& t, int nSpecs, int nSpells, int nBodies, const std::vector<HostPlace>& places);
    int  DevSight(std::vector<HostPlace>& places, double* ms, long* launches, bool (*ok)());                                                    // builds the sight tables on the card
    int  DevOpen(int worlds, u32 opt, int maxTicks, u32 salt, std::size_t* bytes, int spread);                                                // allocates and begins the fights
    int  DevTicks(int ticks, bool timed, RunTimes& t);
    int  DevStats(std::vector<Stat>& out); void DevClose();
    struct Peek { std::vector<float> x, y, hp, poise, mp; std::vector<i32> hitAt, stag, think; std::vector<u8> act, flags, want; };
    int  DevPeek(Peek& p);
    int  DevPairs(const std::vector<Pair>& q, int what, std::vector<float>& out, double* ms);                                    // 0 table + funnel, 1 the search (KPath), 2 three rays, 3 the straight walk
    int  DevInfo(double* emptyMs, double* up, double* down, double* freeGb);
}
