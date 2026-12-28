// +--------------------------------------------------------------------------------------------------+
// | File:        AssocNames.h                                                                        |
// | Description: The names an association is filed under.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"
#include "updraft/uds/OpEnv.h"

#include <algorithm>
#include <cstring>

namespace updraft::uds
{

// The names an association is filed under.
class AssocNames
{
public:
    static std::string asciiLower(std::string s);

private:
    static bool asciiAlpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }

    static bool asciiAlnum(char c) { return asciiAlpha(c) || (c >= '0' && c <= '9'); }

    static bool allOf(const std::string& s, const char* extra)
    {
        const auto matches = [&](char c)
        {
            return asciiAlnum(c) || std::strchr(extra, c) != nullptr;
        };

        return std::all_of(s.begin(), s.end(), matches);
    }

public:
    // Letters and digits only (ProgIds, registry key names, desktop file ids).
    static std::string alnum(const std::string& s);

    // The product's name as used in ProgIds and registry paths: ASCII letters/digits, starting with a letter.
    static std::string appBase(const OpEnv& env);

    // "<Product>.<ext>": no spaces, starts with a letter, at most 39 characters (the Windows ProgId rules).
    static std::string defaultProgId(const OpEnv& env, const std::string& ext)
    {
        const std::string text = asciiLower(alnum(ext));

        return appBase(env).substr(0, 39 - 1 - text.size()) + "." + text;
    }

    // The name Windows lists the program under in Default Apps. It is both the RegisteredApplications value name and
    // the registeredAppUser / registeredAppMachine argument of the ms-settings link, so both come from here.
    static std::string registeredAppName(const OpEnv& env)
    {
        std::string product = env.prog.name.empty() ? env.prog.product : env.prog.name;

        std::erase(product, '\\');
        product = base::Text::trimmedUnicode(product);
        return product.empty() ? appBase(env) : product;
    }

    // \.[A-Za-z0-9_+-]{1,16}
    static bool validExt(const std::string& e)
    {
        return e.size() >= 2 && e.size() <= 17 && e[0] == '.' && allOf(e.substr(1), "_+-");
    }

    // [A-Za-z][A-Za-z0-9.]{0,38}
    static bool validProgId(const std::string& p)
    {
        return !p.empty() && p.size() <= 39 && asciiAlpha(p[0]) && allOf(p, ".");
    }

    // [a-z0-9.+-]+/[A-Za-z0-9.+_-]+
    static bool validMime(const std::string& m);

    // [A-Za-z0-9-]+(\.[A-Za-z0-9-]+)+
    static bool validBundleId(const std::string& id);
};

} // namespace updraft::uds
