#include "support/Test.h"
#include "updraft/base/Checked.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/RegistryKey.h"
#include "updraft/base/Text.h"

#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

using updraft::base::Text;

class TstBaseText
{
public:
    void plainNamesAndEscapes()
    {
        REQUIRE(Text::isPlainSmall("a-b_9", 5, "-_"));
        REQUIRE(!Text::isPlainSmall("A", 5, "-_"));
        REQUIRE(!Text::isPlainSmall("", 5, "-_"));
        REQUIRE(!Text::isPlainSmall("abcdef", 5, "-_"));
        REQUIRE(Text::isPlain("A.b", 5, "."));
        REQUIRE(!Text::isPlain("a b", 5, "."));
        REQUIRE(!Text::isPlain("\xc3\xa4", 5, "."));
        REQUIRE(!Text::isPlain(std::string_view("a\0", 2), 5, "."));
        UPDRAFT_COMPARE(Text::escaped("<a b=\"'&\">"), std::string("&lt;a b=&quot;&#39;&amp;&quot;&gt;"));
        UPDRAFT_COMPARE(Text::windowsArgument("%1"), std::string("%1"));
        UPDRAFT_COMPARE(Text::windowsArgument("%1", "%"), std::string("\"%1\""));
        UPDRAFT_COMPARE(Text::windowsArgument("a b\\"), std::string("\"a b\\\\\""));
    }

    void registryKeysAreWrittenOneWay()
    {
        using updraft::base::RegistryKey;

        UPDRAFT_COMPARE(RegistryKey::normal("hklm", "/Software/X/"), std::string("HKLM\\Software\\X"));
        UPDRAFT_COMPARE(RegistryKey::normal("HKCR", ""), std::string("HKCR"));
        REQUIRE(RegistryKey::normal("HKU", "x").empty());
        REQUIRE(RegistryKey::normal("HKCU", "a//b").empty());
        REQUIRE(RegistryKey::normal("HKCU", "a\nb").empty());
    }

