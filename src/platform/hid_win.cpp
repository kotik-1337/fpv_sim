#include "platform/hid.h"
#include "platform/hid_hotplug.h"
#include "core/constants.h"
#include "core/timer.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dbt.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <setupapi.h>
#include <cstdio>
#include <cstring>

namespace fs {

namespace {

// ТЗ §2.8: HID_REPORT_SIZE = 64.
constexpr DWORD REPORT_MAX = 64;

// A4-21: IOCTL_HID_GET_REPORT_DESCRIPTOR из hidport.h:
// CTL_CODE(FILE_DEVICE_KEYBOARD, 1, METHOD_NEITHER, FILE_ANY_ACCESS).
// hidport.h не входит в SDK, поэтому код задан явно.
constexpr DWORD IOCTL_HID_GET_REPORT_DESCRIPTOR_A21 =
    (0x0000000BUL << 16) | (1u << 2) | 3u;   // 0x000B0007

// A4-16: найденный интерфейс HID: описание для UI + путь для CreateFileW.
// Путь хранится рядом, потому что HidDeviceInfo (публичный контракт) его не
// содержит, а open(index) должен открыть ровно то устройство, что в списке.
struct WinEntry {
    HidDeviceInfo info;
    wchar_t path[512];
};

WinEntry g_entries[HID_DEVICES_MAX];
u32 g_entry_count = 0;
u32 g_entry_total = 0;

void copy_wide(const wchar_t* src, char* dst, u32 cap) {
    if (cap == 0) return;
    dst[0] = 0;
    if (!src) return;
    WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, static_cast<int>(cap),
                        nullptr, nullptr);
    dst[cap - 1] = 0;
}

void copy_path(wchar_t* dst, u32 cap, const wchar_t* src) {
    u32 i = 0;
    for (; src && src[i] && i + 1 < cap; ++i) dst[i] = src[i];
    dst[i] = 0;
}

bool parse_hex4(const wchar_t* p, unsigned& out) {
    unsigned v = 0;
    for (u32 i = 0; i < 4; ++i) {
        const wchar_t c = p[i];
        unsigned d;
        if (c >= L'0' && c <= L'9') d = static_cast<unsigned>(c - L'0');
        else if (c >= L'a' && c <= L'f') d = static_cast<unsigned>(c - L'a') + 10;
        else if (c >= L'A' && c <= L'F') d = static_cast<unsigned>(c - L'A') + 10;
        else return false;
        v = (v << 4) | d;
    }
    out = v;
    return true;
}

bool has_prefix_ci(const wchar_t* s, const wchar_t* prefix) {
    for (u32 i = 0; prefix[i]; ++i) {
        wchar_t c = s[i];
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
        if (c != prefix[i]) return false;
    }
    return true;
}

// A4-16: VID/PID прямо из пути интерфейса (hid#vid_1209&pid_4f54&mi_00...).
// Дешёвая проверка до CreateFile: чужие HID-интерфейсы не открываются.
bool path_matches_radio(const wchar_t* path) {
    const wchar_t* vid = nullptr;
    const wchar_t* pid = nullptr;
    for (const wchar_t* p = path; *p; ++p) {
        if (has_prefix_ci(p, L"vid_")) vid = p + 4;
        else if (has_prefix_ci(p, L"pid_")) pid = p + 4;
    }
    unsigned v = 0, d = 0;
    return vid && pid && parse_hex4(vid, v) && parse_hex4(pid, d) &&
           v == HID_VID && d == HID_PID;
}

// A4-16: один проход SetupAPI. primary_only = только интерфейсы
// joystick/gamepad (usage page 1); иначе любой интерфейс с VID/PID пульта.
void collect_interfaces(bool primary_only) {
    GUID guid;
    HidD_GetHidGuid(&guid);
    HDEVINFO set = SetupDiGetClassDevsW(&guid, nullptr, nullptr,
                                        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return;

    SP_DEVICE_INTERFACE_DATA ifd;
    std::memset(&ifd, 0, sizeof(ifd));
    ifd.cbSize = sizeof(ifd);
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &guid, i, &ifd); ++i) {
        DWORD needed = 0;
        SetupDiGetDeviceInterfaceDetailW(set, &ifd, nullptr, 0, &needed, nullptr);
        if (needed == 0 || needed > 2048) continue;

        // Структура detail имеет путь переменной длины: фиксированный буфер
        // нужного выравнивания + хвост под строку DevicePath.
        alignas(SP_DEVICE_INTERFACE_DETAIL_DATA_W) u8 buf[2048];
        std::memset(buf, 0, sizeof(buf));
        SP_DEVICE_INTERFACE_DETAIL_DATA_W* detail =
            reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf);
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &ifd, detail, needed, nullptr, nullptr))
            continue;
        if (!path_matches_radio(detail->DevicePath)) continue;

        // Строки и caps читаются с read-доступа; 0-доступ — запасной вариант,
        // если устройство занято чужим эксклюзивным открытием.
        HANDLE h = CreateFileW(detail->DevicePath, GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE)
            h = CreateFileW(detail->DevicePath, 0,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                            OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;

        HIDD_ATTRIBUTES attr;
        std::memset(&attr, 0, sizeof(attr));
        attr.Size = sizeof(attr);
        if (!HidD_GetAttributes(h, &attr) ||
            attr.VendorID != static_cast<USHORT>(HID_VID) ||
            attr.ProductID != static_cast<USHORT>(HID_PID)) {
            CloseHandle(h);
            continue;
        }

        bool usable = false, primary = false;
        PHIDP_PREPARSED_DATA pp = nullptr;
        if (HidD_GetPreparsedData(h, &pp)) {
            HIDP_CAPS caps;
            std::memset(&caps, 0, sizeof(caps));
            if (HidP_GetCaps(pp, &caps) == HIDP_STATUS_SUCCESS) {
                usable = caps.InputReportByteLength > 0;
                primary = caps.UsagePage == 1 && (caps.Usage == 4 || caps.Usage == 5);
            }
            HidD_FreePreparsedData(pp);
        }
        if (!usable || (primary_only && !primary)) {
            CloseHandle(h);
            continue;
        }

        HidDeviceInfo info;
        std::memset(&info, 0, sizeof(info));
        info.vid = static_cast<u16>(attr.VendorID);
        info.pid = static_cast<u16>(attr.ProductID);
        wchar_t wbuf[128];
        wbuf[0] = 0;
        if (HidD_GetProductString(h, wbuf, sizeof(wbuf)))
            copy_wide(wbuf, info.product, sizeof(info.product));
        wbuf[0] = 0;
        if (HidD_GetManufacturerString(h, wbuf, sizeof(wbuf)))
            copy_wide(wbuf, info.manufacturer, sizeof(info.manufacturer));
        wbuf[0] = 0;
        if (HidD_GetSerialNumberString(h, wbuf, sizeof(wbuf)))
            copy_wide(wbuf, info.serial, sizeof(info.serial));
        CloseHandle(h);

        // Одно физическое устройство отдаёт несколько HID-коллекций:
        // дедуп по серийнику, иначе в списке будет один пульт N раз.
        bool dup = false;
        if (info.serial[0]) {
            for (u32 k = 0; k < g_entry_count; ++k) {
                if (std::strcmp(g_entries[k].info.serial, info.serial) == 0) {
                    dup = true;
                    break;
                }
            }
        }
        if (dup) continue;
        ++g_entry_total;
        if (g_entry_count < HID_DEVICES_MAX) {
            WinEntry& e = g_entries[g_entry_count++];
            e.info = info;
            copy_path(e.path, 512, detail->DevicePath);
        }
    }
    SetupDiDestroyDeviceInfoList(set);
}

