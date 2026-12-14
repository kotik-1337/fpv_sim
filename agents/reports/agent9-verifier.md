# Agent 9 — Build & Manual Test Verifier

## [PLAN] V9-01 — ручная проверка управления в собранном приложении

- Ветка: `agent/agent9-verifier/V9-01-controls-check` от `main` (`c607eb5`).
- Цель: проверить в живом `build\ace.exe` ремап стиков WASD (левый THR/YAW) и
  IJKL (правый R/P), отсутствие реакции стиков на старые клавиши ↑/↓/Q/E,
  а также камерные клавиши ←/→ (FOV) и ↑/↓ (TILT) в заголовке окна.
- Метод: окно SDL находится через `EnumWindows` (exe консольный, поэтому
  `Process.MainWindowHandle` указывает на консоль); клавиши инжектируются
  `PostMessage(WM_KEYDOWN/WM_KEYUP)` с корректным lParam (сканкод+extended);
  кадры снимаются `CopyFromScreen` клиентской области (1280×720); позиция
  маркера стика вычисляется как центроид жёлтых пикселей, отличающихся от
  кадра с выключенным HUD (F1), внутри интерьера стик-бокса.
- DoD: таблица «клавиша → ожидание → факт → PASS/FAIL», скриншоты
  `agents/verification/V9-01_*`, вердикт PASS/FAIL.

## [PROGRESS]

- Сборка/тесты в чекауте: `ctest --test-dir build --output-on-failure` → **22/22 passed**
  (2.40 s), включая обязательные `test_bounce`, `test_dynamic`, `test_integration`,
  `test_physics`, `test_yaw_inertia`; `build\test_input.exe` → `test_input: PASS`.
- `SendInput` по VK в этой среде ненадёжен (гонка фокуса: Space не доходил в 3
  прогонах подряд, хотя `GetForegroundWindow` подтверждал фокус). Переход на
  `PostMessage` дал 100% доставку: Space → `ARMED`, F4 → `AUTOTUNE`, ↑ → `TILT 1`.
  Это проблема метода теста, не продукта.
- Захват через `PrintWindow`/`CopyFromScreen` проверен; HUD доказуемо рисуется
  (diff F1 on/off = 3.39% пикселей), маркеры локализованы.

## [DONE] V9-01 — вердикт: **PASS**

### Таблица клавиш

Базовая линия (idle, HUD on): LEFT `(543,668)` 26×16 (крест у нижней кромки
бокса обрезан), RIGHT `(733,586)` 27×29.

| Клавиша | Ожидание | Факт (центроид маркера) | Вердикт |
|---|---|---|---|
| W | левый стик вверх (газ ↑) | LEFT `(543,544)` — вверх на 124 px | PASS |
| S | левый стик вниз (газ ↓) | при удержанном W: `(543,519)` → `(543,668)` | PASS |
| A | левый стик влево (yaw ←) | LEFT `(471,667)` — влево на 72 px | PASS |
| D | левый стик вправо (yaw →) | LEFT `(616,667)` — вправо на 73 px | PASS |
| I | правый стик вверх (pitch) | RIGHT `(733,503)` — вверх на 83 px | PASS |
| K | правый стик вниз (pitch) | RIGHT `(733,668)` — вниз на 82 px | PASS |
| J | правый стик влево (roll) | RIGHT `(660,586)` — влево на 73 px | PASS |
| L | правый стик вправо (roll) | RIGHT `(806,586)` — вправо на 73 px | PASS |
| Q (старая) | стики не двигаются | LEFT/RIGHT идентичны baseline | PASS |
| E (старая) | стики не двигаются | LEFT/RIGHT идентичны baseline | PASS |
| ↑ | TILT +1, стики не двигаются | заголовок `TILT 0 → 1`; оба маркера = baseline | PASS |
| ↓ | TILT −1, стики не двигаются | заголовок `TILT 1 → 0`; оба маркера = baseline | PASS |
| ← | FOV −1, стики не двигаются | заголовок `FOV 95 → 94`; оба маркера = baseline | PASS |
| → | FOV +1, стики не двигаются | заголовок `FOV 94 → 95`; оба маркера = baseline | PASS |

Примечание к S: цель S (1000) совпадает с дефолтным положением газа, поэтому
отдельно проверено: при **удержанном W** нажатие S сбрасывает маркер с
`(543,519)` к нижней кромке `(543,668)` — S реально активен, а не просто
естественный спад после отпускания W.

