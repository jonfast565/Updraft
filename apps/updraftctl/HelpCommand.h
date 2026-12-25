#pragma once
#include <string>
#include <vector>

// updraftctl fleet help: who asked for help at a machine, taking a request and closing it.
class HelpCommand {
public:
    static int run(const std::vector<std::string> &args);   // after "help"
};
