// +--------------------------------------------------------------------------------------------------+
// | File:        Notification.h                                                                      |
// | Description: Something to tell the user: category, key against repeats, text, severity and what  |
// |              a click opens.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/notify/Severity.h"
#include "updraft/ui_style/Export.h"

#include <QString>

namespace updraft::notify
{

struct Notification
{
    QString category; // a registered category id ("presence", "updates", ...)
    QString key;      // identity for de-duplication ("offline:<machine>"); empty = the title
    QString title;
    QString body;
    Severity severity = Severity::Info;
    QString action; // opaque string handed back when the user clicks it ("page:machines")
};

} // namespace updraft::notify
