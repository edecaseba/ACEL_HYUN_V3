# Plan: current-endpoint-limits

## 1. Topología del cambio

### 1.1 Archivos involucrados
- `src/endpoint_current.h` (nuevo): módulo puro y desacoplado (estilo `signal_loss.h` y `pid_controller.h`) con la matemática de umbrales, validaciones y máquina de estados de trip escalonado. Permite cobertura unitaria 100% en entorno `native` sin mocks de hardware.
- `src/main.cpp`:
  - `struct Config` (líneas 92-102): adición de campos `iLimMax` e `iLimMin` (`int16_t`).
  - `static_assert` (línea 108): verificación compile-time de tamaño contra `EE_NOMINAL_ADDR`.
  - `detener()` (línea 213): reset de variables de freno suave (`softBrakeActive`, `softBrakeStartMs`).
  - `safeState()` (línea 232): corte total de potencia ante falla crítica persistente o stall global.
  - `tickAutoCalibracion()` (líneas 504, 531): registro de `iLimMax` e `iLimMin` al detectar tope mecánico.
  - `procesarComandoCal()` (líneas 724, 743): captura y validación de `iLimMax` en `SETMAX` y `iLimMin` en `SETMIN`.
  - `tickOperation()` (línea 1044): evaluación de la envolvente de corriente direccional antes y durante la aplicación de PWM.
  - `resetFault()` (línea 1143): limpieza de estados de freno suave y fault.
  - `procesarComando()` (línea 1188): extensión del comando `DBG` y adición del comando `STATUS` para reportar los límites y estados de la envolvente.
  - `setup()` (línea 1340): inicialización por defecto de `iLimMax = 0` y `iLimMin = 0` ante EEPROM no inicializada.
- `test/test_endpoint_limits.cpp` (nuevo) y `test/test_main.cpp`: suite de pruebas unitarias para validación de algoritmos, máquina de estados y persistencia.

### 1.2 Mapeo de Pines y Hardware
- `PIN_IS_SENSE` (`A2`): Canal analógico del sensor de corriente IS del BTS7960 (IBT-2). Sin cambios de conexionado físico.
- `PIN_EN` (`D8`), `PIN_L_PWM` (`D9`), `PIN_R_PWM` (`D10`): Salidas de potencia del puente H.

---

## 2. Estructura de datos y EEPROM

### 2.1 Definición de `struct Config`
```cpp
struct Config {
    int16_t pMin;       // 2 bytes (offset 0)
    int16_t pMax;       // 2 bytes (offset 2)
    int16_t mMin;       // 2 bytes (offset 4)
    int16_t mMax;       // 2 bytes (offset 6)
    bool    accelIsFwd; // 1 byte  (offset 8)
    float   kp;         // 4 bytes (offset 9 en AVR)
    float   ki;         // 4 bytes (offset 13 en AVR)
    float   kd;         // 4 bytes (offset 17 en AVR)
    int16_t iLimMax;    // 2 bytes (offset 21 en AVR) -> NUEVO
    int16_t iLimMin;    // 2 bytes (offset 23 en AVR) -> NUEVO
    int16_t cv;         // 2 bytes (offset 25 en AVR)
};
```

### 2.2 Impacto en `sizeof(Config)` y `static_assert`
- **Antes**: 23 bytes (AVR 8-bit, sin padding) / 28 bytes (x86 con alineación a 4 bytes para floats).
- **Después**: 27 bytes (AVR 8-bit) / 32 bytes (x86 native).
- **Límite EEPROM**: `EE_NOMINAL_ADDR = 64` (definido en `src/overcurrent.h`).
- **Margen de seguridad**: $64 - 27 = 37$ bytes libres en AVR (57.8% de reserva).
- **Protección**:
  ```cpp
  static_assert(sizeof(Config) <= EE_NOMINAL_ADDR,
      "Config pisa la region EEPROM de calibracion de sobrecorriente: subir EE_NOMINAL_ADDR en overcurrent.h");
  ```

