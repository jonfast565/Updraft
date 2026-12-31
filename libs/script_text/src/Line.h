// +--------------------------------------------------------------------------------------------------+
// | File:        Line.h                                                                              |
// | Description: Reads one line.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScriptLexerRules.h"
#include "updraft/script_text/ScriptLexer.h"
#include "updraft/script_text/ScriptLexState.h"
#include "updraft/script_text/ScriptSpan.h"
#include "updraft/script_text/ScriptToken.h"

namespace updraft::fleet
{

// Reads one line. Every step moves on by at least one character and a failed look ahead is not tried again on the same
// line, so the work is proportional to the length.
class Line
{
    using T = ScriptToken;
    using State = ScriptLexState;
    using View = std::u16string_view;
    using Rules = ScriptLexer::Rules;

    static bool isDigit(char16_t c) { return c >= u'0' && c <= u'9'; }

    static bool isAlpha(char16_t c)
    {
        return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || c == u'_' || c >= 0x80;
    }

    static bool isWord(char16_t c) { return isAlpha(c) || isDigit(c); }

    static bool isSpace(char16_t c) { return c == u' ' || c == u'\t' || c == u'\r'; }

    static bool in(View set, char16_t c) { return set.find(c) != View::npos; }

    static char16_t closerOf(char16_t c)
    {
        return c == u'(' ? u')' : c == u'[' ? u']' : c == u'{' ? u'}' : c == u'<' ? u'>' : c;
    }

public:
    Line(const Rules& r, View text, State* state)
        : m_r(r),
          m_s(text),
          m_st(state)
    {}

    std::vector<ScriptSpan> read();

private:
    char16_t at(std::size_t i) const { return i < m_s.size() ? m_s[i] : u'\0'; }

    bool starts(std::size_t i, View what) const
    {
        return !what.empty() && i <= m_s.size() && m_s.compare(i, what.size(), what) == 0;
    }

    void add(std::size_t from, std::size_t to, T kind)
    {
        if (to > from)
        {
            m_out.push_back({ int(from), int(to - from), kind });
        }
    }

    // A span from the current position to `to`; `value` = a / after it divides.
    bool take(std::size_t to, T kind, bool value)
    {
        add(m_at, to, kind);
        m_at = to;
        m_value = value;
        return true;
    }

    void step();

    bool space();

    bool onlySpaceBefore();

    bool batchLine();

    bool endMark();

    bool block();

    void resumeBlock()
    {
        const T kind = m_st->kind;

        closeBlock();
        add(0, m_at, kind);
    }

    // Moves past the end of the block, or to the end of the line when it goes on.
    void closeBlock();
    bool stepInBlock(); // one character or bracket further; true: that closed the last one

    void leave()
    {
        std::vector<State::HereDoc> pending = std::move(m_st->pending);
        *m_st = {};
        m_st->pending = std::move(pending);

        m_value = true;
    }

    bool comment();

    bool escaped();

    void openQuote(View open, View close, char16_t escape, bool doubled, bool manyLines, int parts);

    bool quote();

    void resumeQuote() { finishQuote(0); }

    void finishQuote(std::size_t from);

    bool closeQuote();
    bool stepInQuote(); // the same in a quote; true: it ends here

    // perl's s{a}{b} and s/a/b/: the second part starts at once, or after its own opening bracket.
    bool nextPart();

    // A quote with the delimiter at `d`; brackets pair up and nest.
    bool delimited(std::size_t d, int parts);

    bool quoteWord();

    bool percentQuote()
    {
        if (!m_r.percentQuotes || m_s[m_at] != u'%' || m_at + 2 >= m_s.size())
        {
            return false;
        }

        return in(u"wWiIqQrx", m_s[m_at + 1]) && in(u"([{<|/!", m_s[m_at + 2]) && delimited(m_at + 2, 0);
    }

    std::size_t regexFlags(std::size_t i) const; // where the letters behind it end
    bool regex();

    bool hereDoc();

    // ruby's `list <<ITEM` is a here-document, `list << item` and `1 <<two` are not
    bool bareMark(const State::HereDoc& doc) const
    {
        const char16_t c = doc.end[0];

        return m_r.here == Rules::Here::Ruby && !doc.indented ? c >= u'A' && c <= u'Z' : isAlpha(c);
    }

    bool inArithmetic();

    bool hereString();

    void hereDocLine();

    bool variable();

    std::size_t name(std::size_t i, View extra) const
    {
        while (i < m_s.size() && (isWord(m_s[i]) || in(extra, m_s[i])))
        {
            ++i;
        }

        return i;
    }

    // $name, ${...}, $1 and the one-character ones in `special`; the current position when it is none of them
    std::size_t dollar(View special, bool scoped) const;

    std::size_t batchVariable() const;

    std::size_t perlVariable() const;

    std::size_t rubyVariable() const;

    bool decorator()
    {
        if (!m_r.decorators || m_s[m_at] != u'@' || !onlySpaceBefore() || !isAlpha(at(m_at + 1)))
        {
            return false;
        }

        return take(name(m_at + 1, u"."), T::Name, false);
    }

    bool number();

    // PowerShell: Get-Item is a command, -eq an operator, -Name a parameter.
    bool dashWord();

    std::string ascii(std::size_t from, std::size_t to, bool lower) const;

    bool word();

    bool operators();

    static constexpr std::size_t kMaxMark = 64;   // a longer word or here-document mark is not one we know
    static constexpr std::size_t kMaxPending = 8; // here-documents opened on one line

    const Rules& m_r;
    View m_s;
    State* m_st;
    std::vector<ScriptSpan> m_out;
    std::size_t m_at = 0;
    std::size_t m_firstWord = View::npos;
    std::size_t m_arithmetic = View::npos;
    bool m_value = false; // the last thing read was a value, so a / divides
    bool m_noRegex = false;
    bool m_arithmeticKnown = false;
    bool m_flags = false;
    bool m_escapedEnd = false;
};

} // namespace updraft::fleet
