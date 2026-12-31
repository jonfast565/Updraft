// +--------------------------------------------------------------------------------------------------+
// | File:        ScmServiceSetup.h                                                                   |
// | Description: Windows: the Service Control Manager, for the whole machine only.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ServiceSetup.h"

#include <string>

// Windows: the Service Control Manager, for the whole machine only.
class ScmServiceSetup : public ServiceSetup
{
public:
    int install(const std::string& configPath, Scope scope) const override;
    int remove(const std::string& configPath, Scope scope) const override;
    int start(const std::string& configPath, Scope scope) const override;
    int restart(Scope scope) const override;

private:
    static bool wholeMachine(Scope scope); // else says why not
};
