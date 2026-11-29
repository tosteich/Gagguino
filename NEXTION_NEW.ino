
#include <atomic>
#include <WiFi.h>
#include <Preferences.h>
#include <ESPAsyncWebServer.h>
#include <AsyncTCP.h>
#include "GaggiaPid.h"
#include "BoilerPid.h"  // Shadow diagnostics, never drives heater unless explicitly selected.
#include "BoilerOvertempLatch.h"
#include "webpage.h"
#include "Thermo_LMT01.h"
#include "TemperatureGuard.h"
#include "BenchTestConfig.h"
#include "Manometer.h"
#include "Boiler.h"
#include "timer.h"
#include "EasyNextionLibrary.h"
#include "StopWatch.h"
#include "PressureProfile.h"
#include "ManualPressure.h"
#include "LoopTimingStats.h"
#include "ShotArchive.h"
#include "ThermalTraceCore.h"
#include <freertos/semphr.h>
#include "UsbWebAssetUpdater.h"
#include "HomeAssistant.h"
#include "WifiManager.h"
#include "FirmwareOta.h"
#include "WebAssetOta.h"
static bool otaPartitionsReady = false;

#define BUTTON_PIN 32  //button
#define STEAM_BUTTON_PIN 26  //button
#define LMT_PIN 25
#define PUMP_DIMMER_M1_PIN 18  
#define PUMP_DIMMER_M2_PIN 19  
#define SENSORS_PERIOD 200
#define PUMP_PID_PERIOD 20
#define MAX_BOILER_PERIOD 1000

#define TARGET_TEMP 0
#define STEAM_TEMP 1
#define PID_KP 2
#define PID_KI 3
#define PID_KD 4
#define PUMP_KP 5
#define PUMP_KI 6
#define PUMP_KD 7
#define PREINFUSE_DURATION 8 
#define PREINFUSE_PRESSURE 9 
#define HOLD_DURATION 10 
#define HOLD_PRESSURE 11 
#define DECLINE_DURATION 12 
#define DECLINE_PRESSURE 13 

byte graphTemp=0;
byte graphPress=0;

const char* ssid = "KKK";            //Name of your home Wi-Fi
const char* password = "muzzleoid";  //Password of your home Wi-Fi
// AsyncTCP callbacks run in another FreeRTOS task.
std::atomic<unsigned int> wsClients{0};
float currentTemperature = 1;
float lastSentTemperature = 1;
float currentPressure = 0;
float lastSentPressure = 0;
int heatPower;
void setPumpPulsesEnabled(bool enabled); // Implemented in pump.ino.
volatile int pumpPower = 0;    
long resetTime = 0;
long currTimeInSec = 0;
// Default matches the Nextion mode initialized in setup().
boolean isBrewEnabled = true;
boolean isSteaming = false;
boolean isManual = false;
int manualPressure=0;
bool flowButtonIsPressed = false;
boolean lcdPauseButtonPressed = false;
int declineMatrix[60];

typedef struct { 
  uint8_t index;
  char* key;
  int value;
} setting;

setting settings[] {
    {TARGET_TEMP, "targetTemp", 0},
    {STEAM_TEMP, "steamTemp", 0},
    {PID_KP, "pidKp", 0},
    {PID_KI, "pidKi", 0},
    {PID_KD, "pidKd", 0},
    {PUMP_KP, "pumpKp", 0},
    {PUMP_KI, "pumpKi", 0},
    {PUMP_KD, "pumpKd", 0},
    {PREINFUSE_DURATION, "preinfDur", 0},
    {PREINFUSE_PRESSURE, "preinfPress", 0},
    {HOLD_DURATION, "holdDur", 0},
    {HOLD_PRESSURE, "holdPress", 0},    
    {DECLINE_DURATION, "declineDur", 0},
    {DECLINE_PRESSURE, "declinePress", 0}
};

Preferences preferences;
EasyNex myNex(Serial2);

#ifdef GAGGUINO_EXPERIMENTAL_BOILER_PID
BoilerPid boilerPid(SENSORS_PERIOD);
#else
GaggiaPid boilerPid(SENSORS_PERIOD);
#endif
GaggiaPid pumpPid(PUMP_PID_PERIOD);
// Shadow always runs the algorithm NOT controlling the heater.
#ifdef GAGGUINO_EXPERIMENTAL_BOILER_PID
GaggiaPid shadowBoilerPid(SENSORS_PERIOD);
#else
BoilerPid shadowBoilerPid(SENSORS_PERIOD);
#endif
bool shadowBoilerInitialized = false;
int shadowBoilerPower = -1;
Boiler boiler(MAX_BOILER_PERIOD);
#ifdef GAGGUINO_EXPERIMENTAL_BOILER_PID
BoilerOvertempLatch experimentalBoilerOvertemp;
#endif
LMT01 thermoLmt;
TemperatureGuard temperatureGuard;
Manometer manometer;

Timer pumpPidTimer(PUMP_PID_PERIOD);
Timer sensorsTimer(SENSORS_PERIOD);
Timer steamButtonTimer(100);
Timer displayTimer(1000);

AsyncWebServer server(80);
AsyncWebSocket ws("/ws");


StopWatch stopWatch;
ShotArchive shotArchive;

