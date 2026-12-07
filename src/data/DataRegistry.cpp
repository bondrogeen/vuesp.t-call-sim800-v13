#include "./DataRegistry.h"

#include <string.h>

void DataRegistry::clear() {
  memset(_entries, 0, sizeof(_entries));
  memset(_hex, 0, sizeof(_hex));
  _count = 0;
}

bool DataRegistry::add(const char* name, void* base, const DataField* fields,
                       uint8_t count) {
  if (!name || !*name || !base || !fields || count == 0) return false;

  Entry* entry = nullptr;
  const size_t nameLen = strlen(name);
  for (uint8_t i = 0; i < _count; i++) {
    if (!_entries[i].name) continue;
    if (strlen(_entries[i].name) == nameLen &&
        strncmp(_entries[i].name, name, nameLen) == 0) {
      entry = &_entries[i];
      break;
    }
  }

  if (!entry) {
    if (_count >= kMaxStructs) return false;
    entry = &_entries[_count];
    _count++;
  }

  entry->name = name;
  entry->base = base;
  entry->fields = fields;
  entry->count = count;
  return true;
}

bool DataRegistry::access(const char* id, DataKind kind, DataValue& value,
                          bool isWrite) {
  if (!id) return false;
  if (*id == '$') id++;

  const char* dot = strchr(id, '.');
  if (!dot || dot == id || dot[1] == '\0') return false;

  const Entry* entry = find(id, (size_t)(dot - id));
  if (!entry) return false;

  const char* fieldName = dot + 1;
  const DataField* field = findField(*entry, fieldName, strlen(fieldName));
  if (!field) return false;

  return isWrite ? writeField(*entry, *field, kind, value)
                 : readField(*entry, *field, value);
}

const DataRegistry::Entry* DataRegistry::find(const char* name,
                                              size_t len) const {
  if (!name || len == 0) return nullptr;
  for (uint8_t i = 0; i < _count; i++) {
    const Entry& entry = _entries[i];
    if (!entry.name) continue;
    if (strlen(entry.name) != len) continue;
    if (strncmp(entry.name, name, len) == 0) return &entry;
  }
  return nullptr;
}

const DataField* DataRegistry::findField(const Entry& entry, const char* name,
                                         size_t len) {
  if (!entry.fields || !name || len == 0) return nullptr;
  for (uint8_t i = 0; i < entry.count; i++) {
    const DataField& field = entry.fields[i];
    if (!field.name) continue;
    if (strlen(field.name) != len) continue;
    if (strncmp(field.name, name, len) == 0) return &field;
  }
  return nullptr;
}

uint8_t DataRegistry::textLength(const uint8_t* text, uint8_t max) {
  if (!text) return 0;
  uint8_t len = 0;
  while (len < max && text[len] != 0) len++;
  return len;
}

bool DataRegistry::readField(const Entry& entry, const DataField& field,
                             DataValue& value) {
  const uint8_t* p = (const uint8_t*)entry.base + field.offset;

  switch (field.kind) {
    case DATA_KIND_UINT:
      switch (field.size) {
        case 1: {
          uint8_t v = 0;
          memcpy(&v, p, 1);
          value.uintVal = v;
          return true;
        }
        case 2: {
          uint16_t v = 0;
          memcpy(&v, p, 2);
          value.uintVal = v;
          return true;
        }
        case 4: {
          uint32_t v = 0;
          memcpy(&v, p, 4);
          value.uintVal = v;
          return true;
        }
        case 8: {
          uint64_t v = 0;
          memcpy(&v, p, 8);
          value.uintVal = (uint32_t)v;
          return true;
        }
        default:
          return false;
      }
    case DATA_KIND_INT:
      switch (field.size) {
        case 1: {
          int8_t v = 0;
          memcpy(&v, p, 1);
          value.intVal = v;
          return true;
        }
        case 2: {
          int16_t v = 0;
          memcpy(&v, p, 2);
          value.intVal = v;
          return true;
        }
        case 4: {
          int32_t v = 0;
          memcpy(&v, p, 4);
          value.intVal = v;
          return true;
        }
        case 8: {
          int64_t v = 0;
          memcpy(&v, p, 8);
          value.intVal = (int32_t)v;
          return true;
        }
        default:
          return false;
      }
    case DATA_KIND_FLOAT:
      if (field.size == 4) {
        float v = 0;
        memcpy(&v, p, 4);
        value.floatVal = v;
        return true;
      }
      if (field.size == 8) {
        double v = 0;
        memcpy(&v, p, 8);
        value.floatVal = (float)v;
        return true;
      }
      return false;
    case DATA_KIND_STRING:
      value.stringVal.data = (uint8_t*)p;
      value.stringVal.len = textLength(p, field.size);
      return true;
    case DATA_KIND_BYTES: {
      uint8_t count = field.size;
      if (count > 32) count = 32;
      static const char kHex[] = "0123456789abcdef";
      for (uint8_t i = 0; i < count; i++) {
        _hex[i * 2] = kHex[(p[i] >> 4) & 0x0f];
        _hex[i * 2 + 1] = kHex[p[i] & 0x0f];
      }
      _hex[count * 2] = '\0';
      value.stringVal.data = (uint8_t*)_hex;
      value.stringVal.len = (uint8_t)(count * 2);
      return true;
    }
    default:
      return false;
  }
}

