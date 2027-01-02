// +--------------------------------------------------------------------------------------------------+
// | File:        FakeMachine.h                                                                       |
// | Description: The host of a pretend old computer: clock, network, character set and programs run  |
// |              are what the test says.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Cable.h"
#include "updraft/base/Fs.h"
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Datagrams.h"
#include "updraft/legacy/DiskCalls.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/Screen.h"
#include "updraft/legacy/SetupWork.h"
#include "updraft/legacy/SignerCheck.h"
#include "updraft/legacy/WebAccess.h"
#include "updraft/model/ComputerDetails.h"
#include "updraft/stuffit/Charset.h"

#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

// A signed update folder and a machine that only pretends to run what it is given.
namespace updraft::test
{

class FakeMachine : public legacy::Host, private legacy::SignerCheck, private legacy::WebAccess
{
public:
    legacy::SetupWork* setupWork() override { return work; }

    legacy::SetupWork* work = nullptr; // as an installer has it

    legacy::Paths paths() const override { return legacy::Paths(legacy::Paths::Style::Posix); }

    std::string platform() const override { return "windows9x-x86"; }

    std::string machineName() const override { return name; }

    std::string name = "OLDPC";

    base::TimePoint now() const override { return time; }

    std::int64_t uptimeMilliseconds() const override
    {
        const auto since = std::chrono::steady_clock::now() - began;

        return uptime * 1000 + (ticks ? std::chrono::duration_cast<std::chrono::milliseconds>(since).count() : 0);
    }

    bool ticks = false; // its clock goes on
    std::chrono::steady_clock::time_point began = std::chrono::steady_clock::now();

    bool makeFolder(const std::string& path) override { return base::Fs::makeDirs(path); }

    std::string refusal(const InstallerSpec& spec, const std::string& extension) const override
    {
        if (spec.type == InstallerSpec::Type::Msi)
        {
            return "No msi here";
        }

        return extension == ".exe" || extension == ".bat" ? std::string() : "Cannot run " + extension;
    }

    bool listsPrograms() const override { return programs; }

    bool restartsServices() const override { return services; }

    bool programs = true;
    bool services = false;

    std::unique_ptr<legacy::Stream> connect(const std::string& server, int port, std::string* why) override
    {
        if (!*m_plugged)
        {
            *why = "nobody answers";

            return nullptr;
        }

        auto stream = onConnect ? onConnect(server, port, why) : Host::connect(server, port, why);

        return stream ? std::make_unique<Cable>(std::move(stream), m_plugged) : nullptr;
    }

    // The network is gone, with every connection there was; and there again, for new ones.
    void unplug() { *m_plugged = false; }

    void plug() { m_plugged = std::make_shared<bool>(true); }

    std::function<std::unique_ptr<legacy::Stream>(const std::string&, int, std::string*)> onConnect;

    std::unique_ptr<legacy::Datagrams> datagrams() override { return onDatagrams ? onDatagrams() : nullptr; }

    std::function<std::unique_ptr<legacy::Datagrams>()> onDatagrams;

    legacy::Charset::Name charset() const override { return characters; }

    legacy::Charset::Name characters = legacy::Charset::Name::Ascii;

    legacy::RunResult run(const legacy::RunRequest& request) override
    {
        runs.push_back(request);

        if (onRun)
        {
            onRun(request);
        }

        return result;
    }

    std::vector<Listed> list(const std::string& folder) override
    {
        std::vector<Listed> out;

        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(folder, ec))
        {
            if (e.is_regular_file() && !e.is_symlink())
            {
                out.push_back(
                {
                    e.path().filename().string(), std::int64_t(e.file_size()),
                    std::int64_t(e.last_write_time().time_since_epoch().count())
                });
            }
        }

        return out;
    }

    legacy::Computer* computer() override { return ground; }

    const legacy::SystemAccess* system() const override { return keeps; }

    const legacy::SystemAccess* keeps = nullptr; // null: nothing of the system itself can be kept

    std::string program() const override { return client; }

    OwnWay ownWay() const override { return way; }

    OwnWay way = OwnWay::InPlace;
    std::string client = "/opt/updraft/client";

    legacy::Restarter* restarter() override { return starter; }

    legacy::Restarter* starter = nullptr; // null: nobody elsewhere can have it started again

    legacy::DiskCalls* disks() override { return drives; }

    legacy::DiskCalls* drives = nullptr; // null: nobody elsewhere sees its files

    legacy::Screen* screen() override { return shown; }

