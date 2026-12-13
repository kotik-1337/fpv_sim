# Feature: Реальный пульт и калибровка (A9-03 / TASK-14)

**Статус:** PARTIAL (P2): Windows HID/CRSF/queue DONE (A4-09/A4-10, PR #6); NEXT: A4-02 Linux, A4-03 WebHID, A4-05 интеграция, A5-10/11 калибровка · **Владелец:** Agent 4 (Platform/Input) · **Со-владельцы:** Agent 5 (UI), Agent 6 (latency), Agent 8 (DoD)
**ТЗ:** §2.8 (INPUT_LATENCY_BUDGET_MS), §5.5 (`IHid`), §6.11 (опрос пульта), §8.3 · **Бэклог:** A9-03, A4-09, A4-10, A4-01..06, A5-10, A5-11, A6-11

## Цель

Заменить клавиатурный эмулятор (TASK-08a) реальным пультом RadioMaster Pocket `1209:4F54`, Mode 2 CRSF, 64-байтный репорт — без изменений `FCInput`. Добавить калибровку через UI и сохранение в профиль.

## Объём

- `IHid`: Windows hidapi в потоке + QPC; Linux hidraw + `EVIOCGRAB`; WebHID через `EM_JS` и кнопку «Подключить пульт» (user gesture).
- SPSC queue `pushNearest`/timestamp по §6.1; p99 ≤ 3 мс.
- UI «Radio»: Connect, список устройств, live stick bars, Endpoints/Trim, калибровка min/max/center, реверс оси.
- Сохранение калибровки в `include/config/drone_profile.h`.
- `test_hid_latency`; smoke с реальным пультом (если появится); Gamepad fallback.

## DoD

- [ ] Пульт управляет стиками без SDL Joystick, эмулятор остаётся fallback.
- [ ] p99 задержки ≤ 3 мс, seq монотонен, drop-oldest при переполнении.
- [ ] WebHID работает в Chrome по жесту, 0 ошибок консоли.
- [ ] Калибровка сохраняется и переживает перезапуск.

## Метрики приёмки

| Метрика | Цель |
|---|---|
| Задержка пульт→физика p99 | ≤ 3 мс |
| Потеря пакетов | 0 при нормальной частоте |
| Оси/кнопки | 8 осей / 24 кнопки, Mode 2 |

## Зависимости

- Зависит от: наличия пульта для smoke-теста (без него WebHID/эмулятор); A9-02 для UI-экрана.
- Блокирует: TASK-16 (§8.3 latency).
