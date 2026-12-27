// +--------------------------------------------------------------------------------------------------+
// | File:        RootChain.h                                                                         |
// | Description: roots.json: how a fleet got from one root certificate to the next                   |
// |              (docs/central-control.md).                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"
#include "updraft/model/Signature.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// roots.json: how a fleet got from one root certificate to the next (docs/central-control.md). One line of steps,
// without forks, each signed by the old root and by the new one. It changes nothing by itself: a machine follows it
// only together with a trust file of the new root.
class UPDRAFT_MODEL_EXPORT RootChain
{
public:
    static constexpr const char* kName = "roots.json";
    static constexpr std::size_t kMaxSteps = 32;
    static constexpr std::size_t kMaxBytes = 512 * 1024;
    static constexpr std::size_t kMaxCertificate = 4096;

    struct UPDRAFT_MODEL_EXPORT Step
    {
        std::string from;        // fingerprint of the old root's key
        std::string certificate; // DER of the new root's
        std::string key;         // the key in it, 32 raw bytes
        std::string signedBytes; // what was signed
        std::vector<Signature> signatures;
        bool approvedBy(std::string_view publicKey) const;
    };

    // The whole of it is checked but the old root's signatures: only its fingerprint is in here. "" is a chain without
    // steps.
    static std::optional<RootChain> parse(std::string_view text, std::string* why);
    std::string dump() const;
    // The roots after the one with this key, in order, as far as the signatures hold.
    std::vector<const Step*> after(std::string_view rootKey) const;
    // One more step at the end; "" or why not. Both secret keys are 64 bytes.
    std::string add(std::string_view oldSecret, std::string_view newCertificate, std::string_view newSecret);

    const std::vector<Step>& steps() const { return m_steps; }

    static std::string beside(const std::string& policyPath); // "a/channels.json" -> "a/roots.json"

private:
    static std::optional<Step> read(const base::Json& j, std::string* why);
    std::string problem() const;
    std::vector<Step> m_steps;
};

} // namespace updraft
