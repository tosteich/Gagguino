#include "WifiManager.h"
#include <WiFi.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <esp_wifi.h>
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include "BenchTestConfig.h"
#if __has_include("FirmwareOtaLocal.h")
#include "FirmwareOtaLocal.h"
#endif

namespace {
struct Credentials { char ssid[33]; char password[65]; };
Credentials saved{};
bool migrationPending=false;
char hostName[32]={}; // immutable after initialization
std::atomic<bool> mdnsReady{false};
QueueHandle_t commands=nullptr;
std::atomic<bool> apActive{false}, busy{false}, workerReady{false};
std::atomic_flag networkLock=ATOMIC_FLAG_INIT;
std::atomic<uint32_t> connectedEvents{0}, ipEvents{0};
std::atomic<bool> stationAssociated{false}, stationHasIp{false};
std::atomic<unsigned> scanState{0}; // idle, queued/running, complete, failed
SemaphoreHandle_t scanMutex=nullptr;
String scanJson="[]";
uint32_t scanStarted=0;
uint32_t lastApAttempt=0;
std::atomic<unsigned> result{0}; // 0 idle, 1 testing, 2 saved, 3 failed, 4 storage error
String jsonString(const String& value){
  String out="\"";
  for(size_t i=0;i<value.length();++i){
    unsigned char c=value[i];
    if(c=='"' || c=='\\'){out+='\\';out+=(char)c;}
    else if(c<32){char b[7];snprintf(b,sizeof(b),"\\u%04x",(unsigned)c);out+=b;}
    else out+=(char)c;
  }
  out+='"';return out;
}
void finishScan(int n){
  String list="[";
  if(n>=0){
    for(int i=0;i<n && i<32;++i){
      if(i)list+=",";
      list+=String("{\"ssid\":")+jsonString(WiFi.SSID(i))+",\"rssi\":"+WiFi.RSSI(i)+
        ",\"open\":"+(WiFi.encryptionType(i)==WIFI_AUTH_OPEN?"true":"false")+"}";
    }
  }
  list+="]";
  WiFi.scanDelete();
  if(scanMutex && xSemaphoreTake(scanMutex,pdMS_TO_TICKS(100))==pdTRUE){
    scanJson=list;xSemaphoreGive(scanMutex);
    scanState.store(n>=0?2:3);
  }else scanState.store(3);
  busy.store(false);
}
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
    if(prefs.getBytesLength("config")==sizeof(saved)){
      if(prefs.getBytes("config",&saved,sizeof(saved))!=sizeof(saved))saved={};
    }
    else {
      String s=prefs.getString("ssid",""),p=prefs.getString("password","");
      if(s.length()<=32 && p.length()<=64){
        s.toCharArray(saved.ssid,sizeof(saved.ssid));
        p.toCharArray(saved.password,sizeof(saved.password));
        migrationPending=valid(saved);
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
    migrationPending=valid(saved);
    memset(&cfg,0,sizeof(cfg));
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
  WiFi.onEvent([](WiFiEvent_t event){
    switch(event){
      case ARDUINO_EVENT_WIFI_STA_CONNECTED:
        stationHasIp.store(false);
        connectedEvents.fetch_add(1);
        stationAssociated.store(true);
        break;
      case ARDUINO_EVENT_WIFI_STA_GOT_IP:
        ipEvents.fetch_add(1);
        stationHasIp.store(true);
        break;
      case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
      case ARDUINO_EVENT_WIFI_STA_STOP:
        stationHasIp.store(false);
        stationAssociated.store(false);
        break;
      case ARDUINO_EVENT_WIFI_STA_LOST_IP:
        stationHasIp.store(false);
        break;
      default: break;
    }
  });
  // The station driver was initialized synchronously before AsyncTCP starts.
  load();
  WiFi.persistent(false);
  // Explicitly select RAM storage even when STA was already initialized.
  esp_wifi_set_storage(WIFI_STORAGE_RAM);
  connect(saved);
  uint32_t offlineSince=millis(),lastAttempt=offlineSince,completedAt=0;
  uint32_t candidateQueuedAt=0;
  bool candidatePending=false;
  bool wasConnected=false,testing=false,grace=false,scanning=false;
  bool waitingDisconnect=false;
  uint32_t lastMdnsAttempt=0, mdnsIpEvent=0;
  bool mdnsAttempted=false;
  uint32_t connectBaseline=0,ipBaseline=0;
  Credentials candidate{};
  for(;;){
    uint32_t now=millis();
    if(!scanning && !testing && scanState.load()==1){
      if(!apActive.load() && WiFi.status()!=WL_CONNECTED){scanState.store(3);busy.store(false);}
      else{
        scanStarted=now;
        int n=WiFi.scanNetworks(true,false);
        if(n==WIFI_SCAN_RUNNING)scanning=true;
        else finishScan(n);
      }
    }
    if(scanning){
      int n=WiFi.scanComplete();
      if(n!=WIFI_SCAN_RUNNING || uint32_t(now-scanStarted)>=20000){
        if(n==WIFI_SCAN_RUNNING){esp_wifi_scan_stop();n=-1;}
        finishScan(n);scanning=false;
      }
    }
    if(!scanning && !testing && !candidatePending && commands && xQueueReceive(commands,&candidate,0)==pdTRUE){
      candidateQueuedAt=now;candidatePending=true;
    }
    if(candidatePending && uint32_t(now-candidateQueuedAt)>=1500){
      candidatePending=false;
      if(!apActive.load() && !startAP()){
        memset(&candidate,0,sizeof(candidate));
        result.store(3);busy.store(false);
      }else{
        testing=true;grace=false;result.store(1);
        waitingDisconnect=true;
        WiFi.disconnect(false,false);
        lastAttempt=millis();wasConnected=false;
      }
    }
    bool connected=WiFi.status()==WL_CONNECTED;
    if(testing){
      // Wait for the old association to disappear before capturing event baselines.
      // A cached WL_CONNECTED/SSID/IP cannot by itself validate a changed password.
      if(waitingDisconnect && !connected && !stationAssociated.load() &&
         !stationHasIp.load() && uint32_t(millis()-lastAttempt)>=500){
        connectBaseline=connectedEvents.load();
        ipBaseline=ipEvents.load();
        waitingDisconnect=false;
        WiFi.begin(candidate.ssid,candidate.password);
        lastAttempt=millis();
      }
      if(!waitingDisconnect && connected && stationAssociated.load() &&
         stationHasIp.load() && connectedEvents.load()!=connectBaseline &&
         ipEvents.load()!=ipBaseline && WiFi.SSID()==candidate.ssid &&
         WiFi.localIP()!=IPAddress(0,0,0,0)){
        if(persist(candidate)){
          saved=candidate;migrationPending=false;result.store(2);grace=true;completedAt=now;
        }else{
          result.store(4);grace=true;completedAt=now;connect(saved);connected=false;lastAttempt=millis();
        }
        testing=false;waitingDisconnect=false;busy.store(false);
        memset(&candidate,0,sizeof(candidate));
      }else if(uint32_t(millis()-lastAttempt)>=(waitingDisconnect?5000UL:30000UL)){
        result.store(3);grace=true;completedAt=now;testing=false;waitingDisconnect=false;
        memset(&candidate,0,sizeof(candidate));
        connect(saved);connected=false;lastAttempt=millis();offlineSince=lastAttempt;
        busy.store(false);
      }
    }
    if(!testing){
      if(connected){
        if(!wasConnected){
          if(migrationPending && stationHasIp.load() && WiFi.SSID()==saved.ssid){
            WifiNetworkGuard guard;
            if(guard.locked && !busy.load() && wifiUserOperationsAllowed()){
              migrationPending=!persist(saved);
              Serial.println(migrationPending?"WiFi: migration storage failed":"WiFi: migrated existing credentials");
            }
          }
          Serial.print("WiFi: connected IP=");Serial.println(WiFi.localIP());
          configTime(0,0,"pool.ntp.org","time.google.com");}
        if(apActive.load() && !busy.load() && !scanning && (!grace || uint32_t(now-completedAt)>=60000)){
          WifiNetworkGuard guard;
          if(guard.locked && !busy.load() && wifiUserOperationsAllowed())stopAP();
        }
      }else{
        if(wasConnected){offlineSince=now;lastAttempt=now;}
        WifiNetworkGuard guard;
        if(guard.locked && !busy.load() && !scanning){
          // Restore a lost station connection even during OTA maintenance.
          // Do not change AP mode during a reserved OTA session.
          if(wifiUserOperationsAllowed() && !apActive.load() &&
              (!valid(saved)||uint32_t(now-offlineSince)>=30000) &&
              uint32_t(now-lastApAttempt)>=5000){lastApAttempt=now;startAP();}
          if(valid(saved)&&uint32_t(now-lastAttempt)>=30000){connect(saved);lastAttempt=now;}
        }
      }
    }
    // Re-register after a new DHCP event or station disconnection.
    // mDNS failure must never prevent local control or ordinary IP access.
    const bool online=connected && !testing && stationHasIp.load();
    const uint32_t ipEvent=ipEvents.load();
    if(mdnsReady.load() && (!online || ipEvent!=mdnsIpEvent)){
      mdnsReady.store(false);MDNS.end();mdnsAttempted=false;
    }
    if(online && !mdnsReady.load() && (!mdnsAttempted || uint32_t(millis()-lastMdnsAttempt)>=30000)){
      mdnsAttempted=true;lastMdnsAttempt=millis();
      if(MDNS.begin(hostName)){
        MDNS.addService("http","tcp",80);
        mdnsIpEvent=ipEvent;mdnsReady.store(true);
        Serial.printf("WiFi: mDNS http://%s.local\n",hostName);
      }
    }
    wasConnected=connected;
    vTaskDelay(pdMS_TO_TICKS(250));
  }
}
bool authorized(AsyncWebServerRequest* r){
#ifdef GAGGUINO_OTA_PASSWORD
  return (WiFi.status()==WL_CONNECTED || (apActive.load() && r->client()->localIP()==WiFi.softAPIP())) &&
    r->authenticate("ota",GAGGUINO_OTA_PASSWORD);
#else
  return false;
#endif
}
const char portal[] PROGMEM=R"HTML(<!doctype html><html lang="uk"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Gagguino Wi-Fi</title><style>body{background:#16191e;color:#eee;font:16px system-ui;max-width:420px;margin:24px auto;padding:20px}input,button,select{box-sizing:border-box;width:100%;padding:12px;margin:8px 0;border-radius:8px;border:1px solid #777;background:#252a31;color:#eee}button{background:#a87351}button:disabled{opacity:.55}small{color:#bbb}header{display:flex;align-items:center;justify-content:space-between}header select{width:auto}</style></head><body><header><h1>Gagguino Wi-Fi</h1><select id="lang" aria-label="Language"><option value="uk">UK</option><option value="en">EN</option></select></header><p id="live" role="status" style="white-space:pre-line"></p><form id="f"><label><span id="la"></span><input id="a" type="password" required autocomplete="off"></label><button type="button" id="scan"></button><select id="net" hidden></select><label><span id="ls"></span><input id="s" required maxlength="32"></label><label><span id="lp"></span><input id="p" type="password" maxlength="64"></label><button id="save"></button></form><p id="status" role="status"></p><small id="hint"></small><script>
const el=id=>document.getElementById(id);
const words={
uk:{la:"Пароль OTA",ls:"Назва мережі (SSID)",lp:"Пароль мережі",scan:"Сканувати мережі",save:"Підключити та зберегти",hint:"Залишайтеся в мережі налаштування. Після успішного збереження точка доступу вимкнеться через 60 секунд.",scanning:"Сканування...",choose:"Оберіть мережу або введіть SSID вручну",none:"Мережі не знайдено. Введіть SSID вручну.",testing:"Перевірка підключення...",saved:"Збережено. Підключіться до домашньої мережі. IP: ",failed:"Не вдалося підключитися або зберегти. Попередні налаштування збережено.",auth:"Неправильний пароль OTA",busy:"Інша операція триває",invalid:"Некоректні налаштування",error:"Помилка мережі або тайм-аут",scanError:"Не вдалося сканувати мережі"},
en:{la:"OTA password",ls:"Network name (SSID)",lp:"Network password",scan:"Scan networks",save:"Connect and save",hint:"Stay connected to the setup network. A successful save closes it after 60 seconds.",scanning:"Scanning...",choose:"Select a network or enter SSID manually",none:"No networks found. Enter SSID manually.",testing:"Testing connection...",saved:"Saved. Connect to your home network. IP: ",failed:"Connection or storage failed. Previous settings retained.",auth:"Incorrect OTA password",busy:"Another operation is active",invalid:"Invalid settings",error:"Network error or timeout",scanError:"Network scan failed"}};
let language="uk",networks=[],running=false,statusKey="",statusExtra="",liveData=null,liveBusy=false;
const w=()=>words[language];
function status(k,extra=""){statusKey=k;statusExtra=extra;el("status").textContent=w()[k]+extra;}
function renderNetworks(){const select=el("net");select.replaceChildren(new Option(w().choose,""));networks.forEach((n,i)=>{if(n.ssid)select.add(new Option(n.ssid+" ("+n.rssi+" dBm"+(n.open?" · open":"")+")",String(i)));});select.hidden=!networks.length;}
function renderLive(){const d=liveData;const uk=language==="uk";if(!d){el("live").textContent=uk?"Стан мережі недоступний":"Network status unavailable";return;}const lines=[d.connected?(uk?"Поточна мережа: ":"Current network: ")+d.ssid+"\nIP: "+d.ip:(uk?"Не підключено":"Not connected")];if(d.mdns)lines.push("http://"+d.hostname);if(d.result===1)lines.push(w().testing);if(d.result===2)lines.push(d.connected?w().saved+d.ip:(uk?"Налаштування збережено":"Settings saved"));if(d.result===3||d.result===4)lines.push(w().failed);el("live").textContent=lines.join("\n");}
async function refreshLive(){if(liveBusy)return;liveBusy=true;try{const r=await fetch("/api/wifi/status",{cache:"no-store",signal:AbortSignal.timeout(4000)});if(!r.ok)throw Error();liveData=await r.json();}catch(_){liveData=null;}finally{liveBusy=false;renderLive();}}
function translate(){renderLive();document.documentElement.lang=language;for(const id of ["la","ls","lp","scan","save","hint"])el(id).textContent=w()[id];renderNetworks();if(statusKey)status(statusKey,statusExtra);}
el("lang").onchange=()=>{language=el("lang").value;translate();};
el("net").onchange=()=>{if(el("net").value!==""){const n=networks[Number(el("net").value)];el("s").value=n.ssid;el("p").value="";}};
function credentials(){if(!el("a").value){el("a").reportValidity();return null;}return "Basic "+btoa(String.fromCharCode(...new TextEncoder().encode("ota:"+el("a").value)));}
function lock(value){running=value;el("scan").disabled=value;el("save").disabled=value;}
async function request(path,auth,options={}){const r=await fetch(path,{...options,headers:{Authorization:auth},cache:"no-store",signal:AbortSignal.timeout(7000)});if(!r.ok)throw Error(r.status===401?"auth":r.status===409?"busy":r.status===400?"invalid":"error");return r;}
const pause=ms=>new Promise(r=>setTimeout(r,ms));
el("scan").onclick=async()=>{if(running)return;const auth=credentials();if(!auth)return;lock(true);try{await request("/api/wifi/scan",auth,{method:"POST"});status("scanning");for(let i=0;i<25;i++){await pause(1000);const d=await (await request("/api/wifi/scan",auth)).json();if(d.state===2){networks=d.networks;renderNetworks();status(networks.length?"choose":"none");return;}if(d.state===3)throw Error("scanError");}throw Error("error");}catch(e){status(words[language][e.message]?e.message:"error");}finally{lock(false);}};
el("f").onsubmit=async e=>{e.preventDefault();if(running)return;const auth=credentials();if(!auth)return;lock(true);try{
await request("/api/wifi/setup",auth,{method:"POST",body:new URLSearchParams({ssid:el("s").value,password:el("p").value})});
el("p").value="";status("testing");
for(const deadline=Date.now()+50000;Date.now()<deadline;){await pause(1000);let d;try{d=await (await request("/api/wifi/setup",auth)).json();}catch(e){if(e.message==="auth")throw e;continue;}if(d.result===2){status("saved",d.ip);el("a").value="";return;}if(d.result===3||d.result===4){status("failed");return;}}throw Error("error");
}catch(e){status(words[language][e.message]?e.message:"error");}finally{lock(false);}};
translate();refreshLive();setInterval(refreshLive,2000);
</script></body></html>)HTML";
}

