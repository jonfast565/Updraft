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

}

QString SoftwareDesk::listed(const QStringList& names)
{
    constexpr qsizetype kMost = 12;
    const QString some = names.mid(0, kMost).join(QStringLiteral(", "));
    return names.size() <= kMost ? some : SoftwareDesk::tr("%1 and %2 more").arg(some).arg(names.size() - kMost);
}

SoftwareDesk::SoftwareDesk(const QStringList& agents, QObject* parent)
    : QObject(parent),
      m_link(agents),
      m_shelf(&m_link.pictures())
{
    connect(&m_link, &PortalLink::changed, this, &SoftwareDesk::refresh);
    connect(&m_link, &PortalLink::progressed, this, &SoftwareDesk::progressed);
    connect(&m_link, &PortalLink::answered, this, &SoftwareDesk::answer);
    const auto onDetailed = [this](const QString& id)
    {
        if (id == m_shelf.current())
        {
            emit changed();
        }
    };

    connect(&m_link, &PortalLink::detailed, this, onDetailed);
    const auto onCame = [this](const QString& hash)
    {
        if (hash == text("icon"))
        {
            emit changed();
        }
    };

    connect(&m_link.pictures(), &quick_style::PictureShelf::came, this, onCame);
    connect(&m_shelf, &SoftwareShelf::askedChanged, this, &SoftwareDesk::changed); // the collection that is looked at
    const auto onCurrentChanged = [this]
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
    };

    connect(&m_shelf, &SoftwareShelf::currentChanged, this, onCurrentChanged);
}

void SoftwareDesk::keepIn(std::unique_ptr<QSettings> settings)
{
    m_shelf.keepIn(settings.get());
    m_settings = std::move(settings);
}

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
    const std::string& state = p["state"].asString();
    const std::string& install = p["install"].asString();
    const std::string& failed = p["failed"].asString();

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
    const S standing = SoftwareOffer::standing(state, install, p["request"].asString());
    const auto stands = [standing](const QString& text, Tone tone)
    {
        return Standing
        {
            text,
            tone,
            2 + int(standing)
        };
    };

    switch (standing)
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
    const Standing currentStanding = standing(p, progress ? progress->done : -1);
    SoftwareShelf::Item item;
    item.id = QString::fromStdString(id);
    item.name = words(p["name"]);
    item.summary = words(p["summary"]);
    item.publisher = words(p["publisher"]);
    item.category = words(p["category"]);
    item.installed = !p["installed"].asString().empty();
    // while something is done with it, it stays where it was looked for
    const bool working = p["state"].asString() == "working";
    item.standing =
        working ? (item.installed ? SoftwareOffer::Standing::Installed : SoftwareOffer::Standing::Available)
                : SoftwareOffer::standing(p["state"].asString(), p["install"].asString(), p["request"].asString());
    item.version = words(item.installed && p["state"].asString() != "update" ? p["installed"] : p["version"]);

    for (const Json& t : p["tags"].array())
    {
        item.tags << words(t);
    }

    item.icon = words(p["icon"]);
    item.line = currentStanding.text;
    item.tone = currentStanding.tone;
    item.rank = currentStanding.rank;

    if (currentStanding.rank == 2 + int(item.standing))
    {
        item.mark = SoftwareOffer::mark(item.standing); // nothing runs and nothing failed
    }

    item.progress = progress ? progress->done : -1;
    return item;
}

void SoftwareDesk::refresh()
{
    const client::PortalClient& portalClient = client();
    if (portalClient.loaded())
    {
        m_offered = portalClient.offers();
        QList<SoftwareShelf::Group> categories;
        QList<SoftwareShelf::Group> collections;

        for (const Json& g : portalClient.categories())
        {
            categories << SoftwareShelf::Group
            {
                words(g["id"]),
                words(g["name"]),
                words(g["parent"]),
                {}
            };
        }

        for (const Json& g : portalClient.collections())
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

        for (const Json& p : portalClient.packages())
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
        m_shelf.waiting(portalClient.connected() && portalClient.problem().empty() ? SoftwareShelf::Loading
                                                                                   : SoftwareShelf::Failed);
    }

    emit changed();
}

