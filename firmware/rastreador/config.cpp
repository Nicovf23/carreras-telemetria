#include "config.h"
#include <Adafruit_LittleFS.h>
#include <InternalFileSystem.h>

using namespace Adafruit_LittleFS_Namespace;

static const char *CFG_FILE = "/rastreador.cfg";
Config cfg;
void (*onNetConfigChanged)() = nullptr;
void (*onHrConfigChanged)() = nullptr;

const char *netModeName(NetMode m) { return m == NET_4G ? "4g" : m == NET_2G ? "2g" : "auto"; }

static void defaults() {
  cfg.token = "";
  cfg.url = "";
  cfg.apn = "";
  cfg.sampleSec = 5;
  cfg.sendSec = 5;
  cfg.beatSec = 30;
  cfg.net = NET_AUTO;
  cfg.hrBle = false;
  cfg.hrMac = "";
  cfg.uartSwapped = false;
  cfg.battery = false;
}

/** Quita caracteres invisibles (p. ej. el Ctrl+V que algunas terminales envían al pegar). */
static String clean(const String &v) {
  String o;
  for (unsigned i = 0; i < v.length(); i++)
    if (v[i] > 32 && v[i] < 127) o += v[i];
  return o;
}

static void applyKey(const String &k, const String &rawV) {
  String v = (k == "token" || k == "url" || k == "apn" || k == "hrmac") ? clean(rawV) : rawV;
  if (k == "token") cfg.token = v;
  else if (k == "url") cfg.url = v;
  else if (k == "apn") cfg.apn = v;
  else if (k == "beat") cfg.beatSec = constrain(v.toInt(), 10, 600);
  else if (k == "hrble") cfg.hrBle = v == "1";
  else if (k == "hrmac") cfg.hrMac = v;
  else if (k == "net") cfg.net = (NetMode)constrain(v.toInt(), 0, 2);
  else if (k == "sample") cfg.sampleSec = constrain(v.toInt(), 1, 60);
  else if (k == "send") cfg.sendSec = constrain(v.toInt(), 2, 300);
  else if (k == "swap") cfg.uartSwapped = v == "1";
  else if (k == "battery") cfg.battery = v == "1";
}

void configBegin() {
  defaults();
  InternalFS.begin();
  File f(InternalFS);
  if (!f.open(CFG_FILE, FILE_O_READ)) return;
  String line;
  while (f.available()) {
    char c = f.read();
    if (c == '\n') {
      int eq = line.indexOf('=');
      if (eq > 0) applyKey(line.substring(0, eq), line.substring(eq + 1));
      line = "";
    } else if (c != '\r') {
      line += c;
    }
  }
  f.close();
}

bool configSave() {
  InternalFS.remove(CFG_FILE);
  File f(InternalFS);
  if (!f.open(CFG_FILE, FILE_O_WRITE)) return false;
  f.print("token=" + cfg.token + "\n");
  f.print("url=" + cfg.url + "\n");
  f.print("sample=" + String(cfg.sampleSec) + "\n");
  f.print("send=" + String(cfg.sendSec) + "\n");
  f.print("apn=" + cfg.apn + "\n");
  f.print("beat=" + String(cfg.beatSec) + "\n");
  f.print("net=" + String((int)cfg.net) + "\n");
  f.print(String("swap=") + (cfg.uartSwapped ? "1" : "0") + "\n");
  // Antes no se guardaba: 'bateria si' se perdía al reiniciar.
  f.print(String("battery=") + (cfg.battery ? "1" : "0") + "\n");
  f.print(String("hrble=") + (cfg.hrBle ? "1" : "0") + "\n");
  f.print("hrmac=" + cfg.hrMac + "\n");
  f.close();
  return true;
}

String configSerial() {
  int dot = cfg.token.indexOf('.');
  return dot > 0 ? cfg.token.substring(0, dot) : String("");
}

