#include "updraft/fleet_ui/ScriptNames.h"
#include "updraft/base/Fs.h"
#include "updraft/fleet_ui/JobControls.h"
#include "updraft/fleet_ui/SentCommand.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>

namespace updraft::fleet_ui
{

void ScriptNames::keepIn(const QString& file)
{
    m_file = file;
    m_entries.clear();
    read();
}

QString ScriptNames::cleaned(const QString& name)
{
    QString out = name.simplified();
    out.removeIf(
        [](QChar c)
        {
            return !c.isPrint();
        });
    return out.left(kLongest);
}

// Names only: a file that can't be read is one without names, and the next script starts it anew.
void ScriptNames::read()
{
    const auto text = base::Fs::readFile(m_file.toStdString(), 1 << 20);
    const QJsonArray all = text ? QJsonDocument::fromJson(QByteArray::fromStdString(*text)).array() : QJsonArray();
    for (const QJsonValue& v : all)
    {
        const Entry e
        {
            v[u"command"].toString(),
            cleaned(v[u"name"].toString())
        };

        if (!e.command.isEmpty() && !e.name.isEmpty() && m_entries.size() < kMost)
        {
            m_entries << e;
        }
    }
}

void ScriptNames::write() const
{
    if (m_file.isEmpty())
    {
        return;
    }

    QJsonArray all;

    for (const Entry& e : m_entries)
    {
        all << QJsonObject
        {
            {
                "command",
                e.command
            },
            {
                "name",
                e.name
            }
        };
    }

    QDir().mkpath(QFileInfo(m_file).path());
    base::Fs::writeFileAtomic(m_file.toStdString(), QJsonDocument(all).toJson(QJsonDocument::Compact).toStdString(),
                              base::Fs::Access::Private);
}

void ScriptNames::remember(const QString& command, const QString& name)
{
    const Entry e
    {
        command,
        cleaned(name)
    };

    if (command.isEmpty() || e.name.isEmpty())
    {
        return;
    }

    m_entries.removeIf(
        [&](const Entry& old)
        {
            return old.command == command;
        });
    m_entries << e;

    if (m_entries.size() > kMost)
    {
        m_entries.remove(0, m_entries.size() - kMost);
    }

    write();
}

QString ScriptNames::of(const QString& command) const
{
    const auto it = std::find_if(m_entries.begin(), m_entries.end(),
                                 [&](const Entry& e)
                                 {
                                     return e.command == command;
                                 });
    return it == m_entries.end() ? QString() : it->name;
}

// One with a schedule has the name that was approved with it.
QString ScriptNames::named(const QJsonObject& one, const QString& command) const
{
    if (one.value(u"action").toString() != u"run-script" || !one.value(u"subject").toString().isEmpty())
    {
        return {};
    }

    const QString name = of(command);
    return name.isEmpty() ? name : QCoreApplication::translate("ScriptNames", "Script: %1").arg(name);
}

QString ScriptNames::describe(const QJsonObject& c) const
{
    const QString own = named(c, c.value(u"id").toString());
    return own.isEmpty() ? SentCommand::describe(c) : own;
}

QString ScriptNames::describeJob(const QJsonObject& job) const
{
    const QString own = named(job, job.value(u"command").toString());
    return own.isEmpty() ? JobControls::describe(job) : own;
}

} // namespace updraft::fleet_ui
