# Vườn rau thông minh trên nền tảng CoreIOT

Bài tập lớn môn **Internet of Things (IoT)** – Trường Đại học Bách Khoa, ĐHQG-HCM.

Hệ thống giám sát và điều khiển một vườn rau nhỏ: đo nhiệt độ, độ ẩm không khí, ánh sáng, độ ẩm đất; điều khiển bơm, quạt, đèn bằng tay (dashboard, webserver) hoặc tự động theo ngưỡng; cảnh báo khi vượt ngưỡng; cập nhật firmware từ xa (OTA).

---

## Mục lục

1. [Kiến trúc](#1-kiến-trúc)
2. [Tính năng và yếu tố công nghệ](#2-tính-năng-và-yếu-tố-công-nghệ)
3. [Cấu trúc thư mục](#3-cấu-trúc-thư-mục)
4. [Yêu cầu phần cứng và phần mềm](#4-yêu-cầu-phần-cứng-và-phần-mềm)
5. [Đấu nối phần cứng](#5-đấu-nối-phần-cứng)
6. [Cấu hình CoreIOT](#6-cấu-hình-coreiot)
7. [Cấu hình và nạp firmware](#7-cấu-hình-và-nạp-firmware)
8. [Cài đặt và chạy PC Gateway](#8-cài-đặt-và-chạy-pc-gateway)
9. [Khởi động và kiểm tra hệ thống](#9-khởi-động-và-kiểm-tra-hệ-thống)
10. [Webserver và chế độ AP dự phòng của Node 3](#10-webserver-và-chế-độ-ap-dự-phòng-của-node-3)
11. [Cập nhật firmware OTA cho Node 3](#11-cập-nhật-firmware-ota-cho-node-3)
12. [Xử lý sự cố thường gặp](#12-xử-lý-sự-cố-thường-gặp)
13. [Bảo mật](#13-bảo-mật)
14. [Tài liệu tham khảo](#14-tài-liệu-tham-khảo)

---

## 1. Kiến trúc

Hệ thống dùng mô hình kết hợp, gồm hai nhánh kết nối lên CoreIOT:

```
                ESP-NOW               USB Serial               MQTT
  Node 1  ───────────────▶  Bridge  ──────────────▶  PC Gateway  ─────────┐
  (tưới)  ◀─────────────── (Node 2) ◀──────────────  (Python)    ◀───────┐ │
                                                                         │ ▼
                                                                      CoreIOT
                                                     MQTT (Wi-Fi)        │ ▲
  Node 3  ◀──────────────────────────────────────────────────────────────┘ │
  (khí hậu) ───────────────────────────────────────────────────────────────┘
     │
     └── Webserver cục bộ (HTTP, mạng LAN hoặc Wi-Fi riêng GardenNode3)
```

| Thành phần | Vai trò |
|---|---|
| **Node 1** – node thực thi | Đo DHT20, ánh sáng, độ ẩm đất; điều khiển bơm, quạt, đèn. Gửi và nhận dữ liệu qua ESP-NOW (có `seq`, ACK, gửi lại tối đa 3 lần). |
| **Node 2** – Bridge | Chuyển gói giữa ESP-NOW và USB Serial (JSON từng dòng); học MAC của Node 1 từ gói đầu tiên; đo RSSI. |
| **PC Gateway** | Chuyển dữ liệu giữa Bridge và CoreIOT (thiết bị `gardenNode1`); luật cục bộ khi mất Internet; đệm và gửi bù kèm thời điểm gốc; thống kê mất gói. |
| **Node 3** – node khí hậu | Đo DHT20, ánh sáng; điều khiển quạt, đèn; kết nối thẳng CoreIOT qua MQTT (thiết bị `gardenNode3`); webserver cục bộ; AP dự phòng; OTA. |
| **CoreIOT** | Dashboard, rule chain điều khiển tự động, alarm và notification, quản lý OTA. |

---

## 2. Tính năng và yếu tố công nghệ

| Mã | Yếu tố công nghệ | Hiện thực trong hệ thống |
|---|---|---|
| T06 | Giao tiếp không dây ESP-NOW | Node 1 ↔ Bridge, có xác nhận và gửi lại |
| T07 | Webserver trên thiết bị | Webserver trên Node 3 (Basic Auth, mDNS, AP dự phòng) |
| T08 | IoT Gateway trên máy tính | PC Gateway (Python): Serial ↔ MQTT, luật cục bộ, gửi bù |
| T11 | Template, device profile, dashboard | 2 device profile, dashboard giám sát và điều khiển |
| T12 | RuleChain | IotGardenLogic, ThresholdSync, Node1Mirror, Node3Commands |
| T13 | Cảnh báo notification | Alarm rule trên 2 device profile + notification rule |
| T14 | Cập nhật firmware OTA | OTA cho Node 3, tải theo khối 2 KB, kiểm tra MD5 |

Điều khiển tự động (rule **IotGardenLogic**):

- **Quạt:** bật khi `temp > temp_max`; tắt khi `temp < temp_max − 1 °C` nếu rule đang nắm quyền.
- **Đèn:** bật khi `light < light_min`; tắt khi `light > light_min + 5 %` nếu rule đang nắm quyền.
- **Bơm:** bật 20 giây khi `soil < soil_min` và bơm đang tắt.
- Khi số đo vượt ngưỡng, rule nắm quyền và có thể ghi đè lệnh tay; khi số đo về vùng an toàn, rule trả quyền cho người dùng. Trạng thái nắm quyền lưu ở server attribute `prev_fan`, `prev_lamp`.

---

## 3. Cấu trúc thư mục

```
IOTs-assignment/
├── firmware/
│   ├── common/                  # định nghĩa gói ESP-NOW dùng chung (Node 1, Bridge)
│   ├── node1_garden_controls/   # Node 1: cảm biến, bơm, quạt, đèn (ESP-NOW)
│   ├── node2_bridge/            # Bridge: ESP-NOW <-> USB Serial
│   └── node3_climate_monitors/  # Node 3: MQTT, webserver, OTA, AP dự phòng
├── gateway/
│   ├── gateway.py               # PC Gateway
│   ├── .env.example             # mẫu cấu hình (không chứa token thật)
│   └── logs/gateway.log         # log có dấu thời gian, thống kê [STAT]
├── coreiot/                     # file export từ CoreIOT (JSON)
│   ├── rulechain_root.json
│   ├── rulechain_iotgardenlogic.json
│   ├── rulechain_thresholdsync.json
│   ├── rulechain_node1mirror.json
│   ├── rulechain_node3commands.json
│   ├── dashboard_iotgarden.json
│   ├── deviceprofile_gardenIrrigation.json
│   └── deviceprofile_gardenClimate.json
├── .gitignore                   # bỏ qua .env, config.h, venv/, state.json
└── README.md
```

Mỗi project firmware có `include/config.example.h` (mẫu) và `include/config.h` (cấu hình thật, **không đưa lên GitHub**).

---

## 4. Yêu cầu phần cứng và phần mềm

### Phần cứng

| Thành phần | Linh kiện |
|---|---|
| Node 1 | YoloUNO ESP32-S3, DHT20, cảm biến ánh sáng, cảm biến độ ẩm đất (loại điện trở), module quạt, LED RGB 4 bóng (NeoPixel), module công tắc USB, bơm mini 5 V |
| Node 3 | YoloUNO ESP32-S3, DHT20, cảm biến ánh sáng, module quạt, LED RGB 4 bóng |
| Bridge | YoloUNO ESP32-S3, cáp USB nối với máy tính |
| Máy tính | Windows (đã thử nghiệm), chạy PC Gateway và nạp firmware |
| Mạng | Wi-Fi 2,4 GHz có Internet |

Nên cấp nguồn cho Node 1 bằng củ sạc 5 V từ 1 A trở lên vì bơm lấy nguồn qua board.

### Phần mềm

| Phần mềm | Phiên bản / ghi chú |
|---|---|
| VS Code + PlatformIO | platform `espressif32`, framework Arduino (Arduino-ESP32 2.0.17), board `esp32-s3-devkitc-1` |
| Thư viện firmware | PubSubClient 2.8.0, ArduinoJson 7.4.3, DHT20 0.3.3, Adafruit NeoPixel 1.16.0 (PlatformIO tự cài theo `lib_deps`) |
| Python 3 | `paho-mqtt`, `pyserial` |
| CoreIOT | Tài khoản tenant trên https://app.coreiot.io (ThingsBoard 4.3) |

---

## 5. Đấu nối phần cứng

Node 1 và Node 3 dùng **cùng sơ đồ cổng Grove** cho các linh kiện chung. Bơm, module công tắc USB và cảm biến đất chỉ có ở Node 1.

| Linh kiện | Cổng Grove | Chân GPIO | Node 1 | Node 3 |
|---|---|---|:---:|:---:|
| DHT20 | I2C | SDA 11, SCL 12 | ✓ | ✓ |
| Cảm biến ánh sáng | A1-A0 | A0 = GPIO1 (ADC1) | ✓ | ✓ |
| Cảm biến độ ẩm đất | A2-A1 | A1 = GPIO2 (ADC1) | ✓ | – |
| Module quạt | D4-D3 | D3 = GPIO6, mức cao = quay | ✓ | ✓ |
| LED RGB (NeoPixel) | D6-D5 | D5 = GPIO8 | ✓ | ✓ |
| Module công tắc USB (bơm) | D8-D7 | D7 = GPIO10, mức cao = bật | ✓ | – |

- Cảm biến analog dùng ADC1 vì ADC2 xung đột với Wi-Fi.
- Bơm cắm vào cổng USB của module công tắc được điều khiển bởi dây vàng (D7). Module có hai cổng ra; cắm nhầm cổng thì bơm sẽ không chạy.
- Bridge chỉ cần cắm USB vào máy tính chạy gateway.

---

## 6. Cấu hình CoreIOT

### 6.1. Thiết bị

1. Tạo hai device profile: **gardenIrrigation** (cho Node 1) và **gardenClimate** (cho Node 3).
2. Tạo hai thiết bị: **gardenNode1** (profile gardenIrrigation) và **gardenNode3** (profile gardenClimate).
3. Mở từng thiết bị → *Copy access token*. Lưu lại để điền vào `.env` (Node 1) và `config.h` (Node 3).

### 6.2. Import cấu hình từ thư mục `coreiot/`

Làm **đúng thứ tự** sau vì các file tham chiếu nhau bằng ID:

1. **Device profile:** *Profiles → Device profiles → + → Import* hai file `deviceprofile_*.json` (chứa alarm rule). Nếu đã tạo profile ở bước 6.1 thì có thể bỏ qua và tạo alarm rule bằng tay.
2. **Rule chain con:** *Rule chains → + → Import* lần lượt `rulechain_iotgardenlogic.json`, `rulechain_thresholdsync.json`, `rulechain_node1mirror.json`, `rulechain_node3commands.json`.
3. **Root Rule Chain:** import `rulechain_root.json`, mở từng node *rule chain* trong Root và **chọn lại đúng rule chain con**, kiểm tra Message Type Switch có các nhánh:
   - `Post telemetry` → Save Timeseries, IotGardenLogic, Node1Mirror
   - `Post attributes` → Save Attributes; `Attributes Updated` → ThresholdSync
   - `RPC Request from Device` → Node3Commands
   - `RPC Request to Device` → RPC Call Request (lệnh từ nút trên dashboard)

   Sau đó chọn *Make rule chain root*.
4. **Dashboard:** *Dashboards → + → Import dashboard* file `dashboard_iotgarden.json`, mở *Entity aliases* và chọn lại `gardenNode1`, `gardenNode3` cho các alias **Node1**, **Node3**, **allGardenNodes**.
5. **Notification:** CoreIOT không export được notification rule. Tạo lại trong *Notification center*: một nhóm người nhận và một notification rule cho các loại alarm của hai profile.

### 6.3. Thuộc tính ban đầu

Trên **gardenNode3 → Attributes → Shared attributes**, thêm:

| Key | Kiểu | Giá trị gợi ý | Ý nghĩa |
|---|---|---|---|
| `temp_max` | Double | 35 | Ngưỡng nhiệt độ bật quạt (°C) |
| `light_min` | Double | 50 | Ngưỡng ánh sáng bật đèn (%) |
| `soil_min` | Double | 20–40 | Ngưỡng độ ẩm đất bật bơm (%) |
| `interval` | Integer | 10 | Chu kỳ gửi telemetry của Node 3 (giây) |

Rule **ThresholdSync** tự chép `temp_max`, `light_min`, `soil_min` sang gardenNode1.

---

## 7. Cấu hình và nạp firmware

### 7.1. Tạo file cấu hình

Trong **mỗi** project firmware:

```powershell
copy include\config.example.h include\config.h
```

| Project | Tham số cần điền |
|---|---|
| `node2_bridge` | Giữ `ESPNOW_CHANNEL 1` |
| `node1_garden_controls` | `BRIDGE_MAC` (MAC của Bridge, xem bước 7.3), `PIN_*`, `SOIL_RAW_DRY`, `SOIL_RAW_WET` |
| `node3_climate_monitors` | `WIFI_SSID`, `WIFI_PASS`, `DEVICE_TOKEN` (token gardenNode3), `WEB_USER`, `WEB_PASS`, `AP_SSID`, `AP_PASS` (tối thiểu 8 ký tự) |

Giá trị đã dùng khi thử nghiệm: `PIN_SOIL 2`, `PIN_LIGHT 1`, `PIN_PUMP 10`, `PIN_FAN 6`, `PIN_LAMP 8`, `RELAY_ACTIVE HIGH`, `LIGHT_INVERT 0`, `SEND_INTERVAL_MS 10000`.

### 7.2. Hiệu chuẩn cảm biến độ ẩm đất (Node 1)

1. Nạp Node 1, mở Serial Monitor, xem giá trị ADC thô của cảm biến đất.
2. Để cảm biến **ngoài không khí**, lấy trung bình vài lần đọc → `SOIL_RAW_DRY` (thử nghiệm: 0).
3. Cắm cảm biến vào **đất vừa tưới đẫm**, lấy trung bình → `SOIL_RAW_WET` (thử nghiệm: 2800).
4. Độ ẩm đất được tính `(raw − SOIL_RAW_DRY) × 100 / (SOIL_RAW_WET − SOIL_RAW_DRY)`, giới hạn 0–100 %. Nạp lại Node 1 sau khi sửa.

### 7.3. Nạp firmware

Mở terminal PlatformIO (hoặc đặt alias cho `pio` trong PowerShell):

```powershell
Set-Alias pio "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe"
pio device list                     # tìm cổng COM của từng board
```

Nên đặt `upload_port` và `monitor_port` trong `platformio.ini` của từng project để không nạp nhầm board. Thứ tự nạp:

```powershell
cd firmware\node2_bridge
pio run -t upload ; pio device monitor   # ghi lại dòng "MAC Bridge = ..."

cd ..\node1_garden_controls              # điền BRIDGE_MAC rồi mới nạp
pio run -t upload ; pio device monitor

cd ..\node3_climate_monitors
pio run -t upload ; pio device monitor
```

Thoát Serial Monitor bằng `Ctrl+C`.

---

## 8. Cài đặt và chạy PC Gateway

```powershell
cd IOTs-assignment
python -m venv venv
Set-ExecutionPolicy -Scope Process -ExecutionPolicy RemoteSigned
.\venv\Scripts\Activate.ps1
pip install paho-mqtt pyserial

cd gateway
copy .env.example .env
```

Nội dung `.env`:

```ini
BRIDGE_PORT=COM12            # cổng COM của Bridge (xem pio device list)
COREIOT_HOST=app.coreiot.io
COREIOT_PORT=1883
NODE1_TOKEN=<access token của gardenNode1>
```

Chạy gateway:

```powershell
python gateway.py            # chạy với Bridge thật
python gateway.py --mock     # chạy thử với Bridge giả, không cần phần cứng
```

Tham số dòng lệnh khác: `--port`, `--token`, `--soil-min`; ở chế độ `--mock` có thêm `--period`, `--loss`.

> Một cổng COM chỉ một chương trình mở được. **Đóng Serial Monitor của Bridge** trước khi chạy gateway; log của Bridge vẫn hiện trong gateway với nhãn `[BRIDGE-LOG]`.

---

## 9. Khởi động và kiểm tra hệ thống

Thứ tự khởi động: **Bridge → PC Gateway → Node 1 → Node 3**.

| Kiểm tra | Kết quả mong đợi |
|---|---|
| Gateway | Kết nối CoreIOT thành công, nhận dòng từ Bridge |
| Bridge (qua `[BRIDGE-LOG]`) | `hoc duoc MAC Node 1 = ...` |
| Gateway | Dòng `[TEL] {...}` mỗi 10 giây; dòng `[STAT] nhan N goi, mat 0 goi (0.0%)` mỗi 60 giây |
| Serial Node 1 | `[TEL] seq=... -> OK (thanh cong x/x)` |
| Serial Node 3 | `[MQTT] ket noi app.coreiot.io:1883 ... OK`, sau đó các dòng `[ATTR] temp_max = ...` |
| Dashboard | Số liệu hai node cập nhật; bấm nút quạt, đèn, bơm thấy thiết bị phản ứng |

Khi thử lệnh tay, đặt ngưỡng sao cho số đo đang ở **vùng an toàn**, nếu không rule sẽ ghi đè lệnh.

---

## 10. Webserver và chế độ AP dự phòng của Node 3

### Truy cập

- Cùng mạng Wi-Fi với Node 3, mở `http://<IP Node 3>/` (IP in trên Serial) hoặc `http://garden-node3.local/`.
- Đăng nhập bằng `WEB_USER` / `WEB_PASS` trong `config.h`.
- Trang web hiện nhiệt độ, độ ẩm, ánh sáng, độ ẩm đất của Node 1; điều khiển quạt, đèn của Node 3 và bơm của Node 1 (lệnh bơm đi qua CoreIOT, rule Node3Commands).
- Một số trình duyệt trên Windows (Edge bật *Secure DNS*) không phân giải được tên `.local`; khi đó dùng địa chỉ IP.

### API

| Phương thức | Đường dẫn | Chức năng |
|---|---|---|
| GET | `/` | Trang giao diện |
| GET | `/api/state` | JSON số đo, trạng thái thiết bị, ngưỡng, MQTT, chế độ Wi-Fi |
| POST | `/api/fan?on=0\|1` | Bật/tắt quạt Node 3 |
| POST | `/api/lamp?on=0\|1` | Bật/tắt đèn Node 3 |
| POST | `/api/pump?on=0\|1` | Gửi lệnh bơm tới Node 1 (cần kết nối CoreIOT) |
| GET | `/api/wifi/scan` | Quét mạng Wi-Fi xung quanh |
| POST | `/api/wifi` | Nhận `ssid`, `pass`; thử kết nối mạng mới, lưu vào NVS khi thành công |

### Chế độ AP dự phòng

1. Khi khởi động không có router, hoặc mất router quá 15 giây, Node 3 phát Wi-Fi **GardenNode3** (mật khẩu `AP_PASS`).
2. Nối điện thoại vào GardenNode3 (nếu máy báo "không có Internet", chọn giữ kết nối), mở `http://192.168.4.1`.
3. Quạt, đèn vẫn điều khiển được; nút bơm bị khóa; dữ liệu không gửi lên CoreIOT.
4. Thẻ **Cấu hình Wi-Fi**: bấm *Quét mạng*, chọn mạng, nhập mật khẩu, bấm *Lưu và kết nối*. Thành công thì cấu hình được lưu và AP tắt sau 30 giây; sai mật khẩu thì AP vẫn phát để nhập lại.
5. Nếu router tự có lại, AP được giữ tối thiểu 2 phút và chỉ tắt khi không còn thiết bị nào nối vào.

### Kiểm thử khi mất Internet (giữ mạng nội bộ)

Giữ hotspot bật nhưng tắt dữ liệu di động (4G): Node 3 mất CoreIOT nhưng trang web vẫn dùng được; PC Gateway chuyển sang luật cục bộ và lưu gói chờ gửi bù. Bật lại 4G thì cả hai tự kết nối lại.

---

## 11. Cập nhật firmware OTA cho Node 3

1. Tăng `FW_VERSION` trong `node3_climate_monitors/include/app_state.h`, ví dụ `"1.4.15"`.
2. Build: `pio run`. File cần dùng: `.pio/build/<env>/firmware.bin`.
3. CoreIOT → *Advanced features → OTA updates → Add package*:
   - Title: **`garden-node3`** (phải trùng `FW_TITLE` trong firmware)
   - Version: **trùng chính xác `FW_VERSION`**
   - Device profile: `gardenClimate`, Package type: Firmware
   - **Bỏ chọn *Auto-generate checksum***, chọn thuật toán **MD5**, để trống ô checksum
4. Gán package: *Device profiles → gardenClimate → Assigned firmware*.
5. Theo dõi Serial Node 3 và telemetry `fw_state`: `DOWNLOADING → DOWNLOADED → VERIFIED → UPDATING → UPDATED`. Node 3 khởi động lại với `=== garden-node3 v<mới> ===`.

Lưu ý:

- Gói tạo với checksum SHA-256 (mặc định) sẽ bị từ chối: `fw_error = chi ho tro checksum MD5`, firmware cũ vẫn chạy.
- Nếu version của package khác `FW_VERSION` trong `firmware.bin`, sau khi cập nhật node vẫn báo version cũ và CoreIOT sẽ đẩy cập nhật lặp lại. Khi đó bỏ gán package và tạo lại cho đúng.

---

## 12. Xử lý sự cố thường gặp

| Hiện tượng | Nguyên nhân thường gặp | Cách xử lý |
|---|---|---|
| Gateway báo `could not open port` / `FileNotFoundError` | Sai `BRIDGE_PORT` | Chạy `pio device list`, sửa `.env` |
| `PermissionError` khi mở cổng COM | Serial Monitor đang giữ cổng | Đóng Serial Monitor của Bridge |
| `No module named serial` | Chưa kích hoạt venv | `.\venv\Scripts\Activate.ps1`, `pip install pyserial paho-mqtt` |
| `pio` không được nhận | Chưa có alias | Dùng terminal PlatformIO hoặc `Set-Alias` ở bước 7.3 |
| Bridge không học được MAC Node 1 | Sai `BRIDGE_MAC` (đổi board) hoặc lệch kênh | Đọc lại MAC Bridge, sửa `config.h` Node 1, nạp lại |
| Nạp nhầm firmware sang board khác | Các project cùng tên env | Đặt `upload_port` riêng cho từng project, kiểm tra COM trước khi nạp |
| Bơm không chạy dù telemetry `pump = 1` | Cắm nhầm cổng USB của module, sai `PIN_PUMP`, nguồn yếu | Đổi cổng USB, kiểm tra `PIN_PUMP 10`, cấp nguồn ≥ 1 A |
| Lệnh tay bị tắt/bật lại ngay | Số đo đang vượt ngưỡng, rule nắm quyền | Đặt ngưỡng để số đo ở vùng an toàn |
| Nút dashboard không điều khiển Node 1 | Nút dùng alias nhiều thiết bị (chỉ gửi tới thiết bị đầu tiên) | Mỗi nút dùng alias của đúng một node |
| Trang web hiện toàn `--` | Lỗi JavaScript hoặc không tới được Node 3 | Nhấn F12 xem Console; mở thử `/api/state` |
| Không vào được trang web | Khác mạng Wi-Fi, trình duyệt tự chuyển sang https | Kiểm tra `ipconfig`, gõ đủ `http://`, dùng IP |
| OTA `FAILED` / lặp lại | Checksum SHA-256 hoặc lệch version | Xem mục 11 |

---

## 13. Bảo mật

- `config.h`, `.env`, `venv/`, `gateway/state.json` đã có trong `.gitignore`. **Không commit token, mật khẩu Wi-Fi, mật khẩu webserver.**
- Kiểm tra các file JSON trong `coreiot/` trước khi commit (tìm `token`, `password`, `secret`, provisioning key).
- Hệ thống dùng MQTT cổng 1883 và HTTP Basic Auth không mã hóa; chỉ phù hợp cho mục đích học tập trong mạng tin cậy.

---

## 14. Tài liệu tham khảo

- Espressif Systems, *ESP-NOW* – ESP-IDF Programming Guide (ESP32-S3).
- Espressif Systems, *Reliability of ESP-NOW* – Espressif Developer Portal.
- ThingsBoard, *MQTT Device API reference*.
- ThingsBoard, *OTA updates*.
- Thư viện: PubSubClient, ArduinoJson, DHT20 (Rob Tillaart), Adafruit NeoPixel, paho-mqtt, pyserial.

Báo cáo chi tiết: xem file báo cáo PDF của nhóm.
