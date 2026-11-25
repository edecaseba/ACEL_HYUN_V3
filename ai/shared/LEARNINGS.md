# LEARNINGS.md — conocimiento compartido entre herramientas

Log append-only de hallazgos durables. Lo leen y lo escriben **todos** los agentes
(opencode/DeepSeek, agy/Gemini, Claude Code), sin importar el modelo.

## Reglas

- Leer este archivo **al empezar** cualquier tarea.
- **Al terminar**, si aprendiste algo que le sirve a un agente futuro, agregá una
  entrada al final con este formato. No editar ni borrar entradas viejas salvo
  que se demuestren falsas (en ese caso, marcarlas `[OBSOLETO: <motivo>]`, no borrar).
- Una entrada = un hallazgo. Castellano, concreto, con el "por qué".
- No poner acá lo que ya vive en el código, en `CHANGELOG.md`, en `hardware_target.json`
  o en una skill.

## Formato de entrada

```
### YYYY-MM-DD — <título corto>
**Herramienta/modelo:** <opencode/deepseek-v4-pro | agy/gemini-3-pro | claude>
**Contexto:** qué se estaba haciendo.
**Hallazgo:** el hecho, con datos.
**Cómo aplicarlo:** qué hacer distinto la próxima vez.
**Ver también:** archivos, funciones, entradas relacionadas.
```

---

## Entradas

### 2026-08-28 — Arranque del log compartido multi-herramienta
**Herramienta/modelo:** claude
**Contexto:** se montó el reparto de agentes entre opencode (DeepSeek) y agy
(Gemini Pro) para bajar el gasto de tokens de Claude.
**Hallazgo:** ninguna de las tres herramientas comparte memoria con las otras.
Este archivo es el único canal de conocimiento común.
**Cómo aplicarlo:** todo agente lee esto al empezar y agrega hallazgos al terminar.
Claude sincroniza lo relevante con su memoria propia.
**Ver también:** `AGENTS.md` §6, `ai/shared/PIPELINE.md`.

<!-- Nuevas entradas debajo de esta línea -->

### 2026-08-28 — Proveedores: sin Anthropic; DeepSeek se cuelga con prompts grandes
**Herramienta/modelo:** claude
**Contexto:** primer intento de correr el pipeline real (feature current-endpoint-limits).
**Hallazgo:**
- La credencial de Anthropic en opencode daba **401 "API key is invalid"**. Se
  eliminó (`opencode auth logout anthropic`). Proveedores activos en opencode:
  Google, OpenCode Zen, Nvidia, DeepSeek.
- `opencode + deepseek-v4-pro` responde al instante con prompts chicos pero **se
  cuelga indefinido con prompts grandes** (~9 KB probado). Una tarea de firmware
  real ES un prompt grande → `fw-coder` no pudo avanzar. `nvidia/deepseek-ai/
  deepseek-v4-pro` con prompt grande también dio error en una prueba rápida.
**Cómo aplicarlo:**
- `fw-reviewer` volvió a **agy/Gemini 3 Pro** (lee mucho código, headless estable).
- `fw-coder`/`fw-tester` siguen en DeepSeek; si se cuelgan, probar Nvidia
  (`opencode run --model nvidia/deepseek-ai/deepseek-v4-pro ...` o
  `nvidia/meta/llama-3.3-70b-instruct`) o partir la tarea en trozos chicos.
- Ningún agente corre en modelos Claude salvo Claude Code.
**Ver también:** entradas de agy headless y de opencode zombis, `AGENTS.md` §4.

### 2026-08-28 — opencode headless: se cuelga si hay procesos opencode zombis
**Herramienta/modelo:** claude
**Contexto:** primeras corridas de `fw-coder` (opencode/DeepSeek) para el cambio
current-endpoint-limits: 3 intentos, cada uno 25+ min, cero archivos, cero stdout.
**Hallazgo:** `opencode run` escribe en `/tmp` al instante pero se **cuelga
indefinidamente al escribir dentro del repo** cuando hay **más de un proceso
`opencode` vivo a la vez** (restos de corridas anteriores mal terminadas). Cada
`opencode run` toca un shadow-git de undo en
`~/.local/share/opencode/snapshot/<projectID>/` y la DB SQLite global
(`~/.local/share/opencode/opencode.db`, acá ~7.7 GB con WAL). Dos procesos =
contención de lock = uno queda esperando para siempre, sin emitir ni el primer
evento. Con un solo proceso limpio, la misma escritura tarda ~5 s.
**Cómo aplicarlo:** antes de lanzar un `opencode run`, matar cualquier resto:
`pkill -9 -f 'opencode run'` y verificar `pgrep -af 'opencode run'` vacío. No
lanzar dos agentes opencode en paralelo sobre este repo. Si un run se cuelga,
matarlo Y a sus hijos antes de reintentar. Usar `--format json` (el modo
formateado bufferiza sin TTY). No pasar la salida por `tail` en el mismo comando:
redirigir a archivo.
**Ver también:** `ai/shared/PIPELINE.md`, entrada de agy headless de arriba.

