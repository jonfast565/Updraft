// +--------------------------------------------------------------------------------------------------+
// | File:        ProductStatus.h                                                                     |
// | Description: One product, ready to show.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <cstdio>
#include <string>

namespace updraft::legacy
{

// One product, ready to show.
struct UPDRAFT_LEGACY_EXPORT ProductStatus
{
    enum class Kind
    {
        Unknown,
        Current,
        Ready,
        Waiting,
        Restart,
        Blocked,
        Failed,
        Skipped
    }; // which icon
    std::string name;
    std::string installed; // "" = nothing recorded
    std::string available; // "" = nothing newer known
    Kind kind = Kind::Unknown;
    std::string state = "Not checked"; // one or two words, for a column
    std::string message;               // what is going on, one line
    std::string advice;                // what a person can do about it; "" when there is nothing to do
    std::string notes;                 // the publisher's words about the version on offer
    std::string channel;
    std::string previous;    // the older version a person can go back to; "" = there is none
    bool canInstall = false; // a person may start it now
    bool canLater = false;   // or choose when
    bool canWindow = false;  // the settings have a schedule to wait for
    bool canReinstall = false;
    bool skipped = false;
    bool attended = false; // it asks questions: not one for "install all"
    bool restart = false;  // the computer has to restart to finish
    bool renewed = false;  // it is this client, and the newer one is in its place: open that
};

} // namespace updraft::legacy
