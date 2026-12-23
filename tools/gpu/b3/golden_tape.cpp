// tools/gpu/b3/golden_tape.cpp -- the 42 golden windows as a tape win.cpp reads: movecheck's own loader, then Save.   golden_tape <golden_move.txt> <out.windows>
#define main movecheck_main
#include "gpu/movecheck/movecheck_host.cpp"
#undef main
int main(int ac, char** av) { if (ac < 3) return 2; g_out = stderr; Tape t; const auto want = AddGolden(t, av[1]); if (!t.Save(av[2])) return 1; std::printf("%zu windows\n", want.size()); return 0; }
