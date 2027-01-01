#include "updraft/legacy/FileRows.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Shelf.h"

#include <algorithm>

namespace updraft::legacy
{

bool FileRows::read(std::string_view file)
{
    if (file == m_file)
    {
        return false;
    }

    m_file = file;
    m_all = FileLine::read(file);

    const auto done = [this](std::uint64_t number)
    {
        const auto works = [number](const FileLine& one)
        {
            return one.number == number && !one.over;
        };

        return std::ranges::none_of(m_all, works);
    };

    std::erase_if(m_stopped, done);
    m_has = m_has && row() >= 0;
    return true;
}

void FileRows::seek(const std::string& text)
{
    m_sought = base::Text::trimmed(text);
    m_has = m_has && row() >= 0;
}

std::vector<const FileLine*> FileRows::shown() const
{
    std::vector<const FileLine*> out;

    for (const FileLine& one : m_all)
    {
        if (Shelf::has(one.text + "\n" + one.state, m_sought))
        {
            out.push_back(&one);
        }
    }

    return out;
}

int FileRows::row() const
{
    const auto all = shown();

    const auto hasNumber = [this](const FileLine* one)
    {
        return one->number == m_chosen;
    };

    const auto it = std::ranges::find_if(all, hasNumber);

    return !m_has || it == all.end() ? -1 : int(it - all.begin());
}

void FileRows::choose(int row)
{
    const auto all = shown();

    m_has = row >= 0 && row < int(all.size());
    m_chosen = m_has ? all[std::size_t(row)]->number : 0;
}

const FileLine* FileRows::chosen() const
{
    const int at = row();

    return at < 0 ? nullptr : shown()[std::size_t(at)];
}

bool FileRows::works() const
{
    const auto goesOn = [](const FileLine& one)
    {
        return !one.over;
    };

    return std::ranges::any_of(m_all, goesOn);
}

bool FileRows::canStop() const
{
    const FileLine* line = chosen();

    return line && !line->over && !m_stopped.contains(line->number);
}

FileLine::Wished FileRows::stop()
{
    m_stopped.insert(m_chosen);
    return { FileLine::Wish::Stop, m_chosen };
}

std::string FileRows::state(const FileLine& line) const
{
    return m_stopped.contains(line.number) ? "Stopping..." : line.state;
}

} // namespace updraft::legacy
