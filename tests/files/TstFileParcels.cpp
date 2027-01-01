// Files that lie on the fleet server's shelf between those who give and take them: locked, whole, and going on after
// a break
#include "Ground.h"
#include "MemoryShelf.h"

#include "support/Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/files/ParcelIn.h"
#include "updraft/files/ParcelOut.h"

using namespace updraft;
using namespace updraft::files;
using Kind = Operation::Kind;
using Turn = Task::Turn;

class TstFileParcels
{
public:
    void theListIsReadAsItWasWritten();
    void everySpotIsFound();
    void chunksStayInTheirPlace();
    void filesComeOutAsTheyWentIn();
    void goesOnAfterABreak();
    void aLostAnswerCostsNothing();
    void whatCantBeReadIsSaid();
    void aChangedParcelIsRefused();
    void placesFitEverySystem();

private:
    // The courier of one parcel, both ways.
    class Post : public Courier
    {
    public:
        explicit Post(std::shared_ptr<MemoryShelf> shelf)
            : m_shelf(std::move(shelf))
        {}

        std::shared_ptr<Incoming> incoming(const Operation&) override
        {
            return std::make_shared<ParcelIn>(
                ParcelIn::From
                {
                    std::make_shared<Latch>(),
                    m_shelf,
                    key,
                    m_shelf->size,
                    {}
                });
        }

        std::shared_ptr<Outgoing> outgoing(const Operation&) override
        {
            const auto lock = [this](const std::string& list)
            {
                return ParcelOut::Lock
                {
                    key,
                    "for " + base::Crypto::sha256Hex(list)
                };
            };

            return std::make_shared<ParcelOut>(ParcelOut::To
            {
                std::make_shared<Latch>(),
                m_shelf,
                lock,
                {}
            });
        }

        std::string key = std::string(32, 'k');

    private:
        std::shared_ptr<MemoryShelf> m_shelf;
    };