### 2.3 Migración y Compatibilidad hacia atrás
- Valor centinela de "no calibrado": `iLimMax <= 0` o `iLimMin <= 0`.
- Si se bootea una placa con EEPROM previa que ya tenía `cfg.cv == MAGIC_NUMBER`:
  - Los 4 bytes nuevos contendrán datos residuales o `0xFFFF` (-1).
  - En `setup()`, tras `eepromGetSafe(0, cfg)`, se sanitizan los valores: si `cfg.iLimMax <= 0 || cfg.iLimMax > 1023`, se fuerzan a `0`. Lo mismo para `cfg.iLimMin`.
  - **Fallback automático**: Si `iLim* == 0`, la envolvente de corriente por endpoint permanece deshabilitada. El sistema opera exactamente como hoy (límites primarios por posición `mMin`/`mMax`, protección global `oc_checkOverCurrent()` y `monitorStallCurrent()` a 950 ADC). No se interrumpe la operación de campo de equipos ya calibrados.
  - Al ejecutar una nueva calibración interactiva (`CAL`) o automática (`ACAL`), `iLimMax` e `iLimMin` se registran y se persisten en EEPROM junto con `cfg.cv = MAGIC_NUMBER`.

---

## 3. Lógica de trip escalonada

### 3.1 Caracterización del Sensor de Corriente (Pin A2 / BTS7960)
- El sensor IS del BTS7960 entrega ~23 µA/A. Con $R_1 = 1\text{ k}\Omega$ y filtro $C_5 = 100\text{ nF}$, la ganancia es ~23 mV/A.
- A2 presenta comportamiento fuertemente no lineal cerca del límite interno del driver (~43 A), saturando entre 988 y 1000 ADC (evidenciado en changelog v2.0.26).
- Corriente nominal de reposo: ~150-200 ADC.
- Corriente típica de régimen dinámico en vacío/carga moderada: ~350-650 ADC.
- Corriente de stall mecánico contra tope: ~800-990 ADC.

### 3.2 Umbral de Trip Propuesto
- **Factor de Trip**: **88%** (`FACTOR_TRIP_ENDPOINT = 88 / 100`).
  $$\text{UmbralTrip} = \left\lfloor \frac{\text{iLimStored} \times 88}{100} \right\rfloor$$
- **Justificación**:
  1. Para un stall saturado ($I_{stall} \approx 980$ ADC), $\text{UmbralTrip} = 862$ ADC.
  2. Para un stall a carga media ($I_{stall} \approx 850$ ADC), $\text{UmbralTrip} = 748$ ADC.
  3. Deja ~12% de margen por debajo del stall real, lo que garantiza corte antes de forzar el convertidor DC-DC o inducir caídas de tensión (foldback del PSU de 24 V), situándose holgadamente por encima de la corriente de régimen normal (~500 ADC) una vez superada la rampa de arranque (`aplicarRampa()`).
- **Histéresis de Recuperación**: 50 cuentas ADC. Para desbloquear el freno suave en la misma dirección, la corriente debe caer por debajo de $\text{UmbralTrip} - 50$.

### 3.3 Filtrado y Latencia
- Se reutiliza `filterCurrent` (EMA $\alpha = 0.85$ en `main.cpp`).
- A $\alpha = 0.85$, el tiempo de asentamiento al 95% ante un escalón de corriente es de solo 2 muestras (~10 a 20 ms a frecuencia de loop típica).
- Elimina ruidos de conmutación PWM (20 kHz) sin demorar la respuesta de seguridad frente a topes mecánicos.

### 3.4 Máquina de Estados Escalonada (Staged Response)

```
                       [Operación Normal]
                               │
            Corriente >= UmbralTrip en dirección al tope
                               │
                               ▼
                   ┌───────────────────────┐
                   │ ETAPA 1: Freno Suave  │◄─────────────────────────┐
                   │ - Cortar PWM a 0      │                          │
                   │ - Mantener EN=HIGH    │                          │
                   │ - isFaulted = false   │                          │
                   │ - Iniciar timer 200ms │                          │
                   └───────────┬───────────┘                          │
                               │                                      │
            ┌──────────────────┴──────────────────┐                   │
            │                                     │                   │
  Error PID invierte signo             Corriente persiste > 200ms     │ Corriente baja
 (Operador pide retroceder)                       │                   │ y comando insiste
            │                                     │                   │ (< 200 ms)
            ▼                                     ▼                   │
┌───────────────────────┐             ┌───────────────────────┐       │
│ Retroceso Inmediato   │             │ ETAPA 2: Safe State   │       │
│ - Aplica dead-time    │             │ - Cortar PWM a 0      │       │
│ - Mueve lado opuesto  │             │ - EN = LOW (alta Z)   │───────┘
└───────────────────────┘             │ - isFaulted = true    │
                                      │ - Requiere comando RST│
                                      └───────────────────────┘
```

