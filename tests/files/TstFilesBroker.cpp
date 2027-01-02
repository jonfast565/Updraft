// The agent's side of a files command: what the owner's settings refuse, a session from command to history, and what
// becomes of operations when somebody is let go or a switch goes off
#include "FilesAgentRig.h"

#include "support/RootText.h"
#include "support/Test.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandCodec.h"

using namespace filetest;
using base::Text;
using Kind = Operation::Kind;
using State = FileBook::State;

class TstFilesBroker
{
public:
    void ownersSettingsDecide();
    void fromCommandToHistory();
    void lettingGo();
    void switchedOff();
    void theCommandIsForOneMachine();
    void settingsAreRead();
};

void TstFilesBroker::ownersSettingsDecide()
{
    const auto said = [](auto change)
    {
        FilesAgentRig rig;

        change(rig);
        rig.makeFiles();
        rig.makeBroker();
        return rig.begin();
    };

    const auto off = [](FilesAgentRig& r)
    {
        r.config = {};
    };

    CHECK(said(off) == "files-off");

    const auto lookOnly = [](FilesAgentRig& r)
    {
        r.config.change = false;
    };

    CHECK(said(lookOnly) == "files-change-off");

    const auto asksLess = [](FilesAgentRig& r)
    {
        r.config.change = r.change = false;
    };

    CHECK(said(asksLess).empty());

    const auto two = [](FilesAgentRig& r)
    {
        r.twoPeople = true;
    };

    CHECK(said(two) == "cosign");

    const auto twoButLooks = [](FilesAgentRig& r)
    {
        r.twoPeople = true;
        r.change = false;
    };

    CHECK(said(twoButLooks).empty());

    const auto elsewhere = [](FilesAgentRig& r)
    {
        r.reportUrl = "https://fleet.example.com/";
    };

    CHECK(said(elsewhere) == "relay-host");
}

void TstFilesBroker::fromCommandToHistory()
{
    FilesAgentRig rig;

    rig.there.file("a.txt", "secretword");
    rig.there.folder("in");
    rig.makeFiles();
    rig.makeBroker();
    REQUIRE(rig.begin().empty());
    CHECK(rig.broker->start(rig.command(), FilesAgentRig::kAnna) == "busy");
    REQUIRE_MESSAGE(rig.join(), rig.said());
    CHECK(rig.list(rig.home.filePath("state")).second == "own"); // its keys

    CHECK(rig.answer(rig.v->add({ Kind::Copy, { rig.there.at("a.txt") }, rig.there.at("in") })).empty());
    CHECK(rig.answer(rig.v->add({ Kind::Delete, { rig.there.at("none") } })).empty());
    REQUIRE(rig.idle());
    CHECK(rig.there.text("in/a.txt") == "secretword");
    rig.leave();

    REQUIRE(rig.results.size() == 1);
    CHECK(rig.results.begin()->second == "applied/ended-by-viewer");
    CHECK(rig.notices == "Anna opened this computer's files\nAnna closed this computer's files\n");

    for (const std::string& line :
         {
             std::string("Anna opened them"),
             "info files: Anna: copy " + rig.there.at("a.txt") + " to " + rig.there.at("in") + ": done",
             "warn files: Anna: delete " + rig.there.at("none") + ": not done (gone", std::string("2 operations")
         })
    {
        CHECK_MESSAGE(Text::contains(rig.history, line), rig.history);
    }

    CHECK_FALSE(Text::contains(rig.history, "secretword"));
}

// What somebody asked for doesn't outlive their right to ask for it.
void TstFilesBroker::lettingGo()
{
    FilesAgentRig rig;

    rig.there.file("a.txt", "1");
    rig.makeFiles();

    Operation op
    {
        Kind::Get,
        {
            rig.there.at("a.txt")
        }
    };

    op.by = "Anna";
    op.account = "anna";
    REQUIRE(rig.files->desk().add(op) != 0);
    rig.files->trustChanged();
    CHECK_FALSE(rig.files->rows().front().over());
    rig.allowed = false;
    rig.files->trustChanged();

    const auto removed = [&]
    {
        return rig.files->rows().front().state == State::Removed;
    };

    CHECK(test::Wait::waitFor(removed));
    CHECK(Text::contains(rig.history, "no longer allowed"));
}

