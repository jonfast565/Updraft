#include "Publish.h"
#include "Question.h"
#include "TokenFile.h"
#include "TrustOption.h"
#include "External.h"
#include "Fleet.h"
#include "HttpSync.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/github/StaticLayout.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/Policy.h"
#include "updraft/model/RootChain.h"
#include "updraft/package/Delta.h"
#include "updraft/publish/AutoDelta.h"
#include "updraft/package/PackageSignature.h"
#include "updraft/publish/GitHubPublisher.h"
#include "updraft/publish/ManifestBuilder.h"
#include "updraft/model/Catalog.h"
#include "updraft/publish/PolicyChanges.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/publish/PolicyPublisher.h"
#include "updraft/publish/ReleaseFolder.h"
#include "updraft/publish/ServerPublisher.h"
#include "updraft/publish/WayBack.h"
#include "updraft/keys/ApprovalKey.h"

#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>

using namespace updraft;
using base::CommandLine;
using base::Fs;
using Option = CommandLine::Option;

namespace
{

constexpr int kOk = 0, kFail = 1, kUsage = 2;
constexpr std::size_t kMaxDocument = 64 * 1024 * 1024;

int fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kFail;
}

int usage(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kUsage;
}

std::string env(const char* name)
{
    const char* v = std::getenv(name);
    return v ? v : "";
}

std::string fileName(const std::string& path)
{
    return Fs::utf8(Fs::path(path).filename());
}

std::string absolute(const std::string& path)
{
    std::error_code ec;
    return Fs::utf8(std::filesystem::absolute(Fs::path(path), ec).lexically_normal());
}

bool exists(const std::string& path)
{
    std::error_code ec;
    return std::filesystem::exists(Fs::path(path), ec);
}

std::optional<std::string> read(const std::string& path)
{
    return Fs::readFile(path, kMaxDocument);
}

// Shared files (manifests, policies) are readable like any output; never a half-written one.
bool write(const std::string& path, std::string_view data, std::string* why)
{
    return Fs::writeFileAtomic(path, data, Fs::Access::KeepOrShared, why);
}

const Option kKey
{
    "key",
    "file",
    "Ed25519 secret key file (or UPDRAFT_APPROVAL_KEY, or the saved one: updraftctl key)",
    ""
};
const Option kToken
{
    "token-file",
    "file",
    "File with a GitHub token, - = standard input (default: $GITHUB_TOKEN, then the one saved with `updraftctl key github`)",
    ""
};
const Option kApi
{
    "api",
    "url",
    "GitHub API base URL (GitHub Enterprise: https://host/api/v3)",
    ""
};
const Option kRepo
{
    "repo",
    "owner/repo",
    "owner/repo",
    ""
};

// Parses, prints the help when asked; false when the command should stop (*code says how).
bool parse(CommandLine& p, const std::vector<std::string>& args, int* code)
{
    std::string why;
    if (!p.parse(args, &why))
    {
        std::cerr << "error: " << why << "\n" << p.helpText();
        *code = kUsage;
        return false;
    }

    if (p.helpRequested())
    {
        std::cout << p.helpText();
        *code = kOk;
        return false;
    }

    return true;
}

std::optional<std::string> secretKey(const CommandLine& p)
{
    const auto r = keys::ApprovalKey::find(p.value("key"));

    if (!r.ok())
    {
        std::cerr << "error: " << r.error << "\n";
        return std::nullopt;
    }

    return r.key;
}

// The GitHub options: what the reader and the publisher need.
class GitHub
{
public:
    explicit GitHub(const CommandLine& p)
        : m_repo(RepoRef::parse(p.value("repo")))
    {
        if (p.isSet("api"))
        {
            m_config.apiBase = p.value("api");
        }

        m_config.token = p.isSet("token-file") ? TokenFile::text(p.value("token-file")) : env("GITHUB_TOKEN");

        if (m_config.token.empty())
        {
            m_config.token = keys::KeyRing::shared().githubToken(m_config.apiBase);
        }
    }

    const RepoRef& repo() const { return m_repo; }

    bool hasToken() const { return !m_config.token.empty(); }

    // One file of the repository, read on a local loop with the curl backend.
    base::Result<FetchedFile> fetch(const std::string& path, const std::string& ref) const
    {
        io::EventLoop loop;
        io::CurlHttpClient http(loop);
        GitHubClient gh(m_config, http);
        std::optional<base::Result<FetchedFile>> res;
        gh.fetchFile(m_repo, path, ref, {},
                     [&](base::Result<FetchedFile> r)
                     {
                         res.emplace(std::move(r));
                         loop.stop();
                     });

        if (!res)
        {
            loop.run();
        }

        return std::move(*res);
    }

    publish::GitHubPublisher publisher() const
    {
        publish::GitHubPublisher::Config c;
        c.apiBase = m_config.apiBase;
        c.token = m_config.token;
        c.userAgent = m_config.userAgent;
        return publish::GitHubPublisher(std::move(c));
    }

    publish::PolicyPublisher policies(const std::string& path, const std::string& branch) const
    {
        publish::Destination d;
        d.kind = publish::Destination::Kind::GitHub;
        d.repo = m_repo.toString();
        d.branch = branch;
        d.api = m_config.apiBase;
        d.path = path;
        return { d, m_config.token };
    }

    publish::GitHubPublisher::Repo target() const { return { m_repo.owner, m_repo.repo }; }

private:
    GitHubConfig m_config;
    RepoRef m_repo;
};

// ------------------------------------------------------------------------------------------------ release create

// One built release on its way to a folder, a static host or GitHub.
class ReleaseUpload
{
public:
    ReleaseUpload(const CommandLine& p, publish::BuiltManifest built, std::vector<std::string> files)
        : m_p(p),
          m_built(std::move(built)),
          m_files(std::move(files)),
          m_tag(p.isSet("tag") ? p.value("tag") : "v" + m_built.version)
    {}

