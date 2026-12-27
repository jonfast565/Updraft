#pragma once
#include <string>
#include <vector>

// updraftd proxmox-setup ...: takes the arguments after "proxmox-setup".
class ProxmoxSetupCommand
{
public:
    static int run(const std::vector<std::string>& args);
};
