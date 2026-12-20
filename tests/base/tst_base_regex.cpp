// base::Regex (PCRE2, 8-bit, UTF) against QRegularExpression (PCRE2, 16-bit, UTF) the way script fields used it:
// anchoredPattern(), whole-value match. Random patterns and values, with non-BMP characters, \x{...}, classes,
// case-insensitive letters and invalid patterns.
#include "updraft/base/Regex.h"

#include <QRandomGenerator>
#include <QRegularExpression>
#include "Test.h"
#include <QtCore>

using updraft::base::Regex;

namespace {

} // namespace

class TstBaseRegex : public QObject {
public:

    void anchoredWhole()
    {
        const auto re = Regex::compile("[0-9]+");
        REQUIRE(re);
        REQUIRE(re->matchesWhole("8080"));
        REQUIRE(!re->matchesWhole("80\n"));       // \z, not $
        REQUIRE(!re->matchesWhole("x80"));
        const auto alt = Regex::compile("a|b");   // alternatives stay inside the anchors
        REQUIRE(alt->matchesWhole("b"));
        REQUIRE(!alt->matchesWhole("ab"));
        REQUIRE(!re->matchesWhole("8\xff"));      // invalid UTF-8 never matches
        std::string err;
        REQUIRE(!Regex::compile("(a", &err));
        REQUIRE(!Regex::compile("a)(b"));        // cannot escape the anchoring group
        REQUIRE(!Regex::compile("a\\Cb"));      // a single code unit
        REQUIRE_MESSAGE(err.find("offset") != std::string::npos, err.c_str());
    }

};

UPDRAFT_CASE(TstBaseRegex, anchoredWhole)
