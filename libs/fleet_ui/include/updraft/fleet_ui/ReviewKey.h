// +--------------------------------------------------------------------------------------------------+
// | File:        ReviewKey.h                                                                         |
// | Description: The script of a waiting command is encrypted for whoever may approve it: it is read |
// |              with that person's key, before they decide.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/CommandReview.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/keys/KeyRef.h"

#include <QString>

namespace updraft::fleet_ui
{

// The script of a waiting command is encrypted for whoever may approve it: it is read with that person's key, before
// they decide.
class UPDRAFT_FLEET_UI_EXPORT ReviewKey
{
public:
    static QString read(fleet::CommandReview* review,
                        const keys::KeyRef& key); // why not, or ""; nothing to do when it was read or holds no script
};

} // namespace updraft::fleet_ui
