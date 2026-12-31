// +--------------------------------------------------------------------------------------------------+
// | File:        MacFacts.h                                                                          |
// | Description: macOS: sysctl, IOKit and the tools it brings.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PosixFacts.h"

#include <string>

namespace updraft::agent
{

// macOS: sysctl, IOKit and the tools it brings.
class MacFacts : public PosixFacts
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
    void addHardware(std::map<std::string, NetworkCard>* cards) const override;

private:
    static std::string kernelText(const char* name);

    // name -> hardware address, from the device tree: getifaddrs() gives programs a placeholder instead of the address.
    static std::map<std::string, std::string> hardwareAddresses();
};

} // namespace updraft::agent
