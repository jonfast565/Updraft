// +--------------------------------------------------------------------------------------------------+
// | File:        CommandJson.h                                                                       |
// | Description: Turns scripts and lists of strings into the JSON of a command.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Script.h"

#include <cctype>

namespace updraft::fleet
{

class CommandJson
{
public:
    static base::Json stringArray(const std::vector<std::string>& items);

    static base::Json scriptJson(const Script& s);
};

} // namespace updraft::fleet
