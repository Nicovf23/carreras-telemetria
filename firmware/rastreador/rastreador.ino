/*
 * Rastreador de ciclismo · Carreras Telemetría
 * Hardware: Seeed XIAO nRF52840 + módem SIMCom A7670SA (placa "CAT1 24x24").
 *
 * Cada `muestreo` segundos guarda la posición GNSS (con la hora UTC del propio GPS)
 * y, si hay sensores ANT+ activos, la FC y la potencia. Cada `envio` segundos manda
 * por HTTPS a la plataforma los datos pendientes, del más antiguo al más reciente.
 * Si no hay cobertura, los datos esperan en un búfer circular y se envían al volver
 * (la plataforma acepta datos atrasados y descarta duplicados). Los pendientes se copian
 * a la flash cada 2 min, así sobreviven a un reinicio o a quedarse sin batería.
 *
 * Sin GPS se manda igualmente un «latido» cada `latido` segundos (señal, red, batería)
 * para que el panel sepa que el equipo sigue vivo.
 *
 * Reconexión: si el módem no se registra en la red, se apaga y enciende la radio a los
 * 2 min y se reinicia el módem entero a los 5 min; si varios envíos seguidos fallan, se
 * reactiva la conexión de datos, luego la radio y, por último, el módem. Si el módem se
 * reinicia solo (caída de tensión), se detecta y se vuelve a configurar.
 *
 * Configuración por el USB (115200), por ejemplo:
 *   token TRK-001.<secreto>
 *   url https://mi-app.onrender.com/api/v1/telemetry
 *   red auto|4g|2g  (auto = 4G y, si no hay, 2G; el A7670SA no tiene 3G)
 *   apn <nombre>  (vacío/auto = el que da la red)
 *   latido <s>    (estado sin GPS cada <s> segundos)
 *   pulso ble     (pulsómetro Bluetooth: se fija al primero que aparezca) · pulso no · pulso olvidar
 *   config        (muestra la configuración)
 *   estado        (GPS, red, búfer)
 *   diag          (diagnóstico de la red: SIM, señal, registro, datos)
 *   AT+CSQ        (cualquier línea que empiece por AT se envía al módem)
 *
 * Cableado: ver docs/conexiones.md.
 */
#include <Adafruit_TinyUSB.h>
#include "config.h"
#include "modem.h"
#include "sensores.h"
#include "muestra.h"
#include <Adafruit_LittleFS.h>
#include <InternalFileSystem.h>

using namespace Adafruit_LittleFS_Namespace;

// ---------------------------------------------------------------- Búfer
static const size_t BUF_CAP = 1440;   // 2 h a 1 muestra cada 5 s (~90 kB de RAM)
static const size_t BATCH_MAX = 40;   // muestras por petición (~8 kB de JSON)
static Sample buf[BUF_CAP];
static size_t bufHead = 0, bufCount = 0;  // FIFO circular
static uint32_t dropped = 0;
static bool bufDirty = false;  // cambió desde la última copia en flash

static void pushSample(const Sample &s) {
  if (bufCount == BUF_CAP) {  // lleno: se pierde la muestra más antigua
    bufHead = (bufHead + 1) % BUF_CAP;
    bufCount--;
    dropped++;
  }
  buf[(bufHead + bufCount) % BUF_CAP] = s;
  bufCount++;
  bufDirty = true;
}

// ---------------------------------------------------------------- Copia en flash
static const char *PEND_FILE = "/pendientes.bin";
static const size_t PERSIST_MAX = 300;  // ~25 min a 5 s; ~9 kB
static const uint32_t PERSIST_EVERY_MS = 120000;
static bool pendFileExists = false;

