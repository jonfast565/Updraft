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
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/CommandExecutor.h"
#include "updraft/agent/FetchQueue.h"
#include "updraft/agent/FileFetcher.h"
#include "updraft/agent/QueuedFetch.h"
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
    QueuedFetch q;
    q.command = id;
    q.fetch.name = name;
    q.fetch.url = "https://mirror.example.com/" + name;
    q.fetch.sha256 = std::string(64, 'a');
    q.fetch.size = 1000;
    q.seq = 1;
    return q;
}

}

class TstFileFetcher
{
public:
    void downloadsVerifiesAndSendsNoCredentials()
    {
        FileFetcherRig r;
        REQUIRE(r.start());
        const auto res = r.run(r.fetch());
        UPDRAFT_COMPARE(res.outcome, std::string("applied"));
        UPDRAFT_COMPARE(res.code, std::string(""));
        UPDRAFT_COMPARE(base::Fs::readFile(r.downloads.filePath("os.iso"), 1 << 20).value_or(""), r.image);
        REQUIRE(!test::File::exists(r.downloads.filePath("os.iso.part")));
        REQUIRE(base::Text::contains(r.output(), "Downloading os.iso"));
        REQUIRE(base::Text::contains(r.output(), "os.iso: verified"));

        for (const auto& q : r.host->requests())
        {
            REQUIRE(!q.headers.contains("authorization"));
        }

        UPDRAFT_COMPARE(r.chunks.front().seq, std::int64_t(1));
    }

    void aFileAlreadyInPlaceIsCheckedNotFetchedAgain()
    {
        FileFetcherRig r;
        REQUIRE(r.start());
        REQUIRE(r.run(r.fetch()).outcome == "applied");
        const std::size_t before = r.gets();
        const auto res = r.run(r.fetch());
        UPDRAFT_COMPARE(res.outcome, std::string("applied"));
        UPDRAFT_COMPARE(res.code, std::string("present"));
        UPDRAFT_COMPARE(r.gets(), before);
    }

    void anotherFileOfThatNameIsNeverReplaced()
    {
        FileFetcherRig r;
        REQUIRE(r.start());
        REQUIRE(base::Fs::writeFileAtomic(r.downloads.filePath("os.iso"), "the owner's own file"));
        const auto res = r.run(r.fetch());
        UPDRAFT_COMPARE(res.outcome, std::string("failed"));
        UPDRAFT_COMPARE(res.code, std::string("exists"));
        UPDRAFT_COMPARE(base::Fs::readFile(r.downloads.filePath("os.iso"), 100).value_or(""),
                        std::string("the owner's own file"));
        UPDRAFT_COMPARE(r.gets(), std::size_t(0));
    }

    // A wrong hash is not fetched again and again (it would be the whole image each time), and nothing is left behind.
    void aWrongHashFailsOnceAndLeavesNothing()
    {
        FileFetcherRig r;
        REQUIRE(r.start());
        fleet::Fetch f = r.fetch();
        f.sha256 = std::string(64, 'a');
        const auto res = r.run(f);
        UPDRAFT_COMPARE(res.outcome, std::string("failed"));
        UPDRAFT_COMPARE(res.code, std::string("hash"));
        UPDRAFT_COMPARE(r.gets(), std::size_t(1));
        REQUIRE(!test::File::exists(r.downloads.filePath("os.iso")));
        REQUIRE(!test::File::exists(r.downloads.filePath("os.iso.part")));
    }

    void aRedirectOffTheOwnersHostsFails()
    {
        FileFetcherRig r;
        REQUIRE(r.start());
        test::TempDir other;
        REQUIRE(base::Fs::writeFileAtomic(other.filePath("os.iso"), r.image));
        test::StaticHost elsewhere(other.path());
        REQUIRE(elsewhere.start());
        r.host->redirectSuffix = ".iso";
        r.host->redirectTo = test::Url("http://localhost:" + std::to_string(elsewhere.baseUrl().port()) + "/");
        const auto res = r.run(r.fetch());
        UPDRAFT_COMPARE(res.outcome, std::string("failed"));
        UPDRAFT_COMPARE(res.code, std::string("host"));
        UPDRAFT_COMPARE(elsewhere.requests().size(), std::size_t(0));
    }

