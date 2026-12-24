/*
 * WhiteHats Device - ESP32 and ESP8266 controlled over the internet (MIT license)
 *
 * Every few seconds the board asks the WhiteHats API for commands (POST /api/v1/refresh), runs them and
 * reports the result. Each command is delivered only once. The board appears in your account the first time
 * it connects, under the name in WH_DEVICE_LABEL.
 *
 * SECURITY
 *  - Always HTTPS, checking the certificate of the server (WH_ROOT_CA).
 *  - Use an API key tied to this board, with the "devices" permission only. If the board is stolen, revoke
 *    that key. E-mail and password also work, but then the board holds the key to your whole account.
 *  - Only the pins listed in WH_OUTPUTS can be switched. No command runs arbitrary code.
 *
 * HOW TO USE
 *  1. Arduino IDE, board manager: "esp32" (Espressif) 3.x or "esp8266" 3.x. Library: "ArduinoJson" 7.x.
 *  2. WhiteHats Devices writes secrets.h for you ("New board"). By hand: copy secrets.example.h to secrets.h.
 *  3. Upload. The serial monitor (115200) shows what is happening.
 *
 * COMMANDS
 *   <name> on|off|toggle          any output of WH_OUTPUTS, e.g. "fan on"
 *   light 01 on | relay 1 off     same, for outputs named light01 and relay1
 *   door open|close|toggle        output named "door" (a short pulse when DOOR_PULSE is true)
 *   pulse <name> <ms>             on for <ms> milliseconds (1 to 10000)
 *   pwm <name> <0-255>            outputs marked as PWM
 *   status                        state of the outputs, signal and memory
 *   reboot                        restarts the board
 *   custom <text>                 handled by onCustomCommand() below
 */

#include <Arduino.h>
#if defined(ESP8266)
  #include <ESP8266WiFi.h>
  #include <ESP8266HTTPClient.h>
  #include <WiFiClientSecureBearSSL.h>
  #define BOARD_TYPE "esp8266"
#else
  #include <WiFi.h>
  #include <WiFiClientSecure.h>
  #include <HTTPClient.h>
  #define BOARD_TYPE "esp32"
#endif
#include <ArduinoJson.h>
#include <time.h>

#include "secrets.h"

#define FW_VERSION BOARD_TYPE "-wifi-1.0.0"

struct Output {
  const char *name;   // used in the commands: lowercase letters, digits and "_"
  int pin;
  bool activeLow;     // relay boards that switch on with a low level
  bool pwm;           // accepts "pwm"
  bool state;
};

static Output OUTPUTS[] = { WH_OUTPUTS };
static const size_t OUTPUT_COUNT = sizeof(OUTPUTS) / sizeof(OUTPUTS[0]);

// door: true = "open" closes the relay for DOOR_PULSE_MS (gate motors); false = it stays until "close".
static const bool DOOR_PULSE = true;
static const uint32_t DOOR_PULSE_MS = 800;
static const uint32_t DEFAULT_INTERVAL_S = 5;   // the server may ask for another one

#if defined(ESP8266)
static BearSSL::WiFiClientSecure tls;
static BearSSL::X509List trustedRoot(WH_ROOT_CA);
#else
static WiFiClientSecure tls;
#endif
static String baseUrl;
static String token;                    // API key, or the token of the login
static uint32_t intervalMs = DEFAULT_INTERVAL_S * 1000UL;
static uint32_t lastRefresh = 0;
static uint32_t offAt[OUTPUT_COUNT];    // end of a pulse (0 = none)

// ------------------------------------------------------------------ your own code

// "custom <args>": return true when handled, and write the answer in reply.
static bool onCustomCommand(const String &args, String &reply) {
  (void)args;
  reply = "no custom command defined";
  return false;
}

// Add your sensor readings here: they show up in WhiteHats Devices and on the site.
static void onReport(JsonObject reported) {
  (void)reported;   // e.g. reported["temp"] = readTemperature();
}

// ------------------------------------------------------------------ outputs

