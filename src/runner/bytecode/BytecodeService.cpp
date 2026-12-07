#include "./BytecodeService.h"

#include <Arduino.h>
#include <LittleFS.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "./BytecodeVerifier.h"

#include "../../const/features.h"
#include "../../generated/defaultScripts.h"

using namespace vuesp::bytecode;

namespace {

const char kPackPath[] = "/www/scripts.bc";
const uint16_t kIoChunk = 64;

const char* valueKindName(uint8_t kind) {
  switch (kind) {
    case VALUE_INT:
      return "int";
    case VALUE_UINT:
      return "uint";
    case VALUE_FLOAT:
      return "float";
    case VALUE_STRING:
      return "string";
    case VALUE_ARRAY:
      return "array";
    case VALUE_ANY:
      return "any";
    default:
      return "none";
  }
}

const Capabilities kCaps = {
    1,
    (uint16_t)kScriptLimits.maxCodeBytes,
    (uint16_t)kScriptLimits.stackSize,
    {kScriptLimits.vars[0], kScriptLimits.vars[1], kScriptLimits.vars[2],
     kScriptLimits.vars[3], kScriptLimits.vars[4], kScriptLimits.vars[5],
     kScriptLimits.vars[6], kScriptLimits.vars[7]},
    kScriptLimits.maxStringLen,
    kScriptLimits.maxArrayLen,
    kScriptLimits.instrPerTick,
    kScriptLimits.usPerTick,
    kScriptLimits.updateBudgetUs,
    kScriptFunctions,
    kScriptFunctionCount,
    kScriptEvents,
    kScriptEventCount,
};

bool readFull(File& file, uint8_t* buffer, uint16_t len) {
  uint16_t offset = 0;
  while (offset < len) {
    const size_t read = file.read(buffer + offset, len - offset);
    if (read == 0) return false;
    offset = (uint16_t)(offset + read);
  }
  return true;
}

bool writeFull(File& file, const uint8_t* data, uint16_t len) {
  uint16_t offset = 0;
  while (offset < len) {
    const size_t written = file.write(data + offset, len - offset);
    if (written == 0) return false;
    offset = (uint16_t)(offset + written);
  }
  return true;
}

void buildHeader(uint8_t* header, uint8_t count, uint16_t tocSize,
                 uint32_t tocCrc) {
  memcpy(header, "VSP1", 4);
  header[4] = kPackVersion;
  header[5] = count;
  header[6] = 0;
  header[7] = 0;
  writeU16(header + 8, tocSize);
  writeU32(header + 10, tocCrc);
}


}  // namespace

BytecodeService bytecodeService;

void BytecodeService::begin() {
  LittleFS.remove("/tmp/upload.vbc");
  LittleFS.remove("/tmp/download.vbc");
  // V4/V5 text scripts are not compatible with the bytecode pack.
  if (LittleFS.exists("/www/scripts.txt")) LittleFS.remove("/www/scripts.txt");
  memset(_slots, 0, sizeof(_slots));
  memset(_refs, 0, sizeof(_refs));
  memset(&_packView, 0, sizeof(_packView));
  _tocLen = 0;
  _packCount = 0;
  _packValid = false;
  _packError = PackError::NONE;

  _vm.setCapabilities(kCaps);
  _vm.setDataProvider(&BytecodeService::dataThunk, this);
  _vm.setScriptResolver(&BytecodeService::resolveThunk, this);

  // Seed the factory scripts only when there is no pack and no recoverable
  // backup. A firmware update keeps the user's /www/scripts.bc untouched.
  const String path = kPackPath;
  const String bak = path + ".bak";
  if (kDefaultScriptPackSize > 0 && !LittleFS.exists(path) &&
      !LittleFS.exists(bak)) {
    File out = LittleFS.open(path, "w");
    if (out) {
      writeFull(out, kDefaultScriptPack, kDefaultScriptPackSize);
      out.close();
    }
  }

  loadToc();
  if (_packValid) runScript("boot");
}

