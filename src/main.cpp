#include <Arduino.h>
#include <avr/wdt.h>
#include <stdint.h>
#include <string.h>

#include "pid_controller.h"
#include <EEPROM.h>
#include "overcurrent.h"
#include "signal_loss.h"
#include "endpoint_current.h"
#include "predictive_braking.h"
#include "limit_adjust.h"

template<typename T>
bool eepromPutSafe(int addr, const T& value) {
    if (addr < 0 || addr + sizeof(T) > EEPROM.length()) return false;
    EEPROM.put(addr, value);
    return true;
}

template<typename T>
bool eepromGetSafe(int addr, T& value) {
    if (addr < 0 || addr + sizeof(T) > EEPROM.length()) return false;
    EEPROM.get(addr, value);
    return true;
}

static void ucase(char* s) {
    while (*s) {
        if (*s >= 'a' && *s <= 'z') *s = static_cast<char>(*s - ('a' - 'A'));
        ++s;
    }
}

constexpr uint8_t pinPotOp     = A0;
constexpr uint8_t pinPotFeed   = A1;
constexpr uint8_t PIN_IS_SENSE = A2;

constexpr uint8_t PIN_EN       = 8;
constexpr uint8_t PIN_R_PWM    = 10;
constexpr uint8_t PIN_L_PWM    = 9;

constexpr uint16_t DEAD_TIME_MS   = 150;
constexpr uint16_t STALL_CURRENT_ADC = 950;

constexpr uint8_t VEL_TEST       = 180;
constexpr uint8_t TUNE_PWM       = 180;

constexpr uint32_t TUNE_TIMEOUT_MS       = 90000;
constexpr uint32_t TUNE_INIT_TIMEOUT_MS  = 10000;
constexpr int16_t  TUNE_RELAY_HYSTERESIS = 3;
constexpr uint8_t  TUNE_MIN_CYCLES       = 4;
constexpr uint32_t TUNE_PROGRESS_INTERVAL_MS = 5000;

constexpr uint16_t TIEMPO_ASENTAMIENTO_MS = 100;
constexpr uint8_t  UMBRAL_REACTIVACION    = 6;

static void configurarPinesSinUso()
{
    const uint8_t pinesPullUp[] = {2,3,4,5,6,7,11,12,13};
    for (uint8_t i = 0; i < sizeof(pinesPullUp); ++i) {
        pinMode(pinesPullUp[i], INPUT_PULLUP);
    }
    digitalWrite(PIN_L_PWM, LOW);
    digitalWrite(PIN_R_PWM, LOW);
    digitalWrite(PIN_EN, LOW);
}

constexpr int16_t  MAGIC_NUMBER   = 111;
constexpr float    DEFAULT_KP     = 2.0f;
constexpr float    DEFAULT_KI     = 0.1f;
constexpr float    DEFAULT_KD     = 0.5f;

struct EMAFilter {
    float alpha;
    float filteredValue;

    void init(float initialValue) {
        filteredValue = initialValue;
    }

    void update(float newValue) {
        filteredValue = (alpha * newValue) + (1.0f - alpha) * filteredValue;
    }
};

constexpr float ALPHA_PEDAL    = 0.75f;
constexpr float ALPHA_FEEDBACK = 0.80f;
constexpr float ALPHA_CURRENT  = 0.85f;

static EMAFilter filterPedal    = { ALPHA_PEDAL, 0.0f };
static EMAFilter filterFeedback = { ALPHA_FEEDBACK, 0.0f };

// Diagnostico temporal: crudo de A1 tal cual lo ve checkSignalLoss() (sin pasar
// por filterFeedback), para poder ver en la telemetria de operacion si un corte
// de señal es ruido electrico real en la muestra cruda o una posicion filtrada
// que efectivamente se fue de rango. Sacar junto con DBG al cerrar la puesta a punto.
static uint16_t lastRawFeedback = 0;
static EMAFilter filterCurrent  = { ALPHA_CURRENT, 0.0f };

struct Config {
    int16_t pMin;
    int16_t pMax;
    int16_t mMin;
    int16_t mMax;
    bool    accelIsFwd;
    float   kp;
    float   ki;
    float   kd;
    int16_t cv;
    int16_t iLimMax;
    int16_t iLimMin;
};
static Config cfg;

// Guardias de corriente direccionales para extremos de recorrido (hacia mMax y hacia mMin).
// No se modifican en ISR, por lo que no requieren volatile.
static EndpointGuard guardMax = { EP_NORMAL, 0 };
static EndpointGuard guardMin = { EP_NORMAL, 0 };

// Config se persiste en EEPROM desde el addr 0 (eepromGetSafe/PutSafe(0, cfg)).
// overcurrent.h reserva su propia region desde EE_NOMINAL_ADDR: si Config crece
// mas de esos bytes, pisa la calibracion de sobrecorriente (y viceversa).
static_assert(sizeof(Config) <= EE_NOMINAL_ADDR,
    "Config pisa la region EEPROM de calibracion de sobrecorriente: subir EE_NOMINAL_ADDR en overcurrent.h");

enum class SystemMode : uint8_t {
    OPERATION,
    CALIBRATION,
    TUNING
};
static SystemMode sysMode = SystemMode::OPERATION;

enum class CalState : uint8_t {
    IDLE,
    PEDAL_MIN_WAIT,
    PEDAL_MIN_READ,
    PEDAL_MAX_WAIT,
    PEDAL_MAX_READ,
    DIR_TEST,
    DIR_SET,
    LIMIT_ACCEL,
    LIMIT_DECEL,
    SAVE_PROMPT,
    AUTO_FIND_DIR,      // Auto: detectar dirección que acelera
    AUTO_MOVE_TO_MAX,   // Auto: mover a tope ACELERACION (detectar overcurrent)
    AUTO_MOVE_TO_MIN,   // Auto: mover a tope DESACELERACION (detectar overcurrent)
    AUTO_SAVE           // Auto: guardar en EEPROM
};
static CalState calState = CalState::IDLE;

enum class TunePhase : uint8_t {
    IDLE,
    INIT_MOVE,
    LIMIT_CYCLE,
    CYCLES_DONE,
    CALCULATE,
    SAVE_PENDING,
    SAVE
};

struct TuneContext {
    TunePhase phase;
    int16_t   targetPos;
    uint32_t  phaseStartMs;
    uint32_t  lastSwitchUs;
    uint32_t  firstSwitchUs;
    float     periods[8];
    float     peaks[8];
    float     valleys[8];
    uint8_t   cycleCount;
    float     currentPeak;
    float     currentValley;
    bool      movingToMax;
    float     Tu;
    float     Ku;
    uint32_t  lastProgressMs;
    int16_t   lastPos;
    uint32_t  lastImprovementMs;
};
static TuneContext tuneCtx;

#include "motor_types.h"

struct MotorState {
    ActuatorDirection currentDirection;
    bool isFaulted;
};
static MotorState sysState = { ActuatorDirection::STOP, false };

ActuatorDirection sysState_currentDirection = ActuatorDirection::STOP;

static uint32_t deadTimeUntil  = 0;
static bool     deadTimeActive = false;
static bool     lastUsarR_PWM  = true;
static bool     firstMovementAfterStop = true;
static bool     tuningLimitCycle = false;

static bool     asentado           = false;
static uint32_t asentadoTimer      = 0;
static int16_t  errorAnterior      = 0;
static float    integralAccumulator = 0.0f;
static uint32_t lastPidTime        = 0;

static uint32_t lastStallCheck = 0;
constexpr uint16_t STALL_CHECK_INTERVAL_MS = 50;

// Auto-avance de rampa en movimientos de test de calibracion (DIR_TEST /
// LIMIT_ACCEL / LIMIT_DECEL): un solo FWD/REV/MOVEFWD/MOVEREV deja la
// direccion "enganchada" y tickCalibration() vuelve a llamar mover() cada
// TEST_RAMP_STEP_INTERVAL_MS hasta alcanzar VEL_TEST, sin requerir reenviar
// el comando. Mismo paso de rampa (PWM_RAMP_STEP=25) que el flujo manual
// previo, solo que el tiempo entre pasos ya no depende de la velocidad de
// tipeo del operador. STOP/fault cortan de inmediato via sysState.currentDirection.
static bool     testMoveAcelera      = false;
static uint32_t lastTestRampMs       = 0;
static uint32_t lastTestTelemetryMs  = 0;
constexpr uint32_t TEST_RAMP_STEP_INTERVAL_MS  = 50;
constexpr uint32_t TEST_TELEMETRY_INTERVAL_MS  = 250;

// Deteccion de tope mecanico por corriente para movimientos de test/ACAL,
// SIN pasar por oc_checkOverCurrent()/safeState(): esa funcion es la falla
// dura global (isFaulted=true, requiere RST) pensada como ultimo respaldo en
// cualquier modo, no para parar comodo durante calibracion. Reusa
// oc_checkOverCurrentWithRaw() (funcion pura, sin efecto lateral).
//
// El check global (oc_checkOverCurrent(), OC_TRIP_PERSIST_MS=30 en
// overcurrent.h) corre SIN CONDICION de modo cada 5ms desde loop(), ANTES
// del switch(sysMode) que llega a este archivo. Si esta deteccion suave
// usara el mismo umbral de tiempo, ambas empiezan a contar en el mismo
// instante (la misma corriente real cruzando el mismo umbral) y el check
// global gana la carrera casi siempre por correr primero en el orden de
// loop() -- dispara safeState() (requiere RST) antes de que este codigo
// llegue a actuar, dejando el "auto-stop sin fault" inutilizable en la
// practica. Por eso TEST_STALL_PERSIST_MS tiene que ser estrictamente menor
// que OC_TRIP_PERSIST_MS: el corte suave debe cortar el PWM (bajando la
// corriente real) antes de que el temporizador del check global llegue a
// sus 30ms, evitando que el fault duro llegue a dispararse.
static bool     testStallActive     = false;
static uint32_t testStallStartMs    = 0;
constexpr uint32_t TEST_STALL_PERSIST_MS = 15;
static_assert(TEST_STALL_PERSIST_MS < OC_TRIP_PERSIST_MS,
    "El auto-stop suave debe ganarle la carrera al corte global (safeState); "
    "si no, requeriria RST igual y no cumple su proposito.");

