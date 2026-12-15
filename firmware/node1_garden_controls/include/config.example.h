#pragma once

#define BRIDGE_MAC        {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF}
#define ESPNOW_CHANNEL    1
#define NODE_ID           1

#define SEND_INTERVAL_MS  10000
#define MAX_RETRIES       3
#define PUMP_MAX_SEC      60

// ---------- Chân kết nối (sửa theo sơ đồ chân YoloUNO khi có board) ----------
#define PIN_SDA           11
#define PIN_SCL           12
#define PIN_SOIL          2
#define PIN_LIGHT         1
#define PIN_PUMP          5
#define PIN_FAN           6
#define PIN_LAMP          8

#define RELAY_ACTIVE      HIGH
#define FAN_ACTIVE        HIGH
#define LAMP_ACTIVE       HIGH
#define LIGHT_INVERT      1

// ---------- Hiệu chuẩn cảm biến đất (đo khi có phần cứng, xem docs/hardware.md mục 1.3) ----------
#define SOIL_RAW_DRY      3000     // giá trị ADC khi để ngoài không khí (khô = 0 %)
#define SOIL_RAW_WET      1200     // giá trị ADC khi nhúng trong nước (ướt = 100 %)