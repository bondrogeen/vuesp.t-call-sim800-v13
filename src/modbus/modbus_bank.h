#ifndef MODBUS_BANK_H
#define MODBUS_BANK_H

#include <stdint.h>

// Universal register bank. Raw 16-bit cells shared by slave and master.
bool mbBankRead(uint16_t address, uint16_t count, uint16_t* out);
bool mbBankWrite(uint16_t address, uint16_t count, const uint16_t* in);
bool mbBankWritable(uint16_t address);
void mbBankSetWritable(uint16_t start, uint16_t count, bool enabled);
void mbBankClearWritable();
bool mbBankRange(uint16_t address, uint16_t count, uint16_t& offset);

#endif
