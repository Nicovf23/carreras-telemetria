#pragma once
#include <Arduino.h>

/*
 * Control del módem SIMCom A7670SA (placa "CAT1 24x24") por comandos AT.
 * Comandos según el "A76XX Series AT Command Manual V1.12" y verificados en banco
 * con el A7670SA-FASE (firmware A011B09) en la red de Altice RD.
 */

/** Valor ausente: nunca se usa NaN porque no es JSON válido y se cuela con facilidad. */
constexpr float MISSING = -1e9f;
inline bool has(float v) { return v > -1e8f; }

struct GnssFix {
  bool valid = false;
  double lat = 0, lon = 0;
  float altM = MISSING;
  float speedKmh = MISSING;
  float courseDeg = MISSING;
  float hdop = MISSING;
  uint8_t sats = 0;
  uint64_t utcMs = 0;  // instante de la medida según el GNSS
};

class Modem {
 public:
  /** Detecta la orientación TX/RX (probando ambas) y prepara el módem. */
  bool begin(bool &swapped, uint32_t timeoutMs = 30000);
  /** Envía un comando y espera `expect` (o ERROR). Las líneas recibidas quedan en `resp`. */
  bool cmd(const String &c, uint32_t timeoutMs = 2000, String *resp = nullptr, const char *expect = "OK");
  /** Aplica toda la configuración (eco, red, APN, GNSS, TLS). Tras arrancar o tras un reinicio del módem. */
  void configure();
  /** ¿Responde a AT? (3 intentos) */
  bool alive();
  /**
   * Estado de registro: 1 = red propia, 5 = itinerancia, 2 = buscando, 3 = denegado, 0 = sin buscar.
   * Mira 4G (CEREG) y 2G (CGREG/CREG).
   */
  int regStat();
  bool registered() { int s = regStat(); return s == 1 || s == 5; }
  /** "LTE", "GSM" o "" (de AT+CPSI?). */
  String netType();
  /** Asegura la conexión de datos (adjunto a GPRS/EPS y contexto PDP activo). */
  bool ensureData();
  /** Apaga y enciende la radio (AT+CFUN=0/1): fuerza una búsqueda de red desde cero. */
  void radioReset();
  /** Reinicio completo del módem (AT+CRESET) y reconfiguración. */
  bool hardReset();
  /** Enciende el GNSS (y quita el eco) si el módem se reinició. Devuelve true si tuvo que hacerlo. */
  bool ensureGnss();
  /** Hora UTC de la red (NITZ, AT+CCLK). false si el módem aún no la tiene. */
  bool networkUtcMs(uint64_t &ms);
  /** true (una vez) si se vio al módem arrancar de nuevo por su cuenta (caída de tensión, etc.). */
  bool takeRebootFlag() { bool r = rebooted_; rebooted_ = false; return r; }
  uint32_t reboots = 0;
  int rssiDbm();  // INT16_MIN si se desconoce
  bool readGnss(GnssFix &fix);
  /**
   * POST HTTPS de un cuerpo JSON. Devuelve el código HTTP (200, 207, 422, 401…)
   * o un código negativo si falló la comunicación con el módem.
   */
  int httpPostJson(const String &url, const String &bearer, const String &body);
  /** Reenvía datos sin interpretar (consola de diagnóstico). */
  void passthrough(const String &line);

 private:
  bool waitFor(const char *token, uint32_t timeoutMs, String *collected);
  void openUart(bool swapped);
  void noteLine(const String &line);
  bool uartOpen_ = false;
  bool rebooted_ = false;
};

extern Modem modem;
