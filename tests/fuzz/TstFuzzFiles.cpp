// Mutation fuzzing of what a session with files reads from the other side, and of the operations themselves. Fixed
// seeds; nothing may crash, hang or half-accept.
#include "FuzzSupport.h"
#include "support/Random.h"
#include "support/Test.h"
#include "updraft/base/Json.h"
#include "updraft/files/Exchange.h"
#include "updraft/files/Names.h"
#include "updraft/files/Wire.h"

using namespace updraft;
using namespace updraft::files;
using M = Messages;

class TstFuzzFiles
{
public:
    void messagesReadWholeOrNot();
    void operationsReadWholeOrNot();
    void theCourierTakesAnything();

private:
    static std::vector<Wire::Any> seeds();
};

std::vector<Wire::Any> TstFuzzFiles::seeds()
{
    Operation op;
    op.kind = Operation::Kind::Copy;
    op.paths = { "/a/b", "C:/Windows/c" };
    op.to = "/to";
    op.replace = true;

    Entry e;
    e.name = "b.txt";
    e.target = "/x";
    e.kind = Entry::Kind::Link;
    e.changed = 1'798'229'821'214;

    Listed l;
    l.number = 3;
    l.path = "/a";
    l.by = "Anna";
    l.detail = "/a/b";
    l.code = "gone";
    l.progress.counted = true;
    l.progress.now = "/a/c";

    return
    {
        M::Ready{},
        M::Ping
        {
            12
        },
        M::Page
        {
            1,
            { "/a", "b", files::Look::Order::Size, true, false, true, false },
            true,
            100,
            50,
            "c"
        },
        M::There
        {
            8,
            { "/a", "/b" }
        },
        M::Measure
        {
            2,
            { "/a", "/b" }
        },
        M::Inspect
        {
            5,
            "/a/b"
        },
        M::Peek
        {
            6,
            "/a/b",
            4096,
            512
        },
        M::Find
        {
            7,
            "/a",
            "b",
            true
        },
        M::Add
        {
            3,
            op
        },
        M::Alter
        {
            4,
            7,
            M::Change::Remove
        },
        M::Welcome
        {
            1800,
            true,
            false,
            4,
            "linux"
        },
        M::Paged
        {
            1,
            7,
            9,
            2,
            3,
            { e, e }
        },
        M::Present
        {
            8,
            { "/b" }
        },
        M::Measured
        {
            2,
            3,
            4
        },
        M::Inspected
        {
            5,
            e,
            { "root", "wheel", "rw-r--r--", 5, 6, 1 }
        },
        M::Part
        {
            6,
            4096,
            5000,
            "what is in it"
        },
        M::Found
        {
            7,
            100,
            3
        },
        M::Done
        {
            4,
            "gone",
            7
        },
        M::Rows
        {
            true,
            false,
            { l, l }
        },
        M::Pong
        {
            12
        },
        M::Want
        {
            7
        },
        M::Offer
        {
            7,
            true,
            { { "a", true, 0, 5 }, { "a/b", false, 9, 5 } }
        },
        M::Go
        {
            7,
            1,
            1,
            4
        },
        M::Bytes
        {
            7,
            1,
            { 1, "text", true, "", std::string(32, 'h') }
        },
        M::Bytes
        {
            7,
            1,
            { 1, "", true, "gone", "" }
        },
        M::Took
        {
            7,
            "hash"
        },
        M::Stop
        {
            7
        },
        M::Ack
        {
            4096
        },
        M::Bye
        {
            "expired"
        }
    };
}

void TstFuzzFiles::messagesReadWholeOrNot()
{
    test::Random rng(0x3A71);
    for (const Wire::Any& m : seeds())
    {
        const std::string bytes = Wire::encode(m);
        const auto same = Wire::decode(bytes);

        REQUIRE(same);
        REQUIRE(Wire::encode(*same) == bytes);

        for (std::size_t n = 0; n < bytes.size(); ++n)
        {
            Wire::decode(bytes.substr(0, n));
        }

        for (int i = 0; i < kTextIters / 4; ++i)
        {
            const std::string changed = mutate(rng, bytes);
            if (const auto wire = Wire::decode(changed))
            {
                REQUIRE(Wire::encode(*wire) == changed);
            }
        }
    }

    CHECK_FALSE(Wire::decode(""));
    CHECK_FALSE(Wire::decode(std::string(1, '\0')));
    CHECK_FALSE(Wire::decode(Wire::encode(M::Measure
    {
        1,
        { "/a/../b" }
    })));
    CHECK_FALSE(Wire::decode(Wire::encode(M::Offer
    {
        1,
        true,
        { { "../a", false, 1, 0 } }
    })));
    CHECK_FALSE(Wire::decode(Wire::encode(M::Bytes
    {
        1,
        1,
        { 1, "x", true, "", "" }
    })));
    CHECK_FALSE(Wire::decode(Wire::encode(M::Bytes
    {
        1,
        1,
        { 1, std::string(Piece::kMost + 1, 'x'), false, "", "" }
    })));
}

void TstFuzzFiles::operationsReadWholeOrNot()
{
    test::Random rng(0x3A72);
    const std::string seed = R"({"kind":"send","paths":["a","b c"],"to":"/to/there","replace":true,"bytes":77})";
    for (int i = 0; i < kTextIters; ++i)
    {
        const auto json = base::Json::parse(mutate(rng, seed));
        std::string why;

        if (!json)
        {
            continue;
        }

        if (const auto op = Operation::read(*json, &why))
        {
            REQUIRE(op->problem().empty());
            REQUIRE(Operation::read(op->toJson(), &why)->toJson() == op->toJson());
        }
        else
        {
            REQUIRE_FALSE(why.empty());
        }
    }
}

// Messages in any order, for operations that are there and for others.
void TstFuzzFiles::theCourierTakesAnything()
{
    test::Random rng(0x3A73);
    const auto all = seeds();
    for (int round = 0; round < 200; ++round)
    {
        Latch latch;
        std::size_t sent = 0;

        const auto l1 = [&](const std::string& s)
        {
            sent += s.size();
        };

        const auto l2 = [] {};
        Exchange exchange(latch, { l1, l2 });
        Operation op;
        op.number = 7;

        const auto in = round % 3 == 1 ? exchange.incoming(op) : nullptr;
        const auto out = round % 3 == 2 ? exchange.outgoing(op) : nullptr;
        for (int i = 0; i < 100; ++i)
        {
            const Wire::Any& m = all[std::size_t(rng.bounded(int(all.size())))];
            std::string why;
            std::vector<Item> items;
            Piece piece;

            exchange.received(m, 100);

            if (in)
            {
                in->items(&items, &why);
                in->next(&piece, &why);
                in->from(0, 0);
            }

            if (!out)
            {
                continue;
            }

            std::size_t item = 0;
            std::uint64_t at = 0;

            out->offer({ { "a", false, 1, 0 } }, &why);
            out->begin(&item, &at, &why);
            out->put({ 0, "x", false, "", "" });
            out->arrived(&why);
        }

        REQUIRE(sent < 1'000'000);
    }
}

UPDRAFT_CASE(TstFuzzFiles, messagesReadWholeOrNot)
UPDRAFT_CASE(TstFuzzFiles, operationsReadWholeOrNot)
UPDRAFT_CASE(TstFuzzFiles, theCourierTakesAnything)
