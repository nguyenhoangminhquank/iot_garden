// Gói tin ESP-NOW giữa Node 1 và Bridge – DÙNG CHUNG cho cả hai firmware.
#pragma once
#include <stdint.h>

enum PacketType : uint8_t {
  PKT_TELEMETRY = 1,   // Node 1 -> Bridge: số đo và trạng thái bơm
  PKT_COMMAND   = 2,   // Bridge -> Node 1: lệnh bật/tắt bơm
};

enum OutputCmd : uint8_t { OUT_OFF = 0, OUT_ON = 1, OUT_KEEP = 2 };

typedef struct __attribute__((packed)) {
  uint8_t  type;       // PacketType
  uint8_t  node_id;    // 1 = Node 1
  uint16_t seq;        // số thứ tự gói, tăng dần – dùng để đo tỉ lệ mất gói
  float    temp;
  float    humi;
  float    soil;
  float    light;
  uint8_t  pump;
  uint16_t dur;
  uint8_t fan;
  uint8_t lamp;
} GardenPacket;

static_assert(sizeof(GardenPacket) == 25, "GardenPacket phai dung 25 byte o ca hai dau");