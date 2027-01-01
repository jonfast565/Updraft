// +--------------------------------------------------------------------------------------------------+
// | File:        PosixDisk.h                                                                         |
// | Description: The disks of a system with one tree of folders: a Mac, Linux, Haiku.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Place.h"
#include "updraft/files/Disk.h"

#include <string>
#include <vector>

struct stat;

namespace updraft::files
{

// The disks of a system with one tree of folders: a Mac, Linux, Haiku. Every way to a file goes through open folders
// from "/" on, so that nobody can put a link in between, and a link counts only where root made it in a folder nobody
// else can change.
class PosixDisk : public Disk
{
public:
    explicit PosixDisk(bool forOthers)
        : m_care(forOthers ? base::Place::Care::Always : base::Place::Care::AsUser)
    {}

    std::vector<Entry> roots() const override;
    std::string list(const std::string& folder, std::vector<Entry>* out, const Sieve& sieve) const override;
    std::string look(const std::string& path, Entry* out) const override;
    std::string inspect(const std::string& path, Entry* out, Facts* facts) const override;
    std::vector<Entry::Id> way(const std::string& path) const override;
    std::unique_ptr<Source> open(const std::string& path, std::string* why) const override;
    std::unique_ptr<Sink> fill(const std::string& path, bool goOn, std::string* why) override;
    std::string settle(const std::string& filled, const std::string& path, bool replace, std::int64_t changed,
                       const std::string& like) override;
    std::string makeFolder(const std::string& path) override;
    std::string rename(const std::string& from, const std::string& to) override;
    std::string remove(const std::string& path) override;
    std::int64_t freeBytes(const std::string& path) const override;

protected:
    std::vector<std::string> mountedIn(const std::string& folder) const;

    virtual std::vector<std::string> volumes() const = 0; // beside "/"

    virtual bool isMadeUp(int) const { return false; } // it only looks like a file: the kernel answers

    virtual std::int64_t madeAt(int folder, const char* name, const struct stat& st) const; // 0: not known

    virtual bool isHidden(const struct stat&) const { return false; }

    virtual int renameNew(int from, const char* name, int to, const char* newName) const; // never over a file

private:
    using At = base::Place;

    static std::string code(int error);
    static std::string rightsOf(unsigned mode);
    static std::string placed(const At& at); // "" when the way there is good
    Entry entry(int folder, const char* at, const std::string& name, const struct stat& st) const;
    static std::string take(const At& from, const At& to, bool replace);
    base::Place::Care m_care;
};

} // namespace updraft::files
