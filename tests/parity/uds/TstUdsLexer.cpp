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

        Token t;
        t.col = int(i) + 1;
        t.startsQuoted = isQuote(line[i]);

        bool prevEq = true; // a quote may open at word start or right after '='
        while (i < n && !line[i].isSpace())
        {
            const QChar c = line[i];

            if (isQuote(c) && prevEq)
            {
                const QChar q = c;
                ++i;
                bool closed = false;

                while (i < n)
                {
                    if (line[i] == u'$' && i + 2 < n + 0 && line[i + 1] == u'\\')
                    {
                        t.text += line.mid(i, 3); // keep $\x escape intact, even $\"
                        i += 3;
                        continue;
                    }

                    if (line[i] == q)
                    {
                        closed = true;
                        ++i;
                        break;
                    }

                    t.text += line[i++];
                }

                if (!closed)
                {
                    if (error)
                    {
                        *error = QStringLiteral("unterminated string starting at column %1").arg(t.col);
                    }

                    return out;
                }

                prevEq = false;
                continue;
            }

            prevEq = c == u'=';
            t.text += c;
            ++i;
        }

        out.append(t);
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
        const QChar c = line[i];

        if (*inBlock)
        {
            if (c == u'*' && i + 1 < n && line[i + 1] == u'/')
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
            if (c == u'$' && i + 2 < n + 0 && line[i + 1] == u'\\')
            {
                out += line.mid(i, 3);
                i += 3;
                continue;
            }

            if (c == quote)
            {
                quote = QChar();
            }

            out += c;
            ++i;
            continue;
        }

        if (wordStart && (c == u';' || c == u'#'))
        {
            break;
        }

        if (wordStart && c == u'/' && i + 1 < n && line[i + 1] == u'*')
        {
            *inBlock = true;
            i += 2;
            continue;
        }

        if (isQuote(c) && (wordStart || (i > 0 && line[i - 1] == u'=')))
        {
            quote = c;
        }

        wordStart = c.isSpace();
        out += c;
        ++i;
    }

    return out;
}

bool endsWithContinuation(const QString& line)
{
    const QString t = line.trimmed();

    if (!t.endsWith(u'\\'))
    {
        return false;
    }

    // Outside quotes? Count quote state up to the end.
    QChar quote;

    for (qsizetype i = 0; i < t.size(); ++i)
    {
        const QChar c = t[i];
        if (!quote.isNull())
        {
            if (c == u'$' && i + 2 < t.size() + 0 && t[i + 1] == u'\\')
            {
                i += 2;
                continue;
            }

            if (c == quote)
            {
                quote = QChar();
            }
        }
        else if (isQuote(c) && (i == 0 || t[i - 1].isSpace() || t[i - 1] == u'='))
        {
            quote = c;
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
