#include "core/log.h"
#include "core/assert.h"
#include <cstdio>
#include <cstdarg>
#include <cstdlib>

namespace fs {

void fs_log(LogLevel level, const char* fmt, ...) {
    const char* tag = "?";
    switch (level) {
        case LogLevel::Debug: tag = "DBG"; break;
        case LogLevel::Info:  tag = "INF"; break;
        case LogLevel::Warn:  tag = "WRN"; break;
        case LogLevel::Error: tag = "ERR"; break;
    }
    std::fprintf(stderr, "[%s] ", tag);
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
    std::fputc('\n', stderr);
}

void fs_assert_fail(const char* file, int line, const char* expr) {
    std::fprintf(stderr, "ASSERT: %s:%d: %s\n", file, line, expr);
    std::abort();
}

} // namespace fs
