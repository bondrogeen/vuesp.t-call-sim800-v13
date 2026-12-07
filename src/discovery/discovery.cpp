#include "./discovery.h"

#include <string.h>

#include "../const/features.h"
#if VUESP_SCRIPT
#include "../runner/bytecode/BytecodeService.h"
#endif

#define UDP_PACKETS_PER_LOOP 4

DeviceProtocol protocol;

Discovery discovery = {
    KEY_DISCOVERY,
};
uint8_t total = 0;
uint32_t lastTimeDiscovery = 0;
uint32_t lastTimeProtocol = 0;
WiFiUDP udp;

#if VUESP_SCRIPT
static constexpr uint8_t kUdpRateLimit = 10;
static uint8_t udpEventId = 0;
static const uint8_t* udpUserData = nullptr;
static uint16_t udpUserLen = 0;
static uint8_t udpUserType = 0;
static uint32_t udpUserPeer = 0;
static uint32_t udpRateWindow = 0;
static uint8_t udpRateCount = 0;
static bool udpEventActive = false;
#endif

// Shared receive buffer instead of a 1500-byte local in udpReceive(): the
// ESP8266 has only ~1.5-2 KB of free stack.
static uint8_t rxBuffer[PACKET_BUFFER_SIZE];

bool udpSendPacket(const uint8_t* data, size_t length, uint32_t targetAddress) {
  IPAddress targetIp(targetAddress);
  udp.beginPacket(targetIp, settings.discoveryPort);
  udp.write(data, length);
  bool ok = udp.endPacket();
  // Serial.printf("[SEND] %d bytes -> %s:%d\n", length, targetIp.toString().c_str(), settings.discoveryPort);
  return ok;
}

void udpReceive() {
  // Bound the work per loop: a discovery flood must not stretch the iteration.
  for (uint8_t i = 0; i < UDP_PACKETS_PER_LOOP; i++) {
    const int packetSize = udp.parsePacket();
    if (packetSize <= 0) return;

    IPAddress senderIp = udp.remoteIP();
    const int len = udp.read(rxBuffer, sizeof(rxBuffer));

    if (packetSize > (int)sizeof(rxBuffer)) {
      while (udp.available() > 0) udp.read();
      continue;
    }

    if (len > 0) protocol.handleIncomingData((uint32_t)senderIp, rxBuffer, (size_t)len);
#if VUESP_SCRIPT
    // Keep rxBuffer intact while a UDP event handler is still running.
    if (udpEventActive) return;
#endif
  }
}

void sendPeer(const PeerInfo& peer) {
  discovery.id = peer.id;
  discovery.ip = peer.address;
  discovery.lastSeen = peer.lastSeen;
  discovery.status = peer.status;
  wsSendAll((uint8_t*)&discovery, sizeof(discovery));
}

#if VUESP_SCRIPT
static uint8_t udpTypeCode(PacketType type) {
  switch (type) {
    case PacketType::USER_TEXT:
      return 0;
    case PacketType::USER_INT:
      return 1;
    case PacketType::USER_UINT:
      return 2;
    case PacketType::USER_FLOAT:
      return 3;
    case PacketType::USER_BYTES:
      return 4;
    default:
      return 0;
  }
}

bool udpHandler(uint8_t paramCount, const Value* params, Value& result, void* userData) {
  if (paramCount < 2) return false;

  PacketType type = PacketType::USER_TEXT;
  const uint8_t* data = nullptr;
  size_t length = 0;

  switch (params[1].type) {
    case VAL_STRING:
      type = PacketType::USER_TEXT;
      data = (const uint8_t*)params[1].stringVal.data;
      length = params[1].stringVal.len;
      break;
    case VAL_INT:
      type = PacketType::USER_INT;
      data = (const uint8_t*)&params[1].intVal;
      length = sizeof(params[1].intVal);
      break;
    case VAL_UINT:
      type = PacketType::USER_UINT;
      data = (const uint8_t*)&params[1].uintVal;
      length = sizeof(params[1].uintVal);
      break;
    case VAL_FLOAT:
      type = PacketType::USER_FLOAT;
      data = (const uint8_t*)&params[1].floatVal;
      length = sizeof(params[1].floatVal);
      break;
    case VAL_ARRAY:
      type = PacketType::USER_BYTES;
      data = params[1].arrayVal.data;
      length = params[1].arrayVal.len;
      break;
    default:
      return false;
  }

  result.type = VAL_INT;
  result.intVal = protocol.sendUser(params[0].uintVal, type, data, length) ? 1 : 0;
  return true;
}

