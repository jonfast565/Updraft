// +--------------------------------------------------------------------------------------------------+
// | File:        VmFacts.h                                                                           |
// | Description: What a machine reports about the VMs its agent made: its vm.<name>, vmsnaps.<name>  |
// |              and vmsnap.<name>.* facts.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/VmEntry.h"
#include "updraft/fleet/Vms.h"
#include "updraft/fleet/VmsFile.h"
#include "updraft/fleet/VmSpec.h"
#include "updraft/fleet_forms/Export.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace updraft::fleet_ui
{

// What a machine reports about the VMs its agent made: its vm.<name>, vmsnaps.<name> and vmsnap.<name>.* facts.
class UPDRAFT_FLEET_FORMS_EXPORT VmFacts
{
public:
    struct Vm
    {
        QString name;
        QString lastOp;
        bool permanent = false;
    };

    struct Allowed
    {
        bool start = false;
        bool stop = false;
        bool suspend = false;
        bool resume = false;
        bool keep = true;
        bool release = false;
    };

    struct Snapshot
    {
        // ISO 8601, "" = not known
        QString name;
        QString time;
        qint64 bytes = -1; // -1 = not known
        QString memory;    // "with", "without", "" = not known
    };

    static QList<Snapshot> snapshotsOf(const QJsonObject& facts, const QString& vm); // newest first
    static QString
    snapshotDetails(const Snapshot& s); // "21/12/2026 10:00 · 2.1 GB · with memory", or what is not known
    static QString snapshotNote(const QString& state, int listed);            // `state`: the vmsnaps.<vm> fact
    static QStringList words(const QJsonObject& facts, const QString& key);   // names in one fact
    static QString hypervisorOf(const QJsonObject& facts, const QString& vm); // "" = not said
    static Allowed allowed(const Vm& vm);
    // The host's own VMs, by name: of one hypervisor, or of all with "".
    static QStringList othersIn(const QJsonObject& facts, const std::string& hypervisor);
    static QList<Vm> vmsOf(const QJsonObject& facts);
    static Allowed allowed(const QString& lastOp);
    static QString lastOpText(const QString& lastOp);

private:
    static void readParts(const QStringList& parts, Snapshot* snapshot); // three of them
};

} // namespace updraft::fleet_ui
