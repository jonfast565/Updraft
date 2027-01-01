// +--------------------------------------------------------------------------------------------------+
// | File:        UpdateFolder.h                                                                      |
// | Description: A folder of approved releases, policy and trust file that old clients can be        |
// |              updated from.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TempDir.h"
#include "support/TestCatalogue.h"
#include "support/TestFleet.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Release.h"
#include "updraft/model/Policy.h"

#include <functional>
#include <string>
#include <vector>

namespace updraft::test
{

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

    std::string product = "fix"; // what release() and policy() are about
    TestFleet fleet;             // whose folder it is; the machine is given its root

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

    std::string releaseFolder(const std::string& version) const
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

    // `entry` is the policy's for the product; {"channels":{"stable":"1.0.0"}} when empty
    void policy(int serial, base::Json entry = {}, base::Json extra = {}) const
    {
        if (entry.isNull())
        {
            entry = base::Json().set("channels", base::Json().set("stable", base::Json().set("version", "1.0.0")));
        }

        base::Json json = extra.isObject() ? extra : base::Json(base::Json::Object{});

        json.set("serial", serial).set("products", base::Json().set(product, std::move(entry)));
        sign(DocumentKind::Policy, root() + "/channels.json", json.dump());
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
        base::Json artifact;
        base::Json manifest;

        artifact.set("platform", "windows9x-x86")
            .set("asset", file)
            .set("size", std::int64_t(bytes.size()))
            .set("sha256", base::Crypto::sha256Hex(bytes));
        artifact.set("installer", base::Json().set("type", "custom"));
        manifest.set("product", product).set("version", version);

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
        base::Json json;

        json.set("root_certificate", base::Crypto::toBase64(fleet.root.front().der()))
            .set("source", base::Json().set("url", "file://" + root()));
        json.set("products", base::Json(base::Json::Array{ base::Json().set("name", "fix") }));
        return json;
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
