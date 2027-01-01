// +--------------------------------------------------------------------------------------------------+
// | File:        DiskCalls.h                                                                         |
// | Description: What an old system can do with its disks, for the fleet's people who look around    |
// |              there.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Entry.h"
#include "updraft/legacy/Export.h"
#include "updraft/stuffit/Stream.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::legacy
{

// What an old system can do with its disks, for the fleet's people who look around there. A class for each system.
// Paths and names are the system's own, in its own characters. What comes back as text is "" when it worked, else one
// of the codes of files::Disk.
class UPDRAFT_LEGACY_EXPORT DiskCalls
{
public:
    struct Thing
    {
        std::string name;   // in its folder; of a disk, its whole path
        std::string same;   // another name for it that is always the same one, where the system has several; else ""
        std::string target; // of a link
        files::Entry::Kind kind = files::Entry::Kind::Other;
        std::uint64_t size = 0;   // of a file: what read() gives
        std::int64_t changed = 0; // milliseconds since 1970, 0 = not known
        bool hidden = false;
        bool wrapped = false; // it is more than its bytes, and read() gives a MacBinary
        files::Entry::Id id;  // where the system has numbers for its files
    };

    using Each = std::function<bool(const Thing&)>; // false: no more of them

    virtual ~DiskCalls() = default;

    virtual std::vector<Thing> disks() const = 0;
    virtual std::string walk(const std::string& folder, const Each& each) const = 0;
    virtual std::string look(const std::string& path, Thing* out) const = 0;
    virtual std::unique_ptr<Stream> read(const std::string& path, std::uint64_t from, std::string* why) const = 0;
    virtual std::unique_ptr<Stream> append(const std::string& path, std::string* why) = 0; // made when it isn't there
    virtual std::string makeFolder(const std::string& path) = 0;
    virtual std::string rename(const std::string& from, const std::string& to) = 0; // `to` is not there
    virtual std::string remove(const std::string& path) = 0;                        // a file, or an empty folder
    virtual std::int64_t freeBytes(const std::string& path) const = 0;              // -1: not known

    virtual void date(const std::string& path, std::int64_t changed) = 0; // milliseconds since 1970

    virtual void adopt(const std::string& from, const std::string& to) // the owner and the permissions of another one
    {
        (void)from;
        (void)to;
    }

    virtual void open(const std::string& path) // to whoever may look into its folder: it was filled for nobody else
    {
        (void)path;
    }

    virtual std::string rights(const std::string& path) const // as people read them
    {
        (void)path;

        return {};
    }

    virtual bool
    shortNames(const std::string& folder) const // only "README.TXT": the system cuts others, and says nothing
    {
        (void)folder;

        return false;
    }

    virtual std::vector<std::string> fixed() const = 0; // folders the system stands on
};

} // namespace updraft::legacy
