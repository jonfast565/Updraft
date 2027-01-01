// +--------------------------------------------------------------------------------------------------+
// | File:        FileShelf.h                                                                         |
// | Description: Files on their way to and from machines that may be off: locked parcels             |
// |              (files::Parcel) in a folder, each under a name that says nothing, which nobody here |
// |              can read.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// Files on their way to and from machines that may be off: locked parcels (files::Parcel) in a folder, each under a
// name that says nothing, which nobody here can read. A person leaves one for the machines of a command, and a machine
// leaves one for whoever asked. Chunks come one after the other, so a parcel can stop anywhere and go on later; one
// that a command names is never changed. Off until it gets a folder.
class FileShelf
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;

    struct Options
    {
        std::string folder;                            // "" = off
        std::int64_t limit = std::int64_t(20) << 30;   // all of it
        std::int64_t keepFree = std::int64_t(2) << 30; // on its disk
        static bool limitFrom(const std::string& gib, Options* o);
    };

    struct Answer
    {
        int status = 200;
        std::uint64_t have = 0; // whole chunks
        std::string why;
    };

    explicit FileShelf(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTable(std::string* err) const;
    bool open(const Options& o, std::string* err); // makes the folder

    bool on() const { return !m_opt.folder.empty(); }

    // The same one again says how much of it is there.
    Answer begin(const std::string& name, std::uint64_t size, const std::string& account, TimePoint now) const;
    Answer beginBack(const std::string& command, const std::string& machine, std::uint64_t size,
                     const std::string& letter, TimePoint now) const;
    Answer put(const std::string& name, const std::string& account, std::uint64_t chunk, std::string_view bytes,
               TimePoint now) const;
    Answer putBack(const std::string& command, const std::string& machine, std::uint64_t chunk, std::string_view bytes,
                   TimePoint now) const;
    Answer drop(const std::string& name, const std::string& account) const; // before a command names it

    // Whole chunks; 409 when they are not there yet.
    Answer get(const std::string& name, std::uint64_t chunk, std::uint64_t count, std::string* bytes,
               TimePoint now) const;

    static std::string nameOf(const std::string& command, const std::string& machine); // of what comes back

    // Why a command can't go out with this parcel; "" = all of it is here. `take`: from now on it is the command's.
    std::string problem(const std::string& name, std::uint64_t size) const;
    void take(const std::string& name, const std::string& command, TimePoint now) const;

    Json back(const std::string& command) const; // what machines left: [{machine, size, have, ready, letter}]
    Json state() const;                          // {on, bytes, limit}
    void tick(TimePoint now);                    // removes what nobody needs any more

private:
    static constexpr std::chrono::hours kKeep{ 24 * 7 };
    static constexpr std::chrono::hours kKeepUnused{ 24 }; // no command names it
    static constexpr std::size_t kMaxLetter = 64 * 1024;

    struct Row
    {
        std::string name;
        std::string command;
        std::string machine;
        std::string account;
        std::uint64_t size = 0;
        std::string letter;
        std::string touched;
    };

    std::optional<Row> row(const std::string& name) const;
    Answer make(const Row& wanted, TimePoint now) const;
    Answer add(const Row& row, std::uint64_t chunk, std::string_view bytes, TimePoint now) const;
    std::string noRoom(std::uint64_t size) const;
    std::int64_t promised() const; // bytes, also those that are still to come
    std::uint64_t have(const Row& row) const;
    void touch(const Row& row, TimePoint now) const;
    void remove(const std::string& name) const;
    void removeStrays() const;

    std::string path(const std::string& name) const { return m_opt.folder + "/" + name; }

    updraft::db::Database& m_db;
    Options m_opt;
    TimePoint m_swept{};
};
