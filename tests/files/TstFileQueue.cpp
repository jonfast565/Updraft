// The machine's queue of file operations: order, several at once, pausing, removing and restarts
#include "Ground.h"
#include "Pipe.h"

#include "support/Test.h"
#include "updraft/files/FileQueue.h"
#include "updraft/files/FileTurn.h"

#include <atomic>

using namespace updraft;
using namespace updraft::files;
using namespace std::chrono_literals;
using Kind = Operation::Kind;
using State = FileBook::State;

class TstFileQueue
{
public:
    void theSamePathWaits();
    void pausedRemovedAndForgotten();
    void isKeptAndReadAgain();
    void tooManyAreRefused();
    void hundredsAtOnce();
    void aSmallOneDoesNotWait();
    void removedWhileItRuns();
    void survivesARestart();
    void waitsForWhoLeft();
    void stoppedAsTheOtherSideLeaves();

private:
    static Operation op(Kind kind, std::vector<std::string> paths, const std::string& to = {})
    {
        Operation out;
        out.kind = kind;
        out.paths = std::move(paths);
        out.to = to;

        return out;
    }

    static FileQueue::Options options(Ground& g, Courier* courier = nullptr, int atOnce = 4)
    {
        return
        {
            g.at("queue.json"),
            atOnce,
            [&g, courier](const Operation&)
            {
                return g.around(courier);
            },
            [] {}
        };
    }

    static State state(const FileQueue& q, std::uint64_t number)
    {
        for (const auto& row : q.rows())
        {
            if (row.op.number == number)
            {
                return row.state;
            }
        }

        return State::Failed;
    }

    const base::TimePoint m_now = base::Time::now();
};

void TstFileQueue::theSamePathWaits()
{
    FileBook book;
    const auto a = book.add(op(Kind::Copy, { "/x/a" }, "/to"), m_now);
    const auto b = book.add(op(Kind::Get, { "/x" }), m_now);         // both only read /x
    const auto c = book.add(op(Kind::Delete, { "/X" }), m_now);      // what the first two read
    const auto d = book.add(op(Kind::Get, { "/to/a/deep" }), m_now); // what the first one writes
    const auto e = book.add(op(Kind::Delete, { "/to2" }), m_now);    // has nothing to do with them
    const auto f = book.add(op(Kind::Rename, { "/y/o" }, "p"), m_now);
    const auto g = book.add(op(Kind::MakeFolder, { "/y/p/q" }), m_now);

    CHECK(book.find(a)->waitsFor == 0);
    CHECK(book.find(b)->waitsFor == 0);
    CHECK(book.find(c)->waitsFor != 0);
    CHECK(book.find(d)->waitsFor == a);
    CHECK(book.find(e)->waitsFor == 0);
    CHECK(book.find(g)->waitsFor == f);

    CHECK(book.next(false, m_now)->op.number == a);
    CHECK(book.next(false, m_now)->op.number == b);
    CHECK(book.next(false, m_now)->op.number == e);
    CHECK(book.next(true, m_now)->op.number == f);
    CHECK_FALSE(book.next(false, m_now));

    book.ended(a, State::Done, {}, {}, m_now);
    CHECK(book.find(c)->waitsFor == b);
    CHECK(book.find(d)->waitsFor == 0);
    book.ended(b, State::Failed, "gone", "/x", m_now);
    CHECK(book.find(c)->waitsFor == 0);
}

void TstFileQueue::pausedRemovedAndForgotten()
{
    FileBook book;
    std::string half;
    const auto a = book.add(op(Kind::Delete, { "/a" }), m_now);
    const auto b = book.add(op(Kind::Delete, { "/b" }), m_now);

    CHECK(book.pause(a, m_now));
    CHECK_FALSE(book.pause(a, m_now));
    CHECK(book.next(false, m_now)->op.number == b);
    CHECK(book.pause(b, m_now));
    CHECK(book.wanted(b) == FileBook::Wanted::Pause);
    CHECK(book.resume(b, m_now));
    CHECK(book.wanted(b) == FileBook::Wanted::Go);
    CHECK(book.remove(b, m_now, &half));
    CHECK(book.wanted(b) == FileBook::Wanted::Remove);
    book.ended(b, State::Removed, {}, {}, m_now);
    CHECK_FALSE(book.remove(b, m_now, &half));
    CHECK(book.resume(a, m_now));
    CHECK_FALSE(book.resume(99, m_now));

    CHECK(book.sweep(m_now + 1h).empty());
    CHECK(book.rows().size() == 2);
    book.sweep(m_now + 25h);
    CHECK(book.rows().size() == 1);
}

