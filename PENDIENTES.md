# PENDIENTES — ACEL_HYUN_V3

**Última actualización:** 2026-11-25
**Estado del repo:** rama `feat/predictive-braking-position-limits` (sobre `chore/multi-tool-agent-pipeline`). `predictive_braking.h` + integración en `tickOperation()`/`tickCalibration()` + reorden de `CAL` (SETMIN antes que SETMAX) — commiteado, revisado por `fw-reviewer`, gate de Claude OK. **Sin cerrar la validación en banco** — ver sesión de hoy abajo, quedaron cosas sin resolver.

---

## ⏳ EN CURSO 2026-11-25 — pote invertido (`mMin=1019`/`mMax=329`): actuador no desaceleraba → fix de firmware v2.0.30 + `SETMAXVAL`

- **Síntoma:** calibrado, pedal en mínimo y el actuador no desacelera (`SetP:3 Act:100 Err:-97`, D9=D10=0, sin falla). **Causa raíz:** los cortes de posición de `tickOperation()` asumían `mMin < mMax`; con el pote leyendo invertido (`mMin > mMax`) cortaban el motor en ambos sentidos. Detalle en `CHANGELOG.md` v2.0.30 y `ai/shared/LEARNINGS.md`.
- **Hecho (en banco, flasheado):** el actuador baja a ralentí y se asienta (`SetP:0 Act:3 [ASENTADO]`, `A1raw≈994`) con la calibración invertida — el fix funciona en el sentido de desaceleración.
- **Resultado de banco:** con `mMax=275` el RPM máximo dio **~1900** (cliente quería 1850). Pendiente de decisión del cliente: se dejó así por indicación del usuario; si hace falta bajarlo, `SETMAXVAL 297` (≈1851 por interpolación 329→1780 / 275→1900, ≈2,2 RPM/cuenta en este tramo — más empinado que el 1,3 estimado).
- **`SETMAXVAL 275` aplicado:** `mMax 329 → 275` guardado en EEPROM (`DBG` confirma `mMin=1019 mMax=275`). Estimación: 880 RPM ↔ 1019, 1780 RPM ↔ 329 (≈1,30 RPM/cuenta, el cliente confirmó que es bastante lineal) → 1850 RPM ≈ cuenta 275.
- **Pendiente de validar en banco (en este orden):**
  1. Pedal al máximo: ¿el actuador sube y frena cerca de 275 sin pasarse? ¿Medir RPM con tacómetro → 1850? Afinar con `SETMAXVAL <valor>` (máx. 150 cuentas por ajuste, pedal en mínimo, con Enter).
  2. Si el RPM no sube más allá de cierta cuenta: probable tope mecánico del actuador (no hay finales de carrera; `iLimMax=0` con calibración manual, solo corta la sobrecorriente global).
  3. Recorrido completo mín→máx→mín sin `CRITICAL`/`STALL`, y que ralentí siga dando ~880-900 RPM.
- **Problema de hardware aparte (ya conocido, no firmware):** el CH340 se desconecta del USB al arrancar el motor (actuador ~43 A; PSU foldea / retorno por masa). Con el motor desconectado no ocurre. Se arregla con ferrites/condensador en 5 V/masa en estrella/aislación USB.
- **Pendiente de proceso:** el cambio de v2.0.30 lo revisó Claude directamente (sin pasar por `fw-reviewer`/agy) — conviene una pasada de `fw-reviewer` antes de mergear.

---

## ⏳ EN CURSO 2026-09-17 — sesión de banco real (R250 LC7): recalibración post-reubicación del pote + hallazgo de saturación en `mMax` + `RST` no responde (sin diagnosticar)

**Contexto:** primera puesta en marcha en banco desde el ajuste mecánico del pote de feedback (reubicación del cuerpo, sesión 2026-09-16) y desde subir `predictive_braking.h` + el reorden de `CAL`. Firmware flasheado (`pio run -e nanoatmega328 -t upload --upload-port /dev/ttyUSB0`, 22318 B / 72.6% Flash), verificado limpio antes de subir.

