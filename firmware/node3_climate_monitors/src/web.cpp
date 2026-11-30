#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>

#include "config.h"
#include "app_state.h"
#include "web_page.h"
#include "web.h"

static WebServer server(80);

// ---------- Tiện ích ----------
static bool checkAuth() {
  if (server.authenticate(WEB_USER, WEB_PASS)) return true;
  server.requestAuthentication(BASIC_AUTH, "Garden Node 3");
  return false;
}

static void putNum(JsonDocument &d, const char *key, float v) {
  if (isnan(v)) d[key] = nullptr;
  else          d[key] = roundf(v * 10) / 10.0;
}

static bool readFlag(const char *name, bool &out) {
  if (!server.hasArg(name)) {
    server.send(400, "text/plain", String("thieu tham so ") + name);
    return false;
  }
  String v = server.arg(name);
  if (v != "0" && v != "1") {
    server.send(400, "text/plain", String("tham so ") + name + " phai la 0 hoac 1");
    return false;
  }
  out = (v == "1");
  return true;
}

static void sendState() {
  JsonDocument d;
  putNum(d, "temp",  app.temp);
  putNum(d, "humi",  app.humi);
  putNum(d, "light", app.light);
  putNum(d, "soil_min", app.soilMin);
  putNum(d, "n1_soil",  app.n1Soil);

  d["n1_pump"]  = app.n1Pump;
  d["n1_known"] = app.n1Known;
  d["sensor_ok"] = app.sensorOk;

  d["fan"]  = app.fan;
  d["lamp"] = app.lamp;

  putNum(d, "temp_max",  app.tempMax);
  putNum(d, "light_min", app.lightMin);

  d["mqtt"]         = mqttConnected();
  d["wifi_rssi"]    = WiFi.RSSI();
  d["ip"]           = WiFi.localIP().toString();
  d["uptime"]       = millis() / 1000;
  d["fw"]           = FW_VERSION;

  String out;
  serializeJson(d, out);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", out);
}

// ---------- Handler ----------
static void handleRoot() {
  if (!checkAuth()) return;
  server.send(200, "text/html; charset=utf-8", WEB_PAGE);
}

static void handleState() {
  if (!checkAuth()) return;
  sendState();
}

static void handleFan() {
  if (!checkAuth()) return;
  bool on;
  if (!readFlag("on", on)) return;
  Serial.printf("[WEB] <- fan = %d\n", on);
  setFan(on);
  publishState();
  sendState();
}

static void handleLamp() {
  if (!checkAuth()) return;
  bool on;
  if (!readFlag("on", on)) return;
  Serial.printf("[WEB] <- lamp = %d\n", on);
  setLamp(on);
  publishState();
  sendState();
}

static void handlePump() {
  if (!checkAuth()) return;
  bool on;
  if (!readFlag("on", on)) return;
  Serial.printf("[WEB] <- pump (Node 1) = %d\n", on);
  if (!requestPump(on, 20)) {
    server.send(503, "text/plain", "Mat ket noi CoreIOT, khong gui duoc lenh toi Node 1");
    return;
  }
  sendState();     // trạng thái bơm thật sẽ cập nhật khi Node 1 báo về (vài giây)
}

static void handleNotFound() {
  server.send(404, "text/plain", "Khong tim thay: " + server.uri());
}

// ---------- API công khai ----------
void webBegin() {
  if (MDNS.begin(MDNS_NAME)) {
    MDNS.addService("http", "tcp", 80);
    Serial.printf("[WEB] mDNS: http://%s.local/\n", MDNS_NAME);
  } else {
    Serial.println("[WEB] mDNS khoi dong that bai – dung dia chi IP");
  }

  server.on("/",          HTTP_GET,  handleRoot);
  server.on("/api/state", HTTP_GET,  handleState);
  server.on("/api/fan",   HTTP_POST, handleFan);
  server.on("/api/lamp",  HTTP_POST, handleLamp);
  server.on("/api/pump",  HTTP_POST, handlePump);
  server.onNotFound(handleNotFound);
  server.begin();

  Serial.printf("[WEB] san sang: http://%s/\n", WiFi.localIP().toString().c_str());
}

void webLoop() {
  server.handleClient();
}