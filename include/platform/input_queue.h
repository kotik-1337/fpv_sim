#pragma once
#include "core/ringbuf.h"
#include "platform/hid.h"

namespace fs {

// A4-10: SPSC-очередь стиков с timestamp (ТЗ §6.1).
// Producer — поток HID (push), consumer — главный цикл (popNearest).
// Образцы монотонны по t_us: потребитель забирает ближайший к началу
// физического шага и отбрасывает устаревшие; при переполнении дропаем новый.
template<u32 N>
class InputQueue {
    static_assert((N & (N-1)) == 0, "InputQueue capacity must be power of two");
public:
    bool push(const StickSample& s) { return q_.push(s); }

    // Возвращает образец, ближайший по времени к t_us, в порядке возрастания
    // timestamp. Один образец может быть отложен (stash) до следующего вызова.
    bool popNearest(u64 t_us, StickSample& out) {
        StickSample cur;
        if (has_stash_) {
            cur = stash_;
            has_stash_ = false;
        } else if (!q_.pop(cur)) {
            return false;
        }

        StickSample next;
        while (q_.pop(next)) {
            if (dist_us(next.t_us, t_us) <= dist_us(cur.t_us, t_us)) {
                cur = next;         // cur дальше от цели — выбрасываем
            } else {
                stash_ = next;      // next ещё может понадобиться
                has_stash_ = true;
                break;
            }
        }
        out = cur;
        return true;
    }

    u32 size() const { return q_.size() + (has_stash_ ? 1u : 0u); }

    void clear() {
        q_.clear();
        has_stash_ = false;
    }

private:
    static u64 dist_us(u64 a, u64 b) { return a > b ? a - b : b - a; }

    Spsc<StickSample, N> q_;
    StickSample stash_{};
    bool has_stash_ = false;
};

// A4-05: конвейер ввода главного цикла «HID → SPSC-очередь → ближайший образец
// к шагу физики». Живёт в sim/loop.cpp, экспортируется для tests/test_hid.cpp,
// чтобы проверять реальный путь, а не только класс очереди.
template<u32 N>
class InputPipeline {
public:
    // Опрашивает hid не более max_polls раз; возвращает число образцов,
    // реально попавших в очередь (при переполнении новые дропаются).
    u32 pump(IHid* hid, u32 max_polls) {
        if (!hid) return 0;
        u32 n = 0;
        StickSample s{};
        while (n < max_polls) {
            if (!hid->poll(s)) break;
            if (!q_.push(s)) break;   // очередь полна: новый образец потерян
            ++n;
        }
        return n;
    }

    // Ближайший к t_us образец; false = очередь пуста (out не меняется).
    bool pop(u64 t_us, StickSample& out) { return q_.popNearest(t_us, out); }

    void clear() { q_.clear(); }
    u32 size() const { return q_.size(); }

private:
    InputQueue<N> q_;
};

} // namespace fs
