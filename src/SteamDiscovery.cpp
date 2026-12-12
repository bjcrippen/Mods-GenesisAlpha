#include "SteamDiscovery.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>

namespace gao {
namespace {

constexpr int kFriendFlagImmediate = 0x04;

template <typename T>
T LoadFn(HMODULE module, const char* name) {
  return reinterpret_cast<T>(GetProcAddress(module, name));
}

}  // namespace

SteamDiscovery::~SteamDiscovery() { Shutdown(); }

bool SteamDiscovery::Init(const std::string& dllPath, std::string& error) {
  if (loaded_) {
    return true;
  }
  const int wideLen = MultiByteToWideChar(CP_UTF8, 0, dllPath.c_str(), -1, nullptr, 0);
  if (wideLen <= 0) {
    error = "Steam DLL path is not valid.";
    return false;
  }
  std::wstring wide(static_cast<size_t>(wideLen), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, dllPath.c_str(), -1, wide.data(), wideLen);

  const size_t slash = wide.find_last_of(L"\\/");
  if (slash != std::wstring::npos) {
    SetDllDirectoryW(wide.substr(0, slash).c_str());
  }
  module_ = LoadLibraryW(wide.c_str());
  SetDllDirectoryW(nullptr);
  if (!module_) {
    error = "Could not load steam_api64.dll from the game install.";
    return false;
  }
  auto* module = static_cast<HMODULE>(module_);

  auto init = LoadFn<bool(__cdecl*)()>(module, "SteamAPI_Init");
  isRunning_ = LoadFn<bool(__cdecl*)()>(module, "SteamAPI_IsSteamRunning");
  runCallbacks_ = LoadFn<void(__cdecl*)()>(module, "SteamAPI_RunCallbacks");
  shutdown_ = LoadFn<void(__cdecl*)()>(module, "SteamAPI_Shutdown");
  auto create = LoadFn<void*(__cdecl*)(const char*)>(module, "SteamInternal_CreateInterface");
  auto getUser = LoadFn<int(__cdecl*)()>(module, "SteamAPI_GetHSteamUser");
  auto getPipe = LoadFn<int(__cdecl*)()>(module, "SteamAPI_GetHSteamPipe");
  auto getFriends = LoadFn<void*(__cdecl*)(void*, int, int, const char*)>(
      module, "SteamAPI_ISteamClient_GetISteamFriends");
  invite_ = LoadFn<bool(__cdecl*)(void*, uint64_t, const char*)>(module, "SteamAPI_ISteamFriends_InviteUserToGame");
  setRich_ = LoadFn<bool(__cdecl*)(void*, const char*, const char*)>(module, "SteamAPI_ISteamFriends_SetRichPresence");
  friendCount_ = LoadFn<int(__cdecl*)(void*, int)>(module, "SteamAPI_ISteamFriends_GetFriendCount");
  friendByIndex_ = LoadFn<uint64_t(__cdecl*)(void*, int, int)>(module, "SteamAPI_ISteamFriends_GetFriendByIndex");
  friendRich_ = LoadFn<const char*(__cdecl*)(void*, uint64_t, const char*)>(
      module, "SteamAPI_ISteamFriends_GetFriendRichPresence");
  friendName_ = LoadFn<const char*(__cdecl*)(void*, uint64_t)>(module, "SteamAPI_ISteamFriends_GetFriendPersonaName");

  if (!init || !isRunning_ || !runCallbacks_ || !create || !getUser || !getPipe || !getFriends || !invite_ ||
      !setRich_ || !friendCount_ || !friendByIndex_ || !friendRich_) {
    error = "steam_api64.dll is missing the friend-list exports this mod needs.";
    Shutdown();
    return false;
  }
  if (!init()) {
    error = "Steam did not initialize. Keep Steam running to send or accept a friend invite.";
    Shutdown();
    return false;
  }

  const char* clientVersions[] = {"SteamClient017", "SteamClient018", "SteamClient019", "SteamClient020"};
  for (const char* version : clientVersions) {
    client_ = create(version);
    if (client_) {
      break;
    }
  }
  const char* friendVersions[] = {"SteamFriends015", "SteamFriends016", "SteamFriends017"};
  for (const char* version : friendVersions) {
    friends_ = getFriends(client_, getUser(), getPipe(), version);
    if (friends_) {
      break;
    }
  }
  if (!client_ || !friends_) {
    error = "Steam is running, but the friends interface did not load.";
    Shutdown();
    return false;
  }
  loaded_ = true;
  return true;
}

void SteamDiscovery::Shutdown() {
  if (shutdown_ && loaded_) {
    shutdown_();
  }
  if (module_) {
    FreeLibrary(static_cast<HMODULE>(module_));
  }
  module_ = nullptr;
  client_ = nullptr;
  friends_ = nullptr;
  loaded_ = false;
  isRunning_ = nullptr;
  runCallbacks_ = nullptr;
  shutdown_ = nullptr;
  invite_ = nullptr;
  setRich_ = nullptr;
  friendCount_ = nullptr;
  friendByIndex_ = nullptr;
  friendRich_ = nullptr;
  friendName_ = nullptr;
}

bool SteamDiscovery::IsSteamRunning() const {
  return loaded_ && isRunning_ && isRunning_();
}

void SteamDiscovery::RunCallbacks() {
  if (loaded_ && runCallbacks_) {
    runCallbacks_();
  }
}

bool SteamDiscovery::LoadFriends(std::string& error) {
  if (!loaded_ || !friends_) {
    error = "Steam friends are not available.";
    return false;
  }
  return true;
}

bool SteamDiscovery::PublishAndInvite(uint64_t friendSteamId, const std::string& connectString, std::string& error) {
  if (!LoadFriends(error)) {
    return false;
  }
  if (!setRich_(friends_, "status", "Hosting a Genesis Alpha session") ||
      !setRich_(friends_, "connect", connectString.c_str())) {
    error = "Steam rejected the join-game presence.";
    return false;
  }
  if (!invite_(friends_, friendSteamId, connectString.c_str())) {
    error = "Steam could not invite that friend. Check the SteamID and that they are online.";
    return false;
  }
  return true;
}

bool SteamDiscovery::FindFriendJoin(uint64_t onlyFriend, FriendJoin& out, std::string& error) {
  if (!LoadFriends(error)) {
    return false;
  }
  const int count = friendCount_(friends_, kFriendFlagImmediate);
  for (int i = 0; i < count; ++i) {
    const uint64_t steamId = friendByIndex_(friends_, i, kFriendFlagImmediate);
    if (onlyFriend != 0 && steamId != onlyFriend) {
      continue;
    }
    const char* connect = friendRich_(friends_, steamId, "connect");
    if (!connect || connect[0] == '\0') {
      continue;
    }
    if (std::string(connect).find("genesis-alpha-mod") == std::string::npos) {
      continue;
    }
    out.steamId = steamId;
    out.connect = connect;
    out.name = friendName_ ? friendName_(friends_, steamId) : "";
    return true;
  }
  error = "No friend is advertising a Genesis Alpha session.";
  return false;
}

}  // namespace gao
