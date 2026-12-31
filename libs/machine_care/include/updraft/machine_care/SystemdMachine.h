// +--------------------------------------------------------------------------------------------------+
// | File:        SystemdMachine.h                                                                    |
// | Description: Linux: systemd's services and its journal.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/Export.h"
#include "updraft/machine_care/ManagedSystem.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

// Linux: systemd's services and its journal. Where another program starts the services, processes still work.
class UPDRAFT_MACHINE_CARE_EXPORT SystemdMachine : public ManagedSystem
{
public:
    using ManagedSystem::ManagedSystem;
    Found<manage::Service> services() override;
    Found<std::string> sources() override;
    std::string log(const manage::LogFilter& filter, const Sink& sink) override;

    static bool validName(std::string_view unit); // of a service that can run, so not a template

    struct Entry
    {
        manage::LogLine line;
        std::string unit;
        std::string cursor;
    };

    static std::optional<Entry> entry(std::string_view json); // one line of journalctl -o json

protected:
    Seen look(const std::string& name) override;
    base::Process::Outcome tell(ServiceOp op, const std::string& id) override;

private:
    using Properties = std::map<std::string, std::string>;

    static std::int64_t number(std::string_view s, std::int64_t otherwise = 0);

    bool systemd();
    Seen seen(const Properties& properties) const;
    static ServiceState stateOf(const std::string& active, const std::string& sub);
    static AtStart atStartOf(const std::string& unitFile);
    static std::vector<std::string> journalArgs(manage::LogLevel level, const std::vector<std::string>& more);
    static void addPast(const Entry& entry, const manage::LogFilter& filter, const Sink& sink, Past* past);
    // `newest`: the cursor of the last line that was there, "" = there was none; `from`: when that was looked at.
    std::string follow(const manage::LogFilter& filter, const Sink& sink, const std::string& newest, std::int64_t from);
    std::vector<Seen> show(const std::vector<std::string>& names);
    std::optional<bool> m_systemd;
};

} // namespace updraft::agent
