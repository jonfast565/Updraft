// updraft-packager: makes packages and signed releases out of files of any kind.
#include "PackagerWindow.h"

#include "updraft/keys/KnownFleet.h"
#include "updraft/ui_style/Icons.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QSettings>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("Updraft Packager");
    QApplication::setOrganizationName("Updraft");
    QApplication::setWindowIcon(updraft::ui_style::packagerIcon());
    QCommandLineParser p;
    p.addHelpOption();
    p.addPositionalArgument("file", "File or folder to package", "[file]");
    p.process(app);

    updraft::keys::KeyRing::useSystem();
    updraft::keys::KnownFleet::useSystem();
    QSettings settings;
    PackagerWindow window(&settings);
    window.show();
    if (const QStringList files = p.positionalArguments(); !files.isEmpty()) window.view()->open(QFileInfo(files.first()).absoluteFilePath());
    return app.exec();
}