void SoftwareDesk::progressed(const QString& id)
{
    if (const Json* package = client().package(id.toStdString()))
    {
        m_shelf.change(item(*package));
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

const Json& SoftwareDesk::one() const
{
    static const Json none = Json::Object{};
    const Json* package = client().package(m_shelf.current().toStdString());
    return package ? *package : none;
}

QString SoftwareDesk::detail(const char* key) const
{
    return words(client().detailsOf(m_shelf.current().toStdString())[key]);
}

QString SoftwareDesk::nameOf(const QString& id) const
{
    const Json* package = client().package(id.toStdString());
    return package ? words((*package)["name"]) : id;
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
        if (value.isEmpty())
        {
            return;
        }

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
    };

    const Json details = client().detailsOf(m_shelf.current().toStdString());
    fact(tr("Installed"), text("installed"));

    if (text("version") != text("installed"))
    {
        fact(text("installed").isEmpty() ? tr("Version") : tr("Newest"), text("version"));
    }

    fact(tr("Category"), m_shelf.categoryName(text("category")));
    QStringList licences;

    for (const Json& l : details["licenses"].array())
    {
        licences << words(l);
    }

    fact(tr("License"), licences.join(QStringLiteral(", ")));
    fact(tr("Website"), homepage());

    if (const std::string by = details["by"].asString(); !by.empty() && installed())
    {
        fact(tr("Chosen by"), by == "person" ? tr("Somebody at this computer") : tr("Your organization"));
    }

    return all;
}

QString SoftwareDesk::mainText() const
{
    const std::string state = one()["state"].asString();
    const std::string install = one()["install"].asString();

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
    const std::string install = one()["install"].asString();
    const std::string request = one()["request"].asString();
    const std::string failed = one()["failed"].asString();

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
    const auto progress = client().progress(m_shelf.current().toStdString());
    return working() && progress ? progress->done : -1;
}

QString SoftwareDesk::line() const
{
    const auto progress = client().progress(m_shelf.current().toStdString());

    if (!working())
    {
        return {};
    }

    if (!progress)
    {
        return tr("Waiting for its turn");
    }

    return WorkWords::progressLine(QJsonObject
    {
        { QStringLiteral("phase"), QString::fromStdString(progress->phase) },
        { QStringLiteral("remaining"), progress->remaining }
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
    Question question;
    const SoftwareShelf::Group* group = m_shelf.collection();

    if (!group || !online())
    {
        return question;
    }

    for (const QString& id : group->packages)
    {
        const Json* package = client().package(id.toStdString());

        if (!package || m_sent.contains(id))
        {
            continue;
        }

        const std::string& install = (*package)["install"].asString();
        if (install.empty())
        {
            question.install << id;
        }
        else if (install == "approval" && (*package)["request"].asString().empty())
        {
            question.request << id;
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

    question.matter = All;
    question.title = group->name;
    QStringList parts;

    if (!question.install.isEmpty())
    {
        parts << tr("Installs %1: %2.").arg(question.install.size()).arg(named(question.install));
    }

    if (!question.request.isEmpty())
    {
        parts << tr("Asks an administrator for %1: %2.").arg(question.request.size()).arg(named(question.request));
    }

    question.words = parts.join(QStringLiteral("\n"));
    question.verb = question.install.isEmpty() ? tr("Ask for %1").arg(question.request.size())
                                               : tr("Install %1").arg(question.install.size());
    return question;
}

QString SoftwareDesk::allText() const
{
    const Question question = all();

    if (question.install.isEmpty() && question.request.isEmpty())
    {
        return {};
    }

    return question.verb + QStringLiteral("…");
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
    const Question question = std::exchange(m_question, {});
    emit asked();
    client::PortalClient& portalClient = m_link.client();

    if (question.matter == Remove)
    {
        m_sent << question.id;
        portalClient.remove(question.id.toStdString());
    }

    if (question.matter == Request)
    {
        m_sent << question.id;
        portalClient.request(question.id.toStdString(), note.trimmed().toStdString());
    }

    for (const QString& id : question.install)
    {
        m_sent << id;
        portalClient.install(id.toStdString());
    }

    for (const QString& id : question.request)
    {
        m_sent << id;
        portalClient.request(id.toStdString(), {});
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
