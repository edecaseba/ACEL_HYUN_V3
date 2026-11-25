# ACEL_HYUN_V3 — Controlador de Acelerador para Excavadora Hyundai R250 LC7

Controlador electrónico de acelerador para excavadora Hyundai R250 LC7 con puente H IBT-2 (BTS7960), control PID en lazo cerrado y cumplimiento de normativas de seguridad industrial ISO 13849, ISO 7637-2 e ISO 13766.

**Versión actual: v2.0.28 (2026-09-10)** — dos fixes de falsos disparos de sobrecorriente encontrados en calibración en banco real (envolvente de endpoint manual + debounce del stall global); sin confirmar en hardware todavía. Ver `CHANGELOG.md` y `PENDIENTES.md`.

---

## Especificaciones de Hardware

| Parámetro | Valor |
|-----------|-------|
| MCU | Arduino Nano (ATmega328P) @ 16 MHz |
| Framework | Arduino 2.3.0 |
| Alimentación | 24 Vcc |
| Fuente | Módulo Step-Down XL4005 (24V → 5V) |
| Flash | 32 KB |
| SRAM | 2 KB |
| Política de memoria | Zero Dynamic RAM (solo estática post-init) |
| Driver de potencia | Módulo IBT-2 BTS7960 (Puente H, 43A) |
| PWM | 20 kHz con dead-time configurable |
| Estándar de código | MISRA C:2012 / MISRA C++:2008 |

## Pinout

| Pin | Función | Descripción |
|-----|---------|-------------|
| A0 | PotOp | Potenciómetro de operación (pedal) |
| A1 | PotFeed | Potenciómetro de retroalimentación (acelerador) |
| A2 | IS_SENSE | Sensor de corriente (detección de stall) |
| D8 | EN | Enable del IBT-2 (R_EN + L_EN) |
| D9 | L_PWM | PWM de retroceso |
| D10 | R_PWM | PWM de avance |

## Arquitectura del Sistema

```
┌──────────┐    ┌──────────────┐    ┌───────────┐    ┌──────────┐
│ Pedal    │───►│ Filtro EMA   │───►│ PID      │───►│ IBT-2   │──► Motor
│ (ADC)    │    │ Anti-aliasing│    │ Controller│    │ (PWM)    │
└──────────┘    └──────────────┘    └───────────┘    └──────────┘
                       ▲                                  │
                       │                                  ▼
                       │                           ┌──────────┐
                       └───────────────────────────┤ Feedback │
                                                   │ (ADC)    │
                                                   └──────────┘
```

- **Filtro EMA**: Suavizado de lecturas analógicas para cumplir ISO 7637-2 (transitorios automotrices)
- **PID**: Control discreto con anti-windup, límite de slew rate y reset por fricción
- **IBT-2 (BTS7960)**: Dead-time obligatorio de 150 ms entre cambios de dirección (anti shoot-through)
- **Safe State**: Ante pérdida de señal o sobrecorriente, EN → LOW, motor detenido

**Calibración interactiva**: Los comandos de calibrado (`OK`, `SAVE`, `DIR`, `MOVEFWD`, `MOVEREV`, `SETMAX`, `SETMIN`, `FWD`, `REV`, `STOP`) son insensibles a mayúsculas/minúsculas. En modo calibrado el firmware procesa comandos tras 5 ms de inactividad sin requerir Enter. Durante cada paso se muestra el valor del sensor correspondiente (pedal o feedback).

## Estructura del Proyecto

```
ACEL_HYUN_V3/
├── src/
│   ├── main.cpp              # Lógica principal con PID integral
│   ├── overcurrent.cpp       # Detección overcurrent con auto-calibrado
│   ├── overcurrent.h
│   ├── pid_controller.h      # Controlador PID discreto
│   └── motor_types.h         # Tipos compartidos (enum ActuatorDirection)
├── test/
│   ├── test_pid.cpp          # Tests unitarios PID (Unity)
│   ├── test_overcurrent.cpp  # Tests unitarios overcurrent (Unity)
│   ├── test_main.cpp         # Tests unitarios de la maquina de estados (Unity)
│   ├── test_runner.cpp       # Runner de tests
│   ├── mock_arduino.h/.cpp   # Mocks de Arduino/EEPROM para el entorno native
│   └── TEST_PROCEDURE.md     # Procedimiento de prueba en hardware
├── ai/hardware_target.json   # Fuente de verdad de hardware (pines, memoria, reglas)
├── .claude/agents/           # Subagentes Claude Code (planner/coder/reviewer/tester/...)
├── .claude/skills/           # Conocimiento persistente (MISRA/ISO, IBT-2, diagnostico arranque)
├── CLAUDE.md                 # Instrucciones del proyecto para Claude Code
├── platformio.ini            # Build configuration
├── gitea-init.sh             # Script de inicialización Gitea
├── CHANGELOG.md              # Historial de versiones
├── CALIBRACION_GUIA.md       # Guía paso a paso de calibración (manual y ACAL)
└── README.md                 # Este archivo
```

