#include "sim/loop.h"
#include <cstdlib>
#include <cstring>

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--no-vsync") == 0) {
            fs::sim_set_vsync(false);
        } else if (std::strncmp(argv[i], "--bench=", 8) == 0) {
            fs::sim_set_bench_seconds(static_cast<fs::u32>(std::atoi(argv[i] + 8)));
        } else if (std::strcmp(argv[i], "--hud=0") == 0) {
            fs::sim_set_hud(false);
        }
    }
    fs::sim_run();
    return 0;
}
