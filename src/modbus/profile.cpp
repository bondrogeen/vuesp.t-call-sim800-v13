#include "./profile.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <string.h>

#include "./modbus.h"
#include "./modbus_codec.h"

#define MODBUS_PROFILE_PATH "/tmp/modbus.bin"
#define MODBUS_PROFILE_TMP "/tmp/modbus.tmp"
#define MODBUS_PROFILE_MAGIC 0x504D4456  // "VDMP" in little-endian
#define MODBUS_PROFILE_VERSION 3

struct ModbusProfileHeader {
  uint32_t magic;
  uint16_t version;
  uint16_t headerSize;
  uint32_t payloadSize;
  uint32_t crc;
};

static uint32_t crc32(const uint8_t* data, size_t len) {
  uint32_t crc = 0xFFFFFFFF;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (uint8_t bit = 0; bit < 8; bit++) {
      crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320 : (crc >> 1);
    }
  }
  return ~crc;
}

static bool validText(const char* text, size_t size) {
  for (size_t i = 0; i < size; i++) {
    if (text[i] == '\0') return true;
  }
  return false;
}

void defaultModbusProfile(ModbusProfile& profile) {
  memset(&profile, 0, sizeof(profile));
  profile.key = KEY_MODBUSPROFILE;
  profile.version = MODBUS_PROFILE_VERSION;
}

bool validateModbusProfile(const ModbusProfile& profile) {
  if (profile.deviceCount > MODBUS_DEVICES_MAX) return false;
  if (profile.pointCount > MODBUS_POINTS_MAX) return false;

  for (uint8_t i = 0; i < profile.deviceCount; i++) {
    const ModbusDevice& device = profile.devices[i];
    if (device.address < 1 || device.address > 247) return false;
    if (!validText(device.id, sizeof(device.id))) return false;
    if (!validText(device.name, sizeof(device.name))) return false;
    if (device.interval < 100) return false;
    if (device.timeout < 50) return false;
    if (device.retries > 5) return false;
  }

  for (uint8_t i = 0; i < profile.pointCount; i++) {
    const ModbusPoint& point = profile.points[i];
    if (point.device >= profile.deviceCount) return false;
    if (point.type > MODBUS_TYPE_BCD) return false;
    if (!validText(point.id, sizeof(point.id))) return false;
    if (!validText(point.name, sizeof(point.name))) return false;
    if (!validText(point.unit, sizeof(point.unit))) return false;
    if (point.fc < 1 || point.fc > 4) return false;

    const uint8_t width = mbCodecRegisters(point.type, point.registers);
    if (point.local < MODBUS_BANK_START) return false;
    if ((uint32_t)point.local + width > (uint32_t)MODBUS_BANK_START + MODBUS_BANK_COUNT) return false;
  }

  for (uint8_t i = 0; i < profile.pointCount; i++) {
    const ModbusPoint& a = profile.points[i];
    const uint8_t widthA = mbCodecRegisters(a.type, a.registers);
    for (uint8_t j = i + 1; j < profile.pointCount; j++) {
      const ModbusPoint& b = profile.points[j];
      const uint8_t widthB = mbCodecRegisters(b.type, b.registers);
      if (a.local < (uint32_t)b.local + widthB && b.local < (uint32_t)a.local + widthA) return false;
    }
  }

  return true;
}

static bool readProfileFile(const char* path, ModbusProfile& profile) {
  File file = LittleFS.open(path, "r");
  if (!file) return false;

  ModbusProfileHeader header;
  if (file.read((uint8_t*)&header, sizeof(header)) != sizeof(header)) {
    file.close();
    return false;
  }

  if (header.magic != MODBUS_PROFILE_MAGIC ||
      header.version != MODBUS_PROFILE_VERSION ||
      header.headerSize != sizeof(header) ||
      header.payloadSize != sizeof(profile)) {
    file.close();
    return false;
  }

  ModbusProfile buffer;
  if (file.read((uint8_t*)&buffer, sizeof(buffer)) != (int)sizeof(buffer)) {
    file.close();
    return false;
  }

  if (crc32((uint8_t*)&buffer, sizeof(buffer)) != header.crc) {
    file.close();
    return false;
  }

  file.close();
  if (!validateModbusProfile(buffer)) return false;
  profile = buffer;
  return true;
}

bool loadModbusProfile(ModbusProfile& profile) { return readProfileFile(MODBUS_PROFILE_PATH, profile); }

bool saveModbusProfile(const ModbusProfile& profile) {
  if (!validateModbusProfile(profile)) return false;

  ModbusProfileHeader header;
  header.magic = MODBUS_PROFILE_MAGIC;
  header.version = MODBUS_PROFILE_VERSION;
  header.headerSize = sizeof(header);
  header.payloadSize = sizeof(profile);
  header.crc = crc32((const uint8_t*)&profile, sizeof(profile));

  File file = LittleFS.open(MODBUS_PROFILE_TMP, "w");
  if (!file) return false;
  const bool ok =
      file.write((const uint8_t*)&header, sizeof(header)) == sizeof(header) &&
      file.write((const uint8_t*)&profile, sizeof(profile)) == sizeof(profile);
  file.close();

  if (!ok) {
    LittleFS.remove(MODBUS_PROFILE_TMP);
    return false;
  }

  LittleFS.remove(MODBUS_PROFILE_PATH);
  const bool renamed = LittleFS.rename(MODBUS_PROFILE_TMP, MODBUS_PROFILE_PATH);
  if (!renamed) LittleFS.remove(MODBUS_PROFILE_TMP);
  return renamed;
}
