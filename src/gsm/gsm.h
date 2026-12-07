#ifndef GSM_H
#define GSM_H

#include <Arduino.h>

#include "../const/protocol.h"

// SIM800L driver for the LilyGo T-Call V1.3.
// The modem is powered off by default and is controlled from the UI or scripts.
void setupGsm();
void loopGsm(uint32_t now);
void onWsEventGsm(void* arg, uint8_t* data, size_t len, uint32_t clientId, uint8_t task);

#endif
