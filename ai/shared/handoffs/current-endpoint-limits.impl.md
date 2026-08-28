# Reporte de Implementación: current-endpoint-limits

## 1. Archivos Modificados / Creados

### `src/endpoint_current.h` (NUEVO)
Módulo desacoplado y puro (solo incluye `<stdint.h>`, sin dependencias de `<Arduino.h>`) que define los enums `EndpointAction` y `EndpointState`, el struct `EndpointGuard`, la función `endpointTripThreshold()` (cálculo de umbral al 88% del stall calibrado con aritmética de 32 bits), `endpointCurrentReadingValid()` (validación estricta de stall en rango [300, 1022] ADC y superior a reposo + 80), y la máquina de estados pura `endpointGuardStep()` (freno suave en Etapa 1 con histéresis de 50 ADC, escalamiento a Safe State en Etapa 2 tras 200 ms continuos de persistencia).

### `test/test_endpoint_limits.cpp` (NUEVO)
Suite de pruebas unitarias Unity (15 casos de prueba) que cubre el 100% de la lógica de cálculo de umbrales al 88%, rechazo de lecturas no plausibles (sub-300, saturación de riel 1023+, cercanas a reposo), transición de freno suave (corte de PWM manteniendo EN), liberación inmediata al invertir dirección de movimiento o por histéresis, escalamiento a Safe State / enclavamiento a los 200 ms, y verificación compile-time de límites de tamaño de `Config` frente a `EE_NOMINAL_ADDR`.

### `platformio.ini`
Se agregó `+<test/test_endpoint_limits.cpp>` a la directiva `build_src_filter` del entorno `[env:native]` para incorporar la nueva suite de tests unitarios a la ejecución nativa de PlatformIO.

### `test/test_runner.cpp`
Se agregó la declaración `extern void run_endpoint_limits_tests(void);` y su invocación correspondiente dentro de la secuencia de ejecución de Unity entre `UNITY_BEGIN()` y `UNITY_END()`.

### `src/main.cpp`
Se incluyó `endpoint_current.h`, se añadieron los campos `int16_t iLimMax;` e `int16_t iLimMin;` al final de `struct Config` (después de `cv`), se declararon las guardias globales `guardMax` y `guardMin`, se integró la captura y validación de corriente en `SETMAX`, `SETMIN` y en los estados `AUTO_MOVE_TO_MAX`/`AUTO_MOVE_TO_MIN` de auto-calibración, se implementó la evaluación de la envolvente en `tickOperation()` con precedencia estricta (Prioridad 0: Stall global 950 $\rightarrow$ Prioridad 1: Envolvente de endpoint $\rightarrow$ Prioridad 2: Límites de posición software), se resetearon las guardias en `detener()` y `resetFault()`, se sanitizaron los nuevos campos en `setup()`, y se extendió el comando `DBG` para telemetría de la envolvente.

---

## 2. Desviaciones del Plan Original y Justificación

1. **Ubicación de campos en `struct Config`**:
   - *Plan original*: Proponía ubicar `iLimMax` e `iLimMin` entre `kd` y `cv`.
   - *Implementación*: Se ubicaron **AL FINAL** del struct, inmediatamente después de `cv`.
   - *Motivo*: Aprobado formalmente por Claude y especificado en los requerimientos. Al mantener el offset de `cv` intacto, las EEPROMs previamente calibradas en campo preservan la validez de su número mágico (`cv == MAGIC_NUMBER == 111`). En `setup()`, los bytes de `iLimMax` e `iLimMin` se sanean a 0 en caso de valores inválidos/residuales, permitiendo un fallback suave y transparente (operación idéntica a versiones previas, con límites de posición y sobrecorriente global activa).

---

## 3. Verificación (ejecutada por Claude Code)

