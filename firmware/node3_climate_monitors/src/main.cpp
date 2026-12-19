#include <Arduino.h>
#include <WiFi.h>
#include <Wire.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <DHT20.h>
#include "config.h"
#include "app_state.h"
#include "web.h"
#include "ota.h"
#include <Adafruit_NeoPixel.h>
#include <Preferences.h>
Adafruit_NeoPixel lamp(4, PIN_LAMP, NEO_GRB + NEO_KHZ800);

#define FW_TITLE          "garden-node3"
#define SENSOR_PERIOD_MS  2000UL     // đọc cảm biến mỗi 2 s
#define RETRY_PERIOD_MS   10000UL    // thử lại Wi-Fi / MQTT mỗi 10 s

// ---- AP dự phòng (quy trình cấu hình Wi-Fi) ----
#ifndef AP_SSID
#define AP_SSID             "GardenNode3"
#endif
#ifndef AP_PASS
#define AP_PASS             "garden123"   // tối thiểu 8 ký tự
#endif
#ifndef AP_START_AFTER_MS
#define AP_START_AFTER_MS   15000UL       // mất router quá 15 s thì phát AP
#endif
#define AP_RETRY_MS         30000UL       // đang phát AP: 30 s thử lại router một lần (chỉ khi không ai nối vào AP)
#define AP_MIN_HOLD_MS      120000UL      // AP giữ tối thiểu 2 phút kể từ lúc bật
#define AP_AFTER_CONNECT_MS 30000UL       // cấu hình Wi-Fi thành công: giữ AP thêm 30 s để người dùng xem IP mới
#define WIFI_TRY_MS         20000UL       // thời gian thử mạng mới người dùng nhập


static const char *TOPIC_TELE       = "v1/devices/me/telemetry";
static const char *TOPIC_ATTR       = "v1/devices/me/attributes";
static const char *TOPIC_ATTR_REQ   = "v1/devices/me/attributes/request/1";
static const char *TOPIC_ATTR_RESP  = "v1/devices/me/attributes/response/+";
static const char *TOPIC_RPC_REQ    = "v1/devices/me/rpc/request/+";
static const char *PREFIX_RPC_REQ   = "v1/devices/me/rpc/request/";
static const char *PREFIX_ATTR_RESP = "v1/devices/me/attributes/response/";
static const char *TOPIC_FW_RESP    = "v2/fw/response/+/chunk/+";

WiFiClient   net;
PubSubClient mqtt(net);
DHT20        dht(&Wire);

AppState app;

uint32_t intervalMs    = 10000;       // chu kỳ gửi telemetry (shared attr "interval")
uint32_t lastSensor    = 0;
uint32_t lastSend      = 0;
uint32_t lastWifiRetry = 0;
uint32_t lastMqttRetry = 0;
bool     webStarted    = false;
bool     apOn          = false;       // đang phát AP dự phòng (web.cpp dùng qua extern)
uint32_t wifiLostSince = 0;           // thời điểm bắt đầu mất router (0 = đang có router)
uint32_t apStartedAt   = 0;           // lúc bật AP
uint32_t apStopAt      = 0;           // thời điểm được phép tắt AP (0 = chưa hẹn)
bool     apStopForce   = false;       // true: tắt đúng hẹn dù còn thiết bị nối vào AP

String   staSsid, staPass;            // mạng router đang dùng (lưu NVS, mặc định từ config.h)
String   newSsid, newPass;            // mạng người dùng vừa nhập trên trang web
bool     wifiTrying    = false;       // đang thử mạng mới
bool     wifiFailed    = false;       // lần thử gần nhất thất bại
uint32_t wifiTryStart  = 0;

// ================= Lưu cấu hình Wi-Fi (NVS) =================
void loadWifi() {
  Preferences p;
  p.begin("wifi", true);
  staSsid = p.getString("ssid", WIFI_SSID);
  staPass = p.getString("pass", WIFI_PASS);
  p.end();
}