### Сцена / HUD / мерцание

- Сцена не чёрная: 91.9% пикселей не чёрные, средняя яркость 56.8.
- HUD рисуется: diff F1 on/off = 3.39% пикселей (n=31 244); в каждом боксе ровно
  один компактный крест (bbox ≈ 27×29) — наслоения/«хвостов» нет;
  `idle_1` vs `hudon` = 0 отличающихся пикселей.
- Мерцания нет (3 кадра подряд): `idle_1` vs `idle_2` — 22 px (0.002%),
  `idle_2` vs `idle_3` — 28 px (0.003%).

### Наблюдения (не блокируют merge)

- `V9-01-OBS-1` (владелец: Agent 2, physics/FC): F4-autotune в этом прогоне
  вернул `AUTOTUNE FAIL P 40/40/20 D 30/30/60`. На управление не влияет, но
  стоит проверить, ожидаем ли FAIL в текущих условиях.
- `V9-01-OBS-2` (инфраструктура тестов): инжект через `SendInput` нестабилен в
  этой среде; для ручных прогонов использовать `PostMessage`
  (`agents/verification/V9-01_final.ps1`).

### Доказательства

- Скриншоты: `agents/verification/V9-01_{idle_1..3,hudoff,hudon,W,S_pre,S,WS_W,WS_WS,A,D,I,K,J,L,Q_old,E_old,UP,DOWN,LEFT,RIGHT}.png`
- Лог прогона: `agents/verification/V9-01_final.log`
- Таблица маркеров: `agents/verification/V9-01_markers.csv`
- Скрипты: `agents/verification/V9-01_final.ps1` (прогон),
  `agents/verification/V9-01_analyze_markers.ps1` (анализ)

### Merge

- НЕ мержить: PR #22 — https://github.com/kotik-1337/fpv_sim/pull/22
  (ветка `agent/agent9-verifier/V9-01-controls-check`).
  Владельцу зоны исправлять нечего: блокирующих finding нет.

## V9-02: приёмка мира Open Space (A9-09a)

Ветка: `agent/agent9-verifier/V9-02-open-world` (worktree `agent3d`, от `origin/main` `733a806`, все слои локаций слиты).
**Вердикт: FAIL** - блокирующий V9-02-1 (маршрут vs HUD/lap), плюс P3 V9-02-2 и V9-02-3.

### [PLAN]
- `.\scripts\build_native.ps1` и `.\scripts\build_wasm.ps1` (exit code), `ctest --test-dir build --output-on-failure`.
- Native вручную: окно `build\ace.exe`, скриншоты покоя и после инжекта клавиш (PostMessage, как в V9-01):
  W газ, D yaw, L roll, I pitch, стрелки FOV/TILT; сцена/террейн/ворота по FSM/HUD/спавн/мерцание/FPS.
- N активного маршрута: HUD `GATE n/N` должен соответствовать маршруту Open Space (24–36 ворот), а не всему бюджету Track (100).
- WASM вручную: `python -m http.server 8765 --bind 127.0.0.1 --directory web`, консоль без JS-ошибок, canvas 1280×720, FPS, скриншот.
- Находки `V9-02-N` с владельцем зоны и доказательством; продуктовый код не править.
- Окружение без визуального просмотра кадров: PNG проверяются программно - `V9-02_analyze.ps1`
  (регион-диффы, гистограммы, счётчики FSM-цветов, профиль строки HUD), `V9-02_view.ps1`
  (ASCII-карта кадра по яркости, RGB-сетка 6×6). Заголовок окна - источник FPS/ATT/FOV/TILT.

### [PROGRESS]
Инструменты проверки (закоммичены): `agents/verification/V9-02_final.ps1` (инжект клавиш через
`PostMessage(WM_KEYDOWN/WM_KEYUP)` + захват клиентской области через `PrintWindow(PW_RENDERFULLCONTENT)`),
`V9-02_analyze.ps1`, `V9-02_view.ps1`.
`CopyFromScreen` в этом окружении снимал чужое окно, перекрывавшее ace (правая половина кадра была
белой, meanL 147 вместо 80); с `PrintWindow` кадры чистые - это инструментальная, а не продуктовая проблема.

### Таблица приёмки

