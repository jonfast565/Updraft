// +--------------------------------------------------------------------------------------------------+
// | File:        Platform.h                                                                          |
// | Description: What the computer is: system, processor, hashed machine id, folders, environment    |
// |              and locale.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Arch.h"
#include "updraft/base/Export.h"
#include "updraft/base/Os.h"

#include <string>

namespace updraft::base
{

class UPDRAFT_BASE_EXPORT Platform
{
public:
    static Os currentOs();
    static Arch currentArch();           // the CPU the process runs on (uname / native system info)
    static std::string osName(Os os);    // "windows" | "macos" | "linux" | "haiku"
    static std::string archName(Arch a); // "x64" | "arm64" | "x86"
    // Identifier used in manifests and policies, e.g. "macos-arm64", "windows-x64".
    static std::string currentPlatformId();
    // Stable per-machine identifier: SHA-256 (hex, 32 characters) of the OS machine id (macOS IOPlatformUUID, Linux
    // machine-id, Windows MachineGuid), or of the host name when there is none. The raw id never leaves this function.
    static std::string machineId();
    static std::string rawMachineId(); // the unhashed OS id ("" if none); for tests
    static std::string hostName();
    // Root certificates (PEM) where the TLS libraries do not find the system's: Haiku's own, and the owner's in
    // kOwnRoots, because Haiku has no place to add one. Empty elsewhere.
    static constexpr const char* kOwnRoots = "/boot/system/settings/updraft/ca.pem";
    static std::string rootCertificates();
    // The user's home and temporary folders, UTF-8 with '/' separators and no trailing '/', by the rules
    // QDir::homePath / QDir::tempPath used: $HOME (else "/") and $TMPDIR (macOS: the per-user temporary folder, else
    // /tmp) on Unix; USERPROFILE and GetTempPath on Windows.
    static std::string homeDir();
    static std::string tempDir();
    // An environment variable as UTF-8 (Windows: read as UTF-16); false when it is not set.
    static bool envVar(const std::string& name, std::string* value);
    static std::string powerShell(); // Windows' own, by its full path
    // The user's locale as QLocale::system().name() gave it, "language_TERRITORY" ("en_US", "de_DE"): the macOS
    // current locale, the Windows user locale, else LC_ALL / LC_MESSAGES / LANG; "C" when none is set.
    static std::string localeName();

private:
    static std::string withoutTrailingSlash(std::string p);
    static std::string envValue(const char* name);
};

} // namespace updraft::base
