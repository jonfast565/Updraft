#pragma once
#include <string>
#include <vector>

// Publisher commands. Each takes the arguments after its command name and returns the process exit code.
class PublishCommands {
public:
    static int keygen(const std::vector<std::string> &args);
    static int delta(const std::vector<std::string> &args);
    static int signPackage(const std::vector<std::string> &args);   // sign-package FILE.upkg --key K
    static int release(const std::vector<std::string> &args);       // release create ...
    static int policy(const std::vector<std::string> &args);        // policy show|promote|rollout|recall|...
    static int verify(const std::vector<std::string> &args);
};
