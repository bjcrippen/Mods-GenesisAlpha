// Small proxy launcher installed as Genesis.exe. Starts the mod session, then the game.
// Build at install time: cl /nologo /EHsc /O2 GameLauncher.cpp /Fe:GenesisGameLauncher.exe /link /SUBSYSTEM:WINDOWS

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>

namespace {

std::wstring DirectoryOf(const std::wstring& path) {
  const size_t slash = path.find_last_of(L"\\/");
  if (slash == std::wstring::npos) {
    return path;
  }
  return path.substr(0, slash + 1);
}

std::wstring Quote(const std::wstring& value) {
  return L"\"" + value + L"\"";
}

bool Launch(const std::wstring& exe, const std::wstring& args, DWORD flags, bool wait) {
  if (exe.empty() || GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) {
    return false;
  }
  std::wstring cmd = Quote(exe);
  if (!args.empty()) {
    cmd += L" " + args;
  }
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  std::wstring mutableCmd = cmd;
  if (!CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE, flags, nullptr, nullptr, &si,
                      &pi)) {
    return false;
  }
  CloseHandle(pi.hThread);
  if (wait) {
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    return code == 0;
  }
  CloseHandle(pi.hProcess);
  return true;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  wchar_t self[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, self, MAX_PATH);
  const std::wstring gameRoot = DirectoryOf(self);
  const std::wstring modExe = gameRoot + L"GenesisAlphaMod\\GenesisAlphaMod.exe";
  const std::wstring shipping = gameRoot + L"Genesis\\Binaries\\Win64\\Genesis-Win64-Shipping.exe";
  const std::wstring fallback = gameRoot + L"Genesis.exe.original";

  std::wstring gameExe = shipping;
  if (GetFileAttributesW(gameExe.c_str()) == INVALID_FILE_ATTRIBUTES) {
    gameExe = fallback;
  }

  Launch(modExe, L"--resume", CREATE_NO_WINDOW, false);
  if (GetFileAttributesW(modExe.c_str()) != INVALID_FILE_ATTRIBUTES) {
    Launch(modExe, L"--host", CREATE_NO_WINDOW, false);
  }

  if (!Launch(gameExe, L"", 0, true) && gameExe != fallback) {
    Launch(fallback, L"", 0, true);
  }
  return 0;
}