### ✅ Confirmado en banco, funciona como se diseñó
- **`mMin=0` (ralentí, 900 RPM real) es sólido y repetible** — se capturó dos veces en la sesión (antes y después de un `STALL`/`RST`) y dio exactamente `mMin=0` las dos veces. Coincide con lo que el cliente confirmó de entrada: 0V del pote = 900 RPM real.
- **El reorden de `CAL` (SETMIN antes que SETMAX) funciona correcto** — pedido explícito del usuario en esta misma sesión. Tras `DIR FWD ACEL` el firmware pide `MOVEREV` para el tope de DESACELERACIÓN (Paso 4/6) antes que ACELERACIÓN, como se pidió.
- **El frenado predictivo (creep en calibración) no interfirió con el jog manual** — los pulsos cortos de `MOVEFWD`/`MOVEREV` se comportaron con normalidad durante toda la sesión.
- **`checkSignalLoss()` atajó correctamente** cada vez que la lectura de A1 saltó a un valor implausible (ver hallazgo de saturación abajo) — cortó en <50ms las veces que correspondía. La defensa funciona.
- **Se descartó la alarma de "el motor queda energizado en ASENTADO"**: `OCR1A`/`OCR1B` quedan con un valor viejo pegado tras `detener()` porque `digitalWrite()` limpia `COM1A1`/`COM1B1` (desconecta el timer del pin) sin resetear el registro de comparación — confirmado con `DBG` (`TCCR1A=0x02`, ambos `COM1x1` en 0; `PINB` con D9/D10 en 0). El registro no refleja si hay PWM real en el pin. **No usar `OCR1A`/`OCR1B` de la telemetría como indicador de "motor energizado"** — es ruido de diagnóstico, no un bug.

### 🔴 Hallazgo nuevo: el potenciómetro de feedback SATURA cerca de su techo eléctrico, bien antes del máximo mecánico real (1800 RPM)

No es el mismo punto muerto de la sesión 2026-09-16 (ese ya se corrigió reubicando el pote). Es un fenómeno distinto, del lado de ACELERACIÓN:

- Jogeando `MOVEFWD` en pulsos cortos desde ralentí, el RPM real subió con normalidad (900→1290→1340→1440→1590), pero **la lectura cruda de A1 se clavó en `1022`/`1023` (el techo del ADC de 10 bits, máximo posible 1023) tanto a 1440 RPM como a 1590 RPM** — el mismo valor de ADC en dos regímenes de motor bien distintos.
- Esto descarta la hipótesis inicial del cliente ("es un pote de una vuelta y el actuador hace más de una vuelta, la segunda vez da el mismo voltaje") — si fuera una segunda vuelta limpia, se esperarían valores *distintos* progresando de 0 a algún voltaje, no el mismo número fijo. Encaja mejor con un límite **mecánico**: el wiper llegó al final físico de la pista resistiva, o el acople actuador↔pote tiene patinaje/fricción y el pote dejó de girar mientras el actuador seguía.
- **Se descartó agregar resistencias como solución** (evaluado con el cliente en la sesión): una resistencia en el divisor solo reescala voltaje contra ángulo dentro del arco que el pote YA cubre — no le agrega pista física ni destraba un acople que patina. Si el día de mañana se quiere confirmar mecánico vs. eléctrico: medir **resistencia** (no voltaje) entre el cursor del pote y cada extremo, directo en sus pines, moviendo el actuador a mano más allá del punto de saturación — si la resistencia se queda clavada sin cambiar, es mecánico (no lo arregla ninguna resistencia).
- **Se calibró `mMax=1022` de todas formas** (a pedido del cliente, con el entendimiento de que el techo real de RPM en operación puede terminar siendo menor a lo esperado porque el corte por posición dispara apenas `A1raw` toca 1022, que puede pasar antes de llegar físicamente a la RPM que se vio en el jog manual).

### 🔴 Consecuencia real: `mMax=1022` (a 1 cuenta del techo absoluto de 1023) causó un `STALL DETECTADO` real en `OPERATION`

Con el pedal sostenido cerca del 100% y la posición pegada en el techo saturado, el sistema entró en `[ASENTADO]` repetidas veces pero terminó dis parando `CRITICAL: STALL DETECTADO. Puente H bloqueado.` — corriente real sostenida, confirmada por la protección de sobrecorriente (no es un falso positivo). Diagnóstico: con `mMax` prácticamente pegado al ruido/saturación del sensor, no queda margen entre "llegué al objetivo" y "el sensor está saturado/con ruido", y el sistema se despierta y reintenta mover repetidamente cerca del techo, acumulando corriente. **La solución es recalibrar `mMax` con margen real por debajo de donde empieza a saturar — no hay fix de código, el código (`detener()`, `asentado`, stall) funciona como corresponde.**

### ⏳ Pedido del cliente sin resolver: mínimo 1400 RPM de techo útil

