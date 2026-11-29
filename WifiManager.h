#pragma once
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
// Network worker owns station connection attempts and credential storage.
void wifiManagerBegin();
void wifiManagerRegisterPortal(AsyncWebServer& server);
