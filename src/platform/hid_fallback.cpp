#include "platform/hid.h"
#include "core/timer.h"
#include <SDL.h>

namespace fs {

namespace {

// Ось -32768..32767 → 1000..2000, центр 1500.
i16 axis_centered(i32 v) {
    if (v < -32768) v = -32768;
    if (v > 32767) v = 32767;
    return static_cast<i16>(1500 + v * 500 / 32768);
}

// Нецентрированная ось (газ): вверх (-32768) → 2000, вниз (32767) → 1000.
i16 axis_throttle(i32 v) {
    if (v < -32768) v = -32768;
    if (v > 32767) v = 32767;
    return static_cast<i16>(1000 + (32767 - v) * 1000 / 65535);
}

// A4-09: fallback на SDL Gamepad, когда raw HID пульт не найден.
// Порядок каналов тот же CRSF Mode 2, что у HID.
class GamepadHid final : public IHid {
public:
    GamepadHid() : gc_(nullptr), seq_(0) {}

    bool open() override {
        if (gc_) return true;
        if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) return false;
        for (int i = 0; i < SDL_NumJoysticks(); ++i) {
            if (!SDL_IsGameController(i)) continue;
            gc_ = SDL_GameControllerOpen(i);
            if (gc_) break;
        }
        return gc_ != nullptr;
    }

    void close() override {
        if (gc_) {
            SDL_GameControllerClose(gc_);
            gc_ = nullptr;
        }
    }

    bool poll(StickSample& out) override {
        if (!gc_) return false;
        SDL_GameControllerUpdate();
        // Mode 2: CH1=Roll (правый X), CH2=Pitch (правый Y, вверх = +),
        // CH3=Throttle (левый Y), CH4=Yaw (левый X).
        out.ch[0] = axis_centered(SDL_GameControllerGetAxis(gc_, SDL_CONTROLLER_AXIS_RIGHTX));
        out.ch[1] = axis_centered(-static_cast<i32>(
            SDL_GameControllerGetAxis(gc_, SDL_CONTROLLER_AXIS_RIGHTY)));
        out.ch[2] = axis_throttle(SDL_GameControllerGetAxis(gc_, SDL_CONTROLLER_AXIS_LEFTY));
        out.ch[3] = axis_centered(SDL_GameControllerGetAxis(gc_, SDL_CONTROLLER_AXIS_LEFTX));
        for (u32 i = 4; i < 16; ++i) out.ch[i] = 1500;
        u32 btn = 0;
        btn |= SDL_GameControllerGetButton(gc_, SDL_CONTROLLER_BUTTON_A) ? 0x0001u : 0u;
        btn |= SDL_GameControllerGetButton(gc_, SDL_CONTROLLER_BUTTON_B) ? 0x0002u : 0u;
        btn |= SDL_GameControllerGetButton(gc_, SDL_CONTROLLER_BUTTON_X) ? 0x0004u : 0u;
        btn |= SDL_GameControllerGetButton(gc_, SDL_CONTROLLER_BUTTON_Y) ? 0x0008u : 0u;
        out.buttons = btn;
        // A4-21: геймпад уже отдаёт логический AETR-порядок — это не отчёт
        // пульта, раскладка неизвестна (axis mapping к нему не применяется).
        out.axis_count = 8;
        out.layout = HID_LAYOUT_UNKNOWN;
        out.t_us = timer_now_us();
        out.seq = ++seq_;
        return true;
    }

    const char* name() const override { return "sdl-gamepad-fallback"; }

private:
    SDL_GameController* gc_;
    u8 seq_;
};

} // namespace

IHid* hid_create_fallback() { return new GamepadHid(); }

} // namespace fs
