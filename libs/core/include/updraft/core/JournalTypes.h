#pragma once
#include <QJsonObject>
#include <QString>

namespace updraft {

// Plain records shared by the installer runtime (producer) and the state database (storage), so neither depends on the other.
struct JournalEntry {
    int jobId = 0;
    int seq = 0;
    QString op;
    QString argsJson;
    QString undoJson;  // JSON array of undo actions, applied in reverse order
    QString status;    // pending | done | undone | irreversible
};

struct InstallLogEntry {
    QString kind;      // file | dir | symlink | envpath | envvar | ...
    QString target;
    QString meta;
    QString section;   // id of the script section that installed it ("" = outside any section); Modify removes by it
};

// The install record's JSON for one entry ("section" only when set, so older readers and records stay as they were).
inline QJsonObject logEntryToJson(const InstallLogEntry &e)
{
    QJsonObject o{{"kind", e.kind}, {"target", e.target}, {"meta", e.meta}};
    if (!e.section.isEmpty()) o.insert(QStringLiteral("section"), e.section);
    return o;
}
inline InstallLogEntry logEntryFromJson(const QJsonObject &o)
{
    return {o.value(QStringLiteral("kind")).toString(), o.value(QStringLiteral("target")).toString(), o.value(QStringLiteral("meta")).toString(),
            o.value(QStringLiteral("section")).toString()};
}

} // namespace updraft