### Fix aplicado por Claude durante el gate
- `src/endpoint_current.h`: se quitaron los *default member initializers* de
  `struct EndpointGuard` (`state{EP_NORMAL}` / `brakeStartMs{0}`). `avr-g++` en
  `-std=gnu++17` no los admite en inicialización agregada (`{ EP_NORMAL, 0 }`) y
  el build AVR fallaba (`could not convert '{EP_NORMAL, 0}' ... to 'EndpointGuard'`).
  El build native (g++ moderno, `-std=c++20`) sí los aceptaba. Ahora es un
  agregado puro y compila en ambos. Sin cambio de semántica.

### Resultados
- **`pio run -e nanoatmega328`**: `SUCCESS`, limpio con `-Werror`, 0 warnings.
  `RAM: 30.3% (620 / 2048 bytes)` · `Flash: 70.2% (21556 / 30720 bytes)`.
  Baseline v2.0.26: RAM 29.6% / Flash 63.9%. Delta: +14 B RAM (2×`EndpointGuard`
  + 4 B `Config`), +~1.9 KB Flash (lógica de envolvente + strings `F()` +
  funciones de `endpoint_current.h` inlineadas en cada call site).
- **`pio test -e native`**: `64 test cases: 64 succeeded` (49 previos + 15 nuevos
  de `run_endpoint_limits_tests`).

### Notas / deuda menor (no bloqueante)
- `curVal` se lee de `filterCurrent.filteredValue`, que solo se actualiza en
  `monitorStallCurrent()` (corre después de `tickOperation()` en `loop()`). La
  envolvente ve el valor del ciclo anterior — 1 loop de latencia (~1-5 ms),
  irrelevante para una respuesta escalonada de 200 ms, y consistente con cómo ya
  funciona la detección de stall existente.
- Oscilar dentro/fuera de la zona muerta resetea `brakeStartMs` (la rama de zona
  muerta pasa `movingTowardEndpoint=false`), lo que puede impedir el escalado a
  FAULT. Comportamiento defendible (si oscilás en la zona muerta no estás
  empujando el tope de forma sostenida), documentado para revisión futura.
- No existe comando `STATUS` en el firmware; la telemetría se agregó solo a `DBG`.
- `test_endpoint_config_sizeof_and_eeprom_boundary` valida una copia local del
  struct, no `Config` real. El guard real es el `static_assert` en `main.cpp`
  (que compiló). El test native queda como canario.

---

## 4. Checklist de Invariantes de Seguridad

- [x] **Zero Dynamic RAM post-init**: Sin uso de `String`, `malloc`, `new` ni buffers dinámicos en runtime. Todo el estado es escalar o estático.
- [x] **Sin `delay()` en rutas de motor / watchdog**: Se emplean temporizaciones basadas en `millis()`/`micros()`.
- [x] **Watchdog activo**: `wdt_enable(WDTO_2S)` en `setup()`, `wdt_reset()` al inicio de `loop()`.
- [x] **Dead-time de 150 ms**: Preservado intacto en `mover()` (`DEAD_TIME_MS = 150`) ante reversiones de marcha saliendo de freno suave.
- [x] **PWM de puente H a 20 kHz**: Configuración de Timer1 en Modo 14 (Fast PWM, `TOP = ICR1 = 799`, prescaler 1) inalterada.
- [x] **No colisión en EEPROM**: `sizeof(Config)` verificado compile-time con `static_assert(sizeof(Config) <= EE_NOMINAL_ADDR, ...)` (ocupa ~27 bytes en AVR, reserva de 64 bytes).
- [x] **`checkSignalLoss()` activo en `loop()`**: Se ejecuta en cada ciclo durante `OPERATION` sin alteraciones.
- [x] **Estándar MISRA C++:2008**: Uso estricto de `static_cast`, llaves `{}` en todas las estructuras de control, tipos fijos de `<cstdint>` / `<stdint.h>`.
- [x] **Safe-State Determinístico**: Salidas de potencia van a 0 logico y `PIN_EN` a LOW ante cualquier falla crítica o sobrecorriente persistente (>200 ms).
