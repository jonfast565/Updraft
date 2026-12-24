#include "updraft/fleet_ui/JoinDesk.h"

#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/model/MachineName.h"
#include "updraft/qt_convert/QtJson.h"

#include <QPointer>

#include <algorithm>
#include <memory>

namespace updraft::fleet_ui {

using base::Time;
using keys::KeyRing;
using keys::KnownFleet;
using keys::MachineDesk;
using ui_style::Tone;
using P = DialogParts;
using Standing = certs::EnrolledMachine::Standing;

namespace {
QString q(const std::string &s) { return QString::fromStdString(s); }
MachineDesk mine() { return MachineDesk(KeyRing::shared(), KnownFleet::shared()); }
}

JoinDesk::JoinDesk(QtFleetClient *client, QObject *parent) : QObject(parent), m_client(client)
{
    connect(client, &QtFleetClient::machinesChanged, this, &JoinDesk::changed);   // their names
}

void JoinDesk::load()
{
    m_client->request("GET", QStringLiteral("/admin/enrolment"), {}, [self = QPointer(this)](int status, const QJsonObject &body) {
        if (!self) return;
        if (status != 200) return emit self->said(P::reason(status, body.value(u"message").toString()), Tone::Danger);
        self->m_codes = body.value(u"codes").toArray();
        self->m_oldPort = body.value(u"old_port").toInt();
        self->m_machines = mine().read(QtJson::fromQt(body));
        emit self->changed();
    });
}

const JoinDesk::Machine *JoinDesk::find(const QString &id) const
{
    const auto it = std::find_if(m_machines.begin(), m_machines.end(), [wanted = id.toStdString()](const Machine &m) { return m.machine == wanted; });
    return it == m_machines.end() ? nullptr : &*it;
}

QStringList JoinDesk::fitting() const
{
    QStringList ids;
    for (const Machine &m : m_machines) if (m.standing == Standing::Fits && m.access == "open") ids << q(m.machine);
    return ids;
}

QString JoinDesk::nameOf(const QString &id) const
{
    for (const QJsonValue &m : m_client->machines()) if (m.toObject().value(u"id").toString() == id) return MachinesModel::displayName(m.toObject());
    return id.left(12);
}

std::string JoinDesk::reported(const QString &id) const
{
    for (const QJsonValue &m : m_client->machines()) if (m.toObject().value(u"id").toString() == id) return MachineName::reported(QtJson::fromQt(m.toObject()));
    return {};
}

bool JoinDesk::renamed(const Machine &m) const { return m.standing == Standing::Vouched && !m.called(reported(q(m.machine))); }

QString JoinDesk::standing(const Machine &m) const
{
    if (m.access == "shut") return QStringLiteral("Shut out");
    if (m.access == "copied") return QStringLiteral("Two machines have this key");
    if (m.access == "again") return QStringLiteral("May join again");
    if (renamed(m)) return m.name.empty() ? QStringLiteral("Its name is not vouched for") : QStringLiteral("Vouched for as “%1”").arg(q(m.name));
    if (m.standing == Standing::Vouched) return QStringLiteral("Vouched for by %1").arg(q(m.byName));
    if (m.standing == Standing::Broken) return QStringLiteral("Not the key %1 vouched for").arg(q(m.byName));
    return m.standing == Standing::Fits ? QStringLiteral("Joined with your code") : QStringLiteral("Not vouched for");
}

Tone JoinDesk::tone(const Machine &m) const
{
    if (m.access == "copied" || m.standing == Standing::Broken) return Tone::Danger;
    if (m.access != "open") return Tone::Neutral;
    return m.standing == Standing::Vouched && !renamed(m) ? Tone::Success : Tone::Warning;
}

// One after the other, and then one answer: what failed is named, the rest is done.
void JoinDesk::inTurn(std::vector<Work> work, const QString &done)
{
    if (work.empty()) return;
    auto left = std::make_shared<int>(int(work.size()));
    auto problem = std::make_shared<QString>();
    for (const Work &w : work)
        m_client->request(w.method, w.path, w.body, [self = QPointer(this), left, problem, done](int status, const QJsonObject &body) {
            if (!self) return;
            if (status != 200) *problem = P::reason(status, body.value(u"message").toString());
            if (--*left > 0) return;
            emit self->said(problem->isEmpty() ? done : *problem, problem->isEmpty() ? Tone::Success : Tone::Danger);
            self->load();
        });
}

void JoinDesk::vouch(const QStringList &ids)
{
    std::vector<Work> work;
    std::string why;
    MachineDesk desk = mine();
    for (const QString &id : ids) {
        const Machine *m = find(id);
        const auto body = m ? desk.vouch(*m, reported(id), Time::now(), &why) : std::nullopt;
        if (!body) return emit said(P::reason(1, q(why.empty() ? "this machine is not there any more" : why)), Tone::Danger);
        work.push_back({"POST", QStringLiteral("/admin/machines/%1/vouch").arg(id), QByteArray::fromStdString(body->dump())});
    }
    inTurn(std::move(work), ids.size() == 1 ? QStringLiteral("Vouched for %1.").arg(nameOf(ids[0])) : QStringLiteral("Vouched for %1 machines.").arg(ids.size()));
}

void JoinDesk::setAccess(const QStringList &ids, const QString &access)
{
    std::vector<Work> work;
    for (const QString &id : ids) work.push_back({"POST", QStringLiteral("/admin/machines/%1/access").arg(id), QByteArray::fromStdString(base::Json().set("access", access.toStdString()).dump())});
    const QString who = ids.size() == 1 ? nameOf(ids.value(0)) : QStringLiteral("%1 machines").arg(ids.size());
    inTurn(std::move(work), (access == u"shut" ? QStringLiteral("Shut out: %1.") : access == u"open" ? QStringLiteral("Let in: %1.") : QStringLiteral("May join again with a new code: %1.")).arg(who));
}

void JoinDesk::newCode(const MachineDesk::CodeFor &what, std::function<void(const QString &, const QString &)> done)
{
    std::string why;
    const auto code = mine().newCode(what, Time::now(), &why);
    if (!code) return done({}, P::reason(1, q(why)));
    m_client->request("POST", QStringLiteral("/admin/enrolment/codes"), QByteArray::fromStdString(code->body.dump()), [self = QPointer(this), done, text = q(code->text)](int status, const QJsonObject &body) {
        if (!self) return;
        const bool ok = status == 200;
        done(ok ? text : QString(), ok ? QString() : P::reason(status, body.value(u"message").toString()));
        if (ok) self->load();
    });
}

void JoinDesk::removeCode(const QString &hash) { inTurn({{"DELETE", QStringLiteral("/admin/enrolment/codes/%1").arg(hash), {}}}, QStringLiteral("The code is removed.")); }

} // namespace updraft::fleet_ui
