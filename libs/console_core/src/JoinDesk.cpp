#include "updraft/console_core/JoinDesk.h"

#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_forms/ServerReason.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/MachineName.h"
#include "updraft/qt_convert/QtJson.h"

#include <QDateTime>
#include <QFile>
#include <QLocale>
#include <QPointer>
#include <QSaveFile>

#include <algorithm>
#include <memory>

namespace updraft::fleet_ui
{

using base::Time;
using keys::KeyRing;
using keys::KnownFleet;
using keys::MachineDesk;
using ui_style::Tone;
using Standing = certs::EnrolledMachine::Standing;

namespace
{

const QString kEnrollment = QStringLiteral("/admin/enrollment");

}

QString JoinDesk::q(const std::string& s)
{
    return QString::fromStdString(s);
}

MachineDesk JoinDesk::mine()
{
    return MachineDesk(KeyRing::shared(), KnownFleet::shared());
}

JoinDesk::JoinDesk(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client)
{
    connect(client, &QtFleetClient::machinesChanged, this, &JoinDesk::changed); // their names
}

void JoinDesk::load()
{
    auto done = [self = QPointer(this), turn = m_turn](int status, const QJsonObject& body)
    {
        if (self && turn == self->m_turn)
        {
            self->take(status, body);
        }
    };

    m_client->request("GET", kEnrollment, {}, std::move(done));
}

void JoinDesk::poll()
{
    auto done = [self = QPointer(this), turn = m_turn](int status, const QJsonObject& body)
    {
        if (self && turn == self->m_turn)
        {
            self->take(status, body);
        }
    };

    m_client->poll(kEnrollment, std::move(done));
}

// Asked for in the background too, at each connection and each new trust file: the page says what went wrong, no notice
// does.
void JoinDesk::take(int status, const QJsonObject& body)
{
    m_problem = status == 200 ? QString() : ServerReason::text(status, body.value(u"message").toString());

    if (status != 200)
    {
        return emit changed();
    }

    m_known = true;
    m_codes = body.value(u"codes").toArray();
    m_oldPort = body.value(u"old_port").toInt();
    m_server = MachineDesk::serverIn(QtJson::fromQt(body));
    m_machines = mine().read(QtJson::fromQt(body));
    emit changed();
}

void JoinDesk::empty()
{
    ++m_turn;
    m_machines.clear();
    m_codes = {};
    m_oldPort = 0;
    m_server = {};
    m_problem.clear();
    m_known = false;
    emit changed();
}

QString JoinDesk::unlistedServer() const
{
    return mine().isUnlisted(m_server) ? q(KeyFingerprint::of(m_server.key)) : QString();
}

int JoinDesk::waiting() const
{
    const auto matches = [this](const Machine& m)
    {
        return waits(m);
    };

    return int(std::ranges::count_if(m_machines, matches));
}

const JoinDesk::Machine* JoinDesk::find(const QString& id) const
{
    auto hasMachine = [wanted = id.toStdString()](const Machine& m)
    {
        return m.machine == wanted;
    };

    const auto it = std::ranges::find_if(m_machines, std::move(hasMachine));

    return it == m_machines.end() ? nullptr : &*it;
}

QStringList JoinDesk::fitting() const
{
    QStringList ids;

    for (const Machine& m : m_machines)
    {
        if (m.standing == Standing::Fits && m.access == "open")
        {
            ids << q(m.machine);
        }
    }

    return ids;
}

QString JoinDesk::nameOf(const QString& id) const
{
    const QJsonObject machine = m_client->machine(id);

    return machine.isEmpty() ? id.left(12) : MachinesModel::displayName(machine);
}

std::string JoinDesk::reported(const QString& id) const
{
    const QJsonObject machine = m_client->machine(id);

    return machine.isEmpty() ? std::string() : MachineName::reported(QtJson::fromQt(machine));
}

QString JoinDesk::doubt(const QString& id) const
{
    const Machine* machine = find(id);

    if (!m_known)
    {
        return tr("It is not known here whether somebody vouched that this is %1.").arg(nameOf(id));
    }

    return machine && machine->believed() && machine->called(reported(id))
               ? QString()
               : tr("Nobody has vouched that this is %1: the fleet server says so.").arg(nameOf(id));
}

QString JoinDesk::doubts(const std::vector<std::string>& ids) const
{
    QStringList out;

    for (const std::string& id : ids)
    {
        if (const QString why = doubt(q(id)); !why.isEmpty())
        {
            out << why;
        }
    }

    return out.size() > 3 ? out.first(3).join(u' ') + u' ' + tr("And %1 more.").arg(out.size() - 3) : out.join(u' ');
}

bool JoinDesk::renamed(const Machine& m) const
{
    return m.standing == Standing::Vouched && !m.called(reported(q(m.machine)));
}

QString JoinDesk::standing(const Machine& m) const
{
    if (m.access == "shut")
    {
        return QStringLiteral("Shut out");
    }

    if (m.access == "copied")
    {
        return QStringLiteral("Two machines have this key");
    }

    if (m.access == "again")
    {
        return QStringLiteral("May join again");
    }

    if (renamed(m))
    {
        return m.name.empty() ? QStringLiteral("Its name is not vouched for")
                              : QStringLiteral("Vouched for as “%1”").arg(q(m.name));
    }

    if (m.standing == Standing::Vouched)
    {
        return QStringLiteral("Vouched for by %1").arg(q(m.byName));
    }

    if (m.standing == Standing::Broken)
    {
        return QStringLiteral("Not the key %1 vouched for").arg(q(m.byName));
    }

    return m.standing == Standing::Fits ? QStringLiteral("Joined with your code") : QStringLiteral("Not vouched for");
}

Tone JoinDesk::tone(const Machine& m) const
{
    if (m.access == "copied" || m.standing == Standing::Broken)
    {
        return Tone::Danger;
    }

    if (m.access != "open")
    {
        return Tone::Neutral;
    }

    return m.standing == Standing::Vouched && !renamed(m) ? Tone::Success : Tone::Warning;
}

bool JoinDesk::wrong(const Machine& m) const
{
    return m.access == "copied" || !m.asked.empty() || (m.access == "open" && m.standing == Standing::Broken);
}

QString JoinDesk::fingerprint(const Machine& m)
{
    return q(KeyFingerprint::of(m.key));
}

QString JoinDesk::day(const std::string& iso)
{
    return QLocale().toString(QDateTime::fromString(q(iso), Qt::ISODate).toLocalTime().date(), QLocale::ShortFormat);
}

QString JoinDesk::otherKey(const Machine& m)
{
    return m.asked.empty() ? QString()
                           : QStringLiteral("Another key asked to join as this machine on %1").arg(day(m.asked));
}

QString JoinDesk::command(const QString& code)
{
    return QStringLiteral("updraftd enroll --code %1").arg(code);
}

QString JoinDesk::farCommand(const QString& code) const
{
    return QStringLiteral("updraftd enroll --server %1 --root root.pem --code %2")
        .arg(server().toString(QUrl::StripTrailingSlash), code);
}

QByteArray JoinDesk::settingsFile(const QString& code, bool old) const
{
    const auto root = KnownFleet::shared().root();

    if (!root)
    {
        return {};
    }

    QUrl at = server();

    if (old)
    {
        at.setScheme(QStringLiteral("http"));
        at.setPort(m_oldPort);
    }

    return QByteArray::fromStdString(
        MachineDesk::settingsFile(*root, at.toString(QUrl::StripTrailingSlash | QUrl::RemovePath).toStdString(),
                                  code.toStdString(), old)
            .dump(2) +
        "\n");
}

QString JoinDesk::saveSettings(const QString& path, const QByteArray& text)
{
    QSaveFile file(path);
    const bool ok = file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) &&
                    file.write(text) == text.size() && file.commit();

