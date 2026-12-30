#include "Startup.h"

#include "RiscFile.h"
#include "updraft/legacy/RiscOsFileType.h"

#include <cstdio>

namespace updraft::riscos
{

std::string Startup::file()
{
    const std::string folder = RiscFile::real("<Choices$Write>.Boot.Tasks");

    return RiscFile::kind(folder) == RiscFile::Kind::Folder ? folder + ".Updraft" : std::string();
}

bool Startup::is()
{
    return RiscFile::kind(file()) == RiscFile::Kind::File;
}

std::string Startup::set(bool on, const std::string& program)
{
    const std::string path = file();

    if (path.empty())
    {
        return "This computer has no folder Boot.Tasks in its choices.";
    }

    if (!on)
    {
        return !is() || RiscFile::remove(path) ? "" : path + " can't be removed.";
    }

    if (!RiscFile::make(path, legacy::RiscOsFileType::kObey))
    {
        return path + " can't be written.";
    }

    std::FILE* out = std::fopen(path.c_str(), "wb");
    const std::string text = "| Starts Updraft with the desktop. Its icon bar menu makes this file and removes it.\n"
                             "IfThere " +
                             program + ".!Run Then WimpTask Run " + program + ".!Run " + kQuietly + "\n";
    const bool all = out && std::fwrite(text.data(), 1, text.size(), out) == text.size();

    return out && std::fclose(out) == 0 && all && RiscFile::setType(path, legacy::RiscOsFileType::kObey)
               ? ""
               : path + " can't be written.";
}

} // namespace updraft::riscos
