#pragma once
// Golden-вектора, сгенерированные один раз PCG32 (seed=1) и закоммиченные.
// НЕ пересчитывать «на лету» — это эталон для теста детерминизма.

namespace fs_test {
constexpr unsigned PCG_SEED1[5] = {
    1412771199u, 1791099446u, 124312908u, 1968572995u, 1080415314u
};
constexpr unsigned PCG_SEED_C0FFEE[3] = {
    2601534214u, 1085474812u, 640052393u
};
}
