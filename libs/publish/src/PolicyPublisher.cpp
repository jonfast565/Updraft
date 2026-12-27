#include "updraft/publish/PolicyPublisher.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/base/Time.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/RootChain.h"
#include "updraft/model/SoftwareIcon.h"
#include "updraft/model/TrustFile.h"
#include "updraft/publish/GitHubPublisher.h"

#include <chrono>
#include <filesystem>
#include <thread>

namespace updraft::publish
{

using base::Fs;
using base::Json;
using Kind = Destination::Kind;

namespace
{

constexpr int kTimeoutMs = 30000, kReadAgain = 5;

// A path below the folder or repository: no way out of it, and nothing hidden.
bool goodPath(const std::string& path)
{
    if (path.empty() || path.size() > 500)
    {
        return false;
    }

    for (const std::string& part : base::Text::split(path, '/'))
    {
        if (part.empty() || part.front() == '.' || part.find('\\') != std::string::npos)
        {
            return false;
        }
    }

    return true;
}

}

// ---- where ----------------------------------------------------------------------------------------------------------

std::string Destination::problem() const
{
    if (kind == Kind::None)
    {
        return "Choose where to publish.";
    }

    if (!goodPath(path))
    {
        return "The policy's path is not usable.";
    }

    if (kind == Kind::Folder)
    {
        return folder.empty() ? "Choose the folder." : std::string();
    }

    if (kind == Kind::Server)
    {
        return server.empty() ? "Connect to the fleet server first." : std::string();
    }

    const auto parts = base::Text::split(repo, '/');
    if (parts.size() != 2 || parts[0].empty() || parts[1].empty())
    {
        return "Give the repository as owner/repo.";
    }

    if (branch.empty())
    {
        return "Give the branch.";
    }

    const auto url = base::Url::parse(api);
    if (!url || (url->scheme() != "https" && url->host() != "127.0.0.1" && url->host() != "localhost"))
    {
        return "The GitHub address must start with https://";
    }

    return {};
}

std::string Destination::name() const
{
    return kind == Kind::GitHub ? repo + " on GitHub" : kind == Kind::Server ? "the fleet server" : folder;
}

Json Destination::toJson() const
{
    if (kind == Kind::None)
    {
        return Json().set("kind", "none");
    }

    if (kind == Kind::Server)
    {
        return Json().set("kind", "server");
    }

    if (kind == Kind::Folder)
    {
        return Json().set("kind", "folder").set("folder", folder).set("path", path);
    }

    return Json().set("kind", "github").set("repo", repo).set("branch", branch).set("api", api).set("path", path);
}

std::optional<Destination> Destination::fromJson(const Json& o)
{
    Destination d;
    const std::string kind = o["kind"].asString();

    if (kind == "none")
    {
        return d;
    }

    if (kind == "server")
    {
        d.kind = Kind::Server;
        return d;
    }

    if (kind != "folder" && kind != "github")
    {
        return std::nullopt;
    }

    d.kind = kind == "folder" ? Kind::Folder : Kind::GitHub;
    d.folder = o["folder"].asString();
    d.repo = o["repo"].asString();

    if (o["branch"].isString())
    {
        d.branch = o["branch"].asString();
    }

    if (o["api"].isString())
    {
        d.api = o["api"].asString();
    }

    if (o["path"].isString())
    {
        d.path = o["path"].asString();
    }

    return d.problem().empty() ? std::optional(d) : std::nullopt;
}

// ---- what is there --------------------------------------------------------------------------------------------------

namespace
{

GitHubPublisher github(const Destination& d, const std::string& token)
{
    GitHubPublisher::Config c;
    c.apiBase = d.api;
    c.token = token;
    c.timeoutMs = kTimeoutMs;
    return GitHubPublisher(std::move(c));
}

GitHubPublisher::Repo repoOf(const Destination& d)
{
    const std::size_t slash = d.repo.find('/');
    return { d.repo.substr(0, slash), d.repo.substr(slash + 1) };
}

}

std::int64_t PolicyPublisher::serial(const PolicyFile& p)
{
    const auto o = Json::parse(p.json);
    return o ? (*o)["serial"].asInt() : 0;
}

base::Result<PolicyFile> PolicyPublisher::current() const
{
    return read(m_to.path);
}

base::Result<PolicyFile> PolicyPublisher::read(const std::string& path) const
{
    if (const std::string bad = m_to.problem(); !bad.empty())
    {
        return base::Error
        {
            base::Error::Kind::Io,
            bad
        };
    }

    if (m_to.kind == Kind::Folder)
    {
        std::error_code ec;
        if (!std::filesystem::is_directory(Fs::path(m_to.folder), ec))
        {
            return base::Error
            {
                base::Error::Kind::Io,
                "The folder is not there: " + m_to.folder
            };
        }

        const std::string file = m_to.folder + "/" + path;

        if (!Fs::existsAny(file))
        {
            return PolicyFile{};
        }

        std::string why;
        const auto p = PolicyFile::read(file, &why);
        return p ? base::Result<PolicyFile>(*p) : base::Result<PolicyFile>(base::Error
        {
            base::Error::Kind::Io,
            why
        });
    }

    if (m_to.kind == Kind::Server)
    {
        const auto json = fetch(path), signature = fetch(path + ".sig");
        return !json        ? base::Result<PolicyFile>(json.error())
               : !signature ? base::Result<PolicyFile>(signature.error())
                            : base::Result<PolicyFile>(PolicyFile{ *json, *signature });
    }

    const GitHubPublisher gh = github(m_to, m_token);
    const auto json = gh.readFile(repoOf(m_to), path, m_to.branch);

    if (!json)
    {
        return json.error();
    }

    if (!*json)
    {
        return PolicyFile{};
    }

    const auto signature = gh.readFile(repoOf(m_to), path + ".sig", m_to.branch);

    if (!signature)
    {
        return signature.error();
    }

    return PolicyFile{ **json, signature->value_or(std::string()) };
}

// Serials only ever rise, and each edit takes the next: the same serial with other bytes means two people edited at once.
std::string PolicyPublisher::compare(const PolicyFile& there, const PolicyFile& ours)
{
    if (there.json.empty() || there.json == ours.json)
    {
        return {};
    }

    const std::int64_t theirs = serial(there), mine = serial(ours);

    if (theirs < mine)
    {
        return {};
    }

    return "Somebody else published serial " + std::to_string(theirs) +
           (theirs == mine ? ", another one than yours" : ", newer than yours (" + std::to_string(mine) + ")") +
           ". Get that file first.";
}

std::string PolicyPublisher::check(const PolicyFile& local) const
{
    const auto there = current();

    if (!there)
    {
        return there.error().message;
    }

    if (there->json.empty() || there->json == local.json)
    {
        return {};
    }

    if (const std::string why = compare(*there, local); !why.empty())
    {
        return why;
    }

    return "Your policy file (serial " + std::to_string(serial(local)) + ") is not the published one (serial " +
           std::to_string(serial(*there)) + "). Publish it first, or use the published one.";
}

// ---- putting it there -----------------------------------------------------------------------------------------------

namespace
{

constexpr const char* kSignsItself = "The fleet server approves and publishes by itself.";

}

// The document first, its signature second. In between machines see a pair that does not match, refuse it and keep the policy
// they have.
std::string PolicyPublisher::write(const std::string& path, const PolicyFile& p, const std::string& message) const
{
    if (m_to.kind == Kind::Server)
    {
        return kSignsItself;
    }

    if (m_to.kind == Kind::Folder)
    {
        std::string why;
        return p.write(m_to.folder + "/" + path, &why) ? std::string() : why;
    }

    GitHubPublisher gh = github(m_to, m_token);
    for (const auto& [name, bytes] : { std::pair{ path, &p.json }, std::pair{ path + ".sig", &p.signature } })
    {
        if (const auto r = gh.putFile(repoOf(m_to), name, m_to.branch, *bytes, message); !r)
        {
            return r.error().message;
        }
    }

    return {};
}

std::string PolicyPublisher::readBack(const std::string& path, const PolicyFile& p) const
{
    for (int again = 0;; ++again)
    {
        const auto now = read(path);

        if (now && now->json == p.json && now->signature == p.signature)
        {
            return {};
        }

        // GitHub may hand out the old bytes for a moment after a write.
        if (again >= kReadAgain || m_to.kind != Kind::GitHub)
        {
            return now ? "What is there now is not what was written."
                       : "It was written, but could not be read back: " + now.error().message;
        }

        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}

PolicyPublisher::Outcome PolicyPublisher::put(DocumentKind kind, const std::string& path, const PolicyFile& ours,
                                              const Trust& trust, const std::string& message) const
{
    const bool policy = kind == DocumentKind::Policy;
    const std::string what = policy ? "policy" : "catalogue";

    if (const std::string bad = trust.vouched(kind, policy ? Right::kPolicy : Right::kSoftware, ours.json,
                                              ours.signature, base::Time::now());
        !bad.empty())
    {
        return { "Machines would refuse this " + what + ": " + bad };
    }

    const auto there = read(path);

    if (!there)
    {
        return { there.error().message };
    }

    if (const std::string why = compare(*there, ours); !why.empty())
    {
        return { why, true, *there };
    }

    if (there->json != ours.json || there->signature != ours.signature)
    {
        if (const std::string why =
                write(path, ours, message.empty() ? what + ": serial " + std::to_string(serial(ours)) : message);
            !why.empty())
        {
            return { why };
        }
    }

    return { readBack(path, ours) };
}

PolicyPublisher::Outcome PolicyPublisher::publish(const PolicyFile& policy, const Trust& trust,
                                                  const std::string& message) const
{
    return put(DocumentKind::Policy, m_to.path, policy, trust, message);
}

base::Result<PolicyFile> PolicyPublisher::catalog() const
{
    return read(Catalog::beside(m_to.path));
}

PolicyPublisher::Outcome PolicyPublisher::publishCatalog(const PolicyFile& catalog, const Trust& trust,
                                                         const std::string& message) const
{
    return put(DocumentKind::Catalog, Catalog::beside(m_to.path), catalog, trust, message);
}

base::Result<std::string> PolicyPublisher::icon(const std::string& hash) const
{
    if (const std::string bad = m_to.problem(); !bad.empty())
    {
        return base::Error
        {
            base::Error::Kind::Io,
            bad
        };
    }

    const std::string catalog = Catalog::beside(m_to.path);
    return readOne(catalog.substr(0, catalog.size() - std::string_view(Catalog::kName).size()) +
                   SoftwareIcon::place(hash, false));
}

base::Result<ServerPublisher::Icon> PolicyPublisher::publishIcon(const std::string& png, const std::string& plain,
                                                                 const std::string& message) const
{
    const auto refused = [](const std::string& why)
    {
        return base::Error
        {
            base::Error::Kind::Io,
            why
        };
    };

    if (const std::string bad = m_to.problem(); !bad.empty())
    {
        return refused(bad);
    }

    for (const bool raw : { false, true })
    {
        if (const std::string bad = SoftwareIcon::problem(raw ? plain : png, raw); !bad.empty())
        {
            return refused("The picture can't be used: " + bad + ".");
        }
    }

    if (m_to.kind == Kind::Server)
    {
        return ServerPublisher({ m_to.server, m_token }).icon(png, plain);
    }

    const ServerPublisher::Icon made
    {
        base::Crypto::sha256Hex(png),
        base::Crypto::sha256Hex(plain)
    };

    const std::string catalog = Catalog::beside(m_to.path),
                      folder = catalog.substr(0, catalog.size() - std::string_view(Catalog::kName).size());

    if (std::string why;
        m_to.kind == Kind::Folder && !Fs::makeDirs(m_to.folder + "/" + folder + SoftwareIcon::kFolder, &why))
    {
        return refused(why);
    }

    for (const bool raw : { false, true })
    {
        const std::string path = folder + SoftwareIcon::place(raw ? made.plain : made.png, raw);
        const auto there = readOne(path);

        if (!there)
        {
            return there.error();
        }

        if (*there == (raw ? plain : png))
        {
            continue;
        }

        if (const std::string why =
                writeOne(path, raw ? plain : png, message.empty() ? "a picture for the catalogue" : message);
            !why.empty())
        {
            return refused(why);
        }
    }

    return made;
}

// Handed out to every machine, so no token goes along.
base::Result<std::string> PolicyPublisher::fetch(const std::string& path) const
{
    io::HttpRequest req;
    req.method = "GET";
    req.url = m_to.server + "/updates/" + path;
    req.timeoutMs = kTimeoutMs;
    io::EventLoop loop;
    io::CurlHttpClient client(loop);
    int status = 0;
    std::string body, problem;
    io::HttpClient::Handlers h;
    h.onResponse = [&](const io::HttpResponse& r)
    {
        status = r.status;
        return true;
    };

    h.onData = [&](std::string_view chunk)
    {
        body.append(chunk);
        return body.size() <= RootChain::kMaxBytes + TrustFile::kMaxBytes;
    };

    h.onDone = [&](const base::Error* e)
    {
        if (e)
        {
            problem = e->message;
        }

        loop.stop();
    };

    const auto call = client.send(std::move(req), std::move(h));
    loop.run();

    if (status == 404)
    {
        return std::string();
    }

    if (status == 200 && problem.empty())
    {
        return body;
    }

    return base::Error
    {
        base::Error::Kind::Network,
        "The fleet server did not hand out " + path +
            (problem.empty() ? " (" + std::to_string(status) + ")." : ": " + problem)
    };
}

base::Result<std::string> PolicyPublisher::readOne(const std::string& path) const
{
    if (m_to.kind == Kind::Server)
    {
        return fetch(path);
    }

    if (m_to.kind == Kind::GitHub)
    {
        const auto bytes = github(m_to, m_token).readFile(repoOf(m_to), path, m_to.branch);
        return bytes ? base::Result<std::string>(bytes->value_or(std::string()))
                     : base::Result<std::string>(bytes.error());
    }

    const std::string file = m_to.folder + "/" + path;

    if (!Fs::existsAny(file))
    {
        return std::string();
    }

    std::string why;
    const auto bytes = Fs::readFile(file, RootChain::kMaxBytes, &why);
    return bytes ? base::Result<std::string>(*bytes)
                 : base::Result<std::string>(base::Error
                 {
                     base::Error::Kind::Io,
                     why
                 });
}

std::string PolicyPublisher::writeOne(const std::string& path, const std::string& bytes,
                                      const std::string& message) const
{
    std::string why;

    if (m_to.kind == Kind::Server)
    {
        return kSignsItself;
    }

    if (m_to.kind == Kind::Folder)
    {
        return Fs::writeFileAtomic(m_to.folder + "/" + path, bytes, Fs::Access::KeepOrShared, &why) ? std::string()
                                                                                                    : why;
    }

    const auto r = github(m_to, m_token).putFile(repoOf(m_to), path, m_to.branch, bytes, message);
    return r ? std::string() : r.error().message;
}

base::Result<TrustFiles> PolicyPublisher::trustFiles() const
{
    const auto pair = read(TrustFile::beside(m_to.path));

    if (!pair)
    {
        return pair.error();
    }

    const auto roots = readOne(RootChain::beside(m_to.path));

    if (!roots)
    {
        return roots.error();
    }

    return TrustFiles
    {
        pair->json,
        pair->signature,
        *roots
    };
}

std::string PolicyPublisher::publishTrust(const TrustFiles& next, const TrustFiles& madeFrom,
                                          const std::string& message) const
{
    const auto there = trustFiles();

    if (!there)
    {
        return there.error().message;
    }

    if (*there == next)
    {
        return {};
    }

    // Stopped half way before, some files are the new ones already: that is still what this was made from.
    const auto ours = [&](std::string TrustFiles::* file)
    {
        return (*there).*file == madeFrom.*file || (*there).*file == next.*file;
    };

    if (!ours(&TrustFiles::json) || !ours(&TrustFiles::signature) || !ours(&TrustFiles::roots))
    {
        return "Somebody else changed the trust file meanwhile. Get that one first.";
    }

    const std::string about = message.empty() ? "trust: serial " + std::to_string(serial({ next.json, {} })) : message;

    if (there->roots != next.roots)
    {
        if (const std::string why = writeOne(RootChain::beside(m_to.path), next.roots, about); !why.empty())
        {
            return why;
        }
    }

    const std::string path = TrustFile::beside(m_to.path);

    if (const std::string why = write(path, { next.json, next.signature }, about); !why.empty())
    {
        return why;
    }

    return readBack(path, { next.json, next.signature });
}

std::string PolicyPublisher::bringUpToDate(const std::string& file, bool* changed) const
{
    *changed = false;
    const auto there = current();

    if (!there)
    {
        return there.error().message;
    }

    if (there->json.empty())
    {
        return "Nothing is published there yet.";
    }

    std::string why;

    const auto have = PolicyFile::read(file, &why);
    if (have && (have->json == there->json || serial(*have) > serial(*there)))
    {
        return {};
    }

    *changed = true;
    return Fs::makeDirs(Fs::utf8(Fs::path(file).parent_path()), &why) && there->write(file, &why) ? std::string() : why;
}

} // namespace updraft::publish
