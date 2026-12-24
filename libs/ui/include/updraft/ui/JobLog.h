#pragma once
#include "updraft/ui/Export.h"

#include <QPlainTextEdit>
#include <QToolButton>
#include <QWidget>

namespace updraft::ui {

// The steps of the last install, folded away until someone asks.
class UPDRAFT_UI_EXPORT JobLog : public QWidget {
    Q_OBJECT
public:
    explicit JobLog(QWidget *parent = nullptr);
    void add(int job, const QString &line);   // another job starts a new log
    QPlainTextEdit *view() const { return m_text; }
    QToolButton *toggle() const { return m_toggle; }
    QToolButton *copyButton() const { return m_copy; }

private:
    void refresh();
    QPlainTextEdit *m_text;
    QToolButton *m_toggle, *m_copy;
    QString m_last;
    int m_job = -1;
};

} // namespace updraft::ui