static Packed pack(const Sample &s) {
  Packed p;
  p.utcMs = s.utcMs;
  p.lat = (int32_t)lround(s.lat * 1e6);
  p.lon = (int32_t)lround(s.lon * 1e6);
  p.altM = has(s.altM) ? (int16_t)lround(s.altM) : INT16_MIN;
  p.speed10 = has(s.speedKmh) ? (uint16_t)lround(s.speedKmh * 10) : 0xFFFF;
  p.course = has(s.courseDeg) ? (uint16_t)lround(s.courseDeg) : 0xFFFF;
  p.hdop10 = has(s.hdop) ? (uint8_t)min(254L, lround(s.hdop * 10)) : 0xFF;
  p.sats = s.sats;
  p.hr = s.hrBpm > 0 ? (uint8_t)min<int>(s.hrBpm, 250) : 0;
  p.powerW = s.powerW;
  p.cadenceRpm = s.cadenceRpm;
  p.rssi = s.rssi == INT16_MIN ? 0 : (int8_t)constrain(s.rssi, -127, -1);
  p.flags = (s.netType & 3) | (s.hasPos ? 0x80 : 0);
  return p;
}

static Sample unpack(const Packed &p) {
  Sample s;
  s.utcMs = p.utcMs;
  s.lat = p.lat / 1e6;
  s.lon = p.lon / 1e6;
  s.altM = p.altM == INT16_MIN ? MISSING : p.altM;
  s.speedKmh = p.speed10 == 0xFFFF ? MISSING : p.speed10 / 10.0f;
  s.courseDeg = p.course == 0xFFFF ? MISSING : p.course;
  s.hdop = p.hdop10 == 0xFF ? MISSING : p.hdop10 / 10.0f;
  s.sats = p.sats;
  s.hrBpm = p.hr ? p.hr : -1;
  s.powerW = p.powerW;
  s.cadenceRpm = p.cadenceRpm;
  s.rssi = p.rssi ? p.rssi : INT16_MIN;
  s.netType = p.flags & 3;
  s.hasPos = p.flags & 0x80;
  return s;
}

/** Guarda en flash los pendientes más recientes (o borra el archivo si no queda nada). */
static void persistBuffer() {
  bufDirty = false;
  if (!bufCount) {
    if (pendFileExists) InternalFS.remove(PEND_FILE);
    pendFileExists = false;
    return;
  }
  size_t n = min(bufCount, PERSIST_MAX);
  size_t first = bufCount - n;
  InternalFS.remove(PEND_FILE);
  File f(InternalFS);
  if (!f.open(PEND_FILE, FILE_O_WRITE)) return;
  for (size_t i = 0; i < n; i++) {
    Packed p = pack(buf[(bufHead + first + i) % BUF_CAP]);
    f.write((const uint8_t *)&p, sizeof(p));
  }
  f.close();
  pendFileExists = true;
}

/** Al arrancar: recupera lo que quedó sin enviar antes del reinicio. */
static void restoreBuffer() {
  File f(InternalFS);
  if (!f.open(PEND_FILE, FILE_O_READ)) return;
  pendFileExists = true;
  Packed p;
  size_t n = 0;
  while (f.read((uint8_t *)&p, sizeof(p)) == sizeof(p)) {
    pushSample(unpack(p));
    n++;
  }
  f.close();
  bufDirty = false;
  if (n) Serial.printf("[flash] recuperadas %u muestras sin enviar de antes del reinicio\n", (unsigned)n);
}

// ---------------------------------------------------------------- Estado
static GnssFix lastFix;
static uint32_t lastSampleAt = 0, lastSendAt = 0, lastGnssAt = 0, lastNetAt = 0, lastBeatAt = 0, lastPersistAt = 0;
static uint32_t backoffMs = 0;
static bool netOk = false, modemOk = false;
static int lastRssi = INT16_MIN;
static uint8_t lastNetType = NETT_NONE;
static int lastRegStat = -1;
static int lastHttp = 0;
static uint32_t sentOk = 0;
static uint32_t noRegSince = 0;     // desde cuándo no hay red (0 = hay red)
static bool radioResetDone = false; // ya se probó CFUN=0/1 en esta racha sin red
static uint8_t httpFails = 0;       // envíos seguidos sin respuesta del servidor
static uint32_t recoveries = 0;

// Hora UTC: se toma del GPS y, si aún no hay fix, de la red (NITZ).
static bool haveTime = false;
static int64_t utcBaseMs = 0;  // UTC = millis() + utcBaseMs
static uint64_t nowUtcMs() { return (uint64_t)((int64_t)millis() + utcBaseMs); }

