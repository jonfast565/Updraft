#pragma once
#include <string>
#include <vector>

// updraftctl fleet wake ID...: asks the server which machine can wake them, then pushes one signed wake command per network.
class WakeCommand {
public:
    static int run(const std::vector<std::string> &args);   // the arguments after "wake"
};
