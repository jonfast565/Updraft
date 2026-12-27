#pragma once
// A signed update folder and a machine that only pretends to run what it is given.
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/legacy/Engine.h"
#include "updraft/legacy/Screen.h"

#include "Files.h"
#include "Test.h"
#include "TestCatalogue.h"
#include "TestFleet.h"

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::test
{

class FakeMachine : public legacy::Host
{
public:
    legacy::Paths paths() const override { return legacy::Paths(legacy::Paths::Style::Posix); }

    std::string platform() const override { return "windows9x-x86"; }

    std::string machineName() const override { return name; }

    std::string name = "OLDPC";

    base::TimePoint now() const override { return time; }

    std::int64_t uptimeSeconds() const override { return uptime; }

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

    bool programs = true, services = false;

    std::unique_ptr<legacy::Stream> connect(const std::string& server, int port, std::string* why) override
    {
        return onConnect ? onConnect(server, port, why) : Host::connect(server, port, why);
    }

    std::function<std::unique_ptr<legacy::Stream>(const std::string&, int, std::string*)> onConnect;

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

    bool replacesRunning() const override { return replacesOpen; }

    std::string client = "/opt/updraft/client";
    bool replacesOpen = true;

    legacy::Screen* screen() override { return shown; }

    legacy::Screen* shown = nullptr;    // null: a system whose screen can't be read
    legacy::Computer* ground = nullptr; // null: no Updraft packages

    // What a system may or may not have.
    bool tellsEnds = true, replacesAll = false, https = false, ownHttps = false, approvers = false;
    std::string signer = "ACME";
    legacy::ProxySettings systemProxies;
    legacy::RunResult installedResult
    {
        legacy::RunResult::End::Exited,
        0,
        {}
    };
    std::vector<legacy::RunRequest> installedRuns;
    std::vector<std::string> fetched;
    std::function<std::unique_ptr<legacy::Stream>(const legacy::Address&)> onFetch;
    std::string elsewhere;               // what the system's own fetch reports with its refusal
    std::vector<std::string> securedFor; // the servers whose certificate was asked for
    std::string distrusted;

    bool tellsHowItEnded(const std::string&) const override { return tellsEnds; }

    bool replaces(const std::string&) const override { return replacesAll; }

    bool secure() const override { return https; }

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
    }

    void step(const legacy::Step& step) override { steps.push_back(step); }

    void progress(int percent) override { bar.push_back({ bar.empty() ? "" : bar.back().first, percent }); }

    bool checksSigner(const InstallerSpec::Signer&, const std::string&) const override { return approvers; }

    std::string signerProblem(const std::string&, const InstallerSpec::Signer& by) override
    {
        return by.subject == signer ? "" : "It is signed by " + signer;
    }

    legacy::ProxySettings proxies() const override { return systemProxies; }

    legacy::RunResult runInstalled(const legacy::RunRequest& r) override
    {
        installedRuns.push_back(r);
        return installedResult;
    }

    std::unique_ptr<legacy::Stream> fetch(const legacy::Address& file, const std::optional<legacy::Proxy>& proxy,
                                          Answer* answer, std::string* why) override
    {
        fetched.push_back((proxy ? proxy->text() + " " : "") + file.text());
        answer->length = -1;
        auto s = onFetch ? onFetch(file) : nullptr;

        if (!s)
        {
            *why = "it does not have that file";
            answer->elsewhere = elsewhere;
        }

        return s;
    }

    bool tellsPeople() const override { return tells; }

    bool canTell() override { return somebody; }

    bool tell(const Notice& n) override
    {
        told.push_back(n.who + ": " + n.title + "\n" + n.text);
        return closes;
    }

    bool tells = true, somebody = true, closes = true;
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
};

class UpdateFolder
{
public:
    static constexpr const char* kPublisher = "pat";

    UpdateFolder()
        : fleet(*base::Time::parseIso("2026-12-01T00:00:00Z")),
          m_keys(base::Crypto::generateKeyPair())
    {
        fleet.enter(kPublisher, Account::Kind::Person,
                    { Right::kRelease, Right::kPolicy, Right::kSoftware, Right::kGrant }, "Pat", m_keys);
        publishTrust();
        allowVendor();
    }

    TestFleet fleet; // whose folder it is; the machine is given its root

    void publishTrust() const
    {
        put(root() + "/trust.json", fleet.json());
        put(root() + "/trust.json.sig", fleet.sig());

        if (!fleet.roots().empty())
        {
            put(root() + "/roots.json", fleet.roots());
        }
    }

