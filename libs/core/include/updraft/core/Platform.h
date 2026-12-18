#pragma once
#include "updraft/core/Export.h"
#include <QString>

namespace updraft {

enum class Os { Windows, MacOS, Linux, Unknown };
enum class Arch { X64, Arm64, X86, Unknown };

UPDRAFT_CORE_EXPORT Os currentOs();
UPDRAFT_CORE_EXPORT Arch currentArch();
UPDRAFT_CORE_EXPORT QString osName(Os os);     // "windows" | "macos" | "linux"
UPDRAFT_CORE_EXPORT QString archName(Arch a);  // "x64" | "arm64" | "x86"

// Identifier used in manifests and policies, e.g. "macos-arm64", "windows-x64".
UPDRAFT_CORE_EXPORT QString currentPlatformId();

// Stable per-machine identifier (QSysInfo::machineUniqueId, with a hostname fallback).
UPDRAFT_CORE_EXPORT QString machineId();

} // namespace updraft