void TstFileQueue::isKeptAndReadAgain()
{
    FileBook book;
    Operation send = op(Kind::Send, { "a" }, "/to");
    send.by = "Anna";
    send.account = "anna";
    send.within = "/to";

    book.add(send, m_now);
    book.add(op(Kind::Delete, { "/to/a" }), m_now);
    book.next(false, m_now);

    Progress p;
    p.counted = true;
    p.bytes = 5;
    p.half = "/to/.x.part";

    book.progress(1, p, m_now);

    FileBook again;

    REQUIRE(again.load(book.toJson(), m_now));
    REQUIRE(again.rows().size() == 2);
    CHECK(again.rows()[0].state == State::Waiting);
    CHECK(again.rows()[0].begun);
    CHECK(again.rows()[0].op.by == "Anna");
    CHECK(again.rows()[0].op.within == "/to"); // it stays as narrow as it was
    CHECK(again.rows()[1].op.within.empty());
    CHECK(again.rows()[0].progress.half == "/to/.x.part");
    CHECK(again.rows()[1].waitsFor == 1);
    CHECK(again.add(op(Kind::Get, { "/b" }), m_now) == 3);

    for (const char* bad : { R"({"last":1,"operations":[{}]})", R"({"last":0,"operations":[{"number":1}]})" })
    {
        CHECK_FALSE(again.load(*base::Json::parse(bad), m_now));
    }

    CHECK(again.rows().size() == 3);
}

void TstFileQueue::tooManyAreRefused()
{
    FileBook book;

    for (std::size_t i = 0; i < FileBook::kMost; ++i)
    {
        REQUIRE(book.add(op(Kind::Delete, { "/f/" + std::to_string(i) }), m_now) != 0);
    }

    CHECK(book.add(op(Kind::Delete, { "/g" }), m_now) == 0);

    std::string half;

    book.remove(5, m_now, &half);
    CHECK(book.add(op(Kind::Delete, { "/g" }), m_now) != 0);
    CHECK_FALSE(book.find(5));
}

