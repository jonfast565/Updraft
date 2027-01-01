#include "AtomicFile.h"

#include "updraft/base/Place.h"
#ifdef _WIN32
#include "system/WindowsAtomicFile.h"
#else
#include "system/PosixAtomicFile.h"
#endif

#include <random>

namespace updraft::uds
{

using base::Place;

std::unique_ptr<AtomicFile> AtomicFile::open(const std::string& path, Link link, [[maybe_unused]] bool shut)
{
#ifdef _WIN32
    return std::make_unique<WindowsAtomicFile>(path, link, shut);
#else
    return std::make_unique<PosixAtomicFile>(path, link); // always shut: it is made with 0600
#endif
}

AtomicFile::AtomicFile(const std::string& path, Link link)
    : m_final(Place::guarded() || link == Link::Replace ? path : resolve(path))
{}

std::string AtomicFile::tempSuffix()
{
    return ".tmp-" + std::to_string(std::random_device()());
}

std::string AtomicFile::resolve(const std::string& path)
{
    if (!isLink(path))
    {
        return path;
    }

    std::error_code ec;
    const fs::path target = fs::read_symlink(base::Fs::path(path), ec);

    if (ec)
    {
        return path;
    }

    return target.is_absolute() ? base::Fs::utf8(target)
                                : base::Fs::cleanFromRoot(base::Fs::folderOf(path) + "/" + base::Fs::utf8(target));
}

} // namespace updraft::uds
