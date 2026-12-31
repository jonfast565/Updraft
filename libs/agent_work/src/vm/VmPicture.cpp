#include "VmPicture.h"

#include "updraft/agent_work/VmRunner.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"

#include <filesystem>

namespace updraft::agent
{

// The tool writes a file, in a folder of its own that only this account can open; it is read and gone again.
std::string VmPicture::take(vm_hosts::VmHost& host, const std::string& id, std::string* image)
{
    if (host.power(id) != vm_hosts::VmPower::Running)
    {
        return "it is not running";
    }

    std::error_code ec;
    const auto folder = std::filesystem::temp_directory_path(ec) /
                        ("updraft-picture-" + base::Crypto::toHex(base::Crypto::randomBytes(12)));

    if (ec || !std::filesystem::create_directory(folder, ec))
    {
        return "no temporary folder";
    }

    std::filesystem::permissions(folder, std::filesystem::perms::owner_all, ec);

    const std::string file = base::Fs::utf8(folder / "screen.png");
    std::string why = ec ? "no temporary folder" : host.picture(id, file);

    if (why.empty())
    {
        *image = base::Fs::readFile(file, VmRunner::kMaxPicture).value_or("");
    }

    std::filesystem::remove_all(folder, ec);

    if (!why.empty())
    {
        return why;
    }

    return VmRunner::pictureType(*image).empty() ? "the hypervisor gave no picture" : "";
}

} // namespace updraft::agent
