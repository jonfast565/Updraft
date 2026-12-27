// +--------------------------------------------------------------------------------------------------+
// | File:        MessageOption.h                                                                     |
// | Description: --title and --text of push message, and --urgent.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/fleet/UserMessage.h"

#include <string>

// --title and --text of push message, and --urgent.
class MessageOption
{
public:
    static void add(updraft::base::CommandLine* p);
    static bool read(const updraft::base::CommandLine& p, updraft::fleet::UserMessage* out, std::string* why);
};
