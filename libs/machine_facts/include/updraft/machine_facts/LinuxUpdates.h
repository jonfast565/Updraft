// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxUpdates.h                                                                      |
// | Description: On Linux, keeps automatic updates of apt or dnf as set.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_facts/Export.h"
#include "updraft/machine_facts/LinuxFiles.h"

namespace updraft::agent
{

class UPDRAFT_MACHINE_FACTS_EXPORT LinuxUpdates : public LinuxFiles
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
