// +--------------------------------------------------------------------------------------------------+
// | File:        FollowedReleases.h                                                                  |
// | Description: What became of the releases on GitHub that this server follows, and the token it    |
// |              reads them with, in the database.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// What became of the releases on GitHub that this server follows, and the token it reads them with, in the database.
// ReleaseFollower decides, this only keeps.
class FollowedReleases
{
public:
    enum class State
    {
        Waiting, // something of it is still missing there
        Refused, // machines would not take it
        Taken,   // it is in the update folder
        Removed  // it was, and somebody removed it: it does not come back by itself
    };

    struct Entry
    {
        std::string package;
        std::string repo;
        std::string tag;       // on GitHub
        std::int64_t id = 0;   // of the release there
        std::string published; // ISO
        std::string version;   // "" = not known yet
        std::string folder;    // its tag in the update folder
        State state = State::Waiting;
        std::string why;
        std::string seen; // the files and the trust file it was judged by: another look is due when these change

        std::pair<std::string, std::int64_t> age() const { return { published, id }; } // the newer, the larger

        bool settled() const { return state == State::Taken || state == State::Removed; }
    };

    explicit FollowedReleases(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;
    std::vector<Entry> of(const std::string& package, const std::string& repo) const;
    bool keep(const Entry& e, updraft::base::TimePoint now) const;
    void removed(const std::string& package, const std::string& folder) const; // somebody took it out of the folder

    std::string token() const; // "" = none
    bool setToken(const std::string& token, const std::string& by, updraft::base::TimePoint now) const;

    static const char* name(State s);

private:
    updraft::db::Database& m_db;
};