    static Turn through(Task& task)
    {
        Turn turn = Turn::More;

        for (int i = 0; i < 200'000 && (turn == Turn::More || turn == Turn::Later); ++i)
        {
            turn = task.run();
        }

        return turn;
    }

    static std::string text(std::size_t size)
    {
        std::string out;

        for (int i = 0; out.size() < size; ++i)
        {
            out += std::to_string(i);
        }

        out.resize(size);
        return out;
    }
};

void TstFileParcels::theListIsReadAsItWasWritten()
{
    const std::vector<Item> items
    {
        {
            "a",
            true,
            0,
            5
        },
        {
            "a/b",
            false,
            70'000,
            6
        },
        {
            "a/c",
            false,
            0,
            7
        }
    };

    const Parcel one = Parcel::pack(items);
    std::string why;

    CHECK(one.plain() == one.list().size() + 70'001 + 1);
    CHECK(Parcel::possible(one.locked()));

    const auto back = Parcel::unpack(one.list() + "and what follows", &why);

    REQUIRE(back);
    CHECK(back->items() == items);
    CHECK(back->list() == one.list());
    CHECK_FALSE(Parcel::unpack(one.list().substr(0, 20), &why));
    CHECK(why.empty());
    CHECK_FALSE(Parcel::unpack(std::string(9, '\xff'), &why));
    CHECK(why == "protocol");

    Parcel bad = Parcel::pack({ { "../x", false, 1, 0 } });

    CHECK_FALSE(Parcel::unpack(bad.list(), &why));
    CHECK(why == "protocol");
    CHECK_FALSE(Parcel::possible(0));
    CHECK_FALSE(Parcel::possible(40));
    CHECK_FALSE(Parcel::possible(Parcel::kLocked + 7));
}

void TstFileParcels::everySpotIsFound()
{
    const Parcel one =
        Parcel::pack({ { "a", true, 0, 0 }, { "a/b", false, 10, 0 }, { "a/d", true, 0, 0 }, { "a/e", false, 0, 0 } });

    CHECK(one.spot(3).list);
    CHECK(one.spot(one.start(1)).item == 1);
    CHECK(one.spot(one.start(1) + 10).at == 10);
    CHECK(one.spot(one.start(1) + 11).item == 3);
    CHECK(one.spot(one.plain()).item == 4);
}

void TstFileParcels::chunksStayInTheirPlace()
{
    const std::string key(32, 'k');
    const std::uint64_t size = 2 * Parcel::kLocked;
    const std::string plain(Parcel::kPlain, 'x');
    const std::string box = Parcel::lock(plain, 1, size, key);

    CHECK(box.size() == Parcel::kLocked);
    CHECK(Parcel::unlock(box, 1, size, key) == plain);
    CHECK_FALSE(Parcel::unlock(box, 0, size, key));
    CHECK_FALSE(Parcel::unlock(box, 1, size + 100, key));
    CHECK_FALSE(Parcel::unlock(box, 1, size, std::string(32, 'l')));
    CHECK_FALSE(Parcel::unlock(box, 2, size, key));
}

void TstFileParcels::filesComeOutAsTheyWentIn()
{
    Ground g;
    const auto shelf = std::make_shared<MemoryShelf>();
    Post post(shelf);

    g.file("from/large", text(3'000'001));
    g.file("from/d/b", "b");
    g.file("from/d/none", "");
    g.file("from/even", text(Parcel::kPlain));
    g.folder("from/z");
    g.folder("to");

    auto get = Task::make(g.around(&post), g.op(Kind::Get, { "from" }), false);

    CHECK(through(*get) == Turn::Done);
    CHECK(get->code().empty());
    CHECK(shelf->bytes.size() == shelf->size);
    CHECK(shelf->bytes.find("large") == std::string::npos);

    auto send = Task::make(g.around(&post), g.op(Kind::Send, { "from" }, g.at("to")), false);

    CHECK(through(*send) == Turn::Done);
    CHECK(send->code().empty());
    CHECK(g.text("to/from/large") == text(3'000'001));
    CHECK(g.text("to/from/even") == text(Parcel::kPlain));
    CHECK(g.text("to/from/d/b") == "b");
    CHECK(g.text("to/from/d/none").empty());
    CHECK(g.has("to/from/z"));
}

void TstFileParcels::goesOnAfterABreak()
{
    Ground g;
    const auto shelf = std::make_shared<MemoryShelf>();
    Post post(shelf);

    g.file("a", text(5'000'000));
    g.file("b", "end");
    g.folder("to");

    shelf->left = 4;

    auto get = Task::make(g.around(&post), g.op(Kind::Get, { "a", "b" }), false);

    CHECK(through(*get) == Turn::Away);

    const std::size_t there = shelf->bytes.size();

    CHECK(there > 0);
    CHECK(there < shelf->size);
    shelf->left = -1;
    get = Task::make(g.around(&post), g.op(Kind::Get, { "a", "b" }), true);
    CHECK(through(*get) == Turn::Done);
    CHECK(get->code().empty());
    CHECK(shelf->bytes.size() == shelf->size);

    shelf->left = 4;

    Operation op = g.op(Kind::Send, { "a", "b" }, g.at("to"));
    op.number = 9;

    auto send = Task::make(g.around(&post), op, false);

    CHECK(through(*send) == Turn::Away);
    CHECK_FALSE(g.has("to/a"));
    shelf->left = -1;
    send.reset();
    send = Task::make(g.around(&post), op, true);
    CHECK(through(*send) == Turn::Done);
    CHECK(send->code().empty());
    CHECK(g.text("to/a") == text(5'000'000));
    CHECK(g.text("to/b") == "end");
}

void TstFileParcels::aLostAnswerCostsNothing()
{
    Ground g;
    const auto shelf = std::make_shared<MemoryShelf>();
    Post post(shelf);

    g.file("a", text(4'000'000));
    g.folder("to");
    shelf->loseAnswer = 1;

    auto get = Task::make(g.around(&post), g.op(Kind::Get, { "a" }), false);

    CHECK(through(*get) == Turn::Done);
    CHECK(get->code().empty());

    auto send = Task::make(g.around(&post), g.op(Kind::Send, { "a" }, g.at("to")), false);

    CHECK(through(*send) == Turn::Done);
    CHECK(g.text("to/a") == text(4'000'000));
}

void TstFileParcels::whatCantBeReadIsSaid()
{
#ifndef _WIN32
    Ground g;
    const auto shelf = std::make_shared<MemoryShelf>();
    Post post(shelf);

    g.file("from/a", text(200'000));
    g.file("from/b", "b");
    g.folder("to");
    std::filesystem::permissions(g.at("from/a"), std::filesystem::perms::none);

    auto get = Task::make(g.around(&post), g.op(Kind::Get, { "from" }), false);

    through(*get);
    std::filesystem::permissions(g.at("from/a"), std::filesystem::perms::owner_all);

    if (get->code().empty())
    {
        return; // root reads everything
    }

    CHECK(get->code() == "permission");

    auto send = Task::make(g.around(&post), g.op(Kind::Send, { "from" }, g.at("to")), false);

    CHECK(through(*send) == Turn::Done);
    CHECK(send->code() == "permission");
    CHECK_FALSE(g.has("to/from/a"));
    CHECK(g.text("to/from/b") == "b");
    CHECK(g.count("to/from") == 1);
#endif
}

void TstFileParcels::aChangedParcelIsRefused()
{
    Ground g;
    const auto shelf = std::make_shared<MemoryShelf>();
    Post post(shelf);

    g.file("a", text(300'000));
    g.folder("to");

    auto get = Task::make(g.around(&post), g.op(Kind::Get, { "a" }), false);

    CHECK(through(*get) == Turn::Done);
    shelf->bytes[200'000] = char(shelf->bytes[200'000] ^ 1);

    auto send = Task::make(g.around(&post), g.op(Kind::Send, { "a" }, g.at("to")), false);

    CHECK(through(*send) == Turn::Done);
    CHECK(send->code() == "hash");
    CHECK(g.count("to") == 0);
}

void TstFileParcels::placesFitEverySystem()
{
    std::string why;
    const auto op =
        Operation::readAnywhere(*base::Json::parse(R"({"kind":"copy","paths":["{logs}/a"],"to":"{temp}"})"), &why);

    REQUIRE(op);
    CHECK_FALSE(op->problem().empty());
    CHECK(op->filled("linux")->paths.front() == "/var/log/a");
    CHECK(op->filled("windows")->to == "C:/Windows/Temp");
    CHECK_FALSE(op->filled("macos9"));
    CHECK_FALSE(Operation::read(op->toJson(), &why));
    CHECK_FALSE(Operation::readAnywhere(*base::Json::parse(R"({"kind":"delete","paths":["{attic}/a"]})"), &why));
}

UPDRAFT_CASE(TstFileParcels, theListIsReadAsItWasWritten)
UPDRAFT_CASE(TstFileParcels, everySpotIsFound)
UPDRAFT_CASE(TstFileParcels, chunksStayInTheirPlace)
UPDRAFT_CASE(TstFileParcels, filesComeOutAsTheyWentIn)
UPDRAFT_CASE(TstFileParcels, goesOnAfterABreak)
UPDRAFT_CASE(TstFileParcels, aLostAnswerCostsNothing)
UPDRAFT_CASE(TstFileParcels, whatCantBeReadIsSaid)
UPDRAFT_CASE(TstFileParcels, aChangedParcelIsRefused)
UPDRAFT_CASE(TstFileParcels, placesFitEverySystem)
