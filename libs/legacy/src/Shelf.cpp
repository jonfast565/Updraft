#include "updraft/legacy/Shelf.h"

#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/model/SoftwareOffer.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Text;
using base::Version;

const char* Shelf::name(By by)
{
    static constexpr const char* names[kFilters] = { "Category", "State", "Publisher" };

    return names[int(by)];
}

// The choice stays while there is something to choose it for.
void Shelf::refill(By by, std::vector<std::string> names)
{
    Filter& filter = m_filters[int(by)];
    const std::string before = filter.names[std::size_t(filter.chosen)];

    const auto isBefore = [](const std::string& a, const std::string& b)
    {
        return Text::lower(a) < Text::lower(b);
    };

    std::sort(names.begin(), names.end(), isBefore);
    names.erase(std::unique(names.begin(), names.end()), names.end());
    filter.names.resize(1);

    for (std::string& n : names)
    {
        if (!n.empty())
        {
            filter.names.push_back(std::move(n));
        }
    }

    const auto same = std::find(filter.names.begin() + 1, filter.names.end(), before);

    filter.chosen = filter.chosen == 0 || same == filter.names.end() ? 0 : int(same - filter.names.begin());
}

void Shelf::fill(std::vector<Package> packages)
{
    m_all = std::move(packages);

    std::vector<std::string> categories;
    std::vector<std::string> publishers;

    for (const Package& p : m_all)
    {
        categories.push_back(p.category);
        publishers.push_back(p.publisher);
    }

    refill(By::Category, std::move(categories));
    refill(By::Publisher, std::move(publishers));
    arrange();
}

void Shelf::filter(By by, int index)
{
    Filter& filter = m_filters[int(by)];
    filter.chosen = index >= 0 && index < int(filter.names.size()) ? index : 0;

    arrange();
}

void Shelf::showAll()
{
    for (Filter& f : m_filters)
    {
        f.chosen = 0;
    }

    seek({});
}

std::vector<std::string> Shelf::wrapped(const std::string& name, const std::function<bool(const std::string&)>& fits)
{
    if (fits(name))
    {
        return { name };
    }

    for (std::size_t at = name.rfind(' '); at != std::string::npos && at > 0; at = name.rfind(' ', at - 1))
    {
        if (fits(name.substr(0, at)))
        {
            return { name.substr(0, at), name.substr(at + 1) };
        }
    }

    return { name };
}

std::string Shelf::narrowed() const
{
    std::vector<std::string> chosen;

    for (const Filter& f : m_filters)
    {
        if (f.chosen > 0)
        {
            chosen.push_back(f.names[std::size_t(f.chosen)]);
        }
    }

    return chosen.empty() ? m_filters[0].names[0] : Text::join(chosen, ", ");
}

void Shelf::seek(const std::string& text)
{
    m_sought = Text::trimmed(text);
    arrange();
}

void Shelf::sort(int column)
{
    m_descending = column == m_column && !m_descending;
    m_column = std::clamp(column, int(Name), int(State));
    arrange();
}

bool Shelf::wanted(const Package& p) const
{
    const auto other = [this](By by, const std::string& has)
    {
        return filter(by) > 0 && has != choices(by)[std::size_t(filter(by))];
    };

    if (other(By::Category, p.category) || other(By::Publisher, p.publisher))
    {
        return false;
    }

    if (!SoftwareOffer::wanted(SoftwareOffer::Wanted(filter(By::State)), SoftwareOffer::Standing(p.rank),
                               p.isInstalled))
    {
        return false;
    }

    return has(p.name + "\n" + p.publisher + "\n" + p.summary + "\n" + p.tags, m_sought);
}

bool Shelf::has(const std::string& text, const std::string& words)
{
    const std::string all = Text::lower(text);
    for (const std::string& word : Text::split(Text::lower(words), ' '))
    {
        if (all.find(word) == std::string::npos)
        {
            return false;
        }
    }

    return true;
}

int Shelf::compare(const Package& a, const Package& b, int column)
{
    const auto text = [](const std::string& x, const std::string& y)
    {
        return Text::lower(x).compare(Text::lower(y));
    };

    if (column == State)
    {
        return a.rank - b.rank;
    }

    if (column == Category)
    {
        return text(a.category, b.category);
    }

    if (column == Publisher)
    {
        return text(a.publisher, b.publisher);
    }

    if (column == Name)
    {
        return text(a.name, b.name);
    }

    const auto version = Version::parse(a.version);
    const auto parsedVersion = Version::parse(b.version);
    if (version && parsedVersion)
    {
        return *version < *parsedVersion ? -1 : *parsedVersion < *version ? 1 : 0;
    }

    return text(a.version, b.version);
}

void Shelf::arrange()
{
    m_shown.clear();

    for (std::size_t i = 0; i < m_all.size(); ++i)
    {
        if (wanted(m_all[i]))
        {
            m_shown.push_back(i);
        }
    }

    const auto isBefore = [this](std::size_t x, std::size_t y)
    {
        const Package& package = m_all[x];
        const Package& one = m_all[y];
        const int c = compare(package, one, m_column);

        return c != 0 ? (m_descending ? c > 0 : c < 0) : compare(package, one, Name) < 0;
    };

    std::stable_sort(m_shown.begin(), m_shown.end(), isBefore);
}

int Shelf::row() const
{
    for (int i = 0; i < count(); ++i)
    {
        if (at(i).id == m_chosen)
        {
            return i;
        }
    }

    return -1;
}

void Shelf::choose(int row)
{
    m_chosen = row >= 0 && row < count() ? at(row).id : std::string();
}

const Shelf::Package* Shelf::chosen() const
{
    const int i = row();

    return i < 0 ? nullptr : &at(i);
}

int Shelf::starting(const std::string& text) const
{
    const std::string start = Text::lower(text);
    for (int i = 0; i < count(); ++i)
    {
        if (!start.empty() && Text::lower(at(i).name).compare(0, start.size(), start) == 0)
        {
            return i;
        }
    }

    return -1;
}

std::string Shelf::nothing() const
{
    if (count() > 0)
    {
        return {};
    }

    return m_all.empty() ? "Nothing is offered to this computer yet." : "Nothing matches.";
}

} // namespace updraft::legacy
