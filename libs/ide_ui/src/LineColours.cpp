#include "LineColours.h"

#include "updraft/base/Text.h"
#include "updraft/code_edit/CodeLanguage.h"
#include "updraft/uds/Lexer.h"
#include "updraft/uds/OpTable.h"
#include "updraft/uds/ScriptWords.h"

#include <algorithm>
#include <cctype>

namespace updraft::ide_ui
{

std::vector<code_edit::ScriptSpan> LineColours::read()
{
    bool first = m_state->parts == 0;
    while (m_at < m_text.size())
    {
        if (m_state->in == State::In::Block)
        {
            blockComment();
            continue;
        }

        const char16_t c = m_text[m_at];

        if (uds::Lexer::isSpace(c))
        {
            ++m_at;
            continue;
        }

        if (c == u';' || c == u'#')
        {
            add(m_at, m_text.size(), Kind::Comment);
            m_at = m_text.size();
            break;
        }

        if (m_text.substr(m_at).starts_with(u"/*"))
        {
            m_state->in = State::In::Block;
            continue;
        }

        word(first);
        first = false;
    }

    m_state->parts = uds::Lexer::endsWithContinuation16(m_text) && m_state->in != State::In::Block ? 1 : 0;
    return std::move(m_spans);
}

void LineColours::blockComment()
{
    const std::size_t from = m_at;
    const std::size_t end = m_text.find(u"*/", m_at);

    m_at = end == View::npos ? m_text.size() : end + 2;

    if (end != View::npos)
    {
        m_state->in = State::In::Code;
    }

    add(from, m_at, Kind::Comment);
}

void LineColours::word(bool first)
{
    const std::size_t from = m_at;
    std::size_t end = from;

    while (end < m_text.size() && !uds::Lexer::isSpace(m_text[end]))
    {
        ++end;
    }

    const Kind whole = quote(m_text[from]) ? Kind::Plain : wordKind(m_text.substr(from, end - from), first);
    if (whole != Kind::Plain)
    {
        add(from, end, whole);
        m_at = end;
        return;
    }

    pieces();
}

void LineColours::pieces()
{
    bool opens = true; // a quote starts a text at the start of a word or after '='
    while (m_at < m_text.size() && !uds::Lexer::isSpace(m_text[m_at]))
    {
        const char16_t c = m_text[m_at];

        if (quote(c) && opens)
        {
            quotedText(c);
            opens = false;
            continue;
        }

        opens = c == u'=';

        if (c != u'$' || !variable(Kind::Plain))
        {
            ++m_at;
        }
    }
}

void LineColours::quotedText(char16_t q)
{
    std::size_t from = m_at++;

    while (m_at < m_text.size() && m_text[m_at] != q)
    {
        if (m_text[m_at] != u'$')
        {
            ++m_at;
            continue;
        }

        const std::size_t before = m_at;
        const std::size_t spans = m_spans.size();

        if (!variable(Kind::String))
        {
            ++m_at;
            continue;
        }

        if (before > from)
        {
            m_spans.insert(m_spans.begin() + std::ptrdiff_t(spans), { int(from), int(before - from), Kind::String });
        }

        from = m_at;
    }

    m_at = std::min(m_at + 1, m_text.size());
    add(from, m_at, Kind::String);
}

bool LineColours::variable(Kind around)
{
    const View rest = m_text.substr(m_at);
    const std::size_t from = m_at;

    if (rest.starts_with(u"$$") || rest.starts_with(u"$\\"))
    {
        m_at = std::min(m_at + (rest[1] == u'$' ? 2 : 3), m_text.size());
        add(from, m_at, around == Kind::Plain ? Kind::Plain : Kind::Operator);
        return true;
    }

    const char16_t open = rest.size() > 1 ? rest[1] : u'\0';
    const char16_t close = open == u'(' ? u')' : open == u'{' ? u'}' : u'\0';
    std::size_t to = close ? 2 : 1;

    while (to < rest.size() && nameChar(rest[to]))
    {
        ++to;
    }

    if (to == (close ? 2u : 1u) || (close && (to == rest.size() || rest[to] != close)))
    {
        return false;
    }

    const std::string name = base::Text::fromUtf16(rest.substr(close ? 2 : 1, to - (close ? 2 : 1)));

    m_at += to + (close ? 1 : 0);
    add(from, m_at, open == u'{' && has(uds::ScriptWords::flowWords(), name) ? Kind::Keyword : Kind::Variable);
    return true;
}

LineColours::Kind LineColours::wordKind(View text, bool first)
{
    const std::string utf16 = base::Text::fromUtf16(text);

    if (!first)
    {
        if (utf16.size() > 1 && utf16[0] == '/' && std::isalpha(static_cast<unsigned char>(utf16[1])) &&
            utf16.find_first_of("=$\"'") == std::string::npos)
        {
            return Kind::Operator;
        }

        return !utf16.empty() && utf16.find_first_not_of("0123456789") == std::string::npos ? Kind::Number
                                                                                            : Kind::Plain;
    }

    if (utf16.starts_with('!'))
    {
        return Kind::Keyword;
    }

    const std::string command = utf16.substr(0, utf16.find('.'));

    if (uds::OpTable::find(command))
    {
        return Kind::Builtin;
    }

    if (uds::OpTable::isControl(base::Text::lower(command)) || has({ "Field", "PageEnd", "LangString" }, command))
    {
        return Kind::Keyword;
    }

    return utf16.size() > 1 && utf16.ends_with(':') ? Kind::Name : Kind::Plain;
}

} // namespace updraft::ide_ui