// A4-16: обновляет g_entries (стабильный порядок = hid_devices_sort).
u32 refresh_devices() {
    g_entry_count = 0;
    g_entry_total = 0;
    collect_interfaces(true);
    if (g_entry_count == 0) collect_interfaces(false);
    for (u32 i = 1; i < g_entry_count; ++i) {
        const WinEntry key = g_entries[i];
        u32 j = i;
        while (j > 0 && hid_device_compare(g_entries[j - 1].info, key.info) > 0) {
            g_entries[j] = g_entries[j - 1];
            --j;
        }
        g_entries[j] = key;
    }
    for (u32 i = 0; i < g_entry_count; ++i)
        g_entries[i].info.index = static_cast<u8>(i);
    return g_entry_total;
}

HANDLE open_index(u8 index) {
    refresh_devices();
    if (index >= g_entry_count) return INVALID_HANDLE_VALUE;
    return CreateFileW(g_entries[index].path, GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                       OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
}

// A4-21: сырой HID report descriptor через IOCTL_HID_GET_REPORT_DESCRIPTOR.
// IOCTL METHOD_NEITHER, а handle открыт с FILE_FLAG_OVERLAPPED, поэтому
// запрос идёт с OVERLAPPED и ожиданием события.
bool read_report_descriptor(HANDLE h, u8* buf, u32 cap, u32& len) {
    len = 0;
    OVERLAPPED ov;
    std::memset(&ov, 0, sizeof(ov));
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ov.hEvent) return false;
    DWORD bytes = 0;
    BOOL ok = DeviceIoControl(h, IOCTL_HID_GET_REPORT_DESCRIPTOR_A21,
                              nullptr, 0, buf, cap, &bytes, &ov);
    if (!ok && GetLastError() == ERROR_IO_PENDING) {
        WaitForSingleObject(ov.hEvent, 1000);
        ok = GetOverlappedResult(h, &ov, &bytes, FALSE);
    }
    CloseHandle(ov.hEvent);
    if (!ok || bytes == 0) return false;
    len = bytes;
    return true;
}

