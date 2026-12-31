#include "updraft/fleet_forms/RuleHighlighter.h"

#include "updraft/base/Text.h"
#include "updraft/fleet_forms/RuleSpan.h"
#include "updraft/fleet_forms/RuleToken.h"
#include "updraft/qt_convert/QtBytes.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/rule_lang/ObjectDef.h"
#include "updraft/rule_lang/RuleLanguage.h"
#include "updraft/rule_lang/RuleSchema.h"
#include "updraft/rule_lang/Unit.h"
#include "updraft/ui_style/Theme.h"

#include <QGuiApplication>
#include <QTextDocument>

#include <algorithm>

namespace updraft::fleet_ui
{

using fleet::FieldType;
using fleet::RuleSchema;
using fleet::Token;

bool RuleHighlighter::isUnitWord(const std::string& w)
{
    for (const fleet::Unit& u : RuleSchema::sizeUnits())
    {
        if (u.name == w)
        {
            return true;
        }
    }

    for (const fleet::Unit& u : RuleSchema::durationUnits())
    {
        if (u.name == w)
        {
            return true;
        }
    }

    return false;
}

// Splits "product.acme.installed" into object / name / field spans, each coloured on its own.
void RuleHighlighter::pathSpans(const Token& t, QList<RuleSpan>* out)
{
    const std::vector<std::string> parts =
        base::Text::split(t.text, '.'); // word tokens are ASCII, so sizes are UTF-16 units too

    const auto hasName = [&](const fleet::ObjectDef& o)
    {
        return o.name == parts.front();
    };

    const auto object = std::find_if(RuleSchema::objects().cbegin(), RuleSchema::objects().cend(), hasName);

    if (object == RuleSchema::objects().cend())
    {
        out->append({ t.offset, t.length, RuleToken::Plain });
        return;
    }

    int at = t.offset;
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        const bool last = i == parts.size() - 1;

        const RuleToken kind = i == 0                     ? RuleToken::Object
                               : (object->keyed && !last) ? RuleToken::Name
                                                          : RuleToken::Field;
        if (!parts[i].empty())
        {
            out->append({ at, int(parts[i].size()), kind });
        }

        at += int(parts[i].size());

        if (!last)
        {
            out->append({ at, 1, RuleToken::Punct });
            ++at;
        }
    }
}

RuleHighlighter::RuleHighlighter(QTextDocument* doc)
    : QSyntaxHighlighter(doc)
{
    // The document's own revision counter only moves while undo is on; this one always does.
    // The highlighter reacts to a change before the document finishes announcing it, so the first pass can see old
    // results; once the change is complete, parse again and repaint the whole (small) document.
    const auto onContentsChanged = [this]
    {
        m_stale = true;

        if (m_repainting)
        {
            return;
        }

        m_repainting = true;
        rehighlight();
        m_repainting = false;
    };

    connect(doc, &QTextDocument::contentsChanged, this, onContentsChanged);
}

void RuleHighlighter::wordSpans(const Token& word, const Token* before, const std::vector<std::string>& keywords,
                                QList<RuleSpan>* out)
{
    const bool followsNumber =
        before && before->kind == Token::Number && before->offset + before->length + 1 >= word.offset;
    if (word.text == "contains" || word.text == "startswith")
    {
        out->append({ word.offset, word.length, RuleToken::Operator });
    }
    else if (std::ranges::find(keywords, word.text) != keywords.end())
    {
        out->append({ word.offset, word.length, RuleToken::Keyword });
    }
    else if (followsNumber && isUnitWord(word.text))
    {
        out->append({ word.offset, word.length, RuleToken::Unit });
    }
    else
    {
        pathSpans(word, out);
    }
}

QList<RuleSpan> RuleHighlighter::classify(const QString& text)
{
    const std::vector<Token> tokens = fleet::RuleLanguage::tokenize(text.toStdString());
    QList<RuleSpan> out;

    const std::vector<std::string> keywords = RuleSchema::keywords();
    for (size_t i = 0; i < tokens.size(); ++i)
    {
        const Token& token = tokens[i];
        switch (token.kind)
        {
        case Token::Comment:
            out.append({ token.offset, token.length, RuleToken::Comment });
            break;
        case Token::String:
            out.append({ token.offset, token.length, RuleToken::String });
            break;
        case Token::Number:
            out.append({ token.offset, token.length, RuleToken::Number });
            break;
        case Token::Version:
            out.append({ token.offset, token.length, RuleToken::Version });
            break;
        case Token::Op:
            out.append({ token.offset, token.length, RuleToken::Operator });
            break;
        case Token::LParen:
        case Token::RParen:
        case Token::Colon:
            out.append({ token.offset, token.length, RuleToken::Punct });
            break;
        case Token::Error:
            break;
        case Token::Word:
            wordSpans(token, i > 0 ? &tokens[i - 1] : nullptr, keywords, &out);
            break;
        }
    }

    return out;
}

