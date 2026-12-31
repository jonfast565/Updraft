#include "updraft/catalog_ui/AssignDesk.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/console_core/ServerCalls.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/ServerReason.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/model/SoftwareOffer.h"

#include <QJsonDocument>
#include <QLocale>

#include <algorithm>

namespace updraft::fleet_ui
{

using base::Json;
using fleet::MachineSelector;
using ui_style::Tone;

namespace
{

const QString kAssignments = QStringLiteral("/admin/assignments");
const QString kRequests = QStringLiteral("/admin/software-requests");

QString machines(qint64 n)
{
    return n == 1 ? AssignDesk::tr("1 machine") : AssignDesk::tr("%1 machines").arg(n);
}

}

QString AssignDesk::q(const std::string& s)
{
    return QString::fromStdString(s);
}

QString AssignDesk::day(const QJsonValue& at)
{
    return QLocale().toString(QDateTime::fromString(at.toString(), Qt::ISODate).toLocalTime(), QLocale::ShortFormat);
}

bool AssignDesk::matches(const QString& search, const QString& text)
{
    const QStringList wanted = search.split(u' ', Qt::SkipEmptyParts);

    const auto cmp = [&](const QString& w)
    {
        return text.contains(w, Qt::CaseInsensitive);
    };

    return std::ranges::all_of(wanted, cmp);
}

AssignDesk::AssignDesk(ConsoleCore* core, CatalogStore* store, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_store(store),
      m_form(core, store),
      m_live(core->client()),
      m_list({ "group", "text", "line", "tone" }),
      m_rows({ "machine", "software", "said", "tone" })
{
    m_live.setTopics({ QStringLiteral("assignments") });
    m_live.setInterval(60000);
    connect(&m_live, &LiveTimer::timeout, this, &AssignDesk::load);

    const auto begin = [this]
    {
        if (m_live.isActive())
        {
            return;
        }

        m_live.start();
        load();
    };

    auto onConnectionChanged = [begin](bool ok)
    {
        if (ok)
        {
            begin();
        }
    };

    connect(core->client(), &QtFleetClient::connectionChanged, this, std::move(onConnectionChanged));

    auto onChanged = [this, begin]
    {
        if (m_core->session()->session())
        {
            begin();
        }

        emit changed();
    };

    connect(core->session(), &SessionController::changed, this, std::move(onChanged));
    connect(store, &CatalogStore::changed, this, &AssignDesk::show); // names come from these
    connect(core->sorting(), &FleetSorting::changed, this, &AssignDesk::show);
    connect(core->client(), &QtFleetClient::machinesChanged, this, &AssignDesk::show);

    const auto onFinished = [this](qint64 id)
    {
        m_core->showNotice(tr("Assigned."), Tone::Success);
        m_search.clear();
        m_chosen = QStringLiteral("assigned:%1").arg(id); // the list has it with the next answer
        m_detail = {};
        load();
    };

    connect(&m_form, &AssignForm::finished, this, onFinished);
}

void AssignDesk::empty()
{
    m_live.stop();
    m_got = false;
    m_assigned = m_requests = QJsonArray();
    m_detail = {};
    m_chosen.clear();
    m_problem.clear();
    m_form.close();
    show();
}

// A timer asks, so it does not keep the session alive.
void AssignDesk::ask(const QString& path, std::function<void(const QJsonObject&)> take)
{
    auto done = [self = QPointer(this), take = std::move(take)](int status, const QJsonObject& body)
    {
        if (!self || !self->m_live.isActive())
        {
            return;
        }

        self->m_problem = status == 200 ? QString() : ServerReason::text(status, body.value(u"message").toString());

        if (status == 200)
        {
            take(body);
        }

        self->show();
    };

    m_core->client()->poll(path, std::move(done));
}

// The chosen one comes last, so that it is one the list has.
void AssignDesk::load()
{
    if (m_core->session()->gate()->may("operator"))
    {
        const auto take = [this](const QJsonObject& body)
        {
            m_requests = body.value(u"requests").toArray();
        };

        ask(kRequests, take);
    }
    else
    {
        m_requests = QJsonArray();
    }

    const auto onAssignments = [this](const QJsonObject& body)
    {
        m_assigned = body.value(u"assignments").toArray();
        m_got = true;
        loadOne();
    };

    ask(kAssignments, onAssignments);
}

void AssignDesk::loadOne()
{
    if (m_chosen.isEmpty() || request())
    {
        return;
    }

    const QString path = pathOfChosen();

    auto done = [self = QPointer(this), path](int status, const QJsonObject& body)
    {
        if (!self || status != 200 || path != self->pathOfChosen())
        {
            return;
        }

        self->m_detail = body;
        self->showRows();
    };

    m_core->client()->poll(path, std::move(done));
}

QString AssignDesk::pathOfChosen() const
{
    return (request() ? kRequests : kAssignments) + u'/' + m_chosen.section(u':', 1);
}

QString AssignDesk::packageName(const QString& id) const
{
    const auto* found = m_store->catalog().find(id.toStdString());

    return found ? q(found->name) : id;
}

QString AssignDesk::machineName(const QString& id) const
{
    const QJsonObject machine = m_core->calls()->machineById(id);

    return machine.isEmpty() ? id.left(12) : MachinesModel::displayName(machine);
}

QString AssignDesk::nameOf(const QJsonObject& o) const
{
    if (const QString one = o.value(u"package").toString(); !one.isEmpty())
    {
        return packageName(one);
    }

    const std::string collection = o.value(u"collection").toString().toStdString();

    for (const auto& c : m_store->catalog().collections)
    {
        if (c.id == collection)
        {
            return q(c.name);
        }
    }

    if (!collection.empty())
    {
        return q(collection);
    }

    QStringList names;

    for (const QJsonValue& p : o.value(u"packages").toArray())
    {
        names << packageName(p.toString());
    }

    return names.size() > 3 ? tr("%1 and %2 more").arg(names.mid(0, 3).join(QStringLiteral(", "))).arg(names.size() - 3)
                            : names.join(QStringLiteral(", "));
}

MachineSelector AssignDesk::targetOf(const QJsonObject& a)
{
    const auto parsed =
        Json::parse(QJsonDocument(a.value(u"target").toObject()).toJson(QJsonDocument::Compact).toStdString());

    return (parsed ? MachineSelector::parse(*parsed, nullptr) : std::nullopt).value_or(MachineSelector());
}

QString AssignDesk::whoOf(const QJsonObject& a) const
{
    const MachineSelector selector = targetOf(a);

    const auto said = [this](const MachineSelector::Part& p)
    {
        return SelectorModel::said(p, m_core->client()->machines(), *m_core->sorting());
    };

    return selector.except.empty() ? said(selector.include)
                                   : tr("%1, but not %2").arg(said(selector.include), said(selector.except));
}

void AssignDesk::show()
{
    QList<QVariantMap> rows;

    const auto row = [&](const QString& key, const QString& group, const QString& text, const QString& line, Tone tone)
    {
        if (!matches(m_search, text + u' ' + line))
        {
            return;
        }

        rows << QVariantMap
        {
            {
                "key",
                key
            },
            {
                "group",
                group
            },
            {
                "text",
                text
            },
            {
                "line",
                line
            },
            {
                "tone",
                int(tone)
            }
        };
    };

    for (const QJsonValue& v : m_requests)
    {
        row(QStringLiteral("request:%1").arg(v[u"id"].toInteger()), tr("Requests"), nameOf(v.toObject()),
            tr("For %1").arg(machineName(v[u"machine"].toString())), Tone::Neutral);
    }

    for (const QJsonValue& v : m_assigned)
    {
        const qint64 asks = v[u"asks"].toInteger();

        row(QStringLiteral("assigned:%1").arg(v[u"id"].toInteger()),
            v[u"standing"].toBool() ? tr("Standing") : tr("Once"), nameOf(v.toObject()),
            tr("%1: %2").arg(whoOf(v.toObject()), stateOf(v)), asks > 0 ? Tone::Warning : Tone::Neutral);
    }

    const auto isBefore = [](const QVariantMap& a, const QVariantMap& b)
    {
        const auto rank = [](const QVariantMap& r)
        {
            return r["key"].toString().startsWith(u"request:") ? 0 : r["group"].toString() == tr("Standing") ? 1 : 2;
        };

        return rank(a) < rank(b);
    };

    std::ranges::stable_sort(rows, isBefore);
    m_list.put(rows);

    if (m_got && m_search.isEmpty() && one().isEmpty())
    {
        m_chosen = rows.isEmpty() ? QString() : rows.first().value("key").toString();
        m_detail = {};
        loadOne();
    }

    showRows();
}

QString AssignDesk::stateOf(const QJsonValue& v)
{
    const qint64 asks = v[u"asks"].toInteger();
    const qint64 missing = v[u"missing"].toInteger();

    return asks > 0      ? (asks == 1 ? tr("1 more matches") : tr("%1 more match").arg(asks))
           : missing > 0 ? tr("%1 of %2 installed")
                               .arg(v[u"has"].toInteger())
                               .arg(v[u"has"].toInteger() + missing + v[u"unknown"].toInteger())
                         : machines(v[u"machines"].toInteger());
}

void AssignDesk::setSearch(const QString& s)
{
    if (s == m_search)
    {
        return;
    }

    m_search = s;
    show();
}

void AssignDesk::choose(const QString& key)
{
    if (key == m_chosen || m_list.rowOf(key) < 0)
    {
        return;
    }

    m_chosen = key;
    m_detail = {};
    m_rowSearch.clear();
    showRows();
    loadOne();
}

int AssignDesk::state() const
{
    if (m_list.count() > 0)
    {
        return Shown;
    }

    if (!m_got)
    {
        return m_problem.isEmpty() ? Loading : Failed;
    }

    return m_search.isEmpty() ? Empty : NoMatch;
}

QString AssignDesk::title() const
{
    static const QHash<int, QString> titles
    {
        {
            Loading,
            tr("Loading")
        },
        {
            Empty,
            tr("Nothing is assigned")
        },
        {
            NoMatch,
            tr("No match")
        },
        {
            Failed,
            tr("The assignments can't be loaded")
        }
    };

    return titles.value(state());
}

QString AssignDesk::words() const
{
    return state() == Empty    ? tr("Assigned software installs without anyone requesting it.")
           : state() == Failed ? m_problem
                               : QString();
}

int AssignDesk::waiting() const
{
    const auto matches = [](const QJsonValue& a)
    {
        return a[u"asks"].toInteger() > 0;
    };

    return int(m_requests.size() + std::ranges::count_if(m_assigned, matches));
}

QString AssignDesk::waitingText() const
{
    QStringList out;

    if (const auto size = m_requests.size(); size > 0)
    {
        out << (size == 1 ? tr("1 request for software") : tr("%1 requests for software").arg(size));
    }

    if (const auto n = waiting() - m_requests.size(); n > 0)
    {
        out << (n == 1 ? tr("1 assignment to confirm") : tr("%1 assignments to confirm").arg(n));
    }

    return out.join(QStringLiteral(", "));
}

QJsonObject AssignDesk::one() const
{
    const qint64 id = m_chosen.section(u':', 1).toLongLong();

    if (m_chosen.isEmpty())
    {
        return {};
    }

    for (const QJsonValue& v : request() ? m_requests : m_assigned)
    {
        if (v[u"id"].toInteger() == id)
        {
            return v.toObject();
        }
    }

    return {};
}

QString AssignDesk::name() const
{
    return nameOf(one());
}

QString AssignDesk::note() const
{
    return request() ? one().value(u"note").toString() : QString();
}

QVariantList AssignDesk::facts() const
{
    const QJsonObject object = one();

    if (object.isEmpty())
    {
        return {};
    }

    QVariantList out;

    const auto fact = [&](const QString& label, const QString& value)
    {
        if (value.isEmpty())
        {
            return;
        }

        out << QVariantMap
        {
            {
                "label",
                label
            },
            {
                "value",
                value
            }
        };
    };

    if (request())
    {
        fact(tr("Machine"), machineName(object.value(u"machine").toString()));
        fact(tr("Asked"), day(object.value(u"at")));
        return out;
    }

    if (object.contains(u"collection"))
    {
        QStringList names;

        for (const QJsonValue& p : object.value(u"packages").toArray())
        {
            names << packageName(p.toString());
        }

        fact(tr("Packages"), names.join(QStringLiteral(", ")));
    }

    fact(tr("For"), whoOf(object));
    fact(tr("When"), !object.value(u"standing").toBool() ? tr("Once, for the matches at that time")
                                                         : tr("Also for machines that match later"));
    fact(tr("Removing"),
         object.value(u"required").toBool() ? tr("Nobody at the machine can") : tr("As the catalogue says"));
    fact(tr("Assigned"), tr("%1 by %2").arg(day(object.value(u"at")), object.value(u"by").toString()));
    return out;
}

QString AssignDesk::asks() const
{
    const qint64 n = request() ? 0 : one().value(u"asks").toInteger();

    return n == 0   ? QString()
           : n == 1 ? tr("1 more machine matches. It gets nothing until you confirm.")
                    : tr("%1 more machines match. They get nothing until you confirm.").arg(n);
}

bool AssignDesk::failed() const
{
    const QJsonArray rows = m_detail[u"rows"].toArray();

    const auto matches = [](const QJsonValue& r)
    {
        return r[u"why"].toString() == u"failed" || r[u"why"].toString() == u"removed";
    };

    return std::ranges::any_of(rows, matches);
}

QString AssignDesk::untold() const
{
    return !request() && one().value(u"unknown").toInteger() > 0
               ? tr("Some machines don't report what they have. Turn on report.software there.")
               : QString();
}

void AssignDesk::setRowSearch(const QString& s)
{
    if (s == m_rowSearch)
    {
        return;
    }

    m_rowSearch = s;
    showRows();
}

// What needs a person first, then what is on its way, what can't be told, and what is done.
void AssignDesk::showRows()
{
    QList<std::pair<int, QVariantMap>> all;

    for (const QJsonValue& v : m_detail[u"rows"].toArray())
    {
        const QString state = v[u"state"].toString();
        const QString why = v[u"why"].toString();
        const QString id = v[u"machine"].toString();
        const QString package = v[u"package"].toString();
        const bool has = state == u"has";
        const bool unknown = state == u"unknown";
        const bool bad = why == u"failed";
        const QString said = has             ? tr("Installed")
                             : unknown       ? tr("Unknown")
                             : why.isEmpty() ? tr("On its way")
                                             : q(SoftwareOffer::text(why.toStdString()));
        const Tone tone = has                          ? Tone::Success
                          : bad                        ? Tone::Danger
                          : !unknown && !why.isEmpty() ? Tone::Warning
                                                       : Tone::Neutral;
        const QVariantMap row = machineRow(id, package, said, tone);
        if (matches(m_rowSearch,
                    row["machine"].toString() + u' ' + row["software"].toString() + u' ' + said + u' ' + id))
        {
            all << std::pair(has ? 3 : unknown ? 2 : why.isEmpty() ? 1 : 0, row);
        }
    }

    const auto isBefore = [](const auto& a, const auto& b)
    {
        return a.first < b.first;
    };

    std::ranges::stable_sort(all, isBefore);

    QList<QVariantMap> rows;

    for (const auto& [rank, row] : all)
    {
        rows << row;
    }

    m_rows.put(rows);
    emit changed();
}

QVariantMap AssignDesk::machineRow(const QString& id, const QString& package, const QString& said, Tone tone) const
{
    return
    {
        { "key", id + u'|' + package },
        { "machine", machineName(id) },
        { "software", packageName(package) },
        { "said", said },
        { "tone", int(tone) }
    };
}

void AssignDesk::send(const QByteArray& method, const QString& path, const Json& body, const QString& done)
{
    const auto tellAnswer = [self = QPointer(this), done](int status, const QJsonObject& answer)
    {
        if (!self)
        {
            return;
        }

        self->m_core->showNotice(status == 200 ? done : ServerReason::text(status, answer.value(u"message").toString()),
                                 status == 200 ? Tone::Success : Tone::Danger);
        self->load();
    };

    m_core->client()->request(method, path, body.isNull() ? QByteArray() : QByteArray::fromStdString(body.dump()),
                              tellAnswer);
}

void AssignDesk::answer(bool approve)
{
    if (!request() || !whyNot().isEmpty())
    {
        return;
    }

    send("POST", pathOfChosen(), Json().set("approve", approve),
         approve ? tr("Approved. %1 is on its way.").arg(name()) : tr("Denied."));
}

void AssignDesk::confirm()
{
    const qint64 n = one().value(u"asks").toInteger();

    if (request() || n == 0 || !whyNot().isEmpty() || !m_ask)
    {
        return;
    }

    const auto sendConfirmation = [this, n, path = pathOfChosen()]
    {
        send("POST", path + QStringLiteral("/confirm"), Json().set("reach", std::int64_t(n)), tr("Confirmed."));
    };

    m_ask(
    {
        n == 1 ? tr("Also for 1 more machine?") : tr("Also for %1 more machines?").arg(n),
        tr("%1 will be installed there.").arg(name()), tr("Confirm")
    },
          sendConfirmation);
}

void AssignDesk::again()
{
    if (!request() && whyNot().isEmpty())
    {
        send("POST", pathOfChosen() + QStringLiteral("/retry"), Json(Json::Object{}), tr("It tries again."));
    }
}

void AssignDesk::end()
{
    if (request() || one().isEmpty() || !whyNot().isEmpty() || !m_ask)
    {
        return;
    }

    auto endAssignment = [this, path = pathOfChosen()]
    {
        send("DELETE", path, {}, tr("Ended."));
    };

    m_ask({ tr("End “%1”?").arg(name()), tr("Installed copies stay. No other machine gets it."), tr("End") },
          std::move(endAssignment));
}

QString AssignDesk::whyNot() const
{
    return m_core->sorting()->whyNotApprove();
}

} // namespace updraft::fleet_ui
