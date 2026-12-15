#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <PubSubClient.h>

// OTA firmware qua CoreIOT (giao thức MQTT v2/fw của ThingsBoard)
void otaBegin(PubSubClient *client, const char *fwTitle, const char *fwVersion);
void otaReportCurrent();
void otaOnSharedAttributes(JsonVariantConst attrs);
bool otaHandleMessage(const char *topic, const byte *payload, unsigned int len);  // true nếu là topic OTA
void otaLoop(); 
bool otaBusy();