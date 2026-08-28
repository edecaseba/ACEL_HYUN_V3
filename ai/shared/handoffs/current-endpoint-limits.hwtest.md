# Validación en hardware real: current-endpoint-limits

Procedimiento de banco para la envolvente de corriente por endpoint (commit `4647b69`).
No se puede automatizar. Requiere la placa, el IBT-2 y el actuador reales.

> **Contexto de seguridad:** esto es firmware de maquinaria pesada. Antes de
> empezar, tener a mano el corte de alimentación del PSU de 24 V. El actuador
> puede moverse solo durante la calibración.

## Precondición

- Firmware `4647b69` (o posterior) flasheado: `pio run -e nanoatmega328 -t upload`.
- Sensor de corriente A2 calibrado (`OCAL` con el motor parado, o dejar que el
  firmware lo haga solo al bootear). Confirmar con `DBG` que `oc_isCalibrated` = 1.
- Terminal serie a 115200 baud.

## Fase 1 — Captura de `iLimMax` / `iLimMin` en calibración

### 1.1 Manual (`CAL`)

1. `CAL` → calibrar pedal (`OK` en ralentí, `OK` en máximo).
2. `DIR` / `FWD` / `REV` para fijar la dirección de aceleración.
3. Llevar el actuador al tope de ACELERACIÓN (`MOVEFWD`/`MOVEREV` + `STOP`),
   **manteniéndolo apoyado contra el tope** (el motor sigue empujando).
4. Enviar `SETMAX`.
   - **Esperado:** `mMax = XXX (iLimMax = YYY) guardado (tope ACELERACION).`
   - `YYY` debe estar en el rango **300–1022** ADC y por encima de `oc_nominal + 80`
     (ver `DBG`). Típico contra un tope real: ~800–990.
   - **Fallo A:** `iLimMax = 0` + `ADVERTENCIA: corriente no valida en SETMAX...`
     → el motor no estaba empujando el tope, o el sensor A2 lee mal. Ese extremo
     queda sin envolvente de corriente (opera solo con posición + stall global).
     Re-hacer apoyando bien el actuador.
5. Repetir para el tope de DESACELERACIÓN con `SETMIN` → `iLimMin`.
6. `SAVE`. Reiniciar la placa (o `RST`) y confirmar con `DBG` que
   `iLimMax` / `iLimMin` persisten y que `th=` (umbral) es ≈ 88 % de cada uno.

### 1.2 Automática (`ACAL`)

7. `ACAL` → calibrar pedal, luego el firmware busca los topes solo.
   - **Esperado:** en cada tope, `mMax = XXX (iLimMax = YYY) guardado (tope
     ACELERACION por overcurrent).` con `YYY` en rango válido.
8. `DBG` tras el `ACAL`: `iLimMax` / `iLimMin` distintos de 0.

### 1.3 Migración de EEPROM vieja (opcional pero recomendado)

9. Flashear `4647b69` **sin** recalibrar sobre una placa que ya tenía una config
   `v2.0.26` válida en EEPROM.
   - **Esperado:** bootea normal, `Sistema listo`, entra en `OPERATION`.
     `DBG` muestra `iLimMax = 0` y `iLimMin = 0` (bytes residuales saneados).
   - La máquina opera igual que antes (posición + stall global). **No** debe
     quedar en calibración ni marcar fault por esto.

## Fase 2 — Freno suave (Etapa 1) en OPERACIÓN

Con `iLimMax` / `iLimMin` válidos guardados y el sistema en `OPERATION`:

10. Pisar el pedal para comandar movimiento hacia el tope de ACELERACIÓN.
11. **Antes** de que el feedback llegue a `mMax`, aplicar resistencia mecánica
    al actuador (o esperar a que toque el tope si el recorrido es corto) hasta
    que la corriente filtrada supere el umbral (`th` de `DBG`).
    - **Esperado:** el PWM hacia ese extremo **se corta** (el motor deja de
      empujar), **sin** ruido de conmutación violento, **sin** que `PIN_EN` baje
      a 0 V (medir con multímetro en D8: sigue en ~5 V), **sin** mensaje de
      `CRITICAL`, **sin** `isFaulted` (confirmar con `DBG`: `faulted` = 0).
    - `DBG`: `grd=` del guard correspondiente debe ser `1` (SOFT_BRAKE).
