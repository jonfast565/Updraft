// FileFetcher: a signed fetch into the owner's downloads folder, against a local static host.
#include "FileFetcherFakeTarget.h"
#include "FileFetcherRig.h"
#include "support/File.h"
#include "support/RootText.h"
#include "support/StaticHost.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestLoop.h"
#include "support/Wait.h"
#include "updraft/agent/CommandExecutor.h"
#include "updraft/agent/FetchQueue.h"
#include "updraft/agent/FileFetcher.h"
#include "updraft/agent/QueuedFetch.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <optional>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;

namespace
{

QueuedFetch queued(const std::string& id, const std::string& name)
{
    QueuedFetch fetch;
    fetch.command = id;
    fetch.fetch.name = name;
    fetch.fetch.url = "https://mirror.example.com/" + name;
    fetch.fetch.sha256 = std::string(64, 'a');
    fetch.fetch.size = 1000;
    fetch.seq = 1;

    return fetch;
}

}

class TstFileFetcher
{
public:
    void downloadsVerifiesAndSendsNoCredentials()
    {
        FileFetcherRig rig;

        REQUIRE(rig.start());

        const auto res = rig.run(rig.fetch());

        UPDRAFT_COMPARE(res.outcome, std::string("applied"));
        UPDRAFT_COMPARE(res.code, std::string(""));
        UPDRAFT_COMPARE(base::Fs::readFile(rig.downloads.filePath("os.iso"), 1 << 20).value_or(""), rig.image);
        REQUIRE(!test::File::exists(rig.downloads.filePath("os.iso.part")));
        REQUIRE(base::Text::contains(rig.output(), "Downloading os.iso"));
        REQUIRE(base::Text::contains(rig.output(), "os.iso: verified"));

        for (const auto& q : rig.host->requests())
        {
            REQUIRE(!q.headers.contains("authorization"));
        }

        UPDRAFT_COMPARE(rig.chunks.front().seq, std::int64_t(1));
    }

    void aFileAlreadyInPlaceIsCheckedNotFetchedAgain()
    {
        FileFetcherRig rig;

        REQUIRE(rig.start());
        REQUIRE(rig.run(rig.fetch()).outcome == "applied");

        const std::size_t before = rig.gets();
        const auto res = rig.run(rig.fetch());

        UPDRAFT_COMPARE(res.outcome, std::string("applied"));
        UPDRAFT_COMPARE(res.code, std::string("present"));
        UPDRAFT_COMPARE(rig.gets(), before);
    }

    void anotherFileOfThatNameIsNeverReplaced()
    {
        FileFetcherRig rig;

        REQUIRE(rig.start());
        REQUIRE(base::Fs::writeFileAtomic(rig.downloads.filePath("os.iso"), "the owner's own file"));

        const auto res = rig.run(rig.fetch());

        UPDRAFT_COMPARE(res.outcome, std::string("failed"));
        UPDRAFT_COMPARE(res.code, std::string("exists"));
        UPDRAFT_COMPARE(base::Fs::readFile(rig.downloads.filePath("os.iso"), 100).value_or(""),
                        std::string("the owner's own file"));
        UPDRAFT_COMPARE(rig.gets(), std::size_t(0));
    }

    // A wrong hash is not fetched again and again (it would be the whole image each time), and nothing is left behind.
    void aWrongHashFailsOnceAndLeavesNothing()
    {
        FileFetcherRig rig;

        REQUIRE(rig.start());

        fleet::Fetch fetch = rig.fetch();
        fetch.sha256 = std::string(64, 'a');
        const auto res = rig.run(fetch);

        UPDRAFT_COMPARE(res.outcome, std::string("failed"));
        UPDRAFT_COMPARE(res.code, std::string("hash"));
        UPDRAFT_COMPARE(rig.gets(), std::size_t(1));
        REQUIRE(!test::File::exists(rig.downloads.filePath("os.iso")));
        REQUIRE(!test::File::exists(rig.downloads.filePath("os.iso.part")));
    }

