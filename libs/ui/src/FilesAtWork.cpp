#include "updraft/ui/FilesAtWork.h"

#include "updraft/ui/QtAgentClient.h"
#include "updraft/ui_style/Theme.h"

#include <QJsonArray>

namespace updraft::ui
{

using ui_style::Tone;

FilesAtWork::FilesAtWork(QtAgentClient* agent, QObject* parent)
    : QObject(parent),
      m_agent(agent),
      m_rows({ "text", "line", "tone", "progress", "canPause", "canResume", "canStop" })
{
    connect(agent, &QtAgentClient::workChanged, this, &FilesAtWork::refresh);
    connect(agent, &QtAgentClient::connectionChanged, this, &FilesAtWork::refresh);
    refresh();
}

void FilesAtWork::refresh()
{
    QList<QVariantMap> rows;

    for (const QJsonValue& v : m_agent->work())
    {
        const QJsonObject work = v.toObject();

        if (!WorkWords::isFiles(work))
        {
            continue;
        }

        const double progress = work.value(u"progress").toDouble(-1);
        rows << QVariantMap
        {
            {
                "key",
                work.value(u"command").toString()
            },
            {
                "text",
                WorkWords::describe(work)
            },
            {
                "line",
                WorkWords::filesLine(work)
            },
            {
                "tone",
                int(WorkWords::held(work) ? Tone::Warning : Tone::Accent)
            },
            {
                "progress",
                progress < 0 ? -1 : progress
            },
            {
                "canPause",
                !WorkWords::held(work) && WorkWords::allows(work, QStringLiteral("pause"))
            },
            {
                "canResume",
                WorkWords::held(work) && WorkWords::allows(work, QStringLiteral("resume"))
            },
            {
                "canStop",
                WorkWords::allows(work, QStringLiteral("stop"))
            }
        };
    }

    m_all = WorkWords::files(m_agent->work());
    m_rows.put(rows);
    emit changed();
}

QString FilesAtWork::summary() const
{
    return m_all.count == 0 ? QString() : tr("%1 running, %2 in all").arg(m_all.running).arg(m_all.count);
}

QJsonObject FilesAtWork::find(const QString& key) const
{
    for (const QJsonValue& v : m_agent->work())
    {
        if (const QJsonObject work = v.toObject(); WorkWords::isFiles(work) && work.value(u"command").toString() == key)
        {
            return work;
        }
    }

    return {};
}

void FilesAtWork::control(const QString& op, const QString& key)
{
    if (!find(key).isEmpty())
    {
        m_agent->controlWork(op, -1, key);
    }
}

QString FilesAtWork::question() const
{
    return m_stopping.isEmpty() ? QString() : tr("Stop this? %1").arg(WorkWords::describe(m_stopping));
}

void FilesAtWork::askToStop(const QString& key)
{
    m_stopping = find(key);

    if (!m_stopping.isEmpty())
    {
        emit asked();
    }
}

void FilesAtWork::stop()
{
    control(QStringLiteral("stop"), m_stopping.value(u"command").toString());
}

} // namespace updraft::ui