static char cmdBuffer[24];
// true solo si el comando actual llego terminado con Enter (no por el timeout de
// 5ms de procesarSerial). Comandos con argumento numerico que escriben EEPROM
// (SETMAXVAL) lo exigen: un valor tipeado a medias no debe ejecutarse.
static bool cmdHasEnter = false;
static uint8_t cmdIndex = 0;

static void detener();
static void mover(uint8_t vel, bool acelera);
static void iniciarCalibracion();
static void tickCalibration();
static void iniciarTuning();
static void tickTuning();
static void tickOperation();
static void procesarComando();
static void comandoSETMAXVAL(const char* arg);
static void procesarComandoCal();
static void comandoOK();
static void comandoSAVE();
static void comandoDIR(const char* arg);
static void registrarCruce(int16_t posicion);
static void iniciarAutoCalibracion();
static void tickAutoCalibracion();
static void imprimirTelemetriaCorriente();
static bool detectarTopeSinFault();

static uint8_t rampedVel = 0;

static void detener() {
    digitalWrite(PIN_R_PWM, LOW);
    digitalWrite(PIN_L_PWM, LOW);
    sysState.currentDirection = ActuatorDirection::STOP;
    sysState_currentDirection = ActuatorDirection::STOP;
    deadTimeActive = false;
    deadTimeUntil = 0;
    firstMovementAfterStop = true;
    rampedVel = 0;
    guardMax.state = EP_NORMAL;
    guardMax.brakeStartMs = 0;
    guardMin.state = EP_NORMAL;
    guardMin.brakeStartMs = 0;
}

#ifdef UNITY_TEST
bool test_getDeadTimeActive(void) { return deadTimeActive; }
uint32_t test_getDeadTimeUntil(void) { return deadTimeUntil; }
void test_setDeadTimeActive(bool v) { deadTimeActive = v; }
void test_setDeadTimeUntil(uint32_t v) { deadTimeUntil = v; }
void test_setMockMillis(uint32_t v) { mock_millis_value = v; }
#endif

void safeState() {
    detener();
    digitalWrite(PIN_EN, LOW);
    sysState.isFaulted = true;
}

void initMotorHardware() {
    digitalWrite(PIN_EN, LOW);
    digitalWrite(PIN_R_PWM, LOW);
    digitalWrite(PIN_L_PWM, LOW);

    pinMode(PIN_EN, OUTPUT);
    pinMode(PIN_R_PWM, OUTPUT);
    pinMode(PIN_L_PWM, OUTPUT);
    pinMode(PIN_IS_SENSE, INPUT);

    // Fast PWM 10-bit, TOP=ICR1=799, prescaler=1 -> 16MHz/(800*1) = 20 kHz.
    // El IBT-2/BTS7960 admite hasta 25kHz (datasheet, ver skill-ibt2) — no subir
    // de aca: a 62.5kHz (TOP=0xFF sin prescaler) el driver del puente H
    // malfunciona y genera transitorios que resetean el micro al arrancar el motor.
    // WGM13:10 = 0b1110 (modo 14, Fast PWM, TOP=ICR1). OJO: WGM10 debe quedar en 0.
    // Si se pusiera en 1 (modo 15, TOP=OCR1A) el timer quedaria roto: OCR1A seria
    // a la vez el TOP del periodo y el duty del canal L_PWM (pin 9).
    TCCR1A = static_cast<uint8_t>((1 << COM1A1) | (1 << COM1B1) | (1 << WGM11));
    TCCR1B = static_cast<uint8_t>((1 << WGM13) | (1 << WGM12) | (1 << CS10));
    ICR1  = 799;
    OCR1A = 0;
    OCR1B = 0;

    digitalWrite(PIN_EN, HIGH);
}

// Escala un duty 0-255 al TOP real del timer (ICR1=799). analogWrite() escribia
// el 0-255 tal cual, lo que contra TOP=799 topaba la autoridad real en ~32%.
// 32 bits OBLIGATORIO: val*799 llega a 203745 y desborda el int de 16 bits del
// AVR (max 65535). Con el overflow, cualquier val>81 colapsaba el duty real a
// casi cero y el motor no arrancaba (regresion v2.0.24, corregido v2.0.26).
static inline uint16_t scaleDutyToTop(uint8_t val) {
    return static_cast<uint16_t>((static_cast<uint32_t>(val) * 799UL) / 255UL);
}

// Re-habilita el bit COM1x1 en cada llamada por si detener() lo desactivo via
// digitalWrite() (Arduino hace turnOffPWM() y limpia COM1x1 en esos pines).
static void pwmWriteMotor(uint8_t pin, uint8_t val) {
    uint16_t duty = scaleDutyToTop(val);
    if (pin == PIN_L_PWM) {
        TCCR1A |= static_cast<uint8_t>(1 << COM1A1);
        OCR1A = duty;
    } else if (pin == PIN_R_PWM) {
        TCCR1A |= static_cast<uint8_t>(1 << COM1B1);
        OCR1B = duty;
    }
}

#ifdef UNITY_TEST
uint16_t test_scaleDutyToTop(uint8_t v) { return scaleDutyToTop(v); }
#endif

// Rampa de duty no bloqueante (sin delay(), no interfiere con el watchdog):
// limita el salto de PWM por llamada para evitar el pico de corriente de
// arranque (inrush) que se da al saltar de 0 a PWM_MIN_OPERACION=90 (35%)
// de forma instantanea. Se omite durante tuningLimitCycle porque el auto-tune
// (bang-bang) necesita conmutacion inmediata para medir el periodo de oscilacion.
constexpr uint8_t PWM_RAMP_STEP = 25;

static uint8_t aplicarRampa(uint8_t objetivo) {
    if (tuningLimitCycle || objetivo <= rampedVel) {
        rampedVel = objetivo;
        return objetivo;
    }
    uint8_t delta = static_cast<uint8_t>(objetivo - rampedVel);
    rampedVel = (delta > PWM_RAMP_STEP) ? static_cast<uint8_t>(rampedVel + PWM_RAMP_STEP) : objetivo;
    return rampedVel;
}

void mover(uint8_t vel, bool acelera) {
    if (sysState.isFaulted) { return; }

    bool usarR_PWM = acelera ? cfg.accelIsFwd : !cfg.accelIsFwd;
    ActuatorDirection targetDir = usarR_PWM ? ActuatorDirection::FORWARD : ActuatorDirection::REVERSE;

    // Saltar dead-time en primer movimiento tras detenerse (ambos PWM en LOW = seguro)
    // También saltar dead-time durante LIMIT_CYCLE tuning (cambios rápidos controlados)
    if (firstMovementAfterStop || tuningLimitCycle) {
        firstMovementAfterStop = false;
    } else if (usarR_PWM != lastUsarR_PWM) {
        if (!deadTimeActive) {
            detener();
            deadTimeUntil = millis() + DEAD_TIME_MS;
            deadTimeActive = true;
        }
        return;
    }

    if (deadTimeActive) {
        if (millis() < deadTimeUntil) { return; }
        deadTimeActive = false;
    }

    sysState.currentDirection = targetDir;
    sysState_currentDirection = targetDir;
    lastUsarR_PWM = usarR_PWM;

    uint8_t velAplicada = aplicarRampa(vel);
    if (usarR_PWM) {
        pwmWriteMotor(PIN_L_PWM, 0);
        pwmWriteMotor(PIN_R_PWM, velAplicada);
    } else {
        pwmWriteMotor(PIN_R_PWM, 0);
        pwmWriteMotor(PIN_L_PWM, velAplicada);
    }
}

// Continua una linea de Serial ya abierta (sin println previo) con los datos
// de corriente en vivo. Usado tanto en el eco de FWD/REV/MOVEFWD/MOVEREV como
// en la telemetria periodica de tickCalibration() durante un movimiento de test.
static void imprimirTelemetriaCorriente() {
    Serial.print(F(" | I_raw="));
    Serial.print(analogRead(PIN_IS_SENSE));
    Serial.print(F(" filtCurrent="));
    Serial.print(static_cast<uint16_t>(filterCurrent.filteredValue));
    Serial.print(F(" rampedVel="));
    Serial.println(rampedVel);
}

// Ver comentario junto a testStallActive: mismo umbral+debounce que
// oc_checkOverCurrent() pero sin safeState(). Devuelve true una sola vez que
// la corriente se sostuvo por encima del umbral durante TEST_STALL_PERSIST_MS;
// el llamador decide la consecuencia (aqui: detener() simple).
static bool detectarTopeSinFault() {
    uint16_t raw = static_cast<uint16_t>(analogRead(PIN_IS_SENSE));
    if (!oc_checkOverCurrentWithRaw(raw)) {
        testStallActive = false;
        return false;
    }
    uint32_t now = millis();
    if (!testStallActive) {
        testStallActive = true;
        testStallStartMs = now;
    }
    return (now - testStallStartMs) >= TEST_STALL_PERSIST_MS;
}

