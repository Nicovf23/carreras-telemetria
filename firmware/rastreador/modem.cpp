#include "modem.h"
#include "config.h"

Modem modem;

static const uint32_t MODEM_BAUD = 115200;

void Modem::openUart(bool swapped) {
  // end() sobre un puerto nunca abierto bloquea el núcleo de Seeed
  if (uartOpen_) Serial1.end();
  uartOpen_ = true;
  uint8_t rx = swapped ? PIN_SERIAL1_TX : PIN_SERIAL1_RX;
  uint8_t tx = swapped ? PIN_SERIAL1_RX : PIN_SERIAL1_TX;
  Serial1.setPins(rx, tx);
  Serial1.begin(MODEM_BAUD);
  // La salida UTX de la placa "CAT1 24x24" necesita resistencia de subida en el lado del XIAO
  nrf_gpio_cfg_input(g_ADigitalPinMap[rx], NRF_GPIO_PIN_PULLUP);
}

static int64_t daysFromCivil(int y, unsigned m, unsigned d);

/** Mensajes que el A7670SA emite solo al arrancar: si aparecen sin haberlo pedido, se reinició. */
void Modem::noteLine(const String &line) {
  if (line.indexOf("ATREADY") >= 0 || line == "RDY" || line == "PB DONE") {
    if (!rebooted_) reboots++;
    rebooted_ = true;
  }
}

bool Modem::waitFor(const char *token, uint32_t timeoutMs, String *collected) {
  String line;
  uint32_t t0 = millis();
  while (millis() - t0 < timeoutMs) {
    while (Serial1.available()) {
      char c = Serial1.read();
      if (c == '\n') {
        line.trim();
        if (line.length()) {
          noteLine(line);
          if (collected) *collected += line + "\n";
          if (line.startsWith(token)) return true;
          if (line == "ERROR" || line.startsWith("+CME ERROR")) return false;
        }
        line = "";
      } else if (c != '\r') {
        line += c;
        // Indicadores que pueden llegar sin salto de línea ("DOWNLOAD", ">"). Para el resto
        // hay que esperar la línea completa: "+HTTPACTION:" sin su código daría un 0 falso.
        bool promptToken = strcmp(token, "DOWNLOAD") == 0 || strcmp(token, ">") == 0;
        if (promptToken && line == token) {
          if (collected) *collected += line + "\n";
          return true;
        }
      }
    }
    yield();
  }
  return false;
}

bool Modem::cmd(const String &c, uint32_t timeoutMs, String *resp, const char *expect) {
  // Descarta restos, pero fijándose en si son mensajes de arranque del módem
  String junk;
  while (Serial1.available()) {
    char ch = Serial1.read();
    if (ch == '\n') {
      junk.trim();
      noteLine(junk);
      junk = "";
    } else if (ch != '\r' && junk.length() < 64) {
      junk += ch;
    }
  }
  junk.trim();
  if (junk.length()) noteLine(junk);
  Serial1.print(c);
  Serial1.print("\r\n");
  return waitFor(expect, timeoutMs, resp);
}

bool Modem::begin(bool &swapped, uint32_t timeoutMs) {
  uint32_t t0 = millis();
  while (millis() - t0 < timeoutMs) {
    openUart(swapped);
    for (int i = 0; i < 3; i++) {
      if (cmd("AT", 700)) {
        configure();
        return true;
      }
    }
    swapped = !swapped;  // prueba la otra orientación TX/RX
  }
  return false;
}

void Modem::configure() {
  cmd("ATE0");
  cmd("AT+CMEE=1");
  cmd("AT+CTZU=1");  // hora automática de la red (para los latidos sin GPS)
  // Red: 2 = automático (4G y, si no hay, 2G) · 38 = solo LTE · 13 = solo GSM. El A7670SA no tiene 3G.
  cmd(String("AT+CNMP=") + (cfg.net == NET_4G ? "38" : cfg.net == NET_2G ? "13" : "2"), 5000);
  // APN: vacío = el que entrega la red. En 2G suele hacer falta ponerlo a mano.
  if (cfg.apn.length()) cmd("AT+CGDCONT=1,\"IP\",\"" + cfg.apn + "\"", 3000);
  // Si el módem quedó en "no buscar red" (+COPS=2 o selección manual), vuelve a automático.
  String r;
  if (cmd("AT+COPS?", 3000, &r) && (r.indexOf("+COPS: 1") >= 0 || r.indexOf("+COPS: 2") >= 0)) cmd("AT+COPS=0", 5000);
  // GNSS: GPS+GLONASS+Galileo (modo por defecto del A7670SA) y encendido
  r = "";
  if (cmd("AT+CGNSSPWR?", 2000, &r) && r.indexOf("+CGNSSPWR: 1") < 0) {
    cmd("AT+CGNSSPWR=1", 3000);
    waitFor("+CGNSSPWR: READY!", 15000, nullptr);
  }
  // TLS con SNI: sin SNI el saludo TLS falla (error 715) en servidores tipo Render
  cmd("AT+CSSLCFG=\"sslversion\",0,4");
  cmd("AT+CSSLCFG=\"authmode\",0,0");  // TODO producción: cargar CA y usar authmode 1
  cmd("AT+CSSLCFG=\"enableSNI\",0,1");
  rebooted_ = false;
}

