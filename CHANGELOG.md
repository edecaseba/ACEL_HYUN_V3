# CHANGELOG — ACEL_HYUN_V3
## v2.0.30 — 2026-11-25

### Fix: límites de posición asumían `mMin < mMax` — con el pote de feedback invertido el actuador no desaceleraba (ni aceleraba)
- 🔴 **Causa raíz (confirmada con `DBG` + telemetría leídos del puerto en banco)**: calibración guardada con `mMin=1019`, `mMax=329` (pote leyendo invertido). En `tickOperation()` el corte duro `!direccionHaciaMax && rFe <= cfg.mMin` daba verdadero con `rFe=330` → `detener()` + `enLimiteMecanico` en cada ciclo, y `direccionHaciaMax && rFe >= cfg.mMax` también casi siempre → motor inmóvil en ambos sentidos con el pedal en mínimo (`SetP:3 Act:100 Err:-97`, D9=D10=0, sin falla ni `[ASENTADO]`). `map()`, `checkSignalLoss()` (`fueraDeRangoPlausible`) y la validación de `SAVE` (`abs()`) ya soportaban la inversión, por eso `SAVE` aceptó la calibración sin avisar.
- ✅ **`src/predictive_braking.h`**: nuevas `distanceToLimit()` y `positionLimitReached()` (puras, independientes de la orientación del pote); `calculatePredictiveBraking()` recibe `oppositeLimit` (el otro extremo calibrado) en lugar de `bool movingTowardsMax`.
- ✅ **`src/main.cpp`**: el corte duro de `tickOperation()` y los dos llamados al frenado (`tickOperation()`, jog de `tickCalibration()`) usan las funciones nuevas. El resto de la lógica no cambia.
- ✅ **Verificación**: `pio test -e native` 93/93 PASS (13 casos nuevos: pote normal sin regresión + invertido, incluido el caso exacto del banco). Chequeo de mutación: forzar la orientación normal en `distanceToLimit()` hace fallar 9 tests. `pio run -e nanoatmega328` limpio con `-Werror` (RAM 30.9% — 633/2048 B; Flash 72.9% — 22392/30720 B, +74 B).
- ⏳ **Sin validar en banco todavía**: con la calibración invertida actual, el pedal en mínimo debe llevar el actuador hasta `mMin` y frenar sin pasarse; al subir el pedal debe subir y frenar en `mMax`.

### Feature: `SETMAXVAL <adc>` — ajustar `mMax` por valor sin recalibrar
- ✅ **Motivación**: el cliente pidió subir el RPM máximo de 1780 a 1850. Con RPM ~lineal al pote (880 RPM ↔ 1019, 1780 RPM ↔ 329, ≈1,30 RPM/cuenta) → `mMax ≈ 275`. Hasta ahora solo se podía cambiar `mMax` recalibrando todo.
- ✅ **`src/limit_adjust.h` (nuevo, puro)**: `validateMaxAdjust()` rechaza: fuera de 0-1023, recorrido contra `mMin` < 50, inversión de la orientación del pote, cambio > 150 cuentas por ajuste (frena typos tipo 27 vs 275) y actuador ya en/más allá del nuevo `mMax` (dispararía `checkSignalLoss()`).
- ✅ **`main.cpp` (`comandoSETMAXVAL`)**: solo en `OPERATION` con calibración guardada, sin falla y con el actuador detenido; **exige Enter** (el timeout de 5 ms de `procesarSerial()` no lo ejecuta); si falla la EEPROM revierte `cfg.mMax`; al aplicar limpia integral/derivada/`asentado`.
- ✅ **Verificación**: `pio test -e native` 102/102 PASS (9 casos nuevos en `test/test_limit_adjust.cpp`); `pio run -e nanoatmega328` limpio con `-Werror` (RAM 31.5% — 646/2048 B; Flash 78.8% — 24204/30720 B, +1812 B, principalmente `strtol`).
- ✅ **Banco (2026-11-25)**: flasheado; pedal en mínimo el actuador se asienta en ralentí (`SetP:0 Act:3 [ASENTADO]`, `A1raw≈994`) con la calibración invertida; `SETMAXVAL 275` aplicado (`mMax 329→275`, `DBG` confirma `mMin=1019 mMax=275`).
- ✅ **Cierre de banco (2026-11-25)**: con `mMax=275` y pedal al máximo el tacómetro dio **~1900 RPM** (objetivo del cliente: 1850). Dos puntos medidos: `mMax=329 → 1780 RPM`, `mMax=275 → 1900 RPM` → pendiente local ≈2,2 RPM/cuenta (la estimación inicial de 1,3 RPM/cuenta subestimó la no linealidad en ese tramo). Por decisión del usuario **se dejó en `mMax=275`** (≈1900 RPM). Verificado después por `DBG`: `mMin=1019 mMax=275 faulted=0`, ralentí estable (`SetP:0 Act:3 [ASENTADO]`, `A1raw≈992`). Si se quiere llegar a 1850: `SETMAXVAL 297` (≈1851 RPM por interpolación entre los dos puntos medidos).
- ⏳ **Sin cerrar**: recorrido completo mín→máx→mín sin `CRITICAL`/`STALL` y confirmación de que `A1raw` llega cerca de 275 con el pedal al máximo (no se registró la telemetría en ese momento). Antes de mergear: pasada de `fw-reviewer`. Procedimiento original: subir el pedal al máximo y medir RPM con tacómetro; corregir con pasos chicos hasta 1850. Confirmar que el actuador llega físicamente (si choca el tope mecánico, sobrecorriente global lo corta).

## v2.0.29 — 2026-09-17

### Feature de seguridad: frenado anticipado antes de mMin/mMax (predictive braking)
- ✅ **`src/predictive_braking.h` (nuevo)**: módulo puro y testeable (patrón de `pid_controller.h`/`signal_loss.h`/`endpoint_current.h`), `calculatePredictiveBraking(currentPos, limitPos, movingTowardsMax, requestedPwm, isCalibration)`. Escala linealmente el PWM comandado hacia abajo a medida que la posición actual se acerca al límite (`mMin`/`mMax`), en un margen de `PREDICTIVE_BRAKING_MARGIN_ADC=60` cuentas ADC. En `OPERATION` (`isCalibration=false`) termina en PWM=0 (soft-landing); en jog manual de calibración (`isCalibration=true`) termina en `PWM_MIN_OPERACION=90` (creep, nunca frena a 0, para no trabar al operador posicionando el actuador a mano).
- ✅ **Motivación**: el actuador no tiene finales de carrera físicos — el único límite es el rango calibrado más el stall por sobrecorriente. El potenciómetro de feedback tiene un punto muerto/discontinuidad eléctrica (ver entrada de causa raíz en v2.0.28); aunque el ajuste mecánico (reubicar el cuerpo del pote) ya se hizo en banco, no hay tope físico que impida que el eje siga girando en REV por inercia del actuador al frenar — este frenado por software es la única defensa posible antes de que el wiper cruce hacia el lado muerto de la pista otra vez.
- ✅ **`tickOperation()` (`main.cpp`)**: antes del `mover(pidOut.vel, ...)` existente, el PWM del PID pasa por el clamp. El corte abrupto duro por posición (`rFe>=cfg.mMax`/`rFe<=cfg.mMin`) y la envolvente de corriente por endpoint (v2.0.27) quedan intactos, sin modificar — el frenado nuevo es una capa adicional que actúa antes de que esas defensas necesiten disparar. Al llegar a PWM=0 se llama `detener()` sin resetear `integralAccumulator`/`errorAnterior` (es un clamp de salida, no una transición a "límite mecánico").
- ✅ **`tickCalibration()` (`main.cpp`, jog manual FWD/REV/MOVEFWD/MOVEREV)**: mismo clamp con `isCalibration=true`, solo si ya existe una calibración previa válida (`cfg.cv==MAGIC_NUMBER`) — si es la primera calibración desde cero, se mueve a `VEL_TEST` sin clamp, igual que antes. `detectarTopeSinFault()` (auto-stop por sobrecorriente, v2.0.28) no se toca.
- ✅ **Invariante preservada (confirmada por el usuario)**: 0V del potenciómetro de feedback = ralentí real, 900 RPM. `cfg.mMin` no cambia de significado ni de mecanismo de fijación — sigue siendo lo que el operador marca a mano con `SETMIN`; el frenado anticipado no lo desplaza ni le agrega offset, solo suaviza la aproximación final.
- ✅ **Proceso**: diseñado por `fw-planner` (agy/Gemini 3 Pro) — el agente no pudo persistir plan/ledger a disco en esa corrida (sin tool de escritura disponible), Claude Code transcribió el contenido y corrigió dos gaps antes de implementar (ver `ai/shared/handoffs/predictive-braking-position-limits.ledger.md`: wiring de `limitPos`/`movingTowardsMax` en Tarea 3 no especificado, e interacción con `checkSignalLoss()` documentada como Ruling). La implementación de las tres tareas la hizo Claude Code directamente (no `fw-coder`/opencode, que se colgó sin producir salida en el primer despacho) por pedido explícito del usuario ante apuro de tiempo real. `fw-reviewer` (agy/Gemini) revisó el diff completo después — sin Critical/Important, un Minor cosmético (newline EOF, corregido) — **Assessment: listo para merge**. Detalle completo en `ai/shared/handoffs/predictive-braking-position-limits.{plan,ledger,impl,review}.md`.
- ✅ **Verificación**: `pio run -e nanoatmega328` limpio con `-Werror` (RAM **30.9%** — 633/2048 B; Flash **72.6%** — 22318/30720 B, +240 B). `pio test -e native`: **80/80 PASS** (10 tests nuevos de `predictive_braking.h`, sin tests nuevos para `tickOperation()`/`tickCalibration()` — no son lógica pura, se validan con build+`-Werror` y banco).
- ⏳ **Sin validar en hardware real todavía**: pendiente confirmar en el R250 LC7 que (1) el jog manual en REV frena visiblemente antes de `cfg.mMin` sin cruzar el punto muerto del pote, (2) soltar el pedal de golpe en `OPERATION` no dispara `CRITICAL: PERDIDA DE SEÑAL FEEDBACK` por overshoot, (3) el ralentí resultante en `cfg.mMin` sigue dando 900 RPM.

