// +--------------------------------------------------------------------------------------------------+
// | File:        ManifestInput.h                                                                     |
// | Description: What a release manifest is built from: packages, vendor downloads, notes, deltas    |
// |              and requirements.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/publish/Export.h"
#include "updraft/publish/ExternalInput.h"

#include <string>
#include <utility>
#include <vector>

namespace updraft::publish
{

struct UPDRAFT_PUBLISH_EXPORT ManifestInput
{
    // needed when there are no packages to read them from; must agree with them otherwise
    std::string product;
    std::string version;
    std::vector<ExternalInput> externals;
    std::vector<std::string> packages; // .upkg files, one per platform; product+version must agree
    // {platform, .msi file}: the package as Windows Installer has it, for agents that came that way (OwnPackage)
    std::vector<std::pair<std::string, std::string>> windowsInstallers;
    std::vector<std::pair<std::string, std::string>> linuxInstallers; // the same with a .deb
    std::string notesMarkdown;
    std::string minAgent;    // optional semver
    std::string upgradeFrom; // optional version range, e.g. ">=1.0.0"
    bool downgradeAllowed = false;
    bool undoAllowed = true;
    bool requiresReboot = false;
    // Optional shortcuts: {version the delta upgrades FROM, .udelta file}. Each delta's header names its target
    // package, which must be one of `packages` (matched by SHA-256).
    std::vector<std::pair<std::string, std::string>> deltas;
    std::string released; // ISO-8601 UTC; empty = now (set explicitly for reproducible builds)
};

} // namespace updraft::publish