void monitorStallCurrent() {
    if (sysState.currentDirection == ActuatorDirection::STOP) { return; }

    uint32_t now = millis();
    if (now - lastStallCheck < STALL_CHECK_INTERVAL_MS) { return; }
    lastStallCheck = now;

    uint16_t rawAdc = static_cast<uint16_t>(analogRead(PIN_IS_SENSE));
    filterCurrent.update(static_cast<float>(rawAdc));

    if (static_cast<uint16_t>(filterCurrent.filteredValue) >= STALL_CURRENT_ADC) {
        detener();
        digitalWrite(PIN_EN, LOW);
        sysState.isFaulted = true;
        integralAccumulator = 0.0f;
        errorAnterior = 0;
        Serial.println(F("CRITICAL: STALL DETECTADO. Puente H bloqueado."));
    }
}

// Ver src/signal_loss.h: el actuador no tiene finales de carrera fisicos,
// esta es la unica defensa contra perdida de señal en pedal/feedback.
static uint32_t pedalOutOfRangeSince    = 0;
static uint32_t feedbackOutOfRangeSince = 0;

void checkSignalLoss(uint16_t rawPedal, uint16_t rawFeedback) {
    if (sysMode != SystemMode::OPERATION || cfg.cv != MAGIC_NUMBER || sysState.isFaulted) {
        pedalOutOfRangeSince = 0;
        feedbackOutOfRangeSince = 0;
        return;
    }

    uint32_t now = millis();

    if (fueraDeRangoPlausible(rawPedal, cfg.pMin, cfg.pMax)) {
        if (pedalOutOfRangeSince == 0) {
            pedalOutOfRangeSince = now;
        } else if (now - pedalOutOfRangeSince >= SIGNAL_LOSS_TIMEOUT_MS) {
            safeState();
            Serial.println(F("CRITICAL: PERDIDA DE SEÑAL PEDAL (A0 fuera de rango calibrado)."));
            return;
        }
    } else {
        pedalOutOfRangeSince = 0;
    }

    if (fueraDeRangoPlausible(rawFeedback, cfg.mMin, cfg.mMax)) {
        if (feedbackOutOfRangeSince == 0) {
            feedbackOutOfRangeSince = now;
        } else if (now - feedbackOutOfRangeSince >= SIGNAL_LOSS_TIMEOUT_MS) {
            safeState();
            Serial.print(F("CRITICAL: PERDIDA DE SEÑAL FEEDBACK (A1 fuera de rango calibrado). raw="));
            Serial.print(rawFeedback);
            Serial.print(F(" mMin=")); Serial.print(cfg.mMin);
            Serial.print(F(" mMax=")); Serial.println(cfg.mMax);
            return;
        }
    } else {
        feedbackOutOfRangeSince = 0;
    }
}

static void iniciarCalibracion() {
    sysMode = SystemMode::CALIBRATION;
    sysState.isFaulted = false;
    integralAccumulator = 0.0f;
    errorAnterior = 0;
    asentado = false;
    digitalWrite(PIN_EN, HIGH);
    detener();

    calState = CalState::PEDAL_MIN_WAIT;
    Serial.println(F("\n=== CALIBRACION INTERACTIVA ==="));
    Serial.println(F("Paso 1/6: Coloque el acelerador en RALENTI (minimo) y envie OK"));
}

static void iniciarAutoCalibracion() {
    sysMode = SystemMode::CALIBRATION;
    sysState.isFaulted = false;
    integralAccumulator = 0.0f;
    errorAnterior = 0;
    asentado = false;
    digitalWrite(PIN_EN, HIGH);
    detener();

    // Paso 1: Calibrar pedal (necesario para operación)
    calState = CalState::PEDAL_MIN_WAIT;
    Serial.println(F("\n=== AUTO-CALIBRACION COMPLETA ==="));
    Serial.println(F("Paso 1/5: Coloque pedal en RALENTI y envie OK"));
}

static void tickAutoCalibracion() {
    // Auto-calibración usando overcurrent para detectar topes mecánicos
    static uint32_t autoStepStartMs = 0;
    static uint8_t autoVel = 180;

    switch (calState) {
        case CalState::PEDAL_MIN_WAIT:
        case CalState::PEDAL_MAX_WAIT:
            // Esperar OK del usuario para calibrar pedal (igual que calibración interactiva)
            break;

        case CalState::PEDAL_MIN_READ: {
            cfg.pMin = static_cast<int16_t>(filterPedal.filteredValue);
            Serial.print(F("pMin = ")); Serial.print(cfg.pMin);
            Serial.println(F(" guardado."));
            calState = CalState::PEDAL_MAX_WAIT;
            Serial.println(F("Paso 2/5: Coloque pedal a MAXIMAS RPM y envie OK"));
            break;
        }

        case CalState::PEDAL_MAX_READ: {
            cfg.pMax = static_cast<int16_t>(filterPedal.filteredValue);
            Serial.print(F("pMax = ")); Serial.print(cfg.pMax);
            Serial.println(F(" guardado."));
            calState = CalState::AUTO_FIND_DIR;
            Serial.println(F("Paso 3/5: Detectando direccion de aceleracion..."));
            autoStepStartMs = millis();
            break;
        }

        case CalState::AUTO_FIND_DIR: {
            // Probar FWD por 500ms, ver si feedback aumenta
            if (millis() - autoStepStartMs < 500) {
                mover(autoVel, true);  // FWD
            } else {
                int16_t fb1 = static_cast<int16_t>(filterFeedback.filteredValue);
                detener();
                delay(100);
                autoStepStartMs = millis();
                // Probar REV por 500ms
                while (millis() - autoStepStartMs < 500) {
                    mover(autoVel, false);  // REV
                }
                int16_t fb2 = static_cast<int16_t>(filterFeedback.filteredValue);
                detener();

                if (fb2 > fb1) {
                    cfg.accelIsFwd = false;  // REV acelera
                    Serial.println(F("Direccion: REV ACELERA"));
                } else {
                    cfg.accelIsFwd = true;   // FWD acelera
                    Serial.println(F("Direccion: FWD ACELERA"));
                }
                calState = CalState::AUTO_MOVE_TO_MAX;
                autoStepStartMs = millis();
                Serial.println(F("Paso 4/5: Buscando tope ACELERACION (overcurrent)..."));
            }
            break;
        }

        case CalState::AUTO_MOVE_TO_MAX: {
            // Mover hacia aceleración hasta overcurrent (tope mecánico)
            bool haciaAcel = cfg.accelIsFwd;
            mover(autoVel, haciaAcel);

            // Verificar tope en cada tick (no gatear a 50ms: detectarTopeSinFault()
            // tiene que ganarle la carrera al corte global de 30ms, ver comentario
            // junto a TEST_STALL_PERSIST_MS. oc_checkOverCurrent() NO se usa aca
            // a proposito: dispara safeState() y deja isFaulted=true sin que nada
            // lo limpie antes de AUTO_MOVE_TO_MIN, matando el segundo tramo del ACAL.
            if (oc_isCalibrated() && detectarTopeSinFault()) {
                // Tope detectado = stall real contra el limite mecanico
                uint16_t curSense = static_cast<uint16_t>(filterCurrent.filteredValue);
                if (!endpointCurrentReadingValid(curSense, oc_getNominal())) {
                    curSense = static_cast<uint16_t>(analogRead(PIN_IS_SENSE));
                }
                cfg.mMax = static_cast<int16_t>(filterFeedback.filteredValue);
                detener();
                if (endpointCurrentReadingValid(curSense, oc_getNominal())) {
                    cfg.iLimMax = static_cast<int16_t>(curSense);
                } else {
                    cfg.iLimMax = 0;
                    Serial.println(F("ADVERTENCIA: corriente no valida en AUTO_MOVE_TO_MAX, envolvente desactivada para ese extremo"));
                }
                Serial.print(F("mMax = ")); Serial.print(cfg.mMax);
                Serial.print(F(" (iLimMax = ")); Serial.print(cfg.iLimMax);
                Serial.println(F(") guardado (tope ACELERACION por overcurrent)."));
                calState = CalState::AUTO_MOVE_TO_MIN;
                autoStepStartMs = millis();
                Serial.println(F("Paso 5/5: Buscando tope DESACELERACION (overcurrent)..."));
            }
            // Timeout seguridad 30s
            if (millis() - autoStepStartMs > 30000) {
                detener();
                Serial.println(F("ERROR: Timeout buscando tope ACELERACION"));
                calState = CalState::SAVE_PROMPT;
            }
            break;
        }

        case CalState::AUTO_MOVE_TO_MIN: {
            // Mover hacia desaceleración hasta overcurrent (tope mecánico)
            bool haciaAcel = !cfg.accelIsFwd;  // dirección opuesta
            mover(autoVel, haciaAcel);

            // Ver comentario en AUTO_MOVE_TO_MAX: verificar en cada tick, sin
            // pasar por oc_checkOverCurrent()/safeState().
            if (oc_isCalibrated() && detectarTopeSinFault()) {
                uint16_t curSense = static_cast<uint16_t>(filterCurrent.filteredValue);
                if (!endpointCurrentReadingValid(curSense, oc_getNominal())) {
                    curSense = static_cast<uint16_t>(analogRead(PIN_IS_SENSE));
                }
                cfg.mMin = static_cast<int16_t>(filterFeedback.filteredValue);
                detener();
                if (endpointCurrentReadingValid(curSense, oc_getNominal())) {
                    cfg.iLimMin = static_cast<int16_t>(curSense);
                } else {
                    cfg.iLimMin = 0;
                    Serial.println(F("ADVERTENCIA: corriente no valida en AUTO_MOVE_TO_MIN, envolvente desactivada para ese extremo"));
                }
                Serial.print(F("mMin = ")); Serial.print(cfg.mMin);
                Serial.print(F(" (iLimMin = ")); Serial.print(cfg.iLimMin);
                Serial.println(F(") guardado (tope DESACELERACION por overcurrent)."));
                calState = CalState::AUTO_SAVE;
            }
            if (millis() - autoStepStartMs > 30000) {
                detener();
                Serial.println(F("ERROR: Timeout buscando tope DESACELERACION"));
                calState = CalState::SAVE_PROMPT;
            }
            break;
        }

        case CalState::AUTO_SAVE: {
            // Validar rangos
            if (abs(static_cast<int>(cfg.mMax - cfg.mMin)) < 50) {
                Serial.println(F("ERROR: Recorrido actuador muy pequeno (<50)."));
                calState = CalState::SAVE_PROMPT;
                break;
            }
            if (abs(static_cast<int>(cfg.pMax - cfg.pMin)) < 50) {
                Serial.println(F("ERROR: Recorrido pedal muy pequeno (<50)."));
                calState = CalState::SAVE_PROMPT;
                break;
            }

            cfg.cv = MAGIC_NUMBER;
            if (!eepromPutSafe(0, cfg)) { Serial.println(F("EEPROM write failed!")); }
            Serial.println(F("=== AUTO-CALIBRACION GUARDADA EN EEPROM ==="));
            Serial.println(F("Envie TUNE para auto-ajustar PID, o RST para operacion normal."));
            sysMode = SystemMode::OPERATION;
            calState = CalState::IDLE;
            break;
        }

        default:
            break;
    }
}

