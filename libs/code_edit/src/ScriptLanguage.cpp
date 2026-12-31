#include "updraft/code_edit/ScriptLanguage.h"

#include "updraft/code_edit/CodeLanguage.h"
#include "updraft/script_text/ScriptLanguages.h"

#include <QRegularExpression>
#include <QSet>

#include <utility>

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

void ScriptLanguage::addWords(const std::vector<std::string>& list, QSet<QString>* words)
{
    for (const std::string& word : list)
    {
        words->insert(QString::fromStdString(word));
    }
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
        addWords(m_lexer->keywords(), &words);
        addWords(m_lexer->builtins(), &words);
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

    for (const QString& word : std::as_const(words))
    {
        if (word.startsWith(prefix, Qt::CaseInsensitive))
        {
            completions.words << word;
        }
    }

    completions.words.sort(Qt::CaseInsensitive);
    return completions;
}

} // namespace updraft::code_edit
