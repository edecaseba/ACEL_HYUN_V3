#include <unity.h>
#include <stdint.h>

#include "../src/predictive_braking.h"

void test_freno_predictivo_operacion_lejos_no_interfiere(void) {
    int16_t mMax = 800;
    TEST_ASSERT_EQUAL_UINT8(200, calculatePredictiveBraking(700, mMax, 200, 200, false));
}

void test_freno_predictivo_operacion_borde_exacto_margen(void) {
    int16_t mMax = 800;
    // dist == PREDICTIVE_BRAKING_MARGIN_ADC (60): todavia sin frenar (>=)
    TEST_ASSERT_EQUAL_UINT8(200, calculatePredictiveBraking(740, mMax, 200, 200, false));
}

void test_freno_predictivo_operacion_mitad_margen(void) {
    int16_t mMax = 800;
    // dist=30 (mitad de 60). range=200-90=110. scaled=110*30/60=55. total=145.
    TEST_ASSERT_EQUAL_UINT8(145, calculatePredictiveBraking(770, mMax, 200, 200, false));
}

void test_freno_predictivo_operacion_en_el_limite_corta_a_cero(void) {
    int16_t mMax = 800;
    TEST_ASSERT_EQUAL_UINT8(0, calculatePredictiveBraking(800, mMax, 200, 200, false));
}

void test_freno_predictivo_operacion_pasado_el_limite_sigue_en_cero(void) {
    int16_t mMax = 800;
    TEST_ASSERT_EQUAL_UINT8(0, calculatePredictiveBraking(810, mMax, 200, 200, false));
}

void test_freno_predictivo_calibracion_lejos_no_interfiere(void) {
    int16_t mMin = 200; // moviendose hacia mMin (REV / desaceleracion)
    TEST_ASSERT_EQUAL_UINT8(180, calculatePredictiveBraking(300, mMin, 800, 180, true));
}

void test_freno_predictivo_calibracion_mitad_margen(void) {
    int16_t mMin = 200;
    // dist=30 (pos=230). range=180-90=90. scaled=90*30/60=45. total=135.
    TEST_ASSERT_EQUAL_UINT8(135, calculatePredictiveBraking(230, mMin, 800, 180, true));
}

void test_freno_predictivo_calibracion_en_el_limite_mantiene_creep(void) {
    int16_t mMin = 200;
    TEST_ASSERT_EQUAL_UINT8(90, calculatePredictiveBraking(200, mMin, 800, 180, true));
}

void test_freno_predictivo_calibracion_pasado_el_limite_mantiene_creep(void) {
    int16_t mMin = 200;
    TEST_ASSERT_EQUAL_UINT8(90, calculatePredictiveBraking(190, mMin, 800, 180, true));
}

void test_freno_predictivo_requested_pwm_bajo_el_piso_no_se_toca(void) {
    // requestedPwm <= PREDICTIVE_BRAKING_MIN_PWM: sale por el guard temprano,
    // sin evaluar distancia (cubre el caso rampedVel todavia subiendo desde 0).
    int16_t mMax = 800;
    TEST_ASSERT_EQUAL_UINT8(50, calculatePredictiveBraking(799, mMax, 200, 50, false));
}

// --- Pote de feedback INVERTIDO (mMin > mMax): bug real de banco 2026-11-25 ---
// Con mMin=1019, mMax=329 el firmware viejo asumia mMin<mMax y "detenia" el
// motor siempre (rFe=330 <= mMin=1019) -> el actuador no desaceleraba nunca.

void test_distancia_limite_pote_normal_hacia_max(void) {
    TEST_ASSERT_EQUAL_INT16(100, distanceToLimit(700, 800, 200));
}

void test_distancia_limite_pote_normal_hacia_min(void) {
    TEST_ASSERT_EQUAL_INT16(100, distanceToLimit(300, 200, 800));
}

void test_distancia_limite_pote_invertido_hacia_max(void) {
    // mMax=329 es el extremo BAJO: acercarse a el significa que la lectura baja.
    TEST_ASSERT_EQUAL_INT16(101, distanceToLimit(430, 329, 1019));
}

