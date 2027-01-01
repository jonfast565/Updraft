// +--------------------------------------------------------------------------------------------------+
// | File:        SendTask.h                                                                          |
// | Description: Takes files that come from elsewhere.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../Filling.h"
#include "updraft/files/Task.h"

#include <memory>
#include <vector>

namespace updraft::files
{

// Takes files that come from elsewhere. After a break it goes on with the file it was at, and where that one stopped.
class SendTask : public Task
{
public:
    SendTask(Around around, Operation operation, bool again)
        : Task(std::move(around), std::move(operation)),
          m_again(again)
    {}

    Turn step() override;
    void drop() override;
    void over() override;

private:
    Turn hear(); // what comes
    bool asked(const std::string& name) const;
    std::string check();
    Turn prepare();
    std::string open(const Item& item, const std::string& path);
    std::string makeFolder(const Item& item, const std::string& path);
    Turn recall();
    Turn take();
    void through(const std::string& why);

    std::string pathOf(const Item& item) const;

    bool m_again;
    bool m_flows = false; // the other side sends one file after the other, and the next one is what is wanted
    std::shared_ptr<Courier::Incoming> m_incoming;
    std::vector<Item> m_items;
    std::size_t m_at = 0;
    std::uint64_t m_before = 0;
    std::unique_ptr<Filling> m_filling;
    bool m_recalling = false;
};

} // namespace updraft::files
