#include "./webserver.h"
#include "../gsm/gsm.h"

#include "../const/features.h"
#if VUESP_SCRIPT
#include "../runner/bytecode/BytecodeService.h"
#include "../runner/bytecode/BytecodePack.h"
#include "../runner/bytecode/ScriptProtocol.h"
#endif

#if VUESP_MODBUS
#include "../modbus/modbus.h"
#include "../modbus/modbus_raw.h"
#endif

#if VUESP_SERIAL
#include "../serial/serial.h"
#endif

#if VUESP_SCRIPT
using namespace vuesp::bytecode;
#endif

AsyncWebServer server(80);
AsyncWebSocket ws("/esp");

Ping ping = {KEY_PING};
Progress progress = {KEY_PROGRESS, 5, 0, 0, 0};

uint32_t clientID = 0;
uint32_t lastTime = 0;
uint32_t lastCleanup = 0;
uint32_t lastProgress = 0;

// Upload progress is throttled: a large file must not flood every client with
// a frame per chunk. PING stays at 1 s as the liveness heartbeat.
#define PROGRESS_MIN_INTERVAL_MS 250
#define CLEANUP_INTERVAL_MS 1000

#if VUESP_MODBUS
// Modbus profile and fragmented message buffers: about 14 KB of static RAM,
// so they only exist when the feature is enabled.
static uint8_t profileBuffer[sizeof(ModbusProfile)];
static size_t profileLen = 0;
static bool profileActive = false;
static uint8_t fragmentBuffer[1024];
static size_t fragmentLen = 0;
static uint8_t fragmentTask = 0xFF;
static bool fragmentActive = false;
#endif

static AsyncAuthenticationMiddleware basicAuth;
static AsyncCorsMiddleware cors;

String status(uint8_t state) {
  return (state) ? "{\"state\":true}" : "{\"state\":false}";
}

uint8_t wsClientCount() {
  return (uint8_t)ws.count();
}

void wsSend(uint8_t* message, size_t len) {
  if (message == nullptr || len == 0) return;
  if (clientID && ws.hasClient(clientID)) {
    ws.binary(clientID, message, len);
  }
}

void wsSendAll(uint8_t* message, size_t len) {
  if (message == nullptr || len == 0) return;
  ws.binaryAll(message, len);
}

void wsSendTo(uint32_t id, uint8_t* message, size_t len) {
  if (message == nullptr || len == 0 || id == 0) return;
  if (ws.hasClient(id)) ws.binary(id, message, len);
}

void sendProgress(bool force = false) {
  if (ws.count() == 0) return;

  const uint32_t now = millis();
  if (!force && progress.status == 2 && now - lastProgress < PROGRESS_MIN_INTERVAL_MS) return;

  ws.binaryAll((uint8_t*)&progress, sizeof(progress));
  lastProgress = now;
}

#if VUESP_MODBUS
static void handleWsMessage(const uint8_t* data, size_t len, uint32_t clientId) {
  if (!data || len == 0) return;

  const uint8_t task = data[0];
  if (task > KEY_END) return;

  AwsFrameInfo info = {};
  info.final = 1;
  info.index = 0;
  info.opcode = WS_BINARY;
  info.len = len;

  onWsEventTasks(&info, (uint8_t*)data, len, clientId, task);
  onWsEventDevice(&info, (uint8_t*)data, len, clientId, task);
  onWsEventGsm(&info, (uint8_t*)data, len, clientId, task);
  onWsEventModbus(&info, (uint8_t*)data, len, clientId, task);
  onWsEventModbusProfile(&info, (uint8_t*)data, len, clientId, task);
  onWsEventModbusRaw(&info, (uint8_t*)data, len, clientId, task);
#if VUESP_SERIAL
  onWsEventSerial(&info, (uint8_t*)data, len, clientId, task);
#endif
}

