#include "DirectLink.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <winsock2.h>
#include <ws2tcpip.h>

#include <mutex>

namespace gao {
namespace {

std::once_flag gWsaOnce;
bool gWsaOk = false;

void EnsureWsa() {
  std::call_once(gWsaOnce, [] {
    WSADATA data{};
    gWsaOk = WSAStartup(MAKEWORD(2, 2), &data) == 0;
  });
}

SOCKET AsSocket(uintptr_t handle) { return static_cast<SOCKET>(handle); }

}  // namespace

DirectLink::DirectLink() { EnsureWsa(); }

DirectLink::~DirectLink() {
  if (socket_ != static_cast<uintptr_t>(~uintptr_t{0})) {
    closesocket(AsSocket(socket_));
    socket_ = static_cast<uintptr_t>(~uintptr_t{0});
  }
}

bool DirectLink::Bind(uint16_t port, std::string& error) {
  EnsureWsa();
  if (!gWsaOk) {
    error = "Winsock failed to start.";
    return false;
  }
  if (socket_ != static_cast<uintptr_t>(~uintptr_t{0})) {
    closesocket(AsSocket(socket_));
    socket_ = static_cast<uintptr_t>(~uintptr_t{0});
  }

  SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (sock == INVALID_SOCKET) {
    error = "Could not open a UDP socket.";
    return false;
  }

  BOOL reuse = TRUE;
  setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(port);
  if (bind(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    closesocket(sock);
    error = "Could not bind UDP port " + std::to_string(port) + ".";
    return false;
  }

  u_long nonblocking = 1;
  ioctlsocket(sock, FIONBIO, &nonblocking);

  sockaddr_in bound{};
  int boundLen = sizeof(bound);
  if (getsockname(sock, reinterpret_cast<sockaddr*>(&bound), &boundLen) == 0) {
    localPort_ = ntohs(bound.sin_port);
  } else {
    localPort_ = port;
  }

  socket_ = static_cast<uintptr_t>(sock);
  return true;
}

void DirectLink::SetPeer(const std::string& ip, uint16_t port) {
  peerIp_ = ip;
  peerPort_ = port;
  hasPeer_ = !ip.empty() && port != 0;
}

bool DirectLink::SendRaw(const std::string& ip, uint16_t port, const std::vector<uint8_t>& bytes) {
  if (muted_ || socket_ == static_cast<uintptr_t>(~uintptr_t{0}) || ip.empty() || port == 0) {
    return false;
  }
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  if (inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) != 1) {
    return false;
  }
  const int sent = sendto(AsSocket(socket_), reinterpret_cast<const char*>(bytes.data()),
                          static_cast<int>(bytes.size()), 0, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
  return sent == static_cast<int>(bytes.size());
}

bool DirectLink::Send(const Packet& packet) {
  if (!hasPeer_) {
    return false;
  }
  Packet stamped = packet;
  stamped.seq = nextSeq_++;
  return SendRaw(peerIp_, peerPort_, Encode(stamped));
}

std::vector<Packet> DirectLink::Poll() {
  std::vector<Packet> out;
  if (muted_ || socket_ == static_cast<uintptr_t>(~uintptr_t{0})) {
    return out;
  }
  for (;;) {
    uint8_t buffer[kHeaderSize + kMaxPayload];
    sockaddr_in from{};
    int fromLen = sizeof(from);
    const int got = recvfrom(AsSocket(socket_), reinterpret_cast<char*>(buffer), sizeof(buffer), 0,
                             reinterpret_cast<sockaddr*>(&from), &fromLen);
    if (got < 0) {
      break;
    }
    Packet packet;
    if (!Decode(buffer, static_cast<size_t>(got), packet)) {
      continue;
    }
    char ip[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &from.sin_addr, ip, sizeof(ip));
    packet.fromIp = ip;
    packet.fromPort = ntohs(from.sin_port);
    out.push_back(std::move(packet));
  }
  return out;
}

std::string DirectLink::LocalIPv4() const {
  char host[256] = {};
  if (gethostname(host, sizeof(host)) != 0) {
    return "127.0.0.1";
  }
  addrinfo hints{};
  hints.ai_family = AF_INET;
  addrinfo* result = nullptr;
  if (getaddrinfo(host, nullptr, &hints, &result) != 0) {
    return "127.0.0.1";
  }
  std::string chosen = "127.0.0.1";
  for (addrinfo* it = result; it != nullptr; it = it->ai_next) {
    auto* addr = reinterpret_cast<sockaddr_in*>(it->ai_addr);
    char ip[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &addr->sin_addr, ip, sizeof(ip));
    if (std::string(ip) != "127.0.0.1") {
      chosen = ip;
      break;
    }
  }
  freeaddrinfo(result);
  return chosen;
}

}  // namespace gao
