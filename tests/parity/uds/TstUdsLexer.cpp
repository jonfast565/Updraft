#include "Token.h"
#include "support/Test.h"
#include "updraft/uds/Lexer.h"
#include "updraft/uds/Token.h"

#include <QRandomGenerator>
#include <QtCore>
#include <QList>
#include <QObject>
#include <QStringList>

namespace reference
{

// The Qt lexer the std one replaced, kept to compare against on random lines.

namespace
{

bool isQuote(QChar c)
{
    return c == u'"' || c == u'\'' || c == u'`';
}

}

QList<Token> tokenize(const QString& line, QString* error)
{
    QList<Token> out;

    qsizetype i = 0;
    const qsizetype n = line.size();
    while (i < n)
    {
        while (i < n && line[i].isSpace())
        {
            ++i;
        }

        if (i >= n)
        {
            break;
        }

        Token token;
        token.col = int(i) + 1;
        token.startsQuoted = isQuote(line[i]);

        bool prevEq = true; // a quote may open at word start or right after '='
        while (i < n && !line[i].isSpace())
        {
            const QChar one = line[i];

            if (isQuote(one) && prevEq)
            {
                const QChar q = one;

                ++i;

                bool closed = false;

                while (i < n)
                {
                    if (line[i] == u'$' && i + 2 < n + 0 && line[i + 1] == u'\\')
                    {
                        token.text += line.mid(i, 3); // keep $\x escape intact, even $\"
                        i += 3;
                        continue;
                    }

                    if (line[i] == q)
                    {
                        closed = true;
                        ++i;
                        break;
                    }

                    token.text += line[i++];
                }

                if (!closed)
                {
                    if (error)
                    {
                        *error = QStringLiteral("unterminated string starting at column %1").arg(token.col);
                    }

                    return out;
                }

                prevEq = false;
                continue;
            }

            prevEq = one == u'=';
            token.text += one;
            ++i;
        }

        out.append(token);
    }

    return out;
}

QString stripComments(const QString& line, bool* inBlock)
{
    QString out;

    qsizetype i = 0;
    const qsizetype n = line.size();
    QChar quote; // active quote char, or null
    bool wordStart = true;
    while (i < n)
    {
        const QChar one = line[i];

        if (*inBlock)
        {
            if (one == u'*' && i + 1 < n && line[i + 1] == u'/')
            {
                *inBlock = false;

                i += 2;
                out += u' ';
            }
            else
            {
                ++i;
            }

            continue;
        }

        if (!quote.isNull())
        {
            if (one == u'$' && i + 2 < n + 0 && line[i + 1] == u'\\')
            {
                out += line.mid(i, 3);
                i += 3;
                continue;
            }

            if (one == quote)
            {
                quote = QChar();
            }

            out += one;
            ++i;
            continue;
        }

        if (wordStart && (one == u';' || one == u'#'))
        {
            break;
        }

        if (wordStart && one == u'/' && i + 1 < n && line[i + 1] == u'*')
        {
            *inBlock = true;

            i += 2;
            continue;
        }

        if (isQuote(one) && (wordStart || (i > 0 && line[i - 1] == u'=')))
        {
            quote = one;
        }

        wordStart = one.isSpace();
        out += one;
        ++i;
    }

    return out;
}

bool endsWithContinuation(const QString& line)
{
    const QString trimmed = line.trimmed();

    if (!trimmed.endsWith(u'\\'))
    {
        return false;
    }

    // Outside quotes? Count quote state up to the end.
    QChar quote;

    for (qsizetype i = 0; i < trimmed.size(); ++i)
    {
        const QChar one = trimmed[i];
        if (!quote.isNull())
        {
            if (one == u'$' && i + 2 < trimmed.size() + 0 && trimmed[i + 1] == u'\\')
            {
                i += 2;
                continue;
            }

            if (one == quote)
            {
                quote = QChar();
            }
        }
        else if (isQuote(one) && (i == 0 || trimmed[i - 1].isSpace() || trimmed[i - 1] == u'='))
        {
            quote = one;
        }
    }

    return quote.isNull();
}

} // namespace reference

using updraft::uds::Lexer;

class TstUdsLexer : public QObject
{
public:
    void matchesTheQtLexerOnRandomLines()
    {
        // Mostly the characters the lexer cares about, plus Unicode spaces, non-BMP text and invalid UTF-8.
        const QStringList alphabet =
        {
            "a",  "b",      "=",      "\"",     "'",      "`",          "$",  "\\", "$\\",
            "${", "}",      ";",      "#",      "/",      "*",          "/*", "*/", " ",
            "\t", "\u00A0", "\u3000", "\u2028", "\u00E9", "\U0001F600", "\r"
        };

        QRandomGenerator rng(20261219);
        for (int round = 0; round < 40000; ++round)
        {
            QString line;

            const int n = int(rng.bounded(24));
            for (int i = 0; i < n; ++i)
            {
                line += alphabet[int(rng.bounded(alphabet.size()))];
            }

            const std::string u8 = line.toStdString();

            QString qErr;
            std::string sErr;
            const auto want = reference::tokenize(line, &qErr);
            const auto have = Lexer::tokenize(u8, &sErr);

            UPDRAFT_COMPARE(QString::fromStdString(sErr), qErr);
            UPDRAFT_COMPARE(qsizetype(have.size()), want.size());

            for (std::size_t i = 0; i < have.size(); ++i)
            {
                UPDRAFT_COMPARE(QString::fromStdString(have[i].text), want[qsizetype(i)].text);
                UPDRAFT_COMPARE(have[i].startsQuoted, want[qsizetype(i)].startsQuoted);
                UPDRAFT_COMPARE(have[i].col, want[qsizetype(i)].col);
            }

            for (bool start : { false, true })
            {
                bool qBlock = start;
                bool sBlock = start;

                UPDRAFT_COMPARE(QString::fromStdString(Lexer::stripComments(u8, &sBlock)),
                                reference::stripComments(line, &qBlock));
                UPDRAFT_COMPARE(sBlock, qBlock);
            }

            UPDRAFT_COMPARE(Lexer::endsWithContinuation(u8), reference::endsWithContinuation(line));
        }
    }

    void spacesAreQtSpaces()
    {
        for (char32_t c = 0; c < 0x10000; ++c)
        {
            if (c < 0xD800 || c > 0xDFFF)
            {
                UPDRAFT_COMPARE(Lexer::isSpace(char16_t(c)), QChar(char16_t(c)).isSpace());
            }
        }
    }
};

UPDRAFT_CASE(TstUdsLexer, matchesTheQtLexerOnRandomLines)
UPDRAFT_CASE(TstUdsLexer, spacesAreQtSpaces)
