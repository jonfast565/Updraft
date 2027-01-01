#include "Filling.h"

#include "updraft/files/Names.h"
#include "updraft/files/Piece.h"

namespace updraft::files
{

Filling::Filling(Disk& disk, std::string path, std::uint64_t number, std::size_t item)
    : m_disk(disk),
      m_path(std::move(path)),
      m_filled(Names::join(Names::folderOf(m_path),
                           ".updraft-" + std::to_string(number) + "-" + std::to_string(item) + ".part"))
{}

std::string Filling::begin(bool again)
{
    std::string why;

    m_sink = m_disk.fill(m_filled, again, &why);

    if (!m_sink || m_sink->size() == 0)
    {
        return why;
    }

    m_before = m_disk.open(m_filled, &why);
    return why;
}

bool Filling::recall(std::string* why)
{
    if (!m_before || m_recalled >= m_sink->size())
    {
        m_before.reset();
        return false;
    }

    std::string bytes;

    if (!m_before->read(m_recalled, Piece::kMost, &bytes) || bytes.empty())
    {
        *why = "failed";

        return false;
    }

    m_hash.add(bytes);
    m_recalled += bytes.size();
    return true;
}

std::string Filling::add(std::string_view bytes)
{
    m_hash.add(bytes);
    return m_sink->write(bytes) ? "" : "full";
}

std::string Filling::finish(const std::string& sha256, bool replace, std::int64_t changed, const std::string& like)
{
    const bool closed = m_sink->close();

    m_sink.reset();
    m_before.reset();

    std::string why = !closed ? "full" : !sha256.empty() && m_hash.finish() != sha256 ? "hash" : "";

    if (why.empty())
    {
        why = m_disk.settle(m_filled, m_path, replace, changed, like);
    }

    if (!why.empty())
    {
        m_disk.remove(m_filled);
    }

    return why;
}

void Filling::drop()
{
    m_sink.reset();
    m_before.reset();
    m_disk.remove(m_filled);
}

} // namespace updraft::files
