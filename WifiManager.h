#pragma once
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
// Network worker owns station connection attempts and credential storage.
void wifiManagerBegin();
void wifiManagerRegisterPortal(AsyncWebServer& server);

// Short nonblocking reservation guard shared with OTA request handlers.
bool wifiNetworkTryLock();
void wifiNetworkUnlock();
bool wifiNetworkBusy();
struct WifiNetworkGuard {
  const bool locked=wifiNetworkTryLock();
  ~WifiNetworkGuard(){if(locked)wifiNetworkUnlock();}
  WifiNetworkGuard()=default;
  WifiNetworkGuard(const WifiNetworkGuard&)=delete;
};
// Implemented in the sketch, where the actual OTA mode is owned.
bool wifiUserOperationsAllowed();
