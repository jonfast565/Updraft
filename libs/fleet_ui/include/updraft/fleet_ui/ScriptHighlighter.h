#pragma once
#include "updraft/fleet/ScriptLexer.h"
#include "updraft/fleet_ui/Export.h"

#include <QList>
#include <QPalette>
#include <QSyntaxHighlighter>
#include <QTextBlockUserData>
#include <QTextCharFormat>

#include <optional>

namespace updraft::fleet_ui {

using fleet::ScriptSpan;
using fleet::ScriptToken;

// What the highlighter knows about one line: how it was split, and what the next line starts inside of.
class ScriptLineData : public QTextBlockUserData {
public:
    fleet::ScriptLexState after;
    std::vector<ScriptSpan> spans;
    ScriptToken at(int column) const;
};

// Colours a script's text for the language it is written in, line by line, with fleet::ScriptLexer's tables. Nothing is run.
class UPDRAFT_FLEET_UI_EXPORT ScriptHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit ScriptHighlighter(QTextDocument *doc);
    void setInterpreter(const QString &interpreter);
    QString interpreter() const { return m_interpreter; }
    // The spans of a whole script, line by line (offsets are within each line); for tests and for tooling.
    static QList<QList<ScriptSpan>> classify(const QString &interpreter, const QString &text);
    static QTextCharFormat formatFor(ScriptToken kind, const QPalette &palette);
    static QTextCharFormat formatFor(ScriptToken kind, bool dark);
    void setDark(bool dark);              // otherwise as the application's palette is

protected:
    void highlightBlock(const QString &line) override;

private:
    static constexpr int kMaxRuns = 400;
    void colour(const std::vector<ScriptSpan> &spans, bool dark);
    QString m_interpreter;
    std::optional<bool> m_dark;
    const fleet::ScriptLexer *m_lexer = nullptr;
};

} // namespace updraft::fleet_ui
