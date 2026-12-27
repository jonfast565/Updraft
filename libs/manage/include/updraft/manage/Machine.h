// +--------------------------------------------------------------------------------------------------+
// | File:        Machine.h                                                                           |
// | Description: One system, asked and told.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/LogFilter.h"
#include "updraft/manage/LogLine.h"
#include "updraft/manage/Process.h"
#include "updraft/manage/Service.h"
#include "updraft/manage/ServiceOp.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::manage
{

// One system, asked and told. Everything blocks; log() runs beside the others, those one at a time. What a `reason` or
// an answer is: "" when it worked, else a code (unsupported, permission, no-service, own-service, system-service,
// failed, busy, gone, ...).
class Machine
{
public:
    using Stopped = std::function<bool()>; // the session is over: come back soon
    using Make = std::function<std::unique_ptr<Machine>(Stopped)>;

    template <class T>
    struct Found
    {
        std::string reason;
        std::vector<T> items;
    };

    struct Sink
    {
        std::function<void(LogLine)> line; // one that the filter lets through
        std::function<void()> flush;       // what came so far may be shown
        std::function<void(const std::string& code)>
            past;        // everything from before is there (kCut, kEarly: not all of it); from here on it is live
        Stopped stopped; // this log is not wanted any more
        Stopped enough = []
        {
            return false;
        }; // the search is to end with what it has; following goes on
        std::function<void(std::int64_t ms)> reached = [](std::int64_t) {}; // the search is through with all since then
    };

    static constexpr const char* kCut = "cut"; // older ones match too
    static constexpr const char* kEarly =
        "early"; // it ended before it was through: nobody knows whether older ones match
    virtual ~Machine() = default;
    virtual Found<Service> services() = 0;
    virtual Found<Process> processes() = 0;
    virtual Found<std::string> sources() = 0; // whose lines the log has
    virtual std::string act(ServiceOp op, const std::string& name) = 0;

    virtual std::string forbid(const std::string&) { return "unsupported"; } // as `Service::forbidden`; "" or why not

    virtual std::string end(std::uint64_t pid, std::uint64_t started, bool force) = 0;
    virtual std::string log(const LogFilter& filter,
                            const Sink& sink) = 0; // until stopped, or with nothing to follow until the end
};

} // namespace updraft::manage
