// +--------------------------------------------------------------------------------------------------+
// | File:        PolicyFile.h                                                                        |
// | Description: The policy document a version plan edits, as it is on disk: channels.json and       |
// |              channels.json.sig.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/publish/Export.h"

#include <optional>
#include <string>

namespace updraft::publish
{

// The policy document a version plan edits, as it is on disk: channels.json and channels.json.sig.
struct UPDRAFT_PUBLISH_EXPORT PolicyFile
{
    std::string json;
    std::string signature;
    static std::optional<PolicyFile> read(const std::string& file, std::string* why);
    bool write(const std::string& file, std::string* why) const; // the document, then its signature
};

} // namespace updraft::publish