Se intentó caracterizar el punto exacto de saturación con telemetría de `A1raw` en vivo (`OPERATION` ya la imprime; `tickCalibration()` no — solo corriente). Requiere:
1. Ensanchar temporalmente la calibración (`mMax` alto) para que `checkSignalLoss` no corte mientras se barre.
2. Resetear el Arduino para arrancar en `OPERATION` con la calibración ancha — **`screen` reabriendo el puerto no dispara reset de forma confiable** (probado, falló); **pulsar DTR explícito con pyserial sí funciona**:
   ```python
   import serial, time
   s = serial.Serial('/dev/ttyUSB0', 115200, timeout=1)
   s.setDTR(False); time.sleep(0.2); s.setDTR(True); time.sleep(0.2); s.close()
   ```
3. Pedir al operador que mueva el pedal MUY despacio mientras se mira `A1raw` en cada línea de telemetría (250ms), buscando dónde deja de subir monótono.

No se llegó a completar — la sesión se cortó antes (ver abajo). **Mejora de firmware sugerida para la próxima vez**: agregar `A1raw` a `imprimirTelemetriaCorriente()` (la telemetría de `tickCalibration()`/jog manual) para poder hacer esta caracterización sin tener que pasar por `OPERATION` (que arriesga manejar el actuador directo hacia la zona inestable vía PID en vez de jog controlado paso a paso).

### 🔴 SIN DIAGNOSTICAR — pendiente para la próxima sesión: "cuando se dispara el error el RST no hace nada"

Reporte textual del cliente, ya conectado por su cuenta vía su propio monitor serie (no vía la sesión de Claude) — la sesión de banco se cortó en este punto, sin poder pedir el mensaje de error exacto ni confirmar si `RST` imprime "Fallo reseteado. Sistema listo." y vuelve a fallar enseguida, o si no imprime nada en absoluto. **Primer paso de la próxima sesión**: reproducir, capturar el mensaje `CRITICAL` exacto y la respuesta completa a `RST` (con `screen`/logging, no a ojo). `resetFault()` (código) limpia `isFaulted` incondicionalmente y no debería "no hacer nada" — si el fault vuelve a dispararse inmediatamente después, lo más probable es que sea la condición de fondo (probablemente la misma saturación de arriba) re-evaluándose verdadera en el ciclo siguiente, no que `RST` esté roto. Confirmar con evidencia antes de tocar código.

### Estado en que quedó la máquina al cortar la sesión

En `CALIBRACION`, Paso 1/6 confirmado (pedal en mínimo, `OK` enviado), calibración de esta sesión **sin completar/guardar**. La EEPROM todavía tiene la calibración anterior de esta misma sesión (`mMin=0`, `mMax=1022` — la que causó el `STALL`). El cliente tomó el control directo del puerto serie para seguir a su criterio.

### Próximos pasos (en orden)

1. Diagnosticar "RST no hace nada" con evidencia real (mensaje exacto + secuencia).
2. Confirmar mecánico vs. eléctrico en la saturación de `mMax` (medición de resistencia en los pines del pote, ver arriba).
3. Si es mecánico y no hay margen para llegar a 1400 RPM de forma estable: decidir con el cliente si se acepta un techo menor, o si hace falta revisar el acople/pote (fuera del alcance de software).
4. Completar `CAL` hasta `SAVE` con el `mMax` que resulte, confirmando estabilidad (sin `STALL`, sin re-disparo de `checkSignalLoss`) antes de dar la calibración por buena.
5. Opcional, mejora de diagnóstico: agregar `A1raw` a la telemetría de `tickCalibration()` (ver arriba).
6. Recién con todo lo anterior cerrado, retomar la validación de banco pendiente de `predictive_braking.h` (sección 9 del plan, `ai/shared/handoffs/predictive-braking-position-limits.plan.md`): confirmar que el frenado anticipado en `OPERATION` frena antes de `mMin`/`mMax` sin overshoot, y que el ralentí resultante sigue dando 900 RPM.

---

## ✅ RESUELTO (causa raíz, no firmware) 2026-09-16 — OPERATION no confiable en la primera transición tras CALIBRATION

**Entregado hoy en banco:** modo manual (`CAL` + `FWD`/`REV`/`MOVEFWD`/`MOVEREV`/`STOP`) — validado
muchas veces en la sesión, dirección siempre correcta. El modo automático (`OPERATION`,
pedal→PID) no se entregó como confiable en el momento, pero **la causa ya está identificada y no
es firmware** — ver "Causa raíz confirmada" más abajo. Pendiente solo el ajuste mecánico +
recalibración + reconfirmación en banco.

### Síntoma (reproducido 4 veces, sesión completa en `ai/shared/LEARNINGS.md` si hace falta el detalle)

