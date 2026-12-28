// +--------------------------------------------------------------------------------------------------+
// | File:        Services.h                                                                          |
// | Description: A machine with three services that writes down what it was told.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/LogFilter.h"
#include "updraft/manage/Machine.h"
#include "updraft/manage/Words.h"

#include <mutex>

using namespace updraft;

// A machine with three services that writes down what it was told.
struct Services
{
    std::mutex lock;
    std::vector<std::string> told;
    std::string answer;

    class Machine : public updraft::manage::Machine
    {
    public:
        explicit Machine(Services& s)
            : m_s(s)
        {}

        Found<updraft::manage::Service> services() override
        {
            return
            {
                {},
                {
                    { "cups", "Printing", updraft::manage::ServiceState::Running },
                    { "ssh", "Secure Shell", updraft::manage::ServiceState::Running },
                    { "nginx", "Web", updraft::manage::ServiceState::Failed }
                }
            };
        }

        Found<updraft::manage::Process> processes() override { return {}; }

        Found<std::string> sources() override { return {}; }

        std::string act(updraft::manage::ServiceOp op, const std::string& name) override
        {
            const std::lock_guard guard(m_s.lock);

            m_s.told.push_back(std::string(updraft::manage::Words::of(op)) + ' ' + name);
            return m_s.answer;
        }

        std::string end(std::uint64_t, std::uint64_t, bool) override { return {}; }

        std::string log(const updraft::manage::LogFilter&, const Sink&) override { return {}; }

    private:
        Services& m_s;
    };

    updraft::manage::Machine::Make make()
    {
        return [this](const auto&)
        {
            return std::make_unique<Machine>(*this);
        };
    }
};