bool DataRegistry::writeField(const Entry& entry, const DataField& field,
                              DataKind kind, const DataValue& value) {
  if (field.access != DATA_RW) return false;

  uint8_t* p = (uint8_t*)entry.base + field.offset;

  if (field.kind == DATA_KIND_STRING) {
    if (kind != KIND_STRING || !value.stringVal.data) return false;
    if (field.size == 0) return false;
    uint8_t len = value.stringVal.len;
    if (len >= field.size) len = (uint8_t)(field.size - 1);
    memcpy(p, value.stringVal.data, len);
    p[len] = '\0';
    return true;
  }

  if (field.kind == DATA_KIND_BYTES) return false;

  int64_t number = 0;
  switch (kind) {
    case KIND_UINT:
      number = (int64_t)value.uintVal;
      break;
    case KIND_INT:
      number = value.intVal;
      break;
    case KIND_FLOAT:
      number = (int64_t)value.floatVal;
      break;
    default:
      return false;
  }

  if (field.kind == DATA_KIND_FLOAT) {
    if (field.size == 4) {
      const float v = (kind == KIND_FLOAT) ? value.floatVal : (float)number;
      memcpy(p, &v, 4);
      return true;
    }
    if (field.size == 8) {
      const double v = (kind == KIND_FLOAT) ? (double)value.floatVal : (double)number;
      memcpy(p, &v, 8);
      return true;
    }
    return false;
  }

  if (field.kind == DATA_KIND_UINT) {
    uint64_t max = 0;
    if (field.size >= 4) {
      max = 0xffffffffULL;
    } else {
      max = (1ULL << (field.size * 8)) - 1ULL;
    }
    if (number < 0) number = 0;
    if ((uint64_t)number > max) number = (int64_t)max;

    switch (field.size) {
      case 1: {
        const uint8_t v = (uint8_t)number;
        memcpy(p, &v, 1);
        return true;
      }
      case 2: {
        const uint16_t v = (uint16_t)number;
        memcpy(p, &v, 2);
        return true;
      }
      case 4: {
        const uint32_t v = (uint32_t)number;
        memcpy(p, &v, 4);
        return true;
      }
      case 8: {
        const uint64_t v = (uint64_t)number;
        memcpy(p, &v, 8);
        return true;
      }
      default:
        return false;
    }
  }

  if (field.kind == DATA_KIND_INT) {
    int64_t min = 0;
    int64_t max = 0;
    if (field.size >= 4) {
      min = -2147483647LL - 1LL;
      max = 2147483647LL;
    } else {
      min = -(1LL << (field.size * 8 - 1));
      max = (1LL << (field.size * 8 - 1)) - 1LL;
    }
    if (number < min) number = min;
    if (number > max) number = max;

    switch (field.size) {
      case 1: {
        const int8_t v = (int8_t)number;
        memcpy(p, &v, 1);
        return true;
      }
      case 2: {
        const int16_t v = (int16_t)number;
        memcpy(p, &v, 2);
        return true;
      }
      case 4: {
        const int32_t v = (int32_t)number;
        memcpy(p, &v, 4);
        return true;
      }
      case 8: {
        const int64_t v = (int64_t)number;
        memcpy(p, &v, 8);
        return true;
      }
      default:
        return false;
    }
  }

  return false;
}
