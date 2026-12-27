// +--------------------------------------------------------------------------------------------------+
// | File:        Entry.h                                                                             |
// | Description: Reads proxy server addresses such as "server:80" and splits lists of them.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Proxy.h"

#include <cstdlib>
#include <vector>

namespace updraft::legacy
{

class Entry
{
public:
    // "server", "server:80" or "http://server:80"
    static std::optional<Proxy> read(std::string s);

    static std::vector<std::string> list(std::string_view all);

private:
    static bool number(const std::string& s, int* port);
};

} // namespace updraft::legacy
