#pragma once
#include "updraft/fleet/AuditRecord.h"
#include "updraft/fleet_ui/LiveTimer.h"
#include "updraft/ui_style/EmptyState.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/QtFleetClient.h"

#include <QLabel>
#include <QStackedLayout>
#include <QTableWidget>
#include <QTimer>
#include <QWidget>

namespace updraft::fleet_ui {

// The fleet server's own record of admin actions (GET /admin/audit), newest first, with a line saying whose word it is:
// whoever runs the server can change it, so this can be wrong. Its text is shown as plain text only.
class UPDRAFT_FLEET_UI_EXPORT ServerRecordView : public QWidget {
    Q_OBJECT
public:
    static constexpr int kMaxRows = 500;
    explicit ServerRecordView(QWidget *parent = nullptr);
    void add(const fleet::AuditPage &page);   // entries that follow the ones shown
    void reset();
    void showProblem(const QString &title, const QString &text);   // in place of the table

    QTableWidget *table() const { return m_table; }
    QLabel *sourceLabel() const { return m_source; }
    QLabel *note() const { return m_note; }
    QString problem() const { return m_problem; }   // the title shown in place of the table; "" while it shows entries

protected:
    void changeEvent(QEvent *e) override;   // light <-> dark: tone colours are drawn again

private:
    void colour();
    void addRow(const fleet::AuditEntry &e);
    QLabel *m_source, *m_note;
    QTableWidget *m_table;
    ui_style::EmptyState *m_empty;
    QStackedLayout *m_stack;
    QString m_problem;
};

// Asks the server for the newest entries, then for what follows them. Runs only while the view is on screen.
class UPDRAFT_FLEET_UI_EXPORT ServerRecordWatcher : public QObject {
    Q_OBJECT
public:
    static constexpr int kPollMs = 10000;
    ServerRecordWatcher(QtFleetClient *client, ServerRecordView *view, QObject *parent = nullptr);
    void setActive(bool active);

private:
    void fetch();
    void show(int status, const QJsonObject &body);

    QtFleetClient *m_client;
    ServerRecordView *m_view;
    LiveTimer m_timer;
    QUrl m_server;              // whose record is shown: another server's starts from nothing
    qint64 m_after = -1;        // -1 = nothing shown yet
    bool m_active = false, m_inFlight = false;
    int m_generation = 0;       // answers from an earlier server are dropped
};

} // namespace updraft::fleet_ui
