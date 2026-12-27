// +--------------------------------------------------------------------------------------------------+
// | File:        FileJournalSink.h                                                                   |
// | Description: Durable journal for the helper (no database): one JSON object per line, fsync'd     |
// |              after every write.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/swap/Export.h"
#include "updraft/uds/JournalEntry.h"
#include "updraft/uds/JournalSink.h"

#include <string>
#include <vector>

namespace updraft::selfswap
{

// Durable journal for the helper (no database): one JSON object per line, fsync'd after every write.
class UPDRAFT_SWAP_EXPORT FileJournalSink : public uds::JournalSink
{
public:
    explicit FileJournalSink(std::string path)
        : m_path(std::move(path))
    {}

    bool append(const uds::JournalEntry& e) override;
    bool setStatus(int seq, const std::string& status) override;
    std::vector<uds::JournalEntry> load() const override;
    bool clear() override;

    bool durable() const override { return true; }

private:
    static void changeStatus(std::vector<uds::JournalEntry>* entries, int seq, const std::string& status);
    bool writeLine(const base::Json& o);
    std::string m_path;
};

} // namespace updraft::selfswap
