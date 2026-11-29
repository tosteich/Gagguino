#pragma once
#include <Arduino.h>
#include <esp_ota_ops.h>

// Report the actual running and next application partition, not IDE assumptions.
inline bool firmwareOtaPartitionsReady() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);
  Serial.printf("OTA: running=%s (%lu bytes), next=%s (%lu bytes)\n",
    running ? running->label : "none", running ? (unsigned long)running->size : 0UL,
    next ? next->label : "none", next ? (unsigned long)next->size : 0UL);
  return running && next && running->address != next->address &&
    next->size >= ESP.getSketchSize();
}

#ifdef GAGGUINO_OTA_BENCH
#include <ArduinoOTA.h>
#include <WiFi.h>
#include "FirmwareOtaLocal.h"
#ifndef GAGGUINO_OTA_PASSWORD
#error "Define GAGGUINO_OTA_PASSWORD in local FirmwareOtaLocal.h"
#endif
static_assert(sizeof(GAGGUINO_OTA_PASSWORD) >= 13, "Use a unique OTA password of at least 12 characters");
static bool benchOtaStarted = false;
inline void firmwareOtaBenchPoll(bool partitionsReady) {
  if (!partitionsReady || WiFi.status() != WL_CONNECTED) {
    if (benchOtaStarted) { ArduinoOTA.end(); benchOtaStarted = false; }
    return;
  }
  if (!benchOtaStarted) {
    ArduinoOTA.setPassword(GAGGUINO_OTA_PASSWORD);
    ArduinoOTA.onStart([]() {
      if (ArduinoOTA.getCommand() != U_FLASH) {
        Update.abort();
        Serial.println("OTA: filesystem upload rejected");
      } else Serial.println("OTA: firmware upload started");
    });
    ArduinoOTA.onEnd([]() { Serial.println("OTA: complete"); });
    ArduinoOTA.onError([](ota_error_t error) {
      Update.abort();
      Serial.printf("OTA: error %u; outputs remain inhibited\n", (unsigned)error);
    });
    ArduinoOTA.begin();
    benchOtaStarted = true;
  }
  ArduinoOTA.handle();
}
#endif