    int toFolder() const
    {
        const std::string dir = m_p.value("out-dir");

        std::string why;
        if (!Fs::makeDirs(dir, &why) || !write(dir + "/manifest.json", m_built.json, &why) ||
            !write(dir + "/manifest.json.sig", m_built.signature, &why))
        {
            return fail(why);
        }

        std::cout << "wrote manifest for " << m_built.product << " " << m_built.version << " ("
                  << m_built.assetNames.size() << " artifact(s)) to " << dir << "\n";
        return kOk;
    }

    // A version that is there for other systems gets these too, so the key signs once more.
    int toServer(const std::string& server, const std::string& key) const
    {
        publish::ServerPublisher::Host host;
        host.progress = [last = std::int64_t(-1)](std::int64_t sent, std::int64_t all) mutable
        {
            const std::int64_t tenth = all > 0 ? sent * 10 / all : 10;

            if (tenth != last)
            {
                std::cout << "sent " << tenth * 10 << "% of " << base::Text::bytesIec(double(all)) << "\n"
                          << std::flush;
            }

            last = tenth;
        };

        const auto r =
            publish::ServerPublisher({ server, FleetCommand::tokenFor(server, m_p.value("fleet-token-file")) }, host)
                .release(m_built, m_files, key, m_tag);

        if (!r)
        {
            return fail(r.error().message);
        }

        std::cout << "released " << r->product << " " << r->version << " to " << server << "\n"
                  << "next: updraftctl policy promote " << r->product << " " << r->version << " --server " << server
                  << " --channel stable ...\n";
        return kOk;
    }

    int toStaticHost(const std::string& key) const
    {
        const std::string to = m_p.value("to");

        if (to.starts_with("server:") && to.size() > 7)
        {
            return toServer(to.substr(7), key);
        }

        if (to.rfind("dir:", 0) != 0 || to.size() <= 4)
        {
            return usage("--to expects dir:PATH or server:URL");
        }

        const std::string root = to.substr(4);

        std::string why;
        if (!publish::ReleaseFolder::write(root, m_tag, m_built, m_files, &why))
        {
            return fail(why);
        }

        std::cout << "released " << m_built.product << " " << m_built.version << " to "
                  << absolute(root + "/" + StaticLayout::releaseDir(m_built.product, m_tag)) << "\n"
                  << "next: updraftctl policy promote " << m_built.product << " " << m_built.version << " --file "
                  << absolute(root + "/channels.json") << " --channel stable ...\n"
                  << "      then copy " << root
                  << " to the server (agents: \"source\": {\"kind\": \"https\", \"url\": ...})\n";
        return kOk;
    }

    int toGitHub(const std::string& notes) const
    {
        if (!m_p.isSet("repo"))
        {
            return usage("--repo (or --to dir:PATH, or --out-dir) required");
        }

        const GitHub gh(m_p);

        if (!gh.repo().isValid())
        {
            return usage("--repo must be owner/repo");
        }

        if (!gh.hasToken())
        {
            return usage(
                "a GitHub token with write access is required (set GITHUB_TOKEN, or save one: updraftctl key github)");
        }

        publish::GitHubPublisher pub = gh.publisher();
        const auto rel = pub.publishRelease(
            gh.target(),
            { m_tag, m_p.value("title"), notes, m_p.isSet("prerelease"), m_files, m_built.json, m_built.signature },
            [](const std::string& what)
            {
                std::cout << what << "…\n" << std::flush;
            });
        if (!rel)
        {
            return fail(rel.error().message);
        }

        std::cout << "released " << m_built.product << " " << m_built.version << " as " << gh.repo().toString() << "@"
                  << m_tag << "\n"
                  << "next: updraftctl policy promote " << m_built.product << " " << m_built.version
                  << " --channel stable --rollout 10 ...\n";
        return kOk;
    }

private:
    const CommandLine& m_p;
    publish::BuiltManifest m_built;
    std::vector<std::string> m_files; // packages, hosted vendor installers and deltas
    std::string m_tag;
};

CommandLine releaseOptions()
{
    CommandLine p("updraftctl release create", "Build, approve and publish a release");
    p.add(kRepo)
        .add(kKey)
        .add(kToken)
        .add(kApi)
        .add({ "tag", "tag", "Release tag (default: v<version>)", "" })
        .add({ "title", "text", "Release title", "" })
        .add({ "notes-file", "file", "Markdown release notes", "" })
        .add({ "prerelease", "", "Mark as a prerelease", "" })
        .add({ "min-agent", "semver", "Minimum agent version", "" })
        .add({ "upgrade-from", "range", "Version range allowed to upgrade, e.g. >=1.0.0", "" })
        .add(
        {
            "allow-downgrade", "",
            "Allow installing this version manually over a newer one (policy recalls never need it)", ""
        })
        .add({ "no-downgrade", "", "The default; accepted for older scripts", "" })
        .add(
            {
                "no-undo", "",
                "Machines that update to this version may not go back to the one they had before without that version's --allow-downgrade (use when it changes data one way)",
                ""
            })
        .add({ "requires-reboot", "", "Mark artifacts as requiring a reboot", "" })
        .add({ "released", "time", "ISO-8601 release time (for reproducible output)", "" })
        .add({ "product", "name", "Product name (needed when the release has only vendor installers)", "" })
        .add({ "version", "x.y.z", "Version (same)", "" })
        .add(
        {
            "external",
            "file",
            "SPEC.json from `updraftctl external add`: publish a vendor installer (repeatable)",
            "",
            {},
            true
        })
        .add(
        {
            "delta",
            "spec",
            "FROMVERSION=FILE.udelta: upgrade shortcut from an older version (repeatable)",
            "",
            {},
            true
        })
        .add(
        {
            "delta-from",
            "file",
            "OLD.upkg: build the upgrade shortcut from this older package and attach it (repeatable)",
            "",
            {},
            true
        })
        .add({ "delta-last", "n", "The same for the last N releases in the --to folder", "" })
        .add({ "out-dir", "dir", "Instead of uploading, write manifest.json(+.sig) here", "" })
        .add(
            {
                "to", "target",
                "Publish to a static host folder instead of GitHub: dir:PATH (then copy PATH to your HTTPS server or bucket), or to a fleet server: server:URL",
                ""
            })
        .add(
        {
            "fleet-token-file", "file",
            "File (- = standard input) with the token for --to server:URL (default: your sign-in)", ""
        })
        .positionals(1, 64, "create PKG...");
    TrustOption::add(&p);
    return p;
}

