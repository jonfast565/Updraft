// The console at a machine's files over a real relay: looking around, both ways, many at once, breaks and rights
#include "FileRig.h"
#include "HeldDisk.h"

#include "support/Test.h"

#include <set>

using namespace filetest;
using Change = Messages::Change;
using Kind = Operation::Kind;
using State = FileBook::State;
using namespace std::chrono_literals;

class TstFileSession
{
public:
    void looksAround();
    void looksIntoFiles();
    void searchesForNames();
    void searchesBesideALargeFolder();
    void searchesForFolders();
    void pagesOfAFolder();
    void largeFolders();
    void bothWays();
    void manyAtOnce();
    void onlyLooking();
    void goesOnInTheNextSession();
    void goesOnAfterBothRestarted();
    void anotherConsole();
    void whatFailsIsSaid();
    void pausedAndRemoved();
    void aLargeFolderHoldsNothingUp();
    void speed();
};

void TstFileSession::looksAround()
{
    FileRig rig;

    rig.there.file("a/b.txt", "12345");
    rig.there.folder("a/sub");
    rig.there.file("own/key", "x");
    rig.there.limit({}, { rig.there.at("own") });
    REQUIRE_MESSAGE(rig.open(), rig.said());
    CHECK(rig.welcome->change);

    CHECK_FALSE(rig.list("").first.empty());

    const auto [entries, code] = rig.list(rig.there.at("a"));

    CHECK(code.empty());
    REQUIRE(entries.size() == 2);

    const Entry& file = entries[0].name == "b.txt" ? entries[0] : entries[1];

    CHECK(file.size == 5);
    CHECK(file.changed > 0);
    CHECK(rig.list(rig.there.at("own")).second == "own");
    CHECK(rig.list(rig.there.at("none")).second == "gone");
    CHECK(rig.list(rig.there.at("a/b.txt")).second == "not-folder");

    REQUIRE(rig.v->measure({ rig.there.at("a") }) != 0);

    const auto folder = [&]
    {
        return rig.measured.has_value();
    };

    REQUIRE(rig.waitFor(folder));
    CHECK(rig.measured->items == 3);
    CHECK(rig.measured->bytes == 5);
    rig.close();
    CHECK(rig.summary->reason == "ended-by-viewer");
}

void TstFileSession::looksIntoFiles()
{
    FileRig rig;

    const auto inspect = [&](const std::string& path)
    {
        rig.inspected.reset();
        rig.v->inspect(rig.there.at(path));

        const auto folder = [&]
        {
            return rig.inspected.has_value();
        };

        REQUIRE(rig.waitFor(folder));

        return *rig.inspected;
    };

    const auto peek = [&](const std::string& path, std::uint64_t at, std::uint32_t most)
    {
        rig.part.reset();
        rig.v->peek(rig.there.at(path), at, most);

        const auto folder = [&]
        {
            return rig.part.has_value();
        };

        REQUIRE(rig.waitFor(folder));

        return *rig.part;
    };

    rig.there.file("a/b.txt", "0123456789");
    rig.there.file("own/key", "x");
    rig.there.limit({}, { rig.there.at("own") });
    REQUIRE_MESSAGE(rig.open(), rig.said());

    const auto [known, why] = inspect("a/b.txt");

    CHECK(why.empty());
    CHECK(known.entry.size == 10);
    CHECK_FALSE(known.facts.owner.empty());
    CHECK(known.facts.names == 1);
    CHECK(inspect("own/key").second == "own");
    CHECK(inspect("none").second == "gone");

    CHECK(peek("a/b.txt", 0, 4).first.bytes == "0123");
    CHECK(peek("a/b.txt", 8, 4).first.bytes == "89");
    CHECK(peek("a/b.txt", 8, 4).first.size == 10);
    CHECK(peek("a/b.txt", 50, 4).first.bytes.empty());
    CHECK(peek("own/key", 0, 4).second == "own");
    CHECK(peek("own/key", 0, 4).first.bytes.empty());
    CHECK_FALSE(peek("a", 0, 4).second.empty());
}

