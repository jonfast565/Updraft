#include "updraft/publish/PolicyPublisher.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/model/KeyChain.h"
#include "updraft/model/SignedDocument.h"
#include "updraft/publish/GitHubPublisher.h"

#include <chrono>
#include <filesystem>
#include <thread>

namespace updraft::publish {

using base::Fs;
using base::Json;
using Kind = Destination::Kind;

namespace {
constexpr int kTimeoutMs = 30000, kReadAgain = 5;

// A path below the folder or repository: no way out of it, and nothing hidden.
bool goodPath(const std::string &path)
{
    if (path.empty() || path.size() > 500) return false;
    for (const std::string &part : base::Text::split(path, '/')) if (part.empty() || part.front() == '.' || part.find('\\') != std::string::npos) return false;
    return true;
}
}

// ---- where ----------------------------------------------------------------------------------------------------------

std::string Destination::problem() const
{
    if (kind == Kind::None) return "Choose where to publish.";
    if (!goodPath(path)) return "The policy's path is not usable.";
    if (kind == Kind::Folder) return folder.empty() ? "Choose the folder." : std::string();
    const auto parts = base::Text::split(repo, '/');
    if (parts.size() != 2 || parts[0].empty() || parts[1].empty()) return "Give the repository as owner/repo.";
    if (branch.empty()) return "Give the branch.";
    const auto url = base::Url::parse(api);
    if (!url || (url->scheme() != "https" && url->host() != "127.0.0.1" && url->host() != "localhost")) return "The GitHub address must start with https://";
    return {};
}

std::string Destination::name() const { return kind == Kind::GitHub ? repo + " on GitHub" : folder; }

Json Destination::toJson() const
{
    if (kind == Kind::None) return Json().set("kind", "none");
    if (kind == Kind::Folder) return Json().set("kind", "folder").set("folder", folder).set("path", path);
    return Json().set("kind", "github").set("repo", repo).set("branch", branch).set("api", api).set("path", path);
}

std::optional<Destination> Destination::fromJson(const Json &o)
{
    Destination d;
    const std::string kind = o["kind"].asString();
    if (kind == "none") return d;
    if (kind != "folder" && kind != "github") return std::nullopt;
    d.kind = kind == "folder" ? Kind::Folder : Kind::GitHub;
    d.folder = o["folder"].asString();
    d.repo = o["repo"].asString();
    if (o["branch"].isString()) d.branch = o["branch"].asString();
    if (o["api"].isString()) d.api = o["api"].asString();
    if (o["path"].isString()) d.path = o["path"].asString();
    return d.problem().empty() ? std::optional(d) : std::nullopt;
}

// ---- what is there --------------------------------------------------------------------------------------------------

namespace {
GitHubPublisher github(const Destination &d, const std::string &token)
{
    GitHubPublisher::Config c;
    c.apiBase = d.api;
    c.token = token;
    c.timeoutMs = kTimeoutMs;
    return GitHubPublisher(std::move(c));
}
GitHubPublisher::Repo repoOf(const Destination &d)
{
    const std::size_t slash = d.repo.find('/');
    return {d.repo.substr(0, slash), d.repo.substr(slash + 1)};
}
}

std::int64_t PolicyPublisher::serial(const PolicyFile &p)
{
    const auto o = Json::parse(p.json);
    return o ? (*o)["serial"].asInt() : 0;
}

base::Result<PolicyFile> PolicyPublisher::current() const
{
    if (const std::string bad = m_to.problem(); !bad.empty()) return base::Error{base::Error::Kind::Io, bad};
    if (m_to.kind == Kind::Folder) {
        std::error_code ec;
        if (!std::filesystem::is_directory(Fs::path(m_to.folder), ec)) return base::Error{base::Error::Kind::Io, "The folder is not there: " + m_to.folder};
        if (!Fs::existsAny(file())) return PolicyFile{};
        std::string why;
        const auto p = PolicyFile::read(file(), &why);
        return p ? base::Result<PolicyFile>(*p) : base::Result<PolicyFile>(base::Error{base::Error::Kind::Io, why});
    }
    const GitHubPublisher gh = github(m_to, m_token);
    const auto json = gh.readFile(repoOf(m_to), m_to.path, m_to.branch);
    if (!json) return json.error();
    if (!*json) return PolicyFile{};
    const auto signature = gh.readFile(repoOf(m_to), m_to.path + ".sig", m_to.branch);
    if (!signature) return signature.error();
    return PolicyFile{**json, signature->value_or(std::string())};
}

// Serials only ever rise, and each edit takes the next: the same serial with other bytes means two people edited at once.
std::string PolicyPublisher::compare(const PolicyFile &there, const PolicyFile &ours)
{
    if (there.json.empty() || there.json == ours.json) return {};
    const std::int64_t theirs = serial(there), mine = serial(ours);
    if (theirs < mine) return {};
    return "Somebody else published serial " + std::to_string(theirs) + (theirs == mine ? ", another one than yours" : ", newer than yours (" + std::to_string(mine) + ")") + ". Get that policy file first.";
}

std::string PolicyPublisher::check(const PolicyFile &local) const
{
    const auto there = current();
    if (!there) return there.error().message;
    if (there->json.empty() || there->json == local.json) return {};
    if (const std::string why = compare(*there, local); !why.empty()) return why;
    return "Your policy file (serial " + std::to_string(serial(local)) + ") is not the published one (serial " + std::to_string(serial(*there)) + "). Publish it first, or use the published one.";
}

// ---- putting it there -----------------------------------------------------------------------------------------------

// The document first, its signature second. In between machines see a pair that does not match, refuse it and keep the policy
// they have.
std::string PolicyPublisher::write(const PolicyFile &p, const std::string &message) const
{
    if (m_to.kind == Kind::Folder) {
        std::string why;
        return p.write(file(), &why) ? std::string() : why;
    }
    GitHubPublisher gh = github(m_to, m_token);
    const std::string commit = message.empty() ? "policy: serial " + std::to_string(serial(p)) : message;
    for (const auto &[path, bytes] : {std::pair{m_to.path, &p.json}, std::pair{m_to.path + ".sig", &p.signature}})
        if (const auto r = gh.putFile(repoOf(m_to), path, m_to.branch, *bytes, commit); !r) return r.error().message;
    return {};
}

PolicyPublisher::Outcome PolicyPublisher::publish(const PolicyFile &policy, const std::string &publicKey, const std::string &message) const
{
    if (const std::string bad = SignedDocument::verify(policy.json, policy.signature, publicKey); !bad.empty()) return {"The policy is not signed with your key: " + bad};
    const auto there = current();
    if (!there) return {there.error().message};
    if (const std::string why = compare(*there, policy); !why.empty()) return {why, true, *there};
    if (there->json != policy.json || there->signature != policy.signature)
        if (const std::string why = write(policy, message); !why.empty()) return {why};
    auto after = current();
    // GitHub may hand out the old bytes for a moment after a write.
    for (int again = 0; again < kReadAgain && m_to.kind == Kind::GitHub && after && after->json + after->signature != policy.json + policy.signature; ++again) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        after = current();
    }
    if (!after) return {"It was written, but could not be read back: " + after.error().message};
    return after->json == policy.json && after->signature == policy.signature ? Outcome{} : Outcome{"What is there now is not what was written."};
}

