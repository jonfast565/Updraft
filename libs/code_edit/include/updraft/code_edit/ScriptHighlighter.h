// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptHighlighter.h                                                                 |
// | Description: Colours a script's text for the language it is written in, line by line, by its     |
// |              CodeLanguage.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/code_edit/CodeLanguage.h"
#include "updraft/code_edit/Export.h"
#include "updraft/code_edit/ScriptLanguage.h"

#include <QList>
#include <QPalette>
#include <QSyntaxHighlighter>
#include <QTextBlockUserData>
#include <QTextCharFormat>
#include <QTextDocument>

#include <memory>
#include <optional>

namespace updraft::code_edit
{

// Colours a script's text for the language it is written in, line by line, by its CodeLanguage. Nothing is run.
class UPDRAFT_CODE_EDIT_EXPORT ScriptHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT
public:
    explicit ScriptHighlighter(QTextDocument* doc);
    void setLanguage(std::shared_ptr<const CodeLanguage> language);

    const CodeLanguage* language() const { return m_language.get(); } // nullptr: plain text

    void setInterpreter(const QString& interpreter); // a language of the fleet's scripts

    QString interpreter() const { return m_language ? m_language->id() : QString(); }

    // The spans of a whole script, line by line (offsets are within each line); for tests and for tooling.
    static QList<QList<ScriptSpan>> classify(const QString& interpreter, const QString& text);
    static QTextCharFormat formatFor(ScriptToken kind, const QPalette& palette);
    static QTextCharFormat formatFor(ScriptToken kind, bool dark);
    void setDark(bool dark); // otherwise as the application's palette is

protected:
    void highlightBlock(const QString& line) override;

private:
    static constexpr int kMaxRuns = 400;

    static std::u16string_view view(const QString& s);

    void colour(const std::vector<ScriptSpan>& spans, bool dark);
    std::shared_ptr<const CodeLanguage> m_language;
    std::optional<bool> m_dark;
};

} // namespace updraft::code_edit
