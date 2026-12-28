#include "OwnPartsRunning.h"

#include "Fixture.h"
#include "updraft/base/Process.h"

void OwnPartsRunning::run(const std::string& program, bool service)
{
    const std::string told = program.substr(0, program.find_last_of('/')) + "/lasts";
    do
    {
        const std::string before = readAll(told);
        updraft::base::Process::Options options;

        options.cancelled = [&]
        {
            return m_stop.load() || (service && readAll(told) != before);
        };

        updraft::base::Process::run(program, {}, options);
    } while (service && !m_stop);
}
