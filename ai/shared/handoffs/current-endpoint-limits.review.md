# Revisión: current-endpoint-limits

**Revisor:** Claude Code (gate final). Implementación por agy/Gemini 3 Pro
(fallback de `fw-coder` — DeepSeek se cuelga con prompts grandes).

## Veredicto: APROBADO

Con un fix mecánico aplicado durante el gate (DMI en `EndpointGuard`, ver
`impl.md §3`). Ambos builds en verde después del fix.

## Verificado

### Cumplimiento del plan
- `src/endpoint_current.h` puro (`<stdint.h>` solamente): umbral 88% con
  intermedio `int32_t` (950→836, 1000→880, 1023→900, ≤0→0); validación de lectura
  `[300,1022]` y `> nominal+80`; máquina de estados NORMAL→SOFT_BRAKE→FAULT con
  histéresis 50 y timeout 200 ms; enum `{EP_ALLOW, EP_CUT_PWM_HOLD, EP_SAFE_STATE}`.
- **Corrección de Claude aplicada**: `iLimMax`/`iLimMin` al final de `struct Config`,
  después de `cv`. Offset de `cv` intacto → EEPROM ya calibrada sigue validando;
  bytes nuevos saneados a 0 en `setup()` (`≤0 || >1023 → 0`).
- Captura + validación en `SETMAX`, `SETMIN`, `AUTO_MOVE_TO_MAX/MIN`, con fallback
  a `iLim*=0` + mensaje de advertencia si la lectura no es plausible.
- `tickOperation()`: precedencia correcta — stall global (`monitorStallCurrent()`,
  intacto, corre cada loop tras `tickOperation`) → envolvente de endpoint
  (`EP_CUT_PWM_HOLD` = `detener()` sin fault; `EP_SAFE_STATE` = `safeState()`) →
  límites de posición `mMin`/`mMax` (solo si no bloqueó la corriente).
- Guards reseteados en `detener()` y `resetFault()`. Telemetría en `DBG`.

### Invariantes (todas OK)
- Zero Dynamic RAM post-init: globales estáticos escalares, sin `String`/`new`/`malloc`.
- Sin `delay()` en ruta de motor/watchdog: usa `millis()` vía `nowMs`.
- Dead-time 150 ms: `mover()` intacto; salir del freno hacia el lado opuesto pasa por `mover()`.
- PWM 20 kHz Timer1 modo 14: intacto.
- `static_assert(sizeof(Config) <= EE_NOMINAL_ADDR)`: compila (27 ≤ 64 en AVR).
- `checkSignalLoss()`: intacto, corre en cada `loop()` de OPERATION.
- MISRA: `static_cast` explícito, llaves `{}`, tipos `<stdint.h>`. `volatile` no
  aplica (no se toca en ISR).
- Safe State: `EP_SAFE_STATE` → `safeState()` (EN=LOW, PWM=0, `isFaulted=true`).

### Builds
- `pio run -e nanoatmega328`: SUCCESS, `-Werror` limpio. RAM 30.3% / Flash 70.2%.
- `pio test -e native`: 64/64 PASS (15 nuevos).

## Pendiente antes de cerrar
- Validación en hardware real (procedimiento en el plan §8.1 / a redactar por
  `fw-tester`): calibración con `SETMAX`/`SETMIN` reportando `iLim*`, prueba de
  freno suave forzando resistencia mecánica antes del tope, prueba de escalado a
  fault manteniendo el bloqueo >200 ms, `RST` rearma.
- Entrada de `CHANGELOG.md` (`fw-documenter`).
- Deuda menor documentada en `impl.md §3` (latencia de 1 loop en `filterCurrent`,
  reset de `brakeStartMs` por oscilación en zona muerta) — revisar en próxima
  iteración, no bloquea.
