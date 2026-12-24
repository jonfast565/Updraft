#pragma once
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/RuleHighlighter.h"

#include <QCompleter>
#include <QPalette>
#include <QPlainTextEdit>
#include <QSyntaxHighlighter>

namespace updraft::fleet_ui {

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