static void handleWsFragment(const AwsFrameInfo* info, const uint8_t* data, size_t len, uint32_t clientId) {
  if (!info || !data || len == 0) return;

  if (info->opcode == WS_BINARY && info->index == 0) {
    fragmentLen = 0;
    profileLen = 0;
    fragmentTask = data[0];
    profileActive = fragmentTask == KEY_MODBUSPROFILE;
    fragmentActive = !profileActive && fragmentTask <= KEY_END;
    if (!profileActive && !fragmentActive) return;
  }

  uint8_t* target = profileActive ? profileBuffer : fragmentBuffer;
  const size_t capacity = profileActive ? sizeof(ModbusProfile) : sizeof(fragmentBuffer);
  size_t& used = profileActive ? profileLen : fragmentLen;

  if (!target || used + len > capacity) {
    profileActive = false;
    fragmentActive = false;
    profileLen = 0;
    fragmentLen = 0;
    return;
  }

  memcpy(target + used, data, len);
  used += len;

  const bool frameComplete = info->final && (info->index + len >= info->len);
  if (frameComplete) {
    AwsFrameInfo local = {};
    local.final = 1;
    local.index = 0;
    local.opcode = WS_BINARY;

    if (profileActive && profileLen == sizeof(ModbusProfile)) {
      local.len = profileLen;
      onWsEventModbusProfile(&local, profileBuffer, profileLen, clientId, KEY_MODBUSPROFILE);
    } else if (fragmentActive) {
      local.len = fragmentLen;
      handleWsMessage(fragmentBuffer, fragmentLen, clientId);
    }

    profileActive = false;
    fragmentActive = false;
    profileLen = 0;
    fragmentLen = 0;
    fragmentTask = 0xFF;
  }
}
#endif

void onWsEvent(AsyncWebSocket* server, AsyncWebSocketClient* client, AwsEventType type, void* arg, uint8_t* data, size_t len) {
  clientID = client->id();
  if (type == WS_EVT_DISCONNECT) {
    if (clientID && !ws.hasClient(clientID)) {
      clientID = 0;
    }
  } else if (type == WS_EVT_DATA) {
    AwsFrameInfo* info = (AwsFrameInfo*)arg;
#if VUESP_SCRIPT
    if (info->opcode == WS_BINARY && info->final && info->index == 0 &&
        info->len == len && len == sizeof(ScriptCmd) &&
        data[0] == KEY_SCRIPTCMD) {
      scriptProtocol.onWsCommand(data, len, clientID);
      return;
    }
#endif
#if VUESP_MODBUS
    if (info->opcode == WS_BINARY) {
      handleWsFragment(info, data, len, clientID);
    }
#else
    // Without Modbus there are no messages larger than one WebSocket frame.
    if (info->opcode == WS_BINARY && info->final && info->index == 0 && info->len == len) {
      const uint8_t task = data[0];
      if (task > KEY_END) return;
      onWsEventTasks(arg, data, len, clientID, task);
      onWsEventDevice(arg, data, len, clientID, task);
      onWsEventGsm(arg, data, len, clientID, task);
#if VUESP_SERIAL
      onWsEventSerial(arg, data, len, clientID, task);
#endif
    }
#endif
  }
}

void onReqUpload(AsyncWebServerRequest* request) {
  uint8_t method = request->method();
  if (request->hasParam("file")) {
    const AsyncWebParameter* p = request->getParam("file");
    if (method == HTTP_GET)
      if (LittleFS.exists(p->value())) return request->send(LittleFS, p->value(), String(), true);
    if (method == HTTP_DELETE)
      if (LittleFS.exists(p->value()) && (LittleFS.remove(p->value()) || LittleFS.rmdir(p->value()))) return request->send(200, RES_TYPE_JSON, status(1));
  }
  if (method == HTTP_POST && request->hasParam("format"))
    if (LittleFS.format()) return request->send(200, RES_TYPE_JSON, status(1));

  if (method == HTTP_POST) {
    progress.size = 0;
    progress.status = 0;
    return request->send(200, RES_TYPE_JSON, status(1));
  }
  request->send(404, RES_TYPE_JSON, status(0));
}

void onUpload(AsyncWebServerRequest* request, String filename, size_t index, uint8_t* data, size_t len, bool final) {
  const uint32_t MAX_FILE_SIZE = 5 * 1024 * 1024;

  progress.size += len;
  progress.status = !index ? 1 : 2;

  if (progress.size > MAX_FILE_SIZE) {
    if (request->_tempFile) {
      request->_tempFile.close();
      LittleFS.remove(filename);
    }
    progress.status = 0;
    request->send(413, RES_TYPE_JSON, status(0));
    return;
  }

  if (!index) {
    progress.size = 0;
    progress.length = request->contentLength();
    if (request->contentLength() > MAX_FILE_SIZE) {
      request->send(413, RES_TYPE_JSON, status(0));
      return;
    }

    if (request->_tempFile) request->_tempFile.close();
    request->_tempFile = LittleFS.open(filename, "w");
    if (!request->_tempFile) {
      request->send(500, RES_TYPE_JSON, status(0));
      return;
    }
  }
  if (len && request->_tempFile) {
    if (progress.size <= MAX_FILE_SIZE) request->_tempFile.write(data, len);
  }
  if (final) {
    if (request->_tempFile) request->_tempFile.close();
  }
  sendProgress(final);
}

