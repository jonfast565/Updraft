// +--------------------------------------------------------------------------------------------------+
// | File:        SystemServices.h                                                                    |
// | Description: This machine's services by the names people use for them.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/Export.h"
#include "updraft/manage/Machine.h"

#include <memory>
#include <optional>
#include <string>

namespace updraft::agent
{

// This machine's services by the names people use for them. What was read is kept until something was changed: a list
// takes seconds.
class UPDRAFT_MACHINE_CARE_EXPORT SystemServices
{
public:
    explicit SystemServices(std::unique_ptr<manage::Machine> machine)
        : m_machine(std::move(machine))
    {}

    struct Found
    {
        std::string trouble;
        std::optional<manage::Service> service;
    }; // trouble: they can't be read

    Found find(const std::string& name);
    std::string act(manage::ServiceOp op, const std::string& name); // "" or why not
    // It is up or not, and starts with the system or not; what is that way already is left alone.
    std::string bring(const std::string& name, bool up, manage::AtStart start);
    std::string forbid(const std::string& name); // as manage::Service::forbidden

    static bool up(const manage::Service& s)
    {
        return s.state == manage::ServiceState::Running || s.state == manage::ServiceState::Finished;
    }

private:
    std::unique_ptr<manage::Machine> m_machine;
    std::optional<manage::Machine::Found<manage::Service>> m_all;
};

} // namespace updraft::agent