static void writeOutput(Output &o, bool on) {
  o.state = on;
  digitalWrite(o.pin, (on != o.activeLow) ? HIGH : LOW);
}

static Output *findOutput(const String &name) {
  for (size_t i = 0; i < OUTPUT_COUNT; i++)
    if (name.equalsIgnoreCase(OUTPUTS[i].name)) return &OUTPUTS[i];
  return nullptr;
}

static void pulseOutput(Output &o, uint32_t ms) {
  writeOutput(o, true);
  uint32_t end = millis() + ms;
  offAt[&o - OUTPUTS] = end ? end : 1;
}

static void fillState(JsonObject s) {
  for (size_t i = 0; i < OUTPUT_COUNT; i++) s[OUTPUTS[i].name] = OUTPUTS[i].state;
  s["rssi"] = WiFi.RSSI();
  s["uptime"] = (uint32_t)(millis() / 1000);
  onReport(s);
}

// ------------------------------------------------------------------ commands

static bool switchOutput(Output &o, const String &word, String &reply) {
  bool on;
  if (word == "on" || word == "open") on = true;
  else if (word == "off" || word == "close") on = false;
  else if (word == "toggle") on = !o.state;
  else { reply = "use on, off or toggle"; return false; }

  if (on && DOOR_PULSE && String(o.name) == "door") pulseOutput(o, DOOR_PULSE_MS);
  else {
    offAt[&o - OUTPUTS] = 0;
    writeOutput(o, on);
  }
  reply = String(o.name) + (on ? " on" : " off");
  return true;
}

static String takeWord(String &rest) {
  int sp = rest.indexOf(' ');
  String word = sp < 0 ? rest : rest.substring(0, sp);
  rest = sp < 0 ? String("") : rest.substring(sp + 1);
  rest.trim();
  return word;
}

static bool runCommand(String cmd, String &reply, bool &restart) {
  cmd.trim();
  String rest = cmd;
  String verb = takeWord(rest);
  verb.toLowerCase();
  if (verb == "custom") return onCustomCommand(rest, reply);
  rest.toLowerCase();

  if (verb == "status") {
    JsonDocument doc;
    fillState(doc.to<JsonObject>());
    serializeJson(doc, reply);
    return true;
  }
  if (verb == "reboot") {
    restart = true;          // after the result is sent
    reply = "restarting";
    return true;
  }
  if (verb == "pulse" || verb == "pwm") {
    Output *o = findOutput(takeWord(rest));
    long v = rest.toInt();
    if (!o) { reply = "unknown output"; return false; }
    if (verb == "pulse") {
      if (v < 1 || v > 10000) { reply = "ms must be from 1 to 10000"; return false; }
      pulseOutput(*o, (uint32_t)v);
    } else {
      if (!o->pwm) { reply = "this output has no PWM"; return false; }
      v = constrain(v, 0L, 255L);
      offAt[o - OUTPUTS] = 0;
      analogWrite(o->pin, o->activeLow ? 255 - v : v);
      o->state = v > 0;
    }
    reply = String(o->name) + " " + verb + " " + v;
    return true;
  }
  if (verb == "light" || verb == "relay") {   // "light 01 on" -> light01
    String number = takeWord(rest);
    char name[16];
    snprintf(name, sizeof(name), verb == "light" ? "light%02ld" : "relay%ld", number.toInt());
    Output *o = findOutput(name);
    if (!o) { reply = String("unknown output: ") + name; return false; }
    return switchOutput(*o, rest, reply);
  }
  if (Output *o = findOutput(verb)) return switchOutput(*o, rest, reply);

  reply = "unknown command";
  return false;
}

// ------------------------------------------------------------------ network

static void connectWifi() {
  if (WiFi.status() == WL_CONNECTED) return;
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("Wi-Fi");
  for (int i = 0; i < 60 && WiFi.status() != WL_CONNECTED; i++) {
    delay(500);
    Serial.print('.');
  }
  Serial.println(WiFi.status() == WL_CONNECTED ? " ok" : " failed");
}