void onReqUpdate(AsyncWebServerRequest* request) {
  uint8_t isReboot = !Update.hasError();
#if VUESP_LOG_LEVEL >= 1
  Serial.printf("[ota] result: %s, bytes=%u\n", isReboot ? "ok" : "error", (unsigned)progress.size);
#endif
  AsyncWebServerResponse* response = request->beginResponse(200, RES_TYPE_JSON, status(isReboot));
  response->addHeader("Connection", "close");
  request->send(response);
  tasks[KEY_REBOOT] = true;
}

void onUpdate(AsyncWebServerRequest* request, String filename, size_t index, uint8_t* data, size_t len, bool final) {
  progress.size += len;
  progress.status = !index ? 1 : 2;

  if (!index) {
    progress.size = 0;
    progress.length = request->contentLength();
#if defined(ESP8266)
    Update.runAsync(true);
#endif
    int cmd = (filename == "littlefs.bin") ? 100 : U_FLASH;
    size_t maxSketchSpace = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
    if (!Update.begin((cmd == 100) ? infoFS.totalBytes : maxSketchSpace, cmd)) {
      Update.printError(Serial);
      request->send(400, RES_TYPE_JSON, status(0));
      return;
    }
#if VUESP_LOG_LEVEL >= 1
    Serial.printf("[ota] begin: %s, contentLength=%u\n", (cmd == 100) ? "littlefs" : "firmware",
                  (unsigned)request->contentLength());
#endif
  }

  if (!Update.hasError()) {
    size_t written = Update.write(data, len);
    if (written != len) {
      Update.printError(Serial);
    }
  }

  if (final) {
    if (Update.hasError()) {
      Update.printError(Serial);
      request->send(500, RES_TYPE_JSON, status(0));
      return;
    }
    if (!Update.end(true)) {
      Update.printError(Serial);
      request->send(500, RES_TYPE_JSON, status(0));
      return;
    }
  }

  sendProgress(final);
}

void onRecovery(AsyncWebServerRequest* request) {
  const bool hasIndex = LittleFS.exists("/www/index.html") || LittleFS.exists("/www/index.html.gz");
  if (hasIndex && !request->hasParam("force")) {
    request->redirect("/");
  } else {
    AsyncWebServerResponse* response = request->beginResponse_P(200, "text/html", recovery, sizeof(recovery));
    response->addHeader("Content-Encoding", "gzip");
    request->send(response);
  }
}

// void onGetData(AsyncWebServerRequest *request) {
//   AsyncResponseStream *response = request->beginResponseStream("application/x-binary", sizeof(infoFS));
//   response->write((const uint8_t *)&infoFS, sizeof(infoFS));
//   request->send(response);
// }
void onRoot(AsyncWebServerRequest* request) {
  if (!LittleFS.exists("/www/index.html") && !LittleFS.exists("/www/index.html.gz")) {
    request->redirect("/recovery");
    return;
  }

  AsyncWebServerResponse* response = request->beginResponse(LittleFS, "/www/index.html", "text/html");
  response->addHeader("Cache-Control", "no-store, no-cache, must-revalidate, max-age=0");
  response->addHeader("Pragma", "no-cache");
  response->addHeader("Expires", "0");
  request->send(response);
}

void onRedirectHome(AsyncWebServerRequest* request) {
  request->redirect("/");
}

#if VUESP_SCRIPT
static const char kUploadTmp[] = "/tmp/upload.vbc";
static const char kDownloadTmp[] = "/tmp/download.vbc";
static File g_uploadFile;
static bool g_uploadOpen = false;
static uint32_t g_uploadLen = 0;
static bool g_uploadFailed = false;
static bool g_uploadHandedOff = false;
static uint32_t g_uploadSeq = 0;
static bool g_downloadBusy = false;

static bool bytecodeNameFromRequest(AsyncWebServerRequest* request, String& name) {
  const AsyncWebParameter* param = request->getParam("name");
  if (!param) return false;
  const String& value = param->value();
  if (value.length() == 0 || value.length() >= kPackNameLen) return false;
  name = value;
  return true;
}

