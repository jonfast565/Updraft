// +--------------------------------------------------------------------------------------------------+
// | File:        Host.h                                                                              |
// | Description: UI/progress callbacks.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/TraceEvent.h"
#include "updraft/uds_runtime/Export.h"

#include <cstdint>
#include <string>

namespace updraft::uds
{

// UI/progress callbacks. The default implementation is headless: no output, message boxes answer with their
// mandatory /SD default, never cancelled. The setup wizard and the agent subclass it.
class UPDRAFT_UDS_RUNTIME_EXPORT Host
{
public:
    virtual ~Host() = default;

    virtual bool wantsTrace() const { return false; } // costs nothing unless true

    virtual void trace(const TraceEvent&) {}

    virtual void detail(const std::string&) {} // DetailPrint and op notes

    virtual void progress(int /*opIndex*/, int /*opCount*/, const std::string& /*detail*/) {}

    virtual void prerequisite(const std::string& /*what*/) {} // its bundled installer runs next, before the first op

    // Progress inside the current op (the last progress() call), for ops that copy many or large files: `done` of
    // `total` bytes, now at `item`. At most every 100 ms, plus once at the end of the op.
    virtual void stepProgress(std::int64_t /*done*/, std::int64_t /*total*/, const std::string& /*item*/) {}

    virtual std::string messageBox(const std::string& /*type*/, const std::string& /*text*/,
                                   const std::string& sdDefault)
    {
        return sdDefault;
    }

    virtual bool cancelled() { return false; } // polled between ops

    // Called before each op of an install, never inside one or during a rollback: a host may wait here (a paused
    // install holds between ops). cancelled() is asked right after it returns.
    virtual void betweenOps() {}
};

} // namespace updraft::uds
