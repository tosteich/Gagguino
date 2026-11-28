#pragma once
#include <Arduino.h>
void haBegin();
void haPublishSnapshot(float temp, float pressure, float targetTemp, float targetPressure,
                       int heater, int pump, uint32_t shotMs, bool flow, bool steam, bool brew);
