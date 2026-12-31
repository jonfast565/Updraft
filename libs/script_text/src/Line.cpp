#include "Line.h"

#include "ScriptLexerRules.h"
#include "updraft/base/Text.h"
#include "updraft/script_text/ScriptSpan.h"

#include <algorithm>
#include <set>

namespace updraft::fleet
{

std::vector<ScriptSpan> Line::read()
{
    if (m_st->in == State::In::Rest)
    {
        add(0, m_s.size(), T::Comment);
        return std::move(m_out);
    }

    if (m_st->in == State::In::HereDoc)
    {
        hereDocLine();
        return std::move(m_out);
    }

    if (m_st->in == State::In::Block)
    {
        resumeBlock();
    }
    else if (m_st->in == State::In::Quote)
    {
        resumeQuote();
    }

    while (m_st->in == State::In::Code && m_at < m_s.size())
    {
        step();
    }

    if (m_st->in == State::In::Code && !m_st->pending.empty())
    {
        m_st->in = State::In::HereDoc;
    }

    return std::move(m_out);
}

void Line::step()
{
    using Step = bool (Line::*)();

    static const Step steps[] =
    {
        &Line::space, &Line::batchLine, &Line::endMark, &Line::block, &Line::comment, &Line::hereDoc, &Line::escaped,
        &Line::quoteWord, &Line::percentQuote, &Line::quote, &Line::variable, &Line::decorator, &Line::regex,
        &Line::number, &Line::dashWord, &Line::word, &Line::operators
    };

    for (const Step s : steps)
    {
        if ((this->*s)())
        {
            return;
        }
    }

    m_value = m_s[m_at] == u')' || m_s[m_at] == u']' || m_s[m_at] == u'}';
    ++m_at;
}

bool Line::space()
{
    if (!isSpace(m_s[m_at]))
    {
        return false;
    }

    while (isSpace(at(m_at)))
    {
        ++m_at;
    }

    return true;
}

bool Line::onlySpaceBefore()
{
    if (m_firstWord == View::npos)
    {
        for (m_firstWord = 0; isSpace(at(m_firstWord));)
        {
            ++m_firstWord;
        }
    }

    return m_at <= m_firstWord;
}

bool Line::batchLine()
{
    if (!m_r.batchLines || !onlySpaceBefore())
    {
        return false;
    }

    const bool rem = m_s.size() >= m_at + 3 && (at(m_at) | 32) == u'r' && (at(m_at + 1) | 32) == u'e' &&
                     (at(m_at + 2) | 32) == u'm' && !isWord(at(m_at + 3));
    if (rem || starts(m_at, u"::"))
    {
        return take(m_s.size(), T::Comment, false);
    }

    if (m_s[m_at] != u':')
    {
        return false;
    }

    const std::size_t to = name(m_at + 1, u".-");

    return to > m_at + 1 && take(to, T::Name, false);
}

bool Line::endMark()
{
    if (m_at != 0)
    {
        return false;
    }

    for (const View mark : m_r.endMarks)
    {
        if (!starts(0, mark) || m_s.size() != mark.size())
        {
            continue;
        }

        *m_st = {};
        m_st->in = State::In::Rest;

        return take(m_s.size(), T::Keyword, false);
    }

    return false;
}

bool Line::block()
{
    for (const Rules::Block& b : m_r.blocks)
    {
        if (!starts(m_at, b.open) || (b.atLineStart && m_at != 0))
        {
            continue;
        }

        if (b.atLineStart && b.open.size() == 1 && !isAlpha(at(1)))
        {
            continue; // perl: "=head1", not "= 3"
        }

        m_st->in = State::In::Block;
        m_st->open = b.nests ? std::u16string(b.open) : std::u16string();
        m_st->close = b.close;
        m_st->lineStart = b.atLineStart;
        m_st->depth = 1;
        m_st->kind = b.kind;

        const std::size_t from = m_at;

        m_at += b.atLineStart ? 0 : b.open.size();
        closeBlock();
        add(from, m_at, b.kind);
        return true;
    }

    return false;
}

bool Line::stepInBlock()
{
    if (starts(m_at, m_st->close))
    {
        m_at += m_st->close.size();
        return --m_st->depth == 0;
    }

    if (starts(m_at, m_st->open))
    {
        m_at += m_st->open.size();
        ++m_st->depth;
        return false;
    }

    ++m_at;
    return false;
}

void Line::closeBlock()
{
    if (m_st->lineStart)
    {
        const bool ends = starts(0, m_st->close);

        m_at = m_s.size();

        if (ends)
        {
            leave();
        }

        return;
    }

    while (m_at < m_s.size())
    {
        if (stepInBlock())
        {
            leave();
            return;
        }
    }
}

bool Line::comment()
{
    for (const View c : m_r.comments)
    {
        if (!starts(m_at, c))
        {
            continue;
        }

        if (c == u"#!" && m_at != 0)
        {
            continue;
        }

        if (m_r.commentStartsWord && m_at > 0 && !isSpace(m_s[m_at - 1]) && !in(u";&|()", m_s[m_at - 1]))
        {
            continue;
        }

        return take(m_s.size(), T::Comment, false);
    }

    return false;
}

bool Line::escaped()
{
    if (!m_r.escape || m_s[m_at] != m_r.escape)
    {
        return false;
    }

    m_at = std::min(m_at + 2, m_s.size());
    m_value = true;
    return true;
}

void Line::openQuote(View open, View close, char16_t escape, bool doubled, bool manyLines, int parts)
{
    m_st->in = State::In::Quote;
    m_st->open = open;
    m_st->close = close;
    m_st->escape = escape;
    m_st->doubled = doubled;
    m_st->manyLines = manyLines;
    m_st->parts = parts;
    m_st->depth = 1;
    m_st->kind = T::String;
}

bool Line::quote()
{
    for (const Rules::Quote& q : m_r.quotes)
    {
        if (!starts(m_at, q.open))
        {
            continue;
        }

        const std::size_t from = m_at;

        openQuote({}, q.close, q.escape, q.doubled, q.manyLines, 0);
        m_at += q.open.size();
        finishQuote(from);
        return true;
    }

    return false;
}

void Line::finishQuote(std::size_t from)
{
    const bool closed = closeQuote();

    while (closed && m_flags && isAlpha(at(m_at)) && at(m_at) < 0x80)
    {
        ++m_at; // m{x}gi
    }

    m_flags = false;
    add(from, m_at, T::String);

    if (closed || (!m_st->manyLines && !m_escapedEnd))
    {
        leave(); // an unclosed one-line string ends with its line
    }
}

bool Line::stepInQuote()
{
    if (m_st->escape && m_s[m_at] == m_st->escape)
    {
        m_escapedEnd = m_at + 1 >= m_s.size();
        m_at = std::min(m_at + 2, m_s.size());
        return false;
    }

    if (starts(m_at, m_st->close))
    {
        m_at += m_st->close.size();

        if (m_st->doubled && starts(m_at, m_st->close))
        {
            m_at += m_st->close.size();
            return false;
        }

        return --m_st->depth == 0 && !nextPart();
    }

    if (starts(m_at, m_st->open))
    {
        ++m_st->depth;
    }

    ++m_at;
    return false;
}

bool Line::closeQuote()
{
    m_escapedEnd = false;

    if (m_st->lineStart)
    {
        // a PowerShell here-string: its end is the first thing on a line
        if (m_at != 0 || !starts(0, m_st->close))
        {
            m_at = m_s.size();
            return false;
        }

        m_at = m_st->close.size();
        return true;
    }

    while (m_at < m_s.size())
    {
        if (stepInQuote())
        {
            return true;
        }
    }

    return false;
}

bool Line::nextPart()
{
    if (m_st->parts == 0)
    {
        return false;
    }

    --m_st->parts;
    m_st->depth = 1;

    if (m_st->open.empty())
    {
        return true;
    }

    std::size_t i = m_at;

    while (isSpace(at(i)))
    {
        ++i;
    }

    if (!starts(i, m_st->open))
    {
        return false;
    }

    m_at = i + 1;
    return true;
}

bool Line::delimited(std::size_t d, int parts)
{
    const char16_t open = m_s[d];
    const char16_t close = closerOf(open);
    const std::size_t from = m_at;

    openQuote(open == close ? View() : View(&open, 1), View(&close, 1), u'\\', false, true, parts);
    m_at = d + 1;
    m_flags = true;
    finishQuote(from);
    return true;
}

bool Line::quoteWord()
{
    if (m_r.quoteWords.empty() || !isAlpha(m_s[m_at]))
    {
        return false;
    }

    if (m_at > 0 && (isWord(m_s[m_at - 1]) || in(u"$@%&->:{", m_s[m_at - 1])))
    {
        return false;
    }

    std::size_t to = m_at;

    while (isWord(at(to)) && to - m_at < 3)
    {
        ++to;
    }

    const View view = m_s.substr(m_at, to - m_at);

    if (isWord(at(to)) || std::find(m_r.quoteWords.begin(), m_r.quoteWords.end(), view) == m_r.quoteWords.end())
    {
        return false;
    }

    std::size_t d = to;

    while (isSpace(at(d)))
    {
        ++d;
    }

    if (d >= m_s.size() || isWord(m_s[d]) || in(u"=,;)}", m_s[d]) || (m_s[d] == u'#' && d != to))
    {
        return false;
    }

    return delimited(d, view == u"s" || view == u"tr" || view == u"y" ? 1 : 0);
}

std::size_t Line::regexFlags(std::size_t i) const
{
    while (isAlpha(at(i)) && at(i) < 0x80)
    {
        ++i;
    }

    return i;
}

bool Line::regex()
{
    if (!m_r.regexes || m_s[m_at] != u'/' || m_value || m_noRegex)
    {
        return false;
    }

    bool inSet = false;
    for (std::size_t i = m_at + 1; i < m_s.size(); ++i)
    {
        const char16_t c = m_s[i];

        if (c == u'\\')
        {
            ++i;
            continue;
        }

        if (c == u'[')
        {
            inSet = true;
        }
        else if (c == u']')
        {
            inSet = false;
        }
        else if (c == u'/' && !inSet)
        {
            return take(regexFlags(i + 1), T::String, true);
        }
    }

    m_noRegex = true; // nothing closes it on this line; the next / need not look again
    return false;
}

bool Line::hereDoc()
{
    if (m_r.here == Rules::Here::None)
    {
        return false;
    }

    if (m_r.here == Rules::Here::PowerShell)
    {
        return hereString();
    }

    if (!starts(m_at, u"<<") || at(m_at + 2) == u'<' || (m_at > 0 && m_s[m_at - 1] == u'<') || inArithmetic())
    {
        return false;
    }

    std::size_t i = m_at + 2;
    State::HereDoc doc;
    const bool shell = m_r.here == Rules::Here::Shell;

    if (at(i) == u'-' || (!shell && at(i) == u'~'))
    {
        doc.indented = true;
        ++i;
    }

    if (shell)
    {
        while (isSpace(at(i)))
        {
            ++i;
        }
    }

    const char16_t q = at(i);
    const bool quoted = q == u'"' || q == u'\'';

    if (quoted || (shell && q == u'\\'))
    {
        ++i;
    }

    const std::size_t from = i;

    while (i < m_s.size() && i - from < kMaxMark && (quoted ? m_s[i] != q : isWord(m_s[i])))
    {
        ++i;
    }

    if (i > m_s.size() || i == from)
    {
        return false;
    }

    doc.end = m_s.substr(from, i - from);

    if ((quoted && at(i) != q) || (!quoted && !bareMark(doc)))
    {
        return false;
    }

    if (m_st->pending.size() < kMaxPending)
    {
        m_st->pending.push_back(std::move(doc));
    }

    return take(i + (quoted ? 1 : 0), T::Operator, true);
}

bool Line::inArithmetic()
{
    if (!m_arithmeticKnown)
    {
        m_arithmetic = m_s.find(u"((");
    }

    m_arithmeticKnown = true;
    return m_r.here == Rules::Here::Shell && m_arithmetic < m_at;
}

bool Line::hereString()
{
    const bool opens = m_at + 2 == m_s.size() && m_s[m_at] == u'@' && in(u"\"'", m_s[m_at + 1]);
    if (!opens)
    {
        return false;
    }

    const char16_t close[] = { m_s[m_at + 1], u'@' };

    openQuote({}, View(close, 2), 0, false, true, 0);
    m_st->lineStart = true;
    add(m_at, m_s.size(), T::String);
    m_at = m_s.size();
    return true;
}

void Line::hereDocLine()
{
    const State::HereDoc& doc = m_st->pending.front();
    std::size_t from = 0;

    if (doc.indented)
    {
        while (isSpace(at(from)))
        {
            ++from;
        }
    }

    std::size_t to = m_s.size();

    if (to > from && m_s[to - 1] == u'\r')
    {
        --to;
    }

    const bool ends = m_s.substr(from, to - from) == doc.end;

    add(0, m_s.size(), ends ? T::Operator : T::String);

    if (!ends)
    {
        return;
    }

    m_st->pending.erase(m_st->pending.begin());

    if (m_st->pending.empty())
    {
        m_st->in = State::In::Code;
    }
}

bool Line::variable()
{
    using V = Rules::Vars;
    std::size_t to = m_at;

    switch (m_r.vars)
    {
    case V::None:
        return false;
    case V::Shell:
        to = dollar(u"@*#?$!-", false);
        break;
    case V::PowerShell:
        to = m_s[m_at] == u'@' && isAlpha(at(m_at + 1)) ? name(m_at + 1, {}) : dollar(u"?$^", true);
        break;
    case V::Batch:
        to = batchVariable();
        break;
    case V::Perl:
        to = perlVariable();
        break;
    case V::Ruby:
        to = rubyVariable();
        break;
    }

    return to > m_at && take(to, T::Variable, true);
}

std::size_t Line::dollar(View special, bool scoped) const
{
    if (m_s[m_at] != u'$' || m_at + 1 >= m_s.size())
    {
        return m_at;
    }

    const char16_t c = m_s[m_at + 1];

    if (c == u'{')
    {
        const std::size_t end = m_s.find(u'}', m_at);

        return end == View::npos ? m_s.size() : end + 1;
    }

    if (isAlpha(c))
    {
        return name(m_at + 1, scoped ? View(u":") : View());
    }

    return isDigit(c) || in(special, c) ? m_at + 2 : m_at;
}

std::size_t Line::batchVariable() const
{
    const char16_t c = m_s[m_at];
    const char16_t n = at(m_at + 1);

    if (c != u'%' && c != u'!')
    {
        return m_at;
    }

    if (c == u'%' && (isDigit(n) || n == u'*'))
    {
        return m_at + 2;
    }

    if (c == u'%' && n == u'%')
    {
        return isWord(at(m_at + 2)) ? m_at + 3 : at(m_at + 2) == u'~' ? name(m_at + 3, {}) : m_at + 2;
    }

    if (c == u'%' && n == u'~')
    {
        return name(m_at + 2, {});
    }

    const std::size_t to = name(m_at + 1, c == u'%' ? View(u"~:=*-,().") : View());

    return to > m_at + 1 && at(to) == c ? to + 1 : m_at;
}

std::size_t Line::perlVariable() const
{
    const char16_t c = m_s[m_at];
    const char16_t n = at(m_at + 1);
    const char16_t n2 = at(m_at + 2);

    if (c == u'$' && n == u'#' && isAlpha(n2))
    {
        return name(m_at + 2, u":");
    }

    if (c == u'$' && n == u'#' && (n2 == u'{' || n2 == u'$'))
    {
        return m_at + 2;
    }

    if (c == u'$')
    {
        return isAlpha(n) ? name(m_at + 1, u":") : dollar(u"&`'+!@/\\,;.$<>()[]0-\"|?:^", false);
    }

    if (c == u'@')
    {
        return isAlpha(n) ? name(m_at + 1, u":") : m_at;
    }

    return c == u'%' && !m_value && isAlpha(n) ? name(m_at + 1, u":") : m_at;
}

std::size_t Line::rubyVariable() const
{
    const char16_t c = m_s[m_at];

    if (c == u'$')
    {
        return dollar(u"!@&~?:_,./;<>*$\"", false);
    }

    if (c != u'@')
    {
        return m_at;
    }

    const std::size_t from = m_at + (at(m_at + 1) == u'@' ? 2 : 1);

    return isAlpha(at(from)) ? name(from, {}) : m_at;
}

bool Line::number()
{
    if (!isDigit(m_s[m_at]))
    {
        return false;
    }

    std::size_t to = name(m_at, u".");

    while (to > m_at && m_s[to - 1] == u'.')
    {
        --to;
    }

    bool whole = m_s[m_at] == u'0' && (at(m_at + 1) | 32) == u'x';

    for (std::size_t i = m_at; !whole; ++i)
    {
        if (i == to)
        {
            whole = true;
        }
        else if (!isDigit(m_s[i]) && !in(u"._", m_s[i]))
        {
            break; // 3rd, 10MB
        }
    }

    if (whole)
    {
        return take(to, T::Number, true);
    }

    m_at = to;
    m_value = true;
    return true;
}

bool Line::dashWord()
{
    if (!m_r.dashWords)
    {
        return false;
    }

    static const std::set<std::string> operators =
    {
        "eq", "ne", "gt", "lt", "ge", "le", "like", "notlike", "match", "notmatch", "contains", "notcontains", "in",
        "notin", "and", "or", "not", "xor", "is", "isnot", "as", "replace", "split", "join", "f", "band", "bor"
    };

    if (m_s[m_at] == u'-')
    {
        if (!isAlpha(at(m_at + 1)) || (m_at > 0 && isWord(m_s[m_at - 1])))
        {
            return false;
        }

        const std::size_t to = name(m_at + 1, {});

        return take(to, operators.count(ascii(m_at + 1, to, true)) ? T::Operator : T::Name, false);
    }

    if (!isAlpha(m_s[m_at]))
    {
        return false;
    }

    const std::size_t verb = name(m_at, {});

    return at(verb) == u'-' && isAlpha(at(verb + 1)) && take(name(verb + 1, {}), T::Builtin, false);
}

std::string Line::ascii(std::size_t from, std::size_t to, bool lower) const
{
    std::string out;

    for (std::size_t i = from; i < to && i - from < kMaxMark; ++i)
    {
        out += m_s[i] >= 0x80 ? '?' : char(m_s[i]);
    }

    return lower ? base::Text::lower(out) : out;
}

bool Line::word()
{
    if (!isAlpha(m_s[m_at]) && (m_s[m_at] == u'-' || !in(m_r.wordExtra, m_s[m_at])))
    {
        return false;
    }

    const std::size_t to = name(m_at, m_r.wordExtra);

    const bool member = m_at > 0 && m_s[m_at - 1] == u'.' && m_r.wordExtra.empty(); // x.then is not the keyword
    if (!member && to - m_at < kMaxMark)
    {
        const std::string text = ascii(m_at, to, m_r.ignoreCase);

        if (m_r.keywordSet.count(text))
        {
            return take(to, T::Keyword, false);
        }

        if (m_r.builtinSet.count(text))
        {
            return take(to, T::Builtin, m_r.vars != Rules::Vars::Perl); // perl: split /,/ takes a pattern
        }
    }

    m_at = to;
    m_value = true;
    return true;
}

bool Line::operators()
{
    if (!in(m_r.operators, m_s[m_at]))
    {
        return false;
    }

    const auto bracket = [](char16_t c)
    {
        return c == u'[' || c == u']';
    };

    const bool joins = !m_out.empty() && m_out.back().kind == T::Operator &&
                       std::size_t(m_out.back().offset + m_out.back().length) == m_at &&
                       bracket(m_s[m_at - 1]) == bracket(m_s[m_at]); // "]]" and "&&" are one sign, "];" two

    m_value = m_s[m_at] == u']';
    ++m_at;

    if (joins)
    {
        ++m_out.back().length;
    }
    else
    {
        m_out.push_back({ int(m_at - 1), 1, T::Operator });
    }

    return true;
}

} // namespace updraft::fleet