## Seguridad Funcional

> ⚠️ **El actuador no tiene finales de carrera físicos.** El límite de posición es 100% software: rango calibrado del potenciómetro de feedback + detección de stall por sobrecorriente contra el tope mecánico real. Ver `checkSignalLoss()` / `src/signal_loss.h`.

- ✅ **ISO 13849**: Safe State ante fallos críticos (pérdida de sensor, timeout, sobrecorriente)
- ✅ **ISO 7637-2**: Filtrado digital (EMA) para transitorios automotrices de 24 Vcc
- ✅ **ISO 13766**: PWM a 20 kHz minimizando EMI, cambios de dirección con rampa y dead-time
- ✅ **Boot Security**: Pines de potencia configurados antes de activar enable
- ✅ **Zero Dynamic RAM**: Sin fragmentación de memoria en runtime

## Novedades v2.0.28 (2026-09-10)

### Fix crítico: dos falsos disparos de sobrecorriente en calibración en banco real
Encontrado calibrando en la máquina real (R250 LC7): (1) `SETMAX`/`SETMIN` manual grababan `iLimMax`/`iLimMin` sin garantía de estar contra el tope real, dejando la envolvente de endpoint (v2.0.27) con un umbral por debajo de la corriente normal de operación — ahora la captura manual queda desactivada (`iLim*=0`), solo `ACAL` la calibra porque su captura sí está atada a un stall real. (2) El detector de stall global (`oc_checkOverCurrent()`) disparaba con una sola muestra ADC cruda sin debounce; con corriente real medida en banco (0.7A reposo / ~2A contra el tope), se agregó persistencia de 30ms antes de escalar a Safe State. Detalle completo en `CHANGELOG.md`. **Sin confirmar en hardware todavía** — ver `PENDIENTES.md`.

## Novedades v2.0.27 (2026-08-28)

### Envolvente de corriente por endpoint (tope de seguridad secundario)
`SETMAX` / `SETMIN` (y `ACAL`) ahora también registran el sensor de corriente del IBT contra el tope mecánico (`cfg.iLimMax` / `cfg.iLimMin`). Durante `OPERATION`, al ir hacia un extremo, si la corriente filtrada supera el **88 %** de ese valor: el firmware corta el PWM hacia ese extremo manteniendo el puente H habilitado y **sin** entrar en fault (Etapa 1, freno suave); si la sobrecorriente persiste **más de 200 ms**, escala a Safe State (`RST` para rearmar). Precedencia: stall global (≥ 950 ADC, corte instantáneo) → envolvente de corriente → límites de posición `mMin`/`mMax`. **`mMin`/`mMax` nunca se reescriben** — la corriente es un respaldo, no un reemplazo del límite del potenciómetro de feedback. Lógica pura en `src/endpoint_current.h` (15 tests). Si el sensor no da una lectura plausible al calibrar, ese extremo opera sin envolvente (fallback = comportamiento previo). El comando `DBG` reporta `iLimMax`/`iLimMin`, el umbral y el estado de cada guarda. **Sin validar en hardware real** — procedimiento de banco en `ai/shared/handoffs/current-endpoint-limits.hwtest.md`.

Primer cambio implementado por el pipeline multi-herramienta de agentes (plan e implementación por agy/Gemini 3 Pro, revisión y verificación por Claude Code). Ver `AGENTS.md` y `ai/shared/PIPELINE.md`.

## Novedades v2.0.26 (2026-08-27)

### Fix crítico: overflow de 16 bits en `pwmWriteMotor()`
La escala duty→OCR (`val * 799 / 255`) se hacía en `unsigned int` de 16 bits: para `val=180` (~70% duty) desbordaba y el `OCR` real quedaba en ~6% duty — el motor no tenía autoridad para arrancar. Regresión de v2.0.24 (al pasar de `analogWrite()` a `pwmWriteMotor()`). Corregido con aritmética 32 bits (`scaleDutyToTop()`), 3 tests nuevos. Se agregó el comando serie `DBG` (diagnóstico de bring-up, temporal). Ver `CHANGELOG.md` y `PENDIENTES.md`.

**Bring-up en hardware real sin cerrar**: con el fix el PWM llega bien al puente H, pero el actuador exige la corriente de límite del BTS7960 (~43A) para moverse y hace foldear al PSU de 24V, lo que resetea el Nano (alimentado por un LM2596 del mismo PSU). Se sospecha problema mecánico del actuador. Detalle y plan en `PENDIENTES.md`.

### Novedades v2.0.25 (2026-08-17)

