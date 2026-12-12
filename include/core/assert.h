#pragma once

namespace fs {
[[noreturn]] void fs_assert_fail(const char* file, int line, const char* expr);
}

#if defined(FS_DEBUG)
  #define FS_ASSERT(cond) \
      do { if (!(cond)) ::fs::fs_assert_fail(__FILE__, __LINE__, #cond); } while (0)
#else
  #define FS_ASSERT(cond) ((void)0)
#endif
