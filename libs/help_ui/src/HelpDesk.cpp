#include "updraft/help_ui/HelpDesk.h"

#include "updraft/help/HelpLinks.h"
#include "updraft/help/HelpPages.h"
#include "updraft/help/HelpSearch.h"
#include "updraft/quick_style/ReleaseNotes.h"

#include <QUrl>

namespace updraft::help_ui
{

using help::HelpLinks;
using help::HelpTopic;

HelpDesk::HelpDesk(const help::HelpBook& book, QObject* parent)
    : QObject(parent),
      m_book(book),
      m_topics({ "text", "line", "group" }),
      m_related({ "text" })
{
    list();
    open(QLatin1String(help::HelpPages::kFirst));
}

void HelpDesk::setSearch(const QString& words)
{
    if (words == m_search)
    {
        return;
    }

    m_search = words;
    list();
    emit changed();
}

// The contents, or what was found with the line that has it.
void HelpDesk::list()
{
    QList<QVariantMap> rows;

    const auto add = [&rows](const HelpTopic& topic, const std::string& line, const std::string& group)
    {
        rows << QVariantMap
        {
            {
                "key",
                QString::fromStdString(topic.name)
            },
            {
                "text",
                QString::fromStdString(topic.title)
            },
            {
                "line",
                QString::fromStdString(line)
            },
            {
                "group",
                QString::fromStdString(group)
            }
        };
    };

    if (m_search.trimmed().isEmpty())
    {
        for (const HelpTopic& topic : m_book.topics())
        {
            add(topic, {}, topic.section);
        }
    }
    else
    {
        for (const help::HelpHit& hit : help::HelpSearch::find(m_book, m_search.toStdString()))
        {
            add(*hit.topic, hit.line, {});
        }
    }

    m_topics.put(rows);
}

const HelpTopic* HelpDesk::now() const
{
    return m_book.find(topic().toStdString());
}

QString HelpDesk::title() const
{
    return now() ? QString::fromStdString(now()->title) : QString();
}

QString HelpDesk::text() const
{
    const QString whole = now() ? QString::fromStdString(now()->text) : QString();
    const qsizetype last = whole.indexOf(u"\n## See also\n");

    return last < 0 ? whole : whole.left(last);
}

void HelpDesk::open(const QString& topic)
{
    if (topic == this->topic() || !m_book.find(topic.toStdString()))
    {
        return;
    }

    m_past.resize(m_at + 1);
    m_past << topic;
    show(m_past.size() - 1);
}

void HelpDesk::follow(const QString& link)
{
    if (const std::string topic = HelpLinks::topic(link.toStdString()); !topic.empty())
    {
        open(QString::fromStdString(topic));
        return;
    }

    if (HelpLinks::web(link.toStdString()))
    {
        quick_style::ReleaseNotes::open(QUrl(link));
    }
}

void HelpDesk::back()
{
    if (canGoBack())
    {
        show(m_at - 1);
    }
}

void HelpDesk::forward()
{
    if (canGoForward())
    {
        show(m_at + 1);
    }
}

void HelpDesk::show(int at)
{
    QList<QVariantMap> rows;
    QStringList named;

    m_at = at;

    for (const HelpLinks::Link& link : HelpLinks::of(now()->text))
    {
        const HelpTopic* other = m_book.find(HelpLinks::topic(link.target));
        const QString key = other ? QString::fromStdString(other->name) : QString();

        if (!other || named.contains(key))
        {
            continue;
        }

        named << key;

        rows << QVariantMap
        {
            {
                "key",
                key
            },
            {
                "text",
                QString::fromStdString(other->title)
            }
        };
    }

    m_related.put(rows);
    emit topicChanged();
}

} // namespace updraft::help_ui
