#include "updraft/ui/HistoryModel.h"

#include "updraft/base/ProgressText.h"
#include "updraft/software_ui/SoftwareShelf.h"
#include "updraft/ui/Moments.h"
#include "updraft/ui/WorkWords.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QLocale>

#include <algorithm>
#include <map>
#include <tuple>

namespace updraft::ui
{

using ui_style::Tone;

HistoryModel::HistoryModel(QtAgentClient* agent, QObject* parent)
    : QAbstractListModel(parent),
      m_agent(agent)
{
    connect(agent, &QtAgentClient::historyChanged, this, &HistoryModel::refresh);
    connect(agent, &QtAgentClient::jobsChanged, this, &HistoryModel::refresh);
    connect(agent, &QtAgentClient::workChanged, this, &HistoryModel::refresh); // a paused install says so here too
    refresh();
}

HistoryModel::Entry HistoryModel::install(const QJsonObject& j, const QJsonArray& work)
{
    Entry entry;
    const QString state = j.value(u"state").toString();
    const QString from = j.value(u"from").toString();
    const QString product = j.value(u"product").toString();
    const QString kind = j.value(u"kind").toString();
    const QString version = j.value(u"version").toString();
    entry.at = Moments::parse(j.value(u"started").toString());

    std::tie(entry.result, entry.tone) = resultOf(j, work);

    const QString way = from.isEmpty() ? version : tr("%1 to %2").arg(from, version);

    entry.title = kind == u"update"      ? tr("Update %1 %2").arg(product, way)
                  : kind == u"rollback"  ? tr("Roll back %1 %2").arg(product, way)
                  : kind == u"uninstall" ? tr("Remove %1").arg(product)
                                         : tr("Install %1 %2").arg(product, way);

    if (const double s = j.value(u"seconds").toDouble(-1); s >= 0)
    {
        entry.took = QString::fromStdString(base::ProgressText::duration(s));
    }

    entry.install = true;
    entry.fetched = state == u"awaiting-approval" || state == u"ready";
    entry.problem = !WorkWords::stopped(j) && (state == u"failed" || state == u"rolledback");

    if (entry.problem)
    {
        entry.text = j.value(u"error").toString();
    }

    entry.key = QStringLiteral("job:%1").arg(j.value(u"job").toInt());
    return entry;
}

std::pair<QString, Tone> HistoryModel::resultOf(const QJsonObject& j, const QJsonArray& work)
{
    static const std::map<QString, std::pair<const char*, Tone>> results
    {
        {
            QStringLiteral("succeeded"),
            { "Succeeded", Tone::Success }
        },
        {
            QStringLiteral("failed"),
            { "Failed", Tone::Danger }
        },
        {
            QStringLiteral("rolledback"),
            { "Rolled back", Tone::Warning }
        },
        {
            QStringLiteral("running"),
            { "Running", Tone::Accent }
        },
        {
            QStringLiteral("paused"),
            { "Paused", Tone::Warning }
        },
        {
            QStringLiteral("awaiting-approval"),
            { "Downloaded, waiting for approval", Tone::Neutral }
        },
        {
            QStringLiteral("ready"),
            { "Downloaded, installs later", Tone::Neutral }
        }
    };

    const QString state = j.value(u"state").toString();
    const auto found = results.find(state);
    QString result = found == results.end() ? state : tr(found->second.first);
    Tone tone = found == results.end() ? Tone::Neutral : found->second.second;

    if (WorkWords::held(WorkWords::forJob(work, j.value(u"job").toInt(-1))))
    {
        result = tr("Paused");
        tone = Tone::Warning;
    }

    if (WorkWords::stopped(j))
    {
        result = tr("Stopped");
        tone = Tone::Neutral;
    }

    return { result, tone };
}

HistoryModel::Entry HistoryModel::note(const QJsonObject& o)
{
    Entry entry;
    const QString level = o.value(u"level").toString().toLower();
    const QString product = o.value(u"product").toString();
    const QString message = o.value(u"message").toString();
    const bool error = level.startsWith(u"err");
    const bool warning = level.startsWith(u"warn");
    entry.at = Moments::parse(o.value(u"ts").toString());
    entry.result = error ? tr("Error") : warning ? tr("Warning") : tr("Note");
    entry.tone = error ? Tone::Danger : warning ? Tone::Warning : Tone::Neutral;
    entry.title = product.isEmpty() ? message : tr("%1: %2").arg(product, message);

    if (message.contains(u'\n') || message.size() > 160)
    {
        entry.text = message; // else the title has it all
    }

    entry.problem = error || warning;
    entry.key = o.value(u"ts").toString() + message;
    return entry;
}

QList<HistoryModel::Entry> HistoryModel::merged(const QJsonArray& jobs, const QJsonArray& events,
                                                const QJsonArray& work, Show show)
{
    QList<Entry> all;

    for (const QJsonValue& j : jobs)
    {
        all << install(j.toObject(), work);
    }

    if (show != Installs)
    {
        for (const QJsonValue& e : events)
        {
            all << note(e.toObject());
        }
    }

    if (show == Installs)
    {
        const auto isFetched = [](const Entry& e)
        {
            return e.fetched;
        };

        all.removeIf(isFetched);
    }

    if (show == Problems)
    {
        const auto isFine = [](const Entry& e)
        {
            return !e.problem;
        };

        all.removeIf(isFine);
    }

    const auto byAt = [](const Entry& a, const Entry& b)
    {
        return a.at > b.at;
    };

    std::ranges::stable_sort(all, byAt);
    return all;
}

int HistoryModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_entries.size());
}