1. **Etapa 1 — Freno Suave (Soft Brake)**:
   - **Condición**: Movimiento solicitado en dirección al endpoint $E$ (`FORWARD` hacia `mMax` o `REVERSE` hacia `mMin`) y `filterCurrent.filteredValue >= UmbralTrip(E)`.
   - **Acción**:
     - Se anula el PWM del canal activo (`pwmWriteMotor(pin, 0)`), `rampedVel = 0`.
     - `PIN_EN` se mantiene en `HIGH`.
     - `sysState.isFaulted` permanece en `false`.
     - Se registra la marca de tiempo de inicio: `softBrakeStartMs = millis()`.
   - **Escape y Maniobrabilidad**: Si el pedal del operador se mueve en sentido contrario (error de PID cambia de signo pidiendo alejarse del tope), el motor es comandado inmediatamente en la dirección opuesta, sujeto al `DEAD_TIME_MS = 150` estándar para evitar shoot-through.

2. **Etapa 2 — Falla Crítica (Hard Safe-State)**:
   - **Condición**: La demanda de movimiento hacia el endpoint bloqueado y la sobrecorriente se sostienen por más de 200 ms continuos (`millis() - softBrakeStartMs >= 200`).
   - **Acción**:
     - Ejecución de `safeState()`: PWM a 0, `digitalWrite(PIN_EN, LOW)` (driver en alta impedancia), `sysState.isFaulted = true`.
     - Emisión de mensaje serie: `CRITICAL: LIMITE CORRIENTE ENDPOINT PERSISTENTE (>200ms). SafeState activado.`
     - Enclavamiento: Requiere comando `RST` para rearmar el sistema.

### 3.5 Precedencia y Composición con `overcurrent.h`
No se duplica código ni se crean conflictos de competencia:
1. **Prioridad 0 (Falla Catastrófica Global)**: `oc_checkOverCurrent()` y `monitorStallCurrent()` evalúan `raw >= 950` / `OC_MIN_THRESHOLD = 950`. Disparan `safeState()` instantáneo sin retardo en cualquier parte del recorrido.
2. **Prioridad 1 (Envolvente de Endpoint)**: Evalúa si el avance direccional supera `UmbralTrip` (750-880 ADC). Aplica Etapa 1 (freno suave direccional) y escala a Etapa 2 tras 200 ms.
3. **Prioridad 2 (Límites Primarios de Posición)**: $rFe \ge cfg.mMax$ o $rFe \le cfg.mMin$ detienen el motor por software sin fault.

---

## 4. Validación en SETMAX / SETMIN

Durante la calibración manual (`SETMAX`, `SETMIN`) y automática (`ACAL` en estados `AUTO_MOVE_TO_MAX`, `AUTO_MOVE_TO_MIN`):

### 4.1 Criterios de Aceptación de Lectura
Al emitir `SETMAX` o `SETMIN`, el actuador debe estar apoyado mecánicamente bajo carga (`VEL_TEST = 180`):
1. **Rechazo por corriente de reposo / motor no empujando**: Si `curSense < 300` o `curSense <= oc_getNominal() + 80`:
   - Se rechaza el valor de corriente para el endpoint (`iLim = 0`).
   - Mensaje: `ADVERTENCIA: Corriente baja en SETMAX/MIN (< 300 ADC). Limite de corriente desactivado para este extremo.`
   - Se guarda la posición `mMax`/`mMin`, pero el límite secundario de corriente de ese extremo queda en fallback (0).
2. **Rechazo por saturación espuria de riel**: Si `curSense >= 1023`:
   - Se rechaza por sospecha de pin A2 en corto a VCC (`iLim = 0`).
   - Mensaje: `ERROR: Corriente saturada (1023 ADC). Verifique pin A2.`
