// +--------------------------------------------------------------------------------------------------+
// | File:        DeskReasons.h                                                                       |
// | Description: The words for why a screen session did not start, how it ended, and why something   |
// |              in it can't be done.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/session_ui/Export.h"

#include <QCoreApplication>
#include <QString>

namespace updraft::fleet_ui
{

// The words for why a screen session did not start, how it ended, and why something in it can't be done.
class UPDRAFT_SESSION_UI_EXPORT DeskReasons
{
    Q_DECLARE_TR_FUNCTIONS(updraft::fleet_ui::DeskReasons)
public:
    static QString text(const QString& code);
};

} // namespace updraft::fleet_ui