    // The next trust file: what `change` makes of it.
    void trust(const std::function<void(TestFleet&)>& change)
    {
        change(fleet);
        ++fleet.file.serial;
        publishTrust();
    }

    std::string root() const { return whole("updates"); }

    std::string state() const { return whole("state"); }

    std::string releaseFolder(const std::string& version, const std::string& product = "fix") const
    {
        return root() + "/releases/" + product + "/v" + version;
    }

    static void put(const std::string& path, const std::string& bytes)
    {
        base::Fs::makeDirs(path.substr(0, path.rfind('/')));
        REQUIRE(base::Fs::writeFileAtomic(path, bytes));
    }

    void sign(DocumentKind kind, const std::string& path, const std::string& bytes) const
    {
        put(path, bytes);
        put(path + ".sig", Signatures::file(kind, bytes, secret()));
    }

    // `product` is the policy's entry for "fix"; {"channels":{"stable":"1.0.0"}} when empty
    void policy(int serial, base::Json product = {}, base::Json extra = {}) const
    {
        if (product.isNull())
        {
            product = base::Json().set("channels", base::Json().set("stable", base::Json().set("version", "1.0.0")));
        }

        base::Json o = extra.isObject() ? extra : base::Json(base::Json::Object{});
        o.set("serial", serial).set("products", base::Json().set("fix", std::move(product)));
        sign(DocumentKind::Policy, root() + "/channels.json", o.dump());
    }

    static base::Json channel(const std::string& version)
    {
        return base::Json().set("channels", base::Json().set("stable", base::Json().set("version", version)));
    }

    // `change` edits the artifact entry before it is signed
    void release(const std::string& version, const std::string& file = "FIX.BAT",
                 const std::function<void(base::Json&, base::Json&)>& change = {}) const
    {
        const std::string bytes = "@echo off\r\nrem " + version + "\r\n";
        base::Json artifact, manifest;
        artifact.set("platform", "windows9x-x86")
            .set("asset", file)
            .set("size", std::int64_t(bytes.size()))
            .set("sha256", base::Crypto::sha256Hex(bytes));
        artifact.set("installer", base::Json().set("type", "custom"));
        manifest.set("product", "fix").set("version", version);

        if (change)
        {
            change(artifact, manifest);
        }

        manifest.set("artifacts", base::Json(base::Json::Array{ artifact }));
        put(releaseFolder(version) + "/" + file, bytes);
        sign(DocumentKind::Release, releaseFolder(version) + "/manifest.json", manifest.dump());
    }

    base::Json settings() const
    {
        base::Json c;
        c.set("root_certificate", base::Crypto::toBase64(fleet.root.front().der()))
            .set("source", base::Json().set("url", "file://" + root()));
        c.set("products", base::Json(base::Json::Array{ base::Json().set("name", "fix") }));
        return c;
    }

    // The catalogue; each change is published at once. "fix" is in it from the start, and may be a vendor's installer.
    test::TestCatalogue software;

    void offer(const std::string& id, Grant g = TestCatalogue::release(),
               const std::function<void(Catalog::Package&)>& change = {})
    {
        software.offer(id, std::move(g), secret(), fleet.start, change);
        publishCatalogue();
    }

    void allowVendor(std::vector<std::string> hosts = {}, std::vector<std::string> licenses = {})
    {
        offer("fix", TestCatalogue::vendor(std::move(hosts), std::move(licenses)));
    }

    void withdraw(const std::string& id)
    {
        software.drop(id);
        publishCatalogue();
    }

    void publishCatalogue()
    {
        const auto [text, sig] = software.next(secret(), fleet.start);
        put(root() + "/catalog.json", text);
        put(root() + "/catalog.json.sig", sig);
    }

    // What signs from now on; settings() goes on naming the same root.
    void approveWith(const std::string& secret) { m_secret = secret; }

    const base::Crypto::KeyPair& keys() const { return m_keys; }

    legacy::Config config(const base::Json& c) const
    {
        std::string why;
        const auto config = legacy::Config::fromJson(c.dump(), legacy::Paths(legacy::Paths::Style::Posix), &why);
        REQUIRE_MESSAGE(config, why);
        return *config;
    }

    const std::string& secret() const { return m_secret.empty() ? m_keys.secretKey : m_secret; }

private:
    // Without Windows' drive: the pretended computer names files as a Mac does.
    std::string whole(const std::string& name) const
    {
        const std::string path = m_dir.filePath(name);
        return path.size() > 2 && path[1] == ':' ? path.substr(2) : path;
    }

    TempDir m_dir;
    base::Crypto::KeyPair m_keys;
    std::string m_secret;
};

} // namespace updraft::test
