#include "config/radio_calibration.h"
#include <cstdio>
#include <cstring>

namespace fs {

namespace {

// A2-15: путь профиля. Относительный путь = рабочий каталог процесса
// (при запуске из каталога сборки это рядом с ace.exe); тесты/CLI могут
// переопределить его radio_cal_set_path.
char g_path[RADIO_CAL_PATH_MAX] = "ace_radio.cal";

constexpr u8 FILE_MAGIC[4] = {'F', 'S', 'R', 'C'};
constexpr u32 FILE_HEADER = 8;   // magic(4) + версия(2) + размер payload(2)

u32 fnv1a32(const u8* data, u32 len) {
    u32 h = 2166136261u;
    for (u32 i = 0; i < len; ++i) {
        h ^= data[i];
        h *= 16777619u;
    }
    return h;
}

void put_u16(u8* p, u16 v) {
    p[0] = static_cast<u8>(v & 0xFFu);
    p[1] = static_cast<u8>(v >> 8);
}

u16 get_u16(const u8* p) {
    return static_cast<u16>(p[0] | (static_cast<u16>(p[1]) << 8));
}

void put_u32(u8* p, u32 v) {
    p[0] = static_cast<u8>(v & 0xFFu);
    p[1] = static_cast<u8>((v >> 8) & 0xFFu);
    p[2] = static_cast<u8>((v >> 16) & 0xFFu);
    p[3] = static_cast<u8>(v >> 24);
}

u32 get_u32(const u8* p) {
    return static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8) |
           (static_cast<u32>(p[2]) << 16) | (static_cast<u32>(p[3]) << 24);
}

// Читает не больше cap байт. false = нет файла, ошибка чтения или файл
// длиннее cap (строгая проверка размера без выхода за буфер).
bool read_all(const char* path, u8* buf, u32 cap, u32& size_out) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    const size_t n = std::fread(buf, 1, cap, f);
    const bool eof = std::fgetc(f) == EOF;   // лишний байт за cap → не наш формат
    const bool err = std::ferror(f) != 0;
    std::fclose(f);
    if (err || !eof) return false;
    size_out = static_cast<u32>(n);
    return true;
}

bool write_all(const char* path, const u8* data, u32 size) {
    std::FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    const bool wrote = std::fwrite(data, 1, size, f) == static_cast<size_t>(size);
    const bool closed = std::fclose(f) == 0;
    return wrote && closed;
}

} // namespace

bool radio_cal_save(const StickCalibration& cal) {
    if (!cal_validate(cal)) return false;

    u8 buf[RADIO_CAL_FILE_SIZE];
    for (u32 i = 0; i < 4; ++i) buf[i] = FILE_MAGIC[i];
    put_u16(buf + 4, RADIO_CAL_FILE_VERSION);
    put_u16(buf + 6, static_cast<u16>(CAL_BLOB_SIZE));
    if (!cal_save(cal, buf + FILE_HEADER, CAL_BLOB_SIZE)) return false;
    const u32 body = FILE_HEADER + CAL_BLOB_SIZE;
    put_u32(buf + body, fnv1a32(buf, body));

    // Атомарная замена: пишем .tmp и переименовываем. На Windows rename не
    // перезаписывает существующий файл, поэтому вторая попытка после remove.
    char tmp[RADIO_CAL_PATH_MAX + 8];
    const int n = std::snprintf(tmp, sizeof(tmp), "%s.tmp", g_path);
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(tmp)) return false;
    if (!write_all(tmp, buf, RADIO_CAL_FILE_SIZE)) {
        std::remove(tmp);
        return false;
    }
    if (std::rename(tmp, g_path) != 0) {
        std::remove(g_path);
        if (std::rename(tmp, g_path) != 0) {
            std::remove(tmp);
            return false;
        }
    }
    return true;
}

bool radio_cal_load(StickCalibration& cal) {
    u8 buf[RADIO_CAL_FILE_SIZE];
    u32 size = 0;
    if (!read_all(g_path, buf, sizeof(buf), size)) return false;
    if (size < 8) return false;
    for (u32 i = 0; i < 4; ++i) {
        if (buf[i] != FILE_MAGIC[i]) return false;
    }
    // A5-32: v1 (без source_ch) читается с миграцией, v2 - текущий формат.
    const u16 version = get_u16(buf + 4);
    u32 payload = 0;
    if (version == RADIO_CAL_FILE_VERSION_V1)      payload = CAL_BLOB_SIZE_V1;
    else if (version == RADIO_CAL_FILE_VERSION)    payload = CAL_BLOB_SIZE;
    else return false;
    if (get_u16(buf + 6) != static_cast<u16>(payload)) return false;
    if (size != 8 + payload + 4) return false;
    if (get_u32(buf + 8 + payload) != fnv1a32(buf, 8 + payload)) return false;

    // cal_load проверяет версию раскладки и cal_validate; при ошибке cal не меняется.
    StickCalibration t{};
    if (!cal_load(t, buf + 8, payload)) return false;
    cal = t;
    return true;
}

bool radio_cal_reset() {
    std::remove(g_path);
    // remove мог не сработать (файл занят) — проверяем фактическое состояние.
    std::FILE* f = std::fopen(g_path, "rb");
    if (f) {
        std::fclose(f);
        return false;
    }
    return true;
}

const char* radio_cal_path() { return g_path; }

bool radio_cal_set_path(const char* path) {
    if (!path || !path[0]) return false;
    const size_t n = std::strlen(path);
    if (n >= RADIO_CAL_PATH_MAX) return false;
    std::memcpy(g_path, path, n + 1);
    return true;
}

} // namespace fs
