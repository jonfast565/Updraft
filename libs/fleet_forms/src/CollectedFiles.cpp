#include "updraft/fleet_forms/CollectedFiles.h"

#include "updraft/base/Fs.h"
#include "updraft/bundle/BundleReader.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRef.h"

#include "updraft/fleet/Collect.h"
#include "updraft/keys/KeyRing.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QStandardPaths>

namespace updraft::fleet_ui
{

std::vector<std::string> CollectedFiles::one(const keys::ApprovalKey& k, std::string* why)
{
    *why = k.error;

    return k.ok() ? std::vector<std::string>{ k.key } : std::vector<std::string>();
}

std::optional<bundle::BundleReader::Bundle> CollectedFiles::open(const keys::KeyRef& key, QString* why) const
{
    std::string problem;
    const auto keys =
        key.isSaved() ? keys::KeyRing::shared().openingKeys(&problem) : one(keys::ApprovalKey::load(key), &problem);
    bundle::BundleReader::Bundle otherBundle;

    for (const std::string& k : keys)
    {
        if (otherBundle = bundle::BundleReader::open(sealed.toStdString(), k, command.toStdString(),
                                                     machine.toStdString(), machineKeys);
            otherBundle.ok())
        {
            return otherBundle;
        }
    }

    *why = QString::fromStdString(keys.empty() ? problem : otherBundle.problem);

    return std::nullopt;
}

// They come from a machine, so only the two formats an agent sends are read, and none larger than a screen could be.
CollectedFiles::Pictures CollectedFiles::picturesIn(const bundle::BundleReader::Bundle& opened)
{
    Pictures out;

    for (const std::string& path : opened.files)
    {
        const QFileInfo file(QString::fromStdString(path));

        if (file.path() != QLatin1String(fleet::Collect::kPictures) ||
            (file.suffix() != u"png" && file.suffix() != u"ppm"))
        {
            continue;
        }

        QByteArray bytes = QByteArray::fromStdString(bundle::BundleReader::content(opened, path));
        QBuffer buffer(&bytes);
        QImageReader reader(&buffer, file.suffix().toLatin1());

        reader.setAutoDetectImageFormat(false);

        const QSize size = reader.size();
        if (!size.isValid() || size.width() > kMaxSide || size.height() > kMaxSide)
        {
            continue;
        }

        if (const QImage image = reader.read(); !image.isNull())
        {
            out << std::pair{ file.completeBaseName(), image };
        }
    }

    return out;
}

QString CollectedFiles::suggestedPath(const QString& machine)
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation))
        .filePath(QStringLiteral("files-%1-%2.tar")
                      .arg(machine.left(12), QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))));
}

QString CollectedFiles::save(const bundle::BundleReader::Bundle& b, const QString& path)
{
    std::string why;

    if (base::Fs::existsAny(path.toStdString()))
    {
        return QCoreApplication::translate("CollectedFiles", "There is already a file with that name.");
    }

    return base::Fs::writeFileAtomic(path.toStdString(), b.tar, base::Fs::Access::Private, &why)
               ? QString()
               : QString::fromStdString(why);
}

} // namespace updraft::fleet_ui
