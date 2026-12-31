// +--------------------------------------------------------------------------------------------------+
// | File:        Text.h                                                                              |
// | Description: UTF-8 text helpers shared by every layer.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::base
{

// UTF-8 text helpers shared by every layer. Std-only.
class UPDRAFT_BASE_EXPORT Text
{
public:
    // `s` as one POSIX shell word: single-quoted, embedded quotes escaped.
    static std::string shellQuote(std::string_view s);
    // Length in UTF-16 code units, the unit length limits in signed documents have always been counted in.
    static std::size_t utf16Length(std::string_view utf8);
    // The first / last `n` UTF-16 units of valid UTF-8 (Qt's left / right), never splitting a character.
    static std::string leftUtf16(std::string_view utf8, std::size_t n);
    static std::string rightUtf16(std::string_view utf8, std::size_t n);
    static std::string lower(std::string_view ascii); // ASCII letters only
    // Unicode lower case, the full mapping Qt gave (invalid UTF-8 becomes U+FFFD first).
    static std::string lowerUnicode(std::string_view utf8);
    // Unicode upper case, the full mapping Qt gave ("stra\u00dfe" is "STRASSE").
    static std::string upperUnicode(std::string_view utf8);
    // Valid UTF-8: each byte that does not start a valid sequence becomes U+FFFD, as Qt's UTF-8 decoder read it.
    static std::string sanitizeUtf8(std::string_view s);
    // Bytes as Qt's fromUtf8 read them: sanitized, and one leading byte order mark dropped.
    static std::string readUtf8(std::string_view s);
    // Unicode normalization forms C and D (canonical composition / decomposition) of UTF-8 text; invalid UTF-8 is
    // sanitized first.
    static std::string nfc(std::string_view utf8);
    static std::string nfd(std::string_view utf8);
    // The n ASCII digits at s[at..at+n) as a number; false if any is missing or not a digit.
    static bool fixedDigits(std::string_view s, std::size_t at, std::size_t n, int* out);
    // A decimal integer as Qt's string-to-number read it: surrounding ASCII white space, one optional sign,
    // digits only, in range; false otherwise.
    static bool toInt64(std::string_view s, std::int64_t* out, int base = 10);
    // An unsigned decimal as Qt's toULongLong read it: surrounding ASCII white space, an optional '+', digits only.
    static bool toUInt64(std::string_view s, std::uint64_t* out);
    // Qt's chained arg(a), which rescans text already filled in: every lowest-numbered %N (N of one or two digits,
    // "%L" allowed) is replaced, wherever it came from; unchanged when there is none.
    static std::string qtArg(std::string_view s, std::string_view a);
    static std::string trimmed(std::string_view s); // without leading and trailing ASCII whitespace
    // Without leading and trailing Unicode White_Space (U+00A0, U+3000, ...).
    static std::string trimmedUnicode(std::string_view utf8);
    // The words of a command line: "quotes" keep spaces, three quotes are a quotation mark, "" is an empty word.
    static std::vector<std::string> splitCommand(std::string_view command);
    static bool isUnicodeSpace(char32_t c);
    // Equal ignoring case as Qt::CaseInsensitive compares: each code point by its simple case folding.
    static bool equalsIgnoreCase(std::string_view a, std::string_view b);

    static bool contains(std::string_view s, std::string_view part) { return s.find(part) != std::string_view::npos; }

    // Whether it is 1 to `most` characters: ASCII letters (small ones only), digits and `marks`.
    static bool isPlain(std::string_view s, std::size_t most, std::string_view marks);
    static bool isPlainSmall(std::string_view s, std::size_t most, std::string_view marks);
    // For between tags and in attributes of HTML and XML.
    static std::string escaped(std::string_view s);
    // One argument of a Windows command line, quoted where it has to be, or where one of `also` is in it.
    static std::string windowsArgument(std::string_view s, std::string_view also = {});
    static std::string join(const std::vector<std::string>& parts, std::string_view sep);
    static std::vector<std::string> split(std::string_view s, char sep); // keeps empty parts
    static std::vector<std::string> words(std::string_view s);           // what stands between spaces and tabs
    // The number between `before` and `after` in `s`; nothing when either isn't there, or it is negative.
    static std::optional<std::int64_t> numberBetween(std::string_view s, std::string_view before,
                                                     std::string_view after);
    static std::string replaceAll(std::string_view s, std::string_view from, std::string_view to);
    // UTF-8 <-> UTF-16. Invalid UTF-8 becomes U+FFFD per bad byte; unpaired surrogates become U+FFFD.
    static std::u16string toUtf16(std::string_view utf8);
    static std::string fromUtf16(std::u16string_view utf16);
#ifdef _WIN32
    // A wide string from a Windows call (UTF-16 there) as UTF-8 text, nothing else changed: not Fs::utf8, which gives
    // a path's forward slashes
    static std::string fromWide(const wchar_t* w);
#endif

    // Binary units (B, KiB, ... TiB): "0 B", "1.50 KiB", "250.0 GiB" (two decimals below 10, else one).
    static std::string bytesIec(double bytes);

    // Decimal units, whole numbers (KB, MB) with one decimal from GB up: what installers print for disk space.
    static std::string bytesSi(std::int64_t bytes);

private:
    static std::string formatted(const char* fmt, double v, const char* unit);
    static char32_t decodeUtf8(std::string_view s, std::size_t& i);
    static void appendUtf8(std::string& out, char32_t cp);
};

} // namespace updraft::base
