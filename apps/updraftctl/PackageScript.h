// +--------------------------------------------------------------------------------------------------+
// | File:        PackageScript.h                                                                     |
// | Description: What a built .upkg's install script says about its product.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <memory>
#include <optional>
#include <string>

namespace updraft::uds
{

struct Program;

}

// What a built .upkg's install script says about its product. The one place updraftctl's packaging commands read
// the script library; everything here is std.
class PackageScript
{
public:
    // Unpacks `pkgPath` into `workDir` (which must be empty or missing) and parses its install script.
    static std::optional<PackageScript> read(const std::string& pkgPath, const std::string& workDir, std::string* why);

    std::string product;
    std::string name;
    std::string version;
    std::string target;
    std::string macBundleId;
    std::string wizardIcon;
    std::string payloadDir; // the unpacked payload, for the icon
    bool admin = false;     // RequestExecutionLevel admin

    // Where the setup installs when root runs it on Linux; "" with *why when the script cannot say.
    std::string linuxRootInstallDir(std::string* why) const;

private:
    std::shared_ptr<const updraft::uds::Program> m_program;
};
