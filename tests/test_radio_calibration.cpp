// A2-15: тест хранения калибровки пульта в профиле (файл ace_radio.cal).
// Покрывает: отсутствие файла, round-trip, совместимость с cal_default,
// reset, битый файл (magic/версия/размер/CRC/усечение/мусорный payload),
// отказ без изменения cal и без UB, аддитивные поля DroneProfile.
#include "config/radio_calibration.h"
#include "config/drone_profile.h"
#include <cstdio>
#include <cstring>

using namespace fs;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static const char* TEST_PATH = "ace_radio_test.cal";
static const char* TEST_TMP = "ace_radio_test.cal.tmp";

static void cleanup() {
    std::remove(TEST_PATH);
    std::remove(TEST_TMP);
}

static u32 file_size(const char* path) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return 0xFFFFFFFFu;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fclose(f);
    return n < 0 ? 0xFFFFFFFFu : static_cast<u32>(n);
}

static bool write_bytes(const char* path, const u8* data, u32 n) {
    std::FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    const bool ok = std::fwrite(data, 1, n, f) == static_cast<size_t>(n);
    std::fclose(f);
    return ok;
}

// Копия LE-утилит из реализации: тест собирает «валидный по CRC, но
// невалидный по содержимому» файл, не завися от внутренних функций модуля.
static u32 fnv1a32(const u8* data, u32 len) {
    u32 h = 2166136261u;
    for (u32 i = 0; i < len; ++i) {
        h ^= data[i];
        h *= 16777619u;
    }
    return h;
}

static void put_u16(u8* p, u16 v) {
    p[0] = static_cast<u8>(v & 0xFFu);
    p[1] = static_cast<u8>(v >> 8);
}

static void put_i16(u8* p, i16 v) { put_u16(p, static_cast<u16>(v)); }

static void put_u32(u8* p, u32 v) {
    p[0] = static_cast<u8>(v & 0xFFu);
    p[1] = static_cast<u8>((v >> 8) & 0xFFu);
    p[2] = static_cast<u8>((v >> 16) & 0xFFu);
    p[3] = static_cast<u8>(v >> 24);
}

// Файл с корректным заголовком и CRC, но произвольным payload.
static void make_file(u8* buf, const u8* payload) {
    buf[0] = 'F'; buf[1] = 'S'; buf[2] = 'R'; buf[3] = 'C';
    put_u16(buf + 4, RADIO_CAL_FILE_VERSION);
    put_u16(buf + 6, static_cast<u16>(CAL_BLOB_SIZE));
    std::memcpy(buf + 8, payload, CAL_BLOB_SIZE);
    put_u32(buf + 8 + CAL_BLOB_SIZE, fnv1a32(buf, 8 + CAL_BLOB_SIZE));
}

// Сравнение всех полей калибровки.
static bool same_cal(const StickCalibration& a, const StickCalibration& b) {
    if (a.version != b.version || a.reverse_mask != b.reverse_mask) return false;
    for (u32 i = 0; i < CAL_AXES; ++i) {
        if (a.source_ch[i] != b.source_ch[i]) return false;
        if (a.min[i] != b.min[i] || a.max[i] != b.max[i] || a.center[i] != b.center[i]) return false;
        if (a.trim[i] != b.trim[i] || a.deadband[i] != b.deadband[i]) return false;
        if (a.endpoint_lo[i] != b.endpoint_lo[i] || a.endpoint_hi[i] != b.endpoint_hi[i]) return false;
    }
    return true;
}