// The deltas --delta-from and --delta-last ask for: built into `dir`, added to `in`, and what they save printed. An exit code.
int buildDeltas(const CommandLine& p, const std::string& dir, publish::ManifestInput* in)
{
    std::vector<std::string> older = p.values("delta-from");

    std::string why;
    if (p.isSet("delta-last"))
    {
        std::int64_t count = 0;

        if (!base::Text::toInt64(p.value("delta-last"), &count) || count < 1 || count > 20)
        {
            return usage("--delta-last takes a number from 1 to 20");
        }

        const std::string to = p.value("to");

        if (to.rfind("dir:", 0) != 0)
        {
            return usage("--delta-last needs --to dir:PATH; elsewhere name the old packages with --delta-from");
        }

        const auto last = publish::AutoDelta::lastReleases(to.substr(4), in->packages, int(count), &why);

        if (!why.empty())
        {
            return fail(why);
        }

        if (last.empty())
        {
            std::cout << "no earlier release in " << to.substr(4) << ": no deltas\n";
        }

        older.insert(older.end(), last.begin(), last.end());
    }

    if (older.empty())
    {
        return kOk;
    }

    if (dir.empty())
    {
        return fail("cannot make a temporary folder");
    }

    std::cout << "building deltas…\n" << std::flush;
    const auto out = publish::AutoDelta::make(older, in->packages, dir);

    if (!out.error.empty())
    {
        return fail(out.error);
    }

    for (const auto& m : out.made)
    {
        in->deltas.push_back({ m.from, m.path });
        std::cout << "  from " << m.from << " for " << m.platform << ": " << base::Text::bytesIec(double(m.size))
                  << " instead of " << base::Text::bytesIec(double(m.fullSize)) << "\n";
    }

    for (const std::string& line : out.skipped)
    {
        std::cout << "  no delta from " << line << "\n";
    }

    return kOk;
}

// ------------------------------------------------------------------------------------------------ policy

// One policy edit: read the current document (verified when asked), apply the action, sign, write or push.
class PolicyEdit
{
public:
    explicit PolicyEdit(const CommandLine& p)
        : m_p(p),
          m_byServer(p.isSet("server")),
          m_remote(!p.isSet("file")),
          m_path(p.isSet("path") ? p.value("path") : "channels.json"),
          m_channel(p.isSet("channel") ? p.value("channel") : "stable"),
          m_ref(p.isSet("ref") ? p.value("ref") : "main"),
          m_action(p.positional()[0]),
          m_args(p.positional().begin() + 1, p.positional().end())
    {}

    int run()
    {
        if (int(m_byServer) + int(m_p.isSet("file")) + int(m_p.isSet("repo")) != 1)
        {
            return usage("give one of --server URL (it approves), --file FILE (local) or --repo owner/repo");
        }

        const auto cur = current();

        if (!cur)
        {
            return fail(cur.error().message);
        }

        m_there = !cur->empty();
        auto editor = publish::PolicyEditor::parse(*cur);

        if (!editor)
        {
            return fail(editor.error().message);
        }

        if (m_action == "show")
        {
            std::cout << (cur->empty() ? std::string("(no policy yet)\n") : *cur);
            return kOk;
        }

        std::string why;

        // the server looks for itself, but not at what a person signs here
        if ((!m_byServer || m_action == "step-back") && !(m_trust = TrustOption::find(m_p, published(), &why)))
        {
            return fail(why);
        }

        // What somebody changed without a signature that counts is never signed over; `approve-again` is for a signer who has gone since.
        if (const std::string bad = m_byServer || cur->empty() ? std::string()
                                                               : m_trust->vouched(DocumentKind::Policy, Right::kPolicy,
                                                                                  *cur, signature(), base::Time::now());
            !bad.empty())
        {
            if (m_action != "approve-again")
            {
                return fail(
                    "the current policy does not verify: " + bad +
                    ". If its approver was revoked or replaced, look through it and approve it once more: updraftctl policy approve-again");
            }

            if (why = Question::unverified("policy", bad, *cur, m_p.isSet("yes")); !why.empty())
            {
                return fail(why);
            }
        }

        warnFromFleet();
        const auto handler = handlers().find(m_action);

        if (handler == handlers().end())
        {
            return usage("unknown policy action '" + m_action + "'");
        }

        PolicyChanges changes;
        std::vector<std::string> warnings;

        if (why = handler->second(*this, &changes); why.empty())
        {
            why = changes.apply(&*editor, &warnings);
        }

        if (!why.empty())
        {
            return fail(why);
        }

        for (const std::string& w : warnings)
        {
            std::cerr << "warning: " << w << "\n";
        }

        const std::vector<std::string> back = m_action == "recall"
                                                  ? publish::WayBack::targets(*cur, changes, arg(0), arg(1))
                                                  : std::vector<std::string>();

        if (!m_byServer)
        {
            return keepBack(back, &*editor), save(*editor);
        }

        const std::string stay = back.empty()
                                     ? std::string()
                                     : letBack(back, publish::WayBack::said(*cur, changes, arg(0), arg(1)), &changes);
        const int code = ask(*cur, changes);

        if (code == kOk && !back.empty())
        {
            std::cout << (stay.empty()
                              ? "machines on it go back to " + base::Text::join(back, " or ") + " at their next check\n"
                              : stays(back, stay));
        }

        return code;
    }

private:
    using PolicyChanges = publish::PolicyChanges;
    using Handler = std::function<std::string(const PolicyEdit&, PolicyChanges*)>;

