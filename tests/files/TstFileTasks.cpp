// What may be touched, and every operation on files with what can go wrong in it
#include "Ground.h"
#include "Pipe.h"

#include "support/Test.h"
#include "updraft/files/Names.h"

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace updraft;
using namespace updraft::files;
using Kind = Operation::Kind;
using Turn = Task::Turn;
using Use = Reach::Use;

class TstFileTasks
{
public:
    void namesArePlain();
    void anOperationSaysWhatIsWrong();
    void ownFoldersAreNeverReached();
    void onlyListedFolders();
    void whatTheSystemStandsOnStays();
    void linksAreShownAndNotFollowed();
    void noLinkLeadsOutOfAListedFolder();
    void anOperationStaysInItsFolder();
    void copiesAndMoves();
    void nothingIsReplacedUnasked();
    void deletesOnlyWhatItMay();
    void makesAndRenames();
    void travels();
    void travelsOnAfterABreak();
    void aWrongHashLeavesNothing();
    void onlyWhatWasAnnouncedArrives();
    void limitsOfSize();
    void permissionsStay();

private:
    // Both ends in turn, until one of them is done or nothing moves.
    static std::pair<Turn, Turn> both(Task& get, Task& send)
    {
        Turn a = Turn::More;
        Turn b = Turn::More;

        const auto open = [](Turn t)
        {
            return t == Turn::More || t == Turn::Later;
        };

        for (int i = 0; i < 100'000 && open(b); ++i)
        {
            a = open(a) ? get.run() : a;
            b = send.run();
        }

        for (int i = 0; i < 100 && a == Turn::Later; ++i)
        {
            a = get.run();
        }

        return { a, b };
    }
};

void TstFileTasks::namesArePlain()
{
    CHECK(Names::part("report 1.pdf"));
    CHECK(Names::part("\xc3\xbc.txt"));

    for (const char* bad : { "", ".", "..", "a/b", "a\nb", "\xff" })
    {
        CHECK_FALSE(Names::part(bad));
    }

    CHECK(Names::absolute("/"));
    CHECK(Names::absolute("C:/Windows"));

    for (const char* bad : { "", "a", "/a/", "/a//b", "/a/../b", "C:a", "C:", "//host/share" })
    {
        CHECK_FALSE(Names::absolute(bad));
    }

    for (const char* bad : { "con", "CON.txt", "nul .x", "a:b", "a.", "a ", "a\\b", "com1", "lpt9.log" })
    {
        CHECK_FALSE(Names::windowsPart(bad));
        CHECK(Names::windowsPart(Names::tame(bad)));
    }

    CHECK(Names::windowsPart("common"));
    CHECK(Names::tame("../../x") == ".._.._x");
    CHECK(Names::folderOf("/a") == "/");
    CHECK(Names::folderOf("/").empty());
    CHECK(Names::folderOf("C:/a") == "C:/");
    CHECK(Names::folderOf("C:/").empty());
    CHECK(Names::folderOf("/a/b") == "/a");
    CHECK(Names::touch("/a/B", "/A/b/c"));
    CHECK_FALSE(Names::touch("/a/b", "/a/bc"));
    CHECK(Names::holds("/", "/a"));
}

void TstFileTasks::anOperationSaysWhatIsWrong()
{
    std::string why;

    const auto read = [&](const char* text)
    {
        return Operation::read(*base::Json::parse(text), &why).has_value();
    };

    CHECK(read(R"({"kind":"copy","paths":["/a"],"to":"/b","replace":true})"));
    CHECK(read(R"({"kind":"send","paths":["a"],"to":"/b","bytes":5})"));
    CHECK_FALSE(read(R"({"kind":"copy","paths":["/a"]})"));
    CHECK_FALSE(read(R"({"kind":"copy","paths":[],"to":"/b"})"));
    CHECK_FALSE(read(R"({"kind":"send","paths":["../a"],"to":"/b"})"));
    CHECK_FALSE(read(R"({"kind":"delete","paths":["/"]})"));
    CHECK_FALSE(read(R"({"kind":"delete","paths":["/a"],"to":"/b"})"));
    CHECK_FALSE(read(R"({"kind":"rename","paths":["/a"],"to":"/b"})"));
    CHECK_FALSE(read(R"({"kind":"get","paths":["/a"],"more":1})"));
    CHECK_FALSE(read(R"({"kind":"burn","paths":["/a"]})"));
    CHECK_FALSE(read(R"({"kind":"get","paths":[1]})"));
    CHECK_FALSE(read(R"([])"));

    Operation op;
    op.kind = Kind::Move;
    op.paths = { "/a", "/b" };
    op.to = "/c";
    op.replace = true;

    CHECK(Operation::read(op.toJson(), &why)->toJson() == op.toJson());
}

void TstFileTasks::ownFoldersAreNeverReached()
{
    Ground g;

    g.file("state/key", "secret");
    g.file("other/a", "1");
    g.limit({}, { g.at("state") });

    CHECK(g.reach->refusal(g.at("state/key"), Use::Look) == "own");
    CHECK(g.reach->refusal(g.at("state"), Use::Look) == "own");
    CHECK(g.reach->refusal(g.at("STATE/key"), Use::Look) == "own");
    CHECK(g.reach->refusal(g.at("state/new"), Use::Write) == "own");
    CHECK(g.reach->refusal(g.at("other/a"), Use::Look).empty());
    CHECK(g.reach->refusal(g.root, Use::Uproot) == "own");
    CHECK(g.reach->refusal(g.root, Use::Look).empty());

    // what holds it can't be copied, moved or deleted either
    CHECK(g.run(g.op(Kind::Copy, { "." }, g.at("other"))) != "");

    Operation all;
    all.kind = Kind::Copy;
    all.paths = { g.root };
    all.to = g.dir.path() + "/other";

    CHECK(g.run(all) == "own");
    CHECK_FALSE(g.has("other/" + Names::last(g.root)));

    all.kind = Kind::Delete;
    all.to.clear();
    CHECK(g.run(all) == "own");
    CHECK(g.text("other/a") == "1");

#ifndef _WIN32
    // another name for it
    REQUIRE(::symlink(g.at("state").c_str(), g.at("other/way").c_str()) == 0);

    std::vector<Entry> entries;

    CHECK(g.disk->list(g.at("other/way"), &entries) == "link");
    CHECK_FALSE(g.run(g.op(Kind::Get, { "other/way/key" })).empty());
#endif
}

void TstFileTasks::onlyListedFolders()
{
    Ground g;

    g.file("open/a", "1");
    g.file("closed/b", "2");
    g.limit({ g.at("open") });

    CHECK(g.reach->refusal(g.at("open/a"), Use::Look).empty());
    CHECK(g.reach->refusal(g.at("open/new/deep"), Use::Write).empty());
    CHECK(g.reach->refusal(g.at("closed/b"), Use::Look) == "not-listed");
    CHECK(g.reach->refusal(g.at("opener"), Use::Look) == "not-listed");
    CHECK(g.reach->refusal(g.root, Use::Look) == "not-listed");
    REQUIRE(g.reach->roots().size() == 1);
    CHECK(g.reach->roots()[0].name == g.at("open"));
    CHECK(g.run(g.op(Kind::Copy, { "closed/b" }, g.at("open"))) == "not-listed");
    CHECK(g.run(g.op(Kind::Copy, { "open/a" }, g.at("closed"))) == "not-listed");
    CHECK(g.run(g.op(Kind::Rename, { "open" }, "closed2")) == "not-listed");

    // one that isn't there doesn't open anything
    g.limit({ g.at("nowhere") });
    CHECK(g.reach->refusal(g.at("open/a"), Use::Look) == "not-listed");
}

void TstFileTasks::whatTheSystemStandsOnStays()
{
    Ground g;

    for (const std::string& path : g.disk->fixed())
    {
        CHECK_MESSAGE(g.reach->refusal(path, Use::Uproot) != "", path);
        CHECK_MESSAGE(g.reach->refusal(path + "/updraft-new", Use::Write) == "", path);
    }

    const auto roots = g.reach->roots();

    REQUIRE_FALSE(roots.empty());

    for (const Entry& e : roots)
    {
        CHECK_FALSE(g.reach->refusal(e.name, Use::Uproot).empty());
    }
}

void TstFileTasks::linksAreShownAndNotFollowed()
{
#ifdef _WIN32
    UPDRAFT_SKIP("links need a right on Windows");
#else
    Ground g;

    g.file("a/one", "1");
    g.file("out/secret", "2");
    REQUIRE(::symlink(g.at("out").c_str(), g.at("a/way").c_str()) == 0);
    REQUIRE(::symlink(g.at("out/secret").c_str(), g.at("a/file").c_str()) == 0);
    REQUIRE(::mkfifo(g.at("a/pipe").c_str(), 0600) == 0);

    Entry e;

    REQUIRE(g.disk->look(g.at("a/way"), &e).empty());
    CHECK(e.kind == Entry::Kind::Link);
    CHECK(e.target == g.at("out"));

    std::string why;

    CHECK_FALSE(g.disk->open(g.at("a/file"), &why));
    CHECK(why == "link");
    CHECK_FALSE(g.disk->open(g.at("a/way/secret"), &why));
    CHECK(why == "link");
    CHECK_FALSE(g.disk->open(g.at("a/pipe"), &why));
    CHECK(why == "special");
    CHECK_FALSE(g.disk->fill(g.at("a/way/new"), false, &why));
    CHECK_FALSE(g.disk->open(g.at("a/none"), &why));
    CHECK(why == "gone");

    // a copy leaves them out and says how many
    g.folder("b");
    CHECK(g.run(g.op(Kind::Copy, { "a" }, g.at("b"))).empty());
    CHECK(g.last->progress().left == 3);
    CHECK(g.text("b/a/one") == "1");
    CHECK_FALSE(g.has("b/a/way"));

    // deleting takes the link, not what it leads to
    CHECK(g.run(g.op(Kind::Delete, { "a" })).empty());
    CHECK_FALSE(g.has("a"));
    CHECK(g.text("out/secret") == "2");
#endif
}

void TstFileTasks::noLinkLeadsOutOfAListedFolder()
{
#ifdef _WIN32
    UPDRAFT_SKIP("links need a right on Windows");
#else
    Ground g;

    g.file("open/a", "1");
    g.file("closed/b", "2");
    REQUIRE(::symlink(g.at("closed").c_str(), g.at("open/way").c_str()) == 0);
    REQUIRE(::symlink(g.at("open").c_str(), g.at("other").c_str()) == 0);
    g.limit({ g.at("open") });

    CHECK(g.reach->refusal(g.at("open/way"), Use::Look).empty()); // it is shown
    CHECK(g.reach->refusal(g.at("open/way"), Use::Enter) == "link");
    CHECK(g.reach->refusal(g.at("open/way/b"), Use::Look) == "link");
    CHECK(g.reach->refusal(g.at("open/way/new"), Use::Write) == "link");
    CHECK(g.reach->refusal(g.at("open"), Use::Enter).empty());
    CHECK(g.reach->refusal(g.at("open/new"), Use::Enter).empty());

    // the listed one may itself be a link: its owner named it
    g.limit({ g.at("other") });
    CHECK(g.reach->refusal(g.at("other/a"), Use::Look).empty());
    CHECK(g.reach->refusal(g.at("other"), Use::Enter).empty());

    std::string why;

    CHECK_FALSE(g.disk->open(g.at("other/way/b"), &why)); // the disk itself says it there
    CHECK(why == "link");
#endif
}

void TstFileTasks::anOperationStaysInItsFolder()
{
    Ground g;

    g.file("open/a", "1");
    g.file("closed/b", "2");

    const std::shared_ptr<const Reach> all = std::make_shared<const Reach>(
        *g.disk, std::vector<std::string>(), std::vector<std::string>{ g.at("open/own") });
    Operation op;

    CHECK(Reach::of(op, *g.disk, {}, all) == all);
    op.within = g.at("open");

    const auto one = Reach::of(op, *g.disk, { g.at("open/own") }, all);

    CHECK(one->refusal(g.at("open/a"), Use::Look).empty());
    CHECK(one->refusal(g.at("closed/b"), Use::Look) == "not-listed");
    CHECK(one->refusal(g.at("open/own"), Use::Write) == "own"); // never, whatever folder was named
}

void TstFileTasks::copiesAndMoves()
{
    Ground g;
    const std::string large(3'500'000, 'x');

    g.file("from/a.bin", large);
    g.file("from/deep/b", "b");
    g.file("from/empty", "");
    g.folder("from/nothing");
    g.folder("to");

    REQUIRE(g.run(g.op(Kind::Copy, { "from" }, g.at("to"))).empty());
    CHECK(g.text("to/from/a.bin") == large);
    CHECK(g.text("to/from/deep/b") == "b");
    CHECK(g.text("to/from/empty").empty());
    CHECK(g.has("to/from/nothing"));
    CHECK(g.last->progress().items == 6);
    CHECK(g.last->progress().bytes == large.size() + 1);
    CHECK(g.last->progress().half.empty());

    Entry before;
    Entry after;

    g.disk->look(g.at("from/a.bin"), &before);
    g.disk->look(g.at("to/from/a.bin"), &after);
    CHECK(before.changed == after.changed);

    CHECK(g.run(g.op(Kind::Copy, { "from" }, g.at("from/deep"))) == "into-itself");
    CHECK(g.run(g.op(Kind::Move, { "from" }, g.at("from/deep"))) == "into-itself");
    CHECK(g.run(g.op(Kind::Move, { "from/a.bin", "from/deep" }, g.at("to"))).empty());
    CHECK(g.text("to/a.bin") == large);
    CHECK(g.text("to/deep/b") == "b");
    CHECK_FALSE(g.has("from/a.bin"));
    CHECK(g.run(g.op(Kind::Copy, { "gone" }, g.at("to"))) == "gone");

    // over what is there: copied, and then gone from where it was
    g.file("from/a.bin", "new");
    CHECK(g.run(g.op(Kind::Move, { "from/a.bin" }, g.at("to"), true)).empty());
    CHECK(g.text("to/a.bin") == "new");
    CHECK_FALSE(g.has("from/a.bin"));
}

void TstFileTasks::nothingIsReplacedUnasked()
{
    Ground g;

    g.file("from/a", "new");
    g.file("from/b", "b");
    g.file("to/a", "old");

    CHECK(g.run(g.op(Kind::Copy, { "from/a", "from/b" }, g.at("to"))) == "exists");
    CHECK(g.last->detail() == g.at("from/a"));
    CHECK(g.text("to/a") == "old");
    CHECK(g.text("to/b") == "b");
    CHECK(g.count("to") == 2);

    CHECK(g.run(g.op(Kind::Move, { "from/a" }, g.at("to"))) == "exists");
    CHECK(g.text("from/a") == "new");
    CHECK(g.run(g.op(Kind::Copy, { "from/a" }, g.at("to"), true)).empty());
    CHECK(g.text("to/a") == "new");
    CHECK(g.run(g.op(Kind::Copy, { "from/a" }, g.at("from"), true)) == "same");
    CHECK(g.text("from/a") == "new");
}

void TstFileTasks::deletesOnlyWhatItMay()
{
    Ground g;

    g.file("a/b/c/d", "1");
    g.file("a/keys/k", "2");
    g.file("keep", "3");
    g.limit({}, { g.at("a/keys") });
    CHECK(g.run(g.op(Kind::Delete, { "a/b", "a" })) == "own");
    CHECK(g.text("a/b/c/d") == "1");
    CHECK(g.run(g.op(Kind::Delete, { "a/b" })).empty());
    CHECK_FALSE(g.has("a/b"));
    CHECK(g.text("a/keys/k") == "2");
    CHECK(g.text("keep") == "3");
    CHECK(g.run(g.op(Kind::Delete, { "a/b" })) == "gone");
}

void TstFileTasks::makesAndRenames()
{
    Ground g;

    CHECK(g.run(g.op(Kind::MakeFolder, { "new" })).empty());
    CHECK(g.run(g.op(Kind::MakeFolder, { "new" })) == "exists");
    g.file("new/a", "1");
    g.file("new/b", "2");
    CHECK(g.run(g.op(Kind::Rename, { "new/a" }, "b")) == "exists");
    CHECK(g.run(g.op(Kind::Rename, { "new/a" }, "c")).empty());
    CHECK(g.text("new/c") == "1");
    CHECK(g.text("new/b") == "2");
    CHECK(g.run(g.op(Kind::Rename, { "new" }, "newer")).empty());
    CHECK(g.text("newer/b") == "2");

    if (g.disk->sameLetters())
    {
        CHECK(g.run(g.op(Kind::Rename, { "newer/b" }, "B")).empty());
        CHECK(g.text("newer/B") == "2");
    }
}

void TstFileTasks::travels()
{
    Ground g;
    Pipe pipe;
    const std::string large(1'000'003, 'y');

    g.file("from/a", large);
    g.file("from/d/b", "b");
    g.file("from/none", "");
    g.folder("to");

    auto get = Task::make(g.around(&pipe), g.op(Kind::Get, { "from" }), false);
    auto send = Task::make(g.around(&pipe), g.op(Kind::Send, { "from" }, g.at("to")), false);
    const auto [a, b] = both(*get, *send);

    CHECK(a == Turn::Done);
    CHECK(b == Turn::Done);
    CHECK(get->code().empty());
    CHECK(send->code().empty());
    CHECK(g.text("to/from/a") == large);
    CHECK(g.text("to/from/d/b") == "b");
    CHECK(g.text("to/from/none").empty());
    CHECK(g.count("to/from") == 3);
    CHECK(get->progress().bytes == send->progress().bytes);
    CHECK(send->progress().items == 5);
}

void TstFileTasks::travelsOnAfterABreak()
{
    Ground g;
    Pipe pipe;
    std::string large;

    for (int i = 0; i < 300'000; ++i)
    {
        large += std::to_string(i);
    }

    g.file("a", "first");
    g.file("large", large);
    g.folder("to");

    auto get = Task::make(g.around(&pipe), g.op(Kind::Get, { "a", "large" }), false);
    auto send = Task::make(g.around(&pipe), g.op(Kind::Send, { "a", "large" }, g.at("to")), false);

    pipe.breakAfter = 7;
    CHECK(both(*get, *send).second == Turn::Away);
    CHECK_FALSE(send->progress().half.empty());
    CHECK(g.text("to/a") == "first");
    CHECK_FALSE(g.has("to/large"));
    send.reset();

    pipe.breakAfter = -1;
    pipe.stand = {};
    get = Task::make(g.around(&pipe), g.op(Kind::Get, { "a", "large" }), true);
    send = Task::make(g.around(&pipe), g.op(Kind::Send, { "a", "large" }, g.at("to")), true);
    CHECK(both(*get, *send).second == Turn::Done);
    CHECK(send->code() == "");
    CHECK(pipe.lastFrom == 1);
    CHECK(pipe.lastAt > 0);
    CHECK(g.text("to/large") == large);
    CHECK(g.count("to") == 2);

    // and one that isn't wanted any more leaves nothing
    pipe.stand = {};
    pipe.breakAfter = 3;
    get = Task::make(g.around(&pipe), g.op(Kind::Get, { "large" }), false);
    send = Task::make(g.around(&pipe), g.op(Kind::Send, { "large" }, g.at("to"), true), false);
    CHECK(both(*get, *send).second == Turn::Away);
    CHECK(g.count("to") == 3);
    send->drop();
    CHECK(g.count("to") == 2);
    CHECK(g.text("to/large") == large);
}

void TstFileTasks::aWrongHashLeavesNothing()
{
    Ground g;
    Pipe pipe;
    pipe.spoil = true;

    g.file("a", "text");
    g.file("to/a", "old");

    auto get = Task::make(g.around(&pipe), g.op(Kind::Get, { "a" }), false);
    auto send = Task::make(g.around(&pipe), g.op(Kind::Send, { "a" }, g.at("to"), true), false);

    CHECK(both(*get, *send).second == Turn::Done);
    CHECK(send->code() == "hash");
    CHECK(g.text("to/a") == "old");
    CHECK(g.count("to") == 1);
}

void TstFileTasks::onlyWhatWasAnnouncedArrives()
{
    Ground g;

    g.folder("to");

    const std::vector<std::vector<Item>> lies
    {
        { { "b", false, 1, 0 } },
        { { "a/../../b", false, 1, 0 } },
        { { "a/b", false, 1, 0 } },
        { { "a", false, 1, 0 }, { "a", false, 1, 0 } },
        { { "a", true, 0, 0 }, { "a/b/c", false, 1, 0 } },
        { { "a", false, 1, 0 }, { "a/b", false, 1, 0 } },
    };

    for (const auto& lie : lies)
    {
        Pipe pipe;
        pipe.stand.items = lie;
        pipe.stand.offered = true;

        auto send = Task::make(g.around(&pipe), g.op(Kind::Send, { "a" }, g.at("to")), false);

        CHECK(send->run() == Turn::Done);
        CHECK(send->code() == "protocol");
        CHECK(g.count("to") == 0);
    }

    // more than it said it would be
    Pipe pipe;

    pipe.stand.items =
    {
        {
            "a",
            false,
            1,
            0
        }
    };

    pipe.stand.offered = true;

    auto send = Task::make(g.around(&pipe), g.op(Kind::Send, { "a" }, g.at("to")), false);

    REQUIRE(send->run() == Turn::More);
    REQUIRE(send->run() == Turn::More);
    pipe.stand.asked = false;
    pipe.stand.pieces.push_back({ 0, "12345", true, {}, {} });

    Turn t = Turn::More;
    while (t == Turn::More)
    {
        t = send->run();
    }

    CHECK(send->code() == "protocol");
    CHECK(g.count("to") == 0);
}

void TstFileTasks::limitsOfSize()
{
    Ground g;

    g.file("a", "12345");
    g.folder("to");

    auto copy = Task::make(g.around(nullptr, 4), g.op(Kind::Copy, { "a" }, g.at("to")), false);

    while (copy->run() != Turn::Done)
    {
    }

    CHECK(copy->code() == "size");

    Pipe pipe;

    pipe.stand.items =
    {
        {
            "a",
            false,
            std::uint64_t(1) << 60,
            0
        }
    };

    pipe.stand.offered = true;

    auto send = Task::make(g.around(&pipe), g.op(Kind::Send, { "a" }, g.at("to")), false);

    CHECK(send->run() == Turn::Done);
    CHECK(send->code() == "disk");
}

void TstFileTasks::permissionsStay()
{
#ifdef _WIN32
    UPDRAFT_SKIP("Windows keeps them by replacing the file");
#else
    Ground g;

    const auto mode = [&](const std::string& name)
    {
        struct stat st{};

        ::stat(g.at(name).c_str(), &st);
        return int(st.st_mode & 07777);
    };

    g.file("run", "1");
    g.file("to/old", "2");
    g.file("old", "3");
    ::chmod(g.at("run").c_str(), 04755);
    ::chmod(g.at("to/old").c_str(), 0640);

    CHECK(g.run(g.op(Kind::Copy, { "run", "old" }, g.at("to"), true)).empty());
    CHECK(mode("to/run") == 0755); // never the right to act as somebody
    CHECK(mode("to/old") == 0640);

    // what comes from elsewhere can't be run
    Pipe pipe;
    auto get = Task::make(g.around(&pipe), g.op(Kind::Get, { "run" }), false);
    auto send = Task::make(g.around(&pipe), g.op(Kind::Send, { "run" }, g.root + "/new"), false);

    g.folder("new");
    CHECK(both(*get, *send).second == Turn::Done);
    CHECK(mode("new/run") == 0644);
#endif
}

UPDRAFT_CASE(TstFileTasks, namesArePlain)
UPDRAFT_CASE(TstFileTasks, anOperationSaysWhatIsWrong)
UPDRAFT_CASE(TstFileTasks, ownFoldersAreNeverReached)
UPDRAFT_CASE(TstFileTasks, onlyListedFolders)
UPDRAFT_CASE(TstFileTasks, whatTheSystemStandsOnStays)
UPDRAFT_CASE(TstFileTasks, linksAreShownAndNotFollowed)
UPDRAFT_CASE(TstFileTasks, noLinkLeadsOutOfAListedFolder)
UPDRAFT_CASE(TstFileTasks, anOperationStaysInItsFolder)
UPDRAFT_CASE(TstFileTasks, copiesAndMoves)
UPDRAFT_CASE(TstFileTasks, nothingIsReplacedUnasked)
UPDRAFT_CASE(TstFileTasks, deletesOnlyWhatItMay)
UPDRAFT_CASE(TstFileTasks, makesAndRenames)
UPDRAFT_CASE(TstFileTasks, travels)
UPDRAFT_CASE(TstFileTasks, travelsOnAfterABreak)
UPDRAFT_CASE(TstFileTasks, aWrongHashLeavesNothing)
UPDRAFT_CASE(TstFileTasks, onlyWhatWasAnnouncedArrives)
UPDRAFT_CASE(TstFileTasks, limitsOfSize)
UPDRAFT_CASE(TstFileTasks, permissionsStay)
