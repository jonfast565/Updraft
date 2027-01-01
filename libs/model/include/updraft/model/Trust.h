// +--------------------------------------------------------------------------------------------------+
// | File:        Trust.h                                                                             |
// | Description: Whether a signature may allow something on this machine: the root it was set up     |
// |              with, and the newest trust file of that root.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/model/Account.h"
#include "updraft/model/AccountCertificate.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Export.h"
#include "updraft/model/Right.h"
#include "updraft/model/Signature.h"
#include "updraft/model/TrustFile.h"
#include "updraft/model/VouchedServer.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// Whether a signature may allow something on this machine: the root it was set up with, and the newest trust file of
// that root. Used by the agent, the consoles and the small clients; nothing else compares keys. It holds no secret and
// does no input or output.
class UPDRAFT_MODEL_EXPORT Trust
{
public:
    // Whether a certificate is what the trust file says of it: "" or why not. Given by libs/certs; the small clients
    // have none.
    using CertificateCheck = std::function<std::string(const Account&, const AccountCertificate&)>;
    // The same for another root, from its certificate (DER); an empty one when that is not a root certificate. Without
    // it, only its key is read.
    using CheckUnder = std::function<CertificateCheck(std::string_view rootCertificate)>;

    Trust() = default; // no root: trusts nothing

    explicit Trust(std::string rootKey, CertificateCheck check = {}, CheckUnder under = {})
        : m_home(std::move(rootKey)),
          m_root(m_home),
          m_homeCheck(check),
          m_check(std::move(check)),
          m_under(std::move(under))
    {}

    // A file that somebody already checked and is believed about it: the tray app gets its own from the agent.
    static Trust given(TrustFile file)
    {
        Trust trust;
        trust.m_file = std::move(file);

        return trust;
    }

    // The key in a root certificate (DER), for clients without X.509: its only Ed25519 key. "" when there is none. It
    // is the owner who chose that certificate; nothing about it is checked here.
    static std::string rootKeyIn(std::string_view certificate);
    // The same from a PEM file, or from what stands between its BEGIN and END lines.
    static std::string rootKeyInText(std::string_view pem);

    // What toJson() gave last time, "" = nothing yet. A record that can't be read trusts nothing, rather than a file
    // that may have been replaced since: see problem(). One made under another root is left behind: the owner starts
    // afresh.
    void restore(std::string_view saved);
    std::string toJson() const; // what to keep; "" while there is no trust file

    const std::string& problem() const { return m_problem; }

    const std::string& root() const { return m_root; } // the root followed now, 32 raw bytes, or ""

    const std::string& home() const { return m_home; } // the one this was set up with: what a machine's id is made from

    const std::string& movedTo() const
    {
        return m_moved;
    } // the certificate (DER) of the root followed now, "" = still that one

    const std::optional<TrustFile>& file() const { return m_file; }

    std::int64_t serial() const { return m_file ? m_file->serial : 0; }

    const std::string& json() const { return m_json; } // the file as it was signed, and its signature: to pass on

    const std::string& signature() const { return m_sig; }

    enum class Taken
    {
        Same,
        Changed,
        Refused
    };
    // Takes over a trust file, from wherever it came: signed by the root, and newer than the one known. An older one
    // changes nothing.
    // `roots`: the text of roots.json, needed when the fleet has another root by now. The new root and its file are
    // taken over together.
    Taken take(std::string_view json, std::string_view sigFile, std::string* why, std::string_view roots = {});
    bool rootSigned(std::string_view json, std::string_view sigFile) const; // false: roots.json may explain it
    // What names these files when asking for newer ones.
    static std::string seenAs(std::string_view json, std::string_view sigFile, std::string_view roots);

    // Who signed something, established here: never from anything typed into the document.
    struct UPDRAFT_MODEL_EXPORT Verdict
    {
        std::vector<const Account*> approvers; // different accounts with a good signature, in the trust file's order
        std::string error;                     // why nobody counts; "" = somebody does
        std::string code; // unknown-key, bad-signature, certificate-ended, clock-wrong, no-trust-file

        bool ok() const { return error.empty(); }
    };

    Verdict approversOf(DocumentKind kind, std::string_view document, const std::vector<Signature>& signatures,
                        base::TimePoint now) const;
    // "" when an account with this right over this machine signed the document. `sigFile`: the text of the .sig file.
    // `signer`: that account's id, a person's before a server's when both signed. A release or grant the root vouches
    // for by its hash needs no signature any more.
    std::string verify(DocumentKind kind, std::string_view right, std::string_view document, std::string_view sigFile,
                       std::string_view machineId, base::TimePoint now, std::string* signer = nullptr) const;

    std::string verifyPolicy(std::string_view document, std::string_view sigFile, std::string_view machineId,
                             base::TimePoint now, std::string* signer = nullptr) const
    {
        return verify(DocumentKind::Policy, Right::kPolicy, document, sigFile, machineId, now, signer);
    }

    std::string verifyRelease(std::string_view document, std::string_view sigFile, std::string_view machineId,
                              base::TimePoint now) const
    {
        return verify(DocumentKind::Release, Right::kRelease, document, sigFile, machineId, now);
    }

    // For whoever publishes: the same without asking for which machines. A machine never uses this.
    std::string vouched(DocumentKind kind, std::string_view right, std::string_view document, std::string_view sigFile,
                        base::TimePoint now) const;
    // Whether this is the key of one of the fleet's servers, for a machine that is about to tell it something: a
    // service account that holds no right a server may not have, for this machine, with a certificate that is valid
    // now. "" or why not.
    std::string serverProblem(std::string_view publicKey, std::string_view machineId, base::TimePoint now) const;

    // One that the code a machine joins with vouches for: it counts as such a server while the trust file says nothing
    // of its account. Whatever that says counts more, and a revoked one is never believed. Kept by toJson().
    void vouchFor(VouchedServer server) { m_vouched = std::move(server); }

    bool mayVouchFor(const VouchedServer& server) const; // neither its key nor its account is known to the trust file
    // Why a document signed now with this key would count nowhere, "" = it would. `publicKey`: 32 raw bytes.
    std::string approvalProblem(std::string_view right, std::string_view publicKey, base::TimePoint now) const;

private:
    std::string certificateProblem(const Account& account) const; // what m_check says of the first bad one
    std::optional<TrustFile> read(std::string_view json, std::string_view sigFile, std::string* why) const;
    static bool mayBe(DocumentKind kind, const Account& a);
    bool keeps(DocumentKind kind, std::string_view document) const;
    bool goTo(std::string_view certificate); // another root; nothing is known under it yet
    bool follow(std::string_view json, std::string_view sigFile, std::string_view roots, std::string* why);
    // Whether one of these is a good signature by this certificate, valid now. `bad`: set when one is by it and wrong.
    static bool signedWith(const AccountCertificate& certificate, DocumentKind kind, std::string_view document,
                           const std::vector<Signature>& signatures, base::TimePoint now, bool* bad);
    Verdict nobody(const std::vector<Signature>& signatures, bool bad, base::TimePoint now) const;

    std::string m_home;
    std::string m_root;
    std::string m_moved;
    std::string m_problem;
    std::string m_json;
    std::string m_sig;
    VouchedServer m_vouched;
    CertificateCheck m_homeCheck;
    CertificateCheck m_check;
    CheckUnder m_under;
    std::optional<TrustFile> m_file;
};

} // namespace updraft
