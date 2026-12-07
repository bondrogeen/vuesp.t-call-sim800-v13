#include <stdio.h>
#include <string.h>

#include "../data/DataRegistry.h"
#include "../data/DataSchema.h"

static DataRegistry dataRegistry;

static int g_failures = 0;

static void expect(bool condition, const char* message) {
  if (!condition) {
    printf("FAIL: %s\n", message);
    g_failures++;
  }
}

struct FakeDevice {
  uint8_t key;
  uint16_t analog;
  int16_t signedValue;
  float temperature;
  char message[8];
  uint8_t address[4];
};

static const DataField kFields[] = {
    DATA_FIELD(FakeDevice, analog, DATA_RW),
    DATA_FIELD(FakeDevice, signedValue, DATA_RW),
    DATA_FIELD(FakeDevice, temperature, DATA_R),
    DATA_FIELD(FakeDevice, message, DATA_RW),
    DATA_FIELD(FakeDevice, address, DATA_R),
};

static FakeDevice device = {1, 100, -5, 21.5f, "hey", {0x28, 0xff, 0x01, 0x02}};

static void testReads() {
  DataValue value;

  expect(dataRegistry.access("$fake.analog", KIND_UINT, value, false), "read uint");
  expect(value.uintVal == 100, "uint value");

  expect(dataRegistry.access("$fake.signedValue", KIND_INT, value, false), "read int");
  expect(value.intVal == -5, "int value");

  expect(dataRegistry.access("$fake.temperature", KIND_FLOAT, value, false), "read float");
  expect(value.floatVal > 21.4f && value.floatVal < 21.6f, "float value");

  expect(dataRegistry.access("$fake.message", KIND_STRING, value, false), "read string");
  expect(value.stringVal.len == 3, "string length");
  expect(memcmp(value.stringVal.data, "hey", 3) == 0, "string value");

  expect(dataRegistry.access("$fake.address", KIND_STRING, value, false), "read bytes");
  expect(value.stringVal.len == 8, "hex length");
  expect(memcmp(value.stringVal.data, "28ff0102", 8) == 0, "hex value");
}

static void testWrites() {
  DataValue value;
  memset(&value, 0, sizeof(value));

  value.uintVal = 70000;
  expect(dataRegistry.access("$fake.analog", KIND_UINT, value, true), "write uint");
  expect(device.analog == 0xffff, "uint clamped");

  value.intVal = -200;
  expect(dataRegistry.access("$fake.signedValue", KIND_INT, value, true), "write int");
  expect(device.signedValue == -200, "int value written");

  value.stringVal.data = (uint8_t*)"abcdefghij";
  value.stringVal.len = 10;
  expect(dataRegistry.access("$fake.message", KIND_STRING, value, true), "write string");
  expect(strcmp(device.message, "abcdefg") == 0, "string truncated and terminated");
}

static void testPolicy() {
  DataValue value;
  memset(&value, 0, sizeof(value));
  value.floatVal = 30.0f;
  expect(!dataRegistry.access("$fake.temperature", KIND_FLOAT, value, true),
         "read-only field rejects write");

  expect(!dataRegistry.access("$fake.unknown", KIND_UINT, value, false),
         "unknown field rejected");
  expect(!dataRegistry.access("$other.analog", KIND_UINT, value, false),
         "unknown struct rejected");
  expect(!dataRegistry.access("$fake", KIND_UINT, value, false),
         "path without field rejected");
}

static void testDeviceSchema() {
  static Device schemaDevice = {};
  schemaDevice.analog = 7;
  schemaDevice.list = 3;
  strcpy(schemaDevice.message, "hi");

  dataRegistry.clear();
  expect(dataRegistry.add("device", &schemaDevice, kDeviceFields, kDeviceFieldCount),
         "register device schema");

  DataValue value;
  expect(dataRegistry.access("$device.analog", KIND_UINT, value, false), "device analog read");
  expect(value.uintVal == 7, "device analog value");

  expect(dataRegistry.access("$device.list", KIND_UINT, value, false), "device list read");
  expect(value.uintVal == 3, "device list value");

  expect(dataRegistry.access("$device.message", KIND_STRING, value, false), "device message read");
  expect(value.stringVal.len == 2 && memcmp(value.stringVal.data, "hi", 2) == 0,
         "device message value");

  memset(&value, 0, sizeof(value));
  value.uintVal = 12;
  expect(dataRegistry.access("$device.analog", KIND_UINT, value, true), "device analog write");
  expect(schemaDevice.analog == 12, "device analog written");

  value.stringVal.data = (uint8_t*)"hello";
  value.stringVal.len = 5;
  expect(dataRegistry.access("$device.message", KIND_STRING, value, true), "device message write");
  expect(strcmp(schemaDevice.message, "hello") == 0, "device message written");

  expect(!dataRegistry.access("$device.now", KIND_UINT, value, true),
         "device now is read-only");
}

static void testInfoSchema() {
  static Info info = {};
  info.firmware[0] = 1;
  info.firmware[1] = 2;
  info.firmware[2] = 3;
  info.usedBytes = 111;
  info.uptime = 0x123456789ULL;
  info.date = 1700000000;
  info.freeHeap = 222;
  strcpy(info.name, "node");

  dataRegistry.clear();
  expect(dataRegistry.add("info", &info, kInfoFields, kInfoFieldCount), "register info schema");

  DataValue value;
  expect(dataRegistry.access("$info.freeHeap", KIND_UINT, value, false), "info heap read");
  expect(value.uintVal == 222, "info heap value");

  expect(dataRegistry.access("$info.usedBytes", KIND_UINT, value, false), "info filesystem read");
  expect(value.uintVal == 111, "info filesystem value");

  expect(dataRegistry.access("$info.uptime", KIND_UINT, value, false), "info uptime read");
  expect(value.uintVal == 0x23456789u, "info uptime low 32 bits");

  expect(dataRegistry.access("$info.date", KIND_UINT, value, false), "info date read");
  expect(value.uintVal == 1700000000u, "info date value");

  memset(&value, 0, sizeof(value));
  value.uintVal = 1800000000u;
  expect(dataRegistry.access("$info.date", KIND_UINT, value, true), "info date write");
  expect(info.date == 1800000000u, "info date written");

  expect(dataRegistry.access("$info.name", KIND_STRING, value, false), "info name read");
  expect(value.stringVal.len == 4 && memcmp(value.stringVal.data, "node", 4) == 0,
         "info name value");

  expect(dataRegistry.access("$info.firmware", KIND_STRING, value, false), "info firmware read");
  expect(value.stringVal.len == 6 && memcmp(value.stringVal.data, "010203", 6) == 0,
         "info firmware hex");

  memset(&value, 0, sizeof(value));
  value.uintVal = 1;
  expect(!dataRegistry.access("$info.freeHeap", KIND_UINT, value, true),
         "info field is read-only");
}

int main() {
  dataRegistry.clear();
  expect(dataRegistry.add("fake", &device, kFields, 5), "register struct");

  testReads();
  testWrites();
  testPolicy();
  testDeviceSchema();
  testInfoSchema();

  if (g_failures) {
    printf("%d data registry test(s) failed\n", g_failures);
    return 1;
  }
  printf("data registry tests passed\n");
  return 0;
}
