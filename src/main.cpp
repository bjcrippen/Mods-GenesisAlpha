#include "SessionController.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>

#include <atomic>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>

namespace {

std::atomic<bool> gStop{false};

BOOL WINAPI OnConsoleCtrl(DWORD) {
  gStop = true;
  return TRUE;
}

std::string ExeDir() {
  wchar_t buffer[MAX_PATH] = {};
  const DWORD n = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
  std::wstring wide(buffer, n);
  const size_t slash = wide.find_last_of(L"\\/");
  if (slash == std::wstring::npos) {
    return {};
  }
  wide.resize(slash + 1);
  const int bytes = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
  std::string out(static_cast<size_t>(bytes > 0 ? bytes - 1 : 0), '\0');
  if (bytes > 1) {
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, out.data(), bytes, nullptr, nullptr);
  }
  return out;
}

bool ParseEndpoint(const std::string& text, std::string& ip, uint16_t& port) {
  const size_t colon = text.rfind(':');
  if (colon == std::string::npos) {
    return false;
  }
  ip = text.substr(0, colon);
  try {
    const int value = std::stoi(text.substr(colon + 1));
    if (value <= 0 || value > 65535) {
      return false;
    }
    port = static_cast<uint16_t>(value);
  } catch (...) {
    return false;
  }
  return !ip.empty();
}

void Usage() {
  std::cout
      << "Genesis Alpha mod\n"
      << "  GenesisAlphaMod --self-test\n"
      << "  GenesisAlphaMod --host [--invite <steamid64>]\n"
      << "  GenesisAlphaMod --join <ip:port> [--session <id>]\n"
      << "  GenesisAlphaMod --steam-join [--friend <steamid64>]\n"
      << "  GenesisAlphaMod --resume\n"
      << "  Optional: --config <ModNetwork.ini>\n";
}

