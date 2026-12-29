#include "updraft/installers/FilesImage.h"

#include "MacStage.h"

#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/mac_apps/DiskImage.h"

#include <filesystem>

namespace updraft::installers
{

using base::Fs;
namespace fs = std::filesystem;

namespace
{

constexpr int kToolTimeoutMs = 60 * 60 * 1000;

}

std::string FilesImage::write(const Layout& layout, const std::string& file, const Job& job)
{
#ifndef __APPLE__
    (void)layout;
    (void)file;
    (void)job;
    return "a disk image can only be made on a Mac";
#else
    const base::ScratchDir work;
    const std::string folder = work.path() + "/files/" + layout.name;
    const std::string made = work.path() + "/made.dmg"; // hdiutil insists on the ending

    if (std::string why = MacStage(layout, job).copyTo(folder); !why.empty())
    {
        return why;
    }

    base::Process::Options options;
    options.timeoutMs = kToolTimeoutMs;
    options.cancelled = job.cancelled;

    if (std::string why = mac_apps::DiskImage::make(folder, made, work.path(), options); !why.empty())
    {
        return why;
    }

    std::error_code ec;

    fs::copy_file(Fs::path(made), Fs::path(file), fs::copy_options::overwrite_existing, ec);
    return ec ? "cannot write " + file + ": " + ec.message() : std::string();
#endif
}

} // namespace updraft::installers
