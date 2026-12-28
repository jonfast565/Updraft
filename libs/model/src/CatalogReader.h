// +--------------------------------------------------------------------------------------------------+
// | File:        CatalogReader.h                                                                     |
// | Description: Reads one document; the first thing that is wrong stops it and is what the caller   |
// |              hears.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/model/ApproverLabel.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Grant.h"

#include <algorithm>
#include <functional>
#include <set>

namespace updraft
{

// Reads one document; the first thing that is wrong stops it and is what the caller hears.
class CatalogReader
{
public:
    static bool isAlnum(char c) { return isDigit(c) || isLower(c) || (c >= 'A' && c <= 'Z'); }

    // A letter or digit, then those and `more`.
    static bool plain(std::string_view s, std::size_t max, std::string_view more)
    {
        auto matches = [more](char c)
        {
            return isAlnum(c) || more.find(c) != std::string_view::npos;
        };

        return !s.empty() && s.size() <= max && isAlnum(s[0]) && std::all_of(s.begin(), s.end(), std::move(matches));
    }

private:
    static constexpr std::int64_t kMaxNumber = std::int64_t(1) << 53;

    static bool isDigit(char c) { return c >= '0' && c <= '9'; }

    static bool isLower(char c) { return c >= 'a' && c <= 'z'; }

    static bool validRepo(std::string_view s)
    {
        const auto slash = s.find('/');

        return slash != std::string_view::npos && plain(s.substr(0, slash), 100, "._-") &&
               plain(s.substr(slash + 1), 100, "._-");
    }

    static bool validPage(std::string_view s)
    {
        const auto url = s.size() <= 500 ? base::Url::parse(s) : std::nullopt;

        return url && (url->scheme() == "https" || url->scheme() == "http") && !url->host().empty() &&
               url->userInfo().empty();
    }

    static bool validPlatform(std::string_view s) { return plain(s, 40, "-_.") && !isDigit(s[0]); }

public:
    std::string bad;

    bool no(std::string text)
    {
        if (bad.empty())
        {
            bad = std::move(text);
        }

        return false;
    }

    bool only(const base::Json& o, const std::string& what, std::initializer_list<std::string_view> names);

    bool number(const base::Json& v, const std::string& what, std::int64_t* out);

    bool time(const base::Json& v, const std::string& what, base::TimePoint* out);

    // An optional list of different words.
    bool list(const base::Json& o, const char* key, const std::string& what, std::size_t max,
              bool (*valid)(std::string_view), std::vector<std::string>* out);

    // An optional text of at most `max` UTF-16 units that shows all it holds.
    bool text(const base::Json& o, const char* key, const std::string& what, std::size_t max, bool lines,
              std::string* out);

    bool flag(const base::Json& o, const char* key, const std::string& what, bool* out);

    bool name(const base::Json& o, const std::string& what, std::string* out)
    {
        *out = o["name"].asString();

        return ApproverLabel::valid(*out) ||
               no(what + ": name must be one line of 1 to 60 characters, with no control or invisible ones");
    }

    bool grant(const base::Json& o, Grant* g);

    bool release(const base::Json& o, Grant* g);

    bool system(const base::Json& o, Grant* g);

    bool catalog(const base::Json& o, Catalog* c);

private:
    bool each(const base::Json& o, const char* key, std::size_t max,
              const std::function<bool(const base::Json&)>& read);

    bool category(const base::Json& o, Catalog* c);

    bool collection(const base::Json& o, Catalog* c);

    bool package(const base::Json& o, Catalog* c);

    // Only that there is one for this package: whose signature counts is another question, with an answer for each
    // machine.
    bool granted(const base::Json& o, Catalog::Package* p);

    template <class List>
    bool different(const List& all, const std::string& what)
    {
        std::set<std::string> ids;
        for (const auto& one : all)
        {
            if (!ids.insert(base::Text::lower(one.id)).second)
            {
                return no("there are two " + what + " " + one.id);
            }
        }

        return true;
    }

    bool hasAll(const Catalog::Collection& collection, const std::set<std::string>& packages);

    // What can only be said about all of it together.
    bool together(const Catalog& c);
};

} // namespace updraft
