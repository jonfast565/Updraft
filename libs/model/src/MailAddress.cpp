#include "updraft/model/MailAddress.h"

#include <algorithm>

namespace updraft
{

namespace
{

bool letter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

}

bool MailAddress::valid(std::string_view a)
{
    const auto at = a.find('@');

    if (a.size() > 254 || at == std::string_view::npos || at == 0 || at > 64 || at + 1 >= a.size())
    {
        return false;
    }

    const std::string_view name = a.substr(0, at), host = a.substr(at + 1);
    const bool named =
        std::all_of(name.begin(), name.end(),
                    [](char c)
                    {
                        return letter(c) || std::string_view("!#$%&'*+-/=?^_`{|}~.").find(c) != std::string_view::npos;
                    });
    const bool hosted = std::all_of(host.begin(), host.end(),
                                    [](char c)
                                    {
                                        return letter(c) || c == '-' || c == '.';
                                    });
    const auto ends = [](std::string_view s, char c)
    {
        return s.front() == c || s.back() == c;
    };

    return named && hosted && !ends(name, '.') && !ends(host, '.') && !ends(host, '-') &&
           host.find("..") == std::string_view::npos;
}

bool MailAddress::thisComputer(std::string_view host)
{
    return host == "localhost" || host == "127.0.0.1" || host == "::1";
}

std::string MailAddress::hostProblem(std::string_view host)
{
    if (std::count(host.begin(), host.end(), ':') == 1)
    {
        return "The port has a field of its own";
    }

    const bool plain = !host.empty() && host.size() <= 253 && host.front() != '-' &&
                       std::all_of(host.begin(), host.end(),
                                   [](char c)
                                   {
                                       return letter(c) || c == '.' || c == '-' || c == ':';
                                   });
    return plain ? std::string() : "Enter a name like smtp.example.com";
}

} // namespace updraft
