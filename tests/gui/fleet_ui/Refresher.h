// +--------------------------------------------------------------------------------------------------+
// | File:        Refresher.h                                                                         |
// | Description: Asks for the lists again while a test waits, each time only once the last answers   |
// |              are here.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/QtFleetClient.h"

namespace updraft::test
{

// Asks for the lists again while a test waits, each time only once the last answers are here. A wait looks every 10 ms,
// and asking every time piles up requests faster than a slow computer answers them.
class Refresher
{
public:
    static void again(fleet_ui::QtFleetClient& client)
    {
        if (client.settled())
        {
            client.refresh();
        }
    }
};

} // namespace updraft::test
