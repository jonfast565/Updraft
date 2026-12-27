// +--------------------------------------------------------------------------------------------------+
// | File:        Spec.h                                                                              |
// | Description: What a deb or rpm package is built from: names, version, architecture, setup files  |
// |              and settings.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

namespace updraft::nativepkg
{

struct Spec
{
    std::string product;
    std::string name;
    std::string version;
    std::string description;
    std::string maintainer;
    std::string arch; // "amd64"/"arm64" for deb, "x86_64"/"aarch64" for rpm
    std::string stub;
    std::string upkg;
    std::string signature;
    std::string agentConfig;
    std::vector<std::string> sets;
    std::string sections;
    std::string instDir; // where the setup installs (for removal); empty = no removal hook
};

} // namespace updraft::nativepkg
