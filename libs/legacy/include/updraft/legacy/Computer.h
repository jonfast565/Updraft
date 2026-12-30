// +--------------------------------------------------------------------------------------------------+
// | File:        Computer.h                                                                          |
// | Description: What installing an Updraft package changes on a computer, beyond the files and      |
// |              programs of legacy::Host.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Registry.h"
#include "updraft/legacy/Shortcut.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy
{

// What installing an Updraft package changes on a computer, beyond the files and programs of legacy::Host. Paths are
// the system's own.
class UPDRAFT_LEGACY_EXPORT Computer
{
public:
    enum class Kind
    {
        None,
        File,
        Folder,
        Link
    };

    virtual ~Computer() = default;
    virtual Kind kind(const std::string& path) const = 0;
    virtual bool removeFolder(const std::string& path) = 0;                                    // an empty one
    virtual std::optional<std::vector<std::string>> list(const std::string& folder) const = 0; // names

    virtual std::int64_t freeBytes(const std::string&) const { return -1; } // where that folder is; -1 = unknown

    // PROGRAMFILES, APPDIR, TEMP...: what a script's folder variables stand for. `everyone`: the script asks for an
    // administrator.
    virtual std::map<std::string, std::string> places(bool everyone) const = 0;
    virtual std::string systemVersion() const = 0; // "4.10.2222"
    virtual bool administrator() const = 0;

    virtual std::optional<std::string> variable(const std::string&) const { return std::nullopt; }

    virtual void wait(int) {} // milliseconds

    virtual std::string find(const std::string&) const { return {}; } // a program given by its name alone

    virtual int mode(const std::string&) const { return -1; } // -1: files have none here

    virtual bool setMode(const std::string&, int) { return true; }

    virtual std::string linkTarget(const std::string&) const { return {}; }

    virtual bool makeLink(const std::string&, const std::string&) { return false; }

    // A link that other people could have put there is on the way to it (setup/Trail.h). `followed`: at its end too.
    virtual bool misled(const std::string&, bool /*followed*/) const { return false; }

    virtual Registry* registry() { return nullptr; }

    virtual std::string makeShortcut(const Shortcut&) = 0; // "" or why not

    virtual bool shortcuts() const { return true; } // false: the system has none, a script goes on without

    virtual std::string shortcutEnding(const std::string&) const { return {}; } // ".lnk"; by its target

    // The name a file from a package gets here: one that is unwrapped loses the ending of its wrapping.
    virtual std::string nameFor(const std::string&, const std::string& name) const { return name; }

    // A file with all that belongs to it: on Mac OS 9 that is more than its bytes. `fromPackage`: it comes from one,
    // where a classic Mac file is wrapped as MacBinary. nullopt = nothing special here, copy the bytes.
    virtual std::optional<bool> copy(const std::string&, const std::string&, bool) { return std::nullopt; }

    // "" or why this file, or something in this folder, has to be left alone: it belongs to the system's own package
    // manager.
    virtual std::string keeper(const std::string&) const { return {}; }

    // "" or why this command of a script cannot work on this system.
    virtual std::string lacks(std::string_view) const { return {}; }
};

} // namespace updraft::legacy