void saveWifi() {
  Preferences p;
  p.begin("wifi", false);
  p.putString("ssid", staSsid);
  p.putString("pass", staPass);
  p.end();
}

// ================= AP dự phòng =================
void startAP() {
  if (apOn) return;
  WiFi.setAutoReconnect(false);              // không để driver tự nối lại router làm rớt AP
  WiFi.mode(WIFI_AP_STA);                    // giữ STA để vẫn thử lại router
  WiFi.softAP(AP_SSID, AP_PASS);
  apOn = true;
  apStartedAt = millis();
  apStopAt = 0; apStopForce = false;
  Serial.printf("[AP] bat Wi-Fi rieng \"%s\", web: http://%s/\n",
                AP_SSID, WiFi.softAPIP().toString().c_str());
}

void stopAP() {
  if (!apOn) return;
  WiFi.softAPdisconnect(true);               // tắt AP, quay về chỉ STA
  WiFi.setAutoReconnect(true);
  apOn = false;
  apStopAt = 0; apStopForce = false; wifiFailed = false;
  Serial.println("[AP] da tat, dung lai Wi-Fi chinh");
}

// Gọi từ web.cpp khi người dùng bấm "Lưu và kết nối"
bool wifiApplyNew(const String &ssid, const String &pass) {
  if (wifiTrying) return false;
  newSsid = ssid; newPass = pass;
  wifiTrying = true; wifiFailed = false; wifiTryStart = millis();
  Serial.printf("[WIFI] thu mang moi \"%s\"\n", ssid.c_str());
  WiFi.disconnect(false);                    // chỉ ngắt STA, AP vẫn phát
  WiFi.begin(newSsid.c_str(), newPass.c_str());
  return true;
}

// Gọi từ web.cpp để đưa trạng thái Wi-Fi vào /api/state
void wifiStatusJson(JsonDocument &d) {
  bool sta = (WiFi.status() == WL_CONNECTED);
  d["sta"]         = sta;
  d["sta_ssid"]    = wifiTrying ? newSsid : staSsid;
  d["sta_ip"]      = sta ? WiFi.localIP().toString() : String("");
  d["wifi_trying"] = wifiTrying;
  d["wifi_failed"] = wifiFailed;
  d["ap"]          = apOn;
  if (apOn) {
    int clients = WiFi.softAPgetStationNum();
    d["ap_ssid"]    = AP_SSID;
    d["ap_clients"] = clients;
    if (apStopAt && (apStopForce || clients == 0)) {
      uint32_t now = millis();
      d["ap_off_in"] = (apStopAt > now) ? (apStopAt - now) / 1000 : 0;
    }
  }
}

// ================= Đầu ra =================
void applyOutput(uint8_t pin, bool on, uint8_t activeLevel) {
  digitalWrite(pin, on ? activeLevel : !activeLevel);
}

void setFan(bool on)  { app.fan  = on; applyOutput(PIN_FAN,  on, FAN_ACTIVE);  Serial.printf("[OUT] fan  = %d\n", on); }
void setLamp(bool on) {
  app.lamp = on;
  lamp.fill(on ? lamp.Color(255, 0, 180) : 0);
  lamp.show();
  Serial.printf("[OUT] lamp = %d\n", on);
}

// ================= MQTT =================
bool mqttConnected() { return mqtt.connected(); }

void publishJson(const char *topic, JsonDocument &doc) {
  if (!mqtt.connected()) return;
  char buf[256];
  size_t n = serializeJson(doc, buf, sizeof(buf));
  mqtt.publish(topic, (const uint8_t *)buf, n, false);
  Serial.printf("[MQTT] -> %s %s\n", topic, buf);
}

void publishState() {
  JsonDocument doc;
  doc["fan"]  = app.fan;
  doc["lamp"] = app.lamp;
  publishJson(TOPIC_TELE, doc);
}