Justo al primer movimiento real del PID después de `SAVE` (sea con el pedal llevado de golpe a
fondo, o movido despacio), la lectura de `A1` (feedback) **baja** hacia/mas alla de `mMin` en vez
de subir hacia `mMax`, y `checkSignalLoss` corta en <50ms (correctamente — el corte no es el bug,
es la defensa haciendo su trabajo).

### Lo que SÍ se descartó, verificado con evidencia (no repetir esta investigación desde cero)

- **No es bug de selección de dirección en firmware.** `direccionHaciaMax = (error>0)` y el mapeo
  `usarR_PWM = acelera ? cfg.accelIsFwd : !cfg.accelIsFwd` son idénticos entre `tickCalibration()`
  y `tickOperation()` — mismo código, mismo `mover()`.
- **No es mismatch de pines/registros.** `PIN_L_PWM=9`(OC1A) / `PIN_R_PWM=10`(OC1B) — confirmado
  consistente con `pwmWriteMotor()`. Se agregó telemetría de `OCR1A(L)`/`OCR1B(R)` en operación y
  se confirmó por registro que el canal correcto (`OCR1B`/R_PWM, acelerar) es el que se activa.
- **No es la envolvente de corriente por endpoint** — con `iLimMax=iLimMin=0` (captura manual),
  `endpointGuardStep()` retorna `EP_ALLOW` de inmediato (no-op confirmado leyendo `endpoint_current.h`).
- **No es el riel de 5V compartido.** El pedal (A0) nunca muestra el mismo problema; si fuera el
  riel (medición ratiométrica contra `AVcc`), A0 se vería afectado igual.
- **No es ruido EMI de una sola muestra.** Se agregó `readAdcMedian3()` (mediana de 3 lecturas
  consecutivas para A0/A1) y el síntoma persistió igual.
- **`firstMovementAfterStop` se confirmó en `true`** entrando a `OPERATION` (el `stop` previo a
  `SETMIN` lo deja así), por lo que el primer `mover()` de operación NO debería pasar por dead-time.

### Ya arreglado en el camino (quedó en el firmware, confirmado con build+tests, no revertir)

- **Derivative kick #1**: `Ts` clampeado a 0.01s tras un hueco largo (ej. toda una sesión de CAL)
  con `errorAnterior` stale en 0 generaba una derivada artificial enorme. Fix: sembrar
  `errorAnterior = error` cuando `Ts` se clampea (`primerCicloTrasHueco` en `tickOperation()`).
- **Derivative kick #2**: mismo problema pero al "despertar" de `asentado` (error supera
  `UMBRAL_REACTIVACION`) — `lastPidTime` se resetea ahí pero `errorAnterior` seguía stale. Mismo fix.
- **Telemetría de diagnóstico agregada** (temporal, sacar junto con `DBG` al cerrar la puesta a
  punto): `A1raw`, `OCR1A(L)`, `OCR1B(R)` en cada línea de operación; `raw`/`mMin`/`mMax` en el
  mensaje de `CRITICAL: PERDIDA DE SEÑAL FEEDBACK`.

### Causa raíz confirmada (aporte del cliente en banco, no fue necesario tocar firmware)

**El potenciómetro de feedback, solidario al eje del motor, está montado con su arco de trabajo a
caballo del punto muerto (hueco/discontinuidad) del propio potenciómetro.** Rango eléctrico real:
~1,5V en ralentí, ~4V en máxima aceleración. El eje gira más de lo que el pote cubre eléctricamente,
así que al ir de ralentí a aceleración el wiper cruza el hueco y la lectura se desploma hacia 0V
antes de "reaparecer" del lado de los 4V — y viceversa al volver a ralentí. Confirmado con la
conversión a ADC (10 bits, ref 5V): 1,5V≈307, 4V≈818, que coincide casi exacto con `mMin`/`mMax`
capturados en cada calibración de la sesión (319-321 / 809-827). Esto explica el patrón completo:
`checkSignalLoss()` cortaba correctamente ante una lectura cruda genuinamente fuera de rango — no
era un bug de dirección, EMI, ni riel compartido (todo eso se descartó con evidencia antes de
llegar acá, ver arriba). Ningún firmware puede tolerar esto de forma segura sin poder distinguir
"cruce del hueco del pote" de "cable cortado".

### Fix mecánico (pendiente de ejecutar y confirmar en banco)

1. Aflojar el acople del potenciómetro al eje del motor (tornillo prisionero / acople flexible).
2. Girar el **cuerpo del potenciómetro** (no el eje del motor) unos grados hasta que el arco
   ralentí↔máximo quede lejos del punto muerto, con margen de sobra a cada lado.