3. **Aceptación de Stall Válido**: $300 \le \text{curSense} \le 1022$:
   - Se asigna `cfg.iLimMax = curSense` (o `cfg.iLimMin = curSense`).
   - Mensaje: `mMax = 1015 (iLimMax = 960) guardado.`

### 4.2 Validación en `SAVE` / `AUTO_SAVE`
En `comandoSAVE()` y `CalState::AUTO_SAVE`, se valida:
- Consistencia básica de recorrido de posición (`abs(mMax - mMin) >= 50`).
- Si ambos `iLimMax` e `iLimMin` son válidos (> 0), se emite confirmación de protección dual (posición + corriente). Si alguno es 0, se notifica que dicho extremo operará solo con tope de posición.

---

## 5. Safe-States explícitos

| Escenario de Falla | Comportamiento del Firmware | Estado Final de Potencia |
| :--- | :--- | :--- |
| **Pico de inrush durante arranque normal** | `filterCurrent` promedia el transitorio; `aplicarRampa()` suaviza el escalón. Si supera el umbral, entra en Etapa 1 por 1 ciclo y recupera antes de 200 ms. | Operativo, `EN=HIGH`, PWM modulado. |
| **Tope mecánico alcanzado antes de mMax/mMin (desajuste mecánico)** | Corriente sube a stall $\rightarrow$ Etapa 1 frena inmediatamente el avance hacia ese tope $\rightarrow$ si el operador insiste $>200$ ms, salta a Etapa 2 (`safeState()`). | `PWM=0`, `EN=LOW`, `isFaulted=true`. |
| **Operador retrocede durante Etapa 1** | El error del PID cambia de signo $\rightarrow$ freno suave se desactiva $\rightarrow$ se ejecuta dead-time de 150 ms $\rightarrow$ motor retrocede alejándose del tope. | Operativo, `EN=HIGH`, PWM hacia lado seguro. |
| **Sensor de corriente A2 desconectado (flota a 0)** | Lectura $< 300$ ADC. La envolvente no dispara falsos cortes. Los topes primarios `mMin`/`mMax` y `checkSignalLoss()` protegen el sistema. | Operativo bajo límites de posición. |
| **Sensor de corriente A2 en corto a 5V (lee 1023)** | Disparo inmediato de `oc_checkOverCurrent()` / `monitorStallCurrent()` en $< 5$ ms. | `PWM=0`, `EN=LOW`, `isFaulted=true`. |
| **Pérdida de señal de feedback (A1 desconectado)** | `checkSignalLoss()` detecta valor fuera de rango y dispara `safeState()` en 50 ms incondicionalmente. | `PWM=0`, `EN=LOW`, `isFaulted=true`. |
| **Aborto de calibración a mitad de proceso** | `cfg.cv` no se escribe con `MAGIC_NUMBER`. Al reiniciar o salir a `OPERATION`, el firmware fuerza estado no calibrado y motor detenido. | `PWM=0`, `EN=HIGH` en espera de calibración. |

---

## 6. Invariantes en juego y preservación

1. **Zero Dynamic RAM post-init**: No se utiliza `String`, `malloc`, `new` ni contenedores dinámicos. Toda variable es estática o escalar en stack.
2. **Dead-time de 150 ms**: El freno suave no elude el dead-time. Al conmutar de `FORWARD` a `REVERSE` tras un bloqueo de corriente, `mover()` impone `DEAD_TIME_MS = 150` via `deadTimeActive` y `deadTimeUntil`.
3. **Watchdog**: `wdt_reset()` se invoca al inicio de `loop()` y en cada ciclo de calibración. Ninguna espera de corriente es bloqueante (se usa temporización por `millis()`).
4. **Frecuencia PWM a 20 kHz**: Configuración de Timer1 (`ICR1 = 799`, modo 14) inalterada.
5. **No colisión en EEPROM**: `sizeof(Config)` es de 27 bytes, validado compile-time contra `EE_NOMINAL_ADDR = 64` mediante `static_assert`.
6. **Integridad de `checkSignalLoss()`**: Corre al principio de `loop()` antes de cualquier toma de decisión motora.
7. **Inmutabilidad de `mMin`/`mMax`**: El límite de corriente actúa como barrera de torque secundaria; jamás reescribe ni desplaza `cfg.mMin` ni `cfg.mMax`.

