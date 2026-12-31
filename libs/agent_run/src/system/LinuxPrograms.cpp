#include "LinuxPrograms.h"

#include "updraft/base/Fs.h"

#include <filesystem>

namespace updraft::agent
{

ProgramList::Programs LinuxPrograms::programs() const
{
    namespace fs = std::filesystem;

    Programs out;

    std::error_code ec;
    for (fs::directory_iterator it("/proc", ec), end; !ec && it != end; it.increment(ec))
    {
        const std::string pid = it->path().filename().string();

        if (pid.empty() || pid.size() > 10 || pid.find_first_not_of("0123456789") != std::string::npos)
        {
            continue;
        }

        std::error_code hidden; // somebody else's process, for an agent that isn't root
        const fs::path program = fs::read_symlink(it->path() / "exe", hidden);
        if (!hidden)
        {
            out.emplace_back(std::stoll(pid), base::Fs::utf8(program));
        }
    }

    return out;
}

} // namespace updraft::agent