### Mejora: orden de calibración manual (`CAL`) — `SETMIN` primero, `SETMAX` después
- ✅ **`comandoDIR()`/`procesarComandoCal()` (`main.cpp`)**: pedido explícito del usuario — el flujo manual ahora calibra primero el tope de **DESACELERACIÓN** (`mMin`, ralentí) y después el de **ACELERACIÓN** (`mMax`), al revés del orden anterior (que coincidía con el de `ACAL`, mMax primero). `DIR FWD/REV ACEL` transiciona a `LIMIT_DECEL` (antes iba a `LIMIT_ACCEL`); `SETMIN` transiciona a `LIMIT_ACCEL` (antes iba a `SAVE_PROMPT`); `SETMAX` transiciona a `SAVE_PROMPT` (antes iba a `LIMIT_DECEL`). Los mensajes de paso (`Paso 4/6`...`Paso 6/6`) y los mensajes de error de "comando no válido aquí" se actualizaron acordes. `ACAL` (auto-calibración) **no se tocó** — sigue calibrando `mMax` primero, no fue parte de este pedido.
- ✅ **`test/test_main.cpp`**: se encontró y corrigió un mock desincronizado preexistente (no relacionado con este pedido) — el mock local de `procesarComandoCal()` todavía validaba el mensaje `MOVEREV` en `LIMIT_DECEL` como "ACELERACION" (comportamiento anterior al fix de v2.0.28 que lo corrigió a "DESACELERACION" en el `main.cpp` real; el mock nunca se había actualizado). Corregido el mock y renombrado el test (`test_moverev_message_in_limit_decel_says_desaceleracion`). Agregados `test_setmin_transitions_to_limit_accel`/`test_setmax_transitions_to_save_prompt` para cubrir el nuevo orden de transiciones.
- ✅ **`CALIBRACION_GUIA.md`**: pasos 5-7 y tabla de comandos reordenados/actualizados para reflejar el nuevo flujo.
- ✅ **Verificación**: `pio run -e nanoatmega328` limpio con `-Werror` (RAM 30.9%, Flash 72.6%, sin cambio de tamaño — solo reordenamiento de literales existentes). `pio test -e native`: **80/80 PASS**.
- ⏳ **Sin validar en banco todavía** — mismo alcance de validación que la feature de arriba (misma sesión).

## v2.0.28 — 2026-09-10

### 🔴 Causa raíz encontrada: `PERDIDA DE SEÑAL FEEDBACK` en `OPERATION` no era firmware — potenciómetro montado a caballo de su punto muerto (2026-09-16)
- ℹ️ **Diagnóstico del cliente en banco, confirmado con los números de calibración de la sesión**: el potenciómetro de feedback, solidario al eje del motor, tiene rango eléctrico útil de ~1,5V (ralentí) a ~4V (máxima aceleración), pero el eje gira más de lo que el pote cubre — al pasar de ralentí a aceleración el wiper cruza el hueco/discontinuidad del pote y la lectura se desploma hacia 0V antes de "reaparecer" del lado de los 4V. Confirmado con la conversión a ADC (10 bits, ref 5V): 1,5V≈307, 4V≈818 — coincide casi exacto con `mMin`/`mMax` capturados en cada sesión de calibración de hoy (319-321 / 809-827).
- ⚠️ **Explica todo el patrón de `CRITICAL: PERDIDA DE SEÑAL FEEDBACK` de la sesión de hoy**: en cada intento, apenas el PID (`tickOperation()`) empezaba a mover el actuador desde ralentí hacia aceleración, la lectura cruda de A1 caía a valores como 11, 51, 238, 253 — fuera del rango calibrado — disparando `checkSignalLoss()` en <50ms. Se investigó exhaustivamente como posible bug de firmware (selección de dirección, registros `OCR1A`/`OCR1B`, ruido EMI, riel de 5V compartido) y se descartó cada hipótesis con evidencia de log/registro antes de llegar a la causa mecánica real — ver detalle completo en `PENDIENTES.md`.
- ✅ **No requiere cambio de firmware**: es un problema de montaje mecánico del potenciómetro (el arco de trabajo ralentí↔máximo queda del lado malo del punto muerto). Fix: recolocar el cuerpo del potenciómetro en su acople para que el arco de trabajo quede lejos del punto muerto, y recalibrar (`CAL` completo). **Sin validar todavía** — pendiente confirmar en la próxima sesión de banco tras el ajuste mecánico.
- ✅ **Verificación**: `pio run -e nanoatmega328` limpio con `-Werror` (RAM **30.9%** — 633/2048 B; Flash **71.9%** — 22078/30720 B). `pio test -e native`: **68/68 PASS**.

### Fix: doble "derivative kick" en el PID al arrancar/reanudar `OPERATION` (2026-09-16)
- ✅ **`tickOperation()` (`main.cpp`), dos sitios**: el término derivativo del PID (`(errorActual-errorAnterior)/Ts`) generaba una salida saturada a PWM cercano al máximo de forma espuria — no porque el pedal lo pidiera, sino porque `errorAnterior` quedaba en `0` (stale) mientras `errorActual` ya tenía un valor real, con un `Ts` chico en el denominador. Dos sitios distintos disparaban esto: (1) al entrar/reanudar `OPERATION` tras un hueco largo (ej. toda una sesión de `CALIBRATION`), donde `Ts` se clampea a `0.01s` (`Ts <= 0 || Ts > 0.1`); (2) al "despertar" del estado `asentado` (error supera `UMBRAL_REACTIVACION`), donde `lastPidTime` se resetea pero `errorAnterior` no. Fix en ambos: sembrar `errorAnterior = error` en ese ciclo puntual, anulando la derivada espuria sin tocar el filtrado normal de ciclos siguientes.
- ✅ **Verificación**: `pio run -e nanoatmega328` limpio con `-Werror`. `pio test -e native`: 68/68 PASS. No es lógica pura de header (usa `micros()`/`millis()`), se valida con build+`-Werror` y banco, no con test nuevo.
- ⏳ **Sin confirmar en banco que elimina overshoot real** (se aplicó antes de encontrar la causa raíz mecánica de arriba, que era la causa dominante del corte). Queda como mejora válida independientemente.

