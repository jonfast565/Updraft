#pragma once
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet_ui/Export.h"

#include <QCompleter>
#include <QPalette>
#include <QPlainTextEdit>
#include <QSyntaxHighlighter>

namespace updraft::fleet_ui {

enum class RuleToken { Plain, Keyword, Object, Name, Field, Operator, Number, Unit, String, Version, Comment, Punct };

struct RuleSpan {
    int offset, length;
    RuleToken kind;
    friend bool operator==(const RuleSpan &a, const RuleSpan &b) { return a.offset == b.offset && a.length == b.length && a.kind == b.kind; }
};

// Colours the rule language from the schema: keywords, the object and field of a path, operators, values and units, and
// underlines what the strict parser rejects. The parse runs once per document revision, not once per line.
class UPDRAFT_FLEET_UI_EXPORT RuleHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit RuleHighlighter(QTextDocument *doc);
    void setConditionOnly();   // the text is one condition, not rules
    void setDark(bool dark);   // for a Qt Quick text, which does not follow the application's palette
    static QList<RuleSpan> classify(const QString &text);
    const std::vector<fleet::Diagnostic> &diagnostics();
    QTextCharFormat formatFor(RuleToken kind) const;

protected:
    void highlightBlock(const QString &line) override;

private:
    void analyze();
    QPalette palette() const;
    std::optional<bool> m_dark;
    bool m_stale = true, m_repainting = false, m_conditionOnly = false;
    QList<RuleSpan> m_spans;
    std::vector<fleet::Diagnostic> m_errors;
};

// The text box of the rule editor: highlighting, error tooltips and schema completion (Ctrl+Space, or as you type).
class UPDRAFT_FLEET_UI_EXPORT RuleTextEdit : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit RuleTextEdit(QWidget *parent = nullptr);
    // One line holding one condition, to search with: Return sends submitted(), and a pasted line break becomes a space.
    void setConditionOnly();
    RuleHighlighter *highlighter() const { return m_highlighter; }
    QCompleter *completer() const { return m_completer; }
    void showCompletions(bool force);   // offers what the grammar allows at the cursor

    // Where the document currently has a problem: text for the status line under the box ("" when it parses).
    QString problemSummary() const;

signals:
    void submitted();

protected:
    void keyPressEvent(QKeyEvent *e) override;
    bool event(QEvent *e) override;
    void insertFromMimeData(const QMimeData *source) override;

private:
    void insertCompletion(const QString &item);
    RuleHighlighter *m_highlighter;
    QCompleter *m_completer;
    int m_prefixLength = 0;
    bool m_conditionOnly = false;
};

} // namespace updraft::fleet_ui
