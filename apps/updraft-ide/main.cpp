// updraft-ide: writes installer scripts and designs their pages.
#include "IdeApp.h"
#include "updraft/quick_style/Graphics.h"

using namespace updraft;

int main(int argc, char** argv)
{
    const quick_style::Graphics graphics(argc, argv); // before everything it would have to wait for
    QApplication app(argc, argv);

    return IdeApp(app).run();
}
