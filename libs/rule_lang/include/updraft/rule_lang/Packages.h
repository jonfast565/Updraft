// +--------------------------------------------------------------------------------------------------+
// | File:        Packages.h                                                                          |
// | Description: Operating system packages and updates that a command installs, removes or holds,    |
// |              with every name checked.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/rule_lang/Export.h"
#include "updraft/rule_lang/PackageRef.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// OS packages (apt, dnf, zypper, brew, winget, pkgman) a signed packages command installs, removes or refreshes. Names
// and versions are checked here so that nothing but plain words ever reaches a package manager's argument list.

namespace updraft::fleet
{

struct UPDRAFT_RULE_LANG_EXPORT Packages
{
    // Upgrade: the named packages where they are installed, or with no names everything that has a newer version.
    // SystemUpdate: the operating system's own updates (macOS' and Windows' tools; on Linux the same as Upgrade).
    // On Windows SystemUpdate also takes KB numbers: those are installed now, held back or not. HoldUpdates keeps the
    // named updates (none = all of them) off a Windows machine until a day; ReleaseUpdates ends that early.
    enum class Op
    {
        Install,
        Remove,
        Refresh,
        Upgrade,
        SystemUpdate,
        HoldUpdates,
        ReleaseUpdates
    };
    static constexpr std::size_t kMaxPackages = 64;
    static constexpr std::size_t kMaxName = 128;
    static constexpr std::size_t kMaxVersion = 128;
    Op op = Op::Install;
    std::vector<PackageRef> packages; // none for refresh; KB numbers for Windows' updates
    std::string until = {};           // hold-updates only: 2027-01-31, the day it ends

    // A letter or digit, then letters, digits and + . _ - (winget ids also take dots), not ending in - (apt's remove
    // marker): at most 128.
    static bool validName(std::string_view name);
    // The same, plus the epoch and tilde of distro versions (2:12.2.0-1~deb13u1): at most 128.
    static bool validVersion(std::string_view version);

    static bool needsNames(Op op) { return op == Op::Install || op == Op::Remove; }

    static bool takesNames(Op op) { return op != Op::Refresh; }

    static bool takesKbs(Op op) { return op == Op::SystemUpdate || op == Op::HoldUpdates || op == Op::ReleaseUpdates; }

    static bool validKb(std::string_view name); // KB and 6 to 8 digits
    static bool validDay(std::string_view day); // YYYY-MM-DD, a day that exists
    // "Install htop 3.3.0-4", "Install every waiting software update", ...
    static std::string describe(const Packages& p);
    static std::string opName(Op op);
    static std::optional<Op> opFromName(std::string_view name);
    static base::Json toJson(const Packages& p);
    static bool read(const base::Json& o, Packages* out, std::string* why);

    static bool refuse(std::string* why, const std::string& msg);
    static bool alnum(char c);
    static bool wordOf(std::string_view s, std::size_t max, std::string_view extra);

private:
    static bool readPackage(const base::Json& o, Op op, PackageRef* out, std::string* why);
};

} // namespace updraft::fleet
