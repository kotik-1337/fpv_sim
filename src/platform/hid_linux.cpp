#include "platform/hid.h"
#include "platform/hid_hotplug.h"
#include "core/constants.h"

#if defined(__linux__) && !defined(__EMSCRIPTEN__)

#include <dirent.h>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#include <cstdio>
#include <cstring>

namespace fs {

namespace {

// A4-16: найденный hidraw-интерфейс: описание + путь для open(index).
struct LinuxEntry {
    HidDeviceInfo info;
    char path[64];
};

LinuxEntry g_entries[HID_DEVICES_MAX];
u32 g_entry_count = 0;
u32 g_entry_total = 0;

u64 monotonic_us() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<u64>(ts.tv_sec) * 1000000ull +
           static_cast<u64>(ts.tv_nsec) / 1000ull;
}

void copy_str(char* dst, u32 cap, const char* src) {
    if (cap == 0) return;
    u32 i = 0;
    for (; src && src[i] && i + 1 < cap; ++i) dst[i] = src[i];
    dst[i] = 0;
}

// A4-16: перебирает /dev/hidraw* и собирает интерфейсы с VID/PID пульта.
// Порядок стабильный (hid_device_compare), index = позиция.
u32 refresh_devices() {
    g_entry_count = 0;
    g_entry_total = 0;
    DIR* dev = opendir("/dev");
    if (!dev) return 0;
    dirent* e = nullptr;
    while ((e = readdir(dev)) != nullptr) {
        if (std::strncmp(e->d_name, "hidraw", 6) != 0) continue;
        char path[64];
        std::snprintf(path, sizeof(path), "/dev/%s", e->d_name);
        const int fd = ::open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        hidraw_devinfo info;
        std::memset(&info, 0, sizeof(info));
        if (ioctl(fd, HIDIOCGRAWINFO, &info) == 0 &&
            info.vendor == static_cast<__u32>(HID_VID) &&
            info.product == static_cast<__s16>(HID_PID)) {
            ++g_entry_total;
            if (g_entry_count < HID_DEVICES_MAX) {
                LinuxEntry& le = g_entries[g_entry_count++];
                std::memset(&le, 0, sizeof(le));
                le.info.vid = static_cast<u16>(info.vendor);
                le.info.pid = static_cast<u16>(static_cast<__u16>(info.product));
                char name[128];
                std::memset(name, 0, sizeof(name));
                if (ioctl(fd, HIDIOCGRAWNAME(sizeof(name)), name) >= 0)
                    copy_str(le.info.product, sizeof(le.info.product), name);
                char uniq[64];
                std::memset(uniq, 0, sizeof(uniq));
                if (ioctl(fd, HIDIOCGRAWUNIQ(sizeof(uniq)), uniq) >= 0)
                    copy_str(le.info.serial, sizeof(le.info.serial), uniq);
                std::snprintf(le.path, sizeof(le.path), "%s", path);
            }
        }
        ::close(fd);
    }
    closedir(dev);

    for (u32 i = 1; i < g_entry_count; ++i) {
        const LinuxEntry key = g_entries[i];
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

// A4-02: открывает выбранный hidraw-интерфейс. Забирает устройство у
// evdev-джойстика, чтобы стики не дублировались (EVIOCGRAB может вернуть
// ENOTTY на hidraw — это не фатально).
int open_index(u8 index) {
    refresh_devices();
    if (index >= g_entry_count) return -1;
    const int fd = ::open(g_entries[index].path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;
    (void)ioctl(fd, EVIOCGRAB, 1);
    // A4-21: раскладка отчёта из HID report descriptor (HIDIOCGRDESC):
    // classic = кнопки первыми, advanced = N осей и кнопки по смещению N*2.
    hidraw_report_descriptor rdesc;
    std::memset(&rdesc, 0, sizeof(rdesc));
    rdesc.size = sizeof(rdesc.value);
    if (ioctl(fd, HIDIOCGRDESC, &rdesc) >= 0) {
        HidReportDesc desc;
        if (hid_parse_report_descriptor(rdesc.value, rdesc.size, desc))
            hid_set_report_desc(desc);
    }
    std::fprintf(stderr, "[hid] linux %s (%04x:%04x)\n", g_entries[index].path,
                 static_cast<unsigned>(g_entries[index].info.vid),
                 static_cast<unsigned>(g_entries[index].info.pid));
    return fd;
}

// A4-02: raw HID на Linux. Timestamp — CLOCK_MONOTONIC сразу после read()
// (ТЗ §6.11), разбор отчёта общий с Windows: hid_parse_crsf_report().
class LinuxHid final : public IHid {
public:
    explicit LinuxHid(u8 index) : index_(index), fd_(-1), seq_(0) {}
    ~LinuxHid() override { close(); }

    bool open() override {
        if (fd_ >= 0) return true;
        fd_ = open_index(index_);
        return fd_ >= 0;
    }

    void close() override {
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }

    bool poll(StickSample& out) override {
        if (fd_ < 0) return false;
        u8 buf[HID_REPORT_SIZE];
        const ssize_t n = ::read(fd_, buf, sizeof(buf));
        if (n <= 0) return false;   // EAGAIN: нового отчёта нет
        // A4-20: сырой отчёт для --radio-probe (sink в игре не задан).
        hid_emit_raw_report(buf, static_cast<u32>(n));
        return hid_parse_crsf_report(buf, static_cast<u32>(n), monotonic_us(),
                                    ++seq_, out);
    }

    const char* name() const override { return "linux-hidraw 1209:4F54"; }

private:
    u8 index_;
    int fd_;
    u8 seq_;
};

// A4-16: платформенный бэкенд пульта для HidHotplug.
class LinuxBackend final : public IHidBackend {
public:
    u32 enumerate(HidDeviceInfo* out, u32 max) override {
        const u32 n = refresh_devices();
        if (out) {
            for (u32 i = 0; i < g_entry_count && i < max; ++i)
                out[i] = g_entries[i].info;
        }
        return n;
    }
    IHid* open(u8 index) override { return new LinuxHid(index); }
};

} // namespace

IHidBackend* hid_platform_backend() {
    static LinuxBackend backend;
    return &backend;
}

IHid* hid_create_native() { return new LinuxHid(0); }

} // namespace fs

#endif // __linux__ && !__EMSCRIPTEN__
