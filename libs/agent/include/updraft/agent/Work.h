// +--------------------------------------------------------------------------------------------------+
// | File:        Work.h                                                                              |
// | Description: One kind of work that a signed command can start, and what may be done with it      |
// |              while it runs or waits.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/WorkRef.h"
#include "updraft/agent_install/WorkAnswer.h"
#include "updraft/base/Json.h"

#include <string>

namespace updraft::agent
{

// One kind of work that a signed command can start, and what may be done with it while it runs or waits. What a kind
// can't do safely it refuses with a reason, so that a command never claims more than happened: that is what is here for
// a kind that says nothing else, because a package manager, a vendor's installer or a hypervisor's tool cut off
// part-way can leave the system or a VM half changed.
class UPDRAFT_AGENT_EXPORT Work
{
public:
    virtual ~Work() = default;

    virtual const char* name() const = 0; // for the history
    virtual bool holds(const WorkRef& work) const = 0;

    virtual WorkAnswer stop(const WorkRef&) { return { "not-stoppable" }; }

    virtual WorkAnswer pause(const WorkRef&) { return { "not-pausable" }; }

    virtual WorkAnswer resume(const WorkRef&) { return { "not-paused" }; }

    virtual bool pauseEnds() const { return true; } // by itself, after a time

    virtual void list(base::Json* /*all*/) const {} // adds what the tray app shows of it

    virtual std::string inTheWay() const { return {}; } // what a restart would leave half done, "" = nothing

protected:
    // The operations the agent would take now, so that a window offers only those (it still shows the answer to any
    // refusal).
    static base::Json canDo(bool stop, bool pause, bool resume);
    static base::Json entry(const std::string& id, const char* kind, bool paused, const char* waiting, bool pausable);
};

} // namespace updraft::agent