void BytecodeService::loop(uint32_t now) { _vm.update(now); }

bool BytecodeService::addData(const char* name, void* base, const DataField* fields,
                              uint8_t count) {
  return _data.add(name, base, fields, count);
}

void BytecodeService::clearData() { _data.clear(); }

bool BytecodeService::dataThunk(const char* id, DataKind kind, DataValue& value,
                                bool write, void* userData) {
  if (!userData) return false;
  return static_cast<BytecodeService*>(userData)->_data.access(id, kind, value, write);
}

bool BytecodeService::loadToc() {
  _packValid = false;
  _packCount = 0;
  _packError = PackError::NONE;
  _tocLen = 0;
  memset(&_packView, 0, sizeof(_packView));

  const String path = kPackPath;
  const String tmp = "/www/pack.tmp";
  const String bak = path + ".bak";
  if (LittleFS.exists(tmp)) LittleFS.remove(tmp);
  if (!LittleFS.exists(path) && LittleFS.exists(bak)) {
    LittleFS.rename(bak, path);
  } else if (LittleFS.exists(bak)) {
    LittleFS.remove(bak);
  }
  if (!LittleFS.exists(path)) {
    memset(_refs, 0, sizeof(_refs));
    _packValid = true;
    return true;
  }

  File file = LittleFS.open(path, "r");
  if (!file) {
    _packError = PackError::SHORT;
    memset(_refs, 0, sizeof(_refs));
    return false;
  }

  const size_t fileSize = file.size();
  if (fileSize < kPackHeaderSize || fileSize > 0xffffu) {
    file.close();
    _packError = fileSize > 0xffffu ? PackError::BOUNDS : PackError::SHORT;
    memset(_refs, 0, sizeof(_refs));
    return false;
  }
  if (!readFull(file, _toc, kPackHeaderSize)) {
    file.close();
    _packError = PackError::SHORT;
    memset(_refs, 0, sizeof(_refs));
    return false;
  }

  const uint16_t tocSize = readU16(_toc + 8);
  if (tocSize > (uint16_t)kPackMaxEntries * kPackEntrySize) {
    file.close();
    _packError = PackError::TOC_SIZE;
    memset(_refs, 0, sizeof(_refs));
    return false;
  }
  const uint16_t need = (uint16_t)(kPackHeaderSize + tocSize);
  if ((uint32_t)need > fileSize) {
    file.close();
    _packError = PackError::BOUNDS;
    memset(_refs, 0, sizeof(_refs));
    return false;
  }
  if (!file.seek(0) || !readFull(file, _toc, need)) {
    file.close();
    _packError = PackError::SHORT;
    memset(_refs, 0, sizeof(_refs));
    return false;
  }
  file.close();

  _tocLen = need;
  if (!parsePackToc(_toc, _tocLen, (uint32_t)fileSize, _packView, _packError)) {
    _packView.toc = nullptr;
    memset(_refs, 0, sizeof(_refs));
    return false;
  }

  _packCount = _packView.header.count;
  _packValid = true;
  rebuildRefs();
  return true;
}

void BytecodeService::rebuildRefs() {
  ScriptRef next[kPackMaxEntries];
  memset(next, 0, sizeof(next));

  for (uint8_t i = 0; i < _packCount; i++) {
    PackEntry entry;
    if (!getPackEntry(_packView, i, entry)) continue;
    for (uint8_t j = 0; j < kPackMaxEntries; j++) {
      if (_refs[j].used &&
          memcmp(_refs[j].name, entry.name, kPackNameLen) == 0) {
        next[i].used = true;
        next[i].id = _refs[j].id;
        memcpy(next[i].name, entry.name, kPackNameLen);
        break;
      }
    }
  }

  for (uint8_t i = 0; i < _packCount; i++) {
    if (next[i].used) continue;
    uint8_t id = 0;
    for (uint8_t candidate = 1; candidate <= kPackMaxEntries && id == 0;
         candidate++) {
      bool used = false;
      for (uint8_t j = 0; j < kPackMaxEntries; j++) {
        if (next[j].used && next[j].id == candidate) {
          used = true;
          break;
        }
      }
      if (!used) id = candidate;
    }
    if (id == 0) break;

    PackEntry entry;
    if (!getPackEntry(_packView, i, entry)) continue;
    next[i].used = true;
    next[i].id = id;
    memcpy(next[i].name, entry.name, kPackNameLen);
  }

  memcpy(_refs, next, sizeof(next));
}

