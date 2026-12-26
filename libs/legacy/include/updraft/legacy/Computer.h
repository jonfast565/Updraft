#pragma once
#include "updraft/legacy/Export.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy {

// A registry value as Windows keeps it: nothing is lost when it is put back.
struct UPDRAFT_LEGACY_EXPORT RegValue {
    static constexpr std::uint32_t kText = 1;
    static constexpr std::uint32_t kExpand = 2;
    static constexpr std::uint32_t kBinary = 3;
    static constexpr std::uint32_t kDword = 4;
    static constexpr std::uint32_t kQword = 11;
    std::uint32_t type = kText;
    std::string bytes;   // text ends with a zero byte and is in the system's own characters

    static RegValue number(std::uint64_t n, bool wide);
    static RegValue text(std::string s, bool expand = false);
    std::string shown() const;   // as a script reads it
    bool operator==(const RegValue &) const = default;
};

// Keys are written "HKLM\Software\Acme".
class UPDRAFT_LEGACY_EXPORT Registry {
public:
    virtual ~Registry() = default;
    virtual std::optional<RegValue> read(const std::string &key, const std::string &name) const = 0;
    virtual bool write(const std::string &key, const std::string &name, const RegValue &value) = 0;   // makes the key
    virtual bool remove(const std::string &key, const std::string &name) = 0;
    virtual bool exists(const std::string &key) const = 0;
    virtual bool create(const std::string &key) = 0;
    virtual bool removeKey(const std::string &key) = 0;                    // only one without keys and values in it
    virtual std::vector<std::string> names(const std::string &key) const = 0;
    virtual std::vector<std::string> keys(const std::string &key) const = 0;

    // "" for anything but a key in HKLM, HKCU or HKCR.
    static std::string key(std::string_view hive, std::string_view path);
};

struct UPDRAFT_LEGACY_EXPORT Shortcut {
    std::string path, target, arguments, icon, description, folder;
    std::vector<std::string> words;   // the arguments, one by one
};

// What installing an Updraft package changes on a computer, beyond the files and programs of legacy::Host. Paths are the system's own.
class UPDRAFT_LEGACY_EXPORT Computer {
public:
    enum class Kind { None, File, Folder, Link };

    virtual ~Computer() = default;
    virtual Kind kind(const std::string &path) const = 0;
    virtual bool removeFolder(const std::string &path) = 0;                                        // an empty one
    virtual std::optional<std::vector<std::string>> list(const std::string &folder) const = 0;     // names
    virtual std::int64_t freeBytes(const std::string &) const { return -1; }                       // where that folder is; -1 = unknown
    // PROGRAMFILES, APPDIR, TEMP...: what a script's folder variables stand for. `everyone`: the script asks for an administrator.
    virtual std::map<std::string, std::string> places(bool everyone) const = 0;
    virtual std::string systemVersion() const = 0;                                                 // "4.10.2222"
    virtual bool administrator() const = 0;
    virtual std::optional<std::string> variable(const std::string &) const { return std::nullopt; }
    virtual void wait(int) {}                                                                      // milliseconds
    virtual std::string find(const std::string &) const { return {}; }                             // a program given by its name alone
    virtual int mode(const std::string &) const { return -1; }                                     // -1: files have none here
    virtual bool setMode(const std::string &, int) { return true; }
    virtual std::string linkTarget(const std::string &) const { return {}; }
    virtual bool makeLink(const std::string &, const std::string &) { return false; }
    // A link that other people could have put there is on the way to it (setup/Trail.h). `followed`: at its end too.
    virtual bool misled(const std::string &, bool /*followed*/) const { return false; }
    virtual Registry *registry() { return nullptr; }
    virtual std::string makeShortcut(const Shortcut &) = 0;                                        // "" or why not
    virtual bool shortcuts() const { return true; }                                               // false: the system has none, a script goes on without
    virtual std::string shortcutEnding(const std::string &) const { return {}; }                   // ".lnk"; by its target
    // The name a file from a package gets here: one that is unwrapped loses the ending of its wrapping.
    virtual std::string nameFor(const std::string &, const std::string &name) const { return name; }
    // A file with all that belongs to it: on Mac OS 9 that is more than its bytes. `fromPackage`: it comes from one, where a
    // classic Mac file is wrapped as MacBinary. nullopt = nothing special here, copy the bytes.
    virtual std::optional<bool> copy(const std::string &, const std::string &, bool) { return std::nullopt; }
    // "" or why this command of a script cannot work on this system.
    virtual std::string lacks(std::string_view) const { return {}; }
};

} // namespace updraft::legacy
