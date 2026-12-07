#include "./modbus_master.h"

#include <Arduino.h>
#include <string.h>

#include "../const/features.h"
#include "./modbus.h"
#include "./modbus_bank.h"
#include "./modbus_codec.h"

#define MASTER_IDLE 0
#define MASTER_WAIT 1
#define MASTER_WRITE_WAIT 2

static uint32_t lastPoll[MODBUS_POINTS_MAX];
static uint8_t pointQuality[MODBUS_POINTS_MAX];
static uint8_t rx[256];
static uint16_t rxLen = 0;
static uint32_t lastByte = 0;
static uint32_t waitStart = 0;
static uint16_t expected = 0;
static uint8_t activePoint = 0xFF;
static uint8_t state = MASTER_IDLE;
static uint8_t retriesLeft = 0;
static uint8_t pendingWrite = 0xFF;
static double pendingValue = 0;
static char pendingText[16] = {0};
static uint8_t request[48];
static uint8_t requestLen = 0;

static void sendActive();

static ModbusDevice* deviceOf(const ModbusPoint& point) {
  if (point.device >= modbusProfile.deviceCount) return nullptr;
  return &modbusProfile.devices[point.device];
}

static uint8_t pointRegisters(const ModbusPoint& point) {
  return mbCodecRegisters(point.type, point.registers);
}

static void writeHeap(const ModbusPoint& point, double value, const char* text) {
  const uint8_t count = pointRegisters(point);
  uint8_t bytes[MODBUS_ENCODE_MAX_REGS * 2] = {0};
  mbEncode(point.type, count, value, text, 0, bytes);
  uint16_t cells[MODBUS_ENCODE_MAX_REGS] = {0};
  for (uint8_t i = 0; i < count; i++) {
    cells[i] = (uint16_t)(((uint16_t)bytes[i * 2] << 8) | bytes[i * 2 + 1]);
  }
  mbBankWrite(point.local, count, cells);
}

static bool heapChanged(const ModbusPoint& point, double value, const char* text) {
  const uint8_t count = pointRegisters(point);
  uint8_t bytes[MODBUS_ENCODE_MAX_REGS * 2] = {0};
  mbEncode(point.type, count, value, text, 0, bytes);
  uint16_t cells[MODBUS_ENCODE_MAX_REGS] = {0};
  for (uint8_t i = 0; i < count; i++) {
    cells[i] = (uint16_t)(((uint16_t)bytes[i * 2] << 8) | bytes[i * 2 + 1]);
  }

  uint16_t old[MODBUS_ENCODE_MAX_REGS] = {0};
  if (!mbBankRead(point.local, count, old)) return true;
  return memcmp(old, cells, count * sizeof(uint16_t)) != 0;
}

static void setQuality(uint8_t pointIndex, uint8_t quality) {
  if (pointIndex < MODBUS_POINTS_MAX) pointQuality[pointIndex] = quality;
}

static void finishPoint(uint8_t quality, uint8_t error) {
  if (activePoint < MODBUS_POINTS_MAX) {
    lastPoll[activePoint] = millis();
    pointQuality[activePoint] = quality;
    const ModbusPoint& point = modbusProfile.points[activePoint];
    if (quality != MODBUS_Q_OK) {
      modbus.errors++;
      modbus.lastError = error;
      modbusEmitError(point.local, error);
    }
  }
  activePoint = 0xFF;
  state = MASTER_IDLE;
}

static void failActive(uint8_t error) {
  const ModbusPoint& point = modbusProfile.points[activePoint];
  const ModbusDevice* device = deviceOf(point);

  if (device && retriesLeft > 0) {
    retriesLeft--;
    sendActive();
    return;
  }

  if (state == MASTER_WRITE_WAIT) {
    pendingWrite = 0xFF;
    pendingText[0] = '\0';
  }
  finishPoint(MODBUS_Q_ERROR, error);
}

