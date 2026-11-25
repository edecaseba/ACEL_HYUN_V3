/**
 * @brief Validacion pura del ajuste manual de mMax por valor (comando SETMAXVAL)
 *
 * Permite corregir el tope de ACELERACION (cfg.mMax) sin recalibrar todo (ej.
 * estirar el RPM maximo a pedido del cliente). Es logica de seguridad: un mMax
 * erroneo mueve el limite que protege al actuador (no hay finales de carrera
 * fisicos), asi que cada ajuste pasa por estas reglas antes de tocar la EEPROM.
 * Funciona con el pote normal (mMin < mMax) y con el invertido (mMin > mMax).
 *
 * Framework-agnostic: solo <stdint.h> y predictive_braking.h (puro).
 */
#ifndef LIMIT_ADJUST_H
#define LIMIT_ADJUST_H

#include <stdint.h>
#include "predictive_braking.h"

constexpr int16_t MAX_ADJUST_MIN_SPAN  = 50;   // igual que la validacion de SAVE
constexpr int16_t MAX_ADJUST_MAX_DELTA = 150;  // tope por ajuste: frena typos (27 vs 275)
constexpr int16_t MAX_ADJUST_ADC_TOP   = 1023;

enum MaxAdjustResult : uint8_t {
    MAX_ADJUST_OK = 0,
    MAX_ADJUST_ERR_RANGE,   // fuera de 0..1023
    MAX_ADJUST_ERR_SPAN,    // recorrido contra mMin < 50 cuentas
    MAX_ADJUST_ERR_FLIP,    // invertiria la orientacion del pote
    MAX_ADJUST_ERR_DELTA,   // cambio > MAX_ADJUST_MAX_DELTA respecto al mMax actual
    MAX_ADJUST_ERR_BEYOND   // el actuador ya esta en/mas alla del nuevo mMax
};

/**
 * @param newMax   mMax pedido (ADC)
 * @param mMin     cfg.mMin actual
 * @param curMax   cfg.mMax actual
 * @param curPos   posicion actual filtrada del feedback (ADC)
 */
inline uint8_t validateMaxAdjust(int16_t newMax, int16_t mMin, int16_t curMax, int16_t curPos) {
    if ((newMax < 0) || (newMax > MAX_ADJUST_ADC_TOP)) {
        return MAX_ADJUST_ERR_RANGE;
    }

    int16_t span = static_cast<int16_t>((newMax > mMin) ? (newMax - mMin) : (mMin - newMax));
    if (span < MAX_ADJUST_MIN_SPAN) {
        return MAX_ADJUST_ERR_SPAN;
    }

    if ((newMax > mMin) != (curMax > mMin)) {
        return MAX_ADJUST_ERR_FLIP;
    }

    int16_t delta = static_cast<int16_t>((newMax > curMax) ? (newMax - curMax) : (curMax - newMax));
    if (delta > MAX_ADJUST_MAX_DELTA) {
        return MAX_ADJUST_ERR_DELTA;
    }

    if (positionLimitReached(curPos, newMax, mMin)) {
        return MAX_ADJUST_ERR_BEYOND;
    }

    return MAX_ADJUST_OK;
}

#endif /* LIMIT_ADJUST_H */
