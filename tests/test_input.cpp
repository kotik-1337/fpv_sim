#include "platform/hid.h"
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

// A6-16: проверка рантайм-пути EmulatorHid::poll → StickSample через IHid*,
// а не только чистой emulator_targets. SDL_GetKeyboardState отдаёт указатель
// на внутренний (не const) массив состояния клавиатуры, поэтому в тесте без
// окна клавишу можно «нажать» напрямую.
u8* sdl_keys() { return const_cast<u8*>(SDL_GetKeyboardState(nullptr)); }

i16 neutral(u32 channel) { return channel == 2 ? 1000 : 1500; }

struct PollCase {
    SDL_Scancode key;
    int moving;   // канал, который должен уехать от нейтрали (-1 = не проверять)
    int dir;      // ожидаемое направление движения
    int frozen;   // канал старого маппинга: обязан остаться в нейтрали
    const char* name;
};

void test_poll_mapping() {
    CHECK(sdl_keys() != nullptr);
    if (!sdl_keys()) return;
    const PollCase cases[] = {
        // A4-12: новые клавиши двигают свой канал, старый канал заморожен.
        {SDL_SCANCODE_W, 2, +1, 1, "W: throttle up, not pitch"},
        {SDL_SCANCODE_A, 3, -1, 0, "A: yaw left, not roll"},
        {SDL_SCANCODE_D, 3, +1, 0, "D: yaw right, not roll"},
        {SDL_SCANCODE_I, 1, +1, 2, "I: pitch, not throttle"},
        {SDL_SCANCODE_K, 1, -1, 2, "K: pitch, not throttle"},
        {SDL_SCANCODE_J, 0, -1, 3, "J: roll, not yaw"},
        {SDL_SCANCODE_L, 0, +1, 3, "L: roll, not yaw"},
        // A4-12: старые клавиши не трогают стики вовсе.
        {SDL_SCANCODE_UP,   -1, 0, 2, "UP: camera only, not throttle"},
        {SDL_SCANCODE_DOWN, -1, 0, 2, "DOWN: camera only, not throttle"},
        {SDL_SCANCODE_Q,    -1, 0, 3, "Q: free, not yaw"},
        {SDL_SCANCODE_E,    -1, 0, 3, "E: free, not yaw"},
    };
    for (const PollCase& c : cases) {
        IHid* hid = hid_create_emulator();
        CHECK(hid != nullptr);
        if (!hid) continue;
        CHECK(hid->open());
        CHECK(std::strcmp(hid->name(), "keyboard-emulator") == 0);

        u8* k = sdl_keys();
        std::memset(k, 0, SDL_NUM_SCANCODES);
        k[c.key] = 1;

        bool all_ok = true, frozen_ok = true, moved = false, seq_ok = true;
        StickSample s{};
        u8 prev_seq = 0;
        for (int i = 0; i < 10; ++i) {
            SDL_Delay(2);
            all_ok = hid->poll(s) && all_ok;
            for (u32 ch = 0; ch < 8; ++ch)
                all_ok = all_ok && s.ch[ch] >= 1000 && s.ch[ch] <= 2000;
            all_ok = all_ok && s.ch[4] == 1500 && s.ch[7] == 1500;
            // A4-21: эмулятор заполняет v2-поля и не оставляет мусора в ch[8..15].
            all_ok = all_ok && s.axis_count == 8 && s.layout == HID_LAYOUT_UNKNOWN;
            for (u32 ch = 8; ch < 16; ++ch) all_ok = all_ok && s.ch[ch] == 1500;
            frozen_ok = frozen_ok && s.ch[c.frozen] == neutral(static_cast<u32>(c.frozen));
            if (c.moving >= 0) {
                const int d = s.ch[c.moving] - neutral(static_cast<u32>(c.moving));
                moved = moved || d * c.dir > 0;
            } else {
                for (u32 ch = 0; ch < 4; ++ch)
                    frozen_ok = frozen_ok && s.ch[ch] == neutral(ch);
            }
            if (i > 0) seq_ok = seq_ok && s.seq == static_cast<u8>(prev_seq + 1);
            prev_seq = s.seq;
        }
        CHECK(all_ok);
        CHECK(frozen_ok);
        CHECK(seq_ok);
        if (c.moving >= 0) CHECK(moved);

        std::memset(k, 0, SDL_NUM_SCANCODES);
        hid->close();
        delete hid;
    }
}

// S = газ вниз: после подъёма газа W канал CH3 обязан поехать обратно,
// а не остаться на месте (старый маппинг уводил S в pitch).
void test_poll_throttle_down() {
    CHECK(sdl_keys() != nullptr);
    if (!sdl_keys()) return;
    IHid* hid = hid_create_emulator();
    CHECK(hid != nullptr);
    if (!hid) return;
    CHECK(hid->open());
    u8* k = sdl_keys();
    std::memset(k, 0, SDL_NUM_SCANCODES);
    StickSample s{};
    k[SDL_SCANCODE_W] = 1;
    for (int i = 0; i < 10; ++i) { SDL_Delay(2); CHECK(hid->poll(s)); }
    const i16 up = s.ch[2];
    CHECK(up > 1000);
    k[SDL_SCANCODE_W] = 0;
    k[SDL_SCANCODE_S] = 1;
    for (int i = 0; i < 10; ++i) { SDL_Delay(2); CHECK(hid->poll(s)); }
    CHECK(s.ch[2] < up);
    CHECK(s.ch[1] == 1500);   // pitch не тронут
    std::memset(k, 0, SDL_NUM_SCANCODES);
    hid->close();
    delete hid;
}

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

    // A6-16: рантайм-путь poll требует инициализированного SDL.
    // В ctest нет дисплея → dummy-видеодрайвер (клавиатурное состояние
    // доступно и без окна).
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 0);
    if (SDL_Init(SDL_INIT_VIDEO) == 0) {
        test_poll_mapping();
        test_poll_throttle_down();
        SDL_Quit();
    } else {
        std::printf("FAIL SDL_Init(VIDEO): %s\n", SDL_GetError());
        ++failures;
    }

    if (failures) {
        std::printf("test_input: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_input: PASS\n");
    return 0;
}