int8_t BytecodeService::findRefByKey(const uint8_t name[kPackNameLen]) const {
  for (uint8_t i = 0; i < kPackMaxEntries; i++) {
    if (_refs[i].used && memcmp(_refs[i].name, name, kPackNameLen) == 0) {
      return (int8_t)i;
    }
  }
  return -1;
}

int8_t BytecodeService::findRef(const char* name) const {
  uint8_t key[kPackNameLen];
  if (!packNormalizeName(name, key)) return -1;
  return findRefByKey(key);
}

int8_t BytecodeService::findRefById(uint8_t id) const {
  for (uint8_t i = 0; i < kPackMaxEntries; i++) {
    if (_refs[i].used && _refs[i].id == id) return (int8_t)i;
  }
  return -1;
}

int8_t BytecodeService::findSlot(uint8_t id) const {
  for (uint8_t i = 0; i < kCacheSlots; i++) {
    if (_slots[i].used && _slots[i].id == id) return (int8_t)i;
  }
  return -1;
}

int8_t BytecodeService::findFreeSlot() const {
  for (uint8_t i = 0; i < kCacheSlots; i++) {
    if (!_slots[i].used) return (int8_t)i;
  }
  return -1;
}

bool BytecodeService::readBlob(uint16_t index, uint8_t* buffer, uint16_t maxLen,
                               uint16_t& len, VmError& error) {
  error = VmError::NONE;
  if (!_packValid || !_packView.toc || !buffer) {
    error = VmError::PARSE;
    return false;
  }

  PackEntry entry;
  if (!getPackEntry(_packView, index, entry)) {
    error = VmError::PARSE;
    return false;
  }
  if (entry.codeLen > maxLen) {
    error = VmError::BOUNDS;
    return false;
  }

  File file = LittleFS.open(kPackPath, "r");
  if (!file) {
    error = VmError::PARSE;
    return false;
  }
  const bool ok = file.seek(entry.codeOff) &&
                  readFull(file, buffer, entry.codeLen);
  file.close();
  if (!ok) {
    error = VmError::PARSE;
    return false;
  }

  len = entry.codeLen;
  if (!verifyPackCode(_packView, index, buffer, len)) {
    error = VmError::CODE_CRC;
    return false;
  }
  return true;
}

int8_t BytecodeService::loadEntryToSlot(uint16_t index, uint8_t id,
                                        VmError& error) {
  error = VmError::NONE;
  int8_t slot = findSlot(id);
  if (slot >= 0) return slot;

  slot = findFreeSlot();
  if (slot < 0) {
    for (uint8_t i = 0; i < kCacheSlots; i++) {
      if (_slots[i].used && !_vm.isScriptActive(_slots[i].id)) {
        _vm.removeScript(_slots[i].id);
        _slots[i].used = false;
        slot = (int8_t)i;
        break;
      }
    }
  }
  if (slot < 0) {
    error = VmError::NO_CACHE;
    return -1;
  }

  uint16_t len = 0;
  if (!readBlob(index, _slots[slot].data, sizeof(_slots[slot].data), len,
                error)) {
    return -1;
  }
  _slots[slot].used = true;
  _slots[slot].id = id;
  _slots[slot].len = len;
  return slot;
}

