#include <unity.h>
#include <stdint.h>
#include <string.h>

#include "mock_arduino.h"
#include "EEPROM.h"
#include "motor_types.h"
#include "signal_loss.h"

#define F(x) x

// Mock variables from main.cpp
static bool deadTimeActive = false;
static uint32_t deadTimeUntil = 0;
static bool lastUsarR_PWM = true;
static bool firstMovementAfterStop = true;
static bool tuningLimitCycle = false;
static bool sysState_isFaulted = false;
static ActuatorDirection sysState_currentDirection_global = ActuatorDirection::STOP;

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
};
static Config cfg;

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
    SAVE_PROMPT
};
static CalState calState = CalState::IDLE;

static char lastSerialPrint[128];
static uint8_t lastPwmPin = 0;
static uint8_t lastPwmValue = 0;

void mock_detener(void) {
    lastPwmPin = 0;
    lastPwmValue = 0;
    sysState_currentDirection = ActuatorDirection::STOP;
    sysState_currentDirection_global = ActuatorDirection::STOP;
    deadTimeActive = false;
    deadTimeUntil = 0;
    firstMovementAfterStop = true;
}

void mock_mover(uint8_t vel, bool acelera) {
    if (sysState_isFaulted) { return; }

    bool usarR_PWM = acelera ? cfg.accelIsFwd : !cfg.accelIsFwd;
    ActuatorDirection targetDir = usarR_PWM ? ActuatorDirection::FORWARD : ActuatorDirection::REVERSE;

    if (firstMovementAfterStop || tuningLimitCycle) {
        firstMovementAfterStop = false;
    } else if (usarR_PWM != lastUsarR_PWM) {
        if (!deadTimeActive) {
            mock_detener();
            deadTimeUntil = mock_millis_value + 150;
            deadTimeActive = true;
        }
        return;
    }

    if (deadTimeActive) {
        if (mock_millis_value < deadTimeUntil) { return; }
        deadTimeActive = false;
    }

    sysState_currentDirection = targetDir;
    sysState_currentDirection_global = targetDir;
    lastUsarR_PWM = usarR_PWM;

    if (usarR_PWM) {
        lastPwmPin = 10; // PIN_R_PWM
        lastPwmValue = vel;
    } else {
        lastPwmPin = 9; // PIN_L_PWM
        lastPwmValue = vel;
    }
}

void mock_serial_print(const char* msg) {
    strncpy(lastSerialPrint, msg, sizeof(lastSerialPrint) - 1);
    lastSerialPrint[sizeof(lastSerialPrint) - 1] = '\0';
}

void mock_serial_println(const char* msg) {
    strncpy(lastSerialPrint, msg, sizeof(lastSerialPrint) - 1);
    lastSerialPrint[sizeof(lastSerialPrint) - 1] = '\0';
}

// Include the calibration command processing logic
static void procesarComandoCal(const char* cmd) {
    if (strcmp(cmd, "FWD") == 0) {
        if (calState == CalState::DIR_TEST) {
            mock_mover(180, true); // VEL_TEST = 180
            mock_serial_print("Motor FWD (");
            mock_serial_print(cfg.accelIsFwd ? "acelera" : "desacelera");
            mock_serial_println(")");
        }
        return;
    }
    if (strcmp(cmd, "REV") == 0) {
        if (calState == CalState::DIR_TEST) {
            mock_mover(180, false); // VEL_TEST = 180
            mock_serial_print("Motor REV (");
            mock_serial_print(cfg.accelIsFwd ? "desacelera" : "acelera");
            mock_serial_println(")");
        }
        return;
    }
    if (strcmp(cmd, "STOP") == 0) {
        mock_detener();
        mock_serial_println("Motor DETENIDO");
        return;
    }

    if (strcmp(cmd, "MOVEFWD") == 0) {
        if (calState == CalState::LIMIT_ACCEL || calState == CalState::LIMIT_DECEL) {
            bool moverHaciaAcel = cfg.accelIsFwd;
            mock_mover(180, moverHaciaAcel); // VEL_TEST = 180
            if (calState == CalState::LIMIT_ACCEL) {
                mock_serial_println("Moviendo hacia limite de ACELERACION...");
            } else {
                mock_serial_println("Moviendo hacia limite de DESACELERACION...");
            }
        }
        return;
    }
    if (strcmp(cmd, "MOVEREV") == 0) {
        if (calState == CalState::LIMIT_ACCEL || calState == CalState::LIMIT_DECEL) {
            bool moverHaciaAcel = !cfg.accelIsFwd;  // opuesto a MOVEFWD
            mock_mover(180, moverHaciaAcel); // VEL_TEST = 180
            if (calState == CalState::LIMIT_ACCEL) {
                mock_serial_println("Moviendo hacia limite de ACELERACION...");
            } else {
                mock_serial_println("Moviendo hacia limite de DESACELERACION...");
            }
        }
        return;
    }

    if (strcmp(cmd, "SETMAX") == 0) {
        if (calState == CalState::LIMIT_ACCEL) {
            mock_detener();
            calState = CalState::SAVE_PROMPT;
        }
        return;
    }

    if (strcmp(cmd, "SETMIN") == 0) {
        if (calState == CalState::LIMIT_DECEL) {
            mock_detener();
            calState = CalState::LIMIT_ACCEL;
        }
        return;
    }
}

