#include "updraft/code_edit/ScriptHighlighter.h"

#include "updraft/code_edit/ScriptLineData.h"
#include "updraft/ui_style/Theme.h"

#include <QFont>
#include <QGuiApplication>
#include <QMap>
#include <QTextBlock>

namespace updraft::code_edit
{

using T = ScriptToken;

std::u16string_view ScriptHighlighter::view(const QString& s)
{
    return { reinterpret_cast<const char16_t*>(s.utf16()), std::size_t(s.size()) };
}

ScriptHighlighter::ScriptHighlighter(QTextDocument* doc)
    : QSyntaxHighlighter(doc)
{}

void ScriptHighlighter::setInterpreter(const QString& interpreter)
{
    if (interpreter != this->interpreter())
    {
        setLanguage(std::make_shared<ScriptLanguage>(interpreter));
    }
}

void ScriptHighlighter::setLanguage(std::shared_ptr<const CodeLanguage> language)
{
    m_language = std::move(language);
    rehighlight();
}

QTextCharFormat ScriptHighlighter::formatFor(ScriptToken kind, const QPalette& palette)
{
    return formatFor(kind, ui_style::isDark(palette));
}

void ScriptHighlighter::setDark(bool dark)
{
    if (m_dark == dark)
    {
        return;
    }

    m_dark = dark;
    rehighlight();
}

QTextCharFormat ScriptHighlighter::formatFor(ScriptToken kind, bool dark)
{
    struct C
    {
        const char* light;
        const char* dark;
        bool bold;
        bool italic;
    };

    static const QMap<ScriptToken, C> table =
    {
        {
            T::Keyword,
            { "#8b3fc4", "#c792ea", true, false }
        },
        {
            T::Builtin,
            { "#1d4ed8", "#82aaff", false, false }
        },
        {
            T::Variable,
            { "#0f766e", "#5eead4", false, false }
        },
        {
            T::String,
            { "#15803d", "#86d98f", false, false }
        },
        {
            T::Number,
            { "#b45309", "#f6c177", false, false }
        },
        {
            T::Comment,
            { "#6b7280", "#8b93a1", false, true }
        },
        {
            T::Operator,
            { "#c2410c", "#f78c6c", true, false }
        },
        {
            T::Name,
            { "#a16207", "#e5c07b", false, true }
        },
    };

    QTextCharFormat format;
    const auto it = table.constFind(kind);

    if (it == table.constEnd())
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

// The block state is a digest of what the line leaves open (which here-document, which quote), so that a change there
// redraws the lines below and a change elsewhere does not.
void ScriptHighlighter::highlightBlock(const QString& line)
{
    setCurrentBlockState(0);
    setCurrentBlockUserData(nullptr);

    if (!m_language)
    {
        return;
    }

    auto data = std::make_unique<ScriptLineData>();

    if (const auto* before = static_cast<ScriptLineData*>(currentBlock().previous().userData()))
    {
        data->after = before->after;
    }

    data->spans = m_language->line(view(line), &data->after);
    colour(data->spans, m_dark.value_or(ui_style::isDark(QGuiApplication::palette())));
    setCurrentBlockState(int(data->after.hash() & 0x7fffffffu));
    setCurrentBlockUserData(data.release());
}

// Drawing a line takes the square of its runs of colour: neighbours alike are one, and a line of a minified script is
// plain from some point on.
void ScriptHighlighter::colour(const std::vector<ScriptSpan>& spans, bool dark)
{
    int runs = 0;
    for (std::size_t i = 0; i < spans.size() && runs < kMaxRuns; ++runs)
    {
        const ScriptSpan& first = spans[i];
        int end = first.offset + first.length;

        for (++i; i < spans.size() && spans[i].kind == first.kind && spans[i].offset == end; ++i)
        {
            end += spans[i].length;
        }

        setFormat(first.offset, end - first.offset, formatFor(first.kind, dark));
    }
}

QList<QList<ScriptSpan>> ScriptHighlighter::classify(const QString& interpreter, const QString& text)
{
    const fleet::ScriptLexer* lexer = fleet::ScriptLexer::forInterpreter(interpreter.toStdString());
    QList<QList<ScriptSpan>> out;

    if (!lexer)
    {
        return QList<QList<ScriptSpan>>(text.count(u'\n') + 1);
    }

    for (const auto& line : lexer->script(view(text)))
    {
        out.append(QList<ScriptSpan>(line.begin(), line.end()));
    }

    return out;
}

} // namespace updraft::code_edit
