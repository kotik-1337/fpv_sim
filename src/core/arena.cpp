#include "core/arena.h"

namespace fs {

Arena::Arena(void* memory, u32 bytes)
    : base_(static_cast<u8*>(memory)), size_(bytes), offset_(0) {}

void* Arena::alloc(u32 bytes, u32 alignment) {
    if (alignment < 1u) alignment = 1u;
    const u32 aligned = (offset_ + alignment - 1u) & ~(alignment - 1u);
    if (aligned > size_ || bytes > size_ - aligned) return nullptr;
    void* p = base_ + aligned;
    offset_ = aligned + bytes;
    return p;
}

void Arena::reset() { offset_ = 0; }
u32 Arena::used() const { return offset_; }
u32 Arena::capacity() const { return size_; }

} // namespace fs
