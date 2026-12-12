#pragma once

#include "DirectLink.hpp"
#include "SteamDiscovery.hpp"

#include <cstdint>
#include <string>

namespace gao {

struct NetConfig {
  uint16_t listenPort = 27015;
  float heartbeatSeconds = 0.5f;
  float linkTimeoutSeconds = 1.5f;
  float retryInitialSeconds = 0.5f;
  float retryMaxSeconds = 5.f;
  std::string advertiseIp;
  std::string steamDll;
  std::string sessionFile;
};

enum class Phase {
  Idle,
  Connecting,
  InSession,
  Paused,
};

struct Status {
  Phase phase = Phase::Idle;
  bool steamDegraded = false;
  bool simulationPaused = false;
  uint32_t sessionId = 0;
  uint32_t pauseEpoch = 0;
  std::string detail;
};

// While this is true, both peers must hold the simulation. It clears only after
// the direct link is back and both sides have finished the resume handshake.
inline bool ShouldFreezeSimulation(const Status& status) { return status.simulationPaused; }

class SessionController {
 public:
  explicit SessionController(NetConfig config);

  bool StartHost(uint32_t existingSession = 0);
  bool JoinPeer(const std::string& ip, uint16_t port, uint32_t sessionId);
  bool InviteFriend(uint64_t friendSteamId);
  bool JoinFromSteamFriend(uint64_t onlyFriend);
  bool ResumeSaved();

  void Tick(float dt);
  bool SendGameplay(const uint8_t* data, size_t len);

  // Test and runtime hook. A Steam outage must not close the UDP session.
  void ForceSteamDown(bool down);

  // Test hook for a dropped internet path. The socket stays open.
  void SetLinkMuted(bool muted);

  Status GetStatus() const;
  const std::string& LastError() const { return lastError_; }

 private:
  void RememberPeer(const std::string& ip, uint16_t port);
  void SendHello();
  void SendPause();
  void SendResumeVote();
  void SendResumeAck(uint32_t token);
  void EnterPause(uint32_t observedToken);
  void Unpause(uint32_t token);
  void Handle(const Packet& packet);
  void PromoteIfFreshHandshake();
  void TryResume();
  void PumpSteam();
  void SaveSession() const;
  void Log(const std::string& line);
  uint32_t CurrentToken() const;
  bool LinkFresh() const { return secondsSincePacket_ <= config_.linkTimeoutSeconds; }

  NetConfig config_;
  DirectLink link_;
  SteamDiscovery steam_;
  Phase phase_ = Phase::Idle;
  bool isHost_ = false;
  bool steamDegraded_ = false;
  bool forceSteamDown_ = false;
  bool steamTried_ = false;
  bool simulationPaused_ = false;
  bool havePeerVote_ = false;
  bool sawLivePacket_ = false;
  uint32_t sessionId_ = 0;
  uint32_t localOutage_ = 0;
  uint32_t resumeToken_ = 0;
  uint32_t peerVote_ = 0;
  uint32_t ackedSent_ = 0;
  uint32_t peerAck_ = 0;
  uint32_t lastCompletedToken_ = 0;
  float secondsSincePacket_ = 0.f;
  float heartbeatAccum_ = 0.f;
  float retryAccum_ = 0.f;
  float retryDelay_ = 0.5f;
  std::string detail_ = "idle";
  std::string lastError_;
  std::string advertiseIp_;
};

const char* PhaseName(Phase phase);
bool LoadConfig(const std::string& path, NetConfig& config, std::string& error);

}  // namespace gao
