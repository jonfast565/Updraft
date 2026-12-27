// +--------------------------------------------------------------------------------------------------+
// | File:        JournalSink.h                                                                       |
// | Description: Where journal rows live: in memory (tests, dry runs) or in the StateDb (crash       |
// |              recovery).                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/JournalEntry.h"
#include "updraft/uds_runtime/Export.h"

#include <string>
#include <vector>

namespace updraft::uds
{

// Where journal rows live: in memory (tests, dry runs) or in the StateDb (crash recovery).
// Storage abstraction (DIP): the runtime only knows this interface. Adapters live elsewhere (see StateJournalSink).
class UPDRAFT_UDS_RUNTIME_EXPORT JournalSink
{
public:
    virtual ~JournalSink() = default;
    virtual bool append(const JournalEntry& e) = 0;
    virtual bool setStatus(int seq, const std::string& status) = 0;
    virtual std::vector<JournalEntry> load() const = 0;
    virtual bool clear() = 0;

    virtual bool durable() const { return false; } // survives a crash/reboot (then backups must too)
};

} // namespace updraft::uds
