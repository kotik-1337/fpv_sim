#include "render/hud.h"
#include "render/gfx.h"
#include "render/dynres.h"
#include "world/lap.h"
#include "world/gate_pass.h"
#include "ui/ui.h"
#include "core/constants.h"
#include "core/math.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>

namespace fs {

namespace {

constexpr u32 CW = static_cast<u32>(HUD_CANVAS_W), CH = static_cast<u32>(HUD_CANVAS_H);
u8 g_canvas[CW * CH * 4];
u32 g_vbo = 0, g_tex = 0;
Mat4 g_ortho = mat4_identity();

const u8* glyph(char c) {
    static const u8 blank[7] = {0,0,0,0,0,0,0};
    #define G(name, a,b,c2,d,e,f,g) static const u8 name[7]={a,b,c2,d,e,f,g}
    G(g0,0x0E,0x11,0x13,0x15,0x19,0x11,0x0E);
    G(g1,0x04,0x0C,0x04,0x04,0x04,0x04,0x0E);
    G(g2,0x0E,0x11,0x01,0x02,0x04,0x08,0x1F);
    G(g3,0x1F,0x02,0x04,0x02,0x01,0x11,0x0E);
    G(g4,0x02,0x06,0x0A,0x12,0x1F,0x02,0x02);
    G(g5,0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E);
    G(g6,0x06,0x08,0x10,0x1E,0x11,0x11,0x0E);
    G(g7,0x1F,0x01,0x02,0x04,0x08,0x08,0x08);
    G(g8,0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E);
    G(g9,0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C);
    G(gA,0x0E,0x11,0x11,0x1F,0x11,0x11,0x11);
    G(gB,0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E);
    G(gC,0x0E,0x11,0x10,0x10,0x10,0x11,0x0E);
    G(gD,0x1C,0x12,0x11,0x11,0x11,0x12,0x1C);
    G(gE,0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F);
    G(gF,0x1F,0x10,0x10,0x1E,0x10,0x10,0x10);
    G(gG,0x0E,0x11,0x10,0x17,0x11,0x11,0x0F);
    G(gH,0x11,0x11,0x11,0x1F,0x11,0x11,0x11);
    G(gI,0x0E,0x04,0x04,0x04,0x04,0x04,0x0E);
    G(gK,0x11,0x12,0x14,0x18,0x14,0x12,0x11);
    G(gL,0x10,0x10,0x10,0x10,0x10,0x10,0x1F);
    G(gM,0x11,0x1B,0x15,0x15,0x11,0x11,0x11);
    G(gN,0x11,0x19,0x15,0x13,0x11,0x11,0x11);
    G(gO,0x0E,0x11,0x11,0x11,0x11,0x11,0x0E);
    G(gP,0x1E,0x11,0x11,0x1E,0x10,0x10,0x10);
    G(gQ,0x0E,0x11,0x11,0x11,0x15,0x12,0x0D);
    G(gR,0x1E,0x11,0x11,0x1E,0x14,0x12,0x11);
    G(gS,0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E);
    G(gT,0x1F,0x04,0x04,0x04,0x04,0x04,0x04);
    G(gU,0x11,0x11,0x11,0x11,0x11,0x11,0x0E);
    G(gV,0x11,0x11,0x11,0x11,0x11,0x0A,0x04);
    G(gW,0x11,0x11,0x11,0x15,0x15,0x1B,0x11);
    G(gY,0x11,0x11,0x0A,0x04,0x04,0x04,0x04);
    G(gZ,0x1F,0x01,0x02,0x04,0x08,0x10,0x1F);
    G(gMinus,0,0,0,0x1F,0,0,0);
    G(gDot,0,0,0,0,0,0x0C,0x0C);
    G(gColon,0,0x0C,0x0C,0,0x0C,0x0C,0);
    G(gPct,0x19,0x19,0x02,0x04,0x08,0x13,0x13);
    G(gPlus,0,0x04,0x04,0x1F,0x04,0x04,0);
    G(gSlash,0x01,0x01,0x02,0x04,0x08,0x10,0x10);
    // A5-24: ASCII-стрелки направления на следующее ворота.
    G(gUp,   0x04,0x0E,0x15,0x04,0x04,0x00,0x00);
    G(gLeft, 0x04,0x08,0x10,0x08,0x04,0x00,0x00);
    G(gRight,0x04,0x02,0x01,0x02,0x04,0x00,0x00);
    #undef G

    if (c>='0'&&c<='9') { static const u8* d[10]={g0,g1,g2,g3,g4,g5,g6,g7,g8,g9}; return d[c-'0']; }
    switch (c) {
        case 'A': return gA; case 'B': return gB; case 'C': return gC; case 'D': return gD;
        case 'E': return gE; case 'F': return gF; case 'G': return gG; case 'H': return gH;
        case 'I': return gI; case 'K': return gK; case 'L': return gL; case 'M': return gM;
        case 'N': return gN; case 'O': return gO; case 'P': return gP; case 'Q': return gQ;
        case 'R': return gR; case 'S': return gS; case 'T': return gT; case 'U': return gU;
        case 'V': return gV; case 'W': return gW; case 'Y': return gY; case 'Z': return gZ;
        case '-': return gMinus; case '.': return gDot; case ':': return gColon;
        case '%': return gPct; case '+': return gPlus; case '/': return gSlash;
        case '^': return gUp; case '<': return gLeft; case '>': return gRight;
        default: return blank;
    }
}

void px(i32 x, i32 y, u8 r, u8 g, u8 b) {
    if (x<0||y<0||x>=(i32)CW||y>=(i32)CH) return;
    const u32 i = (static_cast<u32>(y)*CW + static_cast<u32>(x))*4;
    g_canvas[i]=r; g_canvas[i+1]=g; g_canvas[i+2]=b; g_canvas[i+3]=255;
}

// A5-14: alpha-blend UI-примитива поверх уже нарисованного HUD.
void blend_px(i32 x, i32 y, u8 r, u8 g, u8 b, u8 a) {
    if (a == 0 || x<0 || y<0 || x>=(i32)CW || y>=(i32)CH) return;
    const u32 i = (static_cast<u32>(y)*CW + static_cast<u32>(x))*4;
    if (a == 255) {
        g_canvas[i]=r; g_canvas[i+1]=g; g_canvas[i+2]=b; g_canvas[i+3]=255;
        return;
    }
    const u32 inv = 255u - a;
    g_canvas[i]   = static_cast<u8>((static_cast<u32>(r)*a + g_canvas[i]  *inv)/255u);
    g_canvas[i+1] = static_cast<u8>((static_cast<u32>(g)*a + g_canvas[i+1]*inv)/255u);
    g_canvas[i+2] = static_cast<u8>((static_cast<u32>(b)*a + g_canvas[i+2]*inv)/255u);
    g_canvas[i+3] = static_cast<u8>(a + static_cast<u32>(g_canvas[i+3])*inv/255u);
}

void fill_rect(f32 fx, f32 fy, f32 fw, f32 fh, u8 r, u8 g, u8 b, u8 a) {
    const i32 x0 = static_cast<i32>(fx), y0 = static_cast<i32>(fy);
    const i32 x1 = static_cast<i32>(fx + fw), y1 = static_cast<i32>(fy + fh);
    for (i32 y = y0; y < y1; ++y)
        for (i32 x = x0; x < x1; ++x)
            blend_px(x, y, r, g, b, a);
}

void hline(i32 x0,i32 x1,i32 y,u8 r,u8 g,u8 b) {
    for (i32 x=x0;x<=x1;++x) px(x,y,r,g,b);
}
void vline(i32 x,i32 y0,i32 y1,u8 r,u8 g,u8 b) {
    for (i32 y=y0;y<=y1;++y) px(x,y,r,g,b);
}

void line(i32 x0,i32 y0,i32 x1,i32 y1,u8 r,u8 g,u8 b) {
    i32 dx=std::abs(x1-x0), dy=-std::abs(y1-y0);
    i32 sx=x0<x1?1:-1, sy=y0<y1?1:-1, err=dx+dy;
    for (;;) {
        px(x0,y0,r,g,b);
        if (x0==x1&&y0==y1) break;
        const i32 e2=2*err;
        if (e2>=dy) { err+=dy; x0+=sx; }
        if (e2<=dx) { err+=dx; y0+=sy; }
    }
}

void text(i32 x,i32 y,const char* str,u8 r,u8 g,u8 b) {
    i32 cx=x;
    for (const char* p=str; *p; ++p) {
        const u8* gl=glyph(*p);
        for (u32 row=0;row<7;++row)
            for (u32 col=0;col<5;++col)
                if (gl[row] & (1u<<(4-col))) px(cx+col,y+row,r,g,b);
        cx+=6;
    }
}

// A5-14: draw list UI в ту же HUD-текстуру (0 дополнительных draw call'ов).
void ui_overlay() {
    const UiDrawItem* items = ui_draw_list();
    const i32 n = ui_draw_count();
    for (i32 i = 0; i < n; ++i) {
        const UiDrawItem& it = items[i];
        if (it.kind == UI_ITEM_RECT) {
            fill_rect(it.x, it.y, it.w, it.h, it.r, it.g, it.b, it.a);
        } else if (it.kind == UI_ITEM_TEXT && it.text) {
            text(static_cast<i32>(it.x), static_cast<i32>(it.y), it.text, it.r, it.g, it.b);
        }
    }
}

// A5-24: ASCII-стрелка на следующее ворота в горизонтальной плоскости корпуса:
// '^' впереди, '>' справа, '<' слева, 'V' позади (через шрифт 5×7).
char gate_arrow(Quat q, Vec3 pos, const Gate* g) {
    if (!g) return '^';
    const Vec3 fwd = q_rotate(q, Vec3{1.0f, 0.0f, 0.0f});
    const Vec3 right = q_rotate(q, Vec3{0.0f, 1.0f, 0.0f});
    const Vec3 d = v3_sub(g->p, pos);
    const f32 ang = std::atan2(d.x * right.x + d.y * right.y,
                              d.x * fwd.x + d.y * fwd.y) * RAD2DEG;
    if (ang > 135.0f || ang <= -135.0f) return 'V';
    if (ang > 45.0f) return '>';
    if (ang > -45.0f) return '^';
    return '<';
}

void num(i32 x,i32 y,f32 v,const char* unit) {
    char tmp[24];
    std::snprintf(tmp,sizeof(tmp),"%.1f",std::fabs(v));
    char out[48];
    std::snprintf(out,sizeof(out),"%s%s%s",v>=0?"+":"-",tmp,unit);
    text(x,y,out,170,235,255);
}

void stick_box(i32 x,i32 y,f32 h,f32 v,const char* label) {
    // прямоугольник 64×64, крест в центре и маркер стика
    // фон прозрачный — затемняем только рамку и метки
    hline(x,x+65,y,70,150,190); hline(x,x+65,y+65,70,150,190);
    vline(x,y,y+65,70,150,190); vline(x+65,y,y+65,70,150,190);
    hline(x+2,x+63,y+32,25,60,80); vline(x+32,y+2,y+63,25,60,80);
    const i32 mx=x+2+static_cast<i32>((h+1.0f)*0.5f*60.0f);
    const i32 my=y+2+static_cast<i32>((1.0f-v)*0.5f*60.0f);
    line(mx-5,my,mx+5,my,255,210,60); line(mx,my-5,mx,my+5,255,210,60);
    text(x,y+70,label,120,200,230);
}

} // namespace

bool hud_init() {
    g_ortho = mat4_ortho(0.0f,1280.0f,0.0f,720.0f,-1.0f,1.0f);
    struct V { f32 p[3], n[3], uv[2], c[3]; };
    const f32 nx=0.45f, ny=0.35f, nz=0.82f;
    const f32 l=1.0f/std::sqrt(nx*nx+ny*ny+nz*nz);
    const V v[6] = {
        // Canvas row 0 — верх экрана; в GL данные текстуры идут снизу вверх,
        // поэтому у верхней вершины uv.y = 0 (иначе картинка зеркалится).
        {{0,720,0},{nx*l,ny*l,nz*l},{0,0},{1,1,1}},
        {{0,0,0},{nx*l,ny*l,nz*l},{0,1},{1,1,1}},
        {{1280,0,0},{nx*l,ny*l,nz*l},{1,1},{1,1,1}},
        {{0,720,0},{nx*l,ny*l,nz*l},{0,0},{1,1,1}},
        {{1280,0,0},{nx*l,ny*l,nz*l},{1,1},{1,1,1}},
        {{1280,720,0},{nx*l,ny*l,nz*l},{1,0},{1,1,1}}
    };
    g_vbo = gfx_vbo(v, sizeof(v));
    g_tex = gfx_texture_dynamic(CW, CH);
    return g_vbo && g_tex;
}

void hud_draw(const BodyState& s, const StickSample& in, bool armed) {
    // Прозрачный фон: закрашиваем только символы и линии.
    std::memset(g_canvas, 0, sizeof(g_canvas));

    // Mode 2: левый стик = YAW(по X) / THROTTLE(по Y), правый = ROLL/PITCH.
    const f32 thr = static_cast<f32>(in.ch[2] - 1000) / 1000.0f;
    const f32 yaw = static_cast<f32>(in.ch[3] - 1500) / 500.0f;
    const f32 rol = static_cast<f32>(in.ch[0] - 1500) / 500.0f;
    const f32 pit = static_cast<f32>(in.ch[1] - 1500) / 500.0f;

    // Крестики по центру внизу
    // Пара боксов по центру canvas (центр = 256), у самого низа
    stick_box(185, 176, yaw, thr*2.0f-1.0f, "LEFT THR/YAW");   // газ [0,1] → [-1,1] для крестика
    stick_box(261, 176, rol, pit, "RIGHT R/P");

    // Текст в левом верхнем углу
    char buf[160];
    text(6, 6,  "ROLL", 120,200,230);  num(56, 6,  s.w.x*180.0f/PI, " D/S");
    text(6, 18, "PITCH",120,200,230);  num(56, 18, s.w.y*180.0f/PI, " D/S");
    text(6, 30, "YAW",  120,200,230);  num(56, 30, s.w.z*180.0f/PI, " D/S");
    num(6, 42, v3_len(s.v), " M/S");
    num(110,42, s.p.z, " M ALT");
    const f32 amps = s.motor[0].current + s.motor[1].current +
                     s.motor[2].current + s.motor[3].current;
    std::snprintf(buf, sizeof(buf), "V %.1f I %.1f SOC %2.0f%%",
                  s.vbat, amps, s.soc*100.0f);
    text(6, 54, buf, 180,240,200);
    std::snprintf(buf, sizeof(buf), "RPM %4.0f %4.0f %4.0f %4.0f",
                  s.motor[0].rpm(), s.motor[1].rpm(),
                  s.motor[2].rpm(), s.motor[3].rpm());
    text(6, 66, buf, 180,240,200);
    std::snprintf(buf, sizeof(buf), "THR %3.0f%% CH3 %4d",
                  thr*100.0f, static_cast<int>(in.ch[2]));
    text(6, 78, buf, 255,210,60);
    // Углы ориентации — чтобы видеть «возврат» именно по углу, а не по скорости
    const f32 w=s.q.w, x=s.q.x, y=s.q.y, z=s.q.z;
    const f32 att_roll  = std::atan2(2.0f*(w*x + y*z), 1.0f-2.0f*(x*x+y*y)) * RAD2DEG;
    const f32 att_pitch = std::asin(clampf(2.0f*(w*y - z*x), -1.0f, 1.0f)) * RAD2DEG;
    const f32 att_yaw   = std::atan2(2.0f*(w*z + x*y), 1.0f-2.0f*(y*y+z*z)) * RAD2DEG;
    std::snprintf(buf, sizeof(buf), "ATT R%+.0f P%+.0f Y%+.0f", att_roll, att_pitch, att_yaw);
    text(6, 90, buf, 160,220,255);
    text(6, 102, armed ? "MODE2 ARMED SPACE DISARM F4 TUNE" : "MODE2 DISARMED SPACE ARM F4 TUNE",
         armed ? (u8)120 : (u8)255, armed ? (u8)230 : (u8)120, (u8)200);

    // A5-24: гонка. Шрифт HUD только заглавный ("S" вместо "s"); всё
    // рисуется в canvas HUD-текстуры, поэтому дополнительных draw call'ов нет.
    const LapInfo lap = lap_info();
    if (lap.enabled) {
        // Время круга и лучший круг.
        if (lap.has_best)
            std::snprintf(buf, sizeof(buf), "LAP %5.1f S  BEST %5.1f S", lap.current_s, lap.best_s);
        else
            std::snprintf(buf, sizeof(buf), "LAP %5.1f S  BEST --.- S", lap.current_s);
        text(300, 6, buf, 255, 220, 120);

        // Следующий ворот: номер, состояние FSM, стрелка и дистанция.
        // A3-58: next - позиция в активном маршруте, lap_gate_count() = N
        // маршрута (24-36), а не весь бюджет ворот; без маршрута - все ворота.
        const u32 next = lap.next_gate;
        const GateIndicator gi = lap_gate_indicator(next);
        const Gate* gate = lap_gate(next);
        const f32 dist = gate ? v3_len(v3_sub(gate->p, s.p)) : 0.0f;
        std::snprintf(buf, sizeof(buf), "GATE %u/%u %s %c %2.0fM",
                      next + 1u, lap_gate_count(), gate_state_name(gi.state),
                      gate_arrow(s.q, s.p, gate), dist);
        text(300, 18, buf, gi.r, gi.g, gi.b);

        // Дельта последнего сплита к лучшему: быстрее - зелёный, медленнее - красный.
        if (lap.has_delta) {
            const bool faster = lap.delta_s <= 0.0f;
            std::snprintf(buf, sizeof(buf), "D %+.2f S", lap.delta_s);
            text(300, 30, buf, faster ? (u8)120 : (u8)255,
                 faster ? (u8)230 : (u8)80, faster ? (u8)140 : (u8)60);
        }

        // Сплит сектора (накопленное время) с тем же цветовым кодом.
        if (lap.split_count > 0) {
            const u32 k = lap.split_count - 1;
            const bool has_ref = lap.has_best_split && lap.best_split_s[k] > 0.0f;
            const f32 d = has_ref ? lap.split_s[k] - lap.best_split_s[k] : 0.0f;
            u8 r = 150, g = 200, b = 240;
            if (has_ref && d > 0.0f)       { r = 255; g = 80;  b = 60; }
            else if (has_ref)             { r = 120; g = 230; b = 140; }
            std::snprintf(buf, sizeof(buf), "SPLIT %u %5.1f S", k + 1, lap.split_s[k]);
            text(300, 42, buf, r, g, b);
        }

        // Последний завершённый круг.
        if (lap.has_last) {
            std::snprintf(buf, sizeof(buf), "LAST %5.1f S", lap.last_s);
            text(300, 54, buf, 170, 200, 220);
        }

        // WRONG WAY: вспышка обратного пролёта или подлёт к воротам не с той
        // стороны плоскости; мигаем 4 Гц по времени круга.
        const bool wrong_flash = lap_flash() > 0.0f && lap_flash_kind() == GATE_PASS_BACKWARD;
        if (wrong_flash || !gi.approach) {
            const bool on = (static_cast<i32>(lap.current_s * 4.0f) & 1) == 0;
            if (on || wrong_flash) text(300, 66, "WRONG WAY", 255, 60, 50);
        }
    }

    // A3-03: фактический масштаб сцены (динамическое разрешение).
    const f32 res_scale = dynres_applied();
    if (res_scale < 0.999f) {
        std::snprintf(buf, sizeof(buf), "RES %3.0f%%", res_scale * 100.0f);
        text(300, 78, buf, 120, 200, 230);
    }

    ui_overlay();   // A5-14: экраны UI поверх HUD в той же текстуре

    gfx_texture_update(g_tex, g_canvas, CW, CH);
    gfx_depth_test(false);
    gfx_blend(true);
    gfx_draw(g_vbo, g_tex, 6, g_ortho);
    gfx_blend(false);
    gfx_depth_test(true);
}

void hud_shutdown() { /* VBO/текстура удаляются gfx_shutdown() в render_shutdown() */ }

} // namespace fs
