# Plan: predictive-braking-position-limits

## 1. Objetivo y arquitectura

Prevenir que el actuador cruce el punto muerto del potenciómetro de feedback por inercia, aplicando un frenado predictivo y suave antes de llegar a los límites de posición calibrados (`mMin`/`mMax`), tanto en `OPERATION` como en el jog manual de calibración.

Módulo puro `predictive_braking.h` (patrón de `pid_controller.h`/`signal_loss.h`/`endpoint_current.h`) que escala el PWM máximo permitido en función de la distancia posicional al tope. En `OPERATION` la rampa termina en PWM=0 (soft-landing, el corte abrupto duro existente en `rFe<=cfg.mMin`/`rFe>=cfg.mMax` queda intacto como respaldo). En el jog manual de calibración termina en `PWM_MIN_OPERACION`=90 (velocidad de gateo/creep), nunca en 0, para no trabar al operador que está posicionando el actuador a mano antes de mandar `SETMIN`/`SETMAX`.

## 2. Invariante no negociable (confirmado por el usuario)

0V en el potenciómetro de feedback = ralentí real del motor, 900 RPM. Esta feature **no toca el significado ni el mecanismo de fijación de `cfg.mMin`** — sigue siendo lo que el operador marca a mano con `SETMIN` en ese punto exacto, igual que hoy. El frenado predictivo solo actúa DURANTE la aproximación (reduce PWM en el tramo final) para que el actuador se asiente EN `cfg.mMin`, no antes ni después. Ningún task de esta feature debe introducir un offset/margen que desplace el punto de reposo final respecto de `cfg.mMin` tal como quedó calibrado. En `OPERATION`, `calculatePredictiveBraking(..., isCalibration=false)` devuelve 0 exactamente en `dist==0` (`rFe==cfg.mMin`), momento en el que se llama `detener()` — el punto de reposo final coincide con `cfg.mMin`. Si en banco el ralentí resultante no da 900 RPM, el problema es de calibración (`SETMIN` mal marcado) o de la reubicación mecánica del pote — no se debe "compensar" corriendo `cfg.mMin` con un offset, eso rompería la trazabilidad de la calibración.

## 3. Restricciones globales

(copiadas verbatim de `CLAUDE.md` — cada tarea las hereda)
- Target único: Arduino Nano ATmega328P (2048 B SRAM, 30720 B Flash) — `ai/hardware_target.json`.
- Zero Dynamic RAM post-init: sin `String`/`new`/`malloc` en runtime.
- Nunca `delay()` en ruta con watchdog activo o motor habilitado — usar `millis()`/`micros()`.
- `wdt_enable(WDTO_2S)` en `setup()`, `wdt_reset()` en cada `loop()`.
- Dead-time de 150 ms entre cambios de dirección del puente H — no se toca; esta feature solo cambia la MAGNITUD del PWM en la misma dirección ya decidida, nunca la dirección.
- PWM del puente H a 20 kHz, nunca por encima de 25 kHz.
- Direcciones EEPROM sin colisionar: `Config` (main.cpp, addr 0) vs calibración de sobrecorriente (`overcurrent.h`, addr 64+) — `static_assert` existente, esta feature NO agrega campos a `Config`/EEPROM (los parámetros `PREDICTIVE_BRAKING_MARGIN_ADC`/`PREDICTIVE_BRAKING_MIN_PWM` son `constexpr`, no configurables en runtime por ahora).
- `checkSignalLoss()` sigue corriendo sin condición de modo en cada `loop()` — ver Ruling sobre interacción con creep en el ledger (`predictive-braking-position-limits.ledger.md`).

## 4. Tarea 1 — Lógica pura de frenado predictivo

Create: `src/predictive_braking.h`
Create: `test/test_predictive_braking.cpp` (registrar en `test/test_runner.cpp` con el mismo patrón que los demás módulos puros — confirmar contra el archivo real antes de asumir un `main()` propio o una función `run_predictive_braking_tests()`).
Consumes: `<stdint.h>` únicamente (framework-agnostic, mismo patrón que `pid_controller.h`).
Produces: `uint8_t calculatePredictiveBraking(...)` — PWM limitado a aplicar.

