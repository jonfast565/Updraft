// +--------------------------------------------------------------------------------------------------+
// | File:        Later.h                                                                             |
// | Description: A person's "install it later": at a time of their choice, or (none) when the        |
// |              settings' schedule next allows it.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/legacy/Export.h"

#include <cstdio>
#include <optional>

namespace updraft::legacy
{

// A person's "install it later": at a time of their choice, or (none) when the settings' schedule next allows it.
struct UPDRAFT_LEGACY_EXPORT Later
{
    base::Version version;
    std::optional<base::TimePoint> at;
};

} // namespace updraft::legacy
