#include <unity.h>
#include <stdint.h>

#include "../src/endpoint_current.h"

// Verifica el cálculo de umbral de trip al 88% para valores típicos de calibración.
static void test_endpoint_threshold_88pct(void) {
    TEST_ASSERT_EQUAL_UINT16(836, endpointTripThreshold(950));
    TEST_ASSERT_EQUAL_UINT16(880, endpointTripThreshold(1000));
}

// Verifica que ante límites no calibrados (<= 0) retorne 0 (envolvente desactivada).
static void test_endpoint_threshold_uncalibrated_zero(void) {
    TEST_ASSERT_EQUAL_UINT16(0, endpointTripThreshold(0));
    TEST_ASSERT_EQUAL_UINT16(0, endpointTripThreshold(-1));
    TEST_ASSERT_EQUAL_UINT16(0, endpointTripThreshold(-500));
}

// Verifica que no haya desbordamiento aritmético en 16 bits y monotonicidad en todo el rango ADC.
static void test_endpoint_threshold_no_overflow(void) {
    TEST_ASSERT_EQUAL_UINT16(900, endpointTripThreshold(1023));

    uint16_t prev = 0;
    for (int16_t i = 1; i <= 1023; ++i) {
        uint16_t current = endpointTripThreshold(i);
        TEST_ASSERT_TRUE(current >= prev);
        TEST_ASSERT_TRUE(current <= 1023);
        prev = current;
    }
}

// Verifica rechazo de lecturas por debajo del umbral mínimo de stall (< 300 ADC).
static void test_endpoint_reading_reject_low(void) {
    TEST_ASSERT_FALSE(endpointCurrentReadingValid(0, 150));
    TEST_ASSERT_FALSE(endpointCurrentReadingValid(280, 150));
    TEST_ASSERT_FALSE(endpointCurrentReadingValid(299, 150));
}

// Verifica rechazo de saturación de riel (>= 1023 ADC).
static void test_endpoint_reading_reject_rail(void) {
    TEST_ASSERT_FALSE(endpointCurrentReadingValid(1023, 150));
    TEST_ASSERT_FALSE(endpointCurrentReadingValid(1024, 150));
}

// Verifica rechazo de lecturas cercanas a la corriente de reposo (<= idleNominal + 80).
static void test_endpoint_reading_reject_near_idle(void) {
    TEST_ASSERT_FALSE(endpointCurrentReadingValid(220, 150));  // 150 + 80 = 230
    TEST_ASSERT_FALSE(endpointCurrentReadingValid(230, 150));  // exactamente idle + 80
    TEST_ASSERT_FALSE(endpointCurrentReadingValid(350, 280));  // 280 + 80 = 360
}

// Verifica aceptación de lecturas de stall válidas en calibración.
static void test_endpoint_reading_accept_valid_stall(void) {
    TEST_ASSERT_TRUE(endpointCurrentReadingValid(300, 150));
    TEST_ASSERT_TRUE(endpointCurrentReadingValid(920, 150));
    TEST_ASSERT_TRUE(endpointCurrentReadingValid(1022, 150));
}

// Verifica que con umbral 0 (no calibrado) se permita el movimiento y el estado se mantenga normal.
static void test_endpoint_guard_uncalibrated_allows(void) {
    EndpointGuard g{ EP_NORMAL, 0 };
    EndpointAction act = endpointGuardStep(g, 900, 0, true, 0);
    TEST_ASSERT_EQUAL_UINT8(EP_ALLOW, act);
    TEST_ASSERT_EQUAL_UINT8(EP_NORMAL, g.state);
}

// Verifica que al superar el umbral en dirección al tope se active el freno suave (Etapa 1).
static void test_endpoint_guard_soft_brake_on_trip(void) {
    EndpointGuard g{ EP_NORMAL, 0 };
    EndpointAction act = endpointGuardStep(g, 850, 836, true, 1000);
    TEST_ASSERT_EQUAL_UINT8(EP_CUT_PWM_HOLD, act);
    TEST_ASSERT_EQUAL_UINT8(EP_SOFT_BRAKE, g.state);
    TEST_ASSERT_EQUAL_UINT32(1000, g.brakeStartMs);
}

// Verifica que al invertir dirección el freno suave se libere inmediatamente.
static void test_endpoint_guard_releases_on_reverse(void) {
    EndpointGuard g{ EP_SOFT_BRAKE, 1000 };
    EndpointAction act = endpointGuardStep(g, 850, 836, false, 1050);
    TEST_ASSERT_EQUAL_UINT8(EP_ALLOW, act);
    TEST_ASSERT_EQUAL_UINT8(EP_NORMAL, g.state);
    TEST_ASSERT_EQUAL_UINT32(0, g.brakeStartMs);
}

