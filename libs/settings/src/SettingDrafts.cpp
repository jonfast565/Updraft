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
    Now n
    {
        r.source,
        r.value,
        r.own,
        true
    };

    const auto it = m_drafts.find(r.path);

    if (it == m_drafts.end())
    {
        return n;
    }

    const Draft& d = it->second;
    const bool kept = d.lock ? *d.lock == Do::Keep : !r.lock.empty();

    if (d.own)
    {
        n.own = *d.own == Do::Set ? d.value : Json();
    }

    n.source = kept                ? Source::Kept
               : !r.fleet.isNull() ? Source::Fleet
               : !n.own.isNull()   ? Source::Here
                                   : Source::Default;
    n.value = n.source == Source::Fleet ? r.fleet : n.own;

    if (!n.own.isNull() || n.source == Source::Fleet)
    {
        return n;
    }

    n.sure = r.own.isNull() && r.source != Source::Fleet;

    if (n.sure)
    {
        n.value = r.value;
    }

    return n;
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
    Draft& d = m_drafts[path];
    d.own = Do::Set;
    d.value = value;
    tidy(path);
}

void SettingDrafts::clear(const std::string& path)
{
    Draft& d = m_drafts[path];
    d.own = Do::Clear;
    d.value = {};
    tidy(path);
}

void SettingDrafts::keep(const std::string& path)
{
    const SettingRow* r = find(path);

    if (!r)
    {
        return;
    }

    const Now n = now(*r);
    Draft& d = m_drafts[path];
    d.lock = Do::Keep;

    if (n.own.isNull() && !n.value.isNull())
    {
        d.own = Do::Set;
        d.value = n.value;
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
    const SettingRow* r = find(path);

    if (it == m_drafts.end() || !r)
    {
        return;
    }

    Draft& d = it->second;

    const bool same =
        d.own && *d.own == Do::Set && d.value == r->own && !r->own.isNull() && !LocalSettings::isKept(d.value);
    if (same || (d.own && *d.own == Do::Clear && r->own.isNull()))
    {
        d.own.reset();
    }

    if (d.lock && (*d.lock == Do::Keep) == !r->lock.empty())
    {
        d.lock.reset();
    }

    if (!d.own && !d.lock)
    {
        m_drafts.erase(it);
    }
}

SettingsEdit SettingDrafts::edit() const
{
    SettingsEdit e
    {
        m_rows ? m_rows->version : std::string(),
        {}
    };

    for (const auto& [path, d] : m_drafts)
    {
        if (d.own)
        {
            e.changes.push_back({ *d.own, path, d.value });
        }

        if (d.lock)
        {
            e.changes.push_back({ *d.lock, path, {} });
        }
    }

    return e;
}

} // namespace updraft::settings
