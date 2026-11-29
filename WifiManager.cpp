#include "WifiManager.h"
#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace {
String ssid, password;
void networkWorker(void*) {
  // Do not let the SDK write credentials implicitly on every attempt.
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);
  if (ssid.isEmpty()) {
    Serial.println("WiFi: no saved network; local control remains available");
    vTaskDelete(nullptr);
    return;
  }
  bool wasConnected=false;
  bool attempted=false;
  uint32_t lastAttempt=0;
  for (;;) {
    const bool connected=WiFi.status()==WL_CONNECTED;
    const uint32_t now=millis();
    if(connected && !wasConnected) {
      Serial.print("WiFi: connected, IP=");
      Serial.println(WiFi.localIP());
      configTime(0,0,"pool.ntp.org","time.google.com");
    }
    if(!connected && wasConnected) {
      Serial.println("WiFi: disconnected");
      lastAttempt=now;
    }
    if(!connected && (!attempted || uint32_t(now-lastAttempt)>=30000)) {
      attempted=true;
      lastAttempt=now;
      WiFi.begin(ssid.c_str(),password.c_str());
      Serial.println("WiFi: connection attempt");
    }
    wasConnected=connected;
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}
}

void wifiManagerBegin() {
  // Explicit credentials in our own NVS namespace, independent of PID/MQTT.
  Preferences prefs;
  if(prefs.begin("gagguino-wifi",true)) {
    ssid=prefs.getString("ssid","");
    password=prefs.getString("password","");
    prefs.end();
  }
  // First-stage migration: reuse credentials already stored by the ESP32 Wi-Fi
  // driver if present. Do not rely on implicit flash writes for future attempts.
  if(ssid.isEmpty()) {
    WiFi.mode(WIFI_STA);
    ssid=WiFi.SSID();
    password=WiFi.psk();
    if(!ssid.isEmpty() && ssid.length()<=32 && password.length()<=64) {
      if(prefs.begin("gagguino-wifi",false)) {
        // SSID is the presence marker; write it last.
        if(prefs.putString("password",password)>0 || password.isEmpty())
          prefs.putString("ssid",ssid);
        prefs.end();
      }
    } else {
      ssid="";password="";
    }
  }
  if(xTaskCreatePinnedToCore(networkWorker,"gagguino-wifi",6144,nullptr,1,nullptr,0)!=pdPASS)
    Serial.println("WiFi: worker creation failed; local control remains available");
}
