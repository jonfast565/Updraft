#include "updraft/vm_hosts/VmFolder.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <filesystem>
#include <system_error>

namespace updraft::vm_hosts
{

using base::Fs;

std::string VmFolder::path(const std::string& dir, const std::string& name)
{
    return file(dir, name);
}

std::string VmFolder::file(const std::string& folder, const std::string& name)
{
    return Fs::utf8(Fs::path(folder) / name);
}

bool VmFolder::mark(const std::string& folder, const std::string& id)
{
    return !id.empty() && Fs::writeFileAtomic(file(folder, kMark), id + "\n");
}

bool VmFolder::owns(const std::string& folder, const std::string& id)
{
    std::error_code ec;
    if (id.empty() || !Fs::isAbsolute(folder) ||
        !std::filesystem::is_directory(std::filesystem::symlink_status(Fs::path(folder), ec)))
    {
        return false;
    }

    return base::Text::trimmed(Fs::readFile(file(folder, kMark), 256).value_or("")) == id;
}

std::string VmFolder::remove(const std::string& folder, const std::string& id)
{
    if (!owns(folder, id))
    {
        return "deleted, but its files stay: their folder is not marked as this VM's";
    }

    std::error_code ec;

    std::filesystem::remove_all(Fs::path(folder), ec);
    return ec ? "deleted, but the folder stays: " + ec.message() : std::string();
}

} // namespace updraft::vm_hosts
