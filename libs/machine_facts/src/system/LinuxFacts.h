// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxFacts.h                                                                        |
// | Description: Linux: /proc, /sys and what its tools print.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PosixFacts.h"

#include <string>

namespace updraft::agent
{

// Linux: /proc, /sys and what its tools print.
class LinuxFacts : public PosixFacts
{
public:
    BootMark boot() const override;
    GuestProbe::Facts guest() const override;
    Posture posture(const PostureCollector::Cancelled& cancelled) const override;
    DiskReport disks(const DiskCollector::Cancelled& cancelled) const override;
    void board(ComputerDetails* d) const override;
    std::string signedIn() const override;

protected:
    bool isCard(const std::string& name) const override;
    std::string macOf(const sockaddr* a) const override;

private:
    static std::string firstLine(const std::string& path);
};

} // namespace updraft::agent
