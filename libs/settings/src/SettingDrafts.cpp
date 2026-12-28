#include "updraft/settings/SettingDrafts.h"

#include "updraft/settings/LocalSettings.h"

#include <utility>
#include <vector>

namespace updraft::settings
{

void SettingDrafts::rows(std::optional<SettingRows> rows)
{
    m_rows = std::move(rows);

    std::vector<std::string> paths;

    for (const auto& [path, d] : m_drafts)
    {
        paths.push_back(path);
    }

    for (const std::string& p : paths)
    {
        tidy(p);
    }
}

SettingDrafts::Now SettingDrafts::now(const SettingRow& r) const
{
    Now now
    {
        r.source,
        r.value,
        r.own,
        true
    };

    const auto it = m_drafts.find(r.path);

    if (it == m_drafts.end())
    {
        return now;
    }

    const Draft& draft = it->second;
    const bool kept = draft.lock ? *draft.lock == Do::Keep : !r.lock.empty();

    if (draft.own)
    {
        now.own = *draft.own == Do::Set ? draft.value : Json();
    }

    now.source = kept                ? Source::Kept
                 : !r.fleet.isNull() ? Source::Fleet
                 : !now.own.isNull() ? Source::Here
                                     : Source::Default;
    now.value = now.source == Source::Fleet ? r.fleet : now.own;

    if (!now.own.isNull() || now.source == Source::Fleet)
    {
        return now;
    }

    now.sure = r.own.isNull() && r.source != Source::Fleet;

    if (now.sure)
    {
        now.value = r.value;
    }

    return now;
}

std::string SettingDrafts::whyNot(const SettingRow& r, bool fleet) const
{
    if (const auto* local = LocalSettings::find(r.path); local && *local->fixed)
    {
        return local->fixed;
    }

    if (r.path == "assigned")
    {
        return "The fleet assigns software.";
    }

    if (now(r).source == Source::Fleet)
    {
        return "Set by the fleet.";
    }

    return r.path.starts_with("report.") && !fleet ? "Join a fleet first." : "";
}

void SettingDrafts::set(const std::string& path, const Json& value)
{
    Draft& draft = m_drafts[path];
    draft.own = Do::Set;
    draft.value = value;

    tidy(path);
}

void SettingDrafts::clear(const std::string& path)
{
    Draft& draft = m_drafts[path];
    draft.own = Do::Clear;
    draft.value = {};

    tidy(path);
}

void SettingDrafts::keep(const std::string& path)
{
    const SettingRow* row = find(path);

    if (!row)
    {
        return;
    }

    const Now currentNow = now(*row);
    Draft& draft = m_drafts[path];
    draft.lock = Do::Keep;

    if (currentNow.own.isNull() && !currentNow.value.isNull())
    {
        draft.own = Do::Set;
        draft.value = currentNow.value;
    }

    tidy(path);
}

void SettingDrafts::giveBack(const std::string& path)
{
    m_drafts[path].lock = Do::GiveBack;
    tidy(path);
}

void SettingDrafts::tidy(const std::string& path)
{
    const auto it = m_drafts.find(path);
    const SettingRow* row = find(path);

    if (it == m_drafts.end() || !row)
    {
        return;
    }

    Draft& draft = it->second;

    const bool same = draft.own && *draft.own == Do::Set && draft.value == row->own && !row->own.isNull() &&
                      !LocalSettings::isKept(draft.value);
    if (same || (draft.own && *draft.own == Do::Clear && row->own.isNull()))
    {
        draft.own.reset();
    }

    if (draft.lock && (*draft.lock == Do::Keep) == !row->lock.empty())
    {
        draft.lock.reset();
    }

    if (!draft.own && !draft.lock)
    {
        m_drafts.erase(it);
    }
}

SettingsEdit SettingDrafts::edit() const
{
    SettingsEdit edit
    {
        m_rows ? m_rows->version : std::string(),
        {}
    };

    for (const auto& [path, d] : m_drafts)
    {
        if (d.own)
        {
            edit.changes.push_back({ *d.own, path, d.value });
        }

        if (d.lock)
        {
            edit.changes.push_back({ *d.lock, path, {} });
        }
    }

    return edit;
}

} // namespace updraft::settings