### Mejora: mediana de 3 lecturas ADC para A0 (pedal) y A1 (feedback) (2026-09-16)
- ✅ **`readAdcMedian3()` (`main.cpp`, nuevo)**: reemplaza la lectura cruda única de `analogRead()` para pedal y feedback en `loop()` por la mediana de 3 lecturas consecutivas del mismo canal — descarta un pico puntual de ruido EMI del conmutado del puente H sin enmascarar una falla sostenida real (un cable cortado sigue leyendo mal en las 3 muestras). No cambia `SIGNAL_LOSS_MARGIN_ADC` ni `SIGNAL_LOSS_TIMEOUT_MS` — solo la fidelidad de la muestra cruda que usa `checkSignalLoss()`.
- ✅ **Telemetría de diagnóstico agregada (temporal)**: `A1raw`/`OCR1A(L)`/`OCR1B(R)` en cada línea de telemetría de `OPERATION`, y `raw`/`mMin`/`mMax` en el mensaje `CRITICAL: PERDIDA DE SEÑAL FEEDBACK` — para poder diagnosticar en vivo sin adivinar. Sacar junto con `DBG` al cerrar la puesta a punto (mismo criterio que el resto de la telemetría de bring-up).
- ✅ **Verificación**: `pio run -e nanoatmega328` limpio con `-Werror` (RAM **30.9%** — 633/2048 B; Flash **71.9%** — 22078/30720 B). `pio test -e native`: 68/68 PASS.

### ⚠️ Intento revertido: deshabilitar `monitorStallCurrent()` durante `CALIBRATION` (2026-09-16, no quedó en el firmware)
- ⚠️ **Se probó y se revirtió en la misma sesión**: la idea era que `detectarTopeSinFault()` + `oc_checkOverCurrent()` ya cubrían el tope mecánico durante `CALIBRATION` en capas, haciendo a `monitorStallCurrent()` (corte duro, `STALL DETECTADO`, requiere `RST`) redundante y molesto ahí. **Efecto no previsto**: `filterCurrent.update()` solo se llama dentro de `monitorStallCurrent()` — al deshabilitarlo en `CALIBRATION`, `filterCurrent` dejaba de actualizarse durante toda la calibración, rompiendo la captura de `iLimMax`/`iLimMin` en `AUTO_MOVE_TO_MAX`/`MIN` y dejando el sistema sin ningún freno automático real al llegar al tope mecánico en pruebas manuales (`I_raw` mostraba actividad real, `filtCurrent` quedaba congelado). Revertido de inmediato tras confirmarlo en banco. **Lección para `ai/shared/LEARNINGS.md`**: no asumir que una función de seguridad es redundante sin verificar todos sus efectos secundarios (en este caso, ser la única fuente de `.update()` de un filtro compartido).
### Fix crítico: dos falsos disparos de sobrecorriente encontrados en calibración en banco real (R250 LC7)
- ✅ **`SETMAX`/`SETMIN` (manual) ya no capturan `iLimMax`/`iLimMin`** (`main.cpp`, handlers de `SETMAX`/`SETMIN`): a diferencia de `ACAL` (`AUTO_MOVE_TO_MAX/MIN`), que solo graba la corriente cuando `oc_checkOverCurrent()` confirma un stall real contra el tope, el flujo manual grababa lo que fuera que estuviera pasando por A2 en el instante en que el usuario mandaba el comando — sin garantía de estar contra el tope mecánico. En banco real esto grabó una corriente de operación normal como si fuera el stall, y el 88 % de ese valor bajo quedó por debajo de la corriente normal de acercamiento al extremo: la envolvente de endpoint (v2.0.27) entraba en `SOFT_BRAKE`/`SAFE_STATE` sin sobrecorriente real, bloqueando la calibración. Ahora `SETMAX`/`SETMIN` graban solo la posición (`mMax`/`mMin`) y dejan `iLimMax`/`iLimMin = 0` explícito — la envolvente queda desactivada para ese extremo (fallback ya existente del diseño v2.0.27), idéntico al comportamiento previo a la feature. `ACAL` no se tocó: sigue calibrando la envolvente porque su captura sí está atada a un evento real de sobrecorriente.
- ✅ **Debounce de 30 ms en el detector de stall global** (`overcurrent.cpp:oc_checkOverCurrent()`): esta función corre cada 5 ms desde `loop()` (en cualquier modo, incluida `CALIBRATION`) y disparaba `safeState()` con **una sola muestra ADC cruda** por encima del umbral (950), sin filtrar ni debounce. En banco, con el sensor y el cableado de A2 verificados correctos y la corriente real medida con pinza (**0.7 A en reposo, ~2 A contra el tope mecánico** — muy por debajo de cualquier umbral de stall), el corte seguía ocurriendo de forma repetible siempre en el mismo escalón de rampa de PWM, en ambos sentidos (`FWD`/`REV`) — consistente con un pico real pero breve (ruptura de fricción estática / inrush inductivo al saltar de duty) que un multímetro no puede ver pero una sola lectura ADC sí. Ahora `oc_checkOverCurrent()` exige que la lectura se mantenga por encima del umbral **sin interrupción durante 30 ms** (6 muestras a 5 ms) antes de llamar a `safeState()`; cualquier lectura por debajo del umbral reinicia el conteo. Un stall real contra el tope mecánico sigue cortando en ese mismo margen porque la corriente se mantiene alta mientras el PWM siga aplicado — no depende de un pico aislado. Constante nueva `OC_TRIP_PERSIST_MS=30` en `overcurrent.h`. No se tocó el umbral (`OC_MIN_THRESHOLD=950`) ni ninguna otra capa de protección.
- ⚠️ **Contradice la hipótesis de banco 2026-08-27** (`PENDIENTES.md`, sesión v2.0.26): esa sesión atribuyó lecturas de A2 cercanas a saturación (~990) a que el actuador pedía ~43A y el PSU foldeaba. La medición de hoy (0.7A/2A reales) no es compatible con esa hipótesis tal cual estaba planteada. **Sin cerrar** — queda para la próxima sesión revisar si el problema mecánico/de alimentación de esa fecha ya no aplica (se resolvió aparte) o si hay dos causas distintas superpuestas.
- ✅ **Tests nuevos (4)** en `test/test_overcurrent.cpp`: pico único no dispara, no dispara a los 29 ms, dispara a los 30 ms sostenidos, una caída por debajo del umbral antes de persistir reinicia el conteo (el siguiente pico no hereda tiempo acumulado). Estado de debounce movido a scope de archivo (`ocOverActive`/`ocOverStartMs`) para poder resetearlo entre tests.
- ✅ **Verificación**: `pio run -e nanoatmega328` limpio con `-Werror` (RAM **30.5 %** — 625/2048 B; Flash **69.3 %** — 21298/30720 B). `pio test -e native`: **68/68 PASS**.
- ⏳ **Sin validar en hardware real todavía**: el build se subió a la placa real en banco durante la sesión (`/dev/ttyUSB0`), pero no se confirmó por Serial un ciclo limpio de `FWD`/`REV` repetido post-flash antes de cortar la sesión. Retomar mañana: reflashear, repetir la secuencia que antes cortaba al 3er/4to comando en ambos sentidos, y confirmar que la calibración manual (`SETMAX`/`SETMIN`/`SAVE`) llega a completarse.

