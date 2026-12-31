#include "updraft/machine_facts/SystemRecordFile.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Os.h"
#include "updraft/base/Platform.h"
#include "updraft/uds/Files.h"

#include <optional>

namespace updraft::agent
{

using base::Fs;

SystemKeeper::Store SystemRecordFile::at(std::string file)
{
    constexpr std::size_t kMost = 8 << 20;

    const auto read = [file]() -> std::optional<std::string>
    {
        if (auto text = Fs::readFile(file, kMost))
        {
            return text;
        }

        return uds::Files::existsAny(file) ? std::nullopt : std::optional(std::string());
    };

    return
    {
        read,
        [file](const std::string& text)
        {
        return Fs::writeFileAtomic(file, text, Fs::Access::Private) && uds::Files::syncFile(file, nullptr);
        }
    };
}

std::string SystemRecordFile::here()
{
    switch (base::Platform::currentOs())
    {
    case base::Os::Windows:
        return "windows";
    case base::Os::MacOS:
        return "macos";
    case base::Os::Linux:
        return "linux";
    case base::Os::Haiku:
        return "haiku";
    default:
        return "other";
    }
}

} // namespace updraft::agent
