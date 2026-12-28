// updraft-icongen [--fleet|--packager|--ide] <dir.iconset>   write the app icon sizes iconutil expects (--png-dir /
// --ico: Linux and Windows sets) updraft-icongen --preview <file.png>   a contact sheet of the glyphs, brand and
// installer marks (light and dark)
#include "IconGenerator.h"

#include <QGuiApplication>

int main(int argc, char** argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen"); // runs during the build: no display needed

    const QGuiApplication app(argc, argv);

    return IconGenerator::run(QGuiApplication::arguments().mid(1));
}
