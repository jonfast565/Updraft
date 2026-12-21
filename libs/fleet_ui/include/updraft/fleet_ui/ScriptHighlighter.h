#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QList>
#include <QPalette>
#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>

namespace updraft::fleet_ui {

enum class ScriptToken { Plain, Keyword, Builtin, Variable, String, Number, Comment, Operator, Name };

struct ScriptSpan {
    int offset, length;
    ScriptToken kind;
    friend bool operator==(const ScriptSpan &a, const ScriptSpan &b) { return a.offset == b.offset && a.length == b.length && a.kind == b.kind; }
};

// One language as a table of rules: a pattern and the kind it colours. At each position the rule that matches
// soonest wins, and the earlier rule on a tie, so a quote inside a comment or a # inside a string colours as the
// thing around it. A language may also have one multi-line form (PowerShell <# #>, Python """).
class UPDRAFT_FLEET_UI_EXPORT ScriptLanguage {
public:
    struct Rule {
        const char *pattern;
        ScriptToken kind;
    };
    struct Definition {
        const char *name;
        QList<const char *> interpreters;   // the run-script interpreter names that use it
        bool ignoreCase;
        QList<Rule> rules;
        const char *blockOpen, *blockClose;   // "" when there is none
        ScriptToken blockKind;
    };

    explicit ScriptLanguage(const Definition &def);
    static const ScriptLanguage *forInterpreter(const QString &interpreter);   // nullptr when it has no rules
    static const QList<ScriptLanguage> &all();
    QString name() const { return QString::fromLatin1(m_def.name); }
    bool handles(const QString &interpreter) const;
    // The spans of one line. `inBlock` says whether the line starts inside a multi-line form, and whether it ends inside one.
    QList<ScriptSpan> classify(const QString &line, bool *inBlock) const;

private:
    int nextBlock(const QString &line, int from, bool *closed, int *length) const;
    Definition m_def;
    QList<QRegularExpression> m_rules;
};

// Colours a run-script body for the interpreter it was written for (read-only text in the console; nothing is run).
class UPDRAFT_FLEET_UI_EXPORT ScriptHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit ScriptHighlighter(QTextDocument *doc);
    void setInterpreter(const QString &interpreter);
    QString interpreter() const { return m_interpreter; }
    // The spans of a whole script, line by line (offsets are within each line); for tests and for tooling.
    static QList<QList<ScriptSpan>> classify(const QString &interpreter, const QString &text);
    static QTextCharFormat formatFor(ScriptToken kind, const QPalette &palette);

protected:
    void highlightBlock(const QString &line) override;

private:
    QString m_interpreter;
    const ScriptLanguage *m_language = nullptr;
};

} // namespace updraft::fleet_ui