static void tickCalibration() {
    // Auto-avance de rampa + telemetria de corriente para los movimientos de
    // test (FWD/REV/MOVEFWD/MOVEREV). Solo aplica en los estados donde esos
    // comandos mueven el motor; STOP/fault ya dejan sysState.currentDirection
    // en STOP (via detener()), lo que corta esto de inmediato.
    if ((calState == CalState::DIR_TEST || calState == CalState::LIMIT_ACCEL ||
         calState == CalState::LIMIT_DECEL) &&
        sysState.currentDirection != ActuatorDirection::STOP) {

        if (oc_isCalibrated() && detectarTopeSinFault()) {
            detener();
            testStallActive = false;
            Serial.print(F("[TEST] AUTO-STOP: tope detectado (corriente sostenida)"));
            imprimirTelemetriaCorriente();
            if (calState == CalState::LIMIT_ACCEL) {
                Serial.println(F("Si es el tope de ACELERACION, envie SETMAX."));
            } else if (calState == CalState::LIMIT_DECEL) {
                Serial.println(F("Si es el tope de DESACELERACION, envie SETMIN."));
            }
            return;
        }

        uint32_t nowTest = millis();
        if ((nowTest - lastTestRampMs) >= TEST_RAMP_STEP_INTERVAL_MS) {
            lastTestRampMs = nowTest;
            // Frenado anticipado (creep, nunca a 0) si ya hay una calibracion
            // previa valida: evita que el jog manual cruce cfg.mMin/mMax por
            // inercia antes de que el operador llegue a mandar SETMIN/SETMAX.
            // Sin calibracion previa (primera vez), se mueve a VEL_TEST sin
            // clamp, igual que antes. targetVel puede subir o bajar de un
            // intervalo a otro; aplicarRampa() (dentro de mover()) ya maneja
            // ambos casos: sube de a PWM_RAMP_STEP, baja instantaneo.
            uint8_t targetVel = VEL_TEST;
            if (cfg.cv == MAGIC_NUMBER) {
                int16_t limitPos = testMoveAcelera ? cfg.mMax : cfg.mMin;
                int16_t oppositePos = testMoveAcelera ? cfg.mMin : cfg.mMax;
                int16_t posActual = static_cast<int16_t>(filterFeedback.filteredValue);
                targetVel = calculatePredictiveBraking(posActual, limitPos, oppositePos,
                                                         VEL_TEST, /*isCalibration=*/true);
            }
            mover(targetVel, testMoveAcelera);
        }
        if ((nowTest - lastTestTelemetryMs) >= TEST_TELEMETRY_INTERVAL_MS) {
            lastTestTelemetryMs = nowTest;
            Serial.print(F("[TEST]"));
            imprimirTelemetriaCorriente();
        }
    }

    switch (calState) {
        case CalState::IDLE:
        case CalState::PEDAL_MIN_WAIT:
        case CalState::PEDAL_MAX_WAIT:
        case CalState::DIR_TEST:
        case CalState::DIR_SET:
        case CalState::LIMIT_ACCEL:
        case CalState::LIMIT_DECEL:
        case CalState::SAVE_PROMPT:
        case CalState::AUTO_FIND_DIR:
        case CalState::AUTO_MOVE_TO_MAX:
        case CalState::AUTO_MOVE_TO_MIN:
        case CalState::AUTO_SAVE:
            break;

        case CalState::PEDAL_MIN_READ: {
            cfg.pMin = static_cast<int16_t>(filterPedal.filteredValue);
            Serial.print(F("pMin = ")); Serial.print(cfg.pMin);
            Serial.println(F(" guardado."));
            calState = CalState::PEDAL_MAX_WAIT;
            Serial.println(F("Paso 2/6: Coloque el acelerador a MAXIMAS RPM y envie OK"));
            break;
        }

        case CalState::PEDAL_MAX_READ: {
            cfg.pMax = static_cast<int16_t>(filterPedal.filteredValue);
            Serial.print(F("pMax = ")); Serial.print(cfg.pMax);
            Serial.println(F(" guardado."));
            calState = CalState::DIR_TEST;
            Serial.println(F("Paso 3/6: Use FWD/REV/STOP para probar direccion del motor."));
            Serial.println(F("Luego envie: DIR FWD ACEL  o  DIR REV ACEL"));
            break;
        }
    }
}

static void comandoOK() {
    if (sysMode != SystemMode::CALIBRATION) { return; }

    switch (calState) {
        case CalState::PEDAL_MIN_WAIT:
            calState = CalState::PEDAL_MIN_READ;
            break;
        case CalState::PEDAL_MAX_WAIT:
            calState = CalState::PEDAL_MAX_READ;
            break;
        default:
            Serial.println(F("OK no valido en este paso."));
            break;
    }
}

static void comandoSAVE() {
    if (sysMode != SystemMode::CALIBRATION) { return; }
    if (calState != CalState::SAVE_PROMPT) {
        Serial.println(F("SAVE no valido aqui. Complete todos los pasos."));
        return;
    }

    if (abs(static_cast<int>(cfg.mMax - cfg.mMin)) < 50) {
        Serial.println(F("ERROR: Recorrido del actuador muy pequeno (<50). Recalibre."));
        return;
    }
    if (abs(static_cast<int>(cfg.pMax - cfg.pMin)) < 50) {
        Serial.println(F("ERROR: Recorrido del pedal muy pequeno (<50). Recalibre."));
        return;
    }

    cfg.cv = MAGIC_NUMBER;
    if (!eepromPutSafe(0, cfg)) { Serial.println(F("EEPROM write failed!")); }
    Serial.println(F("=== CALIBRACION GUARDADA EN EEPROM ==="));
    Serial.println(F("Envie TUNE para auto-ajustar PID, o cambie a operacion normal."));
    sysMode = SystemMode::OPERATION;
    calState = CalState::IDLE;
}

static void comandoDIR(const char* arg) {
    if (sysMode != SystemMode::CALIBRATION) { return; }
    if (calState != CalState::DIR_TEST && calState != CalState::DIR_SET) {
        Serial.println(F("DIR no valido aqui. Termine el test de direccion primero."));
        return;
    }

    if (strstr(arg, "FWD ACEL") != nullptr || strcmp(arg, "FWD") == 0) {
        cfg.accelIsFwd = true;
        calState = CalState::LIMIT_DECEL;
        Serial.println(F("Direccion: R_PWM ACELERA. Guardado."));
        Serial.println(F("Paso 4/6: Use MOVEREV para ir al tope de DESACELERACION."));
        Serial.println(F("Cuando llegue, envie SETMIN"));
    } else if (strstr(arg, "REV ACEL") != nullptr || strcmp(arg, "REV") == 0) {
        cfg.accelIsFwd = false;
        calState = CalState::LIMIT_DECEL;
        Serial.println(F("Direccion: L_PWM ACELERA. Guardado."));
        Serial.println(F("Paso 4/6: Use MOVEFWD para ir al tope de DESACELERACION."));
        Serial.println(F("Cuando llegue, envie SETMIN"));
    } else {
        Serial.println(F("Use: DIR FWD ACEL  o  DIR REV ACEL"));
    }
}

