// +--------------------------------------------------------------------------------------------------+
// | File:        Disk.h                                                                              |
// | Description: The disks of this computer, with a class for each kind of system.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Entry.h"
#include "updraft/files/Export.h"
#include "updraft/files/Facts.h"
#include "updraft/files/Names.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::files
{

// The disks of this computer, with a class for each kind of system. Paths are absolute, with '/' between their parts:
// "/var/log", "C:/Windows". None of it follows a link that somebody could have planted. What comes back is "" when it
// worked, else a code: gone, exists, permission, link, special, volume, full, not-empty, not-folder, failed.
class UPDRAFT_FILES_EXPORT Disk
{
public:
    // An ordinary file that is open to be read.
    class Source
    {
    public:
        virtual ~Source() = default;
        virtual std::uint64_t size() const = 0;
        virtual std::int64_t changed() const = 0;
        virtual bool read(std::uint64_t at, std::size_t most, std::string* out) = 0; // "" at the end
    };

    // A file that is being written.
    class Sink
    {
    public:
        virtual ~Sink() = default;
        virtual std::uint64_t size() const = 0;
        virtual bool write(std::string_view bytes) = 0; // behind what is there
        virtual bool close() = 0;                       // and it is on the disk
    };

    Disk() = default;
    Disk(const Disk&) = delete;
    Disk& operator=(const Disk&) = delete;
    virtual ~Disk() = default;

    // This computer's. `forOthers`: somebody elsewhere asks, so no link is followed but the system's own. Else it is
    // for whoever this program is run by, with their own links.
    static std::unique_ptr<Disk> here(bool forOthers = true);

    virtual std::vector<Entry> roots() const = 0; // the volumes: an Entry's name is the whole path
    // What is done with each name of a folder as it comes: there may be a million, and somebody waits.
    enum class Take : std::uint8_t
    {
        Keep,
        Skip,
        Stop // no more of them are wanted
    };
    using Sieve = std::function<Take(const Entry&)>;

    virtual std::string list(const std::string& folder, std::vector<Entry>* out, const Sieve& sieve = {}) const = 0;

    // Whether a search goes into this folder: not where there is no disk, or the same one a second time.
    virtual bool searched(const std::string& folder) const
    {
        (void)folder;

        return true;
    }

    virtual std::string look(const std::string& path, Entry* out) const = 0;
    virtual std::string inspect(const std::string& path, Entry* out, Facts* facts) const = 0;

    // The folders on the way there and the thing itself, as far as they exist.
    virtual std::vector<Entry::Id> way(const std::string& path) const = 0;

    virtual std::unique_ptr<Source> open(const std::string& path, std::string* why) const = 0;
    // To be filled; what is there of it stays when `goOn`. Nobody else can read it.
    virtual std::unique_ptr<Sink> fill(const std::string& path, bool goOn, std::string* why) = 0;
    // Gives a file that was filled its name. One that is there is replaced only when `replace`: its owner and its
    // permissions stay. A new one gets those of `like`, and without one nobody gets the right to run it.
    virtual std::string settle(const std::string& filled, const std::string& path, bool replace, std::int64_t changed,
                               const std::string& like = {}) = 0;
    virtual std::string makeFolder(const std::string& path) = 0;
    virtual std::string rename(const std::string& from, const std::string& to) = 0; // never over anything
    virtual std::string remove(const std::string& path) = 0;           // a file, a link itself, or an empty folder
    virtual std::int64_t freeBytes(const std::string& path) const = 0; // -1: not known

    virtual std::uint64_t reserve() const { return std::uint64_t(1) << 30; } // bytes that stay free

    virtual bool sameLetters() const { return false; } // "A" and "a" are one name here

    virtual std::string fitting(const std::string& name) const { return name; } // as a file can be called here

    // What a file is called, beside its place, until all of it is there.
    virtual std::string unfinished(std::uint64_t number, std::size_t item) const
    {
        return ".updraft-" + std::to_string(number) + "-" + std::to_string(item) + ".part";
    }

    // A file that is more than its bytes travels in a wrapping, and this is how its name ends then: Names::kWrapped.
    virtual std::string wrapping(const std::string& path) const
    {
        (void)path;

        return {};
    }

    virtual void markForeign(const std::string& path) { (void)path; } // it came from another computer: the system asks

    // Folders the system stands on: what is in them can go, they themselves can't.
    virtual std::vector<std::string> fixed() const = 0;
};

} // namespace updraft::files