### Mejora: telemetría de corriente en vivo + auto-avance de rampa en FWD/REV/MOVEFWD/MOVEREV (2026-09-11)
- ✅ **`main.cpp` (cambiado)**: la rampa de duty (`aplicarRampa()`, `PWM_RAMP_STEP=25`) solo avanzaba una vez por cada llamada a `mover()`, y `mover()` solo se llamaba al recibir un comando `FWD`/`REV`/`MOVEFWD`/`MOVEREV` por Serial — en banco esto obligaba a reenviar el mismo comando 3-4 veces antes de que el duty acumulado alcanzara el mínimo para vencer la fricción estática y mover el actuador. Ahora un solo comando deja la dirección "enganchada" (`testMoveAcelera`) y `tickCalibration()` vuelve a llamar `mover()` cada `TEST_RAMP_STEP_INTERVAL_MS=50` (mismo orden que el chequeo de stall global) hasta alcanzar `VEL_TEST`, sin reenviar el comando. `STOP`/fault siguen cortando de inmediato porque dejan `sysState.currentDirection = STOP` (vía `detener()`), que es la condición que corta este auto-avance.
- ✅ **Telemetría de corriente**: nueva `imprimirTelemetriaCorriente()` (`I_raw`, `filtCurrent`, `rampedVel`) agregada al eco de `FWD`/`REV`/`MOVEFWD`/`MOVEREV`, y repetida sola cada `TEST_TELEMETRY_INTERVAL_MS=250` mientras el motor esté en movimiento de test — para ver la corriente subir en vivo por el monitor serie al acercarse al tope mecánico, sin depender del comando `DBG` aparte.
- ✅ **Fix menor**: el mensaje de `MOVEREV` en `LIMIT_DECEL` imprimía "ACELERACION" en las dos ramas (bug preexistente de copy-paste desde `MOVEFWD`, sin relación con la lógica de seguridad) — ahora dice "DESACELERACION" en la rama correcta.
- ✅ **Verificación**: `pio run -e nanoatmega328` limpio con `-Werror` (RAM **31.0 %** — 634/2048 B; Flash **70.4 %** — 21628/30720 B). `pio test -e native`: **68/68 PASS**.
- ⏳ **Sin tests nuevos en `test/`**: la lógica agregada depende de `millis()`/`Serial`/registros vía `mover()` (no es lógica pura de header, ver excepción TDD en `pio-workflow`); se valida con build+`-Werror` y en el mismo banco que el resto de v2.0.28.

### Mejora: auto-stop sin falla al detectar el tope mecánico durante el jog manual de calibración (2026-09-11)
- ✅ **`main.cpp` (nuevo, `detectarTopeSinFault()`)**: el corte global de sobrecorriente (`oc_checkOverCurrent()`, corre cada 5 ms en `loop()` en cualquier modo) ya detenía el motor al llegar al tope durante `FWD`/`REV`/`MOVEFWD`/`MOVEREV`, pero llamando a `safeState()` — falla dura (`isFaulted=true`), requiere `RST` para seguir probando. Eso cortaba el flujo de calibración manual en cada extremo. `detectarTopeSinFault()` reusa `oc_checkOverCurrentWithRaw()` (función pura de `overcurrent.h`, sin `safeState()`) con el mismo debounce de 30 ms (`TEST_STALL_PERSIST_MS`), y en `tickCalibration()` responde con un `detener()` simple — motor parado, sin fault, listo para `SETMAX`/`SETMIN` o para probar el otro sentido sin `RST`. Mensaje `AUTO-STOP: tope detectado` + telemetría de corriente, con sugerencia de `SETMAX`/`SETMIN` según `calState` (`LIMIT_ACCEL`/`LIMIT_DECEL`).
- ✅ **Verificación**: `pio run -e nanoatmega328` limpio con `-Werror` (RAM **31.2 %** — 639/2048 B; Flash **71.4 %** — 21934/30720 B). `pio test -e native`: **68/68 PASS**.
- ⏳ **Sin tests nuevos en `test/`**: misma razón que la mejora anterior (depende de `millis()`/`analogRead()`/`Serial`, no es lógica pura de header); se valida con build+`-Werror` y en banco.

### Fix: `ACAL` (`AUTO_MOVE_TO_MAX`→`AUTO_MOVE_TO_MIN`) nunca llegaba a buscar el segundo tope + corrección de una condición de carrera introducida en el punto anterior (2026-09-11, misma sesión)
- ✅ **`AUTO_MOVE_TO_MAX`/`AUTO_MOVE_TO_MIN` (`main.cpp`) ya no usan `oc_checkOverCurrent()`**: al detectar el primer tope, esa función deja `isFaulted=true` (vía `safeState()`) y nada lo limpiaba antes de `AUTO_MOVE_TO_MIN` — `mover()` corta en seco por su guard `if (isFaulted) return`, así que el segundo tramo de `ACAL` nunca llegaba a moverse (terminaba en el timeout de 30s con `cfg.mMin` sin capturar). Ahora ambos estados usan `detectarTopeSinFault()` (agregado en la entrada anterior), igual que el jog manual.
- ⚠️ **Condición de carrera encontrada al hacer este fix, que también afectaba a la mejora anterior**: el corte global (`oc_checkOverCurrent()`, `OC_TRIP_PERSIST_MS=30`) corre sin condición de modo cada 5ms **antes** del `switch(sysMode)` en `loop()`. `detectarTopeSinFault()` usaba el mismo umbral de 30ms (`TEST_STALL_PERSIST_MS`) y se evaluaba **después**, en el mismo ciclo — como ambos arrancan a contar en el mismo instante (la misma corriente real cruzando el mismo umbral), el corte global llegaba a sus 30ms primero casi siempre y disparaba `safeState()` (`isFaulted=true`, requiere `RST`) antes de que el auto-stop suave pudiera actuar. Esto dejaba inútil en la práctica el auto-stop "sin fault" de la entrada anterior (jog manual) y hubiera dejado el mismo problema en este fix de `ACAL` si no se corregía junto. **Corregido**: `TEST_STALL_PERSIST_MS` bajado de 30 a **15ms** — estrictamente menor a `OC_TRIP_PERSIST_MS` — para que el corte suave apague el PWM (bajando la corriente real) antes de que el temporizador del corte global llegue a los 30ms, evitando que la falla dura llegue a dispararse. Se agregó `static_assert(TEST_STALL_PERSIST_MS < OC_TRIP_PERSIST_MS, ...)` en `main.cpp` para que un cambio futuro que rompa este márgen no compile en silencio. También se sacó el gate local de 50ms que tenían `AUTO_MOVE_TO_MAX`/`MIN` para verificar el tope (agravaba la carrera con un retraso extra de hasta 50ms); ahora se verifica en cada tick, igual que el jog manual.
- ✅ **Verificación**: `pio run -e nanoatmega328` limpio con `-Werror` (RAM **30.8 %** — 631/2048 B; Flash **71.0 %** — 21806/30720 B). `pio test -e native`: **68/68 PASS**.
- ⏳ **Sin validar en hardware real**: ni el fix de `ACAL` ni el ajuste del margen de 15ms se probaron todavía en banco — la coordinación de tiempos entre el corte suave y el corte global es la parte más sensible a comportamiento real de ADC/ruido y hay que confirmarla con el actuador real antes de dar esto por cerrado.

