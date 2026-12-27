// +--------------------------------------------------------------------------------------------------+
// | File:        TrustFileReader.h                                                                   |
// | Description: Reads one JSON document; the first thing that is wrong stops it and is what the     |
// |              caller hears.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Account.h"
#include "updraft/model/TrustFile.h"

#include <algorithm>
#include <set>

namespace updraft
{

// Reads one JSON document; the first thing that is wrong stops it and is what the caller hears.
class TrustFileReader
{
public:
    template <class List>
    static bool has(const List& list, std::string_view item)
    {
        return std::find(std::begin(list), std::end(list), item) != std::end(list);
    }

    static bool isLower(char c) { return c >= 'a' && c <= 'z'; }

    static bool isDigit(char c) { return c >= '0' && c <= '9'; }

    static bool isWord(std::string_view s)
    {
        const auto matches = [](char c)
        {
            return isLower(c) || isDigit(c) || c == '-';
        };

        return !s.empty() && isLower(s[0]) && std::all_of(s.begin(), s.end(), matches);
    }

private:
    static bool isHex(std::string_view s)
    {
        const auto matches = [](char c)
        {
            return isDigit(c) || (c >= 'a' && c <= 'f');
        };

        return !s.empty() && s.size() <= 64 && std::all_of(s.begin(), s.end(), matches);
    }

public:
    std::string bad;

    bool file(const base::Json& o, TrustFile* f);

private:
    bool no(std::string text)
    {
        if (bad.empty())
        {
            bad = std::move(text);
        }

        return false;
    }

    bool only(const base::Json& o, const std::string& what, std::initializer_list<std::string_view> names);

    bool time(const base::Json& v, const std::string& what, base::TimePoint* out);

    // An optional list of different words.
    bool words(const base::Json& o, const std::string& name, std::size_t max, bool (*valid)(std::string_view),
               std::vector<std::string>* out);

    bool kept(const base::Json& o, TrustFile* f);

    bool account(const base::Json& o, Account* a);

    bool scope(const base::Json& v, Account* a);

    bool certificates(const base::Json& v, Account* a);
};

} // namespace updraft
