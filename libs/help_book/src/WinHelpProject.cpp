#include "updraft/help_book/WinHelpProject.h"

#include "RtfWriter.h"

#include <algorithm>
#include <cstdio>

namespace updraft::help_book
{

namespace
{

constexpr const char* kContents = "contents";

}

// Letters, digits, dots and underscores only.
std::string WinHelpProject::context(std::string_view name)
{
    std::string out(name);

    std::ranges::replace(out, '-', '_');
    return out;
}

// Four footnotes make a topic: its context, its title, the keyword and its place for the buttons << and >>. The line
// that stays when the text scrolls has the title. The compiler takes them in this order only, with nothing before.
std::string WinHelpProject::head(std::string_view context, std::string_view title, int number)
{
    const std::string name = RtfWriter::escaped(title);
    char place[16];

    std::snprintf(place, sizeof place, "help:%03d", number);
    return "${\\footnote " + name + "}\\keepn\\sb60\\sa60\\f0\\b\\fs26 #{\\footnote " + std::string(context) +
           "}K{\\footnote " + name + "}+{\\footnote " + place + "}" + name + "\\par\n";
}

std::string WinHelpProject::contents(const help::HelpBook& book)
{
    std::string out = head(kContents, "Updraft Help", 0);

    for (const help::HelpTopic& topic : book.topics())
    {
        out += "\\pard\\plain\\sb80\\f0\\fs18 {\\uldb " + RtfWriter::escaped(topic.title) + "}{\\v " +
               context(topic.name) + "}\\par\n";
    }

    return out;
}

std::string WinHelpProject::topic(const help::HelpTopic& topic, int number)
{
    return "\\pard\\plain\n\\page\n" + head(context(topic.name), topic.title, number) + RtfWriter::of(topic.text);
}

std::map<std::string, std::string> WinHelpProject::files(const help::HelpBook& book)
{
    std::string rtf = "{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0\\fswiss MS Sans Serif;}}\n" + contents(book);

    int number = 1;
    for (const help::HelpTopic& t : book.topics())
    {
        rtf += topic(t, number++);
    }

    return
    {
        { "Updraft.rtf", rtf + "}\n" },
        {
            kProject, std::string("[OPTIONS]\nTITLE=Updraft Help\nCONTENTS=") + kContents +
                          "\nCOMPRESS=HIGH\n\n[CONFIG]\nBrowseButtons()\n\n[FILES]\nUpdraft.rtf\n"
        }
    };
}

} // namespace updraft::help_book
