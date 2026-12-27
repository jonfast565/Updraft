#pragma once
#include <string>
#include <vector>

// updraftctl agent ...: talks to a running updraftd over its local socket. Takes the arguments after "agent".
class AgentCommand
{
public:
    static int run(const std::vector<std::string>& args);
};