    return ok ? QString() : file.errorString();
}

// One after the other, and then one answer: what failed is named, the rest is done.
void JoinDesk::inTurn(std::vector<Work> work, const QString& done)
{
    if (work.empty())
    {
        return;
    }

    auto left = std::make_shared<int>(int(work.size()));
    auto problem = std::make_shared<QString>();
    for (const Work& w : work)
    {
        auto onList = [self = QPointer(this), left, problem, done, turn = m_turn](int status, const QJsonObject& body)
        {
            if (!self || turn != self->m_turn)
            {
                return;
            }

            if (status != 200)
            {
                *problem = ServerReason::text(status, body.value(u"message").toString());
            }

            if (--*left > 0)
            {
                return;
            }

            emit self->said(problem->isEmpty() ? done : *problem, problem->isEmpty() ? Tone::Success : Tone::Danger);
            self->load();
        };

        m_client->request(w.method, w.path, w.body, std::move(onList));
    }
}

void JoinDesk::vouch(const QStringList& ids)
{
    std::vector<Work> work;

    std::string why;
    MachineDesk desk = mine();
    for (const QString& id : ids)
    {
        const Machine* machine = find(id);
        const auto body = machine ? desk.vouch(*machine, reported(id), Time::now(), &why) : std::nullopt;

        if (!body)
        {
            return emit said(ServerReason::text(1, q(why.empty() ? "this machine is not there any more" : why)),
                             Tone::Danger);
        }

        work.push_back(
            { "POST", QStringLiteral("/admin/machines/%1/vouch").arg(id), QByteArray::fromStdString(body->dump()) });
    }

    inTurn(std::move(work), ids.size() == 1 ? QStringLiteral("Vouched for %1.").arg(nameOf(ids[0]))
                                            : QStringLiteral("Vouched for %1 machines.").arg(ids.size()));
}

