// +--------------------------------------------------------------------------------------------------+
// | File:        Preferences.h                                                                       |
// | Description: Where the user's choices (muted, per-category switches) are kept.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/notify/Export.h"

#include <string>

namespace updraft::notify
{

// Where the user's choices (muted, per-category switches) are kept.
class UPDRAFT_NOTIFY_EXPORT Preferences
{
public:
    virtual ~Preferences() = default;
    virtual bool value(const std::string& key, bool fallback) const = 0;
    virtual void setValue(const std::string& key, bool on) = 0;
};

} // namespace updraft::notify
