// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxScreen.h                                                                       |
// | Description: Linux: systemd-logind has the first seat, and each person their own systemd.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScreenSession.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// Linux: systemd-logind has the first seat, and each person their own systemd.
class LinuxScreen : public ScreenSession
{
public:
    bool holds(const ipc::Peer& peer) const override;
    std::vector<std::string> appPlaces() const override;
    std::string startFor(const std::string& program, const std::vector<std::string>& args) const override;
    std::vector<std::string> helperPlaces() const override;
    std::string startHelper(const std::string& ipcName, const std::string& pass) const override;
    void lock() const override;
};

} // namespace updraft::agent
