#ifndef MODBUS_MASTER_H
#define MODBUS_MASTER_H

#include <stddef.h>
#include <stdint.h>

#include "../const/protocol.h"

void setupMaster();
void resetMaster();
void loopMaster(uint32_t now);
bool masterQueueWrite(uint8_t pointIndex, double value, const char* text);
bool masterBusy();
void masterAbort();

// Bank helpers used by the script layer and the web UI.
int8_t masterFindPointByAddress(uint16_t address);
uint8_t masterPointQualityAt(uint16_t address);
bool masterSetWritable(uint16_t start, uint16_t count, bool enabled);

#endif
