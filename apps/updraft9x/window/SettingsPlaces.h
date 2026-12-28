// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsPlaces.h                                                                    |
// | Description: Where the parts of the settings' dialog go that move with what is shown, in the     |
// |              units of its template in window.rc.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Look.h"

namespace updraft::win9x
{

// Where the parts of the settings' dialog go that move with what is shown, in the units of its template in window.rc.
// The Windows 3.1 look has a template of its own: its font is wider.
struct SettingsPlaces
{
    long edge;
    long fieldTop;
    long saidTop;
    long saidHigh;
    long listTop;
    long listHigh;
    long whole;
    long actLeft;
    long actWide;
    long actHigh;

    static const SettingsPlaces& ofLook()
    {
        static constexpr SettingsPlaces k95 =
        {
            8,
            136,
            153,
            17,
            24,
            106,
            364,
            290,
            82,
            14
        };

        static constexpr SettingsPlaces k31 =
        {
            6,
            132,
            149,
            25,
            22,
            104,
            292,
            222,
            76,
            14
        };

        return Look::old() ? k31 : k95;
    }
};

} // namespace updraft::win9x
