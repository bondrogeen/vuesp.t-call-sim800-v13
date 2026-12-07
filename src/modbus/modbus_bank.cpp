#include "./modbus_bank.h"

#include <string.h>

#include "./modbus.h"

#if MODBUS_BANK_COUNT > 0
static uint16_t mbBankCells[MODBUS_BANK_COUNT];
static uint8_t mbWritableMask[(MODBUS_BANK_COUNT + 7) / 8];
#else
static uint16_t mbBankCells[1];
static uint8_t mbWritableMask[1];
#endif

static bool bankOffset(uint16_t address, uint16_t& offset) {
  if (address < MODBUS_BANK_START) return false;
  const uint32_t index = (uint32_t)address - MODBUS_BANK_START;
  if (index >= MODBUS_BANK_COUNT) return false;
  offset = (uint16_t)index;
  return true;
}

bool mbBankRange(uint16_t address, uint16_t count, uint16_t& offset) {
  if (count == 0 || !bankOffset(address, offset)) return false;
  return (uint32_t)offset + count <= MODBUS_BANK_COUNT;
}

bool mbBankRead(uint16_t address, uint16_t count, uint16_t* out) {
  uint16_t offset = 0;
  if (!out || !mbBankRange(address, count, offset)) return false;
  for (uint16_t i = 0; i < count; i++) out[i] = mbBankCells[offset + i];
  return true;
}

bool mbBankWrite(uint16_t address, uint16_t count, const uint16_t* in) {
  uint16_t offset = 0;
  if (!in || !mbBankRange(address, count, offset)) return false;
  for (uint16_t i = 0; i < count; i++) mbBankCells[offset + i] = in[i];
  return true;
}

bool mbBankWritable(uint16_t address) {
  uint16_t offset = 0;
  if (!bankOffset(address, offset)) return false;
  return (mbWritableMask[offset >> 3] & (uint8_t)(1u << (offset & 7))) != 0;
}

void mbBankSetWritable(uint16_t start, uint16_t count, bool enabled) {
  uint16_t offset = 0;
  if (!mbBankRange(start, count, offset)) return;
  for (uint16_t i = 0; i < count; i++) {
    const uint16_t index = (uint16_t)(offset + i);
    const uint8_t bit = (uint8_t)(1u << (index & 7));
    if (enabled) mbWritableMask[index >> 3] |= bit;
    else mbWritableMask[index >> 3] &= (uint8_t)~bit;
  }
}

void mbBankClearWritable() {
  memset(mbWritableMask, 0, sizeof(mbWritableMask));
}
