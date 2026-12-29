#include "TarPacker.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/LegacyDigest.h"
#include "updraft/package/TarEntry.h"

namespace updraft::installers
{

TarPacker::TarPacker(std::string out, bool compressed, std::int64_t total, const Job& job)
    : m_out(std::move(out)),
      m_job(job),
      m_stream(m_out, compressed ? PackedStream::Packing::Gzip : PackedStream::Packing::None),
      m_tar(
          [this](const char* bytes, std::int64_t count)
          {
              return m_stream.put(std::string_view(bytes, std::size_t(count)));
          }),
      m_total(total)
{}

std::string TarPacker::add(const PackedFile& file)
{
    return file.in(PackedFile::Kind::File) ? addFile(file) : addPlace(file);
}

std::string TarPacker::addPlace(const PackedFile& file)
{
    std::string why;
    pkg::TarEntry entry;
    entry.path = "." + file.path;
    entry.type = file.in(PackedFile::Kind::Link) ? '2' : '5';
    entry.mode = file.mode;
    entry.linkName = file.target;

    return m_tar.addEntry(entry, &why) ? std::string() : why;
}

std::string TarPacker::addFile(const PackedFile& file)
{
    base::LegacyDigest::Md5 sum;
    std::string why;

    if (!m_tar.beginFile("." + file.path, file.size, file.mode, &why))
    {
        return why;
    }

    bool isWritten = true;

    const auto take = [&](std::string_view piece)
    {
        sum.add(piece);
        m_done += std::int64_t(piece.size());

        if (m_job.progress)
        {
            m_job.progress(m_done, m_total);
        }

        isWritten = !m_job.stopped() && m_tar.writeData(piece.data(), std::int64_t(piece.size()));
        return isWritten;
    };

    why = file.read(take);

    if (!isWritten)
    {
        return failed();
    }

    if (!why.empty())
    {
        return why;
    }

    m_sums += base::Crypto::toHex(sum.finish()) + "  " + file.path.substr(1) + "\n";
    return m_tar.endFile() ? std::string() : failed();
}

std::string TarPacker::finish()
{
    return m_tar.finish() && m_stream.finish() ? std::string() : failed();
}

} // namespace updraft::installers
