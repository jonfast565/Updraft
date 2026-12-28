#include "BootRules.h"

#include <algorithm>

namespace updraft::settings
{

std::string BootRules::plain(const std::string& t)
{
    const auto matches = [](char c)
    {
        return c > 0x20 && c < 0x7f && std::string_view("\"'%^&|<>!`").find(c) == std::string_view::npos;
    };

    const bool good = t.size() <= 128 && std::all_of(t.begin(), t.end(), matches);

    return good ? "" : "Without spaces, quotes and % ^ & | < > !";
}

} // namespace updraft::settings
