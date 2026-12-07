#include "DeviceProtocol.h"

DeviceProtocol::DeviceProtocol() : _myId(0), _initialized(false), _sendCallback(nullptr), _peerDiscoveredCallback(nullptr), _peerLostCallback(nullptr), _textReceivedCallback(nullptr), _binaryReceivedCallback(nullptr), _userPacketCallback(nullptr), _peerCount(0), _deviceStatus(DeviceStatus::OFFLINE), _lastAnnounceTime(0) {}

void DeviceProtocol::setup(uint32_t myId) {
  _myId = myId;
  _initialized = true;
  _deviceStatus = DeviceStatus::OFFLINE;
  _lastAnnounceTime = 0;
}

void DeviceProtocol::onSend(SendCallback callback) { _sendCallback = callback; }
void DeviceProtocol::onPeerDiscovered(PeerDiscoveredCallback callback) { _peerDiscoveredCallback = callback; }
void DeviceProtocol::onPeerLost(PeerLostCallback callback) { _peerLostCallback = callback; }
void DeviceProtocol::onTextReceived(TextReceivedCallback callback) { _textReceivedCallback = callback; }
void DeviceProtocol::onBinaryReceived(BinaryReceivedCallback callback) { _binaryReceivedCallback = callback; }
void DeviceProtocol::onUserPacket(UserPacketCallback callback) { _userPacketCallback = callback; }

namespace {
uint32_t readU32LE(const uint8_t* data) {
  return (uint32_t)data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16) |
         ((uint32_t)data[3] << 24);
}

void writeU32LE(uint8_t* data, uint32_t value) {
  data[0] = (uint8_t)(value & 0xff);
  data[1] = (uint8_t)((value >> 8) & 0xff);
  data[2] = (uint8_t)((value >> 16) & 0xff);
  data[3] = (uint8_t)((value >> 24) & 0xff);
}
}  // namespace

OutgoingPacket DeviceProtocol::preparePacket(uint32_t targetId, PacketType type,
                                             const uint8_t* payload, size_t payloadLength) {
  OutgoingPacket packet;
  packet.type = type;
  packet.data = nullptr;
  packet.length = 0;
  packet.targetAddress = BROADCAST_ADDRESS;

  // Reject payloads that do not fit instead of overflowing _txBuffer.
  if (payloadLength > PACKET_BUFFER_SIZE - PACKET_HEADER_SIZE) return packet;

  _txBuffer[0] = static_cast<uint8_t>(type);
  _txBuffer[1] = (_myId >> 24) & 0xFF;
  _txBuffer[2] = (_myId >> 16) & 0xFF;
  _txBuffer[3] = (_myId >> 8) & 0xFF;
  _txBuffer[4] = _myId & 0xFF;

  if (payload && payloadLength > 0) {
    memcpy(_txBuffer + PACKET_HEADER_SIZE, payload, payloadLength);
  }

  packet.data = _txBuffer;
  packet.length = PACKET_HEADER_SIZE + payloadLength;

  if (targetId == 0) {
    packet.targetAddress = BROADCAST_ADDRESS;
  } else {
    const PeerInfo* peer = getPeer(targetId);
    packet.targetAddress = peer ? peer->address : BROADCAST_ADDRESS;
  }

  return packet;
}

bool DeviceProtocol::sendAnnounce() {
  if (!_initialized || !_sendCallback) return false;
  const OutgoingPacket packet = preparePacket(0, PacketType::BINARY, nullptr, 0);
  return packet.data && packet.length ? _sendCallback(packet) : false;
}

bool DeviceProtocol::sendText(uint32_t peerId, const String& text) {
  if (!_initialized || !_sendCallback) return false;
  const OutgoingPacket packet =
      preparePacket(peerId, PacketType::TEXT, (const uint8_t*)text.c_str(), text.length());
  return packet.data && packet.length ? _sendCallback(packet) : false;
}

bool DeviceProtocol::sendBinary(uint32_t peerId, const uint8_t* data, size_t length) {
  if (!_initialized || !_sendCallback) return false;
  const OutgoingPacket packet = preparePacket(peerId, PacketType::BINARY, data, length);
  return packet.data && packet.length ? _sendCallback(packet) : false;
}

bool DeviceProtocol::sendUser(uint32_t peerId, PacketType type,
                              const uint8_t* data, size_t length) {
  if (!_initialized || !_sendCallback || !isUserPacket(type) || peerId == 0) {
    return false;
  }
  if (!data && length > 0) return false;

  const PeerInfo* peer = getPeer(peerId);
  if (!peer) return false;

  const size_t total = PACKET_HEADER_SIZE + 4 + length;
  if (total > PACKET_BUFFER_SIZE) return false;

  _txBuffer[0] = static_cast<uint8_t>(type);
  _txBuffer[1] = (_myId >> 24) & 0xFF;
  _txBuffer[2] = (_myId >> 16) & 0xFF;
  _txBuffer[3] = (_myId >> 8) & 0xFF;
  _txBuffer[4] = _myId & 0xFF;
  writeU32LE(_txBuffer + PACKET_HEADER_SIZE, peerId);
  if (length > 0) {
    memcpy(_txBuffer + PACKET_HEADER_SIZE + 4, data, length);
  }

  OutgoingPacket packet;
  packet.type = type;
  packet.data = _txBuffer;
  packet.length = total;
  packet.targetAddress = peer->address;
  return _sendCallback(packet);
}