Firma:
```cpp
inline uint8_t calculatePredictiveBraking(int16_t currentPos, int16_t limitPos,
                                           bool movingTowardsMax, uint8_t requestedPwm,
                                           bool isCalibration);
```
- `currentPos`: posición actual filtrada (`filterFeedback.filteredValue`, casteada a `int16_t`).
- `limitPos`: `cfg.mMax` si `movingTowardsMax`, `cfg.mMin` si no.
- `movingTowardsMax`: mismo booleano semántico que ya usa `mover(vel, acelera)` — `true` = moviéndose hacia aceleración/mMax.
- `requestedPwm`: el PWM que el llamador iba a aplicar antes de este clamp (`pidOut.vel` en OPERATION, `VEL_TEST` en calibración).
- `isCalibration`: `true` = jog manual (clamp mínimo en `PREDICTIVE_BRAKING_MIN_PWM`, nunca 0), `false` = OPERATION (clamp mínimo en 0).

Implementación (código completo, sin placeholders):
```cpp
#ifndef PREDICTIVE_BRAKING_H
#define PREDICTIVE_BRAKING_H

#include <stdint.h>

constexpr int16_t PREDICTIVE_BRAKING_MARGIN_ADC = 60;
constexpr uint8_t PREDICTIVE_BRAKING_MIN_PWM = 90; // == PWM_MIN_OPERACION (pid_controller.h)

/**
 * @brief Escala el PWM solicitado hacia abajo a medida que currentPos se acerca
 *        a limitPos, para que el actuador nunca cruce el limite por inercia.
 * @param currentPos      Posicion actual filtrada (ADC, mismo rango que mMin/mMax)
 * @param limitPos        Limite hacia el que se esta moviendo (cfg.mMax o cfg.mMin)
 * @param movingTowardsMax true si el movimiento va hacia limitPos=cfg.mMax
 * @param requestedPwm    PWM que se iba a aplicar antes de este clamp
 * @param isCalibration   true = jog manual (piso PREDICTIVE_BRAKING_MIN_PWM, nunca 0);
 *                        false = OPERATION (piso 0, soft-landing completo)
 * @return PWM final a aplicar, <= requestedPwm
 */
inline uint8_t calculatePredictiveBraking(int16_t currentPos, int16_t limitPos,
                                           bool movingTowardsMax, uint8_t requestedPwm,
                                           bool isCalibration) {
    if (requestedPwm <= PREDICTIVE_BRAKING_MIN_PWM) {
        return requestedPwm;
    }

    int16_t dist = movingTowardsMax ? static_cast<int16_t>(limitPos - currentPos)
                                     : static_cast<int16_t>(currentPos - limitPos);

    if (dist >= PREDICTIVE_BRAKING_MARGIN_ADC) {
        return requestedPwm;
    }

    if (dist <= 0) {
        return isCalibration ? PREDICTIVE_BRAKING_MIN_PWM : 0;
    }

    uint16_t range  = static_cast<uint16_t>(requestedPwm - PREDICTIVE_BRAKING_MIN_PWM);
    uint16_t scaled = static_cast<uint16_t>((range * static_cast<uint16_t>(dist))
                                             / static_cast<uint16_t>(PREDICTIVE_BRAKING_MARGIN_ADC));

    return static_cast<uint8_t>(PREDICTIVE_BRAKING_MIN_PWM + scaled);
}

#endif /* PREDICTIVE_BRAKING_H */
```

