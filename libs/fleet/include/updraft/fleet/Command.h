#pragma once
#include "updraft/fleet/Export.h"
#include <QByteArray>
#include <QDateTime>
#include <QStringList>
#include <optional>

namespace updraft::fleet {

enum class CommandAction { CheckNow, Pause, Resume, Install, Rollback };

// What a publisher asks a set of agents to do. It reaches agents through the (untrusted) fleet server, so it is always
// carried inside a SignedCommand and verified before anything in it is believed.
struct UPDRAFT_FLEET_EXPORT Command {
    QString id;                       // unique, for the audit log and idempotence
    qint64 serial = 0;                // strictly increasing per publisher; agents refuse a serial they have already seen
    QDateTime issued;                 // UTC
    QDateTime expires;                // UTC; an agent that sees it later ignores it
    CommandAction action = CommandAction::CheckNow;
    QString product;                  // Install / Rollback
    QString version;                  // Install: semantic version
    QString acceptLicense;            // Install: the licence name the publisher accepts on these machines' behalf (vendor installers)
    bool overrideWindow = false;      // Install: ignore the maintenance window (never the health check)
    bool allMachines = false;         // target everybody...
    QStringList machines;             // ...or these machine ids (hex)...
    QStringList hostGroups;           // ...or machines in any of these groups

    bool targets(const QString &machineId, const QStringList &groups) const;
};

class UPDRAFT_FLEET_EXPORT CommandCodec {
public:
    static constexpr int kMaxPayloadBytes = 8192;
    static QByteArray encode(const Command &c);                                   // compact JSON, fixed key order
    static std::optional<Command> decode(const QByteArray &json, QString *why = nullptr);
    static QString actionName(CommandAction a);
    static std::optional<CommandAction> actionFromName(const QString &name);
};

} // namespace updraft::fleet
