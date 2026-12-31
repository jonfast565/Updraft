// +--------------------------------------------------------------------------------------------------+
// | File:        HaikuFacts.h                                                                        |
// | Description: Haiku: its kernel kit, which says little of the hardware.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PosixFacts.h"

#include <string>

namespace updraft::agent
{

// Haiku: its kernel kit, which says little of the hardware.
class HaikuFacts : public PosixFacts
{
public:
    BootMark boot() const override;
    Posture posture(const PostureCollector::Cancelled& cancelled) const override;
    DiskReport disks(const DiskCollector::Cancelled& cancelled) const override;
    std::string signedIn() const override;

protected:
    bool isCard(const std::string& name) const override { return name.starts_with("/dev/net/"); }

    std::string macOf(const sockaddr* a) const override;
};

} // namespace updraft::agent