static void led(bool r, bool g, bool b) {
  digitalWrite(LED_RED, r ? LOW : HIGH);
  digitalWrite(LED_GREEN, g ? LOW : HIGH);
  digitalWrite(LED_BLUE, b ? LOW : HIGH);
}

/** Batería Li-Po por el divisor interno del XIAO (P0.31 con P0.14 en BAJO). -1 si no hay batería configurada. */
static int batteryPct() {
  if (!cfg.battery) return -1;
  float v = analogRead(PIN_VBAT) * (3.6f / 4096.0f) * (1510.0f / 510.0f);
  // Aproximación lineal de la curva de descarga de una celda Li-Po
  return constrain((int)((v - 3.30f) / (4.15f - 3.30f) * 100.0f), 0, 100);
}

static const char *regName(int st) {
  switch (st) {
    case 0: return "sin buscar";
    case 1: return "registrado";
    case 2: return "buscando";
    case 3: return "DENEGADO por la operadora";
    case 5: return "registrado (itinerancia)";
    default: return "desconocido";
  }
}

/** Un mensaje de telemetría v1 (ver docs/api-telemetria.md). */
static String sampleJson(const Sample &s, int battery) {
  String j = "{\"v\":1,\"device_id\":\"" + configSerial() + "\"";
  // El printf del núcleo (newlib-nano) no admite %llu: el entero de 64 bits se convierte a mano.
  char ts[24];
  char *p = ts + sizeof(ts) - 1;
  *p = '\0';
  uint64_t v = s.utcMs;
  do {
    *--p = char('0' + v % 10);
    v /= 10;
  } while (v);
  j += ",\"ts\":" + String(p);
  if (s.hasPos) {
    j += ",\"lat\":" + String(s.lat, 6) + ",\"lon\":" + String(s.lon, 6);
    if (has(s.altM)) j += ",\"alt_m\":" + String(s.altM, 1);
    if (has(s.speedKmh)) j += ",\"speed_kmh\":" + String(s.speedKmh, 1);
    if (has(s.courseDeg)) j += ",\"heading_deg\":" + String(s.courseDeg, 0);
    j += ",\"fix\":{\"valid\":true,\"sats\":" + String(s.sats);
    if (has(s.hdop)) j += ",\"hdop\":" + String(s.hdop, 1);
    j += "}";
  }
  if (s.hrBpm > 0) j += ",\"hr_bpm\":" + String(s.hrBpm) + ",\"hr_source\":\"" + sensoresFuenteFc() + "\"";
  if (s.powerW >= 0) j += ",\"power_w\":" + String(s.powerW);
  if (s.cadenceRpm >= 0) j += ",\"cadence_rpm\":" + String(s.cadenceRpm);
  if (battery >= 0) j += ",\"battery_pct\":" + String(battery);
  if (s.rssi != INT16_MIN) j += ",\"rssi_dbm\":" + String(s.rssi);
  if (s.netType != NETT_NONE) j += String(",\"network\":\"") + (s.netType == NETT_GSM ? "2G" : "LTE") + "\"";
  j += "}";
  return j;
}

/** Escalera de recuperación cuando el servidor no contesta (fallo de red, no del servidor). */
static void onTransportFailure() {
  httpFails++;
  if (httpFails == 2) {
    Serial.println("[red] 2 envios fallidos: reactivando la conexion de datos");
    modem.ensureData();
  } else if (httpFails == 4) {
    Serial.println("[red] 4 envios fallidos: apagando y encendiendo la radio");
    modem.radioReset();
    recoveries++;
  } else if (httpFails >= 6) {
    Serial.println("[red] 6 envios fallidos: reiniciando el modem");
    modem.hardReset();
    recoveries++;
    httpFails = 0;
  }
}

