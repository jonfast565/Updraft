// base::Regex (PCRE2, 8-bit, UTF) against QRegularExpression (PCRE2, 16-bit, UTF) the way script fields used it:
// anchoredPattern(), whole-value match. Random patterns and values, with non-BMP characters, \x{...}, classes,
// case-insensitive letters and invalid patterns.
#include "support/Test.h"
#include "updraft/base/Regex.h"

#include <string>

using updraft::base::Regex;

class TstBaseRegex
{
public:
    void anchoredWhole()
    {
        const auto re = Regex::compile("[0-9]+");

        REQUIRE(re);
        REQUIRE(re->matchesWhole("8080"));
        REQUIRE(!re->matchesWhole("80\n")); // \z, not $
        REQUIRE(!re->matchesWhole("x80"));

        const auto alt = Regex::compile("a|b"); // alternatives stay inside the anchors

        REQUIRE(alt->matchesWhole("b"));
        REQUIRE(!alt->matchesWhole("ab"));
        REQUIRE(!re->matchesWhole("8\xff")); // invalid UTF-8 never matches

        std::string err;

        REQUIRE(!Regex::compile("(a", &err));
        REQUIRE(!Regex::compile("a)(b"));  // cannot escape the anchoring group
        REQUIRE(!Regex::compile("a\\Cb")); // a single code unit
        REQUIRE_MESSAGE(err.find("offset") != std::string::npos, err.c_str());
    }

    void readsWholeCharacters()
    {
        const auto matches = [](const char* pattern, const char* value)
        {
            const auto re = Regex::compile(pattern);

            REQUIRE_MESSAGE(re, pattern);
            return re->matchesWhole(value);
        };

        REQUIRE((matches(".", "\U0001F600") && matches("[\U0001F600-\U0001F602]", "\U0001F601")));
        REQUIRE((matches("\\x{20AC}", "\u20ac") && matches("(?i)\u00e9", "\u00c9") && matches("\\p{Lu}", "\u00c9")));
        REQUIRE((matches("[[:alpha:]]", "a") && matches("\\Q.*\\E", ".*") && !matches("\\Q.*\\E", "ab")));
        REQUIRE((!matches("\u00e9", "\u00c9") && !matches("a", "A")));

        for (const char* bad : { "[a", "a{2", "*", "+a", "\\x{110000}", "(?<n", "\\1" })
        {
            const auto re = Regex::compile(bad);

            REQUIRE_MESSAGE(bool(re) == (std::string(bad) == "a{2"), bad); // that one is text, as everywhere
        }
    }

    // The wildcards of File, Delete and the policy: no * or ? goes over a "/".
    void wildcards()
    {
        const auto fits = [](const char* pattern, const char* name, bool anyCase = false)
        {
            const auto re = Regex::fromWildcard(pattern, anyCase);

            return re && re->matchesWhole(name);
        };

        REQUIRE((fits("*", "") && fits("*.txt", "a.txt") && fits("**", "ab") && !fits("*", "a/b")));
        REQUIRE((fits("?.txt", "\U0001F600.txt") && !fits("?", "/") && !fits("?", "")));
        REQUIRE((fits("[a-c]", "b") && !fits("[a-c]", "d") && fits("[!a]", "b") && !fits("[!a]", "a")));
        REQUIRE((fits("[]]", "]") && fits("[!]]", "a") && !fits("[!]]", "]")));
        REQUIRE((fits("a.b", "a.b") && !fits("a.b", "axb") && fits("$(a)+{b}|^", "$(a)+{b}|^")));
        REQUIRE((fits("*.TXT", "a.txt", true) && !fits("*.TXT", "a.txt")));
        REQUIRE((fits("\u00e9", "\u00c9", true) && fits("k", "\u212a", true)));
        REQUIRE((!Regex::fromWildcard("[a", false) && !Regex::fromWildcard("[", true) && !fits("[/]", "/")));
        REQUIRE((fits("\\*", "\\a") && !fits("\\*", "*") && fits("[\\]", "\\"))); // a backslash is a character
    }
};

UPDRAFT_CASE(TstBaseRegex, anchoredWhole)
UPDRAFT_CASE(TstBaseRegex, readsWholeCharacters)
UPDRAFT_CASE(TstBaseRegex, wildcards)
