#include "driver/pulse_cnt.h"

#define LMT_TIMER_INTERVAL 5000  // microseconds
// Require sustained silence before declaring a completed LMT01 pulse train.
// 2 identical 5 ms samples are NOT sufficient under Wi-Fi/FreeRTOS scheduling.
#define LMT_FRAME_IDLE_MS 40

static pcnt_unit_handle_t lmtPcntUnit = nullptr;
static pcnt_channel_handle_t lmtPcntChannel = nullptr;

int pulseCounter = 0;
int oldPulseCount = 0;
uint32_t lastPcntChangeMs = 0;
#ifdef GAGGUINO_LMT_BENCH_TEST
// Diagnostic-only counters: no extra Serial I/O in the PCNT sampling path.
uint32_t benchPcntReads = 0;
uint32_t benchCompleteFrames = 0;
uint32_t benchAcceptedFrames = 0;
uint32_t benchRejectedFrames = 0;
uint32_t benchPcntErrors = 0;
int benchLargestCount = 0;
int benchLastFrameCount = 0;
int benchLastRejectedFrameCount = 0;
#endif

void initPulseCounter() {
  pcnt_unit_config_t config = {};
  config.low_limit = -1;
  config.high_limit = 32767;
  ESP_ERROR_CHECK(pcnt_new_unit(&config, &lmtPcntUnit));

  pcnt_chan_config_t channelConfig = {};
  channelConfig.edge_gpio_num = LMT_PIN;
  channelConfig.level_gpio_num = -1;
  ESP_ERROR_CHECK(pcnt_new_channel(lmtPcntUnit, &channelConfig, &lmtPcntChannel));

  // Preserve old PCNT_COUNT_INC on falling edges (neg_mode).
  ESP_ERROR_CHECK(pcnt_channel_set_edge_action(
      lmtPcntChannel, PCNT_CHANNEL_EDGE_ACTION_HOLD,
      PCNT_CHANNEL_EDGE_ACTION_INCREASE));
  ESP_ERROR_CHECK(pcnt_channel_set_level_action(
      lmtPcntChannel, PCNT_CHANNEL_LEVEL_ACTION_KEEP,
      PCNT_CHANNEL_LEVEL_ACTION_KEEP));

  // Previous hardware filter: 100 APB clock cycles at 80 MHz = 1250 ns.
  pcnt_glitch_filter_config_t filter = {};
  filter.max_glitch_ns = 1250;
  ESP_ERROR_CHECK(pcnt_unit_set_glitch_filter(lmtPcntUnit, &filter));

  ESP_ERROR_CHECK(pcnt_unit_enable(lmtPcntUnit));
  ESP_ERROR_CHECK(pcnt_unit_clear_count(lmtPcntUnit));
  ESP_ERROR_CHECK(pcnt_unit_start(lmtPcntUnit));
}

hw_timer_t* lmtTimer = nullptr;

void ARDUINO_ISR_ATTR onLmtTimer() {
  timeToCheckCounter = true;
}

void checkThermoPulsesCounter() {
  if (timeToCheckCounter) {
    timeToCheckCounter = false;
    static uint32_t previousSampleUs=0;
    const uint32_t nowUs=micros();
    const uint32_t gap=nowUs-previousSampleUs;
    if(previousSampleUs && gap>=15000u) recordBrewDiag((21u<<24)|(gap>0xffffffu?0xffffffu:gap));
    previousSampleUs=nowUs;
    checkCounter();
  }
}

void checkCounter() {
  int count = 0;
  if (pcnt_unit_get_count(lmtPcntUnit, &count) != ESP_OK) {
    recordBrewDiag(24u<<24);
#ifdef GAGGUINO_LMT_BENCH_TEST
    ++benchPcntErrors;
#endif
    return;
  }
#ifdef GAGGUINO_LMT_BENCH_TEST
  ++benchPcntReads;
  if (count > benchLargestCount) benchLargestCount = count;
#endif
  pulseCounter = count;
  const uint32_t nowMs = millis();

  if (pulseCounter <= 0) {
    oldPulseCount = 0;
    lastPcntChangeMs = nowMs;
    return;
  }

  if (pulseCounter != oldPulseCount) {
    oldPulseCount = pulseCounter;
    lastPcntChangeMs = nowMs;
    return;
  }

  // PCNT has not advanced for an entire idle window.
  if ((uint32_t)(nowMs - lastPcntChangeMs) < LMT_FRAME_IDLE_MS) {
    return;
  }

  // Clear only after a sufficient quiet interval between pulse trains.
  ESP_ERROR_CHECK(pcnt_unit_clear_count(lmtPcntUnit));
  oldPulseCount = 0;
  lastPcntChangeMs = nowMs;
  const bool accepted = temperatureGuard.accept(pulseCounter, nowMs);
  if(!accepted) {
    const unsigned kind=(pulseCounter<TemperatureGuard::kMinPulses || pulseCounter>TemperatureGuard::kMaxPulses)?20u:25u;
    recordBrewDiag((kind<<24)|(uint32_t(pulseCounter)&0xffffffu));
  }
#ifdef GAGGUINO_LMT_BENCH_TEST
  ++benchCompleteFrames;
  benchLastFrameCount = pulseCounter;
  if (accepted) ++benchAcceptedFrames;
  else { ++benchRejectedFrames; benchLastRejectedFrameCount = pulseCounter; }
#endif
  if (accepted) {
    thermoLmt.setCurrentPulses(pulseCounter);
  }
}

void initPulseCounterTimer() {
  lmtTimer = timerBegin(1000000); // 1 MHz: 1 tick = 1 us
  if (!lmtTimer) {
    Serial.println("ERROR: Cannot initialize LMT timer");
    return;
  }
  timerAttachInterrupt(lmtTimer, &onLmtTimer);
  timerAlarm(lmtTimer, LMT_TIMER_INTERVAL, true, 0);
}
