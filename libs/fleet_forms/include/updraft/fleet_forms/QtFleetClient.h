// +--------------------------------------------------------------------------------------------------+
// | File:        QtFleetClient.h                                                                     |
// | Description: The fleet client for the console: fleet_client::FleetClient on Qt's network, with   |
// |              its listener turned into signals and its JSON into QJson.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_client/FleetClient.h"
#include "updraft/fleet_client/SignIn.h"
#include "updraft/fleet_forms/Export.h"
#include "updraft/io/QtNetwork.h"
#include "updraft/ui_style/Working.h"

#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QUrl>

#include <functional>
#include <optional>

namespace updraft::fleet_ui
{

// The fleet client for the console: fleet_client::FleetClient on Qt's network, with its listener turned
// into signals and its JSON into QJson. Lives on the GUI thread.
class UPDRAFT_FLEET_FORMS_EXPORT QtFleetClient : public QObject
{
    Q_OBJECT
public:
    using Callback = std::function<void(int status, const QJsonObject& body)>;

    explicit QtFleetClient(QObject* parent = nullptr);
    ~QtFleetClient() override;

    // https, or http to localhost (tests, local servers). Returns an empty string when accepted, else why not.
    // Nobody is signed in there then.
    QString setServer(const QUrl& base);
    QString setSession(const QUrl& base, const fleet_client::Session& session); // the same, signed in

    const std::string& token() const { return m_client.token(); }

    std::unique_ptr<fleet_client::SignIn> newSignIn(); // on this client's network; must not outlive it
    static fleet_client::Session sessionOf(const QJsonObject& answer);

    bool configured() const { return m_client.configured(); }

    QUrl server() const { return QUrl(QString::fromStdString(m_client.server())); }

    void startPolling(int intervalMs = 15000) { m_client.startPolling(std::chrono::milliseconds(intervalMs)); }

    void stopPolling() { m_client.stopPolling(); }

    void refresh(); // somebody asked for it, or changed something

    bool settled() const { return m_client.settled(); } // no list is being asked for, or due

    // Every answer to a request, before anyone else sees it: opens what is encrypted (PrivateScripts).
    using Reader = std::function<base::Json(const std::string& path, base::Json answer)>;

    void setReader(Reader reader) { m_reader = std::move(reader); }

    // A machine's keys as far as somebody vouched for them (certs::EnrolledMachine::keys), for what it approved; empty
    // = nobody did.
    using MachineKeys = std::function<std::vector<std::string>(const std::string& machine)>;

    void setMachineKeys(MachineKeys keys) { m_machineKeys = std::move(keys); }

    std::vector<std::string> machineKeys(const QString& machine) const
    {
        return m_machineKeys ? m_machineKeys(machine.toStdString()) : std::vector<std::string>();
    }

    // Whether automation approved a script, by its approved envelope (sealed_script::PageReader::automatic); without
    // anybody who can tell, none is.
    using Automatic = std::function<bool(const std::string& command, const base::Json& envelope)>;

    void setAutomatic(Automatic automatic) { m_automatic = std::move(automatic); }

    bool automatic(const std::string& command, const base::Json& envelope) const
    {
        return m_automatic && m_automatic(command, envelope);
    }

    // GET, with the answer as the std libraries take it (results::Collector).
    void get(const std::string& path, fleet_client::FleetClient::Callback done);
    void request(const QByteArray& method, const QString& path, const QByteArray& body, Callback done);
    // Asks for a second factor when a request was refused only for want of one, and says whether the server has it now.
    // The request is then sent once more.
    using Confirm = std::function<void(std::function<void(bool)> then)>;

    void setConfirm(Confirm confirm) { m_confirm = std::move(confirm); }

    void poll(const QString& path, Callback done); // a GET made by a timer: it does not keep the session alive
    // A topic of the live channel changed (fleet_client::FleetClient::watch); LiveTimer is the way to use it from a
    // view.
    quint64 watch(const QStringList& topics, std::function<void()> changed);

    void unwatch(quint64 id) { m_client.unwatch(id); }

    bool live() const { return m_client.live(); }

    QString transport() const; // "websocket", "sse", "poll", or "" without a line

    void noteActivity() { m_client.noteActivity(); } // someone is using the console

    // Each list is turned into Qt's JSON once and kept until the next answer: with many machines that is what takes
    // time.
    QJsonArray machines() const;                  // GET /admin/machines
    QJsonObject machine(const QString& id) const; // one of them, {} = not listed

    quint64 round() const { return m_round; } // another number when the machines are others

    QJsonObject compliance() const;     // GET /admin/compliance
    QJsonObject fleet() const;          // GET /admin/fleet (per product versions, failures, rollouts)
    QJsonArray commands() const;        // GET /admin/commands
    QJsonObject commandsAnswer() const; // ...with what else it says ("kept_days")

    quint64 converted() const { return m_converted; } // how many lists were turned into Qt's JSON so far

    bool connected() const { return m_client.connected(); }

    QString problem() const { return QString::fromStdString(m_client.problem()); } // "" when connected or never tried

    QDateTime updated() const;

signals:
    void machinesChanged();
    void complianceChanged();
    void fleetChanged();
    void commandsChanged();
    void connectionChanged(bool connected, const QString& problem);
    void liveChanged(bool live); // whether the server says by itself what changed
    void keysChanged(
        bool
            given); // encrypted output that did not open before may open now: a key was given, or a machine vouched for
    void keyWanted();                      // a view has output that needs the approval key
    void sessionEnded(const QString& why); // someone has to sign in again; polling has stopped

private:
    fleet_client::FleetClient::Listener listener();

    base::Json opened(const std::string& path, int status, const base::Json& answer) const
    {
        return m_reader && status == 200 ? m_reader(path, answer) : answer;
    }

    Reader m_reader;
    template <typename T>
    T kept(std::optional<T>& in, const base::Json& from) const;
    mutable std::optional<QJsonArray> m_machines;
    mutable std::optional<QJsonArray> m_commands;
    mutable std::optional<QJsonObject> m_compliance;
    mutable std::optional<QJsonObject> m_fleet;
    mutable QHash<QString, int> m_rowOf; // of m_machines, by id
    mutable quint64 m_converted = 0;
    quint64 m_round = 0;
    MachineKeys m_machineKeys;
    Automatic m_automatic;
    Confirm m_confirm;
    void send(const QByteArray& method, const QString& path, const QByteArray& body, Callback done, bool again);

    QTimer m_looks; // whether a refresh has ended
    ui_style::Working::Mark m_refreshing;
    io::QtNetwork m_net; // before the client, which sends on it
    fleet_client::FleetClient m_client;
};

} // namespace updraft::fleet_ui
