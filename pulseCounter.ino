#include "driver/pulse_cnt.h"
#include <freertos/queue.h>
#include <freertos/task.h>

#define LMT_TIMER_INTERVAL 5000  // microseconds
// Require sustained silence before declaring a completed LMT01 pulse train.
// 2 identical 5 ms samples are NOT sufficient under Wi-Fi/FreeRTOS scheduling.
#define LMT_FRAME_IDLE_MS 40

static pcnt_unit_handle_t lmtPcntUnit = nullptr;
static pcnt_channel_handle_t lmtPcntChannel = nullptr;

int pulseCounter = 0; // loop-owned diagnostic snapshot
int oldPulseCount = 0;
static std::atomic<int> lmtRawSnapshot{0}, lmtPreviousSnapshot{0};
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

// Only the sampler task touches PCNT after initialization.
struct LmtSampleEvent { uint32_t ms; uint32_t value; uint8_t kind; };
static QueueHandle_t lmtEvents=nullptr;
static std::atomic<bool> lmtQueueOverflow{false};
static std::atomic<uint32_t> lmtReads{0};
static std::atomic<int> lmtLargest{0};

static void enqueueLmtEvent(uint8_t kind,uint32_t value,uint32_t ms) {
  const LmtSampleEvent event{ms,value,kind};
  if(xQueueSend(lmtEvents,&event,0)!=pdPASS)lmtQueueOverflow.store(true);
}

static void lmtSamplerTask(void*) {
  const TickType_t interval=pdMS_TO_TICKS(5)>0?pdMS_TO_TICKS(5):1;
  TickType_t wake=xTaskGetTickCount();
  uint32_t lastSample=micros(), lastChange=millis();
  int previous=0;
  bool discard=true; // initial PCNT contents may start in the middle of a train
  for(;;){
    vTaskDelayUntil(&wake,interval);
    const uint32_t us=micros(), now=millis(), gap=us-lastSample;
    lastSample=us;
    if(gap>=15000u)enqueueLmtEvent(21,gap,now);
    if(gap>=40000u){
      discard=true;
      lastChange=now;
      enqueueLmtEvent(27,gap,now);
      wake=xTaskGetTickCount(); // do not run a burst of catch-up polls
    }
    int count=0;
    if(pcnt_unit_get_count(lmtPcntUnit,&count)!=ESP_OK){
      discard=true;lastChange=now;
      enqueueLmtEvent(24,0,now);
      continue;
    }
    lmtReads.fetch_add(1,std::memory_order_relaxed);
    if(count>lmtLargest.load(std::memory_order_relaxed))lmtLargest.store(count,std::memory_order_relaxed);
    lmtRawSnapshot.store(count,std::memory_order_relaxed);
    lmtPreviousSnapshot.store(previous,std::memory_order_relaxed);
    if(count!=previous){previous=count;lastChange=now;continue;}
    if(uint32_t(now-lastChange)<LMT_FRAME_IDLE_MS)continue;
    if(count<=0 && !discard)continue;
    if(pcnt_unit_clear_count(lmtPcntUnit)!=ESP_OK){
      discard=true;lastChange=now;
      enqueueLmtEvent(24,0,now);
      continue;
    }
    previous=0;lastChange=now;
    if(discard){discard=false;continue;}
    enqueueLmtEvent(26,uint32_t(count),now);
  }
}

void checkThermoPulsesCounter() {
  if(!lmtEvents)return;
  pulseCounter=lmtRawSnapshot.load(std::memory_order_relaxed);
  oldPulseCount=lmtPreviousSnapshot.load(std::memory_order_relaxed);
#ifdef GAGGUINO_LMT_BENCH_TEST
  benchPcntReads=lmtReads.load(std::memory_order_relaxed);
  benchLargestCount=lmtLargest.load(std::memory_order_relaxed);
#endif
  if(lmtQueueOverflow.exchange(false)){
    xQueueReset(lmtEvents);
    temperatureGuard.reset();
    recordBrewDiag(28u<<24);
    return;
  }
  LmtSampleEvent e;
  for(unsigned i=0;i<16 && xQueueReceive(lmtEvents,&e,0)==pdPASS;++i){
    if(e.kind!=26){
      recordBrewDiag((uint32_t(e.kind)<<24)|(e.value>0xffffffu?0xffffffu:e.value));
      if(e.kind==24 || e.kind==27)temperatureGuard.reset();
#ifdef GAGGUINO_LMT_BENCH_TEST
      if(e.kind==24)++benchPcntErrors;
#endif
      continue;
    }
    if(uint32_t(millis()-e.ms)>TemperatureGuard::kMaxAgeMs){
      temperatureGuard.reset();
      recordBrewDiag(29u<<24);
      continue;
    }
    const int count=int(e.value);
    const bool accepted=temperatureGuard.accept(count,e.ms);
    if(!accepted){
      const unsigned kind=(count<TemperatureGuard::kMinPulses || count>TemperatureGuard::kMaxPulses)?20u:25u;
      recordBrewDiag((kind<<24)|(e.value&0xffffffu));
    }
#ifdef GAGGUINO_LMT_BENCH_TEST
    ++benchCompleteFrames;
    benchLastFrameCount=count;
    if(accepted)++benchAcceptedFrames;
    else {++benchRejectedFrames;benchLastRejectedFrameCount=count;}
#endif
    if(accepted)thermoLmt.setCurrentPulses(count);
  }
  if(lmtQueueOverflow.exchange(false)){
    xQueueReset(lmtEvents);
    temperatureGuard.reset();
    recordBrewDiag(28u<<24);
  }
}

void initPulseCounterTimer() {
  lmtEvents=xQueueCreate(32,sizeof(LmtSampleEvent));
  if(!lmtEvents){
    Serial.println("ERROR: cannot allocate LMT event queue; heating remains inhibited");
    return;
  }
  if(xTaskCreatePinnedToCore(lmtSamplerTask,"lmt-sampler",3072,nullptr,3,nullptr,1)!=pdPASS){
    vQueueDelete(lmtEvents);lmtEvents=nullptr;
    Serial.println("ERROR: cannot start LMT sampler; heating remains inhibited");
  }
}