void TstFileSession::searchesForNames()
{
    FileRig rig;

    const auto find = [&](const std::string& folder, const std::string& text, std::size_t ends)
    {
        rig.searched.clear();
        rig.v->find(rig.there.at(folder), text);

        const auto l1 = [&]
        {
            return rig.searched.size() == ends;
        };

        REQUIRE(rig.waitFor(l1));

        std::set<std::string> names;

        for (const Entry& e : rig.list(rig.there.at(folder), true).first)
        {
            names.insert(e.name);
        }

        return names;
    };

    rig.there.file("a/Report.txt", "1");
    rig.there.file("a/b/c/old report.pdf", "12");
    rig.there.file("a/b/other.txt", "3");
    rig.there.folder("a/reports");
    rig.there.file("a/own/report", "x");
    rig.there.limit({}, { rig.there.at("a/own") });
    REQUIRE_MESSAGE(rig.open(), rig.said());

    CHECK(find("a", "REPORT", 1) == std::set<std::string>{ "Report.txt", "b/c/old report.pdf", "reports" });
    CHECK(rig.searched[0].empty());
    CHECK(rig.looked >= 6);
    CHECK(find("a/b", "report", 1) == std::set<std::string>{ "c/old report.pdf" });
    CHECK(find("a", "nothing like it", 1).empty());
    CHECK(find("a/own", "report", 1).empty());
    CHECK(rig.searched[0] == "own");

    // a new one ends the one before, and the machine answers other things meanwhile
    rig.searched.clear();
    rig.v->find("/", "no file is called that");
    CHECK(rig.list(rig.there.at("a")).first.size() == 4);
    rig.v->find("/", "");

    const auto l2 = [&]
    {
        return rig.searched.size() == 2;
    };

    REQUIRE(rig.waitFor(l2));
    CHECK(rig.searched[0] == "over");
}

// A folder may take minutes to read, and nobody who searches waits for it.
void TstFileSession::searchesBesideALargeFolder()
{
    FileRig rig;

    rig.there.file("a/report.txt", "1");
    rig.there.folder("a/b/reports");
    rig.there.folder("large");

    auto made = std::make_unique<HeldDisk>(std::move(rig.there.disk), rig.there.at("large"));
    HeldDisk* disk = made.get();

    rig.queue.reset();
    rig.there.disk = std::move(made);
    rig.there.limit({});
    rig.startQueue();
    REQUIRE_MESSAGE(rig.open(), rig.said());

    const auto reads = [&]
    {
        return disk->reading();
    };

    const auto over = [&](std::size_t count)
    {
        const auto isSo = [&rig, count]
        {
            return rig.searched.size() >= count;
        };

        return isSo;
    };

    Messages::Page q;

    q.look.folder = rig.there.at("large");
    q.count = 100;

    const std::uint32_t large = rig.v->page(q);

    REQUIRE(rig.waitFor(reads));
    rig.v->find(rig.there.at("a"), "report");
    REQUIRE(rig.waitFor(over(1)));
    CHECK(rig.searched[0].empty());
    CHECK(disk->reading());

    // one that is in such a folder itself ends at once when another takes its place, and the other kind goes on beside
    rig.v->find(rig.there.at("large"), "report", true);
    rig.v->find(rig.there.at("a"), "report");
    REQUIRE(rig.waitFor(over(2)));
    CHECK(rig.searched[1].empty());
    rig.v->find({}, {}, true);
    REQUIRE(rig.waitFor(over(4)));
    CHECK(rig.searched[2] == "over");
    rig.v->measure({ rig.there.at("a") });

    const auto counted = [&]
    {
        return rig.measured.has_value();
    };

    REQUIRE(rig.waitFor(counted));
    CHECK(disk->reading());

    disk->letGo();

    const auto came = [&]
    {
        return rig.paged.contains(large);
    };

    REQUIRE(rig.waitFor(came));
}

