#pragma once
#include <Arduino.h>

/*
 * Configuración persistente del rastreador (memoria flash interna del XIAO).
 * Cada equipo se identifica ante la plataforma con su token "SERIE.SECRETO",
 * generado en el panel (Dispositivos → Registrar). El token se graba por el
 * puerto USB con el comando "token ..." y NUNCA se escribe en el código fuente.
 */
enum NetMode : uint8_t { NET_AUTO = 0, NET_4G = 1, NET_2G = 2 };

struct Config {
  String token;          // "TRK-001.xxxxxxxx" (vacío = sin configurar)
  String url;            // https://<servidor>/api/v1/telemetry
  String apn;            // vacío = el que da la red (Altice lo entrega solo en 4G)
  uint32_t sampleSec;    // cada cuántos segundos se guarda una posición
  uint32_t sendSec;      // cada cuántos segundos se envía el lote
  uint32_t beatSec;      // sin GPS: cada cuántos segundos se manda un latido de estado
  NetMode net;           // red preferida: auto (4G y, si no hay, 2G), solo 4G o solo 2G
  bool uartSwapped;      // orientación TX/RX detectada del módem
  bool battery;          // hay una Li-Po en los pines BAT del XIAO (si no, no se informa batería)
  bool hrBle;            // leer un pulsómetro Bluetooth (banda de pecho, reloj en modo difusión…)
  String hrMac;          // MAC del pulsómetro emparejado (vacío = el primero que aparezca, y se queda fijado)
};

extern Config cfg;

void configBegin();
bool configSave();
/** Serie del dispositivo (la parte del token antes del punto). */
String configSerial();
const char *netModeName(NetMode m);
/** Procesa una línea de comando recibida por el USB. Devuelve true si la reconoce. */
bool configCommand(const String &line);
void configPrint();
/** Se llama tras cambiar 'red' o 'apn' para aplicarlo al módem sin reiniciar. */
extern void (*onNetConfigChanged)();
/** Se llama tras cambiar 'pulso' para activar/desactivar el Bluetooth sin reiniciar. */
extern void (*onHrConfigChanged)();
