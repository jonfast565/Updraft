// +--------------------------------------------------------------------------------------------------+
// | File:        FakeMachine.h                                                                       |
// | Description: A made-up machine with services, processes and a log that a test sets, noting what  |
// |              it was told to do.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/manage/LogFilter.h"
#include "updraft/manage/Machine.h"
#include "updraft/manage/Messages.h"
#include "updraft/manage/Words.h"
#include "World.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>

namespace managetest
{

using namespace updraft;
using namespace updraft::manage;
using What = Messages::What;

class FakeMachine : public Machine
{
public:
    FakeMachine(World& w, Stopped stopped)
        : m_w(w),
          m_stopped(std::move(stopped))
    {}

    Found<Service> services() override
    {
        for (int i = 0; i < m_w.slowMs / 10 && !m_stopped(); ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        const std::lock_guard guard(m_w.lock);

        return { {}, m_w.services };
    }

    Found<Process> processes() override
    {
        const std::lock_guard guard(m_w.lock);

        return { {}, m_w.processes };
    }

    Found<std::string> sources() override { return { "permission", { "sshd", "cron" } }; }

    std::string act(ServiceOp op, const std::string& name) override
    {
        const std::lock_guard guard(m_w.lock);

        for (Service& s : m_w.services)
        {
            if (s.name != name)
            {
                continue;
            }

            if (!s.fixed.empty())
            {
                return s.fixed;
            }

            s.state = op == ServiceOp::Stop ? ServiceState::Stopped : ServiceState::Running;
            m_w.told.push_back(std::string(Words::of(op)) + ' ' + name);
            return {};
        }

        return "no-service";
    }

    std::string end(std::uint64_t pid, std::uint64_t started, bool force) override
    {
        const std::lock_guard guard(m_w.lock);

        m_w.told.push_back((force ? "kill " : "end ") + std::to_string(pid) + '/' + std::to_string(started));

        const auto hasPid = [&](const Process& p)
        {
            return p.pid == pid;
        };

        std::erase_if(m_w.processes, hasPid);
        return {};
    }

    std::string log(const LogFilter& f, const Sink& sink) override
    {
        const auto tell = [&](const std::vector<LogLine>& lines)
        {
            for (const LogLine& l : lines)
            {
                if (f.matches(l))
                {
                    sink.line(l);
                }
            }

            sink.flush();
        };

        for (std::int64_t step = 0; m_w.slowSearch && !sink.enough() && !sink.stopped(); step += 100)
        {
            const auto now =
                std::chrono::duration_cast<std::chrono::milliseconds>(base::Time::now().time_since_epoch()).count();

            sink.reached(now - std::int64_t(f.minutes) * 15 * 1000 - step);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }

        tell(m_w.past);
        sink.past(m_w.slowSearch ? Machine::kEarly : "");

        if (!f.follow)
        {
            return {};
        }

        tell(m_w.live);

        while (!sink.stopped())
        {
            if (m_w.flood)
            {
                for (int i = 0; i < 200; ++i)
                {
                    sink.line({ std::int64_t(m_w.flooded++), LogLevel::Info, "flood", std::string(1000, 'x') });
                }
            }

            sink.flush();

            if (!m_w.flood)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }

        m_w.stopped = true;
        return {};
    }

private:
    World& m_w;
    Stopped m_stopped;
};

} // namespace managetest
