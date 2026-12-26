#pragma once
#include <string>
#include <vector>

// updraftctl fleet automation: whether the fleet server signs commands without a person, and stopping that.
class AutomationCommand {
public:
    static int run(const std::vector<std::string> &args);   // after "automation"
};