12. Soltar el pedal / comandar movimiento hacia RALENTÍ (lado opuesto).
    - **Esperado:** el actuador **responde de inmediato** retrocediendo,
      respetando el dead-time de 150 ms (no hay shoot-through audible).
    - `DBG`: `grd=` vuelve a `0` (NORMAL).
13. Verificar con pinza amperométrica / osciloscopio que durante la maniobra el
    pico de corriente **no** llega a la zona de foldback del PSU (no hay caída de
    tensión de 24 V ni reset del MCU — `Reset cause` no debe reaparecer al
    siguiente boot).

## Fase 3 — Escalado a Safe State (Etapa 2)

14. Repetir el paso 11 (comandar hacia el tope, forzar sobrecorriente) pero
    **mantener** la demanda hacia el tope de forma sostenida **> 200 ms**
    (seguir pisando el pedal con el actuador bloqueado).
    - **Esperado a los ~200 ms:**
      - Mensaje `CRITICAL: LIMITE CORRIENTE ENDPOINT PERSISTENTE (>200ms). SafeState activado.`
      - `PIN_EN` (D8) cae a **0 V**.
      - Ambos PWM (D9/D10) en 0.
      - `DBG`: `faulted` = 1, `grd=` = `2` (FAULT).
15. Enviar `RST`.
    - **Esperado:** `Fallo reseteado. Sistema listo.` `DBG`: `faulted` = 0,
      `grd=` = `0` en ambos guards. El sistema vuelve a operar normal.

## Fase 4 — Precedencia y regresión

16. **Stall global sigue mandando:** con el actuador libre, forzar un stall duro
    en cualquier punto del recorrido (no en un endpoint) hasta corriente ≥ 950.
    - **Esperado:** `CRITICAL: STALL DETECTADO. Puente H bloqueado.` **inmediato**
      (sin esperar los 200 ms de la envolvente). `PIN_EN` a 0 V.
17. **Límite de posición sigue funcionando:** con `iLimMax = 0` (o corriente
    baja), comandar hacia `mMax`. El actuador debe detenerse al llegar a `mMax`
    por software, **sin** fault, como antes de este cambio.
18. **`checkSignalLoss()` intacto:** desconectar momentáneamente el wiper del
    potenciómetro de feedback en `OPERATION`.
    - **Esperado:** `CRITICAL: PERDIDA DE SEÑAL ...` + Safe State en < 50 ms
      (comportamiento de v2.0.25, no debe haber cambiado).

## Criterios de aprobación

- Fases 1–4 todas con el resultado "Esperado".
- Ningún reset del MCU (`Reset cause` = `POWER-ON` en todos los boots
  intencionales, nunca `BROWNOUT`/`WATCHDOG`/`EXTERNAL` espurio).
- La máquina nunca queda con el motor empujando un tope de forma sostenida.

## Si algo falla

- Freno suave que no corta / corta tarde → revisar `th` en `DBG` vs. la corriente
  real medida con pinza; el filtro `filterCurrent` se actualiza en
  `monitorStallCurrent()` (1 loop de latencia — ver `impl.md §3`).
- Fault que salta antes de 200 ms → revisar que no esté disparando el stall
  global (≥ 950); son cortes distintos.
- `iLimMax`/`iLimMin` = 0 tras calibrar apoyando bien el tope → medir A2 con
  `DBG` (`A2 raw x8`); si satura en ~990 constante, es la bandera IS del BTS7960
  (sobrecorriente interna del driver) — ver skill `ibt2-bts7960` y `PENDIENTES.md`.