// Everywhere that can be reached, each place once, and with whole paths: one that is in another follows it.
void TstFileSession::searchesForFolders()
{
    FileRig rig;

    rig.there.folder("a/log");
    rig.there.folder("a/log/old logs");
    rig.there.folder("a/log 2");
    rig.there.file("a/log.txt", "no folder");
    rig.there.folder("b/c/LOGS");
    rig.there.folder("closed/log");
    rig.there.limit({ rig.there.at("a"), rig.there.at("b"), rig.there.at("b/c") });
    REQUIRE_MESSAGE(rig.open(), rig.said());
    rig.v->find({}, "log", true);

    const auto over = [&]
    {
        return rig.searched.size() == 1;
    };

    REQUIRE(rig.waitFor(over));
    CHECK(rig.searched[0].empty());

    Messages::Page q;

    q.look.found = true;
    q.count = 100;

    CHECK(rig.page(q).first.total == 0); // the other search has nothing to do with it
    q.look.folders = true;

    std::vector<std::string> names;

    for (const Entry& e : rig.page(q).first.items)
    {
        names.push_back(e.name);
    }

    CHECK(names == std::vector<std::string>
    {
        rig.there.at("a/log"), rig.there.at("a/log/old logs"), rig.there.at("a/log 2"), rig.there.at("b/c/LOGS")
    });
}

// Any part of a folder, in any order, without the rest of it.
void TstFileSession::pagesOfAFolder()
{
    FileRig rig;

    for (int i = 0; i < 1200; ++i)
    {
        rig.there.file("many/file" + std::to_string(i) + ".txt", std::string(std::size_t(i % 7), 'x'));
    }

    rig.there.folder("many/sub");
    REQUIRE_MESSAGE(rig.open(), rig.said());

    Messages::Page q;

    q.look.folder = rig.there.at("many");
    q.count = 100;

    const auto first = rig.page(q).first;

    CHECK(first.total == 1201);
    REQUIRE(first.items.size() == 100);
    CHECK(first.items[0].name == "sub");
    CHECK(first.items[3].name == "file2.txt"); // as people count, not "file10"
    q.from = 1200;
    CHECK(rig.page(q).first.items.at(0).name == "file1199.txt");
    q.from = 5000;
    CHECK(rig.page(q).first.items.empty());
    q.from = 0;
    q.near = "file555.txt";

    const auto near = rig.page(q).first;

    CHECK(near.at == 556);
    CHECK(near.from == 500);
    CHECK(near.items.at(56).name == "file555.txt");
    q.near.clear();
    q.look.text = "FILE119";
    CHECK(rig.page(q).first.total == 11);
    q.look.text.clear();
    q.look.folders = true;
    CHECK(rig.page(q).first.total == 1);
    q.look.folders = false;
    q.look.order = files::Look::Order::Size;
    q.look.down = true;
    CHECK(rig.page(q).first.items.at(1).size == 6);

    // what came since is there when the folder is read again
    rig.there.file("many/new", "1");
    CHECK(rig.page(q).first.total == 1201);
    q.fresh = true;
    CHECK(rig.page(q).first.total == 1202);

    rig.v->there({ rig.there.at("many/new"), rig.there.at("many/none") });

    const auto folder = [&]
    {
        return rig.present.has_value();
    };

    REQUIRE(rig.waitFor(folder));
    CHECK(*rig.present == std::vector<std::string>{ rig.there.at("many/new") });
}

void TstFileSession::largeFolders()
{
    FileRig rig;

    rig.there.folder("many");

    for (int i = 0; i < 6000; ++i)
    {
        rig.there.folder("many/" + std::string(150, 'n') + std::to_string(i));
    }

    REQUIRE_MESSAGE(rig.open(), rig.said());
    CHECK(rig.list(rig.there.at("many")).first.size() == 6000);
}

void TstFileSession::bothWays()
{
    FileRig rig;
    const std::string large(3'000'001, 'z');

    rig.there.file("docs/a", large);
    rig.there.file("docs/deep/b", "b");
    rig.here.file("mine/c", large);
    rig.here.file("one", "1");
    rig.here.folder("down");
    rig.there.folder("up");
    REQUIRE_MESSAGE(rig.open(), rig.said());

    CHECK(rig.answer(rig.v->add(rig.there.op(Kind::Get, { "docs" }), { rig.here.at("down") })).empty());
    CHECK(rig.answer(rig.v->add(rig.there.op(Kind::Send, { "mine", "one" }, rig.there.at("up")),
                                { rig.here.at("mine"), rig.here.at("one") }))
              .empty());
    REQUIRE_MESSAGE(rig.allOver(), rig.said());

    for (const auto& [number, row] : rig.rows)
    {
        CHECK_MESSAGE(row.state == State::Done, rig.said());
        CHECK(row.by == "Anna");
        CHECK(row.mine);
    }

    UPDRAFT_TRY(rig.here.text("down/docs/a") == large, 5000);
    CHECK(rig.here.text("down/docs/deep/b") == "b");
    CHECK(rig.there.text("up/mine/c") == large);
    CHECK(rig.there.text("up/one") == "1");
    UPDRAFT_TRY(rig.transfers->places(1).size() == 1, 5000);
    CHECK(rig.transfers->places(1).front() == rig.here.at("down/docs"));
}

