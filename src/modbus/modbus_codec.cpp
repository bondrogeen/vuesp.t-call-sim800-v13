#include "./modbus_codec.h"

#include <string.h>

#include "./modbus.h"

uint8_t mbCodecRegisters(uint8_t type, uint8_t registers) {
  uint8_t minimum = 1;
  if (type == MODBUS_TYPE_U32 || type == MODBUS_TYPE_S32 || type == MODBUS_TYPE_FLOAT32) minimum = 2;
  if (type == MODBUS_TYPE_U64 || type == MODBUS_TYPE_S64 || type == MODBUS_TYPE_FLOAT64) minimum = 4;

  uint8_t count = registers ? registers : minimum;
  if (count < minimum) count = minimum;
  if (count > MODBUS_ENCODE_MAX_REGS) count = MODBUS_ENCODE_MAX_REGS;
  return count;
}

void mbEncode(uint8_t type, uint8_t registers, double value, const char* text, uint8_t flags, uint8_t* out) {
  const uint8_t count = mbCodecRegisters(type, registers);
  const bool wordLittle = (flags & MODBUS_FLAG_WORD_LITTLE) != 0;

  uint16_t regs[MODBUS_ENCODE_MAX_REGS] = {0};

  switch (type) {
    case MODBUS_TYPE_FLOAT32: {
      union {
        float f;
        uint32_t u;
      } data;
      data.f = (float)value;
      regs[0] = (uint16_t)(data.u >> 16);
      regs[1] = (uint16_t)(data.u & 0xFFFF);
      break;
    }
    case MODBUS_TYPE_U32:
    case MODBUS_TYPE_S32: {
      const uint32_t v = (uint32_t)value;
      regs[0] = (uint16_t)(v >> 16);
      regs[1] = (uint16_t)(v & 0xFFFF);
      break;
    }
    case MODBUS_TYPE_FLOAT64: {
      union {
        double d;
        uint64_t u;
      } data;
      data.d = value;
      regs[0] = (uint16_t)(data.u >> 48);
      regs[1] = (uint16_t)(data.u >> 32);
      regs[2] = (uint16_t)(data.u >> 16);
      regs[3] = (uint16_t)(data.u);
      break;
    }
    case MODBUS_TYPE_U64:
    case MODBUS_TYPE_S64: {
      const uint64_t v = (uint64_t)value;
      regs[0] = (uint16_t)(v >> 48);
      regs[1] = (uint16_t)(v >> 32);
      regs[2] = (uint16_t)(v >> 16);
      regs[3] = (uint16_t)(v);
      break;
    }
    case MODBUS_TYPE_STRING: {
      const size_t len = text ? strlen(text) : 0;
      for (uint8_t i = 0; i < count; i++) {
        const uint8_t hi = i * 2 < len ? (uint8_t)text[i * 2] : 0;
        const uint8_t lo = i * 2 + 1 < len ? (uint8_t)text[i * 2 + 1] : 0;
        regs[i] = (uint16_t)((hi << 8) | lo);
      }
      break;
    }
    default:
      regs[0] = (uint16_t)(int32_t)value;
      break;
  }

  for (uint8_t i = 0; i < count; i++) {
    const uint8_t index = wordLittle && count == 2 ? (uint8_t)(1 - i) : i;
    out[i * 2] = (uint8_t)(regs[index] >> 8);
    out[i * 2 + 1] = (uint8_t)(regs[index] & 0xFF);
  }
}

static uint16_t mbReadBytes(const uint8_t* data, bool byteLittle) {
  uint16_t value = (uint16_t)((data[0] << 8) | data[1]);
  if (byteLittle) value = (uint16_t)((value >> 8) | (value << 8));
  return value;
}

double mbDecode(uint8_t type, const uint8_t* data, uint8_t registers, uint8_t flags, char* text, size_t textSize) {
  const bool byteLittle = (flags & MODBUS_FLAG_BYTE_LITTLE) != 0;
  const bool wordLittle = (flags & MODBUS_FLAG_WORD_LITTLE) != 0;
  const uint8_t count = mbCodecRegisters(type, registers);

  uint16_t regs[MODBUS_ENCODE_MAX_REGS] = {0};
  for (uint8_t i = 0; i < count && i < MODBUS_ENCODE_MAX_REGS; i++) {
    regs[i] = mbReadBytes(data + i * 2, byteLittle);
  }

  if (wordLittle) {
    if (count == 2) {
      const uint16_t swap = regs[0];
      regs[0] = regs[1];
      regs[1] = swap;
    } else if (count == 4) {
      for (uint8_t i = 0; i < 2; i++) {
        const uint16_t swap = regs[i];
        regs[i] = regs[3 - i];
        regs[3 - i] = swap;
      }
    }
  }

  double raw = 0;

  switch (type) {
    case MODBUS_TYPE_S16:
      raw = (int16_t)regs[0];
      break;
    case MODBUS_TYPE_U32:
      raw = (double)(((uint32_t)regs[0] << 16) | regs[1]);
      break;
    case MODBUS_TYPE_S32:
      raw = (double)(int32_t)(((uint32_t)regs[0] << 16) | regs[1]);
      break;
    case MODBUS_TYPE_FLOAT32: {
      union {
        float f;
        uint32_t u;
      } value;
      value.u = ((uint32_t)regs[0] << 16) | regs[1];
      raw = value.f;
      break;
    }
    case MODBUS_TYPE_U64:
      raw = (double)(((uint64_t)regs[0] << 48) | ((uint64_t)regs[1] << 32) | ((uint64_t)regs[2] << 16) | regs[3]);
      break;
    case MODBUS_TYPE_S64:
      raw = (double)(int64_t)(((uint64_t)regs[0] << 48) | ((uint64_t)regs[1] << 32) | ((uint64_t)regs[2] << 16) | regs[3]);
      break;
    case MODBUS_TYPE_FLOAT64: {
      union {
        double d;
        uint64_t u;
      } value;
      value.u = ((uint64_t)regs[0] << 48) | ((uint64_t)regs[1] << 32) | ((uint64_t)regs[2] << 16) | regs[3];
      raw = value.d;
      break;
    }
    case MODBUS_TYPE_STRING: {
      if (text && textSize > 0) {
        size_t out = 0;
        for (uint8_t i = 0; i < count && out + 1 < textSize; i++) {
          const uint8_t hi = (uint8_t)(regs[i] >> 8);
          const uint8_t lo = (uint8_t)(regs[i] & 0xFF);
          if (hi) text[out++] = (char)hi;
          if (lo && out + 1 < textSize) text[out++] = (char)lo;
        }
        text[out] = '\0';
      }
      return 0;
    }
    case MODBUS_TYPE_BCD: {
      const uint16_t v = regs[0];
      raw = ((v >> 12) & 0xF) * 1000 + ((v >> 8) & 0xF) * 100 + ((v >> 4) & 0xF) * 10 + (v & 0xF);
      break;
    }
    default:
      raw = regs[0];
      break;
  }

  return raw;
}
