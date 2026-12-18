#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/ui_style/Theme.h"

#include <QDateTime>
#include <QListWidget>
#include <QStackedLayout>
#include <QWidget>

namespace updraft::fleet_ui {

// What happened in this console session: connections, pushes sent, rules saved, refusals. Newest first, kept in memory
// only (the server's command list is the durable record).
class UPDRAFT_FLEET_UI_EXPORT ActivityPage : public QWidget {
    Q_OBJECT
public:
    static constexpr int kMaxEntries = 200;
    explicit ActivityPage(QWidget *parent = nullptr);
    void add(const QString &text, ui_style::Tone tone, const QDateTime &when = QDateTime::currentDateTime());
    int count() const { return m_list->count(); }
    QListWidget *list() const { return m_list; }

private:
    QListWidget *m_list;
    QStackedLayout *m_stack;
};

} // namespace updraft::fleet_ui
