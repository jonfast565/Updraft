#pragma once
#include <string>
#include <vector>

// updraftctl fleet access-keys: keys that let a program (an AI client at /mcp) use the fleet server in one's name.
class AccessKeysCommand {
public:
    static int run(const std::vector<std::string> &args);   // after "access-keys"
};
