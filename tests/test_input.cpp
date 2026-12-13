#include "platform/input_emulator.h"
#include <SDL.h>
#include <cstdio>
#include <cstring>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

namespace {

u8 keys[SDL_NUM_SCANCODES];

void clear_keys() { std::memset(keys, 0, sizeof(keys)); }

// Покой Mode 2: стики в центре, газ в нуле.
void expect_neutral(const char* what) {
    i16 ch[4];
    emulator_targets(keys, ch);
    if (ch[0] != 1500 || ch[1] != 1500 || ch[2] != 1000 || ch[3] != 1500) {
        std::printf("FAIL %s: not neutral (%d %d %d %d)\n", what, ch[0], ch[1], ch[2], ch[3]);
        ++failures;
    }
}

struct KeyCase { SDL_Scancode code; int channel; i16 value; const char* name; };

} // namespace

int main() {
    i16 ch[4];

    clear_keys();
    emulator_targets(keys, ch);
    CHECK(ch[0] == 1500 && ch[1] == 1500 && ch[2] == 1000 && ch[3] == 1500);

    // Каждая новая клавиша по отдельности: канал, направление, остальные в покое.
    // После отпускания всё возвращается в покой.
    const KeyCase cases[] = {
        {SDL_SCANCODE_W, 2, 2000, "W throttle up"},
        {SDL_SCANCODE_S, 2, 1000, "S throttle down"},
        {SDL_SCANCODE_A, 3, 1000, "A yaw left"},
        {SDL_SCANCODE_D, 3, 2000, "D yaw right"},
        {SDL_SCANCODE_I, 1, 2000, "I pitch nose down"},
        {SDL_SCANCODE_K, 1, 1000, "K pitch nose up"},
        {SDL_SCANCODE_J, 0, 1000, "J roll left"},
        {SDL_SCANCODE_L, 0, 2000, "L roll right"},
    };
    for (const KeyCase& c : cases) {
        clear_keys();
        keys[c.code] = 1;
        emulator_targets(keys, ch);
        CHECK(ch[c.channel] == c.value);
        for (int i = 0; i < 4; ++i)
            if (i != c.channel) CHECK(ch[i] == (i == 2 ? 1000 : 1500));
        clear_keys();
        expect_neutral(c.name);
    }

    // A/D больше не roll: CH1 остаётся в центре.
    clear_keys();
    keys[SDL_SCANCODE_A] = 1;
    emulator_targets(keys, ch);
    CHECK(ch[0] == 1500);
    keys[SDL_SCANCODE_A] = 0;
    keys[SDL_SCANCODE_D] = 1;
    emulator_targets(keys, ch);
    CHECK(ch[0] == 1500);

    // Стрелки больше не управляют стиками (уходят камере: FOV/tilt, Agent 3).
    const SDL_Scancode arrows[] = {
        SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT,
    };
    for (SDL_Scancode a : arrows) {
        clear_keys();
        keys[a] = 1;
        expect_neutral("arrow key");
    }

    // Старые Q/E (yaw) тоже свободны.
    clear_keys();
    keys[SDL_SCANCODE_Q] = 1;
    keys[SDL_SCANCODE_E] = 1;
    expect_neutral("Q/E");

    CHECK(EMU_STEP > 0 && EMU_STEP < 2000);
    if (failures) {
        std::printf("test_input: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_input: PASS\n");
    return 0;
}
