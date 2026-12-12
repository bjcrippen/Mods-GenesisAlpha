#pragma once

#include <cstdint>
#include <string>

namespace gao {

struct FriendJoin {
  uint64_t steamId = 0;
  std::string name;
  std::string connect;
};

// Friend-list invite and rich-presence join. Gameplay traffic does not go through here.
class SteamDiscovery {
 public:
  ~SteamDiscovery();

  bool Init(const std::string& dllPath, std::string& error);
  void Shutdown();
  bool Loaded() const { return loaded_; }
  bool IsSteamRunning() const;
  void RunCallbacks();

  bool PublishAndInvite(uint64_t friendSteamId, const std::string& connectString, std::string& error);
  bool FindFriendJoin(uint64_t onlyFriend, FriendJoin& out, std::string& error);

 private:
  bool LoadFriends(std::string& error);

  void* module_ = nullptr;
  void* client_ = nullptr;
  void* friends_ = nullptr;
  bool loaded_ = false;

  bool (__cdecl* isRunning_)() = nullptr;
  void (__cdecl* runCallbacks_)() = nullptr;
  void (__cdecl* shutdown_)() = nullptr;
  bool (__cdecl* invite_)(void*, uint64_t, const char*) = nullptr;
  bool (__cdecl* setRich_)(void*, const char*, const char*) = nullptr;
  int (__cdecl* friendCount_)(void*, int) = nullptr;
  uint64_t (__cdecl* friendByIndex_)(void*, int, int) = nullptr;
  const char* (__cdecl* friendRich_)(void*, uint64_t, const char*) = nullptr;
  const char* (__cdecl* friendName_)(void*, uint64_t) = nullptr;
};

}  // namespace gao
