// +--------------------------------------------------------------------------------------------------+
// | File:        MemoryJournalSink.h                                                                 |
// | Description: A journal of an install run that is kept in memory only.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/JournalEntry.h"
#include "updraft/uds/JournalSink.h"
#include "updraft/uds_runtime/Export.h"

#include <string>
#include <vector>

namespace updraft::uds
{

class UPDRAFT_UDS_RUNTIME_EXPORT MemoryJournalSink : public JournalSink
{
public:
    bool append(const JournalEntry& e) override
    {
        m_entries.push_back(e);
        return true;
    }

    bool setStatus(int seq, const std::string& s) override
    {
        for (auto& e : m_entries)
        {
            if (e.seq == seq)
            {
                e.status = s;
                return true;
            }
        }

        return false;
    }

    std::vector<JournalEntry> load() const override { return m_entries; }

    bool clear() override
    {
        m_entries.clear();
        return true;
    }

private:
    std::vector<JournalEntry> m_entries;
};

} // namespace updraft::uds