bool BytecodeService::saveScript(const char* name, const uint8_t* data,
                                 uint16_t len) {
  uint8_t key[kPackNameLen];
  if (!packNormalizeName(name, key) || !data || len == 0 ||
      len > kMaxCodeBytes) {
    return false;
  }

  ContainerView view;
  ParseError parseError;
  if (!parseContainer(data, len, view, parseError)) {
    return false;
  }
  VerifyResult verify;
  if (!verifyContainer(view, kCaps, verify)) {
    return false;
  }

  return savePack(key, data, len);
}

// The ESP32 LittleFS build on KC868-A6 rejects creating a temp file for the
// pack in the same request as the HTTP upload. Build the pack in memory and
// write it to /www/scripts.bc directly.
bool BytecodeService::savePack(const uint8_t name[kPackNameLen],
                               const uint8_t* data, uint16_t len) {
  const uint8_t oldCount = _packValid ? _packCount : 0;
  uint16_t replaceIndex = 0;
  bool replacing = false;
  for (uint8_t i = 0; i < oldCount; i++) {
    PackEntry entry;
    if (!getPackEntry(_packView, i, entry)) return false;
    if (memcmp(entry.name, name, kPackNameLen) == 0) {
      replaceIndex = i;
      replacing = true;
      break;
    }
  }
  if (!replacing && oldCount >= kPackMaxEntries) return false;

  const uint8_t newCount = (uint8_t)(oldCount + (replacing ? 0 : 1));
  const uint16_t newTocSize = (uint16_t)newCount * kPackEntrySize;
  uint16_t total = (uint16_t)(kPackHeaderSize + newTocSize);
  for (uint8_t i = 0; i < oldCount; i++) {
    PackEntry entry;
    if (!getPackEntry(_packView, i, entry)) return false;
    total = (uint16_t)(total + ((replacing && i == replaceIndex) ? len : entry.codeLen));
  }
  if (!replacing) total = (uint16_t)(total + len);

  uint8_t* pack = (uint8_t*)malloc(total);
  if (!pack) return false;

  uint8_t* toc = pack + kPackHeaderSize;
  memset(toc, 0, newTocSize);
  uint16_t codeOff = (uint16_t)(kPackHeaderSize + newTocSize);

  File in;
  if (oldCount > 0) {
    in = LittleFS.open(kPackPath, "r");
    if (!in) {
      free(pack);
      return false;
    }
  }

  uint8_t outIndex = 0;
  for (uint8_t i = 0; i < oldCount; i++) {
    PackEntry entry;
    if (!getPackEntry(_packView, i, entry)) {
      if (in) in.close();
      free(pack);
      return false;
    }

    const bool target = replacing && i == replaceIndex;
    const uint16_t codeLen = target ? len : entry.codeLen;
    uint8_t* slot = toc + (uint16_t)outIndex * kPackEntrySize;
    memcpy(slot, entry.name, kPackNameLen);
    slot[16] = entry.flags;
    writeU16(slot + 17, codeOff);
    writeU16(slot + 19, codeLen);
    writeU32(slot + 21, target ? crc32(data, len) : entry.codeCrc);

    if (target) {
      memcpy(pack + codeOff, data, len);
    } else if (!in.seek(entry.codeOff) ||
               !readFull(in, pack + codeOff, codeLen)) {
      in.close();
      free(pack);
      return false;
    }
    codeOff = (uint16_t)(codeOff + codeLen);
    outIndex++;
  }

  if (!replacing) {
    uint8_t* slot = toc + (uint16_t)outIndex * kPackEntrySize;
    memcpy(slot, name, kPackNameLen);
    slot[16] = 0;
    writeU16(slot + 17, codeOff);
    writeU16(slot + 19, len);
    writeU32(slot + 21, crc32(data, len));
    memcpy(pack + codeOff, data, len);
    codeOff = (uint16_t)(codeOff + len);
  }

  if (in) in.close();
  buildHeader(pack, newCount, newTocSize, crc32(toc, newTocSize));

  File out = LittleFS.open(kPackPath, "w");
  if (!out) {
    free(pack);
    return false;
  }
  const bool ok = writeFull(out, pack, codeOff);
  out.close();
  free(pack);
  if (!ok) {
    LittleFS.remove(kPackPath);
    return false;
  }

  if (!loadToc()) return false;

  const int8_t ref = findRefByKey(name);
  if (ref >= 0) {
    const int8_t slot = findSlot(_refs[ref].id);
    if (slot >= 0) {
      memcpy(_slots[slot].data, data, len);
      _slots[slot].len = len;
      if (!_vm.loadScript(_slots[slot].id, _slots[slot].data, len, false, true)) {
        _slots[slot].used = false;
      }
    }
  }
  return true;
}