### Fix de seguridad: detección de pérdida de señal
El actuador **no tiene finales de carrera físicos**. El único límite de posición es el rango calibrado del potenciómetro de feedback más el stall por sobrecorriente contra el tope mecánico real. `checkSignalLoss()` (`src/signal_loss.h`) dispara Safe State si la lectura de pedal o feedback queda fuera del rango calibrado por más de 50ms — antes esto estaba documentado como requisito de seguridad pero no implementado. Ver `CHANGELOG.md` y `CALIBRACION_GUIA.md` sección 10.

### v2.0.24 — Fix crítico: reset del micro al arrancar el motor
Ver `CHANGELOG.md` para el detalle completo. En resumen: el PWM del puente H se había subido por error a 62.5kHz (el IBT-2/BTS7960 admite máximo 25kHz), había un bug de modo en el Timer1 (OCR1A hacía de TOP y de duty al mismo tiempo) y una colisión de direcciones EEPROM entre la config general y la calibración de sobrecorriente. Los tres se corrigieron, más un soft-start no bloqueante y diagnóstico de causa de reset (`MCUSR`) por Serial.

### v2.0.23 — Auto-calibración completa (ACAL)
Comando `ACAL`: calibra el pedal igual que `CAL` pero busca los topes mecánicos del actuador sola, usando detección de sobrecorriente. Ver `CALIBRACION_GUIA.md` sección 4 para el procedimiento completo.

### v2.0.21 — Auto-tuning PID robusto para actuadores lentos
- Timeout extendido **30s → 90s** (permite completar 6 ciclos en actuadores lentos)
- PWM tuning **140 → 180** (más torque para vencer fricción estática)
- Histeresis relay **±5 → ±3** (conmutación más rápida, oscilación más limpia)
- Setpoint adaptativo: usa centro real del rango calibrado (mMin+mMax)/2, no 50% fijo

## Comandos Serie

| Comando | Descripción |
|---------|-------------|
| `CAL` | Iniciar calibración manual interactiva (6 pasos) |
| `ACAL` | Auto-calibración: pedal manual + topes del actuador automáticos por overcurrent |
| `OK` | Confirmar posición actual en calibración |
| `FWD` / `REV` / `STOP` | Probar dirección motor (paso 3/6 de `CAL`) |
| `DIR FWD ACEL` / `DIR REV ACEL` | Configurar dirección de aceleración |
| `MOVEFWD` / `MOVEREV` | Mover a tope de aceleración/desaceleración |
| `SETMAXVAL <adc>` | Ajusta solo `mMax` por valor (ej. `SETMAXVAL 275`) sin recalibrar. Solo en `OPERATION` con el actuador detenido, **requiere Enter**, máx. 150 cuentas por ajuste, no invierte la orientación del pote |
| `SETMAX` / `SETMIN` | Guardar límite de feedback (`mMax`/`mMin`). No calibra envolvente de corriente — eso solo lo hace `ACAL` |
| `SAVE` | Guardar calibración en EEPROM |
| `TUNE` | Auto-tuning PID por relay (Åström-Hägglund) |
| `SAVEPID` | Guardar PID de `TUNE` sin validar |
| `RST` | Resetear fault (overcurrent/stall) |
| `OCAL` | Recalibrar sensor de corriente (A2) |

Guía completa paso a paso: `CALIBRACION_GUIA.md`.

## Requisitos de Desarrollo

- **IDE**: VS Code + PlatformIO
- **Toolchain**: AVR GCC (PlatformIO)
- **Lenguaje**: C++17 / C++20
- **Tests**: Unity Test Framework + ArduinoFake

## Build y Test

```bash
# Compilar
pio run -e nanoatmega328

# Tests unitarios (46/46 PASS)
pio test -e native

# Subir a Arduino Nano
pio run -e nanoatmega328 -t upload
```

## Métricas v2.0.28

- **RAM**: 30.5% (625/2048 bytes)
- **Flash**: 69.3% (21298/30720 bytes) — incluye el comando `DBG` (temporal), la envolvente de corriente y el debounce del stall global
- **Tests**: 68/68 PASS (+4 del debounce de `oc_checkOverCurrent()`)

## Horas de Desarrollo

| Fase | Horas Estimadas |
|------|-----------------|
| Arquitectura y diseño (HW/SW) | 12 h |
| PID discreto + anti-windup + dead-time | 16 h |
| Filtro EMA + ISO 7637-2 compliance | 8 h |
| Calibración interactiva (6 pasos) | 20 h |
| Auto-tuning PID (relay + limit cycle) | 24 h |
| Overcurrent detection + auto-calibración | 12 h |
| Safe State + Watchdog + ISO 13849 | 10 h |
| Tests Unity (30 tests) + CI | 14 h |
| Documentación (README, CHANGELOG, guías) | 8 h |
| Debugging hardware + validación | 18 h |
| **TOTAL** | **~148 horas** |

## Licencia

Uso interno — maquinaria industrial pesada.