static void procesarComandoCal() {
    if (strcmp(cmdBuffer, "FWD") == 0) {
        if (calState == CalState::DIR_TEST) {
            testMoveAcelera = true;
            mover(VEL_TEST, true);
            Serial.print(F("Motor FWD ("));
            Serial.print(cfg.accelIsFwd ? F("acelera") : F("desacelera"));
            Serial.print(F(")"));
            imprimirTelemetriaCorriente();
        }
        return;
    }
    if (strcmp(cmdBuffer, "REV") == 0) {
        if (calState == CalState::DIR_TEST) {
            testMoveAcelera = false;
            mover(VEL_TEST, false);
            Serial.print(F("Motor REV ("));
            Serial.print(cfg.accelIsFwd ? F("desacelera") : F("acelera"));
            Serial.print(F(")"));
            imprimirTelemetriaCorriente();
        }
        return;
    }
    if (strcmp(cmdBuffer, "STOP") == 0) {
        detener();
        Serial.println(F("Motor DETENIDO"));
        return;
    }

    if (strcmp(cmdBuffer, "MOVEFWD") == 0) {
        if (calState == CalState::LIMIT_ACCEL || calState == CalState::LIMIT_DECEL) {
            bool moverHaciaAcel = cfg.accelIsFwd;
            testMoveAcelera = moverHaciaAcel;
            mover(VEL_TEST, moverHaciaAcel);
            if (calState == CalState::LIMIT_ACCEL) {
                Serial.print(F("Moviendo hacia limite de ACELERACION..."));
            } else {
                Serial.print(F("Moviendo hacia limite de DESACELERACION..."));
            }
            imprimirTelemetriaCorriente();
        }
        return;
    }
    if (strcmp(cmdBuffer, "MOVEREV") == 0) {
        if (calState == CalState::LIMIT_ACCEL || calState == CalState::LIMIT_DECEL) {
            bool moverHaciaAcel = !cfg.accelIsFwd;
            testMoveAcelera = moverHaciaAcel;
            mover(VEL_TEST, moverHaciaAcel);
            if (calState == CalState::LIMIT_ACCEL) {
                Serial.print(F("Moviendo hacia limite de ACELERACION..."));
            } else {
                // Fix: esta rama imprimia "ACELERACION" en ambos casos (bug preexistente).
                Serial.print(F("Moviendo hacia limite de DESACELERACION..."));
            }
            imprimirTelemetriaCorriente();
        }
        return;
    }

    if (strcmp(cmdBuffer, "SETMAX") == 0) {
        if (calState == CalState::LIMIT_ACCEL) {
            cfg.mMax = static_cast<int16_t>(filterFeedback.filteredValue);
            detener();
            // Captura manual (a criterio del usuario, no contra stall real): la
            // envolvente de corriente por endpoint queda desactivada para este
            // extremo. Solo ACAL (stall real via oc_checkOverCurrent()) la calibra.
            cfg.iLimMax = 0;
            Serial.print(F("mMax = ")); Serial.print(cfg.mMax);
            Serial.print(F(" (iLimMax = ")); Serial.print(cfg.iLimMax);
            Serial.println(F(") guardado (tope ACELERACION)."));
            calState = CalState::SAVE_PROMPT;
            Serial.println(F("Paso 6/6: Envie SAVE para guardar en EEPROM"));
            Serial.println(F("         o TUNE para auto-ajustar PID primero."));
        } else {
            Serial.println(F("SETMAX no valido aqui. Use en paso 5 (tope ACELERACION)."));
        }
        return;
    }

    if (strcmp(cmdBuffer, "SETMIN") == 0) {
        if (calState == CalState::LIMIT_DECEL) {
            cfg.mMin = static_cast<int16_t>(filterFeedback.filteredValue);
            detener();
            // Ver nota en SETMAX: captura manual, envolvente de corriente
            // desactivada para este extremo (solo ACAL la calibra contra stall real).
            cfg.iLimMin = 0;
            Serial.print(F("mMin = ")); Serial.print(cfg.mMin);
            Serial.print(F(" (iLimMin = ")); Serial.print(cfg.iLimMin);
            Serial.println(F(") guardado (tope DESACELERACION)."));
            calState = CalState::LIMIT_ACCEL;
            if (cfg.accelIsFwd) {
                Serial.println(F("Paso 5/6: Use MOVEFWD para ir al tope de ACELERACION."));
            } else {
                Serial.println(F("Paso 5/6: Use MOVEREV para ir al tope de ACELERACION."));
            }
            Serial.println(F("Cuando llegue, envie SETMAX"));
        } else {
            Serial.println(F("SETMIN no valido aqui. Use en paso 4 (tope DESACELERACION)."));
        }
        return;
    }

    if (strcmp(cmdBuffer, "OK") == 0) {
        comandoOK();
        return;
    }

    if (strncmp(cmdBuffer, "DIR ", 4) == 0) {
        comandoDIR(cmdBuffer + 4);
        return;
    }

    if (strcmp(cmdBuffer, "SAVE") == 0) {
        comandoSAVE();
        return;
    }

    Serial.print(F("Comando no reconocido: "));
    Serial.println(cmdBuffer);
}

static void iniciarTuning() {
    if (sysMode == SystemMode::CALIBRATION) {
        cfg.cv = 0;
    }

    sysMode = SystemMode::TUNING;
    sysState.isFaulted = false;
    integralAccumulator = 0.0f;
    errorAnterior = 0;
    asentado = false;
    detener();

    tuneCtx.phase = TunePhase::INIT_MOVE;
    tuneCtx.phaseStartMs = millis();
    tuneCtx.cycleCount = 0;
    tuneCtx.currentPeak = -1000.0f;
    tuneCtx.currentValley = 1000.0f;
    tuneCtx.Tu = 0.0f;
    tuneCtx.Ku = 0.0f;
    tuneCtx.firstSwitchUs = 0;
    tuneCtx.lastProgressMs = 0;
    tuneCtx.movingToMax = true;

    Serial.println(F("\n=== AUTO-TUNING PID (LIMIT CYCLE) ==="));
    Serial.print(F("Rango: mMin=")); Serial.print(cfg.mMin);
    Serial.print(F(" mMax=")); Serial.println(cfg.mMax);
    Serial.println(F("Moviendo a tope ACELERACION (mMax)..."));
}

static void tickTuning() {
    uint32_t nowMs = millis();

    int16_t rawPos = static_cast<int16_t>(filterFeedback.filteredValue);
    int16_t posicion = map(rawPos, cfg.mMin, cfg.mMax, 0, 100);
    posicion = constrain(posicion, 0, 100);

    // Progreso cada 5s
    if (tuneCtx.phase == TunePhase::LIMIT_CYCLE && nowMs - tuneCtx.lastProgressMs >= TUNE_PROGRESS_INTERVAL_MS) {
        tuneCtx.lastProgressMs = nowMs;
        Serial.print(F("TUNE: pos=")); Serial.print(posicion);
        Serial.print(F(" dir=")); Serial.print(tuneCtx.movingToMax ? F("->mMax") : F("->mMin"));
        Serial.print(F(" ciclos=")); Serial.println(tuneCtx.cycleCount);
    }

    switch (tuneCtx.phase) {
        case TunePhase::IDLE:
            break;

        case TunePhase::INIT_MOVE:
            // Mover hacia mMax (tope ACELERACION) primero
            if (posicion < 95) {
                mover(TUNE_PWM, true);
            } else {
                detener();
                tuneCtx.phase = TunePhase::LIMIT_CYCLE;
                tuneCtx.phaseStartMs = nowMs;
                tuneCtx.movingToMax = false;
                tuneCtx.lastSwitchUs = micros();
                tuneCtx.currentPeak = -1000.0f;
                tuneCtx.currentValley = 1000.0f;
                tuneCtx.lastProgressMs = nowMs;
                tuneCtx.lastPos = posicion;
                tuneCtx.lastImprovementMs = nowMs;
                // Reset dead-time y fault para permitir oscilación libre
                deadTimeActive = false;
                deadTimeUntil = 0;
                firstMovementAfterStop = true;
                tuningLimitCycle = true;
                sysState.isFaulted = false;
                digitalWrite(PIN_EN, HIGH);
                Serial.println(F("TUNE: En mMax. Iniciando ciclo limite mMax<->mMin..."));
            }

            if (nowMs - tuneCtx.phaseStartMs > TUNE_INIT_TIMEOUT_MS) {
                detener();
                Serial.println(F("TUNE: Timeout alcanzando mMax. Abortando."));
                tuneCtx.phase = TunePhase::IDLE;
                sysMode = SystemMode::OPERATION;
            }
            break;

        case TunePhase::LIMIT_CYCLE: {
            int16_t rawPos = static_cast<int16_t>(filterFeedback.filteredValue);
            int16_t posicion = map(rawPos, cfg.mMin, cfg.mMax, 0, 100);
            posicion = constrain(posicion, 0, 100);

            // Progreso cada 5s
            if (nowMs - tuneCtx.lastProgressMs >= TUNE_PROGRESS_INTERVAL_MS) {
                tuneCtx.lastProgressMs = nowMs;
                Serial.print(F("TUNE: pos=")); Serial.print(posicion);
                Serial.print(F(" dir=")); Serial.print(tuneCtx.movingToMax ? F("->mMax") : F("->mMin"));
                Serial.print(F(" ciclos=")); Serial.println(tuneCtx.cycleCount);
            }

            // Detectar inversión de dirección: si la posición deja de mejorar en la dirección actual
            bool mejorando = false;
            if (tuneCtx.movingToMax) {
                if (posicion > tuneCtx.lastPos) mejorando = true;
            } else {
                if (posicion < tuneCtx.lastPos) mejorando = true;
            }

            if (mejorando) {
                tuneCtx.lastPos = posicion;
                tuneCtx.lastImprovementMs = nowMs;
            } else {
                // No mejora: si pasaron 2s sin mejorar, cambiar dirección
                if (nowMs - tuneCtx.lastImprovementMs > 2000) {
                    registrarCruce(posicion);
                    tuneCtx.movingToMax = !tuneCtx.movingToMax;
                    tuneCtx.lastImprovementMs = nowMs;
                }
            }

            // Mover hacia el tope actual
            if (tuneCtx.movingToMax) {
                mover(TUNE_PWM, true);
            } else {
                mover(TUNE_PWM, false);
            }

            if (nowMs - tuneCtx.phaseStartMs > TUNE_TIMEOUT_MS) {
                detener();
                Serial.println(F("TUNE: Timeout 90s. Abortando."));
                tuneCtx.phase = TunePhase::IDLE;
                sysMode = SystemMode::OPERATION;
                sysState.isFaulted = false;
                integralAccumulator = 0.0f;
                errorAnterior = 0;
                asentado = false;
                tuningLimitCycle = false;
                digitalWrite(PIN_EN, HIGH);
            }
            break;
        }

        case TunePhase::CYCLES_DONE:
            detener();
            tuningLimitCycle = false;
            tuneCtx.phase = TunePhase::CALCULATE;
            break;

        case TunePhase::CALCULATE: {
            if (tuneCtx.cycleCount < TUNE_MIN_CYCLES) {
                Serial.println(F("TUNE: Ciclos insuficientes. Abortando."));
                tuneCtx.phase = TunePhase::IDLE;
                sysMode = SystemMode::OPERATION;
                break;
            }

            // Usar los picos/valles REALES medidos durante la oscilación completa
            // Encontrar el máximo global y mínimo global de todos los ciclos
            float globalPeak = -1000.0f;
            float globalValley = 1000.0f;
            for (uint8_t i = 0; i < tuneCtx.cycleCount; ++i) {
                if (tuneCtx.peaks[i] > globalPeak) globalPeak = tuneCtx.peaks[i];
                if (tuneCtx.valleys[i] < globalValley) globalValley = tuneCtx.valleys[i];
            }

            float amplitudGlobal = (globalPeak - globalValley) / 2.0f;

            // Calcular período promedio usando cruces válidos (período completo = 2 * media ciclo)
            float sumPeriod = 0.0f;
            uint8_t validPeriods = 0;
            for (uint8_t i = 0; i < tuneCtx.cycleCount; ++i) {
                if (tuneCtx.periods[i] > 0.0f && tuneCtx.periods[i] < 100.0f) {
                    sumPeriod += tuneCtx.periods[i];
                    ++validPeriods;
                }
            }

            // Validación MUY permisiva: si oscilamos entre límites reales, aceptamos
            if (validPeriods == 0 || amplitudGlobal < 5.0f) {
                Serial.println(F("TUNE: Oscilacion insuficiente. PID calculado pero no validado."));
                Serial.println(F("Envia SAVEPID para guardar anyway, o CAL para recalibrar."));
                tuneCtx.phase = TunePhase::SAVE_PENDING;
                break;
            }

            float Tu = sumPeriod / static_cast<float>(validPeriods);
            float a  = amplitudGlobal;

            constexpr float H_ESTIMADO = 50.0f;
            constexpr float PI_F = 3.14159265f;
            float Ku = 4.0f * H_ESTIMADO / (PI_F * a);

            float Kp = 0.6f * Ku;
            float Ki = 1.2f * Ku / Tu;
            float Kd = 0.075f * Ku * Tu;

            Kp = clampFloat(Kp, 0.1f, 50.0f);
            Ki = clampFloat(Ki, 0.0f, 20.0f);
            Kd = clampFloat(Kd, 0.0f, 20.0f);

            cfg.kp = Kp;
            cfg.ki = Ki;
            cfg.kd = Kd;

            tuneCtx.Tu = Tu;
            tuneCtx.Ku = Ku;

            Serial.println(F("\n=== AUTO-TUNING COMPLETO ==="));
            Serial.print(F("Rango real: ")); Serial.print(globalValley, 1); Serial.print(F(" - ")); Serial.println(globalPeak, 1);
            Serial.print(F("Amplitud: ")); Serial.print(a, 1); Serial.println(F("%"));
            Serial.print(F("Tu = ")); Serial.print(Tu, 3); Serial.println(F(" s"));
            Serial.print(F("Ku = ")); Serial.println(Ku, 2);
            Serial.print(F("Kp = ")); Serial.println(Kp, 2);
            Serial.print(F("Ki = ")); Serial.println(Ki, 4);
            Serial.print(F("Kd = ")); Serial.println(Kd, 4);

            tuneCtx.phase = TunePhase::SAVE;
            break;
        }

        case TunePhase::SAVE_PENDING: {
            // PID calculado pero no validado - espera SAVEPID o CAL
            break;
        }

        case TunePhase::SAVE: {
            cfg.cv = MAGIC_NUMBER;
            if (!eepromPutSafe(0, cfg)) { Serial.println(F("EEPROM write failed!")); }
            Serial.println(F("Valores guardados en EEPROM."));
            Serial.println(F("Envie CAL para recalibrar limites, o RST para operacion normal."));

            tuneCtx.phase = TunePhase::IDLE;
            sysMode = SystemMode::OPERATION;
            calState = CalState::IDLE;
            break;
        }
    }
}

