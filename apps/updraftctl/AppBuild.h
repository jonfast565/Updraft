// +--------------------------------------------------------------------------------------------------+
// | File:        AppBuild.h                                                                          |
// | Description: One app bundle being assembled: the stub, the package (+ signature), the icon,      |
// |              Info.plist, libraries, signature.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PackageScript.h"
#include "updraft/base/CommandLine.h"

#include <filesystem>
#include <unistd.h>

using namespace updraft;
namespace fs = std::filesystem;

// One app bundle being assembled: the stub, the package (+ signature), the icon, Info.plist, libraries, signature.
class AppBuild
{
public:
    static constexpr int kOk = 0;

private:
    // Empty with *error when a name or version cannot go in XML.
    static std::string infoPlist(const PackageScript& p, const std::string& bundleId, const std::string& exe, bool icon,
                                 std::string* error);

public:
    AppBuild(const base::CommandLine& p, const PackageScript& script, std::string app, std::string bundleId)
        : m_p(p),
          m_script(script),
          m_app(std::move(app)),
          m_contents(m_app + "/Contents"),
          m_bundleId(std::move(bundleId))
    {}

    int run(const std::string& pkgPath, const std::string& stub);

private:
    static constexpr const char* kExe = "Setup";

    // the package and its signature are resources: inside the bundle's seal, so a changed package breaks the signature
    int addPackage(const std::string& pkgPath) const;

    // the publisher's WizardIcon as the app icon
    bool addIcon() const;

    // Qt and the Updraft libraries, so the app runs on a computer without them
    int deploy(const std::string& stub) const;

    const base::CommandLine& m_p;
    const PackageScript& m_script;
    std::string m_app;
    std::string m_contents;
    std::string m_bundleId;
};