void configPrint() {
  Serial.println("--- Configuracion ---");
  Serial.println("Serie:     " + (configSerial().length() ? configSerial() : String("(sin token)")));
  // El secreto nunca se muestra completo
  String hint = cfg.token.length() > 4 ? "..." + cfg.token.substring(cfg.token.length() - 4) : String("(vacio)");
  Serial.println("Token:     " + hint);
  Serial.println("URL:       " + (cfg.url.length() ? cfg.url : String("(sin URL)")));
  Serial.println("Muestreo:  cada " + String(cfg.sampleSec) + " s · envio cada " + String(cfg.sendSec) + " s");
  Serial.println("Latido:    cada " + String(cfg.beatSec) + " s cuando no hay GPS");
  Serial.println(String("Red:       ") + netModeName(cfg.net) + " · APN " + (cfg.apn.length() ? cfg.apn : String("(automatico)")));
  Serial.println(String("Pulso:     ") + (cfg.hrBle ? "Bluetooth activado" : "desactivado (no tiene pulsometro)") +
                 (cfg.hrBle ? (cfg.hrMac.length() ? " · emparejado con " + cfg.hrMac : String(" · se emparejara con el primero que encuentre")) : String("")));
  Serial.println(String("Bateria:   ") + (cfg.battery ? "Li-Po conectada" : "no se informa (sin Li-Po)"));
  Serial.println(String("UART:      ") + (cfg.uartSwapped ? "RX en D6 / TX en D7" : "RX en D7 / TX en D6"));
}

bool configCommand(const String &raw) {
  String line = raw;
  line.trim();
  int sp = line.indexOf(' ');
  String cmd = sp > 0 ? line.substring(0, sp) : line;
  String arg = sp > 0 ? line.substring(sp + 1) : String("");
  arg.trim();
  cmd.toLowerCase();
  if (cmd == "token" || cmd == "url" || cmd == "apn") arg = clean(arg);

  if (cmd == "token") {
    // Formato del token generado por la plataforma: SERIE.SECRETO
    int dot = arg.indexOf('.');
    if (dot < 3 || arg.length() - dot < 17) {
      Serial.println("Token no valido. Formato: SERIE.SECRETO (lo da el panel al registrar el dispositivo)");
      return true;
    }
    cfg.token = arg;
  } else if (cmd == "url") {
    if (!arg.startsWith("https://") && !arg.startsWith("http://")) {
      Serial.println("URL no valida. Ejemplo: https://mi-app.onrender.com/api/v1/telemetry");
      return true;
    }
    cfg.url = arg;
  } else if (cmd == "muestreo") {
    cfg.sampleSec = constrain(arg.toInt(), 1, 60);
  } else if (cmd == "envio") {
    cfg.sendSec = constrain(arg.toInt(), 2, 300);
  } else if (cmd == "latido") {
    cfg.beatSec = constrain(arg.toInt(), 10, 600);
  } else if (cmd == "red") {
    arg.toLowerCase();
    if (arg == "auto") cfg.net = NET_AUTO;
    else if (arg == "4g" || arg == "lte") cfg.net = NET_4G;
    else if (arg == "2g" || arg == "gsm") cfg.net = NET_2G;
    else {
      Serial.println("Uso: red auto | 4g | 2g   (el A7670SA no tiene 3G)");
      return true;
    }
  } else if (cmd == "apn") {
    cfg.apn = (arg == "auto" || arg == "-") ? String("") : arg;
  } else if (cmd == "pulso") {
    String a = arg;
    a.toLowerCase();
    if (a == "no" || a == "off") cfg.hrBle = false;
    else if (a == "ble" || a == "si") cfg.hrBle = true;
    else if (a == "olvidar") cfg.hrMac = "";
    else if (a.startsWith("ble ") && a.length() == 21) {
      cfg.hrBle = true;
      cfg.hrMac = arg.substring(4);
      cfg.hrMac.toUpperCase();
    } else {
      Serial.println("Uso: pulso ble · pulso ble AA:BB:CC:DD:EE:FF · pulso olvidar · pulso no");
      return true;
    }
  } else if (cmd == "bateria") {
    cfg.battery = arg == "si" || arg == "1";
  } else if (cmd == "borrar") {
    defaults();
  } else if (cmd == "config") {
    configPrint();
    return true;
  } else {
    return false;
  }
  Serial.println(configSave() ? "Guardado." : "ERROR al guardar en flash");
  configPrint();
  if ((cmd == "red" || cmd == "apn" || cmd == "borrar") && onNetConfigChanged) onNetConfigChanged();
  if ((cmd == "pulso" || cmd == "borrar") && onHrConfigChanged) onHrConfigChanged();
  return true;
}
