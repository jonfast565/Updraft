#include "updraft/fleet_ui/FleetSettings.h"

#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/model/SettingsSchema.h"
#include "updraft/qt_convert/QtJson.h"

#include <QPointer>

#include <algorithm>

namespace updraft::fleet_ui {

using base::Json;
using keys::MachineDesk;
using ui_style::Tone;
using P = DialogParts;

namespace {
const QString kPath = QStringLiteral("/admin/machine-settings");
QString q(const std::string &s) { return QString::fromStdString(s); }
}

void FleetSettings::load()
{
    m_client->get(kPath.toStdString(), [self = QPointer(this)](int status, const Json &body) {
        if (!self) return;
        if (status != 200) return emit self->said(P::reason(status, q(body["message"].asString())), Tone::Danger);
        self->m_layers.clear();
        for (const Json &l : body["layers"].array()) self->m_layers.push_back({{q(l["scope"].asString()), q(l["name"].asString())}, l["settings"], q(l["by"].asString())});
        self->m_waiting = int(body["waiting"].asInt());
        emit self->changed();
    });
}

Json FleetSettings::settingsOf(const Place &p) const
{
    const auto it = std::find_if(m_layers.begin(), m_layers.end(), [&](const Layer &l) { return l.place == p; });
    return it == m_layers.end() ? Json(Json::Object{}) : it->settings;
}

QStringList FleetSettings::groups() const
{
    QStringList names;
    for (const Layer &l : m_layers) if (l.place.scope == u"group") names << l.place.name;
    return names;
}

void FleetSettings::send(const QByteArray &method, const QString &path, const Json &body, const QString &done)
{
    m_client->request(method, path, QByteArray::fromStdString(body.dump()), [self = QPointer(this), done](int status, const QJsonObject &answer) {
        if (!self) return;
        emit self->said(status == 200 ? done : P::reason(status, answer.value(u"message").toString()), status == 200 ? Tone::Success : Tone::Danger);
        self->load();
    });
}

void FleetSettings::set(const Place &p, const QString &path, const Json &value)
{
    send("PUT", kPath, Json().set("scope", p.scope.toStdString()).set("name", p.name.toStdString()).set("set", Json().set(path.toStdString(), value)), QStringLiteral("Saved. Machines get it with their next report."));
}

void FleetSettings::setOrder(const QStringList &groups)
{
    Json order = Json::Array{};
    for (const QString &g : groups) order.push(g.toStdString());
    send("PUT", kPath, Json().set("order", std::move(order)), QStringLiteral("Saved."));
}

void FleetSettings::loadMachine(const QString &id)
{
    if (id != m_machineId) m_machine = Json();
    m_machineId = id;
    m_client->get((kPath + QStringLiteral("/machines/") + id).toStdString(), [self = QPointer(this), id](int status, const Json &body) {
        if (!self || id != self->m_machineId) return;
        if (status != 200) return emit self->said(P::reason(status, q(body["message"].asString())), Tone::Danger);
        self->m_machine = body;
        emit self->machineLoaded(id);
    });
}

QString FleetSettings::noteFor(const Json &machine, const QString &path)
{
    const Json &seen = machine["seen"];
    std::vector<std::string> locks;
    for (const Json &l : seen["locks"].array()) locks.push_back(l.asString());
    if (SettingsSchema::locked(path.toStdString(), locks)) return QStringLiteral("Locked there");
    const auto &no = seen["ignored"].array();
    return std::any_of(no.begin(), no.end(), [&](const Json &i) { return q(i.asString()) == path; }) ? QStringLiteral("Not possible there") : QString();
}

QString FleetSettings::stateOf(const Json &machine)
{
    const Json &seen = machine["seen"], &files = machine["files"];
    if (!seen.isObject()) return QStringLiteral("Not reported yet");
    QString state;
    for (const char *part : {"everyday", "protected"}) {
        const Json &f = files[part], &no = seen["refused"][part];
        if (no.isObject()) return QStringLiteral("Not kept: %1").arg(q(no["why"].asString()));
        if (!f.isObject()) continue;
        if (!f["current"].asBool()) return QStringLiteral("Waiting for a signature");
        const bool there = seen[part].asInt() == f["serial"].asInt();
        if (!there) state = QStringLiteral("On their way");
        else if (state.isEmpty()) state = seen["trial"].asBool() ? QStringLiteral("Being tried") : QStringLiteral("In force");
    }
    return state;
}

void FleetSettings::loadWaiting(std::function<void(const Waiting &, const QString &)> done)
{
    m_client->get((kPath + QStringLiteral("/waiting")).toStdString(), [self = QPointer(this), done = std::move(done)](int status, const Json &body) {
        if (!self) return;
        std::string why;
        const auto all = status == 200 ? MachineDesk::waiting(body, &why) : std::nullopt;
        done(all.value_or(Waiting{}), all ? QString() : status == 200 ? QStringLiteral("The server's answer can't be used: %1.").arg(q(why)) : P::reason(status, q(body["message"].asString())));
    });
}

void FleetSettings::sign(const Waiting &all)
{
    std::string why;
    const auto body = MachineDesk(keys::KeyRing::shared(), keys::KnownFleet::shared()).sign(all, base::Time::now(), &why);
    if (!body) return emit said(P::reason(1, q(why)), Tone::Danger);
    send("POST", kPath + QStringLiteral("/signed"), *body, all.size() == 1 ? QStringLiteral("Signed for 1 machine.") : QStringLiteral("Signed for %1 machines.").arg(all.size()));
}

} // namespace updraft::fleet_ui
