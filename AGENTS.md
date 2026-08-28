# AGENTS.md — ACEL_HYUN_V3 (contrato compartido entre herramientas)

Este archivo lo leen **opencode** (DeepSeek) y **agy / Antigravity** (Gemini Pro) de
forma nativa. Claude Code lo lee además vía `CLAUDE.md`. Es la fuente de verdad
para cualquier agente, sin importar el modelo que lo ejecute.

Responder siempre en **castellano**, directo, sin saludos.

---

## 1. Qué es este proyecto

Firmware de seguridad funcional para un controlador de acelerador de la excavadora
Hyundai R250 LC7. Arduino Nano (**ATmega328P**), framework Arduino/PlatformIO.
Lee un pedal (potenciómetro), lo mapea contra el feedback de posición del actuador
y mueve un motor DC por puente H (IBT-2/BTS7960) con control PID.

Tratar cada cambio con criterio de maquinaria pesada real. No hay finales de
carrera físicos: el único límite de posición es software (`cfg.mMin`/`cfg.mMax`)
más la detección de stall por sobrecorriente. `checkSignalLoss()` debe seguir
corriendo en cada `loop()` durante `OPERATION`.

**Fuente de verdad de hardware:** `ai/hardware_target.json` — no crear copias.

## 2. Invariantes que no se rompen nunca

- Zero Dynamic RAM post-init (sin `String`, `new`, `malloc` en runtime)
- Nunca `delay()` con el watchdog activo o el motor habilitado — usar `millis()`/`micros()`
- Watchdog: `wdt_enable(WDTO_2S)` en `setup()`, `wdt_reset()` en cada `loop()`
- Dead-time de 150 ms entre cambios de dirección del puente H
- PWM del puente H a 20 kHz, nunca por encima de 25 kHz (límite real del BTS7960)
- Direcciones EEPROM sin colisionar: `Config` (main.cpp, addr 0) vs calibración de
  sobrecorriente (`overcurrent.h`, addr 64+) — hay un `static_assert` que lo protege
- Todo Safe State lleva las salidas de potencia a 0 / alta impedancia
- `static_cast` explícito, llaves `{}` obligatorias, tipos fijos `<cstdint>`,
  `volatile` en variables de ISR

## 3. Build y test (obligatorio antes de dar algo por terminado)

```
pio run -e nanoatmega328     # build AVR real, debe compilar limpio con -Werror; reportar RAM/Flash
pio test -e native           # suite Unity con mocks (test/mock_arduino.*), todo verde
```

Detalle en la skill `pio-workflow`.

## 4. Reparto de agentes por herramienta

El objetivo es minimizar el gasto de tokens de Claude: la iteración pesada
(escribir código, tests, búsquedas, docs) va a modelos baratos y capaces; el
razonamiento de arquitectura y seguridad va a Gemini Pro; Claude aprueba.

| Agente         | Herramienta / modelo             | Por qué                                                        |
| -------------- | -------------------------------- | ------------------------------------------------------------- |
| `fw-planner`   | **agy** · Gemini 3 Pro              | Razonamiento arquitectónico, contexto grande, Safe-States |
| `calibrator`   | **agy** · Gemini 3 Pro              | Matemática de sensores, razonamiento sobre hardware       |
| `fw-reviewer`  | **agy** · Gemini 3 Pro              | Auditoría línea por línea de código de seguridad (1ª pasada; el gate final sigue siendo Claude Code) |
| `fw-coder`     | **opencode** · deepseek-v4-pro      | Generación de C/C++ embebido, barato, alta iteración      |
| `fw-tester`    | **opencode** · deepseek-v4-pro      | Escribe tests Unity, corre `pio`                          |
| `fw-explorer`  | **opencode** · deepseek-v4-flash    | Búsqueda rápida y barata, solo lectura                    |
| `fw-documenter`| **opencode** · deepseek-v4-flash    | Actualización mecánica de `CHANGELOG.md`                  |
| **Claude Code**| Sonnet/Opus                         | **Aprobación final** de todo cambio en `src/` o lógica de seguridad; arbitraje si `fw-coder` y `fw-reviewer` no convergen |

Proveedores disponibles: **DeepSeek** y **Nvidia** (vía opencode), **Antigravity/
Gemini** (vía agy). Nvidia (`nvidia/deepseek-ai/deepseek-v4-pro`,
`nvidia/meta/llama-3.3-70b-instruct`) queda como fallback para los agentes de
opencode si DeepSeek falla. No hay credencial de Anthropic: ningún agente corre
en modelos Claude salvo Claude Code mismo.

Ningún agente que no sea Claude cierra un cambio en `src/` por su cuenta. El
veredicto de `fw-reviewer` es una recomendación; el gate final es Claude.

## 5. Pipeline para cambios no triviales en `src/`

```
fw-planner (agy)  →  fw-coder (opencode)  →  fw-reviewer (agy)  →  Claude (aprueba)  →  fw-tester (opencode)  →  fw-documenter (opencode)
```

