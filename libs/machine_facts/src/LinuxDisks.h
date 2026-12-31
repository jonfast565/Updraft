// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxDisks.h                                                                        |
// | Description: The disks of a Linux machine, below a root folder.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/machine_facts/DiskCollector.h"

#include <filesystem>

namespace updraft::agent
{

namespace fs = std::filesystem;

// The disks of a Linux machine, below a root folder.
class LinuxDisks
{
    using Health = DiskReport::Health;
    using Outcome = base::Process::Outcome;

public:
    static constexpr double kGib = 1024.0 * 1024 * 1024;

    static DiskReport::Disk unknown(DiskReport::Disk d, std::string why)
    {
        d.health = Health::Unknown;
        d.reason = std::move(why);
        return d;
    }

    // Why a tool gave no answer at all; "" when its output can be read.
    static std::string silent(const Outcome& o);

public:
    LinuxDisks(const std::string& root, const DiskCollector::Exec& exec)
        : m_root(root),
          m_exec(exec)
    {}

    std::vector<DiskReport::Disk> all() const;

private:
    std::string line(const std::string& file) const
    {
        return base::Text::trimmed(base::Fs::readFile(m_root + "/sys/block/" + file, 4096).value_or(""));
    }

    // Loops, RAM disks, mappings, arrays, CDs and network disks have no health of their own here.
    bool real(const std::string& name) const;

    double sectors(const std::string& name) const
    {
        std::int64_t n = 0;

        return base::Text::toInt64(line(name + "/size"), &n) ? double(n) : 0;
    }

    DiskReport::Disk judged(const std::string& name) const;

    const std::string& m_root;
    const DiskCollector::Exec& m_exec;
};

} // namespace updraft::agent
