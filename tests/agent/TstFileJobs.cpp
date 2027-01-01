// File operations by approved command, from end to end: a real fleet server with its shelf, a real agent, and whoever
// sends the files or gets them.
#include "FileJobRig.h"

#include "updraft/files/Listed.h"

#include <filesystem>

using base::Fs;
using base::Json;
using Kind = files::Operation::Kind;

class TstFileJobs
{
public:
    void filesArrive()
    {
        const test::TempDir place;
        FileJobRig rig(place);
        auto engine = started(rig);
        const std::string large = text(3 * 1024 * 1024 + 17);
        const std::string id = rig.order(rig.sending({ { "a.txt", "hello" }, { "large.bin", large } }, rig.folder));

        REQUIRE(rig.over(*engine, id));
        UPDRAFT_COMPARE(rig.outcome(id), std::string("applied/"));
        UPDRAFT_COMPARE(rig.text("a.txt"), std::string("hello"));
        REQUIRE(rig.text("large.bin") == large);

        // the person reads what the machine says of its queue; the server only how many there are
        const auto told = [&]
        {
            return rig.queue()["operations"][0]["state"].asString() == "done";
        };

        REQUIRE(rig.until(*engine, told));

        const auto one = files::Listed::read(rig.queue()["operations"][0]);

        REQUIRE(one);
        UPDRAFT_COMPARE(one->command, id);
        UPDRAFT_COMPARE(one->to, rig.folder);

        const std::string seen = rig.ask("GET", "/admin/files/queue/" + rig.me).body;

        REQUIRE(!base::Text::contains(seen, "a.txt"));
        UPDRAFT_COMPARE(Json::parse(seen)->operator[]("open").asInt(), 0);
    }

    void filesComeBack()
    {
        const test::TempDir place;
        FileJobRig rig(place);
        auto engine = started(rig);
        const std::string large = text(2 * 1024 * 1024 + 5);

        REQUIRE(Fs::writeFileAtomic(rig.folder + "/large.bin", large));

        const std::string id = rig.order(rig.doing(Kind::Get, { rig.folder + "/large.bin" }));

        REQUIRE(rig.over(*engine, id));
        UPDRAFT_COMPARE(rig.outcome(id), std::string("applied/"));

        const Json left = Json::parse(rig.ask("GET", "/admin/files/" + id).body)->operator[]("parcels")[0];

        REQUIRE(left["ready"].asBool());
        UPDRAFT_COMPARE(left["machine"].asString(), rig.me);

        const std::string key = rig.opened(fleet::MachineLetter::aboutParcel(id, rig.me), left["letter"].asString());
        const auto size = std::uint64_t(left["size"].asInt());
        std::string plain;

        for (std::uint64_t chunk = 0; chunk < files::Parcel::chunks(size); ++chunk)
        {
            const auto box = rig.ask("GET", "/admin/files/" + id + "/" + rig.me + "/" + std::to_string(chunk) + "/1");
            const auto open = files::Parcel::unlock(box.body, chunk, size, key);

            REQUIRE(open);
            plain += *open;
        }

        std::string why;
        const auto parcel = files::Parcel::unpack(plain, &why);

        REQUIRE_MESSAGE(parcel, why);
        UPDRAFT_COMPARE(parcel->items()[0].path, std::string("large.bin"));
        REQUIRE(plain.substr(std::size_t(parcel->start(0)), large.size()) == large);
    }

    void whatNeedsNoFilesIsDoneHere()
    {
        const test::TempDir place;
        FileJobRig rig(place);
        auto engine = started(rig);

        REQUIRE(Fs::writeFileAtomic(rig.folder + "/a.txt", "a"));

        const std::string made = rig.order(rig.doing(Kind::MakeFolder, { rig.folder + "/new" }));
        const std::string copied = rig.order(rig.doing(Kind::Copy, { rig.folder + "/a.txt" }, rig.folder + "/new"));
        const std::string gone = rig.order(rig.doing(Kind::Delete, { rig.folder + "/a.txt" }));
        const std::string nothing = rig.order(rig.doing(Kind::Delete, { rig.folder + "/b.txt" }));

        for (const std::string& id : { made, copied, gone, nothing })
        {
            REQUIRE(rig.over(*engine, id));
        }

        UPDRAFT_COMPARE(rig.outcome(copied), std::string("applied/"));
        UPDRAFT_COMPARE(rig.text("new/a.txt"), std::string("a"));
        UPDRAFT_COMPARE(rig.text("a.txt"), std::string("(none)"));
        UPDRAFT_COMPARE(rig.outcome(nothing), std::string("failed/gone"));
    }

