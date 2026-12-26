#pragma once
#include <string>
#include <vector>

// updraftd protect-dnsmasq ...: takes the arguments after "protect-dnsmasq".
class ProtectDnsmasqCommand {
public:
    static int run(const std::vector<std::string> &args);
};
