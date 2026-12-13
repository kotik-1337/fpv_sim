# Feature: PID и Rates через UI (A9-04)

**Статус:** NEXT (A2-13 P1; UI P2) · **Владелец:** Agent 5 (UI) · **Со-владельцы:** Agent 2 (FC API, parity рейтов), Agent 6 (регрессия), Agent 8 (acceptance)
**ТЗ:** §2.2, §5.6 (`fc_api.h`), §6.6, §6.12, §8.1 · **Бэклог:** A9-04, A5-12, A5-13, A5-18, A5-19, A2-10, A2-13, A2-14, A6-12, A6-17, A8-10

## Цель

Дать пилоту настраивать PID и рейты из UI в полёте: слайдеры P/I/D/FF по осям в конфигураторских единицах, Apply/Reset/Autotune (F4), экран Rates в стиле Betaflight Configurator (type, RC Rate, Super Rate, Expo, Throttle MID/EXPO, live-значения и график кривой).

## Объём

- UI «PID Tuning» (A5-12): P/I/D/FF для R/P/Y, Apply/Reset/Autotune.
- UI «Rates» (A5-13, базовая): type, center °/с, max °/с, expo, transition.
- A5-18: BF-style экран Rates: Rates type (Actual/Betaflight/Quick), RC Rate, Super Rate, Expo R/P/Y, Throttle MID/EXPO, live °/с по осям, график кривой через draw list, Apply/Reset, курсор/фокус/clamp.
- A5-19: persistence рейтов (вместе с A5-11) + кнопка «сброс к BF-дефолтам»; применение через `fc_set_pid`/`fc_set_rates`.
- A2-13: parity `fc_actual_rate_dps()` с Betaflight 4.5 `applyActualRates()` (Actual: center 70°/с, max 670°/с при rcRate=7/rate=67/expo=0) и BF-дефолтами типов Betaflight/Quick, если они реализованы.
- A2-14: безопасное применение рейтов на лету без разрыва continuous state (по аналогии с A2-10).
- A6-12: автопрогон `test_bounce`/`test_dynamic`/`test_yaw_inertia` после Apply PID.
- A6-17: тесты UI-логики рейтов (A6-16 занят проверкой рантайм-пути ввода A4-12).
- A8-10: default values и acceptable ranges в `FEATURE_BACKLOG.md`.

## DoD

- [ ] Значения применяются на лету без скачка.
- [ ] Reset возвращает дефолт P40/I40/D30 и Actual rates 70→670°/с.
- [ ] Autotune из UI эквивалентен F4.
- [ ] Регрессии после Apply зелёные.
- [ ] A2-13: golden-значения BF в тестах; отклонение < 1% на сетке 21×3 (центр < 0.5°/с) либо разрыв исправлен и записан в IMPLEMENTATION_LOG.
- [ ] A5-18: экран как в Betaflight, значения меняют поведение дрона сразу; скриншот native+WASM.
- [ ] A5-19: рейты переживают перезапуск; «Reset to BF defaults» возвращает 70→670°/с.
- [ ] A6-17: тесты редактирования, clamp, round-trip и регрессия после Apply.

## Метрики приёмки

| Метрика | Цель |
|---|---|
| Скачок угловой скорости после Apply | ≤ 5% |
| Отклонение rates от BF на сетке −1…+1 | < 1% (< 0.5°/с в центре) |
| Время автопрогона регрессии | ≤ 30 с |
| Доступные диапазоны | P 0…150, I 0…150, D 0…100, FF 0…200 |

## Зависимости

- Зависит от: A9-02 (UI framework), A9-01 (P0 gate); для UI — A5-14 (оболочка) и A5-15 (калибровка пульта: калибровка идёт ПЕРВОЙ).
- Порядок: A5-15 → A5-18 → A5-19/A6-17; A2-13 (parity) и A2-14 (API) параллельно, от UI не зависят.
- Связано: A5-06 (OSD-меню), A5-11 (persistence профиля).
