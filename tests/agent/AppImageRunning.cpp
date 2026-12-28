#include "AppImageRunning.h"

#include "updraft/base/Process.h"

#include <string>
#include <thread>
#ifndef _WIN32
#include <csignal>
#include <sys/stat.h>
#endif

using namespace updraft;

AppImageRunning::AppImageRunning(const std::string& program)
{
    auto work = [this, program]
    {
        updraft::base::Process::Options options;

        options.cancelled = [this]
        {
            return m_stop.load();
        };

        updraft::base::Process::run(program, { "60" }, options);
    };

    m_thread = std::thread(std::move(work));
}
