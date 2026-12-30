// +--------------------------------------------------------------------------------------------------+
// | File:        EngineJob.h                                                                         |
// | Description: The agent engine's record of one install job, from resolving the release to the     |
// |              health check.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The engine's job record, shared by AgentEngine.cpp and the work control in WorkControl.cpp. Private to the agent
// library.

#include "updraft/agent/AgentEngine.h"
#include "updraft/agent/InstallLogStream.h"
#include "updraft/base/ProgressClock.h"
#include "updraft/base/ProgressThrottle.h"
#include "updraft/base/Version.h"
#include "updraft/uds/OpProgress.h"

#include <atomic>
#include <memory>
#include <thread>

namespace updraft::agent
{

struct AgentEngine::Job
{
    int id = 0;
    Spec spec;
    std::string from; // installed version when the job started ("" = none)
    base::Version target;
    Release release;
    Manifest manifest;
    Artifact artifact;
    std::string installedIn; // where its setup put it; "" for a vendor installer
    std::string program;     // how to remove it, for the day it goes
    // what a disk image brought
    std::string application;
    std::string identifier;
    std::vector<std::string> hosts; // a pinned download may come from these
    std::string openApp;            // the application that has to be closed before this can be installed
    std::string pkgPath;
    int downloadId = 0;
    bool trustAsked = false; // its manifest's signature failed once, and a newer trust file was looked for
    bool unvouched = false;  // nobody in the trust file signed its release
    bool nearby = false;     // set while a machine nearby is asked for the package
    std::string wayBack;     // set while the package of the agent's installed version is downloaded: its SHA-256
    std::string deltaPath;   // set while a delta (not the full package) is being downloaded
    std::string phase = "resolve";
    // one clock per job: every client shows the same elapsed time and time left
    base::ProgressClock clock;
    base::ProgressThrottle throttle{ 200 }; // each progress update is a database write and an IPC broadcast
    std::string lastPhase;
    std::string lastStage;
    uds::OpProgress ops;
    std::atomic<bool> cancel{ false };
    std::atomic<bool> pause{ false }; // the install worker holds before its next op while set
    bool holding = false;             // it does (engine thread's view)
    bool downloadPaused = false;      // the download was stopped by a pause; its .part file waits for the resume
    double shown = 0;                 // the overall progress last shown
    std::unique_ptr<InstallLogStream> logStream; // report.install_logs
    std::thread thread;      // the install worker, then the health check; joined before the job goes away
    bool serviceRan = false; // one of Updraft's own services ran before this install: afterwards it has to again
    std::atomic<bool> stopHealth{ false }; // set when the engine goes away mid-check

    ~Job() { joinWorker(); }

    void joinWorker()
    {
        if (thread.joinable())
        {
            thread.join();
        }
    }
};

} // namespace updraft::agent