// Diagnostic ring, loop-owned writer; reader copies one bounded record at a time.
// No flash writes, serial output, or blocking network operations in control.
struct BrewDiagEvent { uint32_t seq, ms, value, shot; };
static constexpr unsigned BREW_DIAG_CAPACITY=256;
static BrewDiagEvent brewDiag[BREW_DIAG_CAPACITY]{};
static uint32_t brewDiagNext=0;
static portMUX_TYPE brewDiagMux=portMUX_INITIALIZER_UNLOCKED;
void recordBrewDiag(uint32_t value) {
  const uint32_t ms=millis(), shot=stopWatch.getTimerTime();
  portENTER_CRITICAL(&brewDiagMux);
  const uint32_t seq=brewDiagNext++;
  brewDiag[seq % BREW_DIAG_CAPACITY]={seq,ms,value,shot};
  portEXIT_CRITICAL(&brewDiagMux);
}
void runTimedStopWatch() {
  const uint32_t started=micros();
  stopWatch.run(ws,myNex);
  const uint32_t elapsed=micros()-started;
  if(elapsed>=5000u)recordBrewDiag((23u<<24)|(elapsed>0xffffffu?0xffffffu:elapsed));
}
String brewDiagCsv() {
  uint32_t end;
  portENTER_CRITICAL(&brewDiagMux); end=brewDiagNext; portEXIT_CRITICAL(&brewDiagMux);
  String out="seq,uptime_ms,event,value,shot_ms\n";
  if(!out.reserve(16384)) return "";
  const uint32_t start=end>BREW_DIAG_CAPACITY?end-BREW_DIAG_CAPACITY:0;
  const char* names[]={"unknown","loop_gap_ms","gpio32_high","flow_active","lmt_fresh","overtemp_inhibit","pid_reset_lmt","startup_released","pid_reset_overtemp","gpio32_edges","gpio32_max_high_ms","gpio32_last_low_age_ms","nextion_listen_us","nextion_read_us","nextion_trigger","nextion_manual_target","nextion_request_timeout","nextion_invalid_number","nextion_request_sent","nextion_settings_deferred","lmt_frame_rejected","lmt_sample_gap_us","flow_transition_us","stopwatch_us","lmt_pcnt_error","lmt_frame_unqualified","lmt_frame_internal","lmt_sampler_discard","lmt_queue_overflow","lmt_stale_frame"};
  for(uint32_t i=start;i<end;++i){
    BrewDiagEvent e;
    portENTER_CRITICAL(&brewDiagMux); e=brewDiag[i % BREW_DIAG_CAPACITY]; portEXIT_CRITICAL(&brewDiagMux);
    if(e.seq!=i)continue;
    const unsigned kind=e.value>>24;
    char line[100];
    snprintf(line,sizeof(line),"%lu,%lu,%s,%lu,%lu\n",(unsigned long)e.seq,(unsigned long)e.ms,
      kind<sizeof(names)/sizeof(names[0])?names[kind]:"unknown",(unsigned long)(e.value&0xffffff),(unsigned long)e.shot);
    out+=line;
  }
  return out;
}

// Diagnostic only: no flash I/O or actuator changes.
ThermalTraceCore thermalTrace;
SemaphoreHandle_t thermalTraceMutex = nullptr;
#ifdef GAGGUINO_USB_WEB_UPDATE
UsbWebAssetUpdater usbWebAssetUpdater;
#endif
#ifdef GAGGUINO_SHOT_ARCHIVE_TEST
// HTTP handlers only enqueue a request. The main loop builds test samples.
std::atomic<uint32_t> pendingShotTestMs{0};
// Batch request encoding: count in upper 16 bits, duration in seconds in lower 16.
std::atomic<uint32_t> pendingShotBatch{0};
// 0=idle, 1=queued, 2=running, 3=completed, 4=failed.
std::atomic<uint8_t> shotBatchState{0};
std::atomic<uint32_t> shotBatchTotal{0};
std::atomic<uint32_t> shotBatchQueued{0};
std::atomic<uint32_t> shotBatchSaved{0};
std::atomic<uint32_t> shotBatchFailed{0};
uint32_t shotBatchDurationMs=0;
uint32_t shotBatchBaseSaved=0;
uint32_t shotBatchBaseFailed=0;
#endif

// Web callbacks read published settings without accessing the live PID.
std::atomic<int> publishedTargetTemp{0};
std::atomic<int> publishedBoilerKp{0};
std::atomic<int> publishedBoilerKi{0};
std::atomic<int> publishedBoilerKd{0};

bool sensorsReadyThisLoop = false;
// Prevent stale PID state being reused when qualified LMT01 data returns.
bool boilerPidSensorWasFresh = false;
bool pumpPressureWasValid = false;
// Loop-owned gate state: avoid entering a FreeRTOS critical section on every
// 30-40 us loop iteration if the requested inhibit state has not changed.
bool pumpGateEnabledInLoop = false;
// Require both switches released continuously before first normal control.
std::atomic<bool> startupInterlock{true};
static bool startupReleaseTiming=false;
static uint32_t startupReleaseSince=0;
void updatePumpGateEnabled(bool enabled) {
  if (pumpGateEnabledInLoop == enabled) return;
  setPumpPulsesEnabled(enabled);
  pumpGateEnabledInLoop = enabled;
}
// AsyncTCP consumers use published snapshots, not loop-owned mutable state.
// Keep -50C as the original unqualified LMT01 web display value.
std::atomic<float> publishedCurrentTemperature{-50.0f};
std::atomic<float> publishedCurrentPressure{0.0f};
std::atomic<bool> pendingWebReboot{false};
std::atomic<bool> publishedBoilerOvertempTrip{false};

