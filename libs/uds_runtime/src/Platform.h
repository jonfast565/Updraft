// +--------------------------------------------------------------------------------------------------+
// | File:        Platform.h                                                                          |
// | Description: Whether script operations use Windows' own calls in this build, and where its       |
// |              environment variables come from.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/EnvBackend.h"

#include <memory>

// Internal: platform-integration helpers shared by the op modules (shortcuts, services, registry). UTF-8 std strings.
namespace updraft::uds
{

#if defined(UPDRAFT_WINDOWS_SUPPORT) && defined(_WIN32)
// True only when built with -DUPDRAFT_WINDOWS_SUPPORT=ON on Windows: real registry / .lnk / SCM access.
inline constexpr bool kWindowsNative = true;

#else
inline constexpr bool kWindowsNative = false;
#endif
// The Windows registry strategy for EnvPath* / EnvSet / EnvDelete (EnvWindows.cpp).
std::unique_ptr<EnvBackend> makeWindowsEnvBackend();

} // namespace updraft::uds
