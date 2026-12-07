#ifndef VUESP_BYTECODE_SERVICE_H
#define VUESP_BYTECODE_SERVICE_H

#include "../../generated/scriptManifest.h"

#ifdef ARDUINO
#include <Arduino.h>
#else
#include "../../tests/arduino_stub.h"
#endif

#include <stdint.h>

#include "../../const/protocol.h"
#include "../../data/DataRegistry.h"
#include "./BytecodePack.h"
#include "./BytecodeVM.h"

static_assert(VBC_CACHE_SLOTS >= 1 && VBC_CACHE_SLOTS <= 15,
              "VBC_CACHE_SLOTS must be between 1 and 15");
static_assert(VBC_MAX_CODE_BYTES >= 64 && VBC_MAX_CODE_BYTES <= 1024,
              "VBC_MAX_CODE_BYTES must be between 64 and 1024");
static_assert((uint32_t)VBC_CACHE_SLOTS * VBC_MAX_CODE_BYTES <= 12 * 1024,
              "script code cache must not exceed 12 KiB");

class BytecodeService {
 public:
  void begin();
  void loop(uint32_t now);
  vuesp::bytecode::BytecodeVM& vm() { return _vm; }

  bool saveScript(const char* name, const uint8_t* data, uint16_t len);
  uint8_t saveScriptFromFile(const char* name, const char* path, bool runAfter);
  bool removeScript(const char* name);
  bool runScript(const char* name);
  bool stopScript(const char* name);
  void stopAll();
  bool emitEvent(const char* name, uint8_t count, const int32_t* params);
  uint8_t scriptCount() const;
  uint8_t savedCount() const;
  uint8_t scriptState(const char* name) const;
  uint8_t scriptStateByIndex(uint8_t index) const;
  bool scriptName(uint8_t id, char name[vuesp::bytecode::kPackNameLen + 1]) const;
  uint8_t packErrorCode() const;
  uint8_t lastErrorCode() const;
  uint16_t lastErrorPc() const;

  bool addData(const char* name, void* base, const DataField* fields, uint8_t count);
  void clearData();

  String capabilitiesJson() const;
  String listJson() const;

 private:
  static constexpr uint8_t kCacheSlots = VBC_CACHE_SLOTS;
  static constexpr uint16_t kTocBufferSize =
      vuesp::bytecode::kPackHeaderSize +
      (uint16_t)vuesp::bytecode::kPackMaxEntries *
          vuesp::bytecode::kPackEntrySize;

  struct Slot {
    bool used;
    uint8_t id;
    uint16_t len;
    uint8_t data[vuesp::bytecode::kMaxCodeBytes];
  };

  struct ScriptRef {
    bool used;
    uint8_t id;
    uint8_t name[vuesp::bytecode::kPackNameLen];
  };

  vuesp::bytecode::BytecodeVM _vm;
  DataRegistry _data;
  Slot _slots[kCacheSlots];
  ScriptRef _refs[vuesp::bytecode::kPackMaxEntries];

  uint8_t _toc[kTocBufferSize];
  uint16_t _tocLen;
  vuesp::bytecode::PackView _packView;
  uint8_t _packCount;
  bool _packValid;
  vuesp::bytecode::PackError _packError;

  bool loadToc();
  bool savePack(const uint8_t name[vuesp::bytecode::kPackNameLen],
                const uint8_t* data, uint16_t len);
  bool removePackEntry(uint16_t index, uint8_t removedId);
  bool readBlob(uint16_t index, uint8_t* buffer, uint16_t maxLen, uint16_t& len,
                vuesp::bytecode::VmError& error);
  bool resolveScript(const char* name, uint8_t& id, const uint8_t*& data,
                     uint16_t& size, vuesp::bytecode::VmError& error);
  static bool resolveThunk(void* userData, const char* name, uint8_t& id,
                           const uint8_t*& data, uint16_t& size,
                           vuesp::bytecode::VmError& error);
  static bool dataThunk(const char* id, DataKind kind, DataValue& value, bool write,
                        void* userData);

  void rebuildRefs();
  int8_t findSlot(uint8_t id) const;
  int8_t findFreeSlot() const;
  int8_t loadEntryToSlot(uint16_t index, uint8_t id,
                         vuesp::bytecode::VmError& error);
  int8_t findRef(const char* name) const;
  int8_t findRefByKey(const uint8_t name[vuesp::bytecode::kPackNameLen]) const;
  int8_t findRefById(uint8_t id) const;
};

extern BytecodeService bytecodeService;


#endif
