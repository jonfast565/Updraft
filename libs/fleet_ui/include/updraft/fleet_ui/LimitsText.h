// +--------------------------------------------------------------------------------------------------+
// | File:        LimitsText.h                                                                        |
// | Description: Arguments and checks as they are typed: "--role web \"two words\"", and a check a   |
// |              line.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Script.h"
#include "updraft/fleet_ui/Export.h"

#include <QString>

namespace updraft::fleet_ui
{

// Arguments and checks as they are typed: "--role web \"two words\"", and a check a line.
class UPDRAFT_FLEET_UI_EXPORT LimitsText
{
public:
    static QString arguments(const fleet::Script& s);
    static QString check(const fleet::ScriptCheck& c);
    static QString checks(const fleet::Script& s);
};

} // namespace updraft::fleet_ui
