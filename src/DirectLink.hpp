#pragma once

#include "Protocol.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace gao {

// Direct UDP between the two players. This socket is not Steam's P2P relay.
class DirectLink {
 public:
  DirectLink();
  ~DirectLink();

  DirectLink(const DirectLink&) = delete;
  DirectLink& operator=(const DirectLink&) = delete;

  bool Bind(uint16_t port, std::string& error);
  void SetPeer(const std::string& ip, uint16_t port);
  bool HasPeer() const { return hasPeer_; }
  const std::string& PeerIp() const { return peerIp_; }
  uint16_t PeerPort() const { return peerPort_; }
  uint16_t LocalPort() const { return localPort_; }

  bool Send(const Packet& packet);
  std::vector<Packet> Poll();

  // Test hook: drop outbound and inbound datagrams without closing the socket.
  void SetMuted(bool muted) { muted_ = muted; }
  bool Muted() const { return muted_; }

  std::string LocalIPv4() const;

 private:
  bool SendRaw(const std::string& ip, uint16_t port, const std::vector<uint8_t>& bytes);

  uintptr_t socket_ = static_cast<uintptr_t>(~uintptr_t{0});
  uint16_t localPort_ = 0;
  std::string peerIp_;
  uint16_t peerPort_ = 0;
  bool hasPeer_ = false;
  bool muted_ = false;
  uint32_t nextSeq_ = 1;
};

}  // namespace gao
