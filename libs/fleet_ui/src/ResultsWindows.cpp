#include "updraft/fleet_ui/ResultsWindows.h"
#include "updraft/quick_style/Engine.h"
#include "updraft/quick_style/WindowPlace.h"
#include "updraft/ui_style/Icons.h"

namespace updraft::fleet_ui
{

ResultsWindows::ResultsWindows(QtFleetClient* client, ResultsDesk* desk, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_desk(desk)
{
    m_desk->setShow(
        [this](const ResultsDesk::Wanted& wanted)
        {
            show(wanted);
        });
}

ResultsWindows::~ResultsWindows()
{
    m_desk->setShow({});
}

void ResultsWindows::show(const ResultsDesk::Wanted& wanted)
{
    auto made = std::make_unique<One>();
    One* one = made.get();
    one->watcher = std::make_unique<ResultsWatcher>(m_client, &one->board);
    connect(&one->board, &ResultsBoard::keyWanted, m_client, &QtFleetClient::keyWanted);
    connect(m_client, &QtFleetClient::keysChanged, &one->board,
            [board = &one->board](bool given)
            {
                if (given)
                {
                    board->keysCame();
                }
            });
    one->window = quick_style::Engine::shared().window(
        "Updraft.Fleet", "ResultsMain", { { QStringLiteral("board"), QVariant::fromValue(&one->board) } });
    one->window->setIcon(ui_style::fleetIcon());
    quick_style::WindowPlace::keep(m_settings, "windows/results", *one->window);
    connect(one->window.get(), &QWindow::visibleChanged, this,
            [this, one](bool on)
            {
                if (!on)
                {
                    QMetaObject::invokeMethod(
                        this,
                        [this, one]
                        {
                            drop(one);
                        },
                        Qt::QueuedConnection);
                }
            });
    m_open.push_back(std::move(made));
    one->board.setCalled(wanted.called);

    if (wanted.plan)
    {
        one->watcher->watchRollout(wanted.plan);
    }
    else
    {
        one->watcher->watch(wanted.commands);
    }

    one->board.onlyMachines(wanted.machines);
    quick_style::WindowPlace::bring(*one->window);
}

void ResultsWindows::drop(const One* one)
{
    std::erase_if(m_open,
                  [one](const auto& o)
                  {
                      return o.get() == one;
                  });
}

} // namespace updraft::fleet_ui
