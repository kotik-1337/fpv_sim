#pragma once
#include "types.h"
#include <atomic>

namespace fs {

// SPSC-очередь фиксированной ёмкости. N обязательно степень двойки.
template<class T, u32 N>
class Spsc {
    static_assert((N & (N-1)) == 0, "Spsc capacity must be power of two");
public:
    Spsc() : head_(0), tail_(0) {}

    bool push(const T& v) {
        const u32 h = head_.load(std::memory_order_relaxed);
        const u32 t = tail_.load(std::memory_order_acquire);
        if (h - t >= N) return false;                 // drop newest
        data_[h & (N-1)] = v;
        head_.store(h+1, std::memory_order_release);
        return true;
    }

    bool pop(T& out) {
        const u32 t = tail_.load(std::memory_order_relaxed);
        const u32 h = head_.load(std::memory_order_acquire);
        if (h == t) return false;
        out = data_[t & (N-1)];
        tail_.store(t+1, std::memory_order_release);
        return true;
    }

    u32 size() const {
        return head_.load(std::memory_order_acquire) -
               tail_.load(std::memory_order_acquire);
    }

    void clear() {
        head_.store(0, std::memory_order_relaxed);
        tail_.store(0, std::memory_order_relaxed);
    }

private:
    alignas(64) T data_[N];
    alignas(64) std::atomic<u32> head_;
    alignas(64) std::atomic<u32> tail_;
};

} // namespace fs
