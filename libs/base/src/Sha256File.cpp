#include "updraft/base/Sha256.h"

#include <fstream>

namespace updraft::base
{

std::optional<std::string> Sha256::file(const std::string& path, std::int64_t* size)
{
    std::ifstream f(path, std::ios::binary);

    if (!f)
    {
        return std::nullopt;
    }

    Sha256 hash;
    std::string buf(1 << 20, '\0');
    std::int64_t total = 0;

    while (f)
    {
        f.read(buf.data(), std::streamsize(buf.size()));

        if (f.bad())
        {
            return std::nullopt;
        }

        hash.add(std::string_view(buf.data(), size_t(f.gcount())));
        total += f.gcount();
    }

    if (size)
    {
        *size = total;
    }

    return hash.finish();
}

} // namespace updraft::base
