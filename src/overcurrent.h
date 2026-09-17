#ifndef OVERCURRENT_H
#define OVERCURRENT_H

#include <Arduino.h>
#include <EEPROM.h>
#include <stdint.h>

// Forward declaration - defined in main.cpp
enum class ActuatorDirection : uint8_t;

constexpr uint8_t OC_PIN            = A2;
constexpr uint16_t OC_SAMPLES       = 64;
constexpr uint16_t OC_K_SIGMA       = 0;
constexpr uint16_t OC_THRESHOLD_FIXED = 850;

// Config (main.cpp) se persiste con eepromGetSafe/PutSafe(0, cfg), ocupando
// desde el addr 0. La calibracion de sobrecorriente NO puede empezar ahi:
// colisionaban en addr 0-3 y cada guardado de una corrompia a la otra.
// 64 bytes deja margen de sobra (Config actual < 30 bytes) antes de la
// region de sobrecorriente. Ver static_assert junto a `struct Config` en main.cpp.
constexpr uint16_t EE_CONFIG_RESERVED_BYTES = 64;
constexpr uint16_t EE_NOMINAL_ADDR  = EE_CONFIG_RESERVED_BYTES;
constexpr uint16_t EE_SIGMA_ADDR    = EE_CONFIG_RESERVED_BYTES + 2;
constexpr uint16_t OC_MIN_THRESHOLD = 950;

// Corriente por encima del umbral debe persistir sin interrupcion este tiempo
// antes de disparar Safe State. oc_checkOverCurrent() lee una sola muestra ADC
// cruda cada 5ms (ver loop() en main.cpp); un pico real de arranque (breakaway
// de friccion estatica / inrush inductivo al cambiar de duty) dura unos pocos
// ms y no debe confundirse con un stall sostenido contra el tope mecanico, que
// mantiene la corriente alta mientras dure el PWM aplicado. 30ms = 6 muestras
// consecutivas; sigue siendo casi instantaneo para una falla real.
constexpr uint16_t OC_TRIP_PERSIST_MS = 30;

void oc_loadCalibration();
void oc_saveCalibration(uint16_t nominal, uint16_t sigma);
void oc_calibrate();
void oc_updateCalibration();
bool oc_checkOverCurrent();
uint16_t oc_getNominal();
uint16_t oc_getSigma();
bool oc_isCalibrated();
void oc_forceRecalibrate();

// For unit testing only
void oc_setNominalForTest(uint16_t value);
void oc_setSigmaForTest(uint16_t value);
bool oc_checkOverCurrentWithRaw(uint16_t raw);

#endif // OVERCURRENT_H