// Diagnostic only: a long loop gap can delay heater safety decisions.
// It cannot replace an independent hardware thermal cutoff.
uint32_t previousLoopStartedMs = 0;
bool hasPreviousLoopStart = false;
uint32_t lastLoopGapWarningMs = 0;
LoopTimingStats loopTimingStats;

void loop() {
#ifdef GAGGUINO_OTA_BENCH
  // USB-only bench mode: never run normal control while OTA is enabled.
  updatePumpGateEnabled(false);
  pumpPower = 0;
  heatPower = 0;
  boiler.setHeatPower(0);
  firmwareOtaPoll(otaPartitionsReady);
  delay(2);
  return;
#endif
#ifdef GAGGUINO_OTA_MAINTENANCE
  if (otaMode.load()==OtaMode::MANUAL_REQUESTED) {
    const uint8_t reason = ((stopWatch.getIsFlow() || digitalRead(BUTTON_PIN)==LOW)?1:0) |
                           ((isSteaming || digitalRead(STEAM_BUTTON_PIN)==LOW)?2:0);
    manualRejectReason.store(reason);
    if (reason) {
      otaRequestRejected.store(true);
      otaMode.store(OtaMode::NORMAL);
    } else {
      updatePumpGateEnabled(false);
      pumpPower=0; heatPower=0; boiler.setHeatPower(0);
      pumpPid.resetState(); boilerPid.resetState();
      if(shadowBoilerInitialized) shadowBoilerPid.resetState();
      pumpPressureWasValid=false; boilerPidSensorWasFresh=false; shadowBoilerPower=-1;
      manualExitRejected.store(false);
      manualMonitoring.store(true);
      otaMode.store(OtaMode::MANUAL_MONITORING);
      Serial.println("Manual maintenance: monitoring active; outputs inhibited");
    }
  }
  if (otaMode.load()==OtaMode::MANUAL_EXIT_REQUESTED) {
    const uint8_t reason = (digitalRead(BUTTON_PIN)==LOW?1:0) |
                           (digitalRead(STEAM_BUTTON_PIN)==LOW?2:0) |
                           (publishedBoilerOvertempTrip.load()?4:0);
    manualRejectReason.store(reason);
    if (reason) {
      manualExitRejected.store(true);
      otaMode.store(OtaMode::MANUAL_MONITORING);
      Serial.printf("Manual maintenance: exit refused, reason mask=%u\n",(unsigned)reason);
    } else {
      manualExitRejected.store(false);
      // Keep heat physically off until a fresh normal control sample calculates power.
      // Normal sensor guards retain responsibility for invalid readings.
      updatePumpGateEnabled(false);
      pumpPower=0; heatPower=0; boiler.setHeatPower(0);
      pumpPid.resetState(); boilerPid.resetState();
      if(shadowBoilerInitialized) shadowBoilerPid.resetState();
      pumpPressureWasValid=false; boilerPidSensorWasFresh=false;
      manualMonitoring.store(false);
      otaRequestRejected.store(false);
      otaMode.store(OtaMode::NORMAL);
      Serial.println("Manual maintenance: normal control resumed");
    }
  }
  if (manualMonitoring.load()) {
    updatePumpGateEnabled(false);
    pumpPower=0; heatPower=0; boiler.setHeatPower(0);
    pendingWebReboot.store(false);
    applyPendingWebSettings();
    pollNextionInput();
    ws.cleanupClients();
    stopWatch.setWsClients((byte)min(wsClients.load(),255u));
    checkThermoPulsesCounter();
    sensorsReadyThisLoop=sensorsTimer.ready();
    if(sensorsReadyThisLoop) {
      currentTemperature=thermoLmt.getTemperature();
      currentPressure=manometer.getPressure();
      publishedCurrentTemperature.store(currentTemperature);
      publishedCurrentPressure.store(currentPressure);
      runTimedStopWatch();
    }
    const bool fresh=temperatureGuard.fresh(millis());
    haPublishSnapshot(fresh && currentTemperature>0 && currentTemperature<145 ? currentTemperature : NAN,
                      manometer.isValid()?currentPressure:NAN,boilerPid.getSetPoint(),NAN,
                      0,0,stopWatch.getTimerTime(),false,false,isBrewEnabled);
    firstRefresh();
    updateUi();
    delay(2);
    return;
  }
  if (otaMode.load() == OtaMode::REQUESTED || otaMode.load() == OtaMode::WEB_REQUESTED || otaMode.load() == OtaMode::ASSET_REQUESTED || otaMode.load() == OtaMode::ROLLBACK_REQUESTED) {
    const bool webRequested = otaMode.load() == OtaMode::WEB_REQUESTED;
    const bool assetRequested = otaMode.load() == OtaMode::ASSET_REQUESTED;
    const bool rollbackRequested = otaMode.load() == OtaMode::ROLLBACK_REQUESTED;
    if (!otaPartitionsReady || stopWatch.getIsFlow() || isSteaming ||
        digitalRead(BUTTON_PIN) == LOW || digitalRead(STEAM_BUTTON_PIN) == LOW ||
        publishedBoilerOvertempTrip.load()) {
      otaRequestRejected.store(true);
      otaMode.store(OtaMode::NORMAL);
    } else {
      updatePumpGateEnabled(false);
      pumpPower = 0;
      heatPower = 0;
      boiler.setHeatPower(0);
      boilerPid.resetState();
      pumpPid.resetState();
      if (shadowBoilerInitialized) shadowBoilerPid.resetState();
      pendingWebReboot.store(false);
      otaMode.store(rollbackRequested ? OtaMode::ROLLBACK_MAINTENANCE : assetRequested ? OtaMode::ASSET_MAINTENANCE : webRequested ? OtaMode::WEB_MAINTENANCE : OtaMode::MAINTENANCE);
      Serial.println("OTA: maintenance active; outputs inhibited");
      if (rollbackRequested) firmwareRollback();
    }
  }
  if (otaMode.load() == OtaMode::MAINTENANCE || otaMode.load() == OtaMode::WEB_MAINTENANCE || otaMode.load() == OtaMode::ASSET_MAINTENANCE || otaMode.load() == OtaMode::ROLLBACK_MAINTENANCE) {
    // Never resume control in this boot, including after transfer failure.
    updatePumpGateEnabled(false);
    pumpPower = 0;
    heatPower = 0;
    boiler.setHeatPower(0);
    pendingWebReboot.store(false);
    if (webRecoveryExit.load()==1) {
      // The HTTP handler reserves this transition under WebOtaGuard.
      // No begin/finish can be accepted while a recovery restart is queued.
      delay(300);
      if (Update.isRunning() || digitalRead(BUTTON_PIN)==LOW ||
          digitalRead(STEAM_BUTTON_PIN)==LOW || publishedBoilerOvertempTrip.load()) {
        webRecoveryExit.store(2);
        Serial.println("Web OTA: recovery restart refused; outputs inhibited");
      } else {
        Serial.println("Web OTA: recovery restart");
        ESP.restart();
      }
      return;
    }
    if (otaMode.load() == OtaMode::ASSET_MAINTENANCE) { pollWebAsset(shotArchive.filesystemMutex()); webOtaPoll(); }
    else if (otaMode.load() == OtaMode::WEB_MAINTENANCE || otaMode.load() == OtaMode::ROLLBACK_MAINTENANCE) webOtaPoll();
    else if (maintenanceExitState.load()==1) {
      // ArduinoOTA.handle() runs synchronously in this same loop.
      // Never restart from the async HTTP task or during a flash write.
      if (firmwareOtaStarted) { ArduinoOTA.end(); firmwareOtaStarted=false; }
      delay(300);
      if (Update.isRunning() || digitalRead(BUTTON_PIN)==LOW ||
          digitalRead(STEAM_BUTTON_PIN)==LOW || publishedBoilerOvertempTrip.load()) {
        maintenanceExitState.store(2);
        Serial.println("OTA: maintenance exit refused; outputs remain inhibited");
      } else {
        Serial.println("OTA: manual maintenance exit; restarting");
        ESP.restart();
      }
    } else firmwareOtaPoll(otaPartitionsReady);
    delay(2);
    return;
  }
#endif
  if (startupInterlock.load()) {
    updatePumpGateEnabled(false);
    pumpPower=0; heatPower=0; boiler.setHeatPower(0);
    pendingWebReboot.store(false);
    const uint32_t now=millis();
    if (digitalRead(BUTTON_PIN)==LOW || digitalRead(STEAM_BUTTON_PIN)==LOW) {
      startupReleaseTiming=false;
    } else if (!startupReleaseTiming) {
      startupReleaseTiming=true;
      startupReleaseSince=now;
    } else if ((uint32_t)(now-startupReleaseSince)>=150) {
      startupInterlock.store(false);
      recordBrewDiag(7u<<24);
      Serial.println("Startup interlock: switches released; normal control enabled");
    }
    if(startupInterlock.load()) {
      ws.cleanupClients();
      stopWatch.setWsClients((byte)min(wsClients.load(),255u));
      checkThermoPulsesCounter();
      sensorsReadyThisLoop=sensorsTimer.ready();
      if(sensorsReadyThisLoop){
        currentTemperature=thermoLmt.getTemperature();
        currentPressure=manometer.getPressure();
        publishedCurrentTemperature.store(currentTemperature);
        publishedCurrentPressure.store(currentPressure);
      }
      haPublishSnapshot(temperatureGuard.fresh(millis()) && currentTemperature>0 && currentTemperature<145 ? currentTemperature:NAN,
                        manometer.isValid()?currentPressure:NAN,boilerPid.getSetPoint(),NAN,
                        0,0,0,false,false,isBrewEnabled);
      updateUi();
      delay(2);
      return;
    }
  }
  const uint32_t loopStartedUs = micros();
  const uint32_t loopStartedMs = millis();
  loopTimingStats.begin(loopStartedUs, loopStartedMs);
  if (hasPreviousLoopStart) {
    const uint32_t gapMs = (uint32_t)(loopStartedMs - previousLoopStartedMs);
    if(gapMs>=50) recordBrewDiag((1u<<24)|(gapMs>0xffffffu?0xffffffu:gapMs));
    // Report a long scheduling/blocking delay, no more than once per 10s.
    if (gapMs >= 1000 && (uint32_t)(loopStartedMs - lastLoopGapWarningMs) >= 10000) {
      Serial.printf("WARNING: main loop gap %lu ms; heater supervision delayed\n",
                    (unsigned long)gapMs);
      lastLoopGapWarningMs = loopStartedMs;
    }
  }
  hasPreviousLoopStart = true;
  previousLoopStartedMs = loopStartedMs;
  if (pendingWebReboot.exchange(false)) {
    // WebSocket callbacks must not restart the MCU while other tasks
    // may be changing heater / pump outputs. Inhibit both before reboot.
    updatePumpGateEnabled(false);
    pumpPower = 0;
    boiler.setHeatPower(0);
    ESP.restart();
    return;
  }
#ifdef GAGGUINO_USB_WEB_UPDATE
  // USB bench-only maintenance: disabled in production builds.
  usbWebAssetUpdater.poll(stopWatch.getIsFlow(), shotArchive.filesystemMutex());
#endif
  // Apply queued HTTP updates on the same task as PID calculations.
  applyPendingWebSettings();
  pollNextionInput();

  ws.cleanupClients();
  // StopWatch is owned by loop(), never written from AsyncTCP callbacks.
  stopWatch.setWsClients((byte)min(wsClients.load(), 255u));

  checkMachineButtonStatus();

  checkThermoPulsesCounter();
#ifdef GAGGUINO_LMT_BENCH_TEST
  reportBenchLmtSimulation();
#endif

  checkSteamButtonStatus();   

  sensorsReadyThisLoop = sensorsTimer.ready();

  updateVariablesFromSensorsData(); 
#ifdef GAGGUINO_SHOT_ARCHIVE_TEST
  // Requests are accepted by AsyncWebServer, but generation stays in loop().
  const uint32_t requestedTestMs = pendingShotTestMs.exchange(0);
  if (requestedTestMs != 0) {
    if (shotBatchState.load() == 1 || shotBatchState.load() == 2 ||
        stopWatch.getIsFlow() || !shotArchive.generateTestShot(requestedTestMs)) {
      Serial.println("SHOT_TEST: busy or physical flow active; test skipped");
    }
  }
  const uint32_t requestedBatch = pendingShotBatch.exchange(0);
  if (requestedBatch != 0 && shotBatchState.load() == 1) {
    shotBatchTotal.store(requestedBatch >> 16);
    shotBatchQueued.store(0);
    shotBatchSaved.store(0);
    shotBatchFailed.store(0);
    shotBatchDurationMs = (requestedBatch & 0xffff) * 1000UL;
    shotBatchBaseSaved = shotArchive.testSaved();
    shotBatchBaseFailed = shotArchive.testFailed();
    shotBatchState.store(2);
    Serial.printf("SHOT_TEST_BATCH: starting %lu shots, %lu ms each\n",
                  (unsigned long)shotBatchTotal.load(),
                  (unsigned long)shotBatchDurationMs);
  }
  if (shotBatchState.load() == 2) {
    const uint32_t saved = shotArchive.testSaved() - shotBatchBaseSaved;
    const uint32_t failed = shotArchive.testFailed() - shotBatchBaseFailed;
    shotBatchSaved.store(saved);
    shotBatchFailed.store(failed);
    if (failed != 0 || stopWatch.getIsFlow()) {
      shotBatchState.store(4);
      Serial.println("SHOT_TEST_BATCH: stopped (write failed or physical flow)");
    } else if (saved == shotBatchTotal.load()) {
      shotBatchState.store(3);
      Serial.println("SHOT_TEST_BATCH: completed");
    } else if (saved == shotBatchQueued.load()) {
      if (shotArchive.generateTestShot(shotBatchDurationMs)) {
        shotBatchQueued.fetch_add(1);
      } else {
        shotBatchState.store(4);
        Serial.println("SHOT_TEST_BATCH: unable to queue next shot");
      }
    }
  }
#endif

  // Capture one bounded sample at each 200 ms sensor tick; no flash I/O here.
  if (sensorsReadyThisLoop) {
    shotArchive.sample(stopWatch.getIsFlow(), stopWatch.getTimerTime(),
                       currentTemperature, currentPressure, heatPower, (int)pumpPower);
    // Try-lock only: never wait for a browser download in the control loop.
    if (thermalTraceMutex && xSemaphoreTake(thermalTraceMutex, 0) == pdTRUE) {
      thermalTrace.sample(stopWatch.getIsFlow(), millis(),
                          currentTemperature, currentPressure, heatPower, (int)pumpPower,
                          boilerPid.getPTerm(), boilerPid.getITerm(), boilerPid.getDTerm(),
                          shadowBoilerPid.getPTerm(), shadowBoilerPid.getITerm(),
                          shadowBoilerPid.getDTerm(), shadowBoilerPower, boilerPid.getSetPoint());
      xSemaphoreGive(thermalTraceMutex);
    }
  }

  updatePumpPower();
  reportPumpProfileState();

  // Loss of qualified LMT01 data must disable heat between sensor updates.
  const bool temperatureFresh = temperatureGuard.fresh(millis());
  static int lastFresh=-1;
  if(lastFresh!=(int)temperatureFresh){lastFresh=temperatureFresh;recordBrewDiag((4u<<24)|uint32_t(temperatureFresh));}
  if (!temperatureFresh) {
    if (boilerPidSensorWasFresh) {
      recordBrewDiag(6u<<24);
      boilerPid.resetState();
    }
    boilerPidSensorWasFresh = false;
    heatPower = 0;
    boiler.setHeatPower(0);
    if (shadowBoilerInitialized) shadowBoilerPid.resetState();
    shadowBoilerPower = -1;
  } else {
    boilerPidSensorWasFresh = true;
  }
#ifdef GAGGUINO_EXPERIMENTAL_BOILER_PID
  // Never allow queued/new PID commands to re-enable heat after trip.
  static int lastInhibit=-1;
  const bool inhibit=experimentalBoilerOvertemp.heatInhibited();
  if(lastInhibit!=(int)inhibit){lastInhibit=inhibit;recordBrewDiag((5u<<24)|uint32_t(inhibit));}
  if (inhibit) {
    heatPower = 0;
    boiler.setHeatPower(0);
  }
#endif
  boiler.updateHeater();

  haPublishSnapshot(temperatureFresh && currentTemperature > 0 && currentTemperature < 145 ? currentTemperature : NAN,
                    manometer.isValid() ? currentPressure : NAN,
                    boilerPid.getSetPoint(),
                    stopWatch.getIsFlow() && isBrewEnabled ? pumpPid.getSetPoint() / 10.0f : NAN,
                    heatPower, stopWatch.getIsFlow() && pumpGateEnabledInLoop ? (int)pumpPower : 0,
                    stopWatch.getTimerTime(), stopWatch.getIsFlow(), isSteaming, isBrewEnabled);

  firstRefresh();

  updateUi();

  LoopTimingSnapshot loopReport;
  if (loopTimingStats.end(micros(), millis(), loopReport)) {
    Serial.printf("LOOP_STATS max=%luus avg=%luus gap_max=%luus samples=%lu\n",
                  (unsigned long)loopReport.maxDurationUs,
                  (unsigned long)loopReport.avgDurationUs,
                  (unsigned long)loopReport.maxStartGapUs,
                  (unsigned long)loopReport.samples);
  }
}

