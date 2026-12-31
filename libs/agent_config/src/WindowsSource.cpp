#include "updraft/agent_config/WindowsSource.h"

#include <algorithm>
#include <cctype>
#include <cstddef>

namespace updraft::agent
{

bool WindowsSource::cmdSafe(std::string_view text)
{
    constexpr std::string_view banned = "\"'%^&|<>!` ";

    const auto matches = [&](char c)
    {
        return c > 0x20 && c < 0x7f && banned.find(c) == std::string_view::npos;
    };

    return !text.empty() && text.size() <= 128 && std::ranges::all_of(text, matches);
}

// \\host\name: a host name or IPv4 address, then one share name.
bool WindowsSource::validShare(std::string_view unc)
{
    if (!unc.starts_with("\\\\"))
    {
        return false;
    }

    unc.remove_prefix(2);

    const std::size_t slash = unc.find('\\');

    if (slash == std::string_view::npos || slash == 0)
    {
        return false;
    }

    const std::string_view host = unc.substr(0, slash);
    const std::string_view name = unc.substr(slash + 1);

    const auto hostChar = [](char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '.';
    };

    const auto nameChar = [](char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.' || c == '$';
    };

    return host.size() <= 253 && std::ranges::all_of(host, hostChar) && !name.empty() && name.size() <= 80 &&
           std::ranges::all_of(name, nameChar);
}

} // namespace updraft::agent