3. Volver a apretar el acople.
4. Repetir `CAL` completo (`OK`/`OK`/`DIR`/`MOVEFWD`+`SETMAX`/`MOVEREV`+`SETMIN`/`SAVE`, sin `TUNE`).
5. Probar el pedal en `OPERATION` en todo el rango, con alguien mirando el actuador. Recién ahí
   dar el modo automático por confiable.

Los fixes de firmware que quedaron de la sesión (derivative kick x2, mediana de 3 en el ADC) siguen
siendo mejoras válidas independientes de esto — no revertir.

---

## ⏳ EN CURSO 2026-09-10 — v2.0.28, sesión de calibración en banco real (con cliente presente)

### Qué se encontró y qué se arregló (ver `CHANGELOG.md` v2.0.28 para el detalle técnico)

1. **`SETMAX`/`SETMIN` manual cortaba con la envolvente de endpoint (v2.0.27) sin sobrecorriente real** — la captura manual de `iLimMax`/`iLimMin` no estaba atada a un stall real (a diferencia de `ACAL`). Arreglado: manual ya no graba `iLim*` (queda en 0, envolvente desactivada para ese extremo, `ACAL` sin cambios).
2. **El detector de stall global (`oc_checkOverCurrent()`) cortaba con una sola muestra ADC sin debounce** — se agregó persistencia de 30ms.
3. Con pinza amperométrica: **corriente real medida 0.7A reposo / ~2A contra el tope mecánico.** Esto es la evidencia clave de que el corte no era sobrecorriente real.

### ⚠️ SIN CERRAR — contradice la hipótesis de la sesión 2026-08-27 (ver más abajo, "BRING-UP EN HARDWARE REAL")

Esa sesión concluyó que el actuador pedía **~43A** y que el PSU foldeaba (A2 clavado en ~988-996,
interpretado como el BTS7960 señalando fallo interno por su pin IS, no corriente real). Hoy la
pinza amperométrica dio **0.7A/2A reales** — un orden de magnitud por debajo. Dos posibilidades a
revisar mañana, ninguna descartada todavía:

- El problema mecánico/de alimentación de esa sesión **ya se resolvió por separado** (¿se destrabó
  el vástago? ¿se cambió algo del PSU o del cableado desde entonces?) y hoy es un actuador sano —
  en ese caso el debounce de 30ms es la solución completa.
- Hay **dos causas superpuestas**: la de fondo (mecánica/alimentación, sigue latente) y la nueva
  (debounce). Si mañana el corte reaparece incluso con el debounce y current real bajo, hay que
  retomar la lista de verificación mecánica de 2026-08-27 (punto 1 de "PRÓXIMOS PASOS" ahí abajo:
  mover el vástago a mano con el motor desconectado).

### PRÓXIMO PASO INMEDIATO (mañana)

1. Reflashear `pio run -e nanoatmega328 -t upload --upload-port /dev/ttyUSB0` (quedó compilado y
   testeado pero no confirmado en banco al cortar la sesión de hoy).
2. Repetir la secuencia que antes cortaba (`CAL` → `DIR` → `FWD`/`REV` varias veces seguidas en
   ambos sentidos) y confirmar que ya no corta antes de moverse de verdad.
3. Completar la calibración manual hasta `SAVE`.
4. Si corta de nuevo: pedir `DBG` en el momento del corte (raw vs `filtCurrent`) y retomar la lista
   mecánica de 2026-08-27 de abajo.

### AGREGADO 2026-09-11 (antes del banco, sin validar todavía)

- `FWD`/`REV`/`MOVEFWD`/`MOVEREV` ahora auto-avanzan la rampa (ya no hace falta reenviar el comando
  3-4 veces) y muestran `I_raw`/`filtCurrent`/`rampedVel` en cada respuesta y cada 250ms mientras se
  mueve. Al detectar tope hacen auto-stop **sin falla** (`detener()` simple, sin `RST`) y sugieren
  `SETMAX`/`SETMIN` según corresponda. Ver `CHANGELOG.md` v2.0.28, entradas del 2026-09-11.
- ✅ **Bug de `ACAL` corregido**: `AUTO_MOVE_TO_MAX`→`AUTO_MOVE_TO_MIN` usaba `oc_checkOverCurrent()`
  (dispara `safeState()`/`isFaulted=true` sin que nada lo limpiara antes del segundo tramo — nunca
  llegaba a buscar el tope de desaceleración). Ahora usa la misma detección sin falla que el jog
  manual. **Ninguno de los dos —el jog manual ni este fix de `ACAL`— se probó todavía en banco.**
