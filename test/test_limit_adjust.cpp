#include <unity.h>
#include <stdint.h>

#include "../src/limit_adjust.h"

// Calibracion real de banco 2026-11-25 (pote invertido): mMin=1019, mMax=329.

void test_adjust_max_valor_estimado_del_cliente_es_aceptado(void) {
    // 1780 -> 1850 RPM: mMax 329 -> 275, actuador parado en 1019 (ralenti)
    TEST_ASSERT_EQUAL_UINT8(MAX_ADJUST_OK, validateMaxAdjust(275, 1019, 329, 1019));
}

void test_adjust_max_pote_normal_tambien_funciona(void) {
    TEST_ASSERT_EQUAL_UINT8(MAX_ADJUST_OK, validateMaxAdjust(850, 200, 800, 300));
}

void test_adjust_max_fuera_del_rango_adc_se_rechaza(void) {
    TEST_ASSERT_EQUAL_UINT8(MAX_ADJUST_ERR_RANGE, validateMaxAdjust(-1, 1019, 329, 1019));
    TEST_ASSERT_EQUAL_UINT8(MAX_ADJUST_ERR_RANGE, validateMaxAdjust(1024, 200, 800, 300));
}

void test_adjust_max_recorrido_menor_a_50_se_rechaza(void) {
    TEST_ASSERT_EQUAL_UINT8(MAX_ADJUST_ERR_SPAN, validateMaxAdjust(1000, 1019, 1040 - 100, 1019));
}

void test_adjust_max_no_puede_cruzar_a_mMin_ni_invertir_orientacion(void) {
    // mMax actual 329 < mMin 900 (invertido). 1000 > 900 invertiria el sentido.
    TEST_ASSERT_EQUAL_UINT8(MAX_ADJUST_ERR_FLIP, validateMaxAdjust(1000, 900, 329, 900));
    // pote normal (mMax>mMin): 100 queda del otro lado de mMin=200
    TEST_ASSERT_EQUAL_UINT8(MAX_ADJUST_ERR_FLIP, validateMaxAdjust(100, 200, 800, 300));
}

void test_adjust_max_cambio_enorme_se_rechaza_por_posible_typo(void) {
    // 329 -> 27 (queria 275 y falto un digito): delta 302 > 150
    TEST_ASSERT_EQUAL_UINT8(MAX_ADJUST_ERR_DELTA, validateMaxAdjust(27, 1019, 329, 1019));
}

void test_adjust_max_borde_del_delta_maximo(void) {
    TEST_ASSERT_EQUAL_UINT8(MAX_ADJUST_OK, validateMaxAdjust(179, 1019, 329, 1019));  // delta=150
    TEST_ASSERT_EQUAL_UINT8(MAX_ADJUST_ERR_DELTA, validateMaxAdjust(178, 1019, 329, 1019)); // 151
}

void test_adjust_max_actuador_ya_pasado_el_nuevo_limite_se_rechaza(void) {
    // Reducir mMax 329 -> 400 con el actuador parado en 350 (mas alla de 400
    // en sentido de aceleracion): dispararia PERDIDA DE SEÑAL al guardar.
    TEST_ASSERT_EQUAL_UINT8(MAX_ADJUST_ERR_BEYOND, validateMaxAdjust(400, 1019, 329, 350));
}

void test_adjust_max_actuador_justo_en_el_nuevo_limite_se_rechaza(void) {
    TEST_ASSERT_EQUAL_UINT8(MAX_ADJUST_ERR_BEYOND, validateMaxAdjust(400, 1019, 329, 400));
}

void run_limit_adjust_tests(void) {
    RUN_TEST(test_adjust_max_valor_estimado_del_cliente_es_aceptado);
    RUN_TEST(test_adjust_max_pote_normal_tambien_funciona);
    RUN_TEST(test_adjust_max_fuera_del_rango_adc_se_rechaza);
    RUN_TEST(test_adjust_max_recorrido_menor_a_50_se_rechaza);
    RUN_TEST(test_adjust_max_no_puede_cruzar_a_mMin_ni_invertir_orientacion);
    RUN_TEST(test_adjust_max_cambio_enorme_se_rechaza_por_posible_typo);
    RUN_TEST(test_adjust_max_borde_del_delta_maximo);
    RUN_TEST(test_adjust_max_actuador_ya_pasado_el_nuevo_limite_se_rechaza);
    RUN_TEST(test_adjust_max_actuador_justo_en_el_nuevo_limite_se_rechaza);
}
