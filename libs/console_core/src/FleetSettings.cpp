#include "updraft/console_core/FleetSettings.h"

#include "updraft/fleet_forms/ServerReason.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/model/SettingsSchema.h"
#include "updraft/qt_convert/QtJson.h"

#include <QPointer>

#include <algorithm>

namespace updraft::fleet_ui
{

using base::Json;
using keys::MachineDesk;
using ui_style::Tone;

namespace
{

const QString kPath = QStringLiteral("/admin/machine-settings");

}

QString FleetSettings::q(const std::string& s)
{
    return QString::fromStdString(s);
}

// Answers for somebody who has signed out since are dropped.
void FleetSettings::ask(const QString& path, By by, std::function<void(const Json&)> take,
                        std::function<void(const QString&)> fail)
{
    const auto heard = [self = QPointer(this), take = std::move(take), fail = std::move(fail),
                        turn = m_turn](int status, const QJsonObject& body)
    {
        if (!self || turn != self->m_turn)
        {
            return;
        }

        if (status == 200)
        {
            return take(QtJson::fromQt(body));
        }

        fail(ServerReason::text(status, body.value(u"message").toString()));
    };

    if (by == By::Timer)
    {
        m_client->poll(path, heard);
    }
    else
    {
        m_client->request("GET", path, {}, heard);
    }
}

void FleetSettings::load(By by)
{
    const auto take = [this](const Json& body)
    {
        m_problem.clear();
        m_known = true;
        m_layers.clear();

        for (const Json& l : body["layers"].array())
        {
            m_layers.push_back(
                { { q(l["scope"].asString()), q(l["name"].asString()) }, l["settings"], q(l["by"].asString()) });
        }

        m_waiting = int(body["waiting"].asInt());

        const auto matches = [](const Layer& l)
        {
            return l.settings["system"].isObject();
        };

        if (std::ranges::any_of(m_layers, matches))
        {
            loadStates();
        }
        else
        {
            m_states.clear();
        }

        emit changed();
    };

    auto fail = [this, by](const QString& why)
    {
        m_problem = why;

        if (by == By::Person)
        {
            emit said(why, Tone::Danger);
        }

        emit changed();
    };

    ask(kPath, by, take, std::move(fail));
}

// How those of the operating system stand on each machine. Without an answer, what was known stays.
void FleetSettings::loadStates()
{
    const auto take = [this](const Json& body)
    {
        m_states.clear();

        for (const auto& [id, states] : body["machines"].object())
        {
            if (auto otherStates = SystemReport::statesFrom(states))
            {
                m_states.emplace(q(id), std::move(*otherStates));
            }
        }

        emit statesChanged();
    };

    const auto fail = [](const QString&) {};

    ask(kPath + QStringLiteral("/states"), By::Timer, take, fail);
}

SystemReport::States FleetSettings::statesOf(const QString& machine) const
{
    const auto it = m_states.find(machine);

    return it == m_states.end() ? SystemReport::States{} : it->second;
}

void FleetSettings::empty()
{
    ++m_turn;
    m_states.clear();
    m_layers.clear();
    m_machine = Json();
    m_machineId.clear();
    m_problem.clear();
    m_waiting = 0;
    m_known = false;
    emit changed();
}

Json FleetSettings::layerOf(const Place& p) const
{
    const auto hasPlace = [&](const Layer& l)
    {
        return l.place == p;
    };

    const auto it = std::ranges::find_if(m_layers, hasPlace);

    return it == m_layers.end() ? Json(Json::Object{}) : it->settings;
}

FleetSettings::Place FleetSettings::placeOf(const QStringList& machines)
{
    return { machines.size() == 1 ? QStringLiteral("machine") : QStringLiteral("machines"), machines.join(u',') };
}

QStringList FleetSettings::machinesOf(const Place& p)
{
    return p.scope == u"machine" || p.scope == u"machines" ? p.name.split(u',', Qt::SkipEmptyParts) : QStringList();
}

bool FleetSettings::differs(const Place& p, std::string_view path) const
{
    const QStringList machines = machinesOf(p);

    const auto valueOf = [&](const QString& machine)
    {
        return SettingsSchema::at(layerOf({ QStringLiteral("machine"), machine }), path);
    };

    const auto other = [&](const QString& machine)
    {
        return valueOf(machine) != valueOf(machines.first());
    };

    return std::ranges::any_of(machines, other);
}

Json FleetSettings::settingsOf(const Place& p) const
{
    if (p.scope != u"machines")
    {
        return layerOf(p);
    }

    const Json first = layerOf({ QStringLiteral("machine"), machinesOf(p).value(0) });
    Json same = Json::Object{};

    for (const SettingsSchema::Entry* entry : SettingsSchema::in(first))
    {
        if (!differs(p, entry->path))
        {
            SettingsSchema::set(&same, entry->path, SettingsSchema::at(first, entry->path));
        }
    }

    return same;
}

QStringList FleetSettings::groups() const
{
    QStringList names;

    for (const Layer& l : m_layers)
    {
        if (l.place.scope == u"group")
        {
            names << l.place.name;
        }
    }

    return names;
}

void FleetSettings::send(const QByteArray& method, const QString& path, const Json& body, const QString& done,
                         Done heard)
{
    auto onAnswer =
        [self = QPointer(this), done, heard = std::move(heard), turn = m_turn](int status, const QJsonObject& answer)
    {
        if (!self || turn != self->m_turn)
        {
            return;
        }

        const QString why = status == 200 ? QString() : ServerReason::text(status, answer.value(u"message").toString());

        if (why.isEmpty() || !heard)
        {
            emit self->said(why.isEmpty() ? done : why, why.isEmpty() ? Tone::Success : Tone::Danger);
        }

        if (heard)
        {
            heard(why);
        }

        self->load();
    };

    m_client->request(method, path, QByteArray::fromStdString(body.dump()), std::move(onAnswer));
}

void FleetSettings::set(const Place& p, const QString& path, const Json& value, Done heard)
{
    if (p.scope == u"machines")
    {
        return setEach(machinesOf(p), path, value, std::move(heard));
    }

    send("PUT", kPath,
         Json()
             .set("scope", p.scope.toStdString())
             .set("name", p.name.toStdString())
             .set("set", Json().set(path.toStdString(), value)),
         QStringLiteral("Saved. Machines get it with their next report."), std::move(heard));
}

// One after the other. The first that is refused ends it, and it says for which machines nothing was saved.
void FleetSettings::setEach(QStringList machines, const QString& path, const Json& value, Done heard)
{
    if (machines.isEmpty())
    {
        return;
    }

    const Place place
    {
        QStringLiteral("machine"),
        machines.takeFirst()
    };

    if (machines.isEmpty())
    {
        return set(place, path, value, std::move(heard));
    }

    const Json body = Json()
                          .set("scope", place.scope.toStdString())
                          .set("name", place.name.toStdString())
                          .set("set", Json().set(path.toStdString(), value));

    auto next = [self = QPointer(this), turn = m_turn, machines, path, value,
                 heard = std::move(heard)](int status, const QJsonObject& answer)
    {
        if (!self || turn != self->m_turn)
        {
            return;
        }

        if (status == 200)
        {
            return self->setEach(machines, path, value, heard);
        }

        const QString why = tr("Not saved for %1 of the machines: %2")
                                .arg(machines.size() + 1)
                                .arg(ServerReason::text(status, answer.value(u"message").toString()));

        heard ? heard(why) : emit self->said(why, Tone::Danger);
        self->load();
    };

    m_client->request("PUT", kPath, QByteArray::fromStdString(body.dump()), std::move(next));
}

void FleetSettings::setOrder(const QStringList& groups)
{
    Json order = Json::Array{};

    for (const QString& g : groups)
    {
        order.push(g.toStdString());
    }

    send("PUT", kPath, Json().set("order", std::move(order)), QStringLiteral("Saved."));
}

void FleetSettings::loadMachine(const QString& id, By by)
{
    if (id != m_machineId)
    {
        m_machine = Json();
    }

    m_machineId = id;

    auto take = [this, id](const Json& body)
    {
        if (id != m_machineId)
        {
            return;
        }

        m_machine = body;
        emit machineLoaded(id);
    };

    auto fail = [this, by](const QString& why)
    {
        if (by == By::Person)
        {
            emit said(why, Tone::Danger);
        }
    };

    ask(kPath + QStringLiteral("/machines/") + id, by, std::move(take), std::move(fail));
}

void FleetSettings::freshOf(const QString& machine, const QString& path, std::function<void(const Json&)> then)
{
    auto take = [this, machine, path, then = std::move(then)](const Json& body)
    {
        m_machineId = machine;
        m_machine = body;
        emit machineLoaded(machine);
        then(body["settings"][path.toStdString()]["value"]);
    };

    const auto fail = [this](const QString& why)
    {
        emit said(why, Tone::Danger);
    };

    ask(kPath + QStringLiteral("/machines/") + machine, By::Person, std::move(take), fail);
}

QString FleetSettings::noteFor(const Json& machine, const QString& path)
{
    const Json& seen = machine["seen"];
    std::vector<std::string> locks;

    for (const Json& l : seen["locks"].array())
    {
        locks.push_back(l.asString());
    }

    if (SettingsSchema::locked(path.toStdString(), locks))
    {
        return QStringLiteral("Locked there");
    }

    const auto& no = seen["ignored"].array();

    const auto matches = [&](const Json& i)
    {
        return q(i.asString()) == path;
    };

    return std::ranges::any_of(no, matches) ? QStringLiteral("Not possible there") : QString();
}

QString FleetSettings::stateOf(const Json& machine)
{
    const Json& seen = machine["seen"];
    const Json& files = machine["files"];

    if (!seen.isObject())
    {
        return QStringLiteral("Not reported yet");
    }

    QString state;

    for (const char* part : { "everyday", "protected" })
    {
        const Json& file = files[part];

        const Json& no = seen["refused"][part];
        if (no.isObject())
        {
            return QStringLiteral("Not kept: %1").arg(q(no["why"].asString()));
        }

        if (!file.isObject())
        {
            continue;
        }

        if (!file["current"].asBool())
        {
            return QStringLiteral("Waiting for approval");
        }

        const bool there = seen[part].asInt() == file["serial"].asInt();
        if (!there)
        {
            state = QStringLiteral("On their way");
        }
        else if (state.isEmpty())
        {
            state = seen["trial"].asBool() ? QStringLiteral("Being tried") : QStringLiteral("In force");
        }
    }

    return state;
}

void FleetSettings::loadWaiting(std::function<void(const Waiting&, const QString&)> done)
{
    auto key = [self = QPointer(this), done = std::move(done)](int status, const Json& body)
    {
        if (!self)
        {
            return;
        }

        std::string why;
        const auto all = status == 200 ? MachineDesk::waiting(body, &why) : std::nullopt;

        done(all.value_or(Waiting{}), all ? QString()
                                      : status == 200
                                          ? QStringLiteral("The server's answer can't be used: %1.").arg(q(why))
                                          : ServerReason::text(status, q(body["message"].asString())));
    };

    m_client->get((kPath + QStringLiteral("/waiting")).toStdString(), std::move(key));
}

void FleetSettings::approve(const Waiting& all)
{
    std::string why;
    const auto body =
        MachineDesk(keys::KeyRing::shared(), keys::KnownFleet::shared()).approve(all, base::Time::now(), &why);

    if (!body)
    {
        return emit said(ServerReason::text(1, q(why)), Tone::Danger);
    }

    send("POST", kPath + QStringLiteral("/signed"), *body,
         all.size() == 1 ? QStringLiteral("Approved for 1 machine.")
                         : QStringLiteral("Approved for %1 machines.").arg(all.size()));
}

} // namespace updraft::fleet_ui