- ⚠️ **Al corregir lo anterior se encontró una condición de carrera** entre el auto-stop suave y el
  corte global de sobrecorriente (los dos usaban el mismo umbral de 30ms, y el global corre primero
  en `loop()` — le ganaba la carrera casi siempre, dejando el auto-stop "sin fault" inútil en la
  práctica). Corregido bajando el umbral del auto-stop suave a 15ms (estrictamente menor al del
  corte global) + `static_assert` que impide que se vuelva a romper ese márgen sin querer. Ver
  `CHANGELOG.md`, entrada "Fix: ACAL... + corrección de condición de carrera".
- **Importante para el banco de hoy**: la coordinación de tiempos (15ms vs 30ms) es la parte más
  sensible a ruido/ADC real y todavía no se vio en hardware — prestar atención especial a que el
  auto-stop pare sin pedir `RST` (si pide `RST`, el margen de 15ms no alcanzó y hay que revisarlo).

---

## ✅ Hecho 2026-08-28 — v2.0.27 + pipeline multi-herramienta

### 1. Pipeline de agentes multi-herramienta (para bajar el gasto de tokens de Claude)
Reparto de los agentes entre **agy/Gemini 3 Pro** (`fw-planner`, `fw-reviewer`, `calibrator`), **opencode/DeepSeek** (`fw-coder`, `fw-tester`, `fw-explorer`, `fw-documenter`; Nvidia como fallback) y **Claude Code** (gate final). Contrato en `AGENTS.md`, protocolo en `ai/shared/PIPELINE.md`, conocimiento compartido en `ai/shared/LEARNINGS.md`. Se adoptaron 5 disciplinas de Superpowers (`AGENTS.md §8`; análisis en `ai/shared/research-superpowers.md`). Commits `6e8be24`, `19e117e`.
**Gotcha clave:** opencode + DeepSeek se cuelga con prompts grandes → `fw-coder` real no funciona con DeepSeek; se usa agy/Gemini de fallback. Detalle completo en `ai/shared/LEARNINGS.md`.

### 2. Feature: envolvente de corriente por endpoint (v2.0.27, commit `4647b69`)
`SETMAX`/`SETMIN`/`ACAL` registran la corriente A2 contra el tope (`cfg.iLimMax`/`iLimMin`). En operación: freno suave al 88 % del stall calibrado, escala a Safe State si persiste > 200 ms. `mMin`/`mMax` intactos. Lógica pura en `src/endpoint_current.h` (15 tests). `pio run` limpio (RAM 30.3 %, Flash 70.2 %), `pio test` 64/64. Implementó agy/Gemini, gate + fix + verificación Claude. Handoffs en `ai/shared/handoffs/current-endpoint-limits.{plan,impl,review,hwtest}.md`.

**⏳ FALTA: validar en banco** — procedimiento completo en `ai/shared/handoffs/current-endpoint-limits.hwtest.md` (captura de `iLim*` en calibración, freno suave forzando resistencia mecánica, escalado a fault > 200 ms, `RST`, precedencia del stall global ≥ 950, migración de EEPROM `v2.0.26` sin recalibrar). Recién con eso OK → merge a `main`.

---

## ✅ Hecho sesión 2026-08-27 — v2.0.26

### 1. Fix crítico: overflow de 16 bits en `pwmWriteMotor()` (el motor no arrancaba)

`scaleDutyToTop()` nueva en `main.cpp`. La escala duty→OCR se hacía `(uint16_t)val * 799U / 255U`.
En el ATmega328P `unsigned int` es de 16 bits: `180 * 799 = 143820` > 65535 → envuelve a
`12748`, `/255 = 49`. Para `VEL_TEST=180` (~70% duty pedido) el `OCR1B` real quedaba en
**49/799 ≈ 6% duty** → sin autoridad para vencer la fricción estática. Cualquier `val > 81`
desbordaba; por encima de ~32% pedido el duty colapsaba a casi cero y era no monótono.
Corregido a aritmética 32 bits: `(uint32_t)val * 799UL / 255UL`.

**Regresión de v2.0.24** (al cambiar `analogWrite()` → `pwmWriteMotor()`). Antes
`analogWrite(pin,180)` escribía `OCR=180` (22.5% duty) y el motor se movía; v2.0.24 lo bajó a
6% sin que nadie lo notara — solo se validó con build + tests nativos, sin test de la escala.

3 tests nuevos en `test/test_main.cpp` (`scaleDutyToTop`: endpoints, `180→564`, monotonía+cota).
`pio test -e native`: 49/49 PASS. `pio run -e nanoatmega328` limpio (`-Werror`, RAM 29.6%, Flash 63.9%).

