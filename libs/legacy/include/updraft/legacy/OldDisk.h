// +--------------------------------------------------------------------------------------------------+
// | File:        OldDisk.h                                                                           |
// | Description: The disks of an old computer for the operations and the browser that every agent    |
// |              shares.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Disk.h"
#include "updraft/legacy/DiskCalls.h"
#include "updraft/legacy/DiskNames.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace updraft::legacy
{

// The disks of an old computer for the operations and the browser that every agent shares. A classic Mac file with a
// resource fork is read as a MacBinary, and one that arrives as such gets both its forks again, so nothing is lost.
class UPDRAFT_LEGACY_EXPORT OldDisk : public files::Disk
{
public:
    OldDisk(Host& host, DiskCalls& calls);

    std::vector<files::Entry> roots() const override;
    std::string list(const std::string& folder, std::vector<files::Entry>* out, const Sieve& sieve) const override;
    std::string look(const std::string& path, files::Entry* out) const override;
    std::string inspect(const std::string& path, files::Entry* out, files::Facts* facts) const override;
    std::vector<files::Entry::Id> way(const std::string& path) const override;
    std::unique_ptr<Source> open(const std::string& path, std::string* why) const override;
    std::unique_ptr<Sink> fill(const std::string& path, bool goOn, std::string* why) override;
    std::string settle(const std::string& filled, const std::string& path, bool replace, std::int64_t changed,
                       const std::string& like) override;
    std::string makeFolder(const std::string& path) override;
    std::string rename(const std::string& from, const std::string& to) override;
    std::string remove(const std::string& path) override;
    std::int64_t freeBytes(const std::string& path) const override;

    std::uint64_t reserve() const override { return 4 * 1024 * 1024; } // these disks are small

    bool sameLetters() const override { return true; }

    std::string unfinished(std::uint64_t number, std::size_t item) const override;
    std::string wrapping(const std::string& path) const override;
    std::vector<std::string> fixed() const override;

    const DiskNames& names() const { return m_names; }

private:
    class OldSource;
    class OldSink;

    std::string reached(const std::string& path, std::string* native) const; // "" or why nobody gets there
    std::string newName(const std::string& path, std::string* native) const;
    files::Entry entry(const DiskCalls::Thing& thing, const std::string& folder) const; // `folder`: as real() has it
    std::string real(const std::string& native) const; // the one name of it among several
    std::uint64_t number(const std::string& real) const;
    std::uint64_t volume(const std::string& native) const;
    std::string place(const std::string& filled, const std::string& target, bool wrapped);

    Host& m_host;
    DiskCalls& m_calls;
    DiskNames m_names;
};

} // namespace updraft::legacy