QPalette RuleHighlighter::palette() const
{
    return m_dark ? QPalette(*m_dark ? QColor(0x10, 0x18, 0x27) : QColor(Qt::white)) : QGuiApplication::palette();
}

void RuleHighlighter::setDark(bool dark)
{
    if (m_dark == dark)
    {
        return;
    }

    m_dark = dark;
    rehighlight();
}

QTextCharFormat RuleHighlighter::formatFor(RuleToken kind) const
{
    const bool dark = ui_style::isDark(palette());

    QTextCharFormat format;
    const auto it = looks().constFind(kind);

    if (it == looks().constEnd())
    {
        return format;
    }

    format.setForeground(QColor(QLatin1String(dark ? it->dark : it->light)));

    if (it->bold)
    {
        format.setFontWeight(QFont::DemiBold);
    }

    format.setFontItalic(it->italic);
    return format;
}

const QMap<RuleToken, RuleHighlighter::TokenLook>& RuleHighlighter::looks()
{
    static const QMap<RuleToken, TokenLook> table =
    {
        {
            RuleToken::Keyword,
            { "#8b3fc4", "#c792ea", true, false }
        },
        {
            RuleToken::Object,
            { "#1d4ed8", "#82aaff", false, false }
        },
        {
            RuleToken::Name,
            { "#a16207", "#e5c07b", false, true }
        },
        {
            RuleToken::Field,
            { "#0f766e", "#5eead4", false, false }
        },
        {
            RuleToken::Operator,
            { "#c2410c", "#f78c6c", true, false }
        },
        {
            RuleToken::Number,
            { "#b45309", "#f6c177", false, false }
        },
        {
            RuleToken::Unit,
            { "#b45309", "#f6c177", true, false }
        },
        {
            RuleToken::String,
            { "#15803d", "#86d98f", false, false }
        },
        {
            RuleToken::Version,
            { "#b45309", "#f6c177", false, false }
        },
        {
            RuleToken::Comment,
            { "#6b7280", "#8b93a1", false, true }
        },
        {
            RuleToken::Punct,
            { "#6b7280", "#9aa3b2", false, false }
        },
    };

    return table;
}

void RuleHighlighter::analyze()
{
    if (!m_stale)
    {
        return;
    }

    m_stale = false;

    const QString text = document()->toPlainText();

    m_spans = classify(text);
    m_errors = fleet::RuleLanguage::parse(text.toStdString()).errors;
}

const std::vector<fleet::Diagnostic>& RuleHighlighter::diagnostics()
{
    analyze();
    return m_errors;
}

void RuleHighlighter::highlightBlock(const QString& line)
{
    analyze();

    const int base = currentBlock().position();
    const int end = base + int(line.size());

    for (const RuleSpan& s : m_spans)
    {
        if (s.offset + s.length <= base || s.offset >= end)
        {
            continue;
        }

        const int from = std::max(s.offset, base);
        const int to = std::min(s.offset + s.length, end);

        setFormat(from - base, to - from, formatFor(s.kind));
    }

    const auto style =
        m_dark ? QTextCharFormat::SingleUnderline : QTextCharFormat::WaveUnderline; // Qt Quick draws no waves
    const QColor danger = ui_style::toneColor(ui_style::Tone::Danger, palette());
    for (const fleet::Diagnostic& d : m_errors)
    {
        const int from = std::max(d.offset, base);
        const int to = std::min(d.offset + d.length, end);

        for (int i = from; i < to; ++i)
        {
            // keep the token colour, add the wavy underline
            QTextCharFormat textCharFormat = format(i - base);

            textCharFormat.setUnderlineStyle(style);
            textCharFormat.setUnderlineColor(danger);
            setFormat(i - base, 1, textCharFormat);
        }

        if (from == to && d.offset >= base && d.offset <= end && line.size() > 0)
        {
            // an error at the very end: mark the last character
            QTextCharFormat textCharFormat = format(int(line.size()) - 1);

            textCharFormat.setUnderlineStyle(style);
            textCharFormat.setUnderlineColor(danger);
            setFormat(int(line.size()) - 1, 1, textCharFormat);
        }
    }
}

} // namespace updraft::fleet_ui
