#include "IncomingFile.h"

#include "updraft/base/Fs.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>

using updraft::base::Fs;

namespace files = std::filesystem;

std::string IncomingFile::append(const std::string& path, std::string_view bytes)
{
    std::error_code ec;

    if (have == 0)
    {
        files::remove(Fs::path(path), ec);
    }

    std::ofstream out(Fs::path(path), std::ios::binary | std::ios::app);

    out.write(bytes.data(), std::streamsize(bytes.size()));
    out.close();

    if (!out)
    {
        files::resize_file(Fs::path(path), std::uintmax_t(have), ec); // what was there before is good
        return "the server could not write it";
    }

    if (checked == have)
    {
        hash->add(bytes);
        checked += std::int64_t(bytes.size());
    }

    have += std::int64_t(bytes.size());
    return {};
}

void IncomingFile::check(const std::string& path)
{
    std::ifstream in(Fs::path(path), std::ios::binary);

    in.seekg(std::streamoff(checked));

    std::string piece(1 << 20, '\0');
    for (std::int64_t left = std::min(kCheckAtOnce, have - checked); left > 0 && in;)
    {
        in.read(piece.data(), std::streamsize(std::min<std::int64_t>(left, std::int64_t(piece.size()))));

        const std::int64_t got = in.gcount();

        if (got <= 0)
        {
            return;
        }

        hash->add(std::string_view(piece).substr(0, std::size_t(got)));
        checked += got;
        left -= got;
    }
}