static void sendBatch() {
  if (!bufCount || !cfg.token.length() || !cfg.url.length()) return;
  size_t n = min(bufCount, BATCH_MAX);
  int battery = batteryPct();
  String body = "{\"messages\":[";
  for (size_t i = 0; i < n; i++) {
    if (i) body += ",";
    body += sampleJson(buf[(bufHead + i) % BUF_CAP], battery);
  }
  body += "]}";
  led(false, false, true);
  int code = modem.httpPostJson(cfg.url, cfg.token, body);
  lastHttp = code;
  // 200/207/422: el servidor procesó el lote (aceptado, duplicado o rechazado definitivamente)
  if (code == 200 || code == 207 || code == 422) {
    bufHead = (bufHead + n) % BUF_CAP;
    bufCount -= n;
    sentOk += n;
    backoffMs = 0;
    httpFails = 0;
    bufDirty = true;
    led(false, true, false);
  } else if (code == 400) {
    // Lote mal formado: reintentarlo nunca funcionaría y bloquearía la cola. Se descarta.
    bufHead = (bufHead + n) % BUF_CAP;
    bufCount -= n;
    dropped += n;
    httpFails = 0;
    bufDirty = true;
    led(true, false, false);
  } else {
    // 401: token incorrecto · 409: dispositivo aún sin asignar a un ciclista ·
    // 429/5xx: fallo del servidor · <100 o 7xx: el módem no llegó al servidor.
    // En todos se conservan los datos y se reintenta, como mucho cada minuto.
    backoffMs = backoffMs ? min<uint32_t>(backoffMs * 2, 60000) : 5000;
    led(true, false, false);
    if (code < 100 || code >= 700) onTransportFailure();
    else httpFails = 0;
  }
  Serial.printf("[envio] %u muestras -> HTTP %d · pendientes %u%s\n", (unsigned)n, code, (unsigned)bufCount,
                code == 401   ? " (token no valido: revisa 'token')"
                : code == 409 ? " (dispositivo sin asignar: asignalo a un ciclista en el panel)"
                : code == 400 ? " (lote mal formado: descartado; usa 'json' para revisarlo)"
                : (code < 100 || code >= 700) ? " (sin conexion con el servidor)"
                              : "");
}

static void printStatus() {
  Serial.printf("[estado] modem %s · red %s (%s, %s) · RSSI %d dBm · GPS %s (%u sat) · hora %s\n", modemOk ? "OK" : "NO",
                netOk ? "OK" : "NO", regName(lastRegStat), lastNetType == NETT_GSM ? "2G" : lastNetType == NETT_LTE ? "4G" : "-",
                lastRssi == INT16_MIN ? 0 : lastRssi, lastFix.valid ? "fix" : "sin fix", lastFix.sats, haveTime ? "OK" : "sin hora");
  Serial.printf("[estado] bufer %u/%u (perdidas %lu) · enviadas %lu · ultimo HTTP %d · reinicios del modem %lu · recuperaciones %lu\n",
                (unsigned)bufCount, (unsigned)BUF_CAP, dropped, sentOk, lastHttp, modem.reboots, recoveries);
  if (modem.reboots) Serial.println("[estado] AVISO: el modem se ha reiniciado solo: la fuente no da los 2 A de pico (ver docs/conexiones.md)");
  SensorSnapshot s = sensoresLeer(5000);
  Serial.println("[estado] " + sensoresEstadoPulso());
}

static void printDiag() {
  Serial.println("--- Diagnostico de red ---");
  const char *cmds[] = {"AT+CPIN?", "AT+CSQ", "AT+CNMP?", "AT+CPSI?", "AT+COPS?", "AT+CEREG?", "AT+CGREG?", "AT+CGATT?", "AT+CGACT?", "AT+CGDCONT?"};
  for (const char *c : cmds) {
    Serial.print("> ");
    Serial.println(c);
    modem.passthrough(c);
  }
  Serial.printf("Reinicios espontaneos del modem: %lu\n", modem.reboots);
}