    legacy::Screen* shown = nullptr;    // null: a system whose screen can't be read
    legacy::Computer* ground = nullptr; // null: no Updraft packages

    // What a system may or may not have.
    bool tellsEnds = true;
    bool replacesAll = false;
    bool https = false;
    bool ownHttps = false;
    bool approvers = false;
    std::string signer = "ACME";
    legacy::ProxySettings systemProxies;
    legacy::RunResult installedResult
    {
        legacy::RunResult::End::Exited,
        0,
        {}
    };
    std::vector<legacy::RunRequest> installedRuns;
    mutable std::vector<std::string> fetched;
    std::function<std::unique_ptr<legacy::Stream>(const legacy::Address&)> onFetch;
    std::string elsewhere;               // what the system's own fetch reports with its refusal
    std::vector<std::string> securedFor; // the servers whose certificate was asked for
    std::string distrusted;

    bool tellsHowItEnded(const std::string&) const override { return tellsEnds; }

    bool replaces(const std::string&) const override { return replacesAll; }

    const legacy::WebAccess* web() const override { return https ? this : nullptr; }

    bool securesItself() const override { return ownHttps; }

    std::unique_ptr<legacy::Stream> secured(std::unique_ptr<legacy::Stream> plain, const std::string& server,
                                            std::string* why) override
    {
        securedFor.push_back(server);

        if (server != distrusted)
        {
            return plain;
        }

        *why = "its certificate is for another server";

        return nullptr;
    }

    std::vector<std::pair<std::string, int>> bar; // what a window would show

    void working(const std::string& what) override
    {
        if (!what.empty())
        {
            bar.push_back({ what, -1 });
        }

        if (work)
        {
            work->working(what);
        }
    }

    void step(const legacy::Step& step) override { steps.push_back(step); }

    void progress(int percent) override
    {
        bar.push_back({ bar.empty() ? "" : bar.back().first, percent });

        if (work)
        {
            work->progress(percent);
        }
    }

    legacy::SignerCheck* signers() override { return approvers ? this : nullptr; }

    bool checks(const InstallerSpec::Signer&, const std::string&) const override { return true; }

    std::string problem(const std::string&, const InstallerSpec::Signer& by) override
    {
        return by.subject == signer ? "" : "It is signed by " + signer;
    }

    legacy::ProxySettings proxies() const override { return systemProxies; }

    legacy::RunResult runInstalled(const legacy::RunRequest& r) override
    {
        installedRuns.push_back(r);
        return onInstalled ? onInstalled(r) : installedResult;
    }

    std::function<legacy::RunResult(const legacy::RunRequest&)> onInstalled;

    std::unique_ptr<legacy::Stream> fetch(const legacy::Address& file, const std::optional<legacy::Proxy>& proxy,
                                          Answer* answer, std::string* why) const override
    {
        fetched.push_back((proxy ? proxy->text() + " " : "") + file.text());
        answer->length = -1;

        auto currentOnFetch = onFetch ? onFetch(file) : nullptr;

        if (!currentOnFetch)
        {
            *why = "it does not have that file";

            answer->elsewhere = elsewhere;
        }

        return currentOnFetch;
    }

    bool tellsPeople() const override { return tells; }

    bool canTell() override { return somebody; }

    Heard tell(const Notice& n) override
    {
        told.push_back(n.who + ": " + n.title + "\n" + n.text);
        return !closes ? Heard::Nobody : postpones && !n.yes.empty() ? Heard::Yes : Heard::Closed;
    }

    bool tells = true;
    bool somebody = true;
    bool closes = true;
    bool postpones = false; // whoever is there, when they can
    std::vector<std::string> told;

    ComputerDetails details() const override { return computerDetails; }

    ComputerDetails computerDetails;

    std::vector<Volume> volumes() const override { return someVolumes; }

    std::vector<Volume> someVolumes;

    base::TimePoint time = *base::Time::parseIso("2026-12-22T12:00:00Z");
    std::int64_t uptime = 3600;
    bool diskFull = false;
    legacy::RunResult result
    {
        legacy::RunResult::End::Exited,
        0,
        {}
    };
    std::function<void(const legacy::RunRequest&)> onRun;
    std::vector<legacy::RunRequest> runs;
    std::vector<legacy::Step> steps; // which of how many packages

protected:
    bool commit(std::FILE*) override { return !diskFull; }

private:
    std::shared_ptr<bool> m_plugged = std::make_shared<bool>(true);
};

} // namespace updraft::test
