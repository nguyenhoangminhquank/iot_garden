#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>

#include "config.h"
#include "app_state.h"
#include "web_page.h"
#include "web.h"

extern bool apOn;                                        // main.cpp: đang phát AP dự phòng
void wifiStatusJson(JsonDocument &d);                    // main.cpp: trạng thái Wi-Fi/AP
bool wifiApplyNew(const String &ssid, const String &pass); // main.cpp: thử mạng mới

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

// Địa chỉ để truy cập trang: IP trong mạng router, hoặc 192.168.4.1 khi phát AP
static String currentIp() {
  if (WiFi.status() == WL_CONNECTED) return WiFi.localIP().toString();
  if (apOn)                          return WiFi.softAPIP().toString();
  return "";
}

static void sendState() {
  bool sta = (WiFi.status() == WL_CONNECTED);
  JsonDocument d;
  putNum(d, "temp",  app.temp);
  putNum(d, "humi",  app.humi);
  putNum(d, "light", app.light);
  putNum(d, "soil_min", app.soilMin);
  putNum(d, "n1_soil",  app.n1Soil);

  d["n1_pump"]   = app.n1Pump;
  d["n1_known"]  = app.n1Known;
  d["sensor_ok"] = app.sensorOk;

  d["fan"]  = app.fan;
  d["lamp"] = app.lamp;

  putNum(d, "temp_max",  app.tempMax);
  putNum(d, "light_min", app.lightMin);

  d["mqtt"] = mqttConnected();
  wifiStatusJson(d);                                // sta, sta_ssid, sta_ip, ap, ap_clients, ap_off_in...
  if (sta) d["wifi_rssi"] = WiFi.RSSI();
  else     d["wifi_rssi"] = nullptr;
  d["ip"]     = currentIp();
  d["uptime"] = millis() / 1000;
  d["fw"]     = FW_VERSION;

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
  publishState();          // mất MQTT (kể cả chế độ AP) thì publishState tự bỏ qua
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
  if (!requestPump(on, 20)) {      // lệnh bơm phải đi qua CoreIOT
    server.send(503, "text/plain", "Mat ket noi CoreIOT, khong gui duoc lenh toi Node 1");
    return;
  }
  sendState();     // trạng thái bơm thật sẽ cập nhật khi Node 1 báo về (vài giây)
}

// ---------- Cấu hình Wi-Fi (dùng ở chế độ AP) ----------
static void handleWifiScan() {
  if (!checkAuth()) return;
  JsonDocument d;
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_FAILED) {            // chưa quét: bắt đầu quét không chặn
    WiFi.scanNetworks(true);
    d["scanning"] = true;
  } else if (n == WIFI_SCAN_RUNNING) {
    d["scanning"] = true;
  } else {
    JsonArray a = d["networks"].to<JsonArray>();
    for (int i = 0; i < n && i < 20; i++) {
      JsonObject o = a.add<JsonObject>();
      o["ssid"] = WiFi.SSID(i);
      o["rssi"] = WiFi.RSSI(i);
      o["open"] = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN);
    }
    WiFi.scanDelete();
  }
  String out;
  serializeJson(d, out);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", out);
}

static void handleWifiSave() {
  if (!checkAuth()) return;
  String ssid = server.arg("ssid");
  String pass = server.arg("pass");
  ssid.trim();
  if (ssid.length() == 0 || ssid.length() > 32) {
    server.send(400, "text/plain", "Ten mang khong hop le");
    return;
  }
  if (pass.length() > 0 && (pass.length() < 8 || pass.length() > 63)) {
    server.send(400, "text/plain", "Mat khau phai tu 8 den 63 ky tu");
    return;
  }
  if (!wifiApplyNew(ssid, pass)) {
    server.send(409, "text/plain", "Dang thu ket noi, vui long doi");
    return;
  }
  server.send(200, "application/json", "{\"ok\":true}");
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
    Serial.println("[WEB] mDNS khoi dong that bai - dung dia chi IP");
  }

  server.on("/",          HTTP_GET,  handleRoot);
  server.on("/api/state", HTTP_GET,  handleState);
  server.on("/api/fan",   HTTP_POST, handleFan);
  server.on("/api/lamp",  HTTP_POST, handleLamp);
  server.on("/api/pump",  HTTP_POST, handlePump);
  server.on("/api/wifi/scan", HTTP_GET,  handleWifiScan);
  server.on("/api/wifi",      HTTP_POST, handleWifiSave);
  server.onNotFound(handleNotFound);
  server.begin();

  Serial.printf("[WEB] san sang: http://%s/\n", currentIp().c_str());
}

void webLoop() {
  server.handleClient();
}
