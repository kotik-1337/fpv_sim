#include "sim/loop.h"
#include "sim/stepper.h"
#include "sim/replay.h"
#include "core/platform.h"
#include "core/timer.h"
#include "core/constants.h"
#include "core/math.h"
#include "platform/hid.h"
#include "platform/hid_hotplug.h"
#include "platform/input_queue.h"
#include "platform/mouse.h"
#include "fc/fc_api.h"
#include "physics/physics.h"
#include "physics/collision.h"
#include "world/track.h"
#include "world/lap.h"
#include "world/gate_pass.h"
#include "world/world_gen.h"
#include "world/loc_dsl.h"
#include "world/world_bake.h"
#include "world/terrain.h"
#include "render/scene.h"
#include "render/camera.h"
#include "render/gfx.h"
#include "render/hud.h"
#include "ui/ui.h"
#include "sim/autotune.h"
#include "config/drone_profile.h"
#include "config/radio_calibration.h"
#include "ui/calibration.h"
#include "audio/synth.h"
#include <SDL.h>
#include <SDL_opengl.h>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

namespace fs {

namespace {
FrameStats g_stats = {0, 0, 0, 0, 0, 0, 0, 1.0f};
FixedStepper g_stepper;
bool g_vsync = true;
bool g_hud_visible = true;
bool g_armed = false;
bool g_quit = false;   // A5-14: выход по пункту QUIT меню
bool g_prev_f1 = false;
bool g_prev_f3 = false;
bool g_prev_space = false;
bool g_prev_f4 = false;
bool g_prev_esc = false;
bool g_prev_tab = false;
bool g_prev_enter = false;
bool g_prev_left = false, g_prev_right = false, g_prev_up = false, g_prev_down = false;
char g_autotune_status[96] = {0};
f32 g_prev_speed = 0.0f;
// A5-23: фронт вспышки lap-индикации → событие звука ворот.
f32 g_prev_lap_flash = 0.0f;
u32 g_lap_flash_key = 0xFFFFFFFFu;
u32 g_scene_tex[2] = {0,0}, g_scene_fbo[2] = {0,0}, g_post_vbo = 0;
u32 g_frame_idx = 0;
u32 g_bench_seconds = 0;
IHid* g_hid = nullptr;
IHid* g_fallback = nullptr;   // A4-15: наш запасной источник (gamepad → эмулятор)
StickSample g_sample{};
// A4-05: HID-выборка с timestamp кладётся в SPSC-очередь, а физический шаг
// забирает из неё ближайший по времени образец (ТЗ §6.1). Потребитель один —
// главный цикл, поэтому InputQueue без блокировок.
constexpr u32 INPUT_QUEUE_CAP = 64;
constexpr u32 INPUT_POLLS_PER_STEP = 4;   // за шаг 1 кГц — до 4 кГц опроса устройства
InputPipeline<INPUT_QUEUE_CAP> g_input;
Track g_track;
CollisionWorld g_world;

// TASK-15r: replay/record входа. Буфер фиксированного размера (BSS, без heap).
u8 g_replay_buf[REPLAY_BYTES_MAX];
ReplayRecorder g_replay_rec;
ReplayPlayer g_replay_pl;
const char* g_replay_path = nullptr;
bool g_replay_record_requested = false;
bool g_replay_recording = false;
bool g_replay_playing = false;
bool g_replay_reset_pending = false;

// A3-20: мир A9-07 генерируется один раз на старте из одного потока.
// Буфер builder'а статический (BSS, без heap), как требует контракт [1]..[6].
WorldVertex g_world_verts[MAX_VERTS];
WorldBuilder g_world_builder;
bool g_world_active = false;   // true = мир A9-07, false = старый fallback
bool g_radio_connected = false;   // A4-04: источник ввода — не клавиатурный эмулятор
char g_radio_status[96] = {0};    // A4-15: последнее событие пульта для заголовка
u64 g_radio_status_until = 0;
Vec3 g_spawn = {0.0f, 0.0f, 1.0f};
Quat g_spawn_q = {1.0f, 0.0f, 0.0f, 0.0f};

// A4-13/A4-14: локация из `.loc`-файла и hot reload по mtime+size.
const char* g_loc_path = nullptr;
bool g_loc_watch = false;
LocationDesc g_location;
i64 g_loc_mtime = 0;
u32 g_loc_size = 0;
u64 g_loc_poll_us = 0;
char g_loc_status[64] = {0};
u64 g_loc_status_until = 0;

u64 g_last = 0, g_hud_start = 0, g_bench_start = 0;
u32 g_frames = 0, g_ticks = 0;
u64 g_bench_frames = 0, g_bench_ticks = 0;

// A4-21: логический вид семпла (axis mapping) для UI/HUD/калибровки и FC.
// Эмулятор и SDL gamepad уже отдают логический AETR-порядок (layout UNKNOWN) —
// их не переставляем; отчёты пульта (classic/advanced) и replay с layout
// проходят через hid_axis_map().
StickSample logical_sample(const StickSample& s) {
    if (s.layout != HID_LAYOUT_CLASSIC && s.layout != HID_LAYOUT_ADVANCED) return s;
    StickSample out;
    hid_axis_map_apply(hid_axis_map(), s, out);
    return out;
}

FCInput make_fc_input(const BodyState& s, u32 tick) {
    FCInput in{};
    for (u32 a = 0; a < 3; ++a) {
        in.gyro[a] = (a == 0) ? s.w.x : ((a == 1) ? s.w.y : s.w.z);
    }
    // CRSF/EdgeTX classic: CH1=Roll, CH2=Pitch, CH3=Throttle, CH4=Yaw (Mode 2).
    // A4-21: порядок каналов не фиксирован AETR: axis mapping переставляет
    // каналы отчёта в логические оси до калибровки (A7-12-F04).
    // A2-15: к реальному пульту применяется сохранённая калибровка; без неё
    // пульт не управляет (гейт; экран калибровки — A5-25). Клавиатурный
    // эмулятор уже отдаёт нормированные 1000..2000 — его не калибруем.
    const StickSample logical = logical_sample(g_sample);
    const DroneProfile& prof = drone_profile_current();
    if (g_radio_connected && !prof.radio_cal_valid && !g_replay_playing) {
        in.rc[0] = in.rc[1] = in.rc[2] = in.rc[3] = 0.0f;   // нейтраль до калибровки
    } else if ((g_radio_connected || g_replay_playing) && prof.radio_cal_valid) {
        f32 rc[CAL_AXES];
        cal_apply(prof.radio_cal, logical, rc);
        in.rc[0] = rc[CAL_THROTTLE];
        in.rc[1] = rc[CAL_ROLL];
        in.rc[2] = rc[CAL_PITCH];
        in.rc[3] = rc[CAL_YAW];
    } else {
        in.rc[0] = static_cast<f32>(logical.ch[2] - 1000) / 1000.0f;  // throttle
        in.rc[1] = static_cast<f32>(logical.ch[0] - 1500) / 500.0f;  // roll
        in.rc[2] = static_cast<f32>(logical.ch[1] - 1500) / 500.0f;  // pitch
        in.rc[3] = static_cast<f32>(logical.ch[3] - 1500) / 500.0f;  // yaw
    }
    in.vbat = s.vbat;
    for (u32 i = 0; i < 4; ++i) in.rpm[i] = s.motor[i].rpm();
    in.armed = g_armed ? 1u : 0u;
    in.tick = tick;
    return in;
}

// TASK-15r: финализация и сохранение записи (native- и WASM-ветки выхода).
void replay_finish() {
    if (!g_replay_recording) return;
    g_replay_recording = false;
    if (!replay_record_end(g_replay_rec)) {
        std::fprintf(stderr, "[replay] запись отброшена: переполнение буфера\n");
        return;
    }
    const u32 bytes = replay_record_bytes(g_replay_rec);
    const bool ok = replay_save_file(g_replay_path, g_replay_buf, bytes);
    std::fprintf(stderr, "[replay] %s %s: %u frames, %u bytes, hash %016llx\n",
                 ok ? "saved" : "save FAILED", g_replay_path,
                 replay_record_frames(g_replay_rec), bytes,
                 static_cast<unsigned long long>(replay_record_hash(g_replay_rec)));
}

// TASK-15r: хэш конечного состояния для сверки записи и воспроизведения.
void replay_report_hash() {
    if (!g_replay_playing && !g_replay_recording) return;
    std::fprintf(stderr, "[replay] final state hash %016llx tick %llu\n",
                 static_cast<unsigned long long>(replay_state_hash()),
                 static_cast<unsigned long long>(phys_state().tick));
}

// Нейтраль Mode 2 до первого отчёта источника: центр стиков, газ в нуле.
void sample_neutral(StickSample& s) {
    s = StickSample{};
    for (u32 i = 0; i < 16; ++i) s.ch[i] = 1500;
    s.ch[2] = 1000;
    s.axis_count = 8;
    s.layout = HID_LAYOUT_UNKNOWN;
}

// A4-15: fallback-цепочка (SDL Gamepad → клавиатурный эмулятор) остаётся во
// владении главного цикла; пультом владеет hot plug-менеджер (hid_hotplug).
IHid* create_fallback_input() {
    IHid* h = hid_create_fallback();
    if (h && !h->open()) {
        delete h;
        h = nullptr;
    }
    if (!h) {
        h = hid_create_emulator();
        if (h) h->open();
    }
    return h;
}

void set_radio_status(const char* what, const HidDeviceInfo& info) {
    const char* name = info.product[0] ? info.product : "hid";
    std::snprintf(g_radio_status, sizeof(g_radio_status), "%s %s", what, name);
    g_radio_status_until = timer_now_us() + 5000000ull;
}

// A4-15: начальный ввод: пульт из hot plug-менеджера, иначе fallback.
// Вызывается после инициализации окна (fallback использует SDL).
void init_input() {
    hid_hotplug_init();
    HidDeviceInfo info{};
    hid_poll_events(&info);
    if (hid_connected()) {
        g_hid = hid_hotplug_input();
        g_radio_connected = true;
        set_radio_status("radio:", info);
    }
    if (!g_hid) {
        g_fallback = create_fallback_input();
        g_hid = g_fallback;
    }
    if (g_hid) std::fprintf(stderr, "[sim] input: %s\n", g_hid->name());
}

// A4-15: hot plug раз в кадр. Событие только уведомляет: состояние ввода
// всегда перечитывается из менеджера. При отключении очередь ввода
// очищается, стики уходят в нейтраль до первого образца fallback.
void update_input_hotplug() {
    HidDeviceInfo info{};
    const u32 ev = hid_poll_events(&info);
    if (!ev) return;
    if (ev == HID_EVT_DISCONNECTED) {
        g_input.clear();
        sample_neutral(g_sample);
        set_radio_status("radio off", info);
    } else {
        set_radio_status("radio on", info);
    }
    g_radio_connected = hid_connected();
    if (g_radio_connected) {
        if (IHid* h = hid_hotplug_input()) g_hid = h;
    } else {
        if (!g_fallback) g_fallback = create_fallback_input();
        g_hid = g_fallback;
    }
}

// A4-15: пульт принадлежит менеджеру, fallback — циклу; удаляем каждого
// владельца ровно один раз.
void shutdown_input() {
    hid_hotplug_shutdown();
    g_hid = nullptr;
    delete g_fallback;
    g_fallback = nullptr;
}

// A4-14: подпись файла локации для hot reload. Берём mtime+size: секундной
// точности mtime достаточно для ручных правок, размер ловит быстрые сохранения.
bool loc_file_sig(const char* path, i64& mtime, u32& size) {
    if (!path) return false;
    struct stat st;
    if (stat(path, &st) != 0) return false;
    mtime = static_cast<i64>(st.st_mtime);
    size = static_cast<u32>(st.st_size);
    return true;
}

void set_loc_status(const char* text) {
    std::snprintf(g_loc_status, sizeof(g_loc_status), "%s", text);
    g_loc_status_until = timer_now_us() + 3000000ull;
}

// GL-ресурсы, которыми владеет главный цикл: FBO сцены и квад пост-прохода.
// Вынесено отдельно: hot reload пересоздаёт их после gfx_shutdown/gfx_init.
void create_frame_gl() {
    struct PV { f32 p[3], n[3], uv[2], c[3]; };
    const PV quad[6] = {
        {{-1,-1,0},{0,0,1},{0,0},{1,1,1}}, {{1,-1,0},{0,0,1},{1,0},{1,1,1}},
        {{1, 1,0},{0,0,1},{1,1},{1,1,1}}, {{-1,-1,0},{0,0,1},{0,0},{1,1,1}},
        {{1, 1,0},{0,0,1},{1,1},{1,1,1}}, {{-1, 1,0},{0,0,1},{0,1},{1,1,1}}
    };
    g_post_vbo = gfx_vbo(quad, sizeof(quad));
    for (u32 i = 0; i < 2; ++i) {
        g_scene_tex[i] = gfx_texture_empty(1280, 720);
        g_scene_fbo[i] = gfx_fbo_create(g_scene_tex[i], 1280, 720, true);
    }
}

// A4-14: полная пересборка мира и GL-ресурсов после правки `.loc`.
// Используется существующий путь shutdown/init: gfx_shutdown освобождает
// VBO/текстуры/FBO/шейдеры, gfx_init создаёт программу заново, render_init
// перезаливает статику и атлас, create_frame_gl/hud_init восстанавливают
// ресурсы цикла. Ошибка на любом шаге останавливает приложение (мир уже
// невозможно отрисовать старыми ID).
bool reload_world() {
    const u64 t0 = timer_now_us();
    render_shutdown();
    if (!gfx_init(1280, 720)) {
        std::fprintf(stderr, "[loc] gfx re-init failed\n");
        g_quit = true;
        return false;
    }
    world_builder_init(g_world_builder, g_world_verts, MAX_VERTS);
    g_world_active = world_generate(g_location, g_track, g_world_builder);
    if (!g_world_active) {
        std::fprintf(stderr, "[loc] world_generate failed\n");
        g_quit = true;
        return false;
    }
    phys_init(&world_bake_collision());
    g_spawn = g_track.spawn;
    g_spawn_q = g_track.spawn_q;
    const f32 ground = world_height_at(g_spawn.x, g_spawn.y);
    g_spawn.z = clampf(g_spawn.z, ground + 0.5f, ground + 2.0f);
    if (!render_init(g_track)) {
        std::fprintf(stderr, "[loc] render_init failed\n");
        g_quit = true;
        return false;
    }
    create_frame_gl();
    hud_init();
    phys_reset(g_spawn, g_spawn_q);
    fc_reset();
    const u64 ms = (timer_now_us() - t0) / 1000ull;
    char status[64];
    std::snprintf(status, sizeof(status), "loc reloaded %llu ms",
                  static_cast<unsigned long long>(ms));
    set_loc_status(status);
    std::fprintf(stderr, "[loc] reloaded \"%s\" hash=0x%016llX in %llu ms\n",
                 g_location.name,
                 static_cast<unsigned long long>(loc_hash(g_location)),
                 static_cast<unsigned long long>(ms));
    return true;
}

// A4-14: раз в 250 мс проверяем mtime+size; ошибка разбора оставляет
// старый мир и печатает файл:строку.
void maybe_reload_location(u64 now) {
    if (!g_loc_watch || !g_loc_path) return;
    if (now - g_loc_poll_us < 250000ull) return;
    g_loc_poll_us = now;
    i64 mtime = 0;
    u32 size = 0;
    if (!loc_file_sig(g_loc_path, mtime, size)) return;  // файл пересоздаётся редактором
    if (mtime == g_loc_mtime && size == g_loc_size) return;
    g_loc_mtime = mtime;
    g_loc_size = size;
    LocationDesc next;
    LocError e;
    if (!loc_parse_file(g_loc_path, next, e)) {
        char text[LOC_PATH_MAX + LOC_MSG_MAX];
        std::fprintf(stderr, "[loc] reload failed, старый мир сохранён: %s\n",
                     loc_error_string(e, text, sizeof text));
        set_loc_status("loc reload FAILED");
        return;
    }
    g_location = next;
    reload_world();
}
}

void sim_set_vsync(bool enabled) { g_vsync = enabled; }
void sim_set_bench_seconds(u32 seconds) { g_bench_seconds = seconds; }
void sim_set_hud(bool enabled) { g_hud_visible = enabled; }
void sim_set_replay(const char* path, bool record) {
    g_replay_path = path;
    g_replay_record_requested = record;
}
void sim_set_location(const char* path, bool watch) {
    g_loc_path = path;
    g_loc_watch = watch;
}

// A5-23: звук ворот по lap-индикации. Новая вспышка (значение выросло или
// сменились ворота/вид) - одно событие PASS/WRONG; очередь в audio ограничена,
// а WRONG приоритетнее PASS, поэтому серия событий не засоряет канал.
void pump_gate_sound() {
    const f32 flash = lap_flash();
    const u32 gate = lap_flash_gate();
    const u8 kind = lap_flash_kind();
    const u32 key = (gate << 8) | kind;
    if (flash > 0.0f && (flash > g_prev_lap_flash || key != g_lap_flash_key)) {
        if (kind == GATE_PASS_BACKWARD) audio_gate_wrong();
        else audio_gate_pass();
    }
    g_prev_lap_flash = flash;
    g_lap_flash_key = (flash > 0.0f) ? key : 0xFFFFFFFFu;
}

static void sim_frame() {
    const u64 now = timer_now_us();
    const f64 delta = static_cast<f64>(now - g_last) * 1e-6;
    g_last = now;

    // A4-14: hot reload `.loc` в dev-режиме (--loc-watch).
    if (g_loc_watch) maybe_reload_location(now);

    // A4-15: hot plug пульта до UI и физики: disconnect → нейтраль/fallback,
    // connect → открытый пульт (replay ввод не использует, но состояние
    // обновляется для индикации).
    update_input_hotplug();

    const u64 render_start = now;
    u32 win_w = 1280, win_h = 720;
    platform_window_size(&win_w, &win_h);   // BUG-11

    // A5-14: UI-ввод кадра: мышь из platform_mouse_poll() + edge-события клавиш.
    UiInput ui_in{};
    {
        // BUG-05: HID опрашивается в physics-шаге ниже; здесь только клавиши-переключатели
        const u8* keys = SDL_GetKeyboardState(nullptr);
        const bool ui_open = ui_has_screen();
        if (keys && keys[SDL_SCANCODE_R] && !g_replay_playing) {
            phys_reset(g_spawn, g_spawn_q);
            fc_reset();
            g_replay_reset_pending = true;   // TASK-15r: сброс попадёт в запись
        }
        if (keys && keys[SDL_SCANCODE_SPACE] && !g_prev_space && !g_replay_playing) {
            g_armed = !g_armed;
        }
        g_prev_space = keys ? (keys[SDL_SCANCODE_SPACE] != 0) : false;
        if (keys && keys[SDL_SCANCODE_F4] && !g_prev_f4 && !g_replay_playing) {
            const AutoTuneResult r = autotune_run();
            std::snprintf(g_autotune_status, sizeof(g_autotune_status),
                          "AUTOTUNE %s P %.0f/%.0f/%.0f D %.0f/%.0f/%.0f",
                          r.ok ? "OK" : "FAIL",
                          r.p[0], r.p[1], r.p[2], r.d[0], r.d[1], r.d[2]);
        }
        g_prev_f4 = keys ? (keys[SDL_SCANCODE_F4] != 0) : false;
        if (keys && keys[SDL_SCANCODE_F1] && !g_prev_f1)
            g_hud_visible = !g_hud_visible;
        g_prev_f1 = keys ? (keys[SDL_SCANCODE_F1] != 0) : false;
        // A4-21: F3 печатает дамп каналов (layout, оси, кнопки, axis map).
        if (keys && keys[SDL_SCANCODE_F3] && !g_prev_f3) hid_dump_channels();
        g_prev_f3 = keys ? (keys[SDL_SCANCODE_F3] != 0) : false;

        // A5-14: Esc/Tab открывают меню; Esc в меню закрывает экран (ui_begin).
        // Стрелки/Enter при открытом UI уходят в навигацию, а не в камеру.
        const bool esc   = keys && keys[SDL_SCANCODE_ESCAPE];
        const bool tab   = keys && keys[SDL_SCANCODE_TAB];
        const bool enter = keys && (keys[SDL_SCANCODE_RETURN] || keys[SDL_SCANCODE_KP_ENTER]);
        const bool left  = keys && keys[SDL_SCANCODE_LEFT];
        const bool right = keys && keys[SDL_SCANCODE_RIGHT];
        const bool up    = keys && keys[SDL_SCANCODE_UP];
        const bool down  = keys && keys[SDL_SCANCODE_DOWN];
        const bool esc_edge   = esc && !g_prev_esc;
        const bool tab_edge   = tab && !g_prev_tab;
        const bool enter_edge = enter && !g_prev_enter;
        const bool left_edge  = left && !g_prev_left;
        const bool right_edge = right && !g_prev_right;
        const bool up_edge    = up && !g_prev_up;
        const bool down_edge  = down && !g_prev_down;
        g_prev_esc = esc; g_prev_tab = tab; g_prev_enter = enter;
        g_prev_left = left; g_prev_right = right;
        g_prev_up = up;     g_prev_down = down;

        if ((esc_edge || tab_edge) && !ui_open) {
            ui_push_screen(UI_SCREEN_MAIN);
        } else if (esc_edge && ui_open) {
            ui_in.key = UI_KEY_ESC;
        }

        if (ui_open || esc_edge || tab_edge) {
            if (ui_in.key == UI_KEY_NONE) {
                if (up_edge)         ui_in.key = UI_KEY_UP;
                else if (down_edge)  ui_in.key = UI_KEY_DOWN;
                else if (left_edge)  ui_in.key = UI_KEY_LEFT;
                else if (right_edge) ui_in.key = UI_KEY_RIGHT;
                else if (enter_edge) ui_in.key = UI_KEY_ENTER;
            }
        } else if (left_edge || right_edge || up_edge || down_edge) {
            // A3-14: стрелки ←/→ меняют FOV, ↑/↓ — tilt (шаг 1°, clamp в camera_set).
            CameraSettings c = camera_settings();
            if (left_edge)  c.fov_deg -= 1.0f;
            if (right_edge) c.fov_deg += 1.0f;
            if (up_edge)    c.tilt_deg += 1.0f;
            if (down_edge)  c.tilt_deg -= 1.0f;
            camera_set(c);
        }

        // A4-08: мышь; координаты окна масштабируются в пространство UI.
        const MouseState m = platform_mouse_poll();
        ui_in.mx = m.x; ui_in.my = m.y;
        ui_in.down = m.down; ui_in.clicked = m.clicked; ui_in.wheel = m.wheel_dy;
        ui_scale_input(ui_in, static_cast<i32>(win_w), static_cast<i32>(win_h),
                       HUD_CANVAS_W, HUD_CANVAS_H);
    }

    // A5-14: UI рисуется между ui_begin/ui_end, HUD затем переносит draw list
    // в свою текстуру (hud.cpp) — без дополнительных draw call'ов.
    // A5-32: экран Radio/мастер видит СЫРЫЕ каналы отчёта: source_ch
    // калибровки индексирует именно их, а axis mapping применяется для полёта
    // (make_fc_input) и для показа нормализованных значений в UI.
    const StickSample ui_sample = g_sample;
    ui_begin(ui_in, HUD_CANVAS_W, HUD_CANVAS_H);
    if (ui_has_screen()) {
        FCConfig cfg{};
        fc_get_config(&cfg);
        UiContext uctx{};
        uctx.fc = &cfg;
        uctx.stick = &ui_sample;
        uctx.radio_name = g_hid ? g_hid->name() : nullptr;
        uctx.radio_connected = g_radio_connected;
        uctx.armed = g_armed;
        uctx.vbat = phys_state().vbat;
        ui_draw_screens(uctx);
    }
    ui_end();
    if (ui_quit_requested()) g_quit = true;

    const u32 steps = g_stepper.advance(delta);
    const u64 step_dt_us = static_cast<u64>(PHYS_DT * 1e6f);
    for (u32 s = 0; s < steps; ++s) {
        const u32 tick = g_ticks + s;
        bool replay_reset = false;
        if (g_replay_playing) {
            // TASK-15r: вход берётся из таймлайна, HID не опрашивается.
            replay_play_tick(g_replay_pl, tick, g_sample, g_armed, replay_reset);
        } else {
            // A4-05: шаги догоняют окно [now - steps*dt, now]; время шага s
            // внутри окна. Опрос HID кладёт образцы в очередь, popNearest
            // выбирает ближайший к шагу и отбрасывает устаревшие (BUG-05).
            g_input.pump(g_hid, INPUT_POLLS_PER_STEP);
            const u64 back = static_cast<u64>(steps - 1 - s) * step_dt_us;
            const u64 step_t = back < now ? now - back : 0;
            StickSample nearest;
            if (g_input.pop(step_t, nearest)) g_sample = nearest;
        }
        if (replay_reset) {
            phys_reset(g_spawn, g_spawn_q);
            fc_reset();
        }
        if (g_replay_recording) {
            replay_record_sample(g_replay_rec, tick, g_sample, g_armed,
                                 g_replay_reset_pending);
            g_replay_reset_pending = false;
        }
        const FCInput in = make_fc_input(phys_state(), tick);
        FCOutput out{};
        for (u32 k = 0; k < FC_RATIO; ++k) fc_step(&in, &out);
        if (!g_armed) for (u32 k = 0; k < 4; ++k) out.motor[k] = 0.0f;
        phys_step(out, PHYS_DT);
        if (g_replay_playing && replay_play_done(g_replay_pl)) {
            // TASK-15r: таймлайн исчерпан — выходим ровно после последнего тика.
            g_quit = true;
            break;
        }
    }
    g_ticks += steps;
    g_stats.steps = steps;

    // TASK-13: звук моторов по RPM + удар при резком изменении скорости
    {
        const BodyState& s = phys_state();
        f32 rpm[4], thr[4];
        for (u32 i = 0; i < 4; ++i) {
            rpm[i] = s.motor[i].rpm();
            thr[i] = s.motor[i].cmd;
        }
        const f32 speed = v3_len(s.v);
        if (g_prev_speed > 2.0f && speed < g_prev_speed - 2.0f)
            audio_impact(clampf((g_prev_speed - speed) * 0.05f, 0.0f, 0.5f));
        g_prev_speed = speed;
        audio_set_motors(rpm, thr, speed);
    }

    camera_set_aspect(static_cast<f32>(win_w) / static_cast<f32>(win_h > 0 ? win_h : 1));
    const u32 cur = g_frame_idx & 1u;
    const u32 prev = cur ^ 1u;
    gfx_bind_fbo(g_scene_fbo[cur]);
    glViewport(0, 0, 1280, 720);
    render_draw(phys_state());   // внутри шагает lap_update
    pump_gate_sound();           // A5-23: PASS/WRONG ворот → звук

    gfx_bind_screen();
    glViewport(0, 0, static_cast<int>(win_w), static_cast<int>(win_h));
    gfx_post_draw(g_post_vbo, g_scene_tex[cur], g_scene_tex[prev],
                  MB_KEEP, g_prev_speed, mat4_identity());
    if (g_hud_visible || ui_has_screen()) hud_draw(phys_state(), ui_sample, g_armed);
    ++g_frame_idx;
    platform_window_swap();

    g_stats.render_ms = static_cast<f32>(timer_now_us() - render_start) * 1e-3f;
    ++g_frames;

    if (g_bench_seconds) {
        ++g_bench_frames;
        g_bench_ticks += steps;
        if (now - g_bench_start >= static_cast<u64>(g_bench_seconds) * 1000000ull) {
            const f64 fps = static_cast<f64>(g_bench_frames) * 1000000.0 /
                            static_cast<f64>(now - g_bench_start);
            std::fprintf(stderr, "BENCH vsync=%d fps=%.1f frames=%llu ticks=%llu\n",
                         g_vsync ? 1 : 0, fps,
                         static_cast<unsigned long long>(g_bench_frames),
                         static_cast<unsigned long long>(g_bench_ticks));
            g_bench_seconds = 0;
        }
    }

    if (now - g_hud_start >= 500000ull) {
        const BodyState& st = phys_state();
        const f64 fps = static_cast<f64>(g_frames) * 1000000.0 /
                        static_cast<f64>(now - g_hud_start);
        char title[256];
        const CameraSettings cam = camera_settings();
        std::snprintf(title, sizeof(title),
            "ACE FPV | %s | FPS %.0f | V %.1f | ATT %+.0f/%+.0f/%+.0f | RPM %4.0f %4.0f | FOV %.0f TILT %.0f",
            g_armed ? "ARMED" : "DISARMED", fps, st.vbat,
            q_to_euler_deg(st.q).x, q_to_euler_deg(st.q).y, q_to_euler_deg(st.q).z,
            st.motor[0].rpm(), st.motor[1].rpm(), cam.fov_deg, cam.tilt_deg);
        if (g_autotune_status[0]) {
            const size_t n = std::strlen(title);
            std::snprintf(title + n, sizeof(title) - n, " | %s", g_autotune_status);
        }
        if (g_loc_status[0] && now < g_loc_status_until) {
            const size_t n = std::strlen(title);
            std::snprintf(title + n, sizeof(title) - n, " | %s", g_loc_status);
        }
        if (g_radio_status[0] && now < g_radio_status_until) {
            const size_t n = std::strlen(title);
            std::snprintf(title + n, sizeof(title) - n, " | %s", g_radio_status);
        }
        platform_window_set_title(title);
        g_hud_start = now;
        g_frames = 0;
    }
}

void sim_run() {
    // A4-13: файл локации разбирается до открытия окна: ошибка = выход без окна.
    bool have_loc = false;
    if (g_loc_path) {
        LocError e;
        if (!loc_parse_file(g_loc_path, g_location, e)) {
            char text[LOC_PATH_MAX + LOC_MSG_MAX];
            std::fprintf(stderr, "[loc] %s\n", loc_error_string(e, text, sizeof text));
            return;
        }
        have_loc = true;
        i64 mtime = 0;
        u32 size = 0;
        if (loc_file_sig(g_loc_path, mtime, size)) {
            g_loc_mtime = mtime;
            g_loc_size = size;
        }
    }
    WindowDesc desc = {1280, 720, "ACE FPV Sim — fixed 1 kHz", g_vsync};
    if (!platform_window_init(desc)) {
        std::fprintf(stderr, "window init failed: %s\n", SDL_GetError());
        return;
    }

    if (!gfx_init(1280, 720)) {
        std::fprintf(stderr, "gfx init failed\n");
        platform_window_shutdown();
        return;
    }
    // TASK-15r: replay грузится до генерации мира — seed записи задаёт мир.
    u32 world_seed = DEFAULT_SEED;
    if (g_replay_path && !g_replay_record_requested) {
        u32 replay_size = 0;
        if (replay_load_file(g_replay_path, g_replay_buf, sizeof(g_replay_buf), replay_size) &&
            replay_play_begin(g_replay_pl, g_replay_buf, replay_size)) {
            g_replay_playing = true;
            world_seed = replay_play_seed(g_replay_pl);
            std::fprintf(stderr, "[replay] play %s: seed %08x, %u frames\n",
                         g_replay_path, world_seed, replay_play_frames(g_replay_pl));
        } else {
            std::fprintf(stderr, "[replay] failed to load %s\n", g_replay_path);
        }
    }
    // A3-20: мир [1]..[6] из одного seed. При контрактной ошибке остаёмся на
    // старой «плоской» генерации: приложение не должно терять работоспособность.
    world_builder_init(g_world_builder, g_world_verts, MAX_VERTS);
    if (have_loc)
        g_world_active = world_generate(g_location, g_track, g_world_builder);
    else
        g_world_active = world_generate(world_seed, g_track, g_world_builder);
    if (g_world_active) {
        // [6] уже запечён внутри world_generate: террейн + препятствия + стойки.
        phys_init(&world_bake_collision());
        // Спавн [1] лежит на гоночной линии; коридор под ним плоский (z=0),
        // поэтому старт оказывается ~2.5 м над землёй (замечание 3f). Для
        // первого кадра и сброса по R держим разумную высоту: не под землёй,
        // но и не выше 2 м над террейном.
        g_spawn = g_track.spawn;
        g_spawn_q = g_track.spawn_q;
        const f32 ground = world_height_at(g_spawn.x, g_spawn.y);
        g_spawn.z = clampf(g_spawn.z, ground + 0.5f, ground + 2.0f);
    } else {
        std::fprintf(stderr, "[sim] world_generate failed, fallback to legacy track\n");
        g_track = Track{};   // старый track_generate не очищает аддитивные поля
        track_generate(world_seed, g_track);
        track_collision(g_track, g_world);
        phys_init(&g_world);
        g_spawn = Vec3{0.0f, 0.0f, 1.0f};
        g_spawn_q = Quat{1.0f, 0.0f, 0.0f, 0.0f};
    }
    std::fprintf(stderr, "[sim] spawn %.2f %.2f %.2f (%s)\n",
                 static_cast<double>(g_spawn.x), static_cast<double>(g_spawn.y),
                 static_cast<double>(g_spawn.z),
                 g_world_active ? "world" : "legacy");
    render_init(g_track);
    // TASK-12: fullscreen quad в NDC + два FBO для feedback blur
    create_frame_gl();
    hud_init();
    // A2-15: профиль 5" + PID + сохранённая калибровка пульта. Нет калибровки →
    // реальный пульт не управляет до калибровки (гейт; UI-экран — A5-25).
    {
        DroneProfile profile = drone_profile_default();
        profile.radio_cal_valid = radio_cal_load(profile.radio_cal);
        drone_profile_apply(profile);
        if (profile.radio_cal_valid) {
            // A5-32: сохранённая раскладка каналов вступает в силу до первого
            // кадра (hid_axis_map переставляет каналы до калибровки).
            HidAxisMap map{};
            for (u32 a = 0; a < CAL_AXES; ++a) map.source_ch[a] = profile.radio_cal.source_ch[a];
            hid_set_axis_map(map);
            std::fprintf(stderr, "[radio] калибровка загружена: %s\n", radio_cal_path());
        } else {
            std::fprintf(stderr, "[radio] калибровки нет (%s): пульт не управляет до калибровки\n",
                         radio_cal_path());
        }
    }
    audio_init();                                   // TASK-13 (может упасть без жеста — не фатально)
    phys_reset(g_spawn, g_spawn_q);
    sample_neutral(g_sample);
    init_input();

    g_last = timer_now_us();
    g_hud_start = g_last;
    g_bench_start = g_last;
    g_loc_poll_us = g_last;
    g_frames = 0; g_ticks = 0;
    g_bench_frames = 0; g_bench_ticks = 0;
    g_quit = false;

    if (g_replay_path && g_replay_record_requested) {
        if (replay_record_begin(g_replay_rec, g_replay_buf, sizeof(g_replay_buf),
                                world_seed, 0)) {
            g_replay_recording = true;
            std::fprintf(stderr, "[replay] record %s\n", g_replay_path);
        } else {
            std::fprintf(stderr, "[replay] record unavailable\n");
        }
    }

#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop([]() {
        if (g_quit || platform_window_poll_quit()) {
            emscripten_cancel_main_loop();
            replay_report_hash();
            replay_finish();
            platform_window_shutdown();
            return;
        }
        sim_frame();
    }, 0, 1);
#else
    while (!g_quit && !platform_window_poll_quit()) sim_frame();
    replay_report_hash();
    replay_finish();
    platform_window_shutdown();
#endif
    render_shutdown();
    audio_shutdown();
    shutdown_input();
}

const FrameStats& sim_stats() { return g_stats; }

} // namespace fs
