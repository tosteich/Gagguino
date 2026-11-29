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

#if defined(GAGGUINO_OTA_BENCH) || defined(GAGGUINO_OTA_MAINTENANCE)
#include <ArduinoOTA.h>
#include <atomic>
#if defined(GAGGUINO_OTA_BENCH) && defined(GAGGUINO_OTA_MAINTENANCE)
#error "Select only one OTA mode"
#endif
#if defined(GAGGUINO_OTA_MAINTENANCE) && (defined(GAGGUINO_USB_WEB_UPDATE) || defined(GAGGUINO_SHOT_ARCHIVE_TEST) || defined(GAGGUINO_LMT_BENCH_TEST))
#error "Maintenance OTA cannot be combined with other bench modes"
#endif
#ifdef GAGGUINO_OTA_MAINTENANCE
enum class OtaMode : uint8_t { NORMAL, REQUESTED, MAINTENANCE, WEB_REQUESTED, WEB_MAINTENANCE, ASSET_REQUESTED, ASSET_MAINTENANCE, ROLLBACK_REQUESTED, ROLLBACK_MAINTENANCE, MANUAL_REQUESTED, MANUAL_MONITORING, MANUAL_EXIT_REQUESTED };
static std::atomic<OtaMode> otaMode{OtaMode::NORMAL};
static std::atomic<bool> otaRequestRejected{false};
static std::atomic<bool> manualExitRejected{false};
// Bit mask: 1 brew switch, 2 steam switch, 4 latched boiler overtemperature.
static std::atomic<uint8_t> manualRejectReason{0};
static std::atomic<bool> manualMonitoring{false};
static std::atomic<int> rollbackError{0};
// 0 idle, 1 exit queued, 2 exit rejected, 3 Arduino OTA transfer active.
static std::atomic<uint8_t> maintenanceExitState{0};
// Web recovery restart is independent of the Arduino OTA exit state.
static std::atomic<uint8_t> webRecoveryExit{0}; // 0 idle, 1 queued, 2 refused
static std::atomic<bool> webOtaReboot{false};
static std::atomic<uint32_t> webOtaRebootAt{0};
static std::atomic_flag webOtaLock = ATOMIC_FLAG_INIT;
struct WebOtaGuard {
  bool locked = !webOtaLock.test_and_set();
  ~WebOtaGuard() { if (locked) webOtaLock.clear(); }
};
static const void* webOtaOwner=nullptr;
static size_t webOtaSize = 0, webOtaWritten = 0;
static std::atomic<uint32_t> webOtaLast{0};
static std::atomic<bool> webOtaActive{false};
static std::atomic<unsigned> webOtaReceived{0}, webOtaExpected{0};
static std::atomic<unsigned> webOtaError{0}, webOtaUpdateError{0};
// 0 none, 1 timeout, 2 write, 3 incomplete, 4 validation, 5 aborted,
// 6 begin failed, 7 offset/length mismatch, 8 filesystem busy, 9 file I/O.
inline void recordWebOtaError(unsigned code) {
  webOtaUpdateError.store(Update.getError());
  webOtaError.store(code);
  Serial.printf("Web OTA: error=%u update=%u received=%u expected=%u\n",
    code,webOtaUpdateError.load(),webOtaReceived.load(),webOtaExpected.load());
}
inline void webOtaAbort() {
  Update.abort();
  webOtaOwner=nullptr;
  webOtaActive.store(false);
  webOtaSize = webOtaWritten = 0;
}
// Only called from the main loop after both outputs are inhibited.
// ESP-IDF validates the complete image before selecting the boot partition.
inline void firmwareRollback() {
  const esp_partition_t* running=esp_ota_get_running_partition();
  const esp_partition_t* next=esp_ota_get_next_update_partition(nullptr);
  if (!running || !next || running->address==next->address) {
    rollbackError.store(ESP_ERR_INVALID_STATE); return;
  }
  const esp_err_t result=esp_ota_set_boot_partition(next);
  if(result!=ESP_OK){
    rollbackError.store(result);
    Serial.printf("OTA rollback refused: %s\n",esp_err_to_name(result));
    return;
  }
  Serial.printf("OTA rollback: %s -> %s\n",running->label,next->label);
  webOtaRebootAt.store(millis()+1500);
  webOtaReboot.store(true);
}
inline void webOtaPoll() {
  if (webOtaReboot.load() && (int32_t)(millis()-webOtaRebootAt.load()) >= 0) {
    ESP.restart();
    return;
  }
  if (!webOtaActive.load() || (uint32_t)(millis()-webOtaLast.load())<=30000) return;
  WebOtaGuard guard;
  if (guard.locked && webOtaSize && !webOtaReboot.load() &&
      (uint32_t)(millis()-webOtaLast.load())>30000) {
    Serial.println("Web OTA: transfer timeout");
    recordWebOtaError(1);
    webOtaAbort();
  }
}
#endif
#include <WiFi.h>
#include "FirmwareOtaLocal.h"
#ifndef GAGGUINO_OTA_PASSWORD
#error "Define GAGGUINO_OTA_PASSWORD in local FirmwareOtaLocal.h"
#endif
static_assert(sizeof(GAGGUINO_OTA_PASSWORD) >= 9, "Use a unique OTA password of at least 8 characters");
static bool firmwareOtaStarted = false;
inline void firmwareOtaPoll(bool partitionsReady) {
  if (!partitionsReady || WiFi.status() != WL_CONNECTED) {
    if (firmwareOtaStarted) { ArduinoOTA.end(); firmwareOtaStarted = false; }
    return;
  }
  if (!firmwareOtaStarted) {
    ArduinoOTA.setPassword(GAGGUINO_OTA_PASSWORD);
    ArduinoOTA.onStart([]() {
#ifdef GAGGUINO_OTA_MAINTENANCE
      maintenanceExitState.store(3);
#endif
      if (ArduinoOTA.getCommand() != U_FLASH) {
        Update.abort();
        Serial.println("OTA: filesystem upload rejected");
      } else Serial.println("OTA: firmware upload started");
    });
    ArduinoOTA.onEnd([]() { Serial.println("OTA: complete"); });
    ArduinoOTA.onError([](ota_error_t error) {
      Update.abort();
#ifdef GAGGUINO_OTA_MAINTENANCE
      if (maintenanceExitState.load()==3) maintenanceExitState.store(0);
#endif
      Serial.printf("OTA: error %u; outputs remain inhibited\n", (unsigned)error);
    });
    ArduinoOTA.begin();
    firmwareOtaStarted = true;
  }
  ArduinoOTA.handle();
}
#endif
