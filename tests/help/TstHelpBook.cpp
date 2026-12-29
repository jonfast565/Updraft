// The help's own files, and how contents, articles and links are read and searched. Broken ones are refused whole, with
// the reason.
#include "support/Random.h"
#include "support/Test.h"
#include "updraft/help/HelpBook.h"
#include "updraft/help/HelpLinks.h"
#include "updraft/help/HelpPages.h"
#include "updraft/help/HelpSearch.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>

using namespace updraft;
using namespace updraft::help;

class TstHelpBook
{
public:
    using Files = std::map<std::string, std::string>;

    static std::optional<HelpBook> read(const Files& files, std::string* why)
    {
        const auto reader = [&files](const std::string& file) -> std::optional<std::string>
        {
            const auto it = files.find(file);

            return it == files.end() ? std::nullopt : std::optional(it->second);
        };

        return HelpBook::read(reader, why);
    }

    static std::optional<std::string> ours(const std::string& file)
    {
        std::ifstream in(std::filesystem::path(UPDRAFT_SOURCE_DIR) / "help" / file, std::ios::binary);
        std::stringstream text;

        text << in.rdbuf();
        return in ? std::optional(text.str()) : std::nullopt;
    }

    static Files small()
    {
        return
        {
            { "contents.txt", "# Start\nfirst\nsecond\n\n# More\nthird\n" },
            {
                "first.md",
                "# Add a machine\n\nSee [the second](help:second) and ![the window](pictures/one.png).\n"
            },
            {
                "second.md",
                "# Codes\n\n## Add one\n\nPress **Add a machine…** and read the [guide](https://example.org).\n"
            },
            { "third.md", "# Alerts\n\nA mail is sent.\n" }
        };
    }

    void ourOwnBookIsWhole()
    {
        std::string why;
        const auto book = HelpBook::read(&TstHelpBook::ours, &why);

        REQUIRE_MESSAGE(book, why);

        for (const HelpPages::Page& page : HelpPages::all())
        {
            CHECK_MESSAGE(book->find(page.topic), (std::string(page.page) + " → " + page.topic));
        }

        CHECK(book->find(HelpPages::kFirst));
        CHECK(HelpPages::topicOf("no.such.page") == HelpPages::kFirst);

        for (const HelpTopic& topic : book->topics())
        {
            for (const HelpLinks::Link& link : HelpLinks::of(topic.text))
            {
                CHECK_MESSAGE((!link.picture || ours(link.target)), (topic.name + ": " + link.target));
            }
        }
    }

    void theOrderIsTheContents()
    {
        std::string why;
        const auto book = read(small(), &why);

        REQUIRE_MESSAGE(book, why);
        REQUIRE(book->topics().size() == 3);
        CHECK(book->topics()[0].title == "Add a machine");
        CHECK(book->topics()[1].section == "Start");
        CHECK(book->topics()[2].section == "More");
        CHECK(!book->find("fourth"));
    }

    void brokenOnesAreRefused()
    {
        const std::vector<std::pair<Files, std::string>> broken =
        {
            {
                {},
                "can't be read"
            },
            {
                { { "contents.txt", "" } },
                "empty"
            },
            {
                { { "contents.txt", "first\n" } },
                "before the first section"
            },
            {
                { { "contents.txt", "# A\nfirst\nfirst\n" } },
                "twice"
            },
            {
                { { "contents.txt", "# A\n../etc/passwd\n" } },
                "neither"
            },
            {
                { { "contents.txt", "# A\nfirst\n" } },
                "no such article"
            },
            {
                { { "contents.txt", "# A\nfirst\n" }, { "first.md", "No title\n\nText" } },
                "first line"
            },
            {
                { { "contents.txt", "# A\nfirst\n" }, { "first.md", "# T\n\n\xff" } },
                "UTF-8"
            },
            {
                { { "contents.txt", "# A\nfirst\n" }, { "first.md", "# T\n\n[x](help:gone)" } },
                "help:gone"
            },
            {
                { { "contents.txt", "# A\nfirst\n" }, { "first.md", "# T\n\n![x](../secret.png)" } },
                "secret"
            },
            {
                { { "contents.txt", "# A\nfirst\n" }, { "first.md", "# T\n\n[x](http://example.org)" } },
                "http:"
            },
        };

        for (const auto& [files, reason] : broken)
        {
            std::string why;

            CHECK(!read(files, &why));
            CHECK_MESSAGE(why.find(reason) != std::string::npos, why);
        }
    }

    void theTitleCountsMost()
    {
        std::string why;
        const auto book = read(small(), &why);

        REQUIRE(book);

        const auto hits = HelpSearch::find(*book, "  ADD   machine ");

        REQUIRE(hits.size() == 2);
        CHECK(hits[0].topic->name == "first");
        CHECK(hits[1].topic->name == "second");
        CHECK(hits[1].line == "Press Add a machine… and read the guide.");
        CHECK(HelpSearch::find(*book, "machine mail").empty()); // every word, in one article
        CHECK(HelpSearch::find(*book, "   ").empty());
        CHECK(HelpSearch::find(*book, "example.org").empty()); // an address isn't read
    }

    void mutatedFilesNeverHalfRead()
    {
        test::Random rng(0x4E1F);
        for (int i = 0; i < 3000; ++i)
        {
            Files files = small();
            auto it = files.begin();

            std::advance(it, rng.bounded(4u));

            for (int n = 0; n < 3 && !it->second.empty(); ++n)
            {
                it->second[rng.bounded(std::uint32_t(it->second.size()))] = char(rng.bounded(256u));
            }

            std::string why;
            const auto book = read(files, &why);

            REQUIRE(book.has_value() == why.empty());
            REQUIRE((!book || !book->topics().empty()));

            if (book)
            {
                HelpSearch::find(*book, it->second);
            }
        }
    }
};

UPDRAFT_CASE(TstHelpBook, ourOwnBookIsWhole)
UPDRAFT_CASE(TstHelpBook, theOrderIsTheContents)
UPDRAFT_CASE(TstHelpBook, brokenOnesAreRefused)
UPDRAFT_CASE(TstHelpBook, theTitleCountsMost)
UPDRAFT_CASE(TstHelpBook, mutatedFilesNeverHalfRead)
