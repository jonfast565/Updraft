#include "updraft/people_ui/JoiningDesk.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/SessionController.h"

#include <algorithm>

namespace updraft::fleet_ui
{

using ui_style::Tone;
using Machine = JoinDesk::Machine;

namespace
{

constexpr int kPrint = 64; // characters of a fingerprint

}

QString JoiningDesk::q(const std::string& s)
{
    return QString::fromStdString(s);
}

JoiningDesk::JoiningDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_form(core->joinDesk()),
      m_list({ "group", "text", "line", "end", "tone" }),
      m_live(core->client()),
      m_names(
          [](const QString&)
          {
              return QString();
          })
{
    const auto names = [this](const QString& id)
    {
        return nameLine(id);
    };

    m_names.setNames(names);
    connect(&m_names, &PickModel::changed, this, &JoiningDesk::changed);
    connect(desk(), &JoinDesk::changed, this, &JoiningDesk::refresh);
    connect(desk(), &JoinDesk::changed, &m_live,
            &LiveTimer::answered); // after the list was made: that takes its time too
    connect(desk(), &JoinDesk::said, core, &ConsoleCore::showNotice);
    connect(core->session(), &SessionController::changed, this, &JoiningDesk::askServer);
    connect(core->session(), &SessionController::changed, this, &JoiningDesk::changed);

    const auto onConnectionChanged = [this](bool ok)
    {
        if (ok)
        {
            askServer();
        }

        emit changed();
    };

    connect(core->client(), &QtFleetClient::connectionChanged, this, onConnectionChanged);
    m_live.setTopics({ QStringLiteral("machines") });
    m_live.setInterval(15000);
    connect(&m_live, &LiveTimer::timeout, this, &JoiningDesk::askServer);
}

QString JoiningDesk::why(const char* role) const
{
    const RoleGate* gate = m_core->session()->gate();

    return gate->may(role) ? QString() : gate->why(role);
}

void JoiningDesk::askServer()
{
    if (!m_core->client()->connected() || !why("operator").isEmpty())
    {
        return;
    }

    m_live.asked();
    desk()->poll();
}

void JoiningDesk::setShown(bool shown)
{
    if (shown == m_live.isActive())
    {
        return;
    }

    if (!shown)
    {
        return m_live.stop();
    }

    m_live.start();
    askServer();
}

void JoiningDesk::empty()
{
    m_form.close();
    closeAsked();
    closeNames();
    m_chosen.clear();
    m_search.clear();
    desk()->empty();
}

int JoiningDesk::groupOf(const Machine& m) const
{
    if (desk()->wrong(m))
    {
        return 0;
    }

    if (desk()->waits(m))
    {
        return 1;
    }

    return m.access == "open" ? 2 : 3;
}

QVariantMap JoiningDesk::rowOf(const Machine& m, int group) const
{
    static const QStringList groups
    {
        tr("Something is wrong"), tr("Waiting for a person"), tr("Vouched for"), tr("Shut out")
    };

    const bool other = !m.asked.empty() && m.access != "copied";
    return
    {
        { "key", QStringLiteral("machine:") + q(m.machine) },
        { "group", groups[group] },
        { "text", desk()->nameOf(q(m.machine)) },
        { "line", other ? tr("Another key asked to join") : desk()->standing(m) },
        { "end", JoinDesk::day(m.enrolled) },
        { "tone", int(other ? Tone::Danger : desk()->tone(m)) }
    };
}

QString JoiningDesk::codeName(const QJsonObject& c)
{
    const QString label = c.value(u"label").toString();

    return (label.isEmpty() ? c.value(u"hash").toString().left(12) : label) +
           (c.value(u"old").toBool() ? tr(" (old system)") : QString());
}

QVariantMap JoiningDesk::rowOf(const QJsonObject& c) const
{
    return
    {
        { "key", QStringLiteral("code:") + c.value(u"hash").toString() },
        { "group", tr("Codes") },
        { "text", codeName(c) },
        { "line", tr("Used %1 of %2").arg(c.value(u"used").toInt()).arg(c.value(u"uses").toInt()) },
        { "end", tr("until %1").arg(JoinDesk::day(c.value(u"until").toString().toStdString())) },
        { "tone", int(Tone::Neutral) }
    };
}

void JoiningDesk::refresh()
{
    QList<QVariantMap> rows;
    QList<QVariantMap> inGroup[kGroups];

    for (const Machine& m : desk()->machines())
    {
        const int group = groupOf(m);

        inGroup[group] << rowOf(m, group);
    }

    for (const auto& some : inGroup)
    {
        rows << some;
    }

    for (const QJsonValue& c : desk()->codes())
    {
        if (!c.toObject().value(u"ended").toBool())
        {
            rows << rowOf(c.toObject());
        }
    }

    m_any = !rows.isEmpty();

    const QString wanted = m_search.trimmed();

    const auto isOtherText = [&](const QVariantMap& r)
    {
        return !(r["text"].toString() + u' ' + r["line"].toString() + u' ' + r["key"].toString())
                    .contains(wanted, Qt::CaseInsensitive);
    };

    rows.removeIf(isOtherText);
    m_list.put(rows);

    if (m_list.rowOf(m_chosen) < 0)
    {
        m_chosen = rows.isEmpty() ? QString() : rows.first().value("key").toString();
    }

    dropOutdated();
    emit changed();
}

void JoiningDesk::choose(const QString& key)
{
    if (key == m_chosen || m_list.rowOf(key) < 0)
    {
        return;
    }

    m_chosen = key;
    emit changed();
}

void JoiningDesk::setSearch(const QString& search)
{
    if (search == m_search)
    {
        return;
    }

    m_search = search;
    refresh();
}

int JoiningDesk::state() const
{
    if (!why("operator").isEmpty())
    {
        return NotAllowed;
    }

    if (m_list.count() > 0)
    {
        return Shown;
    }

    if (m_any)
    {
        return NoMatch;
    }

    if (desk()->known())
    {
        return Empty;
    }

    return desk()->problem().isEmpty() ? Loading : Failed;
}

QString JoiningDesk::title() const
{
    static const QHash<int, QString> titles
    {
        {
            Loading,
            tr("Loading")
        },
        {
            Failed,
            tr("This can't be loaded")
        },
        {
            Empty,
            tr("Nothing has joined yet")
        },
        {
            NoMatch,
            tr("Nothing fits")
        },
        {
            NotAllowed,
            tr("Not for your role")
        }
    };

    return titles.value(state());
}

QString JoiningDesk::words() const
{
    if (state() == NotAllowed)
    {
        return why("operator");
    }

    return state() == Failed  ? desk()->problem()
           : state() == Empty ? tr("Make a code, and give it to a machine.")
                              : QString();
}

QJsonObject JoiningDesk::code() const
{
    if (!m_chosen.startsWith(u"code:"))
    {
        return {};
    }

    for (const QJsonValue& c : desk()->codes())
    {
        if (c.toObject().value(u"hash").toString() == id())
        {
            return c.toObject();
        }
    }

    return {};
}

QString JoiningDesk::name() const
{
    return machine() ? desk()->nameOf(id()) : code().isEmpty() ? QString() : codeName(code());
}

QVariantList JoiningDesk::warnings() const
{
    QVariantList out;
    const Machine* currentMachine = machine();

    const auto say = [&](const QString& text, Tone tone)
    {
        if (text.isEmpty())
        {
            return;
        }

        out << QVariantMap
        {
            {
                "text",
                text
            },
            {
                "tone",
                int(tone)
            }
        };
    };

    if (!currentMachine)
    {
        return out;
    }

    say(JoinDesk::otherKey(*currentMachine), Tone::Danger);
    say(q(currentMachine->note), Tone::Warning);
    return out;
}

QVariantList JoiningDesk::facts() const
{
    QVariantList out;

    const auto fact = [&](const QString& name, const QString& value)
    {
        if (value.isEmpty())
        {
            return;
        }

        out << QVariantMap
        {
            {
                "name",
                name
            },
            {
                "value",
                value
            }
        };
    };

    if (const Machine* currentMachine = machine())
    {
        fact(tr("Joined"), JoinDesk::day(currentMachine->enrolled));
        fact(tr("Machine"), id());
        return out;
    }

    const QJsonObject object = code();

    if (object.isEmpty())
    {
        return out;
    }

    fact(tr("Used"), tr("%1 of %2").arg(object.value(u"used").toInt()).arg(object.value(u"uses").toInt()));
    fact(tr("Until"), JoinDesk::day(object.value(u"until").toString().toStdString()));
    fact(tr("Made by"), object.value(u"who").toString());

    const QString only = object.value(u"machine").toString();

    fact(tr("Only for"), only.isEmpty() ? QString() : desk()->nameOf(only));
    return out;
}

QString JoiningDesk::whyNotShut() const
{
    if (!machine())
    {
        return {};
    }

    return machine()->access == "copied" ? tr("Two machines have this key. Let it join again.") : why("admin");
}

QString JoiningDesk::whyNotAgain() const
{
    return !machine() ? QString() : machine()->access == "again" ? tr("It may already.") : why("admin");
}

// vouching. A machine that joined with this person's code is surely the one they meant. Any other key is compared
// first, and a name that is not the one vouched for is looked at: it comes from the server, which could have swapped
// two of them.

JoiningDesk::Asked JoiningDesk::askedNow(const QString& id) const
{
    const Machine* machine = desk()->find(id);

    return machine && desk()->canVouch(*machine) ? Asked{ id, machine->key, desk()->reported(id) } : Asked{};
}

bool JoiningDesk::stands(const Asked& was) const
{
    const Asked now = askedNow(was.id);

    return !now.id.isEmpty() && now.key == was.key && now.name == was.name;
}

// What a person reads in an open question must still be so when they answer it.
void JoiningDesk::dropOutdated()
{
    const auto matches = [this](const Asked& one)
    {
        return stands(one);
    };

    const bool asked = !m_asked.id.isEmpty() && !stands(m_asked);
    const bool named = !std::ranges::all_of(m_named, matches);

    if (asked)
    {
        closeAsked();
    }

    if (named)
    {
        closeNames();
    }

    if (asked || named)
    {
        m_core->showNotice(tr("The machines changed meanwhile. Look at them again."), Tone::Warning);
    }
}

QString JoiningDesk::askedPrint() const
{
    return m_asked.id.isEmpty() ? QString() : JoinDesk::fingerprint(*desk()->find(m_asked.id));
}

void JoiningDesk::setGiven(const QString& given)
{
    if (given == m_given)
    {
        return;
    }

    m_given = given;
    emit changed();
}

QString JoiningDesk::givenProblem() const
{
    const QString text = m_given.trimmed();

    const auto matches = [](QChar c)
    {
        return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f');
    };

    const bool hex = std::ranges::all_of(text, matches);
    if (!hex || text.size() > kPrint)
    {
        return tr("A fingerprint has %1 characters, 0 to 9 and a to f.").arg(kPrint);
    }

    return text.size() == kPrint && !same() ? JoinDesk::notItsKey() : QString();
}

bool JoiningDesk::same() const
{
    return !m_asked.id.isEmpty() && stands(m_asked) && JoinDesk::isItsKey(*desk()->find(m_asked.id), m_given);
}

void JoiningDesk::vouch()
{
    if (!canVouch() || !whyNot().isEmpty())
    {
        return;
    }

    if (desk()->renamed(*machine()))
    {
        return askNames({ id() }, { id() });
    }

    if (!compares())
    {
        return desk()->vouch({ id() });
    }

    m_asked = askedNow(id());
    m_given.clear();
    emit changed();
    emit vouchWanted();
}

void JoiningDesk::vouchAsked()
{
    if (!same() || !why("operator").isEmpty())
    {
        return;
    }

    const QString id = m_asked.id;

    closeAsked();
    desk()->vouch({ id });
}

void JoiningDesk::closeAsked()
{
    if (m_asked.id.isEmpty())
    {
        return;
    }

    m_asked = {};
    m_given.clear();
    emit changed();
    emit vouchDone();
}

QStringList JoiningDesk::renamedOnes() const
{
    QStringList ids;

    for (const Machine& m : desk()->machines())
    {
        if (m.access == "open" && desk()->renamed(m))
        {
            ids << q(m.machine);
        }
    }

    return ids;
}

QString JoiningDesk::nameLine(const QString& id) const
{
    const Machine* machine = desk()->find(id);

    return machine && desk()->renamed(*machine) && !machine->name.empty()
               ? tr("“%1”, until now “%2”").arg(desk()->nameOf(id), q(machine->name))
               : QStringLiteral("“%1”").arg(desk()->nameOf(id));
}

void JoiningDesk::vouchAll()
{
    askNames(desk()->fitting(), desk()->fitting());
}

void JoiningDesk::vouchNames()
{
    askNames(renamedOnes(), {});
}

void JoiningDesk::askNames(const QStringList& ids, const QStringList& ticked)
{
    if (ids.isEmpty() || !why("operator").isEmpty())
    {
        return;
    }

    m_named.clear();

    for (const QString& id : ids)
    {
        m_named << askedNow(id);
    }

    m_names.choose({});
    m_names.offer(ids);
    m_names.choose(ticked);
    emit namesWanted();
}

void JoiningDesk::vouchTicked()
{
    const QStringList ids = m_names.chosen();

    dropOutdated();

    if (ids.isEmpty() || m_named.isEmpty() || !why("operator").isEmpty())
    {
        return;
    }

    closeNames();
    desk()->vouch(ids);
}

void JoiningDesk::closeNames()
{
    if (m_named.isEmpty())
    {
        return;
    }

    m_named.clear();
    m_names.choose({});
    m_names.offer({});
    emit namesDone();
}

void JoiningDesk::shut()
{
    if (!machine() || !whyNotShut().isEmpty())
    {
        return;
    }

    if (shutOut())
    {
        return desk()->setAccess({ id() }, QStringLiteral("open"));
    }

    if (!m_ask)
    {
        return;
    }

    auto shutOutNow = [this, id = id()]
    {
        desk()->setAccess({ id }, QStringLiteral("shut"));
    };

    m_ask(
        {
            tr("Shut out %1?").arg(name()),
            tr("It can't report or get anything from the fleet server until you let it in. What is installed there stays."),
            tr("Shut out")
        },
        std::move(shutOutNow));
}

void JoiningDesk::again()
{
    if (!machine() || !whyNotAgain().isEmpty() || !m_ask)
    {
        return;
    }

    auto letInAgain = [this, id = id()]
    {
        desk()->setAccess({ id }, QStringLiteral("again"));
    };

    m_ask(
    {
        tr("Let %1 join again?").arg(name()),
        tr("Its key stops working now. It needs a new code, and has to be vouched for again."), tr("Let join again")
    },
          std::move(letInAgain));
}

void JoiningDesk::removeCode()
{
    if (code().isEmpty() || !whyNot().isEmpty() || !m_ask)
    {
        return;
    }

    auto removeCode = [this, hash = id()]
    {
        desk()->removeCode(hash);
    };

    m_ask(
    {
        tr("Remove the code “%1”?").arg(name()), tr("No more machines can join with it. Those that did stay."),
        tr("Remove")
    },
          std::move(removeCode));
}

JoinDesk* JoiningDesk::desk() const
{
    return m_core->joinDesk();
}

} // namespace updraft::fleet_ui
