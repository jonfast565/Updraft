// +--------------------------------------------------------------------------------------------------+
// | File:        FileServiceSetup.h                                                                  |
// | Description: launchd, systemd and Haiku's launch_daemon: a file with the definition, and a tool  |
// |              that reads it (agent::ServiceManager).                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ServiceSetup.h"

#include <string>
#include <vector>

// launchd, systemd and Haiku's launch_daemon: a file with the definition, and a tool that reads it
// (agent::ServiceManager).
class FileServiceSetup : public ServiceSetup
{
public:
    int install(const std::string& configPath, Scope scope) const override;
    int remove(const std::string& configPath, Scope scope) const override;
    int start(const std::string& configPath, Scope scope) const override;
    int restart(Scope scope) const override;

private:
    static bool run(const std::vector<std::string>& command);                        // false when there is none, too
    static int write(Scope scope, const std::string& path, const std::string& text); // and says how to enable it
};
