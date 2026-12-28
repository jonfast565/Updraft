// updraft — tray / menu-bar app and main window. Talks to a running updraftd; with --embedded-agent it hosts the
// agent engine in-process (single-user machines, development).
#include "AgentApp.h"
#include "AgentsErrand.h"
#include "EmbeddedErrand.h"
#include "updraft/quick_style/Graphics.h"
#include "updraft/ui/WindowPlatform.h"

using namespace updraft;

int main(int argc, char** argv)
{
    if (EmbeddedErrand::is(argc, argv))
    {
        return EmbeddedErrand::run(argc, argv);
    }

#ifdef __APPLE__
    if (AgentsErrand::is(argc, argv))
    {
        return AgentsErrand::run(argc, argv);
    }
#endif

    const quick_style::Graphics graphics(argc, argv, { "--show" }); // before everything it would have to wait for

    ui::WindowPlatform::choose();

    QApplication app(argc, argv);

    ui::WindowPlatform::chosen();
    return AgentApp(app).run();
}
