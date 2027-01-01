// +--------------------------------------------------------------------------------------------------+
// | File:        MachineDetail.h                                                                     |
// | Description: Everything the console says about one machine.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/MachineAccounts.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/MachineHistory.h"
#include "updraft/fleet_ui/MachineInstalls.h"
#include "updraft/fleet_ui/MachineVms.h"
#include "updraft/results/Summary.h"
#include "updraft/session_ui/TransfersDesk.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QTimer>

namespace updraft::fleet_ui
{

// Everything the console says about one machine. Another machine starts empty: nothing of the last
// one is shown under its name, and an answer that comes late is dropped.
class UPDRAFT_FLEET_UI_EXPORT MachineDetail : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by MachineDetails")
    Q_PROPERTY(QString machine READ machine NOTIFY changed FINAL) // its id, "" = none
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL)
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL) // "macos-arm64, agent 1.2.0, lab"
    Q_PROPERTY(QString status READ status NOTIFY changed FINAL)
    Q_PROPERTY(int statusTone READ statusTone NOTIFY changed FINAL)
    Q_PROPERTY(QString lastSeen READ lastSeen NOTIFY changed FINAL)
    Q_PROPERTY(QString seenAt READ seenAt NOTIFY changed FINAL) // the same to the second
    Q_PROPERTY(QString stale READ stale NOTIFY changed
                   FINAL) // what is shown is from before, or nothing came; "" = as it is now
    Q_PROPERTY(QStringList tags READ tags NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)
    Q_PROPERTY(bool known READ known NOTIFY changed FINAL)             // the server has answered about it
    Q_PROPERTY(QVariantList load READ load NOTIFY changed FINAL)       // [{name, now, points, unit, high, share}]
    Q_PROPERTY(QVariantList volumes READ volumes NOTIFY changed FINAL) // as load, with a share only
    Q_PROPERTY(
        updraft::quick_style::RowsModel* disks READ disks CONSTANT FINAL) // name, value, tone: how healthy each is
    Q_PROPERTY(updraft::quick_style::RowsModel* system READ system CONSTANT
                   FINAL) // name, value, tone: how the settings of the operating system stand
    Q_PROPERTY(bool described READ described NOTIFY changed FINAL) // it says what it is (report.details)
    Q_PROPERTY(updraft::quick_style::RowsModel* computer READ computer CONSTANT FINAL) // name, value
    Q_PROPERTY(bool secured READ secured NOTIFY changed FINAL)                         // it reports its settings
    Q_PROPERTY(updraft::quick_style::RowsModel* security READ security CONSTANT FINAL) // name, value
    Q_PROPERTY(updraft::quick_style::RowsModel* software READ software CONSTANT FINAL) // name, version
    Q_PROPERTY(updraft::quick_style::RowsModel* findings READ findings CONSTANT
                   FINAL) // rule (its title), result, tone, evidence
    Q_PROPERTY(int failing READ failing NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::MachineInstalls* installs READ installs CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::MachineHistory* history READ history CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::MachineAccounts* accounts READ accounts CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::MachineVms* vms READ vms CONSTANT FINAL)
    Q_PROPERTY(QString whyNotAccounts READ whyNotAccounts NOTIFY changed FINAL) // nothing can be done with them
    Q_PROPERTY(QString whyNotVms READ whyNotVms NOTIFY changed FINAL)
    Q_PROPERTY(int tab READ tab WRITE setTab NOTIFY changed FINAL)
public:
    enum Tab
    {
        Summary,
        Software,
        Compliance,
        Accounts,
        History,
        Vms,
        Transfers
    };
    Q_ENUM(Tab)
    static constexpr int kPassingMs = 150;
    MachineDetail(ConsoleCore* core, QObject* parent = nullptr);
    void show(const QJsonObject& listed);     // as the list has it; asks for the rest. {} = none
    void showSoon(const QJsonObject& listed); // the same, asked for only when nobody rushes past

    void rest() { m_soon.stop(); } // nobody looks at it any more: it asks no more

    Q_INVOKABLE void ask();

    QString machine() const { return m_listed.value(u"id").toString(); }

    QString name() const;
    QString about() const;

    QString status() const { return m_listed.value(u"presence").toString(); }

    int statusTone() const { return int(MachinesModel::presenceTone(status())); }

    QString lastSeen() const;

    QString seenAt() const { return MachinesModel::seenAt(m_listed); }

    QString stale() const;
    QStringList tags() const; // a category's value by its name

    QString note() const { return m_listed.value(u"note").toString(); }

    bool known() const { return !m_detail.isEmpty(); }

    QVariantList load() const;
    QVariantList volumes() const;

    RowsModel* disks() { return &m_disks; }

    RowsModel* system() { return &m_system; }

    bool secured() const { return m_security.count() > 0; }

    bool described() const { return m_computer.count() > 0; }

    RowsModel* computer() { return &m_computer; }

    RowsModel* security() { return &m_security; }

    RowsModel* software() { return &m_software; }

    RowsModel* findings() { return &m_findings; }

    int failing() const;

    bool hasAccounts() const { return m_accounts.told(); }

    bool hasVms() const { return m_vms.total() > 0; }

    QString whyNotAccounts() const { return whyNot(fleet::CommandAction::LocalAccount); }

    QString whyNotVms() const { return whyNot(fleet::CommandAction::Vm); }

    MachineInstalls* installs() { return &m_installs; }

    MachineHistory* history() { return &m_changes; }

    MachineAccounts* accounts() { return &m_accounts; }

    MachineVms* vms() { return &m_vms; }

    int tab() const { return m_tab; }

    void setTab(int tab);

    Q_INVOKABLE void openRule(const QString& rule) { emit ruleWanted(rule); }

signals:
    void changed();
    void ruleWanted(const QString& rule);

private:
    QString whyNot(fleet::CommandAction action) const;
    void judged(); // the rules are others: so may be what they found here
    void took(const QJsonObject& detail);
    void failed();
    void put();
    QList<QVariantMap> securityRows() const;
    QList<QVariantMap> softwareRows() const;
    QList<QVariantMap> findingRows() const;
    static QString oneDecimal(double value);
    QVariantMap processorLoad(double percent) const;
    QVariantMap memoryLoad(double used, double total) const; // in GB
    static QVariantMap diskLoad(double used, double total);
    QString titleOf(const QString& rule) const;
    void putComputer();
    void putDisks();
    void putSystem();
    void watch();

    QJsonObject facts() const { return m_detail.value(u"facts").toObject(); }

    ConsoleCore* m_core;
    QJsonObject m_listed;
    QJsonObject m_detail;
    QHash<QString, QVariantList> m_history; // by metric
    RowsModel m_disks;
    RowsModel m_system;
    RowsModel m_computer;
    RowsModel m_security;
    RowsModel m_software;
    RowsModel m_findings;
    MachineInstalls m_installs;
    MachineHistory m_changes;
    MachineAccounts m_accounts;
    MachineVms m_vms;
    QTimer m_soon;        // to ask, once nobody rushes past any more
    QElapsedTimer m_came; // when the last machine was chosen
    QJsonArray m_rules;
    QDateTime m_asOf;      // when the details came
    bool m_failed = false; // the last question about them
    int m_tab = Summary;
};

} // namespace updraft::fleet_ui