void updateVariablesFromSensorsData() {
  if (sensorsReadyThisLoop) {
    currentTemperature = thermoLmt.getTemperature();
    currentPressure = manometer.getPressure();
    publishedCurrentTemperature.store(currentTemperature);
    publishedCurrentPressure.store(currentPressure);
    heatPower = 0;
    if (temperatureGuard.fresh(millis()) && currentTemperature > 0 && currentTemperature < 145) {
#ifdef GAGGUINO_LMT_BENCH_TEST
      heatPower = 100;  // USB-only bench: GPIO14 MUST be unconnected.
#else
#ifdef GAGGUINO_EXPERIMENTAL_BOILER_PID
      // Latched fail-safe; no manual reset while heater is powered.
      const bool overtempFault =
          experimentalBoilerOvertemp.observe(currentTemperature, boilerPid.getSetPoint());
      if (overtempFault && !publishedBoilerOvertempTrip.exchange(true)) {
        Serial.printf("BOILER_OVERTEMP_LATCH temp=%.2f target=%.2f HEAT_OFF\n",
                      currentTemperature, boilerPid.getSetPoint());
      }
      if (experimentalBoilerOvertemp.heatInhibited()) {
        // Steam cooldown: OFF without fault. Real overtemperature: latched OFF.
        boilerPid.resetState();
        heatPower = 0;
      } else {
        heatPower = boilerPid.getResult(currentTemperature);
      }
#else
      heatPower = boilerPid.getResult(currentTemperature);
#endif
      // Shadow uses identical live input and PID coefficients. No actuator calls.
      const float shadowTarget = boilerPid.getSetPoint();
      if (!shadowBoilerInitialized) {
        shadowBoilerPid.setupPid(boilerPid.getKp(),boilerPid.getKi(),
                               boilerPid.getKd(),shadowTarget);
        shadowBoilerInitialized = true;
      } else {
        shadowBoilerPid.setKp(boilerPid.getKp());
        shadowBoilerPid.setKi(boilerPid.getKi());
        shadowBoilerPid.setKd(boilerPid.getKd());
        if (shadowBoilerPid.getSetPoint() != shadowTarget) {
          shadowBoilerPid.resetState();
          shadowBoilerPid.setSetPoint(shadowTarget);
        }
      }
      shadowBoilerPower = shadowBoilerPid.getResult(currentTemperature);
#endif
    }
    if (!(temperatureGuard.fresh(millis()) && currentTemperature > 0 && currentTemperature < 145)) {
      if (shadowBoilerInitialized) shadowBoilerPid.resetState();
      shadowBoilerPower = -1;
    }
    boiler.setHeatPower(heatPower);
    runTimedStopWatch();
  }
}

