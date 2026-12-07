#include "./gpio.h"

#include "../config/ConfigStore.h"
#include "../const/features.h"
#include "../generated/gpioConfig.h"
#if VUESP_SCRIPT
#include "../runner/bytecode/BytecodeService.h"
#endif

#if defined(ESP8266)
Port ports[6] = {
    {KEY_PORT, 4, 0, PORT_INPUT_PULLUP, GPIO_INTERRUPT_CHANGE, PORT_ALL_NOT_DAC_AND_ADC, GPIO_DISABLED_OFF, GPIO_EVENT_ON},
    {KEY_PORT, 5, 0, PORT_INPUT_PULLUP, GPIO_INTERRUPT_CHANGE, PORT_ALL_NOT_DAC_AND_ADC, GPIO_DISABLED_OFF, GPIO_EVENT_ON},
    {KEY_PORT, 12, 0, PORT_OUTPUT, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC_AND_ADC, GPIO_DISABLED_OFF},
    {KEY_PORT, 13, 255, PORT_PWM, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC_AND_ADC, GPIO_DISABLED_OFF},
    {KEY_PORT, 14, 0, PORT_PWM, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC_AND_ADC, GPIO_DISABLED_OFF},
    {KEY_PORT, 17, 0, PORT_ADC, GPIO_INTERRUPT_OFF, PORT_ADC, GPIO_DISABLED_ON},
};
#elif defined(ARDUINO_ESP32C3_DEV)
Port ports[5] = {
    {KEY_PORT, 0, 0, PORT_PWM, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC, GPIO_DISABLED_ON},
    {KEY_PORT, 1, 0, PORT_PWM, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC, GPIO_DISABLED_ON},
    {KEY_PORT, 2, 0, PORT_PWM, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC, GPIO_DISABLED_ON},
    {KEY_PORT, 3, 0, PORT_PWM, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC, GPIO_DISABLED_ON},
    {KEY_PORT, 4, 0, PORT_PWM, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC, GPIO_DISABLED_ON},
};
#elif defined(ESP32)
// LilyGo T-Call SIM800 V1.3:
//   GPIO4/5/23 and GPIO26/27 belong to the SIM800 modem,
//   GPIO21/22 are the IP5306 I2C bus. They stay in the service list.
//   GPIO34/35/36/39 are input-only ADC pins; GPIO35 may be battery sense.
Port ports[15] = {
    {KEY_PORT, 2, 0, PORT_OUTPUT, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC_AND_ADC, GPIO_DISABLED_OFF},
    {KEY_PORT, 4, 0, PORT_NONE, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC_AND_ADC, GPIO_DISABLED_ON},
    {KEY_PORT, 5, 0, PORT_NONE, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC_AND_ADC, GPIO_DISABLED_ON},
    {KEY_PORT, 15, 0, PORT_INPUT_PULLUP, GPIO_INTERRUPT_CHANGE, PORT_ALL_NOT_DAC_AND_ADC, GPIO_DISABLED_OFF, GPIO_EVENT_ON},
    {KEY_PORT, 21, 0, PORT_NONE, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC_AND_ADC, GPIO_DISABLED_ON},
    {KEY_PORT, 22, 0, PORT_NONE, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC_AND_ADC, GPIO_DISABLED_ON},
    {KEY_PORT, 23, 0, PORT_NONE, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC_AND_ADC, GPIO_DISABLED_ON},
    {KEY_PORT, 26, 0, PORT_NONE, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC_AND_ADC, GPIO_DISABLED_ON},
    {KEY_PORT, 27, 0, PORT_NONE, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC_AND_ADC, GPIO_DISABLED_ON},
    {KEY_PORT, 32, 0, PORT_INPUT, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC_AND_ADC, GPIO_DISABLED_OFF},
    {KEY_PORT, 33, 0, PORT_INPUT, GPIO_INTERRUPT_OFF, PORT_ALL_NOT_DAC_AND_ADC, GPIO_DISABLED_OFF},
    {KEY_PORT, 34, 0, PORT_ADC, GPIO_INTERRUPT_OFF, PORT_ADC, GPIO_DISABLED_OFF},
    {KEY_PORT, 35, 0, PORT_ADC, GPIO_INTERRUPT_OFF, PORT_ADC, GPIO_DISABLED_OFF},
    {KEY_PORT, 36, 0, PORT_ADC, GPIO_INTERRUPT_OFF, PORT_ADC, GPIO_DISABLED_OFF},
    {KEY_PORT, 39, 0, PORT_ADC, GPIO_INTERRUPT_OFF, PORT_ADC, GPIO_DISABLED_OFF},
};
#endif