// A4-21: раскладка отчёта из дескриптора; при отказе остаётся AUTO по длине.
void query_report_desc(HANDLE h) {
    u8 raw[256];
    u32 n = 0;
    HidReportDesc desc;
    if (read_report_descriptor(h, raw, sizeof(raw), n) &&
        hid_parse_report_descriptor(raw, n, desc)) {
        hid_set_report_desc(desc);
        std::fprintf(stderr,
                     "[hid] descriptor: layout=%s axes=%u buttons=%uB prefix=%u\n",
                     desc.layout == HID_LAYOUT_CLASSIC ? "classic" : "advanced",
                     static_cast<unsigned>(desc.axis_count),
                     static_cast<unsigned>(desc.button_bytes),
                     static_cast<unsigned>(desc.prefix_bytes));
        return;
    }
    hid_set_report_desc(hid_report_desc_default());
    std::fprintf(stderr, "[hid] descriptor unavailable: layout by length\n");
}

// A4-15: WM_DEVICECHANGE без правки window_sdl.cpp (его зона — Agent 3).
// Message-only окно живёт в HID-слое; SDL_PollEvent диспетчеризует сообщения
// чужих окон в их WndProc, поэтому событие доходит до g_rescan_flag.
// Если окно/сообщения недоступны, остаётся резервный скан раз в 500 мс.
HWND g_notify_wnd = nullptr;
bool g_rescan_flag = false;

