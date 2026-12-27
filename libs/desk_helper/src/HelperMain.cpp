#include "updraft/desk_helper/HelperMain.h"

#include "updraft/base/BuildVersion.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/desk_helper/DeskHelper.h"
#include "updraft/io/EventLoop.h"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <thread>

namespace updraft::desk_helper
{

namespace
{

volatile std::sig_atomic_t s_stop = 0;

}

std::string HelperMain::pass(const std::string& file)
{
    if (!file.empty())
    {
        return base::Text::trimmed(base::Fs::readFile(file, 256).value_or(std::string()));
    }

    const char* p = std::getenv(kPass);
    const std::string pass = p ? p : "";
#ifdef _WIN32
    _putenv_s(kPass, "");
#else
    ::unsetenv(kPass); // nothing started from here needs it
#endif
    return pass;
}

void HelperMain::watchSignals()
{
    for (const int s : { SIGINT, SIGTERM })
    {
        std::signal(s,
                    [](int)
                    {
                        s_stop = 1;
                    });
    }
}

int HelperMain::run(const std::vector<std::string>& args)
{
    std::map<std::string, std::string> o;

    for (std::size_t i = 0; i + 1 < args.size(); i += 2)
    {
        o[args[i]] = args[i + 1];
    }

    if (args.size() == 1 && args[0] == "--help")
    {
        std::puts("updraft-desk: shows this machine's screen for one session. The Updraft agent starts it.");
        return 0;
    }

    if (args.size() == 1 && args[0] == "--version")
    {
        std::puts(base::BuildVersion::line("updraft-desk").c_str());
        return 0;
    }

    DeskHelper::Options h;
    h.agent = o["--socket"];
    h.pass = pass(o["--pass-file"]);

    if (args.size() % 2 || h.agent.empty() || (h.pass.empty() && o["--wait"].empty()))
    {
        std::fputs("updraft-desk: only the Updraft agent starts this\n", stderr);
        return 2;
    }

    watchSignals();

    if (o["--wait"].empty())
    {
        return session(h);
    }

    // A Mac's sign-in screen: it starts this, and each session of the agent's leaves its pass in the file.
    for (std::string done; !s_stop; h.pass = pass(o["--pass-file"]))
    {
        if (h.pass.empty() || h.pass == done)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
        else
        {
            done = h.pass;
            session(h);
        }
    }

    return 0;
}

int HelperMain::session(DeskHelper::Options h)
{
    io::EventLoop loop;
    DeskHelper helper(loop, std::move(h),
                      [&loop]
                      {
                          loop.stop();
                      });
    io::Timer look(loop);
    look.setRepeating(true);
    look.setCallback(
        [&helper]
        {
            if (s_stop)
            {
                helper.stop();
            }
        });
    look.start(std::chrono::milliseconds(200));
    helper.start();
    loop.run();
    return 0;
}

} // namespace updraft::desk_helper
