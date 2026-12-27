// +--------------------------------------------------------------------------------------------------+
// | File:        AlertStore.h                                                                        |
// | Description: What the alerts are made of in the database: the settings with their secrets, the   |
// |              alerts, who is silenced until when, and which machines use the live channel.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"
#include "updraft/fleet/AlertSettings.h"

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

// What the alerts are made of in the database: the settings with their secrets, the alerts, who is silenced until when,
// and which machines use the live channel. AlertDesk decides, this only keeps.
class AlertStore
{
public:
    using AlertSettings = updraft::fleet::AlertSettings;
    using TimePoint = updraft::base::TimePoint;
    static constexpr std::int64_t kMaxOpen = 5000;
    static constexpr int kKeptDays = 30; // after the end

    enum class Told : int
    {
        Nothing,
        Raised,
        Ended
    }; // per receiver: mail, webhook

    struct Alert
    {
        std::int64_t id = 0;
        std::string rule; // "" = no contact
        std::string machine;
        std::string since;  // it was noticed then; ISO, like all times here
        std::string raised; // "" = not long enough yet
        std::string evidence;
        std::string acknowledged;
        std::string acknowledgedBy;
        std::string ended;
        bool failing = true; // as of the last verdict: false when that is unknown
        Told mail = Told::Nothing;
        Told webhook = Told::Nothing;
    };

    struct Silence
    {
        std::string machine;
        std::string tag;
        std::string until;
        std::string by;
    }; // one of the first two

    explicit AlertStore(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;

    AlertSettings settings() const; // as they were made: nothing on
    bool save(const AlertSettings& s, const std::string& by, TimePoint now) const;

    std::vector<Alert> open() const;                       // those that wait for their minutes, too
    std::vector<Alert> untold(const char* receiver) const; // raised or ended, and that receiver does not know
    bool add(const Alert& a) const;                        // false when there are too many
    void judged(std::int64_t id, bool failing, const std::string& evidence) const;
    void raise(std::int64_t id, TimePoint now) const;
    void end(std::int64_t id, bool tell, TimePoint now) const;               // one never raised just goes
    void told(const char* receiver, const std::vector<Alert>& alerts) const; // as they were when the message was made
    void pass(const char* receiver) const; // nobody is told by it: what is over is not kept for later
    bool acknowledge(std::int64_t id, const std::string& by, TimePoint now) const; // false: not open
    void drop(TimePoint now) const; // what ended long ago, and silences that are over

    std::vector<Silence> silences(TimePoint now) const;
    bool silence(const Silence& s) const; // `until` "" ends it

    std::set<std::string> onLine() const;
    void setOnLine(const std::string& machine, bool on) const;

private:
    std::vector<Alert> read(const std::string& where) const;
    updraft::db::Database& m_db;
};
