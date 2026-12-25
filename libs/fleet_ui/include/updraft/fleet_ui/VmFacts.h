#pragma once
#include "updraft/fleet/Vms.h"
#include "updraft/fleet_ui/Export.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace updraft::fleet_ui {

// What a machine reports about the VMs its agent made: its vm.<name>, vmsnaps.<name> and vmsnap.<name>.* facts.
class UPDRAFT_FLEET_UI_EXPORT VmFacts {
public:
    struct Vm {
        QString name, lastOp;
    };
    struct Allowed {
        bool start = false, stop = false, suspend = false, resume = false;
    };
    struct Snapshot {
        QString name, time;     // ISO 8601, "" = not known
        qint64 bytes = -1;      // -1 = not known
        QString memory;         // "with", "without", "" = not known
    };
    static QList<Snapshot> snapshotsOf(const QJsonObject &facts, const QString &vm);   // newest first
    static QString snapshotDetails(const Snapshot &s);   // "21/12/2026 10:00 · 2.1 GB · with memory", or what is not known
    static QString snapshotNote(const QString &state, int listed);   // `state`: the vmsnaps.<vm> fact
    static QStringList words(const QJsonObject &facts, const QString &key);            // names in one fact
    static QString hypervisorOf(const QJsonObject &facts, const QString &vm);          // "" = not said
    static QList<Vm> vmsOf(const QJsonObject &facts);
    static Allowed allowed(const QString &lastOp);
    static QString lastOpText(const QString &lastOp);
};

} // namespace updraft::fleet_ui
