#include "updraft/fleet_ui/Publishing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/base/AppPaths.h"
#include "updraft/keys/KeyRing.h"

#include <QFileInfo>
#include <QPointer>
#include <QUrl>

namespace updraft::fleet_ui
{

using publish::Destination;
using publish::PolicyFile;
using publish::PolicyPublisher;
using Kind = Destination::Kind;

namespace
{

const QString kSetting = QStringLiteral("publish/policy");

}

Publishing::Publishing(QObject* parent)
    : QObject(parent),
      m_copies(QString::fromStdString(base::AppPaths::userDataHome()) + QStringLiteral("/updraft-fleet/policies")),
      m_job(new ui_style::BackgroundJob(this))
{
    connect(m_job, &ui_style::BackgroundJob::finished, this, &Publishing::next);
}

void Publishing::setSettings(QSettings* settings)
{
    m_settings = settings;
    const auto o = base::Json::parse(settings->value(kSetting).toString().toStdString());
    const auto d = o ? Destination::fromJson(*o) : std::nullopt;
    m_to = d.value_or(Destination{});
    m_to.server = m_server.toStdString();
    m_chosen = d.has_value();
    emit changed();
}

void Publishing::setServer(const QString& address, bool approves)
{
    const Kind kind = m_chosen ? m_to.kind : approves ? Kind::Server : Kind::None;

    if (m_server == address && m_to.kind == kind)
    {
        return;
    }

    m_server = address;

    while (m_server.endsWith(u'/'))
    {
        m_server.chop(1);
    }

    m_to.kind = kind;
    m_to.server = m_server.toStdString();
    emit changed();
}

void Publishing::setDestination(const Destination& to)
{
    m_to = to;
    m_to.server = m_server.toStdString();
    m_chosen = true;

    if (m_settings)
    {
        m_settings->setValue(kSetting, QString::fromStdString(to.toJson().dump()));
    }

    emit changed();
}

QString Publishing::workingCopy() const
{
    if (!on())
    {
        return {};
    }

    if (m_to.kind == Kind::Folder)
    {
        return QString::fromStdString(m_to.folder + "/" + m_to.path);
    }

    if (byServer())
    {
        return m_copies + u'/' + QUrl(m_server).authority().replace(u':', u'_') + u'_' +
               QString::fromStdString(m_to.path);
    }

    QString id = QString::fromStdString(m_to.repo + "@" + m_to.branch + "/" + m_to.path);
    return m_copies + u'/' + id.replace(u'/', u'_');
}

// ---- the work ----------------------------------------------------------------------------------------------------------

std::string Publishing::token() const // on the window's thread: the system may ask the person about it
{
    return m_to.kind == Kind::GitHub ? keys::KeyRing::shared().githubToken(m_to.api) : std::string();
}

void Publishing::alone(std::function<std::function<void()>(const std::string&)> work)
{
    run(
        [work = std::move(work)](const PolicyPublisher&, const std::string& token)
        {
            return work(token);
        });
}

void Publishing::run(Work work)
{
    m_waiting.append(std::move(work));
    next();
}

void Publishing::run(std::function<std::string(const PolicyPublisher&)> work, Then then)
{
    run(
        [work = std::move(work), then = std::move(then)](const PolicyPublisher& p, const std::string&)
        {
            return std::function<void()>(
                [then, why = QString::fromStdString(work(p))]
                {
                    then(why);
                });
        });
}

void Publishing::next()
{
    if (m_waiting.isEmpty() || m_job->running())
    {
        return;
    }

    m_job->start(
        [work = m_waiting.takeFirst(), to = m_to, token = token()]
        {
            return work(PolicyPublisher(to, token), token);
        });
}

// Taken over only if this fleet's root approved it, so nothing need be said about any other.
void Publishing::lookAtTrust()
{
    run(
        [this](const PolicyPublisher& p, const std::string&)
        {
            const auto there = p.trustFiles();
            std::string why;
            const bool newer = there && !there->json.empty() &&
                               keys::KnownFleet::shared().take(there->json, there->signature, &why, there->roots) ==
                                   Trust::Taken::Changed;
            return std::function<void()>(
                [this, newer]
                {
                    if (newer)
                    {
                        emit trustSeen();
                    }
                });
        });
}

void Publishing::prepare(const QString& file, Then then)
{
    const bool copy = QFileInfo(file) == QFileInfo(workingCopy()) && m_to.kind != Kind::Folder;
    lookAtTrust();
    run(
        [file = file.toStdString(), copy](const PolicyPublisher& p) -> std::string
        {
            bool changed = false;

            if (copy)
            {
                if (const std::string why = p.bringUpToDate(file, &changed); !why.empty())
                {
                    return why;
                }
            }

            if (changed)
            {
                return "Somebody else changed the policy. Your copy is up to date again. Review this again.";
            }

            std::string why;
            const auto local = PolicyFile::read(file, &why);
            return local ? p.check(*local) : why;
        },
        std::move(then));
}

void Publishing::bringUpToDate(Then then)
{
    lookAtTrust();
    run(
        [file = workingCopy().toStdString()](const PolicyPublisher& p)
        {
            bool changed = false;
            return p.bringUpToDate(file, &changed);
        },
        std::move(then));
}

void Publishing::publish(const PolicyFile& policy, const Trust& trust, std::function<void(const Outcome&)> then)
{
    run(
        [policy, trust, then = std::move(then)](const PolicyPublisher& p, const std::string&)
        {
            return std::function<void()>(
                [then, out = p.publish(policy, trust)]
                {
                    then(out);
                });
        });
}

} // namespace updraft::fleet_ui