// Client-side RPC: Node 3 → CoreIOT → rule chain Node3Commands → gardenNode1 → gateway → Node 1
bool requestPump(bool on, uint16_t durSec) {
  if (!mqtt.connected()) return false;
  static uint32_t rpcId = 0;
  char topic[48];
  snprintf(topic, sizeof(topic), "v1/devices/me/rpc/request/%lu", (unsigned long)++rpcId);
  JsonDocument d;
  d["method"]        = "setPump";
  d["params"]["on"]  = on;
  d["params"]["dur"] = durSec;
  publishJson(topic, d);
  return true;
}
// ================= Cảm biến =================
void readSensors() {
  int status = dht.read();
  if (status == DHT20_OK) {
    app.temp     = dht.getTemperature();
    app.humi     = dht.getHumidity();
    app.sensorOk = true;
  } else if (status != DHT20_ERROR_LASTREAD) {
    app.temp = app.humi = NAN;
    app.sensorOk = false;
    Serial.printf("[DHT20] loi doc, status=%d\n", status);
  }

  int pct = map(analogRead(PIN_LIGHT), 0, 4095, 0, 100);
  if (LIGHT_INVERT) pct = 100 - pct;
  app.light = pct;
}

void sendTelemetry() {
  JsonDocument doc;
  if (app.sensorOk) {
    doc["temp"] = roundf(app.temp * 10) / 10.0;
    doc["humi"] = roundf(app.humi * 10) / 10.0;
  }
  doc["sensor_ok"] = app.sensorOk;
  doc["light"]     = (int)app.light;
  doc["fan"]       = app.fan;
  doc["lamp"]      = app.lamp;
  doc["rssi"]      = WiFi.RSSI();
  publishJson(TOPIC_TELE, doc);
}

// ================= Shared attributes =================
void applySharedAttributes(JsonVariantConst attrs) {
  if (attrs["interval"].is<int>()) {
    int s = attrs["interval"].as<int>();
    if (s >= 2 && s <= 3600) { intervalMs = (uint32_t)s * 1000; Serial.printf("[ATTR] interval = %d s\n", s); }
  }
  if (attrs["temp_max"].is<float>()) {
    app.tempMax = attrs["temp_max"].as<float>();
    Serial.printf("[ATTR] temp_max = %.1f\n", app.tempMax);
  }
  if (attrs["light_min"].is<float>()) {
    app.lightMin = attrs["light_min"].as<float>();
    Serial.printf("[ATTR] light_min = %.1f\n", app.lightMin);
  }
  if (attrs["soil_min"].is<float>()) {
    app.soilMin = attrs["soil_min"].as<float>();
    Serial.printf("[ATTR] soil_min = %.1f\n", app.soilMin);
  }
  if (attrs["n1_soil"].is<float>()) { app.n1Soil = attrs["n1_soil"].as<float>(); app.n1Known = true; }
  if (attrs["n1_pump"].is<bool>())  { app.n1Pump = attrs["n1_pump"].as<bool>();  app.n1Known = true; }
  otaOnSharedAttributes(attrs);
}

// ================= RPC =================
bool paramAsBool(JsonVariantConst p) {
  if (p.is<bool>())          return p.as<bool>();
  if (p["value"].is<bool>()) return p["value"].as<bool>();
  if (p.is<int>())           return p.as<int>() != 0;
  return false;
}

