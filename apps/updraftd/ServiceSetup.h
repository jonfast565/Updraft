// +--------------------------------------------------------------------------------------------------+
// | File:        ServiceSetup.h                                                                      |
// | Description: The agent as a service of this system: installed, started and removed.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/ServiceSpec.h"

#include <string>

// The agent as a service of this system: installed, started and removed. Each returns the program's exit code and says
// on the error output what it did. ServiceSetup::here() is the one place that chooses.
class ServiceSetup
{
public:
    using Scope = updraft::agent::Scope;

    ServiceSetup() = default;
    ServiceSetup(const ServiceSetup&) = delete;
    ServiceSetup& operator=(const ServiceSetup&) = delete;
    virtual ~ServiceSetup() = default;

    static const ServiceSetup& here();

    virtual int install(const std::string& configPath, Scope scope) const = 0;
    virtual int remove(const std::string& configPath, Scope scope) const = 0;
    virtual int start(const std::string& configPath, Scope scope) const = 0; // installs it, too

    // For an installer that put a newer agent in place. One that isn't running yet has nothing to start again.
    virtual int restart(Scope scope) const = 0;
};
