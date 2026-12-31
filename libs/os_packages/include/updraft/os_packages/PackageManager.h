// +--------------------------------------------------------------------------------------------------+
// | File:        PackageManager.h                                                                    |
// | Description: A package manager of the system: the exact argument lists for what is asked of it,  |
// |              and how its answers are read.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Environment.h"
#include "updraft/os_packages/Export.h"
#include "updraft/os_packages/WaitingUpdates.h"
#include "updraft/rule_lang/PackageRef.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::os_packages
{

// A package manager of the system: the exact argument lists for what is asked of it, and how its answers are read. It
// runs nothing itself. Names and versions reach it already checked (fleet::Packages) and are passed as arguments, never
// through a shell. What a package manager can't do is answered by the empty list here, which is what its class then
// leaves as it is.
class UPDRAFT_OS_PACKAGES_EXPORT PackageManager
{
public:
    using Argv = std::vector<std::string>; // [0] is the tool's name, found in folders()
    using Refs = std::vector<fleet::PackageRef>;
    using Names = std::set<std::string>;

    // How an update of one package ended, where the exit code tells more than "failed".
    enum class UpgradeEnd
    {
        Other,
        NotInstalled,
        Newest
    };

    PackageManager() = default;
    virtual ~PackageManager() = default;
    PackageManager(const PackageManager&) = delete;
    PackageManager& operator=(const PackageManager&) = delete;

    virtual std::string name() const = 0;

    virtual std::string tool() const { return name(); } // the program that tells that it is installed

    virtual bool needsRoot() const { return false; }

    virtual bool refusesRoot() const { return false; }

    virtual bool takesVersions() const { return true; } // or it installs only the newest

    virtual bool oneAtATime() const { return false; } // it takes one name for each run

    // Where its tools (and so its PATH) come from. `override` wins when it isn't empty (tests).
    std::vector<std::string> folders(const std::vector<std::string>& override = {}) const;
    virtual base::Environment environment() const; // PATH = folders() and nothing else

    virtual Argv install(const Refs& refs, bool downgrade = false) const = 0;
    virtual Argv remove(const Refs& refs) const = 0;
    virtual Argv refresh() const = 0;
    // Everything with a newer version, or only `refs` (packages that are installed: some tools would install the
    // others). Nothing is removed where the tool can be told so, and changed configuration files stay.
    virtual Argv upgrade(const Refs& refs = {}) const = 0;

    virtual bool succeeded(int exitCode) const { return exitCode == 0; }

    virtual UpgradeEnd upgradeEnd(int) const { return UpgradeEnd::Other; }

    // How to ask what an upgrade would still do, and its answer.
    virtual Argv waiting() const { return {}; }

    virtual WaitingUpdates waitingFrom(const std::string&, int) const { return { std::nullopt, "output" }; }

    // How to ask for one package's version, and the answer: "" when it is not installed, nothing when the tool cannot
    // say.
    virtual Argv query(const std::string&) const { return {}; }

    virtual std::optional<std::string> versionFrom(const std::string&, int, const std::string& = {}) const
    {
        return std::nullopt;
    }

    // How to ask the tool whether a < b; without a way only numbers compare. The outcome is <0 when a is older than b
    // and >=0 when it is not (apt cannot tell equal from newer: sameVersion can); nothing when it failed.
    virtual Argv compare(const std::string&, const std::string&) const { return {}; }

    virtual std::optional<int> compareFrom(const std::string&, int) const { return std::nullopt; }

    // Epochs, where versions have them and the tool may not look at them. One written without an epoch, against an
    // installed one that has one: a package manager takes whichever it finds, so which is newer can't be told.
    virtual bool lacksEpoch(const std::string&, const std::string&) const { return false; }

    virtual std::optional<int> compareEpochs(const std::string&, const std::string&) const { return std::nullopt; }

    virtual std::string afterEpoch(const std::string& version) const { return version; }

    // Its own way to keep a package at its version, so that the system's updates leave it alone.
    bool canHold() const { return !heldList().empty(); }

    virtual Argv heldList() const { return {}; }

    virtual Argv hold(const fleet::PackageRef&) const { return {}; } // at the version that is installed

    virtual Argv letGo(const std::string&) const { return {}; }

    std::optional<Names> heldFrom(const std::string& output) const; // nothing: it has no holds

    virtual std::string holdsNeed() const { return {}; } // what to install where holds are a package of their own

    // What a removal would take along, without removing anything. Empty: this tool has no dry run.
    virtual Argv removalPreview(const std::vector<std::string>&) const { return {}; }

    // What to answer when the preview asks.
    virtual std::string previewAnswer() const { return {}; }

    // Whether the preview ended in a way that has an answer.
    virtual bool previewed(int exitCode) const { return exitCode == 0; }

    // The packages that would go, or stop working, besides the named ones; nothing when the answer isn't understood:
    // then nothing may be removed.
    std::optional<Names> goesAlong(const std::string& output, const std::string& errors,
                                   const std::vector<std::string>& named) const;

    // Without a tool for it: only versions that are nothing but numbers and dots.
    static std::optional<int> compareNumbers(const std::string& a, const std::string& b);
    // Whether `installed` is the version a command or policy asked for (dnf may be given V-R without the epoch).
    static bool sameVersion(const std::string& installed, const std::string& wanted);
    static std::string find(const std::string& tool, const std::vector<std::string>& folders);

protected:
    // The system's folders that only root can write to; nothing on Windows.
    virtual std::vector<std::string> ownFolders() const;
    virtual std::string heldName(const std::string& line) const; // the package a line of the list names

    virtual std::optional<Names> goes(const std::string&, const std::string&) const { return std::nullopt; }

    virtual std::string spec(const fleet::PackageRef& ref) const; // a package at its version, in the tool's own way
    Argv with(Argv head, const Refs& refs) const;
    static Argv withNames(Argv head, const Refs& refs); // whatever their versions
};

} // namespace updraft::os_packages
