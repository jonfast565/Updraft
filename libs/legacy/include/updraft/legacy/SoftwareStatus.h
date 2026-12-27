// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareStatus.h                                                                    |
// | Description: One package of the catalogue, ready to show.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <cstdio>
#include <string>
#include <vector>

namespace updraft::legacy
{

// One package of the catalogue, ready to show. Why something can't be done with it is a word of SoftwareOffer, "" = it
// can.
struct UPDRAFT_LEGACY_EXPORT SoftwareStatus
{
    std::string id;
    std::string name;
    std::string summary;
    std::string publisher;
    std::string category;
    std::string top;               // the category at the top that this one is in, or it itself
    std::vector<std::string> tags; // words to find it by
    std::string icon;              // the SHA-256 of its plain picture, "" = none
    // version: the one the policy has for this computer, "" = none
    std::string installed;
    std::string version;
    std::string state; // SoftwareOffer::state
    std::string install;
    std::string remove;
    std::string request;
    bool denied = false; // somebody here asked for it, and an administrator said no
};

} // namespace updraft::legacy
