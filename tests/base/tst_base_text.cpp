#include "updraft/base/Checked.h"
#include "updraft/base/Text.h"

#include <QRandomGenerator>
#include <QRegularExpression>
#include <QtNumeric>
#include <limits>

#include "Test.h"
#include <QtCore>

using updraft::base::Text;

class TstBaseText : public QObject {
public:










    void splitAndReplace()
    {
        using T = updraft::base::Text;
        UPDRAFT_COMPARE(T::split("a..b", '.'), (std::vector<std::string>{"a", "", "b"}));
        UPDRAFT_COMPARE(T::split("", '.'), (std::vector<std::string>{""}));
        UPDRAFT_COMPARE(T::replaceAll("x%1y%1", "%1", "<n>"), std::string("x<n>y<n>"));
    }

    void shellQuote()
    {
        UPDRAFT_COMPARE(Text::shellQuote("plain"), std::string("'plain'"));
        UPDRAFT_COMPARE(Text::shellQuote("it's"), std::string("'it'\\''s'"));
        UPDRAFT_COMPARE(Text::shellQuote(""), std::string("''"));
    }
    void bytesIec()
    {
        UPDRAFT_COMPARE(Text::bytesIec(0), std::string("0 B"));
        UPDRAFT_COMPARE(Text::bytesIec(1536), std::string("1.50 KiB"));
        UPDRAFT_COMPARE(Text::bytesIec(5.0 * 1024 * 1024), std::string("5.00 MiB"));
        UPDRAFT_COMPARE(Text::bytesIec(250.0 * 1024 * 1024 * 1024), std::string("250.0 GiB"));
    }
    void bytesSi()
    {
        UPDRAFT_COMPARE(Text::bytesSi(4000), std::string("4 KB"));
        UPDRAFT_COMPARE(Text::bytesSi(48'000'000), std::string("48 MB"));
        UPDRAFT_COMPARE(Text::bytesSi(2'500'000'000), std::string("2.5 GB"));
    }
};

UPDRAFT_CASE(TstBaseText, splitAndReplace)
UPDRAFT_CASE(TstBaseText, shellQuote)
UPDRAFT_CASE(TstBaseText, bytesIec)
UPDRAFT_CASE(TstBaseText, bytesSi)
