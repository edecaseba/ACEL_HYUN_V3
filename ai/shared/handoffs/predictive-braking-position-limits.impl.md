# Impl — predictive-braking-position-limits

## Tarea 1: Lógica pura de frenado predictivo

Implementada directamente por Claude Code (no por `fw-coder`/opencode): el
despacho a `opencode --agent fw-coder` se colgó sin producir salida (ver
`ai/shared/handoffs/predictive-braking-position-limits.ledger.md`), el
usuario pidió avanzar directo por apuro de tiempo, y el código de la Tarea 1
ya estaba completo y verificado a mano en el plan (sin ambigüedad de diseño
que requiriera criterio de implementación) — solo faltaba transcribirlo y
correr el ciclo rojo/verde.

Archivos:
- `src/predictive_braking.h` (nuevo) — código idéntico al de la sección 4 del plan.
- `test/test_predictive_braking.cpp` (nuevo) — mismos 10 casos del plan, adaptado
  al patrón real del proyecto: sin `setUp`/`tearDown` propios (no hay ninguno
  definido en ningún `test_*.cpp` existente — Unity usa los weak-defaults de la
  librería bundleada) y sin `main()` propio (el proyecto corre todo bajo un
  único binario `native`, un solo `main()` en `test/test_runner.cpp` que llama
  `run_X_tests()` de cada módulo — confirmado leyendo `test_runner.cpp` y
  `test_pid.cpp` antes de escribir, tal como pedía la nota del plan).
- `test/test_runner.cpp` — agregado `extern void run_predictive_braking_tests(void);`
  y la llamada correspondiente.
- `platformio.ini` — agregado `test/test_predictive_braking.cpp` al
  `build_src_filter` del `[env:native]` (los demás test files están listados
  ahí explícitamente; sin este agregado el archivo nuevo no se compila ni se
  linkea, aunque exista en disco).

### Ciclo TDD

**Rojo** (`pio test -e native`, sin `src/predictive_braking.h` todavía):
```
test/test_predictive_braking.cpp:4:10: fatal error: ../src/predictive_braking.h: No existe el archivo o el directorio
    4 | #include "../src/predictive_braking.h"
      |          ^~~~~~~~~~~~~~~~~~~~~~~~~~~~~
compilation terminated.
*** [.pio/build/native/test/test_predictive_braking.o] Error 1
================== 1 test cases: 0 succeeded in 00:00:00.866 ==================
```
Falla por la razón esperada (header inexistente), no por otra cosa.

**Verde** (`pio test -e native`, con el header ya creado):
```
test/test_runner.cpp:62: test_freno_predictivo_operacion_lejos_no_interfiere	[PASSED]
test/test_runner.cpp:63: test_freno_predictivo_operacion_borde_exacto_margen	[PASSED]
test/test_runner.cpp:64: test_freno_predictivo_operacion_mitad_margen	[PASSED]
test/test_runner.cpp:65: test_freno_predictivo_operacion_en_el_limite_corta_a_cero	[PASSED]
test/test_runner.cpp:66: test_freno_predictivo_operacion_pasado_el_limite_sigue_en_cero	[PASSED]
test/test_runner.cpp:67: test_freno_predictivo_calibracion_lejos_no_interfiere	[PASSED]
test/test_runner.cpp:68: test_freno_predictivo_calibracion_mitad_margen	[PASSED]
test/test_runner.cpp:69: test_freno_predictivo_calibracion_en_el_limite_mantiene_creep	[PASSED]
test/test_runner.cpp:70: test_freno_predictivo_calibracion_pasado_el_limite_mantiene_creep	[PASSED]
test/test_runner.cpp:71: test_freno_predictivo_requested_pwm_bajo_el_piso_no_se_toca	[PASSED]
================= 78 test cases: 78 succeeded in 00:00:00.574 =================
```
78 = 68 preexistentes (commit `d445b2d`) + 10 nuevos.

**Build target real** (`pio run -e nanoatmega328`):
```
RAM:   [===       ]  30.9% (used 633 bytes from 2048 bytes)
Flash: [=======   ]  71.9% (used 22078 bytes from 30720 bytes)
========================= [SUCCESS] Took 0.84 seconds =========================
```
Idéntico a antes de esta tarea — esperable: `predictive_braking.h` todavía no
está incluido/usado desde `main.cpp` (eso es Tarea 2/3), así que no aporta
código al binario AVR todavía.

### Pendiente (Tareas 2 y 3, no incluidas en este commit)
Integración en `tickOperation()` y `tickCalibration()` de `src/main.cpp` —
sección 5 y 6 del plan. No se tocó `src/main.cpp` en esta tanda.

## Tarea 2 y 3: Integración en `main.cpp`

Implementadas directamente por Claude Code (mismo motivo que Tarea 1: el
usuario pidió avanzar directo por apuro de tiempo — "segui vos con tareas 2
y 3"). Código transcripto verbatim de las secciones 5 y 6 del plan, sin
desviaciones de diseño.

- **Tarea 2** (`tickOperation()`): justo antes del `mover(pidOut.vel, ...)`
  existente, se calcula `calculatePredictiveBraking(rFe, limitPos,
  direccionHaciaMax, pidOut.vel, isCalibration=false)`. Si da 0 → `detener()`
  (sin resetear `integralAccumulator`/`errorAnterior`, es clamp de salida, no
  transición a "límite mecánico" — esa la sigue manejando exclusivamente el
  bloque `enLimiteMecanico` de más arriba, sin tocar). El corte abrupto duro
  por posición y la envolvente de corriente por endpoint quedan intactos.
- **Tarea 3** (`tickCalibration()`, auto-avance de rampa del jog manual): se
  saca la condición `rampedVel < VEL_TEST` (ya no aplica con `targetVel`
  variable) y se calcula `targetVel` vía `calculatePredictiveBraking(...,
  isCalibration=true)` solo si `cfg.cv == MAGIC_NUMBER` (ya hay una
  calibración previa válida); si no, se mueve a `VEL_TEST` sin clamp, igual
  que antes. `detectarTopeSinFault()` (auto-stop por sobrecorriente, evaluado
  antes en el mismo bloque) no se toca.

### Verificación

`pio run -e nanoatmega328`:
```
RAM:   [===       ]  30.9% (used 633 bytes from 2048 bytes)
Flash: [=======   ]  72.6% (used 22318 bytes from 30720 bytes)
========================= [SUCCESS] Took 0.63 seconds =========================
```
Flash +240 B respecto a Tarea 1 (22078→22318), dentro del rango estimado en
el plan (+150 a +300 B). RAM sin cambios (sin estado estático nuevo).

`pio test -e native`: 78/78 PASS (sin tests nuevos en esta tanda — `main.cpp`
no es lógica pura, se valida con build+`-Werror` limpio; pendiente de banco
real, ver sección 9 del plan).

### Pendiente
- `fw-reviewer` (agy/Gemini) — auditoría línea por línea antes del gate final
  de Claude, según protocolo normal del pipeline (no se saltea pese al apuro).
- Validación en banco real: jog manual en REV frena visible antes de
  `cfg.mMin` sin cruzar el punto muerto del pote; en `OPERATION`, soltar el
  pedal de golpe no dispara `CRITICAL: PERDIDA DE SEÑAL FEEDBACK`; el ralentí
  resultante en `cfg.mMin` da 900 RPM (invariante de la sección 2 del plan).