void handleRpc(const char *reqId, JsonDocument &req) {
  const char *method = req["method"] | "";
  JsonVariantConst params = req["params"];
  String respTopic = String("v1/devices/me/rpc/response/") + reqId;
  String resp;

  Serial.printf("[RPC] <- id=%s method=%s\n", reqId, method);

  if      (strcmp(method, "setFan")  == 0) { setFan(paramAsBool(params));  resp = app.fan  ? "true" : "false"; publishState(); }
  else if (strcmp(method, "getFan")  == 0) { resp = app.fan  ? "true" : "false"; }
  else if (strcmp(method, "setLamp") == 0) { setLamp(paramAsBool(params)); resp = app.lamp ? "true" : "false"; publishState(); }
  else if (strcmp(method, "getLamp") == 0) { resp = app.lamp ? "true" : "false"; }
  else if (strcmp(method, "setPump") == 0) {          // dashboard -> Node 3 -> Node3Commands -> Node 1
    bool on = paramAsBool(params);
    resp = requestPump(on, 20) ? (on ? "true" : "false") : "{\"error\":\"mqtt\"}";
  }
  else if (strcmp(method, "getPump") == 0) { resp = app.n1Pump ? "true" : "false"; }   // trạng thái bơm Node 1 (n1_pump)
  else if (strcmp(method, "getState") == 0) {
    JsonDocument s;
    s["fan"] = app.fan; s["lamp"] = app.lamp; s["fw_version"] = FW_VERSION;
    serializeJson(s, resp);
  } else {
    resp = "{\"error\":\"unknown method\"}";
  }

  mqtt.publish(respTopic.c_str(), resp.c_str());
  Serial.printf("[RPC] -> %s %s\n", respTopic.c_str(), resp.c_str());
}

void onMessage(char *topic, byte *payload, unsigned int len) {
  if (otaHandleMessage(topic, payload, len)) return;
  JsonDocument doc;
  if (deserializeJson(doc, payload, len)) {
    Serial.printf("[MQTT] JSON loi tren topic %s\n", topic);
    return;
  }
  if (strncmp(topic, PREFIX_RPC_REQ, strlen(PREFIX_RPC_REQ)) == 0) {
    handleRpc(topic + strlen(PREFIX_RPC_REQ), doc);
  } else if (strncmp(topic, PREFIX_ATTR_RESP, strlen(PREFIX_ATTR_RESP)) == 0) {
    applySharedAttributes(doc["shared"]);
  } else if (strcmp(topic, TOPIC_ATTR) == 0) {
    applySharedAttributes(doc);
  }
}

// ================= Kết nối =================
void connectWifiBlocking(uint32_t waitMs) {
  Serial.printf("[WIFI] ket noi %s", staSsid.c_str());
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(staSsid.c_str(), staPass.c_str());
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < waitMs) { delay(500); Serial.print("."); }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED)
    Serial.printf("[WIFI] OK, IP=%s RSSI=%d\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  else
    Serial.println("[WIFI] that bai, se thu lai trong loop");
}

bool connectMqtt() {
  String clientId = "node3-" + WiFi.macAddress();
  Serial.printf("[MQTT] ket noi %s:%d ... ", COREIOT_HOST, COREIOT_PORT);
  if (!mqtt.connect(clientId.c_str(), DEVICE_TOKEN, nullptr)) {
    Serial.printf("loi, state=%d\n", mqtt.state());
    return false;
  }
  Serial.println("OK");

  mqtt.subscribe(TOPIC_RPC_REQ);
  mqtt.subscribe(TOPIC_ATTR);
  mqtt.subscribe(TOPIC_ATTR_RESP);
  mqtt.subscribe(TOPIC_FW_RESP);

  JsonDocument info;
  info["fw_title"]   = FW_TITLE;
  info["fw_version"] = FW_VERSION;
  info["ip"]         = WiFi.localIP().toString();
  info["mac"]        = WiFi.macAddress();
  publishJson(TOPIC_ATTR, info);
  otaReportCurrent();

  mqtt.publish(TOPIC_ATTR_REQ,
    "{\"sharedKeys\":\"interval,temp_max,light_min,soil_min,n1_soil,n1_pump,fw_title,fw_version,fw_size,fw_checksum,fw_checksum_algorithm\"}");
  publishState();
  return true;
}

