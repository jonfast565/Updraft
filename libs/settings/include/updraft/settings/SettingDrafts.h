// +--------------------------------------------------------------------------------------------------+
// | File:        SettingDrafts.h                                                                     |
// | Description: What somebody has changed in a window and not saved yet, over the settings as they  |
// |              are.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/settings/Export.h"
#include "updraft/settings/SettingRow.h"
#include "updraft/settings/SettingRows.h"
#include "updraft/settings/SettingsEdit.h"

#include <map>
#include <optional>
#include <string>

namespace updraft::settings
{

// What somebody has changed in a window and not saved yet, over the settings as they are. Every agent's window has one.
class UPDRAFT_SETTINGS_EXPORT SettingDrafts
{
public:
    using Json = base::Json;
    using Source = SettingRow::Source;

    struct Now
    {
        Source source = Source::Default;
        Json value;
        Json own;
        bool sure = true;
    }; // not sure: what it is by itself is not known here

    void rows(std::optional<SettingRows> rows); // as they are now; a draft that has come true meanwhile goes

    const std::optional<SettingRows>& rows() const { return m_rows; }

    const SettingRow* find(std::string_view path) const { return m_rows ? m_rows->find(path) : nullptr; }

    Now now(const SettingRow& r) const; // with the drafts

    std::string whyNot(const SettingRow& r,
                       bool fleet) const; // why it can't be changed here; `fleet`: this computer has one
    void set(const std::string& path, const Json& value);
    void clear(const std::string& path); // nothing of its own any more
    void keep(const std::string& path);  // from the fleet. What is in force stays so, until somebody changes it
    void giveBack(const std::string& path);

    void discard() { m_drafts.clear(); }

    bool changed(const std::string& path) const { return m_drafts.count(path) > 0; }

    std::size_t count() const { return m_drafts.size(); }

    SettingsEdit edit() const;

private:
    using Do = SettingsEdit::Do;

    struct Draft
    {
        std::optional<Do> own;
        std::optional<Do> lock;
        Json value;
    }; // own: Set or Clear; lock: Keep or GiveBack

    void tidy(const std::string& path); // a draft that changes nothing goes
    std::optional<SettingRows> m_rows;
    std::map<std::string, Draft> m_drafts;
};

} // namespace updraft::settings
