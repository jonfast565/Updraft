# Building Updraft

You need CMake 3.21 or newer, Ninja, a C++20 compiler, and Qt 6.8 or newer with Qt Quick for the windows. Releases for every platform come from one command: [releases.md](releases.md).

## On a Mac

```
brew install cmake ninja libsodium zstd openssl@3 pugixml utf8proc pcre2 libidn2 libpng boost doctest libvterm opus speexdsp miniaudio
cmake --preset mac-debug
cmake --build --preset mac-debug
ctest --preset mac-debug -E native
```

- The presets are in `CMakePresets.json` and look for Qt in `~/Qt/6.11.0/macos`. `mac-release`, `mac-asan` and `mac-tsan` are the others.
- `brew install md4c fpc` adds the help in the systems' own viewers. Without them it opens in a window of ours.
- With [ccache](https://ccache.dev) installed, a second build folder takes what the first one compiled.

## Linux

The same libraries from the distribution, and the preset `ci`. `tools/release/linux-build.sh` has the list for Debian and builds in Docker. Build on the oldest release that it is for.

| Target | Makes |
|---|---|
| `updraft_agent_deb` | the agent's `.deb`: `updraftd`, `updraftctl` and its helper, no Qt. It starts the service once there is an `/etc/updraft/agent.json`. Removing keeps that and `/var/lib/updraft`, purging deletes both |
| `updraft_release_packages` | every package this system can make |

There is no `.rpm` of the agent yet.

## Windows

vcpkg and the preset `ci`; `tools/windows-build/vm.sh` does it in a VM on a Mac: [windows.md](windows.md#building-for-windows-in-a-vm-on-a-mac).

### Windows installers

With `-DUPDRAFT_WINDOWS_SUPPORT=ON -DUPDRAFT_WINDOWS_INSTALLER=ON`, WiX 5 makes them (`dotnet tool install --global wix --version 5.0.2`, `wix extension add --global WixToolset.UI.wixext/5.0.2`). Later versions of WiX have a licence to accept or to pay for.

| Target | Installs |
|---|---|
| `updraft_msi` | the agent as the service `UpdraftAgent`, its window, and `PATH`. With **Updraft Fleet** ticked also the console and `updraftctl`; that needs Windows 10 (1809) or newer with a desktop |
| `updraft_fleet_server_msi` | the server as the service `UpdraftFleetServer`: [fleet-server.md](fleet-server.md#on-windows) |
| `updraft_windows_packages` | the packages (`.upkg`) that agents update these with, where they didn't come by an `.msi` |

- **Group Policy and Intune:** `msiexec /i Updraft-….msi /qn CONFIG=C:\path\agent.json`. The settings are used when the machine has none. `ADDLOCAL=Main,Fleet,Autostart` chooses the parts; without it the agent and its window are installed.
- A newer `.msi` replaces an older one and keeps its parts. Uninstalling keeps `%ProgramData%\Updraft` and `%ProgramData%\Updraft Fleet Server`.
- Before the service is installed, `updraftd prepare-state` moves aside a `ProgramData\Updraft` that another user made, and restricts the folder.

## Switches

| CMake variable | Default | |
|---|---|---|
| `CMAKE_DISABLE_FIND_PACKAGE_Qt6` | off | without Qt: the agent, `updraftctl`, the servers and their tests, no windows. The same happens when no Qt is found |
| `UPDRAFT_BUILD_CONSOLE` | on | the console, packager and IDE |
| `UPDRAFT_BUILD_TESTS` | on | |
| `UPDRAFT_BUILD_VERSION` | the one in `cmake/UpdraftVersion.cmake` | [versions.md](versions.md) |
| `UPDRAFT_STATIC_SETUP` | on | `updraft-setup-static`, for single-file installers |
| `UPDRAFT_SETUP_ROOT` | none | a root certificate built into setup: it then installs only what [that fleet approved](security.md#packages-outside-of-an-agent) |
| `UPDRAFT_WINDOWS_SUPPORT` | off | the real registry, shortcuts, services and administrator prompts of Windows. Without it, scripts for Windows run in a sandbox only |
| `UPDRAFT_SIGN_COMMAND` | none | signs the Windows installers; `{file}` is the path |
| `UPDRAFT_CODESIGN_IDENTITY` | none | macOS: the certificate for the apps |
| `UPDRAFT_WITH_POSTGRES` | `AUTO` | the server on PostgreSQL |
| `UPDRAFT_DESK_WAYLAND` | on | screen sharing on Wayland |
| `UPDRAFT_COMPILER_CACHE` | on | ccache |

## Tests

[tests/README.md](../tests/README.md) says how a suite is written. They need no screen and no network.

| | |
|---|---|
| `ctest --preset mac-debug -E native` | all but those that change the computer |
| `UPDRAFT_NATIVE_TESTS=1` | those, too. macOS asks before each change of a default app |
| `UPDRAFT_SCREENSHOTS=DIR` | saves the windows that the tests open, light and dark |
| `UPDRAFT_TEST_PG_URL=postgres://…` | the server's suites on PostgreSQL as well |
| `UPDRAFT_TEST_REAL_SECRET_STORE=1` | uses the real keychain |
| `UPDRAFT_ANSWERS_PACK=1` | writes long tables of answers anew, after a change on purpose |

The clients for old systems have compilers of their own: [old-systems.md](old-systems.md#building).

After a change to C++, Objective-C or QML run `cppherd fix .` and `cppherd check .`: [conventions.md](conventions.md).
