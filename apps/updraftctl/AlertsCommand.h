#pragma once
#include <string>
#include <vector>

// updraftctl fleet alerts: what the fleet server raised an alert for, and saying that somebody has seen it.
class AlertsCommand {
public:
    static int run(const std::vector<std::string> &args);   // after "alerts"
};
