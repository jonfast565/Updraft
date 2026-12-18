#include "updraft/uds/Lexer.h"

namespace updraft::uds {

namespace {
bool isQuote(QChar c) { return c == u'"' || c == u'\'' || c == u'`'; }
}

QList<Token> tokenize(const QString &line, QString *error)
{
    QList<Token> out;
    qsizetype i = 0;
    const qsizetype n = line.size();
    while (i < n) {
        while (i < n && line[i].isSpace()) ++i;
        if (i >= n) break;
        Token t;
        t.col = int(i) + 1;
        t.startsQuoted = isQuote(line[i]);
        bool prevEq = true; // a quote may open at word start or right after '='
        while (i < n && !line[i].isSpace()) {
            const QChar c = line[i];
            if (isQuote(c) && prevEq) {
                const QChar q = c;
                ++i;
                bool closed = false;
                while (i < n) {
                    if (line[i] == u'$' && i + 2 < n + 0 && line[i + 1] == u'\\') {
                        t.text += line.mid(i, 3); // keep $\x escape intact, even $\"
                        i += 3;
                        continue;
                    }
                    if (line[i] == q) {
                        closed = true;
                        ++i;
                        break;
                    }
                    t.text += line[i++];
                }
                if (!closed) {
                    if (error) *error = QStringLiteral("unterminated string starting at column %1").arg(t.col);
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

QString stripComments(const QString &line, bool *inBlock)
{
    QString out;
    qsizetype i = 0;
    const qsizetype n = line.size();
    QChar quote;               // active quote char, or null
    bool wordStart = true;
    while (i < n) {
        const QChar c = line[i];
        if (*inBlock) {
            if (c == u'*' && i + 1 < n && line[i + 1] == u'/') {
                *inBlock = false;
                i += 2;
                out += u' ';
            } else {
                ++i;
            }
            continue;
        }
        if (!quote.isNull()) {
            if (c == u'$' && i + 2 < n + 0 && line[i + 1] == u'\\') {
                out += line.mid(i, 3);
                i += 3;
                continue;
            }
            if (c == quote) quote = QChar();
            out += c;
            ++i;
            continue;
        }
        if (wordStart && (c == u';' || c == u'#'))
            break;
        if (wordStart && c == u'/' && i + 1 < n && line[i + 1] == u'*') {
            *inBlock = true;
            i += 2;
            continue;
        }
        if (isQuote(c) && (wordStart || (i > 0 && line[i - 1] == u'=')))
            quote = c;
        wordStart = c.isSpace();
        out += c;
        ++i;
    }
    return out;
}

bool endsWithContinuation(const QString &line)
{
    const QString t = line.trimmed();
    if (!t.endsWith(u'\\'))
        return false;
    // Outside quotes? Count quote state up to the end.
    QChar quote;
    for (qsizetype i = 0; i < t.size(); ++i) {
        const QChar c = t[i];
        if (!quote.isNull()) {
            if (c == u'$' && i + 2 < t.size() + 0 && t[i + 1] == u'\\') { i += 2; continue; }
            if (c == quote) quote = QChar();
        } else if (isQuote(c) && (i == 0 || t[i - 1].isSpace() || t[i - 1] == u'=')) {
            quote = c;
        }
    }
    return quote.isNull();
}

} // namespace updraft::uds