Tests (código completo — verificados a mano contra la aritmética, no placeholders):
```cpp
#include <unity.h>
#include <stdint.h>
#include "predictive_braking.h"

void setUp(void) {}
void tearDown(void) {}

void test_freno_predictivo_operacion_lejos_no_interfiere(void) {
    int16_t mMax = 800;
    TEST_ASSERT_EQUAL_UINT8(200, calculatePredictiveBraking(700, mMax, true, 200, false));
}

void test_freno_predictivo_operacion_borde_exacto_margen(void) {
    int16_t mMax = 800;
    // dist == PREDICTIVE_BRAKING_MARGIN_ADC (60): todavia sin frenar (>=)
    TEST_ASSERT_EQUAL_UINT8(200, calculatePredictiveBraking(740, mMax, true, 200, false));
}

void test_freno_predictivo_operacion_mitad_margen(void) {
    int16_t mMax = 800;
    // dist=30 (mitad de 60). range=200-90=110. scaled=110*30/60=55. total=145.
    TEST_ASSERT_EQUAL_UINT8(145, calculatePredictiveBraking(770, mMax, true, 200, false));
}

void test_freno_predictivo_operacion_en_el_limite_corta_a_cero(void) {
    int16_t mMax = 800;
    TEST_ASSERT_EQUAL_UINT8(0, calculatePredictiveBraking(800, mMax, true, 200, false));
}

void test_freno_predictivo_operacion_pasado_el_limite_sigue_en_cero(void) {
    int16_t mMax = 800;
    TEST_ASSERT_EQUAL_UINT8(0, calculatePredictiveBraking(810, mMax, true, 200, false));
}

void test_freno_predictivo_calibracion_lejos_no_interfiere(void) {
    int16_t mMin = 200; // moviendose hacia mMin (REV / desaceleracion)
    TEST_ASSERT_EQUAL_UINT8(180, calculatePredictiveBraking(300, mMin, false, 180, true));
}

void test_freno_predictivo_calibracion_mitad_margen(void) {
    int16_t mMin = 200;
    // dist=30 (pos=230). range=180-90=90. scaled=90*30/60=45. total=135.
    TEST_ASSERT_EQUAL_UINT8(135, calculatePredictiveBraking(230, mMin, false, 180, true));
}

void test_freno_predictivo_calibracion_en_el_limite_mantiene_creep(void) {
    int16_t mMin = 200;
    TEST_ASSERT_EQUAL_UINT8(90, calculatePredictiveBraking(200, mMin, false, 180, true));
}

void test_freno_predictivo_calibracion_pasado_el_limite_mantiene_creep(void) {
    int16_t mMin = 200;
    TEST_ASSERT_EQUAL_UINT8(90, calculatePredictiveBraking(190, mMin, false, 180, true));
}

void test_freno_predictivo_requested_pwm_bajo_el_piso_no_se_toca(void) {
    // requestedPwm <= PREDICTIVE_BRAKING_MIN_PWM: sale por el guard temprano,
    // sin evaluar distancia (cubre el caso rampedVel todavia subiendo desde 0).
    int16_t mMax = 800;
    TEST_ASSERT_EQUAL_UINT8(50, calculatePredictiveBraking(799, mMax, true, 50, false));
}

int main(int argc, char **argv) {
    UNITY_BEGIN();
    RUN_TEST(test_freno_predictivo_operacion_lejos_no_interfiere);
    RUN_TEST(test_freno_predictivo_operacion_borde_exacto_margen);
    RUN_TEST(test_freno_predictivo_operacion_mitad_margen);
    RUN_TEST(test_freno_predictivo_operacion_en_el_limite_corta_a_cero);
    RUN_TEST(test_freno_predictivo_operacion_pasado_el_limite_sigue_en_cero);
    RUN_TEST(test_freno_predictivo_calibracion_lejos_no_interfiere);
    RUN_TEST(test_freno_predictivo_calibracion_mitad_margen);
    RUN_TEST(test_freno_predictivo_calibracion_en_el_limite_mantiene_creep);
    RUN_TEST(test_freno_predictivo_calibracion_pasado_el_limite_mantiene_creep);
    RUN_TEST(test_freno_predictivo_requested_pwm_bajo_el_piso_no_se_toca);
    return UNITY_END();
}
```
Nota para `fw-coder`: TDD real — transcribir el test, correrlo (rojo: falta el header), transcribir la implementación, correrlo (verde). Revisar cómo `test/test_runner.cpp` agrupa los demás módulos (`run_pid_tests()`, `run_endpoint_tests()`, etc.) y seguir el mismo patrón, no asumir un `main()` propio si el proyecto corre todo bajo un único binario `native`.

## 5. Tarea 2 — Integración en `tickOperation()` (main.cpp)

Modify: `src/main.cpp:tickOperation()`
Consumes: `predictive_braking.h`, `pidOut.vel`, `direccionHaciaMax`, `cfg.mMin`/`cfg.mMax`, `rFe`.
Produces: PWM final aplicado a `mover()`/`detener()` ya pasado por el clamp de frenado.

