// +--------------------------------------------------------------------------------------------------+
// | File:        SoundReasons.h                                                                      |
// | Description: Why a line of sound can't be turned on, or went off, in words.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/session_ui/Export.h"

#include <QCoreApplication>
#include <QString>

namespace updraft::fleet_ui
{

// Why a line of sound can't be turned on, or went off, in words. Codes that begin with "my-" are about this computer.
class UPDRAFT_SESSION_UI_EXPORT SoundReasons
{
    Q_DECLARE_TR_FUNCTIONS(SoundReasons)
public:
    static QString text(const QString& code); // "" stays ""
};

} // namespace updraft::fleet_ui