    // Output numbering goes on from where a fetch was when the agent stopped, so the server keeps the new lines.
    // Paused, the transfer stops and the part fetched stays; resumed, it goes on (a Range request for what is left)
    // and the whole file is checked against the signed hash as always. Stopped while paused, it ends as cancelled.
    void aPausedFetchGoesOnWhereItStopped()
    {
        FileFetcherRig r;
        REQUIRE(r.start());
        r.host->hold = true;
        FileFetcher::Options o;
        FileFetcher::Host h;
        h.chunk = [&r](const ScriptChunk& c)
        {
            r.chunks.push_back(c);
        };

        h.done = [&r](const FileFetcher::Result& res)
        {
            r.result = res;
        };

        r.fetcher = std::make_unique<FileFetcher>(r.http, test::TestLoop::loop(), r.config(), o, h);
        r.fetcher->start(r.fetch());
        const auto done = [&]
        {
            return r.gets() == 1;
        };

        test::Wait::waitFor(done, 5000);
        REQUIRE(r.fetcher->pause());
        REQUIRE(r.fetcher->paused());
        REQUIRE(!r.fetcher->pause());
        r.host->hold = false;
        const auto never = []
        {
            return false;
        };

        test::Wait::waitFor(never, 300);
        REQUIRE(!r.result); // a pause is not an end
        REQUIRE(base::Text::contains(r.output(), "paused at"));
        REQUIRE(r.fetcher->resume());
        const auto hasResult = [&]
        {
            return r.result.has_value();
        };

        test::Wait::waitFor(hasResult, 15000);
        REQUIRE(r.result);
        UPDRAFT_COMPARE(r.result->outcome, std::string("applied"));
        UPDRAFT_COMPARE(base::Fs::readFile(r.downloads.filePath("os.iso"), 1 << 20).value_or(""), r.image);
        UPDRAFT_COMPARE(r.gets(), std::size_t(2));
        REQUIRE(base::Text::contains(r.output(), "resuming"));
        REQUIRE(base::Text::contains(r.output(), "os.iso: verified"));

        FileFetcherRig s;
        REQUIRE(s.start());
        s.host->hold = true;
        const auto keepChunk = [&s](const ScriptChunk& c)
        {
            s.chunks.push_back(c);
        };

        const auto keepResult = [&s](const FileFetcher::Result& res)
        {
            s.result = res;
        };

        s.fetcher =
            std::make_unique<FileFetcher>(s.http, test::TestLoop::loop(), s.config(), o, FileFetcher::Host
            {
                keepChunk,
                keepResult
            });
        s.fetcher->start(s.fetch());
        const auto hasAsked = [&]
        {
            return s.gets() == 1;
        };

        test::Wait::waitFor(hasAsked, 5000);
        REQUIRE(s.fetcher->pause());
        s.host->hold = false;
        s.fetcher->cancel();
        const auto hasSecondResult = [&]
        {
            return s.result.has_value();
        };

        test::Wait::waitFor(hasSecondResult, 5000);
        REQUIRE(s.result);
        UPDRAFT_COMPARE(s.result->outcome, std::string("failed"));
        UPDRAFT_COMPARE(s.result->code, std::string("cancelled"));
        REQUIRE(!test::File::exists(s.downloads.filePath("os.iso")));
        const auto neverAgain = []
        {
            return false;
        };

        test::Wait::waitFor(neverAgain,
                            300); // the host answers the request it held before it goes
    }

    void aResumedFetchGoesOnNumberingItsOutput()
    {
        FileFetcherRig r;
        REQUIRE(r.start());
        REQUIRE(r.run(r.fetch(), 41).outcome == "applied");
        UPDRAFT_COMPARE(r.chunks.front().seq, std::int64_t(42));
    }