---

## 7. Impacto en RAM y Flash

### 7.1 Memoria RAM (SRAM: 2048 Bytes disponibles)
- Campos en `Config`: +4 bytes (`iLimMax`, `iLimMin`).
- Variables de control en `main.cpp`:
  - `softBrakeStartMs` (`uint32_t`): 4 bytes.
  - `softBrakeActive` (`bool`): 1 byte.
  - `softBrakeBlockedDir` (`ActuatorDirection`): 1 byte.
- **Total RAM adicional**: **10 bytes** (~0.48% de la SRAM total).
- **RAM total proyectada**: ~603 / 2048 bytes (29.4% de ocupación).

### 7.2 Memoria Flash (30720 Bytes disponibles)
- Funciones puras en `endpoint_current.h`: ~110 bytes.
- Lógica de integración en `tickOperation()`, `SETMAX`/`SETMIN` y `tickAutoCalibracion()`: ~130 bytes.
- Strings en Flash (`F()`) para mensajes de error y extensión de `DBG`/`STATUS`: ~90 bytes.
- **Total Flash adicional**: **~330 bytes** (~1.07% de la Flash útil).
- **Flash total proyectada**: ~19.9 KB / 30.7 KB (64.8% de ocupación).

---

## 8. Plan de Test (Suite Unity en entorno `native`)

Nuevos casos de prueba en `test/test_endpoint_limits.cpp` y extensiones en `test/test_main.cpp`:

1. `test_endpoint_limits_sizeof_config_and_eeprom_boundary`:
   - Verifica `sizeof(Config) <= EE_NOMINAL_ADDR` (64) y valida que el offset de `iLimMax` e `iLimMin` no solape campos previos.
2. `test_endpoint_limits_umbral_calculation`:
   - Verifica que para `iLim = 950`, el umbral calculado al 88% sea exactamente $836$.
   - Verifica que para `iLim = 0` (no calibrado), el umbral retorne $0$ (deshabilitado).
3. `test_endpoint_limits_validation_rejects_low_current`:
   - Verifica que lecturas $\le 280$ ADC en `SETMAX`/`SETMIN` sean rechazadas retornando `false` / valor $0$.
4. `test_endpoint_limits_validation_rejects_rail_saturation`:
   - Verifica que lecturas $\ge 1023$ ADC sean rechazadas por saturación.
5. `test_endpoint_limits_validation_accepts_valid_stall`:
   - Verifica que lecturas entre $300$ y $1022$ ADC (ej. $920$ ADC) sean aceptadas.
6. `test_endpoint_limits_uncalibrated_fallback_allows_motion`:
   - Con `cfg.iLimMax = 0`, simula corriente en $900$ ADC moviéndose hacia MAX; verifica que el PWM no se corte por endpoint envelope (solo actúa `oc_checkOverCurrent`).
7. `test_endpoint_limits_stage1_soft_brake_cuts_pwm`:
   - Con `cfg.iLimMax = 950` ($\text{Umbral} = 836$), simula corriente en $850$ ADC moviéndose hacia MAX.
   - Verifica que el PWM hacia MAX caiga inmediatamente a 0, `softBrakeActive == true`, pero `sysState.isFaulted == false` y `PIN_EN == HIGH`.
8. `test_endpoint_limits_stage1_allows_immediate_reverse`:
   - En estado de freno suave hacia MAX, envía comando hacia MIN (desaceleración).
   - Verifica que se permita la conmutación hacia el canal opuesto respetando dead-time de 150 ms.
9. `test_endpoint_limits_stage1_clears_when_current_drops`:
   - Estando en freno suave, simula que la corriente cae por debajo de $\text{Umbral} - 50$ en $< 200$ ms.
   - Verifica que `softBrakeActive` vuelva a `false`.
