#include "updraft/fleet_ui/ActivityDesk.h"
#include "updraft/fleet/Removed.h"
#include "updraft/qt_convert/QtJson.h"

#include <QLocale>

namespace updraft::fleet_ui
{

using ui_style::Tone;

ActivityDesk::ActivityDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_rows({ "when", "text", "result", "tone", "details" }),
      m_timer(core->client())
{
    m_timer.setInterval(kPollMs);
    m_timer.setTopics({ QStringLiteral("record") });
    connect(&m_timer, &LiveTimer::timeout, this, &ActivityDesk::fetch);
    connect(core, &ConsoleCore::notice, this,
            [this](const QString& text, Tone tone)
            {
                if (!text.isEmpty())
                {
                    add(text, tone);
                }
            });
    connect(core, &ConsoleCore::logged, this,
            [this](const QString& text, Tone tone)
            {
                add(text, tone);
            });
}

void ActivityDesk::add(const QString& text, Tone tone, const QDateTime& when)
{
    const QString result = tone == Tone::Danger    ? tr("Problem")
                           : tone == Tone::Success ? tr("Done")
                           : tone == Tone::Warning ? tr("Note")
                                                   : QString();
    m_session.push_front(
        { QStringLiteral("s%1").arg(++m_made), when.toString(QStringLiteral("HH:mm:ss")), text, result, {}, tone });

    if (m_session.size() > std::size_t(kMaxSession))
    {
        m_session.pop_back();
    }

    if (m_view == Session)
    {
        show();
    }
}

ActivityDesk::Entry ActivityDesk::entryOf(const fleet::AuditEntry& e)
{
    const QDateTime when = QDateTime::fromString(QString::fromStdString(e.ts), Qt::ISODate).toLocalTime();
    QStringList details{ QString::fromStdString(e.details()), QString::fromStdString(e.subject) };
    details.removeAll(QString());

    const bool ok = e.outcome == "ok";
    return
    {
        QStringLiteral("r%1").arg(e.id), QLocale().toString(when, tr("MMM d, HH:mm:ss")),
        QString::fromStdString(e.title()), ok ? tr("Done") : e.outcome == "refused" ? tr("Refused") : tr("Failed"),
        details.join(QStringLiteral(", ")), ok ? Tone::Success : Tone::Danger
    };
}

bool ActivityDesk::fits(const Entry& e) const
{
    if (m_problemsOnly && e.tone != Tone::Danger)
    {
        return false;
    }

    const QString s = m_search.trimmed();
    return s.isEmpty() || (e.text + u' ' + e.details + u' ' + e.result).contains(s, Qt::CaseInsensitive);
}

void ActivityDesk::show()
{
    QList<QVariantMap> rows;

    for (const Entry& e : entries())
    {
        if (fits(e))
        {
            rows << QVariantMap
            {
                {
                    "key",
                    e.key
                },
                {
                    "when",
                    e.when
                },
                {
                    "text",
                    e.text
                },
                {
                    "result",
                    e.result
                },
                {
                    "tone",
                    int(e.tone)
                },
                {
                    "details",
                    e.details
                }
            };
        }
    }

    m_rows.put(rows);
    emit changed();
}

void ActivityDesk::setView(int view)
{
    if (view == m_view || (view != Session && view != Record))
    {
        return;
    }

    m_view = view;
    show();
    watch();
}

void ActivityDesk::setSearch(const QString& s)
{
    m_search = s;
    show();
}

void ActivityDesk::setProblemsOnly(bool on)
{
    m_problemsOnly = on;
    show();
}

void ActivityDesk::clearFilters()
{
    m_search.clear();
    m_problemsOnly = false;
    show();
}

int ActivityDesk::state() const
{
    if (m_rows.count() > 0)
    {
        return Shown;
    }

    if (!entries().empty())
    {
        return NoMatch;
    }

    if (m_view == Session)
    {
        return Empty;
    }

    if (!m_problem.isEmpty())
    {
        return Failed;
    }

    return m_after < 0 && m_core->client()->configured() ? Loading : Empty;
}

QString ActivityDesk::title() const
{
    switch (state())
    {
    case NoMatch:
        return tr("Nothing fits");
    case Loading:
        return tr("Loading");
    case Failed:
        return m_problem;
    default:
        return tr("Nothing yet");
    }
}

QString ActivityDesk::words() const
{
    if (state() == Failed)
    {
        return m_problemWords;
    }

    if (state() != Empty)
    {
        return {};
    }

    return m_view == Session ? tr("What you do in this session is listed here.")
                             : tr("What people do on this server is listed here.");
}

QString ActivityDesk::note() const
{
    if (m_view == Session || m_record.empty())
    {
        return {};
    }

    QStringList out;

    if (m_record.size() == std::size_t(kMaxRecord))
    {
        out << tr("The newest %1. Older ones: updraftctl fleet audit --after N.").arg(kMaxRecord);
    }

    if (m_keptDays > 0)
    {
        out << tr("Entries are removed after %1.").arg(QString::fromStdString(fleet::Removed::days(m_keptDays)));
    }

    return out.join(u' ');
}

// ---- the server's record ------------------------------------------------------------------------------------------

void ActivityDesk::setShown(bool on)
{
    m_onScreen = on;
    watch();
}

void ActivityDesk::watch()
{
    if (!m_onScreen || m_view != Record)
    {
        return m_timer.stop();
    }

    m_timer.start();
    fetch();
}

void ActivityDesk::forgetRecord()
{
    m_server = m_core->client()->server();
    m_record.clear();
    m_problem.clear();
    m_after = -1;
    m_keptDays = 0;
    m_inFlight = false;
    ++m_generation;
}

void ActivityDesk::empty()
{
    m_session.clear();
    forgetRecord();
    show();
}

void ActivityDesk::fetch()
{
    if (m_core->client()->server() != m_server)
    {
        forgetRecord();
    }

    if (!m_core->client()->configured() || m_inFlight)
    {
        return show();
    }

    m_inFlight = true;
    const QString from = m_after < 0 ? QString() : QStringLiteral("after=%1&").arg(m_after);
    m_core->client()->poll(QStringLiteral("/admin/audit?%1limit=%2").arg(from).arg(kMaxRecord),
                           [this, self = QPointer(this), generation = m_generation](int status, const QJsonObject& body)
                           {
                               if (!self || generation != m_generation)
                               {
                                   return;
                               }

                               m_inFlight = false;
                               take(status, body);

                               if (m_view == Record)
                               {
                                   show();
                               }
                           });
}

void ActivityDesk::take(int status, const QJsonObject& body)
{
    const auto fail = [this](const QString& title, const QString& words)
    {
        m_problem = title;
        m_problemWords = words;
    };

    if (status == 404)
    {
        return fail(tr("This server keeps no record"),
                    tr("It is an older updraftfleetd. Update it to see what admins did."));
    }

    if (status != 200)
    {
        return fail(tr("The record can't be loaded"),
                    status == 0 ? tr("The fleet server can't be reached.") : body.value(u"message").toString());
    }

    std::string why;
    const auto page = fleet::AuditPage::fromJson(QtJson::fromQt(body), &why);

    if (!page)
    {
        return fail(tr("The server's record can't be read"),
                    tr("Its answer is malformed: %1.").arg(QString::fromStdString(why)));
    }

    m_problem.clear();

    for (const fleet::AuditEntry& e : page->entries)
    {
        m_record.push_front(entryOf(e));
    }

    if (m_record.size() > std::size_t(kMaxRecord))
    {
        m_record.resize(kMaxRecord);
    }

    m_keptDays = page->keptDays;
    m_after = page->next;

    if (page->more)
    {
        fetch();
    }
}

} // namespace updraft::fleet_ui
