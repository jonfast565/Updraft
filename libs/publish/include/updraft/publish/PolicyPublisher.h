#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/model/Trust.h"
#include "updraft/publish/Export.h"
#include "updraft/publish/RingApproval.h"
#include "updraft/publish/ServerPublisher.h"

#include <optional>
#include <string>

namespace updraft::publish
{

// Where a signed policy goes for the machines to find: the folder a web server hands out, a file in a GitHub repository, or a fleet server,
// which signs what it is asked for itself (POST /admin/policy), so here it is only read from.
struct UPDRAFT_PUBLISH_EXPORT Destination
{
    enum class Kind
    {
        None,
        Folder,
        GitHub,
        Server
    };
    static constexpr const char* kGitHubApi = "https://api.github.com";
    Kind kind = Kind::None;
    std::string folder;
    std::string server; // its address; not kept, it is the one the console is connected to
    std::string repo, branch = "main", api = kGitHubApi;
    std::string path = "channels.json"; // in the folder or the repository; its signature lies beside it as <path>.sig

    std::string problem() const; // "" when it is filled in
    std::string name() const;    // for a person: the folder, or "acme/policy on GitHub"
    base::Json toJson() const;
    static std::optional<Destination> fromJson(const base::Json& o);
};

// Who may sign, as it is published: trust.json, its signature, and roots.json ("" while the fleet has its first root).
struct UPDRAFT_PUBLISH_EXPORT TrustFiles
{
    std::string json, signature, roots;

    std::string seenAs() const { return json.empty() ? std::string() : Trust::seenAs(json, signature, roots); }

    friend bool operator==(const TrustFiles&, const TrustFiles&) = default;
};

// Puts a signed policy where the machines look, and makes sure that it is there. It holds no signing key: what it is given
// is signed already. Blocks, so not for a window's thread.
class UPDRAFT_PUBLISH_EXPORT PolicyPublisher
{
public:
    PolicyPublisher(Destination to, std::string token)
        : m_to(std::move(to)),
          m_token(std::move(token))
    {}

    base::Result<PolicyFile> current() const; // what is there now; empty strings when nothing is
    // Before an edit of `local`: "" when it is what is published (or nothing is yet), else why not. A policy signed over somebody else's
    // change would take that change back.
    std::string check(const PolicyFile& local) const;

    struct Outcome
    {
        std::string why; // "" once it is there, read back byte for byte
        bool taken =
            false;        // somebody else's newer or rival policy is there, and stays: this one can never be published
        PolicyFile there; // taken: theirs
    };

    Outcome publish(const PolicyFile& policy, const Trust& trust,
                    const std::string& message = {}) const; // message: of the commit
    // The same for the catalogue beside the policy (Catalog.h).
    base::Result<PolicyFile> catalog() const;
    Outcome publishCatalog(const PolicyFile& catalog, const Trust& trust, const std::string& message = {}) const;
    // The two files of a package's icon (model/SoftwareIcon.h), before the catalogue names them. Lies there under its SHA-256, so it never
    // changes and needs no signature. For a fleet server the token is an admin's.
    base::Result<ServerPublisher::Icon> publishIcon(const std::string& png, const std::string& plain,
                                                    const std::string& message = {}) const;
    base::Result<std::string>
    icon(const std::string& hash) const; // the PNG of that name; "" when it is not there. Not checked here
    // Makes `file`, a copy that only follows what is published, say what is published. An older or missing one is replaced.
    std::string bringUpToDate(const std::string& file, bool* changed) const;

    // The trust file beside the policy; empty strings when there is none. Nothing of it is checked here.
    base::Result<TrustFiles> trustFiles() const;
    // Replaces it, if what is there is what `next` was made from: a newer number alone could take a revocation back. `next` is signed by the
    // root, which the caller has checked. The chain of roots goes first. "" once all is there, read back; also when it was there already.
    std::string publishTrust(const TrustFiles& next, const TrustFiles& madeFrom, const std::string& message = {}) const;

    static std::int64_t serial(const PolicyFile& p); // 0 when there is none

private:
    Outcome put(DocumentKind kind, const std::string& path, const PolicyFile& ours, const Trust& trust,
                const std::string& message) const;
    static std::string compare(const PolicyFile& there, const PolicyFile& ours);
    base::Result<PolicyFile> read(const std::string& path) const;
    base::Result<std::string> fetch(const std::string& path) const;   // from a fleet server; "" when it is not there
    base::Result<std::string> readOne(const std::string& path) const; // "" when it is not there
    std::string writeOne(const std::string& path, const std::string& bytes, const std::string& message) const;
    std::string write(const std::string& path, const PolicyFile& p, const std::string& message) const;
    std::string readBack(const std::string& path, const PolicyFile& p) const;

    Destination m_to;
    std::string m_token;
};

} // namespace updraft::publish
