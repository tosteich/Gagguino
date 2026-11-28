#include "HomeAssistant.h"
#if __has_include("HomeAssistantLocal.h")
#include "HomeAssistantLocal.h"
#endif
#if defined(GAGGUINO_MQTT_ENABLED) && GAGGUINO_MQTT_ENABLED
#include <WiFi.h>
#include <PubSubClient.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <math.h>
#include <esp_timer.h>

namespace {
struct Snapshot {
  float temp, pressure, targetTemp, targetPressure;
  int heater, pump;
  uint32_t shotMs, captured;
  bool flow, steam, brew;
};
QueueHandle_t queue = nullptr;
WiFiClient transport;
PubSubClient mqtt(transport);
char deviceId[32], stateTopic[80], availabilityTopic[80];
struct Entity {
  const char *key, *name, *unit, *deviceClass;
  bool binary;
};
constexpr Entity entities[] = {
  {"temperature","Boiler temperature","°C","temperature",false},
  {"target_temperature","Target temperature","°C","temperature",false},
  {"pressure","Pressure","bar","pressure",false},
  {"target_pressure","Target pressure","bar","pressure",false},
  {"heater","Heater power","%","",false},
  {"pump","Pump power","%","",false},
  {"brew_time","Brew time","s","duration",false},
  {"brewing","Brewing","","",true},
  {"steam","Steam mode","","",true},
  {"brew_enabled","Brew enabled","","",true},
  {"rssi","Wi-Fi signal","dBm","signal_strength",false},
  {"uptime","Uptime","s","duration",false}
};
bool discovery() {
  for (const auto &e : entities) {
    char topic[160], payload[1000], extra[200] = "";
    snprintf(topic,sizeof(topic),"homeassistant/%s/%s/%s/config",
             e.binary?"binary_sensor":"sensor",deviceId,e.key);
    if (e.binary) {
      snprintf(extra,sizeof(extra),",\"payload_on\":\"ON\",\"payload_off\":\"OFF\"");
    } else {
      snprintf(extra,sizeof(extra),",\"unit_of_measurement\":\"%s\",\"state_class\":\"measurement\"%s%s%s",
               e.unit,*e.deviceClass?",\"device_class\":\"":"",e.deviceClass,*e.deviceClass?"\"":"");
    }
    int n=snprintf(payload,sizeof(payload),
      "{\"name\":\"%s\",\"unique_id\":\"%s_%s\",\"state_topic\":\"%s\","
      "\"availability_topic\":\"%s\",\"value_template\":\"{{ value_json.%s }}\","
      "\"expire_after\":20,\"device\":{\"identifiers\":[\"%s\"],\"name\":\"Gagguino %s\","
      "\"manufacturer\":\"Gagguino\",\"model\":\"ESP32\"}%s}",
      e.name,deviceId,e.key,stateTopic,availabilityTopic,e.key,deviceId,deviceId+9,extra);
    if(n<0 || size_t(n)>=sizeof(payload) || !mqtt.publish(topic,payload,true)) return false;
  }
  return true;
}
void number(char *out, size_t len, float value) {
  if (isfinite(value)) snprintf(out,len,"%.2f",value);
  else snprintf(out,len,"null");
}
bool publish(const Snapshot &s) {
  char t[32],p[32],tt[32],tp[32],payload[512];
  number(t,sizeof(t),s.temp); number(p,sizeof(p),s.pressure);
  number(tt,sizeof(tt),s.targetTemp); number(tp,sizeof(tp),s.targetPressure);
  int n=snprintf(payload,sizeof(payload),
    "{\"temperature\":%s,\"pressure\":%s,\"target_temperature\":%s,"
    "\"target_pressure\":%s,\"heater\":%d,\"pump\":%d,\"brew_time\":%.2f,"
    "\"brewing\":\"%s\",\"steam\":\"%s\",\"brew_enabled\":\"%s\",\"rssi\":%ld,\"uptime\":%llu}",
    t,p,tt,tp,s.heater,s.pump,s.shotMs/1000.0,
    s.flow?"ON":"OFF",s.steam?"ON":"OFF",s.brew?"ON":"OFF",
    (long)WiFi.RSSI(),(unsigned long long)(esp_timer_get_time()/1000000));
  return n>=0 && size_t(n)<sizeof(payload) && mqtt.publish(stateTopic,payload,false);
}
void worker(void *) {
  uint64_t mac=ESP.getEfuseMac();
  snprintf(deviceId,sizeof(deviceId),"gagguino_%012llx",(unsigned long long)(mac & 0xffffffffffffULL));
  snprintf(stateTopic,sizeof(stateTopic),"gagguino/%s/state",deviceId);
  snprintf(availabilityTopic,sizeof(availabilityTopic),"gagguino/%s/availability",deviceId);
  transport.setConnectionTimeout(1500);
  mqtt.setServer(GAGGUINO_MQTT_HOST,GAGGUINO_MQTT_PORT);
  mqtt.setSocketTimeout(2);
  mqtt.setKeepAlive(10);
  if (!mqtt.setBufferSize(1536)) { vTaskDelete(nullptr); return; }
  Snapshot s{},last{};
  bool have=false, sent=false;
  uint32_t lastAttempt=millis()-5000, lastSent=0;
  for (;;) {
    if (xQueueReceive(queue,&s,0)==pdTRUE) have=true;
    uint32_t now=millis();
    if (WiFi.status()!=WL_CONNECTED || !have || uint32_t(now-s.captured)>3000) {
      if (mqtt.connected()) {
        if (mqtt.publish(availabilityTopic,"offline",true)) mqtt.disconnect();
        transport.stop();
      }
      sent=false;
    } else if (!mqtt.connected()) {
      sent=false;
      if (uint32_t(now-lastAttempt)>=5000) {
        lastAttempt=now;
        if (mqtt.connect(deviceId,GAGGUINO_MQTT_USER,GAGGUINO_MQTT_PASSWORD,
                         availabilityTopic,1,true,"offline")) {
          if (!discovery() || !publish(s) || !mqtt.publish(availabilityTopic,"online",true)) {
            transport.stop();
          } else { last=s; lastSent=millis(); sent=true; }
        }
      }
    } else if (mqtt.loop()) {
      if (!sent || uint32_t(now-lastSent)>=5000 ||
          s.flow!=last.flow || s.steam!=last.steam || s.brew!=last.brew) {
        if (publish(s)) { last=s; lastSent=now; sent=true; }
        else transport.stop();
      }
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}
}
void haBegin() {
  queue=xQueueCreate(1,sizeof(Snapshot));
  if (!queue) return;
  if (xTaskCreatePinnedToCore(worker,"gagguino-mqtt",8192,nullptr,1,nullptr,0)!=pdPASS) {
    vQueueDelete(queue); queue=nullptr;
  }
}
void haPublishSnapshot(float temp,float pressure,float targetTemp,float targetPressure,
                       int heater,int pump,uint32_t shotMs,bool flow,bool steam,bool brew) {
  if (!queue) return;
  static uint32_t lastMs=0;
  static bool lastFlow=false,lastSteam=false,lastBrew=false;
  const uint32_t now=millis();
  if (uint32_t(now-lastMs)<200 && flow==lastFlow && steam==lastSteam && brew==lastBrew) return;
  lastMs=now; lastFlow=flow; lastSteam=steam; lastBrew=brew;
  const Snapshot s{temp,pressure,targetTemp,targetPressure,heater,pump,shotMs,now,flow,steam,brew};
  xQueueOverwrite(queue,&s);
}
#else
void haBegin() {}
void haPublishSnapshot(float,float,float,float,int,int,uint32_t,bool,bool,bool) {}
#endif