    base::Result<std::string> current() const
    {
        if (m_byServer)
        {
            std::string server = m_p.value("server");

            while (server.ends_with('/'))
            {
                server.pop_back();
            }

            io::HttpRequest req;
            req.method = "GET";
            req.url = server + "/updates/channels.json";
            req.timeoutMs = 30000;
            const HttpSync::Reply r = HttpSync::run(std::move(req));

            if (r.status == 404)
            {
                return std::string();
            }

            if (r.status != 200 || !r.error.empty())
            {
                return base::Error
                {
                    base::Error::Kind::Io,
                    "the fleet server hands out no policy" +
                        (r.error.empty() ? std::string() : ": " + r.error)
                };
            }

            return r.body;
        }

        if (m_remote)
        {
            const auto res = GitHub(m_p).fetch(m_path, m_ref);

            if (!res)
            {
                return res.error().kind == base::Error::Kind::NotFound ? base::Result<std::string>(std::string())
                                                                       : base::Result<std::string>(res.error());
            }

            return res->bytes;
        }

        const std::string file = m_p.value("file");

        if (!exists(file))
        {
            return std::string(); // the first promotion creates the file
        }

        const auto b = read(file);

        if (!b)
        {
            return base::Error
            {
                base::Error::Kind::Io,
                "cannot read " + file
            };
        }

        return *b;
    }

    TrustOption::Fetch published() const
    {
        if (m_byServer)
        {
            return TrustOption::fromServer(m_p.value("server"));
        }

        if (!m_remote)
        {
            return TrustOption::beside(m_p.value("file"));
        }

        return [this](std::string* why) -> std::optional<TrustOption::Files>
        {
            const std::string path = TrustFile::beside(m_path);
            const auto json = GitHub(m_p).fetch(path, m_ref),
                       sig = json ? GitHub(m_p).fetch(path + ".sig", m_ref) : json;

            if (!sig)
            {
                *why = sig.error().message;
                return std::nullopt;
            }

            const auto roots = GitHub(m_p).fetch(RootChain::beside(m_path), m_ref);
            return TrustOption::Files
            {
                json->bytes,
                sig->bytes,
                roots ? roots->bytes : std::string()
            };
        };
    }

    std::string signature() const
    {
        if (!m_remote)
        {
            return read(m_p.value("file") + ".sig").value_or(std::string());
        }

        const auto res = GitHub(m_p).fetch(m_path + ".sig", m_ref);
        return res ? res->bytes : std::string();
    }

    // Before widening a rollout, look at how it is going. This only warns: the publisher decides.
    void warnFromFleet() const
    {
        if ((m_action != "promote" && m_action != "rollout") || !m_p.isSet("fleet-server") || m_args.empty())
        {
            return;
        }

        std::string why;
        const auto s = FleetCommand::summary(
            m_p.value("fleet-server"), FleetCommand::tokenFor(m_p.value("fleet-server"), m_p.value("fleet-token-file")),
            m_args[0], m_channel, 7, &why);

        if (!s)
        {
            std::cerr << "warning: could not check the fleet: " << why << "\n";
            return;
        }

        const double maxRate = m_p.isSet("max-failure-rate") ? std::atof(m_p.value("max-failure-rate").c_str()) : 0.05;
        for (const base::Json& pv : (*s)["products"].array())
        {
            bool above = false;
            const std::string line = FleetCommand::newestVersionLine(pv, maxRate, &above);
            if (above)
            {
                std::cerr << "warning: " << m_args[0] << " " << line
                          << "; check `updraftctl fleet status` before going further\n";
            }
            else if (!line.empty())
            {
                std::cout << "fleet: " << line << "\n";
            }
        }
    }

    std::string need(std::size_t n) const
    {
        return m_args.size() < n ? "not enough arguments for '" + m_action + "'" : std::string();
    }

    std::string needOption(std::size_t n, const char* option) const
    {
        if (std::string m = need(n); !m.empty())
        {
            return m;
        }

        return m_p.isSet(option) ? std::string() : m_action + " needs --" + option;
    }

    int number(const char* option) const { return std::atoi(m_p.value(option).c_str()); }

    static std::string add(PolicyChanges* c, const std::string& missing, base::Json change)
    {
        if (missing.empty())
        {
            c->add(std::move(change));
        }

        return missing;
    }

    base::Json change(const char* name) const
    {
        return base::Json().set("do", name).set("product", m_args.empty() ? std::string() : m_args[0]);
    }

    std::string arg(std::size_t n) const { return n < m_args.size() ? m_args[n] : std::string(); }

    std::string promote(PolicyChanges* c) const
    {
        base::Json p = change("promote").set("channel", m_channel).set("version", arg(1)),
                   o = change("options").set("channel", m_channel);

        if (m_p.isSet("rollout"))
        {
            p.set("rollout", number("rollout"));
        }

        if (m_p.isSet("install-at"))
        {
            o.set("install_at", m_p.value("install-at"));
        }

        if (m_p.isSet("predownload"))
        {
            o.set("predownload", m_p.value("predownload") != "off");
        }

        if (m_p.isSet("force-after"))
        {
            o.set("force_after_hours", number("force-after"));
        }

        const std::string missing = add(c, need(2), p);
        return missing.empty() && o.size() > 3 ? add(c, {}, o) : missing;
    }

    std::string schedule(PolicyChanges* c) const
    {
        base::Json s = base::Json::Object();

        if (m_p.isSet("install-at"))
        {
            s.set("install_at", m_p.value("install-at"));
        }

        if (m_p.isSet("at"))
        {
            s.set("at", m_p.value("at"));
        }

        if (m_p.isSet("days"))
        {
            base::Json d = base::Json::Array();

            for (const std::string& x : base::Text::split(m_p.value("days"), ','))
            {
                if (!x.empty())
                {
                    d.push(x);
                }
            }

            s.set("days", std::move(d));
        }

        if (m_p.isSet("duration"))
        {
            s.set("duration_minutes", number("duration"));
        }

        return add(c, needOption(1, "group"), change("schedule").set("group", m_p.value("group")).set("schedule", s));
    }

