#include "updraft/help/HelpBook.h"

#include "updraft/base/Text.h"
#include "updraft/help/HelpLinks.h"

namespace updraft::help
{

using base::Text;

std::optional<HelpBook> HelpBook::read(const Reader& reader, std::string* why)
{
    const auto contents = reader("contents.txt");

    if (!contents || contents->size() > kMaxFile)
    {
        *why = "the contents can't be read";

        return {};
    }

    HelpBook book;

    if (!book.readContents(*contents, why))
    {
        return {};
    }

    for (HelpTopic& topic : book.m_topics)
    {
        if (!book.readTopic(reader, topic, why))
        {
            return {};
        }
    }

    for (const HelpTopic& topic : book.m_topics)
    {
        if (!book.checkLinks(topic, why))
        {
            return {};
        }
    }

    return book;
}

const HelpTopic* HelpBook::find(std::string_view name) const
{
    for (const HelpTopic& topic : m_topics)
    {
        if (topic.name == name)
        {
            return &topic;
        }
    }

    return nullptr;
}

bool HelpBook::readContents(const std::string& contents, std::string* why)
{
    std::string section;
    for (const std::string& raw : Text::split(contents, '\n'))
    {
        const std::string line = Text::trimmed(raw);
        if (!line.empty() && !addLine(line, &section, why))
        {
            return false;
        }
    }

    if (m_topics.empty())
    {
        *why = "the contents are empty";

        return false;
    }

    return true;
}

// "# Section", or the name of an article in the section above it.
bool HelpBook::addLine(const std::string& line, std::string* section, std::string* why)
{
    if (line.starts_with("# "))
    {
        *section = Text::sanitizeUtf8(Text::trimmed(line.substr(2)));

        return true;
    }

    if (!HelpLinks::validName(line))
    {
        *why = "the contents have a line that is neither a section nor an article: " + Text::sanitizeUtf8(line);

        return false;
    }

    if (section->empty() || find(line) || m_topics.size() >= kMaxTopics)
    {
        *why = section->empty() ? line + " stands before the first section"
               : find(line)     ? line + " is in the contents twice"
                                : "the contents have too many articles";

        return false;
    }

    m_topics.push_back(
    {
        .name = line,
        .title = {},
        .section = *section,
        .text = {}
    });
    return true;
}

bool HelpBook::readTopic(const Reader& reader, HelpTopic& topic, std::string* why) const
{
    const auto file = reader(topic.name + ".md");

    if (!file || file->size() > kMaxFile || Text::sanitizeUtf8(*file) != *file)
    {
        *why = topic.name + ": there is no such article, it is too long, or it isn't UTF-8";

        return false;
    }

    const std::size_t end = file->find('\n');

    topic.title = Text::trimmed(std::string_view(*file).substr(0, end));

    if (!topic.title.starts_with("# ") || topic.title.size() < 3 || end == std::string::npos)
    {
        *why = topic.name + ": the first line has to be \"# Title\", with the text below it";

        return false;
    }

    topic.title.erase(0, 2);
    topic.text = Text::trimmed(std::string_view(*file).substr(end));
    return true;
}

bool HelpBook::checkLinks(const HelpTopic& topic, std::string* why) const
{
    for (const HelpLinks::Link& link : HelpLinks::of(topic.text))
    {
        const bool good = link.picture ? !HelpLinks::picture(link.target).empty()
                                       : HelpLinks::web(link.target) || find(HelpLinks::topic(link.target));
        if (!good)
        {
            *why = topic.name + ": it points at what isn't there: " + link.target;

            return false;
        }
    }

    return true;
}

} // namespace updraft::help
