// +--------------------------------------------------------------------------------------------------+
// | File:        Gate.h                                                                              |
// | Description: Decides whether a message is shown.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/notify/Category.h"
#include "updraft/notify/Export.h"
#include "updraft/notify/Message.h"
#include "updraft/notify/Preferences.h"

#include <deque>
#include <map>
#include <string>
#include <vector>

namespace updraft::notify
{

// Decides whether a message is shown. Order of checks: muted, category switched off, same key seen within the
// de-duplication window, rate cap. Over the cap, the rest of the minute collapses into one "and N more" notice.
class UPDRAFT_NOTIFY_EXPORT Gate
{
public:
    static constexpr int kDedupeMinutes = 10;
    static constexpr int kMaxPerMinute = 4;

    explicit Gate(Preferences& prefs)
        : m_prefs(prefs)
    {}

    void addCategory(const Category& c) { m_categories.push_back(c); }

    const std::vector<Category>& categories() const { return m_categories; }

    bool enabled(const std::string& category) const;
    void setEnabled(const std::string& category, bool on);
    bool muted() const;
    void setMuted(bool on);

    // What to show now, in order: nothing when held back, else an overflow summary (if one is owed) and the message.
    std::vector<Message> admit(const Message& m, base::TimePoint now);

    // "Build Mac went offline" for one, "12 machines went offline" for many ("%1" in `plural` is the count).
    static std::string groupedTitle(int count, const std::string& singular, const std::string& plural);
    static std::string nameList(const std::vector<std::string>& names, int maxNames = 3);

private:
    static std::string catKey(const std::string& id);

    bool allowed(const Message& m, base::TimePoint now);

    Preferences& m_prefs;
    std::vector<Category> m_categories;
    std::map<std::string, base::TimePoint> m_seen;
    std::deque<base::TimePoint> m_recent;
    int m_overflow = 0;
    std::string m_overflowAction;
};

} // namespace updraft::notify
