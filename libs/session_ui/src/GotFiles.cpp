#include "updraft/session_ui/GotFiles.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/ServerCalls.h"
#include "updraft/file_post/FilePost.h"
#include "updraft/files/Progress.h"
#include "updraft/fleet/MachineLetter.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_forms/PrivateScripts.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/session_ui/DiskWords.h"
#include "updraft/ui_style/Theme.h"

#include <QDir>
#include <QFileDialog>
#include <QPointer>

#include <algorithm>

namespace updraft::fleet_ui
{

using file_post::FilePost;
using ui_style::Tone;

GotFiles::GotFiles(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_choose(
          []
          {
              return QFileDialog::getExistingDirectory(nullptr, tr("Where the files go"));
          })
{
    connect(&m_job, &ui_style::BackgroundJob::finished, this, &GotFiles::changed);
}

void GotFiles::of(const QString& command)
{
    if (command == m_command)
    {
        return;
    }

    m_job.cancel();
    m_command = command;
    m_parcels = {};
    emit changed();
}

void GotFiles::look()
{
    if (m_command.isEmpty())
    {
        return;
    }

    const auto onAnswer = [this, self = QPointer(this), command = m_command](int status, const QJsonObject& body)
    {
        if (!self || command != m_command || status != 200)
        {
            return;
        }

        QJsonArray ready;

        for (const QJsonValue& one : body.value(u"parcels").toArray())
        {
            if (one[u"ready"].toBool())
            {
                ready.append(one);
            }
        }

        m_parcels = ready;
        emit changed();
    };

    m_core->client()->poll(QStringLiteral("/admin/files/%1").arg(m_command), onAnswer);
}

// Only what the machine itself locked for a key of this person.
std::vector<GotFiles::Parcel> GotFiles::opened(QStringList* problems) const
{
    std::vector<Parcel> out;

    for (const QJsonValue& one : m_parcels)
    {
        const QString id = one[u"machine"].toString();
        const QString name = MachinesModel::displayName(m_core->calls()->machineById(id));
        std::string why;
        const auto key = m_core->privateScripts()->letter(
            fleet::MachineLetter::aboutParcel(m_command.toStdString(), id.toStdString()), id.toStdString(),
            one[u"letter"].toString().toStdString(), &why);

        if (!key)
        {
            *problems << QStringLiteral("%1: %2").arg(name, DiskWords::closed(why));
            continue;
        }

        out.push_back(
            { id.toStdString(), name.toStdString(), *key, std::uint64_t(std::max(0.0, one[u"size"].toDouble())) });
    }

    return out;
}

void GotFiles::save()
{
    if (saving() || m_parcels.isEmpty())
    {
        return;
    }

    const QString folder = m_choose();

    if (folder.isEmpty())
    {
        return;
    }

    QStringList problems;
    const std::vector<Parcel> parcels = opened(&problems);

    const FilePost::Place place
    {
        m_core->client()->server().toString().toStdString(),
        m_core->client()->token()
    };

    auto work = [this, place, command = m_command.toStdString(), parcels, problems, folder]() -> std::function<void()>
    {
        Outcome outcome = take(place, command, parcels, QDir::fromNativeSeparators(folder).toStdString());

        outcome.problems = problems + outcome.problems;

        return [this, outcome, folder]
        {
            say(outcome, folder);
        };
    };

    m_progress = 0;
    m_job.start(std::move(work));
    emit changed();
}

GotFiles::Outcome GotFiles::take(const FilePost::Place& place, const std::string& command,
                                 const std::vector<Parcel>& parcels, const std::string& folder)
{
    Outcome outcome;
    std::uint64_t all = 0;
    std::uint64_t before = 0;

    for (const Parcel& parcel : parcels)
    {
        all += parcel.size;
    }

    FilePost::Host host;

    host.cancelled = [this]
    {
        return m_job.cancelled();
    };

    host.progress = [this, all, &before](const files::Progress& at)
    {
        const double part = all ? std::min(1.0, double(before + at.bytes) / double(all)) : 0;

        auto show = [this, part]
        {
            m_progress = part;
            emit progressed();
        };

        QMetaObject::invokeMethod(this, std::move(show), Qt::QueuedConnection);
    };

    const FilePost post(place, std::move(host));
    for (const Parcel& parcel : parcels)
    {
        if (m_job.cancelled())
        {
            break;
        }

        const std::string own = FilePost::folderFor(parcel.name, folder);
        const std::string why = own.empty() ? "no folder can be made for it"
                                            : post.take({ command, parcel.machine, parcel.key, parcel.size }, own);

        before += parcel.size;
        outcome.saved += why.empty();

        if (!why.empty())
        {
            outcome.problems << QString::fromStdString(parcel.name + ": " + why);
        }
    }

    return outcome;
}

void GotFiles::say(const Outcome& outcome, const QString& folder) const
{
    const QString where = QDir::toNativeSeparators(folder);

    QString text = outcome.saved == 0   ? QString()
                   : outcome.saved == 1 ? tr("Saved the files of 1 machine in %1.").arg(where)
                                        : tr("Saved the files of %1 machines in %2.").arg(outcome.saved).arg(where);

    if (!outcome.problems.isEmpty())
    {
        text += (text.isEmpty() ? QString() : QStringLiteral(" ")) +
                tr("Not saved: %1").arg(outcome.problems.join(QStringLiteral("; ")));
    }

    m_core->showNotice(text, outcome.problems.isEmpty() ? Tone::Success : Tone::Danger);
}

} // namespace updraft::fleet_ui
