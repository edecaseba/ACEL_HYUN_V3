#include <unity.h>
#include <stdint.h>

#include "../src/predictive_braking.h"

void test_freno_predictivo_operacion_lejos_no_interfiere(void) {
    int16_t mMax = 800;
    TEST_ASSERT_EQUAL_UINT8(200, calculatePredictiveBraking(700, mMax, true, 200, false));
}

void test_freno_predictivo_operacion_borde_exacto_margen(void) {
    int16_t mMax = 800;
    // dist == PREDICTIVE_BRAKING_MARGIN_ADC (60): todavia sin frenar (>=)
    TEST_ASSERT_EQUAL_UINT8(200, calculatePredictiveBraking(740, mMax, true, 200, false));
}

void test_freno_predictivo_operacion_mitad_margen(void) {
    int16_t mMax = 800;
    // dist=30 (mitad de 60). range=200-90=110. scaled=110*30/60=55. total=145.
    TEST_ASSERT_EQUAL_UINT8(145, calculatePredictiveBraking(770, mMax, true, 200, false));
}

void test_freno_predictivo_operacion_en_el_limite_corta_a_cero(void) {
    int16_t mMax = 800;
    TEST_ASSERT_EQUAL_UINT8(0, calculatePredictiveBraking(800, mMax, true, 200, false));
}

void test_freno_predictivo_operacion_pasado_el_limite_sigue_en_cero(void) {
    int16_t mMax = 800;
    TEST_ASSERT_EQUAL_UINT8(0, calculatePredictiveBraking(810, mMax, true, 200, false));
}

void test_freno_predictivo_calibracion_lejos_no_interfiere(void) {
    int16_t mMin = 200; // moviendose hacia mMin (REV / desaceleracion)
    TEST_ASSERT_EQUAL_UINT8(180, calculatePredictiveBraking(300, mMin, false, 180, true));
}

void test_freno_predictivo_calibracion_mitad_margen(void) {
    int16_t mMin = 200;
    // dist=30 (pos=230). range=180-90=90. scaled=90*30/60=45. total=135.
    TEST_ASSERT_EQUAL_UINT8(135, calculatePredictiveBraking(230, mMin, false, 180, true));
}

void test_freno_predictivo_calibracion_en_el_limite_mantiene_creep(void) {
    int16_t mMin = 200;
    TEST_ASSERT_EQUAL_UINT8(90, calculatePredictiveBraking(200, mMin, false, 180, true));
}

void test_freno_predictivo_calibracion_pasado_el_limite_mantiene_creep(void) {
    int16_t mMin = 200;
    TEST_ASSERT_EQUAL_UINT8(90, calculatePredictiveBraking(190, mMin, false, 180, true));
}

void test_freno_predictivo_requested_pwm_bajo_el_piso_no_se_toca(void) {
    // requestedPwm <= PREDICTIVE_BRAKING_MIN_PWM: sale por el guard temprano,
    // sin evaluar distancia (cubre el caso rampedVel todavia subiendo desde 0).
    int16_t mMax = 800;
    TEST_ASSERT_EQUAL_UINT8(50, calculatePredictiveBraking(799, mMax, true, 50, false));
}

void run_predictive_braking_tests(void) {
    RUN_TEST(test_freno_predictivo_operacion_lejos_no_interfiere);
    RUN_TEST(test_freno_predictivo_operacion_borde_exacto_margen);
    RUN_TEST(test_freno_predictivo_operacion_mitad_margen);
    RUN_TEST(test_freno_predictivo_operacion_en_el_limite_corta_a_cero);
    RUN_TEST(test_freno_predictivo_operacion_pasado_el_limite_sigue_en_cero);
    RUN_TEST(test_freno_predictivo_calibracion_lejos_no_interfiere);
    RUN_TEST(test_freno_predictivo_calibracion_mitad_margen);
    RUN_TEST(test_freno_predictivo_calibracion_en_el_limite_mantiene_creep);
    RUN_TEST(test_freno_predictivo_calibracion_pasado_el_limite_mantiene_creep);
    RUN_TEST(test_freno_predictivo_requested_pwm_bajo_el_piso_no_se_toca);
}