### 2. Comando serie `DBG` (diagnóstico de bring-up, read-only)

Volcado por serie de: `TCCR1A/B`, `ICR1`, `OCR1A/B`, `PINB` (D8/D9/D10), `rampedVel`, `faulted`,
`dir`, `deadTime`, `cfg` completo, `A2 raw x8`, estado de overcurrent (`oc_isCalibrated`,
`oc_nominal`, `oc_sigma`, `filtCurrent`).

**`DBG` es temporal — quitarlo cuando termine la puesta a punto** (cuesta ~1.2KB de Flash).

---

## ⚠️ BRING-UP EN HARDWARE REAL — SIN CERRAR

### Estado: el firmware está OK, el problema es hardware (mecánico + alimentación)

Con el fix del overflow, el PWM llega correcto al puente H — verificado con `DBG`:
`OCR1B=564` (= `180*799/255`), D10 conmutando a 20kHz, `faulted=0`, D8 (EN) en alto.

**Pero el motor no gira bien y la placa se resetea.** Cadena de causa raíz (toda hardware):

1. El actuador exige **la corriente de límite interno del BTS7960 (~43A)** solo para moverse
   despacio. Evidencia: en operación, con el actuador desplazándose lento (Act 56→60→65→72),
   `A2 raw` clavado en **988-996** de forma constante. 990 ADC serían ~200A (imposible con
   23mV/A) → no es lectura lineal, es el **BTS7960 señalando límite de corriente / falla** por
   su pin IS.
2. El PSU de 24V es de **20A** → el motor pidiendo ~43A lo mete en **foldback / hipo** → los
   24V colapsan un instante.
3. El **LM2596** que alimenta el Nano cuelga del **mismo PSU de 24V** (el PSU tiene 3 bornes de
   cada polo pero adentro es el mismo riel; uno va al buck, otro al motor). Cuando el PSU
   folda, la entrada del LM2596 baja → su 5V baja → **el Nano resetea** (`Reset cause (MCUSR)`
   reaparece por serie, el CH340 se desconecta del USB).
4. Asimetría FWD/REV: `MOVEFWD` llegó al tope de aceleración y capturó `mMax=1015` sin
   resetear (tramos cortos). `MOVEREV` (recorrido largo bajo carga, ~1015→56) sostuvo los ~43A
   más tiempo → el PSU foldó → reset.

### Lo que SÍ funcionó en calibración interactiva (2026-08-27)

- `CAL` → `OK` (pMin) → `OK` (pMax=1022) → `DIR FWD ACEL` → `MOVEFWD` ×3 → `STOP` → `SETMAX`
  → **`mMax = 1015` guardado**. El actuador se movió hacia el tope de aceleración y lo alcanzó.
- `MOVEREV` movió el actuador por casi todo el rango antes de resetear. **El mecanismo se
  mueve en ambos sentidos.**
- En operación tras `RST`, el PID movió el actuador (56→72) pero disparando `[OC] Over-current!
  raw≈990 thr=950` una y otra vez, hasta `CRITICAL: STALL DETECTADO`.

### Hardware ya armado por el usuario (placa de filtro, fotos en `~/Descargas/lado-a.jpg`, `lado-b.jpg`)

- Entrada 24V: cerámico 100nF + bulk **1000µF/35V** en paralelo al riel, antes del IBT-2.
- Salida M+/M-: poliéster **100nF/400V** diferencial + **choke de modo común** (toroide bifilar)
  + 2 Y-caps 100nF de cada polo del motor a masa.
- ⚠️ El snubber M+/M- es 100nF **sin resistencia serie** — debería llevar ~10-47Ω (RC snubber).
- ⚠️ 35V de bulk sobre riel de 24V con carga inductiva y **sin TVS** es poco margen. Conseguir
  TVS SMCJ28CA (o cap de 50V).

### PRÓXIMOS PASOS — en orden

1. **MECÁNICO (primero).** Con el motor **desconectado**, mover el vástago del actuador a mano.
   ¿Libre con fuerza moderada, o durísimo / traba? Un actuador sano NO necesita 43A. Si está
   duro → binding, falta de lubricación, desalineación, o el motor no es el adecuado. **Nada
   más avanza hasta descartar esto.**
2. **Medir corriente real** con pinza amperométrica DC en el 24V+ al IBT-2 durante `MOVEFWD`.
   ¿Cuántos A? ¿Cuál es la corriente nominal del actuador/motor?
