// +--------------------------------------------------------------------------------------------------+
// | File:        Check.h                                                                             |
// | Description: The checks a manifest's strings and numbers must pass.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft
{

// The checks a manifest's strings and numbers must pass.
class Check
{
public:
    static bool fail(std::string* error, std::string msg)
    {
        if (error)
        {
            *error = std::move(msg);
        }

        return false;
    }

    static bool sha256Hex(std::string_view s)
    {
        const auto matches = [](char c)
        {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        };

        return s.size() == 64 && std::all_of(s.begin(), s.end(), matches);
    }

    static bool safeAssetName(std::string_view s)
    {
        return !s.empty() && s.find('/') == std::string_view::npos && s.find('\\') == std::string_view::npos &&
               s != "." && s != "..";
    }

    // https, a host, no credentials or fragment: a pinned download is fetched without sending anything but a plain GET.
    static bool pinnedUrl(std::string_view s);

    // Only {file} and {root} may appear in braces.
    static bool placeholdersKnown(std::string_view arg);

    static bool hasNul(std::string_view s) { return s.find('\0') != std::string_view::npos; }

    static std::size_t len(std::string_view s) { return base::Text::utf16Length(s); }

    // A path given by the publisher: not empty, bounded, no "..", no NUL.
    static bool plainPath(std::string_view s)
    {
        return !s.empty() && len(s) <= 260 && !base::Text::contains(s, "..") && !hasNul(s);
    }

    static bool readCodes(const base::Json& o, std::string_view key, std::vector<int>* out);

    static bool readArgs(const base::Json& v, std::vector<std::string>* out);

    static base::Json strings(const std::vector<std::string>& l);
};

} // namespace updraft
