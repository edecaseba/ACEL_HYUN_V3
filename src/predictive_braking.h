/**
 * @brief Frenado predictivo por distancia a los limites de posicion — algoritmo puro
 *
 * El actuador NO tiene finales de carrera fisicos (ver signal_loss.h). Este
 * modulo escala el PWM comandado hacia abajo a medida que la posicion actual
 * se acerca a mMin/mMax, para que el actuador se asiente en el limite sin
 * cruzarlo por inercia — en vez de depender solo del corte abrupto que ya
 * existe en tickOperation()/tickCalibration().
 *
 * Framework-agnostic: no depende de Arduino.h, solo de <stdint.h>.
 *
 * MCU target: ATmega328P (Arduino Nano) — unico target
 */
#ifndef PREDICTIVE_BRAKING_H
#define PREDICTIVE_BRAKING_H

#include <stdint.h>

constexpr int16_t PREDICTIVE_BRAKING_MARGIN_ADC = 60;
constexpr uint8_t PREDICTIVE_BRAKING_MIN_PWM = 90; // == PWM_MIN_OPERACION (pid_controller.h)

/**
 * @brief Distancia (en cuentas ADC) que falta para llegar a limitPos, en el
 *        sentido de marcha hacia ese limite. Independiente de la orientacion
 *        del potenciometro de feedback: funciona con mMin < mMax (normal) y con
 *        mMin > mMax (pote cableado/montado al reves; el resto del firmware —
 *        map(), checkSignalLoss(), validacion de SAVE— ya lo soporta).
 * @param currentPos    Posicion actual filtrada (ADC)
 * @param limitPos      Limite hacia el que se mueve (cfg.mMax o cfg.mMin)
 * @param oppositeLimit El OTRO extremo calibrado (define el sentido del pote)
 * @return distancia con signo: > 0 falta recorrer, <= 0 ya llego o se paso
 */
inline int16_t distanceToLimit(int16_t currentPos, int16_t limitPos, int16_t oppositeLimit) {
    return (limitPos >= oppositeLimit) ? static_cast<int16_t>(limitPos - currentPos)
                                       : static_cast<int16_t>(currentPos - limitPos);
}

/**
 * @brief true si currentPos ya alcanzo o paso limitPos (corte duro por software).
 *        Reemplaza a las comparaciones crudas `rFe >= mMax` / `rFe <= mMin`, que
 *        solo eran validas con mMin < mMax: con el pote invertido cortaban el
 *        motor en ambos sentidos y el actuador no desaceleraba nunca.
 */
inline bool positionLimitReached(int16_t currentPos, int16_t limitPos, int16_t oppositeLimit) {
    return distanceToLimit(currentPos, limitPos, oppositeLimit) <= 0;
}

/**
 * @brief Escala el PWM solicitado hacia abajo a medida que currentPos se acerca
 *        a limitPos, para que el actuador nunca cruce el limite por inercia.
 * @param currentPos      Posicion actual filtrada (ADC, mismo rango que mMin/mMax)
 * @param limitPos        Limite hacia el que se esta moviendo (cfg.mMax o cfg.mMin)
 * @param oppositeLimit   El otro extremo calibrado (define la orientacion del pote)
 * @param requestedPwm    PWM que se iba a aplicar antes de este clamp
 * @param isCalibration   true = jog manual (piso PREDICTIVE_BRAKING_MIN_PWM, nunca 0);
 *                        false = OPERATION (piso 0, soft-landing completo)
 * @return PWM final a aplicar, <= requestedPwm
 */
inline uint8_t calculatePredictiveBraking(int16_t currentPos, int16_t limitPos,
                                           int16_t oppositeLimit, uint8_t requestedPwm,
                                           bool isCalibration) {
    if (requestedPwm <= PREDICTIVE_BRAKING_MIN_PWM) {
        return requestedPwm;
    }

    int16_t dist = distanceToLimit(currentPos, limitPos, oppositeLimit);

    if (dist >= PREDICTIVE_BRAKING_MARGIN_ADC) {
        return requestedPwm;
    }

    if (dist <= 0) {
        return isCalibration ? PREDICTIVE_BRAKING_MIN_PWM : 0;
    }

    uint16_t range  = static_cast<uint16_t>(requestedPwm - PREDICTIVE_BRAKING_MIN_PWM);
    uint16_t scaled = static_cast<uint16_t>((range * static_cast<uint16_t>(dist))
                                             / static_cast<uint16_t>(PREDICTIVE_BRAKING_MARGIN_ADC));

    return static_cast<uint8_t>(PREDICTIVE_BRAKING_MIN_PWM + scaled);
}

#endif /* PREDICTIVE_BRAKING_H */
