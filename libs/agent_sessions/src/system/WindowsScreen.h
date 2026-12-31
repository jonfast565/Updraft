// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsScreen.h                                                                     |
// | Description: Windows: the console session, entered with a token.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScreenSession.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// Windows: the console session, entered with a token.
class WindowsScreen : public ScreenSession
{
public:
    bool holds(const ipc::Peer& peer) const override;
    bool nobody() const override;

    std::vector<std::string> appPlaces() const override { return { "/updraft.exe" }; }

    std::string startFor(const std::string& program, const std::vector<std::string>& args) const override;

    std::vector<std::string> helperPlaces() const override { return { "/updraft-desk.exe" }; }

    std::string startHelper(const std::string& ipcName, const std::string& pass) const override;
    void lock() const override;
    std::string pressAttention() const override;

private:
    static std::string failed(const char* what);
    static std::wstring environmentWith(const std::wstring& more);
};

} // namespace updraft::agent
