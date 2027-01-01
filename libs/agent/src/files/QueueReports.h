// +--------------------------------------------------------------------------------------------------+
// | File:        QueueReports.h                                                                      |
// | Description: Tells the fleet how far this machine is with its file operations, every few seconds |
// |              while something changes.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/files/FileBook.h"
#include "updraft/fleet/MachineLetter.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"

#include <chrono>
#include <functional>
#include <string>
#include <vector>

namespace updraft::agent
{

// Tells the fleet how far this machine is with its file operations, every few seconds while something changes. The
// server sees how many there are, how far they are in all and how it stands with each command; which files they are can
// be read only by people who may look at them anyway.
class QueueReports
{
public:
    struct Host
    {
        std::function<std::vector<files::FileBook::Row>()> rows;
        std::function<std::vector<std::string>()> readers; // the keys of those people
        fleet::MachineLetter::Sign sign;
        std::function<bool()> ready; // the last one went out
        std::function<void(const base::Json&)> send;
        std::string machine;
    };

    static constexpr std::chrono::milliseconds kEvery{ 5000 };

    QueueReports(io::Scheduler& scheduler, Host host);

    void changed();

private:
    void send();

    Host m_host;
    io::Timer m_timer;
    bool m_news = false;
};

} // namespace updraft::agent