static void handleConsole() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\n' && c != '\r') {
      line += c;
      continue;
    }
    line.trim();
    if (!line.length()) continue;
    if (line.startsWith("AT") || line.startsWith("at")) modem.passthrough(line);
    else if (line == "estado") printStatus();
    else if (line == "diag") printDiag();
    else if (line == "json") Serial.println(bufCount ? sampleJson(buf[bufHead], batteryPct()) : String("(bufer vacio)"));
    else if (!configCommand(line))
      Serial.println("Comandos: token <SERIE.SECRETO> · url <https://…/api/v1/telemetry> · muestreo <s> · envio <s> · latido <s> · pulso ble|no|olvidar · red auto|4g|2g · apn <nombre|auto> · bateria si|no · config · estado · diag · borrar · AT…");
    line = "";
  }
}

static void applyNetConfig() {
  if (!modemOk) return;
  Serial.println("[red] aplicando la nueva configuracion de red...");
  modem.configure();
  modem.radioReset();
  noRegSince = millis();
  radioResetDone = true;
}

void setup() {
  pinMode(LED_RED, OUTPUT);
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_BLUE, OUTPUT);
  led(true, false, false);
  // Habilita el divisor de la batería (P0.14 en BAJO). Nunca en ALTO: dañaría P0.31.
  pinMode(VBAT_ENABLE, OUTPUT);
  digitalWrite(VBAT_ENABLE, LOW);
  analogReadResolution(12);

  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) delay(10);
  Serial.println("\n=== Rastreador Teletrack (firmware 2.0) ===");

  configBegin();
  configPrint();
  onNetConfigChanged = applyNetConfig;
  onHrConfigChanged = sensoresAplicarConfig;
  if (!cfg.token.length() || !cfg.url.length()) Serial.println("AVISO: falta 'token' o 'url'. Los datos se guardan pero no se envian.");
  sensoresBegin();  // antes de todo lo demás: arranca la SoftDevice Bluetooth
  restoreBuffer();

  bool swapped = cfg.uartSwapped;
  modemOk = modem.begin(swapped);
  if (modemOk && swapped != cfg.uartSwapped) {
    cfg.uartSwapped = swapped;
    configSave();
  }
  Serial.println(modemOk ? "[modem] OK" : "[modem] NO RESPONDE: revisa cableado y alimentacion (docs/conexiones.md)");
  noRegSince = millis();
}

/** Comprueba la red cada 10 s y aplica la escalera de recuperación si no hay registro. */
static void checkNetwork(uint32_t now) {
  if (!modem.alive()) {
    Serial.println("[modem] no responde: se reintentara la conexion con el");
    modemOk = false;
    netOk = false;
    return;
  }
  if (modem.takeRebootFlag()) {
    Serial.printf("[modem] se reinicio solo (%lu veces): reconfigurando. Causa habitual: la fuente no da 2 A\n", modem.reboots);
    modem.configure();
  }
  int st = modem.regStat();
  bool ok = st == 1 || st == 5;
  if (st != lastRegStat) Serial.printf("[red] %s\n", regName(st));
  lastRegStat = st;
  lastRssi = modem.rssiDbm();
  if (ok) {
    if (!netOk) {
      String t = modem.netType();
      lastNetType = t == "GSM" ? NETT_GSM : t == "LTE" ? NETT_LTE : NETT_NONE;
      Serial.printf("[red] conectado por %s · RSSI %d dBm\n", lastNetType == NETT_GSM ? "2G" : "4G", lastRssi == INT16_MIN ? 0 : lastRssi);
      modem.ensureData();
      backoffMs = 0;  // envía ya lo acumulado
    }
    netOk = true;
    noRegSince = 0;
    radioResetDone = false;
    return;
  }
  if (netOk) Serial.println("[red] se perdio la red; los datos se guardan hasta que vuelva");
  netOk = false;
  lastNetType = NETT_NONE;
  if (!noRegSince) noRegSince = now;
  uint32_t without = now - noRegSince;
  if (!radioResetDone && without >= 120000) {
    Serial.println("[red] 2 min sin red: apagando y encendiendo la radio");
    modem.configure();  // por si quedó en 'no buscar' o en un modo de red equivocado
    modem.radioReset();
    radioResetDone = true;
    recoveries++;
  } else if (without >= 300000) {
    Serial.println("[red] 5 min sin red: reiniciando el modem");
    modem.hardReset();
    noRegSince = millis();
    radioResetDone = false;
    recoveries++;
  }
}

