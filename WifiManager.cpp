#include "WifiManager.h"
#include <WiFi.h>
#include <Preferences.h>
#include <esp_wifi.h>
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include "BenchTestConfig.h"
#if __has_include("FirmwareOtaLocal.h")
#include "FirmwareOtaLocal.h"
#endif

namespace {
struct Credentials { char ssid[33]; char password[65]; };
Credentials saved{};
QueueHandle_t commands=nullptr;
std::atomic<bool> apActive{false}, busy{false};
std::atomic<unsigned> result{0}; // 0 idle, 1 testing, 2 saved, 3 failed, 4 storage error
bool valid(const Credentials& c) {
  size_t n=strnlen(c.ssid,sizeof(c.ssid)), p=strnlen(c.password,sizeof(c.password));
  return n>0 && n<=32 && (p==0 || (p>=8 && p<=63) ||
    (p==64 && strspn(c.password,"0123456789abcdefABCDEF")==64));
}
bool persist(const Credentials& c) {
  Preferences prefs;
  if(!prefs.begin("gagguino-wifi",false))return false;
  // One NVS blob: never replace only half of a credential pair.
  bool ok=prefs.putBytes("config",&c,sizeof(c))==sizeof(c);
  prefs.end();return ok;
}
void load() {
  Preferences prefs;
  if(prefs.begin("gagguino-wifi",true)){
    if(prefs.getBytesLength("config")==sizeof(saved))
      prefs.getBytes("config",&saved,sizeof(saved));
    else {
      String s=prefs.getString("ssid",""),p=prefs.getString("password","");
      if(s.length()<=32 && p.length()<=64){
        s.toCharArray(saved.ssid,sizeof(saved.ssid));
        p.toCharArray(saved.password,sizeof(saved.password));
      }
    }
    prefs.end();
  }
  if(valid(saved))return;
  saved={};
  // Read existing SDK station configuration, not the currently associated SSID.
  wifi_config_t cfg{};
  if(esp_wifi_get_config(WIFI_IF_STA,&cfg)==ESP_OK){
    memcpy(saved.ssid,cfg.sta.ssid,32);
    memcpy(saved.password,cfg.sta.password,64);
    if(!valid(saved))saved={};
  }
}
bool startAP(){
#ifdef GAGGUINO_OTA_PASSWORD
  const char* key=GAGGUINO_OTA_PASSWORD;
  if(strlen(key)<8 || strlen(key)>63){Serial.println("WiFi: setup AP password length invalid");return false;}
  char name[32];
  snprintf(name,sizeof(name),"Gagguino-Setup-%04X",(unsigned)(ESP.getEfuseMac()&0xffff));
  WiFi.mode(WIFI_AP_STA);
  if(!WiFi.softAP(name,key)){WiFi.mode(WIFI_STA);return false;}
  apActive.store(true);
  Serial.println("WiFi: setup AP available");
  return true;
#else
  return false; // No shared or open fallback AP.
#endif
}
void stopAP(){
  if(apActive.load()){WiFi.softAPdisconnect(true);WiFi.mode(WIFI_STA);apActive.store(false);}
}
void connect(const Credentials& c){
  WiFi.disconnect(false,false);
  if(valid(c))WiFi.begin(c.ssid,c.password);
}
void networkWorker(void*){
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);
  load();
  connect(saved);
  uint32_t offlineSince=millis(),lastAttempt=offlineSince,completedAt=0;
  bool wasConnected=false,testing=false,grace=false;
  Credentials candidate{};
  for(;;){
    uint32_t now=millis();
    if(!testing && commands && xQueueReceive(commands,&candidate,0)==pdTRUE){
      if(!apActive.load() && !startAP()){
        result.store(3);busy.store(false);
      }else{
        testing=true;grace=false;result.store(1);
        connect(candidate);lastAttempt=millis();wasConnected=false;
      }
    }
    bool connected=WiFi.status()==WL_CONNECTED;
    if(testing){
      if(connected && WiFi.SSID()==candidate.ssid && WiFi.localIP()!=IPAddress(0,0,0,0)){
        if(persist(candidate)){
          saved=candidate;result.store(2);grace=true;completedAt=now;
        }else{
          result.store(4);connect(saved);connected=false;lastAttempt=millis();
        }
        testing=false;busy.store(false);
        memset(&candidate,0,sizeof(candidate));
      }else if(uint32_t(now-lastAttempt)>=30000){
        result.store(3);testing=false;busy.store(false);
        memset(&candidate,0,sizeof(candidate));
        connect(saved);connected=false;lastAttempt=millis();offlineSince=lastAttempt;
      }
    }
    if(!testing){
      if(connected){
        if(!wasConnected){Serial.print("WiFi: connected IP=");Serial.println(WiFi.localIP());
          configTime(0,0,"pool.ntp.org","time.google.com");}
        if(apActive.load() && (!grace || uint32_t(now-completedAt)>=15000))stopAP();
      }else{
        if(wasConnected){offlineSince=now;lastAttempt=now;}
        if(!apActive.load() && (!valid(saved)||uint32_t(now-offlineSince)>=30000)
            && uint32_t(now-lastAttempt)>=1000)startAP();
        if(valid(saved)&&uint32_t(now-lastAttempt)>=30000){connect(saved);lastAttempt=now;}
      }
    }
    wasConnected=connected;
    vTaskDelay(pdMS_TO_TICKS(250));
  }
}
bool authorized(AsyncWebServerRequest* r){
#ifdef GAGGUINO_OTA_PASSWORD
  return apActive.load() && r->client()->localIP()==WiFi.softAPIP() &&
    r->authenticate("ota",GAGGUINO_OTA_PASSWORD);
#else
  return false;
#endif
}
const char portal[] PROGMEM=R"HTML(<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Gagguino Wi-Fi</title><style>body{background:#16191e;color:#eee;font:16px system-ui;max-width:420px;margin:40px auto;padding:20px}input,button{box-sizing:border-box;width:100%;padding:12px;margin:8px 0;border-radius:8px;border:1px solid #777;background:#252a31;color:#eee}button{background:#a87351}small{color:#bbb}</style><h1>Gagguino Wi-Fi</h1><form id="f"><label>Network name (SSID)<input id="s" required maxlength="32"></label><label>Network password<input id="p" type="password" maxlength="64"></label><label>OTA password<input id="a" type="password" required></label><button>Connect and save</button></form><p id="status"></p><small>Stay connected to the setup network. A successful connection closes it after 15 seconds.</small><script>
const el=id=>document.getElementById(id);let auth="";
el("f").onsubmit=async e=>{e.preventDefault();try{
auth="Basic "+btoa(String.fromCharCode(...new TextEncoder().encode("ota:"+el("a").value)));
const r=await fetch("/api/wifi/setup",{method:"POST",headers:{Authorization:auth},body:new URLSearchParams({ssid:el("s").value,password:el("p").value})});
el("p").value="";el("a").value="";
if(r.status!==202)throw Error(await r.text());
el("status").textContent="Testing connection...";
for(let i=0;i<40;i++){await new Promise(r=>setTimeout(r,1000));const x=await fetch("/api/wifi/setup",{headers:{Authorization:auth},cache:"no-store"});if(!x.ok)throw Error(await x.text());const d=await x.json();if(d.result===2){el("status").textContent="Saved. Connect to your home network. Device IP: "+d.ip;break;}if(d.result===3||d.result===4){el("status").textContent="Connection or storage failed. Previous settings retained.";break;}}
}catch(e){el("status").textContent=e.message;}finally{auth="";}};
</script></html>)HTML";
}

