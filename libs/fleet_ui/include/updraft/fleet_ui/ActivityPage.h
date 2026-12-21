#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/ServerRecordView.h"
#include "updraft/ui_style/Theme.h"

#include <QDateTime>
#include <QListWidget>
#include <QStackedLayout>
#include <QTabWidget>
#include <QWidget>

namespace updraft::fleet_ui {

// Two views side by side. "This session": what happened in this console since it started (connections, pushes sent, rules
// saved, refusals), newest first, in memory only. "Server record": what the server says every admin did.
class UPDRAFT_FLEET_UI_EXPORT ActivityPage : public QWidget {
    Q_OBJECT
public:
    static constexpr int kMaxEntries = 200;
    explicit ActivityPage(QWidget *parent = nullptr);
    void add(const QString &text, ui_style::Tone tone, const QDateTime &when = QDateTime::currentDateTime());
    int count() const { return m_list->count(); }
    QListWidget *list() const { return m_list; }
    QTabWidget *tabs() const { return m_tabs; }
    ServerRecordView *record() const { return m_record; }

signals:
    void recordShown(bool shown);   // the server record came on screen, or left it

protected:
    void showEvent(QShowEvent *e) override;
    void hideEvent(QHideEvent *e) override;

private:
    QListWidget *m_list;
    QStackedLayout *m_stack;
    QTabWidget *m_tabs;
    ServerRecordView *m_record;
};

} // namespace updraft::fleet_ui
