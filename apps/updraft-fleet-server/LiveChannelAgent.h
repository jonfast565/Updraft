// +--------------------------------------------------------------------------------------------------+
// | File:        LiveChannelAgent.h                                                                  |
// | Description: Which machine and host groups an agent says it is when it connects to the live      |
// |              channel.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

struct LiveChannelAgent
{
    std::string machine; // "" when it is not a machine's id
    std::vector<std::string> groups;

    static LiveChannelAgent of(const updraft::base::Json& fields);
};