Invocación (siempre desde la raíz del repo; matar restos con `pkill -9 -f 'opencode run'` antes de lanzar, no correr dos opencode en paralelo):
- `agy --add-dir "$PWD" --mode accept-edits --agent <fw-planner|fw-reviewer|calibrator> -p "..."`
  (`--add-dir` para leer el repo, `--mode accept-edits` para escribir; en la TUI
  interactiva alcanza con `agy` desde el repo y `/agents`)
- `opencode run --format json --agent <fw-coder|fw-tester|fw-explorer|fw-documenter> "..."`
  (`--format json` evita el cuelgue por buffering sin TTY)

Para preguntas o exploración no hace falta el pipeline. Emergencias de hardware
crítico (motor no gira, safe-state falla): resolver directo y documentar después.

Detalle del handoff en `ai/shared/PIPELINE.md`.

## 6. Conocimiento compartido entre herramientas

Las tres herramientas NO comparten memoria entre sí. El puente es un archivo:

- **Al empezar cualquier tarea**, leer en este orden:
  1. `ai/hardware_target.json`
  2. este `AGENTS.md`
  3. `ai/shared/LEARNINGS.md` (hallazgos acumulados)
- **Al terminar**, si aprendiste algo durable (una causa raíz, un gotcha del
  toolchain, un límite real de hardware, una decisión), **agregá una entrada
  fechada al final de `ai/shared/LEARNINGS.md`**. Una entrada por hallazgo, en
  castellano, con contexto suficiente para que otro agente lo entienda sin este
  chat.
- No duplicar lo que ya está en el código, en `CHANGELOG.md` o en una skill.

## 7. Skills compartidas

Viven en `.claude/skills/` y las leen las tres herramientas
(opencode vía `opencode.jsonc`, agy vía `.agents/skills.json`):

- `embedded-safety-rules` — cargar antes de tocar cualquier archivo en `src/`
- `ibt2-bts7960` — al tocar PWM / puente H / corriente
- `motor-startup-diagnostics` — antes de re-investigar cualquier falla de arranque
- `pio-workflow` — comandos de build/test, qué significa "terminado", gotchas
- `changelog-conventions` — formato y versionado de `CHANGELOG.md`

## 8. Disciplinas de trabajo (obligatorias para todo agente)

Adaptadas de la metodología Superpowers (`docs/superpowers-main`). Análisis y
plan de adopción en `ai/shared/research-superpowers.md`.

### 8.1 Evidencia antes de afirmar (verification-before-completion)

**Ley de hierro: prohibido afirmar que algo compila, pasa los tests, o está
terminado sin haber corrido el comando en este mismo turno y pegado su salida.**

Antes de cualquier afirmación de éxito o de cierre:
1. Identificá qué comando lo prueba.
2. Corré el comando completo (fresco, entero).
3. Leé la salida entera: exit code, conteo de fallos, warnings.
4. Recién entonces afirmá — **con la evidencia pegada**.

| Afirmás | Requiere (pegado) | NO alcanza |
| --- | --- | --- |
| "Compila limpio" | salida de `pio run -e nanoatmega328`: `SUCCESS`, 0 warnings, RAM% y Flash% | "debería compilar", que el editor no marque nada |
| "Tests verdes" | salida de `pio test -e native`: `N/N PASSED` | una corrida anterior, "no toqué esa parte" |
| "Bug arreglado" | test que reproduce el síntoma original: pasa | "cambié el código, asumo que anda" |
| "El subagente terminó" | `git diff` / los archivos en disco | que el subagente diga "listo" |

Prohibido: "debería andar", "seguramente", "parece correcto", "perfecto", "listo"
sin la corrida detrás. Redacción distinta no exime de la regla.

### 8.2 Recepción de revisión sin complacencia (receiving-code-review)

Al recibir feedback de `fw-reviewer` o de Claude, `fw-coder` (y cualquiera que
implemente):

- **Prohibidas** las frases de cortesía o sumisión: "tenés razón", "buen punto",
  "excelente", "gracias por" (cualquier agradecimiento), "disculpas". Se responde
  con el arreglo hecho o con una objeción técnica — nunca con performance social.
- Antes de aplicar cada observación, verificarla contra las invariantes (§2):
  - ¿Introduce asignación dinámica de RAM?
  - ¿Corre el offset de `cv`/`Config` y rompe el `static_assert` o la EEPROM ya calibrada?
  - ¿Sube el PWM del puente H por encima de 25 kHz?
  - ¿Mete un `delay()` en ruta con watchdog/motor?
  - ¿Elimina o debilita una ruta a Safe State?
- Si la observación rompe un invariante → **objeción técnica fundada** citando
  `ai/hardware_target.json` o la invariante, no implementación ciega.
- Si algo del feedback no se entiende → parar y pedir aclaración de *todo* antes
  de tocar nada (los ítems pueden estar relacionados).
- Implementar de a un ítem, verificando cada uno (§8.1).
