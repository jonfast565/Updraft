// +--------------------------------------------------------------------------------------------------+
// | File:        RenewalRound.h                                                                      |
// | Description: What whoever has the root needs to renew certificates: the trust file as it is      |
// |              published, the requests that wait, and the releases and grants that the accounts    |
// |              concerned signed.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/certs/TrustEditor.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::certs
{

// What whoever has the root needs to renew certificates: the trust file as it is published, the requests that wait, and
// the releases and grants that the accounts concerned signed. A fleet server hands it out and it can be carried as a
// file; nothing in it is believed, all is checked.
//
//   {"format": 1, "trust": {"file", "signature", "roots"?}, "requests": ["<Renewal>", ...], "releases": [{"file",
//   "signature"}, ...], "grants": [the same], "left_out": 0}
class UPDRAFT_CERTS_EXPORT RenewalRound
{
public:
    static constexpr std::size_t kMaxBytes = 24 * 1024 * 1024;
    static constexpr std::size_t kMaxRequests = 512;
    static constexpr std::size_t kMaxReleases = 8000;
    static std::optional<RenewalRound> parse(const base::Json& o, std::string* why);
    base::Json toJson() const;

    // the published trust file
    std::string json;
    std::string signature;
    std::string roots;
    std::vector<Renewal> requests;               // those that can't be read are left away
    std::vector<std::string> texts;              // and as they came, one for each
    std::vector<TrustEditor::Manifest> releases; // and grants
    std::int64_t leftOut = 0;                    // releases there was no room for: they have to be signed again

    // The grants in catalog.json, as it is published. One that can't be read holds none.
    void addGrants(std::string_view catalog);

    // To change this trust file. Refused unless it is the newest that `known` has heard of: whoever hands out an older
    // one may want a revocation taken back.
    std::optional<TrustEditor> edit(Issuer root, const Trust& known, std::string* why) const;

    struct Done
    {
        std::vector<std::string> renewed;
        std::vector<std::string> refused;
        int kept = 0;
    }; // ids; "id: why not"

    // All that prove themselves. The releases these accounts signed stay good.
    // At most until `v` ends. One that runs code and had a short certificate gets a short one again.
    Done renewAll(TrustEditor* editor, Issuer::Validity v) const;
    // What goes back: {"base", "file", "signature", "roots"?}. `roots`: roots.json after a change of root, else as it
    // was.
    base::Json answer(const TrustEditor::Signed& next, const std::string& roots) const;

    std::string seenAs() const { return json.empty() ? std::string() : Trust::seenAs(json, signature, roots); }
};

} // namespace updraft::certs
