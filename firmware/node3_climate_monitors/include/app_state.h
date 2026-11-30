#pragma once
#include <Arduino.h>

#define FW_VERSION "1.3.0" // 1.2.0 = thêm OTA qua CoreIOT

// Trạng thái dùng chung giữa main.cpp (MQTT, cảm biến) và web.cpp (HTTP)
struct AppState {
  float    temp      = NAN;
  float    humi      = NAN;
  float    light     = NAN;
  bool     sensorOk  = false;

  bool     fan       = false;
  bool     lamp      = false;

  float    tempMax   = 35;
  float    lightMin  = 20;

  float soilMin  = 30;
  float n1Soil   = NAN;
  bool  n1Pump   = false;
  bool  n1Known  = false;
};

extern AppState app;             // định nghĩa trong main.cpp

// ---- Các hàm do main.cpp cung cấp ----
void setFan(bool on);
void setLamp(bool on);
void publishState();
bool mqttConnected();
bool requestPump(bool on, uint16_t durSec);