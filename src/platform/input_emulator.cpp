#include "platform/input_emulator.h"
#include "platform/hid.h"
#include "core/timer.h"
#include "core/math.h"
#include <SDL.h>
#include <cstring>
#include <algorithm>

namespace fs {

void emulator_targets(const u8* keys, i16 out[4]) {
    // Mode 2: CH1=Roll (правый стик X), CH2=Pitch (правый Y),
    // CH3=Throttle (левый Y), CH4=Yaw (левый X).
    // WASD — левый стик, IJKL — правый. Стрелки не трогаем: они уходят
    // камере (FOV/tilt, задача Agent 3).
    i16 t[4] = {1500, 1500, 1000, 1500};
    if (keys[SDL_SCANCODE_W])     t[2] = 2000;   // газ вверх
    if (keys[SDL_SCANCODE_S])     t[2] = 1000;   // газ вниз
    if (keys[SDL_SCANCODE_A])     t[3] = 1000;   // yaw влево
    if (keys[SDL_SCANCODE_D])     t[3] = 2000;   // yaw вправо
    if (keys[SDL_SCANCODE_I])     t[1] = 2000;   // pitch: нос вниз
    if (keys[SDL_SCANCODE_K])     t[1] = 1000;   // pitch: нос вверх
    if (keys[SDL_SCANCODE_J])     t[0] = 1000;   // roll влево
    if (keys[SDL_SCANCODE_L])     t[0] = 2000;   // roll вправо
    std::memcpy(out, t, sizeof(t));
}

namespace {

class EmulatorHid : public IHid {
public:
    EmulatorHid() : seq_(0), last_us_(0) {
        for (u32 i = 0; i < 8; ++i) cur_[i] = 1500;
        cur_[2] = 1000;   // CH3 — газ в нуле (Mode 2)
        last_us_ = timer_now_us();
    }
    bool open() override { return true; }
    void close() override {}
    bool poll(StickSample& out) override {
        const u8* keys = SDL_GetKeyboardState(nullptr);
        if (!keys) return false;
        // BUG-05: рамп по времени, а не по частоте вызова — одинаково при
        // опросе раз в кадр (60 Гц) и раз в физический шаг (1 кГц).
        const u64 now = timer_now_us();
        const f32 dt_s = (last_us_ == 0) ? 0.0f :
                         static_cast<f32>(now - last_us_) * 1e-6f;
        last_us_ = now;
        const f32 step = 1500.0f * clampf(dt_s, 0.0f, 0.05f);   // ~0.33 с полный ход
        i16 target[4];
        emulator_targets(keys, target);
        for (u32 i = 0; i < 4; ++i) {
            const f32 d = static_cast<f32>(target[i]) - static_cast<f32>(cur_[i]);
            const f32 mv = clampf(d, -step, step);
            cur_[i] = static_cast<i16>(static_cast<f32>(cur_[i]) + mv);
            out.ch[i] = cur_[i];
        }
        for (u32 i = 4; i < 16; ++i) out.ch[i] = 1500;
        out.t_us = timer_now_us();
        out.buttons = 0;
        // A4-21: эмулятор уже отдаёт логический AETR-порядок (не отчёт пульта).
        out.axis_count = 8;
        out.layout = HID_LAYOUT_UNKNOWN;
        out.seq = ++seq_;
        return true;
    }
    const char* name() const override { return "keyboard-emulator"; }
private:
    i16 cur_[8];
    u8 seq_;
    u64 last_us_;
};

} // namespace

IHid* hid_create_emulator() { return new EmulatorHid(); }

} // namespace fs