    void theOwnersSettingsDecideWhatIsRefused()
    {
        FileFetcherRig r;
        REQUIRE(r.start());
        const fleet::Fetch f = r.fetch();
        AgentConfig::Downloads d = r.config();
        UPDRAFT_COMPARE(FileFetcher::refusal(d, f), std::string(""));
        d.maxGib = 1;
        fleet::Fetch big = f;
        big.size = std::int64_t(2) << 30;
        UPDRAFT_COMPARE(FileFetcher::refusal(d, big), std::string("size"));
        d.hosts = {}; // no hosts named: nothing is allowed (never "any host")
        UPDRAFT_COMPARE(FileFetcher::refusal(d, f), std::string("host"));
        d.hosts = { "mirror.example.com" };
        UPDRAFT_COMPARE(FileFetcher::refusal(d, f), std::string("host"));
        d.enabled = false;
        UPDRAFT_COMPARE(FileFetcher::refusal(d, f), std::string("downloads-off"));
        UPDRAFT_COMPARE(FileFetcher::sizeText(5'046'586'573), std::string("4.7 GiB"));
    }

    void theExecutorRefusesUnlessTheOwnerAllows()
    {
        fleet::Command c;
        c.action = fleet::CommandAction::Fetch;
        FileFetcherFakeTarget t;

        for (const char* why : { "downloads-off", "host", "size", "busy" })
        {
            t.refusal = why;
            const auto res = CommandExecutor(t).run(c);
            UPDRAFT_COMPARE(res.outcome, std::string("refused"));
            UPDRAFT_COMPARE(res.code, std::string(why));
            REQUIRE(!t.started);
        }

        t.refusal.clear();
        const auto res = CommandExecutor(t).run(c);
        UPDRAFT_COMPARE(res.code, std::string("started"));
        REQUIRE(t.started);
        t.waits = true; // behind another fetch: applied, and not final until its turn comes and it ends
        const auto waiting = CommandExecutor(t).run(c);
        UPDRAFT_COMPARE(waiting.outcome, std::string("applied"));
        UPDRAFT_COMPARE(waiting.code, std::string("queued"));
    }

    // Fetches that arrive while one downloads wait in order, up to a limit, and survive a restart.
    void fetchesWaitTheirTurnInOrder()
    {
        FetchQueue q;
        REQUIRE(q.push(queued("cmd-1", "a.iso")));
        REQUIRE(q.push(queued("cmd-2", "b.iso")));
        REQUIRE(!q.push(queued("cmd-1", "a.iso"))); // the same command twice
        REQUIRE(q.holds("cmd-2"));
        const FetchQueue back = FetchQueue::fromJson(q.toJson());
        UPDRAFT_COMPARE(back.size(), std::size_t(2));
        UPDRAFT_COMPARE(q.next()->command, std::string("cmd-1"));
        UPDRAFT_COMPARE(q.next()->fetch.name, std::string("b.iso"));
        REQUIRE(!q.next());
        UPDRAFT_COMPARE(q.toJson(), std::string("[]"));

        for (std::size_t i = 0; i < FetchQueue::kMaxWaiting; ++i)
        {
            REQUIRE(q.push(queued("cmd-" + std::to_string(i), "f.iso")));
        }

        REQUIRE(q.full());
        REQUIRE(!q.push(queued("cmd-more", "g.iso")));
    }

    // A held fetch keeps its place but is passed over until it is let go; a removed one is gone.
    void queuedFetchesCanBeHeldOrRemoved()
    {
        FetchQueue q;
        q.push(queued("cmd-1", "a.iso"));
        q.push(queued("cmd-2", "b.iso"));
        q.push(queued("cmd-3", "c.iso"));
        REQUIRE(q.hold("cmd-1", true));
        REQUIRE(q.held("cmd-1"));
        REQUIRE(!q.hold("cmd-9", true));
        REQUIRE(q.remove("cmd-2"));
        REQUIRE(!q.remove("cmd-2"));
        UPDRAFT_COMPARE(q.next()->command, std::string("cmd-3"));
        REQUIRE(!q.next()); // only the held one is left
        REQUIRE(q.holds("cmd-1"));
        q.hold("cmd-1", false);
        UPDRAFT_COMPARE(q.next()->command, std::string("cmd-1"));
    }

    // A saved entry that is not a valid fetch is dropped and named (it gets a final result), never run.
    void aDamagedSavedQueueDropsOnlyTheBadEntries()
    {
        FetchQueue q;
        q.push(queued("cmd-1", "a.iso"));
        q.push(queued("cmd-2", "../etc.iso"));
        q.push(queued("cmd-3", "c.iso"));
        std::string json = q.toJson();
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
            const auto c =
                AgentConfig::fromJson(R"({"policy_repo":"acme/policy","root_certificate":")" UPDRAFT_TEST_ROOT
                                      R"(","state_dir":"/var/lib/updraft")" +
                                          (downloads.empty() ? std::string() : ",\"downloads\":" + downloads) + "}",
                                      &err);
            return c ? std::optional(c->downloads) : std::nullopt;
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
