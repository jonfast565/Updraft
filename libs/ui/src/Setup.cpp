#include "updraft/ui/Setup.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QProcess>

namespace updraft::ui
{

namespace
{

QString chosen;

}

void Setup::use(const QString& path)
{
    chosen = path;
}

QString Setup::program()
{
    if (!chosen.isEmpty())
    {
        return chosen;
    }

#ifdef Q_OS_WIN
    const QString name = QStringLiteral("updraft-setup.exe");
#else
    const QString name = QStringLiteral("updraft-setup");
#endif
    QStringList places{ QCoreApplication::applicationDirPath() };

#ifdef Q_OS_MACOS
    places << places.first() + QStringLiteral("/../../../bin"); // Updraft.app beside bin/, as it is installed
#endif

    for (const QString& dir : places)
    {
        if (const QFileInfo info(dir + u'/' + name); info.isFile() && info.isExecutable())
        {
            return info.canonicalFilePath();
        }
    }

    return {};
}

bool Setup::change(const QString& dir)
{
    return !program().isEmpty() && QProcess::startDetached(program(), { QStringLiteral("--modify"), dir });
}

} // namespace updraft::ui