static uint16_t bytecodeRequestId(AsyncWebServerRequest* request) {
  const AsyncWebParameter* param = request->getParam("request");
  return param ? (uint16_t)param->value().toInt() : 0;
}

static bool readFull(File& file, uint8_t* buffer, uint16_t len) {
  uint16_t offset = 0;
  while (offset < len) {
    const size_t read = file.read(buffer + offset, len - offset);
    if (read == 0) return false;
    offset = (uint16_t)(offset + read);
  }
  return true;
}

static void onBytecodeBody(AsyncWebServerRequest* request, uint8_t* data,
                           size_t len, size_t index, size_t total) {
  if (index == 0) {
    if (g_uploadOpen || scriptProtocol.isBusy()) {
      request->_tempObject = (void*)1;
      return;
    }
    const uint32_t seq = ++g_uploadSeq;
    g_uploadLen = 0;
    g_uploadFailed = false;
    g_uploadHandedOff = false;
    LittleFS.remove(kUploadTmp);
    g_uploadFile = LittleFS.open(kUploadTmp, "w");
    g_uploadOpen = (bool)g_uploadFile;
    if (!g_uploadOpen) {
      g_uploadFailed = true;
      return;
    }
    request->onDisconnect([seq]() {
      if (seq != g_uploadSeq) return;
      if (g_uploadOpen) {
        g_uploadFile.close();
        g_uploadOpen = false;
      }
      if (!g_uploadHandedOff) LittleFS.remove(kUploadTmp);
    });
  }

  if (!g_uploadOpen) {
    g_uploadFailed = true;
    return;
  }
  if ((total > 0 && total > kMaxCodeBytes) ||
      g_uploadLen + len > kMaxCodeBytes) {
    g_uploadFailed = true;
    return;
  }
  if (g_uploadFile.write(data, len) != len) {
    g_uploadFailed = true;
    return;
  }
  g_uploadLen += (uint32_t)len;
}

static void onBytecodePost(AsyncWebServerRequest* request) {
  if (request->_tempObject == (void*)1) {
    request->send(409, RES_TYPE_JSON, status(0));
    return;
  }

  if (g_uploadOpen) {
    g_uploadFile.close();
    g_uploadOpen = false;
  }

  String name;
  if (!bytecodeNameFromRequest(request, name)) {
    LittleFS.remove(kUploadTmp);
    request->send(400, RES_TYPE_JSON, status(0));
    return;
  }
  if (g_uploadFailed) {
    LittleFS.remove(kUploadTmp);
    request->send(413, RES_TYPE_JSON, status(0));
    return;
  }
  if (g_uploadLen == 0) {
    LittleFS.remove(kUploadTmp);
    request->send(400, RES_TYPE_JSON, status(0));
    return;
  }

  const AsyncWebParameter* run = request->getParam("run");
  const uint8_t flags = (run && run->value() == "1") ? SCRIPT_FLAG_RUN : 0;
  const uint16_t requestId = bytecodeRequestId(request);
  if (!scriptProtocol.queueSave(name.c_str(), requestId, flags)) {
    LittleFS.remove(kUploadTmp);
    request->send(409, RES_TYPE_JSON, status(0));
    return;
  }
  g_uploadHandedOff = true;

  char body[48];
  snprintf(body, sizeof(body), "{\"state\":true,\"request\":%u}",
           (unsigned)requestId);
  request->send(202, RES_TYPE_JSON, body);
}