    std::string expire(PolicyChanges* c) const
    {
        std::int64_t days = 0;
        const bool good = arg(0) == "never" || (base::Text::toInt64(arg(0), &days) && days >= 1 &&
                                                days <= publish::PolicyEditor::kMaxValidDays);

        if (std::string m = need(1); !m.empty())
        {
            return m;
        }

        if (!good)
        {
            return "expire takes a number of days, 1 to " + std::to_string(publish::PolicyEditor::kMaxValidDays) +
                   ", or never";
        }

        return add(c, {}, base::Json().set("do", "expire").set("days", days));
    }

    static const std::map<std::string, Handler>& handlers()
    {
        using C = PolicyChanges;

        static const std::map<std::string, Handler> kHandlers
        {
            {
                "promote",
                [](const PolicyEdit& x, C* c)
                {
                    return x.promote(c);
                }
            },
            {
                "schedule",
                [](const PolicyEdit& x, C* c)
                {
                    return x.schedule(c);
                }
            },
            {
                "expire",
                [](const PolicyEdit& x, C* c)
                {
                    return x.expire(c);
                }
            },
            {
                "next",
                [](const PolicyEdit& x, C* c)
                {
                    return add(c, x.need(2),
                               x.change("options")
                                   .set("channel", x.m_channel)
                                   .set("next", x.arg(1) == "-" ? std::string() : x.arg(1)));
                }
            },
            {
                "clear-schedule",
                [](const PolicyEdit& x, C* c)
                {
                    return add(c, x.needOption(1, "group"),
                               x.change("clear-schedule").set("group", x.m_p.value("group")));
                }
            },
            {
                "rollout",
                [](const PolicyEdit& x, C* c)
                {
                    return add(
                        c, x.need(2),
                        x.change("rollout").set("channel", x.m_channel).set("rollout", std::atoi(x.arg(1).c_str())));
                }
            },
            {
                "recall",
                [](const PolicyEdit& x, C* c)
                {
                    return add(c, x.need(2), x.change("recall").set("version", x.arg(1)).set("to", x.m_p.value("to")));
                }
            },
            {
                "step-back",
                [](const PolicyEdit& x, C* c)
                {
                    return x.stepBack(c);
                }
            },
            {
                "unrecall",
                [](const PolicyEdit& x, C* c)
                {
                    return add(c, x.need(2), x.change("unrecall").set("version", x.arg(1)));
                }
            },
            {
                "pin",
                [](const PolicyEdit& x, C* c)
                {
                    return add(c, x.need(3), x.change("pin").set("who", x.arg(1)).set("version", x.arg(2)));
                }
            },
            {
                "unpin",
                [](const PolicyEdit& x, C* c)
                {
                    return add(c, x.need(2), x.change("unpin").set("who", x.arg(1)));
                }
            },
            {
                "override",
                [](const PolicyEdit& x, C* c)
                {
                    return add(c, x.needOption(2, "platform"),
                               x.change("override")
                                   .set("platform", x.m_p.value("platform"))
                                   .set("channel", x.m_channel)
                                   .set("version", x.arg(1)));
                }
            },
            {
                "clear-override",
                [](const PolicyEdit& x, C* c)
                {
                    return add(
                        c, x.needOption(1, "platform"),
                        x.change("clear-override").set("platform", x.m_p.value("platform")).set("channel", x.m_channel));
                }
            },
            {
                "approve-again",
                [](const PolicyEdit& x, C* c)
                {
                    return add(c, x.m_there ? "" : "there is no policy to approve", base::Json().set("do", "resign"));
                }
            },
            {
                "renew",
                [](const PolicyEdit&, C* c)
                {
                    return add(c, {}, base::Json().set("do", "renew"));
                }
            },
        };

        return kHandlers;
    }

    // A policy signed here takes machines back by itself. The person's word goes in so that it holds when a fleet server signs the policy again.
    void keepBack(const std::vector<std::string>& to, publish::PolicyEditor* editor) const
    {
        if (to.empty())
        {
            return;
        }

        PolicyChanges words;
        const auto key = keys::ApprovalKey::find(m_p.value("key"));
        std::string why =
            key.ok() ? publish::WayBack::allow(arg(0), arg(1), to, key.key, *m_trust, base::Time::now(), &words)
                     : key.error;

        if (why.empty())
        {
            why = words.apply(editor);
        }

        if (!why.empty())
        {
            std::cerr << "warning: machines go back only while this policy is the one they have: " << why << "\n";
        }
    }

    // The key signs without being asked for; the versions come from the server, so a person looks at those. "" or why machines stay.
    std::string letBack(const std::vector<std::string>& to, const std::string& said, PolicyChanges* changes)
    {
        const auto key = keys::ApprovalKey::find(m_p.value("key"));

        std::string why = key.error;
        if (!key.ok() || !(m_trust = TrustOption::find(m_p, published(), &why)))
        {
            return why;
        }

        if (!m_p.isSet("yes") && to != std::vector<std::string>{ m_p.value("to") })
        {
            std::cout
                << "Machines that have " << arg(1) << " or older may go back to " << said << " until "
                << base::Time::toIso(base::Time::now() + std::chrono::hours(24 * StepBack::kMaxDays)).substr(0, 10)
                << ". Approve that? [y/N] " << std::flush;

            std::string answer;
            if (!std::getline(std::cin, answer) || (answer != "y" && answer != "yes"))
            {
                return "not approved";
            }
        }

        return publish::WayBack::allow(arg(0), arg(1), to, key.key, *m_trust, base::Time::now(), changes);
    }

    std::string stays(const std::vector<std::string>& all, const std::string& why) const
    {
        std::string out = "machines that have " + arg(1) + " keep it (" + why + "). To let them go back:\n";

        for (const std::string& to : all)
        {
            out += "  updraftctl policy step-back " + arg(0) + " " + arg(1) + " " + to + " --server " +
                   m_p.value("server") + "\n";
        }

        return out;
    }

