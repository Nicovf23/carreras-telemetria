#pragma once
#include <Arduino.h>

/* Tipos del búfer de muestras (en un .h para que el preprocesador de Arduino los vea antes que los prototipos). */
enum : uint8_t { NETT_NONE = 0, NETT_LTE = 1, NETT_GSM = 2 };

struct Sample {
  uint64_t utcMs;
  double lat, lon;
  float altM, speedKmh, courseDeg, hdop;
  uint8_t sats;
  int16_t hrBpm, powerW, cadenceRpm;
  int16_t rssi;     // dBm; INT16_MIN = desconocido
  uint8_t netType;  // NETT_*
  bool hasPos;      // false = latido de estado (sin GPS)
};

// Formato compacto (31 bytes) para caber en la flash interna (28 kB compartidos con la config).
struct __attribute__((packed)) Packed {
  uint64_t utcMs;
  int32_t lat, lon;  // grados × 1e6
  int16_t altM;      // INT16_MIN = falta
  uint16_t speed10, course;  // 0xFFFF = falta
  uint8_t hdop10, sats;      // hdop 0xFF = falta
  uint8_t hr;                // 0 = falta
  int16_t powerW, cadenceRpm;
  int8_t rssi;               // 0 = desconocido
  uint8_t flags;             // bits 0-1: red · bit 7: con posición
};
