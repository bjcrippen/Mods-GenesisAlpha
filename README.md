# Genesis Alpha mod

Peer-to-peer session mod for the installed copy of Genesis Alpha One Deluxe Edition (Steam app 712190).

Steam is used only so a friend can join from the friend list. After the two computers have each other's address, gameplay packets travel on a direct UDP socket. That socket is not Steam's relay. If Steam quits or loses its connection, the session stays up. If the internet path itself drops, both sides pause, retry that same socket, and resume together without a new Steam invite.

## What the install actually contains

The game is installed at:

`D:\SteamLibrary\steamapps\common\Genesis Alpha One`

That folder was created on 11 December 2026 at 9:49 PM, when Steam finished staging the Deluxe Edition. The shipping files themselves are a 2020 Unreal Engine 4 cook (the non-UFS manifest dates the game exe to 12 October 2020).

| Path | Role |
| --- | --- |
| `Genesis.exe` | Launcher stub |
| `Genesis\Binaries\Win64\Genesis-Win64-Shipping.exe` | Cooked game |
| `Genesis\Content\Paks\Genesis-WindowsNoEditor.pak` | All cooked content, one pak |
| `Engine\Binaries\ThirdParty\Steamworks\Steamv142\Win64\steam_api64.dll` | Steamworks SDK 1.42, file version 4.28.51.7 |
| `Genesis Alpha One - Soundtrack\` | Soundtrack depot |

There is no `Genesis\Plugins` folder, no `~mods` folder, no loose `DefaultEngine.ini`, and no script or Lua files. Runtime config under `%LOCALAPPDATA%\Genesis\Saved\Config\WindowsNoEditor\Engine.ini` only lists content paths (including `AuraSDKPlugin`). It has no NetDriver block. The shipping exe contains Unreal symbols such as `OnlineSubsystemSteam`, `CreateSession`, `JoinSession`, `ListenServer`, and `SteamNetworking`, which is normal for a stock engine link. There is no dedicated-server executable and no shipped multiplayer mode to switch on.

This project is therefore a session program that loads the game's `steam_api64.dll` for friend invites, and carries its own direct link for play. It does not replace that DLL and it does not patch the shipping exe. `ShouldFreezeSimulation()` in `src/SessionController.hpp` is the flag a later game hook would read. This build holds that flag, and refuses gameplay packets while it is set. It does not freeze the Unreal simulation inside `Genesis-Win64-Shipping.exe`, because that cook has no mod loader.

## Design notes

**Friend join.** The host calls Steam `SetRichPresence("connect", ...)` and `InviteUserToGame`. The connect string looks like `genesis-alpha-mod host=192.168.1.10 port=27015 session=12345`. The joining player reads that string from the friend list (`--steam-join`). Steam is not on the packet path after that.

**Steam drop.** Each tick checks `SteamAPI_IsSteamRunning` only if Steam was started for an invite. If Steam is gone, the mod sets a degraded flag and stops calling Steam. It does not close the UDP socket, does not clear the session id, and does not require another invite. `--resume` reconnects from `config\last_peer.txt` with Steam left offline.

**Internet drop.** If no direct packet arrives within `link_timeout_seconds`, the local side pauses and sends `Pause`. The other side pauses as soon as it sees `Pause`, or on its own timeout if the path is fully down. Both sides keep the session id and the last peer address.

**Retry.** While paused, both sides resend `Hello` on a backoff from `retry_initial_seconds` up to `retry_max_seconds`. A reply refreshes the link. Nobody has to restart or re-invite.

**Mutual resume.** A restored socket is not enough to unpause. Each side sends `ResumeVote` for the shared pause token, then `ResumeAck`. Simulation stays held until both have acknowledged that token. Gameplay packets are dropped while the hold is on, so one side cannot run ahead.

## Build

A compiled exe is already at `build\GenesisAlphaMod.exe`, with `steam_appid.txt` and `config\` beside it. `--self-test` passed: both peers paused when the direct path was cut, resumed on the same session, and stayed connected when Steam was marked down.

Rebuild from this folder with CMake and the Visual Studio C++ tools:

```
cmake -S . -B build
cmake --build build --config Release
```

CMake copies `steam_appid.txt` and `config\` next to the exe. The multi-config exe lands in `build\Release\`. The existing compile is `build\GenesisAlphaMod.exe`. Either one runs the self-test:

```
build\GenesisAlphaMod.exe --self-test
```

## Run

Host and invite a friend (Steam running, you own app 712190):

```
GenesisAlphaMod.exe --host --invite 7656119xxxxxxxxxx
```

That friend, after the invite:

```
GenesisAlphaMod.exe --steam-join
```

Same session with no Steam, using the address the host printed:

```
GenesisAlphaMod.exe --join 192.168.1.10:27015 --session <id>
```

After the link has been up once, either machine can come back without Steam:

```
GenesisAlphaMod.exe --resume
```

`config\ModNetwork.ini` sets the listen port, heartbeat, timeout, retry, and the path to the game's `steam_api64.dll`. Override a public address with `advertise_ip` if the automatic LAN address is wrong.

Direct UDP needs a path between the two computers. On a home LAN this works as-is. Across the internet, forward `listen_port` on the host or set `advertise_ip` to the host's public address. The mod will not fall back to Steam's relay, including when that would otherwise hide a failed direct path.
