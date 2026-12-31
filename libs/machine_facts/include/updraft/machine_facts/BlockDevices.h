// +--------------------------------------------------------------------------------------------------+
// | File:        BlockDevices.h                                                                      |
// | Description: Tells from /sys/block whether what is stored on a Linux block device is encrypted   |
// |              with LUKS.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Whether what is stored on a Linux block device is encrypted with LUKS, from /sys/block: a device is when it is a LUKS
// mapping, or when every device it is built on is (LVM on LUKS, RAID of LUKS members).

#include "updraft/machine_facts/Export.h"

#include <string>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_MACHINE_FACTS_EXPORT BlockDevices
{
public:
    enum class Luks
    {
        Yes,
        No,
        Unknown
    };

    explicit BlockDevices(std::string root)
        : m_root(std::move(root))
    {} // "" on the machine, a fake tree in tests

    std::string byNumber(const std::string& majorMinor) const; // "253:0" -> "dm-0"; "" when there is none
    std::string byPath(const std::string& source) const;       // "/dev/sda2", "/dev/mapper/root" -> its kernel name

    Luks luks(const std::string& name) const { return luks(name, 0); }

    Luks all(const std::vector<std::string>& names) const { return all(names, 0); }

    // Every device of the btrfs volume `name` belongs to; empty when it is not in one.
    std::vector<std::string> btrfsMembers(const std::string& name) const;

private:
    Luks luks(const std::string& name, int depth) const;
    Luks all(const std::vector<std::string>& names, int depth) const;
    std::string dirOf(const std::string& name,
                      std::string* disk = nullptr) const;        // `disk`: the whole disk of a partition
    std::vector<std::string> list(const std::string& dir) const; // names in a folder below the root, sorted
    std::string line(const std::string& file) const;
    std::string partByNumber(const std::string& disk, const std::string& majorMinor) const; // "" = none of its parts

    std::string m_root;
};

} // namespace updraft::agent
