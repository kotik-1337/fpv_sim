#include "platform/input_emulator.h"
#include "platform/hid.h"
#include "core/timer.h"
#include <SDL.h>
#include <cstring>
#include <algorithm>

namespace fs {

void emulator_targets(const u8* keys, i16 out[4]) {
    // Mode 2: CH1=Roll (правый стик X), CH2=Pitch (правый Y),
    // CH3=Throttle (левый Y), CH4=Yaw (левый X).
    i16 t[4] = {1500, 1500, 1000, 1500};
    if (keys[SDL_SCANCODE_D])     t[0] = 2000;   // roll right
    if (keys[SDL_SCANCODE_A])     t[0] = 1000;   // roll left
    if (keys[SDL_SCANCODE_W])     t[1] = 2000;   // правый стик вверх (pitch forward)
    if (keys[SDL_SCANCODE_S])     t[1] = 1000;   // правый стик вниз (pitch back)
    if (keys[SDL_SCANCODE_UP])    t[2] = 2000;   // throttle up
    if (keys[SDL_SCANCODE_DOWN])  t[2] = 1000;
    if (keys[SDL_SCANCODE_Q])     t[3] = 2000;   // yaw right
    if (keys[SDL_SCANCODE_E])     t[3] = 1000;   // yaw left
    std::memcpy(out, t, sizeof(t));
}

namespace {

class EmulatorHid : public IHid {
public:
    EmulatorHid() : seq_(0) {
        for (u32 i = 0; i < 8; ++i) cur_[i] = 1500;
        cur_[2] = 1000;   // CH3 — газ в нуле (Mode 2)
    }
    bool open() override { return true; }
    void close() override {}
    bool poll(StickSample& out) override {
        const u8* keys = SDL_GetKeyboardState(nullptr);
        if (!keys) return false;
        i16 target[4];
        emulator_targets(keys, target);
        for (u32 i = 0; i < 4; ++i) {
            if (cur_[i] < target[i]) cur_[i] = static_cast<i16>(std::min<i16>(cur_[i] + EMU_STEP, target[i]));
            else if (cur_[i] > target[i]) cur_[i] = static_cast<i16>(std::max<i16>(cur_[i] - EMU_STEP, target[i]));
            out.ch[i] = cur_[i];
        }
        for (u32 i = 4; i < 8; ++i) out.ch[i] = 1500;
        out.t_us = timer_now_us();
        out.buttons = 0;
        out.seq = ++seq_;
        return true;
    }
    const char* name() const override { return "keyboard-emulator"; }
private:
    i16 cur_[8];
    u8 seq_;
};

} // namespace

IHid* hid_create_emulator() { return new EmulatorHid(); }

} // namespace fs