struct OneWireBus {
  OneWire* wire;
  uint8_t gpio;
};

OneWireBus oneWireBuses[MAX_ONEWIRE_BUSES];
uint8_t oneWireCount = 0;
uint16_t dallasCount = 0;
Fade fade;

// Future OneWire expansion: keep temperature in ds(), but add a driver
// registry by family code for other devices (DS2438 humidity, DS2408/DS2413
// PIO, DS2450 ADC). Planned API: ow(id, field) / owSet(id, field, value).
// See DOCS.md and the OneWire discussion in the workspace.

int ports_len = sizeof(ports) / sizeof(ports[0]);

static constexpr size_t PORTS_MAX = sizeof(ports) / sizeof(ports[0]);

struct PortsBlob {
  uint8_t count;
  Port ports[PORTS_MAX];
} __attribute__((packed));

static PortsBlob portsBlob;

static void sanitizePort(Port& port) {
  port.command = 0;
  port.isPressed = 0;
  port.count = 0;
  port.empty = 0;
  port.valueOld = 0;
  port.pressStart = 0;
}

volatile uint8_t btnStatus = 0;
uint8_t timeDebounce = 0;
uint32_t debounce = 0;
uint32_t lastLoopInterrupt = 0;
uint32_t lastTimeGPIO = 0;
uint32_t lastTimeADC = 0;
uint32_t isADC = 0;

void ICACHE_RAM_ATTR btnIsr() {
  btnStatus = 1;
}

uint8_t pinModeOf(uint8_t mode) {
  switch (mode) {
    case PORT_OUTPUT:
      return OUTPUT;
    case PORT_INPUT_PULLUP:
      return INPUT_PULLUP;
    case PORT_OUTPUT_OPEN_DRAIN:
      return OUTPUT_OPEN_DRAIN;
    default:
      return INPUT;
  }
}

void initGPIO() {
  for (uint8_t i = 0; i < oneWireCount; i++) {
    delete oneWireBuses[i].wire;
    oneWireBuses[i].wire = nullptr;
  }
  oneWireCount = 0;
  dallasCount = 0;

  for (uint8_t i = 0; i < ports_len; i++) {
    if (ports[i].mode == PORT_NONE) continue;
    if (ports[i].mode == PORT_ONEWIRE) {
      if (oneWireCount >= MAX_ONEWIRE_BUSES) {
#if VUESP_LOG_LEVEL >= 1
        Serial.printf("[onewire] too many buses, skip gpio %u\n", (unsigned)ports[i].gpio);
#endif
        continue;
      }
      oneWireBuses[oneWireCount].wire = new OneWire(ports[i].gpio);
      oneWireBuses[oneWireCount].gpio = ports[i].gpio;
      oneWireCount++;
      continue;
    }
    if (ports[i].mode == PORT_PWM) {
      pinMode(ports[i].gpio, OUTPUT);
      analogWrite(ports[i].gpio, ports[i].value);
    } else if (ports[i].mode == PORT_ADC) {
      pinMode(ports[i].gpio, INPUT);
      ports[i].value = analogRead(ports[i].gpio);
      isADC = 1;
    } else if (ports[i].mode == PORT_DAC) {
#if defined(ESP32) && !defined(ARDUINO_ESP32C3_DEV)
      dacWrite(ports[i].gpio, ports[i].value);
#endif
    } else {
      pinMode(ports[i].gpio, pinModeOf(ports[i].mode));
      if (ports[i].mode == PORT_OUTPUT || ports[i].mode == PORT_OUTPUT_OPEN_DRAIN) digitalWrite(ports[i].gpio, ports[i].value);

      ports[i].value = digitalRead(ports[i].gpio);
      ports[i].valueOld = ports[i].value;
      if ((ports[i].mode == PORT_INPUT || ports[i].mode == PORT_INPUT_PULLUP) && ports[i].interrupt) {
        attachInterrupt(digitalPinToInterrupt(ports[i].gpio), btnIsr, ports[i].interrupt);
      }
    }
  }
}

void getAll() {
  for (int i = 0; i < ports_len; i++) {
    if (ports[i].mode == PORT_NONE) {
      wsSendAll((uint8_t*)&ports[i], sizeof(ports[i]));
      continue;
    }
    if (ports[i].mode == PORT_PWM || ports[i].mode == PORT_ONEWIRE || ports[i].mode == PORT_DAC) {
    } else if (ports[i].mode == PORT_ADC) {
      ports[i].value = analogRead(ports[i].gpio);
    } else {
      ports[i].value = digitalRead(ports[i].gpio);
    }
    wsSendAll((uint8_t*)&ports[i], sizeof(ports[i]));
  }
}

