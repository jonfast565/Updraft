#pragma once
#include "updraft/fleet/Command.h"

#include <QJsonArray>

namespace updraft::fleet {

// Who a command is aimed at: everybody, some host groups, or named machines.
struct CommandTarget {
    bool all = false;
    QStringList groups;
    QStringList machines;
    bool isEmpty() const { return !all && groups.isEmpty() && machines.isEmpty(); }
};

struct BuiltCommand {
    std::optional<Command> command;
    QString error;   // plain sentence when command is empty
};

// Fills in what a publisher should not type by hand (id, serial, times) and checks the rest, so the console and
// `updraftctl fleet push` make the same commands.
class UPDRAFT_FLEET_EXPORT CommandBuilder {
public:
    static bool needsProduct(CommandAction a) { return a == CommandAction::Install || a == CommandAction::Rollback; }
    // `lastSerial`: the highest serial already queued. The new one is above it and never behind the clock.
    static BuiltCommand build(CommandAction action, const QString &product, const QString &version, const CommandTarget &target,
                              bool overrideWindow, const QDateTime &now, qint64 lastSerial, int validForMinutes = 24 * 60, const QString &acceptLicense = {});
    static qint64 highestSerial(const QJsonArray &commands);   // from GET /admin/commands
};

} // namespace updraft::fleet
