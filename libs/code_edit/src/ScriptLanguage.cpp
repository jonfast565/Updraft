#include "updraft/code_edit/ScriptLanguage.h"

#include "updraft/code_edit/CodeLanguage.h"
#include "updraft/fleet/ScriptLanguages.h"

#include <QRegularExpression>
#include <QSet>

namespace updraft::code_edit
{

ScriptLanguage::ScriptLanguage(const QString& interpreter)
    : m_id(interpreter),
      m_lexer(fleet::ScriptLexer::forInterpreter(interpreter.toStdString()))
{}

std::vector<ScriptSpan> ScriptLanguage::line(std::u16string_view text, fleet::ScriptLexState* state) const
{
    return m_lexer ? m_lexer->line(text, state) : std::vector<ScriptSpan>();
}

QString ScriptLanguage::lineComment() const
{
    const auto* language = fleet::ScriptLanguages::find(m_id.toStdString());
    return language ? QString::fromStdString(language->lineComment) : QString();
}

// The language's own words and the longer ones already in the script.
CodeLanguage::Completions ScriptLanguage::complete(const QString& script, int position) const
{
    qsizetype at = position;

    while (at > 0 && (script[at - 1].isLetterOrNumber() || script[at - 1] == u'_'))
    {
        --at;
    }

    const QString prefix = script.mid(at, position - at);
    QSet<QString> words;

    if (m_lexer)
    {
        for (const auto* list : { &m_lexer->keywords(), &m_lexer->builtins() })
        {
            for (const std::string& w : *list)
            {
                words.insert(QString::fromStdString(w));
            }
        }
    }

    static const QRegularExpression name(QStringLiteral("[A-Za-z_][A-Za-z0-9_]{2,}"));
    for (auto it = name.globalMatch(script); it.hasNext();)
    {
        words.insert(it.next().captured());
    }

    words.remove(prefix);

    Completions completions
    {
        int(prefix.size()),
        {}
    };

    for (const QString& w : std::as_const(words))
    {
        if (w.startsWith(prefix, Qt::CaseInsensitive))
        {
            completions.words << w;
        }
    }

    completions.words.sort(Qt::CaseInsensitive);
    return completions;
}

} // namespace updraft::code_edit