void getADC() {
  for (int i = 0; i < ports_len; i++) {
    if (ports[i].mode == PORT_ADC) {
      ports[i].value = analogRead(ports[i].gpio);
      wsSendAll((uint8_t*)&ports[i], sizeof(ports[i]));
    }
  }
}

void updatePort() {
  for (int i = 0; i < ports_len; i++) {
    if (ports[i].gpio == port.gpio) {
      ports[i] = port;
    }
  }
  wsSendAll((uint8_t*)&port, sizeof(port));
}

void updatePort(uint8_t gpio, uint16_t value) {
  for (int i = 0; i < ports_len; i++) {
    if (ports[i].gpio == gpio) {
      ports[i].value = value;
      port = ports[i];
    }
  }
  wsSendAll((uint8_t*)&port, sizeof(port));
}

void setValue(uint8_t gpio, uint16_t value, uint8_t mode) {
  if (mode == PORT_PWM) {
    analogWrite(gpio, value);
  } else {
    if (!(mode == PORT_INPUT || mode == PORT_INPUT_PULLUP)) digitalWrite(gpio, value);
  }
}

void setValue(uint8_t gpio, uint16_t value) {
  for (int i = 0; i < ports_len; i++) {
    if (ports[i].gpio == gpio) {
      setValue(gpio, value, ports[i].mode);
      break;
    }
  }
}

uint16_t getValue(uint8_t gpio, uint16_t& value) {
  for (int i = 0; i < ports_len; i++) {
    if (ports[i].gpio == gpio) {
      value = ports[i].value;
      return true;
    }
  }
  return false;
}

void setValueUpdate() {
  setValue(port.gpio, port.value, port.mode);
  if (port.mode == PORT_PWM || port.mode == PORT_ONEWIRE) {
  } else if (port.mode == PORT_ADC) {
    port.value = analogRead(port.gpio);
  } else if (port.mode == PORT_DAC) {
#if defined(ARDUINO_ESP32C3_DEV)
#elif defined(ESP32)
    dacWrite(port.gpio, port.value);
#endif
  } else {
    port.value = digitalRead(port.gpio);
  }
  updatePort();
}

void loopInterrupt(uint32_t now) {
  for (int i = 0; i < ports_len; i++) {
    if (!(ports[i].mode == PORT_INPUT || ports[i].mode == PORT_INPUT_PULLUP) && !ports[i].interrupt) continue;
    uint32_t time = now - ports[i].pressStart;
    if (time > REPEAT_START_TIME) {
      if (ports[i].isPressed && ports[i].count == 1) {
        if (ports[i].isButton) {
          deviceGPIO(&ports[i], EVENT_REPEAT);
#if VUESP_SCRIPT
          bytecodeService.vm().emitEvent("btn_r", 2, (int)ports[i].gpio, (int)ports[i].value);
#endif
        }
      } else {
        ports[i].count = 0;
      }
    }
    if (time > LONG_PRESS_TIME && time < REPEAT_START_TIME) {
      if (!ports[i].isPressed && ports[i].count == 1) {
        if (ports[i].isButton) {
          deviceGPIO(&ports[i], EVENT_LONG_PRESS);
#if VUESP_SCRIPT
          bytecodeService.vm().emitEvent("btn_l", 2, (int)ports[i].gpio, (int)ports[i].value);
#endif
        }
        ports[i].count = 0;
      }
    }
    if (time > CLICK_WINDOW) {
      if (!ports[i].isPressed && ports[i].count) {
        if (ports[i].isButton) {
          deviceGPIO(&ports[i], EVENT_CLICK);
#if VUESP_SCRIPT
          bytecodeService.vm().emitEvent("btn_c", 3, (int)ports[i].gpio, (int)ports[i].value,
                                         (int)ports[i].count);
#endif
        }
        ports[i].count = 0;
      }
    }
  }
}

