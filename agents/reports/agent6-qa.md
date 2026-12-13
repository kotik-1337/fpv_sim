# Agent 6 (QA) — отчёт

## A6-09: регрессия инерции yaw после возврата стика в центр (A9-01)

Ветка: `agent/agent6-qa/A6-09-yaw-inertia-test`

### [PLAN]
- Создать `tests/test_yaw_inertia.cpp` (подхватывается CMake автоматически).
- Сценарий: газ 0.5, yaw стик 0→0.5→0 с рампой 2.5/с, замер `w.z` и `att_yaw`
  через 0.2/0.5/1.0/2.0 с после центра (+0.3 с — точка из DoD).
- Порог DoD: `|w.z| <= 0.1 рад/с` через 0.3 с после центра (проверяется на 0.3/0.5/1.0/2.0 с).
- Санити: пик `|w.z|` после центра > 1 рад/с, иначе стимул ничего не проверяет.
- Доказать красное состояние на текущем коде; продуктовый код НЕ трогать (это A2-08).

### [PROGRESS]
- `git fetch origin`, `main` актуален (`6789271`), создана ветка `agent/agent6-qa/A6-09-yaw-inertia-test`.
- Написан `tests/test_yaw_inertia.cpp`.
- Сборка: `.\scripts\build_native.ps1` → configure/build OK, новый exe собран
  (`[33/34] Linking CXX executable test_yaw_inertia.exe`), exit code 1 — из-за нового теста,
  остальные 16/16 тестов прошли.
- Красное состояние подтверждено: `build\test_yaw_inertia.exe` → exit code 1.

### Красный тест (доказательство, текущий код)
```
> .\build\test_yaw_inertia.exe
peak |w.z| in first 0.5 s after center: 2.317 rad/s
  +0.2 s after center: w.z=-0.823 rad/s  att_yaw=-167.2 deg
  +0.3 s after center: w.z=-0.212 rad/s  att_yaw=-170.0 deg
  +0.5 s after center: w.z=+0.214 rad/s  att_yaw=-169.0 deg
  +1.0 s after center: w.z=-0.028 rad/s  att_yaw=-167.6 deg
  +2.0 s after center: w.z=-0.000 rad/s  att_yaw=-167.7 deg
  check +0.3 s: |w.z|=0.212 <= 0.100
FAIL C:/Users/Kot/Documents/fpv_sim/tests/test_yaw_inertia.cpp:92: std::fabs(w_sample[i]) <= 0.1f
  check +0.5 s: |w.z|=0.214 <= 0.100
FAIL C:/Users/Kot/Documents/fpv_sim/tests/test_yaw_inertia.cpp:92: std::fabs(w_sample[i]) <= 0.1f
  check +1.0 s: |w.z|=0.028 <= 0.100
  check +2.0 s: |w.z|=0.000 <= 0.100
test_yaw_inertia: FAILED (2)
EXIT=1
```
Вывод: через 0.3 и 0.5 с после центра yaw-скорость ~0.21 рад/с (в 2× выше DoD),
с затуханием к 1.0 с. Баг «доедания» воспроизводится; передать A2-08 (Physics/FC).

### [DONE]
- Изменённые файлы: `tests/test_yaw_inertia.cpp`, `agents/reports/agent6-qa.md`.
- Сборка: `.\scripts\build_native.ps1` — build OK; ctest 16/17 passed,
  падает только новый `test_yaw_inertia` (ожидаемо, красный до фикса A2-08).
- Регрессии `test_bounce`, `test_dynamic`, `test_integration`, `test_physics` зелёные.
- Ветка: `agent/agent6-qa/A6-09-yaw-inertia-test` (запушена).
- PR: не создан — `gh` не установлен в системе. Ветка запушена:
  `agent/agent6-qa/A6-09-yaw-inertia-test` (commit `e8257cc`). Решение о PR принимает оркестратор.