void test_distancia_limite_pote_invertido_hacia_min(void) {
    TEST_ASSERT_EQUAL_INT16(89, distanceToLimit(930, 1019, 329));
}

void test_limite_alcanzado_pote_invertido_mMin_lejos_no_corta(void) {
    // BUG ORIGINAL: rFe=330, mMin=1019, mMax=329, yendo hacia mMin (decelerar).
    // Esta en el extremo mMax, a 689 cuentas de mMin: NO es el limite.
    TEST_ASSERT_FALSE(positionLimitReached(330, 1019, 329));
}

void test_limite_alcanzado_pote_invertido_en_mMin_corta(void) {
    TEST_ASSERT_TRUE(positionLimitReached(1019, 1019, 329));
    TEST_ASSERT_TRUE(positionLimitReached(1022, 1019, 329));
}

void test_limite_alcanzado_pote_invertido_en_mMax_corta(void) {
    TEST_ASSERT_TRUE(positionLimitReached(329, 329, 1019));
    TEST_ASSERT_TRUE(positionLimitReached(300, 329, 1019));
}

void test_limite_alcanzado_pote_invertido_mMax_lejos_no_corta(void) {
    TEST_ASSERT_FALSE(positionLimitReached(900, 329, 1019));
}

void test_limite_alcanzado_pote_normal_sin_regresion(void) {
    TEST_ASSERT_TRUE(positionLimitReached(800, 800, 200));
    TEST_ASSERT_TRUE(positionLimitReached(200, 200, 800));
    TEST_ASSERT_FALSE(positionLimitReached(500, 800, 200));
    TEST_ASSERT_FALSE(positionLimitReached(500, 200, 800));
}

void test_freno_predictivo_invertido_lejos_del_limite_no_interfiere(void) {
    // hacia mMin=1019 desde 330: lejisimos, sin frenar (en el firmware viejo daba 0).
    TEST_ASSERT_EQUAL_UINT8(200, calculatePredictiveBraking(330, 1019, 329, 200, false));
}

void test_freno_predictivo_invertido_mitad_margen_hacia_mMin(void) {
    // dist = 1019-989 = 30 -> igual que el caso normal: 145.
    TEST_ASSERT_EQUAL_UINT8(145, calculatePredictiveBraking(989, 1019, 329, 200, false));
}

void test_freno_predictivo_invertido_en_el_limite_corta_a_cero(void) {
    TEST_ASSERT_EQUAL_UINT8(0, calculatePredictiveBraking(1019, 1019, 329, 200, false));
}

void test_freno_predictivo_invertido_mitad_margen_hacia_mMax(void) {
    // dist = 359-329 = 30 -> 145.
    TEST_ASSERT_EQUAL_UINT8(145, calculatePredictiveBraking(359, 329, 1019, 200, false));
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
    RUN_TEST(test_distancia_limite_pote_normal_hacia_max);
    RUN_TEST(test_distancia_limite_pote_normal_hacia_min);
    RUN_TEST(test_distancia_limite_pote_invertido_hacia_max);
    RUN_TEST(test_distancia_limite_pote_invertido_hacia_min);
    RUN_TEST(test_limite_alcanzado_pote_invertido_mMin_lejos_no_corta);
    RUN_TEST(test_limite_alcanzado_pote_invertido_en_mMin_corta);
    RUN_TEST(test_limite_alcanzado_pote_invertido_en_mMax_corta);
    RUN_TEST(test_limite_alcanzado_pote_invertido_mMax_lejos_no_corta);
    RUN_TEST(test_limite_alcanzado_pote_normal_sin_regresion);
    RUN_TEST(test_freno_predictivo_invertido_lejos_del_limite_no_interfiere);
    RUN_TEST(test_freno_predictivo_invertido_mitad_margen_hacia_mMin);
    RUN_TEST(test_freno_predictivo_invertido_en_el_limite_corta_a_cero);
    RUN_TEST(test_freno_predictivo_invertido_mitad_margen_hacia_mMax);
}
