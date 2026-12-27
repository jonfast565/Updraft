// +--------------------------------------------------------------------------------------------------+
// | File:        NetNames.h                                                                          |
// | Description: What a machine is called on a network, checked the same way wherever it is read.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <algorithm>
#include <cstddef>
#include <string_view>

namespace updraft::base
{

// What a machine is called on a network, checked the same way wherever it is read. Header only: the clients for old
// systems use it too.
class NetNames
{
public:
    static bool mac(std::string_view text) // lower-case aa:bb:cc:dd:ee:ff
    {
        if (text.size() != 17)
        {
            return false;
        }

        for (std::size_t i = 0; i < text.size(); ++i)
        {
            if (i % 3 == 2 ? text[i] != ':' : !hex(text[i]))
            {
                return false;
            }
        }

        return true;
    }

    static bool host(std::string_view name) // one lower-case DNS label
    {
        const auto ok = [](char c)
        {
            return (c >= 'a' && c <= 'z') || digit(c) || c == '-';
        };

        return !name.empty() && name.size() <= 63 && name.front() != '-' && name.back() != '-' &&
               std::all_of(name.begin(), name.end(), ok);
    }

    static bool sha256(std::string_view text)
    {
        return text.size() == 64 && std::all_of(text.begin(), text.end(), hex);
    }

private:
    static bool digit(char c) { return c >= '0' && c <= '9'; }

    static bool hex(char c) { return digit(c) || (c >= 'a' && c <= 'f'); }
};

} // namespace updraft::base
