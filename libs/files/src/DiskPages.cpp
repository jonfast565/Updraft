#include "DiskPages.h"

#include "Ranked.h"
#include "updraft/files/Names.h"

#include <algorithm>
#include <iterator>

namespace updraft::files
{

// Folders first; then by the column, and what is equal by its name.
bool DiskPages::isBefore(const Ranked& a, const Ranked& b, const Look& look)
{
    if (a.file != b.file)
    {
        return b.file;
    }

    const int kinds = a.kind.compare(b.kind);
    const int order = a.number != b.number ? (a.number < b.number ? -1 : 1) : kinds;
    if (order != 0)
    {
        return look.down ? order > 0 : order < 0;
    }

    return look.down && look.order == Look::Order::Name ? Names::before(b.name, a.name) : Names::before(a.name, b.name);
}

Ranked DiskPages::ranked(const Entry& e, std::uint32_t at, Look::Order order)
{
    Ranked out;

    out.at = at;
    out.file = e.kind != Entry::Kind::Folder && e.kind != Entry::Kind::Volume;
    out.number = order == Look::Order::Size ? std::int64_t(e.size) : order == Look::Order::Changed ? e.changed : 0;
    out.name = Names::folded(e.name);

    if (order == Look::Order::Kind)
    {
        const std::string last = Names::last(out.name);
        const std::size_t dot = last.rfind('.');

        out.kind = std::string(1, char('0' + int(e.kind))) +
                   (dot == std::string::npos || dot == 0 ? "" : last.substr(dot + 1));
    }

    return out;
}

const DiskPages::Ordered& DiskPages::ordered(Folder& folder, const Look& look)
{
    const auto isIt = [&](const Ordered& o)
    {
        return o.look == look && o.of == folder.all.size();
    };

    if (const auto known = std::ranges::find_if(folder.orders, isIt); known != folder.orders.end())
    {
        return *known;
    }

    const std::string text = look.found ? std::string() : Names::folded(look.text); // these were chosen by it
    std::vector<Ranked> some;

    for (std::size_t i = 0; i < folder.all.size(); ++i)
    {
        const Entry& e = folder.all[i];

        const bool shown = (look.hidden || !e.hidden) && (!look.folders || (e.kind == Entry::Kind::Folder && e.usable));
        if (!shown || (!text.empty() && Names::folded(e.name).find(text) == std::string::npos))
        {
            continue;
        }

        some.push_back(ranked(e, std::uint32_t(i), look.order));

        if (look.found) // what is in a folder comes right after it: "a", "a/b", "a c"
        {
            std::ranges::replace(some.back().name, '/', '\1');
        }
    }

    const auto before = [&look](const Ranked& a, const Ranked& b)
    {
        return isBefore(a, b, look);
    };

    if (look.order != Look::Order::Found)
    {
        std::ranges::stable_sort(some, before);
    }

    Ordered out;

    out.look = look;
    out.of = folder.all.size();

    out.rows.reserve(some.size());

    for (const Ranked& r : some)
    {
        out.rows.push_back(r.at);
    }

    folder.orders.push_front(std::move(out));
    folder.orders.resize(std::min(folder.orders.size(), kOrders));

    return folder.orders.front();
}

void DiskPages::forget()
{
    std::size_t names = 0;
    for (std::size_t i = 1; i < m_folders.size(); ++i)
    {
        names += m_folders[i]->all.size();

        if (i >= kFolders || names > kKept)
        {
            m_folders.resize(i);
        }
    }
}

std::string DiskPages::read(const std::string& path, bool fresh, Folder** out)
{
    const auto isIt = [&path](const auto& f)
    {
        return f->path == path;
    };

    if (const auto known = std::ranges::find_if(m_folders, isIt); known != m_folders.end())
    {
        auto folder = std::move(*known);

        m_folders.erase(known);

        if (!fresh)
        {
            m_folders.push_front(std::move(folder));

            *out = m_folders.front().get();

            return {};
        }
    }

    auto folder = std::make_unique<Folder>();
    std::string why;

    folder->path = path;

    if (path.empty())
    {
        folder->all = m_reach.roots();
    }
    else if (why = m_reach.refusal(path, Reach::Use::Enter); why.empty())
    {
        std::size_t seen = 0;
        bool over = false;

        const auto sieve = [&](const Entry&)
        {
            over = ++seen % 1000 == 0 && !m_meanwhile();

            return over ? Disk::Take::Stop : Disk::Take::Keep;
        };

        m_reading.insert(path);
        why = m_disk.list(path, &folder->all, sieve);
        m_reading.erase(path);
        why = over ? "over" : why;
    }

    if (!why.empty())
    {
        return why;
    }

    m_folders.push_front(std::move(folder));
    forget();

    *out = m_folders.front().get();

    return {};
}

std::string DiskPages::page(const Messages::Page& q, Messages::Paged* out)
{
    Folder* folder = &m_hunts[q.look.folders].results;

    if (!q.look.found)
    {
        if (const std::string why = read(q.look.folder, q.fresh, &folder); !why.empty())
        {
            return why;
        }
    }

    const std::vector<std::uint32_t>& rows = ordered(*folder, q.look).rows;

    out->id = q.id;
    out->total = std::uint32_t(rows.size());
    out->all = std::uint32_t(folder->all.size());
    out->from = q.from;

    if (!q.near.empty())
    {
        const auto isNear = [&](std::uint32_t i)
        {
            return folder->all[i].name == q.near;
        };

        if (const auto it = std::ranges::find_if(rows, isNear); it != rows.end())
        {
            out->at = std::uint32_t(it - rows.begin());
            out->from = out->at - out->at % q.count; // the page it is on
        }
    }

    for (std::size_t i = out->from; i < rows.size() && out->items.size() < q.count; ++i)
    {
        out->items.push_back(folder->all[rows[i]]);
    }

    return {};
}

void DiskPages::find(const NameSearch::What& what, std::function<bool()> goesOn)
{
    Hunt& hunt = m_hunts[what.folders];

    hunt = {};
    hunt.results.path = what.folder;
    hunt.search = std::make_unique<NameSearch>(m_disk, m_reach, what, std::move(goesOn));
}

bool DiskPages::step(bool folders)
{
    Hunt& hunt = m_hunts[folders];

    if (!hunt.search || hunt.stepping)
    {
        return false;
    }

    hunt.stepping = true;

    const bool more = hunt.search->step();

    hunt.stepping = false;

    std::vector<Entry> found = hunt.search->take();

    std::ranges::move(found, std::back_inserter(hunt.results.all));
    hunt.looked = hunt.search->looked();

    if (more && hunt.results.all.size() < kFound)
    {
        return true;
    }

    hunt.code = more ? "more" : hunt.search->code();
    hunt.search.reset();

    return false;
}

} // namespace updraft::files
