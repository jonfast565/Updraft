#include "updraft/catalog_ui/ReleaseLibrary.h"

#include "updraft/base/Version.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/ServerReason.h"
#include "updraft/fleet_forms/SessionController.h"

#include <QDateTime>
#include <QLocale>

#include <algorithm>

namespace updraft::fleet_ui
{

using ui_style::Tone;

ReleaseLibrary::ReleaseLibrary(ConsoleCore* core, CatalogStore* store, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_store(store),
      m_live(core->client())
{
    m_live.setTopics({ QStringLiteral("software") });
    m_live.setInterval(kCalm);
    connect(&m_live, &LiveTimer::timeout, this, &ReleaseLibrary::load);
    connect(store, &CatalogStore::changed, this, &ReleaseLibrary::load);
}

void ReleaseLibrary::load()
{
    if (!m_store->byServer() || !m_core->client()->configured())
    {
        m_live.stop();

        if (!m_versions.isEmpty() || !m_followed.isEmpty())
        {
            m_versions.clear();
            m_followed.clear();
            emit changed();
        }

        return;
    }

    if (!m_live.isActive())
    {
        m_live.start();
    }

    if (m_loading)
    {
        m_again = true;
        return;
    }

    m_loading = true;

    auto done = [this, self = QPointer(this)](int status, const QJsonObject& answer)
    {
        if (!self)
        {
            return;
        }

        m_loading = false;

        if (status == 200 && m_store->byServer())
        {
            take(answer);
        }

        if (std::exchange(m_again, false))
        {
            load();
        }
    };

    m_core->client()->poll(QStringLiteral("/admin/releases"), std::move(done));
}

void ReleaseLibrary::take(const QJsonObject& answer)
{
    m_versions.clear();
    m_followed.clear();

    const auto newestFirst = [](const QString& a, const QString& b)
    {
        const auto left = base::Version::parse(a.toStdString());
        const auto right = base::Version::parse(b.toStdString());

        return left && right && *right < *left;
    };

    for (const QJsonValue& one : answer[u"releases"].toArray())
    {
        const QString version = one[u"version"].toString();
        if (one[u"problem"].toString().isEmpty() && base::Version::parse(version.toStdString()))
        {
            m_versions[one[u"product"].toString()] << version;
        }
    }

    for (QStringList& versions : m_versions)
    {
        std::ranges::sort(versions, newestFirst);
        versions.removeDuplicates();
    }

    bool busy = false;

    for (const QJsonValue& one : answer[u"followed"].toArray())
    {
        const Followed followed = read(one.toObject());

        busy = busy || followed.busy;
        m_followed.insert(one[u"package"].toString(), followed);
    }

    m_live.setInterval(busy ? kBusy : kCalm);
    m_live.start();
    emit changed();
}

ReleaseLibrary::Followed ReleaseLibrary::read(const QJsonObject& one)
{
    Followed out;
    out.repository = one[u"repository"].toString();
    out.busy = one[u"busy"].toBool();

    if (const auto at = QDateTime::fromString(one[u"looked"].toString(), Qt::ISODate); at.isValid())
    {
        const QDateTime here = at.toLocalTime();

        out.looked = here.date() == QDate::currentDate()
                         ? tr("Looked at %1").arg(QLocale().toString(here.time(), QLocale::ShortFormat))
                         : tr("Looked on %1").arg(QLocale().toString(here, QLocale::ShortFormat));
    }

    const QJsonObject newest = one[u"newest"].toObject();
    const QString state = newest[u"state"].toString();
    const QString why = newest[u"why"].toString();
    const QString version =
        newest[u"version"].toString().isEmpty() ? newest[u"tag"].toString() : newest[u"version"].toString();
    if (const QJsonObject coming = one[u"coming"].toObject(); !coming.isEmpty())
    {
        const double size = coming[u"size"].toDouble();
        const int percent = size > 0 ? int(std::clamp(100 * coming[u"have"].toDouble() / size, 0.0, 100.0)) : 0;

        out.line = tr("%1 is coming, %2%").arg(coming[u"version"].toString()).arg(percent);
        out.tone = Tone::Accent;
    }
    else if (const QString problem = one[u"problem"].toString(); !problem.isEmpty())
    {
        out.line = problem;
        out.tone = Tone::Danger;
    }
    else if (state == u"taken")
    {
        out.line = tr("%1 is in the library").arg(version);
        out.tone = Tone::Success;
    }
    else if (state == u"removed")
    {
        out.line = tr("%1 was removed from the library").arg(version);
    }
    else if (state == u"refused")
    {
        out.line = tr("%1 can't be used. %2").arg(version, why);
        out.tone = Tone::Danger;
    }
    else if (state == u"waiting")
    {
        out.line = tr("%1 isn't ready. %2").arg(version, why);
        out.tone = Tone::Warning;
    }
    else
    {
        out.line = out.looked.isEmpty() ? tr("Not looked at yet") : tr("No release yet");
    }

    return out;
}

std::optional<ReleaseLibrary::Followed> ReleaseLibrary::followed(const QString& package) const
{
    const auto it = m_followed.constFind(package);

    return it == m_followed.cend() ? std::nullopt : std::optional(*it);
}

QString ReleaseLibrary::whyNotCheck() const
{
    const RoleGate* gate = m_core->session()->gate();

    return gate->may("operator") ? QString() : gate->why("operator");
}

void ReleaseLibrary::check()
{
    if (!whyNotCheck().isEmpty())
    {
        return;
    }

    auto done = [this, self = QPointer(this)](int status, const QJsonObject& answer)
    {
        if (!self)
        {
            return;
        }

        if (status != 200)
        {
            m_core->showNotice(ServerReason::text(status, answer[u"message"].toString()), Tone::Danger);
        }

        load();
    };

    m_core->client()->request("POST", QStringLiteral("/admin/releases/check"), "{}", std::move(done));
}

} // namespace updraft::fleet_ui
