#include "updraft/help_book/WebBook.h"

#include "updraft/help_book/HelpPage.h"

namespace updraft::help_book
{

WebBook::Files WebBook::pages(const help::HelpBook& book)
{
    Files files
    {
        { "index.html", front(book) },
        { "help.css", HelpPage::style() }
    };

    for (const help::HelpTopic& topic : book.topics())
    {
        files[HelpPage::file(topic.name)] = HelpPage::of(topic);
    }

    return files;
}

std::string WebBook::front(const help::HelpBook& book)
{
    std::string list;

    std::string section;
    for (const help::HelpTopic& topic : book.topics())
    {
        if (topic.section != section)
        {
            list += (section.empty() ? "" : "</ul>\n") + ("<h2>" + HelpPage::escaped(topic.section)) + "</h2>\n<ul>\n";
            section = topic.section;
        }

        list += "<li><a href=\"" + HelpPage::file(topic.name) + "\">" + HelpPage::escaped(topic.title) + "</a></li>\n";
    }

    const std::string title = kTitle;

    return HelpPage::around(title, "<meta name=\"AppleTitle\" content=\"" + title + "\">\n",
                            "<h1>" + title + "</h1>\n" + list + "</ul>\n");
}

} // namespace updraft::help_book