LRESULT CALLBACK notify_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_DEVICECHANGE &&
        (wp == DBT_DEVICEARRIVAL || wp == DBT_DEVICEREMOVECOMPLETE ||
         wp == DBT_DEVNODES_CHANGED)) {
        g_rescan_flag = true;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

void ensure_notify_window() {
    if (g_notify_wnd) return;
    WNDCLASSW wc;
    std::memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = notify_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"fs_hid_notify";
    RegisterClassW(&wc);   // повторная регистрация безопасна
    g_notify_wnd = CreateWindowExW(0, L"fs_hid_notify", L"", 0, 0, 0, 0, 0,
                                   HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    if (!g_notify_wnd) return;
    DEV_BROADCAST_DEVICEINTERFACE_W filter;
    std::memset(&filter, 0, sizeof(filter));
    filter.dbcc_size = sizeof(filter);
    filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    HidD_GetHidGuid(&filter.dbcc_classguid);
    RegisterDeviceNotificationW(g_notify_wnd, &filter, DEVICE_NOTIFY_WINDOW_HANDLE);
}

// A4-09: неблокирующее чтение 64-байтных отчётов через overlapped ReadFile.
// Timestamp — QPC сразу после чтения (ТЗ §6.11), в микросекундах.
class WinHid final : public IHid {
public:
    explicit WinHid(u8 index) : index_(index), handle_(INVALID_HANDLE_VALUE),
                                pending_(false), seq_(0) {
        std::memset(&ov_, 0, sizeof(ov_));
        std::memset(buf_, 0, sizeof(buf_));
        ov_.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    }
    ~WinHid() override {
        close();
        if (ov_.hEvent) {
            CloseHandle(ov_.hEvent);
            ov_.hEvent = nullptr;
        }
    }

    bool open() override {
        if (handle_ != INVALID_HANDLE_VALUE) return true;
        if (!ov_.hEvent) return false;
        handle_ = open_index(index_);
        if (handle_ == INVALID_HANDLE_VALUE) return false;
        HidD_SetNumInputBuffers(handle_, 64);   // меньше буфер → меньше лаг
        // A4-20: объявленная длина input-отчёта для диагностики пробы.
        PHIDP_PREPARSED_DATA pp = nullptr;
        if (HidD_GetPreparsedData(handle_, &pp)) {
            HIDP_CAPS caps;
            std::memset(&caps, 0, sizeof(caps));
            if (HidP_GetCaps(pp, &caps) == HIDP_STATUS_SUCCESS)
                hid_set_input_report_length(caps.InputReportByteLength);
            HidD_FreePreparsedData(pp);
        }
        // A4-21: раскладка отчёта (classic/advanced, оси, кнопки, report ID).
        query_report_desc(handle_);
        pending_ = false;
        return true;
    }

    void close() override {
        if (handle_ != INVALID_HANDLE_VALUE) {
            if (pending_) CancelIo(handle_);
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
        pending_ = false;
    }

    bool poll(StickSample& out) override {
        if (handle_ == INVALID_HANDLE_VALUE) return false;
        if (!pending_ && !begin_read()) return false;
        if (WaitForSingleObject(ov_.hEvent, 0) != WAIT_OBJECT_0) return false;

        DWORD bytes = 0;
        const BOOL ok = GetOverlappedResult(handle_, &ov_, &bytes, FALSE);
        pending_ = false;
        bool parsed = false;
        if (ok && bytes > 0) {
            const u64 t = timer_now_us();
            // A4-20: сырой отчёт для --radio-probe (sink в игре не задан).
            hid_emit_raw_report(buf_, static_cast<u32>(bytes));
            parsed = hid_parse_report(buf_, static_cast<u32>(bytes),
                                      hid_report_desc(), t, ++seq_, out);
            // A4-21: дескриптор мог описать не тот collection (или report ID
            // не входит в фактические данные) — пробуем AUTO по длине.
            if (!parsed && hid_report_desc().layout != HID_LAYOUT_UNKNOWN)
                parsed = hid_parse_report(buf_, static_cast<u32>(bytes),
                                          hid_report_desc_default(), t, seq_, out);
        }
        begin_read();   // сразу ставим следующее чтение в очередь
        return parsed;
    }

    const char* name() const override { return "win32-hid 1209:4F54"; }

private:
    bool begin_read() {
        if (handle_ == INVALID_HANDLE_VALUE || pending_) return false;
        ov_.Internal = 0;
        ov_.InternalHigh = 0;
        ov_.Offset = 0;
        ov_.OffsetHigh = 0;
        ResetEvent(ov_.hEvent);
        if (!ReadFile(handle_, buf_, REPORT_MAX, nullptr, &ov_)) {
            if (GetLastError() != ERROR_IO_PENDING) return false;
        }
        pending_ = true;   // при мгновенном завершении событие уже взведено
        return true;
    }

    u8 index_;
    HANDLE handle_;
    OVERLAPPED ov_;
    bool pending_;
    u8 seq_;
    u8 buf_[REPORT_MAX];
};

// A4-16: платформенный бэкенд пульта для HidHotplug.
class WinBackend final : public IHidBackend {
public:
    u32 enumerate(HidDeviceInfo* out, u32 max) override {
        const u32 n = refresh_devices();
        if (out) {
            for (u32 i = 0; i < g_entry_count && i < max; ++i)
                out[i] = g_entries[i].info;
        }
        return n;
    }
    IHid* open(u8 index) override { return new WinHid(index); }
    bool rescan_requested() override {
        ensure_notify_window();
        const bool r = g_rescan_flag;
        g_rescan_flag = false;
        return r;
    }
    void shutdown() override {
        if (g_notify_wnd) {
            DestroyWindow(g_notify_wnd);
            g_notify_wnd = nullptr;
        }
    }
};

} // namespace

IHidBackend* hid_platform_backend() {
    static WinBackend backend;
    return &backend;
}

IHid* hid_create_native() { return new WinHid(0); }

} // namespace fs
#endif // _WIN32