void updatePumpPower()
{
  // Preserve legacy unregulated pump behavior outside a PID-controlled shot.
  if (!stopWatch.getIsFlow() || !isBrewEnabled) {
    updatePumpGateEnabled(true);
    if (pumpPressureWasValid) {
      pumpPid.resetState();
      pumpPressureWasValid = false;
    }
    if (stopWatch.getIsFlow() && pumpPower != 100) {
      pumpPower = 100;
    }
    return;
  }

  if (sensorsReadyThisLoop) {
    if (isManual) pumpPid.setSetPoint(manualPressure);
    else managePumpPidSetPoint(stopWatch.getTimerTime());
  }

  if (!pumpPidTimer.ready()) return;

  // Every control-cycle sample must be checked before PID integration.
  // A value of 0% alone does not disable the phase gate!
  const float pressure = manometer.getPressure();
  if (!manometer.isValid()) {
    updatePumpGateEnabled(false);
    pumpPower = 0;
    pumpPid.resetState();
    pumpPressureWasValid = false;
    return;
  }

  if (!pumpPressureWasValid) pumpPid.resetState();
  pumpPressureWasValid = true;
  pumpPower = pumpPid.getResult(pressure * 10.0f);
  updatePumpGateEnabled(true);
}

// Diagnostic only: sample the active pump mode without changing its control
// path. UART is 9600 baud, so only enqueue a short line when TX has room.
void reportPumpProfileState() {
  static bool previousFlow = false;
  static bool previousMode = true;
  static uint32_t lastReportMs = 0;
  const bool flow = stopWatch.getIsFlow();
  const uint32_t now = millis();
  const bool transition = (flow != previousFlow) ||
                          (flow && isBrewEnabled != previousMode);
  const bool periodic = flow && (uint32_t)(now - lastReportMs) >= 2000;
  previousFlow = flow;
  previousMode = isBrewEnabled;
  if (!transition && !periodic) return;
  // Never hold up time-sensitive pump/heater work for Serial output.
  if (Serial.availableForWrite() < 90) return;
  lastReportMs = now;
  if (!flow) {
    Serial.println("PUMP_DIAG flow=0");
    return;
  }
  Serial.printf("PUMP_DIAG t=%lus pid=%u manual=%u sp=%.1f p=%.1f out=%d valid=%u\n",
    (unsigned long)(stopWatch.getTimerTime() / 1000u),
    (unsigned int)isBrewEnabled,
    (unsigned int)isManual,
    pumpPid.getSetPoint() / 10.0f,
    currentPressure,
    (int)pumpPower,
    (unsigned int)manometer.isValid());
}