void checkInterrupt(uint32_t now) {
  for (int i = 0; i < ports_len; i++) {
    if (!(ports[i].mode == PORT_INPUT || ports[i].mode == PORT_INPUT_PULLUP) && !ports[i].interrupt) continue;

    port = ports[i];
    port.value = digitalRead(port.gpio);
    if (ports[i].interrupt == GPIO_INTERRUPT_CHANGE && ports[i].value != port.value) {
      ports[i].isPressed = ports[i].valueOld != port.value;
      if (ports[i].isPressed) {
        ports[i].count++;
        ports[i].pressStart = now;
      }
      ports[i].value = port.value;
#if VUESP_SCRIPT
      bytecodeService.vm().emitEvent("btn", 2, (int)ports[i].gpio, (int)ports[i].value);
#endif
      deviceGPIO(&ports[i], EVENT_NONE);
    }
    wsSendAll((uint8_t*)&ports[i], sizeof(ports[i]));
  }
}

static float readTemperature(OneWire* wire, const uint8_t address[8]) {
  if (!wire || !wire->reset()) return -127.0f;

  wire->select(address);
  wire->write(0xBE);
  uint8_t data[9];
  for (uint8_t i = 0; i < sizeof(data); i++) {
    data[i] = (uint8_t)wire->read();
  }
  if (OneWire::crc8(data, 8) != data[8]) return -127.0f;

  const int16_t raw = (int16_t)((uint16_t)data[0] | ((uint16_t)data[1] << 8));

  wire->reset();
  wire->select(address);
  wire->write(0x44, 1);

  // DS18S20 reports 0.5 C steps; DS18B20/DS1822/DS1825 use 1/16 C.
  if (address[0] == 0x10) return (float)raw * 0.5f;
  return (float)raw / 16.0f;
}

void findDallas() {
  if (oneWireCount == 0) {
    dallasCount = 0;
    return;
  }

  uint16_t index = 0;
  Dallas packet = {KEY_DALLAS};
  for (uint8_t bus = 0; bus < oneWireCount; bus++) {
    OneWire* wire = oneWireBuses[bus].wire;
    if (!wire) continue;
    while (wire->search(packet.address) == 1) {
      packet.index = index > 255 ? 255 : (uint8_t)index;
      packet.gpio = oneWireBuses[bus].gpio;
      packet.temp = readTemperature(wire, packet.address);
      wsSendAll((uint8_t*)&packet, sizeof(packet));
      index++;
    }
  }
  dallasCount = index;
}

static int8_t hexNibble(uint8_t value) {
  if (value >= '0' && value <= '9') return (int8_t)(value - '0');
  if (value >= 'a' && value <= 'f') return (int8_t)(value - 'a' + 10);
  if (value >= 'A' && value <= 'F') return (int8_t)(value - 'A' + 10);
  return -1;
}

static bool parseDallasAddress(const uint8_t* text, uint8_t len, uint8_t out[8]) {
  if (!text || len != 16) return false;
  for (uint8_t i = 0; i < 8; i++) {
    const int8_t hi = hexNibble(text[i * 2]);
    const int8_t lo = hexNibble(text[i * 2 + 1]);
    if (hi < 0 || lo < 0) return false;
    out[i] = (uint8_t)((hi << 4) | lo);
  }
  return true;
}

static float readDallasByAddress(const uint8_t address[8]) {
  for (uint8_t bus = 0; bus < oneWireCount; bus++) {
    const float value = readTemperature(oneWireBuses[bus].wire, address);
    if (value != -127.0f) return value;
  }
  return -127.0f;
}

static float readDallasByIndex(uint16_t target) {
  uint16_t index = 0;
  for (uint8_t bus = 0; bus < oneWireCount; bus++) {
    OneWire* wire = oneWireBuses[bus].wire;
    if (!wire) continue;
    uint8_t address[8];
    while (wire->search(address) == 1) {
      if (index == target) {
        const float value = readTemperature(wire, address);
        wire->reset_search();
        return value;
      }
      index++;
    }
  }
  return -127.0f;
}

#if VUESP_SCRIPT
bool dsHandler(uint8_t paramCount, const Value* params, Value& result, void*) {
  float value = -127.0f;
  if (paramCount >= 1) {
    if (params[0].type == VAL_STRING) {
      uint8_t address[8];
      if (parseDallasAddress((const uint8_t*)params[0].stringVal.data,
                             params[0].stringVal.len, address)) {
        value = readDallasByAddress(address);
      }
    } else if (params[0].type == VAL_UINT) {
      value = readDallasByIndex((uint16_t)params[0].uintVal);
    } else if (params[0].type == VAL_INT && params[0].intVal >= 0) {
      value = readDallasByIndex((uint16_t)params[0].intVal);
    }
  }
  result.type = VAL_FLOAT;
  result.floatVal = value;
  return true;
}

