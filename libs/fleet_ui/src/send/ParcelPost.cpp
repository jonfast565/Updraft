#include "ParcelPost.h"

#include "updraft/file_post/FilePost.h"
#include "updraft/files/Progress.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/qt_convert/QtText.h"

namespace updraft::fleet_ui
{

using file_post::FilePost;

ParcelPost::ParcelPost(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client)
{
    connect(&m_job, &ui_style::BackgroundJob::finished, this, &ParcelPost::progressed);
}

void ParcelPost::leave(const QStringList& files, Done done)
{
    const FilePost::Place place
    {
        m_client->server().toString().toStdString(),
        m_client->token()
    };

    auto work = [this, place, paths = QtText::toStd(files), done = std::move(done)]() -> std::function<void()>
    {
        FilePost::Host host;

        host.cancelled = [this]
        {
            return m_job.cancelled();
        };

        host.progress = [this](const files::Progress& at)
        {
            const double part = at.ofBytes ? double(at.bytes) / double(at.ofBytes) : -1;

            auto show = [this, part]
            {
                m_progress = part;
                emit progressed();
            };

            QMetaObject::invokeMethod(this, std::move(show), Qt::QueuedConnection);
        };

        const auto left = FilePost(place, std::move(host)).leave(paths);

        return [left, done]
        {
            left ? done(Parcel
            {
                left->parcel,
                left->key,
                left->size,
                left->names
            }, {})
                 : done(std::nullopt, QString::fromStdString(left.error().message));
        };
    };

    m_progress = -1;
    m_job.start(std::move(work));
    emit progressed();
}

} // namespace updraft::fleet_ui