| Проверка | Ожидание | Факт | Вердикт |
|---|---|---|---|
| Native-сборка | `build_native.ps1` exit 0 | `NATIVE OK`, exit 0 | PASS |
| WASM-сборка | `build_wasm.ps1` exit 0 | `WASM OK`, `ace.wasm` 734.7 KB, exit 0 | PASS |
| Автотесты | все зелёные; обязательные регрессии | ctest **43/43 passed** (7.8 s); `test_bounce`, `test_dynamic`, `test_integration`, `test_physics`, `test_yaw_inertia` зелёные | PASS |
| Native: окно | окно SDL, FPS в заголовке | окно найдено, `FPS 60` в заголовке | PASS |
| Native: сцена | не чёрный экран, 3D-вид | meanL 75–85, sd ~60 во всех кадрах; небо/земля/структуры в ASCII-карте; lit_bbox на весь кадр | PASS |
| Террейн Open Space | хребты/мезы, долина трассы | `test_open_layout`: `route 30 gates, mesa 55.4 m`, turn 65.3°, climb 26.6°; высоты террейна 0..25 м | PASS |
| Спавн дрона | на поверхности, не в воздухе | `test_spawn`: `spawn (-5.81 43.53 0.50) ground 0.00 clearance 0.50`; в логе `[sim] spawn -5.81 43.53 0.50 (world)` | PASS |
| N активного маршрута | HUD `GATE n/N`, N = 24–36 маршрута | лог: `gates 100 route 30/331.8 m`; `lap_init` берёт `track.gate_count` = 100 → HUD `GATE n/100`; `route[30]` = {0,5,8,…,99} в lap/FSM не используется | **FAIL (V9-02-1)** |
| Ворота: FSM-цвета | NEXT зелёный с правильной стороны, красный с обратной, хит-зона подсвечена | зелёные LED-пиксели: 12–51 в покое, 128–233 на взлёте (NEXT слабо виден); LOCKED/тёплые жёлтые 18k; обратная сторона и хит-зона вручную не пойманы - FSM/WRONG/хит-зона покрыты `test_gate_qa` (PASS) | PARTIAL |
| HUD: LAP/BEST/SPLIT | строки рисуются | LAP-строка присутствует (отличия в race-зоне HUD); SPLIT появляется только после сплит-ворот - вручную не пройдено | PARTIAL |
| HUD: наслоения | нет | левый блок x≤259, race-блок x≥300 (canvas) - зоны не пересекаются; строки с шагом 12 px при шрифте 7 px | PASS (по геометрии) |
| Мерцание | 3 кадра подряд стабильны | HUD-регион при HUD on: HUD_L 6.5 %, HUD_R 23.5 % - не хуже, чем при HUD off (9.5 % / 22.3 %); остаточный дифф - дрожание 3D-камеры, не HUD | PASS |
| FPS Native | 60 | `FPS 60` | PASS |
| Клавиши | W/D/L/I и стрелки меняют состояние | FOV 95→94→95 (←/→), TILT 0→1→0 (↑/↓), стики двигаются (метод V9-01); Space: `ARMED`, RPM 1500→22780, взлёт | PASS |
| WASM: страница | загружается, canvas 1280×720 | `index.html` открыт, canvas backing 1280×720 (CSS 961×541) | PASS |
| WASM: консоль | без JS-ошибок | только stderr-строки `[world]`/`[sim]`/`[dynres]` и warning ScriptProcessorNode; uncaught ошибок нет | PASS |
| WASM: мир native==WASM | совпадает | bake `81fb9538ed9a55cf/478fa135`, `gates 100 route 30/331.8`, location hash `0x0C078F4A5AE6FF47` - бит-в-бит с native | PASS |
| WASM: FPS | 60 | 18–26 (dynres на полу 0.70, кадры 33–67 мс); пустая вкладка того же браузера - 60.7; CPU-профиль 97 % idle, `gl.finish()` 0 мс | **FAIL/не подтверждено (V9-02-2)** |
| Бюджеты | verts в лимите, draw ≤ 40 | verts 192003 ≤ 200000, draw 20 ≤ 40; но 192003 > `max_verts 180000` из `open_dune.loc` → `budgets verts` в логе | PASS с предупреждением (V9-02-3) |

Ключевые строки лога (native; WASM - идентичны):

