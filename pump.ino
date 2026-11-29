// ESP32 Arduino Core 3.3.12: GPTimer-backed one-shot phase firing.
// 5 MHz preserves the old 80 MHz / 16 timer resolution (0.2 us/tick).
static constexpr uint32_t PUMP_TIMER_HZ = 5000000;
static constexpr uint32_t PUMP_GATE_PULSE_US = 40;

hw_timer_t* pumpTimer = nullptr;
portMUX_TYPE pumpTimerMux = portMUX_INITIALIZER_UNLOCKED;
volatile bool pumpPulsePending = false;
// Both flags are protected by pumpTimerMux in loop() and in timer/GPIO ISRs.
bool pumpPulsesEnabled = false;

// Inhibit immediately and discard any pending gate pulse. A 0% power setting
// alone still creates a late phase pulse and is NOT a shutdown mechanism.
void setPumpPulsesEnabled(bool enabled) {
  portENTER_CRITICAL(&pumpTimerMux);
  pumpPulsesEnabled = enabled;
  if (!enabled) {
    pumpPulsePending = false;
    // LOW and HIGH must use the same mux. Otherwise a timer ISR on
    // the other core can raise GPIO18 after inhibit has returned.
    digitalWrite(PUMP_DIMMER_M1_PIN, LOW);
  }
  portEXIT_CRITICAL(&pumpTimerMux);
}

void ARDUINO_ISR_ATTR onPumpTimer() {
  portENTER_CRITICAL_ISR(&pumpTimerMux);
  const bool fire = pumpPulsePending && pumpPulsesEnabled;
  pumpPulsePending = false; // One pulse at most for each zero-crossing event.
  if (fire) {
    // Keep the full 40-us HIGH/LOW sequence under the same mux as inhibit.
    // A disable request may wait for an in-flight pulse to finish, but
    // no pulse can begin AFTER the disable call has completed.
    digitalWrite(PUMP_DIMMER_M1_PIN, HIGH);
    delayMicroseconds(PUMP_GATE_PULSE_US);
    digitalWrite(PUMP_DIMMER_M1_PIN, LOW);
  }
  portEXIT_CRITICAL_ISR(&pumpTimerMux);
}

void ARDUINO_ISR_ATTR handleInterrupt() {
  // Preserve the original characteristic for values 0..100.
  int requestedPower = (int)pumpPower;
  if (requestedPower < 0) requestedPower = 0;
  if (requestedPower > 100) requestedPower = 100;
  const uint32_t delayTicks = (uint32_t)(49000 - 478.5 * requestedPower);

  portENTER_CRITICAL_ISR(&pumpTimerMux);
  if (pumpPulsesEnabled) {
    pumpPulsePending = true;
    timerWrite(pumpTimer, 0);
    // No autoreload: loss of zero-cross signal stops further gate pulses.
    timerAlarm(pumpTimer, delayTicks, false, 0);
  } else {
    pumpPulsePending = false;
  }
  portEXIT_CRITICAL_ISR(&pumpTimerMux);
}

void setupPump() {
  pinMode(PUMP_DIMMER_M2_PIN, INPUT_PULLUP);
  digitalWrite(PUMP_DIMMER_M1_PIN, LOW);
  pinMode(PUMP_DIMMER_M1_PIN, OUTPUT);
  digitalWrite(PUMP_DIMMER_M1_PIN, LOW);

  pumpTimer = timerBegin(PUMP_TIMER_HZ);
  if (!pumpTimer) {
    Serial.println("ERROR: Cannot initialize pump phase timer");
    return;
  }
  timerAttachInterrupt(pumpTimer, &onPumpTimer);
  // Do not set an alarm before the first zero-crossing.
  attachInterrupt(digitalPinToInterrupt(PUMP_DIMMER_M2_PIN), handleInterrupt, RISING);
}
