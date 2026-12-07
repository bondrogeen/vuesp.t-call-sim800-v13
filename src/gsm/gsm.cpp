#include "./gsm.h"

#include <cstring>

#include "../const/features.h"
#include "../webserver/webserver.h"
#if VUESP_SCRIPT
#include "../runner/bytecode/BytecodeService.h"
#endif

namespace {

constexpr uint8_t kPinPower = 23;   // MODEM POWER
constexpr uint8_t kPinPwrKey = 4;   // MODEM PWRKEY
constexpr uint8_t kPinReset = 5;    // MODEM RST
constexpr uint8_t kPinRx = 26;      // ESP32 RX <- modem TX
constexpr uint8_t kPinTx = 27;      // ESP32 TX -> modem RX

constexpr uint8_t kInboxMax = 16;
constexpr uint8_t kTextMax = 160;
constexpr uint8_t kNumberMax = 19;
constexpr uint8_t kLineMax = 255;

HardwareSerial serialAt(2);

Gsm gsm = {KEY_GSM, MODEM_STATE_OFF, -1, 0, 0, 0, 0, GSM_CMD_NONE, ""};

struct SmsEntry {
  bool used;
  bool read;
  uint32_t at;
  char number[kNumberMax + 1];
  char text[kTextMax + 1];
};

SmsEntry inbox[kInboxMax];
uint8_t smsCount = 0;

enum AtTask : uint8_t {
  AT_NONE = 0,
  AT_INIT,
  AT_STATUS,
  AT_SEND,
  AT_READ,
  AT_DELETE
};

AtTask atTask = AT_NONE;
uint8_t atStep = 0;
uint8_t statusStep = 0;
uint32_t atStarted = 0;
uint32_t atTimeout = 0;
bool cmgrActive = false;
bool cmgrUnread = false;
char cmgrNumber[kNumberMax + 1];
int pendingReadIndex = -1;
int simReadIndex = -1;
uint8_t sendStage = 0;
uint32_t powerStarted = 0;
uint8_t powerPhase = 0;
bool powerOffPending = false;
uint32_t lastStatus = 0;
uint32_t lastPublish = 0;

struct SendJob {
  bool active;
  char number[kNumberMax + 1];
  char text[kTextMax + 1];
};
SendJob sendJob = {false, "", ""};

char lineBuf[kLineMax + 1];
uint16_t lineLen = 0;

static void publishStatus() {
  gsm.key = KEY_GSM;
  gsm.command = GSM_CMD_NONE;
  wsSendAll((uint8_t*)&gsm, sizeof(gsm));
  lastPublish = millis();
}

static uint8_t usedCount() {
  uint8_t count = 0;
  for (uint8_t i = 0; i < kInboxMax; i++) {
    if (inbox[i].used) count++;
  }
  return count;
}

static uint8_t unreadCount() {
  uint8_t count = 0;
  for (uint8_t i = 0; i < kInboxMax; i++) {
    if (inbox[i].used && !inbox[i].read) count++;
  }
  return count;
}

static void sanitizeText(char* out, const char* in, size_t maxLen) {
  size_t j = 0;
  for (size_t i = 0; in && in[i] && j < maxLen; i++) {
    const unsigned char ch = (unsigned char)in[i];
    out[j++] = (ch >= 32 && ch <= 126) ? (char)ch : '?';
  }
  out[j] = 0;
}

static void copyBounded(char* out, const char* in, size_t maxLen) {
  if (!in) {
    out[0] = 0;
    return;
  }
  strncpy(out, in, maxLen);
  out[maxLen] = 0;
}

static void sendLine(const char* cmd) {
  serialAt.print(cmd);
  serialAt.write('\r');
}

static const char* initCommand(uint8_t step) {
  switch (step) {
    case 0:
      return "AT";
    case 1:
      return "ATE0";
    case 2:
      return "AT+CPIN?";
    case 3:
      return "AT+CSQ";
    case 4:
      return "AT+CREG?";
    case 5:
      return "AT+COPS?";
    case 6:
      return "AT+CMGF=1";
    case 7:
      return "AT+CSCS=\"GSM\"";
    case 8:
      return "AT+CNMI=2,1,0,0,0";
    default:
      return nullptr;
  }
}

static void startInit() {
  atTask = AT_INIT;
  atStep = 0;
  atStarted = millis();
  atTimeout = 3000;
  gsm.state = MODEM_STATE_BOOT;
  sendLine(initCommand(0));
}

static void startStatus() {
  atTask = AT_STATUS;
  statusStep = 0;
  atStarted = millis();
  atTimeout = 2000;
  sendLine("AT+CSQ");
}

static void finishAt() {
  atTask = AT_NONE;
  atStarted = 0;
  atTimeout = 0;
}

static void startSend() {
  if (!sendJob.active || atTask != AT_NONE) return;
  char cmd[48];
  snprintf(cmd, sizeof(cmd), "AT+CMGS=\"%s\"", sendJob.number);
  sendLine(cmd);
  atTask = AT_SEND;
  sendStage = 1;
  atStarted = millis();
  atTimeout = 10000;
}

static void startRead(int index) {
  if (index < 0 || atTask != AT_NONE) return;
  char cmd[32];
  snprintf(cmd, sizeof(cmd), "AT+CMGR=%d", index);
  sendLine(cmd);
  simReadIndex = index;
  atTask = AT_READ;
  atStarted = millis();
  atTimeout = 5000;
}

static void queueSend(const char* number, const char* text) {
  if (sendJob.active || gsm.state != MODEM_STATE_READY) return;
  sanitizeText(sendJob.number, number ? number : "", kNumberMax);
  sanitizeText(sendJob.text, text ? text : "", kTextMax);
  sendJob.active = sendJob.number[0] != 0;
  if (sendJob.active && atTask == AT_NONE) startSend();
}

static int8_t storeSms(const char* number, const char* text, bool read) {
  int slot = -1;
  for (uint8_t i = 0; i < kInboxMax; i++) {
    if (!inbox[i].used) {
      slot = i;
      break;
    }
  }
  if (slot < 0) {
    uint32_t oldest = 0xFFFFFFFF;
    for (uint8_t i = 0; i < kInboxMax; i++) {
      if (inbox[i].at < oldest) {
        oldest = inbox[i].at;
        slot = i;
      }
    }
  }
  if (slot < 0) return -1;

  SmsEntry& entry = inbox[slot];
  entry.used = true;
  entry.read = read;
  entry.at = millis();
  sanitizeText(entry.number, number ? number : "", kNumberMax);
  sanitizeText(entry.text, text ? text : "", kTextMax);
  smsCount = usedCount();
  gsm.unread = unreadCount();
  publishStatus();
#if VUESP_SCRIPT
  int32_t params[1] = {(int32_t)slot};
  bytecodeService.vm().emitEvent(11, 1, params);
#endif
  return (int8_t)slot;
}

static void handleOk() {
  switch (atTask) {
    case AT_INIT:
      atStep++;
      if (atStep == 3) gsm.state = MODEM_STATE_NETWORK;
      if (const char* next = initCommand(atStep)) {
        sendLine(next);
        atStarted = millis();
        atTimeout = 3000;
      } else {
        gsm.state = MODEM_STATE_READY;
        gsm.powered = 1;
        finishAt();
        publishStatus();
      }
      break;
    case AT_STATUS:
      statusStep++;
      if (statusStep == 1) {
        sendLine("AT+CREG?");
      } else if (statusStep == 2) {
        sendLine("AT+COPS?");
      } else {
        finishAt();
        publishStatus();
      }
      atStarted = millis();
      break;
    case AT_SEND:
      if (sendStage == 2) {
        sendJob.active = false;
        sendStage = 0;
        finishAt();
        publishStatus();
      }
      break;
    case AT_READ:
      if (simReadIndex >= 0) {
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "AT+CMGD=%d", simReadIndex);
        sendLine(cmd);
        atTask = AT_DELETE;
        atStarted = millis();
        atTimeout = 3000;
      } else {
        finishAt();
      }
      break;
    case AT_DELETE:
      simReadIndex = -1;
      finishAt();
      break;
    default:
      finishAt();
      break;
  }
}

