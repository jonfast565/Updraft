// +--------------------------------------------------------------------------------------------------+
// | File:        FilesWork.h                                                                         |
// | Description: The operations with files of this machine, each on its own.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Work.h"
#include "updraft/agent_run/MachineFiles.h"

#include <cstdint>
#include <memory>
#include <string>

namespace updraft::agent
{

// The operations with files of this machine, each on its own. A restart does no harm to them: they go on afterwards.
class FilesWork : public Work
{
public:
    explicit FilesWork(const std::unique_ptr<MachineFiles>& files)
        : m_files(files)
    {}

    const char* name() const override { return "file operation"; }

    bool pauseEnds() const override { return false; } // whoever asked for it may be waiting for just that

    bool holds(const WorkRef& work) const override;
    WorkAnswer stop(const WorkRef& work) override;
    WorkAnswer pause(const WorkRef& work) override;
    WorkAnswer resume(const WorkRef& work) override;
    void list(base::Json* all) const override;

private:
    static constexpr std::size_t kListed = 50;

    std::uint64_t number(const WorkRef& work) const; // by its own number, or that of its command; 0: none of these
    static base::Json shown(const files::FileBook::Row& row);

    const std::unique_ptr<MachineFiles>& m_files;
};

} // namespace updraft::agent
