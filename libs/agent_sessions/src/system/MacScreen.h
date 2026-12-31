// +--------------------------------------------------------------------------------------------------+
// | File:        MacScreen.h                                                                         |
// | Description: macOS: the console device has its owner, launchd their session.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScreenSession.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// macOS: the console device has its owner, launchd their session.
class MacScreen : public ScreenSession
{
public:
    bool holds(const ipc::Peer& peer) const override;
    bool nobody() const override;
    std::vector<std::string> appPlaces() const override;
    std::vector<std::string> appFolders() const override;
    std::string open(const std::string& app, const std::vector<std::string>& args) const override;
    std::string startFor(const std::string& program, const std::vector<std::string>& args) const override;
    std::vector<std::string> helperPlaces() const override;
    std::string startHelper(const std::string& ipcName, const std::string& pass) const override;
    void lock() const override;
    std::string prepareHelper(const std::string& ipcName, bool on) const override;
};

} // namespace updraft::agent
