#include "Application.h"

#include "Desktop.h"
#include "KeeperTask.h"
#include "LastWords.h"
#include "Question.h"
#include "Startup.h"
#include "Tasks.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <kernel.h>
#include <swis.h>
#include <cstdlib>
#include <exception>

namespace updraft::riscos
{

Application::Application(RiscHost& host, legacy::Cli& cli)
    : m_host(host),
      m_window(cli, host)
{
    s_host = &host;

    host.onWorking = [this](const std::string& what)
    {
        constexpr std::uint32_t kBetween = 10;

        m_window.working(what);

        if (std::int32_t(RiscSystem::ticks() - m_nextBreath) >= 0) // work without the network has no pauses
        {
            m_nextBreath = RiscSystem::ticks() + kBetween;
            Desktop::poll(0);
            m_window.idle();
        }
    };

    host.onProgress = [this](int percent)
    {
        m_window.progress(percent);
    };

    host.onStep = [this](const legacy::Step& step)
    {
        m_window.step(step);
    };

    host.onPause = []
    {
        Desktop::poll(2);
        return !Desktop::ends();
    };

    host.onTell = [&host](const legacy::Host::Notice& notice)
    {
        return Question::tell(notice, host);
    };

    Desktop::onEvent = [&host](const void* event, std::size_t size)
    {
        host.happened(event, size);
    };

    Desktop::onIcon = [this](int button)
    {
        iconClicked(button);
    };

    Desktop::onAgain = [this]
    {
        show();
    };
}

// The Filer would say this about a folder that somebody opened with two clicks, and the one that is there takes it so.
bool Application::isOpen()
{
    constexpr int kDataOpen = 5;
    constexpr int kApplication = 0x2000;
    const int other = Tasks::another(Desktop::task());

    if (other == 0)
    {
        return false;
    }

    int message[64] = {};
    const std::string& folder = RiscHost::programFolder();

    message[0] = 256;
    message[4] = kDataOpen;
    message[10] = kApplication;

    folder.copy(reinterpret_cast<char*>(&message[11]), 200);
    _swix(Wimp_SendMessage, _INR(0, 2), 17, message, other);
    return true;
}

int Application::start(const Words& words)
{
    const auto has = [&words](const char* word)
    {
        return std::ranges::find(words, word) != words.end();
    };

    if (RiscHost::programFolder().empty())
    {
        std::fputs("Open the application !Updraft: its !Run says where it is\n", stderr);
        return legacy::Cli::Usage;
    }

    if (has(KeeperTask::kSwitch))
    {
        return KeeperTask::run();
    }

    if (const std::string why = Desktop::start(); !why.empty())
    {
        std::fprintf(stderr, "Updraft needs the desktop: %s\n", why.c_str());
        return legacy::Cli::Failed;
    }

    if (has(kNew) || !isOpen())
    {
        RiscHost host;
        legacy::Cli cli(host, RiscHost::programFolder());

        Application(host, cli).run(has(Startup::kQuietly));
    }

    Desktop::stop();
    return legacy::Cli::Ok;
}

void Application::show()
{
    m_window.show();
    m_shown = true;
}

void Application::iconClicked(int button)
{
    if (button == Window::kMenu)
    {
        constexpr int kAboveBar = 96;
        const auto menu = m_window.iconMenu();
        int at[5] = {};

        _swix(Wimp_GetPointerInfo, _IN(1), at);
        return Desktop::menu(menu, at[0] - 64, kAboveBar + menu->high());
    }

    show();
}

legacy::KeeperMark Application::mark()
{
    return { *s_host, RiscHost::programFolder() };
}

void Application::begin()
{
    mark().runs();
    std::set_terminate(&Application::giveUp);
    KeeperTask::join();
}

// Without the box of the C library, which somebody would have to close.
void Application::giveUp()
{
    mark().fell(legacy::LastWords::why());
    Desktop::stop();
    std::_Exit(legacy::Cli::Failed);
}

void Application::run(bool quietly)
{
    begin();

    if (!quietly)
    {
        show();
    }

    m_window.check(quietly);

    while (!Desktop::ends())
    {
        if (m_window.isRenewed())
        {
            return handOver();
        }

        Desktop::poll(100);
        m_window.idle();
    }

    mark().quit();
}

// The new program was tried before the old one went (OwnChange::proof). It opens as this one was.
void Application::handOver() const
{
    const std::string how = std::string(kNew) + (m_window.isOpen() ? "" : std::string(" ") + Startup::kQuietly);

    mark().replacing(); // the next one writes its own
    _swix(Wimp_StartTask, _IN(0), ("Run " + RiscHost::programFolder() + ".!Run " + how).c_str());
}

} // namespace updraft::riscos
