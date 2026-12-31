#include "support/AnswerFile.h"
#include "support/Test.h"
#include "updraft/base/Json.h"
#include "updraft/uds/Lexer.h"
#include "updraft/uds/Token.h"

#include <cstdint>
#include <string>

namespace reference
{

// The Qt lexer the std one replaced, kept to compare against on random lines.

} // namespace reference

using updraft::base::Json;
using updraft::uds::Lexer;

class TstUdsLexer
{
public:
    // Words, comments and line ends of odd lines, each with its column, as answers/words.txt has them.
    void wordsOfALine()
    {
        static const char* const kLines[] =
        {
            "",
            " ",
            "a",
            "a b",
            "  File \"a b\" 'c d' `e f`",
            "a=\"b c\" d",
            "a\"b c\"",
            "\"a\"\"b\"c",
            "\"a",
            "'a\"b'",
            "x \"$\\\"q$\\\"\" y",
            "\"$\\'\"",
            "\"a$\\",
            "$A ${If}",
            "a ; b",
            "a;b",
            ";a",
            "a # b",
            "a#b",
            "a /* b */ c",
            "a/* b */",
            "/* a",
            "a */ b",
            "b */ c ; d",
            "\"; #\" x",
            "\"/* a */\"",
            "a \\",
            "a\\",
            "\"a \\",
            "a \\ ",
            "\\",
            "\u00e9 \U0001F600 x",
            "a\u00a0"
            "b\u3000c\u2028"
            "d",
            "a\tb\r",
            "\U0001F600\"a\"",
            "a\xff b",
            "= \"\" ''",
            "a==\"b\"",
            "http://x/y",
            "a /b",
            "/*/ a",
            "/**/a",
            "\"a\" ; \"b"
        };

        std::string text =
            "# line, its words with column (q: starts with a quote), without comments (and inside of one), goes on\n";

        for (const char* line : kLines)
        {
            std::string error;

            text += Json(line).dump() + "\t";

            for (const auto& word : Lexer::tokenize(line, &error))
            {
                text += std::to_string(word.col) + (word.startsQuoted ? "q" : ":") + Json(word.text).dump() + " ";
            }

            text += error + "\t";

            for (const bool inside : { false, true })
            {
                bool block = inside;

                text += Json(Lexer::stripComments(line, &block)).dump(); // first: it changes `block`
                text += block ? " open\t" : "\t";
            }

            text += Lexer::endsWithContinuation(line) ? "yes\n" : "no\n";
        }

        updraft::test::AnswerFile::compare(UDS_ANSWERS "/words.txt", text);
    }

    void whatIsASpace()
    {
        std::string spaces;

        for (char32_t c = 0; c < 0x10000; ++c)
        {
            if (Lexer::isSpace(char16_t(c)))
            {
                spaces += (spaces.empty() ? "" : " ") + std::to_string(std::uint32_t(c));
            }
        }

        UPDRAFT_COMPARE(spaces,
                        std::string("9 10 11 12 13 32 133 160 5760 8192 8193 8194 8195 8196 8197 8198 8199 8200 "
                                    "8201 8202 8232 8233 8239 8287 12288"));
    }
};

UPDRAFT_CASE(TstUdsLexer, wordsOfALine)
UPDRAFT_CASE(TstUdsLexer, whatIsASpace)
