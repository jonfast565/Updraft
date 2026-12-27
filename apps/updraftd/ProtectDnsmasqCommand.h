// +--------------------------------------------------------------------------------------------------+
// | File:        ProtectDnsmasqCommand.h                                                             |
// | Description: updraftd protect-dnsmasq ...: takes the arguments after "protect-dnsmasq".          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

// updraftd protect-dnsmasq ...: takes the arguments after "protect-dnsmasq".
class ProtectDnsmasqCommand
{
public:
    static int run(const std::vector<std::string>& args);

private:
    static int fail(const std::string& why);
    static bool isRoot();
};
