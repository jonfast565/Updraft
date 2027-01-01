// The console at a machine's files over a real relay: looking around, both ways, many at once, breaks and rights
#include "FileRig.h"

#include "support/Test.h"

using namespace filetest;
using Change = Messages::Change;
using Kind = Operation::Kind;
using State = FileBook::State;
using namespace std::chrono_literals;

class TstFileSession
{
public:
    void looksAround();
    void largeFolders();
    void bothWays();
    void manyAtOnce();
    void onlyLooking();
    void goesOnInTheNextSession();
    void goesOnAfterBothRestarted();
    void anotherConsole();
    void whatFailsIsSaid();
    void pausedAndRemoved();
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
    UPDRAFT_TRY(!rig.transfers->problem(3).empty(), 5000);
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
UPDRAFT_CASE(TstFileSession, largeFolders)
UPDRAFT_CASE(TstFileSession, bothWays)
UPDRAFT_CASE(TstFileSession, manyAtOnce)
UPDRAFT_CASE(TstFileSession, onlyLooking)
UPDRAFT_CASE(TstFileSession, goesOnInTheNextSession)
UPDRAFT_CASE(TstFileSession, goesOnAfterBothRestarted)
UPDRAFT_CASE(TstFileSession, anotherConsole)
UPDRAFT_CASE(TstFileSession, whatFailsIsSaid)
UPDRAFT_CASE(TstFileSession, pausedAndRemoved)
UPDRAFT_CASE(TstFileSession, speed)