bool BytecodeService::removeScript(const char* name) {
  if (!loadToc() || !_packValid) return false;

  uint16_t index = 0;
  if (!findPackEntry(_packView, name, index)) return false;

  uint8_t removedId = 0;
  const int8_t ref = findRef(name);
  if (ref >= 0) removedId = _refs[ref].id;

  return removePackEntry(index, removedId);
}

bool BytecodeService::removePackEntry(uint16_t index, uint8_t removedId) {
  if (!_packValid || index >= _packCount) return false;

  const uint8_t newCount = (uint8_t)(_packCount - 1);
  const uint16_t newTocSize = (uint16_t)newCount * kPackEntrySize;
  uint16_t total = (uint16_t)(kPackHeaderSize + newTocSize);
  for (uint8_t i = 0; i < _packCount; i++) {
    if (i == index) continue;
    PackEntry entry;
    if (!getPackEntry(_packView, i, entry)) return false;
    total = (uint16_t)(total + entry.codeLen);
  }

  uint8_t* pack = (uint8_t*)malloc(total);
  if (!pack) return false;
  uint8_t* toc = pack + kPackHeaderSize;
  memset(toc, 0, newTocSize);

  File in = LittleFS.open(kPackPath, "r");
  if (!in) {
    free(pack);
    return false;
  }

  uint16_t codeOff = (uint16_t)(kPackHeaderSize + newTocSize);
  uint8_t outIndex = 0;
  for (uint8_t i = 0; i < _packCount; i++) {
    if (i == index) continue;
    PackEntry entry;
    if (!getPackEntry(_packView, i, entry)) {
      in.close();
      free(pack);
      return false;
    }
    uint8_t* slot = toc + (uint16_t)outIndex * kPackEntrySize;
    memcpy(slot, entry.name, kPackNameLen);
    slot[16] = entry.flags;
    writeU16(slot + 17, codeOff);
    writeU16(slot + 19, entry.codeLen);
    writeU32(slot + 21, entry.codeCrc);
    if (!in.seek(entry.codeOff) || !readFull(in, pack + codeOff, entry.codeLen)) {
      in.close();
      free(pack);
      return false;
    }
    codeOff = (uint16_t)(codeOff + entry.codeLen);
    outIndex++;
  }
  in.close();
  buildHeader(pack, newCount, newTocSize, crc32(toc, newTocSize));

  File out = LittleFS.open(kPackPath, "w");
  if (!out) {
    free(pack);
    return false;
  }
  const bool ok = writeFull(out, pack, codeOff);
  out.close();
  free(pack);
  if (!ok) {
    LittleFS.remove(kPackPath);
    return false;
  }

  if (removedId != 0) {
    _vm.removeScript(removedId);
    const int8_t slot = findSlot(removedId);
    if (slot >= 0) _slots[slot].used = false;
  }
  return loadToc();
}


bool BytecodeService::resolveThunk(void* userData, const char* name, uint8_t& id,
                                   const uint8_t*& data, uint16_t& size,
                                   VmError& error) {
  if (!userData) {
    error = VmError::NO_SCRIPT;
    return false;
  }
  return static_cast<BytecodeService*>(userData)
      ->resolveScript(name, id, data, size, error);
}

