#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/keys/MachineDesk.h"
#include "updraft/ui_style/Theme.h"

#include <QObject>
#include <QStringList>

#include <functional>
#include <vector>

namespace updraft::fleet_ui {

// The settings the fleet makes for its machines, layer by layer, as the server has them; and what waits there for a person's signature.
class UPDRAFT_FLEET_UI_EXPORT FleetSettings : public QObject {
    Q_OBJECT
public:
    // "fleet" with no name, "category" (its tag, "role.kiosk"), "group" and "machine". What comes later wins: all machines,
    // the categories and then the groups in their order, the single machine.
    struct Place {
        QString scope = QStringLiteral("fleet"), name;
        bool operator==(const Place &) const = default;
    };
    struct Layer { Place place; base::Json settings = base::Json::Object{}; QString by; };
    using Waiting = std::vector<keys::MachineDesk::Waiting>;

    explicit FleetSettings(QtFleetClient *client, QObject *parent = nullptr) : QObject(parent), m_client(client) {}

    void load();
    const std::vector<Layer> &layers() const { return m_layers; }
    base::Json settingsOf(const Place &p) const;                // an empty object when that layer says nothing
    QStringList groups() const;                                 // in the order they apply
    int waitingCount() const { return m_waiting; }

    void set(const Place &p, const QString &path, const base::Json &value);     // null: this layer says nothing about it any more
    void setOrder(const QStringList &groups);

    // One machine as the server knows it: GET /admin/machine-settings/machines/<id>. `machineLoaded` when it is there.
    void loadMachine(const QString &id);
    const base::Json &machine() const { return m_machine; }
    // What became of a setting there: "", "Locked there", "Not possible there".
    static QString noteFor(const base::Json &machine, const QString &path);
    static QString stateOf(const base::Json &machine);          // "In force", "On their way", "Not kept: ..."

    void loadWaiting(std::function<void(const Waiting &all, const QString &why)> done);
    void sign(const Waiting &all);

signals:
    void changed();
    void machineLoaded(const QString &id);
    void said(const QString &text, updraft::ui_style::Tone tone);

private:
    void send(const QByteArray &method, const QString &path, const base::Json &body, const QString &done);
    QtFleetClient *m_client;
    std::vector<Layer> m_layers;
    base::Json m_machine;
    QString m_machineId;
    int m_waiting = 0;
};

} // namespace updraft::fleet_ui
