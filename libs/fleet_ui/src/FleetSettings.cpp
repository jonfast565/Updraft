#include "updraft/fleet_ui/FleetSettings.h"

#include "updraft/fleet_ui/ServerReason.h"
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

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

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
    ask(
        kPath, by,
        [this](const Json& body)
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

            if (std::any_of(m_layers.begin(), m_layers.end(),
                            [](const Layer& l)
                            {
                                return l.settings["system"].isObject();
                            }))
            {
                loadStates();
            }
            else
            {
                m_states.clear();
            }

            emit changed();
        },
        [this, by](const QString& why)
        {
            m_problem = why;

            if (by == By::Person)
            {
                emit said(why, Tone::Danger);
            }

            emit changed();
        });
}

// How those of the operating system stand on each machine. Without an answer, what was known stays.
void FleetSettings::loadStates()
{
    ask(
        kPath + QStringLiteral("/states"), By::Timer,
        [this](const Json& body)
        {
            m_states.clear();

            for (const auto& [id, states] : body["machines"].object())
            {
                if (auto s = SystemReport::statesFrom(states))
                {
                    m_states.emplace(q(id), std::move(*s));
                }
            }

            emit statesChanged();
        },
        [](const QString&) {});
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

Json FleetSettings::settingsOf(const Place& p) const
{
    const auto it = std::find_if(m_layers.begin(), m_layers.end(),
                                 [&](const Layer& l)
                                 {
                                     return l.place == p;
                                 });
    return it == m_layers.end() ? Json(Json::Object{}) : it->settings;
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
    m_client->request(
        method, path, QByteArray::fromStdString(body.dump()),
        [self = QPointer(this), done, heard = std::move(heard), turn = m_turn](int status, const QJsonObject& answer)
        {
            if (!self || turn != self->m_turn)
            {
                return;
            }

            const QString why =
                status == 200 ? QString() : ServerReason::text(status, answer.value(u"message").toString());

            if (why.isEmpty() || !heard)
            {
                emit self->said(why.isEmpty() ? done : why, why.isEmpty() ? Tone::Success : Tone::Danger);
            }

            if (heard)
            {
                heard(why);
            }

            self->load();
        });
}

void FleetSettings::set(const Place& p, const QString& path, const Json& value, Done heard)
{
    send("PUT", kPath,
         Json()
             .set("scope", p.scope.toStdString())
             .set("name", p.name.toStdString())
             .set("set", Json().set(path.toStdString(), value)),
         QStringLiteral("Saved. Machines get it with their next report."), std::move(heard));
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
    ask(
        kPath + QStringLiteral("/machines/") + id, by,
        [this, id](const Json& body)
        {
            if (id != m_machineId)
            {
                return;
            }

            m_machine = body;
            emit machineLoaded(id);
        },
        [this, by](const QString& why)
        {
            if (by == By::Person)
            {
                emit said(why, Tone::Danger);
            }
        });
}

void FleetSettings::freshOf(const QString& machine, const QString& path, std::function<void(const Json&)> then)
{
    ask(
        kPath + QStringLiteral("/machines/") + machine, By::Person,
        [this, machine, path, then = std::move(then)](const Json& body)
        {
            m_machineId = machine;
            m_machine = body;
            emit machineLoaded(machine);
            then(body["settings"][path.toStdString()]["value"]);
        },
        [this](const QString& why)
        {
            emit said(why, Tone::Danger);
        });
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
    return std::any_of(no.begin(), no.end(),
                       [&](const Json& i)
                       {
                           return q(i.asString()) == path;
                       })
               ? QStringLiteral("Not possible there")
               : QString();
}

QString FleetSettings::stateOf(const Json& machine)
{
    const Json &seen = machine["seen"], &files = machine["files"];

    if (!seen.isObject())
    {
        return QStringLiteral("Not reported yet");
    }

    QString state;

    for (const char* part : { "everyday", "protected" })
    {
        const Json &f = files[part], &no = seen["refused"][part];

        if (no.isObject())
        {
            return QStringLiteral("Not kept: %1").arg(q(no["why"].asString()));
        }

        if (!f.isObject())
        {
            continue;
        }

        if (!f["current"].asBool())
        {
            return QStringLiteral("Waiting for approval");
        }

        const bool there = seen[part].asInt() == f["serial"].asInt();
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
    m_client->get((kPath + QStringLiteral("/waiting")).toStdString(),
                  [self = QPointer(this), done = std::move(done)](int status, const Json& body)
                  {
                      if (!self)
                      {
                          return;
                      }

                      std::string why;
                      const auto all = status == 200 ? MachineDesk::waiting(body, &why) : std::nullopt;
                      done(all.value_or(Waiting{}),
                           all             ? QString()
                           : status == 200 ? QStringLiteral("The server's answer can't be used: %1.").arg(q(why))
                                           : ServerReason::text(status, q(body["message"].asString())));
                  });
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
