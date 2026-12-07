#include "./serial.h"

#include <string.h>

#include "../config/ConfigStore.h"
#include "../setup/serialSetup.h"
#include "../tasks/tasks.h"
#include "../webserver/webserver.h"

SerialPort serialPort = {KEY_SERIALPORT, CMD_GET, 0, 1, 9600, 8, 0, 1, 0, 0, 0, 0, 0, {}, {}};

static bool uartStarted = false;
static uint8_t rxBuffer[SERIAL_BUFFER];
static uint16_t rxLen = 0;
static uint32_t lastRxMs = 0;

static uint32_t serialConfig() {
  if (serialPort.parity == 1) return (serialPort.stopBits == 2) ? SERIAL_8E2 : SERIAL_8E1;
  if (serialPort.parity == 2) return (serialPort.stopBits == 2) ? SERIAL_8O2 : SERIAL_8O1;
  return (serialPort.stopBits == 2) ? SERIAL_8N2 : SERIAL_8N1;
}

static bool validBaud(uint32_t baud) {
  switch (baud) {
    case 1200:
    case 2400:
    case 4800:
    case 9600:
    case 19200:
    case 38400:
    case 57600:
    case 115200:
      return true;
    default:
      return false;
  }
}

static void sanitize() {
  if (!validBaud(serialPort.baud)) serialPort.baud = 9600;
  if (serialPort.parity > 2) serialPort.parity = 0;
  if (serialPort.stopBits != 1 && serialPort.stopBits != 2) serialPort.stopBits = 1;
  serialPort.dataBits = 8;
  if (serialPort.enabled > 1) serialPort.enabled = 1;
  serialPort.flags &= 0x07;
  serialPort.rxLen = 0;
  serialPort.txLen = 0;
}

static void saveConfig() {
  serialPort.key = KEY_SERIALPORT;
  const TConfigStatus status =
      configStore.write("serial", &serialPort, sizeof(serialPort), CONFIG_SERIAL_VERSION);
#if VUESP_LOG_LEVEL >= 1
  if (status != TConfigStatus::Ok) {
    Serial.printf("[config] serial write: %d\n", (int)status);
  }
#endif
}

static void startUart() {
  if (uartStarted) Serial2.end();
  // Do not call pinMode() on the UART RX pin after Serial2.begin():
  // it overrides the GPIO matrix route and RX stops working.
  Serial2.begin(serialPort.baud, serialConfig(), SERIAL_RX_PIN, SERIAL_TX_PIN);
  uartStarted = true;
  serialPort.status = 1;
  rxLen = 0;
  lastRxMs = millis();
}

static void stopUart() {
  if (uartStarted) Serial2.end();
  uartStarted = false;
  serialPort.status = 0;
  rxLen = 0;
}

static void sendSerial() {
  if (wsClientCount() == 0) return;
  wsSendAll((uint8_t*)&serialPort, sizeof(serialPort));
}

static uint16_t read16(const uint8_t* data) {
  return (uint16_t)data[0] | ((uint16_t)data[1] << 8);
}

static uint32_t read32(const uint8_t* data) {
  return (uint32_t)data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16) |
         ((uint32_t)data[3] << 24);
}

void onWsEventSerial(void* arg, uint8_t* data, size_t len, uint32_t clientId, uint8_t task) {
  if (!arg || !data || task != KEY_SERIALPORT) return;
  AwsFrameInfo* info = (AwsFrameInfo*)arg;
  if (info->len != sizeof(serialPort) || len < sizeof(serialPort)) return;

  const uint8_t command = data[1];

  if (command == CMD_SET) {
    serialPort.enabled = data[3] ? 1 : 0;
    serialPort.baud = read32(data + 4);
    serialPort.dataBits = data[8];
    serialPort.parity = data[9];
    serialPort.stopBits = data[10];
    serialPort.flags = data[11];
  } else if (command == CMD_WRITE) {
    uint16_t txLen = read16(data + 22);
    if (txLen > sizeof(serialPort.tx)) txLen = sizeof(serialPort.tx);
    serialPort.txLen = txLen;
    memcpy(serialPort.tx, data + 152, txLen);
  }

  serialPort.command = command;
  tasks[KEY_SERIALPORT] = 1;
}

// Serial commands on the SERIAL port: while a line starts with the VUESP: prefix
// the device answers it on the same port, everything else stays transparent.
static char vuespLine[64];
static uint8_t vuespLen = 0;
static bool vuespCandidate = true;

static void feedVuespCommand(uint8_t value) {
  if (value == '\r' || value == '\n') {
    if (vuespCandidate && vuespLen > 6) {
      vuespLine[vuespLen] = '\0';
      handleVuespCommand(vuespLine, Serial2);
    }
    vuespLen = 0;
    vuespCandidate = true;
    return;
  }

  if (!vuespCandidate) return;
  if (vuespLen >= sizeof(vuespLine) - 1) {
    vuespCandidate = false;
    vuespLen = 0;
    return;
  }

  vuespLine[vuespLen++] = (char)value;
  if (vuespLen <= 6 && strncmp(vuespLine, "VUESP:", vuespLen) != 0) vuespCandidate = false;
}

void setupSerial() {
  const TConfigStatus status =
      configStore.read("serial", &serialPort, sizeof(serialPort), CONFIG_SERIAL_VERSION);
  if (status != TConfigStatus::Ok) {
    serialPort.key = KEY_SERIALPORT;
    serialPort.command = CMD_GET;
    serialPort.status = 0;
    serialPort.enabled = 1;
    serialPort.baud = 9600;
    serialPort.dataBits = 8;
    serialPort.parity = 0;
    serialPort.stopBits = 1;
    serialPort.flags = 0;
    serialPort.rxCount = 0;
    serialPort.txCount = 0;
  }
  sanitize();
  if (serialPort.enabled) {
    startUart();
  } else {
    stopUart();
  }
}

void loopSerial(uint32_t now) {
  if (uartStarted) {
    uint8_t chunk = 0;
    while (Serial2.available() > 0 && chunk < 64) {
      const int value = Serial2.read();
      if (value < 0) break;
      feedVuespCommand((uint8_t)value);
      if (rxLen < sizeof(rxBuffer)) {
        rxBuffer[rxLen++] = (uint8_t)value;
      }
      lastRxMs = now;
      chunk++;
    }

    if (rxLen > 0 && (now - lastRxMs >= 50 || rxLen >= sizeof(rxBuffer))) {
      memcpy(serialPort.rx, rxBuffer, rxLen);
      serialPort.rxLen = rxLen;
      serialPort.rxCount += rxLen;
      rxLen = 0;
      serialPort.command = CMD_READ;
      sendSerial();
    }
  }

  if (!tasks[KEY_SERIALPORT]) return;
  tasks[KEY_SERIALPORT] = 0;

  switch (serialPort.command) {
    case CMD_SET:
      sanitize();
      saveConfig();
      if (serialPort.enabled) {
        startUart();
      } else {
        stopUart();
      }
      break;
    case CMD_RESTORE:
      serialPort.enabled = 1;
      serialPort.baud = 9600;
      serialPort.parity = 0;
      serialPort.stopBits = 1;
      serialPort.flags = 0;
      sanitize();
      saveConfig();
      startUart();
      break;
    case CMD_WRITE:
      if (uartStarted && serialPort.txLen > 0) {
        const uint16_t length = serialPort.txLen;
        Serial2.write(serialPort.tx, length);
        Serial2.flush();
        serialPort.txCount += length;
      }
      serialPort.txLen = 0;
      break;
    default:
      break;
  }

  serialPort.status = uartStarted ? 1 : 0;
  sendSerial();
}