static void registrarCruce(int16_t posicion) {
    uint32_t nowUs = micros();

    if (tuneCtx.firstSwitchUs == 0) {
        tuneCtx.firstSwitchUs = nowUs;
        tuneCtx.lastSwitchUs = nowUs;
        tuneCtx.currentPeak = -1000.0f;
        tuneCtx.currentValley = 1000.0f;
        return;
    }

    float dt = static_cast<float>(static_cast<int32_t>(nowUs - tuneCtx.lastSwitchUs)) / 1000000.0f;
    tuneCtx.lastSwitchUs = nowUs;

    if (dt > 0.005f && dt < 10.0f) {
        if (tuneCtx.cycleCount < 8) {
            tuneCtx.periods[tuneCtx.cycleCount] = dt * 2.0f;
            tuneCtx.peaks[tuneCtx.cycleCount] = tuneCtx.currentPeak;
            tuneCtx.valleys[tuneCtx.cycleCount] = tuneCtx.currentValley;
        }
        ++tuneCtx.cycleCount;

        Serial.print(F("."));
    }

    tuneCtx.currentPeak = -1000.0f;
    tuneCtx.currentValley = 1000.0f;

    if (tuneCtx.cycleCount >= TUNE_MIN_CYCLES) {
        tuneCtx.phase = TunePhase::CYCLES_DONE;
        Serial.println(F("\nTUNE: Ciclos suficientes."));
    }
}

static void tickOperation() {
    if (sysState.isFaulted) { return; }
    if (cfg.cv != MAGIC_NUMBER) { return; }

    uint32_t nowMs = millis();

    int16_t rOp = static_cast<int16_t>(filterPedal.filteredValue);
    int16_t rFe = static_cast<int16_t>(filterFeedback.filteredValue);

    int16_t setpoint = map(rOp, cfg.pMin, cfg.pMax, 0, 100);
    int16_t posicion = map(rFe, cfg.mMin, cfg.mMax, 0, 100);

    setpoint = constrain(setpoint, 0, 100);
    posicion = constrain(posicion, 0, 100);

    int16_t error = static_cast<int16_t>(setpoint - posicion);

    if (asentado) {
        if (abs(static_cast<int>(error)) > static_cast<int16_t>(UMBRAL_REACTIVACION)) {
            asentado = false;
            lastPidTime = micros();
            // Misma razon que primerCicloTrasHueco mas abajo: errorAnterior quedo
            // en 0 (stale) durante todo el tiempo asentado, sin pasar por
            // pidCompute(). Sembrarlo con el error actual anula la derivada
            // espuria del primer ciclo tras despertar.
            errorAnterior = error;
        }
    }

    if (!asentado) {
        if (inDeadZone(error)) {
            if (asentadoTimer == 0) {
                asentadoTimer = nowMs;
            } else if (nowMs - asentadoTimer >= TIEMPO_ASENTAMIENTO_MS) {
                detener();
                integralAccumulator = 0.0f;
                errorAnterior = 0;
                asentado = true;
                asentadoTimer = 0;
                return;
            }
        } else {
            asentadoTimer = 0;
        }

        uint32_t nowUs = micros();
        float Ts = static_cast<float>(static_cast<int32_t>(nowUs - lastPidTime)) / 1000000.0f;
        // Ts invalido/hueco largo (>100ms) = primer ciclo real tras un reset o una
        // pausa (ej. toda una sesion de CALIBRATION). errorAnterior pudo haber
        // quedado en 0 mientras el error actual ya es grande (pedal movido durante
        // la pausa) -- derivada=(errorActual-0)/0.01 satura el PID a full PWM de
        // arranque sin que el pedal lo haya pedido asi. Sembrar errorAnterior con
        // el error actual solo este ciclo anula la derivada espuria sin tocar el
        // filtrado normal de ciclos siguientes.
        bool primerCicloTrasHueco = (Ts <= 0.0f || Ts > 0.1f);
        if (primerCicloTrasHueco) { Ts = 0.01f; }
        lastPidTime = nowUs;

        bool direccionHaciaMax = (error > 0);
        bool enLimiteMecanico = false;

        if (!inDeadZone(error)) {
            // Evaluacion de envolvente de corriente en extremos (Prioridad 1)
            uint16_t curVal = static_cast<uint16_t>(filterCurrent.filteredValue);
            uint16_t thMax  = endpointTripThreshold(cfg.iLimMax);
            uint16_t thMin  = endpointTripThreshold(cfg.iLimMin);

            EndpointAction actMax = endpointGuardStep(guardMax, curVal, thMax, direccionHaciaMax, nowMs);
            EndpointAction actMin = endpointGuardStep(guardMin, curVal, thMin, !direccionHaciaMax, nowMs);

            if (actMax == EP_SAFE_STATE || actMin == EP_SAFE_STATE) {
                safeState();
                Serial.println(F("CRITICAL: LIMITE CORRIENTE ENDPOINT PERSISTENTE (>200ms). SafeState activado."));
                return;
            }

            bool bloqueadoPorCorriente = false;
            if (direccionHaciaMax && (actMax == EP_CUT_PWM_HOLD)) {
                detener();
                integralAccumulator = 0.0f;
                errorAnterior = 0;
                bloqueadoPorCorriente = true;
            } else if (!direccionHaciaMax && (actMin == EP_CUT_PWM_HOLD)) {
                detener();
                integralAccumulator = 0.0f;
                errorAnterior = 0;
                bloqueadoPorCorriente = true;
            }

            // Evaluacion de limites de posicion por software (Prioridad 2)
            if (!bloqueadoPorCorriente) {
                if (direccionHaciaMax && positionLimitReached(rFe, cfg.mMax, cfg.mMin)) {
                    detener();
                    integralAccumulator = 0.0f;
                    errorAnterior = 0;
                    enLimiteMecanico = true;
                } else if (!direccionHaciaMax && positionLimitReached(rFe, cfg.mMin, cfg.mMax)) {
                    detener();
                    integralAccumulator = 0.0f;
                    errorAnterior = 0;
                    enLimiteMecanico = true;
                }
            } else {
                enLimiteMecanico = true;
            }
        } else {
            // En zona muerta: actualizar guardias indicando no avance
            uint16_t curVal = static_cast<uint16_t>(filterCurrent.filteredValue);
            endpointGuardStep(guardMax, curVal, endpointTripThreshold(cfg.iLimMax), false, nowMs);
            endpointGuardStep(guardMin, curVal, endpointTripThreshold(cfg.iLimMin), false, nowMs);
        }

        if (!enLimiteMecanico) {
            PidInput pidIn;
            pidIn.errorActual = error;
            pidIn.errorAnterior = primerCicloTrasHueco ? error : errorAnterior;
            pidIn.integralAccumulator = integralAccumulator;
            pidIn.Ts = Ts;
            pidIn.kp = cfg.kp;
            pidIn.ki = cfg.ki;
            pidIn.kd = cfg.kd;

            PidOutput pidOut;
            pidCompute(pidIn, pidOut);

            integralAccumulator = pidOut.integralAccumulator;
            errorAnterior = pidOut.errorAnterior;

            if (pidOut.deberiaDetener) {
                detener();
            } else {
                // Frenado anticipado: reduce el PWM del PID a medida que rFe se
                // acerca a cfg.mMax/cfg.mMin, para que el actuador se asiente en
                // el limite sin cruzarlo por inercia (no hay finales de carrera
                // fisicos, ver signal_loss.h). El corte abrupto duro de mas arriba
                // (rFe >= cfg.mMax / rFe <= cfg.mMin) queda intacto como respaldo;
                // esto es una capa adicional que actua antes de que haga falta.
                int16_t limitPos = direccionHaciaMax ? cfg.mMax : cfg.mMin;
                int16_t oppositePos = direccionHaciaMax ? cfg.mMin : cfg.mMax;
                uint8_t vFrenado = calculatePredictiveBraking(rFe, limitPos, oppositePos,
                                                                pidOut.vel, /*isCalibration=*/false);
                if (vFrenado == 0) {
                    detener();
                } else {
                    mover(vFrenado, direccionHaciaMax);
                }
            }
        }
    }

    static uint32_t reportTimer = 0;
    if (nowMs - reportTimer > 250) {
        Serial.print(F("SetP:")); Serial.print(setpoint);
        Serial.print(F(" Act:")); Serial.print(posicion);
        Serial.print(F(" Err:")); Serial.print(error);
        if (asentado) { Serial.print(F(" [ASENTADO]")); }
        Serial.print(F(" Kp:")); Serial.print(cfg.kp, 1);
        Serial.print(F(" Ki:")); Serial.print(cfg.ki, 2);
        Serial.print(F(" Kd:")); Serial.print(cfg.kd, 2);
        Serial.print(F(" A1raw:")); Serial.print(lastRawFeedback);
        Serial.print(F(" OCR1A(L):")); Serial.print(OCR1A);
        Serial.print(F(" OCR1B(R):")); Serial.println(OCR1B);
        reportTimer = nowMs;
    }
}

