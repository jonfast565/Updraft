// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsFacts.h                                                                      |
// | Description: Windows: its API, its registry and WMI.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FactSource.h"

#include <string>

namespace updraft::agent
{

// Windows: its API, its registry and WMI.
class WindowsFacts : public FactSource
{
public:
    BootMark boot() const override;
    std::vector<NetworkCard> cards() const override;
    GuestProbe::Facts guest() const override;
    Posture posture(const PostureCollector::Cancelled& cancelled) const override;
    DiskReport disks(const DiskCollector::Cancelled& cancelled) const override;
    void board(ComputerDetails* d) const override;
    std::string signedIn() const override;

private:
    static std::string utf8(const wchar_t* w);
    static std::string hardware(const wchar_t* key, const wchar_t* name);
    static std::string firmwareSerial();
    static std::string biosString(const wchar_t* name);
    static std::string serviceState(const std::string& name);
};

} // namespace updraft::agent