    std::string stepBack(PolicyChanges* c) const
    {
        if (std::string m = need(3); !m.empty())
        {
            return m;
        }

        std::int64_t days = StepBack::kMaxDays;

        if (m_p.isSet("for-days") &&
            (!base::Text::toInt64(m_p.value("for-days"), &days) || days < 1 || days > StepBack::kMaxDays))
        {
            return "--for-days takes 1 to " + std::to_string(StepBack::kMaxDays);
        }

        const auto key = keys::ApprovalKey::find(m_p.value("key"));
        return key.ok() ? publish::WayBack::allow(arg(0), arg(1), { arg(2) }, key.key, *m_trust, base::Time::now(), c,
                                                  int(days))
                        : key.error;
    }

    static std::string until(const publish::PolicyEditor::Signed& s)
    {
        return s.expires.empty() ? std::string() : ", valid until " + s.expires;
    }

    // The server signs what it makes of these changes itself, if whoever is signed in may ask for it.
    int ask(const std::string& madeFor, const PolicyChanges& changes) const
    {
        std::string why;
        const std::string server = m_p.value("server");
        const base::Json body = base::Json()
                                    .set("base", madeFor.empty() ? std::string() : base::Crypto::sha256Hex(madeFor))
                                    .set("changes", changes.toJson());
        const auto r = FleetCommand::call(server, FleetCommand::tokenFor(server, m_p.value("fleet-token-file")), "POST",
                                          "/admin/policy", body.dump(), &why);

        if (!r)
        {
            return fail(why);
        }

        std::cout << "policy serial " << (*r)["serial"].asInt() << " approved and published by " << server << "\n";
        return kOk;
    }

    int save(publish::PolicyEditor& editor) const
    {
        const auto key = secretKey(m_p);

        if (!key)
        {
            return kUsage;
        }

        std::string why =
            m_trust->approvalProblem(Right::kPolicy, keys::ApprovalKey::publicKeyOf(*key), base::Time::now());

        if (!why.empty())
        {
            return fail("machines would refuse a policy approved with this key: " + why);
        }

        const auto s = editor.finish(*key, &why);

        if (!s)
        {
            return fail(why);
        }

        if (!m_remote)
        {
            const std::string file = m_p.value("file");

            if (!write(file, s->json, &why) || !write(file + ".sig", s->signature, &why))
            {
                return fail(why);
            }

            std::cout << "policy serial " << s->serial << " written to " << file << " (+ .sig)" << until(*s) << "\n";
            return kOk;
        }

        if (!m_p.isSet("push"))
        {
            std::cout << s->json << "\n# not pushed: add --push to publish serial " << s->serial << "\n";
            return kOk;
        }

        const GitHub gh(m_p);

        const std::string commit = m_p.isSet("message")
                                       ? m_p.value("message")
                                       : "policy: " + m_action + " (serial " + std::to_string(s->serial) + ")";
        if (const std::string bad = gh.policies(m_path, m_ref).publish({ s->json, s->signature }, *m_trust, commit).why;
            !bad.empty())
        {
            return fail(bad + "\nre-run to try again");
        }

        std::cout << "policy serial " << s->serial << " pushed to " << gh.repo().toString() << until(*s) << "\n";
        return kOk;
    }

    const CommandLine& m_p;
    bool m_byServer, m_remote;
    std::string m_path, m_channel, m_ref, m_action;
    std::optional<Trust> m_trust;
    bool m_there = false;
    std::vector<std::string> m_args;
};

CommandLine policyOptions()
{
    CommandLine p("updraftctl policy", "Edit, approve and publish channels.json");
    p.add({ "file", "file", "Local policy file (default mode; writes FILE and FILE.sig)", "" })
        .add(kRepo)
        .add(kKey)
        .add(kToken)
        .add(kApi)
        .add(
            {
                "server", "url",
                "The policy this fleet server hands out: it approves and publishes, for an admin who is signed in (--fleet-token-file, or updraftctl fleet login)",
                ""
            })
        .add({ "path", "path", "Policy path in the repo", "" })
        .add({ "ref", "branch", "Branch", "" })
        .add({ "push", "", "Write the approved policy back to --repo (contents API)", "" })
        .add({ "channel", "name", "Channel (default: stable)", "" })
        .add({ "rollout", "pct", "Rollout percent 0..100", "" })
        .add({ "to", "version", "Fallback version for `recall`", "" })
        .add(
            {
                "yes", "",
                "don't ask: recall with --server, before machines may go back; approve-again, when the policy does not verify and you have looked through it",
                ""
            })
        .add({ "for-days", "n", "step-back: how long machines may still go back, 1 to 90 days (default 90)", "" })
        .add({ "platform", "id", "Platform id for `override`", "" })
        .add({ "message", "text", "Commit message for --push", "" })
        .add(
            {
                "install-at", "time",
                "promote/schedule: not before this date and time (2026-12-20T02:00 = each machine's local time; add Z or +01:00 for one moment everywhere); machines download at once",
                ""
            })
        .add(
            {
                "predownload", "on|off",
                "promote: machines outside the rollout download the target too and hold it (--predownload=off turns it off)",
                ""
            })
        .add(
        {
            "force-after", "hours", "promote: hours after which a held release installs without approval (-1 = never)",
            ""
        })
        .add({ "group", "name", "schedule/clear-schedule: the host group", "" })
        .add({ "days", "list", "schedule: weekly slot days, e.g. sat,sun (default: every day)", "" })
        .add({ "at", "time", "schedule: weekly slot start HH:mm", "" })
        .add({ "duration", "min", "schedule: weekly slot length in minutes (default 120)", "" })
        .add(
        {
            "fleet-server", "url",
            "promote/rollout: check the fleet server first and warn when the newest version fails too often", ""
        })
        .add(
            {
                "fleet-token-file", "file",
                "File (- = standard input) with the token for --server and --fleet-server (or UPDRAFT_FLEET_TOKEN, or your sign-in)",
                ""
            })
        .add(
        {
            "max-failure-rate", "rate",
            "With --fleet-server: the failure rate that triggers the warning (default 0.05)", ""
        })
        .positionals(
            1, 6,
            "show|promote|rollout|recall|unrecall|pin|unpin|override|clear-override|next|schedule|clear-schedule PRODUCT [VERSION|KEY]... | step-back PRODUCT FROM TO | expire DAYS|never | renew | approve-again");
    TrustOption::add(&p);
    return p;
}

} // namespace

