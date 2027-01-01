// +--------------------------------------------------------------------------------------------------+
// | File:        FilesAgentRig.h                                                                     |
// | Description: The agent's side of a files command, with a console that joins it.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FileRig.h"
#include "support/Joined.h"
#include "support/TempDir.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "updraft/agent_run/MachineFiles.h"
#include "updraft/agent_sessions/FilesBroker.h"
#include "updraft/fleet/CommandBuilder.h"

namespace filetest
{

// The agent's side of a files command, with a console that joins it.
struct FilesAgentRig : FileRig
{
    static inline const fleet::ApprovedBy kAnna
    {
        {
            { "anna", "Anna", std::string(64, '0') }
        }
    };

    test::TempDir home;
    std::map<std::string, std::string> results;
    std::string history;
    std::string notices;
    agent::FilesConfig config{ true, true };
    bool twoPeople = false;
    bool change = true;
    bool allowed = true;
    std::string reportUrl = "http://127.0.0.1:1/v1/report";
    std::unique_ptr<agent::MachineIdentity> me;
    std::unique_ptr<agent::MachineFiles> files;
    std::unique_ptr<agent::FilesBroker> broker;

    void makeFiles()
    {
        agent::MachineFiles::Host host;

        host.record = [this](const std::string& level, const std::string& text)
        {
            history += level + " " + text + "\n";
        };

        host.changed = [] {};

        host.allowed = [this](const Operation&)
        {
            return allowed;
        };

        files = std::make_unique<agent::MachineFiles>(
            test::TestLoop::loop(),
            agent::MachineFiles::Options
            {
                config,
                home.filePath("files.json"),
                { home.filePath("state") }
            },
            std::move(host));
    }

    void makeBroker()
    {
        agent::SessionAccess access;
        access.reportUrl = reportUrl;
        access.machineId = machineId;
        access.identity = (me = test::Joined::in(home.filePath("state"), machineId, machine)).get();

        access.ticket = [](const std::string& s)
        {
            return fleet::RelayTicket::agent("report", s);
        };

        access.twoPeople = [this]
        {
            return twoPeople;
        };

        access.connect = [this](const std::string&, const std::string&, const std::string&)
        {
            return link(true);
        };

        agent::SessionBroker::Host host;

        host.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
        {
            results[id] = outcome + "/" + code;
        };

        host.chunk = [this](const std::string&, const agent::ScriptChunk& c)
        {
            history += c.data;
        };

        host.log = [this](const std::string&, const std::string& m)
        {
            history += m + "\n";
        };

        host.notice = [this](const std::string& t)
        {
            notices += t + "\n";
        };

        broker = std::make_unique<agent::FilesBroker>(
            test::TestLoop::loop(), agent::FilesBroker::Options
            {
                std::move(access),
                *files
            }, std::move(host));
    }

    fleet::Command command() const
    {
        fleet::FilesGrant grant;
        grant.session = session;
        grant.viewerKey = keys.publicKey;
        grant.relay = relay->scheme() + "://127.0.0.1:" + std::to_string(relay->port());
        grant.change = change;
        const auto built = fleet::CommandBuilder::buildFiles(grant, machineId, base::Time::now(), 0, 10);

        REQUIRE_MESSAGE(built.command, built.error);

        fleet::Command command = *built.command;
        command.account = "anna";

        return command;
    }

    // What the broker says to a new session.
    std::string begin()
    {
        session = fleet::FilesGrant::newSession();
        relay->allow(session, base::Time::now() + std::chrono::minutes(5));
        welcome.reset();
        viewerEnded.clear();
        keys = sealed::Handshake::KeyPair::make();
        return broker->start(command(), kAnna);
    }

    bool join()
    {
        startViewer();

        const auto there = [this]
        {
            return welcome.has_value();
        };

        return waitFor(there);
    }

    void leave()
    {
        v->end();

        const auto over = [this]
        {
            return !broker->active();
        };

        REQUIRE(test::Wait::waitFor(over, 10'000));
        v.reset();
    }

    bool idle() // and the history has it
    {
        const auto over = [this]
        {
            return !files->busy();
        };

        const bool well = test::Wait::waitFor(over, 15'000);

        test::Wait::wait(700);
        return well;
    }
};

} // namespace filetest
