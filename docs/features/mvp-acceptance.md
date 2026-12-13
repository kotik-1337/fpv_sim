# Feature: MVP acceptance — HUD/телеметрия/replay и §8.3 (TASK-15/16)

**Статус:** PARTIAL (P1) · **Владелец:** Agent 6 (QA) + Agent 8 (Features) · **Со-владельцы:** Agent 1 (replay), Agent 4 (HID latency), Agent 3 (render)
**ТЗ:** §8.3 (приёмочные тесты), §11 TASK-15/16, §6.10 · **Бэклог:** TASK-15, TASK-15r, TASK-16, TASK-16a, A3-06, A5-12, A6-06, A7-03

## Цель

Закрыть MVP: replay-детерминизм, полная телеметрия, приёмка §8.3. Это граница MVP / PHASE GATE (L-17).

## Объём

- TASK-15r: `sim/replay.cpp` — `seed + timeline` → детерминированный прогон; хэш совпадает с оригиналом.
- A3-06: ворота-триггеры для lap timer.
- A5-12: live PID-tune из UI (см. `pid-rates-tuning.md`).
- TASK-16a: прогнать §8.3 и приложить цифры.

## DoD (§8.3)

- [ ] 60+ FPS на Core 2 Duo E8400 @ 3.0 ГГц + GeForce 8600 GT, 1280×720, scale 0.75.
- [ ] 1000 физических тиков/с, отклонение < 0.1%.
- [ ] RAM < 80 МБ, бинарник < 5 МБ (WASM gzip < 3 МБ).
- [ ] Старт до первого кадра < 300 мс.
- [ ] Задержка пульт→физика p99 ≤ 3 мс.
- [ ] `ctest` 100% passed.
- [ ] WASM в Chrome; Gamepad fallback в Firefox.
- [ ] 0 аудио/текстурных файлов.

## Метрики приёмки

| Метрика | Цель |
|---|---|
| Replay-хэш | бит-в-бит равен |
| FPS | ≥ 60 |
| RAM / binary | < 80 МБ / < 5 МБ |
| Startup | < 300 мс |

## Зависимости

- Зависит от: A9-03 (p99), render-polish (FPS), TASK-15r.
- Блокирует: PHASE 2 (TASK-17+).
