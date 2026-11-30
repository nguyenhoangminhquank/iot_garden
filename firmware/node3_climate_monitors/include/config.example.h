#pragma once

// ---------- Mạng ----------
#define WIFI_SSID      "TEN_WIFI"          // chỉ Wi-Fi 2.4 GHz
#define WIFI_PASS      "MAT_KHAU_WIFI"

// ---------- CoreIOT ----------
#define COREIOT_HOST   "app.coreiot.io"
#define COREIOT_PORT   1883
#define DEVICE_TOKEN   "TOKEN_CUA_GARDENNODE3"

#define PIN_SDA        11
#define PIN_SCL        12
#define PIN_LIGHT      1
#define PIN_FAN        5
#define PIN_LAMP       6

// 1 nếu cảm biến cho giá trị CAO khi TỐI (thường gặp ở module quang trở), 0 nếu ngược lại
#define LIGHT_INVERT   0

#define FAN_ACTIVE     HIGH
#define LAMP_ACTIVE    HIGH

// ---------- Webserver cục bộ (T07) ----------
#define WEB_USER           "admin"
#define WEB_PASS           "doi_mat_khau_nay"     
#define MDNS_NAME          "garden-node3"         // truy cập http://garden-node3.local
