#include "updraft/legacy/SessionCommand.h"

#include "updraft/base/Text.h"

#include <cstdlib>

namespace updraft::legacy
{

std::vector<std::string> SessionCommand::line(const std::string& version, const Person& person,
                                              const std::string& program)
{
    const auto parts = base::Text::split(version, '.');
    const int major = std::atoi(parts.front().c_str());
    const int minor = parts.size() > 1 ? std::atoi(parts[1].c_str()) : 0;
    const std::string number = std::to_string(person.number);

    if (major < 10 || person.number <= 0 || (major == 10 && minor < 4))
    {
        return {};
    }

    if (major == 10 && minor == 4)
    {
        return { program, number };
    }

    if (major > 10 || minor >= 10)
    {
        return { "/bin/launchctl", "asuser", number, program, number };
    }

    if (person.process <= 0)
    {
        return {};
    }

    return { "/bin/launchctl", "bsexec", std::to_string(person.process), program, number };
}

} // namespace updraft::legacy
