// File operations by approved command, from end to end: a real fleet server with its shelf, a real agent, and whoever
// sends the files or gets them.
#include "FileJobRig.h"

#include "updraft/files/Listed.h"
#include "updraft/model/KeyFingerprint.h"

#include <algorithm>
#include <filesystem>
#include <functional>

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

        const std::string seen = rig.ask("GET", "/admin/file-queue/" + rig.me).body;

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
    // Nobody approved it, so only the folder that the machine's owner named is open to it.
    void automationHasOneFolder()
    {
        const test::TempDir place;
        FileJobRig rig(place);
        const std::string builds = rig.folder + "/builds";

        REQUIRE(Fs::makeDirs(builds));
        REQUIRE(Fs::writeFileAtomic(rig.folder + "/private.txt", "mine"));
        rig.byAutomation();

        auto engine = started(rig);

        const auto ends = [&](const fleet::FileJob& job)
        {
            const std::string id = rig.order(job);

            REQUIRE(rig.over(*engine, id));
            return rig.outcome(id);
        };

        UPDRAFT_COMPARE(ends(rig.sending({ { "a.txt", "1" } }, builds)), std::string("refused/build-folder-off"));
        engine.reset();
        rig.cfg.buildFolder = builds;
        engine = started(rig);
        UPDRAFT_COMPARE(ends(rig.sending({ { "a.txt", "1" } }, builds)), std::string("applied/"));
        UPDRAFT_COMPARE(rig.text("builds/a.txt"), std::string("1"));
        UPDRAFT_COMPARE(ends(rig.sending({ { "b.txt", "1" } }, rig.folder)), std::string("failed/not-listed"));
        UPDRAFT_COMPARE(ends(rig.doing(Kind::Get, { rig.folder + "/private.txt" })), std::string("failed/not-listed"));
        UPDRAFT_COMPARE(ends(rig.doing(Kind::Delete, { builds + "/a.txt" })), std::string("refused/build-folder"));
        UPDRAFT_COMPARE(rig.text("builds/a.txt"), std::string("1"));
        UPDRAFT_COMPARE(rig.text("b.txt"), std::string("(none)"));
    }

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

    // Whoever has taken the server can change what lies on it. None of that gets onto a disk, not even a part.
    void aServerThatChangesFilesGetsNowhere()
    {
        const test::TempDir place;
        FileJobRig rig(place);
        auto engine = started(rig);
        const std::string large = text(3 * 1024 * 1024 + 17);

        const auto arrivesAfter = [&](const std::function<void(std::string&, const std::string&)>& lie)
        {
            const auto job = rig.sending({ { "large.bin", large } }, rig.folder);
            const auto other = rig.sending({ { "large.bin", large } }, rig.folder);
            const std::string file = rig.shelf + "/" + job.parcel;
            std::string bytes = Fs::readFile(file, 1 << 26).value_or("");

            REQUIRE(bytes.size() == job.size);
            lie(bytes, Fs::readFile(rig.shelf + "/" + other.parcel, 1 << 26).value_or(""));
            REQUIRE(Fs::writeFileAtomic(file, bytes));

            const std::string id = rig.order(job);

            REQUIRE(rig.over(*engine, id));
            return rig.outcome(id);
        };

        const auto flipped = [](std::string& bytes, const std::string&)
        {
            bytes[bytes.size() / 2] = char(bytes[bytes.size() / 2] ^ 1);
        };

        const auto exchanged = [](std::string& bytes, const std::string&)
        {
            constexpr std::size_t kOne = files::Parcel::kLocked;

            std::swap_ranges(bytes.begin(), bytes.begin() + kOne, bytes.begin() + kOne);
        };

        const auto anothers = [](std::string& bytes, const std::string& other)
        {
            bytes = other;
        };

        for (const auto& lie :
             std::vector<std::function<void(std::string&, const std::string&)>>{ flipped, exchanged, anothers })
        {
            const std::string outcome = arrivesAfter(lie);

            CHECK_MESSAGE(outcome.starts_with("failed/"), outcome);
            CHECK(std::filesystem::is_empty(Fs::path(rig.folder)));
        }

        const auto truth = [](std::string&, const std::string&) {};

        UPDRAFT_COMPARE(arrivesAfter(truth), std::string("applied/"));
        REQUIRE(rig.text("large.bin") == large);
    }

    // The same as a person does it in a terminal.
    void updraftctlSendsAndGets()
    {
        const test::TempDir place;
        FileJobRig rig(place);
        auto engine = started(rig);
        const std::string mine = place.filePath("mine");
        const std::string large = text(5 * 1024 * 1024 + 3);

        REQUIRE(Fs::makeDirs(mine + "/docs/empty"));
        REQUIRE(Fs::writeFileAtomic(mine + "/docs/large.bin", large));
        REQUIRE(Fs::writeFileAtomic(mine + "/a.txt", "hello"));

        const auto vouched = rig.ctl(
            { "vouch", rig.me, "--fingerprint", KeyFingerprint::of(test::TestMachines::keyOf(rig.server, rig.me)) });

        REQUIRE_MESSAGE(vouched.first == 0, vouched.second);

        const auto sent = rig.ctl(
        {
            "push", "--action", "file-job", "--send", mine + "/docs", "--send", mine + "/a.txt", "--to", rig.folder,
            "--machine", rig.me
        });

        REQUIRE_MESSAGE(sent.first == 0, sent.second);
        REQUIRE(rig.over(*engine, idIn(sent.second)));
        UPDRAFT_COMPARE(rig.outcome(idIn(sent.second)), std::string("applied/"));
        REQUIRE(rig.text("docs/large.bin") == large);
        UPDRAFT_COMPARE(rig.text("a.txt"), std::string("hello"));
        REQUIRE(Fs::existsAny(rig.folder + "/docs/empty"));

        const auto got =
            rig.ctl({ "push", "--action", "file-job", "--get", rig.folder + "/docs", "--machine", rig.me });

        REQUIRE_MESSAGE(got.first == 0, got.second);
        REQUIRE(rig.over(*engine, idIn(got.second)));

        const std::string here = place.filePath("here");
        const auto saved = rig.ctl({ "files", "--command", idIn(got.second), "--out", here });

        REQUIRE_MESSAGE(saved.first == 0, saved.second);

        const std::string folder = saved.second.substr(0, saved.second.find('\n'));

        REQUIRE_MESSAGE(Fs::readFile(folder + "/docs/large.bin", 1 << 26).value_or("") == large, saved.second);

        const auto listed = [&]
        {
            const auto queue = rig.ctl({ "file-queue", "--machine", rig.me });

            return base::Text::contains(queue.second, "done     ") && base::Text::contains(queue.second, "get ") &&
                   base::Text::contains(queue.second, rig.folder + "/docs");
        };

        REQUIRE(rig.until(*engine, listed));

        const auto nothing = rig.ctl(
            { "push", "--action", "file-job", "--send", mine + "/gone", "--to", rig.folder, "--machine", rig.me });

        REQUIRE(nothing.first == 2);

        const auto two =
            rig.ctl({ "push", "--action", "file-job", "--get", "/a", "--delete", "/b", "--machine", rig.me });

        REQUIRE(two.first == 2);
    }

private:
    static std::string idIn(const std::string& said) // "queued cmd-... (serial"
    {
        const std::size_t at = said.find("queued ");

        REQUIRE_MESSAGE(at != std::string::npos, said);
        return said.substr(at + 7, said.find(' ', at + 7) - at - 7);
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
UPDRAFT_CASE(TstFileJobs, automationHasOneFolder)
UPDRAFT_CASE(TstFileJobs, aJobOutlivesARestart)
UPDRAFT_CASE(TstFileJobs, aServerThatChangesFilesGetsNowhere)
UPDRAFT_CASE(TstFileJobs, updraftctlSendsAndGets)