static void resetFault() {
    sysState.isFaulted = false;
    integralAccumulator = 0.0f;
    errorAnterior = 0;
    asentado = false;
    pedalOutOfRangeSince = 0;
    feedbackOutOfRangeSince = 0;
    guardMax.state = EP_NORMAL;
    guardMax.brakeStartMs = 0;
    guardMin.state = EP_NORMAL;
    guardMin.brakeStartMs = 0;
    digitalWrite(PIN_EN, HIGH);
    Serial.println(F("Fallo reseteado. Sistema listo."));
}

static void comandoSETMAXVAL(const char* arg) {
    if (!cmdHasEnter) {
        Serial.println(F("SETMAXVAL requiere Enter al final. No ejecutado."));
        return;
    }
    if (sysMode != SystemMode::OPERATION || cfg.cv != MAGIC_NUMBER) {
        Serial.println(F("SETMAXVAL solo en OPERATION con calibracion guardada."));
        return;
    }
    if (sysState.isFaulted) {
        Serial.println(F("SETMAXVAL rechazado: sistema en falla. Envie RST primero."));
        return;
    }
    if (sysState.currentDirection != ActuatorDirection::STOP) {
        Serial.println(F("SETMAXVAL rechazado: actuador en movimiento. Espere a que se detenga."));
        return;
    }

    char* endPtr = nullptr;
    long parsed = strtol(arg, &endPtr, 10);
    if ((endPtr == arg) || (*endPtr != '\0') || (parsed < -32768L) || (parsed > 32767L)) {
        Serial.println(F("Uso: SETMAXVAL <valor ADC 0-1023>  (ej. SETMAXVAL 275)"));
        return;
    }

    int16_t newMax = static_cast<int16_t>(parsed);
    int16_t curPos = static_cast<int16_t>(filterFeedback.filteredValue);
    uint8_t res = validateMaxAdjust(newMax, cfg.mMin, cfg.mMax, curPos);
    if (res != MAX_ADJUST_OK) {
        Serial.print(F("SETMAXVAL RECHAZADO: "));
        switch (res) {
            case MAX_ADJUST_ERR_RANGE:  Serial.println(F("fuera de 0-1023.")); break;
            case MAX_ADJUST_ERR_SPAN:   Serial.println(F("recorrido contra mMin < 50 cuentas.")); break;
            case MAX_ADJUST_ERR_FLIP:   Serial.println(F("invertiria la orientacion del pote.")); break;
            case MAX_ADJUST_ERR_DELTA:  Serial.println(F("cambio > 150 cuentas por ajuste (¿typo?). Ajuste en pasos.")); break;
            default:                    Serial.println(F("el actuador esta en/mas alla del nuevo mMax. Muevalo antes con el pedal.")); break;
        }
        return;
    }

    int16_t oldMax = cfg.mMax;
    cfg.mMax = newMax;
    if (!eepromPutSafe(0, cfg)) {
        cfg.mMax = oldMax;
        Serial.println(F("EEPROM write failed! mMax NO modificado."));
        return;
    }
    // La posicion en % cambia con el nuevo rango: arrancar el PID limpio.
    integralAccumulator = 0.0f;
    errorAnterior = 0;
    asentado = false;
    Serial.print(F("mMax ")); Serial.print(oldMax);
    Serial.print(F(" -> ")); Serial.print(cfg.mMax);
    Serial.println(F(" guardado en EEPROM."));
}

