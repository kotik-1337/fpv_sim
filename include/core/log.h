#pragma once

namespace fs {

enum class LogLevel { Debug, Info, Warn, Error };
void fs_log(LogLevel level, const char* fmt, ...);

} // namespace fs

#if defined(FS_DEBUG)
  #define FS_LOG(level, ...) ::fs::fs_log((level), __VA_ARGS__)
#else
  #define FS_LOG(level, ...) ((void)0)
#endif
