#include "updraft/agent/SystemRecordFile.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"

namespace updraft::agent {

using base::Fs;

SystemKeeper::Store SystemRecordFile::at(std::string file)
{
    constexpr std::size_t kMost = 8 << 20;
    return {[file] { return Fs::readFile(file, kMost).value_or(""); }, [file](const std::string &text) { return Fs::writeFileAtomic(file, text, Fs::Access::Private); }};
}

std::string SystemRecordFile::here()
{
    switch (base::Platform::currentOs()) {
    case base::Os::Windows: return "windows";
    case base::Os::MacOS: return "macos";
    case base::Os::Linux: return "linux";
    case base::Os::Haiku: return "haiku";
    default: return "other";
    }
}

} // namespace updraft::agent