void updateUi() {
  if (displayTimer.ready()) {
    updateGraphsInfo();
    // During brewing: shot duration. After release: elapsed time since completion.
    currTimeInSec = stopWatch.getCurrentTimeSeconds(millis());
    updateInfoToClients();
    sendInfoToDisplay();
  }
}

void sendInfoToDisplay() {
  if (lastSentTemperature != currentTemperature) {
    myNex.writeNum("temp", currentTemperature * 10);     
    myNex.writeNum("graphTemp", graphTemp); 
    lastSentTemperature = currentTemperature;
  }
  if (lastSentPressure != currentPressure) {
    myNex.writeNum("pressure", currentPressure * 10);
    myNex.writeNum("graphPress", graphPress);
    lastSentPressure = currentPressure;
  }
  myNex.writeNum("currentTime", currTimeInSec);
}

void firstRefresh() { 
  if(myNex.currentPageId != myNex.lastCurrentPageId) { 
    if(myNex.currentPageId == 1){
      myNex.writeNum("currentTime", currTimeInSec);
    }
    myNex.lastCurrentPageId = myNex.currentPageId; 
  }
}

void managePumpPidSetPoint(uint32_t flowTime)
{
  const PressureProfile profile{
    settings[PREINFUSE_DURATION].value,
    settings[PREINFUSE_PRESSURE].value,
    settings[HOLD_DURATION].value,
    settings[HOLD_PRESSURE].value,
    settings[DECLINE_DURATION].value,
    settings[DECLINE_PRESSURE].value
  };
  pumpPid.setSetPoint(pressureProfileSetpoint(profile, flowTime));
}

