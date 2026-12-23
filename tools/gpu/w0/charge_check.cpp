// tools/gpu/w0/charge_check.cpp -- the two prices of a spell in W0's world (SG-4): his AI compares his magicka with SpellR::cost, the cast takes SpellR::charge.
//   g++ -std=c++23 -O2 -I tools -I native tools/gpu/w0/charge_check.cpp -o charge_check
//   charge_check                          the stages themselves, on one body (CastSome, Resolve)
//   charge_check <worlds.bin> same|apart  a recorded file: `same` = every spell's two prices are one number (--ship legacy), `apart` = some follower's are not (--ship game)
// No card, no place, no game data. Exit 1 = a row failed.
#include "gpu/w0/World.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <vector>
using namespace W0;
static int bad = 0; static void Row(const char* what, bool ok) { std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what); bad += !ok; }
int main(int argc, char** argv) {
    if (argc > 2) {
        WorldHead h; std::FILE* f = std::fopen(argv[1], "rb"); if (!f || std::fread(&h, sizeof h, 1, f) != 1 || std::memcmp(h.magic, WorldHead{}.magic, sizeof h.magic) != 0) { std::printf("FAIL  %s is not a file of this layout\n", argv[1]); return 1; }
        std::vector<SpecR> specs(static_cast<std::size_t>(h.specs)); std::vector<SpellR> sp(static_cast<std::size_t>(h.spells)); if (std::fread(specs.data(), sizeof(SpecR), specs.size(), f) != specs.size() || std::fread(sp.data(), sizeof(SpellR), sp.size(), f) != sp.size()) return 1; std::fclose(f);
        int own = 0, apart = 0, foreign = 0, wrong = 0; double cost = 0, charge = 0;
        for (const SpecR& s : specs) for (int i = 0; i < s.spells; ++i) { const SpellR& q = sp[static_cast<std::size_t>(s.spell0 + i)]; const bool two = std::fabs(q.cost - q.charge) > 1e-4f * std::max(1.0f, q.cost); wrong += !(q.cost >= 0) || !(q.charge >= 0); if (s.flags & kFollower) { ++own; apart += two; cost += q.cost; charge += q.charge; } else foreign += two; }
        std::printf("      followers' spells %d, two prices %d, mean gate %.1f, mean charge %.1f; others with two prices %d\n", own, apart, own ? cost / own : 0, own ? charge / own : 0, foreign);
        Row("every price is a number", wrong == 0 && own > 0); Row("nobody but a follower has two prices", foreign == 0); Row(std::strcmp(argv[2], "same") == 0 ? "a follower's two prices are one number" : "a follower's two prices are apart", std::strcmp(argv[2], "same") == 0 ? apart == 0 : apart > 0); return bad != 0; }
    SpellR heal; heal.nature = kHeal; heal.cost = 60; heal.charge = 12; heal.castSec = 0.5f; heal.heal = 40; SpecR p; p.hpMax = 100; p.mpMax = 100; p.spells = 1; p.flags = kParty | kFollower | kCaster;
    Tables T{}; T.specs = &p; T.spells = &heal; T.r.delayMp = 2; std::deque<std::vector<unsigned char>> mem;
    State s{}; s.worlds = 1; s.sa = kB; s.sb = 1; Columns(s, [&](auto*& c, std::size_t n) { mem.emplace_back(sizeof(*c) * n + 64); c = reinterpret_cast<std::remove_reference_t<decltype(c)>>((reinterpret_cast<std::uintptr_t>(mem.back().data()) + 63) / 64 * 64); });
    s.nb[0] = 1; s.flags[0] = bAlive; s.hp[0] = 30; const auto cast = [&](float mp) { s.mp[0] = mp; s.act[0] = aNone; s.ready[0] = 0; s.hitAt[0] = kNever; const bool on = CastSome(At(s, T, 0, 0, 100), 500, false); if (on) Resolve(At(s, T, 0, 0, s.hitAt[0])); return on; };
    Row("he casts what his AI's price allows", cast(80)); Row("... and pays the charge, not that price", std::fabs(s.mp[0] - 68.0f) < 1e-3f);
    Row("magicka between the charge and his AI's price: he does not cast", !cast(40) && s.mp[0] == 40.0f);
    heal.cost = 12; heal.charge = 60; Row("a charge above what he has takes him to 0", cast(20) && s.mp[0] == 0.0f);
    std::printf("W0 CHARGE %s\n", bad ? "FAIL" : "PASS"); return bad != 0;
}
