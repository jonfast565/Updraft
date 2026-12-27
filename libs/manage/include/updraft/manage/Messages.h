// +--------------------------------------------------------------------------------------------------+
// | File:        Messages.h                                                                          |
// | Description: What travels inside the sealed records.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/LogFilter.h"
#include "updraft/manage/LogLine.h"
#include "updraft/manage/Process.h"
#include "updraft/manage/Service.h"
#include "updraft/manage/ServiceOp.h"

#include <string>
#include <vector>

namespace updraft::manage
{

// What travels inside the sealed records. A message with a wrong length, an unknown kind or a value out of range is
// refused whole, and the session ends. Every question has a number, which its answers carry; long answers come in
// parts.
struct Messages
{
    static constexpr std::size_t kPart = 32 * 1024;      // about what one message holds
    static constexpr std::size_t kRows = 500;            // the most in one part
    static constexpr std::uint64_t kWindow = 256 * 1024; // of the log: sent and not yet acknowledged

    enum class What : std::uint8_t
    {
        Services,
        Processes,
        Sources
    };

    // from the console
    struct Ready
    {}; // the machine was recognised

    struct Ping
    {
        std::uint64_t stamp = 0;
    };

    struct List
    {
        std::uint32_t id = 0;
        What what = What::Services;
    };

    struct Act
    {
        std::uint32_t id = 0;
        ServiceOp op = ServiceOp::Start;
        std::string name;
    };

    struct End
    {
        std::uint32_t id = 0;
        std::uint64_t pid = 0;
        std::uint64_t started = 0;
        bool force = false;
    };

    struct ReadLog
    {
        std::uint32_t id = 0;
        LogFilter filter;
    }; // in place of the one before

    struct StopLog
    {};

    struct FinishLog
    {
        std::uint32_t id = 0;
    }; // no more searching: what was found is wanted

    struct Ack
    {
        std::uint64_t total = 0;
    }; // bytes of Lines messages dealt with so far

    // from the machine
    struct Welcome
    {
        std::uint32_t seconds = 0;
        bool control = false;
        std::string system;
    };

    struct Services
    {
        std::uint32_t id = 0;
        std::vector<Service> items;
    };

    struct Processes
    {
        std::uint32_t id = 0;
        std::uint64_t ms = 0;
        std::uint32_t cores = 1;
        std::vector<Process> items;
    }; // ms: when they were looked at

    struct Sources
    {
        std::uint32_t id = 0;
        std::vector<std::string> items;
    };

    struct Lines
    {
        std::uint32_t id = 0;
        std::uint32_t left = 0;
        std::vector<LogLine> items;
    }; // left: how many before these were left out

    struct Done
    {
        std::uint32_t id = 0;
        std::string code;
    }; // all of it was sent, or it was done; or why not

    struct Progress
    {
        std::uint32_t id = 0;
        std::uint64_t ms = 0;
        std::uint16_t share = 0;
    }; // of a search: through with all since then; in thousandths

    struct Pong
    {
        std::uint64_t stamp = 0;
    };

    // from either
    struct Bye
    {
        std::string reason;
    };
};

} // namespace updraft::manage