QHash<int, QByteArray> HistoryModel::roleNames() const
{
    return
    {
        { KeyRole, "key" },
        { DayRole, "day" },
        { TitleRole, "title" },
        { ResultRole, "result" },
        { ToneRole, "tone" },
        { TimeRole, "time" }
    };
}

QVariant HistoryModel::data(const QModelIndex& index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
    {
        return {};
    }

    const Entry& entry = m_entries[index.row()];
    switch (role)
    {
    case KeyRole:
        return entry.key;
    case DayRole:
        return Moments::day(entry.at.date());
    case Qt::DisplayRole:
    case TitleRole:
        return QString(entry.title).replace(u'\n', u' ');
    case ResultRole:
        return entry.result;
    case ToneRole:
        return int(entry.tone);
    case TimeRole:
        return QLocale().toString(entry.at.time(), QLocale::ShortFormat);
    default:
        return {};
    }
}

void HistoryModel::refresh()
{
    QList<Entry> next = merged(m_agent->jobs(), m_agent->history(), m_agent->work(), m_show);

    const auto isOtherText = [this](const Entry& e)
    {
        return !software_ui::SoftwareShelf::has({ e.title, e.result, e.text }, m_search);
    };

    next.removeIf(isOtherText);

    if (next != m_entries)
    {
        beginResetModel();
        m_entries = std::move(next);
        endResetModel();
    }

    if (!m_picked || !chosen())
    {
        m_current = m_entries.isEmpty() ? QString() : m_entries.first().key;
    }

    emit refreshed();
}

void HistoryModel::setShow(int show)
{
    if (show == m_show || show < Installs || show > All)
    {
        return;
    }

    m_show = Show(show);
    refresh();
}

void HistoryModel::setSearch(const QString& text)
{
    if (text == m_search)
    {
        return;
    }

    m_search = text;
    refresh();
}

void HistoryModel::showAll()
{
    m_search.clear();
    m_show = All;
    refresh();
}

void HistoryModel::select(const QString& key)
{
    if (key == m_current)
    {
        return;
    }

    m_current = key;
    m_picked = !m_entries.isEmpty() && key != m_entries.first().key;
    emit refreshed();
}

HistoryModel::Entry HistoryModel::selected() const
{
    for (const Entry& e : m_entries)
    {
        if (e.key == m_current)
        {
            return e;
        }
    }

    return {};
}

QString HistoryModel::about() const
{
    const Entry entry = selected();

    if (entry.key.isEmpty())
    {
        return {};
    }

    const QString when = QLocale().toString(entry.at, QLocale::ShortFormat);

    return entry.took.isEmpty() ? when : tr("%1, took %2").arg(when, entry.took);
}

bool HistoryModel::hasOlder() const
{
    const auto full = [](const QJsonArray& a, int limit)
    {
        return a.size() >= limit && limit < kMost;
    };

    return full(m_agent->history(), m_agent->historyLimit()) || full(m_agent->jobs(), m_agent->jobsLimit());
}

void HistoryModel::loadOlder()
{
    m_agent->loadHistory(kMost);
    m_agent->loadJobs(kMost);
}

void HistoryModel::copy() const
{
    QStringList lines{ title(), result(), about(), text() };

    lines.removeAll(QString());
    QGuiApplication::clipboard()->setText(lines.join(u'\n'));
}

} // namespace updraft::ui
