#pragma once
#include "updraft/fleet_ui/LiveTimer.h"
#include "updraft/fleet_ui/OutputFeed.h"
#include "updraft/fleet_ui/RowsModel.h"
#include "updraft/ui_style/Theme.h"

namespace updraft::fleet_ui {

class ConsoleCore;

// How one command went on each of its machines, and what the chosen one printed, for as long as it is looked at.
class UPDRAFT_FLEET_UI_EXPORT CommandOutput : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by the desk of a page")
    Q_PROPERTY(updraft::fleet_ui::RowsModel *machines READ machines CONSTANT FINAL)   // text, line, tone
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::OutputFeed *feed READ feed CONSTANT FINAL)
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL)                         // of the chosen one: exit code, checks, signers
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)                         // in place of the machines
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
public:
    enum State { Shown, Loading, Empty, Failed };
    Q_ENUM(State)
    static constexpr int kPollMs = 3000;
    explicit CommandOutput(ConsoleCore *core, QObject *parent = nullptr);
    void watch(const QString &command);                                               // "" stops
    QString command() const { return m_command; }
    QJsonArray results() const { return m_results; }                                  // GET /admin/commands/<id>/machines

    static bool has(const QString &action);                                           // a command that leaves something to read
    static ui_style::Tone toneOf(const QJsonObject &result);
    static QString aboutText(const QJsonObject &result, const fleet::CommandKeys &keys);

    RowsModel *machines() { return &m_machines; }
    QString chosen() const { return m_feed.machine(); }
    void choose(const QString &machine);
    OutputFeed *feed() { return &m_feed; }
    QString about() const;
    int state() const;
    QString title() const;
    QString words() const;
    Q_INVOKABLE void retry() { poll(); }

signals:
    void changed();

private:
    QJsonObject result() const;
    void poll();
    void take(int status, const QJsonObject &body);
    void rebuild();

    ConsoleCore *m_core;
    LiveTimer m_timer;
    OutputFeed m_feed;
    RowsModel m_machines;
    QString m_command, m_problem, m_removed;
    QJsonArray m_results;
    bool m_known = false;
    int m_generation = 0;
};

} // namespace updraft::fleet_ui