10. `test_endpoint_limits_stage2_escalates_to_safestate_after_200ms`:
    - Simula sobrecorriente sostenida en el endpoint por 201 ms (`mock_millis += 201`).
    - Verifica que se invoque `safeState()`: `sysState.isFaulted == true`, `PIN_EN == LOW` y ambos PWM en 0.
11. `test_endpoint_limits_global_overcurrent_precedence`:
    - Simula corriente en $980$ ADC (superior a `OC_MIN_THRESHOLD = 950`).
    - Verifica que `oc_checkOverCurrent()` dispare `safeState()` instantáneamente sin esperar el temporizador de 200 ms.

### 8.1 Validación en Hardware Real (Banco / Excavadora)
1. **Calibración Interactiva**:
   - Ejecutar `CAL` $\rightarrow$ `MOVEFWD` hasta tope de aceleración $\rightarrow$ `SETMAX`. Verificar por terminal serie que reporte `mMax` e `iLimMax` con valor ~850-980 ADC.
   - `MOVEREV` hasta ralentí $\rightarrow$ `SETMIN`. Verificar reporte de `mMin` e `iLimMin`.
   - `SAVE`. Reiniciar placa y confirmar persistencia con comando `DBG`.
2. **Prueba de Freno Suave en Banco**:
   - En `OPERATION`, forzar mecánicamente la palanca hacia el tope de aceleración antes de alcanzar `mMax`.
   - Verificar con pinza amperométrica / osciloscopio que el PWM se corta de inmediato sin deshabilitar `EN`.
   - Mover el pedal hacia ralentí: el actuador debe responder de inmediato retrocediendo.
3. **Prueba de Disparo por Persistencia**:
   - Mantener trabado el actuador exigiendo aceleración por $>200$ ms: verificar mensaje `CRITICAL: LIMITE CORRIENTE ENDPOINT PERSISTENTE` y caída de `PIN_EN` a LOW.
   - Enviar `RST`: el sistema debe rearmarse normalmente.

---

## 9. Riesgos y Alternativas Descartadas

### 9.1 Riesgos Identificados y Mitigaciones
- **Riesgo 1: Falso disparo por pico de corriente de arranque (Inrush)**.
  - *Mitigación*: `aplicarRampa()` dosifica el duty cycle en saltos de 25 cuentas por ciclo de loop; el filtro EMA $\alpha = 0.85$ amortigua picos sub-milisegundo; la Etapa 1 no enclava falla permanente y permite recuperaciones en $< 200$ ms.
- **Riesgo 2: Captura errónea de corriente durante `SETMAX`/`SETMIN` si el usuario no hace tope**.
  - *Mitigación*: Filtro de validación estricto ($I \ge 300$ ADC y $> I_{nominal} + 80$). Si no hay carga real de stall, se descarta la corriente y se opera con límites de posición primarios.
- **Riesgo 3: Caída de tensión en riel de 5 V al exigir stall en calibración**.
  - *Mitigación*: El usuario ya implementó en hardware desacople/bulk caps (1000 µF) y aislamiento de alimentación del microcontrolador. En firmware, la Etapa 1 corta a 88% del stall, reduciendo el tiempo de demanda máxima sobre la fuente.

### 9.2 Alternativas Descartadas
- **Alternativa A: Safe-State instantáneo al superar umbral de corriente en endpoint**.
  - *Descartada*: Muy sensible a ruidos transitorios mecánicos y vibración de la excavadora. Provocaría paradas intempestivas de la máquina. La respuesta escalonada (freno suave $\rightarrow$ fault tras 200 ms) es la solución estándar en control de movimiento de servicio pesado.
- **Alternativa B: Reescribir dinámicamente `mMin`/`mMax` con la posición donde ocurrió el corte de corriente**.
  - *Descartada*: Viola la decisión explícita de seguridad del usuario. Los topes potenciómetros calibrados son la referencia geométrica primaria inmutable.
- **Alternativa C: Segundo filtro EMA independiente exclusivo para corriente de endpoint**.
  - *Descartada*: Duplica memoria RAM y ciclos de cálculo innecesariamente. `filterCurrent` ($\alpha = 0.85$) demostró en banco la relación óptima entre rechazo de ruido de 20 kHz y tiempo de respuesta (~15 ms).
