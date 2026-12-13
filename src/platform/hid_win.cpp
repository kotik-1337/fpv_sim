#include "platform/hid.h"
#include "core/constants.h"
#include "core/timer.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <hidsdi.h>
#include <setupapi.h>
#include <cstring>

namespace fs {

namespace {

// ТЗ §2.8: HID_REPORT_SIZE = 64.
constexpr DWORD REPORT_MAX = 64;

// Ищет интерфейс HID с VID/PID пульта и открывает его для overlapped-чтения.
// Возвращает INVALID_HANDLE_VALUE, если пульт не подключён.
HANDLE find_device() {
    GUID guid;
    HidD_GetHidGuid(&guid);
    HDEVINFO info = SetupDiGetClassDevsW(&guid, nullptr, nullptr,
                                        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (info == INVALID_HANDLE_VALUE) return INVALID_HANDLE_VALUE;

    HANDLE found = INVALID_HANDLE_VALUE;
    SP_DEVICE_INTERFACE_DATA ifd;
    std::memset(&ifd, 0, sizeof(ifd));
    ifd.cbSize = sizeof(ifd);
    for (DWORD i = 0; found == INVALID_HANDLE_VALUE; ++i) {
        if (!SetupDiEnumDeviceInterfaces(info, nullptr, &guid, i, &ifd)) break;

        DWORD needed = 0;
        SetupDiGetDeviceInterfaceDetailW(info, &ifd, nullptr, 0, &needed, nullptr);
        if (needed == 0 || needed > 2048) continue;

        // Структура detail имеет путь переменной длины: фиксированный буфер
        // нужного выравнивания + хвост под строку DevicePath.
        alignas(SP_DEVICE_INTERFACE_DETAIL_DATA_W) u8 buf[2048];
        std::memset(buf, 0, sizeof(buf));
        SP_DEVICE_INTERFACE_DETAIL_DATA_W* detail =
            reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf);
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(info, &ifd, detail, needed, nullptr, nullptr))
            continue;

        HANDLE h = CreateFileW(detail->DevicePath, GENERIC_READ | GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;

        HIDD_ATTRIBUTES attr;
        std::memset(&attr, 0, sizeof(attr));
        attr.Size = sizeof(attr);
        if (HidD_GetAttributes(h, &attr) &&
            attr.VendorID == static_cast<USHORT>(HID_VID) &&
            attr.ProductID == static_cast<USHORT>(HID_PID)) {
            found = h;
        } else {
            CloseHandle(h);
        }
    }
    SetupDiDestroyDeviceInfoList(info);
    return found;
}

// A4-09: неблокирующее чтение 64-байтных отчётов через overlapped ReadFile.
// Timestamp — QPC сразу после чтения (ТЗ §6.11), в микросекундах.
class WinHid final : public IHid {
public:
    WinHid() : handle_(INVALID_HANDLE_VALUE), pending_(false), seq_(0) {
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
        handle_ = find_device();
        if (handle_ == INVALID_HANDLE_VALUE) return false;
        HidD_SetNumInputBuffers(handle_, 64);   // меньше буфер → меньше лаг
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
            parsed = hid_parse_crsf_report(buf_, static_cast<u32>(bytes),
                                          t, ++seq_, out);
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

    HANDLE handle_;
    OVERLAPPED ov_;
    bool pending_;
    u8 seq_;
    u8 buf_[REPORT_MAX];
};

} // namespace

IHid* hid_create_native() { return new WinHid(); }

} // namespace fs
#endif // _WIN32