## v2.0.27 — 2026-08-28
### Feature de seguridad: envolvente de corriente por endpoint (tope secundario)
- ✅ **`src/endpoint_current.h` (nuevo)**: módulo puro y testeable (patrón de `signal_loss.h`, solo `<stdint.h>`). `endpointTripThreshold(iLim)` = 88 % del stall calibrado con intermedio `int32_t` (950→836, 1023→900, ≤0→0). `endpointCurrentReadingValid(lectura, nominal)` acepta solo `[300,1022]` ADC y `> nominal+80`. `EndpointGuard` + `endpointGuardStep()`: máquina de estados escalonada `NORMAL → SOFT_BRAKE → FAULT`, histéresis de recuperación 50 ADC, timeout 200 ms. Es **agregado puro sin default member initializers** — `avr-g++` con `-std=gnu++17` no los admite en inicialización agregada (el build native con g++ moderno sí; fue el único fallo de compilación a corregir).
- ✅ **`SETMAX` / `SETMIN` / `ACAL` registran el sensor de corriente A2 contra el tope**: `cfg.iLimMax` / `cfg.iLimMin` (`int16_t`, agregados **al final de `struct Config`, después de `cv`** — así el offset de `cv` no se mueve y toda EEPROM ya calibrada sigue validando `cv==MAGIC_NUMBER==111`). En `setup()` los bytes nuevos se sanean: `iLim* ≤ 0 || > 1023 → 0`. Si la lectura no es plausible al calibrar → `iLim*=0` + `ADVERTENCIA: corriente no valida en SETMAX/MIN...` y ese extremo opera sin envolvente de corriente (fallback = comportamiento previo). El mensaje de confirmación ahora incluye el valor: `mMax = XXX (iLimMax = YYY) guardado...`.
- ✅ **Evaluación en `tickOperation()` con precedencia estricta**: (0) stall global `monitorStallCurrent()` ≥ 950 ADC — **intacto**, corte instantáneo a `safeState()`; (1) envolvente de endpoint — si la corriente filtrada supera el 88 % yendo hacia ese extremo: **Etapa 1** corta el PWM hacia el endpoint y llama `detener()` manteniendo `EN=HIGH` **sin fault** (se sale con dead-time de 150 ms hacia el lado opuesto, o por histéresis si la corriente baja de `umbral-50`); si la sobrecorriente persiste **> 200 ms** → **Etapa 2** `safeState()` + `isFaulted` + `CRITICAL: LIMITE CORRIENTE ENDPOINT PERSISTENTE (>200ms)` (requiere `RST`); (2) límites de posición `mMin`/`mMax` — **intactos**, solo se evalúan si la corriente no bloqueó primero.
- ✅ **`mMin`/`mMax` nunca se reescriben**: la corriente es un tope de seguridad secundario, no reemplaza el límite de posición del potenciómetro de feedback. Los `EndpointGuard` se reinician en `detener()` y `resetFault()`. `checkSignalLoss()` sin cambios.
- ✅ **Telemetría**: el comando `DBG` reporta `iLimMax`, `iLimMin`, el umbral calculado de cada uno (`th=`) y el estado de cada guard (`grd=`).
- ⚠️ **Deuda menor documentada** (no bloqueante, en `ai/shared/handoffs/current-endpoint-limits.impl.md`): `filterCurrent` se actualiza en `monitorStallCurrent()` (corre después de `tickOperation()`) → la envolvente ve el valor del ciclo anterior (~1-5 ms de latencia, irrelevante para una respuesta de 200 ms). Oscilar dentro/fuera de la zona muerta reinicia el timer de 200 ms.
- ✅ **Tests nuevos (15)** en `test/test_endpoint_limits.cpp` (registrado en `platformio.ini` y `test/test_runner.cpp`): cálculo de umbral (endpoints, no-calibrado→0, sin overflow, monotonicidad), rechazos de validación (`<300`, `≥1023`, cerca del reposo), aceptación de stall válido, `SOFT_BRAKE` corta PWM sin fault, liberación por reversa e histéresis (incl. el borde exacto), escalado a `SAFE_STATE` a los 200 ms y enclavamiento, reset por umbral 0, y cota de `sizeof(Config)` vs `EE_NOMINAL_ADDR`.
- ✅ **Verificación**: `pio run -e nanoatmega328` limpio con `-Werror` (RAM **30.3 %** — 620/2048 B; Flash **70.2 %** — 21556/30720 B). `pio test -e native`: **64/64 PASS**.
- ⏳ **Sin validar en hardware real**: procedimiento de banco en `ai/shared/handoffs/current-endpoint-limits.hwtest.md` (captura de `iLim*` en calibración, freno suave forzando resistencia mecánica, escalado a fault > 200 ms, `RST`, precedencia del stall global, migración de EEPROM vieja).
- ℹ️ **Proceso**: primer cambio implementado por el pipeline multi-herramienta — plan e implementación por agy/Gemini 3 Pro (fallback de `fw-coder`, DeepSeek se cuelga con prompts grandes), revisión + fix + verificación por Claude Code. Handoffs en `ai/shared/handoffs/current-endpoint-limits.{plan,impl,review,hwtest}.md`.

## v2.0.26 — 2026-08-27
### Fix crítico: overflow de 16 bits en `pwmWriteMotor()` — el motor no arrancaba
- ✅ **`scaleDutyToTop()` (nuevo, `main.cpp`)**: la escala duty→OCR se hacía como `(uint16_t)val * 799U / 255U`. En el ATmega328P `unsigned int` es de 16 bits: `180 * 799 = 143820` desborda 65535 y envuelve a `12748`, `/255 = 49`. Para `VEL_TEST=180` (~70% duty pedido) el `OCR1B` real quedaba en **49/799 ≈ 6% duty** — sin autoridad para vencer la fricción estática del actuador. Cualquier `val > 81` desbordaba; por encima de ~32% pedido el duty real colapsaba a casi cero y era no monótono. Corregido forzando aritmética de 32 bits (`(uint32_t)val * 799UL / 255UL`).
- ⚠️ **Regresión introducida en v2.0.24**: al cambiar `analogWrite()` → `pwmWriteMotor()`. Antes, `analogWrite(pin, 180)` escribía `OCR=180` (22.5% duty) y el motor sí se movía; v2.0.24 lo bajó a 6% sin que nadie lo notara porque solo se validó con build + tests nativos (no había test de la escala, y el mock no la ejercita).
- ✅ **Comando serie `DBG` (nuevo, diagnóstico de bring-up, read-only)**: volcado de `TCCR1A/B`, `ICR1`, `OCR1A/B`, `PINB` (D8/D9/D10), `rampedVel`, `faulted`, `dir`, `deadTime`, `cfg` completo, `A2 raw x8`, y estado de overcurrent (`oc_isCalibrated`, `oc_nominal`, `oc_sigma`, `filtCurrent`). Post-fix: 8×`FWD` en calibración → `rampedVel=180`, `OCR1B=564` (= `180*799/255`), D10 activo a 20kHz. Quitar `DBG` cuando termine la puesta a punto (ver `PENDIENTES.md`).
- ✅ **Tests nuevos (3)**: `scaleDutyToTop` endpoints (0→0, 255→799), `val=180`→564 (no 49), monotonicidad y cota ≤799 sobre todo el rango 0-255. Total 49/49 PASS.
- ✅ **Verificación**: `pio run -e nanoatmega328` limpio con `-Werror` (RAM 29.6%, Flash 63.9%). `pio test -e native`: 49/49 PASS.
- ⏳ **Bring-up en hardware real (sesión 2026-08-27, sin cerrar)**: con el fix, el PWM llega correcto al puente H (`OCR1B=564`, 20kHz, verificado con `DBG`). Pero el motor **no gira / resetea la placa**. Causa raíz hardware, NO firmware: el actuador exige la corriente de límite interno del BTS7960 (~43A, A2 clavado en ~990) para moverse → el PSU de 24V/20A entra en foldback → el LM2596 que alimenta el Nano se cae → reset (`Reset cause` reaparece, CH340 se desconecta). Detalle completo, mediciones y plan en `PENDIENTES.md`.
- ⏳ **Pendiente firmware (pausado por el usuario)**: `VEL_CAL` bajo para movimientos de calibración + enganche-y-rampa de `FWD`/`REV` en `DIR_TEST`. Plan de `fw-planner` listo, sin implementar.
- ⏳ **Pedal (A0)**: lecturas dispersas en calibración (`pMin/pMax` dio `0/0`, `212/19`, `0/1022`) — cableado del potenciómetro del pedal, tema separado. Con rango inválido `checkSignalLoss()` del pedal no protege.

## v2.0.25 — 2026-08-17
### Fix de seguridad: detección de pérdida de señal (el actuador no tiene finales de carrera físicos)
- ✅ **`checkSignalLoss()` en `main.cpp`**: el sistema no tiene ningún final de carrera físico independiente — el único límite de posición es el rango calibrado del potenciómetro (`cfg.pMin/pMax`, `cfg.mMin/mMax`) más el stall por sobrecorriente contra el tope mecánico real. Los potenciómetros son divisores resistivos simples sin pull-up/pull-down: un cable cortado o wiper desconectado puede flotar a cualquier valor ADC, no a un riel conocido. Esta era una defensa documentada en las reglas de seguridad del proyecto (`ai/code_rules.md` original) pero nunca implementada.
- ✅ **`src/signal_loss.h` (nuevo)**: `fueraDeRangoPlausible()` extraída como algoritmo puro, testeable, sin dependencia de Arduino.h — mismo patrón que `pid_controller.h`.
- ✅ **Comportamiento**: si la lectura cruda de pedal o feedback queda fuera de `[min(cal)-50, max(cal)+50]` (margen en cuentas ADC) durante más de 50ms sostenidos, en modo `OPERATION` y con calibración válida → `safeState()` (EN=LOW, PWM=0, `isFaulted=true`) + mensaje `CRITICAL: PERDIDA DE SEÑAL PEDAL/FEEDBACK`. Se resetea con `RST`, igual que overcurrent/stall.
- ✅ **Tests nuevos (8)**: rango calibrado normal, bordes exactos, dentro/fuera de margen, extremos de wiper flotante, calibración invertida (pMin numéricamente mayor que pMax), clamps del margen cerca de 0/1023.
- ✅ **Verificación**: `pio run -e nanoatmega328` limpio (RAM 29.4%, Flash 60.9%). `pio test -e native`: 46/46 PASS.

