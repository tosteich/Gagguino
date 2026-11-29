#pragma once
#include <LittleFS.h>
#include <freertos/semphr.h>
#include <MD5Builder.h>

inline const char* webAssetPath(const String& key) {
  if(key=="html") return "/index.html";
  if(key=="css") return "/css/style.css";
  if(key=="js") return "/js/app.js";
  return nullptr;
}
inline void recoverWebAssets() {
  for(const char* key: {"html","css","js"}) {
    const char* path=webAssetPath(key);
    String backup=String(path)+".bak";
    if(!LittleFS.exists(path)&&LittleFS.exists(backup)) LittleFS.rename(backup,path);
  }
  LittleFS.remove("/asset-upload.tmp");
}
#ifdef GAGGUINO_OTA_MAINTENANCE
struct AssetFsGuard {
  SemaphoreHandle_t mutex;
  bool locked;
  explicit AssetFsGuard(SemaphoreHandle_t m):mutex(m),locked(m&&xSemaphoreTake(m,0)==pdTRUE){}
  ~AssetFsGuard(){if(locked)xSemaphoreGive(mutex);}
};
static const void* assetOwner=nullptr;
static const char* assetTarget=nullptr;
static size_t assetSize=0, assetWritten=0;
static std::atomic<uint32_t> assetLast{0};
static std::atomic<bool> assetActive{false};
static std::atomic<unsigned> assetReceived{0}, assetExpected{0}, assetError{0};
inline void recordAssetError(unsigned code){
  assetError.store(code);
  Serial.printf("Web asset OTA: error=%u received=%u expected=%u\n",
    code,assetReceived.load(),assetExpected.load());
}
static String assetMd5;
inline void abortWebAsset(){
  LittleFS.remove("/asset-upload.tmp");
  assetOwner=nullptr;
  assetActive.store(false);
  assetTarget=nullptr;assetSize=assetWritten=0;assetMd5="";
}
inline void pollWebAsset(SemaphoreHandle_t mutex){
  if(!assetActive.load()||(uint32_t)(millis()-assetLast.load())<=30000)return;
  WebOtaGuard guard;
  if(!guard.locked||!assetTarget||(uint32_t)(millis()-assetLast.load())<=30000)return;
  AssetFsGuard fs(mutex);
  if(fs.locked){Serial.println("Web asset OTA: transfer timeout");recordAssetError(1);abortWebAsset();}
}
#endif
