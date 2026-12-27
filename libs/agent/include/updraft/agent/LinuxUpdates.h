// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxUpdates.h                                                                      |
// | Description: On Linux, keeps automatic updates of apt or dnf as set.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/LinuxFiles.h"

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT LinuxUpdates : public LinuxFiles
{
public:
    using LinuxFiles::LinuxFiles;
    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;

private:
    enum class How
    {
        None,
        Apt,
        Dnf,
        Dnf5
    };

    static bool yes(std::string v);

    How how() const;
    bool on(How how) const;
};

} // namespace updraft::agent
