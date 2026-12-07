#ifndef SERIAL_H
#define SERIAL_H

#include "../const/features.h"
#include "../const/protocol.h"

void setupSerial();
void loopSerial(uint32_t now);
void onWsEventSerial(void* arg, uint8_t* data, size_t len, uint32_t clientId, uint8_t task);

extern SerialPort serialPort;

#endif
