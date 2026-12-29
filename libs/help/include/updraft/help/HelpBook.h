// +--------------------------------------------------------------------------------------------------+
// | File:        HelpBook.h                                                                          |
// | Description: All articles in the order of the contents.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/help/Export.h"
#include "updraft/help/HelpTopic.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::help
{

// All articles in the order of the contents. It is read whole or not at all: an article that isn't there, or a link to
// one, is a mistake in our own files that a test has to find.
class UPDRAFT_HELP_EXPORT HelpBook
{
public:
    using Reader = std::function<std::optional<std::string>(const std::string& file)>; // "contents.txt", "a-topic.md"
    static constexpr std::size_t kMaxFile = 64 * 1024;
    static constexpr std::size_t kMaxTopics = 200;

    static std::optional<HelpBook> read(const Reader& reader, std::string* why);

    const std::vector<HelpTopic>& topics() const { return m_topics; }

    const HelpTopic* find(std::string_view name) const; // null without it

private:
    bool readContents(const std::string& contents, std::string* why);
    bool addLine(const std::string& line, std::string* section, std::string* why);
    bool readTopic(const Reader& reader, HelpTopic& topic, std::string* why) const;
    bool checkLinks(const HelpTopic& topic, std::string* why) const;
    std::vector<HelpTopic> m_topics;
};

} // namespace updraft::help
