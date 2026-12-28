#include "updraft/swap/FileJournalSink.h"

#include "SwapFiles.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"

#include <filesystem>
#include <fstream>

namespace updraft::selfswap
{

using base::Fs;
using base::Json;
using base::Text;
namespace fs = std::filesystem;

// One compact JSON object per line, synced after each: {"t":"e",...} adds an entry, {"t":"s",...} changes a status.
bool FileJournalSink::writeLine(const Json& o)
{
    {
        std::ofstream out(Fs::path(m_path), std::ios::binary | std::ios::app);

        if (!out)
        {
            return false;
        }

        out << o.dump() << '\n';
        out.flush();

        if (!out)
        {
            return false;
        }
    }

    return uds::Files::syncFile(m_path, nullptr);
}

bool FileJournalSink::append(const uds::JournalEntry& e)
{
    return writeLine(Json()
                         .set("t", "e")
                         .set("seq", e.seq)
                         .set("op", e.op)
                         .set("args", e.argsJson)
                         .set("undo", e.undoJson)
                         .set("status", e.status));
}

bool FileJournalSink::setStatus(int seq, const std::string& status)
{
    return writeLine(Json().set("t", "s").set("seq", seq).set("status", status));
}

std::vector<uds::JournalEntry> FileJournalSink::load() const
{
    std::vector<uds::JournalEntry> out;

    std::ifstream file(Fs::path(m_path), std::ios::binary);
    std::string line;
    while (std::getline(file, line))
    {
        const auto parsed = Json::parse(Text::trimmed(line)); // a torn last line (crash mid-write) does not parse

        if (!parsed || !parsed->isObject())
        {
            continue;
        }

        const std::string& kind = (*parsed)["t"].asString();
        const int seq = int((*parsed)["seq"].asNumber());
        if (kind == "e")
        {
            out.push_back(
            {
                0, seq, (*parsed)["op"].asString(), (*parsed)["args"].asString(), (*parsed)["undo"].asString(),
                (*parsed)["status"].asString()
            });
        }
        else if (kind == "s")
        {
            changeStatus(&out, seq, (*parsed)["status"].asString());
        }
    }

    return out;
}

void FileJournalSink::changeStatus(std::vector<uds::JournalEntry>* entries, int seq, const std::string& status)
{
    for (uds::JournalEntry& entry : *entries)
    {
        if (entry.seq == seq)
        {
            entry.status = status;
        }
    }
}

bool FileJournalSink::clear()
{
    std::error_code ec;

    return !SwapFiles::exists(m_path) || fs::remove(Fs::path(m_path), ec);
}

} // namespace updraft::selfswap
