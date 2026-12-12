#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace gao {

constexpr uint32_t kMagic = 0x314F4147u; // "GAO1" little-endian
constexpr uint16_t kVersion = 1;
constexpr size_t kHeaderSize = 20;
constexpr size_t kMaxPayload = 1200;

enum class Msg : uint16_t {
  Hello = 1,
  HelloAck = 2,
  Heartbeat = 3,
  Pause = 4,
  ResumeVote = 5,
  ResumeAck = 6,
  Gameplay = 7,
};

struct Packet {
  Msg type = Msg::Heartbeat;
  uint32_t sessionId = 0;
  uint32_t seq = 0;
  uint16_t flags = 0;
  std::vector<uint8_t> payload;
  std::string fromIp;
  uint16_t fromPort = 0;
};

inline void AppendU16(std::vector<uint8_t>& o, uint16_t v) {
  o.push_back(static_cast<uint8_t>(v & 0xff));
  o.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
}

inline void AppendU32(std::vector<uint8_t>& o, uint32_t v) {
  o.push_back(static_cast<uint8_t>(v & 0xff));
  o.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
  o.push_back(static_cast<uint8_t>((v >> 16) & 0xff));
  o.push_back(static_cast<uint8_t>((v >> 24) & 0xff));
}

inline uint16_t ReadU16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

inline uint32_t ReadU32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24));
}

inline uint32_t PayloadU32(const std::vector<uint8_t>& payload) {
  if (payload.size() < 4) {
    return 0;
  }
  return ReadU32(payload.data());
}

inline std::vector<uint8_t> Encode(const Packet& pkt) {
  std::vector<uint8_t> out;
  out.reserve(kHeaderSize + pkt.payload.size());
  AppendU32(out, kMagic);
  AppendU16(out, kVersion);
  AppendU16(out, static_cast<uint16_t>(pkt.type));
  AppendU32(out, pkt.sessionId);
  AppendU32(out, pkt.seq);
  AppendU16(out, static_cast<uint16_t>(pkt.payload.size()));
  AppendU16(out, pkt.flags);
  out.insert(out.end(), pkt.payload.begin(), pkt.payload.end());
  return out;
}

inline bool Decode(const uint8_t* data, size_t len, Packet& out) {
  if (len < kHeaderSize) {
    return false;
  }
  if (ReadU32(data) != kMagic || ReadU16(data + 4) != kVersion) {
    return false;
  }
  const uint16_t payloadLen = ReadU16(data + 16);
  if (payloadLen > kMaxPayload || kHeaderSize + payloadLen > len) {
    return false;
  }
  out.type = static_cast<Msg>(ReadU16(data + 6));
  out.sessionId = ReadU32(data + 8);
  out.seq = ReadU32(data + 12);
  out.flags = ReadU16(data + 18);
  out.payload.assign(data + kHeaderSize, data + kHeaderSize + payloadLen);
  return true;
}

inline std::string ConnectString(const std::string& ip, uint16_t port, uint32_t session) {
  return "genesis-alpha-mod host=" + ip + " port=" + std::to_string(port) +
         " session=" + std::to_string(session);
}

inline bool ParseConnectString(const std::string& text, std::string& ip, uint16_t& port, uint32_t& session) {
  const std::string prefix = "genesis-alpha-mod";
  if (text.compare(0, prefix.size(), prefix) != 0) {
    return false;
  }
  auto field = [&](const std::string& key) -> std::string {
    const std::string token = key + "=";
    const size_t at = text.find(token);
    if (at == std::string::npos) {
      return {};
    }
    size_t begin = at + token.size();
    size_t end = text.find(' ', begin);
    if (end == std::string::npos) {
      end = text.size();
    }
    return text.substr(begin, end - begin);
  };
  ip = field("host");
  const std::string portText = field("port");
  const std::string sessionText = field("session");
  if (ip.empty() || portText.empty() || sessionText.empty()) {
    return false;
  }
  try {
    const int portValue = std::stoi(portText);
    if (portValue <= 0 || portValue > 65535) {
      return false;
    }
    port = static_cast<uint16_t>(portValue);
    session = static_cast<uint32_t>(std::stoul(sessionText));
  } catch (...) {
    return false;
  }
  return session != 0;
}

}  // namespace gao