    void theOwnerDecides()
    {
        const test::TempDir place;
        FileJobRig rig(place);
        rig.cfg.files.change = false;

        auto engine = started(rig);

        const std::string id = rig.order(rig.doing(Kind::MakeFolder, { rig.folder + "/new" }));

        REQUIRE(rig.over(*engine, id));
        UPDRAFT_COMPARE(rig.outcome(id), std::string("refused/files-change-off"));
        engine.reset();
        rig.cfg.files.enabled = false;
        engine = started(rig);

        const std::string second = rig.order(rig.doing(Kind::Get, { rig.folder + "/a" }));

        REQUIRE(rig.over(*engine, second));
        UPDRAFT_COMPARE(rig.outcome(second), std::string("refused/files-off"));
    }

    // What waits for its files goes on after a restart; another is taken out by its number.
    void aJobOutlivesARestart()
    {
        const test::TempDir place;
        FileJobRig rig(place);
        auto engine = started(rig);
        const auto first = rig.sending({ { "a.txt", "first" } }, rig.folder);
        const auto second = rig.sending({ { "b.txt", "second" } }, rig.folder);
        const std::string kept = Fs::readFile(rig.shelf + "/" + first.parcel, 1 << 20).value_or("");
        const std::string one = rig.order(first);
        const std::string two = rig.order(second);

        // the server can't read them from its disk now
        REQUIRE(Fs::remove(rig.shelf + "/" + first.parcel));
        REQUIRE(Fs::remove(rig.shelf + "/" + second.parcel));

        const auto away = [&]
        {
            int n = 0;

            for (const Json& row : rig.queue()["operations"].array())
            {
                n += row["state"].asString() == "away" ? 1 : 0;
            }

            return n == 2;
        };

        REQUIRE(rig.until(*engine, away));
        UPDRAFT_COMPARE(rig.result(one)["files"]["state"].asString(), std::string("away"));

        fleet::Command out = CommandRig::approvedFor(0, rig.me, fleet::CommandAction::Job);

        out.job.op = fleet::JobControl::Op::Stop;
        out.job.operation = std::uint64_t(rig.result(two)["files"]["number"].asInt());

        const std::string stopped = rig.send(out);

        REQUIRE(!stopped.empty());
        REQUIRE(rig.over(*engine, two));
        UPDRAFT_COMPARE(rig.outcome(two), std::string("failed/cancelled"));
        UPDRAFT_COMPARE(rig.outcome(stopped), std::string("applied/"));

        engine.reset();
        REQUIRE(Fs::writeFileAtomic(rig.shelf + "/" + first.parcel, kept));
        engine = started(rig);
        REQUIRE(rig.over(*engine, one));
        UPDRAFT_COMPARE(rig.outcome(one), std::string("applied/"));
        UPDRAFT_COMPARE(rig.text("a.txt"), std::string("first"));
        UPDRAFT_COMPARE(rig.text("b.txt"), std::string("(none)"));
    }

private:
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

    static std::unique_ptr<TestEngine> started(FileJobRig& rig) // and it has joined
    {
        auto engine = std::make_unique<TestEngine>(rig.cfg);
        std::string err;

        const auto joined = [&]
        {
            return !::updraft::test::TestMachines::keyOf(rig.server, rig.me).empty();
        };

        REQUIRE_MESSAGE(engine->start(&err), err);
        REQUIRE(rig.until(*engine, joined));
        return engine;
    }
};

UPDRAFT_CASE(TstFileJobs, filesArrive)
UPDRAFT_CASE(TstFileJobs, filesComeBack)
UPDRAFT_CASE(TstFileJobs, whatNeedsNoFilesIsDoneHere)
UPDRAFT_CASE(TstFileJobs, theOwnerDecides)
UPDRAFT_CASE(TstFileJobs, aJobOutlivesARestart)