void TstFileQueue::hundredsAtOnce()
{
    Ground g;

    g.folder("to");

    for (int i = 0; i < 200; ++i)
    {
        g.file("f" + std::to_string(i), std::string(2000, char('a' + i % 26)));
    }

    {
        FileQueue q(*g.disk, options(g));

        for (int i = 0; i < 200; ++i)
        {
            REQUIRE(q.add(op(Kind::Move, { g.at("f" + std::to_string(i)) }, g.at("to"))) != 0);
        }

        UPDRAFT_TRY(!q.busy(), 30'000);

        for (const auto& row : q.rows())
        {
            CHECK_MESSAGE(row.state == State::Done, row.code);
        }
    }

    CHECK(g.count("to") == 200);
}

void TstFileQueue::aSmallOneDoesNotWait()
{
    Ground g;
    Pipe stuck; // never offers anything
    FileQueue q(*g.disk, options(g, &stuck, 1));
    const auto large = q.add(op(Kind::Send, { "big" }, g.root));

    UPDRAFT_TRY(state(q, large) == State::Running, 5000);

    const auto other = q.add(op(Kind::Send, { "big2" }, g.root));
    const auto folder = q.add(op(Kind::MakeFolder, { g.at("new") }));

    UPDRAFT_TRY(state(q, folder) == State::Done, 5000);
    CHECK(state(q, other) == State::Waiting);
    CHECK(state(q, large) == State::Running);
}

void TstFileQueue::removedWhileItRuns()
{
    Ground g;

    g.folder("to");

    Pipe pipe;

    pipe.stand.items =
    {
        {
            "a",
            false,
            1000,
            0
        }
    };

    pipe.stand.offered = true;

    FileQueue q(*g.disk, options(g, &pipe));
    const auto n = q.add(op(Kind::Send, { "a" }, g.at("to")));

    const auto asked = [&]
    {
        const std::lock_guard lock(pipe.lock);

        return pipe.stand.asked;
    };

    UPDRAFT_TRY(asked(), 5000);
    CHECK(g.count("to") == 1);
    REQUIRE(q.pause(n));
    UPDRAFT_TRY(state(q, n) == State::Paused, 5000);
    REQUIRE(q.remove(n));
    CHECK(state(q, n) == State::Removed);
    CHECK(g.count("to") == 0);

    const auto m = q.add(op(Kind::Send, { "a" }, g.at("to")));

    UPDRAFT_TRY(state(q, m) == State::Running, 5000);
    REQUIRE(q.remove(m));
    UPDRAFT_TRY(state(q, m) == State::Removed, 5000);
    CHECK(g.count("to") == 0);
}

void TstFileQueue::survivesARestart()
{
    Ground g;
    Pipe pipe;

    pipe.stand.items =
    {
        {
            "a",
            false,
            6,
            0
        }
    };

    pipe.stand.offered = true;

    std::uint64_t n = 0;

    {
        FileQueue q(*g.disk, options(g, &pipe));

        n = q.add(op(Kind::Send, { "a" }, g.root));
        UPDRAFT_TRY(
            [&]
            {
                const std::lock_guard lock(pipe.lock);

                return pipe.stand.asked;
            }(),
            5000);

        {
            const std::lock_guard lock(pipe.lock);

            pipe.stand.asked = false;
            pipe.stand.pieces.push_back({ 0, "abc", false, {}, {} });
        }

        UPDRAFT_TRY(q.rows()[0].progress.bytes == 3, 5000);
    }

    FileQueue q(*g.disk, options(g, &pipe));

    UPDRAFT_TRY(
        [&]
        {
            const std::lock_guard lock(pipe.lock);

            return pipe.stand.asked && pipe.stand.at == 3;
        }(),
        5000);

    {
        const std::lock_guard lock(pipe.lock);

        pipe.stand.asked = false;
        pipe.stand.pieces.push_back({ 0, "def", true, {}, {} });
    }

    UPDRAFT_TRY(state(q, n) == State::Done, 5000);
    CHECK(g.text("a") == "abcdef");
}

void TstFileQueue::waitsForWhoLeft()
{
    Ground g;
    std::atomic<Pipe*> there{ nullptr };
    Pipe pipe;
    pipe.stand.offered = true;

    pipe.stand.items =
    {
        {
            "a",
            true,
            0,
            0
        }
    };

    FileQueue::Options o = options(g);

    o.around = [&](const Operation&)
    {
        return g.around(there.load());
    };

    FileQueue q(*g.disk, o);
    Operation send = op(Kind::Send, { "a" }, g.root);
    send.account = "anna";
    const auto n = q.add(send);

    UPDRAFT_TRY(state(q, n) == State::Away, 5000);
    there = &pipe;
    q.back("bert");
    CHECK(state(q, n) == State::Away);
    q.back("anna");
    UPDRAFT_TRY(state(q, n) == State::Done, 5000);
    CHECK(g.has("a"));
}

// What is said during the very step that finds nobody there counts, too.
void TstFileQueue::stoppedAsTheOtherSideLeaves()
{
    Ground g;

    const auto around = [&](const Operation&)
    {
        return g.around();
    };

    const auto now = base::Time::now();
    for (const bool pause : { false, true })
    {
        FileBook book;
        FileTurn turn(around);
        std::string half;
        const auto n = book.add(op(Kind::Send, { "a" }, g.root), now);

        REQUIRE(turn.pick(&book, false));
        turn.work();
        REQUIRE((pause ? book.pause(n, now) : book.remove(n, now, &half)));
        CHECK(turn.settle(&book));
        turn.work();
        CHECK_FALSE(turn.settle(&book));
        CHECK(book.rows().front().state == (pause ? State::Paused : State::Removed));
    }
}

UPDRAFT_CASE(TstFileQueue, theSamePathWaits)
UPDRAFT_CASE(TstFileQueue, pausedRemovedAndForgotten)
UPDRAFT_CASE(TstFileQueue, isKeptAndReadAgain)
UPDRAFT_CASE(TstFileQueue, tooManyAreRefused)
UPDRAFT_CASE(TstFileQueue, hundredsAtOnce)
UPDRAFT_CASE(TstFileQueue, aSmallOneDoesNotWait)
UPDRAFT_CASE(TstFileQueue, removedWhileItRuns)
UPDRAFT_CASE(TstFileQueue, survivesARestart)
UPDRAFT_CASE(TstFileQueue, waitsForWhoLeft)
UPDRAFT_CASE(TstFileQueue, stoppedAsTheOtherSideLeaves)
