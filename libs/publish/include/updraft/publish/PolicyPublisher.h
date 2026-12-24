#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/model/Trust.h"
#include "updraft/publish/Export.h"
#include "updraft/publish/RingSigner.h"

#include <optional>
#include <string>

namespace updraft::publish {

// Where a signed policy goes for the machines to find: the folder a web server hands out, or a file in a GitHub repository.
struct UPDRAFT_PUBLISH_EXPORT Destination {
    enum class Kind { None, Folder, GitHub };
    static constexpr const char *kGitHubApi = "https://api.github.com";
    Kind kind = Kind::None;
    std::string folder;
    std::string repo, branch = "main", api = kGitHubApi;
    std::string path = "channels.json";   // in the folder or the repository; its signature lies beside it as <path>.sig

    std::string problem() const;          // "" when it is filled in
    std::string name() const;             // for a person: the folder, or "acme/policy on GitHub"
    base::Json toJson() const;
    static std::optional<Destination> fromJson(const base::Json &o);
};

// Puts a signed policy where the machines look, and makes sure that it is there. It holds no signing key: what it is given
// is signed already. Blocks, so not for a window's thread.
class UPDRAFT_PUBLISH_EXPORT PolicyPublisher {
public:
    PolicyPublisher(Destination to, std::string token) : m_to(std::move(to)), m_token(std::move(token)) {}

    base::Result<PolicyFile> current() const;       // what is there now; empty strings when nothing is
    // Before an edit of `local`: "" when it is what is published (or nothing is yet), else why not. A policy signed over somebody else's
    // change would take that change back.
    std::string check(const PolicyFile &local) const;
    struct Outcome {
        std::string why;       // "" once it is there, read back byte for byte
        bool taken = false;    // somebody else's newer or rival policy is there, and stays: this one can never be published
        PolicyFile there;      // taken: theirs
    };
    Outcome publish(const PolicyFile &policy, const Trust &trust, const std::string &message = {}) const;   // message: of the commit
    // Makes `file`, a copy that only follows what is published, say what is published. An older or missing one is replaced.
    std::string bringUpToDate(const std::string &file, bool *changed) const;

    // The trust file beside the policy and its signature; empty strings when there is none. Nothing of it is checked here.
    base::Result<PolicyFile> trustFile() const;
    // Replaces it, if the one there is older. `trust` has taken it, so it is signed by the root. "" once it is there, read back.
    std::string publishTrust(const Trust &trust, const std::string &message) const;

    static std::int64_t serial(const PolicyFile &p);    // 0 when there is none

private:
    static std::string compare(const PolicyFile &there, const PolicyFile &ours);
    base::Result<PolicyFile> read(const std::string &path) const;
    std::string write(const std::string &path, const PolicyFile &p, const std::string &message) const;
    std::string readBack(const std::string &path, const PolicyFile &p) const;

    Destination m_to;
    std::string m_token;
};

} // namespace updraft::publish