    void aRedirectOffTheOwnersHostsFails()
    {
        FileFetcherRig rig;

        REQUIRE(rig.start());

        test::TempDir other;

        REQUIRE(base::Fs::writeFileAtomic(other.filePath("os.iso"), rig.image));

        test::StaticHost elsewhere(other.path());

        REQUIRE(elsewhere.start());
        rig.host->redirectSuffix = ".iso";
        rig.host->redirectTo = test::Url("http://localhost:" + std::to_string(elsewhere.baseUrl().port()) + "/");

        const auto res = rig.run(rig.fetch());

        UPDRAFT_COMPARE(res.outcome, std::string("failed"));
        UPDRAFT_COMPARE(res.code, std::string("host"));
        UPDRAFT_COMPARE(elsewhere.requests().size(), std::size_t(0));
    }

    // Output numbering goes on from where a fetch was when the agent stopped, so the server keeps the new lines.
    // Paused, the transfer stops and the part fetched stays; resumed, it goes on (a Range request for what is left)
    // and the whole file is checked against the signed hash as always. Stopped while paused, it ends as cancelled.
    void aPausedFetchGoesOnWhereItStopped()
    {
        FileFetcherRig rig;

        REQUIRE(rig.start());
        rig.host->hold = true;

        FileFetcher::Options options;
        FileFetcher::Host host;

        host.chunk = [&rig](const ScriptChunk& c)
        {
            rig.chunks.push_back(c);
        };

        host.done = [&rig](const FileFetcher::Result& res)
        {
            rig.result = res;
        };

        rig.fetcher = std::make_unique<FileFetcher>(rig.http, test::TestLoop::loop(), rig.config(), options, host);
        rig.fetcher->start(rig.fetch());

        const auto done = [&]
        {
            return rig.gets() == 1;
        };

        test::Wait::waitFor(done, 5000);
        REQUIRE(rig.fetcher->pause());
        REQUIRE(rig.fetcher->paused());
        REQUIRE(!rig.fetcher->pause());
        rig.host->hold = false;

        const auto never = []
        {
            return false;
        };

        test::Wait::waitFor(never, 300);
        REQUIRE(!rig.result); // a pause is not an end
        REQUIRE(base::Text::contains(rig.output(), "paused at"));
        REQUIRE(rig.fetcher->resume());

        const auto hasResult = [&]
        {
            return rig.result.has_value();
        };

        test::Wait::waitFor(hasResult, 15000);
        REQUIRE(rig.result);
        UPDRAFT_COMPARE(rig.result->outcome, std::string("applied"));
        UPDRAFT_COMPARE(base::Fs::readFile(rig.downloads.filePath("os.iso"), 1 << 20).value_or(""), rig.image);
        UPDRAFT_COMPARE(rig.gets(), std::size_t(2));
        REQUIRE(base::Text::contains(rig.output(), "resuming"));
        REQUIRE(base::Text::contains(rig.output(), "os.iso: verified"));

        FileFetcherRig fileFetcherRig;

        REQUIRE(fileFetcherRig.start());
        fileFetcherRig.host->hold = true;

        const auto keepChunk = [&fileFetcherRig](const ScriptChunk& c)
        {
            fileFetcherRig.chunks.push_back(c);
        };

        const auto keepResult = [&fileFetcherRig](const FileFetcher::Result& res)
        {
            fileFetcherRig.result = res;
        };

        fileFetcherRig.fetcher =
            std::make_unique<FileFetcher>(fileFetcherRig.http, test::TestLoop::loop(), fileFetcherRig.config(), options,
                                          FileFetcher::Host
                                          {
                                              keepChunk,
                                              keepResult
                                          });
        fileFetcherRig.fetcher->start(fileFetcherRig.fetch());

        const auto hasAsked = [&]
        {
            return fileFetcherRig.gets() == 1;
        };

        test::Wait::waitFor(hasAsked, 5000);
        REQUIRE(fileFetcherRig.fetcher->pause());
        fileFetcherRig.host->hold = false;
        fileFetcherRig.fetcher->cancel();

        const auto hasSecondResult = [&]
        {
            return fileFetcherRig.result.has_value();
        };

        test::Wait::waitFor(hasSecondResult, 5000);
        REQUIRE(fileFetcherRig.result);
        UPDRAFT_COMPARE(fileFetcherRig.result->outcome, std::string("failed"));
        UPDRAFT_COMPARE(fileFetcherRig.result->code, std::string("cancelled"));
        REQUIRE(!test::File::exists(fileFetcherRig.downloads.filePath("os.iso")));

        const auto neverAgain = []
        {
            return false;
        };

        test::Wait::waitFor(neverAgain,
                            300); // the host answers the request it held before it goes
    }

