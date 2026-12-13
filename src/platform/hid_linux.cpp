#include "platform/hid.h"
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

u64 monotonic_us() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<u64>(ts.tv_sec) * 1000000ull +
           static_cast<u64>(ts.tv_nsec) / 1000ull;
}

// A4-02: ищет /dev/hidraw*, чей VID/PID совпадает с пультом (ТЗ §6.11).
// Возвращает fd или -1. Открытие неблокирующее: poll() никогда не виснет.
int open_radio() {
    DIR* dev = opendir("/dev");
    if (!dev) return -1;
    int found = -1;
    dirent* e = nullptr;
    while (found < 0 && (e = readdir(dev)) != nullptr) {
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
            // Забираем устройство у evdev-джойстика, чтобы стики не дублировались.
            // hidraw может не поддержать EVIOCGRAB (ENOTTY) — это не фатально.
            (void)ioctl(fd, EVIOCGRAB, 1);
            std::fprintf(stderr, "[hid] linux %s (%04x:%04x)\n", path,
                         static_cast<unsigned>(info.vendor),
                         static_cast<unsigned>(static_cast<__u16>(info.product)));
            found = fd;
        } else {
            ::close(fd);
        }
    }
    closedir(dev);
    return found;
}

// A4-02: raw HID на Linux. Timestamp — CLOCK_MONOTONIC сразу после read()
// (ТЗ §6.11), разбор отчёта общий с Windows: hid_parse_crsf_report().
class LinuxHid final : public IHid {
public:
    LinuxHid() : fd_(-1), seq_(0) {}
    ~LinuxHid() override { close(); }

    bool open() override {
        if (fd_ >= 0) return true;
        fd_ = open_radio();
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
        return hid_parse_crsf_report(buf, static_cast<u32>(n), monotonic_us(),
                                    ++seq_, out);
    }

    const char* name() const override { return "linux-hidraw 1209:4F54"; }

private:
    int fd_;
    u8 seq_;
};

} // namespace

IHid* hid_create_native() { return new LinuxHid(); }

} // namespace fs

#endif // __linux__ && !__EMSCRIPTEN__
