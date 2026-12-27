#include "FleetFields.h"

#include "updraft/base/Text.h"
#include "updraft/base/Time.h"

#include <algorithm>
#include <cctype>

using updraft::base::Text;

bool FleetFields::plainText(const std::string& s, std::size_t max)
{
    return Text::utf16Length(s) <= max && s.find_first_of("\r\n") == std::string::npos;
}

std::string FleetFields::left(const std::string& s, std::size_t units)
{
    if (Text::utf16Length(s) <= units)
    {
        return s;
    }

    return Text::fromUtf16(Text::toUtf16(s).substr(0, units));
}

bool FleetFields::machineId(const std::string& s)
{
    const auto hex = [](char c)
    {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    };

    return s.size() >= 8 && s.size() <= 64 && std::all_of(s.begin(), s.end(), hex);
}

bool FleetFields::name(const std::string& s, std::size_t max)
{
    const auto ok = [](char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-';
    };

    return !s.empty() && s.size() <= max && std::all_of(s.begin(), s.end(), ok);
}

bool FleetFields::isoTime(const std::string& s)
{
    using updraft::base::Time;
    return Time::parseIso(s) || (s.size() == 19 && Time::parseIso(s + 'Z'));
}
