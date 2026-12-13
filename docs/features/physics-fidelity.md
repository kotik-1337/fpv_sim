# Feature: Physics fidelity — ground effect, TPA/anti-gravity, I-term rotation, RPM-телеметрия

**Статус:** PARTIAL (P1/P2): A2-01 DONE (PR #11); A2-02..04 NEXT · **Владелец:** Agent 2 (Physics/FC) · **Со-владелец:** Agent 6 (QA)
**ТЗ:** §6.4 (аэро), §6.6 (FC), §8.1 · **Бэклог:** A2-01, A2-02, A2-03, A2-04

## Цель

Поднять реализм и устойчивость полёта: тяга у земли (ground effect), подавление дрожания на полном газе (TPA + anti-gravity), поворот I-вектора при рыскании (I-term rotation), реальная RPM-телеметрия вместо оценки.

## Объём и DoD

- **A2-01 Ground effect** (P1) — **DONE (PR #11)**: моментная теория, `h/R < 2`; тест `tests/test_ground_effect.cpp` (curve, thrust order, no oscillation, roll symmetry); без раскачки.
- **A2-02 TPA + anti-gravity** (P2): как в BF 4.5; `test_dynamic` на gas 0.9 без overshoot > 15%.
- **A2-03 I-term rotation** (P2): поворот I-вектора при yaw; тест FUNNEL-маневра.
- **A2-04 RPM-телеметрия** (P2): `FCInput.rpm` из модели мотора уже есть; фильтр/валидация + fallback; контур замкнут по RPM.

## Метрики приёмки

| Метрика | Цель |
|---|---|
| Прирост тяги у земли (`h = R`) | 10–25% (без раскачки) |
| Overshoot на gas 0.9 | ≤ 15% |
| FUNNEL: удержание угла | без переворота |
| RPM: расхождение оценка/модель | ≤ 5% |

## Зависимости

- Зависит от: A9-01 (P0 gate по yaw снят; roll/pitch = A2-09).
- Связано: A2-05..07 (профили/payload, LATER).
