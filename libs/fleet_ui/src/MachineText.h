// +--------------------------------------------------------------------------------------------------+
// | File:        MachineText.h                                                                       |
// | Description: Makes text that a machine sent safe to show, with hidden characters made visible.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/ApproverLabel.h"

#include <QString>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

class MachineText
{
public:
    static QString clean(const std::string& s)
    {
        return QString::fromStdString(ApproverLabel::revealed(s));
    } // text the machine sent
};

} // namespace updraft::fleet_ui
