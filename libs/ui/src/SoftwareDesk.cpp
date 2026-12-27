#include "updraft/ui/SoftwareDesk.h"

#include "updraft/model/SoftwareOffer.h"
#include "updraft/quick_style/ReleaseNotes.h"
#include "updraft/ui/WorkWords.h"

#include <QUrl>

#include <algorithm>

namespace updraft::ui
{

using base::Json;
using software_ui::SoftwareShelf;
using ui_style::Tone;

namespace
{

QString words(const Json& j)
{
    return QString::fromStdString(j.asString());
}

QString listed(const QStringList& names)
{
    constexpr qsizetype kMost = 12;
    const QString some = names.mid(0, kMost).join(QStringLiteral(", "));
    return names.size() <= kMost ? some : SoftwareDesk::tr("%1 and %2 more").arg(some).arg(names.size() - kMost);
}

}

SoftwareDesk::SoftwareDesk(const QStringList& agents, QObject* parent)
    : QObject(parent),
      m_link(agents),
      m_shelf(&m_link.pictures())
{
    connect(&m_link, &PortalLink::changed, this, &SoftwareDesk::refresh);
    connect(&m_link, &PortalLink::progressed, this, &SoftwareDesk::progressed);
    connect(&m_link, &PortalLink::answered, this, &SoftwareDesk::answer);
    connect(&m_link, &PortalLink::detailed, this,
            [this](const QString& id)
            {
                if (id == m_shelf.current())
                {
                    emit changed();
                }
            });
    connect(&m_link.pictures(), &quick_style::PictureShelf::came, this,
            [this](const QString& hash)
            {
                if (hash == text("icon"))
                {
                    emit changed();
                }
            });
    connect(&m_shelf, &SoftwareShelf::askedChanged, this, &SoftwareDesk::changed); // the collection that is looked at
    connect(&m_shelf, &SoftwareShelf::currentChanged, this,
            [this]
            {
                if (m_open && m_shelf.current().isEmpty())
                {
                    return close();
                }

                if (m_open)
                {
                    m_link.client().loadDetails(m_shelf.current().toStdString());
                }

                emit changed();
            });
}

void SoftwareDesk::keepIn(std::unique_ptr<QSettings> settings)
{
    m_shelf.keepIn(settings.get());
    m_settings = std::move(settings);
}

// ---------------------------------------------------------------- what the agent said

QString SoftwareDesk::reason(const std::string& word)
{
    if (word == "failed")
    {
        return tr("It did not start. See this computer's history.");
    }

    if (word.starts_with("connection") || word.starts_with("not connected"))
    {
        return tr("The updater is not running.");
    }

    return QString::fromStdString(SoftwareOffer::text(word));
}

SoftwareDesk::Standing SoftwareDesk::standing(const Json& p, double done)
{
    const std::string &state = p["state"].asString(), &install = p["install"].asString(),
                      &failed = p["failed"].asString();

    if (state == "working")
    {
        return { done >= 0 ? tr("Working, %1%").arg(int(done * 100)) : tr("Working"), Tone::Accent, 1 };
    }

    if (failed == "remove")
    {
        return { tr("Not removed"), Tone::Danger, 0 };
    }

    if (failed == "install")
    {
        return { state == "update" ? tr("Update failed") : tr("Install failed"), Tone::Danger, 0 };
    }

    using S = SoftwareOffer::Standing;
    const S s = SoftwareOffer::standing(state, install, p["request"].asString());
    const auto stands = [s](const QString& text, Tone tone)
    {
        return Standing
        {
            text,
            tone,
            2 + int(s)
        };
    };

    switch (s)
    {
    case S::UpdateReady:
        return stands(tr("Update ready"), Tone::Accent);
    case S::Waiting:
        return stands(tr("Installs later"), Tone::Accent);
    case S::Installed:
        return stands(tr("Installed"), Tone::Success);
    case S::Withdrawn:
        return stands(tr("No longer offered"), Tone::Warning);
    case S::Asked:
        return stands(tr("Asked for"), Tone::Neutral);
    case S::Available:
        return stands(tr("Available"), Tone::Neutral);
    case S::NeedsApproval:
        return stands(tr("Needs approval"), Tone::Neutral);
    case S::Unavailable:
        break;
    }

    const bool later = install == "no-version" || install == "not-yet" || install == "policy";
    return stands(later ? tr("Not available yet") : tr("Not available"), Tone::Neutral);
}

SoftwareShelf::Item SoftwareDesk::item(const Json& p) const
{
    const std::string id = p["id"].asString();
    const auto progress = p["state"].asString() == "working" ? client().progress(id) : std::nullopt;
    const Standing s = standing(p, progress ? progress->done : -1);
    SoftwareShelf::Item i;
    i.id = QString::fromStdString(id);
    i.name = words(p["name"]);
    i.summary = words(p["summary"]);
    i.publisher = words(p["publisher"]);
    i.category = words(p["category"]);
    i.installed = !p["installed"].asString().empty();
    // while something is done with it, it stays where it was looked for
    const bool working = p["state"].asString() == "working";
    i.standing = working
                     ? (i.installed ? SoftwareOffer::Standing::Installed : SoftwareOffer::Standing::Available)
                     : SoftwareOffer::standing(p["state"].asString(), p["install"].asString(), p["request"].asString());
    i.version = words(i.installed && p["state"].asString() != "update" ? p["installed"] : p["version"]);

    for (const Json& t : p["tags"].array())
    {
        i.tags << words(t);
    }

    i.icon = words(p["icon"]);
    i.line = s.text;
    i.tone = s.tone;
    i.rank = s.rank;

    if (s.rank == 2 + int(i.standing))
    {
        i.mark = SoftwareOffer::mark(i.standing); // nothing runs and nothing failed
    }

    i.progress = progress ? progress->done : -1;
    return i;
}

void SoftwareDesk::refresh()
{
    const client::PortalClient& c = client();
    if (c.loaded())
    {
        m_offered = c.offers();
        QList<SoftwareShelf::Group> categories, collections;

        for (const Json& g : c.categories())
        {
            categories << SoftwareShelf::Group
            {
                words(g["id"]),
                words(g["name"]),
                words(g["parent"]),
                {}
            };
        }

        for (const Json& g : c.collections())
        {
            QStringList in;

            for (const Json& p : g["packages"].array())
            {
                in << words(p);
            }

            collections << SoftwareShelf::Group
            {
                words(g["id"]),
                words(g["name"]),
                {},
                in
            };
        }

        QList<SoftwareShelf::Item> items;

        for (const Json& p : c.packages())
        {
            items << item(p);
        }

        m_shelf.put(std::move(items));
        m_shelf.groups(std::move(categories), std::move(collections));

        if (m_open)
        {
            m_link.client().loadDetails(m_shelf.current().toStdString());
        }
    }
    else
    {
        m_shelf.waiting(c.connected() && c.problem().empty() ? SoftwareShelf::Loading : SoftwareShelf::Failed);
    }

    emit changed();
}

void SoftwareDesk::progressed(const QString& id)
{
    if (const Json* p = client().package(id.toStdString()))
    {
        m_shelf.change(item(*p));
    }

    if (id == m_shelf.current())
    {
        emit changed();
    }
}

void SoftwareDesk::answer(const QString& verb, const QString& id, const QString& why)
{
    m_sent.remove(id);
    emit changed();

    if (why.isEmpty())
    {
        if (verb == u"request")
        {
            emit said(tr("%1 was asked for.").arg(nameOf(id)), false);
        }

        return;
    }

    const QString what = verb == u"remove"    ? tr("%1 was not removed: %2")
                         : verb == u"request" ? tr("%1 was not asked for: %2")
                                              : tr("%1 was not installed: %2");
    emit said(what.arg(nameOf(id), reason(why.toStdString())), true);
}

QString SoftwareDesk::notice() const
{
    if (online() && client().loaded() && client().expired())
    {
        return tr("The software list has expired. Nothing can be installed until a new one comes.");
    }

    return {};
}

QString SoftwareDesk::failure() const
{
    if (!online())
    {
        return tr("The updater is not running. This window connects by itself.");
    }

    return QString::fromStdString(client().problem());
}

// ---------------------------------------------------------------- the open package

const Json& SoftwareDesk::one() const
{
    static const Json none = Json::Object{};
    const Json* p = client().package(m_shelf.current().toStdString());
    return p ? *p : none;
}

QString SoftwareDesk::detail(const char* key) const
{
    return words(client().detailsOf(m_shelf.current().toStdString())[key]);
}

QString SoftwareDesk::nameOf(const QString& id) const
{
    const Json* p = client().package(id.toStdString());
    return p ? words((*p)["name"]) : id;
}

QString SoftwareDesk::name() const
{
    return text("name");
}

QString SoftwareDesk::state() const
{
    return standing(one(), -1).text;
}

int SoftwareDesk::tone() const
{
    return int(standing(one(), -1).tone);
}

QVariantList SoftwareDesk::facts() const
{
    QVariantList all;
    const auto fact = [&all](const QString& label, const QString& value)
    {
        if (!value.isEmpty())
        {
            all << QVariantMap
            {
                {
                    QStringLiteral("label"),
                    label
                },
                {
                    QStringLiteral("value"),
                    value
                }
            };
        }
    };

    const Json d = client().detailsOf(m_shelf.current().toStdString());
    fact(tr("Installed"), text("installed"));

    if (text("version") != text("installed"))
    {
        fact(text("installed").isEmpty() ? tr("Version") : tr("Newest"), text("version"));
    }

    fact(tr("Category"), m_shelf.categoryName(text("category")));
    QStringList licences;

    for (const Json& l : d["licenses"].array())
    {
        licences << words(l);
    }

    fact(tr("License"), licences.join(QStringLiteral(", ")));
    fact(tr("Website"), homepage());

    if (const std::string by = d["by"].asString(); !by.empty() && installed())
    {
        fact(tr("Chosen by"), by == "person" ? tr("Somebody at this computer") : tr("Your organization"));
    }

    return all;
}

QString SoftwareDesk::mainText() const
{
    const std::string state = one()["state"].asString(), install = one()["install"].asString();

    if (state.empty() || state == "working" || install == "installed" || state == "withdrawn" || install == "managed")
    {
        return {};
    }

    if (install == "approval")
    {
        return tr("Ask for it…");
    }

    return state == "update" ? tr("Update") : tr("Install");
}

bool SoftwareDesk::canMain() const
{
    if (!online() || m_sent.contains(m_shelf.current()) || mainText().isEmpty())
    {
        return false;
    }

    const std::string install = one()["install"].asString();
    return install.empty() || (install == "approval" && one()["request"].asString().empty());
}

QString SoftwareDesk::why() const
{
    const std::string install = one()["install"].asString(), request = one()["request"].asString(),
                      failed = one()["failed"].asString();

    if (working())
    {
        return {};
    }

    if (install == "approval")
    {
        if (request == "asked")
        {
            return tr("Requested. An administrator decides.");
        }

        if (request.empty() && one()["declined"].asBool())
        {
            return tr("An administrator denied it. You can ask again.");
        }

        return request.empty() ? tr("An administrator decides.")
                               : tr("It needs an administrator's approval, and asking is turned off on this computer.");
    }

    if (install == "managed")
    {
        return tr("This computer's settings manage it.");
    }

    if (!mainText().isEmpty() && !install.empty())
    {
        return reason(install);
    }

    if (failed == "install")
    {
        return tr("The last install did not work.");
    }

    return failed == "remove" ? tr("The last try to remove it did not work.") : QString();
}

QString SoftwareDesk::removeWhy() const
{
    const std::string remove = one()["remove"].asString();
    return !installed() || remove.empty() || remove == "working" || remove == "managed" ? QString() : reason(remove);
}

double SoftwareDesk::progress() const
{
    const auto p = client().progress(m_shelf.current().toStdString());
    return working() && p ? p->done : -1;
}

QString SoftwareDesk::line() const
{
    const auto p = client().progress(m_shelf.current().toStdString());

    if (!working())
    {
        return {};
    }

    if (!p)
    {
        return tr("Waiting for its turn");
    }

    return WorkWords::progressLine(QJsonObject
    {
        { QStringLiteral("phase"), QString::fromStdString(p->phase) },
        { QStringLiteral("remaining"), p->remaining }
    });
}

QString SoftwareDesk::topCategory() const
{
    return m_shelf.topOf(text("category"));
}

void SoftwareDesk::openPackage(const QString& id)
{
    if (!m_shelf.item(id))
    {
        return;
    }

    const bool same = m_shelf.current() == id;
    m_open = true;
    m_shelf.select(id);

    if (same)
    {
        m_link.client().loadDetails(id.toStdString());
    }

    emit openChanged();
    emit changed();
}

void SoftwareDesk::close()
{
    if (!m_open)
    {
        return;
    }

    m_open = false;
    emit openChanged();
}

void SoftwareDesk::show(const QString& id)
{
    if (m_shelf.rowOf(id) < 0)
    {
        m_shelf.clearFilters();
    }

    openPackage(id);
}

void SoftwareDesk::openHomepage() const
{
    quick_style::ReleaseNotes::open(QUrl(homepage()));
}

// ---------------------------------------------------------------- doing something with it

void SoftwareDesk::act()
{
    if (!canMain())
    {
        return;
    }

    if (one()["install"].asString() == "approval")
    {
        return begin(Request);
    }

    m_sent << m_shelf.current();
    m_link.client().install(m_shelf.current().toStdString());
    emit changed();
}

// Of the collection that is looked at: what can be installed now, and what has to be asked for.
SoftwareDesk::Question SoftwareDesk::all() const
{
    Question q;
    const SoftwareShelf::Group* c = m_shelf.collection();

    if (!c || !online())
    {
        return q;
    }

    for (const QString& id : c->packages)
    {
        const Json* p = client().package(id.toStdString());

        if (!p || m_sent.contains(id))
        {
            continue;
        }

        const std::string& install = (*p)["install"].asString();
        if (install.empty())
        {
            q.install << id;
        }
        else if (install == "approval" && (*p)["request"].asString().empty())
        {
            q.request << id;
        }
    }

    const auto named = [this](const QStringList& ids)
    {
        QStringList names;

        for (const QString& id : ids)
        {
            names << nameOf(id);
        }

        return listed(names);
    };

    q.matter = All;
    q.title = c->name;
    QStringList parts;

    if (!q.install.isEmpty())
    {
        parts << tr("Installs %1: %2.").arg(q.install.size()).arg(named(q.install));
    }

    if (!q.request.isEmpty())
    {
        parts << tr("Asks an administrator for %1: %2.").arg(q.request.size()).arg(named(q.request));
    }

    q.words = parts.join(QStringLiteral("\n"));
    q.verb = q.install.isEmpty() ? tr("Ask for %1").arg(q.request.size()) : tr("Install %1").arg(q.install.size());
    return q;
}

QString SoftwareDesk::allText() const
{
    const Question q = all();

    if (q.install.isEmpty() && q.request.isEmpty())
    {
        return {};
    }

    return q.verb + QStringLiteral("…");
}

void SoftwareDesk::begin(Matter matter)
{
    const QString id = m_shelf.current();
    if (matter == All)
    {
        m_question = all();
    }
    else if (matter == Remove && canRemove())
    {
        m_question =
        {
            Remove,
            id,
            tr("Remove %1?").arg(name()),
            tr("It is removed for everyone who uses this computer."),
            tr("Remove"),
            {},
            {}
        };
    }
    else if (matter == Request && canMain())
    {
        m_question =
        {
            Request,
            id,
            tr("Ask for %1").arg(name()),
            tr("An administrator sees this computer's ID, the package and your note."),
            tr("Ask"),
            {},
            {}
        };
    }
    else
    {
        return;
    }

    emit asked();
}

QString SoftwareDesk::noteProblem(const QString& note) const
{
    return SoftwareOffer::validNote(note.trimmed().toStdString())
               ? QString()
               : tr("At most %1 characters, without control characters.").arg(SoftwareOffer::kMaxNote);
}

void SoftwareDesk::confirm(const QString& note)
{
    const Question q = std::exchange(m_question, {});
    emit asked();
    client::PortalClient& c = m_link.client();

    if (q.matter == Remove)
    {
        m_sent << q.id;
        c.remove(q.id.toStdString());
    }

    if (q.matter == Request)
    {
        m_sent << q.id;
        c.request(q.id.toStdString(), note.trimmed().toStdString());
    }

    for (const QString& id : q.install)
    {
        m_sent << id;
        c.install(id.toStdString());
    }

    for (const QString& id : q.request)
    {
        m_sent << id;
        c.request(id.toStdString(), {});
    }

    emit changed();
}

void SoftwareDesk::forget()
{
    if (m_question.matter == Nothing)
    {
        return;
    }

    m_question = {};
    emit asked();
}

} // namespace updraft::ui
