void recordBrewDiag(uint32_t value);
#include "FlowButtonState.h"

// Original button timing: immediate press, release after more than 50 ms.
// Handle the button in loop(), not from timer interrupts.
FlowButtonState flowButtonState(50);

void checkMachineButtonStatus() {
  const bool rawPressed = digitalRead(BUTTON_PIN) == LOW;
  const uint32_t now=millis();
  static int lastRaw=-1;
  static uint32_t edges=0, highSince=0, maxHigh=0, lastLow=0, windowStart=0;
  static bool haveLow=false;
  if(lastRaw!=(int)rawPressed){
    if(lastRaw!=-1) ++edges;
    if(rawPressed && lastRaw==0){
      const uint32_t high=now-highSince;
      if(high>maxHigh)maxHigh=high;
    }
    if(!rawPressed)highSince=now;
    lastRaw=rawPressed;
  }
  if(rawPressed){lastLow=now;haveLow=true;}
  flowButtonIsPressed = flowButtonState.update(rawPressed, now);
  const bool transition=flowButtonIsPressed != stopWatch.getIsFlow();
  if(transition){
    recordBrewDiag((3u<<24)|uint32_t(flowButtonIsPressed));
    const uint32_t age=haveLow?now-lastLow:0;
    recordBrewDiag((11u<<24)|(age>0xffffffu?0xffffffu:age));
  }
  // Record one summary per five seconds, or on a flow transition; no idle spam.
  if(transition || uint32_t(now-windowStart)>=5000){
    if(edges || transition){
      recordBrewDiag((9u<<24)|(edges>0xffffffu?0xffffffu:edges));
      recordBrewDiag((10u<<24)|(maxHigh>0xffffffu?0xffffffu:maxHigh));
    }
    edges=0;maxHigh=0;windowStart=now;
  }
  const uint32_t transitionStarted=micros();
  if (flowButtonIsPressed) {
    if (!stopWatch.getIsFlow()) {
      // A new shot must not reuse accumulated PID state from a previous shot.
      pumpPid.resetState();
      setBooleans(true, true);
      pumpPid.setSetPoint(settings[PREINFUSE_PRESSURE].value);
      runTimedStopWatch();
    }
  } else {
    if (stopWatch.getIsFlow()) {
      // Clear stale integral/derivative terms before the next shot.
      pumpPid.resetState();
      setBooleans(false, true);
      isManual=false;
      runTimedStopWatch();
    }
  }
  if(transition){
    const uint32_t elapsed=micros()-transitionStarted;
    recordBrewDiag((22u<<24)|(elapsed>0xffffffu?0xffffffu:elapsed));
  }
}

void setBooleans(boolean isFlow, boolean flowJustPressed) {
  stopWatch.setIsFlow(isFlow);
  myNex.writeNum("isFlow", isFlow);
  stopWatch.setFlowJustPressed(flowJustPressed);
  myNex.writeNum("flowJustPressed", flowJustPressed);
}