Detalles:
- Inmediatamente después de `pidCompute(pidIn, pidOut)` y antes del `mover(pidOut.vel, direccionHaciaMax)` existente (dentro del bloque `if (!enLimiteMecanico) { ... }`), calcular:
  ```cpp
  int16_t limitPos = direccionHaciaMax ? cfg.mMax : cfg.mMin;
  uint8_t vFrenado = calculatePredictiveBraking(rFe, limitPos, direccionHaciaMax,
                                                  pidOut.vel, /*isCalibration=*/false);
  ```
- Si `vFrenado == 0`: llamar `detener()` en vez de `mover()` (consistente con el resto de las rutas de parada del archivo). **No** resetear `integralAccumulator`/`errorAnterior` en este caso — es un clamp de salida, no una transición de "llegué al límite mecánico" (esa transición la sigue manejando exclusivamente el bloque `enLimiteMecanico` ya existente, que no se toca). Resetear el integral acá causaría rearranques de windup justo en el borde.
- Si `vFrenado > 0`: `mover(vFrenado, direccionHaciaMax)` en vez de `mover(pidOut.vel, direccionHaciaMax)`.
- El corte abrupto duro existente (`rFe >= cfg.mMax` / `rFe <= cfg.mMin`, líneas ~1297-1307) **queda intacto, sin modificar** — sigue siendo el respaldo si por lo que sea el frenado predictivo no alcanzó a parar a tiempo (p.ej. un salto de `rFe` por ruido).
- La envolvente de corriente por endpoint (`endpointGuardStep`, evaluada antes en la misma función) tampoco se toca — el frenado predictivo entra en juego después/por-debajo de ella en el orden de evaluación, como capa adicional, no como reemplazo.

## 6. Tarea 3 — Integración en `tickCalibration()` (jog manual, main.cpp)

Modify: `src/main.cpp:tickCalibration()`, bloque de auto-avance de rampa dentro del `if (calState == DIR_TEST || LIMIT_ACCEL || LIMIT_DECEL)`.
Consumes: `testMoveAcelera`, `filterFeedback.filteredValue`, `cfg.cv`, `cfg.mMin`/`cfg.mMax`.
Produces: velocidad de destino pasada a `mover()` en el auto-avance de rampa, ya clampeada.

Detalles (reemplaza el bloque actual):
```cpp
uint32_t nowTest = millis();
if ((nowTest - lastTestRampMs) >= TEST_RAMP_STEP_INTERVAL_MS) {
    lastTestRampMs = nowTest;
    uint8_t targetVel = VEL_TEST;
    if (cfg.cv == MAGIC_NUMBER) {
        int16_t limitPos = testMoveAcelera ? cfg.mMax : cfg.mMin;
        int16_t posActual = static_cast<int16_t>(filterFeedback.filteredValue);
        targetVel = calculatePredictiveBraking(posActual, limitPos, testMoveAcelera,
                                                 VEL_TEST, /*isCalibration=*/true);
    }
    mover(targetVel, testMoveAcelera);
}
```
- `limitPos`/`movingTowardsMax` usan la MISMA regla que en Tarea 2: `testMoveAcelera` ya es el booleano "moviéndose hacia mMax" (es el mismo que recibe `mover(vel, acelera)`), no requiere traducción.
- Gatear con `cfg.cv == MAGIC_NUMBER`: si todavía no hay una calibración previa válida (primera calibración desde cero, `mMin`/`mMax` en su default de EEPROM sin sentido), NO aplicar el clamp — moverse a `VEL_TEST` sin frenado, igual que hoy. El frenado predictivo solo tiene sentido cuando ya existe un límite de referencia previo (recalibración, o jog dentro de un rango ya conocido).
- Se saca la condición `rampedVel < VEL_TEST` que tenía el bloque original: con `targetVel` variable (puede subir o bajar según la distancia), el auto-avance debe evaluarse en cada intervalo sin importar si el objetivo es mayor o menor al `rampedVel` actual — `aplicarRampa()` (dentro de `mover()`) ya maneja ambos casos: sube de a `PWM_RAMP_STEP`, baja instantáneo (`objetivo <= rampedVel` → salto directo, confirmado en `main.cpp` línea ~356).
- El auto-stop por sobrecorriente (`detectarTopeSinFault()`, evaluado antes en el mismo bloque de `tickCalibration()`) no se toca — sigue siendo el respaldo si el operador alcanza el tope mecánico real (nuevo, más allá de cualquier `mMin`/`mMax` viejo) antes de que el frenado predictivo lo hubiera contemplado.
- Comportamiento esperado y aceptado si el operador sigue jogueando más allá del `mMin`/`mMax` viejo por más de ~10 cuentas ADC: `checkSignalLoss()` (corre sin condición de modo) dispara `safeState()` (fault duro, requiere `RST`) — ver Ruling en el ledger. Esto es intencional, no un bug a corregir en esta tarea.

