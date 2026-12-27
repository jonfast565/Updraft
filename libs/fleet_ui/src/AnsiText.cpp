#include "updraft/fleet_ui/AnsiText.h"

#include <QStringList>

namespace updraft::fleet_ui
{

QList<AnsiText::Run> AnsiText::take(const QString& more)
{
    QList<Run> out;

    for (const QChar c : more)
    {
        read(c, &out);
    }

    return out;
}

void AnsiText::read(QChar c, QList<Run>* out)
{
    constexpr qsizetype kMostNumbers = 64;
    constexpr char16_t kEscape = 0x1B;
    constexpr char16_t kCancel = 0x18;
    constexpr char16_t kSubstitute = 0x1A;
    constexpr char16_t kBell = 0x07;
    constexpr char16_t kStringEnd = 0x9C;

    if (c == kCancel || c == kSubstitute)
    {
        m_in = In::Text;
        return;
    }

    switch (m_in)
    {
    case In::Text:
        if (c == kEscape)
        {
            m_in = In::Escape;
        }
        else
        {
            text(c, out);
        }

        return;
    case In::Escape:
        return escape(c);
    case In::OneMore:
        m_in = In::Text;
        return;
    case In::Sequence:
        if (c == kEscape)
        {
            m_in = In::Escape;
            return;
        }

        if (c == u'\n')
        {
            m_in = In::Text;
            return text(c, out);
        } // it was never finished

        if (c >= u'@' && c <= u'~')
        {
            if (c == u'm')
            {
                style();
            }

            m_in = In::Text;
        }
        else if (m_numbers.size() < kMostNumbers)
        {
            m_numbers += c;
        }

        return;
    case In::String:
        if (c == kEscape)
        {
            m_in = In::StringEscape;
        }
        else if (c == kBell || c == kStringEnd)
        {
            m_in = In::Text;
        }
        else if (c == u'\n')
        {
            m_in = In::Text;
            text(c, out);
        } // it takes no more than its line

        return;
    case In::StringEscape:
        m_in = In::Text;

        if (c != u'\\')
        {
            escape(c);
        }

        return;
    }
}

void AnsiText::escape(QChar c)
{
    m_in = In::Text;

    if (c == u'[')
    {
        m_numbers.clear();
        m_in = In::Sequence;
    }
    else if (QStringView(u"]PX^_").contains(c))
    {
        m_in = In::String;
    }
    else if (QStringView(u" #%()*+-./").contains(c))
    {
        m_in = In::OneMore; // a character set
    }
}

void AnsiText::text(QChar c, QList<Run>* out)
{
    if (c == QChar(0x9B))
    {
        return escape(u'[');
    }

    if (c == QChar(0x9D) || c == QChar(0x90))
    {
        return escape(u']');
    }

    if (c == u'\r')
    {
        m_return = true;
        return;
    }

    if (c == u'\n')
    {
        m_return = false;
    }

    if (c != u'\n' && c != u'\t' && c.category() == QChar::Other_Control)
    {
        return;
    }

    if (!reorders(c))
    {
        put(c, out);
    }
}

void AnsiText::put(QChar c, QList<Run>* out)
{
    const bool again = m_return;
    m_return = false;

    if (again || out->isEmpty() || out->last().color != m_color || out->last().bold != m_bold)
    {
        out->append({ {}, m_color, m_bold, again });
    }

    out->last().text += c;
}

bool AnsiText::reorders(QChar c)
{
    return (c >= QChar(0x202A) && c <= QChar(0x202E)) || (c >= QChar(0x2066) && c <= QChar(0x2069));
}

void AnsiText::style()
{
    const QStringList numbers = m_numbers.split(u';');
    for (qsizetype i = 0; i < numbers.size(); ++i)
    {
        const int code = numbers[i].toInt(); // "" is 0

        if (code != 38 && code != 48)
        {
            set(code);
            continue;
        }

        const int kind = numbers.value(i + 1).toInt(); // a colour of 256, or any: shown plain

        if (code == 38)
        {
            m_color = kPlain;
        }

        if (code == 38 && kind == 5 && numbers.value(i + 2).toInt() < 16)
        {
            m_color = numbers.value(i + 2).toInt() % 8;
        }

        i += kind == 2 ? 4 : 2;
    }
}

void AnsiText::set(int code)
{
    if (code == 0)
    {
        m_color = kPlain;
        m_bold = false;
    }
    else if (code == 1)
    {
        m_bold = true;
    }
    else if (code == 22)
    {
        m_bold = false;
    }
    else if (code == 39)
    {
        m_color = kPlain;
    }
    else if (code >= 30 && code <= 37)
    {
        m_color = code - 30;
    }
    else if (code >= 90 && code <= 97)
    {
        m_color = code - 90;
    }
}

} // namespace updraft::fleet_ui