int RunLoop(gao::SessionController& session) {
  SetConsoleCtrlHandler(OnConsoleCtrl, TRUE);
  auto previous = std::chrono::steady_clock::now();
  gao::Phase last = gao::Phase::Idle;
  bool lastPaused = false;
  while (!gStop) {
    const auto now = std::chrono::steady_clock::now();
    const float dt = std::chrono::duration<float>(now - previous).count();
    previous = now;
    session.Tick(dt > 0.f && dt < 1.f ? dt : 0.01f);
    const gao::Status status = session.GetStatus();
    if (status.phase != last || status.simulationPaused != lastPaused) {
      std::cout << "[GenesisAlphaMod] state " << gao::PhaseName(status.phase)
                << (status.simulationPaused ? " (simulation held)" : "") << " — " << status.detail << "\n";
      last = status.phase;
      lastPaused = status.simulationPaused;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return 0;
}

int SelfTest() {
  gao::NetConfig hostConfig;
  hostConfig.listenPort = 27115;
  hostConfig.heartbeatSeconds = 0.05f;
  hostConfig.linkTimeoutSeconds = 0.2f;
  hostConfig.retryInitialSeconds = 0.05f;
  hostConfig.retryMaxSeconds = 0.1f;

  gao::NetConfig clientConfig = hostConfig;
  clientConfig.listenPort = 0;

  gao::SessionController host(hostConfig);
  gao::SessionController client(clientConfig);
  if (!host.StartHost(424242) || !client.JoinPeer("127.0.0.1", 27115, 424242)) {
    std::cerr << host.LastError() << "\n" << client.LastError() << "\n";
    return 1;
  }

  bool linked = false;
  for (int i = 0; i < 40 && !linked; ++i) {
    host.Tick(0.05f);
    client.Tick(0.05f);
    linked = host.GetStatus().phase == gao::Phase::InSession && client.GetStatus().phase == gao::Phase::InSession;
  }
  if (!linked) {
    std::cerr << "Self-test: direct link did not come up.\n";
    return 1;
  }
  const uint32_t session = host.GetStatus().sessionId;

  host.SetLinkMuted(true);
  client.SetLinkMuted(true);
  bool bothPaused = false;
  for (int i = 0; i < 20 && !bothPaused; ++i) {
    host.Tick(0.05f);
    client.Tick(0.05f);
    bothPaused = host.GetStatus().simulationPaused && client.GetStatus().simulationPaused;
  }
  if (!bothPaused) {
    std::cerr << "Self-test: both peers did not pause when the path dropped.\n";
    return 1;
  }

  host.SetLinkMuted(false);
  client.SetLinkMuted(false);
  bool bothBack = false;
  for (int i = 0; i < 80 && !bothBack; ++i) {
    host.Tick(0.05f);
    client.Tick(0.05f);
    const gao::Status hs = host.GetStatus();
    const gao::Status cs = client.GetStatus();
    bothBack = hs.phase == gao::Phase::InSession && cs.phase == gao::Phase::InSession && !hs.simulationPaused &&
               !cs.simulationPaused && hs.sessionId == session && cs.sessionId == session;
  }
  if (!bothBack) {
    std::cerr << "Self-test: session did not resume without a new invite.\n";
    std::cerr << "host " << gao::PhaseName(host.GetStatus().phase) << " client "
              << gao::PhaseName(client.GetStatus().phase) << "\n";
    return 1;
  }

  host.ForceSteamDown(true);
  client.ForceSteamDown(true);
  for (int i = 0; i < 10; ++i) {
    host.Tick(0.05f);
    client.Tick(0.05f);
  }
  const gao::Status hostAfter = host.GetStatus();
  const gao::Status clientAfter = client.GetStatus();
  if (!hostAfter.steamDegraded || !clientAfter.steamDegraded || hostAfter.simulationPaused ||
      clientAfter.simulationPaused || hostAfter.phase != gao::Phase::InSession) {
    std::cerr << "Self-test: Steam loss changed the direct session.\n";
    return 1;
  }

  const uint8_t payload[] = {1, 2, 3, 4};
  if (!host.SendGameplay(payload, sizeof(payload))) {
    std::cerr << "Self-test: resumed session refused gameplay.\n";
    return 1;
  }
  std::cout << "Self-test passed. Session " << session
            << " survived a dropped path and a Steam drop without a new invite.\n";
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  bool selfTest = false;
  bool host = false;
  bool resume = false;
  bool steamJoin = false;
  std::string join;
  std::string invite;
  std::string friendId;
  std::string sessionText;
  std::string configPath = ExeDir() + "config\\ModNetwork.ini";

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    auto need = [&](std::string& dest) {
      if (i + 1 >= argc) {
        return false;
      }
      dest = argv[++i];
      return true;
    };
    if (arg == "--self-test") {
      selfTest = true;
    } else if (arg == "--host") {
      host = true;
    } else if (arg == "--resume") {
      resume = true;
    } else if (arg == "--steam-join") {
      steamJoin = true;
    } else if (arg == "--join") {
      if (!need(join)) {
        Usage();
        return 1;
      }
    } else if (arg == "--invite") {
      if (!need(invite)) {
        Usage();
        return 1;
      }
    } else if (arg == "--friend") {
      if (!need(friendId)) {
        Usage();
        return 1;
      }
    } else if (arg == "--session") {
      if (!need(sessionText)) {
        Usage();
        return 1;
      }
    } else if (arg == "--config") {
      if (!need(configPath)) {
        Usage();
        return 1;
      }
    } else if (arg == "--help" || arg == "-h") {
      Usage();
      return 0;
    } else {
      Usage();
      return 1;
    }
  }

  if (selfTest) {
    return SelfTest();
  }

  gao::NetConfig config;
  std::string error;
  if (!gao::LoadConfig(configPath, config, error)) {
    std::cerr << error << "\n";
    return 1;
  }
  gao::SessionController session(config);

  if (resume) {
    if (!session.ResumeSaved()) {
      std::cerr << session.LastError() << "\n";
      return 1;
    }
    return RunLoop(session);
  }
  if (steamJoin) {
    uint64_t only = 0;
    if (!friendId.empty()) {
      only = std::stoull(friendId);
    }
    if (!session.JoinFromSteamFriend(only)) {
      std::cerr << session.LastError() << "\n";
      return 1;
    }
    return RunLoop(session);
  }
  if (!join.empty()) {
    std::string ip;
    uint16_t port = 0;
    uint32_t sessionId = 0;
    if (!sessionText.empty()) {
      sessionId = static_cast<uint32_t>(std::stoul(sessionText));
    }
    if (!ParseEndpoint(join, ip, port) || !session.JoinPeer(ip, port, sessionId)) {
      std::cerr << (session.LastError().empty() ? "Join address must look like 192.168.1.5:27015" : session.LastError())
                << "\n";
      return 1;
    }
    return RunLoop(session);
  }
  if (host || !invite.empty()) {
    if (!session.StartHost()) {
      std::cerr << session.LastError() << "\n";
      return 1;
    }
    if (!invite.empty()) {
      const uint64_t steamId = std::stoull(invite);
      if (!session.InviteFriend(steamId)) {
        std::cerr << session.LastError() << "\n";
        std::cerr << "Host is still running. A friend can join the printed address without Steam.\n";
      }
    }
    return RunLoop(session);
  }

  Usage();
  return 1;
}