bool wifiNetworkTryLock(){return !networkLock.test_and_set();}
void wifiNetworkUnlock(){networkLock.clear();}
bool wifiNetworkBusy(){return busy.load();}
void wifiManagerBegin(){
  snprintf(hostName,sizeof(hostName),"gagguino-%012llx",(unsigned long long)(ESP.getEfuseMac()&0xffffffffffffULL));
  Serial.println("WiFi: initializing station driver");
  if(!WiFi.mode(WIFI_STA)){
    Serial.println("WiFi: station initialization failed");
    return;
  }
  WiFi.setAutoReconnect(false);
  Serial.println("WiFi: station driver ready");
  scanMutex=xSemaphoreCreateMutex();
  commands=xQueueCreate(1,sizeof(Credentials));
  if(!commands || !scanMutex || xTaskCreatePinnedToCore(networkWorker,"gagguino-wifi",6144,nullptr,1,nullptr,0)!=pdPASS){
    if(commands){vQueueDelete(commands);commands=nullptr;}
    if(scanMutex){vSemaphoreDelete(scanMutex);scanMutex=nullptr;}
    Serial.println("WiFi: worker unavailable; local control remains available");
    return;
  }
  workerReady.store(true);
}
void wifiManagerRegisterPortal(AsyncWebServer& server){
  server.on("/api/wifi/status",HTTP_GET,[](AsyncWebServerRequest* r){
    bool connected=WiFi.status()==WL_CONNECTED;
    String json=String("{\"connected\":")+(connected?"true":"false")+
      ",\"ssid\":"+jsonString(connected?WiFi.SSID():String(""))+
      ",\"ip\":"+jsonString(connected?WiFi.localIP().toString():String(""))+
      ",\"rssi\":"+String(connected?WiFi.RSSI():0)+
      ",\"ap\":"+(apActive.load()?"true":"false")+
      ",\"busy\":"+(busy.load()?"true":"false")+
      ",\"result\":"+String(result.load())+
      ",\"hostname\":"+jsonString(String(hostName)+".local")+
      ",\"mdns\":"+(mdnsReady.load()?"true":"false")+"}";
    auto* response=r->beginResponse(200,"application/json",json);response->addHeader("Cache-Control","no-store");r->send(response);
  });
  server.on("/wifi-setup",HTTP_GET,[](AsyncWebServerRequest* r){
    if(!apActive.load() || r->client()->localIP()!=WiFi.softAPIP()){r->send(404);return;}
    r->send_P(200,"text/html",portal);
  });
  server.on("/api/wifi/scan",HTTP_POST,[](AsyncWebServerRequest* r){
    if(!authorized(r)){r->send(401);return;}
    if(!workerReady.load()){r->send(503);return;}
    WifiNetworkGuard guard;
    if(!guard.locked || !wifiUserOperationsAllowed()){r->send(409);return;}
    bool expected=false;
    if(!busy.compare_exchange_strong(expected,true)){r->send(409);return;}
    scanState.store(1);r->send(202);
  });
  server.on("/api/wifi/scan",HTTP_GET,[](AsyncWebServerRequest* r){
    if(!authorized(r)){r->send(401);return;}
    if(!scanMutex || xSemaphoreTake(scanMutex,0)!=pdTRUE){r->send(503);return;}
    unsigned state=scanState.load();
    String json=String("{\"state\":")+state+",\"networks\":"+(state==2?scanJson:String("[]"))+"}";
    xSemaphoreGive(scanMutex);
    auto* response=r->beginResponse(200,"application/json",json);response->addHeader("Cache-Control","no-store");r->send(response);
  });
  server.on("/api/wifi/setup",HTTP_GET,[](AsyncWebServerRequest* r){
    if(!authorized(r)){r->send(401,"text/plain","Invalid OTA password or interface");return;}
    String json=String("{\"result\":")+result.load()+",\"ip\":\""+WiFi.localIP().toString()+"\"}";
    auto* response=r->beginResponse(200,"application/json",json);response->addHeader("Cache-Control","no-store");r->send(response);
  });
  server.on("/api/wifi/setup",HTTP_POST,[](AsyncWebServerRequest* r){
    if(!authorized(r)){r->send(401,"text/plain","Invalid OTA password or interface");return;}
    if(!workerReady.load()){r->send(503);return;}
    if(!r->hasParam("ssid",true)||!r->hasParam("password",true)){r->send(400,"text/plain","Missing settings");return;}
    String s=r->getParam("ssid",true)->value(),p=r->getParam("password",true)->value();
    Credentials c{};
    if(s.length()>32||p.length()>64){r->send(400,"text/plain","Invalid length");return;}
    s.toCharArray(c.ssid,sizeof(c.ssid));p.toCharArray(c.password,sizeof(c.password));
    if(!valid(c)){r->send(400,"text/plain","Invalid settings");return;}
    WifiNetworkGuard guard;
    if(!guard.locked || !wifiUserOperationsAllowed()){r->send(409,"text/plain","OTA or network busy");return;}
    bool expected=false;
    if(!busy.compare_exchange_strong(expected,true)){r->send(409,"text/plain","Connection test active");return;}
    result.store(1);
    if(xQueueSend(commands,&c,0)!=pdTRUE){busy.store(false);result.store(3);r->send(503,"text/plain","Worker busy");return;}
    r->send(202,"text/plain","Queued");
  });
}