bool Modem::alive() {
  for (int i = 0; i < 3; i++)
    if (cmd("AT", 1000)) return true;
  return false;
}

bool Modem::ensureGnss() {
  String r;
  if (!cmd("AT+CGNSSPWR?", 2000, &r) || r.indexOf("+CGNSSPWR: 0") < 0) return false;
  configure();  // se reinició: GNSS, TLS, red y APN se perdieron
  return true;
}

/** Lee <stat> de una respuesta "+CxREG: <n>,<stat>". -1 si no está. */
static int regField(const String &r, const char *tag) {
  int i = r.indexOf(tag);
  if (i < 0) return -1;
  int comma = r.indexOf(',', i);
  if (comma < 0) return -1;
  return r.substring(comma + 1).toInt();
}

int Modem::regStat() {
  String r;
  int best = -1;
  const char *q[] = {"AT+CEREG?", "AT+CGREG?", "AT+CREG?"};
  const char *t[] = {"+CEREG:", "+CGREG:", "+CREG:"};
  for (int k = 0; k < 3; k++) {
    r = "";
    if (!cmd(q[k], 2000, &r)) continue;
    int st = regField(r, t[k]);
    if (st == 1 || st == 5) return st;
    if (st > best) best = st;
  }
  return best < 0 ? 0 : best;
}

String Modem::netType() {
  String r;
  if (!cmd("AT+CPSI?", 2000, &r)) return "";
  int i = r.indexOf("+CPSI:");
  if (i < 0) return "";
  String t = r.substring(i + 6, r.indexOf(',', i));
  t.trim();
  if (t.startsWith("LTE")) return "LTE";
  if (t.startsWith("GSM")) return "GSM";
  return "";
}

bool Modem::ensureData() {
  String r;
  if (cmd("AT+CGATT?", 3000, &r) && r.indexOf("+CGATT: 0") >= 0) cmd("AT+CGATT=1", 30000);
  r = "";
  if (cmd("AT+CGACT?", 3000, &r) && r.indexOf("+CGACT: 1,1") < 0) return cmd("AT+CGACT=1,1", 30000);
  return true;
}

void Modem::radioReset() {
  cmd("AT+CFUN=0", 15000);
  delay(2000);
  cmd("AT+CFUN=1", 15000);
}

bool Modem::hardReset() {
  uint32_t before = reboots;  // este reinicio lo pedimos nosotros: no cuenta como espontáneo
  cmd("AT+CRESET", 3000);
  // Tarda ~15-25 s en volver; se espera su mensaje de arranque y luego que responda a AT.
  waitFor("PB DONE", 35000, nullptr);
  uint32_t t0 = millis();
  while (millis() - t0 < 15000) {
    if (cmd("AT", 1000)) {
      configure();
      reboots = before;
      return true;
    }
  }
  return false;
}

bool Modem::networkUtcMs(uint64_t &ms) {
  String r;
  if (!cmd("AT+CCLK?", 2000, &r)) return false;
  // +CCLK: "yy/MM/dd,hh:mm:ss±zz"  (zz en cuartos de hora, hora local)
  int i = r.indexOf("+CCLK: \"");
  if (i < 0) return false;
  String v = r.substring(i + 8);
  if (v.length() < 20) return false;
  int yy = v.substring(0, 2).toInt(), mo = v.substring(3, 5).toInt(), dd = v.substring(6, 8).toInt();
  int hh = v.substring(9, 11).toInt(), mi = v.substring(12, 14).toInt(), ss = v.substring(15, 17).toInt();
  int tz = v.substring(18, 20).toInt() * (v[17] == '-' ? -1 : 1);
  if (yy < 25 || mo < 1 || mo > 12 || dd < 1) return false;  // reloj sin ajustar (arranca en 1970/2000)
  int64_t secs = daysFromCivil(2000 + yy, mo, dd) * 86400 + hh * 3600 + mi * 60 + ss - (int64_t)tz * 15 * 60;
  ms = (uint64_t)secs * 1000;
  return true;
}

int Modem::rssiDbm() {
  String r;
  if (!cmd("AT+CSQ", 2000, &r)) return INT16_MIN;
  int i = r.indexOf("+CSQ:");
  if (i < 0) return INT16_MIN;
  int csq = r.substring(i + 5).toInt();
  if (csq == 99 || csq < 0) return INT16_MIN;
  return -113 + 2 * csq;  // 3GPP TS 27.007
}

/** Días desde 1970-01-01 para una fecha civil (algoritmo de H. Hinnant). */
static int64_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int64_t)doe - 719468;
}

/** Coordenada en grados decimales; admite también el formato NMEA ddmm.mmmm. */
static double parseCoord(const String &v, bool isLat) {
  double x = strtod(v.c_str(), nullptr);
  if (fabs(x) > (isLat ? 90.0 : 180.0)) {
    int deg = (int)(x / 100);
    x = deg + (x - deg * 100) / 60.0;
  }
  return x;
}

