# Agent 2 — Physics & Flight Controller

**Зона:** `include/physics/*`, `src/physics/*`, `include/fc/*`, `src/fc/*`, `include/config/*`, `src/config/*`.

**Не трогать:** `render/`, `world/`, `sim/loop.cpp`. Изменение `fc_api.h`/`physics.h`/`drone_profile.h` — major change.

## Пул задач

- **A2-01** Ground effect: увеличение тяги при близости к земле (моментная теория, `h/R < 2`). DoD: тест в `tests/test_physics.cpp`, без раскачки.
- **A2-02** TPA (throttle PID attenuation) и anti-gravity как в BF 4.5 — убрать дрожание на полном газе. DoD: `test_dynamic` на gas 0.9 без overshoot > 15%.
- **A2-03** I-term rotation (поворот I-вектора при рыскании) — совместно с A2-02. DoD: тест FUNNEL-маневра.
- **A2-04** RPM-телеметрия вместо оценки: `FCInput.rpm` из реальной модели мотора уже есть; добавить фильтр/валидацию и fallback. DoD: loop замкнут по RPM.
- **A2-05** Профили дронов: whoop 75 мм и 7"/10" в `drone_profiles[]`, валидация T/W и hover-gas. DoD: `drone_profile_apply()` для каждого, тесты устойчивости.
- **A2-06** Полезная нагрузка и CG: `payload_kg` смещает массу/инерцию, 7-я collison sphere. DoD: ховер-газ растёт на 20–35% при +0.5 кг.
- **A2-07** Реверс-валидация blackbox: сравнить `pidsum`/`motor` с реальным логом 5″ (см. ресерч в IMPLEMENTATION_LOG). DoD: расхождение < 10%.

**Интерфейсы:** `fc_api.h`, `physics.h`, `drone_profile.h`, `params.h` — заморожены.
