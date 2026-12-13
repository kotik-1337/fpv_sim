# Feature: Аудио (TASK-13 follow-ups)

**Статус:** PARTIAL (P2): база DONE (TASK-13); NEXT: A5-04 (CPU/underruns), A5-05 (WebAudio gesture) · **Владелец:** Agent 5 (Audio/UI)
**ТЗ:** §6.9, §8.3 · **Бэклог:** TASK-13, A5-04, A5-05, A5-01..03

## Цель

Довести процедурный синтез звука моторов до приёмки: WebAudio-жест в браузере и подтверждённый бюджет CPU < 2% при 44.1 кГц и 0 аудиофайлов.

## Уже сделано (`af0435a`)

Wavetable 256 sample, 4 mip, 8 harmonics, turbulence/wind/impact, SDL audio 44.1 кГц, `test_audio`; звук зависит от RPM.

## Остаток

- A5-05: WebAudio fallback в WASM (инициализация по user gesture, кнопка/клик).
- A5-04: замер CPU аудио < 2% и `audio_underruns()==0` в HUD/логе.

## DoD

- [ ] Chrome: звук после жеста, 0 ошибок консоли (A5-05).
- [ ] `audio_underruns() == 0` за 60 с (A5-04).
- [ ] CPU аудио < 2% (замер) (A5-04).
- [x] 0 аудиофайлов в репозитории (TASK-13).

## Метрики приёмки

| Метрика | Цель |
|---|---|
| f0 | `rpm/60·3` ± 1% |
| Underruns | 0 |
| CPU | < 2% |

## Зависимости

- Зависит от: ничего (TASK-13 сделан).
- Связано: A5-07 (battery sag в звуке/TASK-15).
