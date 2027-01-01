// +--------------------------------------------------------------------------------------------------+
// | File:        TransfersDesk.h                                                                     |
// | Description: What machines do with files, without a session: all of them, one, or those of one   |
// |              command.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/LiveTimer.h"
#include "updraft/session_ui/Export.h"
#include "updraft/session_ui/GotFiles.h"
#include "updraft/session_ui/TransferBoard.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>

namespace updraft::fleet_ui
{

class ConsoleCore;

// What machines do with files, without a session: all of them, one, or those of one command. The fleet server says
// which machines have something and how far each is; what it is comes from a letter that only the keys saved here open.
// It asks only while it is on screen.
class UPDRAFT_SESSION_UI_EXPORT TransfersDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by the page's model")
    Q_PROPERTY(updraft::fleet_ui::TransferBoard* board READ board CONSTANT FINAL)
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString emptyTitle READ emptyTitle NOTIFY changed FINAL) // in place of the rows
    Q_PROPERTY(QString emptyWords READ emptyWords NOTIFY changed FINAL)
    Q_PROPERTY(bool mayAdd READ mayAdd NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::GotFiles* got READ got CONSTANT FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL) // the role doesn't allow changes
public:
    enum State
    {
        Shown,
        Loading,
        Empty,
        Failed
    };
    Q_ENUM(State)

    static constexpr int kPollMs = 5000;

    explicit TransfersDesk(ConsoleCore* core, QObject* parent = nullptr);

    TransferBoard* board() { return &m_board; }

    int state() const;
    QString emptyTitle() const;
    QString emptyWords() const;
    QString whyNot() const;

    void setShown(bool on);
    void empty(); // somebody else signs in: nothing of it stays
    void onlyMachines(const QStringList& machines);
    void onlyCommand(const QJsonObject& command); // as the server lists it

    bool mayAdd() const { return m_limit == Limit::None; }

    GotFiles* got() { return &m_got; }

    Q_INVOKABLE void add(); // one more operation: the form

    Q_INVOKABLE void retry() { poll(); }

signals:
    void changed();

private:
    enum class Limit
    {
        None,
        Machines,
        Command
    };

    bool nobody() const;
    void poll();
    void take(int status, const QJsonObject& body);
    void takeResults(int status, const QJsonObject& body);
    void restart(); // with another limit
    void rebuild();
    void fetch(const QString& machine);
    void takeQueue(const QString& machine, const QJsonObject& body);
    void onAsked(const QString& machine, const files::Listed& one, int what);
    TransferBoard::Machine machineOf(const QString& id) const;
    void sayResult(TransferBoard::Machine* machine) const; // of the command, where the queue has nothing on it
    QStringList shown() const;
    static double far(const QJsonObject& said); // -1: not known

    ConsoleCore* m_core;
    LiveTimer m_timer;
    TransferBoard m_board;
    GotFiles m_got;
    Limit m_limit = Limit::None;
    QString m_only; // the command
    QStringList m_machines;
    QJsonObject m_command;
    QHash<QString, QJsonObject> m_queues;  // by machine
    QHash<QString, QJsonObject> m_results; // of the command, by machine
    QHash<QString, QString> m_read;        // of which report its operations are, by machine
    QHash<QString, int> m_more;            // operations that the letter leaves out
    QHash<QString, QString> m_closed;      // why they can't be read
    QString m_problem;
    quint64 m_round = 0;
    bool m_known = false;
    bool m_onScreen = false;
};

} // namespace updraft::fleet_ui
