# ACEL_HYUN_V3

Controlador de acelerador para excavadora Hyundai R250 LC7: lee un pedal (potenciometro), lo mapea contra un feedback de posicion del actuador, y mueve un motor DC via puente H (IBT-2/BTS7960) con control PID. Firmware de seguridad funcional para maquinaria pesada real — tratar cada cambio con ese criterio.

## Idioma y tono
Responder siempre en **castellano**, directo, sin saludos ni frases de cortesia innecesarias.

## Hardware — unico y definitivo
**Arduino Nano — ATmega328P**, framework Arduino/PlatformIO. Detalle completo (pines, memoria, reglas de codificacion) en `ai/hardware_target.json` — es la unica fuente de verdad, no crear copias.

Pines clave: `PIN_POT_OP` A0, `PIN_POT_FEED` A1, `PIN_IS_SENSE` A2, `PIN_EN` D8, `PIN_L_PWM` D9 (OC1A), `PIN_R_PWM` D10 (OC1B).

**El actuador NO tiene finales de carrera fisicos.** El unico limite de posicion es software: el rango calibrado del potenciometro de feedback (`cfg.mMin`/`cfg.mMax`) mas la deteccion de stall por sobrecorriente contra el tope mecanico real. Los potenciometros (pedal y feedback) son divisores resistivos simples sin pull-up/pull-down: un cable cortado o wiper desconectado puede flotar a cualquier valor ADC, no a un riel conocido. Por eso `checkSignalLoss()` en `main.cpp` (logica pura en `src/signal_loss.h`) dispara Safe State si una lectura queda fuera del rango calibrado — es la unica defensa que existe, tenerlo presente en cualquier cambio a la logica de posicion/calibracion.

**No hay ni habra migracion a Rust ni a ESP32-S3 (ni a ningun otro MCU).** Decision explicita del usuario: no es seguro migrar el control de un motor de maquinaria pesada real a un ecosistema/toolchain menos maduro en microcontroladores de esta clase. La placa ya esta fabricada con el ATmega328P. No proponer ni planificar ese tipo de migracion salvo que el usuario lo pida explicitamente de nuevo.

## Invariantes que no se rompen nunca
- Zero Dynamic RAM post-init (sin `String`, `new`, `malloc` en runtime)
- Nunca `delay()` en una ruta que corra con el watchdog activo o el motor habilitado — usar `millis()`/`micros()`
- Watchdog: `wdt_enable(WDTO_2S)` en `setup()`, `wdt_reset()` en cada `loop()`
- Dead-time de 150ms entre cambios de direccion del puente H
- PWM del puente H a 20kHz, nunca por encima de 25kHz (limite real del BTS7960 — ver skill `ibt2-bts7960`, incidente documentado en `motor-startup-diagnostics`)
- Direcciones EEPROM sin colisionar: `Config` (main.cpp, addr 0) vs calibracion de sobrecorriente (`overcurrent.h`, addr 64+) — hay un `static_assert` que lo protege, no correrlo por decoracion
- `checkSignalLoss()` debe seguir corriendo en cada `loop()` durante `OPERATION` — es el unico respaldo ante perdida de señal de un potenciometro, no hay finales de carrera fisicos

## Build y test
- `pio run -e nanoatmega328` — build real del firmware (AVR), debe compilar limpio con `-Werror`
- `pio test -e native` — suite Unity con mocks (`test/mock_arduino.*`), correr siempre antes de dar un cambio por terminado

## Skills (cargar segun corresponda, no todas de una)
- `embedded-safety-rules` — MISRA/ISO/memoria/Safe State, cargar antes de tocar cualquier archivo en `src/`
- `ibt2-bts7960` — specs del driver de motor, cargar al tocar PWM/puente H/corriente
- `motor-startup-diagnostics` — causas raiz ya investigadas de fallas de arranque (reset del micro, PWM sin autoridad, EEPROM corrupta) — revisar ANTES de re-investigar un sintoma de arranque desde cero
- `pio-workflow` — comandos de build/test, reporte RAM/Flash, que significa "terminado", TDD para logica pura
- `changelog-conventions` — formato y versionado de `CHANGELOG.md`
- `writing-good-tests` — al escribir/modificar tests en `test/` (nombrar el break, literales, mutation check)

Las skills viven en `.claude/skills/` y las comparten las tres herramientas (opencode via `opencode.jsonc`, agy via `.agents/skills.json`).

## Pipeline de agentes — multi-herramienta
**Triage antes de tocar codigo** (`AGENTS.md §5`): **Spike** (pregunta de factibilidad, sin codigo) / **Bounded** (cambio de 1 archivo sobre flujo existente → diseño corto en chat + aprobacion, sin `fw-planner`) / **Architectural** (maquina de estados, potencia, pines, Safe State, EEPROM → pipeline completo).

Pipeline Architectural: `fw-planner` → `fw-coder` → `fw-reviewer` → **Claude aprueba** → `fw-tester` → `fw-documenter` → cierre (`finishing-a-development-branch`: suite entera + menu de integracion, no asumir merge). Handoff/ledger/seleccion de modelo/fix-loop de 5 rondas en `ai/shared/PIPELINE.md`. Disciplinas transversales en `AGENTS.md §8` (evidencia antes de afirmar, recepcion sin complacencia, rulings not stalls, TDD para logica pura).

Los agentes estan repartidos entre tres herramientas para bajar el gasto de tokens de Claude (contrato completo en `AGENTS.md`, protocolo de handoff en `ai/shared/PIPELINE.md`):
- **agy / Antigravity (Gemini 3 Pro)**: `fw-planner`, `fw-reviewer`, `calibrator`. Defs en `.agents/agents/*/agent.md`. Invocar: `agy --add-dir "$PWD" --mode accept-edits --agent <nombre> -p "..."`.
- **opencode**: `fw-coder`, `fw-tester`, `fw-explorer`, `fw-documenter` en DeepSeek v4 (Nvidia `nvidia/deepseek-ai/deepseek-v4-pro` como fallback). Defs en `.opencode/agent/*.md`. Invocar: `opencode run --format json --agent <nombre> "..."`. Matar restos (`pkill -9 -f 'opencode run'`) antes de cada run; no correr dos en paralelo.
- **Claude Code**: aprobacion final de todo cambio en `src/` o lógica de seguridad; arbitraje si `fw-coder` y `fw-reviewer` no convergen. El veredicto de `fw-reviewer` (Gemini) es recomendacion, no veto.

Sin credencial de Anthropic en las herramientas externas: ningun agente corre en modelos Claude salvo Claude Code.

Los `.claude/agents/*.md` originales (Sonnet/Opus) siguen existiendo como fallback: si una herramienta externa no esta disponible, Claude corre ese rol directamente.

Conocimiento compartido entre herramientas: `ai/shared/LEARNINGS.md` (append-only, lo leen y escriben todos). Ninguna de las tres comparte memoria con las otras.

Excepcion: emergencias de hardware critico (motor no gira, safe-state falla) se resuelven directo y se documentan despues.

## Historial
Antes se migro de `opencode` a subagentes nativos de Claude Code. Desde 2026-08-28 el pipeline es multi-herramienta de nuevo (opencode/DeepSeek + agy/Gemini + Claude) — decision del usuario para reducir el consumo de tokens de Claude, con Claude como gate final. `CHANGELOG.md` tiene el historial tecnico version a version.
