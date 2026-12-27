#pragma once
#include "updraft/model/Export.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// A binary delta that turns the package of `from` into this artifact's package (see package/Delta.h).
struct UPDRAFT_MODEL_EXPORT DeltaRef
{
    base::Version from;
    std::string asset;
    std::int64_t size = 0;
    std::string sha256; // of the .udelta asset
};

// How to run a vendor installer that is not an Updraft package (an MSI, a setup .exe, a .pkg, a Qt Installer Framework
// binary...). It lives in the signed manifest, so the publisher decides the command line; the agent never builds one from
// anything it downloads. `args` is an argv list, never a shell string.
struct UPDRAFT_MODEL_EXPORT InstallerSpec
{
    // Dmg: a disk image with one macOS application, which the agent copies itself; it takes no arguments and no exit codes.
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

    // How to remove what this installer put in place, so a rollback can go back to an older version. msi can leave it empty
    // (msiexec /x {file}); every other type names the vendor's uninstaller program (absolute path after {root} is filled in).
    struct Uninstall
    {
        std::string program;
        std::vector<std::string> args;
    };

    std::optional<Uninstall> uninstall;
    bool attended =
        false; // not run silently: verified and held until the signed-in user starts it (vendor GUI, sign-in, questions)
    std::string root; // where {root} points (an install location for installers that take one)
    std::optional<Signer> signer;
    std::optional<License> license;

    static std::string typeName(Type t);
    static std::optional<Type> typeFromName(std::string_view name);
    // Strict: any unknown type, non-string argument, unknown placeholder or out-of-range number rejects the whole object.
    static std::optional<InstallerSpec> fromJson(const base::Json& o, std::string* error = nullptr);
    base::Json toJson() const;
};

struct UPDRAFT_MODEL_EXPORT Artifact
{
    std::string platform; // "windows-x64", "macos-arm64", ...
    std::string asset;    // GitHub release asset file name (empty when `url` is used)
    std::string url;      // pinned vendor download (https; http only to this machine), only for `installer` artifacts
    std::optional<InstallerSpec> installer; // set = a vendor installer, not an Updraft package

    bool external() const { return installer.has_value(); }

    std::int64_t size = 0;
    std::string sha256; // lower-case hex
    bool requiresReboot = false;
    std::vector<DeltaRef> deltas; // optional shortcuts from older versions (the full package stays authoritative)

    const DeltaRef* deltaFrom(const base::Version& v) const
    {
        for (const DeltaRef& d : deltas)
        {
            if (d.from == v)
            {
                return &d;
            }
        }

        return nullptr;
    }
};

// manifest.json, attached to every GitHub release (with manifest.json.sig).
struct UPDRAFT_MODEL_EXPORT Manifest
{
    std::string product;
    base::Version version;
    std::optional<base::TimePoint> released;
    std::optional<base::Version> minAgent;
    std::string notesMarkdown;
    std::vector<Artifact> artifacts;
    base::VersionRange upgradeFrom; // empty = any
    bool downgradeAllowed =
        false;               // may this version be installed manually over a newer one (policy downgrades always may)
    bool undoAllowed = true; // may a machine that just updated to this version go back to the one it had before
                             // without that version's downgrade_allowed (false: e.g. it migrates data one way)

    // Parses and validates. On failure returns nullopt and sets *error.
    static std::optional<Manifest> fromJson(std::string_view json, std::string* error = nullptr);

    const Artifact* artifactFor(std::string_view platformId) const;
};

} // namespace updraft
