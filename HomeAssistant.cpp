#include "HomeAssistant.h"
#if __has_include("HomeAssistantLocal.h")
#include "HomeAssistantLocal.h"
#endif
#include <Preferences.h>
#include <atomic>
#include <ctype.h>
#include <freertos/semphr.h>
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
struct Config {
  bool enabled;
  uint16_t port, interval;
  char host[128], user[64], password[128];
};
QueueHandle_t queue = nullptr, configQueue = nullptr;
SemaphoreHandle_t configLock = nullptr;
Config saved{};
std::atomic<bool> pending{false};
std::atomic<int> status{0}, errorCode{0};
std::atomic<uint32_t> lastPublication{0};
std::atomic<bool> hasPublication{false};
std::atomic<unsigned> revision{0};
bool validText(const String &s, size_t max) {
  if (s.length() >= max) return false;
  for (size_t i=0;i<s.length();++i) {
    unsigned char ch=s[i];
    if (ch<32 || ch>126 || ch=='"' || ch=='\\') return false;
  }
  return true;
}
bool validHost(const String &s) {
  if (!s.length() || s.length()>=128) return false;
  for(size_t i=0;i<s.length();++i) {
    unsigned char ch=s[i];
    if (!isalnum(ch) && ch!='.' && ch!='-' && ch!=':') return false;
  }
  return true;
}
Config defaults() {
  Config v{};
  v.port=1883; v.interval=5;
#if defined(GAGGUINO_MQTT_ENABLED) && GAGGUINO_MQTT_ENABLED
  v.enabled=true; v.port=GAGGUINO_MQTT_PORT;
  snprintf(v.host,sizeof(v.host),"%s",GAGGUINO_MQTT_HOST);
  snprintf(v.user,sizeof(v.user),"%s",GAGGUINO_MQTT_USER);
  snprintf(v.password,sizeof(v.password),"%s",GAGGUINO_MQTT_PASSWORD);
#endif
  return v;
}
bool persist(const Config &v) {
  Preferences prefs;
  if (!prefs.begin("gagguino-mqtt",false)) return false;
  bool ok=prefs.putBytes("config-v1",&v,sizeof(v))==sizeof(v);
  prefs.end(); return ok;
}
Config loadConfig() {
  Config v=defaults(), stored{};
  Preferences prefs;
  if (prefs.begin("gagguino-mqtt",true)) {
    bool ok=prefs.getBytesLength("config-v1")==sizeof(stored) &&
      prefs.getBytes("config-v1",&stored,sizeof(stored))==sizeof(stored);
    prefs.end();
    if (ok && stored.host[127]==0 && stored.user[63]==0 && stored.password[127]==0 &&
        stored.port && stored.interval>=1 && stored.interval<=30 &&
        (!stored.enabled || validHost(stored.host))) return stored;
  }
  persist(v); return v;
}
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
bool discovery(uint16_t interval) {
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
      "\"expire_after\":%u,\"device\":{\"identifiers\":[\"%s\"],\"name\":\"Gagguino %s\","
      "\"manufacturer\":\"Gagguino\",\"model\":\"ESP32\"}%s}",
      e.name,deviceId,e.key,stateTopic,availabilityTopic,e.key,(unsigned)(interval*3+5),deviceId,deviceId+9,extra);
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
  Config active=saved;
  mqtt.setServer(active.host,active.port);
  mqtt.setSocketTimeout(2);
  mqtt.setKeepAlive(10);
  if (!mqtt.setBufferSize(1536)) { status=6; errorCode=-100; vTaskDelete(nullptr); return; }
  Snapshot s{},last{};
  bool have=false, sent=false;
  uint32_t lastAttempt=millis()-5000, lastSent=0;
  for (;;) {
    Config next{};
    if (xQueueReceive(configQueue,&next,0)==pdTRUE) {
      if (persist(next)) {
        if (mqtt.connected() && mqtt.publish(availabilityTopic,"offline",true)) mqtt.disconnect();
        transport.stop();
        active=next;
        mqtt.setServer(active.host,active.port);
        xSemaphoreTake(configLock,portMAX_DELAY);
        saved=next;
        revision++;
        xSemaphoreGive(configLock);
        errorCode=0; hasPublication=false; sent=false;
        lastAttempt=millis()-5000;
      } else { errorCode=-101; }
      pending=false;
    }
    if (xQueueReceive(queue,&s,0)==pdTRUE) have=true;
    uint32_t now=millis();
    if (!active.enabled || WiFi.status()!=WL_CONNECTED || !have || uint32_t(now-s.captured)>3000) {
      status=!active.enabled?0:WiFi.status()!=WL_CONNECTED?1:2;
      if (mqtt.connected()) {
        if (mqtt.publish(availabilityTopic,"offline",true)) mqtt.disconnect();
        transport.stop();
      }
      sent=false;
    } else if (!mqtt.connected()) {
      sent=false; status=3;
      if (uint32_t(now-lastAttempt)>=5000) {
        lastAttempt=now;
        if (mqtt.connect(deviceId,active.user,active.password,
                         availabilityTopic,1,true,"offline")) {
          if (!discovery(active.interval) || !publish(s) || !mqtt.publish(availabilityTopic,"online",true)) {
            errorCode=-102; status=5; transport.stop();
          } else { last=s; lastSent=millis(); sent=true; status=4; errorCode=0; lastPublication=lastSent; hasPublication=true; }
        } else { errorCode=mqtt.state(); status=5; }
      }
    } else if (mqtt.loop()) {
      if (!sent || uint32_t(now-lastSent)>=uint32_t(active.interval)*1000 ||
          s.flow!=last.flow || s.steam!=last.steam || s.brew!=last.brew) {
        if (publish(s)) { last=s; lastSent=now; sent=true; status=4; lastPublication=now; hasPublication=true; }
        else { errorCode=-102; status=5; transport.stop(); }
      }
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}
}
void haBegin() {
  configLock=xSemaphoreCreateMutex();
  configQueue=xQueueCreate(1,sizeof(Config));
  queue=xQueueCreate(1,sizeof(Snapshot));
  if (!queue || !configQueue || !configLock) { status=6; return; }
  saved=loadConfig();
  if (xTaskCreatePinnedToCore(worker,"gagguino-mqtt",8192,nullptr,1,nullptr,0)!=pdPASS) {
    status=6; vQueueDelete(queue); queue=nullptr;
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
String haSettingsJson() {
  if (!configLock || xSemaphoreTake(configLock,0)!=pdTRUE) return "";
  Config v=saved;
  unsigned rev=revision.load();
  xSemaphoreGive(configLock);
  String out="{\"enabled\":"+String(v.enabled?"true":"false");
  out+=",\"host\":\""+String(v.host)+"\",\"port\":"+String(v.port);
  out+=",\"user\":\""+String(v.user)+"\",\"interval\":"+String(v.interval);
  out+=",\"hasPassword\":"+String(v.password[0]?"true":"false");
  out+=",\"status\":"+String(status.load())+",\"error\":"+String(errorCode.load());
  out+=",\"pending\":"+String(pending.load()?"true":"false")+",\"revision\":"+String(rev);
  out+=",\"lastPublishAge\":";
  out+=hasPublication.load()?String(uint32_t(millis()-lastPublication.load())/1000):String("null");
  return out+"}";
}
int haQueueSettings(bool enabled,const String &host,unsigned port,const String &user,
                    const String &password,unsigned interval) {
  if (!configLock || !configQueue || status.load()==6) return 503;
  if ((enabled || host.length()) && !validHost(host)) return 400;
  if (!port || port>65535 || interval<1 || interval>30 ||
      !validText(user,64) || password.length()>=128) return 400;
  for (size_t i=0;i<password.length();++i) if (!password[i]) return 400;
  bool expected=false;
  if (!pending.compare_exchange_strong(expected,true)) return 409;
  if (xSemaphoreTake(configLock,0)!=pdTRUE) { pending=false; return 409; }
  Config v=saved;
  xSemaphoreGive(configLock);
  v.enabled=enabled; v.port=port; v.interval=interval;
  host.toCharArray(v.host,sizeof(v.host)); user.toCharArray(v.user,sizeof(v.user));
  if (password.length()) password.toCharArray(v.password,sizeof(v.password));
  if (xQueueSend(configQueue,&v,0)!=pdTRUE) { pending=false; return 409; }
  return 202;
}