// Single UART2 RX owner. Existing HMI sends #, length, P/T, id.
// Numeric replies: 0x71, four little-endian bytes, three 0xff bytes.
// A timed-out request stays quarantined until its reply arrives or reboot.
// Never let an untagged late numeric reply become a different request.
static bool nexManualQueued=false, nexEnterQueued=false, nexSettingsQueued=false;
static bool nexPending=false, nexExpired=false, nexPendingEnter=false;
static uint32_t nexSentMs=0, nexSentUs=0;
static uint8_t nexFrame[8], nexUsed=0, nexExpected=0;
static uint32_t nexLastByteMs=0;
static bool nexSkipText=false;
static uint8_t nexEndBytes=0, nexCustomRemaining=0;
static bool nexSettingsActive=false;
static unsigned nexSettingsIndex=0;
static int nexSettingsValues[sizeof(settings)/sizeof(settings[0])];
static bool nexPendingSettings=false;

void trigger0() {
  nexSettingsQueued=true;
}
void trigger1() {
  recordBrewDiag((14u<<24)|1u);
  if(stopWatch.getIsFlow() && (isManual || nexEnterQueued || nexPendingEnter))
    nexManualQueued=true;
}
void trigger12() {
  isBrewEnabled = !isBrewEnabled;
  pumpPid.resetState();
  pumpPressureWasValid = false;
}
void trigger13() {
  recordBrewDiag((14u<<24)|13u);
  if(!stopWatch.getIsFlow())return;
  nexEnterQueued=true;
  nexManualQueued=true;
}

void cancelNextionManualRequest() {
  nexManualQueued=false;
  nexEnterQueued=false;
  // The old reply must still be consumed, but never applied to a new shot.
  if(nexPending && !nexPendingSettings)nexExpired=true;
  nexPendingEnter=false;
}

void handleNextionNumber(uint32_t raw) {
  if(!nexPending)return;
  const bool expired=nexExpired, enter=nexPendingEnter, settingRead=nexPendingSettings;
  const uint32_t elapsed=micros()-nexSentUs;
  nexPending=false;nexExpired=false;nexPendingEnter=false;nexPendingSettings=false;
  recordBrewDiag((13u<<24)|(elapsed>0xffffffu?0xffffffu:elapsed));
  if(expired)return;
  if(settingRead){
    if(!nexSettingsActive || stopWatch.getIsFlow() || raw>0x7fffffffu || raw==777777u){
      nexSettingsActive=false;
      recordBrewDiag(17u<<24);
      return;
    }
    nexSettingsValues[nexSettingsIndex]=sanitizeBoilerSetting(nexSettingsIndex,(int)raw);
    ++nexSettingsIndex;
    return;
  }
  if(!stopWatch.getIsFlow())return;
  if(raw>24u){
    recordBrewDiag((17u<<24)|(raw>0xffffffu?0xffffffu:raw));
    return;
  }
  if(enter && !isManual){
    pumpPid.resetState();
    pumpPressureWasValid=false;
    isManual=true;
  }
  if(isManual){
    manualPressure=manualPressureTenthsFromNextion(raw);
    recordBrewDiag((15u<<24)|uint32_t(manualPressure));
  }
}

