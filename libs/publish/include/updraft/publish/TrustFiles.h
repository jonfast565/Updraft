// +--------------------------------------------------------------------------------------------------+
// | File:        TrustFiles.h                                                                        |
// | Description: Who may sign, as it is published: trust.json, its signature, and roots.json (""     |
// |              while the fleet has its first root).                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Trust.h"
#include "updraft/publish/Export.h"

#include <string>

namespace updraft::publish
{

// Who may sign, as it is published: trust.json, its signature, and roots.json ("" while the fleet has its first root).
struct UPDRAFT_PUBLISH_EXPORT TrustFiles
{
    std::string json;
    std::string signature;
    std::string roots;

    std::string seenAs() const { return json.empty() ? std::string() : Trust::seenAs(json, signature, roots); }

    friend bool operator==(const TrustFiles&, const TrustFiles&) = default;
};

} // namespace updraft::publish
