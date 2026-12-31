// +--------------------------------------------------------------------------------------------------+
// | File:        Offer.h                                                                             |
// | Description: What there is to install of a product, or why there is nothing.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/model/Artifact.h"

#include <optional>
#include <string>

namespace updraft::legacy
{

// What there is to install of a product, or why there is nothing.
struct Offer
{
    enum class Kind
    {
        NotChecked,
        Current,
        Ready,
        Waiting,
        Refused
    };
    Kind kind = Kind::NotChecked;
    std::optional<base::Version> version = {};
    std::string reason = {};
    Artifact artifact = {}; // Ready only
    std::string notes = {};
    bool settings = false;                     // Refused by the machine's own settings
    std::optional<base::TimePoint> until = {}; // Waiting: the publisher's time
    std::optional<base::TimePoint> floor = {}; // the publisher's date, passed or not
    int forceAfterHours = -1;
    bool back = false;     // Ready: the publisher goes back to an older version
    bool undoable = true;  // a person may go back from it to the version before
    bool olderToo = false; // a person may install it over a newer one, whatever that one says

    bool attended() const { return artifact.installer && artifact.installer->attended; }
};

} // namespace updraft::legacy
