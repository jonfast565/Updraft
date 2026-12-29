#include "updraft/help_book/ChmProject.h"

#include "updraft/help_book/HelpPage.h"

#include <algorithm>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::help_book
{

namespace
{

constexpr std::string_view kOpen = "<!DOCTYPE HTML PUBLIC \"-//IETF//DTD HTML//EN\">\n<html><body>\n<ul>\n";
constexpr std::string_view kClose = "</ul>\n</body></html>\n";

}

std::string ChmProject::entry(std::string_view title, std::string_view file)
{
    std::string line =
        "<li><object type=\"text/sitemap\"><param name=\"Name\" value=\"" + HelpPage::escaped(title) + "\">";

    if (!file.empty())
    {
        line.append("<param name=\"Local\" value=\"").append(file).append("\">");
    }

    return line + "</object>\n";
}

std::string ChmProject::contents(const help::HelpBook& book)
{
    std::string out(kOpen);

    std::string section;
    for (const help::HelpTopic& topic : book.topics())
    {
        if (topic.section != section)
        {
            out += (section.empty() ? "" : "</ul>\n") + entry(topic.section, {}) + "<ul>\n";
            section = topic.section;
        }

        out += entry(topic.title, HelpPage::file(topic.name));
    }

    return out.append("</ul>\n").append(kClose);
}

std::string ChmProject::index(const help::HelpBook& book)
{
    std::vector<std::pair<std::string, std::string>> titles;

    for (const help::HelpTopic& topic : book.topics())
    {
        titles.emplace_back(topic.title, HelpPage::file(topic.name));
    }

    std::ranges::sort(titles);

    std::string out(kOpen);

    for (const auto& [title, file] : titles)
    {
        out += entry(title, file);
    }

    return out.append(kClose);
}

WebBook::Files ChmProject::files(const help::HelpBook& book, const WebBook::Files& pages,
                                 const std::vector<std::string>& pictures)
{
    std::string project =
        "[OPTIONS]\nCompatibility=1.1 or later\nCompiled file=Updraft.chm\nContents file=Updraft.hhc\n"
        "Default Window=main\nDefault topic=index.html\nDisplay compile progress=No\nFull-text search=Yes\n"
        "Index file=Updraft.hhk\nLanguage=0x409 English (United States)\nTitle=Updraft Help\n\n"
        "[WINDOWS]\nmain=\"Updraft Help\",\"Updraft.hhc\",\"Updraft.hhk\",\"index.html\",\"index.html\",,,,,0x63520,,"
        "0x387e,,,,,,,,0\n\n[FILES]\n";

    for (const auto& [name, text] : pages)
    {
        project += name + '\n';
    }

    for (const std::string& picture : pictures)
    {
        project += "pictures/" + picture + '\n';
    }

    return { { kProject, project }, { "Updraft.hhc", contents(book) }, { "Updraft.hhk", index(book) } };
}

} // namespace updraft::help_book