int main() {
    cleanup();
    CHECK(std::strcmp(radio_cal_path(), RADIO_CAL_DEFAULT_PATH) == 0);
    CHECK(radio_cal_set_path(TEST_PATH));
    CHECK(std::strcmp(radio_cal_path(), TEST_PATH) == 0);

    // ── нет файла: false, cal не меняется ────────────────────────────────
    {
        StickCalibration cal = cal_default();
        cal.center[CAL_ROLL] = 1490;   // маркер
        CHECK(!radio_cal_load(cal));
        CHECK(cal.center[CAL_ROLL] == 1490);
    }

    // ── round-trip: все поля, ровно RADIO_CAL_FILE_SIZE байт, без .tmp ──
    {
        StickCalibration c = cal_default();
        c.min[2] = 995; c.max[2] = 2005;
        c.center[1] = 1512; c.trim[3] = -7; c.deadband[0] = 12;
        c.endpoint_lo[2] = 990; c.endpoint_hi[2] = 2010;
        c.reverse_mask = 0x05;
        CHECK(cal_validate(c));
        CHECK(radio_cal_save(c));
        CHECK(file_size(TEST_PATH) == RADIO_CAL_FILE_SIZE);
        CHECK(file_size(TEST_TMP) == 0xFFFFFFFFu);   // временный файл убран

        StickCalibration d = cal_default();
        CHECK(radio_cal_load(d));
        CHECK(same_cal(c, d));
        CHECK(cal_validate(d));
    }

    // ── совместимость с cal_default ─────────────────────────────────────
    {
        CHECK(radio_cal_save(cal_default()));
        StickCalibration d = cal_default();
        d.center[0] = 1234;
        d.reverse_mask = 0x0F;
        CHECK(radio_cal_load(d));
        CHECK(same_cal(d, cal_default()));
        CHECK(cal_validate(d));
    }

    // ── reset: файл удалён, повторный reset тоже true ────────────────────
    {
        CHECK(radio_cal_reset());
        StickCalibration d = cal_default();
        CHECK(!radio_cal_load(d));
        CHECK(radio_cal_reset());
    }

    // ── миграция v1: старый файл без source_ch читается как AETR 0..3 ──
    {
        StickCalibration c = cal_default();
        c.min[0] = 980; c.max[0] = 2020; c.center[0] = 1505;
        u8 payload[CAL_BLOB_SIZE_V1];
        u32 o = 0;
        put_u16(payload + o, 1);   // версия раскладки v1
        o += 2;
        const i16* fields[7] = {c.min, c.max, c.center, c.trim,
                                c.deadband, c.endpoint_lo, c.endpoint_hi};
        for (u32 f = 0; f < 7; ++f)
            for (u32 a = 0; a < CAL_AXES; ++a) { put_i16(payload + o, fields[f][a]); o += 2; }
        payload[o] = c.reverse_mask;

        u8 buf[RADIO_CAL_FILE_SIZE];
        std::memset(buf, 0, sizeof(buf));
        buf[0] = 'F'; buf[1] = 'S'; buf[2] = 'R'; buf[3] = 'C';
        put_u16(buf + 4, RADIO_CAL_FILE_VERSION_V1);
        put_u16(buf + 6, static_cast<u16>(CAL_BLOB_SIZE_V1));
        std::memcpy(buf + 8, payload, CAL_BLOB_SIZE_V1);
        put_u32(buf + 8 + CAL_BLOB_SIZE_V1, fnv1a32(buf, 8 + CAL_BLOB_SIZE_V1));
        CHECK(write_bytes(TEST_PATH, buf, RADIO_CAL_FILE_SIZE_V1));

        StickCalibration d = cal_default();
        CHECK(radio_cal_load(d));
        CHECK(d.version == CAL_VERSION);
        CHECK(d.source_ch[0] == 0 && d.source_ch[1] == 1 &&
              d.source_ch[2] == 2 && d.source_ch[3] == 3);
        CHECK(d.min[0] == 980 && d.max[0] == 2020 && d.center[0] == 1505);
        cleanup();
    }

    // ── невалидную калибровку не сохраняем ──────────────────────────────
    {
        StickCalibration bad = cal_default();
        bad.version = 99;
        CHECK(!radio_cal_save(bad));
        CHECK(file_size(TEST_PATH) == 0xFFFFFFFFu);
    }

    // ── битые файлы: отказ, cal не меняется, без UB ─────────────────────
    {
        u8 buf[RADIO_CAL_FILE_SIZE + 8];
        std::memset(buf, 0, sizeof(buf));
        StickCalibration cal = cal_default();
        cal.center[CAL_YAW] = 1495;   // маркер
        u8 payload[CAL_BLOB_SIZE];
        CHECK(cal_save(cal_default(), payload, CAL_BLOB_SIZE));

        // пустой файл
        CHECK(write_bytes(TEST_PATH, buf, 0));
        CHECK(!radio_cal_load(cal));
        // мусор правильного размера
        std::memset(buf, 0xAB, RADIO_CAL_FILE_SIZE);
        CHECK(write_bytes(TEST_PATH, buf, RADIO_CAL_FILE_SIZE));
        CHECK(!radio_cal_load(cal));
        // усечённый валидный файл
        make_file(buf, payload);
        CHECK(write_bytes(TEST_PATH, buf, RADIO_CAL_FILE_SIZE - 1));
        CHECK(!radio_cal_load(cal));
        // файл длиннее формата
        buf[RADIO_CAL_FILE_SIZE] = 0;
        CHECK(write_bytes(TEST_PATH, buf, RADIO_CAL_FILE_SIZE + 1));
        CHECK(!radio_cal_load(cal));

        // битый magic
        make_file(buf, payload);
        buf[0] = 'X';
        CHECK(write_bytes(TEST_PATH, buf, RADIO_CAL_FILE_SIZE));
        CHECK(!radio_cal_load(cal));

        // чужая версия файла
        make_file(buf, payload);
        put_u16(buf + 4, RADIO_CAL_FILE_VERSION + 1);
        put_u32(buf + 8 + CAL_BLOB_SIZE, fnv1a32(buf, 8 + CAL_BLOB_SIZE));
        CHECK(write_bytes(TEST_PATH, buf, RADIO_CAL_FILE_SIZE));
        CHECK(!radio_cal_load(cal));

        // неверный размер payload
        make_file(buf, payload);
        put_u16(buf + 6, static_cast<u16>(CAL_BLOB_SIZE - 1));
        put_u32(buf + 8 + CAL_BLOB_SIZE, fnv1a32(buf, 8 + CAL_BLOB_SIZE));
        CHECK(write_bytes(TEST_PATH, buf, RADIO_CAL_FILE_SIZE));
        CHECK(!radio_cal_load(cal));

        // битая CRC (порча одного байта payload)
        make_file(buf, payload);
        buf[10] ^= 0xFF;
        CHECK(write_bytes(TEST_PATH, buf, RADIO_CAL_FILE_SIZE));
        CHECK(!radio_cal_load(cal));

        // CRC верная, но payload мусорный: версия раскладки 0xFFFF (как
        // 0xFF-байты; i16 не бывает NaN, проверяем худший бит-паттерн).
        u8 garbage[CAL_BLOB_SIZE];
        std::memset(garbage, 0xFF, sizeof(garbage));
        make_file(buf, garbage);
        CHECK(write_bytes(TEST_PATH, buf, RADIO_CAL_FILE_SIZE));
        CHECK(!radio_cal_load(cal));

        // CRC верная, версия ок, но значения вне диапазона (0x7FFF) →
        // cal_validate отвергает.
        std::memset(garbage, 0x7F, sizeof(garbage));
        put_u16(garbage, CAL_VERSION);
        make_file(buf, garbage);
        CHECK(write_bytes(TEST_PATH, buf, RADIO_CAL_FILE_SIZE));
        CHECK(!radio_cal_load(cal));

        // маркер не изменился ни после одной ошибки
        CHECK(cal.center[CAL_YAW] == 1495);
        cleanup();
    }

    // ── путь: nullptr/пустая строка/слишком длинный ─────────────────────
    {
        CHECK(!radio_cal_set_path(nullptr));
        CHECK(!radio_cal_set_path(""));
        char long_path[RADIO_CAL_PATH_MAX + 8];
        std::memset(long_path, 'a', sizeof(long_path) - 1);
        long_path[sizeof(long_path) - 1] = 0;
        CHECK(!radio_cal_set_path(long_path));
        CHECK(std::strcmp(radio_cal_path(), TEST_PATH) == 0);   // путь не изменился
    }

    // ── DroneProfile: дефолт не откалиброван, apply санитайзит ───────────
    {
        DroneProfile p = drone_profile_default();
        CHECK(!p.radio_cal_valid);
        CHECK(same_cal(p.radio_cal, cal_default()));
        CHECK(cal_validate(p.radio_cal));

        p.radio_cal_valid = true;
        p.radio_cal = cal_default();
        p.radio_cal.center[0] = 9999;   // невалидно
        drone_profile_apply(p);
        CHECK(!drone_profile_current().radio_cal_valid);
        CHECK(cal_validate(drone_profile_current().radio_cal));
        CHECK(same_cal(drone_profile_current().radio_cal, cal_default()));

        drone_profile_apply(drone_profile_default());   // вернуть дефолт
        CHECK(!drone_profile_current().radio_cal_valid);
    }

    cleanup();
    if (failures) {
        std::printf("test_radio_calibration: FAILED (%d)\n", failures);
        return 1;
    }
    std::printf("test_radio_calibration: PASS\n");
    return 0;
}
