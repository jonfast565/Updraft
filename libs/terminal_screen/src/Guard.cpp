#include "Guard.h"

#include <algorithm>
#include <utility>

namespace updraft::terminal_screen
{

namespace
{

constexpr char kEscape = '\x1b';
constexpr char kCancel = '\x18';
constexpr char kSubstitute = '\x1a';
constexpr char kBell = '\x07';

} // namespace

bool Guard::controlCharacter(char c)
{
    return (unsigned char)(c) < 0x20 || c == '\x7f';
}

bool Guard::finalByte(char c)
{
    return c >= 0x40 && c <= 0x7e;
}

bool Guard::digit(char c)
{
    return c >= '0' && c <= '9';
}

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
    std::size_t i = 0;
    std::size_t values = 1;
    std::size_t digits = 0;
    const std::string& text = *parameters;

    for (; i < text.size() && text[i] >= '<' && text[i] <= '?'; ++i)
    {
        out += text[i];
    }

    if (i > 1)
    {
        return false;
    }

    for (; i < text.size() && (digit(text[i]) || text[i] == ';' || text[i] == ':'); ++i)
    {
        digits = digit(text[i]) ? digits + 1 : 0;

        if (!digit(text[i]) && ++values > kMaxValues)
        {
            return false;
        }

        if (digits > kMaxDigits)
        {
            out.replace(out.size() - kMaxDigits, kMaxDigits, std::string(kMaxDigits, '9'));
        }
        else
        {
            out += text[i];
        }
    }

    const std::string rest = text.substr(i);

    const auto matches = [](char c)
    {
        return c < 0x20 || c > 0x2f;
    };

    if (rest.size() > 2 || std::ranges::any_of(rest, matches))
    {
        return false;
    }

    *parameters = out + rest;

    return true;
}

void Guard::finishControl(char final)
{
    std::string moved = std::move(m_sequence);
    const bool good = !m_tooLong && bounded(&moved);

    begin(In::Text);

    if (!good)
    {
        return;
    }

    if (final != 'b')
    {
        m_out += std::string{ kEscape, '[' } + moved + final;
        return;
    }

    if (!std::ranges::all_of(moved, digit))
    {
        return;
    }

    const int times = std::min(m_last.empty() ? 0 : std::max(1, moved.empty() ? 1 : std::stoi(moved)), m_cols);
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
    const std::string text = m_in == In::Command ? std::move(m_sequence) : std::string();

    begin(In::Text);

    if (text.size() < 2 || text[1] != ';' || (text[0] != '0' && text[0] != '2'))
    {
        return;
    }

    m_title = text.substr(2);
    m_hasTitle = true;
}

} // namespace updraft::terminal_screen
