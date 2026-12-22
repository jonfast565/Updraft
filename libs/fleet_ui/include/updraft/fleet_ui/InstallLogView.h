#pragma once
#include "updraft/fleet_ui/LiveTimer.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/OutputPane.h"

#include <QJsonArray>
#include <QLabel>
#include <QTableWidget>
#include <QTimer>
#include <QWidget>

namespace updraft::fleet_ui {

// One machine's recent installs (agents with report.install_logs), and the chosen one's log as it streams in.
class UPDRAFT_FLEET_UI_EXPORT InstallLogView : public QWidget {
    Q_OBJECT
public:
    explicit InstallLogView(QWidget *parent = nullptr);
    void setInstalls(const QJsonArray &installs);   // GET /admin/machines/<id>/installs "installs", newest first
    void clearLog();
    void appendChunks(const QJsonArray &chunks);
    void setState(bool final, bool truncated, const QString &removed = {});   // removed: RemovedText::note
    void setKept(const QString &text);   // RemovedText::kept: how far back the list goes, "" = no limit
    QString selectedLog() const;

    static QString stateText(const QString &state);   // "Installing", "Installed", "Failed", "Rolled back"

    QTableWidget *installs() const { return m_installs; }
    OutputPane *log() const { return m_log; }
    QLabel *note() const { return m_note; }

signals:
    void logSelected(const QString &log);

private:
    QTableWidget *m_installs;
    OutputPane *m_log;
    QLabel *m_note;
};

// Polls the server for the chosen machine's installs and the selected install's log, from where the last page ended.
class UPDRAFT_FLEET_UI_EXPORT InstallLogWatcher : public QObject {
    Q_OBJECT
public:
    static constexpr int kPollMs = 3000;
    InstallLogWatcher(QtFleetClient *client, InstallLogView *view, QObject *parent = nullptr);
    void watch(const QString &machine);   // "" stops

private:
    void poll();
    void fetchInstalls();
    void fetchLog();
    void chooseLog(const QString &log);

    QtFleetClient *m_client;
    InstallLogView *m_view;
    LiveTimer m_timer;
    QString m_machine, m_log;
    qint64 m_after = 0;
    bool m_final = false, m_inFlight = false;
    int m_generation = 0;
};

} // namespace updraft::fleet_ui
