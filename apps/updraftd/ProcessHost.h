// +--------------------------------------------------------------------------------------------------+
// | File:        ProcessHost.h                                                                       |
// | Description: What the system does with this process while the agent runs in it: signals or the   |
// |              service manager's controls, the terminal, and the rights of new files.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/EventLoop.h"

#include <functional>
#include <string>

// What the system does with this process while the agent runs in it: signals or the service manager's controls, the
// terminal, and the rights of new files. ProcessHost::here() is the one place that chooses.
class ProcessHost
{
public:
    using Serve = std::function<int()>; // the agent until it ends, and its exit code

    ProcessHost() = default;
    ProcessHost(const ProcessHost&) = delete;
    ProcessHost& operator=(const ProcessHost&) = delete;
    virtual ~ProcessHost() = default;

    static ProcessHost& here();

    virtual bool takesService() const { return false; } // --service

    virtual bool leaveTerminal(const std::string& /*pidfile*/) { return true; } // --daemonize

    virtual void prepare() {}

    virtual void watch(updraft::io::EventLoop&) {} // ends the loop when the system wants this process to end

    virtual int run(updraft::io::EventLoop&, const Serve& serve, bool /*asService*/) { return serve(); }
};
