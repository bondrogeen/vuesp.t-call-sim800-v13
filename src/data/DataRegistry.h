#ifndef VUESP_DATA_REGISTRY_H
#define VUESP_DATA_REGISTRY_H

#include <stddef.h>
#include <stdint.h>

#include "../runner/runnerTypes.h"
#include "./DataField.h"

// Runtime side of the exposed structs: fixed storage, no heap. Modules call
// add() during setup and the VM reads/writes fields by path ("$device.message").
class DataRegistry {
 public:
  static const uint8_t kMaxStructs = 4;

  void clear();
  bool add(const char* name, void* base, const DataField* fields, uint8_t count);
  bool access(const char* id, DataKind kind, DataValue& value, bool write);

  uint8_t count() const { return _count; }

 private:
  struct Entry {
    const char* name;
    void* base;
    const DataField* fields;
    uint8_t count;
  };

  Entry _entries[kMaxStructs];
  uint8_t _count;
  char _hex[65];

  const Entry* find(const char* name, size_t len) const;
  static const DataField* findField(const Entry& entry, const char* name, size_t len);
  static uint8_t textLength(const uint8_t* text, uint8_t max);
  bool readField(const Entry& entry, const DataField& field, DataValue& value);
  bool writeField(const Entry& entry, const DataField& field, DataKind kind,
                  const DataValue& value);
};


#endif
