// +--------------------------------------------------------------------------------------------------+
// | File:        GetTask.h                                                                           |
// | Description: Gives files of this machine to the other side, which says from where on it wants    |
// |              them.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../TreeWalk.h"
#include "updraft/base/Sha256.h"
#include "updraft/files/Task.h"

#include <memory>
#include <vector>

namespace updraft::files
{

// Gives files of this machine to the other side, which says from where on it wants them.
class GetTask : public Task
{
public:
    GetTask(Around around, Operation operation);

    Turn step() override;
    void over() override;

private:
    Turn count();
    Turn offer();
    Turn give();
    bool begin(std::size_t item, std::uint64_t at);
    Turn read();
    void close(const std::string& code);

    TreeWalk m_walk;
    std::shared_ptr<Courier::Outgoing> m_outgoing;
    std::vector<Item> m_items;
    std::vector<std::string> m_paths;
    bool m_offered = false;
    bool m_begun = false;
    std::size_t m_at = 0;
    std::uint64_t m_read = 0;
    std::uint64_t m_skip = 0; // the other side has this much of it: only for the hash
    std::uint64_t m_before = 0;
    std::unique_ptr<Disk::Source> m_source;
    std::unique_ptr<base::Sha256> m_hash;
};

} // namespace updraft::files