void loop() {
  handleConsole();
  sensoresLoop();
  uint32_t now = millis();

  // Copia de seguridad de lo pendiente (también mientras el módem no responde)
  if (bufDirty && now - lastPersistAt >= PERSIST_EVERY_MS) {
    lastPersistAt = now;
    persistBuffer();
  }

  if (!modemOk) {
    static uint32_t retry = 0;
    led((now / 250) % 2, false, false);  // rojo rápido: módem sin respuesta
    if (now - retry > 15000) {
      retry = now;
      bool swapped = cfg.uartSwapped;
      modemOk = modem.begin(swapped, 8000);
      if (modemOk) {
        Serial.println("[modem] vuelve a responder");
        noRegSince = millis();
        radioResetDone = false;
        recoveries++;
      }
    }
    return;
  }

  if (now - lastGnssAt >= 1000) {
    lastGnssAt = now;
    GnssFix f;
    if (modem.readGnss(f)) {
      lastFix = f;
      utcBaseMs = (int64_t)f.utcMs - (int64_t)millis();
      haveTime = true;
    } else {
      lastFix.valid = false;
    }
  }

  // Si el módem se reinicia (p. ej. un power bank que no da 2 A), arranca con el GNSS
  // apagado y el eco activo. Sin fix, se comprueba cada minuto y se restablece.
  static uint32_t lastGnssCheck = 0;
  if (!lastFix.valid && now - lastGnssCheck >= 60000) {
    lastGnssCheck = now;
    if (modem.ensureGnss()) Serial.println("[gps] el modem se habia reiniciado: GNSS reactivado");
  }

  if (now - lastNetAt >= 10000) {
    lastNetAt = now;
    checkNetwork(now);
    if (!modemOk) return;
    // Sin GPS todavía: la hora se toma de la red para poder mandar latidos
    if (!lastFix.valid && netOk) {
      static uint32_t lastClock = 0;
      if (!haveTime || now - lastClock >= 600000) {
        lastClock = now;
        uint64_t t;
        if (modem.networkUtcMs(t)) {
          utcBaseMs = (int64_t)t - (int64_t)millis();
          haveTime = true;
        }
      }
    }
  }

  // Muestreo: solo con fix GNSS real; sin fix no se inventa ninguna posición.
  if (now - lastSampleAt >= cfg.sampleSec * 1000UL && lastFix.valid) {
    lastSampleAt = now;
    lastBeatAt = now;
    SensorSnapshot s = sensoresLeer(3000);
    Sample smp = {lastFix.utcMs, lastFix.lat, lastFix.lon, lastFix.altM, lastFix.speedKmh, lastFix.courseDeg, lastFix.hdop,
                  lastFix.sats, s.hrBpm, s.powerW, s.cadenceRpm, (int16_t)lastRssi, lastNetType, true};
    pushSample(smp);
  }

  // Latido sin GPS: el panel ve que el equipo está vivo (señal, red, batería, FC si la hay)
  if (!lastFix.valid && haveTime && now - lastBeatAt >= cfg.beatSec * 1000UL) {
    lastBeatAt = now;
    SensorSnapshot s = sensoresLeer(3000);
    if (lastRssi != INT16_MIN || batteryPct() >= 0 || s.hrBpm > 0) {
      Sample hb = {nowUtcMs(), 0, 0, MISSING, MISSING, MISSING, MISSING, 0, s.hrBpm, s.powerW, s.cadenceRpm,
                   (int16_t)lastRssi, lastNetType, false};
      pushSample(hb);
    }
  }

  if (netOk && now - lastSendAt >= max<uint32_t>(cfg.sendSec * 1000UL, backoffMs)) {
    lastSendAt = now;
    sendBatch();
  }

  // LED: azul parpadeando = buscando GPS · rojo lento = sin red
  if (!lastFix.valid) led(false, false, (now / 500) % 2);
  else if (!netOk) led((now / 1000) % 2, false, false);
}