static void handleError() {
  if (atTask == AT_SEND) {
    sendJob.active = false;
    sendStage = 0;
  }
  if (atTask == AT_INIT) {
    gsm.state = MODEM_STATE_ERROR;
  }
  finishAt();
  publishStatus();
}

static void parseQuoted(const char* line, uint8_t index, char* out, size_t maxLen) {
  out[0] = 0;
  uint8_t field = 0;
  bool quoted = false;
  size_t j = 0;
  for (const char* p = line; *p; p++) {
    if (*p == '"') {
      if (quoted) {
        quoted = false;
        if (field == index) break;
        field++;
        j = 0;
      } else {
        quoted = true;
        if (field == index) j = 0;
      }
      continue;
    }
    if (quoted && field == index && j < maxLen) out[j++] = *p;
  }
  out[j < maxLen ? j : maxLen] = 0;
}

static void parseStatusLine(const char* line) {
  if (strncmp(line, "+CSQ:", 5) == 0) {
    int value = -1;
    if (sscanf(line + 5, " %d", &value) == 1) gsm.csq = (int8_t)value;
  } else if (strncmp(line, "+CREG:", 6) == 0) {
    int n = 0;
    int stat = 0;
    if (sscanf(line + 6, " %d,%d", &n, &stat) == 2) {
      gsm.reg = (uint8_t)stat;
      if (stat == 1 || stat == 5) gsm.state = MODEM_STATE_NETWORK;
    }
  } else if (strncmp(line, "+COPS:", 6) == 0) {
    char op[24] = "";
    parseQuoted(line + 6, 0, op, sizeof(op) - 1);
    copyBounded(gsm.operatorName, op, sizeof(gsm.operatorName) - 1);
  } else if (strncmp(line, "+CPIN:", 6) == 0) {
    gsm.sim = strstr(line, "READY") ? 1 : 0;
    if (gsm.sim) gsm.state = MODEM_STATE_SIM;
  }
}