void wifiManagerBegin(){
  commands=xQueueCreate(1,sizeof(Credentials));
  if(!commands || xTaskCreatePinnedToCore(networkWorker,"gagguino-wifi",6144,nullptr,1,nullptr,0)!=pdPASS)
    Serial.println("WiFi: worker unavailable; local control remains available");
}
void wifiManagerRegisterPortal(AsyncWebServer& server){
  server.on("/wifi-setup",HTTP_GET,[](AsyncWebServerRequest* r){
    if(!apActive.load() || r->client()->localIP()!=WiFi.softAPIP()){r->send(404);return;}
    r->send_P(200,"text/html",portal);
  });
  server.on("/api/wifi/setup",HTTP_GET,[](AsyncWebServerRequest* r){
    if(!authorized(r)){r->send(401,"text/plain","Invalid OTA password or interface");return;}
    String json=String("{\"result\":")+result.load()+",\"ip\":\""+WiFi.localIP().toString()+"\"}";
    auto* response=r->beginResponse(200,"application/json",json);response->addHeader("Cache-Control","no-store");r->send(response);
  });
  server.on("/api/wifi/setup",HTTP_POST,[](AsyncWebServerRequest* r){
    if(!authorized(r)){r->send(401,"text/plain","Invalid OTA password or interface");return;}
    if(!commands || !r->hasParam("ssid",true)||!r->hasParam("password",true)){r->send(400,"text/plain","Missing settings");return;}
    String s=r->getParam("ssid",true)->value(),p=r->getParam("password",true)->value();
    Credentials c{};
    if(s.length()>32||p.length()>64){r->send(400,"text/plain","Invalid length");return;}
    s.toCharArray(c.ssid,sizeof(c.ssid));p.toCharArray(c.password,sizeof(c.password));
    if(!valid(c)){r->send(400,"text/plain","Invalid settings");return;}
    bool expected=false;
    if(!busy.compare_exchange_strong(expected,true)){r->send(409,"text/plain","Connection test active");return;}
    result.store(1);
    if(xQueueSend(commands,&c,0)!=pdTRUE){busy.store(false);result.store(3);r->send(503,"text/plain","Worker busy");return;}
    r->send(202,"text/plain","Queued");
  });
}
