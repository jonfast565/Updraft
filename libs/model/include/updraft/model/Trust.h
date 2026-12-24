#pragma once
#include "updraft/base/Time.h"
#include "updraft/model/Export.h"
#include "updraft/model/Signatures.h"
#include "updraft/model/TrustFile.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft {

// Whether a signature may allow something on this machine: the root it was set up with, and the newest trust file of that root. Used by the
// agent, the consoles and the small clients; nothing else compares keys. It holds no secret and does no input or output.
class UPDRAFT_MODEL_EXPORT Trust {
public:
    // Whether a certificate is what the trust file says of it: "" or why not. Given by libs/certs; the small clients have none.
    using CertificateCheck = std::function<std::string(const Account &, const AccountCertificate &)>;

    Trust() = default;                                      // no root: trusts nothing
    explicit Trust(std::string rootKey, CertificateCheck check = {}) : m_root(std::move(rootKey)), m_check(std::move(check)) {}

    // A file that somebody already checked and is believed about it: the tray app gets its own from the agent.
    static Trust given(TrustFile file) { Trust t; t.m_file = std::move(file); return t; }
    // The key in a root certificate (DER), for clients without X.509: its only Ed25519 key. "" when there is none. It is the owner who
    // chose that certificate; nothing about it is checked here.
    static std::string rootKeyIn(std::string_view certificate);

    // What toJson() gave last time, "" = nothing yet. A record that can't be read trusts nothing, rather than a file that may have been
    // replaced since: see problem(). One made under another root is left behind: the owner starts afresh.
    void restore(std::string_view saved);
    std::string toJson() const;                             // what to keep; "" while there is no trust file
    const std::string &problem() const { return m_problem; }
    const std::string &root() const { return m_root; }      // 32 raw bytes, or ""
    const std::optional<TrustFile> &file() const { return m_file; }
    std::int64_t serial() const { return m_file ? m_file->serial : 0; }
    const std::string &json() const { return m_json; }      // the file as it was signed, and its signature: to pass on
    const std::string &signature() const { return m_sig; }

    enum class Taken { Same, Changed, Refused };
    // Takes over a trust file, from wherever it came: signed by the root, and newer than the one known. An older one changes nothing.
    Taken take(std::string_view json, std::string_view sigFile, std::string *why);

    // Who signed something, established here: never from anything typed into the document.
    struct UPDRAFT_MODEL_EXPORT Verdict {
        std::vector<const Account *> signers;               // different accounts with a good signature, in the trust file's order
        std::string error;                                  // why nobody counts; "" = somebody does
        std::string code;                                   // unknown-key, bad-signature, certificate-ended, clock-wrong, no-trust-file
        bool ok() const { return error.empty(); }
    };
    Verdict signersOf(DocumentKind kind, std::string_view document, const std::vector<Signature> &signatures, base::TimePoint now) const;
    // "" when an account with this right over this machine signed the document. `sigFile`: the text of the .sig file.
    // `signer`: that account's id. A release the root vouches for by its hash needs no signature any more.
    std::string verify(DocumentKind kind, std::string_view right, std::string_view document, std::string_view sigFile, std::string_view machineId, base::TimePoint now,
                       std::string *signer = nullptr) const;
    std::string verifyPolicy(std::string_view document, std::string_view sigFile, std::string_view machineId, base::TimePoint now, std::string *signer = nullptr) const
    { return verify(DocumentKind::Policy, Right::kPolicy, document, sigFile, machineId, now, signer); }
    std::string verifyRelease(std::string_view document, std::string_view sigFile, std::string_view machineId, base::TimePoint now) const
    { return verify(DocumentKind::Release, Right::kRelease, document, sigFile, machineId, now); }

    // For whoever publishes: the same without asking for which machines. A machine never uses this.
    std::string vouched(DocumentKind kind, std::string_view right, std::string_view document, std::string_view sigFile, base::TimePoint now) const;
    // Why a document signed now with this key would count nowhere, "" = it would. `publicKey`: 32 raw bytes.
    std::string signingProblem(std::string_view right, std::string_view publicKey, base::TimePoint now) const;

private:
    std::optional<TrustFile> read(std::string_view json, std::string_view sigFile, std::string *why) const;
    Verdict nobody(const std::vector<Signature> &signatures, bool bad, base::TimePoint now) const;

    std::string m_root, m_problem, m_json, m_sig;
    CertificateCheck m_check;
    std::optional<TrustFile> m_file;
};

} // namespace updraft