namespace
{

// Whether machines would take a release signed with this key. A build system that knows no root can still sign: the machines decide.
int releaseSigner(const CommandLine& p, const std::string& key)
{
    if (!TrustOption::given(p))
    {
        std::cerr << "note: not checked whether this key may approve releases (--root FILE does that)\n";
        return kOk;
    }

    std::string why;
    const std::string to = p.value("to"), folder = to.starts_with("dir:") ? to.substr(4) : std::string();
    const auto trust = TrustOption::find(
        p, folder.empty() ? TrustOption::Fetch() : TrustOption::beside(folder + "/channels.json"), &why);

    if (!trust)
    {
        return fail(why);
    }

    why = trust->approvalProblem(Right::kRelease, keys::ApprovalKey::publicKeyOf(key), base::Time::now());
    return why.empty() ? kOk : fail("machines would refuse a release approved with this key: " + why);
}

} // namespace

int PublishCommands::release(const std::vector<std::string>& args)
{
    if (args.empty() || args[0] != "create")
    {
        std::cerr
            << "usage: updraftctl release create (--repo O/R | --to dir:PATH | --to server:URL) [--tag vX.Y.Z] --key FILE PKG.upkg...\n";
        return kUsage;
    }

    CommandLine p = releaseOptions();

    int code = kOk;
    if (!parse(p, args, &code))
    {
        return code;
    }

    const auto key = secretKey(p);

    if (!key)
    {
        return kUsage;
    }

    if (const int bad = releaseSigner(p, *key); bad != kOk)
    {
        return bad;
    }

    const std::vector<std::string> pos(p.positional().begin() + 1, p.positional().end());

    if (pos.empty() && !p.isSet("external"))
    {
        return usage("give at least one package or --external SPEC.json");
    }

    publish::ManifestInput in;
    in.packages = pos;
    in.product = p.value("product");
    in.version = p.value("version");
    std::string why;
    const auto externals = ExternalCommand::load(p.values("external"), &why);

    if (!externals)
    {
        return fail(why);
    }

    in.externals = *externals;

    if (p.isSet("notes-file"))
    {
        const auto notes = read(p.value("notes-file"));

        if (!notes)
        {
            return fail("cannot read " + p.value("notes-file"));
        }

        in.notesMarkdown = *notes;
    }

    in.minAgent = p.value("min-agent");
    in.upgradeFrom = p.value("upgrade-from");
    in.downgradeAllowed = p.isSet("allow-downgrade") && !p.isSet("no-downgrade");
    in.undoAllowed = !p.isSet("no-undo");
    in.requiresReboot = p.isSet("requires-reboot");
    in.released = p.value("released");

    for (const std::string& spec : p.values("delta"))
    {
        const std::size_t eq = spec.find('=');

        if (eq == 0 || eq == std::string::npos)
        {
            return usage("--delta expects FROMVERSION=FILE.udelta");
        }

        in.deltas.push_back({ spec.substr(0, eq), spec.substr(eq + 1) });
    }

    if (p.isSet("out-dir") && (p.isSet("delta-from") || p.isSet("delta-last")))
    {
        return usage(
            "--out-dir writes only the manifest: make the deltas with `updraftctl delta` and attach them with --delta");
    }

    const base::ScratchDir scratch; // holds built deltas until they are uploaded
    if (const int bad = buildDeltas(p, scratch.path(), &in); bad != kOk)
    {
        return bad;
    }

    auto built = publish::ManifestBuilder::build(in, *key);

    if (!built)
    {
        return fail(built.error().message);
    }

    std::vector<std::string> files = pos; // what travels with the release besides the manifest

    for (const auto& e : in.externals)
    {
        if (!e.file.empty())
        {
            files.push_back(e.file);
        }
    }

    for (const auto& d : in.deltas)
    {
        files.push_back(d.second);
    }

    const ReleaseUpload release(p, std::move(*built), std::move(files));

    if (p.isSet("out-dir"))
    {
        return release.toFolder();
    }

    if (p.isSet("to"))
    {
        return release.toStaticHost(*key);
    }

    return release.toGitHub(in.notesMarkdown);
}

int PublishCommands::approvePackage(const std::vector<std::string>& args)
{
    CommandLine p("updraftctl approve-package",
                  "Approve a package for installers that know your fleet's root certificate");
    TrustOption::add(&p);
    p.add(kKey)
        .add({ "output", "file", "Signature file (default: PACKAGE.sig)", "", { "o" } })
        .positionals(1, 1, "PACKAGE.upkg");

    int code = kOk;
    if (!parse(p, args, &code))
    {
        return code;
    }

    const auto key = secretKey(p);

    if (!key)
    {
        return kUsage;
    }

    const std::string pkgPath = p.positional()[0];
    std::int64_t size = 0;
    const auto digest = base::Sha256::file(pkgPath, &size);

    if (!digest)
    {
        return fail("cannot read " + pkgPath);
    }

    std::string why;
    TrustOption::Files trust;
    const auto fleet = TrustOption::fleet(p, TrustOption::Fetch(), &why, &trust);

    if (!fleet)
    {
        return fail(why);
    }

    // An installer checks it alone, from the root it was built with: so does this.
    const std::string hash = base::Crypto::toHex(*digest),
                      sig = pkg::PackageSignature::sign(hash, size, *key, { trust.json, trust.signature, trust.roots });
    why = sig.empty() ? "the key is not an approval key"
                      : pkg::PackageSignature::verify(sig, hash, size, fleet->roots().front().key());

    if (!why.empty())
    {
        return fail("installers would refuse this signature: " + why);
    }

    const std::string outPath = p.isSet("output") ? p.value("output") : pkgPath + ".sig";

    if (!write(outPath, sig, &why))
    {
        return fail("cannot write " + outPath + " " + why);
    }

    std::cout << "wrote " << outPath << " (installers with your root certificate accept " << pkgPath
              << " only together with it;\n"
              << "updraftctl sfx embeds it automatically)\n";
    return kOk;
}