void TstFilesBroker::switchedOff()
{
    FilesAgentRig rig;

    rig.there.file("a.txt", "1");
    rig.makeFiles();

    Operation get
    {
        Kind::Get,
        {
            rig.there.at("a.txt")
        }
    };

    Operation send
    {
        Kind::Send,
        {
            "b.txt"
        },
        rig.there.at("in")
    };

    get.by = send.by = "Anna";
    get.account = send.account = "anna";
    REQUIRE(rig.files->desk().add(get) != 0);
    REQUIRE(rig.files->desk().add(send) != 0);
    rig.files.reset();
    rig.config.change = false;
    rig.makeFiles();

    REQUIRE(rig.files->rows().size() == 2);

    // a worker may have begun it already, and then it ends with its step
    const auto removed = [&]
    {
        return rig.files->rows()[1].state == State::Removed;
    };

    CHECK(test::Wait::waitFor(removed));
    CHECK_FALSE(rig.files->rows()[0].over());
}

void TstFilesBroker::theCommandIsForOneMachine()
{
    FilesAgentRig rig;
    rig.session = fleet::FilesGrant::newSession();
    rig.keys = sealed::Handshake::KeyPair::make();

    const std::string good = fleet::CommandCodec::encode(rig.command());
    std::string why;
    const auto back = fleet::CommandCodec::decode(good, &why);

    REQUIRE_MESSAGE(back, why);
    CHECK(back->files.change);
    CHECK(back->sessionGrant() == &back->files);

    const auto refused = [&](auto change, const std::string& words)
    {
        base::Json parsed = *base::Json::parse(good);

        change(parsed);
        CHECK_FALSE(fleet::CommandCodec::decode(parsed.dump(), &why));
        CHECK_MESSAGE(Text::contains(why, words), why);
    };

    const auto all = [](base::Json& j)
    {
        j.set("all", true);
    };

    refused(all, "exactly one machine");

    const auto other = [](base::Json& j)
    {
        j.set("action", "manage");
    };

    refused(other, "manage needs its grant");

    const auto scope = [](base::Json& j)
    {
        base::Json files = j["files"];

        j.set("files", files.set("scope", "all"));
    };

    refused(scope, "files.scope");
}

void TstFilesBroker::settingsAreRead()
{
    const auto read = [](const std::string& files)
    {
        return agent::AgentConfig::fromJson(R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                                            R"(","products":[],"files":)" +
                                                files + "}",
                                            nullptr);
    };

    const auto none = read("{}");

    REQUIRE(none);
    CHECK_FALSE(none->files.enabled);
    CHECK_FALSE(none->files.change);
    CHECK(none->files.atOnce == 4);

    const auto some = read(R"({"enabled":true,"folders":["/srv"],"at_once":2})");

    REQUIRE(some);
    CHECK(some->files.folders == std::vector<std::string>{ "/srv" });

    for (const char* bad :
    {
        R"({"folders":["srv"]})", R"({"folders":"/srv"})", R"({"folders":[1]})", R"({"at_once":0})",
        R"({"at_once":17})", R"({"max_minutes":0})", R"({"max_gib":0})"
    })
    {
        CHECK_MESSAGE(!read(bad), bad);
    }
}

UPDRAFT_CASE(TstFilesBroker, ownersSettingsDecide)
UPDRAFT_CASE(TstFilesBroker, fromCommandToHistory)
UPDRAFT_CASE(TstFilesBroker, lettingGo)
UPDRAFT_CASE(TstFilesBroker, switchedOff)
UPDRAFT_CASE(TstFilesBroker, theCommandIsForOneMachine)
UPDRAFT_CASE(TstFilesBroker, settingsAreRead)