static void procesarComando() {
    if (strncmp(cmdBuffer, "SETMAXVAL ", 10) == 0) {
        comandoSETMAXVAL(cmdBuffer + 10);
        return;
    }
    if (strcmp(cmdBuffer, "CAL") == 0) {
        iniciarCalibracion();
        return;
    }
    if (strcmp(cmdBuffer, "ACAL") == 0) {
        // Permitir auto-calibración siempre (incluso si ya está calibrado)
        Serial.println(F("Iniciando auto-calibracion completa..."));
        iniciarAutoCalibracion();
        return;
    }
    if (strcmp(cmdBuffer, "RST") == 0) {
        resetFault();
        return;
    }
    if (strcmp(cmdBuffer, "OCAL") == 0) {
        extern void oc_calibrate(void);
        oc_calibrate();
        Serial.println(F("[OC] Recalibracion iniciada..."));
        return;
    }
    if (strcmp(cmdBuffer, "TUNE") == 0) {
        if (cfg.cv != MAGIC_NUMBER && calState != CalState::SAVE_PROMPT) {
            Serial.println(F("Complete la calibracion (CAL) antes de tunear."));
            return;
        }
        iniciarTuning();
        return;
    }
    if (strcmp(cmdBuffer, "STOP") == 0) {
        detener();
        Serial.println(F("Motor detenido por comando."));
        return;
    }
    if (strcmp(cmdBuffer, "DBG") == 0) {
        Serial.println(F("--- DBG ---"));
        Serial.print(F("mode="));        Serial.print(static_cast<uint8_t>(sysMode));
        Serial.print(F(" calState="));   Serial.print(static_cast<uint8_t>(calState));
        Serial.print(F(" faulted="));    Serial.print(sysState.isFaulted ? 1 : 0);
        Serial.print(F(" dir="));        Serial.print(static_cast<uint8_t>(sysState.currentDirection));
        Serial.print(F(" deadTime="));   Serial.println(deadTimeActive ? 1 : 0);
        Serial.print(F("cfg.cv=0x"));    Serial.print(cfg.cv, HEX);
        Serial.print(F(" accelIsFwd=")); Serial.print(cfg.accelIsFwd ? 1 : 0);
        Serial.print(F(" pMin="));       Serial.print(cfg.pMin);
        Serial.print(F(" pMax="));       Serial.print(cfg.pMax);
        Serial.print(F(" mMin="));       Serial.print(cfg.mMin);
        Serial.print(F(" mMax="));       Serial.println(cfg.mMax);
        Serial.print(F("iLimMax="));     Serial.print(cfg.iLimMax);
        Serial.print(F(" (th="));        Serial.print(endpointTripThreshold(cfg.iLimMax));
        Serial.print(F(" grd="));        Serial.print(static_cast<uint8_t>(guardMax.state));
        Serial.print(F(") iLimMin="));   Serial.print(cfg.iLimMin);
        Serial.print(F(" (th="));        Serial.print(endpointTripThreshold(cfg.iLimMin));
        Serial.print(F(" grd="));        Serial.print(static_cast<uint8_t>(guardMin.state));
        Serial.println(F(")"));
        Serial.print(F("rampedVel="));   Serial.print(rampedVel);
        Serial.print(F(" TCCR1A=0x"));   Serial.print(TCCR1A, HEX);
        Serial.print(F(" TCCR1B=0x"));   Serial.print(TCCR1B, HEX);
        Serial.print(F(" ICR1="));       Serial.print(ICR1);
        Serial.print(F(" OCR1A="));      Serial.print(OCR1A);
        Serial.print(F(" OCR1B="));      Serial.println(OCR1B);
        Serial.print(F("DDRB=0x"));      Serial.print(DDRB, HEX);
        Serial.print(F(" PORTB=0x"));    Serial.print(PORTB, HEX);
        Serial.print(F(" PINB=0x"));     Serial.print(PINB, HEX);
        Serial.print(F(" (D8="));        Serial.print((PINB >> 0) & 1);
        Serial.print(F(" D9="));         Serial.print((PINB >> 1) & 1);
        Serial.print(F(" D10="));        Serial.print((PINB >> 2) & 1);
        Serial.println(F(")"));
        Serial.print(F("A2 raw x8:"));
        for (uint8_t i = 0; i < 8; ++i) {
            Serial.print(' ');
            Serial.print(analogRead(PIN_IS_SENSE));
        }
        Serial.println();
        Serial.print(F("oc_cal="));      Serial.print(oc_isCalibrated() ? 1 : 0);
        Serial.print(F(" oc_nominal=")); Serial.print(oc_getNominal());
        Serial.print(F(" oc_sigma="));   Serial.print(oc_getSigma());
        Serial.print(F(" filtCurrent="));Serial.println(static_cast<uint16_t>(filterCurrent.filteredValue));
        return;
    }

    switch (sysMode) {
        case SystemMode::CALIBRATION:
            procesarComandoCal();
            break;
        case SystemMode::TUNING:
            if (strcmp(cmdBuffer, "STOP") == 0) {
                detener();
                tuneCtx.phase = TunePhase::IDLE;
                sysMode = SystemMode::OPERATION;
                Serial.println(F("TUNE abortado por usuario."));
            } else if (strcmp(cmdBuffer, "SAVEPID") == 0) {
                if (tuneCtx.phase == TunePhase::SAVE_PENDING) {
                    cfg.cv = MAGIC_NUMBER;
                    if (!eepromPutSafe(0, cfg)) { Serial.println(F("EEPROM write failed!")); }
                    Serial.println(F("PID guardado en EEPROM (sin validar amplitud)."));
                    Serial.println(F("Envie CAL para recalibrar limites, o RST para operacion normal."));
                    tuneCtx.phase = TunePhase::IDLE;
                    sysMode = SystemMode::OPERATION;
                    calState = CalState::IDLE;
                } else {
                    Serial.println(F("SAVEPID solo valido tras aborto por amplitud."));
                }
            } else {
                Serial.println(F("En TUNE solo se acepta STOP o SAVEPID."));
            }
            break;
        case SystemMode::OPERATION:
            break;
    }
}

static void trimWhitespace(char* str) {
    char* end = str + strlen(str) - 1;
    while (end >= str && (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')) {
        *end = '\0';
        --end;
    }
    char* start = str;
    while (*start == ' ' || *start == '\t') { ++start; }
    if (start != str) { memmove(str, start, strlen(start) + 1); }
}

void procesarSerial() {
    static uint32_t lastCharMs = 0;
    while (Serial.available() > 0) {
        char c = static_cast<char>(Serial.read());
        if (c == '\n' || c == '\r') {
            if (cmdIndex > 0) {
                cmdBuffer[cmdIndex] = '\0';
                ucase(cmdBuffer);
                trimWhitespace(cmdBuffer);
                cmdHasEnter = true;
                procesarComando();
                cmdHasEnter = false;
                cmdIndex = 0;
            }
        } else if (cmdIndex < (sizeof(cmdBuffer) - 1u)) {
            cmdBuffer[cmdIndex] = c;
            ++cmdIndex;
            lastCharMs = millis();
        }
    }
    // Timeout de 5ms en CUALQUIER modo para procesar sin Enter
    if (cmdIndex > 0 && millis() - lastCharMs > 5) {
        cmdBuffer[cmdIndex] = '\0';
        ucase(cmdBuffer);
        trimWhitespace(cmdBuffer);
        procesarComando();
        cmdIndex = 0;
    }
}

void setup() {
    // Capturar causa del reset ANTES de limpiar MCUSR (diagnostico WDT/BOD/EXT/POR).
    uint8_t resetCause = MCUSR;

    // Desactivar watchdog INMEDIATAMENTE (bootloader-safe)
    MCUSR = 0;
    __asm__ __volatile__ ("wdr" ::);
    WDTCSR = (1 << WDCE) | (1 << WDE);
    WDTCSR = 0;

    Serial.begin(115200);
    Serial.print(F("Reset cause (MCUSR): 0x")); Serial.print(resetCause, HEX);
    if (resetCause & (1 << BORF))  { Serial.print(F(" BROWNOUT")); }
    if (resetCause & (1 << WDRF))  { Serial.print(F(" WATCHDOG")); }
    if (resetCause & (1 << EXTRF)) { Serial.print(F(" EXTERNAL")); }
    if (resetCause & (1 << PORF))  { Serial.print(F(" POWER-ON")); }
    Serial.println();

    configurarPinesSinUso();
    initMotorHardware();

    if (!eepromGetSafe(0, cfg)) { Serial.println(F("EEPROM read failed!")); }

    filterPedal.init(static_cast<float>(analogRead(pinPotOp)));
    filterFeedback.init(static_cast<float>(analogRead(pinPotFeed)));
    filterCurrent.init(static_cast<float>(analogRead(PIN_IS_SENSE)));

    lastPidTime = micros();

    pinMode(A2, INPUT);
    oc_loadCalibration();
    if (!oc_isCalibrated()) {
        oc_calibrate();
        uint32_t ocTimeout = millis() + 5000;
        while (!oc_isCalibrated() && millis() < ocTimeout) {
            oc_updateCalibration();
            delayMicroseconds(100);
        }
        if (!oc_isCalibrated()) {
            Serial.println(F("[OC] Timeout calibracion. Sensor A2 desconectado?"));
        }
    }

    if (cfg.cv != MAGIC_NUMBER) {
        cfg = Config{};
        cfg.pMax = 1023;
        cfg.mMax = 1023;
        cfg.accelIsFwd = true;
        cfg.kp = DEFAULT_KP;
        cfg.ki = DEFAULT_KI;
        cfg.kd = DEFAULT_KD;
        cfg.iLimMax = 0;
        cfg.iLimMin = 0;
        iniciarCalibracion();
    } else {
        if (cfg.iLimMax <= 0 || cfg.iLimMax > 1023) {
            cfg.iLimMax = 0;
        }
        if (cfg.iLimMin <= 0 || cfg.iLimMin > 1023) {
            cfg.iLimMin = 0;
        }
        Serial.println(F("Sistema listo. Comandos: CAL RST TUNE"));
        sysMode = SystemMode::OPERATION;
    }

    wdt_enable(WDTO_2S);
}

// Mediana de 3 lecturas consecutivas del mismo canal ADC. El cable de A1
// (feedback) corre junto al del motor/puente H (el pot esta montado en el
// actuador); A0 (pedal) esta lejos, en la cabina -- por eso A1 puede levantar
// un pico de ruido EMI del conmutado PWM que A0 no ve, sin que sea el riel de
// 5V compartido (ratiometrico, no lo explicaria) ni una falla real de señal.
// La mediana descarta un pico puntual sin enmascarar una falla sostenida real
// (cable cortado sigue leyendo mal en las 3 muestras). No cambia el margen ni
// el timeout de checkSignalLoss(), solo la fidelidad de la muestra cruda.
static uint16_t readAdcMedian3(uint8_t pin) {
    uint16_t a = static_cast<uint16_t>(analogRead(pin));
    uint16_t b = static_cast<uint16_t>(analogRead(pin));
    uint16_t c = static_cast<uint16_t>(analogRead(pin));
    if (a > b) { uint16_t t = a; a = b; b = t; }
    if (b > c) { uint16_t t = b; b = c; c = t; }
    if (a > b) { uint16_t t = a; a = b; b = t; }
    return b;
}

void loop() {
    wdt_reset();  // Reset watchdog al inicio de cada loop

    procesarSerial();

    uint16_t rawPedal    = readAdcMedian3(pinPotOp);
    uint16_t rawFeedback = readAdcMedian3(pinPotFeed);
    filterPedal.update(static_cast<float>(rawPedal));
    filterFeedback.update(static_cast<float>(rawFeedback));
    lastRawFeedback = rawFeedback;
    checkSignalLoss(rawPedal, rawFeedback);

    if (deadTimeActive) {
        integralAccumulator = 0.0f;
        errorAnterior = 0;
    }

    static uint32_t lastOcCheck = 0;
    uint32_t now = millis();
    if (now - lastOcCheck >= 5) {
        lastOcCheck = now;
        if (oc_isCalibrated()) {
            oc_checkOverCurrent();
        }
    }

    oc_updateCalibration();

    switch (sysMode) {
        case SystemMode::CALIBRATION:
            if (calState >= CalState::AUTO_FIND_DIR) {
                tickAutoCalibracion();
            } else {
                tickCalibration();
            }
            break;
        case SystemMode::TUNING:
            tickTuning();
            break;
        case SystemMode::OPERATION:
            tickOperation();
            break;
    }

    monitorStallCurrent();
}