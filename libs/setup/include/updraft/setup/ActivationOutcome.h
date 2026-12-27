// +--------------------------------------------------------------------------------------------------+
// | File:        ActivationOutcome.h                                                                 |
// | Description: What the publisher's activation server said about a license key.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup/Export.h"

#include <map>
#include <string>

namespace updraft::setup
{

// What the publisher's activation server said about a license key.
struct UPDRAFT_SETUP_EXPORT ActivationOutcome
{
    enum Status
    {
        Approved,    // ok: install, with `values` for the script's /out variables
        Refused,     // the server refused the key (message says why)
        Unreachable, // no answer: network, timeout, HTTP error
        Untrusted,   // an answer that cannot be used: unreadable, not for this request, or a bad signature
    };

    Status status = Unreachable;
    std::string message;                       // for the user
    std::map<std::string, std::string> values; // only the script's /out variables
};

} // namespace updraft::setup
