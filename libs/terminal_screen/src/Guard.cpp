#include "Guard.h"

#include <algorithm>
#include <utility>

namespace updraft::terminal_screen
{

namespace
{

constexpr char kEscape = '\x1b', kCancel = '\x18', kSubstitute = '\x1a', kBell = '\x07';

bool controlCharacter(char c)
{
    return (unsigned char)(c) < 0x20 || c == '\x7f';
}

bool finalByte(char c)
{
    return c >= 0x40 && c <= 0x7e;
}

bool digit(char c)
{
    return c >= '0' && c <= '9';
}

} // namespace

std::string Guard::pass(std::string_view output, int cols)
{
    m_cols = cols;
    m_out.reserve(output.size());

    for (const char c : output)
    {
        take(c);
    }

    return std::exchange(m_out, {});
}

bool Guard::takeTitle(std::string* title)
{
    if (!std::exchange(m_hasTitle, false))
    {
        return false;
    }

    *title = std::exchange(m_title, {});
    return true;
}

void Guard::begin(In in)
{
    m_in = in;
    m_sequence.clear();
    m_tooLong = m_escapeInString = false;
}

void Guard::take(char c)
{
    if (c == kCancel || c == kSubstitute)
    {
        return begin(In::Text);
    }

    if (m_in == In::Command || m_in == In::Skipped)
    {
        return string(c);
    }

    if (c == kEscape)
    {
        return begin(In::Escape);
    }

    if (m_in == In::Text)
    {
        return text(c);
    }

    if (controlCharacter(c))
    {
        m_out += c;
        return;
    } // carried out at once, inside a sequence too

    if (m_in == In::Escape)
    {
        escape(c);
    }
    else
    {
        control(c);
    }
}

void Guard::text(char c)
{
    m_out += c;

    if (controlCharacter(c))
    {
        m_last.clear();
        return;
    }

    const bool continues = ((unsigned char)(c) & 0xc0) == 0x80;
    if (!continues || m_last.size() >= 4)
    {
        m_last.clear();
    }

    m_last += c;
}

void Guard::escape(char c)
{
    if (m_sequence.empty() && c == '[')
    {
        return begin(In::Control);
    }

    if (m_sequence.empty() && c == ']')
    {
        return begin(In::Command);
    }

    if (m_sequence.empty() && (c == 'P' || c == 'X' || c == '^' || c == '_'))
    {
        return begin(In::Skipped);
    }

    const bool more = c >= 0x20 && c < 0x30;

    if (more && m_sequence.size() < 2)
    {
        m_sequence += c;
        return;
    }

    if (!more && (unsigned char)(c) < 0x7f && c != '\\')
    {
        m_out += kEscape + m_sequence + c;
    }

    begin(In::Text);
}

void Guard::control(char c)
{
    if (finalByte(c))
    {
        return finishControl(c);
    }

    if ((unsigned char)(c) >= 0x80)
    {
        return begin(In::Text);
    }

    if (m_sequence.size() < kMaxSequence)
    {
        m_sequence += c;
    }
    else
    {
        m_tooLong = true;
    }
}

// Leader, then numbers, then intermediates, as the standard has them; a number too large becomes the largest.
bool Guard::bounded(std::string* parameters)
{
    std::string out;
    std::size_t i = 0, values = 1, digits = 0;
    const std::string& p = *parameters;

    for (; i < p.size() && p[i] >= '<' && p[i] <= '?'; ++i)
    {
        out += p[i];
    }

    if (i > 1)
    {
        return false;
    }

    for (; i < p.size() && (digit(p[i]) || p[i] == ';' || p[i] == ':'); ++i)
    {
        digits = digit(p[i]) ? digits + 1 : 0;

        if (!digit(p[i]) && ++values > kMaxValues)
        {
            return false;
        }

        if (digits > kMaxDigits)
        {
            out.replace(out.size() - kMaxDigits, kMaxDigits, std::string(kMaxDigits, '9'));
        }
        else
        {
            out += p[i];
        }
    }

    const std::string rest = p.substr(i);

    if (rest.size() > 2 || std::any_of(rest.begin(), rest.end(),
                                       [](char c)
                                       {
                                           return c < 0x20 || c > 0x2f;
                                       }))
    {
        return false;
    }

    *parameters = out + rest;
    return true;
}

void Guard::finishControl(char final)
{
    std::string p = std::move(m_sequence);
    const bool good = !m_tooLong && bounded(&p);
    begin(In::Text);

    if (!good)
    {
        return;
    }

    if (final != 'b')
    {
        m_out += std::string{ kEscape, '[' } + p + final;
        return;
    }

    if (!std::all_of(p.begin(), p.end(), digit))
    {
        return;
    }

    const int times = std::min(m_last.empty() ? 0 : std::max(1, p.empty() ? 1 : std::stoi(p)), m_cols);
    for (int i = 0; i < times; ++i)
    {
        m_out += m_last;
    }
}

void Guard::string(char c)
{
    if (std::exchange(m_escapeInString, false))
    {
        if (c == '\\')
        {
            return finishString();
        }

        begin(In::Escape); // another sequence cut the string short
        return take(c);
    }

    if (c == kBell)
    {
        return finishString();
    }

    if (c == kEscape)
    {
        m_escapeInString = true;
    }
    else if (m_sequence.size() < kMaxString)
    {
        m_sequence += c;
    }
}

void Guard::finishString()
{
    const std::string s = m_in == In::Command ? std::move(m_sequence) : std::string();
    begin(In::Text);

    if (s.size() < 2 || s[1] != ';' || (s[0] != '0' && s[0] != '2'))
    {
        return;
    }

    m_title = s.substr(2);
    m_hasTitle = true;
}

} // namespace updraft::terminal_screen
