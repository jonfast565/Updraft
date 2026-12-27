// +--------------------------------------------------------------------------------------------------+
// | File:        FetchReader.h                                                                       |
// | Description: The "fetch" object of a fetch command: name, url, sha256 and size, all required and |
// |              all checked.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Command.h"

#include <cctype>

namespace updraft::fleet
{

// The "fetch" object of a fetch command: name, url, sha256 and size, all required and all checked.
class FetchReader
{
public:
    static bool read(const base::Json& o, Command* c, std::string* why);
};

} // namespace updraft::fleet