// ================= setup / loop =================
void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.printf("\n=== %s v%s ===\n", FW_TITLE, FW_VERSION);

  pinMode(PIN_FAN,  OUTPUT);
  lamp.begin();
  lamp.setBrightness(120);
  lamp.clear(); lamp.show();
  setFan(false);
  setLamp(false);

  Wire.begin(PIN_SDA, PIN_SCL);
  dht.begin();
  analogReadResolution(12);

  mqtt.setServer(COREIOT_HOST, COREIOT_PORT);
  mqtt.setCallback(onMessage);
  mqtt.setBufferSize(4096);
  otaBegin(&mqtt, FW_TITLE, FW_VERSION);
  mqtt.setSocketTimeout(5);

  loadWifi();
  connectWifiBlocking(15000);
  if (WiFi.status() != WL_CONNECTED) startAP();   // khởi động không có router: phát AP ngay
}

void loop() {
  uint32_t now = millis();

  // 1. Cảm biến: luôn chạy
  if (now - lastSensor >= SENSOR_PERIOD_MS) { lastSensor = now; readSensors(); }

  // 2. Wi-Fi
  bool staOk = (WiFi.status() == WL_CONNECTED);

  // 2a. Đang thử mạng mới người dùng nhập trên trang web
  if (wifiTrying) {
    if (staOk && WiFi.SSID() == newSsid) {
      staSsid = newSsid; staPass = newPass; saveWifi();       // chỉ lưu khi kết nối thành công
      wifiTrying = false;
      Serial.printf("[WIFI] mang moi OK, IP=%s, da luu cau hinh\n", WiFi.localIP().toString().c_str());
      if (apOn) { apStopAt = now + AP_AFTER_CONNECT_MS; apStopForce = true; }
    } else if (now - wifiTryStart >= WIFI_TRY_MS) {
      wifiTrying = false; wifiFailed = true;
      Serial.println("[WIFI] mang moi that bai, quay lai cau hinh cu");
      WiFi.disconnect(false);
      WiFi.begin(staSsid.c_str(), staPass.c_str());
      lastWifiRetry = now;
    }
  }

  // 2b. Mất router: hẹn bật AP, thử lại router khi không ai đang dùng AP
  if (!staOk) {
    if (wifiLostSince == 0) wifiLostSince = now;
    if (!apOn && now - wifiLostSince >= AP_START_AFTER_MS) startAP();
    if (apOn && !apStopForce) apStopAt = 0;                   // router lại mất: hủy hẹn tắt AP
    bool apInUse = apOn && WiFi.softAPgetStationNum() > 0;
    uint32_t retry = apOn ? AP_RETRY_MS : RETRY_PERIOD_MS;
    if (!wifiTrying && !apInUse && now - lastWifiRetry >= retry) {
      lastWifiRetry = now;
      Serial.println("[WIFI] mat ket noi, thu lai");
      WiFi.reconnect();
    }
  }
  // 2c. Có router: giữ AP đủ lâu rồi mới tắt
  else {
    if (wifiLostSince != 0) {
      wifiLostSince = 0;
      Serial.printf("[WIFI] ket noi lai, IP=%s\n", WiFi.localIP().toString().c_str());
    }
    if (apOn) {
      if (apStopAt == 0) {                                    // router tự có lại
        uint32_t holdEnd = apStartedAt + (uint32_t)AP_MIN_HOLD_MS;
        apStopAt = (holdEnd > now) ? holdEnd : now;
        apStopForce = false;
      }
      bool apInUse = WiFi.softAPgetStationNum() > 0;
      if (now >= apStopAt && (apStopForce || !apInUse)) stopAP();
    }
  }

  // 3. Webserver: chạy khi có Wi-Fi chính hoặc đang phát AP
  if (staOk || apOn) {
    if (!webStarted) { webBegin(); webStarted = true; }
    webLoop();
  }

  // 4. MQTT, OTA, telemetry: chỉ khi có Wi-Fi chính
  if (!staOk) return;
  if (!mqtt.connected()) {
    if (now - lastMqttRetry >= RETRY_PERIOD_MS) { lastMqttRetry = now; connectMqtt(); }
    return;
  }
  mqtt.loop();
  otaLoop();

  if (!otaBusy() && now - lastSend >= intervalMs) { lastSend = now; sendTelemetry(); }   // tạm dừng telemetry khi đang OTA
}