// TLS can only check the certificate when the clock is right.
static void syncClock() {
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  for (int i = 0; i < 40 && time(nullptr) < 1700000000; i++) delay(250);
}

// POST to the API; returns the HTTP status and the body of the answer.
static int post(const String &path, const String &body, String &answer) {
  HTTPClient http;
  http.setTimeout(10000);
  if (!http.begin(tls, baseUrl + path)) return -1;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Accept", "application/json");
  http.addHeader("User-Agent", "WhiteHats-Device/" FW_VERSION);
  http.addHeader("X-Device-Label", WH_DEVICE_LABEL);
  if (token.length()) http.addHeader("Authorization", String("Bearer ") + token);
  int code = http.POST(body);
  if (code > 0) answer = http.getString();
  http.end();
  return code;
}

// Only used without an API key.
static bool login() {
  JsonDocument req;
  req["email"] = WH_EMAIL;
  req["password"] = WH_PASSWORD;
  req["remember"] = true;
  req["device_name"] = WH_DEVICE_LABEL;
  String body, answer;
  serializeJson(req, body);
  int code = post("auth/login", body, answer);
  JsonDocument res;
  if (code != 200 || deserializeJson(res, answer) || !res["token"].is<const char *>()) {
    Serial.printf("login failed (HTTP %d)\n", code);
    return false;
  }
  token = res["token"].as<String>();
  return true;
}

static void refresh() {
  if (!token.length() && !login()) return;

  JsonDocument req;
  req["firmware"] = FW_VERSION;
  req["type"] = BOARD_TYPE;
  fillState(req["reported"].to<JsonObject>());
  String body, answer;
  serializeJson(req, body);

  int code = post("v1/refresh", body, answer);
  if (code != 200) {
    Serial.printf("refresh failed (HTTP %d)\n", code);
    if (code == 401 && !strlen(WH_API_KEY)) token = "";   // expired: log in again
    return;
  }
  JsonDocument res;
  if (deserializeJson(res, answer)) { Serial.println("invalid answer"); return; }

  uint32_t interval = res["interval"] | DEFAULT_INTERVAL_S;
  intervalMs = constrain(interval, 2u, 3600u) * 1000UL;

  bool restart = false;
  for (JsonObject c : res["data"].as<JsonArray>()) {
    String id = c["id"] | "";
    String cmd = c["command"] | "";
    String reply;
    bool ok = runCommand(cmd, reply, restart);
    Serial.printf("> %s -> %s (%s)\n", cmd.c_str(), ok ? "ok" : "error", reply.c_str());
    if (!id.length()) continue;
    JsonDocument result;
    result["status"] = ok ? "done" : "failed";
    result["output"] = reply.substring(0, 500);
    String resultBody, ignored;
    serializeJson(result, resultBody);
    post("v1/commands/" + id + "/result", resultBody, ignored);
  }
  if (restart) { delay(500); ESP.restart(); }
}

// ------------------------------------------------------------------ setup / loop

void setup() {
  Serial.begin(115200);
#if defined(ESP8266)
  analogWriteRange(255);
#endif
  for (size_t i = 0; i < OUTPUT_COUNT; i++) {
    pinMode(OUTPUTS[i].pin, OUTPUT);
    writeOutput(OUTPUTS[i], false);
    offAt[i] = 0;
  }
  connectWifi();
  syncClock();
#if defined(ESP8266)
  tls.setTrustAnchors(&trustedRoot);
#else
  tls.setCACert(WH_ROOT_CA);
#endif
  baseUrl = String("https://") + WH_HOST + ":" + WH_PORT + "/api/";
  token = WH_API_KEY;
}

void loop() {
  for (size_t i = 0; i < OUTPUT_COUNT; i++) {   // ends the pulses without blocking
    if (offAt[i] && (int32_t)(millis() - offAt[i]) >= 0) {
      offAt[i] = 0;
      writeOutput(OUTPUTS[i], false);
    }
  }
  connectWifi();
  if (WiFi.status() == WL_CONNECTED && millis() - lastRefresh >= intervalMs) {
    lastRefresh = millis();
    refresh();
  }
  delay(20);
}