bool dsCountHandler(uint8_t, const Value*, Value& result, void*) {
  result.type = VAL_UINT;
  result.uintVal = dallasCount;
  return true;
}
#endif

void stateChangeProvider(uint8_t gpio, uint16_t value) {
  updatePort(gpio, value);
}

bool portProvider(uint8_t gpio, uint8_t action, uint16_t& value) {
  switch (action) {
    case PORT_READ:
      return getValue(gpio, value);
    case PORT_WRITE:
      setValue(gpio, value);
      return true;
  }
  return false;
}

#if VUESP_SCRIPT
bool fadeHandler(uint8_t paramCount, const Value* params, Value& result, void* userData) {
  if (paramCount < 3) return false;
  const uint32_t port = params[0].uintVal;
  const uint32_t value = params[1].uintVal;
  const uint32_t time = params[2].uintVal;
  result.type = VAL_INT;
  result.intVal = fade.start(port, value, time);
  return true;
}
#endif

void setupGPIO() {
#if VUESP_SCRIPT
  bytecodeService.vm().setStateChangeProvider(stateChangeProvider);
  bytecodeService.vm().setPortProvider(portProvider);
  bytecodeService.vm().registerFunction(1, fadeHandler);
  bytecodeService.vm().registerFunction(14, dsHandler);
  bytecodeService.vm().registerFunction(15, dsCountHandler);
#endif

  fade.init(5, 3);
  fade.setDataProvider(portProvider);
  fade.setStateChangeProvider(stateChangeProvider);
}

static void applyPinOverrides() {
  for (uint8_t i = 0; i < kPinOverrideCount; i++) {
    const PinOverride& override = kPinOverrides[i];
    for (int j = 0; j < ports_len; j++) {
      if (ports[j].gpio != override.gpio) continue;
      ports[j].mode = override.mode;
      ports[j].interrupt = override.interrupt;
      ports[j].disabled = override.disabled;
      ports[j].isButton = override.isButton;
      if (override.hasValue) ports[j].value = override.value;
      break;
    }
  }
}

void setupFirstGPIO() {
  applyPinOverrides();
  const TConfigStatus status =
      configStore.read("ports", &portsBlob, sizeof(portsBlob), CONFIG_PORTS_VERSION);
  if (status == TConfigStatus::Ok && portsBlob.count <= PORTS_MAX) {
    for (uint8_t i = 0; i < portsBlob.count; i++) {
      Port saved = portsBlob.ports[i];
      sanitizePort(saved);

      for (int j = 0; j < ports_len; j++) {
        if (ports[j].gpio == saved.gpio) {
          ports[j] = saved;
          break;
        }
      }
    }
  }
#if VUESP_LOG_LEVEL >= 1
  else if (status != TConfigStatus::NotFound) {
    Serial.printf("[config] ports read: %d\n", (int)status);
  }
#endif
  initGPIO();
}

void loopGPIO(uint32_t now) {
  fade.loop();

  if (btnStatus == 1) {
    btnStatus = 2;
    debounce = now;
  }
  if (btnStatus == 2 && now - debounce > timeDebounce) {
    btnStatus = 0;
    checkInterrupt(now);
  }

  if (now - lastLoopInterrupt > REPEAT_INTERVAL) {
    lastLoopInterrupt = now;
    loopInterrupt(now);
  }

  if (now - lastTimeGPIO > 10000) {
    lastTimeGPIO = now;
    if (oneWireCount) {
      findDallas();
    }
  }

  if (isADC && now - lastTimeADC > 5000) {
    lastTimeADC = now;
    getADC();
  }

  if (tasks[KEY_PORT]) {
    if (port.command == CMD_SAVE) {
      portsBlob.count = (uint8_t)ports_len;
      for (int i = 0; i < ports_len; i++) {
        portsBlob.ports[i] = ports[i];
        sanitizePort(portsBlob.ports[i]);
      }
      const TConfigStatus status =
          configStore.write("ports", &portsBlob, 1 + (size_t)ports_len * sizeof(Port),
                            CONFIG_PORTS_VERSION);
#if VUESP_LOG_LEVEL >= 1
      if (status != TConfigStatus::Ok) {
        Serial.printf("[config] ports write: %d\n", (int)status);
      }
#endif
    }
    if (port.command == CMD_SET) setValueUpdate();

    if (port.command == CMD_GET_ALL) getAll();
    if (port.command == CMD_CHANGE) updatePort();
    port.command = 0;
    tasks[KEY_PORT] = 0;
  };
}