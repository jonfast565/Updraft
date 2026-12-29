#include "TakeOver.h"

#include "NtFeatures.h"
#include "NtSystem.h"
#include "updraft/legacy/Files.h"
#include "Win9xHost.h"

namespace updraft::win9x
{

std::string TakeOver::folder()
{
    const std::string here = Win9xHost::programFolder();
    const std::size_t cut = here.rfind('\\');

    return cut != std::string::npos && lstrcmpiA(here.c_str() + cut + 1, "next") == 0 ? here.substr(0, cut)
                                                                                      : std::string();
}

// Windows 3.1 compares a file's name with those inside the programs that run, whatever folder they are in, and starts
// none twice. So the new client gets another name there, outside and inside.
std::string TakeOver::startable(legacy::Host& host, const std::string& file)
{
    constexpr std::uint64_t kMost = 1 << 20;
    const std::string next = Win9xHost::programFolder() + "\\next\\";

    if (!NtSystem::win31() || file != next + NtSystem::client())
    {
        return file;
    }

    std::string why;
    auto program = legacy::Files::read(host, file, kMost, &why);
    const std::size_t at = program ? program->find(kInside) : std::string::npos;

    if (at == std::string::npos)
    {
        return file;
    }

    program->replace(at, kInside.size(), kOther);
    return legacy::Files::write(host, next + kStarter, *program, &why) ? next + kStarter : file;
}

void TakeOver::clear(const std::string& folder)
{
    if (NtSystem::win31() && TakeOver::folder().empty())
    {
        DeleteFileA((folder + "\\next\\" + kStarter).c_str());
    }
}

} // namespace updraft::win9x
