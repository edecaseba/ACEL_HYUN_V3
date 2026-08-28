/**
 * @brief Evaluacion y proteccion de corriente direccional en extremos de recorrido — algoritmo puro
 *
 * Provee calculo de umbral de trip (88% del stall medido en calibracion),
 * validacion de lectura ADC en calibracion, y maquina de estados de dos etapas
 * (Etapa 1: freno suave / corte de PWM manteniendo EN; Etapa 2: Safe State si persiste >200ms).
 *
 * Framework-agnostic: no depende de Arduino.h, solo de <stdint.h>.
 */
#ifndef ENDPOINT_CURRENT_H
#define ENDPOINT_CURRENT_H

#include <stdint.h>

/**
 * @brief Accion resultante de la evaluacion de la guardia de corriente de endpoint.
 */
enum EndpointAction : uint8_t {
    EP_ALLOW,
    EP_CUT_PWM_HOLD,
    EP_SAFE_STATE
};

/**
 * @brief Estado interno de la guardia de corriente de endpoint.
 */
enum EndpointState : uint8_t {
    EP_NORMAL,
    EP_SOFT_BRAKE,
    EP_FAULT
};

/**
 * @brief Estructura de estado para la guardia de corriente de endpoint.
 *
 * Agregado puro (sin default member initializers): avr-g++ en -std=gnu++17 no
 * los admite en inicializacion agregada. Inicializar siempre con { EP_NORMAL, 0 }.
 */
struct EndpointGuard {
    EndpointState state;
    uint32_t brakeStartMs;
};

// Calcula el umbral de trip de corriente al 88% del limite calibrado (0 si no calibrado).
static inline uint16_t endpointTripThreshold(int16_t iLimStored) {
    if (iLimStored <= 0) {
        return 0U;
    }
    return static_cast<uint16_t>((static_cast<int32_t>(iLimStored) * 88) / 100);
}

// Valida que la lectura de corriente en calibracion sea admisible como stall contra tope.
static inline bool endpointCurrentReadingValid(uint16_t reading, uint16_t idleNominal) {
    if ((reading < 300U) || (reading >= 1023U)) {
        return false;
    }
    if (reading <= (static_cast<uint32_t>(idleNominal) + 80U)) {
        return false;
    }
    return true;
}

// Evalua el estado del freno suave por corriente en direccion al tope y escala a Safe State.
static inline EndpointAction endpointGuardStep(EndpointGuard& g,
                                               uint16_t filteredCurrent,
                                               uint16_t tripThreshold,
                                               bool movingTowardEndpoint,
                                               uint32_t nowMs) {
    if (tripThreshold == 0U) {
        g.state = EP_NORMAL;
        g.brakeStartMs = 0;
        return EP_ALLOW;
    }

    switch (g.state) {
        case EP_NORMAL: {
            if (movingTowardEndpoint && (filteredCurrent >= tripThreshold)) {
                g.state = EP_SOFT_BRAKE;
                g.brakeStartMs = nowMs;
                return EP_CUT_PWM_HOLD;
            }
            return EP_ALLOW;
        }

        case EP_SOFT_BRAKE: {
            if (!movingTowardEndpoint) {
                g.state = EP_NORMAL;
                g.brakeStartMs = 0;
                return EP_ALLOW;
            }
            int32_t hystThreshold = static_cast<int32_t>(tripThreshold) - 50;
            if (hystThreshold < 0) {
                hystThreshold = 0;
            }
            if (static_cast<int32_t>(filteredCurrent) < hystThreshold) {
                g.state = EP_NORMAL;
                g.brakeStartMs = 0;
                return EP_ALLOW;
            }
            if ((nowMs - g.brakeStartMs) >= 200U) {
                g.state = EP_FAULT;
                return EP_SAFE_STATE;
            }
            return EP_CUT_PWM_HOLD;
        }

        case EP_FAULT: {
            return EP_SAFE_STATE;
        }

        default: {
            g.state = EP_NORMAL;
            g.brakeStartMs = 0;
            return EP_ALLOW;
        }
    }
}

#endif /* ENDPOINT_CURRENT_H */
