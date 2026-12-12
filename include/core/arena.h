#pragma once
#include "types.h"

namespace fs {

// Bump-allocator без освобождения по объектам; reset() обнуляет курсор.
class Arena {
public:
    Arena(void* memory, u32 bytes);
    void* alloc(u32 bytes, u32 alignment = 8u);
    void  reset();
    u32   used() const;
    u32   capacity() const;
private:
    u8* base_;
    u32 size_;
    u32 offset_;
};

} // namespace fs
