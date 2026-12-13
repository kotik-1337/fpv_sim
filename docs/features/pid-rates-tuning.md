# Feature: PID и Rates через UI (A9-04)

**Статус:** NEXT (P3) · **Владелец:** Agent 5 (UI) · **Со-владельцы:** Agent 2 (FC API), Agent 6 (регрессия), Agent 8 (acceptance)
**ТЗ:** §5.6 (`fc_api.h`), §6.6, §8.1 · **Бэклог:** A9-04, A5-12, A5-13, A2-10, A6-12, A8-10

## Цель

Дать пилоту настраивать PID и рейты из UI в полёте: слайдеры P/I/D/FF по осям в конфигураторских единицах, Apply/Reset/Autotune (F4), экран Rates (Actual/Betaflight, center/max, expo, transition).

## Объём

- UI «PID Tuning»: P/I/D/FF для R/P/Y, Apply/Reset/Autotune.
- UI «Rates»: type, center °/с, max °/с, expo, transition.
- A2-10: плавное применение конфига без разрыва continuous state (сейчас `fc_set_pid` реинициализирует фильтры).
- A6-12: автопрогон `test_bounce`/`test_dynamic`/`test_yaw_inertia` после Apply.
- A8-10: default values и acceptable ranges в `FEATURE_BACKLOG.md`.

## DoD

- [ ] Значения применяются на лету без скачка.
- [ ] Reset возвращает дефолт P40/I40/D30 и Actual rates 70→670°/с.
- [ ] Autotune из UI эквивалентен F4.
- [ ] Регрессии после Apply зелёные.

## Метрики приёмки

| Метрика | Цель |
|---|---|
| Скачок угловой скорости после Apply | ≤ 5% |
| Время автопрогона регрессии | ≤ 30 с |
| Доступные диапазоны | P 0…150, I 0…150, D 0…100, FF 0…200 |

## Зависимости

- Зависит от: A9-02 (UI framework), A9-01 (P0 gate).
- Связано: A5-06 (OSD-меню).