base::Result<std::string> PolicyPublisher::keyFile() const
{
    if (const std::string bad = m_to.problem(); !bad.empty()) return base::Error{base::Error::Kind::Io, bad};
    const std::string path = KeyFile::beside(m_to.path);
    if (m_to.kind == Kind::GitHub) {
        const auto f = github(m_to, m_token).readFile(repoOf(m_to), path, m_to.branch);
        return f ? base::Result<std::string>(f->value_or(std::string())) : base::Result<std::string>(f.error());
    }
    const std::string at = m_to.folder + "/" + path;
    if (!Fs::existsAny(at)) return std::string();
    std::string why;
    auto bytes = Fs::readFile(at, KeyFile::kMaxBytes, &why);
    return bytes ? base::Result<std::string>(std::move(*bytes)) : base::Result<std::string>(base::Error{base::Error::Kind::Io, why});
}

std::string PolicyPublisher::publishKeyFile(const std::string &before, const std::string &after, const std::string &message) const
{
    if (after.size() > KeyFile::kMaxBytes) return "The record of keys has become too large for machines to read.";
    const auto there = keyFile();
    if (!there) return there.error().message;
    if (*there == after) return {};
    if (*there != before) return "Somebody else changed the published keys just now.";
    const std::string path = KeyFile::beside(m_to.path);
    std::string why;
    if (m_to.kind == Kind::Folder && !Fs::writeFileAtomic(m_to.folder + "/" + path, after, Fs::Access::KeepOrShared, &why)) return why;
    if (m_to.kind == Kind::GitHub)
        if (const auto r = github(m_to, m_token).putFile(repoOf(m_to), path, m_to.branch, after, message); !r) return r.error().message;
    for (int again = 0;; ++again) {   // GitHub may hand out the old bytes for a moment
        const auto now = keyFile();
        if (now && *now == after) return {};
        if (again >= kReadAgain || m_to.kind != Kind::GitHub) return now ? "The published keys are not what was written." : now.error().message;
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}

std::string PolicyPublisher::bringUpToDate(const std::string &file, bool *changed) const
{
    *changed = false;
    const auto there = current();
    if (!there) return there.error().message;
    if (there->json.empty()) return "Nothing is published there yet.";
    std::string why;
    const auto have = PolicyFile::read(file, &why);
    if (have && (have->json == there->json || serial(*have) > serial(*there))) return {};
    *changed = true;
    return Fs::makeDirs(Fs::utf8(Fs::path(file).parent_path()), &why) && there->write(file, &why) ? std::string() : why;
}

} // namespace updraft::publish