### 2026-08-28 — agy headless: permisos de lectura y escritura
**Herramienta/modelo:** claude
**Contexto:** primera corrida del pipeline; `fw-planner` (agy) no pudo escribir
el plan en `ai/shared/handoffs/`.
**Hallazgo:**
- Sin `--add-dir "$PWD"`, agy `-p` auto-deniega hasta `read_file`. Con
  `--add-dir "$PWD"` lee y hace `grep` sin problema.
- En modo default, agy `-p` auto-deniega `write_file` ("permission that headless
  mode cannot prompt for").
- **`agy --mode accept-edits` SÍ permite escribir archivos en headless** (probado:
  escribió un archivo de test ok). Sigue pidiendo permiso para comandos de shell
  (que headless deniega), así que los roles agy no deben depender de Bash.
**Cómo aplicarlo:** invocar los agentes agy siempre con
`agy --add-dir "$PWD" --mode accept-edits --agent <nombre> -p "..."`. Así el
planner/reviewer pueden escribir su propio `ai/shared/handoffs/<slug>.*.md`.
Igual: al capturar stdout de agy NO pasarlo por `tail`/`head` (redirigir todo a
un archivo `> raw 2>&1`).
**Ver también:** `ai/shared/PIPELINE.md`, `AGENTS.md` §5.

### 2026-09-16 — no asumir que un chequeo de seguridad es redundante sin auditar sus efectos secundarios
**Herramienta/modelo:** claude
**Contexto:** banco en vivo con cliente presente (R250 LC7). `monitorStallCurrent()`
(corte duro por sobrecorriente, `STALL DETECTADO`, requiere `RST`) parecía redundante
durante `CALIBRATION` porque `detectarTopeSinFault()` + `oc_checkOverCurrent()` ya
cubrían el tope mecánico ahí, en capas. Se deshabilitó `monitorStallCurrent()` en
`CALIBRATION` para dejar de necesitar `RST` entre cada movimiento de test.
**Hallazgo:** `filterCurrent.update()` **solo** se llamaba desde dentro de
`monitorStallCurrent()` — ninguna otra función lo actualizaba. Al deshabilitar esa
función "redundante", `filterCurrent` dejó de actualizarse durante toda la
calibración: `AUTO_MOVE_TO_MAX`/`MIN` (captura de `iLimMax`/`iLimMin`) y el jog manual
quedaron sin ningún freno automático real al llegar al tope mecánico (`I_raw` crudo
mostraba actividad real, `filtCurrent` quedaba congelado en el valor de antes). Se
detectó y revirtió en banco, con el cliente esperando, antes de causar daño.
**Cómo aplicarlo:** antes de deshabilitar o acotar por modo cualquier función que
toque estado compartido (filtros, acumuladores, timers globales), grep de **todos**
los call sites de ese estado compartido, no solo de la función que se quiere tocar.
Un chequeo de seguridad "redundante" puede ser, en la práctica, la única fuente real
de una variable que otro código asume actualizada. Ver `CHANGELOG.md` v2.0.28,
entrada "Intento revertido" del 2026-09-16.
**Ver también:** `embedded-safety-rules`, `CHANGELOG.md` v2.0.28.

### 2026-09-16 — potenciómetro de feedback montado a caballo de su punto muerto: parece bug de firmware, es mecánico
**Herramienta/modelo:** claude
**Contexto:** sesión de banco larga (R250 LC7), `checkSignalLoss()` cortaba
`PERDIDA DE SEÑAL FEEDBACK` en <50ms apenas el PID arrancaba a mover el actuador
desde ralentí hacia aceleración, siempre en la misma transición, de forma
reproducible. Se investigó como bug de firmware durante horas: selección de
dirección (`direccionHaciaMax`/`usarR_PWM`), mismatch de pines/registros
(`OCR1A`/`OCR1B` agregados a telemetría y confirmados correctos), ruido EMI
(mediana de 3 lecturas agregada), riel de 5V compartido (descartado porque A0/pedal
no mostraba el mismo síntoma) — todo descartado con evidencia de log/registro real,
ninguno era la causa.
**Hallazgo:** la causa la aportó el cliente, no el código: el potenciómetro de
feedback, solidario al eje del motor, tiene rango eléctrico útil de ~1,5V (ralentí)
a ~4V (máximo), pero el eje gira más de lo que el pote cubre eléctricamente — al
cruzar de ralentí a aceleración el wiper pasa por el hueco/discontinuidad del pote
y la lectura se desploma hacia 0V antes de reaparecer en 4V. Confirmado con la
conversión a ADC (10 bits, ref 5V): 1,5V≈307, 4V≈818, coincide casi exacto con
`mMin`/`mMax` capturados en cada sesión de calibración del día (319-321/809-827).
**Cómo aplicarlo:** cuando una lectura cruda de un sensor potenciométrico se
desploma de forma repetible y proporcional (no errática como ruido EMI) justo en
una transición de movimiento predecible, sospechar montaje mecánico del sensor
(rango eléctrico vs. rango mecánico real del eje) antes de seguir buscando en
firmware — especialmente si los valores de corte coinciden con una conversión
V→ADC redonda. Ningún firmware puede distinguir con seguridad "cruce del punto
muerto del pote" de "cable cortado"; no es un caso para aflojar
`SIGNAL_LOSS_MARGIN_ADC`/`SIGNAL_LOSS_TIMEOUT_MS`.
**Ver también:** `PENDIENTES.md` (sección "OPERATION no confiable..."), `CHANGELOG.md` v2.0.28.

### 2026-09-17 — saturación del pote de feedback cerca de su techo eléctrico: mismo valor de ADC en RPM distintos, no es "segunda vuelta"
**Herramienta/modelo:** claude
**Contexto:** sesión de banco (R250 LC7) recalibrando `mMax` después de reubicar mecánicamente el pote (fix de 2026-09-16). El cliente reportó que a cierto RPM el pote "da la segunda vuelta" y pidió calcular una corrección por software (o agregar resistencias) para eso.
**Hallazgo:** jogeando `MOVEFWD` en corto desde ralentí, el RPM real subió con normalidad (900→1290→1340→1440→1590) pero la lectura cruda de A1 se clavó en `1022`/`1023` (techo del ADC de 10 bits) tanto a 1440 como a 1590 RPM — el **mismo** valor de ADC en regímenes de motor bien distintos. Eso descarta una "segunda vuelta" limpia del pote (ahí se esperarían valores *distintos* progresando, no un número fijo repetido) y apunta a un límite **mecánico**: el wiper llegó al final físico de la pista resistiva, o el acople actuador↔pote patina/tiene fricción y el pote dejó de girar mientras el actuador seguía. Se evaluó y descartó agregar resistencias al divisor: una resistencia solo reescala voltaje contra ángulo dentro del arco que el pote YA cubre, no le agrega pista física ni destraba un acople que patina — es un problema mecánico, no de escala eléctrica.
**Cómo aplicarlo:** cuando un sensor potenciométrico da el MISMO valor de ADC en posiciones/RPM real distintos y estables (no un salto errático tipo EMI), sospechar saturación mecánica del wiper (fin de pista o acople patinando) antes que un problema de escala eléctrica — ahí las resistencias no sirven. Para confirmar mecánico vs. eléctrico sin desarmar nada: medir RESISTENCIA (no voltaje) entre el cursor del pote y cada extremo, directo en sus pines, moviendo el actuador a mano más allá del punto de saturación — si la resistencia se queda clavada sin cambiar, es mecánico. Calibrar `mMax`/`mMin` **pegado** a un valor de saturación (ej. `mMax=1022` de 1023 posibles) deja el sistema sin margen entre "llegué al objetivo" y "el sensor está saturado/con ruido" — causó un `STALL DETECTADO` real en banco (oscilación de reactivación cerca del techo, corriente acumulada). Siempre calibrar con margen real por debajo de donde empieza a saturar, no en el borde.
**Ver también:** `PENDIENTES.md` (sección "sesión de banco real... hallazgo de saturación"), `CHANGELOG.md` v2.0.28 (punto muerto del pote, problema relacionado pero distinto — ese ya se corrigió mecánicamente).

### 2026-09-17 — reabrir un puerto serie con `screen` no siempre resetea el Arduino; pulsar DTR con pyserial sí
**Herramienta/modelo:** claude
**Contexto:** sesión de banco por serial (`/dev/ttyUSB0`), necesitaba reiniciar el Arduino para que arranque limpio en `OPERATION` usando la calibración ya guardada en EEPROM, sin pasar por todo el flujo de `CAL` de nuevo.
**Hallazgo:** cerrar y reabrir una sesión `screen` contra el puerto (`screen -X quit` + `screen -dmS ... /dev/ttyUSB0 115200`) **no dispara el reset por DTR de forma confiable** — el Arduino puede seguir corriendo con el estado de antes, sin imprimir nada nuevo (log vacío). Pulsar el DTR explícitamente con pyserial sí funciona siempre:
```python
import serial, time
s = serial.Serial('/dev/ttyUSB0', 115200, timeout=1)
s.setDTR(False); time.sleep(0.2); s.setDTR(True); time.sleep(0.2); s.close()
```
Hacer esto con el puerto libre (nadie más lo tiene abierto), y recién después abrir la sesión `screen` para capturar el boot.
**Cómo aplicarlo:** para forzar un reset limpio del Arduino desde un script/agente sin control físico del botón, no confiar en reabrir `screen`/`pio device monitor` — pulsar DTR con pyserial antes de abrir la sesión de captura.
**Ver también:** `PENDIENTES.md` (sesión 2026-09-17).

### 2026-11-25 — nunca asumir `mMin < mMax`: el pote de feedback puede quedar invertido y los cortes crudos matan el motor en ambos sentidos
**Herramienta/modelo:** claude
**Contexto:** banco real, calibración guardada `mMin=1019`, `mMax=329` (pote leyendo invertido tras reubicarlo/recablearlo). Con el pedal en mínimo el actuador no desaceleraba.
**Hallazgo:** `map()`, `checkSignalLoss()` (`fueraDeRangoPlausible` usa min/max) y la validación de `SAVE` (`abs()`) ya toleraban la inversión, pero `tickOperation()` comparaba crudo (`rFe >= cfg.mMax` / `rFe <= cfg.mMin`) y `calculatePredictiveBraking()` restaba asumiendo el orden. Con `rFe=330`: `rFe <= mMin(1019)` verdadero → `detener()` + `enLimiteMecanico` en cada ciclo, y `rFe >= mMax(329)` también casi siempre → motor inmóvil en ambos sentidos, sin falla ni `[ASENTADO]`. Diagnosticado leyendo `DBG` + telemetría reales del puerto, no por inspección.
**Cómo aplicarlo:** en cualquier comparación contra `mMin`/`mMax` usar `positionLimitReached()` / `distanceToLimit()` (`src/predictive_braking.h`), que reciben el extremo opuesto y funcionan con ambas orientaciones. Si se agrega código nuevo que toque límites de posición, agregar un test con pote invertido. Sospechar de este patrón cuando "el motor no se mueve, sin falla, `Err` grande y `OCR`/D9/D10 en 0".
**Ver también:** `CHANGELOG.md` v2.0.30, `PENDIENTES.md` (sesión 2026-11-25).

### 2026-11-25 — abrir `/dev/ttyUSB0` resetea el Arduino salvo que otro proceso ya lo tenga abierto; cuidado con `cat`/`stty` sueltos
**Herramienta/modelo:** claude
**Contexto:** leer telemetría/`DBG` en banco mientras el cliente tenía el monitor de VS Code cerrado.
**Hallazgo:** cada apertura/cierre de un puerto libre pulsa DTR y resetea el Nano (aparece `Sistema listo`/`Reset cause`); un comando mandado durante ese arranque (~1-3 s del bootloader) se pierde. Con VS Code ya conectado, una segunda apertura no resetea. Un `exec 3<>/dev/ttyUSB0` tras `stty ... -hupcl` dio `Input/output error`. Lo que funcionó: una sola sesión de pyserial (`python3 -I`), esperar ~4,5 s tras abrir, vaciar el buffer de entrada y recién entonces enviar.
**Cómo aplicarlo:** con la máquina energizada, avisar antes de abrir el puerto si no hay otro proceso conectado; usar una sola apertura con espera de arranque. Ver también la entrada del 2026-09-17 sobre DTR.
**Ver también:** `PENDIENTES.md` (sesión 2026-11-25).
