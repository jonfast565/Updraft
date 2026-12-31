// +--------------------------------------------------------------------------------------------------+
// | File:        HelpStore.h                                                                         |
// | Description: The requests for help from people at the machines ({"type":"help_request", machine, |
// |              "request":HelpRequest}, with self_service.help on), and what became of each.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"
#include "updraft/model/HelpRequest.h"
#include "updraft/model/HelpState.h"

#include <cstdint>
#include <string>
#include <vector>

// The requests for help from people at the machines ({"type":"help_request", machine, "request":HelpRequest}, with
// self_service.help on), and what became of each. A console takes and closes them; answering is a signed message, which
// this server can't make up.
class HelpStore
{
public:
    static constexpr std::int64_t kMostOpen = 2000;
    static constexpr std::size_t kMostListed = 500;

    struct Item
    {
        std::int64_t number = 0;
        // by: who took or closed it; changed: when
        std::string machine;
        std::string received;
        std::string by;
        std::string changed;
        updraft::HelpRequest request;
        updraft::HelpState::State state = updraft::HelpState::State::Sent;
        updraft::base::Json toJson() const;
    };

    explicit HelpStore(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;
    bool store(const updraft::base::Json& entry,
               const std::string& now) const;     // whether it was valid, and not one too many
    std::vector<Item> list(bool closedToo) const; // the newest first
    std::vector<Item> waiting() const;            // nobody took them yet
    enum class Moved
    {
        Done,
        Unknown,
        Already,
        Failed
    };
    Moved move(std::int64_t number, updraft::HelpState::State to, const std::string& by, const std::string& now,
               std::string* machine) const;
    updraft::base::Json states(const std::string& machine) const; // for that machine: [HelpState], the newest first
    std::int64_t removeOld(const std::string& before, std::int64_t most) const; // how many; -1 = the database refused

private:
    std::vector<Item> read(const std::string& where, const updraft::db::Params& with, std::size_t most) const;
    updraft::db::Database& m_db;
};