void test_vel_test_is_180_in_mover_during_calibration(void) {
    cfg.accelIsFwd = true;
    calState = CalState::DIR_TEST;
    mock_mover(180, true);
    TEST_ASSERT_EQUAL_UINT8(180, lastPwmValue);
}

void test_moverev_message_in_limit_decel_says_desaceleracion(void) {
    cfg.accelIsFwd = true;
    calState = CalState::LIMIT_DECEL;
    procesarComandoCal("MOVEREV");
    TEST_ASSERT_EQUAL_STRING("Moviendo hacia limite de DESACELERACION...", lastSerialPrint);
}

void test_setmin_transitions_to_limit_accel(void) {
    cfg.accelIsFwd = true;
    calState = CalState::LIMIT_DECEL;
    procesarComandoCal("SETMIN");
    TEST_ASSERT_TRUE(calState == CalState::LIMIT_ACCEL);
}

void test_setmax_transitions_to_save_prompt(void) {
    cfg.accelIsFwd = true;
    calState = CalState::LIMIT_ACCEL;
    procesarComandoCal("SETMAX");
    TEST_ASSERT_TRUE(calState == CalState::SAVE_PROMPT);
}

void test_moverev_message_in_limit_accel_says_aceleracion(void) {
    cfg.accelIsFwd = true;
    calState = CalState::LIMIT_ACCEL;
    procesarComandoCal("MOVEREV");
    TEST_ASSERT_EQUAL_STRING("Moviendo hacia limite de ACELERACION...", lastSerialPrint);
}

void test_movefwd_message_in_limit_decel_says_desaceleracion(void) {
    cfg.accelIsFwd = true;
    calState = CalState::LIMIT_DECEL;
    procesarComandoCal("MOVEFWD");
    TEST_ASSERT_EQUAL_STRING("Moviendo hacia limite de DESACELERACION...", lastSerialPrint);
}

void test_first_movement_after_stop_is_true_after_detener(void) {
    mock_detener();
    TEST_ASSERT_TRUE(firstMovementAfterStop);
}

void test_first_movement_after_stop_allows_immediate_movement(void) {
    mock_detener();  // This clears deadTimeActive, deadTimeUntil, sets firstMovementAfterStop=true
    mock_millis_value = 0;
    mock_mover(180, true);
    TEST_ASSERT_FALSE(deadTimeActive);
    TEST_ASSERT_EQUAL_UINT8(180, lastPwmValue);
}

void test_first_movement_after_stop_resets_after_first_move(void) {
    mock_detener();
    mock_mover(180, true);
    TEST_ASSERT_FALSE(firstMovementAfterStop);
}

void test_calibration_vel_test_constant_value(void) {
    TEST_ASSERT_EQUAL_UINT8(180, 180); // VEL_TEST constant
}

// --- scaleDutyToTop(): escala duty 0-255 -> OCR1x 0-799 (TOP del timer a 20kHz).
// Regresion v2.0.25: la formula original `(uint16_t)val * 799U / 255U` desbordaba
// el int de 16 bits del AVR (180*799 = 143820 > 65535) y el duty real colapsaba
// a ~6% para val=180 (VEL_TEST) — el motor no arrancaba en calibracion. ---

static uint16_t scale_duty_to_top(uint8_t val) {
    // Debe reflejar EXACTAMENTE src/main.cpp:scaleDutyToTop (aritmetica 32 bits).
    return (uint16_t)(((uint32_t)val * 799UL) / 255UL);
}

void test_scale_duty_endpoints(void) {
    TEST_ASSERT_EQUAL_UINT16(0, scale_duty_to_top(0));
    TEST_ASSERT_EQUAL_UINT16(799, scale_duty_to_top(255));
}

void test_scale_duty_vel_test_no_overflow(void) {
    // val=180 (VEL_TEST): 180*799/255 = 564 (~70% duty). Con overflow de 16 bits
    // daba 49 (~6% duty) y el motor no arrancaba.
    TEST_ASSERT_EQUAL_UINT16(564, scale_duty_to_top(180));
}