static void handleLine(char* line) {
  if (line[0] == 0) return;

  if (strncmp(line, "+CMTI:", 6) == 0) {
    int index = -1;
    const char* comma = strchr(line, ',');
    if (comma && sscanf(comma + 1, " %d", &index) == 1) {
      pendingReadIndex = index;
      if (gsm.state == MODEM_STATE_READY && atTask == AT_NONE) startRead(index);
    }
    return;
  }

  if (strncmp(line, "+CMGR:", 6) == 0) {
    cmgrActive = true;
    cmgrUnread = strstr(line, "UNREAD") != nullptr;
    parseQuoted(line, 0, cmgrNumber, sizeof(cmgrNumber) - 1);
    return;
  }

  if (cmgrActive) {
    storeSms(cmgrNumber, line, !cmgrUnread);
    cmgrActive = false;
    return;
  }

  if (line[0] == '>') {
    if (atTask == AT_SEND && sendStage == 1) {
      serialAt.print(sendJob.text);
      serialAt.write(0x1A);
      sendStage = 2;
      atStarted = millis();
    }
    return;
  }

  if (strcmp(line, "OK") == 0) {
    handleOk();
    return;
  }

  if (strcmp(line, "ERROR") == 0 || strstr(line, "+CMS ERROR") != nullptr) {
    handleError();
    return;
  }

  if (line[0] == '+') parseStatusLine(line);
}

static void feedChar(char ch) {
  if (ch == '\r') return;
  if (ch == '\n') {
    lineBuf[lineLen] = 0;
    if (lineLen) handleLine(lineBuf);
    lineLen = 0;
    return;
  }
  if (lineLen < kLineMax) lineBuf[lineLen++] = ch;
}

static void powerOn() {
  gsm.powered = 1;
  gsm.state = MODEM_STATE_POWERING;
  gsm.csq = -1;
  gsm.sim = 0;
  gsm.reg = 0;
  powerOffPending = false;
  powerPhase = 0;
  powerStarted = millis();
  digitalWrite(kPinPower, HIGH);
  digitalWrite(kPinPwrKey, HIGH);
  publishStatus();
}

