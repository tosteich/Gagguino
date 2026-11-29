void recordBrewDiag(uint32_t value);
#include "FlowButtonState.h"

// Original button timing: immediate press, release after more than 50 ms.
// Handle the button in loop(), not from timer interrupts.
FlowButtonState flowButtonState(50);

void checkMachineButtonStatus() {
  const bool rawPressed = digitalRead(BUTTON_PIN) == LOW;
  const uint32_t now=millis();
  static int lastRaw=-1;
  if(lastRaw!=(int)rawPressed){lastRaw=rawPressed;recordBrewDiag((2u<<24)|uint32_t(!rawPressed));}
  flowButtonIsPressed = flowButtonState.update(rawPressed, now);
  if(flowButtonIsPressed != stopWatch.getIsFlow())
    recordBrewDiag((3u<<24)|uint32_t(flowButtonIsPressed));
  if (flowButtonIsPressed) {
    if (!stopWatch.getIsFlow()) {
      // A new shot must not reuse accumulated PID state from a previous shot.
      pumpPid.resetState();
      setBooleans(true, true);
      pumpPid.setSetPoint(settings[PREINFUSE_PRESSURE].value);
      stopWatch.run(ws, myNex);
    }
  } else {
    if (stopWatch.getIsFlow()) {
      // Clear stale integral/derivative terms before the next shot.
      pumpPid.resetState();
      setBooleans(false, true);
      isManual=false;
      stopWatch.run(ws, myNex);
    }
  }
}

void setBooleans(boolean isFlow, boolean flowJustPressed) {
  stopWatch.setIsFlow(isFlow);
  myNex.writeNum("isFlow", isFlow);
  stopWatch.setFlowJustPressed(flowJustPressed);
  myNex.writeNum("flowJustPressed", flowJustPressed);
}
