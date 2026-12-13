# Мультиагентная стратегия разработки

Основана на `audit/2026-12-13_01-18-10/report.md` §8. Цель — параллельная работа без конфликтов слияния.
**Ближайшие задачи и владельцы:** `agents/ASSIGNMENTS.md` (A2-09 roll/pitch inertia, A9-02 UI+mouse, A9-03 real HID+calibration, A9-05 full UI, A9-06 camera, A9-07 world generation).
**Источник ролей и зон:** этот файл и `agents/*.md`; `.opencode/agents/*.md` — конфиги запуска с тем же содержимым, при расхождении действует `agents/`.

## Агенты

| Agent | Файл | Зона |
|---|---|---|
| 0 | `agent0_orchestrator.md` | оркестратор: декомпозиция, распределение, ревью PR, merge, синхронизация, приёмка |
| 1 | `agent1_core.md` | `include/core`, `src/core`, `sim/stepper`, `CMakeLists.txt` |
| 2 | `agent2_physics_fc.md` | `include/physics`, `src/physics`, `include/fc`, `src/fc`, `include/config`, `src/config` |
| 3 | `agent3_render_world.md` | `include/render`, `src/render`, `include/world`, `src/world`, `window_sdl.cpp` |
| 3a | `agent3a-world-terrain.md` | мир: макро-грамматика трассы, секторы, рельеф/heightfield |
| 3b | `agent3b-world-content.md` | мир: архетипы ворот/препятствий, декорации, палитры, процедурные текстуры/atlas |
| 3c | `agent3c-world-bake.md` | мир: общий builder-интерфейс, сборка слоёв, оркестратор `world_generate` |
| 3d | `agent3d-world-terrain.md` | мир: heightfield-террейн, domain warp, секторные высоты, `world_height_at` |
| 3e | `agent3e-world-textures.md` | мир: процедурный texture atlas, material ID, мипмапы, палитра секторов |
| 3f | `agent3f-world-collision.md` | мир: merged VBO, запекание коллизий, детерминизм-hash, бюджеты/FPS |
| 4 | `agent4_platform_input.md` | `platform/hid.h`, `input_emulator`, `timers`, `sim/loop.cpp` (ввод), `scripts/`, `web/` |
| 5 | `agent5_audio_ui.md` | `include/audio`, `src/audio`, `ui/`, HUD-текст (координация с агентом 3), `README.md` (инструкции пилоту) |
| 5a | `agent5a-ui-theme.md` | UI: палитра, метрики, масштабирование, измерение текста, layout-хелперы |
| 5b | `agent5b-ui-text.md` | UI: форматирование чисел/единиц, выравнивание, перенос, BF-style пары |
| 5c | `agent5c-ui-calibration.md` | UI: логика калибровки стиков (min/max/center, deadband, trim, endpoints, reverse, сериализация) |
| 6 | `agent6_qa.md` | `tests/`, `audit/`, `HANDOFF.md`, `IMPLEMENTATION_LOG.md`, `BLOCKED.md` |
| 7 | `agent7_auditor.md` | READ-ONLY весь репозиторий → отчёты `audit/<timestamp>/` |
| 8 | `agent8_features.md` | `FEATURE_BACKLOG.md`, `docs/features/*`, `FPV_SIM_TECH_SPEC.md` (правки только с апрувом пользователя), роадмап и DoD фич |
| 9 | `agent9_verifier.md` | сборка + ручное тестирование: native окно и WASM в браузере, скриншоты, блокировка merge при визуальной регрессии |

## Правила взаимодействия

1. Перед началом — прочитать `HANDOFF.md`, своё задание и `FPV_SIM_TECH_SPEC.md`.
2. Изменения вне своей зоны — только через PR и согласование с владельцем зоны.
3. `fc_api.h`, `physics.h`, `gfx.h`, `drone_profile.h` — замороженные интерфейсы; изменение = major change.
   `sim/loop.cpp`: главный цикл/stepper — A1, ввод — A4, вызов FC — A2; изменения только через PR с ревью этих трёх.
4. Тест-first: сначала тест (агент 6), затем реализация, затем `build_native.ps1`.
5. Агент 6 может заблокировать слияние при регрессии `test_bounce`/`test_dynamic`/`test_integration`.
6. Каждый коммит: `TASK-NN: area: short description`.
7. **Проверять exit code сборки** — в проекте уже был случай со старыми бинарниками.
8. **Агент 7 (аудитор)** публикует находки с ID `A7-NN`, ответ даёт владелец зоны; агент 8 превращает P0/P1 в задачи бэклога.
9. **Агент 8 (фичи)** задаёт приоритет и DoD; реализация идёт только через владельцев зон 1–5.
10. **Агент 9 (верификатор)** после каждой выполненной задачи пересобирает native + WASM, прогоняет ctest и проверяет приложение руками; его FAIL блокирует merge.
11. **Agent 3 координирует 3a/3b/3c**: помощники работают в отдельных worktree, не трогают файлы друг друга (см. таблицу зон), общий builder-контракт мира определяет 3c до старта 3a/3b.
