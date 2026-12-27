// +--------------------------------------------------------------------------------------------------+
// | File:        Lexer.h                                                                             |
// | Description: Line-level lexing of UDS script text (UTF-8 in and out; positions in UTF-16 units). |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/Token.h"
#include "updraft/uds_lang/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds
{

// Line-level lexing of UDS script text (UTF-8 in and out; positions in UTF-16 units).
class UPDRAFT_UDS_LANG_EXPORT Lexer
{
public:
    // Splits one logical line (comments already removed) into words. A quote character opens a quoted segment at the
    // start of a word or right after '='; quoted segments may be concatenated with adjacent text. Inside quotes `$\"`
    // does not terminate the string. Sets *error on an unterminated quote.
    static std::vector<Token> tokenize(std::string_view line, std::string* error = nullptr);
    // Removes ; # and /* */ comments (outside quotes, comment markers only at word start) from one physical line.
    // `inBlock` carries /* */ state across lines.
    static std::string stripComments(std::string_view line, bool* inBlock);
    // True when the (comment-stripped) line ends with a continuation backslash outside quotes.
    static bool endsWithContinuation(std::string_view line);

    // The same on UTF-16 text, for the preprocessor, which works in UTF-16 so columns and limits stay in those units.
    struct Token16
    {
        std::u16string text;
        bool startsQuoted = false;
        int col = 1;
    };

    static std::vector<Token16> tokenize16(std::u16string_view line, std::string* error = nullptr);
    static std::u16string stripComments16(std::u16string_view line, bool* inBlock);
    static bool endsWithContinuation16(std::u16string_view line);
    // QChar::isSpace on one UTF-16 unit (Unicode White_Space; surrogates never are).
    static bool isSpace(char16_t c);
    static std::u16string_view trimmed(std::u16string_view s);

private:
    // Reads on from `at`. False: a quote in it is not closed.
    static bool readWord(std::u16string_view line, std::size_t* at, Token16* token);
    static bool readQuoted(std::u16string_view line, std::size_t* at, std::u16string* text); // `at`: the opening quote
    // `$\x` at `at`, inside of quotes: x does not close them.
    static bool isEscape(std::u16string_view line, std::size_t at);
    static bool isQuote(char16_t c);
};

} // namespace updraft::uds
