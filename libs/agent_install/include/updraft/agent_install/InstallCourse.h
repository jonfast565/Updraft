// +--------------------------------------------------------------------------------------------------+
// | File:        InstallCourse.h                                                                     |
// | Description: The course of the running job, as its InstallWay sees it: what it says when its     |
// |              part is done, or can't be.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/InstallJob.h"
#include "updraft/agent_install/Removal.h"
#include "updraft/agent_run/ExternalResult.h"
#include "updraft/uds/RunResult.h"

#include <functional>
#include <string>

namespace updraft::agent
{

// The course of the running job, as its InstallWay sees it: what it says when its part is done, or can't be. The desk
// is the one that has the job; after each of these but later() and running() it may be gone.
class InstallCourse
{
public:
    virtual ~InstallCourse() = default;

    virtual InstallJob* running(int id) = 0; // null when that job is over
    // On the scheduler's thread, unless the job is over by then. For a worker's thread.
    virtual void later(int id, std::function<void(InstallJob&)> f) = 0;

    virtual void installed(InstallJob& job, const uds::RunResult& r) = 0; // or not: the end of the install phase
    virtual void inUse(InstallJob& job, const ExternalResult& r) = 0;     // an application has to be closed first
    virtual void hold(InstallJob& job, const std::string& reason) = 0;    // kept for later
    virtual void removed(const Removal::Result& r) = 0;                   // or not
    virtual void handedOff(InstallJob& job) = 0;                          // updraft-swap goes on from here
    virtual void fail(const std::string& phase, const std::string& error) = 0;
};

} // namespace updraft::agent