    void aResumedFetchGoesOnNumberingItsOutput()
    {
        FileFetcherRig rig;

        REQUIRE(rig.start());
        REQUIRE(rig.run(rig.fetch(), 41).outcome == "applied");
        UPDRAFT_COMPARE(rig.chunks.front().seq, std::int64_t(42));
    }

    void theOwnersSettingsDecideWhatIsRefused()
    {
        FileFetcherRig rig;

        REQUIRE(rig.start());

        const fleet::Fetch fetch = rig.fetch();
        AgentConfig::Downloads downloads = rig.config();

        UPDRAFT_COMPARE(FileFetcher::refusal(downloads, fetch), std::string(""));
        downloads.maxGib = 1;

        fleet::Fetch big = fetch;
        big.size = std::int64_t(2) << 30;

        UPDRAFT_COMPARE(FileFetcher::refusal(downloads, big), std::string("size"));
        downloads.hosts = {}; // no hosts named: nothing is allowed (never "any host")
        UPDRAFT_COMPARE(FileFetcher::refusal(downloads, fetch), std::string("host"));
        downloads.hosts = { "mirror.example.com" };
        UPDRAFT_COMPARE(FileFetcher::refusal(downloads, fetch), std::string("host"));
        downloads.enabled = false;
        UPDRAFT_COMPARE(FileFetcher::refusal(downloads, fetch), std::string("downloads-off"));
        UPDRAFT_COMPARE(FileFetcher::sizeText(5'046'586'573), std::string("4.7 GiB"));
    }

    void theExecutorRefusesUnlessTheOwnerAllows()
    {
        fleet::Command command;
        command.action = fleet::CommandAction::Fetch;
        FileFetcherFakeTarget target;

        for (const char* why : { "downloads-off", "host", "size", "busy" })
        {
            target.refusal = why;

            const auto res = CommandExecutor(target).run(command);

            UPDRAFT_COMPARE(res.outcome, std::string("refused"));
            UPDRAFT_COMPARE(res.code, std::string(why));
            REQUIRE(!target.started);
        }

        target.refusal.clear();

        const auto res = CommandExecutor(target).run(command);

        UPDRAFT_COMPARE(res.code, std::string("started"));
        REQUIRE(target.started);
        target.waits = true; // behind another fetch: applied, and not final until its turn comes and it ends

        const auto waiting = CommandExecutor(target).run(command);

        UPDRAFT_COMPARE(waiting.outcome, std::string("applied"));
        UPDRAFT_COMPARE(waiting.code, std::string("queued"));
    }

    // Fetches that arrive while one downloads wait in order, up to a limit, and survive a restart.
    void fetchesWaitTheirTurnInOrder()
    {
        FetchQueue queue;

        REQUIRE(queue.push(queued("cmd-1", "a.iso")));
        REQUIRE(queue.push(queued("cmd-2", "b.iso")));
        REQUIRE(!queue.push(queued("cmd-1", "a.iso"))); // the same command twice
        REQUIRE(queue.holds("cmd-2"));

        const FetchQueue back = FetchQueue::fromJson(queue.toJson());

        UPDRAFT_COMPARE(back.size(), std::size_t(2));
        UPDRAFT_COMPARE(queue.next()->command, std::string("cmd-1"));
        UPDRAFT_COMPARE(queue.next()->fetch.name, std::string("b.iso"));
        REQUIRE(!queue.next());
        UPDRAFT_COMPARE(queue.toJson(), std::string("[]"));

        for (std::size_t i = 0; i < FetchQueue::kMaxWaiting; ++i)
        {
            REQUIRE(queue.push(queued("cmd-" + std::to_string(i), "f.iso")));
        }

        REQUIRE(queue.full());
        REQUIRE(!queue.push(queued("cmd-more", "g.iso")));
    }

    // A held fetch keeps its place but is passed over until it is let go; a removed one is gone.
    void queuedFetchesCanBeHeldOrRemoved()
    {
        FetchQueue queue;

        queue.push(queued("cmd-1", "a.iso"));
        queue.push(queued("cmd-2", "b.iso"));
        queue.push(queued("cmd-3", "c.iso"));
        REQUIRE(queue.hold("cmd-1", true));
        REQUIRE(queue.held("cmd-1"));
        REQUIRE(!queue.hold("cmd-9", true));
        REQUIRE(queue.remove("cmd-2"));
        REQUIRE(!queue.remove("cmd-2"));
        UPDRAFT_COMPARE(queue.next()->command, std::string("cmd-3"));
        REQUIRE(!queue.next()); // only the held one is left
        REQUIRE(queue.holds("cmd-1"));
        queue.hold("cmd-1", false);
        UPDRAFT_COMPARE(queue.next()->command, std::string("cmd-1"));
    }

    // A saved entry that is not a valid fetch is dropped and named (it gets a final result), never run.
    void aDamagedSavedQueueDropsOnlyTheBadEntries()
    {
        FetchQueue queue;

        queue.push(queued("cmd-1", "a.iso"));
        queue.push(queued("cmd-2", "../etc.iso"));
        queue.push(queued("cmd-3", "c.iso"));

        std::string json = queue.toJson();
        std::vector<std::string> dropped;
        FetchQueue back = FetchQueue::fromJson(json, &dropped);

        UPDRAFT_COMPARE(back.size(), std::size_t(2));
        UPDRAFT_COMPARE(dropped, std::vector<std::string>{ "cmd-2" });
        UPDRAFT_COMPARE(back.next()->command, std::string("cmd-1"));
        UPDRAFT_COMPARE(back.next()->command, std::string("cmd-3"));
        REQUIRE(FetchQueue::fromJson("not json").empty());
        REQUIRE(FetchQueue::fromJson("").empty());
    }

    void theDownloadsSettingsAreChecked()
    {
        const auto cfg = [](const std::string& downloads)
        {
            std::string err;
            const auto config =
                AgentConfig::fromJson(R"({"policy_repo":"acme/policy","root_certificate":")" UPDRAFT_TEST_ROOT
                                      R"(","state_dir":"/var/lib/updraft")" +
                                          (downloads.empty() ? std::string() : ",\"downloads\":" + downloads) + "}",
                                      &err);

            return config ? std::optional(config->downloads) : std::nullopt;
        };

        const auto off = cfg("");

        REQUIRE(off);
        REQUIRE(!off->enabled);
        UPDRAFT_COMPARE(off->dir, std::string("/var/lib/updraft/downloads"));

        const auto on =
            cfg(R"({"enabled":true,"dir":"/srv/isos","hosts":["Mirror.Example.com","127.0.0.1"],"max_gib":20})");

        REQUIRE(on);
        UPDRAFT_COMPARE(on->dir, std::string("/srv/isos"));
        UPDRAFT_COMPARE(on->maxGib, 20);
        UPDRAFT_COMPARE(on->hosts.size(), std::size_t(2));
        REQUIRE(!cfg(R"({"enabled":true,"dir":"isos"})"));
        REQUIRE(!cfg(R"({"max_gib":0})"));
        REQUIRE(!cfg(R"({"max_gib":65})"));
        REQUIRE(!cfg(R"({"hosts":["https://mirror.example.com"]})"));
    }
};

UPDRAFT_CASE(TstFileFetcher, downloadsVerifiesAndSendsNoCredentials)
UPDRAFT_CASE(TstFileFetcher, aFileAlreadyInPlaceIsCheckedNotFetchedAgain)
UPDRAFT_CASE(TstFileFetcher, anotherFileOfThatNameIsNeverReplaced)
UPDRAFT_CASE(TstFileFetcher, aWrongHashFailsOnceAndLeavesNothing)
UPDRAFT_CASE(TstFileFetcher, aRedirectOffTheOwnersHostsFails)
UPDRAFT_CASE(TstFileFetcher, aResumedFetchGoesOnNumberingItsOutput)
UPDRAFT_CASE(TstFileFetcher, aPausedFetchGoesOnWhereItStopped)
UPDRAFT_CASE(TstFileFetcher, queuedFetchesCanBeHeldOrRemoved)
UPDRAFT_CASE(TstFileFetcher, theOwnersSettingsDecideWhatIsRefused)
UPDRAFT_CASE(TstFileFetcher, theExecutorRefusesUnlessTheOwnerAllows)
UPDRAFT_CASE(TstFileFetcher, theDownloadsSettingsAreChecked)
UPDRAFT_CASE(TstFileFetcher, fetchesWaitTheirTurnInOrder)
UPDRAFT_CASE(TstFileFetcher, aDamagedSavedQueueDropsOnlyTheBadEntries)
