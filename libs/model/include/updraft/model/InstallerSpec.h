// +--------------------------------------------------------------------------------------------------+
// | File:        InstallerSpec.h                                                                     |
// | Description: How to run a vendor installer that is not an Updraft package (an MSI, a setup .exe, |
// |              a .pkg, a Qt Installer Framework binary...).                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// How to run a vendor installer that is not an Updraft package (an MSI, a setup .exe, a .pkg, a Qt Installer Framework
// binary...). It lives in the signed manifest, so the publisher decides the command line; the agent never builds one
// from anything it downloads. `args` is an argv list, never a shell string.
struct UPDRAFT_MODEL_EXPORT InstallerSpec
{
    // Dmg: a disk image with one macOS application, which the agent copies itself; it takes no arguments and no exit
    // codes.
    enum class Type
    {
        Msi,
        Nsis,
        Inno,
        Pkg,
        Dmg,
        Qtifw,
        Custom
    };

    struct Signer
    {
        std::string subject;
        std::string teamId;
    }; // vendor identity the file must carry (either may be empty, not both)

    struct License
    {
        std::string name;
        std::string textUrl;
        std::string sha256;
    };

    static constexpr int kMaxArgs = 64;
    static constexpr int kMaxArgLength = 512;
    static constexpr int kMaxTimeoutMinutes = 720;

    Type type = Type::Custom;
    std::vector<std::string>
        args; // replaces the type's default arguments when not empty; {file} and {root} are filled in
    std::vector<int> successCodes{ 0 };
    std::vector<int> rebootCodes; // exit codes that mean "installed, restart needed"
    int timeoutMinutes = 60;

    // How to remove what this installer put in place, so a rollback can go back to an older version. msi can leave it
    // empty (msiexec /x {file}); every other type names the vendor's uninstaller program (absolute path after {root} is
    // filled in).
    struct Uninstall
    {
        std::string program;
        std::vector<std::string> args;
    };

    std::optional<Uninstall> uninstall;
    bool attended =
        // not run silently: verified and held until the signed-in user starts it (vendor GUI, sign-in, questions)
        false;
    std::string root; // where {root} points (an install location for installers that take one)
    std::optional<Signer> signer;
    std::optional<License> license;

    static std::string typeName(Type t);
    static std::optional<Type> typeFromName(std::string_view name);
    // Strict: any unknown type, non-string argument, unknown placeholder or out-of-range number rejects the whole
    // object.
    static std::optional<InstallerSpec> fromJson(const base::Json& o, std::string* error = nullptr);
    base::Json toJson() const;

private:
    static bool refuse(std::string* error, const std::string& why);
    static bool plainDmg(const base::Json& o, std::string* error); // it has nothing that only a program takes
    // The parts of fromJson(), in this order, into this one. Its type is there already.
    bool readArgs(const base::Json& o, std::string* error);
    bool readCodes(const base::Json& o, std::string* error);
    bool readRun(const base::Json& o, std::string* error);
    bool readUninstall(const base::Json& o, std::string* error);
    bool readSigner(const base::Json& o, std::string* error);
    bool readLicense(const base::Json& o, std::string* error);
    static base::Json codesJson(const std::vector<int>& codes);
    static base::Json uninstallJson(const Uninstall& removal);
    static base::Json licenseJson(const License& terms);
};

} // namespace updraft
