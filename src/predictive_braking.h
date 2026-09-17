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
 * @brief Escala el PWM solicitado hacia abajo a medida que currentPos se acerca
 *        a limitPos, para que el actuador nunca cruce el limite por inercia.
 * @param currentPos      Posicion actual filtrada (ADC, mismo rango que mMin/mMax)
 * @param limitPos        Limite hacia el que se esta moviendo (cfg.mMax o cfg.mMin)
 * @param movingTowardsMax true si el movimiento va hacia limitPos=cfg.mMax
 * @param requestedPwm    PWM que se iba a aplicar antes de este clamp
 * @param isCalibration   true = jog manual (piso PREDICTIVE_BRAKING_MIN_PWM, nunca 0);
 *                        false = OPERATION (piso 0, soft-landing completo)
 * @return PWM final a aplicar, <= requestedPwm
 */
inline uint8_t calculatePredictiveBraking(int16_t currentPos, int16_t limitPos,
                                           bool movingTowardsMax, uint8_t requestedPwm,
                                           bool isCalibration) {
    if (requestedPwm <= PREDICTIVE_BRAKING_MIN_PWM) {
        return requestedPwm;
    }

    int16_t dist = movingTowardsMax ? static_cast<int16_t>(limitPos - currentPos)
                                     : static_cast<int16_t>(currentPos - limitPos);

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