static void processRead() {
  const ModbusPoint& point = modbusProfile.points[activePoint];
  const uint8_t count = pointRegisters(point);
  const uint8_t previousQuality = pointQuality[activePoint];

  if (point.fc == 1 || point.fc == 2) {
    const bool on = (rx[3] & 0x01) != 0;
    const double value = on ? 1 : 0;
    const bool changed = heapChanged(point, value, nullptr);
    writeHeap(point, value, nullptr);
    finishPoint(MODBUS_Q_OK, MODBUS_ERR_NONE);
    if (changed || previousQuality != MODBUS_Q_OK) {
      modbusEmitRead(point.local, count, point.fc);
      modbusBankNotify(point.local, count, MODBUS_Q_OK);
    }
    return;
  }

  if (rx[2] < count * 2) {
    failActive(MODBUS_ERR_FRAME);
    return;
  }

  char text[16] = {0};
  const double value = mbDecode(point.type, rx + 3, count, point.flags, text, sizeof(text));
  const bool changed = heapChanged(point, value, point.type == MODBUS_TYPE_STRING ? text : nullptr);
  writeHeap(point, value, point.type == MODBUS_TYPE_STRING ? text : nullptr);
  finishPoint(MODBUS_Q_OK, MODBUS_ERR_NONE);
  if (changed || previousQuality != MODBUS_Q_OK) {
    modbusEmitRead(point.local, count, point.fc);
    modbusBankNotify(point.local, count, MODBUS_Q_OK);
  }
}

static void processResponse() {
  if (rxLen < 5) {
    failActive(MODBUS_ERR_FRAME);
    return;
  }

  if (modbusCrc16(rx, rxLen - 2) != (uint16_t)((rx[rxLen - 1] << 8) | rx[rxLen - 2])) {
    failActive(MODBUS_ERR_CRC);
    return;
  }

  const ModbusPoint& point = modbusProfile.points[activePoint];
  const ModbusDevice* device = deviceOf(point);
  if (!device || rx[0] != device->address) {
    failActive(MODBUS_ERR_ADDRESS);
    return;
  }

  if (rx[1] & 0x80) {
    failActive(rx[2] == 2 ? MODBUS_ERR_RANGE : MODBUS_ERR_FUNCTION);
    return;
  }

  if (state == MASTER_WRITE_WAIT) {
    const uint8_t count = pointRegisters(point);
    writeHeap(point, pendingValue, pendingText[0] ? pendingText : nullptr);
    pendingWrite = 0xFF;
    pendingText[0] = '\0';
    finishPoint(MODBUS_Q_OK, MODBUS_ERR_NONE);
    modbusEmitWrite(point.local, count, point.fc);
    modbusBankNotify(point.local, count, MODBUS_Q_OK);
    return;
  }

  if (rx[1] != point.fc || rxLen < expected) {
    failActive(MODBUS_ERR_FRAME);
    return;
  }

  processRead();
}

static bool buildRead(const ModbusPoint& point, uint8_t* out) {
  const ModbusDevice* device = deviceOf(point);
  if (!device) return false;

  const uint8_t count = pointRegisters(point);
  out[0] = device->address;
  out[1] = point.fc;
  out[2] = (uint8_t)(point.address >> 8);
  out[3] = (uint8_t)(point.address & 0xFF);
  out[4] = 0;
  out[5] = count;
  modbusAppendCrc(out, 6);

  requestLen = 8;
  expected = (point.fc == 1 || point.fc == 2) ? (uint16_t)(5 + ((count + 7) / 8)) : (uint16_t)(5 + count * 2);
  return true;
}

static bool buildWrite(const ModbusPoint& point, uint8_t* out) {
  const ModbusDevice* device = deviceOf(point);
  if (!device) return false;

  if (point.fc == 1) {
    out[0] = device->address;
    out[1] = 0x05;
    out[2] = (uint8_t)(point.address >> 8);
    out[3] = (uint8_t)(point.address & 0xFF);
    out[4] = pendingValue != 0 ? 0xFF : 0x00;
    out[5] = 0x00;
    modbusAppendCrc(out, 6);
    requestLen = 8;
    expected = 8;
    return true;
  }

  if (point.fc != 3) return false;

  const uint8_t count = pointRegisters(point);
  if (count == 1) {
    uint8_t data[2] = {0, 0};
    mbEncode(point.type, count, pendingValue, pendingText, point.flags, data);
    out[0] = device->address;
    out[1] = 0x06;
    out[2] = (uint8_t)(point.address >> 8);
    out[3] = (uint8_t)(point.address & 0xFF);
    out[4] = data[0];
    out[5] = data[1];
    modbusAppendCrc(out, 6);
    requestLen = 8;
    expected = 8;
    return true;
  }

  out[0] = device->address;
  out[1] = 0x10;
  out[2] = (uint8_t)(point.address >> 8);
  out[3] = (uint8_t)(point.address & 0xFF);
  out[4] = 0;
  out[5] = count;
  out[6] = (uint8_t)(count * 2);
  mbEncode(point.type, count, pendingValue, pendingText, point.flags, out + 7);
  modbusAppendCrc(out, (size_t)7 + count * 2);
  requestLen = (uint8_t)(9 + count * 2);
  expected = 8;
  return true;
}

