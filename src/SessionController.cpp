#include "SessionController.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>

namespace gao {
namespace {

std::string Trim(std::string text) {
  while (!text.empty() && (text.back() == '\r' || text.back() == ' ' || text.back() == '\t')) {
    text.pop_back();
  }
  size_t start = 0;
  while (start < text.size() && (text[start] == ' ' || text[start] == '\t')) {
    ++start;
  }
  return text.substr(start);
}

std::string DirOf(const std::string& path) {
  const size_t slash = path.find_last_of("\\/");
  if (slash == std::string::npos) {
    return {};
  }
  return path.substr(0, slash + 1);
}

uint32_t RandomSession() {
  std::random_device device;
  std::mt19937 gen(device());
  std::uniform_int_distribution<uint32_t> dist(1, 0xffffffffu);
  return dist(gen);
}

std::vector<uint8_t> U32Payload(uint32_t value) {
  std::vector<uint8_t> payload;
  AppendU32(payload, value);
  return payload;
}

}  // namespace

const char* PhaseName(Phase phase) {
  switch (phase) {
    case Phase::Idle:
      return "idle";
    case Phase::Connecting:
      return "connecting";
    case Phase::InSession:
      return "in session";
    case Phase::Paused:
      return "paused";
  }
  return "unknown";
}

bool LoadConfig(const std::string& path, NetConfig& config, std::string& error) {
  std::ifstream in(path);
  if (!in) {
    error = "Could not open " + path;
    return false;
  }
  std::string line;
  while (std::getline(in, line)) {
    line = Trim(line);
    if (line.empty() || line[0] == '#' || line[0] == ';') {
      continue;
    }
    const size_t eq = line.find('=');
    if (eq == std::string::npos) {
      continue;
    }
    const std::string key = Trim(line.substr(0, eq));
    const std::string value = Trim(line.substr(eq + 1));
    try {
      if (key == "listen_port") {
        config.listenPort = static_cast<uint16_t>(std::stoi(value));
      } else if (key == "heartbeat_seconds") {
        config.heartbeatSeconds = std::stof(value);
      } else if (key == "link_timeout_seconds") {
        config.linkTimeoutSeconds = std::stof(value);
      } else if (key == "retry_initial_seconds") {
        config.retryInitialSeconds = std::stof(value);
      } else if (key == "retry_max_seconds") {
        config.retryMaxSeconds = std::stof(value);
      } else if (key == "advertise_ip") {
        config.advertiseIp = value;
      } else if (key == "steam_dll") {
        config.steamDll = value;
      } else if (key == "session_file") {
        config.sessionFile = DirOf(path) + value;
      }
    } catch (...) {
      error = "Bad value for " + key + " in " + path;
      return false;
    }
  }
  if (config.heartbeatSeconds <= 0.f || config.linkTimeoutSeconds <= 0.f) {
    error = "Heartbeat and link timeout must be greater than zero.";
    return false;
  }
  return true;
}

SessionController::SessionController(NetConfig config) : config_(std::move(config)) {
  retryDelay_ = config_.retryInitialSeconds;
}

bool SessionController::StartHost(uint32_t existingSession) {
  std::string error;
  if (!link_.Bind(config_.listenPort, error)) {
    lastError_ = error;
    return false;
  }
  isHost_ = true;
  sessionId_ = existingSession == 0 ? RandomSession() : existingSession;
  phase_ = Phase::Connecting;
  simulationPaused_ = false;
  secondsSincePacket_ = 0.f;
  advertiseIp_ = config_.advertiseIp.empty() ? link_.LocalIPv4() : config_.advertiseIp;
  detail_ = "hosting on UDP " + std::to_string(link_.LocalPort());
  Log(detail_ + ", session " + std::to_string(sessionId_));
  return true;
}

bool SessionController::JoinPeer(const std::string& ip, uint16_t port, uint32_t sessionId) {
  std::string error;
  if (!link_.Bind(0, error)) {
    lastError_ = error;
    return false;
  }
  isHost_ = false;
  sessionId_ = sessionId;
  RememberPeer(ip, port);
  phase_ = Phase::Connecting;
  simulationPaused_ = false;
  secondsSincePacket_ = 0.f;
  detail_ = "joining " + ip + ":" + std::to_string(port);
  Log(detail_);
  SendHello();
  return true;
}

bool SessionController::InviteFriend(uint64_t friendSteamId) {
  if (phase_ == Phase::Idle && !StartHost()) {
    return false;
  }
  if (advertiseIp_.empty()) {
    advertiseIp_ = link_.LocalIPv4();
  }
  std::string error;
  if (!steam_.Init(config_.steamDll, error)) {
    lastError_ = error;
    steamDegraded_ = true;
    Log(error + " The direct session is still available without Steam.");
    return false;
  }
  steamTried_ = true;
  const std::string connect = ConnectString(advertiseIp_, link_.LocalPort(), sessionId_);
  if (!steam_.PublishAndInvite(friendSteamId, connect, error)) {
    lastError_ = error;
    Log(error);
    return false;
  }
  detail_ = "Steam invite sent. Gameplay uses direct UDP, not Steam relay.";
  Log(detail_);
  Log("Join string: " + connect);
  return true;
}

bool SessionController::JoinFromSteamFriend(uint64_t onlyFriend) {
  std::string error;
  if (!steam_.Init(config_.steamDll, error)) {
    lastError_ = error;
    steamDegraded_ = true;
    return false;
  }
  steamTried_ = true;
  FriendJoin join;
  if (!steam_.FindFriendJoin(onlyFriend, join, error)) {
    lastError_ = error;
    return false;
  }
  std::string ip;
  uint16_t port = 0;
  uint32_t session = 0;
  if (!ParseConnectString(join.connect, ip, port, session)) {
    lastError_ = "Friend presence is missing a usable join string.";
    return false;
  }
  Log("Joining " + join.name + " from the Steam friend list.");
  return JoinPeer(ip, port, session);
}

bool SessionController::ResumeSaved() {
  if (config_.sessionFile.empty()) {
    lastError_ = "No saved session file is configured.";
    return false;
  }
  std::ifstream in(config_.sessionFile);
  if (!in) {
    lastError_ = "No saved peer at " + config_.sessionFile + ". Start once with Steam or --join.";
    return false;
  }
  std::string role;
  std::string peerIp;
  uint16_t peerPort = 0;
  uint16_t listenPort = config_.listenPort;
  uint32_t session = 0;
  std::string line;
  while (std::getline(in, line)) {
    line = Trim(line);
    const size_t eq = line.find('=');
    if (eq == std::string::npos) {
      continue;
    }
    const std::string key = line.substr(0, eq);
    const std::string value = line.substr(eq + 1);
    if (key == "role") {
      role = value;
    } else if (key == "peer_ip") {
      peerIp = value;
    } else if (key == "peer_port") {
      peerPort = static_cast<uint16_t>(std::stoi(value));
    } else if (key == "listen_port") {
      listenPort = static_cast<uint16_t>(std::stoi(value));
    } else if (key == "session") {
      session = static_cast<uint32_t>(std::stoul(value));
    }
  }
  if (session == 0 || peerIp.empty() || peerPort == 0) {
    lastError_ = "Saved session is incomplete.";
    return false;
  }
  Log("Resuming session " + std::to_string(session) + " without Steam.");
  if (role == "host") {
    config_.listenPort = listenPort;
    if (!StartHost(session)) {
      return false;
    }
    RememberPeer(peerIp, peerPort);
    SendHello();
    return true;
  }
  return JoinPeer(peerIp, peerPort, session);
}

void SessionController::Tick(float dt) {
  if (phase_ == Phase::Idle) {
    return;
  }
  PumpSteam();
  sawLivePacket_ = false;
  for (const Packet& packet : link_.Poll()) {
    Handle(packet);
  }
  PromoteIfFreshHandshake();

  if (phase_ == Phase::Connecting || phase_ == Phase::InSession || phase_ == Phase::Paused) {
    secondsSincePacket_ += dt;
  }

  if (phase_ == Phase::InSession && secondsSincePacket_ > config_.linkTimeoutSeconds) {
    EnterPause(0);
    Log("Internet path dropped. Both peers hold pause and retry the same session.");
  }

  heartbeatAccum_ += dt;
  retryAccum_ += dt;

  if (phase_ == Phase::InSession && heartbeatAccum_ >= config_.heartbeatSeconds) {
    heartbeatAccum_ = 0.f;
    Packet beat;
    beat.type = Msg::Heartbeat;
    beat.sessionId = sessionId_;
    link_.Send(beat);
  }

  if ((phase_ == Phase::Connecting || phase_ == Phase::Paused) && retryAccum_ >= retryDelay_) {
    retryAccum_ = 0.f;
    SendHello();
    if (phase_ == Phase::Paused && !LinkFresh()) {
      SendPause();
      detail_ = "paused, retrying direct link in " + std::to_string(retryDelay_) + "s";
    }
    retryDelay_ = std::min(config_.retryMaxSeconds, retryDelay_ * 2.f);
  }

  if (phase_ == Phase::Paused && LinkFresh() && heartbeatAccum_ >= config_.heartbeatSeconds) {
    heartbeatAccum_ = 0.f;
    TryResume();
  }
}

bool SessionController::SendGameplay(const uint8_t* data, size_t len) {
  if (phase_ != Phase::InSession || simulationPaused_ || data == nullptr || len == 0 || len > kMaxPayload) {
    return false;
  }
  Packet packet;
  packet.type = Msg::Gameplay;
  packet.sessionId = sessionId_;
  packet.payload.assign(data, data + len);
  return link_.Send(packet);
}

void SessionController::ForceSteamDown(bool down) {
  forceSteamDown_ = down;
  if (down && !steamDegraded_) {
    steamDegraded_ = true;
    Log("Steam dropped. Direct P2P stays up; no re-invite.");
  }
}

void SessionController::SetLinkMuted(bool muted) { link_.SetMuted(muted); }

Status SessionController::GetStatus() const {
  Status status;
  status.phase = phase_;
  status.steamDegraded = steamDegraded_;
  status.simulationPaused = simulationPaused_;
  status.sessionId = sessionId_;
  status.pauseEpoch = localOutage_;
  status.detail = detail_;
  return status;
}

void SessionController::RememberPeer(const std::string& ip, uint16_t port) {
  if (ip.empty() || port == 0) {
    return;
  }
  const bool changed = !link_.HasPeer() || link_.PeerIp() != ip || link_.PeerPort() != port;
  link_.SetPeer(ip, port);
  if (changed && phase_ != Phase::Idle) {
    Log("Peer endpoint " + ip + ":" + std::to_string(port));
  }
}

void SessionController::SendHello() {
  Packet packet;
  packet.type = Msg::Hello;
  packet.sessionId = sessionId_;
  packet.payload = U32Payload(sessionId_);
  link_.Send(packet);
}

void SessionController::SendPause() {
  Packet packet;
  packet.type = Msg::Pause;
  packet.sessionId = sessionId_;
  packet.payload = U32Payload(CurrentToken());
  link_.Send(packet);
}

void SessionController::SendResumeVote() {
  Packet packet;
  packet.type = Msg::ResumeVote;
  packet.sessionId = sessionId_;
  packet.payload = U32Payload(CurrentToken());
  link_.Send(packet);
}

void SessionController::SendResumeAck(uint32_t token) {
  Packet packet;
  packet.type = Msg::ResumeAck;
  packet.sessionId = sessionId_;
  packet.payload = U32Payload(token);
  link_.Send(packet);
  ackedSent_ = token;
}

void SessionController::EnterPause(uint32_t observedToken) {
  if (phase_ != Phase::Paused) {
    ++localOutage_;
    phase_ = Phase::Paused;
    simulationPaused_ = true;
    havePeerVote_ = false;
    peerVote_ = 0;
    ackedSent_ = 0;
    peerAck_ = 0;
    retryDelay_ = config_.retryInitialSeconds;
    retryAccum_ = 0.f;
    heartbeatAccum_ = 0.f;
    detail_ = "paused for both peers until the direct link returns";
    Log(detail_ + " (epoch " + std::to_string(localOutage_) + ")");
  }
  resumeToken_ = std::max(resumeToken_, std::max(localOutage_, observedToken));
}

void SessionController::Unpause(uint32_t token) {
  phase_ = Phase::InSession;
  simulationPaused_ = false;
  havePeerVote_ = false;
  peerVote_ = 0;
  ackedSent_ = 0;
  peerAck_ = 0;
  lastCompletedToken_ = token;
  retryDelay_ = config_.retryInitialSeconds;
  secondsSincePacket_ = 0.f;
  detail_ = "session resumed on the same direct link";
  Log(detail_ + " (token " + std::to_string(token) + ")");
  SaveSession();
}

void SessionController::Handle(const Packet& packet) {
  if (sessionId_ != 0 && packet.sessionId != 0 && packet.sessionId != sessionId_ && packet.type != Msg::Hello &&
      packet.type != Msg::HelloAck) {
    return;
  }
  sawLivePacket_ = true;
  secondsSincePacket_ = 0.f;
  retryDelay_ = config_.retryInitialSeconds;
  RememberPeer(packet.fromIp, packet.fromPort);

  switch (packet.type) {
    case Msg::Hello: {
      const uint32_t want = PayloadU32(packet.payload);
      if (isHost_) {
        if (sessionId_ == 0) {
          sessionId_ = want != 0 ? want : RandomSession();
        }
        if (want != 0 && want != sessionId_) {
          return;
        }
      }
      Packet ack;
      ack.type = Msg::HelloAck;
      ack.sessionId = sessionId_;
      ack.payload = U32Payload(sessionId_);
      link_.Send(ack);
      if (phase_ == Phase::Paused) {
        SendPause();
      }
      break;
    }
    case Msg::HelloAck: {
      const uint32_t assigned = PayloadU32(packet.payload);
      if (!isHost_ && assigned != 0) {
        sessionId_ = assigned;
      }
      break;
    }
    case Msg::Heartbeat:
      break;
    case Msg::Pause: {
      const uint32_t token = PayloadU32(packet.payload);
      // A pause for an outage we already finished is the peer still catching up.
      // Answer it with resume and keep playing.
      if (token <= lastCompletedToken_) {
        if (phase_ == Phase::InSession) {
          SendResumeAck(lastCompletedToken_);
        }
        break;
      }
      const bool wasPlaying = phase_ == Phase::InSession;
      EnterPause(token);
      if (wasPlaying) {
        Log("Peer lost the path. Pausing here too.");
        SendPause();
      }
      break;
    }
    case Msg::ResumeVote: {
      const uint32_t token = PayloadU32(packet.payload);
      if (phase_ == Phase::InSession && token <= lastCompletedToken_) {
        SendResumeAck(lastCompletedToken_);
        break;
      }
      if (phase_ == Phase::InSession && token > lastCompletedToken_) {
        EnterPause(token);
        Log("Peer is paused. Holding local simulation until both can resume.");
      }
      peerVote_ = token;
      havePeerVote_ = true;
      resumeToken_ = std::max(resumeToken_, token);
      TryResume();
      break;
    }
    case Msg::ResumeAck: {
      const uint32_t token = PayloadU32(packet.payload);
      if (token != 0 && token == CurrentToken()) {
        peerAck_ = token;
        if (phase_ == Phase::Paused && ackedSent_ == token) {
          Unpause(token);
        }
      }
      break;
    }
    case Msg::Gameplay:
      if (simulationPaused_ || phase_ != Phase::InSession) {
        break;
      }
      detail_ = "gameplay packet " + std::to_string(packet.payload.size()) + " bytes";
      break;
    default:
      break;
  }
}

void SessionController::PromoteIfFreshHandshake() {
  if (phase_ == Phase::Connecting && sawLivePacket_ && !simulationPaused_) {
    phase_ = Phase::InSession;
    detail_ = "direct link up";
    Log("Direct link up. Session " + std::to_string(sessionId_) +
        " does not depend on Steam relay.");
    SaveSession();
  }
}

void SessionController::TryResume() {
  if (phase_ != Phase::Paused || !LinkFresh()) {
    return;
  }
  const uint32_t token = CurrentToken();
  SendResumeVote();
  if (!havePeerVote_ || peerVote_ != token) {
    detail_ = "link back, waiting for the other peer before resuming";
    return;
  }
  SendResumeAck(token);
  detail_ = "link back, confirming resume with the other peer";
  if (peerAck_ == token) {
    Unpause(token);
  }
}

void SessionController::PumpSteam() {
  if (!steamTried_ && !steam_.Loaded()) {
    if (forceSteamDown_) {
      steamDegraded_ = true;
    }
    return;
  }
  if (forceSteamDown_ || !steam_.IsSteamRunning()) {
    if (!steamDegraded_) {
      steamDegraded_ = true;
      Log("Steam dropped. Direct P2P stays up; play continues without a new invite.");
    }
    return;
  }
  steam_.RunCallbacks();
}

void SessionController::SaveSession() const {
  if (config_.sessionFile.empty() || !link_.HasPeer() || sessionId_ == 0) {
    return;
  }
  std::ofstream out(config_.sessionFile, std::ios::trunc);
  if (!out) {
    return;
  }
  out << "role=" << (isHost_ ? "host" : "client") << "\n";
  out << "session=" << sessionId_ << "\n";
  out << "listen_port=" << link_.LocalPort() << "\n";
  out << "peer_ip=" << link_.PeerIp() << "\n";
  out << "peer_port=" << link_.PeerPort() << "\n";
}

void SessionController::Log(const std::string& line) {
  std::cout << "[GenesisAlphaMod] " << line << "\n";
}

uint32_t SessionController::CurrentToken() const {
  return std::max(resumeToken_, std::max(localOutage_, peerVote_));
}

}  // namespace gao