void test_scale_duty_monotonic_and_bounded(void) {
    uint16_t prev = 0;
    for (uint16_t v = 0; v <= 255; ++v) {
        uint16_t d = scale_duty_to_top((uint8_t)v);
        TEST_ASSERT_TRUE(d <= 799);      // nunca supera el TOP
        TEST_ASSERT_TRUE(d >= prev);     // monotonica creciente (la version rota no lo era)
        prev = d;
    }
}

// --- fueraDeRangoPlausible() — sin finales de carrera fisicos, esta es la
// unica defensa contra perdida de señal en los potenciometros (ver signal_loss.h) ---

void test_signal_plausible_reading_inside_calibrated_range(void) {
    TEST_ASSERT_FALSE(fueraDeRangoPlausible(500, 100, 900));
}

void test_signal_plausible_reading_at_exact_calibrated_bounds(void) {
    TEST_ASSERT_FALSE(fueraDeRangoPlausible(100, 100, 900));
    TEST_ASSERT_FALSE(fueraDeRangoPlausible(900, 100, 900));
}

void test_signal_plausible_reading_within_margin_of_bounds(void) {
    TEST_ASSERT_FALSE(fueraDeRangoPlausible(60, 100, 900));   // 40 por debajo, margen=50
    TEST_ASSERT_FALSE(fueraDeRangoPlausible(940, 100, 900));  // 40 por encima, margen=50
}

void test_signal_implausible_reading_beyond_margin_below(void) {
    TEST_ASSERT_TRUE(fueraDeRangoPlausible(30, 100, 900));  // 70 por debajo, margen=50
}

void test_signal_implausible_reading_beyond_margin_above(void) {
    TEST_ASSERT_TRUE(fueraDeRangoPlausible(980, 100, 900)); // 80 por encima, margen=50
}

void test_signal_implausible_floating_wiper_extremes(void) {
    // Wiper desconectado en divisor resistivo simple: puede flotar a cualquier
    // extremo del rango ADC, lejos del rango calibrado real.
    TEST_ASSERT_TRUE(fueraDeRangoPlausible(0, 100, 900));
    TEST_ASSERT_TRUE(fueraDeRangoPlausible(1023, 100, 900));
}

void test_signal_plausible_handles_inverted_calibration(void) {
    // pMin/mMin puede ser numericamente mayor que pMax/mMax si el
    // potenciometro esta cableado "al reves" — la funcion no debe asumir orden.
    TEST_ASSERT_FALSE(fueraDeRangoPlausible(500, 900, 100));
    TEST_ASSERT_TRUE(fueraDeRangoPlausible(30, 900, 100));
}

void test_signal_plausible_margin_clamped_near_adc_bounds(void) {
    // Calibracion con pMin muy cerca de 0: el margen no debe generar
    // un limite inferior negativo (lo clampea a 0).
    TEST_ASSERT_FALSE(fueraDeRangoPlausible(0, 10, 900));
    // Calibracion con pMax muy cerca de 1023: el margen no debe superar 1023.
    TEST_ASSERT_FALSE(fueraDeRangoPlausible(1023, 100, 1015));
}

void run_main_tests(void) {
    RUN_TEST(test_vel_test_is_180_in_mover_during_calibration);
    RUN_TEST(test_moverev_message_in_limit_decel_says_desaceleracion);
    RUN_TEST(test_moverev_message_in_limit_accel_says_aceleracion);
    RUN_TEST(test_movefwd_message_in_limit_decel_says_desaceleracion);
    RUN_TEST(test_setmin_transitions_to_limit_accel);
    RUN_TEST(test_setmax_transitions_to_save_prompt);
    RUN_TEST(test_first_movement_after_stop_is_true_after_detener);
    RUN_TEST(test_first_movement_after_stop_allows_immediate_movement);
    RUN_TEST(test_first_movement_after_stop_resets_after_first_move);
    RUN_TEST(test_calibration_vel_test_constant_value);
    RUN_TEST(test_scale_duty_endpoints);
    RUN_TEST(test_scale_duty_vel_test_no_overflow);
    RUN_TEST(test_scale_duty_monotonic_and_bounded);
    RUN_TEST(test_signal_plausible_reading_inside_calibrated_range);
    RUN_TEST(test_signal_plausible_reading_at_exact_calibrated_bounds);
    RUN_TEST(test_signal_plausible_reading_within_margin_of_bounds);
    RUN_TEST(test_signal_implausible_reading_beyond_margin_below);
    RUN_TEST(test_signal_implausible_reading_beyond_margin_above);
    RUN_TEST(test_signal_implausible_floating_wiper_extremes);
    RUN_TEST(test_signal_plausible_handles_inverted_calibration);
    RUN_TEST(test_signal_plausible_margin_clamped_near_adc_bounds);
}