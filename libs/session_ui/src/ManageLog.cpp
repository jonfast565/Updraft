#include "updraft/session_ui/ManageLog.h"

#include "MachineText.h"
#include "updraft/manage/Limits.h"
#include "updraft/manage/Machine.h"
#include "updraft/session_ui/ManageDesk.h"
#include "updraft/session_ui/ManageList.h"

#include <QCollator>
#include <QDate>
#include <QDateTime>
#include <QLocale>

#include <array>
#include <utility>

namespace updraft::fleet_ui
{

using manage::LogLevel;

namespace
{

constexpr std::array<std::uint32_t, 6> kMinutes{ 10, 60, 6 * 60, 24 * 60, 7 * 24 * 60, 30 * 24 * 60 };

}

ManageLog::ManageLog(QObject* parent)
    : QObject(parent),
      m_rows({ "cells", "tone" })
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(500);
    connect(&m_soon, &QTimer::timeout, this, &ManageLog::search);
}

QVariantList ManageLog::columns() const
{
    const auto column = [](const QString& text, int chars)
    {
        return QVariantMap{ { "text", text }, { "chars", chars } };
    };

    return { column(tr("Time"), 17), column(tr("Level"), 8), column(tr("Source"), 18), column(tr("Text"), 90) };
}

QStringList ManageLog::levels()
{
    return { tr("Errors"), tr("Warnings and worse"), tr("Information and worse"), tr("Everything") };
}

QStringList ManageLog::times()
{
    return
    {
        tr("Last 10 minutes"), tr("Last hour"), tr("Last 6 hours"), tr("Last day"), tr("Last week"), tr("Last 30 days")
    };
}

int ManageLog::time() const
{
    return int(std::ranges::find(kMinutes, m_filter.minutes) - kMinutes.begin());
}

void ManageLog::setLevel(int level)
{
    if (level < 0 || level > int(LogLevel::Debug) || level == this->level())
    {
        return;
    }

    m_filter.level = LogLevel(level);
    again();
}

void ManageLog::setTime(int index)
{
    if (index < 0 || index >= int(kMinutes.size()) || index == time())
    {
        return;
    }

    m_filter.minutes = kMinutes[std::size_t(index)];
    again();
}

void ManageLog::setSource(const QString& source)
{
    const std::string cut = manage::Limits::cut(source.trimmed().toStdString(), manage::Limits::kName);
    if (std::exchange(m_filter.source, cut) != cut)
    {
        again();
    }
}

void ManageLog::setText(const QString& text)
{
    const std::string cut = manage::Limits::cut(text.toStdString(), manage::Limits::kName);
    if (std::exchange(m_filter.text, cut) != cut)
    {
        again();
    }
}

void ManageLog::setFollow(bool on)
{
    if (std::exchange(m_filter.follow, on) != on)
    {
        again();
    }
}

void ManageLog::setSources(const std::vector<std::string>& all)
{
    m_sources.clear();

    for (const std::string& s : all)
    {
        m_sources << QString::fromStdString(s);
    }

    m_sources.sort(Qt::CaseInsensitive);
    emit sourcesChanged();
}

// While one types it waits for a pause: each search is work for the machine.
void ManageLog::again()
{
    m_filter.most = manage::LogFilter{}.most;
    m_soon.start();
    emit changed();
}

void ManageLog::showMore()
{
    m_filter.most = manage::LogFilter::kMost;
    search();
}

void ManageLog::search()
{
    m_soon.stop();
    emit wanted();
}

void ManageLog::asked(std::uint32_t id)
{
    m_id = id;
    m_busy = id != 0;
    m_failed.clear();
    m_shown.clear();
    m_lines.clear();
    m_chosen.clear();
    m_left = 0;
    m_cut = m_early = false;
    m_reached = 0;
    show();
}

void ManageLog::add(const manage::Messages::Lines& lines)
{
    if (lines.id != m_id)
    {
        return; // of a search before this one
    }

    static const std::array<QString, 4> kLevels{ tr("Error"), tr("Warning"), tr("Info"), tr("Debug") };
    static constexpr std::array<int, 4> kTones{ 5, 4, 1, 1 };

    m_left += lines.left;

    for (const manage::LogLine& l : lines.items)
    {
        const QString key = QString::number(++m_next);
        const auto at = std::size_t(l.level);

        m_lines.insert(key, l);
        m_shown.prepend(
            {
                { "key", key },
                {
                    "cells",
                    QStringList
                    {
                        QDateTime::fromMSecsSinceEpoch(l.ms).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                        kLevels[at], MachineText::clean(l.source), MachineText::clean(l.text)
                    }
                },
                { "tone", kTones[at] }
            });
    }

    while (m_shown.size() > kKeep)
    {
        const QString oldest = m_shown.takeLast()["key"].toString();

        m_lines.remove(oldest);

        if (oldest == m_chosen)
        {
            m_chosen.clear();
        }
    }

    show();
}

void ManageLog::show()
{
    m_rows.put(m_shown);
    emit changed();
}

void ManageLog::done(std::uint32_t id, const std::string& reason)
{
    if (id != m_id)
    {
        return;
    }

    m_busy = false;
    m_cut = reason == manage::Machine::kCut;
    m_early = reason == manage::Machine::kEarly;

    if (!m_cut && !m_early)
    {
        m_failed = ManageDesk::reasonText(QString::fromStdString(reason));
    }

    emit changed();
}

void ManageLog::searched(const manage::Messages::Progress& p)
{
    if (p.id != m_id || !m_busy)
    {
        return;
    }

    m_reached = p.ms;
    m_progress = p.share / 1000.0;
    emit changed();
}

QString ManageLog::backTo() const
{
    const QDateTime time = QDateTime::fromMSecsSinceEpoch(qint64(m_reached));

    return time.date() == QDate::currentDate() ? time.toString(QStringLiteral("HH:mm"))
                                               : time.toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

QString ManageLog::nothing() const
{
    if (!m_early)
    {
        return tr("Nothing found");
    }

    return m_reached ? tr("Nothing found back to %1").arg(backTo()) : tr("Nothing found so far");
}

void ManageLog::clear()
{
    m_soon.stop();
    asked(0);
}

void ManageLog::choose(const QString& key)
{
    m_chosen = key;
    emit changed();
}

QString ManageLog::about() const
{
    const auto it = m_lines.find(m_chosen);

    return it == m_lines.end() ? QString() : MachineText::clean(it->text);
}

ManageList::State ManageLog::state() const
{
    if (!m_shown.isEmpty())
    {
        return ManageList::Filled;
    }

    if (m_busy)
    {
        return ManageList::Loading;
    }

    return m_failed.isEmpty() ? ManageList::NoMatch : ManageList::Failed;
}

QString ManageLog::note() const
{
    if (!m_failed.isEmpty())
    {
        return m_failed;
    }

    if (m_left)
    {
        return tr("%n line(s) left out: they came faster than they could be shown.", nullptr, int(m_left));
    }

    if (m_early && m_reached && !m_shown.isEmpty())
    {
        return tr("Searched back to %1.").arg(backTo());
    }

    return m_cut && !m_shown.isEmpty() ? tr("The newest %1. Older ones match too.").arg(m_shown.size()) : QString();
}

} // namespace updraft::fleet_ui
