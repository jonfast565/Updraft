#include "updraft/installers/PackedFile.h"

#include "updraft/base/Fs.h"

#include <algorithm>
#include <fstream>

namespace updraft::installers
{

PackedFile PackedFile::folder(std::string path, int mode)
{
    PackedFile file;
    file.path = std::move(path);
    file.kind = Kind::Folder;
    file.mode = mode;

    return file;
}

PackedFile PackedFile::text(std::string path, std::string data, int mode)
{
    PackedFile file;
    file.path = std::move(path);
    file.mode = mode;
    file.size = std::int64_t(data.size());
    file.data = std::move(data);

    return file;
}

PackedFile PackedFile::onDisk(std::string path, std::string source, std::int64_t size, int mode)
{
    PackedFile file;
    file.path = std::move(path);
    file.mode = mode;
    file.size = size;
    file.source = std::move(source);

    return file;
}

PackedFile PackedFile::link(std::string path, std::string target)
{
    PackedFile file;
    file.path = std::move(path);
    file.kind = Kind::Link;
    file.mode = 0777;
    file.target = std::move(target);

    return file;
}

std::string PackedFile::readFile(const std::string& file, const Sink& sink)
{
    constexpr std::size_t kPiece = std::size_t(256) * 1024;
    std::ifstream in(base::Fs::path(file), std::ios::binary);

    std::string piece(kPiece, '\0');
    while (in)
    {
        in.read(piece.data(), std::streamsize(piece.size()));

        const auto got = std::size_t(in.gcount());
        if (got > 0 && !sink(std::string_view(piece.data(), got)))
        {
            return "stopped";
        }
    }

    return in.eof() ? std::string() : "cannot read " + file;
}

std::string PackedFile::read(const Sink& sink) const
{
    if (source.empty())
    {
        return data.empty() || sink(data) ? std::string() : std::string("stopped");
    }

    std::int64_t seen = 0;
    bool grew = false;

    const auto count = [&](std::string_view piece)
    {
        seen += std::int64_t(piece.size());
        grew = seen > size;

        return !grew && sink(piece);
    };

    const std::string why = readFile(source, count);
    const bool changed = grew || (why.empty() && seen != size);

    return changed ? source + " changed while it was read" : why;
}

std::int64_t PackedFile::total(const std::vector<PackedFile>& files)
{
    std::int64_t bytes = 0;

    for (const PackedFile& file : files)
    {
        bytes += file.size;
    }

    return bytes;
}

void PackedFile::sort(std::vector<PackedFile>* files)
{
    std::ranges::sort(*files, {}, &PackedFile::path);
}

} // namespace updraft::installers
