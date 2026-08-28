---
trigger: always_on
description: Reglas base de ACEL_HYUN_V3 para agentes agy/Antigravity.
---

# ACEL_HYUN_V3 — reglas base (agy)

Firmware de seguridad funcional. Arduino Nano **ATmega328P**. Controlador de
acelerador de excavadora Hyundai R250 LC7. Tratar cada cambio con criterio de
maquinaria pesada real.

**Al empezar cualquier tarea, leer:** `ai/hardware_target.json`, `AGENTS.md`,
`ai/shared/LEARNINGS.md`. **Al terminar**, agregar hallazgos durables a
`ai/shared/LEARNINGS.md`.

## Invariantes que no se rompen
- Zero Dynamic RAM post-init (sin `String`, `new`, `malloc` en runtime).
- Nunca `delay()` con watchdog activo o motor habilitado; usar `millis()`/`micros()`.
- Watchdog: `wdt_enable(WDTO_2S)` en `setup()`, `wdt_reset()` en cada `loop()`.
- Dead-time 150 ms entre cambios de dirección del puente H.
- PWM del puente H a 20 kHz, nunca > 25 kHz (límite real del BTS7960).
- EEPROM sin colisiones: `Config` (addr 0) vs sobrecorriente (`overcurrent.h`, addr 64+);
  hay `static_assert` que lo protege.
- `checkSignalLoss()` corre en cada `loop()` durante `OPERATION` — único respaldo
  ante pérdida de señal de un potenciómetro (no hay finales de carrera físicos).
- No hay ni habrá migración a Rust ni a ESP32-S3. No proponerla.

## Build y test
- `pio run -e nanoatmega328` — limpio con `-Werror`.
- `pio test -e native` — suite Unity con mocks.

## Reparto de trabajo
Este agente corre en **agy / Gemini Pro**. Los roles de agy son `fw-planner`,
`fw-reviewer` y `calibrator` (razonamiento de arquitectura, revisión y
calibración). La implementación de código, tests, búsquedas y docs las hacen
agentes de **opencode / DeepSeek**. La **aprobación final** de todo cambio en
`src/` o en lógica de seguridad la da **Claude Code**, no agy.

Responder siempre en **castellano**, directo, sin saludos.