## 7. Riesgos y alternativas consideradas

- **Riesgo — interacción con `checkSignalLoss`**: mitigado, ver Ruling en el ledger (falla hacia fault duro + `RST`, no hacia movimiento descontrolado).
- **Riesgo — orden de evaluación en `tickOperation()`**: el frenado predictivo se aplica DESPUÉS de `endpointGuardStep` y del corte abrupto duro por posición, nunca antes — si se implementara antes, podría enmascarar o interferir con esas dos capas de seguridad ya existentes. Ver Tarea 2.
- **Riesgo — aritmética de enteros con signo en `dist`**: `currentPos`/`limitPos` son `int16_t` en rango ADC (0-1023), la resta nunca desborda `int16_t`. Cubierto por los tests de "pasado el límite" (`dist` negativo).
- **Alternativa descartada (fw-planner)**: frenar en función de la derivada de posición (velocidad estimada) en vez de solo distancia — descartada por ruido EMI del puente H en la lectura del potenciómetro (ver primer Ruling del ledger).
- **Alternativa descartada (Claude)**: hacer que el clamp en calibración también llegue a 0 en vez de creep — descartada porque trabaría al operador exactamente en el escenario que motivó este pedido (posicionar el actuador a mano cerca del punto de referencia para mandar `SETMIN`); el creep de 90 PWM da control fino sin inercia significativa.

## 8. Impacto estimado RAM/Flash

- RAM: +0 B — `calculatePredictiveBraking()` es una función pura `inline`, sin estado estático nuevo (a diferencia de `detectarTopeSinFault()`, que sí agregó `testStallActive`/`testStallStartMs`).
- Flash: incremento chico, estimado +150 a +300 B (una función aritmética simple, dos sitios de llamada). Confirmar con el reporte real de `pio run -e nanoatmega328` al cerrar cada tarea — el presupuesto actual (post-commit `d445b2d`) es 71.9% (22078/30720 B), hay margen amplio.

## 9. Plan de test

- Lógica pura: cubierta por Tarea 1 (10 casos, native/Unity), corridos con `pio test -e native`.
- `tickOperation()`/`tickCalibration()`: no son lógica pura (dependen de `millis()`/`Serial`/registros vía `mover()`), se validan con `pio run -e nanoatmega328 -Werror` limpio + banco real (ver skill `writing-good-tests` para el criterio de qué SÍ necesita test unitario vs qué se valida en banco).
- Validación en banco (a cargo de `fw-tester`/banco real, no bloqueante para el gate de código): confirmar en el R250 LC7 real que el jog manual en REV desacelera visiblemente antes de `cfg.mMin` y nunca cruza hacia el lado muerto del potenciómetro reubicado; confirmar que en `OPERATION`, soltar el pedal de golpe no dispara `CRITICAL: PERDIDA DE SEÑAL FEEDBACK` por overshoot; confirmar que el ralentí resultante (reposo en `cfg.mMin`) sigue dando 900 RPM (invariante de la sección 2).

## 10. Auto-revisión

Ambas tareas de integración (5 y 6) tocan código de control de motor en máquina pesada real. Las defensas existentes (corte abrupto duro por posición, envolvente de corriente por endpoint, `checkSignalLoss`, `oc_checkOverCurrent`/debounce, dead-time de 150ms) quedan **todas intactas sin modificar su lógica** — el frenado predictivo es estrictamente una capa adicional que reduce el PWM comandado ANTES de que esas defensas necesiten actuar, nunca las reemplaza ni las bypassea. Si `fw-coder` necesita tocar alguna de esas rutas para integrar esta feature, es señal de que se apartó del plan y debe pausar, no improvisar.
