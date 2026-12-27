#pragma once
#include "updraft/notify/Export.h"
#include "updraft/base/Time.h"

#include <deque>
#include <map>
#include <string>
#include <vector>

namespace updraft::notify
{

enum class Severity
{
    Info,
    Warning,
    Critical
};

struct Message
{
    std::string category; // a registered category id ("presence", "updates", ...)
    std::string key;      // identity for de-duplication ("offline:<machine>"); empty = the title
    std::string title;
    std::string body;
    Severity severity = Severity::Info;
    std::string action; // opaque string handed back when the user clicks it ("page:machines")
};

struct Category
{
    std::string id, title, description;
    bool defaultOn = true;
};

// Where the user's choices (muted, per-category switches) are kept.
class UPDRAFT_NOTIFY_EXPORT Preferences
{
public:
    virtual ~Preferences() = default;
    virtual bool value(const std::string& key, bool fallback) const = 0;
    virtual void setValue(const std::string& key, bool on) = 0;
};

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
    bool allowed(const Message& m, base::TimePoint now);

    Preferences& m_prefs;
    std::vector<Category> m_categories;
    std::map<std::string, base::TimePoint> m_seen;
    std::deque<base::TimePoint> m_recent;
    int m_overflow = 0;
    std::string m_overflowAction;
};

} // namespace updraft::notify