bool BytecodeService::resolveScript(const char* name, uint8_t& id,
                                    const uint8_t*& data, uint16_t& size,
                                    VmError& error) {
  error = VmError::NO_SCRIPT;
  if (!_packValid) return false;

  uint16_t index = 0;
  if (!findPackEntry(_packView, name, index)) return false;
  const int8_t ref = findRef(name);
  if (ref < 0) return false;

  id = _refs[ref].id;
  error = VmError::NONE;
  const int8_t slot = loadEntryToSlot(index, id, error);
  if (slot < 0) return false;

  data = _slots[slot].data;
  size = _slots[slot].len;
  return true;
}

bool BytecodeService::runScript(const char* name) {
  if (!_packValid) return false;

  uint16_t index = 0;
  if (!findPackEntry(_packView, name, index)) return false;
  const int8_t ref = findRef(name);
  if (ref < 0) return false;

  const uint8_t id = _refs[ref].id;
  VmError loadError = VmError::NONE;
  const int8_t slot = loadEntryToSlot(index, id, loadError);
  if (slot < 0) {
    _vm.reportError(loadError == VmError::NONE ? VmError::NO_SCRIPT : loadError, id, 0);
    return false;
  }
  if (!_vm.loadScript(id, _slots[slot].data, _slots[slot].len)) {
    _slots[slot].used = false;
    _vm.removeScript(id);
    return false;
  }
  return _vm.runScript(id) >= 0;
}

bool BytecodeService::stopScript(const char* name) {
  const int8_t ref = findRef(name);
  if (ref < 0) return false;
  return _vm.stopScript(_refs[ref].id);
}

void BytecodeService::stopAll() { _vm.stopAll(); }

bool BytecodeService::emitEvent(const char* name, uint8_t count,
                                const int32_t* params) {
  if (!name) return false;
  for (uint8_t i = 0; i < kScriptEventCount; i++) {
    if (strcmp(kScriptEvents[i].name, name) == 0) {
      return _vm.emitEvent(kScriptEvents[i].id, count, params);
    }
  }
  return false;
}

uint8_t BytecodeService::scriptCount() const { return _vm.scriptCount(); }

uint8_t BytecodeService::savedCount() const { return _packCount; }

uint8_t BytecodeService::scriptStateByIndex(uint8_t index) const {
  if (index >= _packCount || !_refs[index].used) return 0;
  const uint8_t id = _refs[index].id;
  uint8_t state = 0;
  if (findSlot(id) >= 0) state |= SCRIPT_STATE_LOADED;
  if (_vm.isScriptActive(id)) state |= SCRIPT_STATE_ACTIVE;
  if (_vm.lastError() != VmError::NONE && _vm.lastErrorScript() == id) {
    state |= SCRIPT_STATE_ERROR;
  }
  if (memcmp(_refs[index].name, "boot", 5) == 0) state |= SCRIPT_STATE_BOOT;
  return state;
}

uint8_t BytecodeService::scriptState(const char* name) const {
  const int8_t ref = findRef(name);
  if (ref < 0) return 0;
  return scriptStateByIndex((uint8_t)ref);
}

bool BytecodeService::scriptName(uint8_t id,
                                 char name[vuesp::bytecode::kPackNameLen + 1]) const {
  if (!name) return false;
  const int8_t ref = findRefById(id);
  if (ref < 0) return false;
  return packNameToText(_refs[ref].name, name);
}

uint8_t BytecodeService::packErrorCode() const { return (uint8_t)_packError; }

uint8_t BytecodeService::lastErrorCode() const { return (uint8_t)_vm.lastError(); }

uint16_t BytecodeService::lastErrorPc() const { return _vm.lastErrorPc(); }