static void onBytecodeGet(AsyncWebServerRequest* request) {
  String name;
  if (!bytecodeNameFromRequest(request, name)) {
    request->send(400, RES_TYPE_JSON, status(0));
    return;
  }
  if (g_downloadBusy) {
    request->send(409, RES_TYPE_JSON, status(0));
    return;
  }

  File pack = LittleFS.open("/www/scripts.bc", "r");
  if (!pack) {
    request->send(404, RES_TYPE_JSON, status(0));
    return;
  }

  uint8_t header[kPackHeaderSize];
  if (!readFull(pack, header, sizeof(header))) {
    pack.close();
    request->send(404, RES_TYPE_JSON, status(0));
    return;
  }
  const uint16_t tocSize = readU16(header + 8);
  if (tocSize > (uint16_t)kPackMaxEntries * kPackEntrySize) {
    pack.close();
    request->send(404, RES_TYPE_JSON, status(0));
    return;
  }
  const uint16_t tocTotal = (uint16_t)(kPackHeaderSize + tocSize);
  uint8_t toc[kPackHeaderSize + (uint16_t)kPackMaxEntries * kPackEntrySize];
  if (!pack.seek(0) || !readFull(pack, toc, tocTotal)) {
    pack.close();
    request->send(404, RES_TYPE_JSON, status(0));
    return;
  }

  PackView view;
  PackError parseError;
  if (!parsePackToc(toc, tocTotal, (uint32_t)pack.size(), view, parseError)) {
    pack.close();
    request->send(404, RES_TYPE_JSON, status(0));
    return;
  }

  uint16_t index = 0;
  if (!findPackEntry(view, name.c_str(), index)) {
    pack.close();
    request->send(404, RES_TYPE_JSON, status(0));
    return;
  }

  PackEntry entry;
  if (!getPackEntry(view, index, entry) || !pack.seek(entry.codeOff)) {
    pack.close();
    request->send(404, RES_TYPE_JSON, status(0));
    return;
  }

  LittleFS.remove(kDownloadTmp);
  File out = LittleFS.open(kDownloadTmp, "w");
  if (!out) {
    pack.close();
    request->send(500, RES_TYPE_JSON, status(0));
    return;
  }

  uint8_t buffer[64];
  uint16_t remaining = entry.codeLen;
  bool ok = true;
  while (remaining > 0) {
    const uint16_t chunk =
        remaining > sizeof(buffer) ? (uint16_t)sizeof(buffer) : remaining;
    if (!readFull(pack, buffer, chunk) || out.write(buffer, chunk) != chunk) {
      ok = false;
      break;
    }
    remaining = (uint16_t)(remaining - chunk);
  }
  pack.close();
  out.close();

  if (!ok) {
    LittleFS.remove(kDownloadTmp);
    request->send(500, RES_TYPE_JSON, status(0));
    return;
  }

  g_downloadBusy = true;
  request->onDisconnect([]() {
    g_downloadBusy = false;
    LittleFS.remove(kDownloadTmp);
  });
  request->send(LittleFS, kDownloadTmp, "application/octet-stream", true);
}

static void onBytecodeCapabilities(AsyncWebServerRequest* request) {
  request->send(200, RES_TYPE_JSON, bytecodeService.capabilitiesJson());
}

static void onBytecodeList(AsyncWebServerRequest* request) {
  request->send(200, RES_TYPE_JSON, bytecodeService.listJson());
}
#endif

void setupServer() {

  ws.onEvent(onWsEvent);
  server.addHandler(&ws);

  server.on("/", HTTP_GET, onRoot);
  server.serveStatic("/assets/", LittleFS, "/www/assets/").setCacheControl("public, max-age=31536000, immutable");
  server.serveStatic("/", LittleFS, "/www/").setCacheControl("no-store");

  server.on("/fs", HTTP_ANY, onReqUpload, onUpload);
  server.on("/update", HTTP_POST, onReqUpdate, onUpdate);
  server.on("/recovery", HTTP_GET, onRecovery);

#if VUESP_SCRIPT
  server.on("/vm/bytecode", HTTP_POST, onBytecodePost, nullptr, onBytecodeBody);
  server.on("/vm/bytecode", HTTP_GET, onBytecodeGet);
  server.on("/vm/capabilities", HTTP_GET, onBytecodeCapabilities);
  server.on("/vm/list", HTTP_GET, onBytecodeList);
#endif

  server.on("*", HTTP_ANY, onRoot);

  if (settings.authMode) {
    basicAuth.setUsername(settings.authLogin);
    basicAuth.setPassword(settings.authPass);
    basicAuth.setRealm("vuesp");
    basicAuth.setAuthFailureMessage("Authentication failed");
    basicAuth.setAuthType(AsyncAuthType::AUTH_BASIC);
    basicAuth.generateHash();
    server.addMiddleware(&basicAuth);
  }

  server.begin();
}

void loopServer(uint32_t now) {
  // Scanning clients every millisecond is wasteful; once per second is enough
  // to release disconnected sockets.
  if (now - lastCleanup >= CLEANUP_INTERVAL_MS) {
    lastCleanup = now;
    ws.cleanupClients();
  }

  if (!ws.count()) return;

  if (now - lastTime > 1000) {
    lastTime = now;
    if (progress.status == 0) {
      sendProgress();
      progress.status = 5;
    } else {
      ws.binaryAll((uint8_t*)&ping, sizeof(ping));
    }
  }
}