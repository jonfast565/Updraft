#pragma once
#include "updraft/fleet/Command.h"
#include "updraft/fleet_ui/Export.h"

#include <QHash>
#include <QJsonObject>
#include <QString>

#include <optional>

namespace updraft::fleet_ui
{

// The scripts this console approved and sent in this session, by command id: the one text the console can vouch for, because
// it is the text it approved. Everything else it shows comes from the (untrusted) server.
class UPDRAFT_FLEET_UI_EXPORT ApprovedScripts
{
public:
    struct Entry
    {
        QString interpreter, body;
        std::optional<fleet::Script> whole =
            std::nullopt; // with its arguments, checks and time limit, which were approved too
    };

    void remember(const QString& command, const fleet::Script& s)
    {
        m_entries.insert(command, { QString::fromStdString(s.interpreter), QString::fromStdString(s.body), s });
    }

    std::optional<Entry> find(const QString& command) const;

    int count() const { return int(m_entries.size()); }

private:
    QHash<QString, Entry> m_entries;
};

// Whose text a job's script is, and what the server says about it (GET /admin/commands/<id>/script).
class UPDRAFT_FLEET_UI_EXPORT ScriptOrigin
{
public:
    enum class Source
    {
        None,
        Console,
        Server,
        Mismatch
    };
    static Source of(const QJsonObject& answer, const std::optional<ApprovedScripts::Entry>& approvedHere);
    static QString text(Source s);
    static QString meta(const QJsonObject& script); // "bash · 2 arguments · timeout 30 min · checks: exit0, log"
    static fleet::Script script(const QJsonObject& script); // the "script" of the answer
};

} // namespace updraft::fleet_ui
