// +--------------------------------------------------------------------------------------------------+
// | File:        SetupGround.h                                                                       |
// | Description: Where the system tells people of a product: its list of applications, the Start     |
// |              menu, PATH.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/plain_setup/SetupList.h"

#include <string>

namespace updraft::plain_setup
{

// Where the system tells people of a product: its list of applications, the Start menu, PATH.
class SetupGround
{
public:
    virtual ~SetupGround() = default;
    virtual std::string installed(const std::string& id) const = 0;                  // in which folder, or ""
    virtual std::string enter(const SetupList& list, const std::string& folder) = 0; // "" or why not
    virtual void leave(const SetupList& list, const std::string& folder) = 0;
};

} // namespace updraft::plain_setup