void pollNextionInput() {
  const uint32_t now=millis();
  if(nexPending && !nexExpired && now-nexSentMs>=400u){
    nexExpired=true;
    nexPendingEnter=false;
    nexSettingsActive=false;
    nexManualQueued=false;
    nexEnterQueued=false;
    recordBrewDiag(16u<<24);
  }
  // Partial frames cannot hold up control. Discard a truncated frame after 50ms.
  if((nexUsed || nexCustomRemaining || nexSkipText) && now-nexLastByteMs>=50u){
    nexUsed=0;nexExpected=0;nexCustomRemaining=0;nexSkipText=false;nexEndBytes=0;
  }
  for(unsigned count=0;count<64 && Serial2.available()>0;++count){
    const int b=Serial2.read();
    if(b<0)break;
    const uint8_t v=(uint8_t)b;
    nexLastByteMs=millis();
    if(nexSkipText){
      nexEndBytes=v==0xff?nexEndBytes+1:0;
      if(nexEndBytes==3){nexSkipText=false;nexEndBytes=0;}
      continue;
    }
    if(nexCustomRemaining){--nexCustomRemaining;continue;}
    if(!nexUsed){
      nexFrame[0]=v;
      if(v==0x23){nexUsed=1;nexExpected=4;}
      else if(v==0x71){nexUsed=1;nexExpected=8;}
      else if(v==0x65){nexUsed=1;nexExpected=7;}
      else if(v==0x66){nexUsed=1;nexExpected=5;}
      else if(v==0x67 || v==0x68){nexUsed=1;nexExpected=9;}
      else if(v==0x70){nexSkipText=true;nexEndBytes=0;}
      // Standard status packets have no payload containing custom markers.
      continue;
    }
    if(nexUsed==1 && nexFrame[0]==0x23 && v!=2){
      nexUsed=0;nexExpected=0;nexCustomRemaining=v;
      continue;
    }
    // Touch-coordinate packets have nine bytes; only their boundary matters.
    if(nexUsed<sizeof(nexFrame))nexFrame[nexUsed]=v;
    ++nexUsed;
    if(nexUsed<nexExpected)continue;
    const uint8_t type=nexFrame[0];
    nexUsed=0;nexExpected=0;
    if(type==0x23){
      const uint8_t group=nexFrame[2], id=nexFrame[3];
      if(group=='P'){
        myNex.lastCurrentPageId=myNex.currentPageId;
        myNex.currentPageId=id;
      }else if(group=='T'){
        switch(id){case 0:trigger0();break;case 1:trigger1();break;
                   case 12:trigger12();break;case 13:trigger13();break;}
      }
    }else if(type==0x71 && nexFrame[5]==0xff && nexFrame[6]==0xff && nexFrame[7]==0xff){
      const uint32_t raw=uint32_t(nexFrame[1])|(uint32_t(nexFrame[2])<<8)|
                         (uint32_t(nexFrame[3])<<16)|(uint32_t(nexFrame[4])<<24);
      handleNextionNumber(raw);
    }
  }
  if(stopWatch.getIsFlow()){
    if(nexSettingsActive){
      nexSettingsActive=false;
      if(nexPendingSettings)nexExpired=true;
      nexSettingsQueued=true;
    }
  }else{
    cancelNextionManualRequest();
    if(nexSettingsQueued && !nexPending){
      nexSettingsQueued=false;nexSettingsActive=true;nexSettingsIndex=0;
    }
    if(nexSettingsActive && nexSettingsIndex==sizeof(settings)/sizeof(settings[0]) && !nexPending){
      nexSettingsActive=false;
      for(unsigned i=0;i<sizeof(settings)/sizeof(settings[0]);++i)settings[i].value=nexSettingsValues[i];
      updatePreferenses();
      updateBoilerPidSettings();
      updatePumpPidSettings();
      initDeclineMatrix();
      publishWebSettings();
    }
  }
  if(nexPending || nexUsed || nexCustomRemaining || nexSkipText || Serial2.available()>0)return;
  const bool manual=nexManualQueued && stopWatch.getIsFlow();
  if(!manual && !nexSettingsActive)return;
  const char* key=manual?"manualPressure":settings[nexSettingsIndex].key;
  char command[48];
  const int len=snprintf(command,sizeof(command),"get %s",key);
  if(len<=0 || len+3>(int)sizeof(command))return;
  if(Serial2.availableForWrite()<len+3)return;
  command[len]=command[len+1]=command[len+2]=(char)0xff;
  nexPending=true;nexExpired=false;nexPendingSettings=!manual;
  nexPendingEnter=manual && nexEnterQueued;
  if(manual){nexManualQueued=false;nexEnterQueued=false;}
  nexSentMs=millis();nexSentUs=micros();
  Serial2.write((const uint8_t*)command,len+3);
  recordBrewDiag((18u<<24)|(manual?1u:2u));
}