static void powerOff() {
  gsm.powered = 0;
  powerOffPending = true;
  powerStarted = millis();
  powerPhase = 0;
  digitalWrite(kPinPwrKey, HIGH);
  finishAt();
  sendJob.active = false;
  sendStage = 0;
  publishStatus();
}

static void updatePower(uint32_t now) {
  if (gsm.powered) {
    if (gsm.state == MODEM_STATE_POWERING) {
      if (powerPhase == 0 && now - powerStarted > 1200) {
        digitalWrite(kPinPwrKey, LOW);
        powerPhase = 1;
        powerStarted = now;
      } else if (powerPhase == 1 && now - powerStarted > 5000) {
        startInit();
      }
    }
    return;
  }

  if (powerOffPending) {
    if (powerPhase == 0 && now - powerStarted > 1500) {
      digitalWrite(kPinPwrKey, LOW);
      digitalWrite(kPinPower, LOW);
      powerPhase = 1;
      gsm.state = MODEM_STATE_OFF;
      powerOffPending = false;
      publishStatus();
    }
  }
}

static void updateReads() {
  if (pendingReadIndex >= 0 && gsm.state == MODEM_STATE_READY && atTask == AT_NONE) {
    const int index = pendingReadIndex;
    pendingReadIndex = -1;
    startRead(index);
  }
}

static void updateStatus(uint32_t now) {
  if (gsm.state == MODEM_STATE_READY && atTask == AT_NONE && !sendJob.active && now - lastStatus > 10000) {
    lastStatus = now;
    startStatus();
  }
  if (now - lastPublish > 5000) publishStatus();
}

static void updateTimeout(uint32_t now) {
  if (atTask != AT_NONE && atTimeout && now - atStarted > atTimeout) {
    handleError();
  }
}

#if VUESP_SCRIPT
static bool paramString(const Value& value, char* out, size_t maxLen) {
  if (value.type != VAL_STRING || !value.stringVal.data) {
    out[0] = 0;
    return false;
  }
  uint8_t len = value.stringVal.len;
  if (len > maxLen) len = (uint8_t)maxLen;
  memcpy(out, value.stringVal.data, len);
  out[len] = 0;
  return true;
}

static uint16_t paramUint(const Value& value) {
  if (value.type == VAL_UINT) return (uint16_t)value.uintVal;
  if (value.type == VAL_INT && value.intVal > 0) return (uint16_t)value.intVal;
  return 0;
}

static bool smsSendHandler(uint8_t paramCount, const Value* params, Value& result, void*) {
  char number[kNumberMax + 1];
  char text[kTextMax + 1];
  if (paramCount < 2 || !paramString(params[0], number, kNumberMax) ||
      !paramString(params[1], text, kTextMax)) {
    result.type = VAL_INT;
    result.intVal = -3;
    return true;
  }
  if (gsm.state != MODEM_STATE_READY) {
    result.type = VAL_INT;
    result.intVal = -1;
    return true;
  }
  if (sendJob.active) {
    result.type = VAL_INT;
    result.intVal = -2;
    return true;
  }
  queueSend(number, text);
  result.type = VAL_INT;
  result.intVal = 0;
  return true;
}

static bool smsCountHandler(uint8_t, const Value*, Value& result, void*) {
  result.type = VAL_UINT;
  result.uintVal = usedCount();
  return true;
}

static char smsReadBuf[kTextMax + 1];

static bool smsReadHandler(uint8_t paramCount, const Value* params, Value& result, void*) {
  smsReadBuf[0] = 0;
  if (paramCount >= 1) {
    const uint16_t index = paramUint(params[0]);
    if (index < kInboxMax && inbox[index].used) copyBounded(smsReadBuf, inbox[index].text, kTextMax);
  }
  result.type = VAL_STRING;
  result.stringVal.data = smsReadBuf;
  result.stringVal.len = (uint8_t)strlen(smsReadBuf);
  return true;
}

static bool gsmCsqHandler(uint8_t, const Value*, Value& result, void*) {
  result.type = VAL_INT;
  result.intVal = gsm.csq;
  return true;
}

static bool gsmRegHandler(uint8_t, const Value*, Value& result, void*) {
  result.type = VAL_INT;
  result.intVal = gsm.reg;
  return true;
}

