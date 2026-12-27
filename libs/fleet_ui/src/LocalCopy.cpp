#include "updraft/fleet_ui/LocalCopy.h"
#include "updraft/base/Crypto.h"

#include <QFile>
#include <QFileDialog>
#include <QFileInfo>

#include <algorithm>

namespace updraft::fleet_ui
{

LocalCopy::LocalCopy(QObject* parent)
    : QObject(parent),
      m_pick(
          []
          {
              return QFileDialog::getOpenFileName(nullptr, tr("Local copy of the file"));
          })
{
    connect(&m_job, &ui_style::BackgroundJob::finished, this, &LocalCopy::changed);
}

QString LocalCopy::shaProblem(const QString& typed)
{
    const bool hex = std::all_of(typed.begin(), typed.end(),
                                 [](QChar c)
                                 {
                                     return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f');
                                 });
    return typed.isEmpty() || (hex && typed.size() == 64) ? QString()
           : hex                                          ? tr("64 digits, this has %1.").arg(typed.size())
                                                          : tr("Only the digits 0-9 and a-f.");
}

LocalCopy::Identity LocalCopy::hash(const QString& path)
{
    QFile f(path);

    if (!f.open(QIODevice::ReadOnly))
    {
        return {};
    }

    const double total = double(std::max<qint64>(f.size(), 1));
    base::Sha256 sum;
    Identity out;

    while (!f.atEnd() && !m_job.cancelled())
    {
        const QByteArray part = f.read(1 << 22);

        if (part.isEmpty())
        {
            return {};
        }

        sum.add({ part.constData(), std::size_t(part.size()) });
        out.size += part.size();
        QMetaObject::invokeMethod(
            this,
            [this, done = double(out.size) / total]
            {
                m_progress = done;
                emit progressed();
            },
            Qt::QueuedConnection);
    }

    out.name = QFileInfo(path).fileName();
    out.sha = QString::fromStdString(base::Crypto::toHex(sum.finish()));
    out.ok = f.error() == QFile::NoError;
    return out;
}

bool LocalCopy::read(const QString& path, Took took)
{
    const bool started = m_job.start(
        [this, path, took = std::move(took)]() -> std::function<void()>
        {
            const Identity i = hash(path);
            return [took, i]
            {
                took(i);
            };
        });
    if (!started)
    {
        return false;
    }

    m_progress = 0;
    emit progressed();
    emit changed();
    return true;
}

} // namespace updraft::fleet_ui
