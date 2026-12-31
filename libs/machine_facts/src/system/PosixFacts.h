// +--------------------------------------------------------------------------------------------------+
// | File:        PosixFacts.h                                                                        |
// | Description: What macOS, Linux and Haiku say in the same way: their network interfaces.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FactSource.h"

#include <map>
#include <string>
#include <sys/types.h>
#include <sys/socket.h>
#include <vector>

namespace updraft::agent
{

// What macOS, Linux and Haiku say in the same way: their network interfaces.
class PosixFacts : public FactSource
{
public:
    std::vector<NetworkCard> cards() const override;

protected:
    virtual bool isCard(const std::string& name) const = 0; // by the system's own naming

    virtual std::string macOf(const sockaddr*) const { return {}; } // when this is a hardware address, else ""

    virtual void addHardware(std::map<std::string, NetworkCard>*) const {} // what the interfaces don't say
};

} // namespace updraft::agent
