#include "Terminal.h"

#include <QByteArray>
#include <QClipboard>
#include <QTextBlock>

using namespace updraft;

Terminal::Terminal(bool active)
{
    REQUIRE(item);
    item->pane()->setActive(active);

    const auto onTyped = [this](const QByteArray& b)
    {
        typed += b;
    };

    QObject::connect(item->pane(), &fleet_ui::TerminalPane::typed, item, onTyped);
}