int PublishCommands::delta(const std::vector<std::string>& args)
{
    CommandLine p("updraftctl delta", "An upgrade shortcut from one package to the next");
    p.add({ "output", "file", "Output .udelta file", "", { "o" } })
        .add({ "level", "n", "zstd level (default 19)", "" })
        .positionals(2, 2, "OLD.upkg NEW.upkg");

    int code = kOk;
    if (!parse(p, args, &code))
    {
        return code;
    }

    if (!p.isSet("output"))
    {
        return usage("delta needs -o");
    }

    const auto& pos = p.positional();
    const std::string output = p.value("output");

    const auto d =
        pkg::Delta::make(pos[0], pos[1], output, p.isSet("level") ? std::atoi(p.value("level").c_str()) : 19);
    if (!d)
    {
        return fail(d.error().message);
    }

    std::error_code ec;
    std::cout << "wrote " << output << " (" << std::filesystem::file_size(Fs::path(output), ec)
              << " bytes; the full package is " << std::filesystem::file_size(Fs::path(pos[1]), ec) << ")\n"
              << "attach it with: updraftctl release create ... --delta <old version>=" << output << " " << pos[1]
              << "\n";
    return kOk;
}

int PublishCommands::policy(const std::vector<std::string>& args)
{
    CommandLine p = policyOptions();

    int code = kOk;
    if (!parse(p, args, &code))
    {
        return code;
    }

    return PolicyEdit(p).run();
}

namespace
{

// What a signed file is, by what is in it, and whether its content makes sense. "" or why not.
struct SignedFile
{
    DocumentKind kind;
    const char* right;
    std::function<std::string(const std::string&, std::string* said)> read;
};

std::string readManifest(const std::string& text, std::string* said)
{
    std::string why;
    const auto m = Manifest::fromJson(text, &why);

    if (m)
    {
        *said = "manifest for " + m->product + " " + m->version.toString() + ", " +
                std::to_string(m->artifacts.size()) + " artifact(s), signature valid";
    }

    return m ? std::string() : why;
}

std::string readPolicy(const std::string& text, std::string* said)
{
    std::string why;
    const auto p = Policy::fromJson(text, &why);

    if (!p)
    {
        return why;
    }

    *said = "policy serial " + std::to_string(p->serial) + ", " + std::to_string(p->products.size()) +
            " product(s), signature valid";

    if (!p->expires)
    {
        return {};
    }

    if (p->expired(base::Time::now()))
    {
        return "it EXPIRED at " + base::Time::toIso(*p->expires);
    }

    *said += ", valid until " + base::Time::toIso(*p->expires);
    return {};
}

std::string readCatalog(const std::string& text, std::string* said)
{
    std::string why;
    const auto c = Catalog::parse(text, &why);

    if (!c)
    {
        return why;
    }

    if (c->expired(base::Time::now()))
    {
        return "it EXPIRED at " + base::Time::toIso(*c->expires);
    }

    *said = "catalogue serial " + std::to_string(c->serial) + ", " + std::to_string(c->packages.size()) +
            " package(s), signature valid" + (c->expires ? ", valid until " + base::Time::toIso(*c->expires) : "");
    return {};
}

std::optional<SignedFile> kindOf(const std::string& text)
{
    const base::Json o = base::Json::parse(text).value_or(base::Json());

    if (o.contains("artifacts"))
    {
        return SignedFile
        {
            DocumentKind::Release,
            Right::kRelease,
            readManifest
        };
    }

    if (o["packages"].isArray())
    {
        return SignedFile
        {
            DocumentKind::Catalog,
            Right::kSoftware,
            readCatalog
        }; // a policy's are an object
    }

    if (o.contains("products"))
    {
        return SignedFile
        {
            DocumentKind::Policy,
            Right::kPolicy,
            readPolicy
        };
    }

    return std::nullopt;
}

} // namespace

int PublishCommands::verify(const std::vector<std::string>& args)
{
    CommandLine p("updraftctl verify", "Check an approved manifest, policy, catalogue or trust file as a machine does");
    p.add({ "sig", "file", "Signature file (default: FILE.sig)", "" }).positionals(1, 1, "FILE");
    TrustOption::add(&p);

    int code = kOk;
    if (!parse(p, args, &code))
    {
        return code;
    }

    const std::string path = p.positional()[0];
    const auto doc = read(path);

    if (!doc)
    {
        return fail("cannot read " + path);
    }

    const std::string sig = read(p.isSet("sig") ? p.value("sig") : path + ".sig").value_or(std::string());
    const auto failed = [](const std::string& why)
    {
        std::cerr << "FAILED: " << why << "\n";
        return kFail;
    };

    std::string why, said;

    if (base::Json::parse(*doc).value_or(base::Json()).contains("accounts"))
    {
        const auto t = TrustOption::find(
            p,
            [&](std::string*)
            {
                return std::optional(TrustOption::Files
                {
                    *doc,
                    sig,
                    base::Fs::readFile(RootChain::beside(path), RootChain::kMaxBytes).value_or(std::string())
                });
            },
            &why);

        if (!t)
        {
            return failed(why);
        }

        if (t->json() != *doc)
        {
            return failed("a newer trust file is known here: serial " + std::to_string(t->serial()));
        }

        std::cout << "OK: trust file serial " << t->serial() << ", " << t->file()->accounts.size()
                  << " account(s), approved by the root\n";
        return kOk;
    }

    const auto kind = kindOf(*doc);

    if (!kind)
    {
        return failed("it is neither a manifest, a policy, a catalogue nor a trust file");
    }

    const auto trust = TrustOption::find(p, TrustOption::beside(path), &why);

    if (!trust)
    {
        return fail(why);
    }

    if (const std::string bad = trust->vouched(kind->kind, kind->right, *doc, sig, base::Time::now()); !bad.empty())
    {
        return failed(bad);
    }

    if (why = kind->read(*doc, &said); !why.empty())
    {
        return failed("the signature is good, but " + why);
    }

    std::cout << "OK: " << said << "\n";
    return kOk;
}