    void splitAndReplace()
    {
        using T = updraft::base::Text;

        UPDRAFT_COMPARE(T::split("a..b", '.'), (std::vector<std::string>{ "a", "", "b" }));
        UPDRAFT_COMPARE(T::split("", '.'), (std::vector<std::string>{ "" }));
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

    void numbersAreReadWhole()
    {
        std::int64_t n = 0;

        for (const auto& [text, want] : std::map<std::string, std::int64_t>
        {
            { "0", 0 },
            { "-5", -5 },
            { "+7", 7 },
            { " 12\t", 12 },
            { "007", 7 },
            { "9223372036854775807", std::numeric_limits<std::int64_t>::max() },
            { "-9223372036854775808", std::numeric_limits<std::int64_t>::min() }
        })
        {
            REQUIRE_MESSAGE(Text::toInt64(text, &n), text);
            UPDRAFT_COMPARE(n, want);
        }

        for (const char* bad :
             {
                 "", " ", "+", "-", "+-1", "-+1", "++1", "- 1", "1 2", "1.0", "1e3", "0x1", "9223372036854775808", "12x",
                 "\u00a0"
                 "3"
             })
        {
            REQUIRE_MESSAGE(!Text::toInt64(bad, &n), bad);
        }

        REQUIRE((Text::toInt64("755", &n, 8) && n == 0755));
        REQUIRE((Text::toInt64(" +17 ", &n, 8) && n == 15));
        REQUIRE((!Text::toInt64("8", &n, 8) && !Text::toInt64("0o7", &n, 8)));
    }

    void unsignedNumbersAreReadWhole()
    {
        std::uint64_t n = 0;

        REQUIRE((Text::toUInt64("18446744073709551615", &n) && n == std::numeric_limits<std::uint64_t>::max()));
        REQUIRE((Text::toUInt64(" +9\t", &n) && n == 9));

        for (const char* bad : { "", "+", "-1", "+-1", "++1", "18446744073709551616", "x" })
        {
            REQUIRE_MESSAGE(!Text::toUInt64(bad, &n), bad);
        }
    }

    void sumsThatDoNotFitAreNoticed()
    {
        using updraft::base::Checked;
        constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
        constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
        std::int64_t n = 0;

        REQUIRE((Checked::add(kMax - 1, 1, &n) && n == kMax));
        REQUIRE((!Checked::add(kMax, 1, &n) && !Checked::add(kMin, -1, &n)));
        REQUIRE((Checked::sub(kMin + 1, 1, &n) && n == kMin));
        REQUIRE((!Checked::sub(kMin, 1, &n) && !Checked::sub(0, kMin, &n)));
        REQUIRE((Checked::mul(3037000499LL, 3037000499LL, &n) && n == 9223372030926249001LL));
        REQUIRE((!Checked::mul(3037000500LL, 3037000500LL, &n) && !Checked::mul(kMin, -1, &n)));
        REQUIRE((Checked::mul(4611686018427387904LL, -2, &n) && n == kMin));
    }

    // One argument at a time, the lowest number in the text first; %L1 is %1.
    void placeholdersAreFilledLowestFirst()
    {
        UPDRAFT_COMPARE(Text::qtArg("%1 of %2", "a"), std::string("a of %2"));
        UPDRAFT_COMPARE(Text::qtArg("%2 of %3, %2", "b"), std::string("b of %3, b"));
        UPDRAFT_COMPARE(Text::qtArg("%L1-%1", "x"), std::string("x-x"));
        UPDRAFT_COMPARE(Text::qtArg("%10 %1", "x"), std::string("%10 x"));
        UPDRAFT_COMPARE(Text::qtArg("%100", "x"), std::string("x0")); // two digits at the most
        UPDRAFT_COMPARE(Text::qtArg("%0 %1", "x"), std::string("x %1"));
        UPDRAFT_COMPARE(Text::qtArg("100% %1", "%1"), std::string("100% %1"));
        UPDRAFT_COMPARE(Text::qtArg("%% %L %", "x"), std::string("%% %L %"));
        UPDRAFT_COMPARE(Text::qtArg("no escape", "a"), std::string("no escape"));
    }

    void brokenUtf8IsReplaced()
    {
        const std::string mark = "\xEF\xBF\xBD";

        UPDRAFT_COMPARE(Text::sanitizeUtf8("a\u00e9\u20ac\U0001F600"), std::string("a\u00e9\u20ac\U0001F600"));

        for (const auto& [text, marks] : std::map<std::string, int>
        {
            { "\xC3", 1 },
            { "\xA9", 1 },
            { "\xFF\xFE", 2 },
            { "\xE2\x82", 2 },
            { "\xF0\x9F", 2 },
            { "\xED\xA0\x80", 3 },
            { "\xF4\x90\x80\x80", 4 },
            { "\xC0\xAF", 2 },
            { "\xF8\x88\x80\x80\x80", 5 }
        })
        {
            std::string want = "x";

            for (int i = 0; i < marks; ++i)
            {
                want += mark;
            }

            UPDRAFT_COMPARE(Text::sanitizeUtf8("x" + text + "y"), want + "y");
        }

        UPDRAFT_COMPARE(Text::readUtf8("\xEF\xBB\xBF"
                                       "x\xC3"),
                        "x" + mark); // one byte order mark goes, not two
        UPDRAFT_COMPARE(Text::readUtf8("\xEF\xBB\xBF\xEF\xBB\xBF"
                                       "x"),
                        std::string("\xEF\xBB\xBF"
                                    "x"));
    }

    void utf16AndBack()
    {
        UPDRAFT_COMPARE(Text::toUtf16("a\U0001F600"), std::u16string(u"a\xD83D\xDE00"));
        UPDRAFT_COMPARE(Text::utf16Length("\u00dcber \U0001F600"), std::size_t(7));
        UPDRAFT_COMPARE(Text::fromUtf16(Text::toUtf16("\u00dcber \U0001F600")), std::string("\u00dcber \U0001F600"));
        UPDRAFT_COMPARE(Text::toUtf16("a\xC3("), std::u16string(u"a\xFFFD("));
        UPDRAFT_COMPARE(Text::fromUtf16(u"a\xD800"
                                        u"b"),
                        std::string("a\xEF\xBF\xBD"
                                    "b"));
    }

    void composedAndDecomposedLetters()
    {
        UPDRAFT_COMPARE(Text::nfc("e\u0301"), std::string("\u00e9"));
        UPDRAFT_COMPARE(Text::nfd("\u00e9"), std::string("e\u0301"));
        UPDRAFT_COMPARE(Text::nfc("\u212b"), std::string("\u00c5")); // the sign for Angstrom is the letter
        UPDRAFT_COMPARE(Text::nfc("\uf900"), std::string("\u8c48"));
        UPDRAFT_COMPARE(Text::nfc("\u1100\u1161\u11a8"), std::string("\uac01")); // Hangul is worked out, not looked up
        UPDRAFT_COMPARE(Text::nfd("\uac01"), std::string("\u1100\u1161\u11a8"));
        UPDRAFT_COMPARE(Text::nfc("\u1e9b\u0323"), std::string("\u1e9b\u0323"));
        UPDRAFT_COMPARE(Text::nfd("\u1e9b\u0323"), std::string("\u017f\u0323\u0307")); // marks are put in order
        UPDRAFT_COMPARE(Text::nfc("\U0001d15e"), std::string("\U0001d157\U0001d165")); // stays apart
    }

    void capitalLettersBeyondAscii()
    {
        UPDRAFT_COMPARE(Text::lowerUnicode("HKLM\\Software\\\u00c4\u00d6\u00dc"),
                        std::string("hklm\\software\\\u00e4\u00f6\u00fc"));
        UPDRAFT_COMPARE(Text::lowerUnicode("\u0130STANBUL"), std::string("i\u0307stanbul"));
        UPDRAFT_COMPARE(Text::lowerUnicode("\u03a3\u0391\u03a3"), std::string("\u03c3\u03b1\u03c3"));
        UPDRAFT_COMPARE(Text::upperUnicode("stra\u00dfe"), std::string("STRASSE"));
        UPDRAFT_COMPARE(Text::upperUnicode("\ufb01le \u0131"), std::string("FILE I"));
        UPDRAFT_COMPARE(Text::upperUnicode("\u0149"), std::string("\u02bcN"));
        REQUIRE(Text::equalsIgnoreCase("\u03c3", "\u03c2")); // both ways to write a small sigma
        REQUIRE(Text::equalsIgnoreCase("K", "\u212a"));      // the sign for Kelvin
        REQUIRE(Text::equalsIgnoreCase("s", "\u017f"));
        REQUIRE(Text::equalsIgnoreCase("\u0390", "\u1fd3"));
        REQUIRE(Text::equalsIgnoreCase("\u03b0", "\u1fe3"));
        REQUIRE(Text::equalsIgnoreCase("\ufb05", "\ufb06"));
        REQUIRE(Text::equalsIgnoreCase("\U00010400", "\U00010428"));
        REQUIRE(!Text::equalsIgnoreCase("\u0277", "\ua7dd")); // a capital newer than the tables: still two letters
        REQUIRE((!Text::equalsIgnoreCase("i", "\u0130") && !Text::equalsIgnoreCase("i", "\u0131")));
        REQUIRE((!Text::equalsIgnoreCase("ss", "\u00df") && !Text::equalsIgnoreCase("a", "ab")));
    }

    // The alphabets that are complete, as a fingerprint. Names in the registry and in scripts are compared with these
    // tables. Letters that newer versions of Unicode add or pair (U+019B, U+0264) are left out: each system has its
    // own.
    void theTablesOfLettersAreUnchanged()
    {
        std::string lower;
        std::string upper;
        std::string composed;
        std::string decomposed;

        for (const auto& [first, last] : std::vector<std::pair<char32_t, char32_t>>
        {
            { 0x1, 0x19A },
            { 0x19C, 0x263 },
            { 0x265, 0x58F },
            { 0x10A0, 0x10FF },
            { 0x1E00, 0x21FF },
            { 0xAC00, 0xD7A3 },
            { 0xF900, 0xFB4F },
            { 0xFF00, 0xFFEF },
            { 0x10400, 0x1044F }
        })
        {
            for (char32_t c = first; c <= last; ++c)
            {
                const std::string one = character(c);

                lower += Text::lowerUnicode(one) + '\n';
                upper += Text::upperUnicode(one) + '\n';
                composed += Text::nfc(one) + '\n';
                decomposed += Text::nfd(one) + '\n';
            }
        }

        UPDRAFT_COMPARE(updraft::base::Crypto::sha256Hex(lower),
                        std::string("2860fc612dc8348e8aeec1b2014e7426a6fb89b60253bc1b111184e66c2e910e"));
        UPDRAFT_COMPARE(updraft::base::Crypto::sha256Hex(upper),
                        std::string("6db3c38b47474e650dd95a98c2eed9c166bb428cb729df3ab564cf3ff7df5b91"));
        UPDRAFT_COMPARE(updraft::base::Crypto::sha256Hex(composed),
                        std::string("cced88ee6cac05a6ae6f843fc9190b7920f67973ddff4db9ec97b796271e6a7e"));
        UPDRAFT_COMPARE(updraft::base::Crypto::sha256Hex(decomposed),
                        std::string("8e595bc6681a36e5c87e2b4613a6461a313285d78f561bfe669d3b35822f06bc"));
    }

private:
    static std::string character(char32_t c)
    {
        std::u16string units;

        if (c >= 0x10000)
        {
            units += char16_t(0xD800 + ((c - 0x10000) >> 10));
            units += char16_t(0xDC00 + ((c - 0x10000) & 0x3FF));
        }
        else
        {
            units += char16_t(c);
        }

        return Text::fromUtf16(units);
    }
};

UPDRAFT_CASE(TstBaseText, plainNamesAndEscapes)
UPDRAFT_CASE(TstBaseText, registryKeysAreWrittenOneWay)
UPDRAFT_CASE(TstBaseText, splitAndReplace)
UPDRAFT_CASE(TstBaseText, shellQuote)
UPDRAFT_CASE(TstBaseText, bytesIec)
UPDRAFT_CASE(TstBaseText, bytesSi)
UPDRAFT_CASE(TstBaseText, numbersAreReadWhole)
UPDRAFT_CASE(TstBaseText, unsignedNumbersAreReadWhole)
UPDRAFT_CASE(TstBaseText, sumsThatDoNotFitAreNoticed)
UPDRAFT_CASE(TstBaseText, placeholdersAreFilledLowestFirst)
UPDRAFT_CASE(TstBaseText, brokenUtf8IsReplaced)
UPDRAFT_CASE(TstBaseText, utf16AndBack)
UPDRAFT_CASE(TstBaseText, composedAndDecomposedLetters)
UPDRAFT_CASE(TstBaseText, capitalLettersBeyondAscii)
UPDRAFT_CASE(TstBaseText, theTablesOfLettersAreUnchanged)