void JoinDesk::setAccess(const QStringList& ids, const QString& access)
{
    std::vector<Work> work;

    for (const QString& id : ids)
    {
        work.push_back(
        {
            "POST", QStringLiteral("/admin/machines/%1/access").arg(id),
            QByteArray::fromStdString(base::Json().set("access", access.toStdString()).dump())
        });
    }

    const QString who = ids.size() == 1 ? nameOf(ids.value(0)) : QStringLiteral("%1 machines").arg(ids.size());

    inTurn(std::move(work), (access == u"shut"   ? QStringLiteral("Shut out: %1.")
                             : access == u"open" ? QStringLiteral("Let in: %1.")
                                                 : QStringLiteral("May join again with a new code: %1."))
                                .arg(who));
}

void JoinDesk::newCode(const MachineDesk::CodeFor& what, std::function<void(const QString&, const QString&)> done)
{
    std::string why;
    MachineDesk::CodeFor whole = what;

    whole.server = m_server;

    const auto code = mine().newCode(whole, Time::now(), &why);

    if (!code)
    {
        return done({}, ServerReason::text(1, q(why)));
    }

    const auto giveCode =
        [self = QPointer(this), done, text = q(code->text), turn = m_turn](int status, const QJsonObject& body)
    {
        if (!self || turn != self->m_turn)
        {
            return;
        }

        const bool ok = status == 200;

        done(ok ? text : QString(), ok ? QString() : ServerReason::text(status, body.value(u"message").toString()));

        if (ok)
        {
            self->load();
        }
    };

    m_client->request("POST", kEnrollment + QStringLiteral("/codes"), QByteArray::fromStdString(code->body.dump()),
                      giveCode);
}

void JoinDesk::removeCode(const QString& hash)
{
    inTurn({ { "DELETE", kEnrollment + QStringLiteral("/codes/") + hash, {} } },
           QStringLiteral("The code is removed."));
}

} // namespace updraft::fleet_ui