void DeviceProtocol::handleIncomingData(uint32_t senderAddress, const uint8_t* data, size_t length) {
  if (!_initialized) return;
  if (length < PACKET_HEADER_SIZE) return;

  PacketType type = static_cast<PacketType>(data[0]);
  uint32_t senderId = ((uint32_t)data[1] << 24) | ((uint32_t)data[2] << 16) |
                      ((uint32_t)data[3] << 8) | data[4];

  const uint8_t* payload = data + PACKET_HEADER_SIZE;
  size_t payloadLength = length - PACKET_HEADER_SIZE;

  PeerInfo* peer = findPeer(senderId);
  if (!peer) {
    if (_peerCount >= MAX_PEERS) {
      // Evict the peer that has been silent the longest.
      uint8_t oldest = 0;
      for (uint8_t i = 1; i < _peerCount; i++) {
        if (_peers[i].lastSeen < _peers[oldest].lastSeen) oldest = i;
      }
      _peers[oldest].status = 0;
      if (_peerLostCallback) _peerLostCallback(_peers[oldest]);
      peer = &_peers[oldest];
    } else {
      peer = &_peers[_peerCount++];
    }

    *peer = PeerInfo(senderId, senderAddress);
    peer->lastSeen = millis();
    if (_peerDiscoveredCallback) _peerDiscoveredCallback(*peer);
  } else {
    peer->address = senderAddress;
    peer->lastSeen = millis();
    peer->status = 1;
  }

  if (isUserPacket(type)) {
    if (payloadLength < 4) return;
    const uint32_t targetId = readU32LE(payload);
    if (targetId != _myId) return;
    if (_userPacketCallback) {
      _userPacketCallback(senderId, type, payload + 4, payloadLength - 4);
    }
    return;
  }

  if (type == PacketType::BINARY && payloadLength == 0) return;

  if (type == PacketType::TEXT && _textReceivedCallback) {
    String text;
    text.reserve(payloadLength + 1);
    for (size_t i = 0; i < payloadLength; i++) text += (char)payload[i];
    _textReceivedCallback(senderId, text);
  }

  if (type == PacketType::BINARY && payloadLength > 0 && _binaryReceivedCallback) {
    _binaryReceivedCallback(senderId, payload, payloadLength);
  }
}

PeerInfo* DeviceProtocol::findPeer(uint32_t id) {
  for (uint8_t i = 0; i < _peerCount; i++) {
    if (_peers[i].id == id) return &_peers[i];
  }
  return nullptr;
}

const PeerInfo* DeviceProtocol::findPeer(uint32_t id) const {
  for (uint8_t i = 0; i < _peerCount; i++) {
    if (_peers[i].id == id) return &_peers[i];
  }
  return nullptr;
}

const PeerInfo* DeviceProtocol::getPeer(uint32_t id) const {
  return findPeer(id);
}

const PeerInfo* DeviceProtocol::getPeerByIndex(size_t index) const {
  if (index >= _peerCount) return nullptr;
  return &_peers[index];
}

size_t DeviceProtocol::getPeerCount() const {
  return _peerCount;
}

void DeviceProtocol::forEachPeer(std::function<void(const PeerInfo& peer)> callback) const {
  for (uint8_t i = 0; i < _peerCount; i++) {
    callback(_peers[i]);
  }
}

void DeviceProtocol::update() {
  if (!_initialized) return;

  uint32_t now = millis();

  for (uint8_t i = 0; i < _peerCount;) {
    if (now - _peers[i].lastSeen > _peerTimeout) {
      _peers[i].status = 0;
      if (_peerLostCallback) _peerLostCallback(_peers[i]);
      // Replace the removed slot with the last one; re-check it in the next iteration
      _peers[i] = _peers[_peerCount - 1];
      _peerCount--;
    } else {
      _peers[i].status = 1;
      i++;
    }
  }

  if (_deviceStatus == DeviceStatus::ONLINE) {
    if (now - _lastAnnounceTime > _announceInterval) {
      uint32_t jitter = random(0, _announceJitter);
      if (now - _lastAnnounceTime > _announceInterval + jitter) {
        sendAnnounce();
        _lastAnnounceTime = now;
      }
    }
  }
}

void DeviceProtocol::setAnnounceInterval(uint32_t ms) { _announceInterval = ms; }
void DeviceProtocol::setPeerTimeout(uint32_t ms) { _peerTimeout = ms; }
void DeviceProtocol::setAnnounceJitter(uint32_t maxMs) { _announceJitter = maxMs; }
