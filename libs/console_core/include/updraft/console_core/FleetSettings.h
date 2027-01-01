// +--------------------------------------------------------------------------------------------------+
// | File:        FleetSettings.h                                                                     |
// | Description: The settings the fleet makes for its machines, layer by layer, as the server has    |
// |              them; and what waits there for a person's signature.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/keys/MachineDesk.h"
#include "updraft/model/SystemReport.h"
#include "updraft/ui_style/Theme.h"

#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <map>
#include <vector>

namespace updraft::fleet_ui
{

// The settings the fleet makes for its machines, layer by layer, as the server has them; and what waits there for a
// person's signature.
class UPDRAFT_CONSOLE_CORE_EXPORT FleetSettings : public QObject
{
    Q_OBJECT
public:
    // "fleet" with no name, "category" (its tag, "role.kiosk"), "group", "machine", and "machines" for several of them
    // at once (their ids with commas between; the server knows only each of them). What comes later wins: all
    // machines, the categories and then the groups in their order, the single machine.
    struct Place
    {
        QString scope = QStringLiteral("fleet");
        QString name;
        bool operator==(const Place&) const = default;
    };

    struct Layer
    {
        Place place;
        base::Json settings = base::Json::Object{};
        QString by;
    };

    using Done = std::function<void(const QString& why)>; // "" when it was taken
    using Waiting = std::vector<keys::MachineDesk::Waiting>;

    explicit FleetSettings(QtFleetClient* client, QObject* parent = nullptr)
        : QObject(parent),
          m_client(client)
    {}

    enum class By
    {
        Person,
        Timer
    }; // a timer's question keeps nobody signed in, and is quiet when it fails

    void load() { load(By::Person); }

    void load(By by);
    void empty(); // somebody else signs in

    bool known() const { return m_known; } // the server has answered

    const QString& problem() const { return m_problem; } // why the last answer brought nothing

    const std::vector<Layer>& layers() const { return m_layers; }

    static Place placeOf(const QStringList& machines); // one, or several
    static QStringList machinesOf(const Place& p);     // none: it is no single machines
    base::Json settingsOf(const Place& p) const; // an empty object when that layer says nothing; of several machines
                                                 // what is the same on all
    bool differs(const Place& p, std::string_view path) const; // several machines, and not all have the same
    QStringList groups() const;                                // in the order they apply
    SystemReport::States
    statesOf(const QString& machine) const; // how those of the operating system stand there; empty = it didn't say

    int waitingCount() const { return m_waiting; }

    // null: this layer says nothing about it any more. `heard`: whoever asked says a refusal itself.
    void set(const Place& p, const QString& path, const base::Json& value, Done heard = {});
    void setOrder(const QStringList& groups);

    // One machine as the server knows it: GET /admin/machine-settings/machines/<id>. `machineLoaded` when it is there.
    void loadMachine(const QString& id, By by = By::Person);
    // For a change to what is there: a list is written back whole, so it is asked for at that moment and never taken
    // from an older answer.
    void freshOf(const QString& machine, const QString& path, std::function<void(const base::Json& value)> then);

    const base::Json& machine() const { return m_machine; }

    const QString& machineId() const { return m_machineId; }

    // What became of a setting there: "", "Locked there", "Not possible there".
    static QString noteFor(const base::Json& machine, const QString& path);
    static QString stateOf(const base::Json& machine); // "In force", "On their way", "Not kept: ..."

    void loadWaiting(std::function<void(const Waiting& all, const QString& why)> done);
    void approve(const Waiting& all);

signals:
    void changed();
    void statesChanged();
    void machineLoaded(const QString& id);
    void said(const QString& text, updraft::ui_style::Tone tone);

private:
    void setEach(QStringList machines, const QString& path, const base::Json& value, Done heard);
    base::Json layerOf(const Place& p) const;
    static QString q(const std::string& s);

    void ask(const QString& path, By by, std::function<void(const base::Json&)> take,
             std::function<void(const QString&)> fail);
    void loadStates();
    void send(const QByteArray& method, const QString& path, const base::Json& body, const QString& done,
              Done heard = {});
    QtFleetClient* m_client;
    std::vector<Layer> m_layers;
    std::map<QString, SystemReport::States> m_states;
    base::Json m_machine;
    QString m_machineId;
    // m_turn: answers for somebody who has signed out are dropped
    int m_waiting = 0;
    int m_turn = 0;
    QString m_problem;
    bool m_known = false;
};

} // namespace updraft::fleet_ui
