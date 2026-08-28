---
name: pio-workflow
description: >-
  Usar al compilar el firmware de ACEL_HYUN_V3, correr la suite de tests, leer el
  reporte de RAM/Flash, diagnosticar un fallo de build/test, o antes de afirmar
  que un cambio compila o pasa los tests. Cubre el target AVR real (nanoatmega328)
  y el entorno native con mocks.
---

# PlatformIO — build y test de ACEL_HYUN_V3

Dos entornos, definidos en `platformio.ini`:

- `nanoatmega328` — build real del firmware para el ATmega328P (toolchain AVR).
- `native` — suite de tests Unity que corre en el host, con mocks de Arduino en
  `test/mock_arduino.h` / `test/mock_arduino.cpp`.

## Ley de hierro: evidencia antes de afirmar

**Prohibido decir que algo compila, pasa los tests, o está terminado sin haber
corrido el comando en este mismo turno y pegado su salida completa** (exit code,
conteo de fallos, RAM%/Flash%). "Debería compilar", "no toqué esa parte", "el
editor no marca nada" NO son evidencia. Redacción distinta no exime de la regla.

## Secuencia obligatoria antes de dar un cambio por terminado

```bash
pio run -e nanoatmega328      # 1. build AVR
pio test -e native            # 2. tests
```

1. **`pio run -e nanoatmega328`** debe:
   - Compilar **limpio con `-Werror`**. Cualquier warning es un fallo.
   - Terminar con `SUCCESS`.
   - Reportar uso de memoria. Anotar los dos números:
     - `RAM:   [== ] xx.x% (used NNNN bytes from 2048 bytes)`
     - `Flash: [== ] xx.x% (used NNNNN bytes from 30720 bytes)`
   - El target tiene **2 KB SRAM / 30 KB Flash** útiles. Si un cambio sube la RAM
     de forma notable, justificarlo: es el recurso más escaso y el que rompe el
     firmware en runtime (stack vs heap/globals).

2. **`pio test -e native`** debe terminar con **todos los casos en verde**.
   Si agregás lógica nueva, agregá o actualizá casos en `test/` (skill
   `writing-good-tests`).

## TDD para lógica pura (AGENTS.md §8.4)

Para lógica nueva en headers puros (`endpoint_current.h`, `signal_loss.h`, la
escala de duty): escribí el **test primero** → `pio test -e native` → confirmá que
**falla por la razón esperada** (feature ausente, no un typo) → escribí la
implementación → `pio test` → verde. No aplica a registros AVR (`TCCR1A`, `OCR1A`,
`pinMode`, init de periféricos): eso se valida con `pio run -Werror` + revisión
estática + banco.

## Gotchas conocidos

- El build AVR y el `native` usan compiladores distintos. Código que compila en
  `native` puede romper en AVR (tamaño de `int`, `double` == `float` en AVR,
  falta de `<algorithm>` completo, etc.). **Siempre correr los dos.**
- La lógica pura testeable vive en headers separados (`src/signal_loss.h`,
  `src/overcurrent.h`, …) justamente para poder ejercitarla desde `native` sin
  hardware. Si movés lógica a un `.cpp` que incluye `<Arduino.h>`, se vuelve no
  testeable — evitarlo.
- `pio` puede no estar en el `PATH` de un shell no interactivo. Si `pio` no se
  encuentra, probar `~/.platformio/penv/bin/pio` o `python -m platformio`.
- Primera compilación tras limpiar `.pio/` baja toolchains: puede tardar y
  necesita red.

## Cómo verificar sin placa

- `pio run -e nanoatmega328` valida que compila y entra en memoria.
- `pio test -e native` valida la lógica.
- Validación en hardware real: procedimiento aparte que arma `fw-tester`
  (no se puede automatizar acá).
