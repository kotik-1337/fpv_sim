#include "platform/input_emulator.h"
#include <SDL.h>
#include <cstdio>
#include <cstring>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

int main() {
    u8 keys[SDL_NUM_SCANCODES];
    i16 ch[4];

    std::memset(keys, 0, sizeof(keys));
    emulator_targets(keys, ch);
    CHECK(ch[0] == 1500 && ch[1] == 1500 && ch[2] == 1000 && ch[3] == 1500);

    std::memset(keys, 0, sizeof(keys));
    keys[SDL_SCANCODE_UP] = 1;
    keys[SDL_SCANCODE_D] = 1;
    keys[SDL_SCANCODE_W] = 1;
    keys[SDL_SCANCODE_E] = 1;
    emulator_targets(keys, ch);
    CHECK(ch[0] == 2000);   // roll right (D)
    CHECK(ch[1] == 2000);   // pitch stick up (W)
    CHECK(ch[2] == 2000);   // throttle up (Up)
    CHECK(ch[3] == 2000);   // yaw right (E)

    std::memset(keys, 0, sizeof(keys));
    keys[SDL_SCANCODE_DOWN] = 1;
    keys[SDL_SCANCODE_A] = 1;
    keys[SDL_SCANCODE_S] = 1;
    keys[SDL_SCANCODE_Q] = 1;
    emulator_targets(keys, ch);
    CHECK(ch[0] == 1000 && ch[1] == 1000 && ch[2] == 1000 && ch[3] == 1000);

    CHECK(EMU_STEP > 0 && EMU_STEP < 2000);
    if (failures) {
        std::printf("test_input: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_input: PASS\n");
    return 0;
}