/**
 * Campo numérico dentro de un rango físico plausible; si está vacío, no es un número
 * o está fuera de rango, se devuelve MISSING (no se inventa ni se envía).
 */
static float field(const String &v, float lo, float hi, float scale = 1.0f) {
  if (!v.length()) return MISSING;
  for (unsigned i = 0; i < v.length(); i++) {
    char c = v[i];
    if (!(isdigit(c) || c == '.' || c == '-' || c == '+')) return MISSING;
  }
  float x = v.toFloat() * scale;
  return (x >= lo && x <= hi) ? x : MISSING;
}

bool Modem::readGnss(GnssFix &fix) {
  String r;
  fix.valid = false;
  if (!cmd("AT+CGNSSINFO", 2000, &r)) return false;
  int i = r.indexOf("+CGNSSINFO:");
  if (i < 0) return false;
  String data = r.substring(i + 11, r.indexOf('\n', i));
  data.trim();

  // Separa por comas (los campos vacíos se conservan)
  String tok[24];
  int n = 0, start = 0;
  for (int k = 0; k <= (int)data.length() && n < 24; k++) {
    if (k == (int)data.length() || data[k] == ',') {
      tok[n++] = data.substring(start, k);
      start = k + 1;
    }
  }
  // El número de campos de satélites varía según la versión: se localiza el indicador N/S.
  int ns = -1;
  for (int k = 1; k < n; k++) {
    if (tok[k] == "N" || tok[k] == "S") {
      ns = k;
      break;
    }
  }
  if (ns < 2 || ns + 6 >= n || tok[0].toInt() < 2) return false;  // sin fix 2D/3D

  fix.lat = parseCoord(tok[ns - 1], true) * (tok[ns] == "S" ? -1 : 1);
  fix.lon = parseCoord(tok[ns + 1], false) * (tok[ns + 2] == "W" ? -1 : 1);
  const String &date = tok[ns + 3];  // ddmmyy
  const String &time = tok[ns + 4];  // hhmmss.ss
  if (date.length() < 6 || time.length() < 6) return false;
  int dd = date.substring(0, 2).toInt(), mo = date.substring(2, 4).toInt(), yy = date.substring(4, 6).toInt();
  int hh = time.substring(0, 2).toInt(), mi = time.substring(2, 4).toInt();
  double ss = strtod(time.substring(4).c_str(), nullptr);
  int64_t days = daysFromCivil(2000 + yy, mo, dd);
  fix.utcMs = (uint64_t)((days * 86400 + hh * 3600 + mi * 60) * 1000) + (uint64_t)(ss * 1000);

  fix.altM = field(tok[ns + 5], -500, 9000);
  fix.speedKmh = field(tok[ns + 6], 0, 150, 1.852f);  // nudos → km/h
  fix.courseDeg = ns + 7 < n ? field(tok[ns + 7], 0, 360) : MISSING;
  fix.hdop = ns + 9 < n ? field(tok[ns + 9], 0, 99) : MISSING;
  uint8_t sats = 0;
  for (int k = 1; k < ns - 1; k++) sats += tok[k].toInt();
  fix.sats = sats;
  fix.valid = true;
  return true;
}

int Modem::httpPostJson(const String &url, const String &bearer, const String &body) {
  cmd("AT+HTTPTERM", 1000);  // por si quedó una sesión abierta
  if (!cmd("AT+HTTPINIT", 5000)) return -1;
  int code = -2;
  String r;
  // Tiempos de espera acotados (si el firmware del módem no los admite, se ignora)
  cmd("AT+HTTPPARA=\"CONNECTTO\",30");
  cmd("AT+HTTPPARA=\"RECVTO\",30");
  if (cmd("AT+HTTPPARA=\"URL\",\"" + url + "\"") && cmd("AT+HTTPPARA=\"CONTENT\",\"application/json\"") &&
      cmd("AT+HTTPPARA=\"USERDATA\",\"Authorization: Bearer " + bearer + "\"") &&
      (!url.startsWith("https://") || cmd("AT+HTTPPARA=\"SSLCFG\",0")) &&
      cmd("AT+HTTPDATA=" + String(body.length()) + ",10000", 5000, nullptr, "DOWNLOAD")) {
    Serial1.print(body);
    if (waitFor("OK", 10000, nullptr) && cmd("AT+HTTPACTION=1", 5000)) {
      // +HTTPACTION: <method>,<status|errcode>,<datalen>
      if (waitFor("+HTTPACTION:", 75000, &r)) {
        int i = r.indexOf("+HTTPACTION:");
        int c1 = r.indexOf(',', i);
        code = r.substring(c1 + 1).toInt();
      } else {
        code = -3;
      }
    }
  }
  cmd("AT+HTTPTERM", 2000);
  return code;
}

void Modem::passthrough(const String &line) {
  Serial1.print(line);
  Serial1.print("\r\n");
  String r;
  waitFor("OK", 3000, &r);
  Serial.print(r);
}
