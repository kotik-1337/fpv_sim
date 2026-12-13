# ACE FPV Simulator — A7-11 Research Summary: Track & Location Design

**Дата:** 2026-12-13
**Агент:** Agent 7 (Independent Auditor / Researcher)
**Ветка:** `agent/agent7-auditor/A7-11-track-design-research`
**Полный отчёт:** [`track-design-research.md`](track-design-research.md) (934 строки)
**Режим:** READ-ONLY по коду; изменения только в `audit/**` и `agents/reports/**`

---

## Что сделано

Проведён глубокий ресерч по четырём направлениям:

1. **FPV-симуляторы и трассы** — VelociDrone, Liftoff, DRL Sim, Tryp, Uncrashed, DCL, Rotor Rush, FPV Freerider, FPV Air 2, FPVSIM + нормы MultiGP/DRL.
2. **Дизайн окружений** — композиция (7 принципов), иерархия 1-3-9, цветовой сценарий, свет как навигация, модульные киты и их стресс-тесты, правила размещения вместо случайного разброса.
3. **Процедурная генерация связных миров** — `.kkrieger` (рецепты, не ассеты), shape grammar (CGA), WFC, SDF, terrain-aware placement, rejection, палитры; таблица применимости в C++14.
4. **Архетипы локаций, ворота и DSL** — Open Space, Underground Parking, Stadium; таксономия 13 типов ворот; hit-детекция; индикация; декларативный `.loc`-формат с валидацией и 3 примерами.

## Ключевые выводы

- 20–40 активных ворот с потоком лучше 100 подряд: разделить бюджет `Track` (100) и гоночный маршрут.
- Взять стандарты MultiGP (5×5 ft, 7×6 ft, 19×19 in whoop, 12×12 ft mega) и кодировать класс в `Gate.type`, не меняя POD.
- Ворота должны якориться на конструкции и зоны, а не только на сплайн с random-смещением.
- Hit-детекция: swept segment → знак расстояния до плоскости → интерполяция → маска проёма → направление → порядок → cooldown.
- Индикация: конечный автомат LOCKED/NEXT/PASSED/WRONG/FINISH; зелёный на подходе, красный с обратной стороны; подсветка хит-зоны только у NEXT.
- Красота = иерархия + негативное пространство + читаемый силуэт + ограниченная палитра; каждый объект из правила с якорем.
- Три мира строятся разными `terrain mode`, `kit`, `lighting mode` и обязательными hero-элементами.
- DSL `.loc` — текстовый рецепт (совместим с L-10), в WASM встраивается, в dev читается с диска для hot reload.
- Для ИИ-агентов: ≤ 60 строк на локацию, явные ключи, ошибки с файлом:строкой, дефолты от архетипа, golden-хэши.

## Предложенные архетипы

| Архетип | Террейн | Кит | Свет | Hero-элементы |
|---|---|---|---|---|
| Open Space | heightfield + ridge | `open_rocks_v1` | outdoor_day/dusk | скалы-пальцы, меса, арка, дерево-гигант |
| Underground Parking | levels (плиты/рампы) | `garage_concrete_v1` | interior | въезд, рампа, неоновая арка, hero-фургон |
| Stadium | bowl (чаша) | `stadium_modular_v1` | night_stadium | табло, 4 прожектора, тоннель, арка |

## Предложенные типы ворот

Square race 1.52×1.52 · Championship 2.13×1.83 · Hex 2.0 · Ring 2.0–2.5 · Arch 1.07×0.6 · Lite whoop 0.48×0.48 · Micro 1.02×1.22 · Dive (наклон 20–40°) · Launch (вход снизу) · Flags · Start/Finish 3.0×2.4+ · Ladder/Tower/Double · Invisible checkpoint.

## Черновой список задач (эпик A9-08)

`A8-14` DSL parser+lint → `A3-22` gate taxonomy v2 → `A3-23` pass detection + lap timer → `A3-24` indication → `A3-25` placement rule engine → `A3-26/27/28` Open/Parking/Stadium → `A3-29` palette/lighting/emissive → `A4-12` preview CLI + hot reload → `A6-16` golden tests → `A8-15` docs for agents → `A9-08a` acceptance.

Полные DoD и порядок работ — §10 полного отчёта.

## Находки

Новых дефектов не зарегистрировано (ресерч). Наблюдения G1–G8 привязаны к существующим ID бэклога (A3-06, A3-16…19, A3-18, A9-07). Рекомендации R01–R16 имеют ID `A7-11-Rnn`.