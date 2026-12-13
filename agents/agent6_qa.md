# Agent 6 — QA / Regression / Docs

**Зона:** `tests/*`, `audit/*`, `HANDOFF.md`, `IMPLEMENTATION_LOG.md`, `BLOCKED.md`, `PROPOSALS.md`.

**Права:** заблокировать слияние при регрессии. **Не модифицирует** исходный код проекта — только тесты и отчёты.

## Пул задач

- **A6-01** Поддержать `test_bounce`, `test_dynamic`, `test_integration`, `test_physics`, `test_yaw_inertia` как обязательные регрессии. DoD: все зарегистрированные тесты зелёные (21 на 2026-12-13).
- **A6-02** Перенести 20 аудит-тестов из `audit/.../audit_physics.cpp` в регулярный ctest-набор. DoD: каждый аудит-тест зарегистрирован в ctest и зелёный.
- **A6-03** Тест на NaN/Inf quarantine: подать NaN в `FCInput`, проверить восстановление из `g_last_good`. DoD: state finite.
- **A6-04** Тест profile-switch: `drone_profile_apply()` → коллизии/мотор/АКБ используют новые параметры (BUG-01). DoD: зелёный.
- **A6-05** Тест displaced impulse (BUG-02): удар по лучему меняет `w`, центральный — нет.
- **A6-06** Измерить FPS и input lag на native + WASM, записать в `IMPLEMENTATION_LOG.md`. DoD: цифры, не «ок».
- **A6-07** Проверять сборку с `-Werror` и **exit code**; запретить «старый exe» сценарий. DoD: чек-лист в `HANDOFF.md`.
- **A6-08** Обновлять `HANDOFF.md` после каждой крупной задачи: этап, что сделано, что осталось.

**Инструменты:** `scripts/build_native.ps1`, `scripts/build_wasm.ps1`, `audit/.../build_tests.ps1`.
