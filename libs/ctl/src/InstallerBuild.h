// +--------------------------------------------------------------------------------------------------+
// | File:        InstallerBuild.h                                                                    |
// | Description: The postinstall script and its staging for pkgbuild.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"

#include <filesystem>
#include <unistd.h>

using namespace updraft;
namespace fs = std::filesystem;

// The postinstall script and its staging for pkgbuild.
class InstallerBuild
{
public:
    InstallerBuild(const base::CommandLine& p, std::string app)
        : m_p(p),
          m_app(std::move(app)),
          m_plist(m_app + "/Contents/Info.plist")
    {}

    int run();

private:
    bool readPlist();

    // The postinstall runs as root. A per-user script would resolve $HOME, $LOCALAPPDATA… to the wrong account and
    // leave root-owned files in a home folder (seen in a real test install), so only computer-wide scripts are
    // accepted.
    int checkScript() const;

    int stageAgentConfig(const std::string& stagedApp, std::string* enroll) const;

    // postinstall runs as root after the app is copied: the setup app installs for the computer, silently, with the
    // same silent command line the deb and rpm use
    std::string postinstall(const std::string& rel, const std::string& enroll) const;

    int checkSettings() const;

    // The app and its postinstall script as a component package in `work`.
    int buildComponent(const std::string& work, const std::string& identifier) const;

    int buildProduct(const std::string& component, const std::string& identifier) const;

    const base::CommandLine& m_p;
    std::string m_app;
    std::string m_plist;
    std::string m_bundleId;
    std::string m_version;
    std::string m_exe;
};
