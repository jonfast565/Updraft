// +--------------------------------------------------------------------------------------------------+
// | File:        NotificationCategory.h                                                              |
// | Description: A kind of notification the user can switch on or off, with its title and            |
// |              description.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Export.h"

#include <QString>

namespace updraft::notify
{

struct NotificationCategory
{
    QString id;
    QString title;
    QString description;
    bool defaultOn = true;
};

} // namespace updraft::notify
