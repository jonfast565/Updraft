#pragma once
#include <string>
#include <vector>

// updraftctl fleet changes: what changed on machines, newest first, as text, CSV or JSON.
class ChangesCommand {
public:
    static int run(const std::vector<std::string> &args);   // after "changes"
};
