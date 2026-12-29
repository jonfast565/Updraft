#include "updraft/help_ui/SystemHelp.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>

namespace updraft::help_ui
{

// hh.exe is Windows' own, so it is taken from its folder and from nowhere else.
bool SystemHelp::open(const QString& topic)
{
    const QString book = QCoreApplication::applicationDirPath() + QStringLiteral("/Updraft.chm");
    const QString viewer =
        qEnvironmentVariable("SystemRoot", QStringLiteral("C:\\Windows")) + QStringLiteral("\\hh.exe");

    if (!QFileInfo::exists(book) || !QFileInfo::exists(viewer))
    {
        return false;
    }

    return QProcess::startDetached(
        viewer, { QDir::toNativeSeparators(book) + QStringLiteral("::/") + topic + QStringLiteral(".html") });
}

} // namespace updraft::help_ui
