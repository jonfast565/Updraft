// +--------------------------------------------------------------------------------------------------+
// | File:        SystemdMachine.h                                                                    |
// | Description: Linux: systemd's services and its journal.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/ManagedSystem.h"

#include <optional>

namespace updraft::agent
{

// Linux: systemd's services and its journal. Where another program starts the services, processes still work.
class UPDRAFT_AGENT_EXPORT SystemdMachine : public ManagedSystem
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
    Seen seen(const Properties& p) const;
    std::vector<Seen> show(const std::vector<std::string>& names);
    std::optional<bool> m_systemd;
};

} // namespace updraft::agent
