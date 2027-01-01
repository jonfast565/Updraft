// +--------------------------------------------------------------------------------------------------+
// | File:        HostTalk.h                                                                          |
// | Description: What a machine says in a session with files: it answers the console's questions one |
// |              after the other, in pieces, and tells what becomes of the operations.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Disk.h"
#include "updraft/files/Exchange.h"
#include "updraft/files/Export.h"
#include "updraft/files/Latch.h"
#include "updraft/files/OperationDesk.h"
#include "updraft/files/Reach.h"
#include "updraft/files/Wire.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace updraft::files
{

class DiskPages;
class TreeWalk;

// What a machine says in a session with files: it answers the console's questions one after the other, in pieces, and
// tells what becomes of the operations. Every agent's: where there are threads, received() may be another one than
// answer() and tell().
class UPDRAFT_FILES_EXPORT HostTalk
{
public:
    struct Options
    {
        std::string account; // whose session it is
        std::string by;
        bool change = false; // else they may only look and get
        bool limited = false;
        std::uint32_t atOnce = 1;
        std::uint32_t seconds = 0;
        std::string system;
        std::function<bool()> stopping = {};                      // whoever calls answer() has to end
        std::function<void(const std::string& path)> looked = {}; // into a file, the first time in this session
    };

    HostTalk(Latch& latch, const Disk& disk, const Reach& reach, OperationDesk& desk, Exchange& exchange,
             Options options);
    ~HostTalk();

    void welcome();                                            // the first that is said
    bool received(const Wire::Any& message, std::size_t size); // false: it can't be right, and the session ends
    bool answer(); // a piece of an answer; false: nothing is asked, or there is no room for more now
    void tell();   // what changed in the queue

    int acts() const { return m_acts; } // how many operations were asked for

private:
    static constexpr std::size_t kWaiting = 2048;         // questions
    static constexpr std::size_t kHeld = 8 * 1024 * 1024; // bytes of them

    static std::size_t sizeOf(const Listed& l);

    static constexpr std::size_t kLooked = 10'000; // files whose names are kept

    struct Hunt // a search
    {
        std::uint32_t id = 0;
        std::chrono::steady_clock::time_point said;
    };

    static bool isLong(const Wire::Any& question); // the answer to it
    bool waits(const Wire::Any& question, bool room) const;
    bool meanwhile();
    bool next();
    void begin(const Messages::Page& q);
    void begin(const Messages::There& q);
    void begin(const Messages::Measure& q);
    void begin(const Messages::Inspect& q);
    void begin(const Messages::Peek& q);
    void begin(const Messages::Find& q);
    void begin(const Messages::Add& q);
    void begin(const Messages::Alter& q);
    std::string peek(const Messages::Peek& q);
    bool isReplaced(bool folders) const; // somebody asked for another search of the kind
    bool search();
    bool search(bool folders);
    bool measure();
    void done(std::uint32_t id, const std::string& code, std::uint64_t number = 0);
    std::string refused(const Operation& op) const;
    std::string altered(const Messages::Alter& q);

    Latch& m_latch;
    const Disk& m_disk;
    const Reach& m_reach;
    OperationDesk& m_desk;
    Exchange& m_exchange;
    Options m_opt;
    std::deque<std::pair<Wire::Any, std::size_t>> m_asked; // with their sizes; with the latch held
    std::size_t m_held = 0;

    std::uint32_t m_id = 0; // of what is being answered
    std::unique_ptr<TreeWalk> m_walk;
    std::unique_ptr<DiskPages> m_pages;
    int m_within = 0;            // answers that go on while something large is read
    std::array<Hunt, 2> m_hunts; // for everything, for folders
    std::chrono::steady_clock::time_point m_saidBetween;
    std::set<std::string> m_looked;
    std::uint64_t m_told = 0;
    bool m_toldAll = false;
    int m_acts = 0;
};

} // namespace updraft::files
