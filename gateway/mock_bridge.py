"""Bridge GIẢ LẬP (giao thức v2) – đóng vai Node 2 + Node 1 khi không có phần cứng.

Hành vi giống phần cứng thật:
  - Mỗi `period` giây phát 1 dòng telemetry {"type":"tel",...} có pump, fan, lamp, rssi.
  - Nhận {"type":"cmd",...}: chỉ đổi thiết bị có trong lệnh (thiếu khóa = giữ nguyên),
    trả {"type":"ack",...} rồi phát telemetry ngay (giống Node 1).
  - Bơm tự tắt sau `dur` giây (tối đa 60 s) và báo telemetry ngay lúc tắt.
  - `loss`: tỉ lệ mất gói giả lập (telemetry bị bỏ, lệnh trả ack ok=false).
Mô hình vật lý đơn giản: bơm làm đất ẩm lên, quạt làm nhiệt độ giảm, đèn làm ánh sáng tăng.
"""
import json
import queue
import random
import threading
import time

PUMP_MAX_SEC = 60


class MockBridge:
    def __init__(self, period: float = 10.0, loss: float = 0.0):
        self.period, self.loss = period, loss
        self.out: queue.Queue = queue.Queue()
        self.lock = threading.Lock()

        self.seq = 0
        self.cmd_seq = 0
        self.temp, self.humi, self.soil, self.light = 30.0, 65.0, 45.0, 60.0
        self.fan = False
        self.lamp = False
        self.pump_until = 0.0
        self.pump_was_on = False

        self.last_step = time.time()
        self.next_tel = time.time() + 1.0
        self.out.put("[INFO] === garden-bridge MOCK (giao thuc v2) ===")

    # ---------------------------------------------------------------- mô hình
    def _pumping(self) -> bool:
        return time.time() < self.pump_until

    def _step(self) -> None:
        now = time.time()
        dt, self.last_step = now - self.last_step, now
        self.soil += (0.6 if self._pumping() else -0.3) * dt
        self.soil = min(95.0, max(5.0, self.soil))
        self.temp += (-0.05 if self.fan else 0.02) * dt + random.uniform(-0.05, 0.05)
        self.temp = min(40.0, max(20.0, self.temp))
        self.humi = min(90.0, max(40.0, self.humi + random.uniform(-0.3, 0.3)))
        self.light = min(100.0, max(0.0, 60.0 + random.uniform(-2, 2) + (10 if self.lamp else 0)))

    def _telemetry(self) -> None:
        self._step()
        self.seq += 1
        if random.random() < self.loss:
            return                                       # gói ESP-NOW "bị mất"
        pumping = self._pumping()
        self.out.put(json.dumps({
            "type": "tel", "node": 1, "seq": self.seq,
            "temp": round(self.temp, 1), "humi": round(self.humi, 1),
            "soil": round(self.soil, 1), "light": round(self.light, 1),
            "pump": int(pumping), "dur": int(self.pump_until - time.time()) if pumping else 0,
            "fan": int(self.fan), "lamp": int(self.lamp),
            "rssi": random.randint(-70, -45),
        }))

    # ---------------------------------------------------------------- giao diện giống SerialBridge
    def readline(self, timeout: float = 1.0):
        deadline = time.time() + timeout
        while True:
            with self.lock:
                now = time.time()
                if self.pump_was_on and now >= self.pump_until:
                    self.pump_was_on = False
                    self.out.put("[MOCK] bom tu tat")
                    self._telemetry()
                if now >= self.next_tel:
                    self.next_tel = now + self.period
                    self._telemetry()
            try:
                return self.out.get(timeout=0.1)
            except queue.Empty:
                if time.time() >= deadline:
                    return None

    def write_line(self, line: str) -> None:
        try:
            msg = json.loads(line)
        except json.JSONDecodeError:
            self.out.put(f"[ERR] khong doc duoc JSON: {line}")
            return

        with self.lock:
            kind = msg.get("type")
            if kind == "ping":
                self.out.put(json.dumps({"type": "pong", "fw": "mock-2.0", "mac": "00:00:00:00:00:01",
                                         "node_known": True}))
            elif kind == "cmd":
                self.cmd_seq += 1
                if random.random() < self.loss:          # lệnh "không tới được" Node 1
                    self.out.put(json.dumps({"type": "ack", "node": 1, "seq": self.cmd_seq,
                                             "ok": False, "err": "no_ack"}))
                    return
                self.out.put(f"[CMD] -> node 1 {json.dumps({k: msg[k] for k in ('pump', 'fan', 'lamp', 'dur') if k in msg})}")
                if "pump" in msg:
                    if msg["pump"]:
                        dur = min(int(msg.get("dur", 20)) or PUMP_MAX_SEC, PUMP_MAX_SEC)
                        self.pump_until, self.pump_was_on = time.time() + dur, True
                    else:
                        self.pump_until, self.pump_was_on = 0.0, False
                if "fan" in msg:
                    self.fan = bool(msg["fan"])
                if "lamp" in msg:
                    self.lamp = bool(msg["lamp"])
                self.out.put(json.dumps({"type": "ack", "node": 1, "seq": self.cmd_seq, "ok": True}))
                self._telemetry()                        # Node 1 báo trạng thái mới ngay sau lệnh
            else:
                self.out.put(f"[ERR] lenh khong ho tro: {kind}")

    def close(self) -> None:
        pass