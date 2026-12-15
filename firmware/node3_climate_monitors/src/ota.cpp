#include <Update.h>
#include "ota.h"

#define OTA_CHUNK_SIZE   2048       // byte mỗi khúc
#define OTA_TIMEOUT_MS   10000      // chờ một khúc tối đa 10 s
#define OTA_MAX_RETRIES  3

static const char *TOPIC_TELE      = "v1/devices/me/telemetry";
static const char *PREFIX_FW_RESP  = "v2/fw/response/";

static PubSubClient *mqtt = nullptr;
static const char   *myTitle   = "";
static const char   *myVersion = "";

// ---- Trạng thái phiên OTA ----
static bool          busy        = false;
static bool          waiting     = false;
static bool          reportedUpd = false;
static String        tVersion;
static uint32_t      tSize       = 0;
static uint32_t      received    = 0;
static unsigned long reqId       = 0;
static unsigned long chunkIdx    = 0;
static uint32_t      lastReqMs   = 0;
static uint8_t       retries     = 0;
static int           lastPct     = -1;

// ---------- Tiện ích ----------
static void publishTele(JsonDocument &d) {
  if (!mqtt || !mqtt->connected()) return;
  char buf[200];
  size_t n = serializeJson(d, buf, sizeof(buf));
  mqtt->publish(TOPIC_TELE, (const uint8_t *)buf, n, false);
}

static void sendState(const char *state, const char *err = nullptr) {
  JsonDocument d;
  d["fw_state"] = state;
  if (err) d["fw_error"] = err;
  publishTele(d);
  Serial.printf("[OTA] fw_state = %s%s%s\n", state, err ? " - " : "", err ? err : "");
}

static void fail(const char *err) {
  Update.abort();
  busy = waiting = false;
  sendState("FAILED", err);
}

static void requestChunk() {
  char topic[64], payload[8];
  snprintf(topic, sizeof(topic), "v2/fw/request/%lu/chunk/%lu", reqId, chunkIdx);
  snprintf(payload, sizeof(payload), "%d", OTA_CHUNK_SIZE);
  if (mqtt->connected()) mqtt->publish(topic, payload);
  lastReqMs = millis();
  waiting   = true;
}

static void finish() {
  sendState("DOWNLOADED");
  if (!Update.end()) {                       // kiểm tra kích thước + MD5, ghi otadata
    fail(Update.errorString());
    return;
  }
  sendState("VERIFIED");
  sendState("UPDATING");
  Serial.printf("[OTA] da ghi xong %u byte, khoi dong lai de chay ban %s\n", received, tVersion.c_str());
  uint32_t t0 = millis();
  while (millis() - t0 < 1000) { mqtt->loop(); delay(10); }
  ESP.restart();
}

// ---------- API ----------
void otaBegin(PubSubClient *client, const char *fwTitle, const char *fwVersion) {
  mqtt = client;
  myTitle = fwTitle;
  myVersion = fwVersion;
}

void otaReportCurrent() {
  JsonDocument d;
  d["current_fw_title"]   = myTitle;
  d["current_fw_version"] = myVersion;
  publishTele(d);
}

bool otaBusy() { return busy; }

void otaOnSharedAttributes(JsonVariantConst attrs) {
  if (!attrs["fw_version"].is<const char *>()) return;
  const char *title   = attrs["fw_title"]   | "";
  const char *version = attrs["fw_version"] | "";
  const char *algo    = attrs["fw_checksum_algorithm"] | "";
  const char *sum     = attrs["fw_checksum"] | "";
  uint32_t    size    = attrs["fw_size"]    | 0;

  if (busy) return;

  if (strcmp(title, myTitle) != 0) {
    Serial.printf("[OTA] bo qua package '%s' (thiet bi la '%s')\n", title, myTitle);
    return;
  }
  if (strcmp(version, myVersion) == 0) {
    if (!reportedUpd) { sendState("UPDATED"); reportedUpd = true; }
    return;
  }
  if (strcmp(algo, "MD5") != 0) { sendState("FAILED", "chi ho tro checksum MD5"); return; }
  if (size == 0)                { sendState("FAILED", "fw_size = 0");            return; }

  Serial.printf("[OTA] co ban moi %s -> %s, %u byte\n", myVersion, version, size);
  if (!Update.begin(size)) { sendState("FAILED", Update.errorString()); return; }
  Update.setMD5(sum);

  tVersion = version;
  tSize    = size;
  received = 0;
  chunkIdx = 0;
  retries  = 0;
  lastPct  = -1;
  reqId++;
  busy     = true;
  waiting  = false;
  sendState("DOWNLOADING");
}

bool otaHandleMessage(const char *topic, const byte *payload, unsigned int len) {
  if (strncmp(topic, PREFIX_FW_RESP, strlen(PREFIX_FW_RESP)) != 0) return false;
  if (!busy) return true;

  unsigned long r, c;
  if (sscanf(topic, "v2/fw/response/%lu/chunk/%lu", &r, &c) != 2) return true;
  if (r != reqId || c != chunkIdx) return true;

  if (len == 0)                                       { fail("nhan khuc rong");          return true; }
  if (Update.write((uint8_t *)payload, len) != len)   { fail(Update.errorString());     return true; }

  received += len;
  chunkIdx++;
  retries = 0;
  waiting = false;

  int pct = (int)((uint64_t)received * 100 / tSize);
  if (pct / 10 != lastPct / 10) { lastPct = pct; Serial.printf("[OTA] %d%% (%u/%u)\n", pct, received, tSize); }

  if (received >= tSize) finish();
  return true;
}

void otaLoop() {
  if (!busy) return;
  if (!waiting) { requestChunk(); return; }
  if (millis() - lastReqMs > OTA_TIMEOUT_MS) {
    if (++retries > OTA_MAX_RETRIES) { fail("het thoi gian cho khuc firmware"); return; }
    Serial.printf("[OTA] khuc %lu qua han, xin lai (%u/%u)\n", chunkIdx, retries, OTA_MAX_RETRIES);
    requestChunk();
  }
}