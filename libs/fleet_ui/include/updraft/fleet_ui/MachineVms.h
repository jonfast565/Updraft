// +--------------------------------------------------------------------------------------------------+
// | File:        MachineVms.h                                                                        |
// | Description: The virtual machines a machine's agent made, those ticked, and what can be done     |
// |              with them.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet/VmEntry.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_ui/MachinePools.h"
#include "updraft/fleet_ui/VmCopy.h"
#include "updraft/fleet_forms/VmFacts.h"

#include <QDesktopServices>
#include <QUrl>
#include <QSet>
#include <QtQml/qqmlregistration.h>
#include <QObject>

#include <functional>
#include <utility>

namespace updraft::fleet_ui
{

class ConsoleCore;

// The virtual machines a machine's agent made, those ticked, and what can be done with them. For one ticked: its
// snapshots.
class UPDRAFT_FLEET_UI_EXPORT MachineVms : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by MachineDetail")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL)           // name, line, ticked
    Q_PROPERTY(updraft::quick_style::RowsModel* snapshots READ snapshots CONSTANT FINAL) // name, line, ticked
    Q_PROPERTY(QVariantList acts READ acts NOTIFY changed FINAL) // [{op, text, reach, glyph, on, why}]
    Q_PROPERTY(int total READ total NOTIFY changed FINAL)
    Q_PROPERTY(bool any READ any NOTIFY changed FINAL) // VMs, some to take over, or a build pool
    Q_PROPERTY(updraft::fleet_ui::MachinePools* pools READ pools CONSTANT FINAL)
    Q_PROPERTY(QStringList offers READ offers NOTIFY changed FINAL) // VMs of the host to take over
    Q_PROPERTY(QString pageHost READ pageHost NOTIFY changed FINAL) // where the chosen one has a page, or ""
    Q_PROPERTY(QString one READ one NOTIFY changed FINAL)           // the only one ticked, or ""
    Q_PROPERTY(updraft::fleet_ui::VmCopy* copy READ copy CONSTANT FINAL)
    Q_PROPERTY(QString whyNotCopy READ whyNotCopy NOTIFY changed FINAL)
    Q_PROPERTY(bool pictures READ pictures NOTIFY changed FINAL)
    Q_PROPERTY(QString snapshotNote READ snapshotNote NOTIFY changed FINAL)
    Q_PROPERTY(bool snapshotable READ snapshotable NOTIFY changed FINAL)
    Q_PROPERTY(QString snapshot READ snapshot NOTIFY changed FINAL) // the chosen one
public:
    using Op = fleet::VmEntry::Op;
    explicit MachineVms(ConsoleCore* core, QObject* parent = nullptr);
    void show(const QString& machine, const QJsonObject& facts);

    RowsModel* rows() { return &m_rows; }

    RowsModel* snapshots() { return &m_snapshots; }

    VmCopy* copy() { return &m_copy; }

    QString whyNotCopy() const { return VmCopy::whyNot(m_facts, one()); }

    QVariantList acts() const;

    int total() const { return m_facts.value(u"vms.count").toInt(m_rows.count()); }

    bool any() const { return total() > 0 || !offers().isEmpty() || m_pools.count() > 0; }

    MachinePools* pools() { return &m_pools; }

    QString one() const { return m_ticked.size() == 1 ? *m_ticked.begin() : QString(); }

    bool pictures() const;
    QStringList offers() const;
    QUrl pageUrl() const;
    QString pageHost() const;

    void setBrowser(std::function<bool(const QUrl&)> browser) { m_browser = std::move(browser); }

    QString snapshotNote() const;
    bool snapshotable() const;

    QString snapshot() const { return m_snapshot; }

    Q_INVOKABLE void choose(const QString& vm); // this one and no other
    Q_INVOKABLE void toggle(const QString& vm);
    Q_INVOKABLE void chooseSnapshot(const QString& name);
    Q_INVOKABLE void act(int op);
    Q_INVOKABLE void picture();
    Q_INVOKABLE void openPage();
    Q_INVOKABLE QString labelFor(const QString& offer) const;
    Q_INVOKABLE QString labelProblem(const QString& label) const;
    Q_INVOKABLE void adopt(const QString& offer, const QString& label);
    Q_INVOKABLE void beginCopy();
    Q_INVOKABLE void makeCopy();
    Q_INVOKABLE QString suggestedName() const;
    Q_INVOKABLE QString nameProblem(const QString& name) const;
    Q_INVOKABLE void take(const QString& name);
    Q_INVOKABLE void revert();
    Q_INVOKABLE void drop();

signals:
    void changed();

private:
    struct Act
    {
        Op op;
        const char* verb;
        bool VmFacts::Allowed::* can;
        bool asks;
        int glyph;
    };

    static const QList<Act>& all();
    QStringList fit(bool VmFacts::Allowed::* can) const;
    void rebuild();
    QList<QVariantMap> rowsOf(const QList<VmFacts::Vm>& vms) const;
    ConsoleCore* m_core;
    std::function<bool(const QUrl&)> m_browser = &QDesktopServices::openUrl;
    QString m_machine;
    QString m_snapshot;
    QJsonObject m_facts;
    QSet<QString> m_ticked;
    RowsModel m_rows;
    RowsModel m_snapshots;
    VmCopy m_copy;
    MachinePools m_pools;
};

} // namespace updraft::fleet_ui
