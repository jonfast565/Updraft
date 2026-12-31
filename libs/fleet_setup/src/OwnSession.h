// +--------------------------------------------------------------------------------------------------+
// | File:        OwnSession.h                                                                        |
// | Description: The fleet server as a service in one person's own session: a file with its          |
// |              definition, and the tool that reads it.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_setup/ServerService.h"

#include <string>
#include <vector>

namespace updraft::fleet_setup
{

// The fleet server as a service in one person's own session: a file with its definition, and the tool that reads it.
// What launchd and systemd do in different ways is theirs.
class OwnSession : public ServerService
{
public:
    std::string problem() const override;

    // The file first: after an interruption the next login starts the server.
    std::string replace(const Spec& s) override;
    std::string start(const Spec& s) override;

protected:
    virtual std::string file() const = 0;
    virtual std::string unit(const Spec& s) const = 0; // "" when a path can't go in

    virtual std::string missing() const { return {}; } // "" or what this session doesn't have

    virtual std::string begin() = 0; // the service whose file was just written; "" or why not
    virtual std::string again() = 0; // the same for one that runs

    static std::string home();
    static std::string run(const std::string& tool, const std::vector<std::string>& args);

private:
    std::string write(const Spec& s) const;
};

} // namespace updraft::fleet_setup