## v2.0.24 — 2026-08-17
### Fix crítico: reset del micro al arrancar el motor
- ✅ **Timer1 PWM revertido a 20kHz (10-bit, TOP=ICR1=799)**: v2.0.23 había subido el PWM del puente H a 62.5kHz (modo 8-bit) para que `analogWrite()` tuviera rango completo. El IBT-2/BTS7960 soporta máx 25kHz (datasheet, `skill-ibt2.md`) — a 62.5kHz el driver malfunciona y genera transitorios que resetean el ATmega328P justo al arrancar el PWM. Causa raíz más probable del síntoma "el micro se reinicia".
- ✅ **Bug de modo Timer1 (WGM) corregido**: la config previa (incluso antes de v2.0.23) armaba modo 15 (TOP=OCR1A) en vez de modo 14 (TOP=ICR1). OCR1A es también el duty del canal L_PWM (pin 9), así que el período del PWM dependía del propio duty de un canal — fuente de glitches. Corregido a modo 14 real.
- ✅ **`pwmWriteMotor()` reemplaza `analogWrite()` en `mover()`**: escribe el duty 0-255 escalado al TOP real (799) vía `OCR1A`/`OCR1B` directo. `analogWrite()` escribía 0-255 sin escalar contra un TOP=799, limitando la autoridad real del motor a ~32% de duty máximo.
- ✅ **Colisión EEPROM corregida**: `EE_NOMINAL_ADDR`/`EE_SIGMA_ADDR` (calibración de sobrecorriente) arrancaban en addr 0x00, la misma dirección donde `eepromGetSafe/PutSafe(0, cfg)` persiste la config general. Cada guardado de una corrompía la otra (ej. `cfg.pMin` corrupto → setpoint erróneo al bootear → PID al máximo desde el primer ciclo). Movida la región de sobrecorriente a partir de addr 64, con `static_assert(sizeof(Config) <= EE_NOMINAL_ADDR)` para evitar que vuelva a colisionar.
- ✅ **Soft-start no bloqueante reintroducido**: `aplicarRampa()` limita el salto de PWM a 25/ciclo de `loop()` (sin `delay()`, no interfiere con el watchdog). v2.0.23 había sacado el soft-start anterior por usar `delay()` bloqueante; esta versión resuelve el problema original sin bloquear. Se omite durante `tuningLimitCycle` (el auto-tune bang-bang necesita conmutación inmediata).
- ✅ **Diagnóstico de causa de reset**: `MCUSR` se lee y reporta por Serial (`BROWNOUT`/`WATCHDOG`/`EXTERNAL`/`POWER-ON`) antes de limpiarse en `setup()`, para confirmar en banco cuál de estas causas está disparando el reset real.
- ✅ **Verificación**: `pio run -e nanoatmega328` limpio con `-Werror` (RAM 29.0%, Flash 59.1%). `pio test -e native`: 38/38 PASS.

## v2.0.23 — 2026-07-22
### Feature: Auto-calibración completa (ACAL) + Fixes estabilidad
- ✅ **Comando `ACAL`**: Auto-calibración completa usando overcurrent para detectar topes mecánicos
  - Paso 1/5: Pedal RALENTI → OK
  - Paso 2/5: Pedal MÁXIMO → OK
  - Paso 3/5: Detecta dirección aceleración (FWD/REV 500ms cada uno)
  - Paso 4/5: Busca tope ACELERACIÓN hasta overcurrent (stall mecánico)
  - Paso 5/5: Busca tope DESACELERACIÓN hasta overcurrent
  - Guarda automáticamente en EEPROM: pMin/pMax/mMin/mMax/accelIsFwd/cv=MAGIC_NUMBER
- ✅ **Watchdog bootloader-safe**: Secuencia `WDTCSR` al inicio de `setup()` evita bucle de reset por bootloader
- ✅ **`wdt_reset()` en `loop()` y calibración OC**: Evita reset cada 2s durante operaciones largas
- ✅ **Timer1 modo 5 (8-bit, 62.5kHz)**: Compatible con `analogWrite()` nativo en pines 9/10
- ✅ **Soft-start removido**: `delay()` bloqueaba watchdog; `analogWrite()` directo sin rampa
- ✅ **Compilación**: RAM 29.0% (593/2048 B), Flash 58.8% (18062/30720 B)
- ✅ **Tests unitarios**: 38/38 PASS (17 PID + 2 dead-time + 11 overcurrent + 8 main)

## v2.0.22 — 2026-07-22
### Fix: Calibración interactiva - PWM y mensaje MOVEREV
- ✅ **VEL_TEST 140 → 180** (línea 42 main.cpp): PWM de calibración subido de 13.7% a 17.6% duty cycle para vencer fricción estática en actuadores lentos
- ✅ **Mensaje MOVEREV corregido en LIMIT_DECEL** (líneas 446-456): Ahora imprime "ACELERACION" correctamente (antes decía "DESACELERACION" incorrectamente). MOVEREV en paso 5 mueve hacia ACELERACIÓN (opuesto a MOVEFWD).
- ✅ **Tests añadidos (8 nuevos en test_main.cpp):** VEL_TEST=180, mensajes MOVEREV/MOVEFWD en LIMIT_ACCEL/LIMIT_DECEL, firstMovementAfterStop behavior
- ✅ **Mocks comunes creados:** test/mock_arduino.h/.cpp - EEPROM, analogRead, millis, micros, Serial, safeState
- ✅ **Compilación**: RAM 28.1%, Flash 53.3% (dentro límites ATmega328P).
- ✅ **Tests unitarios**: 38/38 PASS (17 PID + 2 dead-time + 11 overcurrent + 8 main).

## v2.0.21 — 2026-07-16
### Mejora: Auto-tuning PID robusto para actuadores lentos
- ✅ **Timeout extendido 30s → 90s**: permite completar 6 ciclos en actuadores lentos
- ✅ **PWM tuning 140 → 180**: más torque para vencer fricción estática
- ✅ **Histeresis relay ±5 → ±3**: conmutación más rápida, oscilación más limpia
- ✅ **Setpoint adaptativo**: usa centro real del rango calibrado (mMin+mMax)/2, no 50% fijo
- ✅ **Progreso cada 5s**: log de posición/error durante tuning para diagnóstico
- ✅ **Ciclos mínimos 6 → 4**: más tolerante, validación de amplitud >1.0 mantenida
- ✅ **Timeout INIT_MOVE 5s → 10s**: más tiempo para alcanzar posición media
- ✅ **Compilación**: RAM 27.3%, Flash 50.1%.
- ✅ **Tests unitarios**: 30/30 PASS.

## v2.0.20 — 2026-07-16
### Fix: Motor no responde a FWD/REV en calibración (dead-time bloqueaba primer movimiento)
- ✅ **Refactor `mover()`**: elimina dead-time residual en primer comando tras `detener()`. Ahora el dead-time 150ms **solo** se activa al cambiar pin PWM *mientras el motor está en movimiento* (cambio FWD↔REV bajo carga), no al iniciar desde parado.
- ✅ **Primer FWD/REV en calibración funciona inmediato**: `detener()` resetea `deadTimeActive=false`, `deadTimeUntil=0`, `lastUsarR_PWM` se actualiza al nuevo pin sin bloqueo.
- ✅ **Anti shoot-through preservado**: inversión brusca FWD→REV en operación sigue disparando dead-time 150ms obligatorio.
- ✅ **Compilación**: RAM 27.1%, Flash 48.8%.
- ✅ **Tests unitarios**: 30/30 PASS (incluye 2 tests dead-time existentes).