3. **Nano solo por USB** (test pendiente): desconectar el 5V del LM2596, dejar solo USB. Aísla
   la alimentación del Nano del foldback del PSU. Con eso el Nano deja de resetear aunque el
   PSU folde → se puede terminar la calibración y ver el comportamiento real.
   - Si deja de resetear → confirmado que era el 5V compartido vía LM2596.
   - Si sigue reseteando con USB solo → ground bounce / EMI en el cable USB.
4. **Medir los 24V en el borne del PSU durante el pico** (`FWD`/`REV`): ¿se hunden? ¿el PSU
   hace hipo (LED parpadea, 24V a casi 0 y vuelve)?
5. **Blindaje del LM2596 para la instalación final (sin PC):** diodo Schottky serie (SS34/3A)
   desde 24V a la entrada del buck + 470-1000µF a la entrada (después del diodo) + 470µF en la
   salida de 5V cerca del Nano. Alimentar el LM2596 de un par de bornes propio del PSU.
6. **Masa en estrella:** retorno del motor y masa LM2596/Nano solo se juntan en el negativo del
   PSU. La masa de señal Nano↔IBT-2 (retorno RPWM/LPWM/EN/IS) = cable fino dedicado, sin
   corriente de motor.

---

## ⏳ PENDIENTE FIRMWARE — pausado por el usuario

**`VEL_CAL` bajo para calibración + enganche-y-rampa de `FWD`/`REV` en `DIR_TEST`.**

- `fw-planner` ya produjo el plan completo (constante `VEL_CAL`, `enum CalMoveLatch`, cambios en
  `tickCalibration()`/`procesarComandoCal()`/`comandoDIR()`/`safeState()`/`resetFault()`/
  `iniciar*()`, 10 tests nuevos, Caso 19 en `TEST_PROCEDURE.md`). NO implementado.
- Decisión abierta: valor de arranque de `VEL_CAL` (50 = mínimo observado que mueve / 70 =
  default del plan / 110 = recomendación conservadora de fw-planner por historial v2.0.21-22
  que SUBIÓ la velocidad de calib. 140→180 por fricción estática).
- Retomar cuando el usuario lo diga y cuando el tema mecánico/alimentación esté resuelto (bajar
  `VEL_CAL` es mitigación del pico, no sirve si el actuador pide 43A por estar trabado).
- ACAL **no** baja de velocidad: necesita clavar el tope para el evento de overcurrent.

---

## ⏳ PENDIENTE — pedal (A0)

Lecturas dispersas en calibración: `pMin/pMax` dio `0/0`, luego `212/19`, luego `0/1022`.
Cableado del potenciómetro del pedal en A0 (divisor resistivo simple, sin pull-up/down: un
contacto flojo flota a cualquier valor). Con rango inválido, `checkSignalLoss()` del pedal no
protege nada. Revisar los 3 cables del pedal (5V, GND, wiper→A0) y su conector.

---

## Validación que sigue pendiente de v2.0.24/v2.0.25 (nunca se cerró)

- Confirmar con osciloscopio PWM en D9/D10 a ~20kHz (ahora con `DBG` se ve `OCR1B` pero no la
  frecuencia real en el pin).
- Probar `checkSignalLoss()` a propósito: desconectar el pot de feedback en operación normal y
  confirmar Safe State en <100ms sin falsos positivos. Ajustar `SIGNAL_LOSS_MARGIN_ADC` en
  `src/signal_loss.h` si hay falsos positivos por vibración de la máquina.
- Confirmar el primer boot: región de sobrecorriente en EEPROM addr 64+ vacía → recalibra
  sobrecorriente sola (comportamiento esperado). En banco 2026-08-27: OK, `oc_nominal=183`,
  `oc_sigma=5` tras autocal.

---

## Referencias rápidas

- Diagnóstico de fallas de arranque del motor: `.claude/skills/motor-startup-diagnostics/SKILL.md`
- Specs IBT-2/BTS7960 (límite PWM, dead-time, sensado corriente, EMI): `.claude/skills/ibt2-bts7960/SKILL.md`
- Reglas MISRA/ISO/Safe State: `.claude/skills/embedded-safety-rules/SKILL.md`
- Hardware único (pines, memoria, target): `ai/hardware_target.json`
- Procedimiento de calibración (manual y `ACAL`): `CALIBRACION_GUIA.md`
- Historial técnico versión a versión: `CHANGELOG.md`
- Fotos de la placa de filtro EMI (sesión 2026-08-27): `~/Descargas/lado-a.jpg`, `~/Descargas/lado-b.jpg`