uint8_t BytecodeService::saveScriptFromFile(const char* name, const char* path,
                                            bool runAfter) {
  size_t size = 0;
  uint8_t* data = nullptr;
  {
    File file = LittleFS.open(path, "r");
    if (!file) return SCRIPTRES_IO;
    size = file.size();
    if (size == 0 || size > kMaxCodeBytes) {
      file.close();
      return SCRIPTRES_INVALID;
    }
    data = (uint8_t*)malloc(size);
    if (!data) {
      file.close();
      return SCRIPTRES_NO_SPACE;
    }
    const size_t read = file.read(data, size);
    file.close();
    if (read != size) {
      free(data);
      return SCRIPTRES_IO;
    }
  }
  const bool ok = saveScript(name, data, size);
  free(data);
  if (!ok) return SCRIPTRES_VERIFY;
  if (runAfter && !runScript(name)) return SCRIPTRES_INVALID;
  return SCRIPTRES_OK;
}

String BytecodeService::capabilitiesJson() const {
  const Capabilities& caps = _vm.capabilities();
  String json = "{\"vm\":";
  json += (unsigned)caps.vmVersion;
  json += ",\"maxScripts\":";
  json += (unsigned)kScriptLimits.maxSavedScripts;
  json += ",\"cacheSlots\":";
  json += (unsigned)kScriptLimits.cacheSlots;
  json += ",\"maxCodeBytes\":";
  json += (unsigned)caps.maxCodeBytes;
  json += ",\"maxStack\":";
  json += (unsigned)caps.maxStack;
  json += ",\"vars\":{\"u\":";
  json += (unsigned)caps.vars[0];
  json += ",\"i\":";
  json += (unsigned)caps.vars[1];
  json += ",\"f\":";
  json += (unsigned)caps.vars[2];
  json += ",\"s\":";
  json += (unsigned)caps.vars[3];
  json += ",\"a\":";
  json += (unsigned)caps.vars[4];
  json += ",\"p\":";
  json += (unsigned)caps.vars[5];
  json += ",\"e\":";
  json += (unsigned)caps.vars[6];
  json += ",\"c\":";
  json += (unsigned)caps.vars[7];
  json += "},\"maxStringLen\":";
  json += (unsigned)caps.maxStringLen;
  json += ",\"maxArrayLen\":";
  json += (unsigned)caps.maxArrayLen;
  json += ",\"functions\":[";
  for (uint8_t i = 0; i < caps.functionCount; i++) {
    const FunctionSpec& fn = caps.functions[i];
    if (i) json += ',';
    json += "{\"id\":";
    json += (unsigned)fn.id;
    json += ",\"name\":\"";
    json += fn.name;
    json += "\",\"min\":";
    json += (unsigned)fn.minArgs;
    json += ",\"max\":";
    json += (unsigned)fn.maxArgs;
    json += ",\"ret\":\"";
    json += valueKindName(fn.ret);
    json += "\"}";
  }
  json += "],\"events\":[";
  for (uint8_t i = 0; i < caps.eventCount; i++) {
    const EventSpec& event = caps.events[i];
    if (i) json += ',';
    json += "{\"id\":";
    json += (unsigned)event.id;
    json += ",\"name\":\"";
    json += event.name;
    json += "\",\"params\":";
    json += (unsigned)event.params;
    json += '}';
  }
  json += "],\"limits\":{\"instrPerTick\":";
  json += (unsigned)caps.instrPerTick;
  json += ",\"usPerTick\":";
  json += (unsigned)caps.usPerTick;
  json += ",\"updateBudgetUs\":";
  json += (unsigned)caps.updateBudgetUs;
  json += "}}";
  return json;
}

String BytecodeService::listJson() const {
  String json = "[";
  bool first = true;
  if (_packValid) {
    for (uint8_t i = 0; i < _packCount; i++) {
      PackEntry entry;
      if (!getPackEntry(_packView, i, entry)) continue;
      char name[kPackNameLen + 1];
      if (!packNameToText(entry.name, name)) continue;
      if (!first) json += ',';
      first = false;
      json += "{\"name\":\"";
      json += name;
      json += "\",\"state\":";
      json += (unsigned)scriptStateByIndex(i);
      json += '}';
    }
  }
  json += ']';
  return json;
}