## v2.0.19 — 2026-07-16
### Fix: Procesamiento de comandos seriales sin requerir Enter
- ✅ **Timeout 5ms en TODOS los modos (OPERATION, CALIBRATION, TUNING)**: `procesarSerial()` ahora procesa el buffer tras 5ms de inactividad sin necesidad de `\n`/`\r`. Permite enviar `CAL`, `RST`, `OCAL`, `TUNE`, `STOP` sin pulsar Enter.
- ✅ **Fix motor "clavado"**: era comportamiento correcto (ASENTADO con error=1 < umbral 6), pero sin poder recalibrar por falta de Enter.
- ✅ **Compilación**: RAM 27.1%, Flash 48.8%.
- ✅ **Tests unitarios**: 30/30 PASS.

## v2.0.18 — 2026-07-15
### Limpieza: Eliminar prints de debug que inundan puerto serie
- ✅ **Quitar `Serial.print` en `mover()` y `monitorStallCurrent()`**: los mensajes de debug cada ciclo PID saturaban el buffer serie, bloqueando recepción de comandos (`CAL`, `RST`, etc.) y reporte PID.
- ✅ **Serial solo para eventos críticos**: comandos, reportes 250ms, errores overcurrent/stall, calibración.
- ✅ **Compilación**: RAM 27.1%, Flash 48.9% (-454 bytes).
- ✅ **Tests unitarios**: 30/30 PASS.

## v2.0.17 — 2026-07-15
### Fix: Dead-time reforzado por cambio de pin PWM (anti shoot-through)
- ✅ **Dead-time 150ms obligatorio al cambiar pin PWM (R_PWM ↔ L_PWM)**: nuevo tracking `lastUsarR_PWM` en `mover()`. Ahora el dead-time se dispara SIEMPRE que cambia el pin PWM activo, no solo al cambiar dirección lógica. Previene shoot-through en inversión brusca bajo carga (plugging).
- ✅ **Fix overcurrent real (raw=1023) en desaceleración**: causado por inversión instantánea FWD→REV sin dead-time efectivo.
- ✅ **Compilación**: RAM 27.1%, Flash 50.4%.
- ✅ **Tests unitarios**: 30/30 PASS.

## v2.0.16 — 2026-07-15
### Fix: Calibración overcurrent robusta + timeout setup
- ✅ **Validación rango nominal en `oc_updateCalibration()`**: rechaza nominal=0 o ≥1023 (sensor desconectado/saturado). Error: `[OC] Error: Lectura invalida (nominal=0 o saturado). Verifique sensor A2.`
- ✅ **Timeout 5s en setup()** esperando `oc_isCalibrated()`: evita bloqueo infinito si A2 flotante. Mensaje: `[OC] Timeout calibracion. Sensor A2 desconectado?`
- ✅ **Compilación**: RAM 27.1%, Flash 50.3% (+220 bytes por validación).
- ✅ **Tests unitarios**: 30/30 PASS.

## v2.0.15 — 2026-07-15
### Fix crítico: PWM deshabilitado por sobrescritura de TCCR1A
- ✅ **Preservar bits COM1A1/COM1B1 en `initMotorHardware()`**: el código sobrescribía `TCCR1A` borrando la configuración de PWM del Arduino core (pines 9/10). Fix: `TCCR1A = (TCCR1A & 0xF0) | (1<<WGM10)` y `TCCR1B = (TCCR1B & 0xF0) | ((1<<WGM12)|(1<<CS10))`.
- ✅ **Motor vuelve a girar** con comandos FWD/REV/MOVEFWD/MOVEREV.
- ✅ **Compilación**: RAM 27.1%, Flash 49.6% (sin cambios).
- ✅ **Tests unitarios**: 30/30 PASS.

## v2.0.14 — 2026-07-15
### Fixes finales: STALL threshold, OCAL motor check, trim comandos, motor_types.h
- ✅ **STALL_CURRENT_ADC 750→950**: evita falsos positivos con picos normales de corriente de trabajo (~700-800 ADC). Solo dispara en stall real (>950).
- ✅ **OCAL con verificación motor parado**: `oc_calibrate()` verifica `sysState_currentDirection == STOP`. Si motor moviéndose → error `[OC] Error: Motor en movimiento. Detenga antes de calibrar.`
- ✅ **Trim whitespace en comandos**: `trimWhitespace()` en `procesarSerial()` elimina espacios leading/trailing. `STOP ` → `STOP`.
- ✅ **motor_types.h**: header compartido con `enum class ActuatorDirection` para evitar definición múltiple entre main.cpp y overcurrent.h.
- ✅ **Overcurrent threshold fijo 850**: `OC_THRESHOLD_FIXED=850` + mínimo 500. Detecta solo cortocircuito real (>1000), no corriente trabajo normal (~735).
- ✅ **Sync sysState_currentDirection**: actualizado en `detener()` y `mover()` para OCAL check.
- ✅ **Tests unitarios**: 30/30 PASS (17 PID + 2 dead-time + 11 overcurrent).
- ✅ **Compilación**: RAM 27.1%, Flash 49.6% (dentro de límites ATmega328P).
- ✅ **TEST_PROCEDURE.md**: Caso 12 (Overcurrent/STALL validation) + Caso 11 (Dead-time).

## v2.0.13 — 2026-07-15
### Corrección de calibración interactiva: comandos case-insensitive + timeout recepción
- ✅ **Comandos case-insensitive (v2.0.6)**: agregada función `ucase()` que convierte el buffer de comando a mayúsculas antes de comparar. Ahora aceptan `ok`, `Ok`, `OK`, `save`, `SAVE`, `fwd`, `FWD`, etc.
- ✅ **Timeout de recepción en modo calibrado (v2.0.7)**: `procesarSerial()` ahora procesa el buffer tras 5 ms de inactividad aunque no llegue fin de línea. Evita que comandos como "OK" queden sin procesar si el puerto se cierra tras enviar.
- ✅ **Verificación MISRA/ISO**: función `ucase()` solo recorre la cadena y resta `'a'-'A'`, sin acceso fuera de límites, sin asignación dinámica.
- ✅ **Compilación**: exitosa, RAM 26.3%, Flash 43.6%.
- ✅ **Pruebas unitarias**: 30/30 PASS (incluye 2 tests dead-time nuevos).

## v2.0.12 — 2026-07-14
### Corrección de dead-time residual bloqueando MOVEREV tras SETMAX
- ✅ **Reset de `deadTimeActive` y `deadTimeUntil` en `detener()`**: la función `detener()` ahora pone `deadTimeActive = false` y `deadTimeUntil = 0`, evitando que un dead-time residual bloquee el siguiente movimiento después de SETMAX, SETMIN o STOP.
- ✅ **Causa raíz**: al llamar `detener()` desde SETMAX, `deadTimeActive` quedaba en `true` con un `deadTimeUntil` viejo. La siguiente llamada a `mover()` (MOVEREV) entraba al bloque `if (deadTimeActive)` y retornaba sin mover porque `millis() < deadTimeUntil`.
- ✅ **Verificación MISRA/ISO**: variables static globales, sin asignación dinámica, sin efectos secundarios en otros puntos de llamada a `detener()`.
- ✅ **Compilación**: exitosa, RAM 26.1%, Flash 43.2%.
- ⬜ **Pruebas unitarias**: pendiente agregar test de dead-time y actualizar TEST_PROCEDURE.md.

## v2.0.11 — 2026-07-06
### Corrección de control de movimiento durante calibrado interactivo
- ✅ **Reset de variables de movimiento al detener**: la función `detener()` ahora reinicia `movementStarted`, `movementStartMs` y `movementStartFeedback` para permitir nuevas mediciones tras un `STOP` o límite mecánico.
- ✅ **Aceptación inmediata de SETMAX/SETMIN sin movimiento**: si no hay movimiento en curso (`movementStarted == false`), se acepta el valor actual del feedback, permitiendo capturar límites cuando el eje ya está en el extremo mecánico.
- ✅ **Mantener protección de tiempo y delta solo cuando hay movimiento activo**: se requieren al menos 500 ms y un cambio de ≥20 unidades en el feedback solo cuando `movementStarted == true`.
- ✅ **Verificación MISRA/ISO**: se mantuvieron las comparaciones con tipos correctos y se evitó asignación dinámica.
- ✅ **Pruebas unitarias**: se ejecutó `pio test` y todas pasaron (16/16).

