// +--------------------------------------------------------------------------------------------------+
// | File:        ScreenSession.h                                                                     |
// | Description: The session at this machine's own screen, as the operating system has it: who is in |
// |              it, and how a service starts something there.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ipc/Peer.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// The session at this machine's own screen, as the operating system has it: who is in it, and how a service starts
// something there. A class for each system, in a file that is built there and nowhere else; ScreenSession::here() is
// the one place that chooses.
class ScreenSession
{
public:
    ScreenSession() = default;
    ScreenSession(const ScreenSession&) = delete;
    ScreenSession& operator=(const ScreenSession&) = delete;
    virtual ~ScreenSession() = default;

    static const ScreenSession& here();

    virtual bool holds(const ipc::Peer& peer) const = 0; // ConsoleUser::is

    virtual bool nobody() const { return false; } // ConsoleUser::nobody

    // Where the Updraft app is, seen from the agent's folder, and the folders it may have been put into.
    virtual std::vector<std::string> appPlaces() const = 0;

    virtual std::vector<std::string> appFolders() const { return {}; }

    // By an agent of one person's own, which runs in their session already.
    virtual std::string open(const std::string& app, const std::vector<std::string>& args) const;
    // By a service: SessionApp::startFor.
    virtual std::string startFor(const std::string& program, const std::vector<std::string>& args) const = 0;

    // The program for a screen nobody sits at: SessionHelper.
    virtual std::vector<std::string> helperPlaces() const = 0;
    virtual std::string startHelper(const std::string& ipcName, const std::string& pass) const = 0;

    virtual std::string pressAttention() const { return "only Windows has it"; }

    virtual void lock() const = 0;

    virtual std::string prepareHelper(const std::string& /*ipcName*/, bool /*on*/) const { return {}; }
};

} // namespace updraft::agent
