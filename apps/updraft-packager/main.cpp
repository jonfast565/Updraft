// updraft-packager: makes packages and signed releases out of files of any kind.
#include "PackagerApp.h"
#include "updraft/quick_style/Graphics.h"

using namespace updraft;

int main(int argc, char** argv)
{
    const quick_style::Graphics graphics(argc, argv); // before everything it would have to wait for
    QApplication app(argc, argv);

    return PackagerApp(app).run();
}