static bool gsmPowerHandler(uint8_t paramCount, const Value* params, Value& result, void*) {
  if (paramCount >= 1 && paramUint(params[0])) {
    if (!gsm.powered) powerOn();
  } else if (gsm.powered) {
    powerOff();
  }
  result.type = VAL_INT;
  result.intVal = gsm.powered ? 1 : 0;
  return true;
}
#endif

static void sendInbox() {
  GsmSms message = {};
  message.key = KEY_GSMSMS;
  message.command = GSM_CMD_NONE;
  message.total = usedCount();
  for (uint8_t i = 0; i < kInboxMax; i++) {
    if (!inbox[i].used) continue;
    message.index = i;
    message.read = inbox[i].read ? 1 : 0;
    copyBounded(message.number, inbox[i].number, sizeof(message.number) - 1);
    copyBounded(message.text, inbox[i].text, sizeof(message.text) - 1);
    wsSendAll((uint8_t*)&message, sizeof(message));
  }
}

}  // namespace

void setupGsm() {
  pinMode(kPinPower, OUTPUT);
  pinMode(kPinPwrKey, OUTPUT);
  pinMode(kPinReset, OUTPUT);
  digitalWrite(kPinPower, LOW);
  digitalWrite(kPinPwrKey, LOW);
  digitalWrite(kPinReset, HIGH);

  serialAt.begin(115200, SERIAL_8N1, kPinRx, kPinTx);

  gsm.key = KEY_GSM;
  gsm.state = MODEM_STATE_OFF;
  gsm.csq = -1;
  gsm.powered = 0;
  gsm.command = GSM_CMD_NONE;
  gsm.operatorName[0] = 0;

#if VUESP_SCRIPT
  bytecodeService.vm().registerFunction(30, smsSendHandler);
  bytecodeService.vm().registerFunction(31, smsCountHandler);
  bytecodeService.vm().registerFunction(32, smsReadHandler);
  bytecodeService.vm().registerFunction(33, gsmCsqHandler);
  bytecodeService.vm().registerFunction(34, gsmRegHandler);
  bytecodeService.vm().registerFunction(35, gsmPowerHandler);
#endif
}

void loopGsm(uint32_t now) {
  while (serialAt.available()) feedChar((char)serialAt.read());

  updatePower(now);
  updateReads();
  if (sendJob.active && atTask == AT_NONE && gsm.state == MODEM_STATE_READY) startSend();
  updateTimeout(now);
  updateStatus(now);
}

void onWsEventGsm(void*, uint8_t* data, size_t len, uint32_t, uint8_t task) {
  if (task == KEY_GSM && len == sizeof(Gsm)) {
    Gsm incoming;
    memcpy(&incoming, data, sizeof(incoming));
    if (incoming.command == GSM_CMD_POWER) {
      if (incoming.powered && !gsm.powered) powerOn();
      else if (!incoming.powered && gsm.powered) powerOff();
    }
    publishStatus();
    return;
  }

  if (task == KEY_GSMSMS && len == sizeof(GsmSms)) {
    GsmSms incoming;
    memcpy(&incoming, data, sizeof(incoming));
    incoming.number[sizeof(incoming.number) - 1] = 0;
    incoming.text[sizeof(incoming.text) - 1] = 0;

    switch (incoming.command) {
      case GSM_CMD_SEND:
        queueSend(incoming.number, incoming.text);
        break;
      case GSM_CMD_DELETE:
        if (incoming.index < kInboxMax && inbox[incoming.index].used) {
          inbox[incoming.index].used = false;
          smsCount = usedCount();
          gsm.unread = unreadCount();
          publishStatus();
        }
        break;
      case GSM_CMD_CLEAR:
        memset(inbox, 0, sizeof(inbox));
        smsCount = 0;
        gsm.unread = 0;
        publishStatus();
        break;
      case GSM_CMD_GET_ALL:
        for (uint8_t i = 0; i < kInboxMax; i++) {
          if (inbox[i].used) inbox[i].read = true;
        }
        gsm.unread = 0;
        publishStatus();
        sendInbox();
        break;
      default:
        break;
    }
  }
}
