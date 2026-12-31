// +--------------------------------------------------------------------------------------------------+
// | File:        AlertEvent.h                                                                        |
// | Description: Something that is there or not, and that a table knows: a request for help,         |
// |              somebody who administers a machine for a time.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

// Something that is there or not, and that a table knows: a request for help, somebody who administers a machine for a
// time. AlertDesk raises it at once, and it is gone without a message.
struct AlertEvent
{
    std::string key; // "<kind>:<which>", in place of a rule
    std::string machine;
    std::string since;
    std::string evidence;
};