## v2.0.10 — 2026-07-06
### Correcciones de calibración interactiva (movimiento y límites)
- ✅ **Depuración de feedback**: se añadieron impresiones de valor crudo y filtrado del sensor de retroalimentación durante los comandos MOVEFWD y MOVEREV.
- ✅ **Control de tiempo de movimiento**: se requiere un mínimo de 500 ms de movimiento y un cambio de al menos 20 unidades en el feedback antes de aceptar SETMAX o SETMIN, evitando capturas prematuras.
- ✅ **Almacenamiento del feedback inicial**: se guarda el valor del filtro al iniciar el movimiento para calcular el delta correctamente.
- ✅ **Verificación MISRA/ISO**: se corrigieron comparaciones de signo y se mantuvo el uso de variables estáticas, sin asignación dinámica ni accesos fuera de límites.
- ✅ **Pruebas unitarias**: se ejecutó `pio test` y todas pasaron (16/16).

## v2.0.9 — 2026-07-06
### Correcciones de calibración interactiva y auto‑tuning
- ✅ **Corrección de flujo de calibrado**: tras el comando `SAVE` se verifica la escritura en EEPROM y se asegura que `sysMode` quede en `OPERATION` y `calState` en `IDLE`.
- ✅ **Prevención de sobrescritura accidental de `accelIsFwd`**: la función `iniciarTuning()` solo marca `cv = 0` cuando la EEPROM aún no contiene una calibración válida (`cv != MAGIC_NUMBER`).
- ✅ **Condición de permiso para `TUNE` simplificada**: ahora solo se comprueba que `cv == MAGIC_NUMBER`, permitiendo el auto‑tuning inmediatamente después de una calibración exitosa.
- ✅ **Verificación MISRA/ISO**: se añadió `#include <avr/wdt.h>` en `overcurrent.cpp` y se mantuvo el uso de variables estáticas, sin asignación dinámica ni accesos fuera de límites.
- ✅ **Pruebas unitarias**: se ejecutó `pio test` y todas pasaron (16/16).

## v2.0.8 — 2026-07-04
### Visualización de valores de sensor durante calibrado
- ✅ **Mostrar valor del pedal** en los pasos de `pMin` y `pMax` (comando OK) indicando el valor filtrado del pedal que se está guardando.
- ✅ **Mostrar valor de feedback** al cambiar dirección (comando DIR) y al guardar límites (comandos SETMAX/SETMIN) indicando el valor filtrado del sensor de retroalimentación.
- ✅ **Mostrar ambos valores** en el resguardo final (comando SAVE) para confirmar los rangos guardados.
- ✅ **Verificación MISRA/ISO**: se usan solo variables estáticas, impresión con `Serial.print` y `F()`, sin asignación dinámica ni accesos fuera de límites.
- ✅ **Pruebas unitarias**: se ejecutó `pio test` y todas pasaron (16/16).

## v2.0.6 — 2026-07-04
### Corrección de calibración interactiva (case‑insensitive)
- ✅ **Comandos de calibrado ahora aceptan mayúsculas/minúsculas**: se añadió función estática `ucase()` que convierte a mayúsculas el buffer de comando y se usa en `procesarComandoCal()` para comparaciones de `OK`, `SAVE`, `DIR`, `MOVEFWD`, `MOVEREV`, `SETMAX`, `SETMIN`, `FWD`, `REV`, `STOP`.
- ✅ **Verificación MISRA/ISO**: la función solo recorre la cadena y resta `'a'-'A'` a letras minúsculas, sin acceso fuera de límites, sin asignación dinámica ni llamadas a funciones de biblioteca que puedan causar efectos de lado.
- ✅ **Pruebas unitarias**: se ejecutó `pio test` y todas pasaron (16/16).
- ✅ **Documentación de usuario**: se actualizó `README.md` indicando que los comandos de calibrado son insensibles a mayúsculas/minúsculas.

## v2.0.7 — 2026-07-04
### Mejoras de comunicación y tiempo de espera en modo calibrado
- ✅ **Timeout de recepción en modo calibrado**: se añadió un temporizador de inactividad de 5 ms en `procesarSerial()` que procesa el buffer aunque no se reciba un carácter de fin de línea, asegurando que comandos como "OK" se procesen incluso si el puerto se cierra poco después.
- ✅ **Retardo adicional en modo calibrado**: tras detectar un fin de línea, se espera 50 ms antes de procesar el comando para capturar posibles bytes de retorno de carro o línea adicional.
- ✅ **Verificación MISRA/ISO**: ambas modificaciones usan solo variables estáticas, no asignan memoria dinámica, no escriben fuera de los límites del buffer y no llaman a funciones con efectos de lado.
- ✅ **Pruebas unitarias**: se ejecutó `pio test` y todas pasaron (16/16).
- ✅ **Documentación de usuario**: se actualizó `README.md` indicando que, en modo calibrado, el firmware espera brevemente después de recibir un salto de línea para asegurar la recepción completa del comando.

## v2.0.18 — 2026-07-15 (VALIDACIÓN FINAL COMPLETA)
### Pipeline completo ejecutado y validado
- ✅ **Tests Unity**: 30/30 PASS (17 PID + 2 dead-time + 11 overcurrent) — `pio test -e native`
- ✅ **Compilación FW**: RAM 27.1% (556/2048 bytes), Flash 48.9% (15.034/30.720 bytes) — `pio run -e nanoatmega328`
- ✅ **Auditoría código**: APROBADO — MISRA C++:2008, Zero Dynamic RAM, Safe State, Dead-time 150ms, Watchdog, ISO 13849-1/7637-2/13766
- ✅ **Serial limpio**: Solo eventos críticos + reporte 250ms (sin debug spam)
- ✅ **Agentes configurados**: opencode.json actualizado con modelos NVIDIA disponibles (nemotron-3-super-120b-a12b, nemotron-3-nano-30b-a3b)

### Resumen técnico v2.0.18
- MCU: Arduino Nano ATmega328P @16MHz
- Framework: Arduino / PlatformIO
- RAM: 27.1% | Flash: 48.9% | EEPROM: 16 bytes
- Tests: 30/30 PASS
- Safe State: PWM=0, EN=LOW, fault flag
- Dead-time: 150ms obligatorio en cambio pin PWM
- Overcurrent: calibración automática + threshold fijo 850 + timeout 5s setup
- ISO compliance: 13849-1 Cat.2/PL=d, 7637-2 (TVS+EMA), 13766

(End of file - total 275 lines)

## v2.0.22 — 2026-07-22
### Changes:
- **VEL_TEST 140 → 180** (línea 42 main.cpp): PWM de calibración subido de 13.7% a 17.6% duty cycle para vencer fricción estática en actuadores lentos
- **Mensaje MOVEREV corregido en LIMIT_DECEL** (líneas 446-456): Ahora imprime "ACELERACION" correctamente (antes decía "DESACELERACION" incorrectamente). MOVEREV en paso 5 mueve hacia ACELERACIÓN (opuesto a MOVEFWD).
- **Tests añadidos (8 nuevos en test_main.cpp):**
  - test_vel_test_is_180_in_mover_during_calibration
  - test_moverev_message_in_limit_decel_says_aceleracion
  - test_moverev_message_in_limit_accel_says_aceleracion
  - test_movefwd_message_in_limit_decel_says_desaceleracion
  - test_first_movement_after_stop_is_true_after_detener
  - test_first_movement_after_stop_allows_immediate_movement
  - test_first_movement_after_stop_resets_after_first_move
  - test_calibration_vel_test_constant_value
- **Mocks comunes creados:**
  - test/mock_arduino.h/.cpp - EEPROM, analogRead, millis, micros, Serial, safeState
- **Métricas:**
  - Tests: 38/38 PASS (17 PID + 2 dead-time + 11 overcurrent + 8 main)
  - Compilación FW: RAM 28.1%, Flash 53.3% (dentro límites ATmega328P).