// +--------------------------------------------------------------------------------------------------+
// | File:        ServerCalls.h                                                                       |
// | Description: The console's plain requests to the fleet server: what it knows of machines, and    |
// |              changes that nobody approves.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/ui_style/Theme.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

namespace updraft::fleet_ui
{

class QtFleetClient;
class SessionController;

// The console's plain requests to the fleet server: what it knows of machines, and changes that nobody approves.
class UPDRAFT_CONSOLE_CORE_EXPORT ServerCalls : public QObject
{
    Q_OBJECT
public:
    ServerCalls(QtFleetClient* client, SessionController* session, QObject* parent = nullptr);

    QJsonObject machineById(const QString& id) const;
    QString whyNotForget() const; // "" for an admin
    static QString forgetQuestion(const QStringList& names);
    void forget(const QStringList& machines); // for good; the window has asked
    using Found = std::function<void(const QString& problem, const QStringList& ids, int undetermined)>;
    void findMachines(const QString& where, Found done); // a condition in the rule language
    // What the server has on one machine: GET /admin/machines/<id>, then the history of each metric.
    void loadMachine(const QString& id, std::function<void(const QJsonObject&)> detail,
                     std::function<void(const QString& metric, const QJsonArray& points)> history,
                     std::function<void()> failed);
    void loadFacts(
        std::function<void(const QJsonArray& machines)> done); // every machine, with what it reported about itself
    void loadComplianceHistory(const QString& rule,
                               std::function<void(const QJsonArray& days)> done); // "" = all rules together

    // A change on the server, then a refresh or the reason why not.
    void send(const QByteArray& method, const QString& path, const QJsonObject& body, const QString& done);
    // The same for several machines (path + id), and one notice when all have answered: "Forgot 2 of 3. Lobby: ...".
    void sendEach(const QByteArray& method, const QString& path, const QStringList& machines, const QJsonObject& body,
                  const QString& verb, const QString& after = {});
    static QString refusal(int status, const QJsonObject& answer);

signals:
    void notice(const QString& text, updraft::ui_style::Tone tone);
    void touched(); // what is shown about a machine may be out of date

private:
    QtFleetClient* m_client;
    SessionController* m_session;
};

} // namespace updraft::fleet_ui