void TstFileSession::manyAtOnce()
{
    FileRig rig;

    rig.there.folder("up");
    rig.here.folder("down");

    for (int i = 0; i < 60; ++i)
    {
        rig.here.file("f" + std::to_string(i), std::string(std::size_t(i) * 5000, char('a' + i % 26)));
        rig.there.file("g" + std::to_string(i), std::string(std::size_t(i) * 5000, char('a' + i % 26)));
    }

    REQUIRE_MESSAGE(rig.open(), rig.said());

    for (int i = 0; i < 60; ++i)
    {
        const std::string n = std::to_string(i);

        rig.v->add(rig.there.op(Kind::Send, { "f" + n }, rig.there.at("up")), { rig.here.at("f" + n) });
        rig.v->add(rig.there.op(Kind::Get, { "g" + n }), { rig.here.at("down") });
        std::this_thread::sleep_for(5ms);
    }

    const auto folder = [&]
    {
        return rig.rows.size() == 120;
    };

    REQUIRE_MESSAGE(rig.waitFor(folder), rig.said());

    // looking around goes on meanwhile
    CHECK(rig.list(rig.there.root).first.size() >= 60);
    REQUIRE_MESSAGE(rig.allOver(), rig.said());
    UPDRAFT_TRY(rig.here.count("down") == 60, 10'000);
    CHECK(rig.there.count("up") == 60);

    for (int i = 0; i < 60; ++i)
    {
        const std::string n = std::to_string(i);

        CHECK(rig.there.text("up/f" + n) == rig.here.text("f" + n));
        CHECK(rig.here.text("down/g" + n) == rig.there.text("g" + n));
    }
}

void TstFileSession::onlyLooking()
{
    FileRig rig;
    rig.talk.change = false;

    rig.there.file("a", "1");
    rig.here.folder("down");

    Operation others = rig.there.op(Kind::Delete, { "x" });
    others.account = "bert";
    const auto number = rig.queue->add(others);

    rig.queue->pause(number);

    REQUIRE_MESSAGE(rig.open(), rig.said());
    CHECK_FALSE(rig.welcome->change);
    CHECK(rig.answer(rig.v->add(rig.there.op(Kind::Delete, { "a" }))) == "files-change-off");
    CHECK(rig.answer(rig.v->add(rig.there.op(Kind::MakeFolder, { "b" }))) == "files-change-off");
    CHECK(rig.answer(rig.v->alter(number, Change::Remove)) == "files-change-off");
    CHECK(rig.answer(rig.v->add(rig.there.op(Kind::Get, { "a" }), { rig.here.at("down") })).empty());
    UPDRAFT_TRY(rig.here.text("down/a") == "1", 10'000);
    CHECK(rig.there.text("a") == "1");
}

void TstFileSession::goesOnInTheNextSession()
{
    FileRig rig;
    std::string large;

    for (int i = 0; i < 4'000'000; ++i)
    {
        large += std::to_string(i);
    }

    rig.here.file("big", large);
    rig.there.folder("up");
    REQUIRE_MESSAGE(rig.open(), rig.said());
    CHECK(rig.answer(rig.v->add(rig.there.op(Kind::Send, { "big" }, rig.there.at("up")), { rig.here.at("big") }))
              .empty());

    const auto folder = [&]
    {
        return !rig.rows.empty() && rig.rows.begin()->second.progress.bytes > 1'000'000;
    };

    REQUIRE_MESSAGE(rig.waitFor(folder), rig.said());
    rig.close();
    UPDRAFT_TRY(rig.queue->rows().front().state == State::Away, 10'000);

    const auto had = rig.queue->rows().front().progress.bytes;

    REQUIRE(had < large.size());
    REQUIRE_MESSAGE(rig.open(), rig.said());
    REQUIRE_MESSAGE(rig.reaches(State::Done, 60'000), rig.said());
    CHECK(rig.there.text("up/big") == large);
}

void TstFileSession::goesOnAfterBothRestarted()
{
    FileRig rig;
    const std::string large(30'000'000, 'q');

    rig.there.file("big", large);
    rig.here.folder("down");
    REQUIRE_MESSAGE(rig.open(), rig.said());
    CHECK(rig.answer(rig.v->add(rig.there.op(Kind::Get, { "big" }), { rig.here.at("down") })).empty());

    const auto folder = [&]
    {
        return !rig.rows.empty() && rig.rows.begin()->second.progress.bytes > 1'000'000;
    };

    REQUIRE(rig.waitFor(folder));
    rig.close();
    rig.startQueue();
    rig.startTransfers();
    REQUIRE_MESSAGE(rig.open(), rig.said());
    REQUIRE_MESSAGE(rig.reaches(State::Done, 60'000), rig.said());
    UPDRAFT_TRY(rig.here.text("down/big") == large, 10'000);
    CHECK(rig.here.count("down") == 1);
}

void TstFileSession::anotherConsole()
{
    FileRig rig;

    rig.there.file("a", "1");

    // asked for by the same person at another computer
    Operation get = rig.there.op(Kind::Get, { "a" });
    get.account = "anna";

    rig.queue->add(get);
    REQUIRE_MESSAGE(rig.open(), rig.said());
    UPDRAFT_TRY(rig.queue->rows().front().state == State::Away, 15'000);
    std::this_thread::sleep_for(700ms);
    CHECK(rig.queue->rows().front().state == State::Away);
    CHECK(rig.answer(rig.v->alter(1, Change::Remove)).empty());
}

void TstFileSession::whatFailsIsSaid()
{
    FileRig rig;

    rig.here.folder("down");
    rig.here.file("down/a", "old");
    rig.there.file("a", "new");
    REQUIRE_MESSAGE(rig.open(), rig.said());

    // the console can't take it
    CHECK(rig.answer(rig.v->add(rig.there.op(Kind::Get, { "a" }), { rig.here.at("down") })).empty());
    REQUIRE_MESSAGE(rig.reaches(State::Failed), rig.said());
    CHECK(rig.rows.rbegin()->second.code == "exists");
    CHECK(rig.here.text("down/a") == "old");

    // the console hasn't got it
    CHECK(
        rig.answer(rig.v->add(rig.there.op(Kind::Send, { "none" }, rig.there.root), { rig.here.at("none") })).empty());

    const auto folder = [&]
    {
        return rig.rows.size() == 2 && rig.rows.rbegin()->second.over();
    };

    REQUIRE_MESSAGE(rig.waitFor(folder), rig.said());
    CHECK(rig.rows.rbegin()->second.code == "gone");

    // the machine hasn't got it
    CHECK(rig.answer(rig.v->add(rig.there.op(Kind::Get, { "none" }), { rig.here.at("down") })).empty());

    const auto l1 = [&]
    {
        return rig.rows.size() == 3 && rig.rows.rbegin()->second.over();
    };

    REQUIRE_MESSAGE(rig.waitFor(l1), rig.said());
    CHECK(rig.rows.rbegin()->second.code == "gone");
    // the console's own half knows why as well, or was only taken away: what comes first decides
}

void TstFileSession::pausedAndRemoved()
{
    FileRig rig;
    const std::string large(40'000'000, 'p');

    rig.here.file("big", large);
    rig.there.folder("up");
    REQUIRE_MESSAGE(rig.open(), rig.said());
    CHECK(rig.answer(rig.v->add(rig.there.op(Kind::Send, { "big" }, rig.there.at("up")), { rig.here.at("big") }))
              .empty());

    const auto folder = [&]
    {
        return !rig.rows.empty() && rig.rows.begin()->second.progress.bytes > 500'000;
    };

    REQUIRE(rig.waitFor(folder));
    CHECK(rig.answer(rig.v->alter(1, Change::Pause)).empty());
    REQUIRE_MESSAGE(rig.reaches(State::Paused), rig.said());
    CHECK(rig.there.count("up") == 1);
    CHECK(rig.answer(rig.v->alter(1, Change::Resume)).empty());
    REQUIRE_MESSAGE(rig.reaches(State::Done, 60'000), rig.said());
    CHECK(rig.there.text("up/big") == large);

    CHECK(rig.answer(rig.v->add(rig.there.op(Kind::Send, { "big" }, rig.there.at("up"), true), { rig.here.at("big") }))
              .empty());

    const auto l1 = [&]
    {
        return rig.rows.size() == 2 && rig.rows.rbegin()->second.progress.bytes > 500'000;
    };

    REQUIRE(rig.waitFor(l1));
    CHECK(rig.answer(rig.v->alter(2, Change::Remove)).empty());
    REQUIRE_MESSAGE(rig.reaches(State::Removed), rig.said());
    CHECK(rig.there.count("up") == 1);
    CHECK(rig.there.text("up/big") == large);
}

// Whoever went on to another folder doesn't wait until the large one was read.
void TstFileSession::aLargeFolderHoldsNothingUp()
{
    FileRig rig;

    rig.there.file("small/one", "1");

    for (int i = 0; i < 20'000; ++i)
    {
        rig.there.file("large/" + std::to_string(i), "");
    }

    REQUIRE_MESSAGE(rig.open(), rig.said());

    Messages::Page large;

    large.look.folder = rig.there.at("large");
    large.count = 100;
    large.fresh = true;

    Messages::Page small = large;

    small.look.folder = rig.there.at("small");

    bool first = false;

    for (int i = 0; i < 5 && !first; ++i)
    {
        const auto id = rig.v->page(large);

        CHECK(rig.page(small).first.total == 1);

        {
            const std::lock_guard guard(rig.lock);

            first = !rig.paged.contains(id);
        }

        const auto folder = [&]
        {
            return rig.paged.contains(id);
        };

        REQUIRE(rig.waitFor(folder));
        CHECK(rig.paged[id].first.total == 20'000);
    }

    CHECK(first);
}

void TstFileSession::speed()
{
    FileRig rig;
    const std::size_t size = 64 * 1024 * 1024;

    rig.there.file("big", std::string(size, 's'));
    rig.here.folder("down");
    REQUIRE_MESSAGE(rig.open(), rig.said());

    const auto began = std::chrono::steady_clock::now();

    rig.v->add(rig.there.op(Kind::Get, { "big" }), { rig.here.at("down") });
    REQUIRE_MESSAGE(rig.reaches(State::Done, 60'000), rig.said());

    const std::chrono::duration<double> took = std::chrono::steady_clock::now() - began;

    MESSAGE("64 MiB in " << took.count() << " s");
    CHECK(took.count() < 40);
}

UPDRAFT_CASE(TstFileSession, looksAround)
UPDRAFT_CASE(TstFileSession, looksIntoFiles)
UPDRAFT_CASE(TstFileSession, pagesOfAFolder)
UPDRAFT_CASE(TstFileSession, searchesForNames)
UPDRAFT_CASE(TstFileSession, searchesBesideALargeFolder)
UPDRAFT_CASE(TstFileSession, searchesForFolders)
UPDRAFT_CASE(TstFileSession, largeFolders)
UPDRAFT_CASE(TstFileSession, bothWays)
UPDRAFT_CASE(TstFileSession, manyAtOnce)
UPDRAFT_CASE(TstFileSession, onlyLooking)
UPDRAFT_CASE(TstFileSession, goesOnInTheNextSession)
UPDRAFT_CASE(TstFileSession, goesOnAfterBothRestarted)
UPDRAFT_CASE(TstFileSession, anotherConsole)
UPDRAFT_CASE(TstFileSession, whatFailsIsSaid)
UPDRAFT_CASE(TstFileSession, pausedAndRemoved)
UPDRAFT_CASE(TstFileSession, aLargeFolderHoldsNothingUp)
UPDRAFT_CASE(TstFileSession, speed)
