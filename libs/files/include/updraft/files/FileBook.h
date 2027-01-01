// +--------------------------------------------------------------------------------------------------+
// | File:        FileBook.h                                                                          |
// | Description: The file operations of a machine in their order: which one may begin, which one     |
// |              waits for which, and what became of them.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/files/Export.h"
#include "updraft/files/Operation.h"
#include "updraft/files/Progress.h"

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::files
{

// The file operations of a machine in their order: which one may begin, which one waits for which, and what became of
// them. Two that touch the same file or folder are never done at once, unless both only read. It knows no threads and
// no disk: whoever has threads locks around it.
class UPDRAFT_FILES_EXPORT FileBook
{
public:
    static constexpr std::size_t kMost = 1000;
    static constexpr std::size_t kMostPaths = 20'000; // in all of them
    static constexpr std::chrono::hours kKept{ 24 };  // what is over, and what waits for somebody who left
    static constexpr std::uint64_t kSmall = 1024 * 1024;

    enum class State : std::uint8_t
    {
        Waiting,
        Running,
        Paused,
        Away, // whoever is to send or take it isn't connected
        Done,
        Failed,
        Removed
    };

    struct Row
    {
        Operation op;
        State state = State::Waiting;
        Progress progress;
        std::string code; // why it failed
        std::string detail;
        std::uint64_t waitsFor = 0; // the number of the one before it
        std::uint64_t speed = 0;    // bytes a second
        base::TimePoint changed{};  // when it got this state
        std::uint64_t revision = 0;
        base::TimePoint told{}; // when the progress was last taken for news
        bool begun = false;

        bool over() const { return state >= State::Done; }
    };

    enum class Wanted
    {
        Go,
        Pause,
        Remove
    };

    // Its number, or 0 and why: full.
    std::uint64_t add(Operation op, base::TimePoint now);
    const Row* find(std::uint64_t number) const;

    const std::vector<Row>& rows() const { return m_rows; }

    std::uint64_t revision() const { return m_revision; } // grows with every change

    // For whoever does the work.
    const Row* next(bool smallOnly, base::TimePoint now); // it runs from here on
    Wanted wanted(std::uint64_t number) const;
    void progress(std::uint64_t number, const Progress& progress, base::TimePoint now);
    void ended(std::uint64_t number, State state, const std::string& code, const std::string& detail,
               base::TimePoint now);

    // For people. False: there is none that this can be done to.
    bool pause(std::uint64_t number, base::TimePoint now);
    bool resume(std::uint64_t number, base::TimePoint now);
    // `half`: what a stopped one left on the disk, to be deleted; a running one cleans up itself.
    bool remove(std::uint64_t number, base::TimePoint now, std::string* half);

    void back(const std::string& account, base::TimePoint now); // those of theirs that are Away can go on
    std::vector<std::string> sweep(base::TimePoint now); // forgets what is long over; what is left of it on the disk

    base::Json toJson() const;
    bool load(const base::Json& json, base::TimePoint now); // what ran waits again

    static bool small(const Operation& op);
    static const char* name(State state);
    static std::optional<State> stateOf(const std::string& name);

private:
    struct Claim
    {
        std::string path; // folded
        bool writes = false;
    };

    // Who holds which path, to find what is above and below one quickly.
    struct Held
    {
        std::map<std::string, std::uint64_t> all;
        std::map<std::string, std::uint64_t> written;
    };

    Row* at(std::uint64_t number);
    void set(Row& row, State state, base::TimePoint now);
    void arrange(); // who waits for whom
    static std::vector<Claim> claims(const Operation& op);
    static std::uint64_t holder(const Held& held, const Claim& claim);
    static base::Json rowJson(const Row& row);
    static std::optional<Row> readRow(const base::Json& json);

    std::vector<Row> m_rows; // in their order
    std::map<std::uint64_t, std::vector<Claim>> m_claims;
    std::map<std::uint64_t, Wanted> m_wanted; // of those that run
    std::map<std::uint64_t, std::pair<std::uint64_t, base::TimePoint>> m_measured;
    std::uint64_t m_last = 0;
    std::uint64_t m_revision = 1;
};

} // namespace updraft::files
