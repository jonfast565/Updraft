#include "RpmFiles.h"

#include "FileEntry.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"

#include <algorithm>

namespace updraft::nativepkg
{

std::string RpmFiles::cpioEntry(std::uint32_t ino, std::uint32_t mode, const std::string& name, const std::string& data)
{
    const std::string nm = name + '\0';
    std::string text = "070701" + hex8(ino) + hex8(mode) + hex8(0) + hex8(0) + hex8(1) + hex8(0) +
                       hex8(std::uint32_t(data.size())) + hex8(0) + hex8(0) + hex8(0) + hex8(0) +
                       hex8(std::uint32_t(nm.size())) + hex8(0);
    text += nm;

    while (text.size() % 4)
    {
        text += '\0';
    }

    text += data;

    while (text.size() % 4)
    {
        text += '\0';
    }

    return text;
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

void RpmFiles::add(const FileEntry& f, std::uint32_t ino)
{
    const std::size_t slash = f.path.rfind('/');
    const std::string dn = f.path.substr(0, slash + 1);
    const std::string bn = f.path.substr(slash + 1);
    auto at = std::ranges::find(dirnames, dn);

    if (at == dirnames.end())
    {
        at = dirnames.insert(dirnames.end(), dn);
    }

    dirIdx.push_back(std::uint32_t(at - dirnames.begin()));
    basenames.push_back(bn);

    const std::uint32_t mode = (f.dir ? 040000u : 0100000u) | std::uint32_t(f.mode);

    modes.push_back(std::uint16_t(mode));
    sizes.push_back(f.dir ? 0u : std::uint32_t(f.data.size()));
    digests.push_back(f.dir ? std::string() : base::Crypto::sha256Hex(f.data));
    linktos.emplace_back();
    langs.emplace_back();
    users.emplace_back("root");
    groups.emplace_back("root");
    mtimes.push_back(0);
    flags.push_back(0);
    inodes.push_back(ino);
    devices.push_back(1);
    verify.push_back(0xffffffffu);
    rdevs.push_back(0);
    total += f.dir ? 0 : std::int64_t(f.data.size());
    payload += cpioEntry(ino, mode, "." + f.path,
                         f.dir ? std::string() : f.data); // every file in the header is in the archive, directories too
}

} // namespace updraft::nativepkg

namespace
{

using namespace updraft;

}