static void sendActive() {
  rxLen = 0;
  lastByte = 0;
  waitStart = millis();
  modbus.lastFunction = request[1];
  modbus.lastAddress = (uint16_t)((request[2] << 8) | request[3]);
  modbus.requests++;
  modbusTransmit(request, requestLen);
}

static bool startNextRead(uint32_t now) {
  for (uint8_t p = 0; p < modbusProfile.pointCount; p++) {
    const ModbusPoint& point = modbusProfile.points[p];
    const ModbusDevice* device = deviceOf(point);
    if (!device || !device->enabled) continue;
    if (now - lastPoll[p] < device->interval) continue;

    if (!buildRead(point, request)) continue;

    activePoint = p;
    retriesLeft = device->retries;
    state = MASTER_WAIT;
    sendActive();
    return true;
  }
  return false;
}

static bool startWrite() {
  if (pendingWrite >= modbusProfile.pointCount) {
    pendingWrite = 0xFF;
    return false;
  }

  const ModbusPoint& point = modbusProfile.points[pendingWrite];
  if (!(point.flags & MODBUS_FLAG_WRITABLE) || !buildWrite(point, request)) {
    pendingWrite = 0xFF;
    pendingText[0] = '\0';
    return false;
  }

  activePoint = pendingWrite;
  retriesLeft = deviceOf(point)->retries;
  state = MASTER_WRITE_WAIT;
  sendActive();
  return true;
}

void resetMaster() {
  memset(lastPoll, 0, sizeof(lastPoll));
  memset(pointQuality, MODBUS_Q_STALE, sizeof(pointQuality));
  state = MASTER_IDLE;
  activePoint = 0xFF;
  pendingWrite = 0xFF;
  pendingText[0] = '\0';
  rxLen = 0;
}

void setupMaster() { resetMaster(); }

bool masterBusy() { return state != MASTER_IDLE || pendingWrite != 0xFF; }

void masterAbort() {
  state = MASTER_IDLE;
  activePoint = 0xFF;
  rxLen = 0;
}

bool masterQueueWrite(uint8_t pointIndex, double value, const char* text) {
  if (pointIndex >= modbusProfile.pointCount) return false;
  if (!(modbusProfile.points[pointIndex].flags & MODBUS_FLAG_WRITABLE)) return false;

  pendingWrite = pointIndex;
  pendingValue = value;
  pendingText[0] = '\0';
  if (text) {
    strncpy(pendingText, text, sizeof(pendingText) - 1);
    pendingText[sizeof(pendingText) - 1] = '\0';
  }
  return true;
}

int8_t masterFindPointByAddress(uint16_t address) {
  for (uint8_t i = 0; i < modbusProfile.pointCount; i++) {
    const ModbusPoint& point = modbusProfile.points[i];
    const uint8_t width = pointRegisters(point);
    if (address >= point.local && address < (uint16_t)(point.local + width)) return (int8_t)i;
  }
  return -1;
}

uint8_t masterPointQualityAt(uint16_t address) {
  const int8_t index = masterFindPointByAddress(address);
  if (index < 0) return MODBUS_Q_OK;
  return pointQuality[(uint8_t)index];
}

bool masterSetWritable(uint16_t start, uint16_t count, bool enabled) {
  if (count == 0) return false;
  bool touched = false;
  for (uint8_t i = 0; i < modbusProfile.pointCount; i++) {
    ModbusPoint& point = modbusProfile.points[i];
    const uint8_t width = pointRegisters(point);
    if (start < (uint32_t)point.local + width && point.local < (uint32_t)start + count) {
      if (enabled) point.flags |= MODBUS_FLAG_WRITABLE;
      else point.flags &= (uint8_t)~MODBUS_FLAG_WRITABLE;
      touched = true;
    }
  }
  return touched;
}

void loopMaster(uint32_t now) {
  while (Serial1.available() > 0) {
    const int value = Serial1.read();
    if (value < 0) break;
    if (rxLen < sizeof(rx)) rx[rxLen++] = (uint8_t)value;
    lastByte = now;
  }

  if (state == MASTER_WAIT || state == MASTER_WRITE_WAIT) {
    const bool exception = rxLen >= 5 && (rx[1] & 0x80);
    const bool complete = exception || rxLen >= expected;
    if (complete) {
      processResponse();
      return;
    }

    const ModbusPoint& point = modbusProfile.points[activePoint];
    const ModbusDevice* device = deviceOf(point);
    if (!device || now - waitStart > device->timeout) {
      failActive(MODBUS_ERR_FRAME);
    }
    return;
  }

  if (pendingWrite != 0xFF) {
    if (startWrite()) return;
  }

  startNextRead(now);
}
