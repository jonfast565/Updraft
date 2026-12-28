#include "updraft/io/Termination.h"

#ifdef _WIN32
#include <condition_variable>
#include <mutex>
#include <windows.h>
#else
#include <csignal>
#include <pthread.h>
#include <unistd.h>
#endif

namespace updraft::io
{

#ifdef _WIN32
namespace
{

std::mutex g_lock;
std::condition_variable g_stop;
int g_signal = 0;

BOOL WINAPI onConsole(DWORD event)
{
    {
        std::lock_guard guard(g_lock);

        g_signal = int(event) + 1;
    }

    g_stop.notify_all();
    return TRUE;
}

} // namespace

void Termination::block()
{
    SetConsoleCtrlHandler(onConsole, TRUE);
}

void Termination::request()
{
    onConsole(CTRL_CLOSE_EVENT);
}

int Termination::wait()
{
    std::unique_lock guard(g_lock);

    const auto rule = []
    {
        return g_signal != 0;
    };

    g_stop.wait(guard, rule);
    return g_signal;
}
#else
namespace
{

sigset_t stopSignals()
{
    sigset_t s;

    sigemptyset(&s);
    sigaddset(&s, SIGINT);
    sigaddset(&s, SIGTERM);
    return s;
}

} // namespace

void Termination::block()
{
    const sigset_t sigsetT = stopSignals();

    pthread_sigmask(SIG_BLOCK, &sigsetT, nullptr); // inherited by every thread started after this
}

void Termination::request()
{
    kill(getpid(), SIGTERM);
}

int Termination::wait()
{
    const sigset_t sigsetT = stopSignals();
    int sig = 0;

    while (sigwait(&sigsetT, &sig) != 0)
    {
    }

    return sig;
}
#endif

} // namespace updraft::io
