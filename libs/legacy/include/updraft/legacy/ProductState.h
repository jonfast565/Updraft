// +--------------------------------------------------------------------------------------------------+
// | File:        ProductState.h                                                                      |
// | Description: What an old client remembers of a product: versions installed, skipped and offered, |
// |              and how the last attempt went.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/legacy/Attempt.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Later.h"

#include <optional>
#include <string>

namespace updraft::legacy
{

struct UPDRAFT_LEGACY_EXPORT ProductState
{
    std::optional<base::Version> installed;
    std::optional<base::TimePoint> installedAt; // none = not known: then nobody undoes it
    std::optional<base::Version> previous;      // what `installed` replaced
    std::optional<base::Version> skipped;       // not offered; a newer one is
    std::optional<Later> later;
    std::optional<base::Version> offered; // what is on offer...
    std::optional<base::TimePoint> since; // ...and since when: a publisher may force it after a while
    std::string channel;                  // chosen here, "" = the settings'
    Attempt last;
    std::optional<base::TimePoint> restartAsked; // a restart after this moment settles it
    std::string
        installer; // a vendor's: its part of the manifest, which says how it goes away again; "" = an Updraft package
    bool removing = false; // written before anything is taken away
};

} // namespace updraft::legacy
