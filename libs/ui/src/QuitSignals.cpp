#include "updraft/ui/QuitSignals.h"

#ifndef _WIN32
#include <QSocketNotifier>

#include <csignal>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace updraft::ui
{

#ifndef _WIN32
namespace
{

int s_pipe[2] = { -1, -1 };

void onSignal(int)
{
    const char c = 1;

    (void)!::write(s_pipe[1], &c, 1);
} // all a signal handler may do

constexpr int kSignals[] = { SIGTERM, SIGINT, SIGHUP };

}

QuitSignals::QuitSignals(QObject* parent)
    : QObject(parent)
{
    if (s_pipe[0] < 0 && ::pipe(s_pipe) != 0)
    {
        return;
    }

    for (const int fd : s_pipe)
    {
        ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    }

    auto* qSocketNotifier = new QSocketNotifier(s_pipe[0], QSocketNotifier::Read, this);

    const auto onActivated = [this]
    {
        char c;

        (void)!::read(s_pipe[0], &c, 1);
        emit quitRequested();
    };

    connect(qSocketNotifier, &QSocketNotifier::activated, this, onActivated);

    for (const int s : kSignals)
    {
        std::signal(s, onSignal);
    }
}

QuitSignals::~QuitSignals()
{
    for (const int s : kSignals)
    {
        std::signal(s, SIG_DFL);
    }
}
#else
QuitSignals::QuitSignals(QObject* parent)
    : QObject(parent)
{}

QuitSignals::~QuitSignals() = default;
#endif

} // namespace updraft::ui