```
[world] bake: verts 192003/200000 sections 17 draw 20 | coll tris 37968 (terrain 32768 obs 4800 gate 400) hash 81fb9538ed9a55cf/478fa135 | ... | sections ok corridor 64/0 | OK
[world] total 144.005 ms | ... | gates 100 route 30/331.8 m profile in | budgets verts | OK
[world] location=open seed=0x00C0FFEE schema=1 hash=0x0C078F4A5AE6FF47
[sim] spawn -5.81 43.53 0.50 (world)
```

### Находки

**V9-02-1 (P1; владелец Agent 3; зона `world/lap` + интеграция `sim/loop`/`render/hud`).**
HUD и гоночная логика используют весь бюджет `Track` (100 ворот), а не активный маршрут (30).
- Доказательство: runtime-лог native и WASM `gates 100 route 30/331.8 m profile in`;
  `src/world/lap.cpp:159` `g_gate_count = track.gate_count < GATE_COUNT ? track.gate_count : GATE_COUNT;`;
  `src/render/hud.cpp:276-278` печатает `GATE %u/%u` от `lap_gate_count()`;
  `fill_route` (`src/world/track_layout.cpp:543-571`) строит `route[30] = {0,5,8,…,99}`
  (карта в выводе `test_open_layout`), а `lap_init` эти индексы не читает - FSM идёт по `gate[0..99]` подряд.
- Следствие: после стартовых ворот NEXT указывает на ворота 1, тогда как маршрут идёт на 5;
  круг засчитывается после пролёта всех 100 ворот, а не 30; сплиты считаются от 100 (25/50/75),
  а не от маршрута; HUD дезинформирует пилота. Противоречит `docs/features/world-locations.md` §7.1
  (24–36 активных ворот, круг по маршруту).
- Рекомендация: инициализировать lap от `track.route/route_count` (индексировать `gate[route[i]]`),
  HUD - `i+1/route_count`.

**V9-02-2 (P3; владельцы Agent 3 render / Agent 4 web; подтвердить на чистой машине).**
WASM FPS 18–26 вместо ≥ 60 при dynres 0.70.
- Доказательство: после reload `[dynres] scale 0.95 (frame 50.8 ms) … 0.70 (frame 33.5 ms)`; заголовок
  `FPS 18..26`; rAF-проба 21–23; пустая вкладка того же браузера - **60.7 fps**; CPU-профиль 10 с -
  **97 % idle** (wasm-функции ~300 мс суммарно); `gl.finish()` после кадра - **0 мс**.
- Значит кадр не упирается в CPU/GPU-работу приложения (вероятно композитор/удалённый рабочий стол),
  но критерий A9-09a «FPS ≥ 60 (scale 0.75)» в этом окружении не выполняется. Native в это же время - 60.

**V9-02-3 (P3; владельцы Agent 3c `world_gen` / Agent 3f budgets).**
Merged VBO 192003 вершин превышает `max_verts 180000`, объявленный в `locations/open_dune.loc`
(world-лог печатает `budgets verts`; глобальный `MAX_VERTS` 200000 не превышен).
Либо поднять лимит локации, либо ужать контент - запас до глобального лимита всего 4 %.

### Наблюдения (не блокируют)
- NEXT-ворота при спавне почти не видны: gate 0 в ~2 м впереди и на 1.2–2.2 м выше дна, камера на 0.5 м -
  ворота у верхней кромки кадра (зелёных пикселей 12–51). Стоит проверить кадрирование первых ворот (Agent 3a/3).
- Проверка «красный с обратной стороны» и «SPLIT после сплит-ворот» вручную не выполнена (нужен пролёт
  ворот с разворотом); логика покрыта `test_gate_qa`/`test_lap*` и остаётся на автотестах.

### [DONE]
- Артефакты: `agents/verification/V9-02_final.ps1`, `V9-02_analyze.ps1`, `V9-02_view.ps1`,
  `V9-02_final.log`, `V9-02_*.png` (покой, HUD on/off, W/D/L/I, стрелки, ARM/взлёт/наклон),
  `V9-02_wasm_{1,2,3}.jpeg`.
- Native: `build_native.ps1` exit 0, ctest **43/43**. WASM: `build_wasm.ps1` exit 0, `ace.wasm` 734.7 KB.
- Ветка: `agent/agent9-verifier/V9-02-open-world`; коммит `V9-02: verify: open space world acceptance`;
  PR [#77](https://github.com/kotik-1337/fpv_sim/pull/77) (не мержить).
- HTTP-сервер для WASM остановлен после проверки.
