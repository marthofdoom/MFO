#pragma once
// tools/gpu/w0/Sensors.h -- the card's own sensors (read only, no root). A bench asks Ok() before every launch group: false = above 85 C (hotspot or memory), or
// a sensor that cannot be read. Say() prints what the run saw.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <string>
struct Guard {
    std::string dir; double maxHot = 0, maxMem = 0, maxW = 0, sumW = 0, hot = 0, mem = 0, watt = 0; long n = 0; bool dead = false; std::chrono::steady_clock::time_point last{};
    Guard() { const std::string b = "/sys/class/drm/card1/device/hwmon/"; if (DIR* d = opendir(b.c_str())) { while (dirent* e = readdir(d)) if (e->d_name[0] == 'h') dir = b + e->d_name + "/"; closedir(d); } }
    bool Read(const char* f, double scale, double& v) const { std::FILE* p = std::fopen((dir + f).c_str(), "r"); if (!p) return false; const bool ok = std::fscanf(p, "%lf", &v) == 1; std::fclose(p); v *= scale; return ok; }
    bool Sample() { if (!Read("temp2_input", 1e-3, hot) || !Read("temp3_input", 1e-3, mem) || !Read("power1_average", 1e-6, watt)) { dead = true; return false; } maxHot = std::max(maxHot, hot); maxMem = std::max(maxMem, mem); maxW = std::max(maxW, watt); sumW += watt; ++n; if (hot > 85.0 || mem > 85.0) dead = true; return !dead; }
    bool Ok() { if (dead) return false; const auto now = std::chrono::steady_clock::now(); if (n && now - last < std::chrono::milliseconds(200)) return true; last = now; return Sample(); }   // every 0.2 s at most
    void Say(const char* who) const { std::printf("%s sensors: hotspot %.0f C at most, memory %.0f C, power %.0f W at most, %.0f W mean, %ld samples%s\n", who, maxHot, maxMem, maxW, n ? sumW / static_cast<double>(n) : 0.0, n, dead ? "  STOPPED BY THE GUARD" : ""); }
};
