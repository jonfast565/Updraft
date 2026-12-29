#include "RpmFiles.h"

#include <algorithm>

namespace updraft::installers
{

std::string RpmFiles::padding(std::int64_t size)
{
    return std::string(std::size_t((4 - size % 4) % 4), '\0');
}

std::string RpmFiles::cpioHead(std::uint32_t ino, std::uint32_t mode, const std::string& name, std::int64_t size)
{
    const std::string ended = name + '\0';
    const std::string text = "070701" + hex8(ino) + hex8(mode) + hex8(0) + hex8(0) + hex8(1) + hex8(0) +
                             hex8(std::uint32_t(size)) + hex8(0) + hex8(0) + hex8(0) + hex8(0) +
                             hex8(std::uint32_t(ended.size())) + hex8(0) + ended;

    return text + padding(std::int64_t(text.size()));
}

std::string RpmFiles::hex8(std::uint32_t v)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string text(8, '0');

    for (int i = 7; i >= 0; --i, v >>= 4)
    {
        text[std::size_t(i)] = kHex[v & 15];
    }

    return text;
}

std::uint32_t RpmFiles::mode(const PackedFile& file)
{
    const std::uint32_t kind = file.in(PackedFile::Kind::Folder) ? 040000u
                               : file.in(PackedFile::Kind::Link) ? 0120000u
                                                                 : 0100000u;

    return kind | std::uint32_t(file.mode);
}

void RpmFiles::add(const PackedFile& file, std::uint32_t ino, const std::string& digest)
{
    const std::size_t slash = file.path.rfind('/');
    const std::string folder = file.path.substr(0, slash + 1);
    auto at = std::ranges::find(dirnames, folder);

    if (at == dirnames.end())
    {
        at = dirnames.insert(dirnames.end(), folder);
    }

    const std::int64_t bytes = file.in(PackedFile::Kind::Link) ? std::int64_t(file.target.size()) : file.size;

    dirIdx.push_back(std::uint32_t(at - dirnames.begin()));
    basenames.push_back(file.path.substr(slash + 1));
    modes.push_back(std::uint16_t(mode(file)));
    sizes.push_back(std::uint32_t(bytes));
    digests.push_back(digest);
    linktos.push_back(file.target);
    langs.emplace_back();
    users.emplace_back("root");
    groups.emplace_back("root");
    mtimes.push_back(0);
    flags.push_back(0);
    inodes.push_back(ino);
    devices.push_back(1);
    verify.push_back(0xffffffffu);
    rdevs.push_back(0);
    total += file.size;
}

} // namespace updraft::installers