static bool udpDataHandler(uint8_t paramCount, const Value* params, Value& result, void*) {
  if (paramCount < 1) return false;

  uint32_t type = 0;
  if (params[0].type == VAL_UINT) {
    type = params[0].uintVal;
  } else if (params[0].type == VAL_INT) {
    type = (uint32_t)params[0].intVal;
  } else {
    return false;
  }

  switch (type) {
    case 0: {
      const uint16_t max = MAX_STRING_LEN - 1;
      uint8_t len = 0;
      if (udpUserType == 0 && udpUserData) {
        len = (uint8_t)(udpUserLen > max ? max : udpUserLen);
      }
      result.type = VAL_STRING;
      result.stringVal.data = udpUserData ? (const char*)udpUserData : "";
      result.stringVal.len = len;
      return true;
    }
    case 1: {
      int32_t value = 0;
      if (udpUserType == 1 && udpUserData && udpUserLen >= sizeof(value)) {
        memcpy(&value, udpUserData, sizeof(value));
      }
      result.type = VAL_INT;
      result.intVal = value;
      return true;
    }
    case 2: {
      uint32_t value = 0;
      if (udpUserType == 2 && udpUserData && udpUserLen >= sizeof(value)) {
        memcpy(&value, udpUserData, sizeof(value));
      }
      result.type = VAL_UINT;
      result.uintVal = value;
      return true;
    }
    case 3: {
      float value = 0;
      if (udpUserType == 3 && udpUserData && udpUserLen >= sizeof(value)) {
        memcpy(&value, udpUserData, sizeof(value));
      }
      result.type = VAL_FLOAT;
      result.floatVal = value;
      return true;
    }
    case 4: {
      const uint16_t max = MAX_ARRAY_SIZE;
      uint8_t len = 0;
      if (udpUserData) len = (uint8_t)(udpUserLen > max ? max : udpUserLen);
      result.type = VAL_ARRAY;
      result.arrayVal.data = udpUserData;
      result.arrayVal.len = len;
      return true;
    }
    default:
      result.type = VAL_UINT;
      result.uintVal = 0;
      return true;
  }
}
#endif

void setupDiscovery() {
  if (!settings.discovery) return;
  udp.begin(settings.discoveryPort);
#if VUESP_SCRIPT
  udpEventId = 0;
  for (uint8_t i = 0; i < kScriptEventCount; i++) {
    if (strcmp(kScriptEvents[i].name, "udp") == 0) {
      udpEventId = kScriptEvents[i].id;
      break;
    }
  }
#endif

  protocol.setup(infoFS.id);

  protocol.onSend([](const OutgoingPacket& p) {
    return udpSendPacket(p.data, p.length, p.targetAddress);
  });

  protocol.onPeerDiscovered([](const PeerInfo& peer) {
    sendPeer(peer);
  });

  protocol.onPeerLost([](const PeerInfo& peer) {
    sendPeer(peer);
  });

  protocol.onTextReceived([](uint32_t senderId, const String& text) {
#if VUESP_LOG_LEVEL >= 2
    Serial.printf("TEXT from 0x%08X: %s\n", senderId, text.c_str());
#else
    (void)senderId;
#endif
    // TODO(bytecode): incoming text execution will be implemented in the new
    // script engine. Kept for now: the transport and logging stay intact.
  });

  protocol.onBinaryReceived([](uint32_t senderId, const uint8_t* data, size_t len) {
    // Serial.printf("BINARY from 0x%08X, %d bytes: ", senderId, len);
    // for (size_t i = 0; i < len; i++) Serial.printf("%02X ", data[i]);
    // Serial.println();
  });

  protocol.onUserPacket([](uint32_t senderId, PacketType type, const uint8_t* data,
                           size_t len) {
#if VUESP_SCRIPT
    const uint32_t now = millis();
    if (now - udpRateWindow >= 1000) {
      udpRateWindow = now;
      udpRateCount = 0;
    }
    if (udpRateCount >= kUdpRateLimit) return;
    udpRateCount++;

    if (!udpEventId || !bytecodeService.vm().hasEventHandler(udpEventId)) return;

    udpUserPeer = senderId;
    udpUserData = data;
    udpUserLen = (uint16_t)(len > 0xffff ? 0xffff : len);
    udpUserType = udpTypeCode(type);

    const int32_t params[3] = {(int32_t)senderId, (int32_t)udpUserType,
                               (int32_t)udpUserLen};
    udpEventActive = bytecodeService.vm().emitEvent(udpEventId, 3, params);
#else
    (void)senderId;
    (void)type;
    (void)data;
    (void)len;
#endif
  });
#if VUESP_SCRIPT
  bytecodeService.vm().registerFunction(2, udpHandler);
  bytecodeService.vm().registerFunction(8, udpDataHandler);
#endif
}

void commDiscovery() {
  if (discovery.command == CMD_GET) {
    total = protocol.getPeerCount();
  }
}

void loopDiscovery(uint32_t now) {
  if (!settings.discovery) return;
  if (!isConnected) return;
#if VUESP_SCRIPT
  if (udpEventActive && !bytecodeService.vm().hasActiveEventHandler(udpEventId)) {
    udpEventActive = false;
  }
  if (!udpEventActive) udpReceive();
#else
  udpReceive();
#endif
  protocol.update();

  if (now - lastTimeDiscovery > settings.discoveryInterval * 1000) {
    lastTimeDiscovery = now;
    protocol.sendAnnounce();
  }

  if (total && now - lastTimeProtocol > 100) {
    lastTimeProtocol = now;
    const PeerInfo* peer = protocol.getPeerByIndex(total - 1);
    if (peer) {
      sendPeer(*peer);
      total--;
    }
  }
}