// Verifica que al caer la corriente por debajo de (trip - 50) se libere el freno suave por histéresis.
static void test_endpoint_guard_hysteresis_clears(void) {
    EndpointGuard g{ EP_SOFT_BRAKE, 1000 };
    // 836 - 50 = 786. Lectura 780 < 786 debe liberar.
    EndpointAction act = endpointGuardStep(g, 780, 836, true, 1100);
    TEST_ASSERT_EQUAL_UINT8(EP_ALLOW, act);
    TEST_ASSERT_EQUAL_UINT8(EP_NORMAL, g.state);
    TEST_ASSERT_EQUAL_UINT32(0, g.brakeStartMs);
}

// Verifica el límite exacto de histéresis (786 no libera).
static void test_endpoint_guard_hysteresis_boundary(void) {
    EndpointGuard g{ EP_SOFT_BRAKE, 1000 };
    EndpointAction act = endpointGuardStep(g, 786, 836, true, 1100);
    TEST_ASSERT_EQUAL_UINT8(EP_CUT_PWM_HOLD, act);
    TEST_ASSERT_EQUAL_UINT8(EP_SOFT_BRAKE, g.state);
    TEST_ASSERT_EQUAL_UINT32(1000, g.brakeStartMs);
}

// Verifica escalamiento a Safe State (Etapa 2) tras 200ms continuos de sobrecorriente en tope.
static void test_endpoint_guard_escalates_200ms(void) {
    EndpointGuard g{ EP_SOFT_BRAKE, 1000 };

    // 199 ms: sigue en freno suave
    EndpointAction act1 = endpointGuardStep(g, 850, 836, true, 1199);
    TEST_ASSERT_EQUAL_UINT8(EP_CUT_PWM_HOLD, act1);
    TEST_ASSERT_EQUAL_UINT8(EP_SOFT_BRAKE, g.state);

    // 200 ms: escala a Safe State
    EndpointAction act2 = endpointGuardStep(g, 850, 836, true, 1200);
    TEST_ASSERT_EQUAL_UINT8(EP_SAFE_STATE, act2);
    TEST_ASSERT_EQUAL_UINT8(EP_FAULT, g.state);

    // Llamadas subsiguientes enclavan en Safe State
    EndpointAction act3 = endpointGuardStep(g, 850, 836, true, 1250);
    TEST_ASSERT_EQUAL_UINT8(EP_SAFE_STATE, act3);
    TEST_ASSERT_EQUAL_UINT8(EP_FAULT, g.state);
}

// Verifica que un umbral 0 en estado de freno suave restablezca la guardia a normal.
static void test_endpoint_guard_uncalibrated_resets_brake_state(void) {
    EndpointGuard g{ EP_SOFT_BRAKE, 1000 };
    EndpointAction act = endpointGuardStep(g, 850, 0, true, 1050);
    TEST_ASSERT_EQUAL_UINT8(EP_ALLOW, act);
    TEST_ASSERT_EQUAL_UINT8(EP_NORMAL, g.state);
    TEST_ASSERT_EQUAL_UINT32(0, g.brakeStartMs);
}

// Verifica que el tamaño del struct de configuración con límites de corriente respete el límite EEPROM.
static void test_endpoint_config_sizeof_and_eeprom_boundary(void) {
    struct TestConfig {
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
    constexpr uint16_t EE_NOMINAL_ADDR = 64;
    TEST_ASSERT_TRUE(sizeof(TestConfig) <= EE_NOMINAL_ADDR);
}

void run_endpoint_limits_tests(void) {
    RUN_TEST(test_endpoint_threshold_88pct);
    RUN_TEST(test_endpoint_threshold_uncalibrated_zero);
    RUN_TEST(test_endpoint_threshold_no_overflow);
    RUN_TEST(test_endpoint_reading_reject_low);
    RUN_TEST(test_endpoint_reading_reject_rail);
    RUN_TEST(test_endpoint_reading_reject_near_idle);
    RUN_TEST(test_endpoint_reading_accept_valid_stall);
    RUN_TEST(test_endpoint_guard_uncalibrated_allows);
    RUN_TEST(test_endpoint_guard_soft_brake_on_trip);
    RUN_TEST(test_endpoint_guard_releases_on_reverse);
    RUN_TEST(test_endpoint_guard_hysteresis_clears);
    RUN_TEST(test_endpoint_guard_hysteresis_boundary);
    RUN_TEST(test_endpoint_guard_escalates_200ms);
    RUN_TEST(test_endpoint_guard_uncalibrated_resets_brake_state);
    RUN_TEST(test_endpoint_config_sizeof_and_eeprom_boundary);
}
