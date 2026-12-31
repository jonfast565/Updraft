// +--------------------------------------------------------------------------------------------------+
// | File:        LaunchdMachine.h                                                                    |
// | Description: A Mac: launchd's system services and the unified log.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/Export.h"
#include "updraft/machine_care/ManagedSystem.h"

#include <map>
#include <optional>
#include <string>

namespace updraft::agent
{

// A Mac: launchd's system services and the unified log. Apple's own services are only looked at: the system protects
// them.
class UPDRAFT_MACHINE_CARE_EXPORT LaunchdMachine : public ManagedSystem
{
public:
    using ManagedSystem::ManagedSystem;
    Found<manage::Service> services() override;
    Found<std::string> sources() override;
    std::string log(const manage::LogFilter& filter, const Sink& sink) override;

    struct Entry
    {
        manage::LogLine line;
        std::string subsystem;
    };

    static std::optional<Entry> entry(std::string_view json); // one line of log show --style ndjson
    std::string daemons = "/Library/LaunchDaemons";           // the services that are not Apple's

protected:
    Seen look(const std::string& name) override;
    base::Process::Outcome tell(ServiceOp op, const std::string& id) override;

private:
    base::Process::Outcome load(const std::string& id);
    std::string fileOf(const std::string& id);
    static std::map<std::string, manage::Service> servicesIn(const std::string& printed); // of "launchctl print system"
    static std::optional<manage::Service> serviceIn(const std::string& line);
    static void noteDisabled(const std::string& printed, std::map<std::string, manage::Service>* services);
    static std::vector<std::string> only(std::vector<std::string> args, manage::LogLevel level);
    std::string read(const manage::LogFilter& filter, std::int64_t from, std::int64_t to, Past* out,
                     const std::function<bool()>& stop);
};

} // namespace updraft::agent
