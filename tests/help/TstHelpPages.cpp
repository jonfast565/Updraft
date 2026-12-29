// The help as pages for the viewers of macOS and Windows.
#include "support/Test.h"
#include "updraft/help_book/ChmProject.h"
#include "updraft/help_book/HelpPage.h"
#include "updraft/help_book/WinHelpProject.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <set>

using namespace updraft;
using help_book::ChmProject;
using help_book::HelpPage;
using help_book::WebBook;

class TstHelpPages
{
public:
    static help::HelpBook ours(const std::string& folder = "help")
    {
        const auto reader = [&folder](const std::string& file) -> std::optional<std::string>
        {
            std::ifstream in(std::filesystem::path(UPDRAFT_SOURCE_DIR) / folder / file, std::ios::binary);

            return in ? std::optional(std::string(std::istreambuf_iterator<char>(in), {})) : std::nullopt;
        };

        std::string why;
        auto book = help::HelpBook::read(reader, &why);

        REQUIRE_MESSAGE(book, why);
        return *book;
    }

    void anArticle()
    {
        const help::HelpTopic topic
        {
            "codes",
            "Codes & \"more\"",
            "Start",
            "\nMake **one…** here.\n\n## Do it\n\n1. See [the other](help:add-a-machine).\n\n![It](pictures/a.png)\n\n<b>raw</b>\n"
        };

        const std::string page = HelpPage::of(topic);

        const auto has = [&page](std::string_view text)
        {
            CHECK_MESSAGE(page.find(text) != std::string::npos, (std::string(text) + " in " + page));
        };

        has("<title>Codes &amp; &quot;more&quot;</title>");
        has("<a name=\"codes\"></a>"); // where the Mac's viewer opens it
        has("content=\"Make one&#8230; here.\"");
        has("<strong>one&#8230;</strong>");
        has("<a href=\"add-a-machine.html\">the other</a>");
        has("<img src=\"pictures/a.png\"");
        has("&lt;b&gt;raw"); // nothing in an article is markup of its own
    }

    void everyLinkLeadsSomewhere()
    {
        static const std::regex link("(?:href|src)=\"([^\"]+)\"");
        const auto pages = WebBook::pages(ours());

        CHECK(pages.size() > 30);

        for (const auto& [name, text] : pages)
        {
            const auto matches = [](char c)
            {
                return static_cast<unsigned char>(c) < 0x80;
            };

            CHECK_MESSAGE(std::ranges::all_of(text, matches), name);

            for (std::sregex_iterator it(text.begin(), text.end(), link), end; it != end; ++it)
            {
                const std::string to = (*it)[1];
                const bool there = pages.contains(to) || to.starts_with("https://") ||
                                   std::filesystem::exists(std::filesystem::path(UPDRAFT_SOURCE_DIR) / "help" / to);

                CHECK_MESSAGE(there, (name + " → " + to));
            }
        }
    }

    void theProjectNamesEveryFile()
    {
        const auto book = ours();
        const auto pages = WebBook::pages(book);
        const auto project = ChmProject::files(book, pages, { "a.png" });
        const std::string& files = project.at(ChmProject::kProject);

        for (const auto& [name, text] : pages)
        {
            CHECK_MESSAGE(files.find('\n' + name + '\n') != std::string::npos, name);
        }

        CHECK(files.find("\npictures/a.png\n") != std::string::npos);

        for (const char* list : { "Updraft.hhc", "Updraft.hhk" })
        {
            const std::string& text = project.at(list);

            CHECK(std::regex_search(text, std::regex("value=\"add-a-machine\\.html\"")));
            CHECK(text.find("<ul>") != std::string::npos);
        }
    }

    // The compiler for .hlp files says little: each link has to lead to a topic, and nothing may be left open.
    void theBookForOldWindows()
    {
        static const std::regex context("#\\{\\\\footnote ([^}]+)\\}");
        static const std::regex link("\\{\\\\v ([^}]+)\\}");
        const auto book = ours("help/old");
        const std::string rtf = help_book::WinHelpProject::files(book).at("Updraft.rtf");
        std::set<std::string> there;

        for (std::sregex_iterator it(rtf.begin(), rtf.end(), context), end; it != end; ++it)
        {
            there.insert((*it)[1]);
        }

        CHECK(there.size() == book.topics().size() + 1);

        for (std::sregex_iterator it(rtf.begin(), rtf.end(), link), end; it != end; ++it)
        {
            CHECK_MESSAGE(there.contains((*it)[1]), (*it)[1].str());
        }

        CHECK(std::ranges::count(rtf, '{') == std::ranges::count(rtf, '}'));

        const auto matches = [](char c)
        {
            return static_cast<unsigned char>(c) < 0x80;
        };

        CHECK(std::ranges::all_of(rtf, matches));
        CHECK(rtf.find("{\\b Check Now}") != std::string::npos);
    }
};

UPDRAFT_CASE(TstHelpPages, anArticle)
UPDRAFT_CASE(TstHelpPages, theBookForOldWindows)
UPDRAFT_CASE(TstHelpPages, everyLinkLeadsSomewhere)
UPDRAFT_CASE(TstHelpPages, theProjectNamesEveryFile)
