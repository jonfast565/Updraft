// +--------------------------------------------------------------------------------------------------+
// | File:        AutomaticPush.h                                                                     |
// | Description: updraftctl fleet push --automatic: no person approves it, the fleet server's        |
// |              automation does, for an access key made for that.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Admin.h"
#include "push/PushAction.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandTarget.h"

#include <string>

// updraftctl fleet push --automatic: no person approves it, the fleet server's automation does, for an access key made
// for that. For build systems: it waits, and what files a machine sends back are saved at once.
class AutomaticPush
{
public:
    AutomaticPush(const updraft::base::CommandLine& p, const Admin& admin)
        : m_p(p),
          m_admin(admin)
    {}

    int run(PushAction& content) const; // the exit code

private:
    std::string problem() const; // "" or what is wrong with the options
    // What the server is asked for: the command as a person would write it, without what only an approval has.
    updraft::base::Json wanted(const updraft::fleet::Command& command) const;
    int send(PushAction& content, const PushAction::Frame& frame) const;
    int after(const std::string& id, bool files, const std::string& secretKey) const;

    const updraft::base::CommandLine& m_p;
    const Admin& m_admin;
};
